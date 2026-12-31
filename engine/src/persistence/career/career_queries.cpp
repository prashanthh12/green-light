#include "career_queries.h"
#include "genre_sql.h"

#include "../../application/career/cinebook_rules.h"
#include "../../application/career/world_data_pack.h"
#include "../../core/calendar/civil_calendar.h"
#include "../sqlite/sqlite_statement.h"

#include <algorithm>
#include <map>

namespace greenlight::persistence::career
{
    namespace
    {
        using sqlite::SqliteConnection;
        using sqlite::SqliteStatement;

        /** SQL condition for `scheduled_event e`: what the player may see on the calendar and in the header.
            Licence events only for the player's own films: rivals' talks and payments are private, and so is an offer still being
            drafted. Careers may start decades before streaming exists; its first review is not news until it is near. */
        std::string visible_event(const std::string& player)
        {
            return "(e.kind<>'streaming.monthly_review' OR e.due_minute<=(SELECT current_minute FROM career WHERE id=1)+89280)"
                   " AND (e.kind NOT LIKE 'license.%' OR CASE WHEN e.kind IN('license.turn','license.lapse') THEN EXISTS(SELECT 1 FROM license_negotiation k WHERE "
                   "k.id=e.subject_id AND k.status='open' AND k.producer_id=" + player + " AND e.payload_json='{\"revision\":'||(SELECT max(o.revision) FROM license_offer o "
                   "WHERE o.negotiation_id=k.id)||'}') WHEN e.kind='license.payment' THEN EXISTS(SELECT 1 FROM license_payment lp JOIN rights_grant g ON g.id=lp.grant_id "
                   "WHERE lp.id=e.subject_id AND g.grantor_id=" + player + ") ELSE EXISTS(SELECT 1 FROM rights_grant g WHERE g.id=e.subject_id AND g.grantor_id=" + player + ") END)"
                   // The same for television, music and merchandise rights.
                   " AND (e.kind NOT LIKE 'ancillary.%' OR CASE WHEN e.kind IN('ancillary.turn','ancillary.lapse') THEN EXISTS(SELECT 1 FROM ancillary_talk k WHERE "
                   "k.id=e.subject_id AND k.status='open' AND " + player + " IN(k.seller_id,k.buyer_id) AND e.payload_json='{\"revision\":'||(SELECT max(o.revision) "
                   "FROM ancillary_offer o WHERE o.talk_id=k.id)||'}') WHEN e.kind='ancillary.payment' THEN EXISTS(SELECT 1 FROM ancillary_payment ap JOIN ancillary_grant g "
                   "ON g.id=ap.grant_id WHERE ap.id=e.subject_id AND " + player + " IN(g.grantor_id,g.grantee_id)) WHEN e.kind='ancillary.monthly' THEN EXISTS(SELECT 1 FROM "
                   "ancillary_grant g WHERE g.grantor_id=" + player + " AND g.kind IN('music','merchandise') AND g.state='active') ELSE EXISTS(SELECT 1 FROM ancillary_grant g "
                   "WHERE g.id=e.subject_id AND " + player + " IN(g.grantor_id,g.grantee_id) AND g.state IN('signed','active')) END)"
                   // Crossovers: only the player's own talks and permissions.
                   " AND (e.kind NOT LIKE 'franchise.%' OR CASE WHEN e.kind='franchise.permit_end' THEN EXISTS(SELECT 1 FROM crossover_permit k WHERE k.id=e.subject_id AND "
                   "k.state='active' AND k.holder_id=" + player + ") ELSE EXISTS(SELECT 1 FROM crossover_talk k WHERE k.id=e.subject_id AND k.status='open' AND " + player +
                   " IN(k.owner_id,k.asker_id) AND e.payload_json='{\"revision\":'||(SELECT max(o.revision) FROM crossover_offer o WHERE o.talk_id=k.id)||'}') END)"
                   // Old films: only the player's own editions and the proposals made to the player.
                   " AND (e.kind NOT LIKE 'legacy.%' OR CASE e.kind WHEN 'legacy.edition_due' THEN EXISTS(SELECT 1 FROM edition_job j WHERE j.id=e.subject_id AND j.company_id=" + player +
                   ") WHEN 'legacy.proposal_lapse' THEN EXISTS(SELECT 1 FROM rerelease_proposal p WHERE p.id=e.subject_id AND p.status='open' AND p.owner_id=" + player + ") ELSE 0 END)"
                   // Every studio invites the public to its showcases; the daily news desk is nothing to wait for.
                   " AND (e.kind NOT LIKE 'media.%' OR (e.kind='media.showcase' AND EXISTS(SELECT 1 FROM showcase s WHERE s.id=e.subject_id AND s.status='planned')))"
                   // Posters, teasers, songs and trailers the player has planned; what was moved or called off leaves an old entry behind.
                   " AND (e.kind<>'publicity.release' OR EXISTS(SELECT 1 FROM publicity_item i WHERE i.id=e.subject_id AND i.status='planned' AND i.release_at=e.due_minute AND i.company_id=" + player + "))";
        }

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        struct Param
        {
            bool is_text = false;
            std::int64_t i = 0;
            std::string s;
        };

        /**
         * T7.12 what a film did in its first cinemas, NULL before that: the view public_release for one film at a time. Joined to other
         * tables, the view itself is read whole for every question. FILM is the column with the film's id, COLUMN a column of the view.
         */
#define GREENLIGHT_RESULT_OF(FILM) " LEFT JOIN film_result fr ON fr.movie_id=" FILM " LEFT JOIN historical_release hi ON hi.movie_id=" FILM " "
#define GREENLIGHT_RESULT(COLUMN) "COALESCE(fr." COLUMN ",hi." COLUMN ")"
#define GREENLIGHT_RESULT_COLUMN(COLUMN) GREENLIGHT_RESULT(COLUMN) " AS " COLUMN

        /**
         * T7.12 every time a film was in the cinemas of a country, `film` being the column with its id: the view movie_market_run for one
         * film. The view itself would be put together for all films before the first row is found.
         */
        std::string showings_of(const std::string& film)
        {
            return "(SELECT h.released_at AS opened_at,h.admissions,'original' AS kind FROM historical_release h WHERE h.movie_id=" + film +
                   " UNION ALL SELECT vr.release_at,vm.admissions_total,vr.kind FROM release_run vr JOIN release_market vm ON vm.run_id=vr.id WHERE vr.movie_id=" + film +
                   " AND +vr.status IN('playing','completed') AND vm.status IN('playing','ended'))";
        }

        /** T7.17 the day a film first came to cinemas, before the career or in it. */
        std::string opened_of(const std::string& film)
        {
            return "COALESCE((SELECT oh.released_at FROM historical_release oh WHERE oh.movie_id=" + film + "),(SELECT rn.release_at FROM release_run rn WHERE rn.movie_id=" + film +
                   " AND rn.kind='original' AND rn.status IN('playing','completed')))";
        }

        struct QuerySpec
        {
            std::string select;
            std::string from;
            std::string count_from; // where only that is needed to count the rows; empty: `from`
            std::vector<std::string> where;
            std::vector<Param> params;
            std::map<std::string, std::string> sorts; // key -> ORDER BY expression
            std::string default_sort;
            bool default_ascending = true;
            std::string tiebreak;
        };

        std::string like_pattern(const std::string& text)
        {
            std::string out = "%";
            for (char c : text)
            {
                if (c == '%' || c == '_' || c == '\\') out += '\\';
                out += c;
            }
            out += "%";
            return out;
        }

        void add_text_filter(QuerySpec& q, const std::string& column, const std::string& text)
        {
            if (text.empty()) return;
            q.where.push_back(column + " LIKE ? ESCAPE '\\'");
            q.params.push_back({true, 0, like_pattern(text)});
        }

        void add_int_filter(QuerySpec& q, const std::string& clause, std::int64_t v)
        {
            q.where.push_back(clause);
            q.params.push_back({false, v, {}});
        }

        void add_text_param_filter(QuerySpec& q, const std::string& clause, const std::string& v)
        {
            q.where.push_back(clause);
            q.params.push_back({true, 0, v});
        }

        bool bind_params(SqliteStatement& st, const std::vector<Param>& params, int& idx)
        {
            for (const Param& p : params)
            {
                const bool ok = p.is_text ? st.bind_text(idx, p.s) : st.bind_int64(idx, p.i);
                if (!ok) return false;
                ++idx;
            }
            return true;
        }

        bool ends_with(const std::string& s, const char* suffix)
        {
            const std::string suf(suffix);
            return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
        }

        /**
         * T7.12 lists that can grow with every year of a career, and the column that names one row of each. Such a list first finds the
         * rows of the page on screen, then works out the columns of these alone: a studio with 600 films has 40 figures for each.
         */
        const std::map<std::string, std::string>& row_keys()
        {
            static const std::map<std::string, std::string> kKeys = {
                {"companies", "co.id"}, {"people", "p.id"}, {"movies", "mv.id"}, {"filmography", "mc.id"}, {"projects", "pr.id"}, {"industry_projects", "pr.id"},
                {"releases", "r.id"}, {"library", "mv.id"}, {"rereleases", "r.id"}, {"license_films", "mv.id"}, {"rights_films", "mv.id"}, {"rights_deals", "k.id"},
                {"movie_rights", "k.id"}, {"rights_grants", "g.id"}, {"platform_titles", "g.id"}, {"movie_streaming", "g.id"}, {"news", "n.id"}, {"franchises", "f.id"},
                {"franchise_films", "x.id"}, {"franchise_candidates", "mv.id"}, {"award_editions", "e.id"}, {"reputation_history", "h.id"},
            };
            return kKeys;
        }

        /** What stands behind a name in a list of columns: "k.sold*2" for "twice" in "k.id,k.sold*2 AS twice". Empty when nothing does. */
        std::string column_named(const std::string& select, const std::string& name)
        {
            const std::string as = " AS " + name;
            int depth = 0;
            bool quoted = false;
            std::size_t from = 0;
            for (std::size_t i = 0; i <= select.size(); ++i)
            {
                const char ch = i < select.size() ? select[i] : ',';
                if (ch == '\'') quoted = !quoted;
                if (quoted) continue;
                if (ch == '(') ++depth;
                else if (ch == ')') --depth;
                else if (ch == ',' && depth == 0)
                {
                    const std::string column = select.substr(from, i - from);
                    if (ends_with(column, as.c_str())) return column.substr(0, column.size() - as.size());
                    from = i + 1;
                }
            }
            return {};
        }

        /** An order without names from the list of columns, so that it can be used where only the rows are looked for. */
        std::string order_without_names(const std::string& order, const std::string& select)
        {
            const std::size_t end = order.find_first_not_of("abcdefghijklmnopqrstuvwxyz_");
            if (end != std::string::npos && order[end] != ' ') return order; // already a column or a formula
            const std::string column = column_named(select, order.substr(0, end));
            return column.empty() ? column : "(" + column + ")" + (end == std::string::npos ? "" : order.substr(end));
        }

        /** The planned cinema opening, or return, of the film of project `pr`: one of its columns, or NULL. A film never has two at a time. */
        std::string opening(const std::string& column)
        {
            return "(SELECT o9." + column + " FROM release_run o9 WHERE o9.project_id=pr.id AND o9.status IN('planned','booking'))";
        }

        /** The same for a film of project `pr` that no cinema has shown and that opens on a platform (`g` the licence). */
        std::string platform_premiere(const std::string& what)
        {
            return "(SELECT " + what + " FROM rights_grant g JOIN movie z ON z.id=g.movie_id WHERE z.project_id=pr.id AND g.state='signed' AND NOT EXISTS(SELECT 1 FROM release_run o9 WHERE o9.movie_id=z.id AND o9.status<>'cancelled') "
                   "AND NOT EXISTS(SELECT 1 FROM historical_release h WHERE h.movie_id=z.id) ORDER BY g.starts_at LIMIT 1)";
        }

        /** Who directs the film of a project, and who leads its cast: names the trade press prints. `project` is SQL for its id. */
        std::string director_of(const std::string& project)
        {
            return "(SELECT group_concat(p.name,' & ' ORDER BY ro.billing_order) FROM talent_contract k JOIN project_role ro ON ro.id=k.project_role_id JOIN person p ON p.id=k.person_id "
                   "WHERE k.project_id=" + project + " AND ro.role_kind='director' AND k.status<>'terminated')";
        }

        std::string lead_of(const std::string& project)
        {
            return "(SELECT p.name FROM talent_contract k JOIN project_role ro ON ro.id=k.project_role_id JOIN person p ON p.id=k.person_id "
                   "WHERE k.project_id=" + project + " AND ro.role_kind='lead_actor' AND ro.billing_order=1 AND k.status<>'terminated')";
        }

        /** Something about the person who last played a character in a finished film (`a` the appearance, `p` the person). */
        std::string last_performer(const std::string& character, const std::string& what, const std::string& more = "")
        {
            return "(SELECT " + what + " FROM character_appearance a JOIN movie mv ON mv.id=a.movie_id JOIN person p ON p.id=a.person_id WHERE a.character_id=" + character + " " + more +
                   " ORDER BY mv.created_at DESC,mv.id DESC LIMIT 1)";
        }

        /** Visits a country's cinemas have in a year, every film counted: its people, their visits a head, and how keen they are. */
        std::string visits_sql(const std::string& at)
        {
            return at + ".population/1000*" + at + ".admissions_per_capita_milli/10000*" + at + ".demand_index";
        }

        /**
         * What one unit of a currency costs in another, as people quote it: "$1 = \xE2\x82\xB992.85", starting from the one that is worth more.
         * `rate` is the units of the home currency for one of the foreign currency; the text is NULL within one currency.
         */
        std::string rate_text(const std::string& rate, const std::string& foreign, const std::string& home)
        {
            auto line = [](const std::string& r, const std::string& one, const std::string& many)
            {
                return "printf('%s1 = %s%,.*f'," + one + ".symbol," + many + ".symbol,CASE WHEN " + r + ">=2 THEN 2 ELSE 4 END," + r + ")";
            };
            return "CASE WHEN " + foreign + ".code=" + home + ".code THEN NULL WHEN " + rate + ">=1 THEN " + line(rate, foreign, home) + " ELSE " + line("(1.0/" + rate + ")", home, foreign) + " END";
        }

        /** Minor units in one unit of a currency, as a real number. */
        std::string units_of(const std::string& currency)
        {
            return "(CASE " + currency + ".minor_scale WHEN 0 THEN 1.0 WHEN 1 THEN 10.0 WHEN 2 THEN 100.0 WHEN 3 THEN 1000.0 WHEN 4 THEN 10000.0 WHEN 5 THEN 100000.0 ELSE 1000000.0 END)";
        }

        /** What a dollar buys in a market at a time; careers without rates compare the price of a ticket instead (as load_market_money does). */
        std::string per_dollar(const std::string& market, const std::string& currency, const std::string& until)
        {
            return "COALESCE((SELECT x.per_dollar_micro*1.0 FROM exchange_rate x WHERE x.currency_code=" + currency + ".code AND x.at_minute<=" + until + " ORDER BY x.at_minute DESC LIMIT 1),"
                   "(SELECT y.avg_ticket_price_minor*1000000/" + units_of(currency) + " FROM market_snapshot y WHERE y.market_id=" + market + " AND y.at_minute<=" + until +
                   " ORDER BY y.at_minute DESC LIMIT 1))";
        }

        const char* const kHomeMoney = "JOIN company hco ON hco.id=(SELECT player_company_id FROM career WHERE id=1) JOIN currency hc ON hc.code=hco.operating_currency ";

        bool player_home_market(SqliteConnection& conn, std::int64_t& out)
        {
            return conn.query_int64(
                "SELECT home_market_id FROM company WHERE id=(SELECT player_company_id FROM career WHERE id=1);", out);
        }

        namespace rules = application::career;

        /**
         * CineBook books a whole day at once and shows it hour by hour. This is where the clock stands: the hours of today that have
         * passed, and the share of today's bookings that nobody has seen yet.
         */
        struct BookingClock
        {
            std::int64_t now = 0;
            std::int64_t today = 0;
            std::int64_t hours = 0;
            std::int64_t hidden_bp = 0;
        };

        bool read_booking_clock(SqliteConnection& conn, BookingClock& c, std::string* error_message)
        {
            if (!conn.query_int64("SELECT current_minute FROM career WHERE id=1;", c.now)) return fail(error_message, conn.last_error());
            c.today = core::calendar::start_of_day(c.now);
            c.hours = (c.now - c.today + 59) / 60;
            c.hidden_bp = 10'000;
            for (std::int64_t h = 0; h < c.hours; ++h) c.hidden_bp -= rules::kHourBp[h];
            return true;
        }

        /** Tickets held for a show day (alias `s`) as far as the clock has got. */
        std::string seen_sold(const BookingClock& c, const std::string& s = "s")
        {
            return "(" + s + ".sold-(" + s + ".latest_sold-" + s + ".latest_cancelled)*" + std::to_string(c.hidden_bp) + "/10000)";
        }

        /** Shows of a day without a free seat: all of them once every seat is gone, and the most wanted ones shortly before. */
        std::string seen_sold_out(const BookingClock& c, const std::string& s = "s")
        {
            const std::string sold = seen_sold(c, s);
            return "CASE WHEN " + s + ".capacity<=0 THEN 0 WHEN " + sold + ">=" + s + ".capacity THEN " + s + ".shows WHEN " + s + ".day=" + std::to_string(c.today) + " THEN max(0,min(" + s + ".shows," + s +
                   ".shows*(" + sold + "*10000/" + s + ".capacity-8500)/1500)) ELSE 0 END";
        }

        bool plain_code(const std::string& code)
        {
            for (char ch : code)
            {
                if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
            }
            return code.size() <= 16U;
        }

        /** What a figure per country needs: how many people could mark a film, and what its money is worth at home. */
        struct CountryTables
        {
            std::string interested; // CASE rm.market_id ... END: people who mark a film everybody knows and wants
            std::string home_rate;  // CASE rm.market_id ... END: minor units at home for one minor unit there
            std::string dollar_rate; // CASE rm.market_id ... END: dollar cents for one minor unit there
            std::string home_currency;
        };

        bool read_country_tables(SqliteConnection& conn, const BookingClock& c, CountryTables& out, std::string* error_message)
        {
            const std::string now = std::to_string(c.now);
            const std::string sql =
                "SELECT m.id,(SELECT y.population/1000*y.admissions_per_capita_milli FROM market_snapshot y WHERE y.market_id=m.id ORDER BY y.at_minute DESC LIMIT 1)/" + std::to_string(rules::kInterestedOneIn) +
                ",printf('%.12g'," + per_dollar("hco.home_market_id", "hc", now) + "*" + units_of("hc") + "/(" + per_dollar("m.id", "fc", now) + "*" + units_of("fc") + ")),hc.code,printf('%.12g',100000000.0/(" + per_dollar("m.id", "fc", now) + "*" + units_of("fc") + ")) FROM market m JOIN currency fc ON fc.code=m.currency_code " +
                kHomeMoney + "ORDER BY m.id;";
            auto st = conn.prepare(sql.c_str());
            bool has_row = false, done = false;
            if (!st.is_valid()) return fail(error_message, conn.last_error());
            while (st.step(has_row, done) && has_row)
            {
                const std::string when = " WHEN " + std::to_string(st.column_int64(0)) + " THEN ";
                out.interested += when + std::to_string(st.column_int64(1));
                out.home_rate += when + st.column_text(2);
                out.home_currency = st.column_text(3);
                out.dollar_rate += when + st.column_text(4);
            }
            if (!done) return fail(error_message, st.last_error());
            out.interested = "CASE rm.market_id" + out.interested + " END";
            out.home_rate = "CASE rm.market_id" + out.home_rate + " END";
            out.dollar_rate = "CASE rm.market_id" + out.dollar_rate + " END";
            return true;
        }

        /**
         * T7.10 the total collection of a film, in all countries together (ADR 0035): what its finished runs came to on the day each ended,
         * and what a run that is still on has sold, at the rates of today.
         */
        struct Collections
        {
            CountryTables tables;

            bool read(SqliteConnection& conn, std::string* error_message)
            {
                BookingClock clock;
                return read_booking_clock(conn, clock, error_message) && read_country_tables(conn, clock, tables, error_message);
            }

            /** Every run that counts, one row each: movie_id, run_id, countries, admissions, cents, total, home. */
            std::string runs(const std::string& where_done, const std::string& where_live) const
            {
                const auto worth = [](const std::string& rate) { return "CAST(round(sum(rm.gross_total_minor*" + rate + ")) AS INTEGER)"; };
                return "(SELECT k.movie_id,k.run_id,k.countries,k.admissions,k.dollar_cents AS cents,k.total_minor AS total,k.home_minor AS home FROM run_collection k WHERE " + where_done +
                       " UNION ALL SELECT lr.movie_id,lr.id,sum(rm.gross_total_minor>0),sum(rm.admissions_total)," + worth(tables.dollar_rate) + "," + worth(tables.home_rate) +
                       ",CAST(round(sum(CASE WHEN rm.market_id=pc.home_market_id THEN rm.gross_total_minor*" + tables.home_rate +
                       " ELSE 0 END)) AS INTEGER) FROM release_run lr JOIN company pc ON pc.id=lr.producer_id JOIN release_market rm ON rm.run_id=lr.id WHERE lr.status='playing' AND " + where_live + " GROUP BY lr.id)";
            }

            /** One figure of a film: total, cents, home, admissions or countries (the most it was shown in at once). */
            std::string of(const std::string& movie, const std::string& figure) const
            {
                const std::string sum = figure == "countries" ? "max(v.countries)" : "sum(v." + figure + ")";
                return "(SELECT COALESCE(" + sum + ",0) FROM " + runs("k.movie_id=" + movie, "lr.movie_id=" + movie) + " v)";
            }

            std::string of_run(const std::string& run, const std::string& figure) const
            {
                return "(SELECT COALESCE(sum(v." + figure + "),0) FROM " + runs("k.run_id=" + run, "lr.id=" + run) + " v)";
            }

            /** The home rate for another column than rm.market_id. */
            std::string home_rate_of(const std::string& market) const { return "CASE " + market + tables.home_rate.substr(std::string("CASE rm.market_id").size()); }
            std::string currency() const { return "'" + tables.home_currency + "'"; }
            /** The columns every page shows: total_minor, total_cents (dollars) and total_currency. */
            std::string columns(const std::string& movie) const { return of(movie, "total") + " AS total_minor," + of(movie, "cents") + " AS total_cents," + currency() + " AS total_currency"; }
        };

        /**
         * One row per film on sale (or dated) and country, with everything CineBook knows about it: people who are interested, tickets
         * sold in the last hour, the last 24 hours and altogether, and how full the shows on sale are. A format narrows every figure.
         */
        std::string booking_rows(const BookingClock& c, const CountryTables& t, const std::string& format, std::int64_t market, std::int64_t run)
        {
            auto n = [](std::int64_t v) { return std::to_string(v); };
            const std::int64_t day = core::calendar::kCalMinutesPerDay;
            const std::string today = n(c.today), hidden = n(c.hidden_bp);
            const std::string in_format = format.empty() ? "" : " AND b.format='" + format + "'";
            const std::string here = "b.run_id=rm.run_id AND b.market_id=rm.market_id" + in_format;
            auto day_sum = [&](const std::string& what, const std::string& when) { return "COALESCE((SELECT sum(" + what + ") FROM booking_day b WHERE " + here + when + "),0)"; };
            auto hour_sum = [&](std::int64_t from, std::int64_t to) {
                return "COALESCE((SELECT sum(b.sold) FROM booking_hour b WHERE " + here + " AND b.hour_at BETWEEN " + n(from) + " AND " + n(to) + "),0)";
            };
            const std::string on_today = " AND b.day=" + today, on_yesterday = " AND b.day=" + n(c.today - day);
            const std::string hidden_sold = day_sum("b.sold-b.cancelled", on_today) + "*" + hidden + "/10000";
            const std::string hidden_gross = day_sum("b.gross_minor-b.refunded_minor", on_today) + "*" + hidden + "/10000";
            const std::string before = " AND b.day<ar.release_at";
            const std::string sold = format.empty() ? "rm.booked_total" : day_sum("b.sold-b.cancelled", "");
            const std::string gross = format.empty() ? "rm.booked_gross_minor" : day_sum("b.gross_minor-b.refunded_minor", "");
            const std::string advance = format.empty() ? "rm.advance_sold" : day_sum("b.sold-b.cancelled", before);
            const std::string advance_gross = format.empty() ? "rm.advance_gross_minor" : day_sum("b.gross_minor-b.refunded_minor", before);
            // The hour that just ended, and the 24 before now. Hours are kept until the opening weekend is over; after it the day's usual curve stands in.
            const std::int64_t last = c.today + (c.hours - 1) * 60;
            const std::string live = "(" + today + "<=ar.release_at+" + n(rules::kLiveWindowDaysAfter * day) + ")";
            const std::string last_hour = c.hours > 0 ? day_sum("b.sold", on_today) + "*" + n(rules::kHourBp[c.hours - 1]) + "/10000" : day_sum("b.sold", on_yesterday) + "*" + n(rules::kHourBp[23]) + "/10000";
            const std::string on_sale = "FROM show_day s WHERE s.run_id=rm.run_id AND s.market_id=rm.market_id AND s.recognized_at IS NULL AND s.day BETWEEN " + today + " AND " +
                                        n(c.today + rules::kBookingWindowDays * day) + (format.empty() ? "" : " AND s.format='" + format + "'");
            const std::string first = on_sale + " AND s.day=(SELECT min(s.day) " + on_sale + ")";
            return "(SELECT rm.run_id,rm.market_id,rm.status,rm.wom,CASE WHEN rm.status IN('planned','booking') THEN " + t.interested +
                   "*rm.awareness/10000*rm.anticipation/10000*rm.interest_bp/10000 END AS interested," + sold + "-" + hidden_sold + " AS sold_total," + gross + "-" + hidden_gross + " AS gross_minor," + advance +
                   "-CASE WHEN " + today + "<ar.release_at THEN " + hidden_sold + " ELSE 0 END AS advance_sold," + advance_gross + "-CASE WHEN " + today + "<ar.release_at THEN " + hidden_gross +
                   " ELSE 0 END AS advance_gross_minor,CASE WHEN " + live + " THEN " + hour_sum(last, last) + " ELSE " + last_hour + " END AS last_hour,CASE WHEN " + live + " THEN " + hour_sum(last - 23 * 60, last) +
                   " ELSE (" + day_sum("b.sold", on_today) + "*(10000-" + hidden + ")+" + day_sum("b.sold", on_yesterday) + "*" + hidden + ")/10000 END AS last_day," +
                   "COALESCE((SELECT sum(" + seen_sold(c) + ") " + on_sale + "),0) AS ahead_sold,COALESCE((SELECT sum(" + seen_sold_out(c) + ") " + on_sale + "),0) AS sold_out_shows," +
                   "(SELECT min(s.day) " + on_sale + ") AS next_day,COALESCE((SELECT sum(" + seen_sold(c) + ") " + first + "),0) AS next_sold,COALESCE((SELECT sum(s.capacity) " + first +
                   "),0) AS next_seats," + t.home_rate + " AS home_rate FROM release_run ar JOIN release_market rm ON rm.run_id=ar.id WHERE ar.status IN('planned','booking','playing') "
                   "AND rm.status IN('planned','booking','playing')" + (market > 0 ? " AND rm.market_id=" + n(market) : "") + (run > 0 ? " AND ar.id=" + n(run) : "") + ")";
        }

        bool build_spec(SqliteConnection& conn, const PageRequest& r, QuerySpec& q, std::string* error_message)
        {
            const std::string player = "(SELECT player_company_id FROM career WHERE id=1)";
            if (r.kind == "markets")
            {
                // Where a country lies never changes, so it is not stored; the invented ones of older careers have no continent.
                std::string continent = "CASE m.code";
                for (const application::career::MarketTemplate& t : application::career::curated_market_templates())
                {
                    continent += std::string(" WHEN '") + t.code + "' THEN '" + t.continent + "'";
                }
                continent += " END";
                q.select =
                    "m.id,m.code,m.name,(m.id=hco.home_market_id) AS is_player," + continent + " AS continent,m.currency_code,c.symbol AS currency_symbol,c.name AS currency_name,c.minor_scale,l.name AS language,"
                    "s.population,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,s.admissions_per_capita_milli," + visits_sql("s") + " AS visits,"
                    "s.at_minute AS snapshot_at," + rate_text("(" + per_dollar("hco.home_market_id", "hc", "s.at_minute") + "/" + per_dollar("m.id", "c", "s.at_minute") + ")", "c", "hc") +
                    " AS exchange_rate,"
                    "(SELECT count(*) FROM company co WHERE co.home_market_id=m.id AND co.status='active') AS companies,"
                    "(SELECT count(*) FROM person p WHERE p.home_market_id=m.id AND p.status='active') AS people,"
                    "(SELECT COALESCE(sum(cc.screens),0) FROM cinema_circuit cc WHERE cc.market_id=m.id) AS screens,"
                    "(SELECT mc.course FROM market_course mc WHERE mc.market_id=m.id ORDER BY mc.from_minute DESC LIMIT 1) AS course,"
                    "(SELECT mc.from_minute FROM market_course mc WHERE mc.market_id=m.id ORDER BY mc.from_minute DESC LIMIT 1) AS course_since_at";
                q.from =
                    "market m JOIN currency c ON c.code=m.currency_code JOIN language l ON l.code=m.language_code "
                    "JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(at_minute) FROM market_snapshot x WHERE x.market_id=m.id) " + std::string(kHomeMoney);
                add_text_filter(q, "m.name", r.text);
                q.sorts = {{"id", "m.id"}, {"name", "m.name COLLATE NOCASE"}, {"continent", continent}, {"population", "s.population"},
                           {"ticket_price", "s.avg_ticket_price_minor"}, {"demand", "s.demand_index"}, {"visits", "visits"}, {"screens", "screens"}};
                q.default_sort = "id";
                q.tiebreak = "m.id";
                return true;
            }
            if (r.kind == "companies")
            {
                q.select =
                    "co.id,co.name,mk.code AS market_code,mk.name AS market_name,co.reputation,co.founded_at,co.closed_at,co.is_player,co.status,"
                    "(SELECT group_concat(cr.role, ',' ORDER BY cr.role) FROM company_role cr WHERE cr.company_id=co.id) AS roles,"
                    "(SELECT count(*) FROM project pr WHERE pr.lead_company_id=co.id) AS projects,"
                    "(SELECT count(*) FROM effects_contract k WHERE k.house_id=co.id AND k.status='delivered') AS effects_films,"
                    "(SELECT count(*) FROM project pr WHERE pr.lead_company_id=co.id)+(SELECT count(*) FROM effects_contract k WHERE k.house_id=co.id AND k.status='delivered') AS films";
                q.from = "company co JOIN market mk ON mk.id=co.home_market_id";
                if (r.market_id > 0) add_int_filter(q, "co.home_market_id=?", r.market_id);
                if (!r.role.empty())
                {
                    add_text_param_filter(q, "EXISTS(SELECT 1 FROM company_role cr WHERE cr.company_id=co.id AND cr.role=?)", r.role);
                }
                if (r.state == "active") q.where.push_back("co.status='active'");
                else if (r.state == "closed") q.where.push_back("co.status<>'active'");
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"name", "co.name COLLATE NOCASE"}, {"reputation", "co.reputation"}, {"founded", "co.founded_at"}, {"closed", "co.closed_at"},
                           {"projects", "films"}};
                q.default_sort = "reputation";
                q.default_ascending = false;
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "people")
            {
                const std::string age = "(COALESCE(p.retired_at,now.current_minute)-p.born_at)/525949", earned = "COALESCE((SELECT pe.before_minor+pe.earned_minor FROM person_earning pe WHERE pe.person_id=p.id),0)";
                std::int64_t pop_market = r.market_id;
                if (pop_market <= 0 && !player_home_market(conn, pop_market)) return fail(error_message, conn.last_error());
                const std::string m = std::to_string(pop_market);
                q.select =
                    "p.id,p.name,p.gender,(SELECT group_concat(g.name, ', ' ORDER BY s.place) FROM person_speciality s JOIN genre g ON g.code=s.genre_code WHERE s.person_id=p.id) AS specialities,mk.code AS market_code,mk.name AS market_name,p.born_at,p.debut_at,p.status,p.stops_at,p.retired_at," +
                    age + " AS age," + earned + " AS earned_minor,(SELECT hm.currency_code FROM company hc JOIN market hm ON hm.id=hc.home_market_id WHERE hc.id=now.player_company_id) AS earned_currency,"
                    "(SELECT pf.profession FROM person_profession pf WHERE pf.person_id=p.id AND pf.is_primary=1) AS primary_profession,"
                    "(SELECT group_concat(pf.profession, ',' ORDER BY pf.profession) FROM person_profession pf WHERE pf.person_id=p.id) AS professions,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + m +
                    " ORDER BY pp.at_minute DESC LIMIT 1) AS popularity,"
                    "(SELECT count(*) FROM movie_credit mc WHERE mc.person_id=p.id) AS credits,"
                    "EXISTS(SELECT 1 FROM talent_wish w WHERE w.company_id=now.player_company_id AND w.person_id=p.id) AS wished";
                q.from = "person p JOIN market mk ON mk.id=p.home_market_id JOIN career now ON now.id=1";
                if (r.market_id > 0) add_int_filter(q, "p.home_market_id=?", r.market_id);
                if (r.state == "working") q.where.push_back("p.status='active' AND (p.stops_at IS NULL OR p.stops_at>now.current_minute)");
                else if (r.state == "leaving") q.where.push_back("p.status='active' AND p.stops_at IS NOT NULL");
                else if (r.state == "retired") q.where.push_back("p.status='retired'");
                if (!r.role.empty())
                {
                    add_text_param_filter(q, "EXISTS(SELECT 1 FROM person_profession pf WHERE pf.person_id=p.id AND pf.profession=?)", r.role);
                }
                if (!r.gender.empty()) add_text_param_filter(q, "p.gender=?", r.gender);
                if (!r.genre.empty()) add_text_param_filter(q, "EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=p.id AND s.genre_code=?)", r.genre);
                if (r.from_age > 0) add_int_filter(q, (age + ">=?").c_str(), r.from_age);
                if (r.to_age > 0) add_int_filter(q, (age + "<=?").c_str(), r.to_age);
                if (r.least_earned_minor > 0) add_int_filter(q, (earned + ">=?").c_str(), r.least_earned_minor);
                if (r.most_earned_minor > 0) add_int_filter(q, (earned + "<?").c_str(), r.most_earned_minor);
                add_text_filter(q, "p.name", r.text);
                q.sorts = {{"name", "p.name COLLATE NOCASE"}, {"popularity", "popularity"}, {"born", "p.born_at"},
                           {"credits", "credits"}, {"debut", "p.debut_at"}, {"retired", "p.retired_at"}, {"earned", "earned_minor"}};
                q.default_sort = "popularity";
                q.default_ascending = false;
                q.tiebreak = "p.id";
                return true;
            }
            if (r.kind == "movies")
            {
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    all.columns("mv.id") + ","
                    "mv.id,mv.title,mv.genre_code AS genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,co.id AS studio_id,co.name AS studio_name,"
                    "mk.code AS market_code," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("gross_minor") "," GREENLIGHT_RESULT_COLUMN("currency_code") "," GREENLIGHT_RESULT_COLUMN("admissions") "," GREENLIGHT_RESULT_COLUMN("audience_score") ","
                    "mv.runtime_minutes,"
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
                    "(SELECT group_concat(p.name,' & ' ORDER BY mc.billing_order) FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=mv.id AND mc.role_kind='director') AS director,"
                    "(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' AND mc.billing_order=1) AS lead_actor";
                q.from =
                    "movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "JOIN genre g ON g.code=mv.genre_code " GREENLIGHT_RESULT_OF("mv.id")
                    "LEFT JOIN market mk ON mk.id=" GREENLIGHT_RESULT("market_id");
                if (r.market_id > 0) add_int_filter(q, GREENLIGHT_RESULT("market_id") "=?", r.market_id);
                if (r.entity_id > 0) add_int_filter(q, "pr.lead_company_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "? IN(mv.genre_code,mv.second_genre_code)", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"released", GREENLIGHT_RESULT("released_at")}, {"title", "mv.title COLLATE NOCASE"}, {"admissions", GREENLIGHT_RESULT("admissions")},
                           {"gross", GREENLIGHT_RESULT("gross_minor")}, {"score", GREENLIGHT_RESULT("audience_score")}, {"total", "total_minor"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mv.id";
                return true;
            }
            if (r.kind == "filmography")
            {
                if (r.entity_id <= 0) return fail(error_message, "filmography requires entity_id (person).");
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    all.columns("mv.id") + ","
                    "mv.id,mv.title,mc.role_kind,mc.billing_order," GREENLIGHT_RESULT_COLUMN("released_at") ",co.name AS studio_name," GREENLIGHT_RESULT_COLUMN("admissions") ","
                    GREENLIGHT_RESULT_COLUMN("gross_minor") "," GREENLIGHT_RESULT_COLUMN("currency_code") "," GREENLIGHT_RESULT_COLUMN("audience_score") ","
                    "COALESCE((SELECT group_concat(c.name, ', ') FROM character_appearance a JOIN story_character c ON c.id=a.character_id WHERE a.movie_id=mv.id AND a.person_id=mc.person_id),mc.character_name) AS character_name";
                q.from =
                    "movie_credit mc JOIN movie mv ON mv.id=mc.movie_id JOIN project pr ON pr.id=mv.project_id "
                    "JOIN company co ON co.id=pr.lead_company_id " GREENLIGHT_RESULT_OF("mv.id");
                add_int_filter(q, "mc.person_id=?", r.entity_id);
                q.sorts = {{"released", GREENLIGHT_RESULT("released_at")}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mc.id";
                return true;
            }
            if (r.kind == "inbox")
            {
                q.select =
                    "i.id,i.kind,i.created_at,i.title,i.body,i.read_at,i.payload_json,d.id AS decision_id,d.status AS decision_status,"
                    "d.blocking,d.options_json";
                q.from = "inbox_item i LEFT JOIN decision d ON d.inbox_item_id=i.id";
                q.where.push_back("i.company_id=" + player);
                if (r.role == "unread") q.where.push_back("i.read_at IS NULL");
                if (r.role == "pending") q.where.push_back("d.status='pending'");
                add_text_filter(q, "i.title", r.text);
                q.sorts = {{"created", "i.created_at"}};
                q.default_sort = "created";
                q.default_ascending = false;
                q.tiebreak = "i.id DESC";
                return true;
            }
            if (r.kind == "events")
            {
                q.select = "e.id,e.due_minute,e.kind,e.priority,e.sequence,CASE WHEN e.kind='media.showcase' THEN (SELECT co.name||': '||s.name FROM showcase s JOIN company co ON co.id=s.company_id "
                           "WHERE s.id=e.subject_id) WHEN e.kind='publicity.release' THEN (SELECT CASE i.kind WHEN 'poster' THEN 'Poster' WHEN 'teaser' THEN 'Teaser' WHEN 'song' THEN 'Song \"'||i.title||'\"' "
                           "WHEN 'trailer' THEN 'Trailer' ELSE 'Final trailer' END||': '||p.working_title FROM publicity_item i JOIN project p ON p.id=i.project_id WHERE i.id=e.subject_id) END AS detail";
                q.from = "scheduled_event e";
                q.where.push_back("e.state='pending'");
                q.where.push_back(visible_event(player));
                q.sorts = {{"due", "e.due_minute"}};
                q.default_sort = "due";
                q.tiebreak = "e.priority,e.sequence";
                return true;
            }
            if (r.kind == "market_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "market_history requires entity_id (market).");
                q.select = "s.at_minute AS snapshot_at,s.population,s.avg_ticket_price_minor,s.demand_index,s.inflation_bp,s.admissions_per_capita_milli," +
                           rate_text("(" + per_dollar("hco.home_market_id", "hc", "s.at_minute") + "/" + per_dollar("s.market_id", "c", "s.at_minute") + ")", "c", "hc") + " AS exchange_rate";
                q.from = "market_snapshot s JOIN market m ON m.id=s.market_id JOIN currency c ON c.code=m.currency_code " + std::string(kHomeMoney);
                add_int_filter(q, "s.market_id=?", r.entity_id);
                q.sorts = {{"at", "s.at_minute"}};
                q.default_sort = "at";
                q.tiebreak = "s.market_id";
                return true;
            }
            if (r.kind == "accounts")
            {
                q.select =
                    "a.id,a.code,a.name,a.kind,a.currency_code,"
                    "COALESCE((SELECT t.balance_minor FROM account_total t WHERE t.account_id=a.id),0) AS balance_minor";
                q.from = "account a";
                q.where.push_back("a.company_id=" + player);
                q.sorts = {{"code", "a.code"}};
                q.default_sort = "code";
                q.tiebreak = "a.id";
                return true;
            }
            // ---------------------------------------------------------------- T3 studio read models
            // Own projects show estimates (script readers, screenings), never hidden scores; rivals
            // show only what the trade press would: announced or greenlit slates.
            const std::string own_project = "pr.lead_company_id=" + player;
            if (r.kind == "projects")
            {
                q.select =
                    "pr.id,pr.working_title AS title,pr.genre_code AS genre,pr.second_genre_code AS second_genre," GREENLIGHT_GENRE_NAMES("pr", ", ") " AS genre_name,pr.stage,pl.budget_tier,"
                    "(SELECT s.planned_at IS NOT NULL FROM shoot_plan s WHERE s.project_id=pr.id) AS shoot_planned,pl.shooting_days,"
                    "pl.production_budget_minor AS budget_minor,pr.currency_code,pr.created_at,pl.greenlit_at,pl.completed_at,"
                    "pl.cancelled_at,pl.origin_kind,"
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
                    "(SELECT x.id FROM franchise_film x WHERE x.project_id=pr.id) AS film_id,"
                    "(SELECT COALESCE(bp.working_title,b.title) FROM franchise_film x JOIN franchise_film b ON b.id=x.follows_id LEFT JOIN project bp ON bp.id=b.project_id WHERE x.project_id=pr.id) AS follows_title,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.partner_id WHERE x.project_id=pr.id) AS partner_name,"
                    "(SELECT COALESCE(tp.working_title,t.title) FROM franchise_teaser z JOIN franchise_film t ON t.id=z.film_id LEFT JOIN project tp ON tp.id=t.project_id WHERE z.project_id=pr.id) AS teases_title,"
                    "(SELECT c.name FROM coproduction x JOIN company c ON c.id=x.partner_id WHERE x.project_id=pr.id) AS co_partner,(SELECT x.partner_id FROM coproduction x WHERE x.project_id=pr.id) AS co_partner_id,"
                    "(SELECT x.cost_bp FROM coproduction x WHERE x.project_id=pr.id) AS co_cost_bp,(SELECT x.income_bp FROM coproduction x WHERE x.project_id=pr.id) AS co_income_bp,(SELECT x.status FROM coproduction x WHERE x.project_id=pr.id) AS co_status,"
                    "(SELECT x.id FROM coproduction x WHERE x.project_id=pr.id) AS co_id,(SELECT c.name FROM partner_talk t JOIN company c ON c.id=t.partner_id WHERE t.project_id=pr.id AND t.status='open') AS co_talk_with,"
                    "(SELECT t.awaiting='lead' FROM partner_talk t WHERE t.project_id=pr.id AND t.status='open') AS co_talk_mine,"
                    "pl.logline,pl.revisions_requested,pl.draft_due,pl.incidents,pl.announced_at,pl.trailer_at,pl.effects_level,"
                    "(SELECT k.status FROM effects_contract k WHERE k.project_id=pr.id AND k.status<>'cancelled') AS effects_status,"
                    "EXISTS(SELECT 1 FROM effects_request x WHERE x.project_id=pr.id AND x.status='asked') AS effects_asked,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id AND ro.role_kind IN('cinematographer','composer','editor') AND (pr.stage='development' OR (pr.stage='preproduction' AND ro.role_kind IN('cinematographer','composer','editor')) OR (pr.stage='shooting' AND ro.role_kind IN('composer','editor'))) "
                    "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=ro.id AND k.status<>'terminated') AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.project_role_id=ro.id AND o.status='pending')) AS crew_open,"
                    "(SELECT count(*) FROM effects_bid b JOIN effects_request x ON x.id=b.request_id JOIN career now ON now.id=1 WHERE x.project_id=pr.id AND b.status='open' AND b.valid_until>now.current_minute) AS effects_offers,"
                    "pl.suspended_reason,pl.pending_cost_minor,"
                    "(SELECT count(*) FROM script_revision sr WHERE sr.project_id=pr.id) AS drafts,"
                    "(SELECT sr.estimate_low FROM script_revision sr WHERE sr.project_id=pr.id ORDER BY sr.revision_no DESC LIMIT 1) AS script_low,"
                    "(SELECT sr.estimate_high FROM script_revision sr WHERE sr.project_id=pr.id ORDER BY sr.revision_no DESC LIMIT 1) AS script_high,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id AND ro.dropped_at IS NULL) AS roles_total,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id AND EXISTS(SELECT 1 FROM talent_contract k "
                    " WHERE k.project_role_id=ro.id AND k.status<>'terminated')) AS roles_filled,"
                    "(SELECT count(*) FROM project_role ro WHERE ro.project_id=pr.id AND ro.required=1 AND NOT EXISTS(SELECT 1 FROM talent_contract k "
                    " WHERE k.project_role_id=ro.id AND k.status<>'terminated')) AS required_open,"
                    "(SELECT count(*) FROM talent_offer o JOIN project_role ro ON ro.id=o.project_role_id WHERE ro.project_id=pr.id AND o.status='pending') AS offers_pending,"
                    "(SELECT count(*) FROM talent_offer o JOIN project_role ro ON ro.id=o.project_role_id JOIN offer_counter n ON n.offer_id=o.id AND n.answer IS NULL WHERE ro.project_id=pr.id) AS counters_waiting,"
                    "(SELECT min(n.valid_until) FROM talent_offer o JOIN project_role ro ON ro.id=o.project_role_id JOIN offer_counter n ON n.offer_id=o.id AND n.answer IS NULL WHERE ro.project_id=pr.id) AS counter_until,"
                    "COALESCE((SELECT sum(l.credit_minor) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id JOIN account a ON a.id=l.account_id "
                    " WHERE e.business_group='project:'||pr.id AND a.code='1000'),0) AS spent_minor,"
                    "COALESCE((SELECT sum(m.remaining_minor) FROM commitment m WHERE m.project_id=pr.id AND m.status='open'),0) AS committed_minor,"
                    "(SELECT t.kind FROM production_task t WHERE t.project_id=pr.id AND t.state='active') AS active_task,"
                    "(SELECT t.planned_end FROM production_task t WHERE t.project_id=pr.id AND t.state='active') AS stage_ends_at,"
                    "(SELECT s.awareness FROM audience_snapshot s JOIN company co ON co.id=pr.lead_company_id WHERE s.project_id=pr.id "
                    " AND s.market_id=co.home_market_id ORDER BY s.id DESC LIMIT 1) AS awareness,"
                    "(SELECT s.anticipation FROM audience_snapshot s JOIN company co ON co.id=pr.lead_company_id WHERE s.project_id=pr.id "
                    " AND s.market_id=co.home_market_id ORDER BY s.id DESC LIMIT 1) AS anticipation,"
                    "(SELECT mv.id FROM movie mv WHERE mv.project_id=pr.id) AS movie_id,"
                    // A delay moves the end of the stage that is running; the stages after it keep their length.
                    "CASE WHEN pr.stage IN('preproduction','shooting','postproduction') THEN (SELECT max(CASE WHEN t.state='active' THEN t.planned_end END)+COALESCE(sum(CASE WHEN t.state='planned' THEN t.planned_end-t.planned_start END),0) "
                    "FROM production_task t WHERE t.project_id=pr.id) END AS finishes_at," +
                    opening("release_at") + " AS opens_at," + opening("id") + " AS opens_run_id," + opening("kind") + " AS opens_kind," + opening("booking_opens_at") + " AS opens_booking_at,"
                    "(SELECT count(*) FROM release_market m WHERE m.run_id=" + opening("id") + " AND m.status<>'cancelled') AS opens_countries," +
                    platform_premiere("g.starts_at") + " AS streams_at," + platform_premiere("(SELECT c.name FROM company c WHERE c.id=g.grantee_id)") + " AS streams_on,"
                    "(SELECT sc.estimate_low FROM screening_report sc JOIN movie mv ON mv.id=sc.movie_id WHERE mv.project_id=pr.id) AS screening_low,"
                    "(SELECT sc.estimate_high FROM screening_report sc JOIN movie mv ON mv.id=sc.movie_id WHERE mv.project_id=pr.id) AS screening_high";
                q.from = "project pr JOIN project_plan pl ON pl.project_id=pr.id JOIN genre g ON g.code=pr.genre_code";
                q.where.push_back(own_project);
                if (r.role == "active") q.where.push_back("pr.stage IN('development','preproduction','shooting','postproduction','suspended')");
                else if (r.role == "unopened") q.where.push_back("(pr.stage IN('development','preproduction','shooting','postproduction','suspended','release_ready') OR (pr.stage='catalogue' AND EXISTS(SELECT 1 FROM release_run o WHERE o.project_id=pr.id AND o.status IN('planned','booking'))))");
                else if (r.role == "finished") q.where.push_back("pr.stage IN('release_ready','released','catalogue')");
                else if (!r.role.empty()) add_text_param_filter(q, "pr.stage=?", r.role);
                if (r.entity_id > 0) add_int_filter(q, "pr.id=?", r.entity_id);
                add_text_filter(q, "pr.working_title", r.text);
                q.sorts = {{"created", "pr.created_at"}, {"title", "pr.working_title COLLATE NOCASE"}, {"stage", "pr.stage"},
                           {"budget", "pl.production_budget_minor"}};
                q.default_sort = "created";
                q.default_ascending = false;
                q.tiebreak = "pr.id DESC";
                return true;
            }
            if (r.kind == "industry_projects")
            {
                q.select =
                    "pr.id,pr.working_title AS title," GREENLIGHT_GENRE_NAMES("pr", ", ") " AS genre_name,pr.genre_code AS genre,co.id AS studio_id,co.name AS studio_name,pr.stage,pl.budget_tier,"
                    "pl.greenlit_at,pl.announced_at,pl.completed_at,(SELECT mv.id FROM movie mv WHERE mv.project_id=pr.id) AS movie_id," + opening("release_at") + " AS opens_at," +
                    platform_premiere("g.starts_at") + " AS streams_at,"
                    "(SELECT c.name FROM coproduction x JOIN company c ON c.id=x.partner_id WHERE x.project_id=pr.id) AS co_partner,(SELECT x.partner_id FROM coproduction x WHERE x.project_id=pr.id) AS co_partner_id,"
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation," + director_of("pr.id") + " AS director," + lead_of("pr.id") + " AS lead_actor";
                q.from = "project pr JOIN project_plan pl ON pl.project_id=pr.id JOIN company co ON co.id=pr.lead_company_id "
                         "JOIN genre g ON g.code=pr.genre_code";
                q.count_from = "project pr JOIN project_plan pl ON pl.project_id=pr.id";
                q.where.push_back("pr.lead_company_id<>" + player);
                q.where.push_back("(pl.announced_at IS NOT NULL OR pl.greenlit_at IS NOT NULL)");
                q.where.push_back("pr.stage<>'cancelled'");
                if (r.entity_id > 0) add_int_filter(q, "pr.lead_company_id=?", r.entity_id);
                // "undated": finished, or nearly, and nobody has said when or where it opens.
                if (r.role == "undated") q.where.push_back("pr.stage IN('postproduction','release_ready') AND " + opening("id") + " IS NULL AND " + platform_premiere("g.id") + " IS NULL");
                else if (!r.role.empty()) add_text_param_filter(q, "pr.stage=?", r.role);
                add_text_filter(q, "pr.working_title", r.text);
                q.sorts = {{"greenlit", "pl.greenlit_at"}, {"title", "pr.working_title COLLATE NOCASE"}, {"studio", "co.name COLLATE NOCASE"},
                           {"stage", "pr.stage"}};
                q.default_sort = "greenlit";
                q.default_ascending = false;
                q.tiebreak = "pr.id DESC";
                return true;
            }
            if (r.kind == "project_roles")
            {
                q.select =
                    "ro.id,ro.project_id,ro.role_kind,ro.billing_order,ro.required,ro.part_gender,"
                    "k.id AS contract_id,k.person_id,(SELECT p.name FROM person p WHERE p.id=k.person_id) AS person_name,k.fee_minor,k.status AS contract_status,"
                    "o.id AS offer_id,o.person_id AS offer_person_id,(SELECT p.name FROM person p WHERE p.id=o.person_id) AS offer_person_name,"
                    "s.share_bp,s.share_from,s.paid_minor AS share_paid_minor,o.share_bp AS offer_share_bp,o.share_from AS offer_share_from,"
                    "n.round AS counter_round,n.fee_minor AS counter_fee_minor,n.share_bp AS counter_share_bp,n.share_from AS counter_share_from,n.takes_offer,n.valid_until AS counter_until,"
                    "o.fee_minor AS offer_fee_minor,o.created_at AS offered_at,ch.character_id,COALESCE(sc.name,ro.character_name) AS character_name,(pr.stage='development' OR (pr.stage='preproduction' AND ro.role_kind IN('cinematographer','composer','editor')) OR (pr.stage='shooting' AND ro.role_kind IN('composer','editor'))) AS can_fill," +
                    last_performer("ch.character_id", "a.person_id", "AND mv.project_id<>ro.project_id") + " AS performer_id," +
                    last_performer("ch.character_id", "p.name", "AND mv.project_id<>ro.project_id") + " AS performer_name";
                q.from = "project_role ro JOIN project pr ON pr.id=ro.project_id "
                         "LEFT JOIN talent_contract k ON k.project_role_id=ro.id AND k.status<>'terminated' "
                         "LEFT JOIN talent_offer o ON o.project_role_id=ro.id AND o.status='pending' "
                         "LEFT JOIN film_share s ON s.contract_id=k.id LEFT JOIN offer_counter n ON n.offer_id=o.id AND n.answer IS NULL "
                         "LEFT JOIN project_character ch ON ch.project_role_id=ro.id LEFT JOIN story_character sc ON sc.id=ch.character_id";
                q.where.push_back(own_project);
                q.where.push_back("ro.dropped_at IS NULL");
                add_int_filter(q, "ro.project_id=?", r.entity_id);
                q.sorts = {{"role", "(CASE ro.role_kind WHEN 'director' THEN 100 WHEN 'writer' THEN 200 WHEN 'lead_actor' THEN 300 WHEN 'supporting_actor' THEN 400 WHEN 'cinematographer' THEN 500 WHEN 'composer' THEN 600 ELSE 700 END+ro.billing_order)"}};
                q.default_sort = "role";
                q.tiebreak = "ro.id";
                return true;
            }
            // ---------------------------------------------------------------- T6.10 visual effects
            if (r.kind == "effects_bids")
            {
                if (r.entity_id <= 0) return fail(error_message, "effects_bids requires entity_id (project).");
                q.select =
                    "b.id,x.project_id,x.level,x.asked_at,b.made_at,b.house_id,c.name AS house_name,EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=b.house_id AND o.ended_at IS NULL AND o.owner_id=" + player + ") AS house_mine,mk.code AS market_code,mk.name AS market_name,c.reputation,b.price_minor,b.first_price_minor,b.currency_code,"
                    "b.work_days,b.valid_until,b.asked_minor,b.reply,b.status,(b.status='open' AND b.valid_until>now.current_minute) AS stands,"
                    "(SELECT count(*) FROM effects_contract k WHERE k.house_id=b.house_id AND k.status='delivered') AS films,"
                    "(SELECT count(*) FROM effects_contract k WHERE k.house_id=b.house_id AND k.status='delivered' AND k.late_days>0) AS late_films";
                q.from = "effects_bid b JOIN effects_request x ON x.id=b.request_id JOIN project pr ON pr.id=x.project_id JOIN company c ON c.id=b.house_id JOIN market mk ON mk.id=c.home_market_id JOIN career now ON now.id=1";
                q.where.push_back(own_project);
                add_int_filter(q, "x.project_id=?", r.entity_id);
                q.where.push_back("x.id=(SELECT max(y.id) FROM effects_request y WHERE y.project_id=x.project_id)");
                q.sorts = {{"price", "b.price_minor"}, {"reputation", "c.reputation"}, {"days", "b.work_days"}};
                q.default_sort = "price";
                q.tiebreak = "b.id";
                return true;
            }
            if (r.kind == "business_months")
            {
                // The statements of a company, only for the studio that owns or owned it.
                if (r.entity_id <= 0) return fail(error_message, "business_months requires entity_id (ownership).");
                q.select =
                    "m.until_minute AS until_at,c.operating_currency AS local_currency,o.currency_code,m.size,m.work_minor,m.own_minor,m.extra_minor,m.fixed_minor,m.running_minor,m.work_minor+m.extra_minor-m.fixed_minor-m.running_minor AS profit_minor,"
                    "m.sent_minor,m.covered_minor,m.profit_home_minor,m.sent_home_minor,m.covered_home_minor";
                q.from = "business_month m JOIN ownership o ON o.id=m.ownership_id JOIN company c ON c.id=o.company_id";
                q.where.push_back("o.owner_id=" + player);
                add_int_filter(q, "m.ownership_id=?", r.entity_id);
                q.sorts = {{"month", "m.until_minute"}, {"profit", "profit_minor"}};
                q.default_sort = "month";
                q.default_ascending = false;
                q.tiebreak = "m.until_minute";
                return true;
            }
            if (r.kind == "effects_contracts")
            {
                q.select =
                    "k.id,k.project_id,pr.working_title AS project_title,k.house_id,c.name AS house_name,k.level,k.price_minor,k.currency_code,k.work_days,k.signed_at,k.status,k.started_at,k.due_at,k.late_days,k.ended_at,"
                    "k.penalty_minor,k.paid_minor";
                q.from = "effects_contract k JOIN project pr ON pr.id=k.project_id JOIN company c ON c.id=k.house_id";
                q.where.push_back(own_project);
                if (r.entity_id > 0) add_int_filter(q, "k.project_id=?", r.entity_id);
                q.sorts = {{"signed", "k.signed_at"}, {"price", "k.price_minor"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T6.11 posters, teasers, songs and trailers
            if (r.kind == "publicity")
            {
                // What was shown of a film; plans only of the player's own. With `person`: the songs somebody wrote.
                if (r.entity_id <= 0) return fail(error_message, "publicity requires entity_id (project, or with role 'movie' or 'person' one of those).");
                q.select =
                    "i.id,i.project_id,COALESCE(mv.title,pr.working_title) AS film_title,mv.id AS movie_id,co.name AS studio_name,i.kind,i.number,i.title,i.person_id,pe.name AS person_name,i.status,i.release_at,i.moved_days,"
                    "CASE WHEN " + own_project + " THEN i.cost_minor END AS cost_minor,i.currency_code,CASE WHEN " + own_project + " THEN i.reaction END AS reaction,"
                    "CASE WHEN " + own_project + " THEN i.attention_bp END AS attention_bp,CASE WHEN " + own_project + " THEN i.awareness_gain END AS awareness_gain,"
                    "CASE WHEN " + own_project + " THEN i.anticipation_gain END AS anticipation_gain,i.listeners,i.note,"
                    "CASE WHEN i.reaction>=7500 THEN 'loved' WHEN i.reaction>=6000 THEN 'liked' WHEN i.reaction>=4500 THEN 'noticed' WHEN i.reaction>=3000 THEN 'ignored' WHEN i.reaction IS NOT NULL THEN 'mocked' END AS reception,"
                    "(SELECT rp.working_title FROM publicity_item ri JOIN project rp ON rp.id=ri.project_id WHERE ri.id=i.rival_item_id) AS rival_title";
                q.from = "publicity_item i JOIN project pr ON pr.id=i.project_id JOIN company co ON co.id=i.company_id LEFT JOIN movie mv ON mv.project_id=pr.id LEFT JOIN person pe ON pe.id=i.person_id";
                q.where.push_back("(i.status='released' OR " + own_project + ")");
                if (r.role == "person")
                {
                    add_int_filter(q, "i.person_id=?", r.entity_id);
                    q.where.push_back("i.kind='song' AND i.status='released'");
                }
                else if (r.role == "movie")
                {
                    add_int_filter(q, "mv.id=?", r.entity_id);
                    q.where.push_back("i.status='released'");
                }
                else add_int_filter(q, "i.project_id=?", r.entity_id);
                q.sorts = {{"day", "i.release_at"}, {"listeners", "i.listeners"}};
                q.default_sort = "day";
                q.tiebreak = "i.id";
                return true;
            }
            if (r.kind == "effects_films")
            {
                // The past work of a company: films anybody can see, and the player's own.
                if (r.entity_id <= 0) return fail(error_message, "effects_films requires entity_id (company).");
                q.select =
                    "mv.id,mv.title," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,k.level,co.id AS studio_id,co.name AS studio_name,k.late_days,k.ended_at AS delivered_at," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score") "," GREENLIGHT_RESULT_COLUMN("admissions") ","
                    "EXISTS(SELECT 1 FROM award_result ar JOIN award_category ac ON ac.id=ar.category_id AND ac.code='best_effects' JOIN award_nomination an ON an.id=ar.nomination_id WHERE an.movie_id=mv.id) AS awarded";
                q.from = "effects_contract k JOIN project pr ON pr.id=k.project_id JOIN movie mv ON mv.project_id=pr.id JOIN genre g ON g.code=mv.genre_code JOIN company co ON co.id=pr.lead_company_id "
                         GREENLIGHT_RESULT_OF("mv.id");
                q.where.push_back("k.status='delivered' AND (COALESCE(fr.movie_id,hi.movie_id) IS NOT NULL OR " + own_project + ")");
                add_int_filter(q, "k.house_id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"released", GREENLIGHT_RESULT("released_at")}, {"title", "mv.title COLLATE NOCASE"}, {"score", GREENLIGHT_RESULT("audience_score")}, {"level", "k.level"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            if (r.kind == "offers")
            {
                q.select =
                    "o.id,ro.project_id,pr.working_title AS project_title,ro.role_kind,ro.billing_order,o.person_id,p.name AS person_name,"
                    "o.fee_minor,o.currency_code,o.status,o.created_at,o.responded_at,o.response_reason,o.share_bp,o.share_from,o.round,"
                    "(SELECT count(*) FROM offer_counter n WHERE n.offer_id=o.id AND n.answer IS NULL) AS counter_waiting";
                q.from = "talent_offer o JOIN project_role ro ON ro.id=o.project_role_id JOIN project pr ON pr.id=ro.project_id "
                         "JOIN person p ON p.id=o.person_id";
                q.where.push_back("o.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ro.project_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "o.status=?", r.role);
                q.sorts = {{"created", "o.created_at"}};
                q.default_sort = "created";
                q.default_ascending = false;
                q.tiebreak = "o.id DESC";
                return true;
            }
            if (r.kind == "film_shares")
            {
                // T7.7: who gets a part of what the player's films earn in cinemas.
                q.select =
                    "s.contract_id AS id,s.project_id,COALESCE((SELECT mv.title FROM movie mv WHERE mv.project_id=s.project_id),pr.working_title) AS project_title,ro.role_kind,s.person_id,p.name AS person_name,"
                    "s.share_bp,s.share_from,s.currency_code,s.earned_minor,s.paid_minor,s.earned_minor-s.paid_minor AS owed_minor,s.first_paid_at,pr.stage,"
                    "CASE WHEN s.share_bp%100=0 THEN (s.share_bp/100)||'%' ELSE printf('%.1f%%',s.share_bp/100.0) END||CASE s.share_from WHEN 'first_day' THEN ' from the first day' ELSE ' after costs' END AS share_text";
                q.from = "film_share s JOIN talent_contract k ON k.id=s.contract_id AND k.status<>'terminated' JOIN project pr ON pr.id=s.project_id JOIN project_role ro ON ro.id=k.project_role_id "
                         "JOIN person p ON p.id=s.person_id";
                q.where.push_back("s.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "s.project_id=?", r.entity_id);
                q.sorts = {{"signed", "s.contract_id"}, {"film", "project_title COLLATE NOCASE"}, {"share", "s.share_bp"}, {"paid", "s.paid_minor"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "s.contract_id DESC";
                return true;
            }
            if (r.kind == "contracts")
            {
                q.select =
                    "k.id,k.project_id,pr.working_title AS project_title,ro.role_kind,ro.billing_order,k.person_id,p.name AS person_name,"
                    "k.fee_minor,k.currency_code,k.signed_at,k.status,k.ended_at,"
                    "COALESCE((SELECT sum(amount_minor) FROM payment_obligation ob WHERE ob.contract_id=k.id AND ob.status='paid'),0) AS paid_minor,"
                    "COALESCE((SELECT sum(amount_minor) FROM payment_obligation ob WHERE ob.contract_id=k.id AND ob.status='due'),0) AS due_minor,"
                    "rr.starts_at AS reserved_from,rr.ends_at AS reserved_until,rr.exclusive";
                q.from = "talent_contract k JOIN project pr ON pr.id=k.project_id JOIN project_role ro ON ro.id=k.project_role_id "
                         "JOIN person p ON p.id=k.person_id LEFT JOIN resource_reservation rr ON rr.contract_id=k.id";
                q.where.push_back("k.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "k.project_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "k.status=?", r.role);
                q.sorts = {{"signed", "k.signed_at"}, {"fee", "k.fee_minor"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "tasks")
            {
                q.select = "t.id,t.project_id,t.kind,t.state,t.planned_start,t.planned_end,t.actual_start,t.actual_end,t.budget_minor,t.spent_minor,t.delay_days";
                q.from = "production_task t JOIN project pr ON pr.id=t.project_id";
                q.where.push_back(own_project);
                add_int_filter(q, "t.project_id=?", r.entity_id);
                q.sorts = {{"start", "t.planned_start"}};
                q.default_sort = "start";
                q.tiebreak = "t.id";
                return true;
            }
            if (r.kind == "spend")
            {
                q.select =
                    "e.id,e.at_minute,e.at_minute AS posted_at,e.memo,e.business_group,e.source_key,e.currency_code,"
                    "(SELECT sum(l.debit_minor) FROM journal_line l WHERE l.entry_id=e.id) AS amount_minor,"
                    "(SELECT a.name FROM journal_line l JOIN account a ON a.id=l.account_id WHERE l.entry_id=e.id AND l.debit_minor>0 LIMIT 1) AS account_name";
                q.from = "journal_entry e";
                q.where.push_back("e.company_id=" + player);
                q.where.push_back("e.state='posted'");
                if (r.entity_id > 0)
                {
                    add_text_param_filter(q, "e.business_group=?", "project:" + std::to_string(r.entity_id));
                }
                q.sorts = {{"at", "e.at_minute"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "e.id DESC";
                return true;
            }
            if (r.kind == "pitches")
            {
                q.select =
                    "pi.id,pi.title,pi.genre_code AS genre," GREENLIGHT_GENRE_NAMES("pi", ", ") " AS genre_name,pi.logline,pi.budget_tier,pi.status,pi.attempt,pi.proposed_at,"
                    "pi.proposed_at+43200 AS open_until,pi.responded_at,pi.project_id,pi.director_person_id,d.name AS director_name,"
                    "pi.writer_person_id,w.name AS writer_name";
                q.from = "project_pitch pi JOIN genre g ON g.code=pi.genre_code JOIN person d ON d.id=pi.director_person_id "
                         "LEFT JOIN person w ON w.id=pi.writer_person_id";
                q.where.push_back("pi.to_company_id=" + player);
                if (!r.role.empty()) add_text_param_filter(q, "pi.status=?", r.role);
                q.sorts = {{"proposed", "pi.proposed_at"}};
                q.default_sort = "proposed";
                q.default_ascending = false;
                q.tiebreak = "pi.id DESC";
                return true;
            }
            if (r.kind == "campaigns")
            {
                q.select =
                    "ca.id,ca.project_id,ca.kind,ca.market_id,mk.code AS market_code,mk.name AS market_name,ca.budget_minor,ca.spent_minor,"
                    "ca.currency_code,ca.weeks,ca.weeks_run,ca.started_at,ca.ends_at,ca.status,"
                    "(SELECT s.awareness FROM audience_snapshot s WHERE s.project_id=ca.project_id AND s.market_id=ca.market_id ORDER BY s.id DESC LIMIT 1) AS awareness,"
                    "(SELECT s.anticipation FROM audience_snapshot s WHERE s.project_id=ca.project_id AND s.market_id=ca.market_id ORDER BY s.id DESC LIMIT 1) AS anticipation";
                q.from = "campaign ca JOIN market mk ON mk.id=ca.market_id";
                q.where.push_back("ca.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ca.project_id=?", r.entity_id);
                q.sorts = {{"started", "ca.started_at"}};
                q.default_sort = "started";
                q.default_ascending = false;
                q.tiebreak = "ca.id DESC";
                return true;
            }
            if (r.kind == "scripts")
            {
                q.select = "sr.id,sr.project_id,sr.revision_no,sr.writer_person_id,p.name AS writer_name,sr.delivered_at,sr.estimate_low,sr.estimate_high";
                q.from = "script_revision sr JOIN project pr ON pr.id=sr.project_id JOIN person p ON p.id=sr.writer_person_id";
                q.where.push_back(own_project);
                add_int_filter(q, "sr.project_id=?", r.entity_id);
                q.sorts = {{"revision", "sr.revision_no"}};
                q.default_sort = "revision";
                q.tiebreak = "sr.id";
                return true;
            }
            if (r.kind == "auditions")
            {
                q.select =
                    "au.id,au.project_role_id,ro.project_id,ro.role_kind,ro.billing_order,au.person_id,p.name AS person_name,au.held_at,"
                    "au.estimate_low,au.estimate_high,au.cost_minor,au.saw_acting,au.saw_presence,au.saw_kind";
                q.from = "audition au JOIN project_role ro ON ro.id=au.project_role_id JOIN person p ON p.id=au.person_id";
                q.where.push_back("au.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ro.project_id=?", r.entity_id);
                q.sorts = {{"held", "au.held_at"}};
                q.default_sort = "held";
                q.default_ascending = false;
                q.tiebreak = "au.id DESC";
                return true;
            }
            if (r.kind == "incidents")
            {
                q.select = "pi.id,pi.project_id,t.kind AS stage,pi.occurred_at,pi.kind,pi.delay_days,pi.cost_minor,pi.currency_code,pi.description";
                q.from = "production_incident pi JOIN production_task t ON t.id=pi.task_id JOIN project pr ON pr.id=pi.project_id";
                q.where.push_back(own_project);
                if (r.entity_id > 0) add_int_filter(q, "pi.project_id=?", r.entity_id);
                q.sorts = {{"at", "pi.occurred_at"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "pi.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T4 release and box office read models
            // Box office (tickets, admissions, grosses, screens, audience scores) is public, as the trade
            // press reports it. Producer receipts, costs, verdicts, audience-interest estimates, terms and
            // settlements are shown for the player's own releases only. Hidden quality never appears.
            const std::string own_run = "r.producer_id=" + player;
            const std::string now = "(SELECT current_minute FROM career WHERE id=1)";
            if (r.kind == "releases")
            {
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    all.of_run("r.id", "total") + " AS total_minor," + all.of_run("r.id", "cents") + " AS total_cents," + all.of_run("r.id", "home") + " AS total_home_minor," + all.currency() + " AS total_currency,"
                    "r.id,r.project_id,r.movie_id,mv.title," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,r.producer_id,co.name AS producer_name,(" + own_run + ") AS is_mine,"
                    "r.kind AS run_kind,(SELECT x.name FROM marathon x WHERE x.id=r.marathon_id) AS marathon_name,r.status,r.release_at,r.booking_opens_at,r.planned_at,r.ended_at,co.operating_currency AS producer_currency,"
                    "(SELECT count(*) FROM release_market m WHERE m.run_id=r.id) AS markets,"
                    "(SELECT COALESCE(sum(m.admissions_total),0) FROM release_market m WHERE m.run_id=r.id) AS admissions,"
                    "CASE WHEN " + own_run + " THEN r.producer_receipts_minor END AS receipts_minor,"
                    "CASE WHEN " + own_run + " THEN r.costs_minor END AS costs_minor,"
                    "CASE WHEN " + own_run + " THEN r.verdict END AS verdict,"
                    // A film that fills its halls while nobody has asked the cinemas for more shows.
                    "CASE WHEN " + own_run + " THEN r.seats_short_at IS NOT NULL AND r.status IN('booking','playing') AND NOT EXISTS(SELECT 1 FROM extra_show_request e WHERE e.run_id=r.id) END AS seats_short";
                q.from = "release_run r JOIN movie mv ON mv.id=r.movie_id JOIN genre g ON g.code=mv.genre_code JOIN company co ON co.id=r.producer_id";
                if (r.role == "mine") q.where.push_back(own_run);
                else if (r.role == "active") q.where.push_back("r.status IN('planned','booking','playing')");
                else if (r.role == "mine_active") q.where.push_back(own_run + " AND r.status IN('planned','booking','playing')");
                else if (!r.role.empty()) add_text_param_filter(q, "r.status=?", r.role);
                if (r.entity_id > 0) add_int_filter(q, "r.project_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM release_market m WHERE m.run_id=r.id AND m.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"release", "r.release_at"}, {"admissions", "admissions"}, {"title", "mv.title COLLATE NOCASE"}, {"total", "total_minor"}};
                q.default_sort = "release";
                q.default_ascending = false;
                q.tiebreak = "r.id DESC";
                return true;
            }
            if (r.kind == "release_markets")
            {
                const std::string screens_now =
                    "(SELECT COALESCE(sum(p.screens),0) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id WHERE a.run_id=rm.run_id "
                    "AND a.contract_id=rm.contract_id AND p.week_start=(SELECT max(p2.week_start) FROM programme_week p2 WHERE p2.agreement_id=p.agreement_id "
                    "AND p2.week_start<=" + now + "))";
                const std::string latest_terms = "FROM distribution_terms t WHERE t.contract_id=rm.contract_id ORDER BY t.revision DESC LIMIT 1";
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    // What it is worth at home today, so that countries can be compared.
                    "CAST(round(rm.gross_total_minor*" + all.tables.home_rate + ") AS INTEGER) AS worth_minor," + all.currency() + " AS worth_currency,"
                    "rm.run_id,rm.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,cu.symbol AS currency_symbol,cu.minor_scale,"
                    "k.distributor_id,d.name AS distributor_name,rm.status,rm.admissions_total,rm.gross_total_minor,"
                    "CASE WHEN rm.wom IS NULL THEN NULL ELSE rm.wom/100 END AS audience_score,rm.ended_at," + screens_now + " AS screens,"
                    // How people there see it: in its own language, with subtitles, or dubbed (NULL: planned before T7.13).
                    "rm.shown_in,(SELECT l.name FROM language l WHERE l.code=mk.language_code) AS market_language,"
                    "CASE WHEN " + own_run + " THEN rm.awareness END AS awareness,"
                    "CASE WHEN " + own_run + " THEN rm.anticipation END AS anticipation,"
                    "CASE WHEN " + own_run + " THEN rm.interest_bp END AS interest_bp,"
                    "CASE WHEN " + own_run + " THEN (SELECT t.exhibitor_bp " + latest_terms + ") END AS exhibitor_bp,"
                    "CASE WHEN " + own_run + " THEN (SELECT t.distributor_bp " + latest_terms + ") END AS distributor_bp,"
                    "(SELECT x.ticket_tax_bp FROM market_exhibition x WHERE x.market_id=rm.market_id) AS ticket_tax_bp";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN market mk ON mk.id=rm.market_id JOIN currency cu ON cu.code=mk.currency_code "
                         "JOIN distribution_contract k ON k.id=rm.contract_id JOIN company d ON d.id=k.distributor_id";
                if (r.entity_id > 0) add_int_filter(q, "rm.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "rm.market_id=?", r.market_id);
                q.sorts = {{"market", "mk.id"}, {"admissions", "rm.admissions_total"}, {"worth", "worth_minor"}};
                q.default_sort = "market";
                q.tiebreak = "rm.run_id";
                return true;
            }
            if (r.kind == "box_office_daily" || r.kind == "cinebook")
            {
                BookingClock clock;
                if (!read_booking_clock(conn, clock, error_message)) return false;
                // A day that is over says what it sold; one still on sale only what has been sold so far.
                const std::string sold = "CASE WHEN s.recognized_at IS NULL THEN " + seen_sold(clock) + " ELSE s.sold END";
                // An old film of a rival studio has weeks instead of days (T7.1): the same columns, `days` of them in a row.
                std::int64_t condensed = 0;
                if (r.kind == "box_office_daily" && r.entity_id > 0 &&
                    !conn.query_int64(("SELECT EXISTS(SELECT 1 FROM archived_run WHERE run_id=" + std::to_string(r.entity_id) + ");").c_str(), condensed))
                {
                    return fail(error_message, conn.last_error());
                }
                if (r.role == "all")
                {
                    // One row a day for all countries together (or the one asked for), as a film in nineteen of them has nineteen rows a day.
                    // Its money is the player's own, at the rates of the opening day: a day that is over keeps its figure.
                    if (r.entity_id <= 0) return fail(error_message, r.kind + " for all countries requires entity_id (release run).");
                    const std::string run = std::to_string(r.entity_id);
                    BookingClock opening = clock;
                    CountryTables tables;
                    if (!conn.query_int64(("SELECT COALESCE((SELECT min(release_at," + now + ") FROM release_run WHERE id=" + run + ")," + now + ");").c_str(), opening.now))
                        return fail(error_message, conn.last_error());
                    if (!read_country_tables(conn, opening, tables, error_message)) return false;
                    auto money = [&](const std::string& amount) { return "CAST(round(sum(" + amount + "*" + tables.home_rate + ")) AS INTEGER)"; };
                    q.select =
                        "d.run_id,CASE WHEN d.countries=1 THEN mk.code ELSE 'All' END AS market_code,d.countries,'" + tables.home_currency + "' AS currency_code,mv.title,d.day AS played_at,"
                        "max(1,(d.day-r.release_at)/1440+1) AS day_of_release,d.days,d.shows,d.capacity,d.sold,d.cancelled,d.capacity-d.sold AS seats_left,d.gross_minor,d.refunded_minor,d.admissions,"
                        "d.sold_out_shows,d.premium_gross_minor,CASE WHEN d.capacity>0 THEN d.sold*10000/d.capacity ELSE 0 END AS occupancy_bp";
                    const std::string rows_of = std::string("JOIN release_market rm ON rm.run_id=s.run_id AND rm.market_id=s.market_id WHERE s.run_id=") + run +
                                                (r.market_id > 0 ? " AND s.market_id=" + std::to_string(r.market_id) : "");
                    const std::string joined = " d JOIN release_run r ON r.id=d.run_id JOIN movie mv ON mv.id=r.movie_id JOIN market mk ON mk.id=d.market_id";
                    if (condensed != 0)
                        q.from = "(SELECT s.run_id,s.week_start AS day,max(s.days) AS days,count(DISTINCT s.market_id) AS countries,min(s.market_id) AS market_id,sum(s.shows) AS shows,sum(s.capacity) AS capacity,"
                                 "sum(s.sold) AS sold,sum(s.cancelled) AS cancelled," + money("s.gross_minor") + " AS gross_minor," + money("s.refunded_minor") + " AS refunded_minor,sum(s.admissions) AS admissions,"
                                 "sum(s.sold_out_shows) AS sold_out_shows," + money("CASE WHEN s.format<>'2d' THEN s.gross_minor ELSE 0 END") + " AS premium_gross_minor FROM release_week s " + rows_of +
                                 " GROUP BY s.week_start)" + joined;
                    else
                        q.from = "(SELECT s.run_id,s.day,1 AS days,count(DISTINCT s.market_id) AS countries,min(s.market_id) AS market_id,sum(s.shows) AS shows,sum(s.capacity) AS capacity,sum(" + sold + ") AS sold,"
                             "sum(s.cancelled) AS cancelled," + money("(" + sold + ")*s.price_minor") + " AS gross_minor," + money("s.refunded_minor") + " AS refunded_minor,sum(s.admissions) AS admissions,"
                             "sum(CASE WHEN s.recognized_at IS NULL THEN " + seen_sold_out(clock) + " ELSE s.sold_out_shows END) AS sold_out_shows," +
                             money("CASE WHEN s.format<>'2d' THEN (" + sold + ")*s.price_minor ELSE 0 END") + " AS premium_gross_minor FROM show_day s " + rows_of + " AND s.recognized_at IS " +
                             (r.kind == "cinebook" ? "NULL" : "NOT NULL") + " GROUP BY s.day)" + joined;
                    q.sorts = {{"day", "d.day"}};
                    q.default_sort = "day";
                    q.default_ascending = r.kind == "cinebook";
                    q.tiebreak = "d.run_id";
                    return true;
                }
                q.select =
                    "d.run_id,d.market_id,mk.code AS market_code,mk.currency_code,mv.title,d.day AS played_at,max(1,(d.day-r.release_at)/1440+1) AS day_of_release,d.days,d.shows,d.capacity,d.sold,"
                    "d.cancelled,d.capacity-d.sold AS seats_left,d.price_minor,d.gross_minor,d.refunded_minor,d.admissions,d.sold_out_shows,"
                    "d.premium_gross_minor,(d.recognized_at IS NOT NULL) AS final,CASE WHEN d.capacity>0 THEN d.sold*10000/d.capacity ELSE 0 END AS occupancy_bp";
                // One row per day: a day's formats add up, each ticket in exactly one of them.
                const std::string joined = " d JOIN release_run r ON r.id=d.run_id JOIN market mk ON mk.id=d.market_id JOIN movie mv ON mv.id=r.movie_id";
                if (condensed != 0)
                    q.from = "(SELECT s.run_id,s.market_id,s.week_start AS day,max(s.days) AS days,sum(s.shows) AS shows,sum(s.capacity) AS capacity,sum(s.sold) AS sold,sum(s.cancelled) AS cancelled,"
                             "sum(s.gross_minor)/max(1,sum(s.sold)) AS price_minor,sum(s.gross_minor) AS gross_minor,sum(s.refunded_minor) AS refunded_minor,sum(s.admissions) AS admissions,"
                             "sum(s.sold_out_shows) AS sold_out_shows,1 AS recognized_at,sum(CASE WHEN s.format<>'2d' THEN s.gross_minor ELSE 0 END) AS premium_gross_minor FROM release_week s "
                             "GROUP BY s.run_id,s.market_id,s.week_start)" + joined;
                else
                    q.from = "(SELECT s.run_id,s.market_id,s.day,1 AS days,sum(s.shows) AS shows,sum(s.capacity) AS capacity,sum(" + sold + ") AS sold,sum(s.cancelled) AS cancelled,"
                         "min(s.price_minor) AS price_minor,sum(" + sold + "*s.price_minor) AS gross_minor,sum(s.refunded_minor) AS refunded_minor,sum(s.admissions) AS admissions,"
                         "sum(CASE WHEN s.recognized_at IS NULL THEN " + seen_sold_out(clock) + " ELSE s.sold_out_shows END) AS sold_out_shows,min(s.recognized_at) AS recognized_at,"
                         "sum(CASE WHEN s.format<>'2d' THEN " + sold + "*s.price_minor ELSE 0 END) AS premium_gross_minor FROM show_day s GROUP BY s.run_id,s.market_id,s.day)" + joined;
                if (r.entity_id > 0) add_int_filter(q, "d.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "d.market_id=?", r.market_id);
                if (r.kind == "cinebook") q.where.push_back("d.recognized_at IS NULL");
                else if (r.role == "final") q.where.push_back("d.recognized_at IS NOT NULL");
                q.sorts = {{"day", "d.day"}};
                q.default_sort = "day";
                q.default_ascending = r.kind == "cinebook";
                q.tiebreak = "d.market_id";
                return true;
            }
            if (r.kind == "cinebook_hourly")
            {
                if (r.role == "all")
                {
                    // One row an hour for all countries together (or the one asked for): tickets only, as their money differs.
                    if (r.entity_id <= 0) return fail(error_message, "cinebook_hourly for all countries requires entity_id (release run).");
                    q.select = "h.run_id,h.hour_at,h.sold,h.cancelled";
                    q.from = "(SELECT run_id,hour_at,sum(sold) AS sold,sum(cancelled) AS cancelled FROM booking_hour WHERE run_id=" + std::to_string(r.entity_id) +
                             (r.market_id > 0 ? " AND market_id=" + std::to_string(r.market_id) : "") + " GROUP BY run_id,hour_at) h";
                    q.where.push_back("h.hour_at<" + now);
                    q.sorts = {{"hour", "h.hour_at"}};
                    q.default_sort = "hour";
                    q.tiebreak = "h.run_id";
                    return true;
                }
                q.select = "h.run_id,h.market_id,mk.code AS market_code,mk.currency_code,h.hour_at,h.sold,h.cancelled,h.gross_minor,h.refunded_minor";
                q.from = "(SELECT run_id,market_id,hour_at,sum(sold) AS sold,sum(cancelled) AS cancelled,sum(gross_minor) AS gross_minor,"
                         "sum(refunded_minor) AS refunded_minor FROM booking_hour GROUP BY run_id,market_id,hour_at) h JOIN market mk ON mk.id=h.market_id";
                // The daily tick books a whole day at once; CineBook reveals each hour only once it has passed.
                q.where.push_back("h.hour_at<" + now);
                if (r.entity_id > 0) add_int_filter(q, "h.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "h.market_id=?", r.market_id);
                q.sorts = {{"hour", "h.hour_at"}};
                q.default_sort = "hour";
                q.tiebreak = "h.market_id";
                return true;
            }
            // ---------------------------------------------------------------- T6.8 CineBook (ADR 0022)
            // What a ticket service shows about every film, whoever made it. Requests for extra shows are between a studio and the
            // cinemas: a chain's early and late shows are public, who asked and what was said is shown for the player's own films only.
            if (r.kind == "cinebook_films" || r.kind == "cinebook_countries")
            {
                if (!plain_code(r.format)) return fail(error_message, "Unknown screen format.");
                BookingClock clock;
                CountryTables tables;
                if (!read_booking_clock(conn, clock, error_message) || !read_country_tables(conn, clock, tables, error_message)) return false;
                const std::string rows = booking_rows(clock, tables, r.format, r.market_id, r.entity_id);
                if (r.kind == "cinebook_countries")
                {
                    if (r.entity_id <= 0) return fail(error_message, "cinebook_countries requires entity_id (release run).");
                    auto all = [](const std::string& column) { // a condensed run keeps what was cancelled in its weeks
                        return "COALESCE((SELECT sum(b." + column + ") FROM booking_day b WHERE b.run_id=x.run_id AND b.market_id=x.market_id),"
                               "(SELECT sum(w." + column + ") FROM release_week w WHERE w.run_id=x.run_id AND w.market_id=x.market_id),0)";
                    };
                    q.select = "x.run_id,x.market_id,mk.code AS market_code,mk.name AS market_name,x.status,d.name AS distributor_name,x.interested,x.sold_total,x.gross_minor,x.advance_sold,"
                               "x.advance_gross_minor,x.last_hour,x.last_day,x.ahead_sold,x.sold_out_shows,x.next_day AS next_show_at,x.next_sold,x.next_seats,"
                               "CASE WHEN x.next_seats>0 THEN x.next_sold*10000/x.next_seats END AS occupancy_bp," + all("cancelled") + " AS cancelled," +
                               all("refunded_minor") + " AS refunded_minor,mk.currency_code,CASE WHEN x.wom IS NOT NULL THEN x.wom/100 END AS audience_score";
                    q.from = rows + " x JOIN market mk ON mk.id=x.market_id JOIN distribution_contract k ON k.run_id=x.run_id AND k.market_id=x.market_id JOIN company d ON d.id=k.distributor_id";
                    q.sorts = {{"market", "x.market_id"}, {"sold", "x.sold_total"}, {"last_day", "x.last_day"}};
                    q.default_sort = "last_day";
                    q.default_ascending = false;
                    q.tiebreak = "x.market_id";
                    return true;
                }
                std::string next_milestone = "CASE WHEN f.status<>'booking' THEN NULL";
                for (std::int64_t m : rules::kBookingMilestones) next_milestone += " WHEN f.advance_sold<" + std::to_string(m) + " THEN " + std::to_string(m);
                next_milestone += " END";
                // Money of several countries is counted in the player's own.
                const std::string money = r.market_id > 0 ? "" : "*x.home_rate";
                auto sum_money = [&](const std::string& column) { return "CAST(round(sum(x." + column + money + ")) AS INTEGER) AS " + column; };
                q.select =
                    "f.run_id,r.project_id,r.movie_id,mv.title,mv.genre_code AS genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,r.producer_id AS studio_id,co.name AS studio_name,(" + own_run + ") AS is_mine,r.kind AS run_kind,"
                    "f.status,r.release_at,r.booking_opens_at,l.name AS language_name,mv.language_code,f.countries,f.country_names,f.interested,f.sold_total,f.gross_minor,f.advance_sold,"
                    "f.advance_gross_minor,f.last_hour,f.last_day,f.ahead_sold,f.sold_out_shows,f.next_day AS next_show_at,CASE WHEN f.next_seats>0 THEN f.next_sold*10000/f.next_seats END AS occupancy_bp,"
                    "f.audience_score," + std::string(r.market_id > 0 ? "(SELECT x.currency_code FROM market x WHERE x.id=" + std::to_string(r.market_id) + ")" : "'" + tables.home_currency + "'") + " AS currency_code,"
                    "(SELECT group_concat(sf.name, ', ' ORDER BY sf.position) FROM screen_format sf WHERE sf.kind='premium' AND EXISTS(SELECT 1 FROM movie_version v WHERE v.movie_id=r.movie_id "
                    "AND v.format=sf.code AND v.state='approved')) AS formats,(SELECT max(m.tickets) FROM booking_milestone m WHERE m.run_id=f.run_id) AS milestone," + next_milestone + " AS next_milestone";
                // A film can already play in one country while the next one still ends its run: it counts as what it is where it has got furthest.
                q.from = "(SELECT x.run_id,count(*) AS countries,group_concat(nm.name, ', ' ORDER BY nm.name) AS country_names,CASE WHEN max(x.status='playing') THEN 'playing' WHEN max(x.status='booking') THEN 'booking' ELSE 'planned' END "
                         "AS status,sum(x.interested) AS interested,sum(x.sold_total) AS sold_total," + sum_money("gross_minor") + ",sum(x.advance_sold) AS advance_sold," + sum_money("advance_gross_minor") +
                         ",sum(x.last_hour) AS last_hour,sum(x.last_day) AS last_day,sum(x.ahead_sold) AS ahead_sold,sum(x.sold_out_shows) AS sold_out_shows,min(x.next_day) AS next_day,"
                         "sum(x.next_sold) AS next_sold,sum(x.next_seats) AS next_seats,CASE WHEN count(x.wom)>0 THEN sum(x.wom*x.sold_total)/max(1,sum(CASE WHEN x.wom IS NOT NULL THEN x.sold_total END))/100 END "
                         "AS audience_score FROM " + rows + " x JOIN market nm ON nm.id=x.market_id GROUP BY x.run_id) f JOIN release_run r ON r.id=f.run_id JOIN movie mv ON mv.id=r.movie_id "
                         "JOIN genre g ON g.code=mv.genre_code JOIN company co ON co.id=r.producer_id JOIN language l ON l.code=mv.language_code";
                if (r.role == "mine") q.where.push_back(own_run);
                else if (r.role == "on_sale") q.where.push_back("f.status IN('booking','playing')");
                else if (!r.role.empty()) add_text_param_filter(q, "f.status=?", r.role);
                if (!r.language.empty()) add_text_param_filter(q, "mv.language_code=?", r.language);
                if (!r.format.empty())
                {
                    add_text_param_filter(q, "EXISTS(SELECT 1 FROM movie_version v WHERE v.movie_id=r.movie_id AND v.state='approved' AND v.format=?)", r.format);
                }
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"last_day", "f.last_day"},   {"last_hour", "f.last_hour"}, {"interested", "f.interested"},  {"advance", "f.advance_sold"},
                           {"sold", "f.sold_total"},      {"ahead", "f.ahead_sold"},    {"occupancy", "occupancy_bp"}, {"sold_out", "f.sold_out_shows"},
                           {"gross", "f.gross_minor"},    {"release", "r.release_at"},  {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "last_day";
                q.default_ascending = false;
                q.tiebreak = "f.interested DESC,r.release_at,f.run_id";
                return true;
            }
            if (r.kind == "cinebook_days")
            {
                // Every day on sale, format by format: seats, what is left, and how full the day will be at this pace.
                BookingClock clock;
                if (!read_booking_clock(conn, clock, error_message)) return false;
                if (!plain_code(r.format)) return fail(error_message, "Unknown screen format.");
                const std::string today = std::to_string(clock.today), sold = seen_sold(clock);
                // Share of a day's tickets that is sold by this hour, so many days ahead.
                std::string pace = "CASE (s.day-" + today + ")/1440";
                for (std::int64_t k = 0; k <= rules::kBookingWindowDays; ++k)
                {
                    const std::int64_t by_today = rules::kCumulativeAdvanceBp[k], by_yesterday = k < rules::kBookingWindowDays ? rules::kCumulativeAdvanceBp[k + 1] : 0;
                    pace += " WHEN " + std::to_string(k) + " THEN " + std::to_string(std::max<std::int64_t>(1, by_today - (by_today - by_yesterday) * clock.hidden_bp / 10'000));
                }
                pace += " END";
                q.select = "s.run_id,s.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,s.day AS played_at,s.format,sf.name AS format_name,sf.position,s.shows,s.extra_shows,"
                           // Of the extra shows, those before the first ordinary one; the others start after midnight.
                           "CASE WHEN s.extra_shows=0 THEN 0 ELSE COALESCE((SELECT sum(min(x.halls,p.screens)) FROM exhibition_agreement a JOIN extra_show x ON x.agreement_id=a.id AND x.day=s.day AND x.format=s.format "
                           "JOIN programme_week p ON p.agreement_id=a.id AND p.format=x.format AND p.week_start=(SELECT max(w.week_start) FROM programme_week w WHERE w.agreement_id=a.id AND w.week_start<=x.day) "
                           "WHERE a.run_id=s.run_id AND a.contract_id=s.contract_id),0) END AS early_shows,s.capacity,s.extra_seats," + sold +
                           " AS sold,s.capacity-" + sold + " AS seats_left,s.price_minor," + sold + "*s.price_minor AS gross_minor," + seen_sold_out(clock) + " AS sold_out_shows,"
                           "CASE WHEN s.capacity>0 THEN " + sold + "*10000/s.capacity ELSE 0 END AS occupancy_bp,CASE WHEN s.capacity>0 THEN min(30000," + sold + "*10000/" + pace + "*10000/s.capacity) ELSE 0 END AS course_bp,"
                           "CASE WHEN s.shows>0 THEN s.capacity/s.shows ELSE 0 END AS hall_seats,COALESCE((SELECT p.shows_per_day/p.screens FROM exhibition_agreement a JOIN programme_week p ON p.agreement_id=a.id "
                           "WHERE a.run_id=s.run_id AND a.contract_id=s.contract_id AND p.format=s.format AND p.screens>0 LIMIT 1)," + std::to_string(rules::kSlotsPerScreen) + ") AS shows_a_hall,"
                           "(SELECT v.runtime_minutes FROM release_run r JOIN movie_version v ON v.id=r.version_id WHERE r.id=s.run_id) AS runtime_minutes";
                q.from = "show_day s JOIN market mk ON mk.id=s.market_id JOIN screen_format sf ON sf.code=s.format";
                q.where.push_back("s.recognized_at IS NULL AND s.day BETWEEN " + today + " AND " + std::to_string(clock.today + rules::kBookingWindowDays * core::calendar::kCalMinutesPerDay));
                if (r.entity_id <= 0) return fail(error_message, "cinebook_days requires entity_id (release run).");
                add_int_filter(q, "s.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "s.market_id=?", r.market_id);
                if (!r.format.empty()) add_text_param_filter(q, "s.format=?", r.format);
                q.sorts = {{"day", "s.day"}, {"occupancy", "occupancy_bp"}, {"course", "course_bp"}};
                q.default_sort = "day";
                q.tiebreak = "s.market_id,sf.position";
                return true;
            }
            if (r.kind == "cinebook_chains")
            {
                if (r.entity_id <= 0) return fail(error_message, "cinebook_chains requires entity_id (release run).");
                BookingClock clock;
                if (!read_booking_clock(conn, clock, error_message)) return false;
                const std::string today = std::to_string(clock.today);
                const std::string week = "p.week_start=(SELECT max(w.week_start) FROM programme_week w WHERE w.agreement_id=a.id AND w.week_start<=max(" + today + ",r.release_at))";
                const std::string answer = "FROM extra_show_answer x JOIN extra_show_request e ON e.id=x.request_id WHERE e.run_id=a.run_id AND e.market_id=ci.market_id AND x.circuit_id=a.circuit_id ORDER BY e.id DESC LIMIT 1";
                q.select = "a.id AS agreement_id,a.run_id,ci.id AS circuit_id,ci.name AS circuit_name,mk.id AS market_id,mk.code AS market_code,ci.screens AS circuit_screens,"
                           "(SELECT sum(p.screens) FROM programme_week p WHERE p.agreement_id=a.id AND " + week + ") AS screens,"
                           "(SELECT sum(p.shows_per_day) FROM programme_week p WHERE p.agreement_id=a.id AND " + week + ") AS shows_per_day,"
                           "COALESCE((SELECT sum(min(x.halls,p.screens)*x.per_hall) FROM extra_show x JOIN programme_week p ON p.agreement_id=x.agreement_id AND p.format=x.format "
                           "AND p.week_start=(SELECT max(w.week_start) FROM programme_week w WHERE w.agreement_id=a.id AND w.week_start<=x.day) WHERE x.agreement_id=a.id AND x.day>=" + today + "),0) AS extra_shows,"
                           "CASE WHEN " + own_run + " THEN (SELECT x.answer " + answer + ") END AS answer,CASE WHEN " + own_run + " THEN (SELECT e.answered_at " + answer + ") END AS answered_at";
                q.from = "exhibition_agreement a JOIN release_run r ON r.id=a.run_id JOIN cinema_circuit ci ON ci.id=a.circuit_id JOIN market mk ON mk.id=ci.market_id";
                q.where.push_back("a.status='active'");
                add_int_filter(q, "a.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "ci.market_id=?", r.market_id);
                q.sorts = {{"screens", "screens"}, {"extra", "extra_shows"}, {"name", "ci.name COLLATE NOCASE"}};
                q.default_sort = "screens";
                q.default_ascending = false;
                q.tiebreak = "ci.id";
                return true;
            }
            if (r.kind == "cinebook_requests")
            {
                q.select = "e.id,e.run_id,r.project_id,mv.title,e.market_id,mk.name AS market_name,mk.code AS market_code,e.asked_at,e.answered_at,e.status,e.shows_added,e.seats_added,"
                           "(SELECT count(*) FROM extra_show_answer x WHERE x.request_id=e.id) AS chains,(SELECT count(*) FROM extra_show_answer x WHERE x.request_id=e.id AND x.answer='agreed') AS agreed,"
                           "(e.asked_at-e.asked_at%1440)+" + std::to_string(rules::kAskAgainDays * core::calendar::kCalMinutesPerDay) + " AS again_at";
                q.from = "extra_show_request e JOIN release_run r ON r.id=e.run_id JOIN movie mv ON mv.id=r.movie_id JOIN market mk ON mk.id=e.market_id";
                q.where.push_back("e.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "e.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "e.market_id=?", r.market_id);
                q.sorts = {{"asked", "e.asked_at"}};
                q.default_sort = "asked";
                q.default_ascending = false;
                q.tiebreak = "e.id DESC";
                return true;
            }
            if (r.kind == "cinebook_daily")
            {
                if (r.entity_id <= 0) return fail(error_message, "cinebook_daily requires entity_id (release run).");
                BookingClock clock;
                if (!read_booking_clock(conn, clock, error_message)) return false;
                if (!plain_code(r.format)) return fail(error_message, "Unknown screen format.");
                auto seen = [&](const std::string& column) { return "sum(b." + column + ")-CASE WHEN b.day=" + std::to_string(clock.today) + " THEN sum(b." + column + ")*" + std::to_string(clock.hidden_bp) + "/10000 ELSE 0 END"; };
                q.select = "b.run_id,b.day AS sold_at,b.sold,b.cancelled,(b.day-r.release_at)/1440 AS day_of_release,(b.day=" + std::to_string(clock.today) + ") AS is_today";
                q.from = "(SELECT b.run_id,b.day," + seen("sold") + " AS sold," + seen("cancelled") + " AS cancelled FROM booking_day b WHERE b.run_id=" + std::to_string(r.entity_id) +
                         (r.market_id > 0 ? " AND b.market_id=" + std::to_string(r.market_id) : "") + (r.format.empty() ? "" : " AND b.format='" + r.format + "'") + " GROUP BY b.day) b JOIN release_run r ON r.id=b.run_id";
                q.sorts = {{"day", "b.day"}};
                q.default_sort = "day";
                q.tiebreak = "b.run_id";
                return true;
            }
            if (r.kind == "cinebook_records")
            {
                BookingClock clock;
                CountryTables tables;
                if (!read_booking_clock(conn, clock, error_message) || !read_country_tables(conn, clock, tables, error_message)) return false;
                const bool one = r.market_id > 0;
                q.select = "f.run_id,r.movie_id,mv.title," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,co.name AS studio_name,(" + own_run + ") AS is_mine,r.kind AS run_kind,r.release_at,f.countries,f.advance_sold,f.advance_gross_minor," +
                           std::string(one ? "(SELECT x.currency_code FROM market x WHERE x.id=" + std::to_string(r.market_id) + ")" : "'" + tables.home_currency + "'") + " AS currency_code";
                q.from = "(SELECT rm.run_id,count(*) AS countries,sum(rm.advance_sold) AS advance_sold,CAST(round(sum(rm.advance_gross_minor" + std::string(one ? "" : "*" + tables.home_rate) + ")) AS INTEGER) AS advance_gross_minor "
                         "FROM release_market rm WHERE rm.advance_sold>0" + (one ? " AND rm.market_id=" + std::to_string(r.market_id) : "") + " GROUP BY rm.run_id) f JOIN release_run r ON r.id=f.run_id JOIN movie mv ON mv.id=r.movie_id "
                         "JOIN genre g ON g.code=mv.genre_code JOIN company co ON co.id=r.producer_id";
                q.where.push_back("r.release_at<=" + std::to_string(clock.now)); // an advance sale is over when the film opens
                if (r.role == "mine") q.where.push_back(own_run);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"advance", "f.advance_sold"}, {"gross", "f.advance_gross_minor"}, {"release", "r.release_at"}};
                q.default_sort = "advance";
                q.default_ascending = false;
                q.tiebreak = "f.run_id";
                return true;
            }
            if (r.kind == "cinebook_milestones")
            {
                q.select = "m.run_id,r.movie_id,mv.title,co.name AS studio_name,(" + own_run + ") AS is_mine,m.tickets,m.reached_at,m.reached_at%1440/60 AS reached_hour,r.release_at,"
                           "(r.release_at-(m.reached_at-m.reached_at%1440))/1440 AS days_before";
                q.from = "booking_milestone m JOIN release_run r ON r.id=m.run_id JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id";
                if (r.role == "mine") q.where.push_back(own_run);
                if (r.entity_id > 0) add_int_filter(q, "m.run_id=?", r.entity_id);
                q.sorts = {{"at", "m.reached_at"}, {"tickets", "m.tickets"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "m.tickets DESC,m.run_id";
                return true;
            }
            if (r.kind == "box_office_chart")
            {
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                std::int64_t end = r.entity_id;
                if (end <= 0)
                {
                    const std::string sql = "SELECT COALESCE(max(day),-1) FROM show_day WHERE market_id=" + std::to_string(market) + " AND recognized_at IS NOT NULL;";
                    if (!conn.query_int64(sql.c_str(), end)) return fail(error_message, conn.last_error());
                }
                const std::string from_day = std::to_string(end - 6 * core::calendar::kCalMinutesPerDay), to_day = std::to_string(end);
                const std::string window = "s.run_id=rm.run_id AND s.market_id=rm.market_id AND s.recognized_at IS NOT NULL AND s.day BETWEEN " + from_day +
                                           " AND " + to_day;
                // A week of long ago: rivals' films have their figures by week (T7.1).
                std::int64_t detail_from = 0;
                if (!conn.query_int64("SELECT detail_from FROM archive_rule WHERE id=1;", detail_from)) return fail(error_message, conn.last_error());
                const bool old = end < detail_from;
                const std::string weeks = "FROM release_week w WHERE w.run_id=rm.run_id AND w.market_id=rm.market_id AND w.week_start BETWEEN " + from_day + " AND " + to_day;
                auto with_weeks = [&](const std::string& column) { return old ? "+(SELECT COALESCE(sum(w." + column + "),0) " + weeks + ")" : std::string(); };
                q.select =
                    "rm.run_id,r.project_id,r.movie_id,mv.title,r.kind AS run_kind,co.name AS producer_name,(" + own_run + ") AS is_mine,d.name AS distributor_name,rm.market_id,"
                    "(SELECT x.currency_code FROM market x WHERE x.id=rm.market_id) AS currency_code,"
                    "r.release_at," + from_day + " AS week_from," + to_day + " AS week_until,(" + to_day + "-r.release_at)/1440+1 AS days_in_release,"
                    "(SELECT COALESCE(sum(s.gross_minor),0) FROM show_day s WHERE " + window + ")" + with_weeks("gross_minor") + " AS week_gross_minor,"
                    "(SELECT COALESCE(sum(s.admissions),0) FROM show_day s WHERE " + window + ")" + with_weeks("admissions") + " AS week_admissions,"
                    "(SELECT COALESCE(max(n),0) FROM (SELECT sum(s.shows) AS n FROM show_day s WHERE " + window + " GROUP BY s.day" +
                    (old ? " UNION ALL SELECT sum(w.shows)/max(w.days) " + weeks : std::string()) + ")) AS shows_per_day,"
                    "rm.gross_total_minor AS total_gross_minor,rm.admissions_total AS total_admissions,"
                    "CASE WHEN rm.wom IS NULL THEN NULL ELSE rm.wom/100 END AS audience_score";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id "
                         "JOIN distribution_contract k ON k.id=rm.contract_id JOIN company d ON d.id=k.distributor_id";
                add_int_filter(q, "rm.market_id=?", market);
                if (old) q.where.push_back("(EXISTS(SELECT 1 FROM show_day s WHERE " + window + ") OR EXISTS(SELECT 1 " + weeks + "))");
                else // from the week to its films, not from every film ever shown there
                    q.where.push_back("rm.run_id IN(SELECT s.run_id FROM show_day s WHERE s.market_id=" + std::to_string(market) + " AND s.recognized_at IS NOT NULL AND s.day BETWEEN " + from_day + " AND " + to_day + ")");
                q.sorts = {{"week_gross", "week_gross_minor"}, {"total_gross", "rm.gross_total_minor"}, {"admissions", "week_admissions"}};
                q.default_sort = "week_gross";
                q.default_ascending = false;
                q.tiebreak = "rm.run_id";
                return true;
            }
            if (r.kind == "settlements")
            {
                q.select =
                    "s.id,s.contract_id,k.run_id,mv.title,k.market_id,mk.code AS market_code,d.name AS distributor_name,s.period_from,"
                    "s.period_to AS period_until,s.currency_code,s.admissions,s.gross_minor,s.tax_minor,s.net_minor,s.exhibitor_minor,s.distributor_minor,"
                    "s.producer_minor,s.producer_currency,s.fx_numerator,s.fx_denominator,s.producer_home_minor,s.settled_at,t.revision AS terms_revision,"
                    "t.exhibitor_bp,t.distributor_bp," + rate_text("(s.fx_numerator*1.0/s.fx_denominator*" + units_of("fc") + "/" + units_of("pc") + ")", "fc", "pc") +
                    " AS exchange_rate";
                q.from = "settlement s JOIN currency fc ON fc.code=s.currency_code JOIN currency pc ON pc.code=s.producer_currency "
                         "JOIN distribution_contract k ON k.id=s.contract_id JOIN release_run r ON r.id=k.run_id JOIN movie mv ON mv.id=r.movie_id "
                         "JOIN market mk ON mk.id=k.market_id JOIN company d ON d.id=k.distributor_id JOIN distribution_terms t ON t.id=s.terms_id";
                q.where.push_back("k.producer_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "k.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "k.market_id=?", r.market_id);
                q.sorts = {{"settled", "s.settled_at"}, {"period", "s.period_from"}};
                q.default_sort = "period";
                q.default_ascending = false;
                q.tiebreak = "s.id DESC";
                return true;
            }
            if (r.kind == "circuits")
            {
                q.select =
                    "ci.id,ci.name,ci.exhibitor_id,co.name AS exhibitor_name,co.reputation,ci.market_id,mk.code AS market_code,mk.name AS market_name,"
                    "ci.venues,ci.screens,ci.avg_seats,ci.screens*ci.avg_seats AS seats,(SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf "
                    "WHERE cf.circuit_id=ci.id AND cf.effective_from=(SELECT max(y.effective_from) FROM circuit_format y WHERE y.circuit_id=cf.circuit_id "
                    "AND y.format_code=cf.format_code AND y.effective_from<=" + now + ")) AS premium_screens,"
                    "(SELECT count(DISTINCT a.run_id) FROM exhibition_agreement a WHERE a.circuit_id=ci.id AND a.status='active') AS films_showing";
                q.from = "cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id JOIN market mk ON mk.id=ci.market_id";
                if (r.market_id > 0) add_int_filter(q, "ci.market_id=?", r.market_id);
                add_text_filter(q, "ci.name", r.text);
                q.sorts = {{"screens", "ci.screens"}, {"name", "ci.name COLLATE NOCASE"}};
                q.default_sort = "screens";
                q.default_ascending = false;
                q.tiebreak = "ci.id";
                return true;
            }
            if (r.kind == "programme")
            {
                q.select =
                    "a.id AS agreement_id,a.run_id,ci.id AS circuit_id,ci.name AS circuit_name,co.name AS exhibitor_name,mk.code AS market_code,"
                    "p.week_start AS week_from,p.format,sf.name AS format_name,p.screens,p.shows_per_day,p.seats_per_day,ci.screens AS circuit_screens";
                q.from = "programme_week p JOIN screen_format sf ON sf.code=p.format JOIN exhibition_agreement a ON a.id=p.agreement_id JOIN cinema_circuit ci ON ci.id=a.circuit_id "
                         "JOIN company co ON co.id=ci.exhibitor_id JOIN market mk ON mk.id=ci.market_id";
                if (r.entity_id > 0) add_int_filter(q, "a.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "ci.market_id=?", r.market_id);
                q.sorts = {{"week", "p.week_start"}, {"screens", "p.screens"}};
                q.default_sort = "week";
                q.default_ascending = false;
                q.tiebreak = "ci.id,sf.position";
                return true;
            }
            if (r.kind == "distributors")
            {
                q.select =
                    "co.id,co.name,co.reputation,mk.id AS market_id,mk.code AS market_code,mk.name AS market_name,"
                    "(SELECT count(*) FROM distribution_contract k WHERE k.distributor_id=co.id AND k.status IN('signed','active')) AS active_contracts,"
                    "(SELECT count(*) FROM distribution_contract k WHERE k.distributor_id=co.id) AS releases_handled";
                q.from = "company co JOIN company_role cr ON cr.company_id=co.id AND cr.role='distributor' JOIN market mk ON mk.id=co.home_market_id";
                q.where.push_back("co.status='active' AND co.is_player=0");
                if (r.market_id > 0) add_int_filter(q, "co.home_market_id=?", r.market_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"reputation", "co.reputation"}, {"name", "co.name COLLATE NOCASE"}};
                q.default_sort = "reputation";
                q.default_ascending = false;
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "coming_films")
            {
                // Everything that has a day: films that open in cinemas or return to them, and films that open on a platform instead. All of it is public.
                const std::string here = std::to_string(r.market_id);
                q.select =
                    "x.run_id,x.grant_id,x.movie_id,mv.project_id,mv.title,mv.genre_code AS genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,"
                    "x.kind AS run_kind,x.status,x.opens_at,x.booking_opens_at,(SELECT c.name FROM company c WHERE c.id=x.platform_id) AS platform_name,"
                    "(SELECT count(*) FROM release_market m WHERE m.run_id=x.run_id AND m.status<>'cancelled')+(SELECT count(*) FROM rights_market m WHERE m.grant_id=x.grant_id) AS countries,"
                    "COALESCE((SELECT k.name FROM release_market m JOIN market k ON k.id=m.market_id WHERE m.run_id=x.run_id AND m.status<>'cancelled' ORDER BY k.id LIMIT 1),"
                    "(SELECT k.name FROM rights_market m JOIN market k ON k.id=m.market_id WHERE m.grant_id=x.grant_id ORDER BY k.id LIMIT 1)) AS first_country,"
                    "(SELECT f.name FROM franchise_film z JOIN franchise f ON f.id=z.franchise_id WHERE z.project_id=mv.project_id) AS franchise_name," + director_of("mv.project_id") + " AS director," + lead_of("mv.project_id") + " AS lead_actor," +
                    (r.market_id > 0 ? "(SELECT d.name FROM release_market m JOIN distribution_contract k ON k.id=m.contract_id JOIN company d ON d.id=k.distributor_id WHERE m.run_id=x.run_id AND m.market_id=" + here + ")" : std::string("NULL")) +
                    " AS distributor_name";
                q.from =
                    "(SELECT o.id AS run_id,NULL AS grant_id,o.movie_id,o.producer_id AS studio_id,o.kind,o.status,o.release_at AS opens_at,o.booking_opens_at,NULL AS platform_id FROM release_run o WHERE o.status IN('planned','booking') "
                    "UNION ALL SELECT NULL,g.id,g.movie_id,g.grantor_id,'streaming','planned',g.starts_at,NULL,g.grantee_id FROM rights_grant g WHERE g.state='signed' AND g.starts_at>" + now + " "
                    "AND NOT EXISTS(SELECT 1 FROM release_run o WHERE o.movie_id=g.movie_id AND o.status<>'cancelled') AND NOT EXISTS(SELECT 1 FROM historical_release h WHERE h.movie_id=g.movie_id)) x "
                    "JOIN movie mv ON mv.id=x.movie_id JOIN genre g ON g.code=mv.genre_code JOIN company co ON co.id=x.studio_id";
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                else if (r.role == "rivals") q.where.push_back("co.id<>" + player);
                if (r.market_id > 0)
                {
                    q.where.push_back("(EXISTS(SELECT 1 FROM release_market m WHERE m.run_id=x.run_id AND m.market_id=" + here + " AND m.status<>'cancelled') OR EXISTS(SELECT 1 FROM rights_market m WHERE m.grant_id=x.grant_id AND m.market_id=" + here + "))");
                }
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"day", "x.opens_at"}, {"title", "mv.title COLLATE NOCASE"}, {"studio", "co.name COLLATE NOCASE"}, {"countries", "countries"}};
                q.default_sort = "day";
                q.tiebreak = "x.opens_at,x.movie_id";
                return true;
            }
            if (r.kind == "coming_fridays")
            {
                // The Fridays of the year ahead and what is known to open on each in cinemas, in one country or in any.
                static_assert(core::calendar::weekday_from_minute(0) == 0U, "day 0 is a Monday, so a Friday leaves 4");
                const std::string on_day = "o.status IN('planned','booking') AND o.release_at>=w.day AND o.release_at<w.day+1440" +
                    (r.market_id > 0 ? " AND EXISTS(SELECT 1 FROM release_market m WHERE m.run_id=o.id AND m.market_id=" + std::to_string(r.market_id) + " AND m.status<>'cancelled')" : std::string());
                q.select =
                    "w.day AS opens_at,(SELECT count(*) FROM release_run o WHERE " + on_day + ") AS films,(SELECT count(*) FROM release_run o WHERE " + on_day + " AND o.kind='original') AS new_films,"
                    "(SELECT count(*) FROM release_run o WHERE " + on_day + " AND o.producer_id=" + player + ") AS my_films,"
                    "(SELECT group_concat(DISTINCT g.name) FROM release_run o JOIN movie mv ON mv.id=o.movie_id JOIN genre g ON g.code=mv.genre_code WHERE " + on_day + ") AS genres,"
                    "(SELECT group_concat(mv.title,', ' ORDER BY (o.producer_id=" + player + ") DESC,o.kind,mv.id) FROM release_run o JOIN movie mv ON mv.id=o.movie_id WHERE " + on_day + ") AS titles";
                q.from =
                    "(WITH RECURSIVE f(day) AS (SELECT (t.d+((4-t.d%7+6)%7)+1)*1440 FROM (SELECT " + now + "/1440 AS d) t UNION ALL SELECT day+7*1440 FROM f LIMIT 52) SELECT day FROM f) w";
                q.sorts = {{"day", "w.day"}, {"films", "films"}};
                q.default_sort = "day";
                q.tiebreak = "w.day";
                return true;
            }
            if (r.kind == "release_calendar")
            {
                q.select =
                    "rm.run_id,r.project_id,r.movie_id,r.release_at,r.booking_opens_at,mv.title,r.kind AS run_kind," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,co.name AS studio_name,(" + own_run + ") AS is_mine,"
                    "rm.market_id,mk.code AS market_code,mk.name AS market_name,rm.status,d.name AS distributor_name";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN genre g ON g.code=mv.genre_code "
                         "JOIN company co ON co.id=r.producer_id JOIN market mk ON mk.id=rm.market_id JOIN distribution_contract k ON k.id=rm.contract_id "
                         "JOIN company d ON d.id=k.distributor_id";
                q.where.push_back("r.status IN('planned','booking','playing') AND rm.status<>'cancelled'");
                if (r.market_id > 0) add_int_filter(q, "rm.market_id=?", r.market_id);
                q.sorts = {{"release", "r.release_at"}};
                q.default_sort = "release";
                q.tiebreak = "rm.run_id,rm.market_id";
                return true;
            }
            // ---------------------------------------------------------------- T6.1 premium formats
            // Formats, screens, prices and a film's approved versions are public. A studio's rentals, fees and
            // unfinished masters are its own business and shown only to the player for its own films.
            const std::string network_now =
                "cf.effective_from=(SELECT max(y.effective_from) FROM circuit_format y WHERE y.circuit_id=cf.circuit_id AND y.format_code=cf.format_code "
                "AND y.effective_from<=" + now + ")";
            if (r.kind == "formats")
            {
                q.select =
                    "sf.code,sf.name,sf.description,sf.position,co.id AS partner_id,co.name AS partner_name,co.reputation AS partner_reputation,"
                    "(fp.available_from<=" + now + ") AS launched,"
                    "(SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf WHERE cf.format_code=sf.code AND " + network_now + ") AS screens,"
                    "(SELECT count(*) FROM movie_version v WHERE v.format=sf.code) AS masters,"
                    "(SELECT count(*) FROM movie_version v JOIN release_run r ON r.movie_id=v.movie_id WHERE v.format=sf.code AND r.status IN('booking','playing')) "
                    "AS showing_now";
                q.from = "screen_format sf JOIN format_partner fp ON fp.format_code=sf.code JOIN company co ON co.id=fp.company_id";
                q.where.push_back("sf.kind='premium'");
                add_text_filter(q, "sf.name", r.text);
                q.sorts = {{"position", "sf.position"}, {"screens", "screens"}, {"name", "sf.name COLLATE NOCASE"}};
                q.default_sort = "position";
                q.tiebreak = "sf.code";
                return true;
            }
            if (r.kind == "format_networks")
            {
                q.select =
                    "mf.market_id,mk.code AS market_code,mk.name AS market_name,sf.code,sf.name,sf.position,mf.price_bp,mf.appetite_bp,mk.currency_code,"
                    "(SELECT s.avg_ticket_price_minor*mf.price_bp/10000 FROM market_snapshot s WHERE s.market_id=mf.market_id ORDER BY s.at_minute DESC LIMIT 1) "
                    "AS ticket_price_minor,"
                    "(SELECT COALESCE(sum(cf.screens),0) FROM circuit_format cf JOIN cinema_circuit ci ON ci.id=cf.circuit_id WHERE ci.market_id=mf.market_id "
                    "AND cf.format_code=mf.format_code AND " + network_now + ") AS screens,"
                    "(SELECT count(DISTINCT r.id) FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN movie_version v ON v.movie_id=r.movie_id "
                    "WHERE r.status IN('planned','booking','playing') AND v.format=mf.format_code AND rm.market_id=mf.market_id AND rm.status IN('planned','booking','playing')) AS films_booked,"
                    "(fp.available_from<=" + now + ") AS launched";
                q.from = "market_format mf JOIN market mk ON mk.id=mf.market_id JOIN screen_format sf ON sf.code=mf.format_code "
                         "JOIN format_partner fp ON fp.format_code=mf.format_code";
                if (r.market_id > 0) add_int_filter(q, "mf.market_id=?", r.market_id);
                if (!r.role.empty()) add_text_param_filter(q, "mf.format_code=?", r.role);
                q.sorts = {{"position", "sf.position"}, {"screens", "screens"}, {"market", "mf.market_id"}};
                q.default_sort = "position";
                q.tiebreak = "mf.market_id";
                return true;
            }
            if (r.kind == "box_office_formats")
            {
                // Recognised receipts per format; a run's rows add up to its gross in that market.
                q.select =
                    "d.run_id,r.project_id,r.movie_id,mv.title,co.name AS producer_name,(" + own_run + ") AS is_mine,d.market_id,mk.code AS market_code,"
                    "mk.currency_code,sf.code,sf.name,sf.position,d.shows,d.capacity,d.sold,d.admissions,d.gross_minor,d.days,"
                    "CASE WHEN d.capacity>0 THEN d.sold*10000/d.capacity ELSE 0 END AS occupancy_bp,"
                    "CASE WHEN rm.gross_total_minor>0 THEN d.gross_minor*100/rm.gross_total_minor ELSE 0 END AS share_pct,"
                    "(SELECT v.presentation/100 FROM movie_version v WHERE v.movie_id=r.movie_id AND v.format=d.format) AS rating";
                // The place and the format are chosen before the days and weeks are added up: a long career has millions of them.
                std::string only = r.entity_id > 0 ? "run_id=" + std::to_string(r.entity_id) : std::string("1");
                if (r.market_id > 0)
                {
                    const std::string place = std::to_string(r.market_id);
                    only += " AND market_id=" + place;
                    if (r.entity_id <= 0) only += " AND run_id IN(SELECT x.run_id FROM release_market x WHERE x.market_id=" + place + ")";
                }
                if (r.role == "premium") only += " AND format IN(SELECT x.code FROM screen_format x WHERE x.kind='premium')";
                q.from = "(SELECT run_id,market_id,format,sum(days) AS days,sum(shows) AS shows,sum(capacity) AS capacity,sum(sold) AS sold,"
                         "sum(admissions) AS admissions,sum(gross_minor) AS gross_minor FROM ("
                         "SELECT run_id,market_id,format,1 AS days,shows,capacity,sold,admissions,gross_minor FROM show_day WHERE recognized_at IS NOT NULL AND " + only +
                         " UNION ALL SELECT run_id,market_id,format,days,shows,capacity,sold,admissions,gross_minor FROM release_week WHERE " + only + ") "
                         "GROUP BY run_id,market_id,format) d JOIN release_run r ON r.id=d.run_id JOIN release_market rm ON rm.run_id=d.run_id "
                         "AND rm.market_id=d.market_id JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id "
                         "JOIN market mk ON mk.id=d.market_id JOIN screen_format sf ON sf.code=d.format";
                if (r.entity_id > 0) add_int_filter(q, "d.run_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "d.market_id=?", r.market_id);
                if (r.role == "premium") q.where.push_back("sf.kind='premium'");
                else if (!r.role.empty()) add_text_param_filter(q, "sf.code=?", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"position", "sf.position"}, {"gross", "d.gross_minor"}, {"admissions", "d.admissions"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "position";
                q.tiebreak = "d.market_id,d.run_id";
                return true;
            }
            if (r.kind == "movie_versions")
            {
                // What people will think of a recut film stays unknown until they have seen it.
                q.select =
                    "v.id,v.movie_id,mv.project_id,mv.title,sf.code,sf.name,sf.position,v.method,v.edition,v.approved_at,v.runtime_minutes,l.name AS language_name,"
                    "CASE WHEN v.method<>'recut' THEN v.presentation/100 END AS rating";
                q.from = "movie_version v JOIN movie mv ON mv.id=v.movie_id JOIN screen_format sf ON sf.code=v.format JOIN language l ON l.code=v.language_code";
                if (r.entity_id > 0) add_int_filter(q, "v.movie_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "sf.code=?", r.role);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"position", "sf.position"}, {"approved", "v.approved_at"}, {"rating", "CASE WHEN v.method<>'recut' THEN v.presentation END"}};
                q.default_sort = "position";
                q.tiebreak = "v.id";
                return true;
            }
            if (r.kind == "mastering_jobs")
            {
                q.select =
                    "j.id,j.project_id,j.movie_id,mv.title,sf.code,sf.name,co.name AS partner_name,j.method,j.state,j.ordered_at,j.starts_at,j.due_at,j.reworks,"
                    "j.cost_minor,a.licence_minor,j.cost_minor+a.licence_minor AS total_minor,j.currency_code,"
                    "(SELECT v.presentation/100 FROM movie_version v WHERE v.id=j.output_version_id) AS rating";
                q.from = "mastering_job j JOIN technology_agreement a ON a.id=j.agreement_id JOIN movie mv ON mv.id=j.movie_id "
                         "JOIN screen_format sf ON sf.code=j.format_code JOIN company co ON co.id=j.partner_id";
                q.where.push_back("a.licensee_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "j.project_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "j.state=?", r.role);
                q.sorts = {{"due", "j.due_at"}, {"ordered", "j.ordered_at"}};
                q.default_sort = "due";
                q.default_ascending = false;
                q.tiebreak = "j.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T6.5 re-releases and legacy
            // Public: every run with its tickets, lifetime totals, editions, and films everybody talks about.
            // Private to the owner: how curious a market is, costs and receipts, work in progress and proposals.
            if (r.kind == "library")
            {
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    all.columns("mv.id") + ","
                    "mv.id AS movie_id,mv.project_id,mv.title," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,p.stage," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score") ","
                    "(" + now + "-" GREENLIGHT_RESULT("released_at") ")/525600 AS years,"
                    "(SELECT COALESCE(sum(x.admissions),0) FROM " + showings_of("mv.id") + " x) AS lifetime_admissions,"
                    "(SELECT COALESCE(sum(x.admissions),0) FROM " + showings_of("mv.id") + " x WHERE x.kind='re_release') AS return_admissions,"
                    "(SELECT count(*) FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.kind='re_release' AND r2.status IN('playing','completed')) AS returns,"
                    "(SELECT max(x.opened_at) FROM " + showings_of("mv.id") + " x) AS last_opened_at,"
                    "(SELECT r2.id FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS active_run_id,"
                    "(SELECT r2.status FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS active_status,"
                    "(SELECT r2.release_at FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS active_release_at,"
                    "(SELECT count(*) FROM movie_version v WHERE v.movie_id=mv.id AND v.method<>'original') AS editions,"
                    "(SELECT count(*) FROM edition_job j WHERE j.movie_id=mv.id AND j.state='active') AS editions_due,"
                    "(SELECT count(*) FROM viral_moment t WHERE t.movie_id=mv.id AND t.at_minute>" + now + "-172800) AS talked_about,"
                    "(SELECT count(*) FROM rerelease_proposal o WHERE o.movie_id=mv.id AND o.status='open') AS open_proposals,"
                    "f.id AS franchise_id,f.name AS franchise_name";
                q.from = "movie mv JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code " GREENLIGHT_RESULT_OF("mv.id")
                         "LEFT JOIN franchise_film x ON x.project_id=p.id LEFT JOIN franchise f ON f.id=x.franchise_id";
                q.where.push_back("p.lead_company_id=" + player + " AND p.stage IN('released','catalogue') AND " GREENLIGHT_RESULT("movie_id") " IS NOT NULL");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                if (r.role == "resting") q.where.push_back("p.stage='catalogue' AND NOT EXISTS(SELECT 1 FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing'))");
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"released", GREENLIGHT_RESULT("released_at")}, {"admissions", "lifetime_admissions"}, {"score", GREENLIGHT_RESULT("audience_score")}, {"title", "mv.title COLLATE NOCASE"}, {"total", "total_minor"}};
                q.default_sort = "released";
                q.default_ascending = false;
                q.tiebreak = "mv.id";
                return true;
            }
            if (r.kind == "movie_runs")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_runs requires entity_id (movie).");
                q.select =
                    "x.run_id,x.kind AS run_kind,x.market_id,mk.code AS market_code,mk.name AS market_name,x.opened_at,x.status,x.admissions,x.gross_minor,x.currency_code,"
                    // What was shown, in one word: the first run, a return, or a return with a new edition.
                    "COALESCE((SELECT NULLIF(v.edition,'original') FROM release_run r2 JOIN movie_version v ON v.id=r2.version_id WHERE r2.id=x.run_id),x.kind) AS showing,"
                    "(SELECT v.edition FROM release_run r2 JOIN movie_version v ON v.id=r2.version_id WHERE r2.id=x.run_id) AS edition,"
                    "(SELECT m.name FROM release_run r2 JOIN marathon m ON m.id=r2.marathon_id WHERE r2.id=x.run_id) AS marathon_name";
                q.from = "movie_market_run x JOIN market mk ON mk.id=x.market_id";
                add_int_filter(q, "x.movie_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "x.market_id=?", r.market_id);
                q.sorts = {{"opened", "x.opened_at"}, {"admissions", "x.admissions"}};
                q.default_sort = "opened";
                q.default_ascending = false;
                q.tiebreak = "x.admissions DESC,x.market_id";
                return true;
            }
            if (r.kind == "movie_lifetime")
            {
                // Summed from the runs every time, so a total can never drift from its parts.
                if (r.entity_id <= 0) return fail(error_message, "movie_lifetime requires entity_id (movie).");
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    "CAST(round((x.first_gross_minor+x.return_gross_minor)*" + all.home_rate_of("x.market_id") + ") AS INTEGER) AS worth_minor," + all.currency() + " AS worth_currency,"
                    "x.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,x.runs,x.first_opened_at,x.first_admissions,x.first_gross_minor,"
                    "x.return_admissions,x.return_gross_minor,x.first_admissions+x.return_admissions AS lifetime_admissions,x.first_gross_minor+x.return_gross_minor AS lifetime_gross_minor";
                q.from =
                    "(SELECT movie_id,market_id,count(*) AS runs,min(opened_at) AS first_opened_at,sum(CASE kind WHEN 'original' THEN admissions ELSE 0 END) AS first_admissions,"
                    "sum(CASE kind WHEN 'original' THEN gross_minor ELSE 0 END) AS first_gross_minor,sum(CASE kind WHEN 'original' THEN 0 ELSE admissions END) AS return_admissions,"
                    "sum(CASE kind WHEN 'original' THEN 0 ELSE gross_minor END) AS return_gross_minor FROM movie_market_run WHERE movie_id=" + std::to_string(r.entity_id) + " GROUP BY movie_id,market_id) x JOIN market mk ON mk.id=x.market_id";
                add_int_filter(q, "x.movie_id=?", r.entity_id);
                q.sorts = {{"admissions", "lifetime_admissions"}, {"market", "x.market_id"}, {"worth", "worth_minor"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "x.market_id";
                return true;
            }
            if (r.kind == "collections")
            {
                // T7.10: films by what they collected in all countries together; role: mine, playing or year (opened this year).
                Collections all;
                if (!all.read(conn, error_message)) return false;
                std::int64_t now_minute = 0;
                if (!conn.query_int64("SELECT current_minute FROM career WHERE id=1;", now_minute)) return fail(error_message, conn.last_error());
                const std::string year = std::to_string(core::calendar::minute_from_date(core::calendar::CivilDate{core::calendar::date_from_minute(now_minute).year, 1U, 1U}));
                const std::string opened = "(SELECT min(v.opened_at) FROM " + showings_of("x.movie_id") + " v)";
                q.select =
                    "x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,x.countries,x.runs," + opened + " AS first_opened_at,"
                    "x.admissions AS lifetime_admissions,x.total AS total_minor,x.cents AS total_cents,x.home AS total_home_minor," + all.currency() + " AS total_currency,"
                    "EXISTS(SELECT 1 FROM release_run n WHERE n.movie_id=x.movie_id AND n.status='playing') AS playing,"
                    "(SELECT h.audience_score FROM public_release h WHERE h.movie_id=x.movie_id) AS audience_score";
                // Only the films that can be in the list are added up: those in the cinemas now, or with a run since the new year.
                const std::string which = r.role == "playing" ? "movie_id IN(SELECT n.movie_id FROM release_run n WHERE n.status='playing')"
                                          : r.role == "year"  ? "movie_id IN(SELECT n.movie_id FROM release_run n WHERE n.release_at>=" + year + " UNION SELECT n.movie_id FROM historical_release n WHERE n.released_at>=" + year + ")"
                                                              : std::string();
                q.from = "(SELECT movie_id,max(countries) AS countries,count(*) AS runs,sum(admissions) AS admissions,sum(cents) AS cents,sum(total) AS total,sum(home) AS home FROM " +
                         (which.empty() ? all.runs("1", "1") : all.runs("k." + which, "lr." + which)) +
                         " GROUP BY movie_id) x JOIN movie mv ON mv.id=x.movie_id JOIN genre g ON g.code=mv.genre_code JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id";
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                else if (r.role == "playing") q.where.push_back("EXISTS(SELECT 1 FROM release_run n WHERE n.movie_id=x.movie_id AND n.status='playing')");
                else if (r.role == "year") q.where.push_back(opened + ">=" + year);
                if (r.entity_id > 0) add_int_filter(q, "x.movie_id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"total", "x.total"}, {"admissions", "x.admissions"}, {"countries", "x.countries"}, {"opened", "first_opened_at"}};
                q.default_sort = "total";
                q.default_ascending = false;
                q.tiebreak = "x.movie_id";
                return true;
            }
            if (r.kind == "all_time")
            {
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                q.select =
                    "x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,x.market_id,mk.currency_code,x.runs,x.first_opened_at,"
                    "x.admissions AS lifetime_admissions,x.gross_minor AS lifetime_gross_minor,x.return_admissions,"
                    "(SELECT h.audience_score FROM public_release h WHERE h.movie_id=x.movie_id) AS audience_score";
                q.from =
                    "(SELECT movie_id,market_id,count(*) AS runs,min(opened_at) AS first_opened_at,sum(admissions) AS admissions,sum(gross_minor) AS gross_minor,"
                    "sum(CASE kind WHEN 'original' THEN 0 ELSE admissions END) AS return_admissions FROM movie_market_run WHERE market_id=" + std::to_string(market) +
                    " GROUP BY movie_id) x JOIN movie mv ON mv.id=x.movie_id JOIN genre g ON g.code=mv.genre_code JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id "
                    "JOIN market mk ON mk.id=x.market_id";
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"admissions", "x.admissions"}, {"gross", "x.gross_minor"}, {"returned", "x.return_admissions"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "x.movie_id";
                return true;
            }
            if (r.kind == "rereleases")
            {
                q.select =
                    "r.id AS run_id,r.movie_id,r.project_id,mv.title,co.id AS studio_id,co.name AS studio_name,(" + own_run + ") AS is_mine,r.status,r.release_at,r.ended_at,v.edition,"
                    "(SELECT m.name FROM marathon m WHERE m.id=r.marathon_id) AS marathon_name,"
                    "(SELECT group_concat(nm.name, ', ' ORDER BY nm.id) FROM release_market rm JOIN market nm ON nm.id=rm.market_id WHERE rm.run_id=r.id) AS market_names,"
                    "(SELECT COALESCE(sum(rm.admissions_total),0) FROM release_market rm WHERE rm.run_id=r.id) AS admissions,"
                    "(SELECT COALESCE(sum(x.admissions),0) FROM " + showings_of("r.movie_id") + " x) AS lifetime_admissions,"
                    "(SELECT min(x.opened_at) FROM " + showings_of("r.movie_id") + " x) AS first_opened_at,"
                    "CASE WHEN " + own_run + " THEN r.producer_receipts_minor END AS receipts_minor,CASE WHEN " + own_run + " THEN r.costs_minor END AS costs_minor,"
                    "CASE WHEN " + own_run + " THEN (SELECT k.amount_minor FROM commitment k WHERE k.source_key='rerelease:'||r.id AND k.company_id=r.producer_id) END AS prepared_minor,"
                    "CASE WHEN " + own_run + " THEN (SELECT d.name FROM rerelease_proposal o JOIN company d ON d.id=o.distributor_id WHERE o.run_id=r.id) END AS partner_name,"
                    "co.operating_currency AS producer_currency";
                q.from = "release_run r JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id JOIN movie_version v ON v.id=r.version_id";
                q.where.push_back("r.kind='re_release'");
                if (r.role == "mine") q.where.push_back(own_run);
                else if (r.role == "active") q.where.push_back("r.status IN('planned','booking','playing')");
                else q.where.push_back("(r.status<>'cancelled' OR " + own_run + ")");
                if (r.entity_id > 0) add_int_filter(q, "r.id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM release_market rm WHERE rm.run_id=r.id AND rm.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"release", "r.release_at"}, {"admissions", "admissions"}};
                q.default_sort = "release";
                q.default_ascending = false;
                q.tiebreak = "r.id DESC";
                return true;
            }
            if (r.kind == "rerelease_reasons")
            {
                if (r.entity_id <= 0) return fail(error_message, "rerelease_reasons requires entity_id (run).");
                q.select = "x.run_id,x.market_id,mk.name AS market_name,x.position,x.reason,x.interest_bp,x.detail";
                q.from = "rerelease_reason x JOIN release_run r ON r.id=x.run_id JOIN market mk ON mk.id=x.market_id";
                add_int_filter(q, "x.run_id=?", r.entity_id);
                q.where.push_back(own_run);
                q.sorts = {{"position", "x.market_id,x.position"}};
                q.default_sort = "position";
                q.tiebreak = "x.reason";
                return true;
            }
            if (r.kind == "rerelease_proposals")
            {
                q.select =
                    "o.id,o.movie_id,mv.project_id,mv.title,o.distributor_id,d.name AS distributor_name,o.market_id,mk.name AS market_name,o.release_at,o.reason,o.detail,o.advance_minor,o.repaid_minor,"
                    "co.operating_currency AS currency_code,o.created_at,o.expires_at,o.status,o.closed_at,o.run_id";
                q.from = "rerelease_proposal o JOIN movie mv ON mv.id=o.movie_id JOIN company d ON d.id=o.distributor_id JOIN market mk ON mk.id=o.market_id JOIN company co ON co.id=o.owner_id";
                q.where.push_back("o.owner_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "o.movie_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "o.status=?", r.role);
                q.sorts = {{"created", "o.status<>'open',-o.created_at"}, {"expires", "o.expires_at"}};
                q.default_sort = "created";
                q.tiebreak = "o.id DESC";
                return true;
            }
            if (r.kind == "edition_jobs")
            {
                q.select =
                    "j.id,j.movie_id,mv.project_id,mv.title,j.kind AS edition_kind,l.name AS language_name,j.state,j.cost_minor,j.currency_code,j.ordered_at,j.due_at,"
                    "(SELECT v.presentation/100 FROM movie_version v WHERE v.id=j.output_version_id AND v.method<>'recut') AS rating,"
                    "(SELECT v.runtime_minutes FROM movie_version v WHERE v.id=j.output_version_id) AS runtime_minutes";
                q.from = "edition_job j JOIN movie mv ON mv.id=j.movie_id JOIN language l ON l.code=j.language_code";
                q.where.push_back("j.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "j.movie_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "j.state=?", r.role);
                q.sorts = {{"due", "j.due_at"}};
                q.default_sort = "due";
                q.default_ascending = false;
                q.tiebreak = "j.id DESC";
                return true;
            }
            if (r.kind == "viral_moments")
            {
                q.select = "t.id,t.movie_id,mv.title,co.name AS studio_name,(co.id=" + player + ") AS is_mine,t.cause,t.at_minute AS started_at,t.at_minute+172800 AS fades_at,"
                           "(SELECT h.released_at FROM public_release h WHERE h.movie_id=mv.id) AS released_at";
                q.from = "viral_moment t JOIN movie mv ON mv.id=t.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id";
                if (r.entity_id > 0) add_int_filter(q, "t.movie_id=?", r.entity_id);
                if (r.role == "active") q.where.push_back("t.at_minute>" + now + "-172800");
                q.sorts = {{"started", "t.at_minute"}};
                q.default_sort = "started";
                q.default_ascending = false;
                q.tiebreak = "t.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T6.6 news, rumours, talk and showcases
            // All of it is public, except the line-up of another studio's coming showcase. Whether a rumour came from somebody who
            // knows (rumour.basis) and how strict an outlet is (press_outlet.strictness) never leave the engine.
            if (r.kind == "news")
            {
                q.select = "n.id,n.published_at,n.topic,n.reliability,n.headline,n.body,n.weight,n.company_id AS studio_id,co.name AS studio_name,(n.company_id=" + player + ") AS is_mine,"
                           "n.project_id,COALESCE(n.movie_id,(SELECT mv.id FROM movie mv WHERE mv.project_id=n.project_id)) AS movie_id,n.person_id,n.source_kind,n.source_id,n.rumour_id,"
                           "u.status AS rumour_status,u.denied_at,CASE n.source_kind WHEN 'showcase' THEN n.source_id WHEN 'showcase_item' THEN (SELECT i.showcase_id FROM showcase_item i WHERE i.id=n.source_id) END AS showcase_id";
                q.from = "news_item n LEFT JOIN company co ON co.id=n.company_id LEFT JOIN rumour u ON u.id=n.rumour_id";
                q.count_from = "news_item n";
                if (r.role == "front") q.where.push_back("(n.weight>=35 OR n.company_id=" + player + ")");
                else if (r.role == "mine") q.where.push_back("n.company_id=" + player);
                else if (r.role == "official" || r.role == "reported" || r.role == "rumour") add_text_param_filter(q, "n.reliability=?", r.role);
                else if (r.role == "movie") add_int_filter(q, "n.project_id=(SELECT mv.project_id FROM movie mv WHERE mv.id=?)", r.entity_id);
                else if (r.role == "project") add_int_filter(q, "n.project_id=?", r.entity_id);
                else if (r.role == "company") add_int_filter(q, "n.company_id=?", r.entity_id);
                else if (!r.role.empty()) add_text_param_filter(q, "n.topic=?", r.role);
                add_text_filter(q, "n.headline", r.text);
                q.sorts = {{"published", "n.published_at"}};
                q.default_sort = "published";
                q.default_ascending = false;
                q.tiebreak = "n.weight DESC,n.id";
                return true;
            }
            if (r.kind == "rumours")
            {
                q.select = "u.id,u.claim,upper(substr(u.text,1,1))||substr(u.text,2) AS text,u.company_id AS studio_id,co.name AS studio_name,(u.company_id=" + player + ") AS is_mine,u.movie_id,u.person_id,u.started_at,u.status,u.denied_at,u.closed_at,"
                           "(u.company_id=" + player + " AND u.status='open' AND u.denied_at IS NULL) AS can_deny";
                q.from = "rumour u JOIN company co ON co.id=u.company_id";
                if (r.entity_id > 0) add_int_filter(q, "u.id=?", r.entity_id);
                if (r.role == "open") q.where.push_back("u.status='open'");
                else if (r.role == "settled") q.where.push_back("u.status<>'open'");
                else if (r.role == "mine") q.where.push_back("u.company_id=" + player);
                add_text_filter(q, "u.text", r.text);
                q.sorts = {{"started", "u.started_at"}};
                q.default_sort = "started";
                q.default_ascending = false;
                q.tiebreak = "u.id DESC";
                return true;
            }
            if (r.kind == "talk")
            {
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                const std::string m = std::to_string(market);
                const std::string before = "(SELECT b.%s FROM social_summary b WHERE b.market_id=t.market_id AND b.week_start=t.week_start-10080 AND b.project_id=t.project_id)";
                const auto last_week = [&](const std::string& what) { std::string x = before; return x.replace(x.find("%s"), 2, what); };
                q.select = "t.project_id,mv.id AS movie_id,COALESCE(mv.title,p.working_title) AS title," GREENLIGHT_GENRE_NAMES("p", ", ") " AS genre_name,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,t.phase,t.mentions,"
                           "t.sentiment/100 AS mood," + last_week("mentions") + " AS mentions_before," + last_week("sentiment") + "/100 AS mood_before,t.week_start AS week_from,t.week_start+8640 AS week_until,"
                           "(SELECT CAST(avg(v.score) AS INTEGER) FROM press_review v WHERE v.movie_id=mv.id) AS critics";
                q.from = "social_summary t JOIN project p ON p.id=t.project_id JOIN company co ON co.id=p.lead_company_id JOIN genre g ON g.code=p.genre_code LEFT JOIN movie mv ON mv.project_id=p.id";
                add_int_filter(q, "t.market_id=?", market);
                q.where.push_back("t.week_start=(SELECT max(x.week_start) FROM social_summary x WHERE x.market_id=" + m + ")");
                if (r.role == "mine") q.where.push_back("co.id=" + player);
                else if (!r.role.empty()) add_text_param_filter(q, "t.phase=?", r.role);
                add_text_filter(q, "COALESCE(mv.title,p.working_title)", r.text);
                q.sorts = {{"mentions", "t.mentions"}, {"mood", "t.sentiment"}, {"title", "title COLLATE NOCASE"}};
                q.default_sort = "mentions";
                q.default_ascending = false;
                q.tiebreak = "t.project_id";
                return true;
            }
            if (r.kind == "talk_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "talk_history requires entity_id (project).");
                std::int64_t market = r.market_id;
                if (market <= 0 && !player_home_market(conn, market)) return fail(error_message, conn.last_error());
                q.select = "t.week_start AS week_from,t.phase,t.mentions,t.sentiment/100 AS mood";
                q.from = "social_summary t";
                add_int_filter(q, "t.project_id=?", r.entity_id);
                add_int_filter(q, "t.market_id=?", market);
                q.sorts = {{"week", "t.week_start"}};
                q.default_sort = "week";
                q.tiebreak = "t.project_id";
                return true;
            }
            if (r.kind == "movie_reviews")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_reviews requires entity_id (movie).");
                q.select = "v.id,o.name AS outlet_name,COALESCE(m.name,'Everywhere') AS market_name,v.score,v.line,v.published_at";
                q.from = "press_review v JOIN press_outlet o ON o.id=v.outlet_id LEFT JOIN market m ON m.id=o.market_id";
                add_int_filter(q, "v.movie_id=?", r.entity_id);
                q.sorts = {{"score", "v.score"}, {"outlet", "o.id"}};
                q.default_sort = "outlet";
                q.tiebreak = "v.id";
                return true;
            }
            if (r.kind == "records")
            {
                q.select = "x.id,x.kind AS record_kind,x.market_id,m.name AS market_name,x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,x.admissions,x.gross_minor,"
                           "x.currency_code,x.set_at,b.admissions AS admissions_before,(SELECT t.title FROM movie t WHERE t.id=b.movie_id) AS title_before";
                q.from = "industry_record x JOIN market m ON m.id=x.market_id LEFT JOIN movie mv ON mv.id=x.movie_id LEFT JOIN project p ON p.id=mv.project_id LEFT JOIN company co ON co.id=p.lead_company_id "
                         "LEFT JOIN industry_record b ON b.id=x.previous_id";
                if (r.market_id > 0) add_int_filter(q, "x.market_id=?", r.market_id);
                if (r.role != "history") q.where.push_back("NOT EXISTS(SELECT 1 FROM industry_record n WHERE n.previous_id=x.id)");
                q.sorts = {{"market", "x.market_id"}, {"set", "x.set_at"}, {"admissions", "x.admissions"}};
                q.default_sort = r.role == "history" ? "set" : "market";
                q.default_ascending = r.role != "history";
                q.tiebreak = "CASE x.kind WHEN 'first_run' THEN 0 WHEN 'opening_weekend' THEN 1 WHEN 'opening_day' THEN 2 ELSE 3 END,x.id";
                return true;
            }
            if (r.kind == "milestones")
            {
                q.select = "x.id,x.kind AS milestone_kind,x.value,x.reached_at,x.movie_id,mv.title,co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,x.person_id,pe.name AS person_name";
                q.from = "milestone x JOIN movie mv ON mv.id=x.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id LEFT JOIN person pe ON pe.id=x.person_id";
                if (r.role == "mine") q.where.push_back("+co.id=" + player); // from the milestones to their films: there are few of them
                q.sorts = {{"reached", "x.reached_at"}};
                q.default_sort = "reached";
                q.default_ascending = false;
                q.tiebreak = "x.id DESC";
                return true;
            }
            if (r.kind == "showcases")
            {
                const std::string mine = "(s.company_id=" + player + ")";
                q.select = "s.id,s.name,s.company_id AS studio_id,co.name AS studio_name," + mine + " AS is_mine,s.scale,s.booked_at,s.held_at,s.status,s.viewers,s.reception/100 AS reception,"
                           "CASE WHEN " + mine + " THEN s.cost_minor END AS cost_minor,s.currency_code,CASE WHEN s.status='held' OR " + mine + " THEN (SELECT count(*) FROM showcase_item i WHERE i.showcase_id=s.id AND "
                           "(s.status='planned' OR i.outcome='shown')) END AS films";
                q.from = "showcase s JOIN company co ON co.id=s.company_id";
                if (r.entity_id > 0) add_int_filter(q, "s.id=?", r.entity_id);
                if (r.role == "mine") q.where.push_back(mine);
                else if (!r.role.empty()) add_text_param_filter(q, "s.status=?", r.role);
                q.sorts = {{"held", "s.held_at"}, {"viewers", "s.viewers"}};
                q.default_sort = "held";
                q.default_ascending = false;
                q.tiebreak = "s.id DESC";
                return true;
            }
            if (r.kind == "showcase_items")
            {
                if (r.entity_id <= 0) return fail(error_message, "showcase_items requires entity_id (showcase).");
                q.select = "i.id,i.position,i.kind AS item_kind,i.title,i.project_id,(SELECT mv.id FROM movie mv WHERE mv.project_id=i.project_id) AS movie_id," GREENLIGHT_GENRE_NAMES_OF("CASE WHEN p.id IS NOT NULL THEN p.second_genre_code ELSE x.second_genre_code END", ", ") " AS genre_name,i.outcome,i.reaction/100 AS reaction,i.note,"
                           "f.awareness_gain,f.anticipation_gain,(SELECT count(*) FROM showcase_effect o WHERE o.item_id=i.id) AS markets";
                q.from = "showcase_item i JOIN showcase s ON s.id=i.showcase_id JOIN company co ON co.id=s.company_id LEFT JOIN project p ON p.id=i.project_id LEFT JOIN franchise_film x ON x.id=i.film_id "
                         "LEFT JOIN genre g ON g.code=COALESCE(p.genre_code,x.genre_code) LEFT JOIN showcase_effect f ON f.item_id=i.id AND f.market_id=co.home_market_id";
                add_int_filter(q, "i.showcase_id=?", r.entity_id);
                q.where.push_back("(s.status='held' OR s.company_id=" + player + ")");
                q.where.push_back("(i.outcome<>'dropped' OR s.company_id=" + player + ")");
                q.sorts = {{"position", "i.position"}};
                q.default_sort = "position";
                q.tiebreak = "i.id";
                return true;
            }
            // ---------------------------------------------------------------- T6.2 streaming licences
            // Public: platforms, who streams what and until when, and viewing charts. Private to the player's own films:
            // fees, offers, completion and payments. A platform's mood and forecast are never shown.
            const auto names_of = [](const std::string& table, const std::string& key, const std::string& id)
            {
                return "(SELECT group_concat(nm.name, ', ' ORDER BY nm.id) FROM " + table + " nx JOIN market nm ON nm.id=nx.market_id WHERE nx." + key + "=" + id + ")";
            };
            const auto languages_of = [](const std::string& table, const std::string& key, const std::string& id)
            {
                return "(SELECT group_concat(nl.name, ', ' ORDER BY nl.name) FROM " + table + " nx JOIN language nl ON nl.code=nx.language_code WHERE nx." + key + "=" +
                       id + ")";
            };
            if (r.kind == "platforms")
            {
                q.select =
                    "f.company_id AS id,co.name,mk.name AS market_name,co.reputation,f.executive,g1.name AS genre1_name,g2.name AS genre2_name,f.launched_at,"
                    "(SELECT COALESCE(sum((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id "
                    " ORDER BY s.at_minute DESC LIMIT 1)),0) FROM platform_market pm WHERE pm.platform_id=f.company_id) AS subscribers,"
                    "(SELECT count(*) FROM platform_market pm WHERE pm.platform_id=f.company_id) AS markets,"
                    "(SELECT count(*) FROM rights_grant g WHERE g.grantee_id=f.company_id AND g.state='streaming') AS titles,"
                    "(SELECT count(*) FROM rights_grant g WHERE g.grantee_id=f.company_id AND g.state IN('signed','streaming') AND g.grantor_id=" + player +
                    ") AS my_titles,EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=f.company_id AND o.owner_id=" + player + " AND o.ended_at IS NULL) AS is_mine";
                q.from = "platform_profile f JOIN company co ON co.id=f.company_id JOIN market mk ON mk.id=co.home_market_id JOIN genre g1 ON g1.code=f.genre1 "
                         "JOIN genre g2 ON g2.code=f.genre2";
                q.where.push_back("co.status='active'");
                q.where.push_back("f.launched_at<=(SELECT current_minute FROM career WHERE id=1)");
                if (r.entity_id > 0) add_int_filter(q, "f.company_id=?", r.entity_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"subscribers", "subscribers"}, {"name", "co.name COLLATE NOCASE"}, {"titles", "titles"}, {"mine", "my_titles"}};
                q.default_sort = "subscribers";
                q.default_ascending = false;
                q.tiebreak = "f.company_id";
                return true;
            }
            if (r.kind == "platform_markets")
            {
                q.select =
                    "pm.market_id AS id,pm.platform_id,co.name AS platform_name,mk.name AS market_name,mk.code AS market_code,l.name AS language_name,"
                    "COALESCE((SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id "
                    " ORDER BY s.at_minute DESC LIMIT 1),0) AS subscribers,"
                    "(SELECT s.subscribers FROM platform_subscribers s WHERE s.platform_id=pm.platform_id AND s.market_id=pm.market_id "
                    " ORDER BY s.at_minute DESC LIMIT 1 OFFSET 4) AS subscribers_year_ago,"
                    "(SELECT s.population FROM market_snapshot s WHERE s.market_id=pm.market_id ORDER BY s.at_minute DESC LIMIT 1) AS population";
                q.from = "platform_market pm JOIN company co ON co.id=pm.platform_id JOIN market mk ON mk.id=pm.market_id JOIN language l ON l.code=mk.language_code";
                if (r.entity_id > 0) add_int_filter(q, "pm.platform_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "pm.market_id=?", r.market_id);
                q.sorts = {{"subscribers", "subscribers"}, {"market", "mk.name COLLATE NOCASE"}};
                q.default_sort = "subscribers";
                q.default_ascending = false;
                q.tiebreak = "pm.platform_id,pm.market_id";
                return true;
            }
            if (r.kind == "license_films")
            {
                q.select =
                    "mv.id,mv.id AS movie_id,mv.project_id,mv.title,mv.genre_code AS genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,l.name AS language_name,p.stage,mv.created_at AS finished_at,"
                    GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score") ","
                    "(SELECT r2.release_at FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS release_at,"
                    "(SELECT group_concat(DISTINCT co.name) FROM rights_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.state IN('signed','streaming')) AS platforms,"
                    "(SELECT min(x.ends_at) FROM rights_grant x WHERE x.movie_id=mv.id AND x.state IN('signed','streaming')) AS ends_at,"
                    "(SELECT count(*) FROM license_negotiation n WHERE n.movie_id=mv.id AND n.status='open' AND EXISTS(SELECT 1 FROM license_offer o WHERE o.negotiation_id=n.id)) AS talks,"
                    "(SELECT count(*) FROM license_negotiation n WHERE n.movie_id=mv.id AND n.status='open' AND n.awaiting='producer') AS offers,"
                    "(SELECT COALESCE(sum(lp.amount_minor),0) FROM license_payment lp JOIN rights_grant x ON x.id=lp.grant_id WHERE x.movie_id=mv.id AND +x.grantor_id=" + player +
                    " AND +lp.state='paid') AS earned_minor,"
                    "(SELECT COALESCE(sum(t.views),0) FROM streaming_title t JOIN rights_grant x ON x.id=t.grant_id WHERE x.movie_id=mv.id) AS views,"
                    "(SELECT co.operating_currency FROM company co WHERE co.id=p.lead_company_id) AS currency_code";
                q.from = "movie mv JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code "
                         GREENLIGHT_RESULT_OF("mv.id");
                q.where.push_back("p.lead_company_id=" + player);
                q.where.push_back("p.stage<>'cancelled'");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"finished", "mv.created_at"}, {"title", "mv.title COLLATE NOCASE"}, {"earned", "earned_minor"}, {"views", "views"}, {"offers", "offers"}};
                q.default_sort = "finished";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            if (r.kind == "license_negotiations")
            {
                q.select =
                    "n.id,n.movie_id,mv.title,mv.genre_code AS genre,n.platform_id,co.name AS platform_name,f.executive,n.kind,n.opened_by,n.opened_at,n.status,n.awaiting,"
                    "n.closed_at,n.reason,o.revision,o.from_side,o.is_final,o.fee_minor,o.currency_code,o.exclusive,o.starts_at,o.months,o.payment_plan,o.bonus_bp,"
                    "o.fee_minor*o.bonus_bp/10000 AS bonus_minor,o.bonus_target,o.premiere,o.created_at AS offered_at,o.expires_at,"
                    "CASE WHEN n.status='open' THEN n.awaiting ELSE n.status END AS state,"
                    "(SELECT count(*) FROM license_offer x WHERE x.negotiation_id=n.id AND x.from_side='producer') AS my_rounds,"
                    "(SELECT group_concat(x.market_id, ',' ORDER BY x.market_id) FROM license_offer_market x WHERE x.offer_id=o.id) AS market_ids,"
                    "(SELECT group_concat(x.language_code, ',' ORDER BY x.language_code) FROM license_offer_language x WHERE x.offer_id=o.id) AS language_codes," +
                    names_of("license_offer_market", "offer_id", "o.id") + " AS markets," + languages_of("license_offer_language", "offer_id", "o.id") + " AS languages";
                q.from = "license_negotiation n JOIN license_offer o ON o.negotiation_id=n.id AND o.revision=(SELECT max(x.revision) FROM license_offer x WHERE x.negotiation_id=n.id) "
                         "JOIN movie mv ON mv.id=n.movie_id JOIN company co ON co.id=n.platform_id JOIN platform_profile f ON f.company_id=n.platform_id";
                q.where.push_back("n.producer_id=" + player);
                if (r.role == "open") q.where.push_back("n.status='open'");
                else if (r.role == "waiting") q.where.push_back("n.status='open' AND n.awaiting='producer'");
                else if (r.role == "closed") q.where.push_back("n.status<>'open'");
                if (r.entity_id > 0) add_int_filter(q, "n.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"recent", "o.created_at"}, {"expires", "o.expires_at"}, {"fee", "o.fee_minor"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "n.id DESC";
                return true;
            }
            if (r.kind == "license_offers")
            {
                if (r.entity_id <= 0) return fail(error_message, "license_offers requires entity_id (negotiation).");
                q.select =
                    "o.id,o.revision,o.from_side,o.is_final,o.fee_minor,o.currency_code,o.exclusive,o.starts_at,o.months,o.payment_plan,o.bonus_bp,o.created_at AS offered_at," +
                    names_of("license_offer_market", "offer_id", "o.id") + " AS markets";
                q.from = "license_offer o JOIN license_negotiation n ON n.id=o.negotiation_id";
                q.where.push_back("n.producer_id=" + player);
                add_int_filter(q, "o.negotiation_id=?", r.entity_id);
                q.sorts = {{"revision", "o.revision"}};
                q.default_sort = "revision";
                q.tiebreak = "o.id";
                return true;
            }
            if (r.kind == "rights_grants")
            {
                const std::string mine = "g.grantor_id=" + player;
                q.select =
                    "g.id,g.movie_id,mv.title,mv.genre_code AS genre,g.grantor_id,st.name AS studio_name,g.grantee_id AS platform_id,co.name AS platform_name,"
                    "(" + mine + ") AS is_mine,g.exclusive,g.premiere,g.starts_at,g.ends_at,g.signed_at,g.state,"
                    "CASE WHEN " + mine + " THEN g.fee_minor END AS fee_minor,g.currency_code,"
                    "CASE WHEN " + mine + " THEN (SELECT COALESCE(sum(lp.amount_minor),0) FROM license_payment lp WHERE lp.grant_id=g.id AND +lp.state='paid') END AS paid_minor,"
                    "CASE WHEN " + mine + " THEN g.payment_plan END AS payment_plan,CASE WHEN " + mine + " THEN g.bonus_minor END AS bonus_minor,"
                    "CASE WHEN " + mine + " THEN g.bonus_target END AS bonus_target,CASE WHEN " + mine + " THEN g.bonus_state END AS bonus_state,"
                    "(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) AS views,"
                    "CASE WHEN " + mine + " THEN (SELECT 100*sum(t.completions)/NULLIF(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) END AS completion_pct," +
                    names_of("rights_market", "grant_id", "g.id") + " AS markets," + languages_of("rights_language", "grant_id", "g.id") + " AS languages";
                q.from = "rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN company st ON st.id=g.grantor_id JOIN company co ON co.id=g.grantee_id";
                q.where.push_back("g.state<>'draft'");
                if (r.role == "mine") q.where.push_back(mine);
                else if (r.role == "live") q.where.push_back("g.state IN('signed','streaming')");
                if (r.entity_id > 0) add_int_filter(q, "g.id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM rights_market x WHERE x.grant_id=g.id AND x.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"signed", "g.signed_at"}, {"starts", "g.starts_at"}, {"ends", "g.ends_at"}, {"views", "views"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "g.id DESC";
                return true;
            }
            if (r.kind == "platform_titles" || r.kind == "movie_streaming")
            {
                if (r.entity_id <= 0) return fail(error_message, r.kind + " requires entity_id.");
                q.select =
                    "g.id,g.movie_id,mv.title,mv.genre_code AS genre,st.name AS studio_name,g.grantee_id AS platform_id,co.name AS platform_name,g.exclusive,g.starts_at,"
                    "g.ends_at,g.state,(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id) AS views," +
                    names_of("rights_market", "grant_id", "g.id") + " AS markets";
                q.from = "rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN company st ON st.id=g.grantor_id JOIN company co ON co.id=g.grantee_id";
                q.where.push_back("g.state<>'draft'");
                add_int_filter(q, r.kind == "platform_titles" ? "g.grantee_id=?" : "g.movie_id=?", r.entity_id);
                q.sorts = {{"starts", "g.starts_at"}, {"ends", "g.ends_at"}, {"views", "views"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "starts";
                q.default_ascending = false;
                q.tiebreak = "g.id DESC";
                return true;
            }
            if (r.kind == "streaming_chart")
            {
                // The latest full week (Monday to Sunday) of titles in their first half year.
                std::int64_t week_end = 0;
                if (!conn.query_int64("SELECT current_minute-current_minute%10080 FROM career WHERE id=1;", week_end)) return fail(error_message, conn.last_error());
                q.select =
                    "w.grant_id AS id,rank() OVER (ORDER BY w.views DESC) AS place,g.movie_id,mv.title,mv.genre_code AS genre,st.name AS studio_name,co.name AS platform_name,"
                    "(g.grantor_id=" + player + ") AS is_mine,g.starts_at,(" + std::to_string(week_end) + "-g.starts_at+10079)/10080 AS weeks,w.views,"
                    "(SELECT COALESCE(sum(t.views),0) FROM streaming_title t WHERE t.grant_id=g.id" +
                    (r.market_id > 0 ? " AND t.market_id=" + std::to_string(r.market_id) : std::string()) + ") AS views_total," + std::to_string(week_end) + " AS week_until";
                q.from = "(SELECT x.grant_id,sum(x.views) AS views FROM streaming_report x WHERE x.period_end>" + std::to_string(week_end - 10080) + " AND x.period_end<=" +
                         std::to_string(week_end) + " AND x.period_start>=" + std::to_string(week_end - 10080) +
                         (r.market_id > 0 ? " AND x.market_id=" + std::to_string(r.market_id) : std::string()) +
                         " GROUP BY x.grant_id) w JOIN rights_grant g ON g.id=w.grant_id JOIN movie mv ON mv.id=g.movie_id JOIN company st ON st.id=g.grantor_id "
                         "JOIN company co ON co.id=g.grantee_id";
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"views", "w.views"}, {"total", "views_total"}};
                q.default_sort = "views";
                q.default_ascending = false;
                q.tiebreak = "w.grant_id";
                return true;
            }
            if (r.kind == "streaming_reports")
            {
                if (r.entity_id <= 0) return fail(error_message, "streaming_reports requires entity_id (licence).");
                q.select = "x.period_end AS id,x.period_start AS week_from,x.period_end AS week_until,x.views,x.viewing_minutes/60 AS hours,x.completions,"
                           "100*x.completions/NULLIF(x.views,0) AS completion_pct";
                q.from = "(SELECT grant_id,period_end,min(period_start) AS period_start,sum(views) AS views,sum(viewing_minutes) AS viewing_minutes,"
                         "sum(completions) AS completions FROM streaming_report GROUP BY grant_id,period_end) x JOIN rights_grant g ON g.id=x.grant_id";
                q.where.push_back("g.grantor_id=" + player);
                add_int_filter(q, "x.grant_id=?", r.entity_id);
                q.sorts = {{"week", "x.period_end"}};
                q.default_sort = "week";
                q.tiebreak = "x.period_end";
                return true;
            }
            if (r.kind == "license_payments")
            {
                q.select = "lp.id,lp.grant_id,g.movie_id,mv.title,mv.genre_code AS genre,co.name AS platform_name,lp.kind,lp.ordinal,lp.due_at,lp.amount_minor,g.currency_code,lp.state,lp.paid_at";
                q.from = "license_payment lp JOIN rights_grant g ON g.id=lp.grant_id JOIN movie mv ON mv.id=g.movie_id JOIN company co ON co.id=g.grantee_id";
                q.where.push_back("g.grantor_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "lp.grant_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "lp.state=?", r.role);
                q.sorts = {{"due", "lp.due_at"}, {"amount", "lp.amount_minor"}};
                q.default_sort = "due";
                q.tiebreak = "lp.id";
                return true;
            }
            // ---------------------------------------------------------------- T6.2 television, music and merchandise rights
            // Public: the buyers, who holds which right until when, television audiences. Private to the two parties: fees, royalties,
            // offers and sales. A buyer's mood and limit are never shown.
            const std::string right_order = "CASE k.kind WHEN 'satellite' THEN 1 WHEN 'music' THEN 2 WHEN 'merchandise' THEN 3 ELSE 4 END";
            if (r.kind == "rights_buyers")
            {
                q.select =
                    "b.company_id AS id,b.kind,co.name,b.executive,b.market_id,CASE WHEN b.kind='satellite' THEN mk.name ELSE 'Worldwide' END AS market_name,"
                    "g1.name AS genre1_name,g2.name AS genre2_name,b.strength_bp,"
                    "EXISTS(SELECT 1 FROM ownership o WHERE o.company_id=co.id AND o.ended_at IS NULL AND o.owner_id=" + player + ") AS is_mine,"
                    "CASE WHEN b.kind='satellite' THEN (SELECT s.population FROM market_snapshot s WHERE s.market_id=b.market_id ORDER BY s.at_minute DESC LIMIT 1)*b.strength_bp/10000 END AS reach,"
                    "(SELECT count(*) FROM ancillary_grant g WHERE g.grantee_id=b.company_id AND g.state='active') AS titles,"
                    "(SELECT count(*) FROM ancillary_grant g WHERE g.grantee_id=b.company_id AND g.state IN('signed','active') AND g.grantor_id=" + player + ") AS my_titles";
                q.from = "ancillary_buyer b JOIN company co ON co.id=b.company_id JOIN market mk ON mk.id=co.home_market_id JOIN genre g1 ON g1.code=b.genre1 "
                         "JOIN genre g2 ON g2.code=b.genre2";
                q.where.push_back("co.status='active'");
                if (!r.role.empty()) add_text_param_filter(q, "b.kind=?", r.role);
                if (r.entity_id > 0) add_int_filter(q, "b.company_id=?", r.entity_id);
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"kind", "CASE b.kind WHEN 'satellite' THEN 1 WHEN 'music' THEN 2 ELSE 3 END"}, {"name", "co.name COLLATE NOCASE"}, {"reach", "reach"},
                           {"titles", "titles"}, {"strength", "b.strength_bp"}};
                q.default_sort = "kind";
                q.tiebreak = "b.market_id,b.company_id";
                return true;
            }
            if (r.kind == "rights_films")
            {
                const auto live = [&](const char* kind) { return std::string(" FROM ancillary_grant x WHERE x.movie_id=mv.id AND x.kind='") + kind + "' AND x.state IN('signed','active'"; };
                q.select =
                    "mv.id,mv.id AS movie_id,mv.project_id,mv.title,mv.genre_code AS genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,l.name AS language_name,p.stage,mv.created_at AS finished_at,"
                    GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score") ","
                    "(SELECT r2.release_at FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status IN('planned','booking','playing')) AS release_at,"
                    "(SELECT count(*)" + live("satellite") + ")) AS tv_deals,"
                    "(SELECT group_concat(nm.name, ', ' ORDER BY nm.id) FROM ancillary_grant x JOIN ancillary_market xm ON xm.grant_id=x.id JOIN market nm ON nm.id=xm.market_id "
                    " WHERE x.movie_id=mv.id AND x.kind='satellite' AND x.state IN('signed','active')) AS tv_markets,"
                    "(SELECT co.name FROM ancillary_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.kind='music' AND x.state IN('signed','active') "
                    " ORDER BY x.starts_at LIMIT 1) AS music_holder,"
                    "(SELECT group_concat(co.name, ', ') FROM ancillary_grant x JOIN company co ON co.id=x.grantee_id WHERE x.movie_id=mv.id AND x.kind='merchandise' "
                    " AND x.state IN('signed','active')) AS goods_holders,"
                    "(SELECT count(*) FROM ancillary_talk t WHERE t.movie_id=mv.id AND t.status='open' AND EXISTS(SELECT 1 FROM ancillary_offer o WHERE o.talk_id=t.id)) AS talks,"
                    "(SELECT count(*) FROM ancillary_talk t WHERE t.movie_id=mv.id AND t.status='open' AND t.awaiting='seller' AND EXISTS(SELECT 1 FROM ancillary_offer o WHERE o.talk_id=t.id)) AS offers,"
                    "(SELECT COALESCE(sum(ap.amount_minor),0) FROM ancillary_payment ap JOIN ancillary_grant x ON x.id=ap.grant_id WHERE x.movie_id=mv.id AND +x.grantor_id=" + player +
                    " AND +ap.state='paid') AS earned_minor,"
                    "(SELECT co.operating_currency FROM company co WHERE co.id=p.lead_company_id) AS currency_code";
                q.from = "movie mv JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code "
                         GREENLIGHT_RESULT_OF("mv.id");
                q.where.push_back("p.lead_company_id=" + player);
                q.where.push_back("p.stage<>'cancelled'");
                if (r.entity_id > 0) add_int_filter(q, "mv.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"finished", "mv.created_at"}, {"title", "mv.title COLLATE NOCASE"}, {"earned", "earned_minor"}, {"offers", "offers"}};
                q.default_sort = "finished";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            if (r.kind == "rights_talks")
            {
                q.select =
                    "k.id,k.kind,k.movie_id,mv.title,mv.genre_code AS genre,CASE WHEN k.seller_id=" + player + " THEN 'seller' ELSE 'buyer' END AS my_side,"
                    "k.buyer_id,CASE WHEN k.seller_id=" + player + " THEN k.buyer_id ELSE k.seller_id END AS other_id,"
                    "CASE WHEN k.seller_id=" + player + " THEN bu.name ELSE se.name END AS other_name,CASE WHEN k.seller_id=" + player + " THEN b.executive END AS executive,"
                    "k.opened_by,k.opened_at,k.status,k.closed_at,k.reason,o.revision,o.from_side,o.is_final,o.fee_minor,o.currency_code,o.royalty_bp,o.starts_at,o.months,"
                    "o.language_code,nl.name AS language_name,o.created_at AS offered_at,o.expires_at,"
                    "CASE WHEN k.status<>'open' THEN k.status WHEN (k.awaiting='seller')=(k.seller_id=" + player + ") THEN 'mine' ELSE 'theirs' END AS state,"
                    "(SELECT count(*) FROM ancillary_offer x WHERE x.talk_id=k.id AND (x.from_side='seller')=(k.seller_id=" + player + ")) AS my_rounds,"
                    "(SELECT group_concat(x.market_id, ',' ORDER BY x.market_id) FROM ancillary_offer_market x WHERE x.offer_id=o.id) AS market_ids," +
                    names_of("ancillary_offer_market", "offer_id", "o.id") + " AS markets";
                q.from = "ancillary_talk k JOIN ancillary_offer o ON o.talk_id=k.id AND o.revision=(SELECT max(x.revision) FROM ancillary_offer x WHERE x.talk_id=k.id) "
                         "JOIN movie mv ON mv.id=k.movie_id JOIN company se ON se.id=k.seller_id JOIN company bu ON bu.id=k.buyer_id LEFT JOIN ancillary_buyer b ON b.company_id=k.buyer_id "
                         "LEFT JOIN language nl ON nl.code=o.language_code";
                q.where.push_back("(k.seller_id=" + player + " OR k.buyer_id=" + player + ") AND k.kind<>'remake'");
                if (r.role == "open") q.where.push_back("k.status='open'");
                else if (r.role == "waiting") q.where.push_back("k.status='open' AND (k.awaiting='seller')=(k.seller_id=" + player + ")");
                else if (r.role == "closed") q.where.push_back("k.status<>'open'");
                if (r.entity_id > 0) add_int_filter(q, "k.id=?", r.entity_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"recent", "o.created_at"}, {"expires", "o.expires_at"}, {"fee", "o.fee_minor"}, {"title", "mv.title COLLATE NOCASE"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "rights_offers")
            {
                if (r.entity_id <= 0) return fail(error_message, "rights_offers requires entity_id (talk).");
                q.select =
                    "o.id,o.revision,CASE WHEN (o.from_side='seller')=(k.seller_id=" + player + ") THEN 'mine' ELSE 'theirs' END AS from_side,o.is_final,o.fee_minor,o.currency_code,"
                    "o.royalty_bp,o.starts_at,o.months,o.created_at AS offered_at," + names_of("ancillary_offer_market", "offer_id", "o.id") + " AS markets";
                q.from = "ancillary_offer o JOIN ancillary_talk k ON k.id=o.talk_id";
                q.where.push_back(player + " IN(k.seller_id,k.buyer_id)");
                add_int_filter(q, "o.talk_id=?", r.entity_id);
                q.sorts = {{"revision", "o.revision"}};
                q.default_sort = "revision";
                q.tiebreak = "o.id";
                return true;
            }
            if (r.kind == "rights_deals" || r.kind == "movie_rights")
            {
                const std::string party = "(" + player + " IN(k.grantor_id,k.grantee_id))";
                const std::string mine = "k.grantor_id=" + player;
                q.select =
                    "k.id,k.kind,k.movie_id,mv.title,mv.genre_code AS genre,k.grantor_id,st.name AS studio_name,k.grantee_id AS buyer_id,co.name AS buyer_name,"
                    + party + " AS is_party,(" + mine + ") AS is_mine,CASE WHEN " + party + " THEN CASE WHEN " + mine + " THEN 'seller' ELSE 'buyer' END END AS my_side,"
                    "k.starts_at,k.ends_at,k.signed_at,k.state,k.currency_code,CASE WHEN " + party + " THEN k.fee_minor END AS fee_minor,"
                    "CASE WHEN " + party + " THEN k.royalty_bp END AS royalty_bp,CASE WHEN k.grantee_id=" + player + " THEN k.buyer_fee_minor END AS cost_minor,k.buyer_currency,"
                    "CASE WHEN " + party + " THEN (SELECT COALESCE(sum(ap.amount_minor),0) FROM ancillary_payment ap WHERE ap.grant_id=k.id AND +ap.state='paid') END AS paid_minor,"
                    "CASE WHEN " + party + " OR k.kind='satellite' THEN pf.units END AS units,CASE WHEN " + mine + " THEN pf.receipts_minor END AS receipts_minor,"
                    "CASE WHEN " + mine + " THEN pf.royalty_minor END AS royalty_minor,"
                    "CASE WHEN " + mine + " AND k.royalty_bp>0 AND k.fee_minor>0 THEN min(10000,COALESCE(pf.royalty_minor,0)*10000/k.fee_minor) END AS recouped_bp,"
                    "(SELECT count(*) FROM tv_airing a WHERE a.grant_id=k.id) AS airings,"
                    "CASE WHEN k.kind='satellite' AND k.state='active' THEN (SELECT min(e.due_minute) FROM scheduled_event e WHERE e.kind='ancillary.airing' AND e.subject_id=k.id "
                    " AND e.state='pending') END AS next_airing_at,"
                    "nl.name AS language_name,k.language_code,"
                    "CASE WHEN k.kind='music' THEN 'Worldwide' ELSE " + names_of("ancillary_market", "grant_id", "k.id") + " END AS markets";
                q.from = "ancillary_grant k JOIN movie mv ON mv.id=k.movie_id JOIN company st ON st.id=k.grantor_id JOIN company co ON co.id=k.grantee_id "
                         "LEFT JOIN ancillary_performance pf ON pf.grant_id=k.id LEFT JOIN language nl ON nl.code=k.language_code";
                q.where.push_back("k.state<>'draft' AND k.kind<>'remake'"); // remakes: only in careers from before T7.2
                if (r.kind == "movie_rights")
                {
                    if (r.entity_id <= 0) return fail(error_message, "movie_rights requires entity_id (film).");
                    add_int_filter(q, "k.movie_id=?", r.entity_id);
                }
                else if (r.entity_id > 0) add_int_filter(q, "k.id=?", r.entity_id);
                if (r.role == "mine") q.where.push_back(party);
                else if (r.role == "live") q.where.push_back("k.state IN('signed','active')");
                else if (!r.role.empty()) add_text_param_filter(q, "k.kind=?", r.role);
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM ancillary_market x WHERE x.grant_id=k.id AND x.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"signed", "k.signed_at"}, {"starts", "k.starts_at"}, {"ends", "k.ends_at"}, {"kind", right_order}, {"title", "mv.title COLLATE NOCASE"}, {"units", "pf.units"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "rights_airings")
            {
                q.select =
                    "a.grant_id*100+a.ordinal AS id,a.grant_id,a.ordinal,a.aired_at,a.viewers,a.rating_bp,k.movie_id,mv.title,mv.genre_code AS genre,st.name AS studio_name,"
                    "co.name AS buyer_name,(k.grantor_id=" + player + ") AS is_mine," + names_of("ancillary_market", "grant_id", "k.id") + " AS markets";
                q.from = "tv_airing a JOIN ancillary_grant k ON k.id=a.grant_id JOIN movie mv ON mv.id=k.movie_id JOIN company st ON st.id=k.grantor_id JOIN company co ON co.id=k.grantee_id";
                if (r.entity_id > 0) add_int_filter(q, "a.grant_id=?", r.entity_id);
                else q.where.push_back("a.aired_at>(SELECT current_minute FROM career WHERE id=1)-43200"); // the past 30 days
                if (r.market_id > 0) add_int_filter(q, "EXISTS(SELECT 1 FROM ancillary_market x WHERE x.grant_id=k.id AND x.market_id=?)", r.market_id);
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"aired", "a.aired_at"}, {"viewers", "a.viewers"}, {"rating", "a.rating_bp"}};
                q.default_sort = "aired";
                q.default_ascending = false;
                q.tiebreak = "a.grant_id DESC,a.ordinal DESC";
                return true;
            }
            if (r.kind == "rights_statements")
            {
                if (r.entity_id <= 0) return fail(error_message, "rights_statements requires entity_id (deal).");
                q.select = "s.period_end AS id,s.period_start AS sold_from,s.period_end AS sold_until,s.units,s.receipts_minor,s.royalty_minor,s.paid_minor,k.currency_code";
                q.from = "ancillary_statement s JOIN ancillary_grant k ON k.id=s.grant_id";
                q.where.push_back("k.grantor_id=" + player);
                add_int_filter(q, "s.grant_id=?", r.entity_id);
                q.sorts = {{"period", "s.period_end"}, {"units", "s.units"}};
                q.default_sort = "period";
                q.tiebreak = "s.period_end";
                return true;
            }
            if (r.kind == "rights_payments")
            {
                q.select = "ap.id,ap.grant_id,k.kind AS right_kind,k.movie_id,mv.title,mv.genre_code AS genre,co.name AS buyer_name,ap.kind,ap.ordinal,ap.due_at,ap.amount_minor,k.currency_code,ap.state,ap.paid_at";
                q.from = "ancillary_payment ap JOIN ancillary_grant k ON k.id=ap.grant_id JOIN movie mv ON mv.id=k.movie_id JOIN company co ON co.id=k.grantee_id";
                q.where.push_back("k.grantor_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "ap.grant_id=?", r.entity_id);
                if (!r.role.empty()) add_text_param_filter(q, "ap.state=?", r.role);
                q.sorts = {{"due", "ap.due_at"}, {"amount", "ap.amount_minor"}};
                q.default_sort = "due";
                q.tiebreak = "ap.id";
                return true;
            }
            // ---------------------------------------------------------------- T5 career standing
            // ---------------------------------------------------------------- T6.3 franchises (ADR 0014)
            // A rival's film appears once it was announced, greenlit or finished; its plans before that are its own business.
            if (r.kind == "franchises")
            {
                const std::string known = "(f.owner_id=" + player + " OR x.announced_at IS NOT NULL OR xm.id IS NOT NULL OR xl.greenlit_at IS NOT NULL)";
                const std::string films = "FROM franchise_film x LEFT JOIN movie xm ON xm.project_id=x.project_id LEFT JOIN project_plan xl ON xl.project_id=x.project_id "
                                          "WHERE x.franchise_id=f.id AND x.dropped_at IS NULL AND " + known;
                const std::string seen = "FROM franchise_film x JOIN movie xm ON xm.project_id=x.project_id " GREENLIGHT_RESULT_OF("xm.id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND x.franchise_id=f.id";
                const std::string star = "(SELECT c.id FROM story_character c WHERE c.franchise_id=f.id ORDER BY (SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id "
                                         "AND a.role_kind='lead_actor') DESC,c.id LIMIT 1)";
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    "COALESCE((SELECT sum(" + all.of("xm.id", "total") + ") " + seen + "),0) AS total_minor,COALESCE((SELECT sum(" + all.of("xm.id", "cents") + ") " + seen + "),0) AS total_cents," + all.currency() + " AS total_currency,"
                    "(SELECT h.name FROM franchise_phase h WHERE h.franchise_id=f.id AND h.announced_at IS NOT NULL AND h.ended_at IS NULL ORDER BY h.ordinal DESC LIMIT 1) AS phase_name,"
                    "f.id,f.name,f.theme,f.owner_id,co.name AS owner_name,(f.owner_id=" + player + ") AS is_mine,f.origin,f.created_at,f.standing,"
                    "(SELECT count(*) " + seen + ") AS films,(SELECT count(*) " + films + " AND xm.id IS NULL) AS upcoming,"
                    "(SELECT count(*) FROM story_character c WHERE c.franchise_id=f.id) AS characters,"
                    "(SELECT count(*) FROM franchise_phase h WHERE h.franchise_id=f.id) AS phases,"
                    "(SELECT xm.title " + seen + " ORDER BY " GREENLIGHT_RESULT("released_at") " DESC,xm.id DESC LIMIT 1) AS last_title,(SELECT max(" GREENLIGHT_RESULT("released_at") ") " + seen + ") AS last_released_at,"
                    "COALESCE((SELECT sum(" GREENLIGHT_RESULT("admissions") ") " + seen + "),0) AS admissions,"
                    "(SELECT " GREENLIGHT_GENRE_NAMES("x", ", ") " FROM franchise_film x JOIN genre g ON g.code=x.genre_code WHERE x.franchise_id=f.id ORDER BY x.relation='original' DESC,x.id LIMIT 1) AS genre_name,"
                    "(SELECT x.genre_code FROM franchise_film x WHERE x.franchise_id=f.id ORDER BY x.relation='original' DESC,x.id LIMIT 1) AS genre,"
                    "(SELECT c.name FROM story_character c WHERE c.id=" + star + ") AS hero," + last_performer(star, "p.name") + " AS hero_actor";
                q.from = "franchise f JOIN company co ON co.id=f.owner_id";
                if (r.role == "mine") q.where.push_back("f.owner_id=" + player);
                else if (r.role == "industry") q.where.push_back("f.owner_id<>" + player);
                else if (r.role == "partners") q.where.push_back("co.status='active' AND EXISTS(SELECT 1 " + seen + ")");
                if (r.entity_id > 0) add_int_filter(q, "f.id=?", r.entity_id);
                add_text_filter(q, "f.name", r.text);
                q.sorts = {{"name", "f.name COLLATE NOCASE"}, {"standing", "f.standing"}, {"films", "films"}, {"admissions", "admissions"},
                           {"owner", "co.name COLLATE NOCASE"}, {"last", "last_released_at"}, {"created", "f.created_at"}, {"total", "total_minor"}};
                q.default_sort = "standing";
                q.default_ascending = false;
                q.tiebreak = "f.id";
                return true;
            }
            if (r.kind == "franchise_films")
            {
                const std::string mine = "f.owner_id=" + player;
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    all.columns("mv.id") + ",x.planned_for,ph.announced_at AS phase_announced_at,CASE WHEN mv.id IS NOT NULL THEN mv.second_genre_code WHEN pr.id IS NOT NULL THEN pr.second_genre_code ELSE x.second_genre_code END AS second_genre,"
                    "x.id,x.franchise_id,f.name AS franchise_name,(" + mine + ") AS is_mine,x.relation,x.follows_id,(SELECT COALESCE(bp.working_title,b.title) FROM franchise_film b "
                    "LEFT JOIN project bp ON bp.id=b.project_id WHERE b.id=x.follows_id) AS follows_title,x.partner_id,pa.name AS partner_name,(pa.owner_id=" + player + ") AS partner_is_mine,"
                    "po.name AS partner_owner,x.continuity,x.story_order,x.phase_id,ph.name AS phase_name,ph.ordinal AS phase_no,COALESCE(mv.title,pr.working_title,x.title) AS title,"
                    "g.code AS genre," GREENLIGHT_GENRE_NAMES_OF("CASE WHEN mv.id IS NOT NULL THEN mv.second_genre_code WHEN pr.id IS NOT NULL THEN pr.second_genre_code ELSE x.second_genre_code END", ", ") " AS genre_name,CASE WHEN x.dropped_at IS NOT NULL THEN 'dropped' WHEN COALESCE(fr.movie_id,hi.movie_id) IS NOT NULL THEN 'released' WHEN mv.id IS NOT NULL THEN 'finished' "
                    "WHEN x.project_id IS NOT NULL THEN 'in_production' WHEN x.announced_at IS NOT NULL THEN 'announced' ELSE 'planned' END AS state,pr.stage,"
                    "CASE WHEN " + mine + " THEN x.project_id END AS project_id,mv.id AS movie_id,x.created_at,x.announced_at,x.dropped_at," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score") "," GREENLIGHT_RESULT_COLUMN("admissions") ","
                    "CASE WHEN " + mine + " THEN x.buzz END AS buzz,"
                    "CASE WHEN x.partner_id IS NULL THEN '' WHEN pa.owner_id=f.owner_id THEN 'own' WHEN NOT " + mine + " THEN '' ELSE COALESCE((SELECT k.state FROM crossover_permit k WHERE k.film_id=x.id "
                    " ORDER BY k.id DESC LIMIT 1),(SELECT 'asked' FROM crossover_talk t WHERE t.film_id=x.id AND t.status='open'),'needed') END AS permit_state,"
                    "CASE WHEN " + mine + " THEN (SELECT k.ends_at FROM crossover_permit k WHERE k.film_id=x.id AND k.state='active') END AS permit_ends_at,"
                    "(x.project_id IS NULL AND x.dropped_at IS NULL AND (x.follows_id IS NULL OR EXISTS(SELECT 1 FROM franchise_film b WHERE b.id=x.follows_id AND b.project_id IS NOT NULL))) AS can_start";
                q.from = "franchise_film x JOIN franchise f ON f.id=x.franchise_id LEFT JOIN franchise pa ON pa.id=x.partner_id LEFT JOIN company po ON po.id=pa.owner_id "
                         "LEFT JOIN franchise_phase ph ON ph.id=x.phase_id LEFT JOIN project pr ON pr.id=x.project_id LEFT JOIN project_plan pl ON pl.project_id=x.project_id "
                         "LEFT JOIN movie mv ON mv.project_id=x.project_id " GREENLIGHT_RESULT_OF("mv.id") "JOIN genre g ON g.code=COALESCE(mv.genre_code,pr.genre_code,x.genre_code)";
                q.where.push_back("(" + mine + " OR x.announced_at IS NOT NULL OR mv.id IS NOT NULL OR pl.greenlit_at IS NOT NULL)");
                if (r.entity_id > 0)
                {
                    q.where.push_back("(x.franchise_id=? OR x.partner_id=?)");
                    q.params.push_back({false, r.entity_id, ""});
                    q.params.push_back({false, r.entity_id, ""});
                }
                else q.where.push_back(mine);
                if (r.role == "open") q.where.push_back("x.project_id IS NULL");
                else if (r.role == "unfinished") q.where.push_back("mv.id IS NULL");
                if (r.role != "all") q.where.push_back("x.dropped_at IS NULL");
                q.sorts = {{"story", "x.continuity,x.story_order"}, {"release", "COALESCE(" GREENLIGHT_RESULT("released_at") ",mv.created_at,9000000000000)"}, {"created", "x.created_at"}};
                q.default_sort = "story";
                q.tiebreak = "x.id";
                return true;
            }
            if (r.kind == "franchise_characters")
            {
                if (r.entity_id <= 0) return fail(error_message, "franchise_characters requires entity_id (franchise).");
                q.select =
                    "c.id,c.franchise_id,c.name,c.gender,c.created_at,(SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id) AS films,"
                    "(SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id AND a.role_kind='lead_actor') AS leads,"
                    "(SELECT count(DISTINCT a.person_id) FROM character_appearance a WHERE a.character_id=c.id) AS performers," +
                    last_performer("c.id", "a.person_id") + " AS performer_id," + last_performer("c.id", "p.name") + " AS performer_name," + last_performer("c.id", "p.status") +
                    " AS performer_status," + last_performer("c.id", "mv.title") + " AS last_title";
                q.from = "story_character c";
                add_int_filter(q, "c.franchise_id=?", r.entity_id);
                q.sorts = {{"films", "films"}, {"name", "c.name COLLATE NOCASE"}};
                q.default_sort = "films";
                q.default_ascending = false;
                q.tiebreak = "c.id";
                return true;
            }
            if (r.kind == "character_appearances")
            {
                if (r.entity_id <= 0) return fail(error_message, "character_appearances requires entity_id (character).");
                q.select = "a.movie_id,mv.title,a.person_id,p.name AS person_name,a.role_kind,a.billing_order," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score");
                q.from = "character_appearance a JOIN movie mv ON mv.id=a.movie_id JOIN person p ON p.id=a.person_id " GREENLIGHT_RESULT_OF("mv.id");
                add_int_filter(q, "a.character_id=?", r.entity_id);
                q.sorts = {{"made", "mv.created_at"}};
                q.default_sort = "made";
                q.tiebreak = "a.movie_id";
                return true;
            }
            if (r.kind == "franchise_parts")
            {
                // Parts in finished films of the franchise that no character has been named for.
                if (r.entity_id <= 0) return fail(error_message, "franchise_parts requires entity_id (franchise).");
                q.select = "mc.id,mv.id AS movie_id,mv.title,mc.person_id,p.name AS person_name,mc.role_kind,mc.billing_order";
                q.from = "franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN movie mv ON mv.project_id=x.project_id JOIN movie_credit mc ON mc.movie_id=mv.id "
                         "AND mc.role_kind IN('lead_actor','supporting_actor') JOIN person p ON p.id=mc.person_id";
                q.where.push_back("f.owner_id=" + player);
                q.where.push_back("NOT EXISTS(SELECT 1 FROM character_appearance a WHERE a.movie_id=mv.id AND a.person_id=mc.person_id)");
                add_int_filter(q, "x.franchise_id=?", r.entity_id);
                q.sorts = {{"made", "mv.created_at"}};
                q.default_sort = "made";
                q.tiebreak = "mc.role_kind,mc.billing_order,mc.id";
                return true;
            }
            if (r.kind == "franchise_phases")
            {
                if (r.entity_id <= 0) return fail(error_message, "franchise_phases requires entity_id (franchise).");
                // A rival's phase is known from the day it was announced.
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select = "h.id,h.ordinal,h.name,(SELECT count(*) FROM franchise_film x WHERE x.phase_id=h.id AND x.dropped_at IS NULL) AS films,"
                           "(SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id WHERE x.phase_id=h.id) AS made,"
                           "(SELECT count(*) FROM franchise_film x JOIN movie m ON m.project_id=x.project_id " GREENLIGHT_RESULT_OF("m.id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND x.phase_id=h.id) AS shown,"
                           "h.announced_at,h.ended_at,h.outcome,f.owner_id,co.name AS owner_name,(f.owner_id=" + player + ") AS is_mine,f.id AS franchise_id,f.name AS franchise_name,"
                           "(SELECT min(x.planned_for) FROM franchise_film x WHERE x.phase_id=h.id AND x.planned_for IS NOT NULL) AS first_for,"
                           "(SELECT max(x.planned_for) FROM franchise_film x WHERE x.phase_id=h.id AND x.planned_for IS NOT NULL) AS last_for,"
                           "COALESCE((SELECT sum(" + all.of("m.id", "total") + ") FROM franchise_film x JOIN movie m ON m.project_id=x.project_id WHERE x.phase_id=h.id),0) AS total_minor," + all.currency() + " AS total_currency";
                q.from = "franchise_phase h JOIN franchise f ON f.id=h.franchise_id JOIN company co ON co.id=f.owner_id";
                q.where.push_back("(f.owner_id=" + player + " OR h.announced_at IS NOT NULL)");
                add_int_filter(q, "h.franchise_id=?", r.entity_id);
                q.sorts = {{"order", "h.ordinal"}};
                q.default_sort = "order";
                q.tiebreak = "h.id";
                return true;
            }
            if (r.kind == "franchise_history")
            {
                if (r.entity_id <= 0) return fail(error_message, "franchise_history requires entity_id (franchise).");
                q.select = "s.id,s.at_minute AS changed_at,s.reason,s.before_standing,s.after_standing,COALESCE(mv.title,x.title) AS title,x.relation";
                q.from = "franchise_standing s JOIN franchise_film x ON x.id=s.film_id LEFT JOIN movie mv ON mv.project_id=x.project_id";
                add_int_filter(q, "s.franchise_id=?", r.entity_id);
                q.sorts = {{"at", "s.at_minute"}};
                q.default_sort = "at";
                q.tiebreak = "s.id";
                return true;
            }
            if (r.kind == "franchise_candidates")
            {
                // Own finished films a franchise can grow out of.
                q.select = "mv.id,mv.title," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("audience_score") "," GREENLIGHT_RESULT_COLUMN("admissions") ",(SELECT p.name FROM movie_credit mc JOIN person p ON p.id=mc.person_id "
                           "WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' AND mc.billing_order=1) AS lead_actor";
                q.from = "movie mv JOIN project pr ON pr.id=mv.project_id JOIN genre g ON g.code=mv.genre_code " GREENLIGHT_RESULT_OF("mv.id");
                q.where.push_back(own_project);
                q.where.push_back("NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=pr.id)");
                q.sorts = {{"made", "mv.created_at"}, {"score", GREENLIGHT_RESULT("audience_score")}};
                q.default_sort = "made";
                q.default_ascending = false;
                q.tiebreak = "mv.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T7.19 films of two studios
            if (r.kind == "partnerships")
            {
                // Only the player's own: the terms are nobody else's business. Money in the player's currency, but the limit, which stands in the lead's.
                const std::string lead = "(x.lead_id=" + player + ")";
                q.select =
                    "x.id,x.talk_id,x.project_id,mv.id AS movie_id,COALESCE(mv.title,p.working_title) AS title," GREENLIGHT_GENRE_NAMES("p", ", ") " AS genre_name,p.genre_code AS genre,p.stage,pl.budget_tier,CASE WHEN " + lead +
                    " THEN 'lead' ELSE 'partner' END AS my_side,CASE WHEN " + lead + " THEN x.partner_id ELSE x.lead_id END AS other_id,CASE WHEN " + lead + " THEN o.name ELSE l.name END AS other_name,"
                    "x.cost_bp,x.income_bp,x.most_minor,x.lead_currency AS most_currency,x.signed_at,x.started_at,x.ends_at,x.ended_at,x.end_reason,x.status,CASE WHEN " + lead + " THEN x.lead_currency ELSE x.partner_currency END AS currency_code,"
                    "CASE WHEN " + lead + " THEN x.paid_minor ELSE x.paid_partner_minor END AS paid_minor,CASE WHEN " + lead + " THEN x.received_minor ELSE x.received_partner_minor END AS received_minor,"
                    "CASE WHEN " + lead + " THEN x.owed_to_lead_minor END AS owed_to_me_minor,CASE WHEN " + lead + " THEN x.owed_to_partner_minor END AS owed_by_me_minor,"
                    "(SELECT k.remaining_minor FROM commitment k WHERE k.source_key='partners:'||x.id AND k.company_id=" + player + " AND k.status='open') AS set_aside_minor,"
                    "r.release_at,r.status AS run_status,r.verdict,(SELECT f.audience_score FROM film_result f WHERE f.run_id=r.id) AS audience_score";
                q.from = "coproduction x JOIN project p ON p.id=x.project_id JOIN project_plan pl ON pl.project_id=p.id JOIN genre g ON g.code=p.genre_code JOIN company l ON l.id=x.lead_id JOIN company o ON o.id=x.partner_id "
                         "LEFT JOIN movie mv ON mv.project_id=p.id LEFT JOIN release_run r ON r.project_id=p.id AND r.kind='original' AND r.status<>'cancelled'";
                q.where.push_back(player + " IN(x.lead_id,x.partner_id)");
                if (r.role == "running") q.where.push_back("x.status<>'ended'");
                else if (r.role == "ended") q.where.push_back("x.status='ended'");
                else if (r.role == "project") add_int_filter(q, "x.project_id=?", r.entity_id);
                if (r.entity_id > 0 && r.role != "project") add_int_filter(q, "x.id=?", r.entity_id);
                q.sorts = {{"signed", "x.signed_at"}, {"title", "title COLLATE NOCASE"}, {"paid", "paid_minor"}, {"received", "received_minor"}};
                q.default_sort = "signed";
                q.default_ascending = false;
                q.tiebreak = "x.id DESC";
                return true;
            }
            if (r.kind == "partner_talks")
            {
                const std::string lead = "(k.lead_id=" + player + ")";
                q.select =
                    "k.id,k.project_id,p.working_title AS title," GREENLIGHT_GENRE_NAMES("p", ", ") " AS genre_name,p.genre_code AS genre,pl.budget_tier,pl.logline,CASE WHEN " + lead + " THEN 'lead' ELSE 'partner' END AS my_side,CASE WHEN " + lead +
                    " THEN k.partner_id ELSE k.lead_id END AS other_id,CASE WHEN " + lead + " THEN o.name ELSE l.name END AS other_name,k.opened_at,k.status,k.closed_at,k.reason,z.revision,z.is_final,z.cost_bp,z.income_bp,"
                    "z.created_at AS offered_at,z.expires_at,CASE WHEN z.from_side='lead' THEN " + lead + " ELSE NOT " + lead + " END AS last_is_mine,"
                    "CASE WHEN k.status<>'open' THEN k.status WHEN (k.awaiting='lead')=" + lead + " THEN 'mine' ELSE 'theirs' END AS state,"
                    "(SELECT count(*) FROM partner_offer y WHERE y.talk_id=k.id AND (y.from_side='lead')=" + lead + ") AS my_rounds," + director_of("p.id") + " AS director," + lead_of("p.id") + " AS lead_actor,"
                    "(SELECT s.estimate_low FROM script_revision s WHERE s.project_id=p.id ORDER BY s.revision_no DESC LIMIT 1) AS script_low,"
                    "(SELECT s.estimate_high FROM script_revision s WHERE s.project_id=p.id ORDER BY s.revision_no DESC LIMIT 1) AS script_high";
                q.from = "partner_talk k JOIN partner_offer z ON z.talk_id=k.id AND z.revision=(SELECT max(y.revision) FROM partner_offer y WHERE y.talk_id=k.id) JOIN project p ON p.id=k.project_id "
                         "JOIN project_plan pl ON pl.project_id=p.id JOIN genre g ON g.code=p.genre_code JOIN company l ON l.id=k.lead_id JOIN company o ON o.id=k.partner_id";
                q.where.push_back(player + " IN(k.lead_id,k.partner_id)");
                if (r.role == "open") q.where.push_back("k.status='open'");
                else if (r.role == "waiting") q.where.push_back("k.status='open' AND (k.awaiting='lead')=" + lead);
                else if (r.role == "project") add_int_filter(q, "k.project_id=?", r.entity_id);
                if (r.entity_id > 0 && r.role != "project") add_int_filter(q, "k.id=?", r.entity_id);
                q.sorts = {{"recent", "z.created_at"}, {"title", "p.working_title COLLATE NOCASE"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "partner_offers")
            {
                if (r.entity_id <= 0) return fail(error_message, "partner_offers requires entity_id (talks).");
                q.select = "z.id,z.revision,z.is_final,z.cost_bp,z.income_bp,z.created_at AS offered_at,z.expires_at,(CASE WHEN z.from_side='lead' THEN k.lead_id ELSE k.partner_id END=" + player + ") AS is_mine";
                q.from = "partner_offer z JOIN partner_talk k ON k.id=z.talk_id";
                q.where.push_back(player + " IN(k.lead_id,k.partner_id)");
                add_int_filter(q, "z.talk_id=?", r.entity_id);
                q.sorts = {{"revision", "z.revision"}};
                q.default_sort = "revision";
                q.tiebreak = "z.id";
                return true;
            }
            if (r.kind == "partner_candidates")
            {
                // Whom the player can ask about a film: public facts, and what they said about it before.
                if (r.entity_id <= 0) return fail(error_message, "partner_candidates requires entity_id (project).");
                const std::string film = std::to_string(r.entity_id);
                const std::string last = "(SELECT t.closed_at FROM partner_talk t WHERE t.project_id=" + film + " AND t.partner_id=co.id AND t.status<>'open' ORDER BY t.id DESC LIMIT 1)";
                q.select =
                    "co.id,co.name,mk.id AS market_id,mk.code AS market_code,mk.name AS market_name,co.reputation,co.founded_at,(co.home_market_id=(SELECT h.home_market_id FROM company h WHERE h.id=" + player + ")) AS same_country,"
                    "(SELECT count(*) FROM project pr WHERE pr.lead_company_id=co.id AND pr.stage IN('released','catalogue')) AS films,"
                    "(SELECT count(*) FROM coproduction x WHERE " + player + " IN(x.lead_id,x.partner_id) AND co.id IN(x.lead_id,x.partner_id)) AS together," + last + " AS last_answer_at";
                q.from = "company co JOIN market mk ON mk.id=co.home_market_id";
                q.where.push_back("co.status='active' AND co.id<>" + player + " AND EXISTS(SELECT 1 FROM company_role cr WHERE cr.company_id=co.id AND cr.role='studio')");
                if (r.market_id > 0) add_int_filter(q, "co.home_market_id=?", r.market_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"reputation", "co.reputation"}, {"name", "co.name COLLATE NOCASE"}, {"films", "films"}, {"country", "mk.name COLLATE NOCASE"}};
                q.default_sort = "reputation";
                q.default_ascending = false;
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "crossover_talks")
            {
                const std::string own = "(k.owner_id=" + player + ")";
                q.select =
                    "k.id,k.film_id,x.title,x.franchise_id AS asker_franchise_id,af.name AS asker_franchise,k.franchise_id,f.name AS franchise_name,CASE WHEN " + own +
                    " THEN 'owner' ELSE 'asker' END AS my_side,CASE WHEN " + own + " THEN k.asker_id ELSE k.owner_id END AS other_id,CASE WHEN " + own +
                    " THEN ask.name ELSE own.name END AS other_name,k.opened_at,k.status,k.closed_at,k.reason,o.revision,o.is_final,o.fee_minor,o.currency_code,o.created_at AS offered_at,"
                    "o.expires_at,CASE WHEN o.from_side='owner' THEN " + own + " ELSE NOT " + own + " END AS last_is_mine,"
                    "CASE WHEN k.status<>'open' THEN k.status WHEN (k.awaiting='owner')=" + own + " THEN 'mine' ELSE 'theirs' END AS state,"
                    "(SELECT count(*) FROM crossover_offer z WHERE z.talk_id=k.id AND (z.from_side='owner')=" + own + ") AS my_rounds,"
                    "p.state AS permit_state,p.ends_at AS permit_ends_at,CASE WHEN " + own + " THEN p.fee_minor ELSE p.holder_fee_minor END AS paid_minor,"
                    "CASE WHEN " + own + " THEN p.currency_code ELSE p.holder_currency END AS paid_currency";
                q.from = "crossover_talk k JOIN crossover_offer o ON o.talk_id=k.id AND o.revision=(SELECT max(z.revision) FROM crossover_offer z WHERE z.talk_id=k.id) "
                         "JOIN franchise_film x ON x.id=k.film_id JOIN franchise af ON af.id=x.franchise_id JOIN franchise f ON f.id=k.franchise_id JOIN company own ON own.id=k.owner_id "
                         "JOIN company ask ON ask.id=k.asker_id LEFT JOIN crossover_permit p ON p.talk_id=k.id";
                q.where.push_back(player + " IN(k.owner_id,k.asker_id)");
                if (r.role == "open") q.where.push_back("k.status='open'");
                else if (r.role == "waiting") q.where.push_back("k.status='open' AND (k.awaiting='owner')=" + own);
                if (r.entity_id > 0) add_int_filter(q, "k.id=?", r.entity_id);
                q.sorts = {{"recent", "o.created_at"}, {"fee", "o.fee_minor"}};
                q.default_sort = "recent";
                q.default_ascending = false;
                q.tiebreak = "k.id DESC";
                return true;
            }
            if (r.kind == "reputation_history")
            {
                // Public: the trade press reports why a studio's standing moved.
                q.select =
                    "h.id,h.company_id,co.name AS company_name,h.at_minute AS changed_at,h.before_rating,h.after_rating,"
                    "h.after_rating-h.before_rating AS change,h.reason,h.run_id,COALESCE(mv.title,amv.title) AS title,r.verdict,f.audience_score,"
                    "ac.name AS award_category,ab.name AS award_body,ae.edition AS award_edition";
                q.from = "reputation_history h JOIN company co ON co.id=h.company_id LEFT JOIN release_run r ON r.id=h.run_id "
                         "LEFT JOIN movie mv ON mv.id=r.movie_id LEFT JOIN film_result f ON f.run_id=h.run_id "
                         "LEFT JOIN award_nomination an ON an.id=h.award_nomination_id LEFT JOIN movie amv ON amv.id=an.movie_id "
                         "LEFT JOIN award_category ac ON ac.id=an.category_id LEFT JOIN award_event ae ON ae.id=ac.award_event_id "
                         "LEFT JOIN award_body ab ON ab.id=ae.body_id";
                if (r.entity_id > 0) add_int_filter(q, "h.company_id=?", r.entity_id);
                else q.where.push_back("h.company_id=" + player);
                q.sorts = {{"at", "h.at_minute"}, {"change", "change"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "h.id DESC";
                return true;
            }
            // ---------------------------------------------------------------- T6.7 the industry over the years
            if (r.kind == "company_profile")
            {
                if (r.entity_id <= 0) return fail(error_message, "company_profile requires entity_id (company).");
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    "COALESCE((SELECT sum(" + all.of("mv.id", "total") + ") FROM project pr JOIN movie mv ON mv.project_id=pr.id WHERE pr.lead_company_id=co.id),0) AS total_minor," + all.currency() + " AS total_currency,"
                    "co.id,co.name,co.status,co.founded_at,co.closed_at,co.reputation,(co.id=" + player + ") AS is_mine,mk.id AS market_id,mk.code AS market_code,mk.name AS market_name,"
                    "(SELECT group_concat(cr.role, ',' ORDER BY cr.role) FROM company_role cr WHERE cr.company_id=co.id) AS roles,"
                    "(SELECT count(DISTINCT mv.id) FROM project pr JOIN movie mv ON mv.project_id=pr.id " GREENLIGHT_RESULT_OF("mv.id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND pr.lead_company_id=co.id) AS films,"
                    "(SELECT COALESCE(sum((SELECT sum(x.admissions) FROM " + showings_of("mv.id") + " x)),0) FROM project pr JOIN movie mv ON mv.project_id=pr.id WHERE pr.lead_company_id=co.id) AS admissions,"
                    "(SELECT CAST(round(avg(" GREENLIGHT_RESULT("audience_score") ")) AS INTEGER) FROM project pr JOIN movie mv ON mv.project_id=pr.id " GREENLIGHT_RESULT_OF("mv.id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND pr.lead_company_id=co.id) AS avg_score,"
                    "(SELECT count(*) FROM project pr WHERE pr.lead_company_id=co.id AND pr.origin='career' AND pr.stage NOT IN('released','catalogue','cancelled')) AS in_the_works,"
                    "(SELECT min(y.place) FROM studio_year y WHERE y.company_id=co.id) AS best_place,"
                    "(SELECT i.person_id FROM industry_change i WHERE i.company_id=co.id AND i.kind='studio_founded') AS founder_id,"
                    "(SELECT p.name FROM industry_change i JOIN person p ON p.id=i.person_id WHERE i.company_id=co.id AND i.kind='studio_founded') AS founder_name,"
                    "(SELECT o.owner_id FROM ownership o WHERE o.company_id=co.id AND o.ended_at IS NULL) AS owner_id,"
                    "(SELECT w.name FROM ownership o JOIN company w ON w.id=o.owner_id WHERE o.company_id=co.id AND o.ended_at IS NULL) AS owner_name,"
                    "(SELECT o.founded_at FROM ownership o WHERE o.company_id=co.id AND o.ended_at IS NULL) AS owned_since,"
                    "(SELECT group_concat(w.name, ', ' ORDER BY o.id) FROM ownership o JOIN company w ON w.id=o.company_id WHERE o.owner_id=co.id AND o.ended_at IS NULL) AS owns,"
                    "(SELECT h.teams FROM effects_house h WHERE h.company_id=co.id) AS effects_teams,"
                    "(SELECT COALESCE(sum(CASE k.level WHEN 1 THEN 1 WHEN 2 THEN 2 ELSE 4 END),0) FROM effects_contract k WHERE k.house_id=co.id AND k.status IN('signed','working')) AS effects_busy,"
                    "(SELECT count(*) FROM effects_contract k WHERE k.house_id=co.id AND k.status='delivered') AS effects_films,"
                    "(SELECT count(*) FROM effects_contract k WHERE k.house_id=co.id AND k.status='delivered' AND k.late_days>0) AS effects_late,"
                    "(SELECT CAST(round(avg(" GREENLIGHT_RESULT("audience_score") ")) AS INTEGER) FROM effects_contract k JOIN movie mv ON mv.project_id=k.project_id " GREENLIGHT_RESULT_OF("mv.id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND k.house_id=co.id AND k.status='delivered') AS effects_score";
                q.from = "company co JOIN market mk ON mk.id=co.home_market_id";
                add_int_filter(q, "co.id=?", r.entity_id);
                q.sorts = {{"id", "co.id"}};
                q.default_sort = "id";
                q.tiebreak = "co.id";
                return true;
            }
            if (r.kind == "studio_years" || r.kind == "studio_ranking")
            {
                // Box office is public; every studio's takings are shown in the player's money, at the rates of the year's end.
                const std::string until = "(SELECT max(s.at_minute) FROM market_snapshot s WHERE s.market_id=co.home_market_id AND s.at_minute<=(CAST(strftime('%s',printf('%04d-01-01',y.year+1)) AS INTEGER)-CAST(strftime('%s','1900-01-01') AS INTEGER))/60)";
                const std::string before = "(SELECT b.place FROM studio_year b WHERE b.company_id=y.company_id AND b.year=y.year-1)";
                q.select =
                    "y.company_id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,co.status,mk.code AS market_code,mk.name AS market_name,y.year,y.place," + before + " AS place_before,"
                    "y.films,y.admissions,CAST(round(y.gross_minor/" + units_of("c") + "/" + per_dollar("co.home_market_id", "c", until) + "*" + per_dollar("hco.home_market_id", "hc", until) + "*" + units_of("hc") +
                    ") AS INTEGER) AS gross_minor,hc.code AS currency_code,y.reputation,y.best_movie_id,mv.title AS best_title";
                q.from = "studio_year y JOIN company co ON co.id=y.company_id JOIN market mk ON mk.id=co.home_market_id JOIN currency c ON c.code=co.operating_currency LEFT JOIN movie mv ON mv.id=y.best_movie_id " + std::string(kHomeMoney);
                if (r.kind == "studio_years")
                {
                    if (r.entity_id <= 0) return fail(error_message, "studio_years requires entity_id (company).");
                    add_int_filter(q, "y.company_id=?", r.entity_id);
                }
                else if (r.entity_id > 0) add_int_filter(q, "y.year=?", r.entity_id);
                else q.where.push_back("y.year=(SELECT max(x.year) FROM studio_year x)");
                if (r.market_id > 0) add_int_filter(q, "co.home_market_id=?", r.market_id);
                add_text_filter(q, "co.name", r.text);
                q.sorts = {{"place", "y.place"}, {"year", "y.year"}, {"admissions", "y.admissions"}, {"films", "y.films"}, {"reputation", "y.reputation"}, {"name", "co.name COLLATE NOCASE"}};
                q.default_sort = r.kind == "studio_years" ? "year" : "place";
                q.default_ascending = r.kind != "studio_years";
                q.tiebreak = "y.place";
                return true;
            }
            if (r.kind == "industry_years")
            {
                q.from = "(SELECT year,sum(films) AS films,sum(admissions) AS admissions FROM studio_year GROUP BY year) y";
                q.select = "y.year,y.films,y.admissions,(SELECT count(*) FROM studio_year x WHERE x.year=y.year) AS studios";
                q.sorts = {{"year", "y.year"}};
                q.default_sort = "year";
                q.default_ascending = false;
                q.tiebreak = "y.year";
                return true;
            }
            if (r.kind == "industry_changes")
            {
                q.select =
                    "i.id,i.kind,i.at_minute AS changed_at,i.market_id,mk.code AS market_code,mk.name AS market_name,i.person_id,i.company_id AS studio_id,COALESCE(p.name,co.name) AS name,p.name AS person_name,co.name AS studio_name,i.value,i.detail,"
                    "(i.at_minute-p.born_at)/525949 AS age,(SELECT pf.profession FROM person_profession pf WHERE pf.person_id=p.id AND pf.is_primary=1) AS profession,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=p.home_market_id ORDER BY pp.at_minute DESC LIMIT 1) AS popularity";
                q.from = "industry_change i JOIN market mk ON mk.id=i.market_id LEFT JOIN person p ON p.id=i.person_id LEFT JOIN company co ON co.id=i.company_id";
                // How many films a rival studio plans at a time is its own business.
                q.where.push_back("i.kind NOT IN('studio_growing','studio_shrinking')");
                if (r.role == "leaving") q.where.push_back("i.kind IN('retiring','retired')");
                else if (r.role == "arriving") q.where.push_back("i.kind IN('newcomer','new_profession')");
                else if (r.role == "studios") q.where.push_back("i.kind IN('studio_founded','studio_closed','effects_founded','effects_closed')");
                else if (!r.role.empty()) add_text_param_filter(q, "i.kind=?", r.role);
                if (r.market_id > 0) add_int_filter(q, "i.market_id=?", r.market_id);
                add_text_filter(q, "COALESCE(p.name,'')||' '||COALESCE(co.name,'')", r.text);
                q.sorts = {{"at", "i.at_minute"}, {"name", "name COLLATE NOCASE"}, {"popularity", "popularity"}};
                q.default_sort = "at";
                q.default_ascending = false;
                q.tiebreak = "i.id DESC";
                return true;
            }
            if (r.kind == "market_years")
            {
                if (r.entity_id <= 0) return fail(error_message, "market_years requires entity_id (market).");
                q.select =
                    "y.year,y.population,y.admissions_per_capita_milli," + visits_sql("y") + " AS visits,"
                    "y.avg_ticket_price_minor,m.currency_code,y.demand_index,y.inflation_bp,y.screens,y.films,y.admissions,y.gross_minor,y.best_movie_id,mv.title AS best_title,y.best_admissions";
                q.from = "market_year y JOIN market m ON m.id=y.market_id LEFT JOIN movie mv ON mv.id=y.best_movie_id";
                add_int_filter(q, "y.market_id=?", r.entity_id);
                q.sorts = {{"year", "y.year"}};
                q.default_sort = "year";
                q.default_ascending = false;
                q.tiebreak = "y.year";
                return true;
            }
            if (r.kind == "studio_board")
            {
                // T7.17: every studio that is open, with its place by each measure, as it stands today. All of it is public.
                Collections all;
                if (!all.read(conn, error_message)) return false;
                std::int64_t now_minute = 0;
                if (!conn.query_int64("SELECT current_minute FROM career WHERE id=1;", now_minute)) return fail(error_message, conn.last_error());
                const std::string year = std::to_string(core::calendar::minute_from_date(core::calendar::CivilDate{core::calendar::date_from_minute(now_minute).year, 1U, 1U}));
                const std::string films =
                    "(SELECT p.lead_company_id AS studio,count(*) AS films,sum(x.admissions) AS admissions,sum(x.total) AS total,sum(x.cents) AS cents,max(x.total) AS best,x.movie_id AS best_movie_id FROM "
                    "(SELECT movie_id,sum(admissions) AS admissions,sum(total) AS total,sum(cents) AS cents FROM " + all.runs("1", "1") + " GROUP BY movie_id) x "
                    "JOIN movie mv ON mv.id=x.movie_id JOIN project p ON p.id=mv.project_id GROUP BY p.lead_company_id)";
                // What was sold since the new year. A run that began this year sold all of it now; of an older one only the days count.
                const std::string this_year =
                    "(SELECT u.studio,sum(u.admissions) AS admissions,CAST(round(sum(u.gross)) AS INTEGER) AS total FROM ("
                    "SELECT lr.producer_id AS studio,rm.admissions_total AS admissions,rm.gross_total_minor*" + all.tables.home_rate + " AS gross FROM release_run lr JOIN release_market rm ON rm.run_id=lr.id "
                    "WHERE lr.release_at>=" + year + " AND +lr.status IN('playing','completed') "
                    "UNION ALL SELECT lr.producer_id,s.admissions,s.gross_minor*" + all.home_rate_of("s.market_id") + " FROM release_run lr JOIN show_day s ON s.run_id=lr.id "
                    "WHERE lr.release_at<" + year + " AND (lr.status='playing' OR lr.ended_at>=" + year + ") AND s.day>=" + year + " AND s.recognized_at IS NOT NULL) u GROUP BY u.studio)";
                const std::string scores =
                    "(SELECT p.lead_company_id AS studio,count(*) AS scored,CAST(round(avg(h.audience_score)*10) AS INTEGER) AS score FROM public_release h JOIN movie mv ON mv.id=h.movie_id JOIN project p ON p.id=mv.project_id GROUP BY p.lead_company_id)";
                const std::string prizes = "(SELECT n.company_id AS studio,count(*) AS prizes FROM award_result ar JOIN award_nomination n ON n.id=ar.nomination_id GROUP BY n.company_id)";
                // Whoever has nothing yet has no place either: otherwise everybody would be the first by prizes on the first day.
                const auto place = [](const std::string& column, const std::string& name) { return ",CASE WHEN t." + column + ">0 THEN rank() OVER (ORDER BY t." + column + " DESC) END AS " + name + "_place"; };
                const auto by = [](const std::string& name) { return "(b." + name + "_place IS NULL),b." + name + "_place"; };
                const std::string enough = std::to_string(kScoredFilms);
                q.select = "b.*";
                q.from =
                    "(SELECT t.*" + place("total_minor", "total") + place("year_minor", "year") + place("admissions", "tickets") + place("films", "films") + place("best_minor", "best") + place("prizes", "prizes") +
                    place("reputation", "reputation") + ",CASE WHEN t.scored>=" + enough + " THEN rank() OVER (PARTITION BY t.scored>=" + enough + " ORDER BY t.score DESC) END AS score_place,"
                    "count(*) OVER () AS studios,sum(t.scored>=" + enough + ") OVER () AS scored_studios FROM (SELECT co.id,co.name,(co.id=" + player + ") AS is_mine,co.home_market_id AS market_id,mk.code AS market_code,mk.name AS market_name,co.founded_at,"
                    "co.reputation,COALESCE(f.films,0) AS films,COALESCE(f.admissions,0) AS admissions,COALESCE(f.total,0) AS total_minor,COALESCE(f.cents,0) AS total_cents,COALESCE(f.best,0) AS best_minor,f.best_movie_id,"
                    "(SELECT bm.title FROM movie bm WHERE bm.id=f.best_movie_id) AS best_title,COALESCE(y.total,0) AS year_minor,COALESCE(y.admissions,0) AS year_admissions,"
                    "(SELECT count(*) FROM release_run o WHERE o.producer_id=co.id AND o.kind='original' AND o.release_at>=" + year + " AND o.status IN('playing','completed')) AS year_films,"
                    "COALESCE(s.scored,0) AS scored,s.score,COALESCE(w.prizes,0) AS prizes,(SELECT ly.place FROM studio_year ly WHERE ly.company_id=co.id AND ly.admissions>0 AND ly.year=(SELECT max(z.year) FROM studio_year z)) AS last_place,"
                    + all.currency() + " AS currency_code FROM company co JOIN company_role ro ON ro.company_id=co.id AND ro.role='studio' JOIN market mk ON mk.id=co.home_market_id LEFT JOIN " + films + " f ON f.studio=co.id LEFT JOIN " +
                    this_year + " y ON y.studio=co.id LEFT JOIN " + scores + " s ON s.studio=co.id LEFT JOIN " + prizes + " w ON w.studio=co.id WHERE co.status='active') t) b";
                q.count_from = "(SELECT co.id,co.name,co.home_market_id AS market_id FROM company co JOIN company_role ro ON ro.company_id=co.id AND ro.role='studio' WHERE co.status='active') b";
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                if (r.entity_id > 0) add_int_filter(q, "b.id=?", r.entity_id);
                add_text_filter(q, "b.name", r.text);
                q.sorts = {{"total", by("total")}, {"year", by("year")}, {"tickets", by("tickets")}, {"films", by("films")}, {"best", by("best")}, {"score", by("score")},
                           {"prizes", by("prizes")}, {"reputation", by("reputation")}, {"name", "b.name COLLATE NOCASE"}};
                q.default_sort = "total";
                q.tiebreak = "b.total_minor DESC,b.id";
                return true;
            }
            if (r.kind == "studio_films")
            {
                // T7.17: the films of one studio that were in cinemas (entity_id; none: the player's), or one film (role "film"), with everything that can earn them a badge.
                Collections all;
                if (!all.read(conn, error_message)) return false;
                if (r.role == "film" && r.entity_id <= 0) return fail(error_message, "studio_films requires entity_id (movie).");
                const std::string which = r.role == "film" ? "=" + std::to_string(r.entity_id)
                                                           : " IN(SELECT m1.id FROM project p1 JOIN movie m1 ON m1.project_id=p1.id WHERE p1.lead_company_id=" + (r.entity_id > 0 ? std::to_string(r.entity_id) : player) + ")";
                const std::string films =
                    "(SELECT v.movie_id,sum(v.admissions) AS admissions,sum(v.total) AS total,sum(v.cents) AS cents,max(v.countries) AS countries," + opened_of("v.movie_id") + " AS opened_at FROM " +
                    all.runs("k.movie_id" + which, "lr.movie_id" + which) + " v GROUP BY v.movie_id)";
                q.select =
                    "x.movie_id AS id,x.movie_id,mv.project_id,mv.title,mv.genre_code AS genre,mv.second_genre_code AS second_genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,p.lead_company_id AS studio_id,"
                    "x.opened_at AS opened_at,x.total AS total_minor,x.cents AS total_cents," + all.currency() + " AS total_currency,x.admissions,x.countries,"
                    "COALESCE(lr.status='playing',0) AS playing,lr.id AS run_id,lr.ended_at,lr.verdict,EXISTS(SELECT 1 FROM release_run b WHERE b.movie_id=x.movie_id AND b.kind='re_release' AND b.status='playing') AS back_now,"
                    "(SELECT count(*) FROM release_run b WHERE b.movie_id=x.movie_id AND b.kind='re_release' AND b.status IN('playing','completed')) AS returns,"
                    "(SELECT min(b.release_at) FROM release_run b WHERE b.movie_id=x.movie_id AND b.kind='re_release' AND b.status IN('playing','completed')) AS returned_at,"
                    "(SELECT max(bk.tickets) FROM booking_milestone bk WHERE bk.run_id=lr.id) AS advance,(SELECT max(bk.reached_at) FROM booking_milestone bk WHERE bk.run_id=lr.id) AS advance_at,"
                    "(SELECT h.audience_score FROM public_release h WHERE h.movie_id=x.movie_id) AS audience_score,(SELECT CAST(avg(v.score) AS INTEGER) FROM press_review v WHERE v.movie_id=x.movie_id) AS critics,"
                    "(SELECT max(v.published_at) FROM press_review v WHERE v.movie_id=x.movie_id) AS reviewed_at,"
                    "(SELECT count(*) FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE n.movie_id=x.movie_id AND c.code<>'jury_prize') AS nominations,"
                    "(SELECT count(*) FROM award_nomination n JOIN award_result ar ON ar.nomination_id=n.id WHERE n.movie_id=x.movie_id) AS prizes,"
                    "(SELECT max(ar.finalized_at) FROM award_nomination n JOIN award_result ar ON ar.nomination_id=n.id WHERE n.movie_id=x.movie_id) AS prized_at,"
                    "(SELECT group_concat(w.name, ', ') FROM (SELECT c.name||', '||b.name||' '||e.edition AS name FROM award_nomination n JOIN award_result ar ON ar.nomination_id=n.id JOIN award_category c ON c.id=n.category_id "
                    "JOIN award_event e ON e.id=c.award_event_id JOIN award_body b ON b.id=e.body_id WHERE n.movie_id=x.movie_id AND c.code IN('best_film','grand_prize') ORDER BY ar.finalized_at,ar.category_id) w) AS best_prizes,"
                    "(SELECT count(*) FROM award_nomination n JOIN award_result ar ON ar.nomination_id=n.id JOIN award_category c ON c.id=n.category_id WHERE n.movie_id=x.movie_id AND c.code IN('best_film','grand_prize')) AS best_prize_count,"
                    "f.name AS franchise_name,ff.relation";
                q.count_from = "(SELECT k.movie_id FROM run_collection k WHERE k.movie_id" + which + " UNION SELECT lr.movie_id FROM release_run lr JOIN release_market rm ON rm.run_id=lr.id WHERE lr.status='playing' AND lr.movie_id" + which +
                               ") x JOIN movie mv ON mv.id=x.movie_id";
                q.from = films + " x JOIN movie mv ON mv.id=x.movie_id JOIN project p ON p.id=mv.project_id JOIN genre g ON g.code=mv.genre_code LEFT JOIN release_run lr ON lr.movie_id=x.movie_id AND lr.kind='original' AND lr.status IN('playing','completed') "
                         "LEFT JOIN franchise_film ff ON ff.project_id=p.id LEFT JOIN franchise f ON f.id=ff.franchise_id";
                add_text_filter(q, "mv.title", r.text);
                q.sorts = {{"total", "x.total"}, {"opened", "x.opened_at"}, {"title", "mv.title COLLATE NOCASE"}, {"admissions", "x.admissions"}, {"score", "audience_score"}, {"prizes", "prizes"}};
                q.default_sort = "total";
                q.default_ascending = false;
                q.tiebreak = "x.movie_id";
                return true;
            }
            if (r.kind == "studio_countries")
            {
                // T7.17: what a studio's films sold in each country, ever (entity_id; none: the player's). One kind of money: at the rates of today.
                Collections all;
                if (!all.read(conn, error_message)) return false;
                const std::string studio = r.entity_id > 0 ? std::to_string(r.entity_id) : player;
                const std::string sold =
                    "(SELECT u.market_id,u.movie_id,sum(u.admissions) AS admissions,sum(u.gross) AS gross FROM ("
                    "SELECT rm.market_id,lr.movie_id,rm.admissions_total AS admissions,rm.gross_total_minor AS gross FROM release_run lr JOIN release_market rm ON rm.run_id=lr.id AND rm.status IN('playing','ended') "
                    "WHERE lr.producer_id=" + studio + " AND +lr.status IN('playing','completed') "
                    "UNION ALL SELECT h.market_id,h.movie_id,h.admissions,h.gross_minor FROM project p JOIN movie mv ON mv.project_id=p.id JOIN historical_release h ON h.movie_id=mv.id WHERE p.lead_company_id=" + studio + ") u GROUP BY u.market_id,u.movie_id)";
                q.select =
                    "x.market_id,mk.code AS market_code,mk.name AS market_name,(mk.id=hco.home_market_id) AS is_home,x.films,x.admissions,x.gross AS gross_minor,mk.currency_code,"
                    "CAST(round(x.gross*" + all.home_rate_of("x.market_id") + ") AS INTEGER) AS worth_minor," + all.currency() + " AS worth_currency,x.best_movie_id,mv.title AS best_title";
                q.from = "(SELECT market_id,count(*) AS films,sum(admissions) AS admissions,sum(gross) AS gross,max(gross) AS best,movie_id AS best_movie_id FROM " + sold +
                         " GROUP BY market_id) x JOIN market mk ON mk.id=x.market_id JOIN movie mv ON mv.id=x.best_movie_id " + std::string(kHomeMoney);
                q.where.push_back("x.admissions>0");
                q.sorts = {{"worth", "worth_minor"}, {"admissions", "x.admissions"}, {"films", "x.films"}, {"market", "x.market_id"}};
                q.default_sort = "worth";
                q.default_ascending = false;
                q.tiebreak = "x.market_id";
                return true;
            }
            // ---------------------------------------------------------------- T5 profiles (public facts only)
            if (r.kind == "movie_profile")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_profile requires entity_id (movie).");
                const std::string latest_run =
                    "(SELECT r2.id FROM release_run r2 WHERE r2.movie_id=mv.id AND r2.status<>'cancelled' ORDER BY r2.id DESC LIMIT 1)";
                Collections all;
                if (!all.read(conn, error_message)) return false;
                q.select =
                    all.columns("mv.id") + "," + all.of("mv.id", "home") + " AS total_home_minor," + all.of("mv.id", "countries") + " AS total_countries," + all.of("mv.id", "admissions") + " AS lifetime_admissions,"
                    "mv.id,mv.title,mv.genre_code AS genre," GREENLIGHT_GENRE_NAMES("mv", ", ") " AS genre_name,l.name AS language_name,mv.runtime_minutes,"
                    "(SELECT f.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_id,"
                    "(SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=pr.id) AS franchise_name,"
                    "(SELECT x.relation FROM franchise_film x WHERE x.project_id=pr.id) AS relation,"
                    "(SELECT c.name FROM coproduction x JOIN company c ON c.id=x.partner_id WHERE x.project_id=pr.id) AS co_partner,(SELECT x.partner_id FROM coproduction x WHERE x.project_id=pr.id) AS co_partner_id,"
                    "co.id AS studio_id,co.name AS studio_name,(co.id=" + player + ") AS is_mine,pr.stage,CASE WHEN co.id=" + player + " THEN pr.id END AS project_id,CASE WHEN hi.movie_id IS NULL THEN mv.created_at END AS finished_at,"
                    "(SELECT pl.logline FROM project_plan pl WHERE pl.project_id=pr.id) AS logline,(SELECT pl.greenlit_at FROM project_plan pl WHERE pl.project_id=pr.id) AS greenlit_at,(SELECT pl.announced_at FROM project_plan pl WHERE pl.project_id=pr.id) AS announced_at,"
                    "CASE WHEN fr.movie_id IS NOT NULL THEN 'release' WHEN hi.movie_id IS NOT NULL THEN 'history' END AS origin,mk.code AS market_code,mk.name AS market_name," GREENLIGHT_RESULT_COLUMN("released_at") "," GREENLIGHT_RESULT_COLUMN("gross_minor") "," GREENLIGHT_RESULT_COLUMN("currency_code") ","
                    GREENLIGHT_RESULT_COLUMN("admissions") "," GREENLIGHT_RESULT_COLUMN("audience_score") ",f.markets AS result_markets,f.total_admissions,f.completed_at," +
                    latest_run + " AS run_id,(SELECT r3.status FROM release_run r3 WHERE r3.id=" + latest_run + ") AS run_status,"
                    "(SELECT r3.release_at FROM release_run r3 WHERE r3.id=" + latest_run + ") AS release_at," + opening("release_at") + " AS opens_at," + opening("kind") + " AS opens_kind," +
                    opening("booking_opens_at") + " AS opens_booking_at,(SELECT count(*) FROM release_market m WHERE m.run_id=" + opening("id") + " AND m.status<>'cancelled') AS opens_countries," +
                    platform_premiere("g.starts_at") + " AS streams_at," + platform_premiere("(SELECT c.name FROM company c WHERE c.id=g.grantee_id)") + " AS streams_on,"
                    "(SELECT k.house_id FROM effects_contract k WHERE k.project_id=pr.id AND k.status='delivered') AS effects_id,"
                    "(SELECT c.name FROM effects_contract k JOIN company c ON c.id=k.house_id WHERE k.project_id=pr.id AND k.status='delivered') AS effects_name,"
                    "(SELECT CAST(avg(v.score) AS INTEGER) FROM press_review v WHERE v.movie_id=mv.id) AS critics,(SELECT count(*) FROM press_review v WHERE v.movie_id=mv.id) AS reviews";
                q.from =
                    "movie mv JOIN project pr ON pr.id=mv.project_id JOIN company co ON co.id=pr.lead_company_id "
                    "JOIN genre g ON g.code=mv.genre_code JOIN language l ON l.code=mv.language_code "
                    GREENLIGHT_RESULT_OF("mv.id") "LEFT JOIN market mk ON mk.id=" GREENLIGHT_RESULT("market_id") " "
                    "LEFT JOIN film_result f ON f.movie_id=mv.id";
                add_int_filter(q, "mv.id=?", r.entity_id);
                q.sorts = {{"id", "mv.id"}};
                q.default_sort = "id";
                q.tiebreak = "mv.id";
                return true;
            }
            if (r.kind == "movie_standing")
            {
                // T7.16: the place of a film among all others by total collection: ever, of its year, of its kind and of its studio.
                if (r.entity_id <= 0) return fail(error_message, "movie_standing requires entity_id (movie).");
                Collections all;
                if (!all.read(conn, error_message)) return false;
                const std::string id = std::to_string(r.entity_id);
                std::int64_t released = 0;
                if (!conn.query_int64(("SELECT COALESCE((SELECT min(v.opened_at) FROM " + showings_of(id) + " v),0);").c_str(), released)) return fail(error_message, conn.last_error());
                const auto new_year = [](std::int32_t year) { return std::to_string(core::calendar::minute_from_date(core::calendar::CivilDate{year, 1U, 1U})); };
                const std::int32_t year = core::calendar::date_from_minute(released).year;
                const std::string span = new_year(year) + " AND " + new_year(year + 1) + "-1";
                const std::string same_year = "x.movie_id IN(SELECT n.movie_id FROM release_run n WHERE n.kind='original' AND n.status<>'cancelled' AND n.release_at BETWEEN " + span + " UNION SELECT n.movie_id FROM historical_release n WHERE n.released_at BETWEEN " + span + ")";
                const std::string better = "x.total>" + all.of(id, "total");
                const std::string same_kind = "mv.genre_code=(SELECT m2.genre_code FROM movie m2 WHERE m2.id=" + id + ")";
                const std::string same_studio = "p.lead_company_id=(SELECT p2.lead_company_id FROM movie m2 JOIN project p2 ON p2.id=m2.project_id WHERE m2.id=" + id + ")";
                const auto place = [&](const std::string& name, const std::string& among) {
                    return "COALESCE(sum(" + among + " AND " + better + "),0)+1 AS " + name + "_place,COALESCE(sum(" + among + "),0) AS " + name + "_films";
                };
                q.select = "s.*," + std::to_string(year) + " AS year,(SELECT g.name FROM movie m3 JOIN genre g ON g.code=m3.genre_code WHERE m3.id=" + id + ") AS genre_name";
                q.from = "(SELECT " + place("ever", "1") + "," + place("year", "(" + same_year + ")") + "," + place("kind", "(" + same_kind + ")") + "," + place("studio", "(" + same_studio + ")") +
                         ",max(x.movie_id=" + id + ") AS counted FROM (SELECT movie_id,sum(total) AS total FROM " + all.runs("1", "1") + " GROUP BY movie_id) x JOIN movie mv ON mv.id=x.movie_id JOIN project p ON p.id=mv.project_id) s";
                q.count_from = "(SELECT 1)";
                q.sorts = {{"place", "s.ever_place"}};
                q.default_sort = "place";
                q.tiebreak = "s.year_place";
                return true;
            }
            if (r.kind == "movie_credits")
            {
                if (r.entity_id <= 0) return fail(error_message, "movie_credits requires entity_id (movie).");
                std::int64_t home = 0;
                if (!player_home_market(conn, home)) return fail(error_message, conn.last_error());
                q.select =
                    "mc.id,mc.person_id,p.name,mc.role_kind,mc.billing_order,mk.code AS market_code,"
                    "COALESCE((SELECT group_concat(c.name, ', ') FROM character_appearance a JOIN story_character c ON c.id=a.character_id WHERE a.movie_id=mc.movie_id AND a.person_id=mc.person_id),mc.character_name) AS character_name,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + std::to_string(home) +
                    " ORDER BY pp.at_minute DESC LIMIT 1) AS popularity";
                q.from = "movie_credit mc JOIN person p ON p.id=mc.person_id JOIN market mk ON mk.id=p.home_market_id";
                add_int_filter(q, "mc.movie_id=?", r.entity_id);
                q.sorts = {{"billing", "CASE mc.role_kind WHEN 'director' THEN 0 WHEN 'lead_actor' THEN 1 WHEN 'writer' THEN 2 WHEN 'supporting_actor' THEN 3 WHEN 'cinematographer' THEN 4 WHEN 'composer' THEN 5 ELSE 6 END,mc.billing_order"}};
                q.default_sort = "billing";
                q.tiebreak = "mc.id";
                return true;
            }
            if (r.kind == "movie_markets")
            {
                // Box office by market is public; terms and receipts stay on the Box Office page for own runs.
                if (r.entity_id <= 0) return fail(error_message, "movie_markets requires entity_id (movie).");
                q.select =
                    "rm.run_id,rm.market_id,mk.code AS market_code,mk.name AS market_name,mk.currency_code,d.name AS distributor_name,"
                    "rm.status,r.kind AS run_kind,r.release_at,rm.ended_at,rm.admissions_total,rm.gross_total_minor,"
                    "CASE WHEN rm.wom IS NULL THEN NULL ELSE rm.wom/100 END AS audience_score";
                q.from = "release_market rm JOIN release_run r ON r.id=rm.run_id JOIN market mk ON mk.id=rm.market_id "
                         "JOIN distribution_contract k ON k.id=rm.contract_id JOIN company d ON d.id=k.distributor_id";
                add_int_filter(q, "r.movie_id=?", r.entity_id);
                q.where.push_back("rm.status<>'cancelled'");
                // "coming": where it opens or returns next; "shown": where it has been in cinemas.
                if (r.role == "coming") q.where.push_back("r.status IN('planned','booking')");
                else if (r.role == "shown") q.where.push_back("r.status NOT IN('planned','booking')");
                q.sorts = {{"admissions", "rm.admissions_total"}, {"market", "mk.id"}};
                q.default_sort = "admissions";
                q.default_ascending = false;
                q.tiebreak = "rm.market_id";
                return true;
            }
            if (r.kind == "person_profile")
            {
                if (r.entity_id <= 0) return fail(error_message, "person_profile requires entity_id (person).");
                std::int64_t home = 0;
                if (!player_home_market(conn, home)) return fail(error_message, conn.last_error());
                const std::string films =
                    "FROM movie_credit mc " GREENLIGHT_RESULT_OF("mc.movie_id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND mc.person_id=p.id";
                q.select =
                    "p.id,p.name,p.gender,(SELECT group_concat(g.name, ', ' ORDER BY s.place) FROM person_speciality s JOIN genre g ON g.code=s.genre_code WHERE s.person_id=p.id) AS specialities,p.status,p.born_at,p.debut_at,p.stops_at,p.retired_at,(COALESCE(p.retired_at,now.current_minute)-p.born_at)/525949 AS age,"
                    "(SELECT i.detail FROM industry_change i WHERE i.person_id=p.id AND i.kind='newcomer') AS came_from,(SELECT i.at_minute FROM industry_change i WHERE i.person_id=p.id AND i.kind='newcomer') AS came_at,"
                    "(SELECT i.company_id FROM industry_change i WHERE i.person_id=p.id AND i.kind='studio_founded') AS founded_id,"
                    "(SELECT c.name FROM industry_change i JOIN company c ON c.id=i.company_id WHERE i.person_id=p.id AND i.kind='studio_founded') AS founded_name,mk.id AS market_id,mk.code AS market_code,mk.name AS market_name,"
                    "(SELECT pf.profession FROM person_profession pf WHERE pf.person_id=p.id AND pf.is_primary=1) AS primary_profession,"
                    "(SELECT group_concat(pf.profession, ',' ORDER BY pf.is_primary DESC, pf.profession) FROM person_profession pf WHERE pf.person_id=p.id) AS professions,"
                    "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + std::to_string(home) +
                    " ORDER BY pp.at_minute DESC LIMIT 1) AS popularity,"
                    "(SELECT count(*) FROM movie_credit mc WHERE mc.person_id=p.id) AS credits,"
                    "(SELECT count(DISTINCT mc.movie_id) " + films + ") AS released_films,"
                    "(SELECT CAST(round(avg(" GREENLIGHT_RESULT("audience_score") ")) AS INTEGER) " + films + ") AS avg_score,"
                    "(SELECT max(" GREENLIGHT_RESULT("audience_score") ") " + films + ") AS best_score,"
                    "(SELECT max(" GREENLIGHT_RESULT("released_at") ") " + films + ") AS last_release_at,"
                    "(SELECT count(*) FROM talent_contract tc WHERE tc.person_id=p.id AND tc.status='active') AS active_contracts,"
                    // What they were paid in their career, in the player's money (T7.16).
                    "COALESCE((SELECT pe.before_minor+pe.earned_minor FROM person_earning pe WHERE pe.person_id=p.id),0) AS earned_minor,COALESCE((SELECT pe.earned_minor FROM person_earning pe WHERE pe.person_id=p.id),0) AS earned_since_minor,"
                    "(SELECT hm.currency_code FROM company hc JOIN market hm ON hm.id=hc.home_market_id WHERE hc.id=now.player_company_id) AS earned_currency,"
                    "EXISTS(SELECT 1 FROM talent_wish w WHERE w.company_id=now.player_company_id AND w.person_id=p.id) AS wished";
                q.from = "person p JOIN market mk ON mk.id=p.home_market_id JOIN career now ON now.id=1";
                add_int_filter(q, "p.id=?", r.entity_id);
                q.sorts = {{"id", "p.id"}};
                q.default_sort = "id";
                q.tiebreak = "p.id";
                return true;
            }
            if (r.kind == "person_specialities")
            {
                // The kinds of film somebody is at home in, with what the public has seen of them there.
                if (r.entity_id <= 0) return fail(error_message, "person_specialities requires entity_id (person).");
                const std::string films = "FROM movie_credit mc JOIN movie mv ON mv.id=mc.movie_id " GREENLIGHT_RESULT_OF("mv.id") "WHERE " GREENLIGHT_RESULT("movie_id") " IS NOT NULL AND mc.person_id=s.person_id AND s.genre_code IN(mv.genre_code,mv.second_genre_code)";
                q.select = "s.genre_code AS genre,g.name AS genre_name,s.place,s.since,(SELECT count(DISTINCT mv.id) " + films + ") AS films,"
                           "(SELECT CAST(round(avg(x.score)) AS INTEGER) FROM (SELECT max(" GREENLIGHT_RESULT("audience_score") ") AS score " + films + " GROUP BY mv.id) x) AS avg_score";
                q.from = "person_speciality s JOIN genre g ON g.code=s.genre_code";
                add_int_filter(q, "s.person_id=?", r.entity_id);
                q.sorts = {{"place", "s.place"}};
                q.default_sort = "place";
                q.tiebreak = "s.place";
                return true;
            }
            if (r.kind == "person_popularity")
            {
                // Latest rating in each market with the change from the snapshot before it.
                if (r.entity_id <= 0) return fail(error_message, "person_popularity requires entity_id (person).");
                const std::string latest =
                    "(SELECT max(x.at_minute) FROM person_popularity x WHERE x.person_id=pp.person_id AND x.market_id=pp.market_id)";
                q.select =
                    "pp.market_id,mk.code AS market_code,mk.name AS market_name,pp.rating,pp.at_minute AS changed_at,"
                    "pp.rating-COALESCE((SELECT y.rating FROM person_popularity y WHERE y.person_id=pp.person_id AND y.market_id=pp.market_id "
                    "AND y.at_minute<pp.at_minute ORDER BY y.at_minute DESC LIMIT 1),pp.rating) AS change,"
                    "(SELECT count(*) FROM person_popularity z WHERE z.person_id=pp.person_id AND z.market_id=pp.market_id) AS snapshots";
                q.from = "person_popularity pp JOIN market mk ON mk.id=pp.market_id";
                add_int_filter(q, "pp.person_id=?", r.entity_id);
                q.where.push_back("pp.at_minute=" + latest);
                q.sorts = {{"rating", "pp.rating"}, {"market", "mk.id"}};
                q.default_sort = "rating";
                q.default_ascending = false;
                q.tiebreak = "pp.market_id";
                return true;
            }
            // ---------------------------------------------------------------- T6.4 awards and festivals (jury scores never leave the engine)
            if (r.kind == "award_editions")
            {
                const std::string in_event =
                    "FROM award_nomination n JOIN award_category c ON c.id=n.category_id WHERE c.award_event_id=e.id AND c.code<>'jury_prize'";
                q.select =
                    "e.id,e.body_id,b.name AS body_name,b.short_name,b.scope,mk.id AS market_id,COALESCE(mk.code,'ALL') AS market_code,"
                    "COALESCE(mk.name,'All markets') AS market_name,e.edition,e.status,e.eligible_from,e.eligible_until,e.reminder_at,"
                    "e.entries_close_at,e.nominations_at,e.opens_at,e.ceremony_at,e.eligible_films,"
                    "(SELECT count(*) FROM award_entry x WHERE x.award_event_id=e.id) AS entries,"
                    "(SELECT count(*) FROM award_entry x WHERE x.award_event_id=e.id AND x.company_id=" + player + ") AS my_entries,"
                    "(SELECT count(*) " + in_event + ") AS nominations,"
                    "(SELECT count(*) " + in_event + " AND n.company_id=" + player + ") AS my_nominations,"
                    "(SELECT count(*) FROM award_result ar JOIN award_nomination n ON n.id=ar.nomination_id JOIN award_category c ON c.id=ar.category_id "
                    "WHERE c.award_event_id=e.id AND n.company_id=" + player + ") AS my_wins,"
                    "(SELECT mv.title FROM award_result ar JOIN award_category c ON c.id=ar.category_id AND c.code IN('best_film','grand_prize') "
                    "JOIN award_nomination n ON n.id=ar.nomination_id JOIN movie mv ON mv.id=n.movie_id WHERE c.award_event_id=e.id) AS best_film";
                q.from = "award_event e JOIN award_body b ON b.id=e.body_id LEFT JOIN market mk ON mk.id=b.market_id";
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                if (r.entity_id > 0) add_int_filter(q, "e.id=?", r.entity_id);
                if (r.role == "open" || r.role == "nominated" || r.role == "complete" || r.role == "skipped") add_text_param_filter(q, "e.status=?", r.role);
                else if (r.role == "decided") q.where.push_back("e.status IN('nominated','complete','skipped')");
                else if (r.role == "national" || r.role == "international" || r.role == "festival") add_text_param_filter(q, "b.scope=?", r.role);
                add_text_filter(q, "b.name", r.text);
                q.sorts = {{"ceremony", "e.ceremony_at"}, {"edition", "e.edition"}, {"market", "mk.id"}, {"entries", "e.entries_close_at"}};
                q.default_sort = "ceremony";
                q.default_ascending = false;
                q.tiebreak = "b.id,e.id";
                return true;
            }
            if (r.kind == "award_nominations" || r.kind == "movie_awards" || r.kind == "person_awards")
            {
                const char* need = r.kind == "award_nominations" ? "award_nominations requires entity_id (award event)."
                                   : r.kind == "movie_awards"    ? "movie_awards requires entity_id (movie)."
                                                                 : "person_awards requires entity_id (person).";
                if (r.entity_id <= 0) return fail(error_message, need);
                // A festival's lineup is one row per film; the prize it won (Grand or Jury Prize) is on that row.
                const std::string won =
                    "CASE WHEN b.scope='festival' THEN (SELECT c2.name FROM award_result r2 JOIN award_nomination n2 ON n2.id=r2.nomination_id "
                    "JOIN award_category c2 ON c2.id=r2.category_id WHERE c2.award_event_id=e.id AND n2.movie_id=n.movie_id ORDER BY c2.display_order LIMIT 1) "
                    "WHEN ar.nomination_id IS NOT NULL THEN c.name END";
                const std::string prize =
                    "CASE WHEN b.scope='festival' THEN (SELECT r2.prize_minor FROM award_result r2 JOIN award_nomination n2 ON n2.id=r2.nomination_id "
                    "JOIN award_category c2 ON c2.id=r2.category_id WHERE c2.award_event_id=e.id AND n2.movie_id=n.movie_id ORDER BY c2.display_order LIMIT 1) "
                    "ELSE ar.prize_minor END";
                const std::string prize_currency =
                    "CASE WHEN b.scope='festival' THEN (SELECT r2.prize_currency_code FROM award_result r2 JOIN award_nomination n2 ON n2.id=r2.nomination_id "
                    "JOIN award_category c2 ON c2.id=r2.category_id WHERE c2.award_event_id=e.id AND n2.movie_id=n.movie_id ORDER BY c2.display_order LIMIT 1) "
                    "ELSE ar.prize_currency_code END";
                q.select =
                    "n.id,e.id AS award_event_id,b.name AS body_name,b.scope,COALESCE(mk.code,'ALL') AS market_code,e.edition,e.status,e.ceremony_at,"
                    "c.id AS category_id,c.code AS category_code,CASE WHEN b.scope='festival' THEN 'In Competition' ELSE c.name END AS category_name,"
                    "c.display_order,c.subject_kind,n.movie_id,mv.title,n.person_id,p.name AS person_name,n.company_id,co.name AS studio_name,"
                    "(n.company_id=" + player + ") AS is_mine,((" + won + ") IS NOT NULL) AS is_winner,(" + won + ") AS prize_name,"
                    "(" + prize + ") AS prize_minor,(" + prize_currency + ") AS prize_currency,"
                    "CASE WHEN (" + won + ") IS NOT NULL THEN CASE WHEN b.scope='festival' THEN (" + won + ") ELSE 'Winner' END "
                    "WHEN b.scope='festival' THEN 'Selected' ELSE 'Nominee' END AS result,"
                    "(SELECT count(*) FROM award_result x JOIN award_category cx ON cx.id=x.category_id WHERE cx.award_event_id=e.id)>0 AS decided";
                q.from = "award_nomination n JOIN award_category c ON c.id=n.category_id JOIN award_event e ON e.id=c.award_event_id "
                         "JOIN award_body b ON b.id=e.body_id LEFT JOIN market mk ON mk.id=b.market_id JOIN movie mv ON mv.id=n.movie_id "
                         "JOIN company co ON co.id=n.company_id LEFT JOIN person p ON p.id=n.person_id LEFT JOIN award_result ar ON ar.nomination_id=n.id";
                q.where.push_back("c.code<>'jury_prize'");
                if (r.kind == "award_nominations") add_int_filter(q, "e.id=?", r.entity_id);
                else if (r.kind == "movie_awards") add_int_filter(q, "n.movie_id=?", r.entity_id);
                else add_int_filter(q, "n.person_id=?", r.entity_id);
                if (r.role == "wins") q.where.push_back("(" + won + ") IS NOT NULL");
                if (r.market_id > 0) add_int_filter(q, "b.market_id=?", r.market_id);
                q.sorts = {{"category", "e.ceremony_at DESC,c.display_order"}, {"wins", "((" + won + ") IS NULL),e.ceremony_at DESC,c.display_order"}, {"ceremony", "e.ceremony_at"}};
                q.default_sort = "category";
                q.tiebreak = "n.id";
                return true;
            }
            if (r.kind == "award_entries")
            {
                // The player's own entries (fees and campaigns are the player's private spending).
                q.select =
                    "x.id,x.award_event_id,b.name AS body_name,b.scope,e.edition,e.status,e.entries_close_at,x.movie_id,mv.title,x.entered_at,"
                    "x.fee_minor,x.campaign_minor,x.currency_code";
                q.from = "award_entry x JOIN award_event e ON e.id=x.award_event_id JOIN award_body b ON b.id=e.body_id JOIN movie mv ON mv.id=x.movie_id";
                q.where.push_back("x.company_id=" + player);
                if (r.entity_id > 0) add_int_filter(q, "x.award_event_id=?", r.entity_id);
                q.sorts = {{"entered", "x.entered_at"}};
                q.default_sort = "entered";
                q.default_ascending = false;
                q.tiebreak = "x.id";
                return true;
            }
            return fail(error_message, "Unknown query kind: " + r.kind);
        }
    }

    bool read_film_places(SqliteConnection& reader, std::map<std::int64_t, FilmPlace>& out, std::string* error_message)
    {
        // Sorted here and not in the database: there every film would carry all its figures through two sorts.
        out.clear();
        Collections all;
        if (!all.read(reader, error_message)) return false;
        struct Film
        {
            std::int64_t movie, total;
            std::int32_t year;
        };
        std::vector<Film> films;
        const std::string sql = "SELECT v.movie_id,sum(v.total)," + opened_of("v.movie_id") + " FROM " + all.runs("1", "1") + " v GROUP BY v.movie_id;";
        auto st = reader.prepare(sql.c_str());
        bool has_row = false, done = false;
        if (!st.is_valid()) return fail(error_message, reader.last_error());
        while (st.step(has_row, done) && has_row) films.push_back(Film{st.column_int64(0), st.column_int64(1), core::calendar::date_from_minute(st.column_int64(2)).year});
        if (!done) return fail(error_message, st.last_error());
        std::sort(films.begin(), films.end(), [](const Film& a, const Film& b) { return a.total != b.total ? a.total > b.total : a.movie < b.movie; });
        struct Year
        {
            std::int64_t films = 0, place = 0, total = -1;
        };
        std::map<std::int32_t, Year> years;
        std::int64_t place = 0, total = -1, n = 0;
        for (const Film& f : films)
        {
            // Films that collected the same share a place.
            ++n;
            if (f.total != total) place = n;
            total = f.total;
            Year& y = years[f.year];
            ++y.films;
            if (f.total != y.total) y.place = y.films;
            y.total = f.total;
            out[f.movie] = FilmPlace{f.year, place, static_cast<std::int64_t>(films.size()), y.place, 0};
        }
        for (auto& entry : out) entry.second.year_films = years[entry.second.year].films;
        return true;
    }

    QueryPage query_page(SqliteConnection& reader, const PageRequest& request)
    {
        QueryPage page;
        page.offset = request.offset;
        if (!reader.is_open())
        {
            page.error = "No career is open.";
            return page;
        }
        if (request.offset < 0 || request.limit < 1 || request.limit > 500)
        {
            page.error = "Invalid page window (offset >= 0, limit 1..500).";
            return page;
        }
        if (request.text.size() > 64U)
        {
            page.error = "Search text is too long.";
            return page;
        }

        QuerySpec q;
        if (!build_spec(reader, request, q, &page.error)) return page;

        std::string sort_key = request.sort.empty() ? q.default_sort : request.sort;
        const auto sort_it = q.sorts.find(sort_key);
        if (sort_it == q.sorts.end())
        {
            page.error = "Unsupported sort '" + sort_key + "' for " + request.kind + ".";
            return page;
        }
        const bool asc = request.sort.empty() ? q.default_ascending : request.ascending;

        std::string where;
        for (std::size_t i = 0; i < q.where.size(); ++i) where += (i == 0U ? " WHERE " : " AND ") + q.where[i];

        {
            const std::string sql = "SELECT count(*) FROM " + (q.count_from.empty() ? q.from : q.count_from) + where + ";";
            auto st = reader.prepare(sql.c_str());
            int idx = 1;
            bool has_row = false;
            bool done = false;
            if (!st.is_valid() || !bind_params(st, q.params, idx) || !st.step(has_row, done) || !has_row)
            {
                page.error = st.is_valid() ? st.last_error() : reader.last_error();
                return page;
            }
            page.total = st.column_int64(0);
        }

        const std::string direction = (asc ? " ASC" : " DESC") + std::string(",") + q.tiebreak;
        std::string limit = " LIMIT ? OFFSET ?;";
        const auto key = row_keys().find(request.kind);
        const std::string order = key == row_keys().end() ? std::string() : order_without_names(sort_it->second, q.select);
        const bool rows_first = !order.empty();
        if (rows_first)
        {
            const std::string find = "SELECT " + key->second + " FROM " + q.from + where + " ORDER BY " + order + direction + limit;
            auto st = reader.prepare(find.c_str());
            int idx = 1;
            bool has_row = false, done = false;
            if (!st.is_valid() || !bind_params(st, q.params, idx) || !st.bind_int64(idx, request.limit) || !st.bind_int64(idx + 1, request.offset))
            {
                page.error = st.is_valid() ? st.last_error() : reader.last_error();
                return page;
            }
            std::string found;
            while (st.step(has_row, done) && has_row) found += (found.empty() ? "" : ",") + std::to_string(st.column_int64(0));
            if (!done)
            {
                page.error = st.last_error();
                return page;
            }
            if (found.empty())
            {
                page.ok = true;
                return page;
            }
            where = " WHERE " + key->second + " IN(" + found + ")";
            limit = ";";
        }

        const std::string sql = "SELECT " + q.select + " FROM " + q.from + where + " ORDER BY " + sort_it->second + direction + limit;
        auto st = reader.prepare(sql.c_str());
        int idx = 1;
        if (!st.is_valid() ||
            (!rows_first && (!bind_params(st, q.params, idx) || !st.bind_int64(idx, request.limit) || !st.bind_int64(idx + 1, request.offset))))
        {
            page.error = st.is_valid() ? st.last_error() : reader.last_error();
            return page;
        }
        const int ncols = st.column_count();
        std::vector<std::string> names;
        for (int c = 0; c < ncols; ++c) names.push_back(st.column_name(c));

        bool has_row = false;
        bool done = false;
        while (st.step(has_row, done) && has_row)
        {
            QueryRow row;
            row.reserve(static_cast<std::size_t>(ncols) + 2U);
            for (int c = 0; c < ncols; ++c)
            {
                QueryValue v;
                const int type = st.column_type(c);
                if (type == SQLITE_INTEGER)
                {
                    v.kind = QueryValue::Kind::Int;
                    v.i = st.column_int64(c);
                }
                else if (type == SQLITE_TEXT)
                {
                    v.kind = QueryValue::Kind::Text;
                    v.s = st.column_text(c);
                }
                row.emplace_back(names[static_cast<std::size_t>(c)], v);
                // Simulation-time columns also get a display date.
                const std::string& name = names[static_cast<std::size_t>(c)];
                if (v.kind == QueryValue::Kind::Int &&
                    (ends_with(name, "_at") || ends_with(name, "_until") || ends_with(name, "_from") || name.rfind("planned_", 0) == 0 ||
                     name == "due_minute"))
                {
                    QueryValue d;
                    d.kind = QueryValue::Kind::Text;
                    d.s = names[static_cast<std::size_t>(c)] == "due_minute" ? core::calendar::format_minute(v.i)
                                                                          : core::calendar::format_date(core::calendar::date_from_minute(v.i));
                    row.emplace_back(names[static_cast<std::size_t>(c)] + "_date", d);
                }
            }
            page.rows.push_back(std::move(row));
        }
        if (!done)
        {
            page.error = st.last_error();
            return page;
        }
        page.ok = true;
        return page;
    }

    bool read_company_cash(SqliteConnection& reader, std::int64_t company_id, std::int64_t& out_minor, std::string* error_message)
    {
        auto st = reader.prepare(
            "SELECT COALESCE(sum(t.balance_minor),0) FROM account a JOIN account_total t ON t.account_id=a.id WHERE a.company_id=? AND a.code='1000';");
        bool has_row = false;
        bool done = false;
        if (!st.is_valid() || !st.bind_int64(1, company_id) || !st.step(has_row, done) || !has_row)
        {
            return fail(error_message, st.is_valid() ? st.last_error() : reader.last_error());
        }
        out_minor = st.column_int64(0);
        return true;
    }

    bool read_career_summary(SqliteConnection& reader, CareerSummary& out, std::string* error_message)
    {
        auto st = reader.prepare(
            "SELECT c.uuid,c.display_name,c.founder_name,c.start_minute,c.current_minute,c.revision,c.player_company_id,"
            "co.home_market_id,m.name,cur.code,cur.symbol,cur.minor_scale,c.world_preset,c.seed,"
            "(SELECT count(*) FROM inbox_item i WHERE i.company_id=c.player_company_id AND i.read_at IS NULL),"
            "(SELECT count(*) FROM decision d JOIN inbox_item i ON i.id=d.inbox_item_id WHERE i.company_id=c.player_company_id AND d.status='pending'),"
            "(SELECT count(*) FROM decision d WHERE d.status='pending' AND d.blocking=1),"
            "(SELECT count(*) FROM market),(SELECT count(*) FROM company),(SELECT count(*) FROM person),(SELECT count(*) FROM movie),"
            "co.reputation,"
            "(SELECT COALESCE(sum(k.remaining_minor),0) FROM commitment k WHERE k.company_id=c.player_company_id AND k.status='open' "
            " AND k.currency_code=co.operating_currency),"
            "(SELECT count(*) FROM release_run r WHERE r.producer_id=c.player_company_id AND r.kind='original' AND r.status IN('playing','completed')) "
            "FROM career c JOIN company co ON co.id=c.player_company_id JOIN market m ON m.id=co.home_market_id "
            "JOIN currency cur ON cur.code=co.operating_currency WHERE c.id=1;");
        bool has_row = false;
        bool done = false;
        if (!st.is_valid() || !st.step(has_row, done) || !has_row)
        {
            return fail(error_message, st.is_valid() ? (st.last_error().empty() ? "Career not found." : st.last_error()) : reader.last_error());
        }
        out.uuid = st.column_text(0);
        out.studio_name = st.column_text(1);
        out.founder_name = st.column_text(2);
        out.start_minute = st.column_int64(3);
        out.current_minute = st.column_int64(4);
        out.revision = st.column_int64(5);
        out.player_company_id = st.column_int64(6);
        out.home_market_id = st.column_int64(7);
        out.home_market_name = st.column_text(8);
        out.currency_code = st.column_text(9);
        out.currency_symbol = st.column_text(10);
        out.minor_scale = st.column_int64(11);
        out.world_preset = st.column_text(12);
        out.seed = st.column_int64(13);
        out.unread_inbox = st.column_int64(14);
        out.pending_decisions = st.column_int64(15);
        out.blocking_decisions = st.column_int64(16);
        out.markets = st.column_int64(17);
        out.companies = st.column_int64(18);
        out.people = st.column_int64(19);
        out.movies = st.column_int64(20);
        out.reputation = st.column_int64(21);
        out.committed_minor = st.column_int64(22);
        out.films_released = st.column_int64(23);

        auto ev = reader.prepare(("SELECT e.due_minute,e.kind FROM scheduled_event e WHERE e.state='pending' AND " +
                                 visible_event("(SELECT player_company_id FROM career WHERE id=1)") + " ORDER BY e.due_minute,e.priority,e.sequence LIMIT 1;").c_str());
        has_row = false;
        done = false;
        if (ev.is_valid() && ev.step(has_row, done) && has_row)
        {
            out.next_event_minute = ev.column_int64(0);
            out.next_event_kind = ev.column_text(1);
        }
        return read_company_cash(reader, out.player_company_id, out.cash_minor, error_message);
    }
}
