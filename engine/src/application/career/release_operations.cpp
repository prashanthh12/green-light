#include "release_operations.h"
#include "awards.h"
#include "businesses.h"
#include "film_collections.h"
#include "film_plan.h"
#include "coproductions.h"
#include "crew.h"
#include "dubbing.h"

#include "cinebook.h"
#include "exchange_rates.h"
#include "franchise_phases.h"
#include "franchises.h"
#include "people_traits.h"
#include "career_outcomes.h"
#include "cast_size.h"
#include "film_shares.h"
#include "premium_formats.h"
#include "rereleases.h"
#include "ancillary_rights.h"
#include "streaming_rights.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/math/wide_arithmetic.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "../../persistence/career/genre_sql.h"
#include "world_data_pack.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;

    namespace
    {
        namespace cal = core::calendar;
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::size_t kFundsPrefix = sizeof("insufficient_funds: ") - 1U;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        OpResult from_error(const std::string& why)
        {
            if (pc::is_insufficient_funds(why)) return OpResult::error("insufficient_funds", why.substr(kFundsPrefix));
            return OpResult::error("failed", why);
        }

        std::string num(std::int64_t v) { return std::to_string(v); }
        std::string js(const std::string& s) { return "\"" + pc::json_escape(s) + "\""; }
        std::string release_group(std::int64_t run_id) { return "release:" + num(run_id); }
        /** 0..10000 rating as the UI shows it: 52.4 */
        std::string points(std::int64_t v) { return num(v / 100) + "." + num((v % 100) / 10); }
        /** Amount in a currency for inbox text: "USD 1,186,379.35". */
        std::string money(SqliteConnection& conn, std::int64_t minor, const std::string& currency)
        {
            std::int64_t scale = 2;
            {
                Sql q(conn, "SELECT minor_scale FROM currency WHERE code=?;");
                q.t(currency);
                if (q.next()) scale = q.col_i(0);
            }
            std::int64_t unit = 1;
            for (std::int64_t i = 0; i < scale; ++i) unit *= 10;
            const bool neg = minor < 0;
            const std::uint64_t mag = neg ? static_cast<std::uint64_t>(-(minor + 1)) + 1U : static_cast<std::uint64_t>(minor);
            std::string whole = std::to_string(mag / static_cast<std::uint64_t>(unit));
            for (int pos = static_cast<int>(whole.size()) - 3; pos > 0; pos -= 3) whole.insert(static_cast<std::size_t>(pos), ",");
            std::string frac;
            if (scale > 0)
            {
                frac = std::to_string(mag % static_cast<std::uint64_t>(unit));
                frac = "." + std::string(static_cast<std::size_t>(scale) - frac.size(), '0') + frac;
            }
            return currency + " " + (neg ? "-" : "") + whole + frac;
        }

        std::int64_t clampv(std::int64_t v, std::int64_t lo, std::int64_t hi) { return v < lo ? lo : (v > hi ? hi : v); }

        std::int64_t isqrt(std::int64_t v)
        {
            if (v <= 0) return 0;
            std::int64_t x = v, y = (x + 1) / 2;
            while (y < x)
            {
                x = y;
                y = (x + v / x) / 2;
            }
            return x;
        }

        /** floor(a * b / c), exact over a 128-bit intermediate (identical on every platform). */
        bool mul_div(std::int64_t a, std::int64_t b, std::int64_t c, std::int64_t& out) { return core::math::mul_div_floor(a, b, c, out); }

        /** Largest-remainder split of `total` in proportion to `weights` (sums exactly to total). */
        std::vector<std::int64_t> apportion(std::int64_t total, const std::vector<std::int64_t>& weights)
        {
            std::vector<std::int64_t> out(weights.size(), 0);
            std::int64_t sum = 0;
            for (std::int64_t w : weights) sum += std::max<std::int64_t>(0, w);
            if (total <= 0 || sum <= 0 || weights.empty()) return out;
            std::vector<std::pair<std::int64_t, std::size_t>> rem;
            std::int64_t given = 0;
            for (std::size_t i = 0; i < weights.size(); ++i)
            {
                const std::int64_t w = std::max<std::int64_t>(0, weights[i]);
                std::int64_t share = 0;
                if (!mul_div(total, w, sum, share)) share = 0; // cannot happen: w <= sum, so share <= total
                out[i] = share;
                given += share;
                rem.emplace_back(core::math::mul_mod(total, w, sum), i);
            }
            std::stable_sort(rem.begin(), rem.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (std::size_t k = 0; given < total && k < rem.size(); ++k)
            {
                if (weights[rem[k].second] <= 0) continue;
                ++out[rem[k].second];
                ++given;
            }
            for (std::size_t k = 0; given < total && k < out.size(); ++k)
            {
                if (weights[k] > 0)
                {
                    out[k] += total - given;
                    given = total;
                }
            }
            return out;
        }

        // ------------------------------------------------------------ markets and circuits
        struct MarketParams
        {
            std::int64_t id = 0;
            std::string code;
            std::string name;
            std::string currency;
            std::string language;
            std::int64_t population = 0;
            std::int64_t adm_milli = 0;
            std::int64_t price = 1;
            std::int64_t demand_index = 0;
            std::int64_t tax_bp = 0;
            std::int64_t background = 1;
            bool realistic = false; // since ADR 0019 (t6-demand-2)
            std::int64_t openness_bp = 10000;      // to films in another language
            std::int64_t same_language_bp = 10000; // and to films from elsewhere in their own
            bool by_country = false; // films travel as far as the language they are in (t6-countries-1)
            /** Most people who would ever go to the same film. */
            std::int64_t most_people() const
            {
                return std::max<std::int64_t>(1, std::min(population / 100 * kMostPeoplePct, population / 1000 * adm_milli / 10000 * demand_index / kMostPeopleOfYear));
            }
        };

        bool load_markets(SqliteConnection& conn, std::map<std::int64_t, MarketParams>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT m.id,m.code,m.name,m.currency_code,m.language_code,s.population,s.admissions_per_capita_milli,"
                "s.avg_ticket_price_minor,s.demand_index,x.ticket_tax_bp,x.background_attraction,x.rule_version_id=?,"
                "EXISTS(SELECT 1 FROM rule_version v WHERE v.id=?) "
                "FROM market m JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) "
                "JOIN market_exhibition x ON x.market_id=m.id ORDER BY m.id;");
            q.i(kRuleEvents).i(kRuleCountries);
            while (q.next())
            {
                MarketParams m;
                m.id = q.col_i(0);
                m.code = q.col_t(1);
                m.name = q.col_t(2);
                m.currency = q.col_t(3);
                m.language = q.col_t(4);
                m.population = q.col_i(5);
                m.adm_milli = q.col_i(6);
                m.price = std::max<std::int64_t>(1, q.col_i(7));
                m.demand_index = q.col_i(8);
                m.tax_bp = q.col_i(9);
                m.background = std::max<std::int64_t>(1, q.col_i(10));
                m.realistic = q.col_i(11) != 0;
                const MarketTemplate* country = m.realistic ? find_market_template(m.code) : nullptr;
                if (country != nullptr && q.col_i(12) == 0) m.openness_bp = foreign_films_before(*country);
                if (country != nullptr && q.col_i(12) != 0)
                {
                    m.openness_bp = country->foreign_films_bp;
                    m.same_language_bp = country->same_language_bp;
                    m.by_country = true;
                }
                out[m.id] = m;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::int64_t annual_admissions(const MarketParams& m) { return m.population / 1000 * m.adm_milli; }

        /** Cinema admissions available in a market on one day (all films, simulated or not). */
        std::int64_t pool_day(const MarketParams& m, std::int64_t day)
        {
            const std::int64_t yearly = annual_admissions(m) / 10000 * m.demand_index;
            return yearly / 365 * kWeekdayBp[cal::weekday_from_minute(day)] / 10000;
        }

        struct Circuit
        {
            std::int64_t id = 0;
            std::int64_t exhibitor_id = 0;
            std::int64_t market_id = 0;
            std::int64_t screens = 0;
            std::int64_t avg_seats = 0;
            std::int64_t owner_id = 0; // the studio it belongs to (T7.4)
        };

        bool load_circuits(SqliteConnection& conn, std::map<std::int64_t, std::vector<Circuit>>& by_market, std::string* e)
        {
            by_market.clear();
            Sql q(conn,
                "SELECT ci.id,ci.exhibitor_id,ci.market_id,ci.screens,ci.avg_seats,COALESCE(o.owner_id,0) FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id "
                "LEFT JOIN ownership o ON o.company_id=ci.exhibitor_id AND o.ended_at IS NULL WHERE co.status='active' ORDER BY ci.market_id,ci.id;");
            while (q.next()) by_market[q.col_i(2)].push_back(Circuit{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5)});
            return q.ok() ? true : q.fail_into(e);
        }

        /** What the size of a film does for it in one country. */
        struct FilmSize
        {
            std::int64_t event_bp = 0;
            std::int64_t reach_bp = 10000;
        };

        /**
         * A film is as large abroad as its budget is there: what is a mega film
         * at home may be a middling one next to the films of a richer country.
         * It never counts for more than at home. At home in a smaller country
         * it counts for more: the films next to it are smaller too. Films from
         * before the career have no budget class; they count as large ones.
         */
        FilmSize size_in(const std::string& budget_tier, std::int64_t home, std::int64_t market_id, const MoneyByMarket& money)
        {
            BudgetTier tier = BudgetTier::High;
            if (!parse_budget_tier(budget_tier, tier)) return FilmSize{event_scale_bp(BudgetTier::High), reach_bp(BudgetTier::High)};
            const auto from = money.find(home), to = money.find(market_id);
            if (home != market_id && from != money.end() && to != money.end())
            {
                const std::int64_t there = tickets_counted_in(tier_tickets(tier), from->second, to->second) * kForeignSizeBp / 10000;
                while (tier != BudgetTier::Micro && tier_tickets(tier) > there) tier = static_cast<BudgetTier>(tier_index(tier) - 1);
            }
            else if (home == market_id && from != money.end() && from->second.yearly_tickets < kSmallCountryTickets && tier_index(tier) < tier_index(BudgetTier::High))
            {
                tier = static_cast<BudgetTier>(tier_index(tier) + 1);
            }
            return FilmSize{event_scale_bp(tier), reach_bp(tier)};
        }

        // ------------------------------------------------------------ run-market state
        struct RunMarket
        {
            std::int64_t run_id = 0;
            std::int64_t market_id = 0;
            std::int64_t contract_id = 0;
            std::int64_t project_id = 0;
            std::int64_t producer_id = 0;
            std::int64_t distributor_id = 0;
            std::int64_t movie_id = 0;
            std::string run_status;
            std::string status;
            std::int64_t release_at = 0;
            std::int64_t booking_opens_at = 0;
            std::int64_t awareness = 0;
            std::int64_t anticipation = 0;
            std::int64_t star = 0;
            std::int64_t genre_fit = 0;
            std::int64_t language_bp = 10000;
            FilmSize size; // here (ADR 0019)
            std::optional<std::int64_t> wom;
            std::int64_t wom_weight = 0;
            std::int64_t admissions_total = 0;
            std::int64_t gross_total = 0;
            std::int64_t last_week_demand = 0;
            std::int64_t booked = 0, booked_gross = 0;   // tickets held since bookings opened
            std::int64_t advance = 0, advance_gross = 0; // of them, bought before the opening day
            std::optional<std::int64_t> ended_at;
            std::int64_t streams_at = 0; // first day it can be watched at home in this market: streaming or television (0: none)
            std::int64_t runtime = 120;
            std::int64_t quality = 5000; // hidden; used only inside the simulation
            std::string title;
            std::string genre;
            std::string second_genre;
            bool returning = false;                // T6.5: a re-release, with rules of its own
            std::int64_t interest_bp = 10000;      // how curious the market is about seeing it again
            std::int64_t first_people = 0;         // who saw a returning film the first time it ran here (0: it never did)
            std::optional<std::int64_t> print;     // rating of a returning film's print
            std::int64_t weeks = kMaxRunWeeks;     // longest run cinemas give it
            FormatAmounts masters{};    // presentation rating per approved premium master (0: none)
            FormatAmounts preference{}; // share (bp) of the audience whose first choice is each premium format
            bool dirty = false;
            bool sells_out = false; // a day still to come is on course to fill every seat
        };

        bool load_active_run_markets(SqliteConnection& conn, std::vector<RunMarket>& out, std::string* e)
        {
            out.clear();
            MoneyByMarket money;
            if (!load_market_money(conn, money, e)) return false;
            Sql q(conn,
                "SELECT rm.run_id,rm.market_id,rm.contract_id,r.project_id,r.producer_id,c.distributor_id,r.movie_id,r.status,rm.status,"
                "r.release_at,r.booking_opens_at,rm.awareness,rm.anticipation,rm.star_power,rm.genre_fit,rm.language_bp,rm.wom,rm.wom_weight,"
                "rm.admissions_total,rm.gross_total_minor,rm.last_week_demand,rm.ended_at,v.runtime_minutes,"
                "COALESCE((SELECT qa.overall_score FROM quality_assessment qa WHERE qa.movie_id=r.movie_id ORDER BY qa.assessed_at DESC LIMIT 1),5000),"
                "mv.title,mv.genre_code,"
                "COALESCE((SELECT min(home.starts_at) FROM (SELECT g.starts_at FROM rights_grant g JOIN rights_market gm ON gm.grant_id=g.id AND gm.market_id=rm.market_id "
                " WHERE g.movie_id=r.movie_id AND g.state IN('signed','streaming') UNION ALL SELECT x.starts_at FROM ancillary_grant x JOIN ancillary_market xm ON xm.grant_id=x.id "
                " AND xm.market_id=rm.market_id WHERE x.movie_id=r.movie_id AND x.kind='satellite' AND x.state IN('signed','active')) home),0),"
                "r.kind,rm.interest_bp,r.print_rating,r.marathon_id,CASE WHEN r.kind='original' THEN NULL WHEN v.edition='directors_cut' THEN v.presentation "
                "ELSE (SELECT h.audience_score*100 FROM public_release h WHERE h.movie_id=r.movie_id) END,"
                "COALESCE((SELECT pl.budget_tier FROM project_plan pl WHERE pl.project_id=r.project_id),''),(SELECT co.home_market_id FROM company co WHERE co.id=r.producer_id),"
                "CASE WHEN r.kind='original' THEN 0 ELSE max(COALESCE((SELECT h.admissions FROM historical_release h WHERE h.movie_id=r.movie_id AND h.market_id=rm.market_id),0),"
                " COALESCE((SELECT max(fm.admissions_total) FROM release_run fr JOIN release_market fm ON fm.run_id=fr.id AND fm.market_id=rm.market_id WHERE fr.movie_id=r.movie_id "
                " AND fr.kind='original' AND fr.status IN('playing','completed') AND fm.status IN('playing','ended')),0)) END,rm.booked_total,rm.booked_gross_minor,rm.advance_sold,rm.advance_gross_minor,COALESCE(mv.second_genre_code,'') "
                "FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN distribution_contract c ON c.id=rm.contract_id "
                "JOIN movie_version v ON v.id=r.version_id JOIN movie mv ON mv.id=r.movie_id "
                "WHERE r.status IN('planned','booking','playing') ORDER BY rm.run_id,rm.market_id;");
            while (q.next())
            {
                RunMarket r;
                r.run_id = q.col_i(0);
                r.market_id = q.col_i(1);
                r.contract_id = q.col_i(2);
                r.project_id = q.col_i(3);
                r.producer_id = q.col_i(4);
                r.distributor_id = q.col_i(5);
                r.movie_id = q.col_i(6);
                r.run_status = q.col_t(7);
                r.status = q.col_t(8);
                r.release_at = q.col_i(9);
                r.booking_opens_at = q.col_i(10);
                r.awareness = q.col_i(11);
                r.anticipation = q.col_i(12);
                r.star = q.col_i(13);
                r.genre_fit = q.col_i(14);
                r.language_bp = q.col_i(15);
                r.wom = q.col_opt(16);
                r.wom_weight = q.col_i(17);
                r.admissions_total = q.col_i(18);
                r.gross_total = q.col_i(19);
                r.last_week_demand = q.col_i(20);
                r.ended_at = q.col_opt(21);
                r.runtime = q.col_i(22);
                r.quality = q.col_i(23);
                r.title = q.col_t(24);
                r.genre = q.col_t(25);
                r.streams_at = q.col_i(26);
                r.returning = q.col_t(27) == "re_release";
                r.interest_bp = q.col_i(28);
                r.print = q.col_opt(29);
                r.first_people = q.col_i(34);
                r.booked = q.col_i(35);
                r.booked_gross = q.col_i(36);
                r.advance = q.col_i(37);
                r.advance_gross = q.col_i(38);
                r.second_genre = q.col_t(39);
                if (r.returning)
                {
                    r.weeks = q.col_null(30) ? kReturnWeeks : kMarathonWeeks;
                    // Everybody knows what an old film is worth; only a new cut is judged afresh.
                    if (!q.col_null(31)) r.quality = q.col_i(31);
                }
                r.size = size_in(q.col_t(32), q.col_i(33), r.market_id, money);
                if (r.returning) r.size.event_bp = 0; // a film is news once
                out.push_back(std::move(r));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool save_run_market(SqliteConnection& conn, const RunMarket& r, std::string* e)
        {
            Sql u(conn,
                "UPDATE release_market SET status=?,awareness=?,anticipation=?,wom=?,wom_weight=?,admissions_total=?,gross_total_minor=?,"
                "last_week_demand=?,ended_at=?,booked_total=?,booked_gross_minor=?,advance_sold=?,advance_gross_minor=? WHERE run_id=? AND market_id=?;");
            u.t(r.status).i(clampv(r.awareness, 0, 10000)).i(clampv(r.anticipation, 0, 10000)).opt(r.wom).i(r.wom_weight)
                .i(r.admissions_total).i(r.gross_total).i(r.last_week_demand).opt(r.ended_at).i(r.booked).i(r.booked_gross).i(r.advance).i(r.advance_gross)
                .i(r.run_id).i(r.market_id);
            return u.exec(e);
        }

        // ------------------------------------------------------------ demand model
        std::int64_t appeal_of(std::int64_t anticipation, std::int64_t star, std::int64_t genre, const std::optional<std::int64_t>& wom,
                               std::int64_t wom_weight)
        {
            if (!wom.has_value())
            {
                return (anticipation * kWeightAnticipationPct + star * kWeightStarPct + genre * kWeightGenrePct) / 100;
            }
            const std::int64_t eff = (anticipation * kWomPriorWeight + *wom * wom_weight) / (kWomPriorWeight + wom_weight);
            return (eff * kPostWeightWomPct + star * kPostWeightStarPct + genre * kPostWeightGenrePct) / 100;
        }

        std::int64_t novelty_bp(std::int64_t release_at, const std::optional<std::int64_t>& wom, std::int64_t day)
        {
            if (day < release_at) return 10000;
            const std::int64_t days = (day - release_at) / kDay;
            const std::int64_t weeks = std::min<std::int64_t>(days / 7, 60);
            const std::int64_t rem = days % 7;
            const std::int64_t decay = novelty_decay_bp(wom.value_or(5000));
            std::int64_t nk = 10000;
            for (std::int64_t k = 0; k < weeks; ++k) nk = nk * (10000 - decay) / 10000;
            const std::int64_t nk1 = nk * (10000 - decay) / 10000;
            return nk - (nk - nk1) * rem / 7;
        }

        /** Attraction in 1e-8 units of "everyone aware and delighted" (0 .. ~1.2e8): awareness x appeal^2.5. */
        std::int64_t attraction_raw(std::int64_t awareness, std::int64_t appeal, std::int64_t novelty, std::int64_t language_bp,
                                    const std::optional<std::int64_t>& wom)
        {
            const std::int64_t p = clampv(appeal, 0, 10000);
            const std::int64_t p25 = p * p / 10000 * isqrt(p * 10000) / 10000; // appeal^2.5 on the 0..10000 scale
            std::int64_t a = clampv(awareness, 0, 10000) * p25;
            a = a * novelty / 10000;
            a = a * language_bp / 10000;
            a = a * repeat_viewing_bp(wom.value_or(0)) / 10000;
            return a;
        }

        std::int64_t attraction(const RunMarket& r, std::int64_t day)
        {
            if (day < r.release_at) return 0;
            const std::int64_t novelty = r.returning ? return_novelty_bp(r.release_at, day) : novelty_bp(r.release_at, r.wom, day);
            const std::int64_t a = attraction_raw(r.awareness, appeal_of(r.anticipation, r.star, r.genre_fit, r.wom, r.wom_weight), novelty, r.language_bp, r.wom);
            // Some people wait for a streaming date they know about, and most stay home once it has come.
            return a * cinema_after_streaming_bp(r.release_at, r.streams_at, day) / 10000 * r.interest_bp / 10000;
        }

        bool plays_on(const RunMarket& r, std::int64_t day)
        {
            if (r.status != "booking" && r.status != "playing") return false;
            if (day < r.release_at) return false;
            if (r.ended_at.has_value() && day >= *r.ended_at) return false;
            return true;
        }

        /** What an event film pulls beyond its attraction: next to nothing when few know it or like it, many times as much when everybody does. */
        std::int64_t event_pull(std::int64_t a, std::int64_t event_bp) { return a * a / 100'000'000 * kEventDraw * event_bp / 10000; }

        /** Attractions of films in a market on a day, and the extra pull of the events among them. */
        struct Crowd
        {
            std::int64_t plain = 0;
            std::int64_t extra = 0;
        };

        Crowd crowd_from(std::int64_t a, const FilmSize& size, const MarketParams& m)
        {
            if (!m.realistic) return Crowd{a, 0};
            const std::int64_t sized = a * size.reach_bp / 10000;
            return Crowd{sized, event_pull(sized, size.event_bp)};
        }

        /** How many people can come at most (0: no limit). A film that returns lives from those who saw it the first time (ADR 0020). */
        std::int64_t most_people_for(const RunMarket& r, const MarketParams& m)
        {
            if (!m.realistic) return 0;
            return r.returning ? r.first_people : m.most_people();
        }

        Crowd crowd_of(const RunMarket& r, const MarketParams& m, std::int64_t day)
        {
            std::int64_t a = attraction(r, day);
            const std::int64_t most = most_people_for(r, m);
            if (most > 0 && !mul_div(a, std::max<std::int64_t>(0, most - r.admissions_total), most, a)) a = 0; // those who have seen it do not go again
            return crowd_from(a, r.size, m);
        }

        /** Everything playing in a market on a day. */
        Crowd market_attraction(const std::vector<RunMarket>& rms, const MarketParams& m, std::int64_t day)
        {
            Crowd s;
            for (const RunMarket& r : rms)
            {
                if (r.market_id != m.id || !plays_on(r, day)) continue;
                const Crowd c = crowd_of(r, m, day);
                s.plain += c.plain;
                s.extra += c.extra;
            }
            return s;
        }

        /** The part of `whole` that goes to one film, next to all others and to everything else people do. */
        std::int64_t crowd_share(std::int64_t whole, const Crowd& film, const Crowd& others, const MarketParams& m)
        {
            std::int64_t out = 0;
            if (!m.realistic) return mul_div(whole, film.plain, kTrackedCompetitionX * (film.plain + others.plain) + m.background, out) ? out : 0;
            const std::int64_t pull = film.plain + film.extra;
            return pull > 0 && mul_div(whole, pull, pull + kRivalWeight * others.plain + others.extra * kEventCrowdingPct / 100 + m.background, out) ? out : 0;
        }

        std::int64_t demand_for(const RunMarket& r, const MarketParams& m, std::int64_t day, const Crowd& market)
        {
            const Crowd own = crowd_of(r, m, day);
            const Crowd others{std::max<std::int64_t>(0, market.plain - own.plain), std::max<std::int64_t>(0, market.extra - own.extra)};
            const std::int64_t people = crowd_share(pool_day(m, day), own, others, m);
            const std::int64_t most = r.returning ? most_people_for(r, m) : 0;
            return most > 0 ? std::min(people, std::max<std::int64_t>(0, most - r.admissions_total)) : people;
        }

        // ------------------------------------------------------------ public inputs for a film in a market
        struct FilmInputs
        {
            std::int64_t movie_id = 0;
            std::int64_t version_id = 0;
            std::int64_t runtime = 0;
            std::string language;
            std::string genre;
            std::string title;
            std::string budget_tier;
            std::int64_t home = 0; // where its studio is
            std::string second_genre;
            std::int64_t partner_home = 0; // T7.19: where the studio is that pays a part of it
        };

        bool load_film(SqliteConnection& conn, std::int64_t project_id, std::optional<FilmInputs>& out, std::string* e)
        {
            out.reset();
            Sql q(conn,
                "SELECT mv.id,v.id,v.runtime_minutes,v.language_code,mv.genre_code,mv.title,COALESCE((SELECT pl.budget_tier FROM project_plan pl WHERE pl.project_id=mv.project_id),''),(SELECT co.home_market_id FROM project p JOIN company co ON co.id=p.lead_company_id WHERE p.id=mv.project_id),COALESCE(mv.second_genre_code,''),COALESCE((SELECT o.home_market_id FROM coproduction x JOIN company o ON o.id=x.partner_id WHERE x.project_id=mv.project_id AND x.started_at IS NOT NULL),0) FROM movie mv JOIN movie_version v ON v.movie_id=mv.id "
                "WHERE mv.project_id=? AND v.state='approved' AND v.format='2d' ORDER BY v.id LIMIT 1;");
            q.i(project_id);
            if (q.next()) out = FilmInputs{q.col_i(0), q.col_i(1), q.col_i(2), q.col_t(3), q.col_t(4), q.col_t(5), q.col_t(6), q.col_i(7), q.col_t(8), q.col_i(9)};
            return q.ok() ? true : q.fail_into(e);
        }

        /** How much people care for films from elsewhere, whether they are subtitled or dubbed. `home` is where the studio is, `partner` where its partner is, if it has one. */
        std::int64_t foreign_taste(const std::string& language, std::int64_t home, std::int64_t partner, const MarketParams& m)
        {
            if (!m.realistic) return 10000;
            const std::int64_t travels = m.by_country ? language_travels_bp(language) : kNotEnglishBp;
            const std::int64_t taste = language == m.language ? (home == m.id ? 10000 : m.same_language_bp) : m.openness_bp * (language == kWorldLanguage ? 10000 : travels) / 10000;
            return partner == m.id ? partner_taste(taste) : taste;
        }

        /** Distributors dub an event themselves. */
        bool is_event(const FilmSize& size) { return size.event_bp >= kEventMinScaleBp; }

        /** Of those who care for a film in another language, how many can follow it: with subtitles, or with a dub of the studio (T7.13). */
        std::int64_t followers_bp(const MarketParams& m, const FilmSize& size, bool dubbed)
        {
            const std::int64_t usual = is_event(size) ? kForeignEventBp : kForeignLanguageBp;
            return dubbed ? std::max(usual, dubbed_audience_bp(m.code)) : usual;
        }

        std::int64_t language_factor(const FilmInputs& film, const MarketParams& m, const FilmSize& size, bool dubbed)
        {
            const std::int64_t taste = foreign_taste(film.language, film.home, film.partner_home, m);
            return film.language == m.language ? taste : followers_bp(m, size, dubbed) * taste / 10000;
        }

        const char* shown_in(const FilmInputs& film, const MarketParams& m, const FilmSize& size, bool dubbed)
        {
            return film.language == m.language ? "original" : (dubbed || is_event(size) ? "dub" : "subtitles");
        }

        std::int64_t opening_push(std::int64_t reputation, std::int64_t event_bp)
        {
            return std::min<std::int64_t>(10000, release_push_awareness(reputation) + (event_bp >= kEventMinScaleBp ? kEventPushAwareness : 0));
        }

        bool audience_now(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t& awareness,
                          std::int64_t& anticipation, bool& found, std::string* e)
        {
            awareness = 0;
            anticipation = kDefaultAnticipation;
            found = false;
            Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
            q.i(project_id).i(market_id);
            if (q.next())
            {
                awareness = q.col_i(0);
                anticipation = q.col_i(1);
                found = true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        struct CompanyLite
        {
            std::int64_t id = 0;
            std::string name;
            std::int64_t home_market_id = 0;
            std::string currency;
            std::int64_t reputation = 0;
            bool active = false;
            bool distributor = false;
            bool is_player = false;
        };

        bool load_company_lite(SqliteConnection& conn, std::int64_t id, CompanyLite& out, std::string* e)
        {
            out = CompanyLite{};
            Sql q(conn,
                "SELECT c.id,c.name,c.home_market_id,c.operating_currency,c.reputation,c.status='active',"
                "EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=c.id AND r.role='distributor'),c.is_player "
                "FROM company c WHERE c.id=?;");
            q.i(id);
            if (q.next())
            {
                out.id = q.col_i(0);
                out.name = q.col_t(1);
                out.home_market_id = q.col_i(2);
                out.currency = q.col_t(3);
                out.reputation = q.col_i(4);
                out.active = q.col_i(5) != 0;
                out.distributor = q.col_i(6) != 0;
                out.is_player = q.col_i(7) != 0;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool event_pending(SqliteConnection& conn, const char* kind, bool& out, std::string* e)
        {
            std::int64_t n = 0;
            Sql q(conn, "SELECT EXISTS(SELECT 1 FROM scheduled_event WHERE kind=? AND state='pending');");
            q.t(kind);
            if (!q.one(n, e)) return false;
            out = n > 0;
            return true;
        }
    }

    namespace
    {
        /** Everybody who draws people to a film: the names on the poster and, where that counts, the music. */
        bool drawing_power(SqliteConnection& conn, const TeamFame& names, const char* composer_of, std::int64_t subject, std::int64_t market_id, std::int64_t& out, std::string* e)
        {
            out = 0;
            if (!names.anybody) return true;
            out = names.total();
            std::int64_t composer = 0;
            {
                Sql q(conn, composer_of);
                q.i(subject);
                if (q.next()) composer = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            if (composer == 0) return true;
            // Songs sell a film before anybody has seen it, in some countries far more than in others (ADR 0024).
            std::string country;
            std::int64_t fame = 0;
            Sql q(conn, "SELECT code FROM market WHERE id=?;");
            q.i(market_id);
            if (q.next()) country = q.col_t(0);
            if (!q.ok()) return q.fail_into(e);
            if (!studio_detail::person_popularity(conn, composer, market_id, fame)) return fail(e, conn.last_error());
            out = std::min<std::int64_t>(10'000, out + fame * music_matters_bp(country) / 10'000 * kComposerStarPct / 100);
            return true;
        }

        /** The same for a film that is still being made, from those who have signed. */
        bool project_star_power(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t& out, std::string* e)
        {
            TeamFame names;
            return project_fame(conn, project_id, market_id, names, e) &&
                   drawing_power(conn, names,
                                 "SELECT k.person_id FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.project_id=? AND k.status<>'terminated' AND r.role_kind='composer' "
                                 "ORDER BY r.billing_order LIMIT 1;",
                                 project_id, market_id, out, e);
        }
    }

    bool film_star_power(SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t& out, std::string* e)
    {
        out = 0;
        TeamFame names;
        return movie_fame(conn, movie_id, market_id, names, e) &&
               drawing_power(conn, names, "SELECT person_id FROM movie_credit WHERE movie_id=? AND role_kind='composer' ORDER BY billing_order LIMIT 1;", movie_id, market_id, out, e);
    }

    bool film_genre_fit(SqliteConnection& conn, std::int64_t market_id, const std::string& genre, const std::string& second, std::int64_t& out, std::string* e)
    {
        const auto taste = [&](const std::string& code, std::int64_t& value)
        {
            value = 5000;
            Sql q(conn, "SELECT affinity FROM market_genre_affinity WHERE market_id=? AND genre_code=?;");
            q.i(market_id).t(code);
            if (q.next()) value = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        };
        if (!taste(genre, out)) return false;
        if (second.empty()) return true;
        std::int64_t other = 0;
        if (!taste(second, other)) return false;
        out = mixed_taste(out, other);
        return true;
    }

    std::int64_t shows_per_screen_for_runtime(std::int64_t runtime_minutes) noexcept
    {
        if (runtime_minutes <= 0) return 0;
        if (runtime_minutes + kTurnaroundMinutes <= kSlotMinutes) return kSlotsPerScreen;
        if (runtime_minutes + kTurnaroundMinutes <= kLongSlotMinutes) return kLongSlotsPerScreen;
        return 0;
    }

    // =====================================================================
    // Distribution quotes and planning
    // =====================================================================

    bool quote_distribution(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t distributor_id,
                            DistributionQuote& out, std::string* e)
    {
        out = DistributionQuote{};
        CompanyLite d;
        if (!load_company_lite(conn, distributor_id, d, e)) return false;
        if (d.id == 0 || !d.active || !d.distributor)
        {
            out.reason = "Not an active distributor.";
            return true;
        }
        if (d.home_market_id != market_id)
        {
            out.reason = d.name + " does not distribute in that market.";
            return true;
        }
        std::map<std::int64_t, MarketParams> markets;
        if (!load_markets(conn, markets, e)) return false;
        const auto mit = markets.find(market_id);
        if (mit == markets.end())
        {
            out.reason = "Unknown market.";
            return true;
        }
        std::optional<FilmInputs> film;
        if (!load_film(conn, project_id, film, e)) return false;
        if (!film.has_value())
        {
            out.reason = "The film is not finished.";
            return true;
        }
        MoneyByMarket money;
        if (!load_market_money(conn, money, e)) return false;
        const FilmSize size = size_in(film->budget_tier, film->home, market_id, money);
        std::int64_t awareness = 0, anticipation = 0, star = 0, fit = 0;
        bool found = false;
        if (!audience_now(conn, project_id, market_id, awareness, anticipation, found, e)) return false;
        if (!film_star_power(conn, film->movie_id, market_id, star, e)) return false;
        if (!film_genre_fit(conn, market_id, film->genre, film->second_genre, fit, e)) return false;
        std::map<std::string, std::int64_t> dubs;
        if (film->language != mit->second.language && !film_dubs(conn, project_id, dubs, e)) return false;
        const auto dub = dubs.find(mit->second.language);
        out.eligible = true;
        out.push_awareness = opening_push(d.reputation, size.event_bp);
        const auto share_with = [&](bool dubbed)
        {
            const std::int64_t a = attraction_raw(std::max(awareness, out.push_awareness), appeal_of(anticipation, star, fit, std::nullopt, 0),
                                                  10000, language_factor(*film, mit->second, size, dubbed), std::nullopt);
            return crowd_share(10000, crowd_from(a, size, mit->second), Crowd{}, mit->second);
        };
        out.shown_in = shown_in(*film, mit->second, size, dub != dubs.end());
        out.dub_ready_at = dub == dubs.end() ? 0 : dub->second;
        const std::int64_t share = share_with(dub != dubs.end());
        out.forecast_share_bp = share;
        out.dubbed_share_bp = out.shown_in == "subtitles" ? share_with(true) : share;
        out.required_share_bp = distributor_min_share_bp(d.reputation, mit->second.realistic);
        out.accepts = share >= out.required_share_bp;
        if (!out.accepts) out.reason = d.name + " expects too small an audience for this film.";
        return true;
    }

    OpResult check_opening_day(std::int64_t release_at, std::int64_t now)
    {
        const std::int64_t today = cal::start_of_day(now);
        if (release_at != cal::start_of_day(release_at)) return OpResult::error("invalid_command", "A release starts at the beginning of a day.");
        if (cal::weekday_from_minute(release_at) != kWeekdayFriday)
        {
            return OpResult::error("invalid_command", "Films open on a Friday (programme weeks run Friday to Thursday).");
        }
        if (release_at < today + kMinReleaseLeadDays * kDay)
        {
            return OpResult::error("invalid_command", "Releases must be planned at least " + num(kMinReleaseLeadDays) + " days ahead.");
        }
        if (release_at > today + kMaxReleaseLeadDays * kDay)
        {
            return OpResult::error("invalid_command", "Releases can be planned at most a year ahead.");
        }
        return OpResult::success(0);
    }

    bool market_has_cinemas(SqliteConnection& conn, std::int64_t market_id, bool& out, std::string* e)
    {
        std::int64_t circuits = 0;
        Sql q(conn, "SELECT count(*) FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id WHERE ci.market_id=? AND co.status='active';");
        q.i(market_id);
        if (!q.one(circuits, e)) return false;
        out = circuits > 0;
        return true;
    }

    bool book_run(StudioContext& ctx, const RunPlan& plan, std::int64_t& run_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        Sql run(conn,
            "INSERT INTO release_run(project_id,movie_id,version_id,producer_id,kind,release_at,booking_opens_at,planned_at,status,marathon_id,print_rating) "
            "VALUES(?,?,?,?,?,?,?,?,'planned',?,?);");
        run.i(plan.project_id).i(plan.movie_id).i(plan.version_id).i(plan.producer_id).t(plan.returning ? "re_release" : "original").i(plan.release_at)
            .i(plan.release_at - kBookingWindowDays * kDay).i(now).opt(plan.marathon_id).opt(plan.print_rating);
        if (!run.exec(e)) return false;
        run_id = pc::last_insert_id(conn);

        const std::string params =
            "{\"basis\":\"net_receipts=gross-ticket_tax\",\"exhibitor_bp\":" + num(kExhibitorBp) + ",\"distributor_bp\":" +
            num(kDistributorBp) + ",\"producer\":\"remainder\",\"rounding\":\"floor_shares_producer_takes_remainder\","
            "\"settlement\":\"weekly_thursday\"}";
        for (const RunMarketStart& m : plan.markets)
        {
            Sql c(conn,
                "INSERT INTO distribution_contract(run_id,market_id,distributor_id,producer_id,currency_code,status,signed_at) "
                "VALUES(?,?,?,?,(SELECT currency_code FROM market WHERE id=?),'signed',?);");
            c.i(run_id).i(m.market_id).i(m.distributor_id).i(plan.producer_id).i(m.market_id).i(now);
            if (!c.exec(e)) return false;
            const std::int64_t contract_id = pc::last_insert_id(conn);
            Sql t(conn,
                "INSERT INTO distribution_terms(contract_id,revision,effective_from,policy_code,test_only,exhibitor_bp,distributor_bp,params_json,"
                "signed_at,rule_version_id) VALUES(?,1,?,?,0,?,?,?,?,?);");
            t.i(contract_id).i(plan.release_at).t(kSettlementPolicyCode).i(kExhibitorBp).i(kDistributorBp).t(params).i(now).i(kRuleSettlement);
            if (!t.exec(e)) return false;
            Sql rm(conn,
                "INSERT INTO release_market(run_id,market_id,contract_id,status,awareness,anticipation,star_power,genre_fit,language_bp,wom,wom_weight,interest_bp,shown_in) "
                "VALUES(?,?,?,'planned',?,?,?,?,?,?,?,?,?);");
            rm.i(run_id).i(m.market_id).i(contract_id).i(clampv(m.awareness, 0, 10000)).i(clampv(m.anticipation, 0, 10000)).i(clampv(m.star, 0, 10000))
                .i(clampv(m.genre_fit, 0, 10000)).i(m.language_bp).opt(m.wom).i(m.wom_weight).i(clampv(m.interest_bp, 0, 10000)).t(m.shown_in);
            if (!rm.exec(e)) return false;
        }

        bool pending = false;
        if (!event_pending(conn, kEventReleaseDaily, pending, e)) return false;
        return pending || ctx.schedule(cal::start_of_day(now) + kDay, kPriorityReleaseDaily, kEventReleaseDaily, std::nullopt, "{}", e);
    }

    std::int64_t return_novelty_bp(std::int64_t release_at, std::int64_t day) noexcept
    {
        if (day < release_at) return 10000;
        const std::int64_t days = (day - release_at) / kDay;
        std::int64_t nk = 10000;
        for (std::int64_t k = 0; k < std::min<std::int64_t>(days / 7, 60); ++k) nk = nk * (10000 - kReturnDecayBp) / 10000;
        return nk - nk * kReturnDecayBp / 10000 * (days % 7) / 7;
    }

    bool return_reach(SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t& reach_bp, std::int64_t& taste_bp, std::string* e)
    {
        reach_bp = taste_bp = 10000;
        std::map<std::int64_t, MarketParams> markets;
        if (!load_markets(conn, markets, e)) return false;
        const auto m = markets.find(market_id);
        if (m == markets.end() || !m->second.realistic) return true;
        MoneyByMarket money;
        if (!load_market_money(conn, money, e)) return false;
        Sql q(conn, "SELECT mv.language_code,COALESCE(pl.budget_tier,''),co.home_market_id,COALESCE((SELECT o.home_market_id FROM coproduction x JOIN company o ON o.id=x.partner_id WHERE x.project_id=mv.project_id AND x.started_at IS NOT NULL),0) FROM movie mv JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id "
                    "LEFT JOIN project_plan pl ON pl.project_id=p.id WHERE mv.id=?;");
        q.i(movie_id);
        if (q.next())
        {
            reach_bp = size_in(q.col_t(1), q.col_i(2), market_id, money).reach_bp;
            taste_bp = foreign_taste(q.col_t(0), q.col_i(2), q.col_i(3), m->second);
        }
        return q.ok() ? true : q.fail_into(e);
    }

    bool films_share_lately(SqliteConnection& conn, std::int64_t now, std::map<std::int64_t, std::int64_t>& out_bp, std::string* e)
    {
        out_bp.clear();
        std::map<std::int64_t, MarketParams> markets;
        if (!load_markets(conn, markets, e)) return false;
        Sql q(conn, "SELECT rm.market_id,sum(rm.admissions_total) FROM release_run r JOIN release_market rm ON rm.run_id=r.id WHERE r.release_at>? AND r.release_at<=? GROUP BY rm.market_id;");
        q.i(now - kLatelyDays * kDay).i(now);
        while (q.next())
        {
            const auto m = markets.find(q.col_i(0));
            if (m == markets.end()) continue;
            const std::int64_t all = annual_admissions(m->second) / 10000 * m->second.demand_index / 365 * kLatelyDays;
            std::int64_t share = 0;
            if (all > 0 && !mul_div(q.col_i(1), 10000, all, share)) share = kMostShareLately;
            out_bp[m->first] = clampv(share, 0, kMostShareLately);
        }
        return q.ok() ? true : q.fail_into(e);
    }

    namespace
    {
        /**
         * Tickets a film is expected to sell in a country from week `first` to week `last` of its run, next to others that pull `others`.
         * From the day `dub_from` on (0: never) it is heard in the language of the country, which `dub_bp` can follow.
         */
        std::int64_t expected_tickets(RunMarket r, const MarketParams& m, const std::vector<Circuit>& chains, std::int64_t first, std::int64_t last, std::int64_t others,
                                      std::int64_t dub_from = 0, std::int64_t dub_bp = 0)
        {
            std::int64_t screens = 0, sold = 0;
            for (const Circuit& c : chains) screens += c.screens;
            const std::int64_t shows = shows_per_screen_for_runtime(r.runtime);
            for (std::int64_t w = first; w < last && screens > 0; ++w)
            {
                std::int64_t demand = 0, seated = 0;
                for (std::int64_t d = 0; d < 7; ++d)
                {
                    const std::int64_t day = r.release_at + (w * 7 + d) * kDay;
                    if (dub_from > 0 && day >= dub_from) r.language_bp = dub_bp;
                    RunMarket then = r;
                    then.admissions_total += demand;
                    Crowd all = crowd_of(then, m, day);
                    all.plain += others;
                    demand += demand_for(then, m, day, all);
                }
                // Only circuits that would fill enough seats keep the film for another week.
                for (const Circuit& c : chains)
                {
                    std::int64_t need = 0;
                    if (!mul_div(demand, c.screens, screens, need)) continue;
                    if (need * 10000 >= kMinOccupancyToBookBp * c.avg_seats * shows * 7) seated += need;
                }
                if (seated == 0) break;
                sold += seated;
                r.admissions_total += seated;
            }
            return sold;
        }

        /** How hard the other films pull in a country: as hard as it takes to sell the share they have sold lately. */
        std::int64_t others_pull(const MarketParams& m, std::int64_t others_share_bp)
        {
            const std::int64_t taken = clampv(others_share_bp, 0, kMostShareLately);
            return m.background / (10000 - taken) * taken / kRivalWeight;
        }

        std::int64_t next_friday(std::int64_t minute)
        {
            std::int64_t day = cal::start_of_day(minute);
            while (cal::weekday_from_minute(day) != kWeekdayFriday) day += kDay;
            return day;
        }
    }

    bool forecast_return(SqliteConnection& conn, const RunMarketStart& start, std::int64_t release_at, std::int64_t weeks, std::int64_t runtime, std::int64_t streams_at,
                         std::int64_t others_share_bp, ReturnForecast& out, std::string* e)
    {
        out = ReturnForecast{};
        std::map<std::int64_t, MarketParams> markets;
        std::map<std::int64_t, std::vector<Circuit>> circuits;
        if (!load_markets(conn, markets, e) || !load_circuits(conn, circuits, e)) return false;
        const auto mit = markets.find(start.market_id);
        if (mit == markets.end()) return true;
        const MarketParams& m = mit->second;
        RunMarket r;
        r.market_id = start.market_id;
        r.release_at = release_at;
        r.returning = true;
        r.awareness = start.awareness;
        r.anticipation = start.anticipation;
        r.star = start.star;
        r.genre_fit = start.genre_fit;
        r.language_bp = start.language_bp;
        r.wom = start.wom;
        r.wom_weight = start.wom_weight;
        r.interest_bp = start.interest_bp;
        r.size = FilmSize{0, start.reach_bp};
        r.first_people = start.first_people;
        r.streams_at = streams_at;
        out.share_bp = crowd_share(10000, crowd_of(r, m, release_at), Crowd{}, m);
        r.runtime = runtime;
        out.admissions = expected_tickets(r, m, circuits[start.market_id], 0, weeks, others_pull(m, others_share_bp));
        return true;
    }

    // =====================================================================
    // Dubbed versions (T7.13)
    // =====================================================================

    bool dub_outlook(SqliteConnection& conn, std::int64_t project_id, std::int64_t ready_at, std::int64_t now, std::vector<DubOutlook>& out, std::string* e)
    {
        out.clear();
        std::optional<FilmInputs> film;
        if (!load_film(conn, project_id, film, e)) return false;
        if (!film.has_value()) // still being edited
        {
            studio_detail::ProjectInfo p;
            studio_detail::CompanyInfo c;
            if (!studio_detail::load_project(conn, project_id, p, e)) return false;
            if (p.id == 0) return true;
            std::int64_t partner = 0;
            if (!studio_detail::load_company(conn, p.company_id, c, e) || !partner_home(conn, project_id, partner, e)) return false;
            film = FilmInputs{0, 0, kDubUsualMinutes, p.language, p.genre, p.title, p.budget_tier, c.home_market_id, p.second_genre, partner};
        }
        std::map<std::int64_t, MarketParams> markets;
        std::map<std::int64_t, std::vector<Circuit>> circuits;
        std::map<std::int64_t, std::int64_t> lately;
        MoneyByMarket money;
        std::vector<RunMarket> runs;
        if (!load_markets(conn, markets, e) || !load_circuits(conn, circuits, e) || !load_market_money(conn, money, e) || !films_share_lately(conn, now, lately, e) ||
            !load_active_run_markets(conn, runs, e))
        {
            return false;
        }
        std::erase_if(runs, [&](const RunMarket& r) { return r.project_id != project_id; });
        const std::int64_t today = cal::start_of_day(now);
        for (const auto& [id, m] : markets)
        {
            if (m.language == film->language || circuits[id].empty()) continue;
            FilmSize size = size_in(film->budget_tier, film->home, id, money);
            if (!runs.empty() && runs.front().returning) size.event_bp = 0; // a film is news once
            DubOutlook d;
            d.market_id = id;
            d.event = is_event(size);
            d.subtitled_bp = followers_bp(m, size, false);
            d.dubbed_bp = followers_bp(m, size, true);
            const std::int64_t taste = foreign_taste(film->language, film->home, film->partner_home, m), pull = others_pull(m, lately[id]);
            std::int64_t with = 0, without = 0;
            if (!runs.empty())
            {
                const auto r = std::find_if(runs.begin(), runs.end(), [&](const RunMarket& x) { return x.market_id == id; });
                if (r != runs.end() && r->status != "ended" && r->status != "cancelled")
                {
                    RunMarket start = *r;
                    start.language_bp = d.subtitled_bp * taste / 10000;
                    CompanyLite partner;
                    if (!load_company_lite(conn, r->distributor_id, partner, e)) return false;
                    if (r->status == "planned" && !r->returning) start.awareness = std::max(start.awareness, opening_push(partner.reputation, size.event_bp));
                    const std::int64_t week = today <= r->release_at ? 0 : (today - r->release_at) / kDay / 7;
                    without = expected_tickets(start, m, circuits[id], week, r->weeks, pull);
                    with = expected_tickets(start, m, circuits[id], week, r->weeks, pull, ready_at, d.dubbed_bp * taste / 10000);
                    d.opens = true;
                }
            }
            else
            {
                RunMarket start;
                start.market_id = id;
                start.release_at = next_friday(std::max(ready_at, today + kMinReleaseLeadDays * kDay));
                start.size = size;
                start.runtime = film->runtime;
                bool found = false;
                if (!audience_now(conn, project_id, id, start.awareness, start.anticipation, found, e)) return false;
                if (!(film->movie_id != 0 ? film_star_power(conn, film->movie_id, id, start.star, e) : project_star_power(conn, project_id, id, start.star, e))) return false;
                if (!film_genre_fit(conn, id, film->genre, film->second_genre, start.genre_fit, e)) return false;
                // The best-regarded distributor that would take the film decides how many hear of it; a dub can win one over.
                std::vector<std::int64_t> reputations;
                {
                    Sql q(conn, "SELECT c.reputation FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='distributor' WHERE c.home_market_id=? AND c.status='active' ORDER BY c.reputation DESC,c.id;");
                    q.i(id);
                    while (q.next()) reputations.push_back(q.col_i(0));
                    if (!q.ok()) return q.fail_into(e);
                }
                const auto sold_at = [&](std::int64_t followers) -> std::int64_t
                {
                    RunMarket r = start;
                    r.language_bp = followers * taste / 10000;
                    for (const std::int64_t reputation : reputations)
                    {
                        r.awareness = std::max(start.awareness, opening_push(reputation, size.event_bp));
                        const Crowd own = crowd_of(r, m, r.release_at);
                        if (crowd_share(10000, own, Crowd{}, m) < distributor_min_share_bp(reputation, m.realistic)) continue;
                        d.opens = true;
                        return expected_tickets(r, m, circuits[id], 0, kMaxRunWeeks, pull);
                    }
                    return 0;
                };
                without = sold_at(d.subtitled_bp);
                with = sold_at(d.dubbed_bp);
            }
            d.extra_tickets = std::max<std::int64_t>(0, with - without);
            // What is left for the producer under the terms in force, after ticket tax.
            d.earns_minor = money.count(film->home) == 0U || money.count(id) == 0U ? 0 :
                            tickets_paid_in(d.extra_tickets * (10000 - kExhibitorBp - kDistributorBp) / 10000 * (10000 - m.tax_bp) / 10000, money.at(id), money.at(film->home));
            out.push_back(d);
        }
        return true;
    }

    bool update_run_languages(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string* e)
    {
        std::optional<FilmInputs> film;
        std::map<std::string, std::int64_t> dubs;
        if (!load_film(conn, project_id, film, e)) return false;
        if (!film.has_value()) return true;
        if (!film_dubs(conn, project_id, dubs, e)) return false;
        struct Row
        {
            std::int64_t run_id, market_id, release_at;
            bool returning;
        };
        std::vector<Row> rows;
        {
            Sql q(conn,
                "SELECT rm.run_id,rm.market_id,r.release_at,r.kind='re_release' FROM release_run r JOIN release_market rm ON rm.run_id=r.id WHERE r.project_id=? AND r.status IN('planned','booking','playing') "
                "AND rm.status IN('planned','booking','playing') ORDER BY rm.run_id,rm.market_id;");
            q.i(project_id);
            while (q.next()) rows.push_back(Row{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3) != 0});
            if (!q.ok()) return q.fail_into(e);
        }
        if (rows.empty()) return true;
        std::map<std::int64_t, MarketParams> markets;
        MoneyByMarket money;
        if (!load_markets(conn, markets, e) || !load_market_money(conn, money, e)) return false;
        for (const Row& r : rows)
        {
            const MarketParams& m = markets.at(r.market_id);
            const auto dub = dubs.find(m.language);
            // Ready by the opening day it counts from the first booking on, otherwise from the day it is ready.
            if (m.language == film->language || dub == dubs.end() || dub->second > std::max(r.release_at, now)) continue;
            FilmSize size = size_in(film->budget_tier, film->home, r.market_id, money);
            if (r.returning) size.event_bp = 0;
            Sql u(conn, "UPDATE release_market SET language_bp=?,shown_in='dub' WHERE run_id=? AND market_id=?;");
            u.i(language_factor(*film, m, size, true)).i(r.run_id).i(r.market_id);
            if (!u.exec(e)) return false;
        }
        return true;
    }

    OpResult op_plan_release(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t release_at,
                             const std::vector<DistributionAssignment>& assignments)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        if (p.stage != "release_ready") return OpResult::error("invalid_stage", "Only a finished film waiting for release can be released.");
        {
            std::int64_t active = 0;
            Sql q(conn, "SELECT count(*) FROM release_run WHERE project_id=? AND status IN('planned','booking','playing');");
            q.i(project_id);
            if (!q.one(active, &e)) return from_error(e);
            if (active > 0) return OpResult::error("invalid_stage", "This film already has a release planned.");
        }
        std::optional<FilmInputs> film;
        if (!load_film(conn, project_id, film, &e)) return from_error(e);
        if (!film.has_value()) return OpResult::error("invalid_stage", "The film has no approved version to release.");
        if (shows_per_screen_for_runtime(film->runtime) == 0)
        {
            return OpResult::error("invalid_command", "The film is too long for any cinema show slot.");
        }
        const OpResult day = check_opening_day(release_at, ctx.now());
        if (!day.ok) return day;
        if (assignments.empty()) return OpResult::error("invalid_command", "Choose at least one market and distributor.");

        std::map<std::int64_t, MarketParams> markets;
        if (!load_markets(conn, markets, &e)) return from_error(e);
        if (assignments.size() > markets.size()) return OpResult::error("invalid_command", "Too many markets.");
        std::set<std::int64_t> seen;
        std::vector<DistributionQuote> quotes;
        for (const DistributionAssignment& a : assignments)
        {
            const auto mit = markets.find(a.market_id);
            if (mit == markets.end()) return OpResult::error("invalid_command", "Unknown market.");
            if (!seen.insert(a.market_id).second) return OpResult::error("invalid_command", "Each market can have only one distributor per release.");
            if (a.distributor_id == actor) return OpResult::error("invalid_command", "A studio cannot distribute its own film in T4.");
            bool cinemas = false;
            if (!market_has_cinemas(conn, a.market_id, cinemas, &e)) return from_error(e);
            if (!cinemas) return OpResult::error("invalid_command", mit->second.name + " has no cinemas to book.");
            std::string licensed;
            if (!streaming_blocks_release(conn, film->movie_id, a.market_id, release_at, false, licensed, &e)) return from_error(e);
            if (!licensed.empty()) return OpResult::error("invalid_command", licensed);
            if (!television_blocks_release(conn, film->movie_id, a.market_id, release_at, false, licensed, &e)) return from_error(e);
            if (!licensed.empty()) return OpResult::error("invalid_command", licensed);
            DistributionQuote quote;
            if (!quote_distribution(conn, project_id, a.market_id, a.distributor_id, quote, &e)) return from_error(e);
            if (!quote.eligible) return OpResult::error("invalid_command", quote.reason);
            if (!quote.accepts) return OpResult::error("refused", quote.reason + " (" + mit->second.name + ")");
            quotes.push_back(quote);
        }

        RunPlan plan;
        plan.producer_id = actor;
        plan.project_id = project_id;
        plan.movie_id = film->movie_id;
        plan.version_id = film->version_id;
        plan.release_at = release_at;
        MoneyByMarket money;
        std::map<std::string, std::int64_t> dubs;
        if (!load_market_money(conn, money, &e) || !film_dubs(conn, project_id, dubs, &e)) return from_error(e);
        for (const DistributionAssignment& a : assignments)
        {
            RunMarketStart m;
            m.market_id = a.market_id;
            m.distributor_id = a.distributor_id;
            bool found = false;
            if (!audience_now(conn, project_id, a.market_id, m.awareness, m.anticipation, found, &e)) return from_error(e);
            if (!film_star_power(conn, film->movie_id, a.market_id, m.star, &e)) return from_error(e);
            if (!film_genre_fit(conn, a.market_id, film->genre, film->second_genre, m.genre_fit, &e)) return from_error(e);
            const FilmSize size = size_in(film->budget_tier, film->home, a.market_id, money);
            const auto dub = dubs.find(markets.at(a.market_id).language);
            const bool dubbed = dub != dubs.end() && dub->second <= release_at; // a later one counts from the day it is ready
            m.language_bp = language_factor(*film, markets.at(a.market_id), size, dubbed);
            m.shown_in = shown_in(*film, markets.at(a.market_id), size, dubbed);
            plan.markets.push_back(m);
        }
        std::int64_t run_id = 0;
        if (!book_run(ctx, plan, run_id, &e)) return from_error(e);
        const std::int64_t booking_opens = release_at - kBookingWindowDays * kDay;

        if (!ctx.notify_player(actor, "release.planned", "Release planned: " + p.title,
                               p.title + " opens on " + cal::format_minute(release_at) + " in " + num(static_cast<std::int64_t>(assignments.size())) +
                                   " market(s). CineBook bookings open on " + cal::format_minute(booking_opens) +
                                   ".",
                               "{\"project_id\":" + num(project_id) + ",\"run_id\":" + num(run_id) + "}", &e))
        {
            return from_error(e);
        }
        return OpResult::success(run_id, "{\"run_id\":" + num(run_id) + ",\"release_at\":" + num(release_at) + ",\"booking_opens_at\":" +
                                             num(booking_opens) + ",\"markets\":" + num(static_cast<std::int64_t>(assignments.size())) +
                                             ",\"settlement\":\"" + kSettlementPolicyCode + "\"}");
    }

    OpResult op_cancel_release(StudioContext& ctx, std::int64_t actor, std::int64_t project_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        std::int64_t run_id = 0;
        std::string status;
        {
            Sql q(conn, "SELECT id,status FROM release_run WHERE project_id=? AND status IN('planned','booking','playing');");
            q.i(project_id);
            if (q.next())
            {
                run_id = q.col_i(0);
                status = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (run_id == 0) return OpResult::error("invalid_stage", "This film has no planned release.");
        if (status != "planned") return OpResult::error("invalid_stage", "Bookings have opened; the release can no longer be withdrawn.");
        const std::int64_t now = ctx.now();
        std::vector<std::int64_t> runs; // the films of a marathon are withdrawn together
        {
            Sql q(conn, "SELECT o.id FROM release_run r JOIN release_run o ON o.id=r.id OR o.marathon_id=r.marathon_id WHERE r.id=? AND o.status='planned' ORDER BY o.id;");
            q.i(run_id);
            while (q.next()) runs.push_back(q.col_i(0));
            if (!q.ok()) return from_error(q.error());
        }
        for (std::int64_t id : runs)
        {
            Sql m(conn, "UPDATE release_market SET status='cancelled',ended_at=? WHERE run_id=?;");
            m.i(now).i(id);
            if (!m.exec(&e)) return from_error(e);
            Sql c(conn, "UPDATE distribution_contract SET status='cancelled',ended_at=? WHERE run_id=?;");
            c.i(now).i(id);
            if (!c.exec(&e)) return from_error(e);
            Sql r(conn, "UPDATE release_run SET status='cancelled',ended_at=? WHERE id=?;");
            r.i(now).i(id);
            if (!r.exec(&e) || !rerelease_withdrawn(conn, id, now, &e)) return from_error(e);
        }
        return OpResult::success(run_id);
    }

    bool amend_distribution_terms(SqliteConnection& conn, std::int64_t contract_id, std::int64_t effective_from, const std::string& policy_code,
                                  bool test_only, std::int64_t exhibitor_bp, std::int64_t distributor_bp, std::int64_t now,
                                  std::int64_t& out_terms_id, std::string* e)
    {
        out_terms_id = 0;
        std::string status;
        {
            Sql q(conn, "SELECT status FROM distribution_contract WHERE id=?;");
            q.i(contract_id);
            if (q.next()) status = q.col_t(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (status != "signed" && status != "active") return fail(e, "Only a signed or active contract can be amended.");
        if (effective_from != cal::start_of_day(effective_from) || effective_from < cal::start_of_day(now))
        {
            return fail(e, "Amendments apply from a future day only.");
        }
        if (exhibitor_bp < 0 || distributor_bp < 0 || exhibitor_bp + distributor_bp > 10000) return fail(e, "Shares exceed net receipts.");
        std::int64_t last_settled = -1;
        {
            Sql q(conn, "SELECT COALESCE(max(day),-1) FROM show_day WHERE contract_id=? AND settlement_id IS NOT NULL;");
            q.i(contract_id);
            if (!q.one(last_settled, e)) return false;
        }
        if (effective_from <= last_settled) return fail(e, "Settled show days cannot be re-priced.");
        std::int64_t revision = 0;
        {
            Sql q(conn, "SELECT COALESCE(max(revision),0)+1 FROM distribution_terms WHERE contract_id=?;");
            q.i(contract_id);
            if (!q.one(revision, e)) return false;
        }
        const std::string params = "{\"basis\":\"net_receipts=gross-ticket_tax\",\"exhibitor_bp\":" + num(exhibitor_bp) + ",\"distributor_bp\":" +
                                   num(distributor_bp) + ",\"producer\":\"remainder\",\"amendment\":true" +
                                   (test_only ? ",\"test\":true}" : "}");
        Sql t(conn,
            "INSERT INTO distribution_terms(contract_id,revision,effective_from,policy_code,test_only,exhibitor_bp,distributor_bp,params_json,"
            "signed_at,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,?);");
        t.i(contract_id).i(revision).i(effective_from).t(policy_code).i(test_only ? 1 : 0).i(exhibitor_bp).i(distributor_bp).t(params).i(now)
            .i(kRuleSettlement);
        if (!t.exec(e)) return false;
        out_terms_id = pc::last_insert_id(conn);
        return true;
    }

    // =====================================================================
    // The daily theatrical market
    // =====================================================================

    namespace
    {
        struct Tick
        {
            EventContext& ectx;
            SqliteConnection& conn;
            std::int64_t today = 0;
            std::map<std::int64_t, MarketParams> markets;
            std::map<std::int64_t, std::vector<Circuit>> circuits;
            std::vector<RunMarket> rms;
            std::map<std::int64_t, MarketFormats> market_formats;
            std::map<std::int64_t, CircuitFormats> networks; // premium screens per circuit
            struct Note
            {
                std::string title, body, payload;
            };
            std::map<std::pair<std::int64_t, std::string>, std::vector<Note>> notes;
            std::set<std::int64_t> with_extras; // contracts with early or late shows from today on (T6.8)

            /** Queues an inbox item for the player only; same-kind items of one day merge into one. */
            void notify(std::int64_t company, const std::string& kind, std::string title, std::string body, std::string payload)
            {
                if (company != ectx.state().player_company_id) return;
                notes[{company, kind}].push_back(Note{std::move(title), std::move(body), std::move(payload)});
            }

            bool flush(std::string* e)
            {
                for (const auto& [key, list] : notes)
                {
                    if (list.size() == 1U)
                    {
                        if (!ectx.notify(key.first, key.second, list[0].title, list[0].body, list[0].payload, {}, false, e)) return false;
                        continue;
                    }
                    std::string body;
                    for (const Note& n : list) body += (body.empty() ? "" : "\n") + n.body;
                    const std::string title = key.second == "wish.speciality" ? "Your wishlist: " + list[0].title + ", and more" : num(static_cast<std::int64_t>(list.size())) + " releases: " + list[0].title + " and more";
                    if (!ectx.notify(key.first, key.second, title,
                                     body, list[0].payload, {}, false, e))
                    {
                        return false;
                    }
                }
                notes.clear();
                return true;
            }
        };

        // ------------------------------------------------ 1. recognition
        bool recognise(Tick& t, std::string* e)
        {
            for (RunMarket& r : t.rms)
            {
                if (r.status != "booking" && r.status != "playing" && r.status != "ended") continue;
                const MarketParams& m = t.markets.at(r.market_id);
                struct Row
                {
                    std::int64_t day;
                    std::size_t format;
                    std::string code;
                    std::int64_t sold, gross;
                };
                std::vector<Row> rows;
                {
                    Sql q(t.conn, // the index holds the open days only, and there are few of them after months in cinemas
                        "SELECT day,format,sold,gross_minor FROM show_day INDEXED BY show_day_on_sale WHERE run_id=? AND market_id=? AND recognized_at IS NULL "
                        "AND day<? ORDER BY day,format;");
                    q.i(r.run_id).i(r.market_id).i(t.today);
                    while (q.next()) rows.push_back(Row{q.col_i(0), format_index(q.col_t(1)), q.col_t(1), q.col_i(2), q.col_i(3)});
                    if (!q.ok()) return q.fail_into(e);
                }
                for (std::size_t i = 0; i < rows.size();)
                {
                    // Every format of the day is recognised on its own row; the audience reacts once to the whole day.
                    const std::int64_t day = rows[i].day;
                    std::int64_t admissions = 0, presentation = 0;
                    for (; i < rows.size() && rows[i].day == day; ++i)
                    {
                        const Row& d = rows[i];
                        const std::int64_t attended = d.sold - d.sold * kNoShowBp / 10000;
                        std::int64_t tax = 0;
                        if (!mul_div(d.gross, m.tax_bp, 10000, tax)) return fail(e, "Ticket tax overflows.");
                        const std::int64_t net = d.gross - tax;
                        Sql u(t.conn,
                            "UPDATE show_day SET recognized_at=?,admissions=?,tax_minor=?,net_minor=? WHERE run_id=? AND market_id=? AND day=? "
                            "AND format=? AND recognized_at IS NULL;");
                        u.i(t.today).i(attended).i(tax).i(net).i(r.run_id).i(r.market_id).i(d.day).t(d.code);
                        if (!u.exec(e)) return false;
                        admissions += attended;
                        r.gross_total += d.gross;
                        if (d.format != kStandardFormat && d.format < kFormatCount) presentation += attended * (r.masters[d.format] - kNeutralRating);
                    }
                    r.admissions_total += admissions;
                    if (admissions > 0)
                    {
                        const std::int64_t q = r.quality;
                        std::int64_t sat = q + (q >= r.anticipation ? delight(q, q - r.anticipation, m.realistic) : -(r.anticipation - q) * 40 / 100);
                        sat += presentation / admissions * kPresentationEffectPct / 100; // a poor conversion disappoints, a fine master delights
                        if (r.print.has_value()) sat += (*r.print - kNeutralRating) * kPresentationEffectPct / 100; // so do a worn and a restored print
                        sat += uniform_i64(t.ectx.rng(), -kSatisfactionNoise, kSatisfactionNoise);
                        sat = clampv(sat, 0, 10000);
                        const std::int64_t w0 = r.wom.has_value() ? r.wom_weight : 0;
                        const std::int64_t prev = r.wom.value_or(0);
                        r.wom = (prev * w0 + sat * admissions) / (w0 + admissions);
                        r.wom_weight = std::min(kWomWeightCap, w0 + admissions);
                        std::int64_t reach = 0;
                        if (m.population > 0 && mul_div(admissions, awareness_reach_per_admission(*r.wom) * 10000, m.population, reach))
                        {
                            r.awareness = std::min<std::int64_t>(10000, r.awareness + reach);
                        }
                    }
                    r.dirty = true;
                }
            }
            return true;
        }

        // ------------------------------------------------ audience refresh
        bool refresh_audience(Tick& t, std::string* e)
        {
            for (RunMarket& r : t.rms)
            {
                if (r.status == "ended" || r.status == "cancelled") continue;
                std::int64_t awareness = 0, anticipation = 0;
                bool found = false;
                if (!audience_now(t.conn, r.project_id, r.market_id, awareness, anticipation, found, e)) return false;
                if (found)
                {
                    if (awareness > r.awareness) r.awareness = awareness;
                    if (anticipation != r.anticipation && !r.wom.has_value()) r.anticipation = anticipation;
                }
                if (r.status == "playing" && t.today > r.release_at + 14 * kDay)
                {
                    r.awareness -= r.awareness * kAwarenessDecayBpPerDay / 10000;
                }
                r.dirty = true;
            }
            return true;
        }

        // ------------------------------------------------ programme
        bool agreement_for(Tick& t, const RunMarket& r, std::int64_t circuit_id, bool create, std::int64_t& out, std::string* e)
        {
            out = 0;
            {
                Sql q(t.conn, "SELECT id FROM exhibition_agreement WHERE run_id=? AND circuit_id=?;");
                q.i(r.run_id).i(circuit_id);
                if (q.next()) out = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            if (out != 0 || !create) return true;
            Sql ins(t.conn, "INSERT INTO exhibition_agreement(run_id,circuit_id,contract_id,signed_at,status) VALUES(?,?,?,?,'active');");
            ins.i(r.run_id).i(circuit_id).i(r.contract_id).i(t.today);
            if (!ins.exec(e)) return false;
            out = pc::last_insert_id(t.conn);
            return true;
        }

        /** Shows a day on one screen, including the format's extra turnaround (0 if the film does not fit). */
        std::int64_t shows_per_screen(const RunMarket& r, std::size_t format)
        {
            return shows_per_screen_for_runtime(r.runtime + format_rule(format).extra_turnaround);
        }

        /** A circuit's premium screens, never more in total than the circuit has. */
        CircuitFormats premium_screens(const Tick& t, const Circuit& c)
        {
            CircuitFormats out{};
            const auto it = t.networks.find(c.id);
            if (it == t.networks.end()) return out;
            std::int64_t room = c.screens;
            for (std::size_t f = 1; f < kFormatCount; ++f)
            {
                out[f] = it->second[f];
                out[f].screens = std::min(out[f].screens, room);
                room -= out[f].screens;
            }
            return out;
        }

        /**
         * Sets the programme for one Friday-to-Thursday week in one market. Each
         * circuit first gives its premium screens to films with an approved
         * master in that format, then splits its remaining screen-time among the
         * eligible films in proportion to forecast demand, with headroom and
         * caps. Screens already needed for tickets sold are a floor, and no
         * circuit gives out more screens than it has, premium or not, so shows
         * never overlap and bookings never exceed seats.
         */
        bool programme_market(Tick& t, std::int64_t market_id, std::int64_t from, std::int64_t to, std::string* e)
        {
            const auto cit = t.circuits.find(market_id);
            if (cit == t.circuits.end() || cit->second.empty()) return true;
            const std::vector<Circuit>& circuits = cit->second;
            const MarketParams& m = t.markets.at(market_id);
            std::vector<RunMarket*> films;
            for (RunMarket& r : t.rms)
            {
                if (r.market_id != market_id) continue;
                if (r.status != "booking" && r.status != "playing") continue;
                if (r.release_at > to) continue;
                films.push_back(&r);
            }
            if (films.empty()) return true;

            // Forecast demand per film over the week, and the most seats already sold on any day per format
            // (early and late shows seat their own guests, in halls the film keeps anyway).
            std::vector<std::int64_t> forecast(films.size(), 0);
            std::vector<FormatAmounts> sold_sum(films.size()), sold_max(films.size());
            std::int64_t pool = 0;
            for (std::int64_t day = from; day <= to; day += kDay)
            {
                pool += pool_day(m, day);
                const Crowd sum = market_attraction(t.rms, t.markets.at(market_id), day);
                for (std::size_t i = 0; i < films.size(); ++i)
                {
                    const RunMarket& f = *films[i];
                    if (day < f.release_at || f.release_at + f.weeks * 7 * kDay <= day) continue;
                    forecast[i] += demand_for(f, m, day, sum);
                }
            }
            for (std::size_t i = 0; i < films.size(); ++i)
            {
                sold_sum[i].fill(0);
                sold_max[i].fill(0);
                Sql q(t.conn, "SELECT format,sum(sold),max(max(0,sold-extra_seats)) FROM show_day WHERE run_id=? AND market_id=? AND day BETWEEN ? AND ? GROUP BY format ORDER BY format;");
                q.i(films[i]->run_id).i(market_id).i(from).i(to);
                std::int64_t all = 0;
                while (q.next())
                {
                    const std::size_t f = format_index(q.col_t(0));
                    if (f >= kFormatCount) return fail(e, "Show day in an unknown format.");
                    sold_sum[i][f] = q.col_i(1);
                    sold_max[i][f] = q.col_i(2);
                    all += q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
                forecast[i] = std::max(forecast[i], all);
            }
            std::int64_t market_screens = 0;
            FormatAmounts market_premium{};
            std::vector<CircuitFormats> premium(circuits.size());
            for (std::size_t k = 0; k < circuits.size(); ++k)
            {
                market_screens += circuits[k].screens;
                premium[k] = premium_screens(t, circuits[k]);
                for (std::size_t f = 1; f < kFormatCount; ++f) market_premium[f] += premium[k][f].screens;
            }
            if (market_screens <= 0 || pool <= 0) return true;
            const std::int64_t days_in_window = (to - from) / kDay + 1;
            auto expired = [&](const RunMarket& f) { return f.release_at + f.weeks * 7 * kDay <= from; };

            // Seats a circuit must keep for tickets already sold (its share of the market), as whole screens.
            auto screens_for_sold = [&](std::int64_t sold, std::int64_t screens, std::int64_t of, std::int64_t seats_per_screen) {
                std::int64_t keep = 0;
                if (sold <= 0 || of <= 0 || seats_per_screen <= 0 || !mul_div(sold, screens, of, keep)) return std::int64_t{0};
                keep += 1; // round up so every circuit keeps at least its share
                return (keep + seats_per_screen - 1) / seats_per_screen;
            };

            // Rounding up for every film must not add up to more halls than there are.
            auto keep_within = [](std::int64_t limit, std::vector<std::int64_t>& halls) {
                std::int64_t all = 0;
                for (std::int64_t h : halls) all += h;
                if (all > limit) halls = apportion(limit, halls);
            };

            std::vector<FormatAmounts> forecast_premium(films.size());
            for (std::size_t i = 0; i < films.size(); ++i)
            {
                forecast_premium[i].fill(0);
                for (std::size_t f = 1; f < kFormatCount; ++f)
                {
                    if (films[i]->masters[f] <= 0) continue;
                    if (!mul_div(forecast[i], films[i]->preference[f], 10000, forecast_premium[i][f])) return fail(e, "Premium forecast overflows.");
                    forecast_premium[i][f] = std::max(forecast_premium[i][f], sold_sum[i][f]);
                }
            }

            // Pass 1: premium screens, inside what standard bookings leave free.
            std::vector<std::vector<std::int64_t>> standard_floor(circuits.size(), std::vector<std::int64_t>(films.size(), 0));
            std::vector<std::vector<FormatAmounts>> given(circuits.size(), std::vector<FormatAmounts>(films.size(), FormatAmounts{}));
            std::vector<FormatAmounts> premium_seats(films.size(), FormatAmounts{});
            for (std::size_t k = 0; k < circuits.size(); ++k)
            {
                const Circuit& c = circuits[k];
                std::int64_t reserved = 0;
                std::vector<FormatAmounts> floor(films.size(), FormatAmounts{});
                for (std::size_t x = 1; x < kFormatCount; ++x)
                {
                    const CircuitFormat& hall = premium[k][x];
                    if (hall.screens <= 0) continue;
                    std::vector<std::int64_t> keep(films.size(), 0);
                    for (std::size_t i = 0; i < films.size(); ++i)
                    {
                        keep[i] = std::min(hall.screens, screens_for_sold(sold_max[i][x], hall.screens, market_premium[x], hall.avg_seats * shows_per_screen(*films[i], x)));
                    }
                    keep_within(hall.screens, keep);
                    for (std::size_t i = 0; i < films.size(); ++i)
                    {
                        floor[i][x] = keep[i];
                        reserved += keep[i];
                    }
                }
                for (std::size_t i = 0; i < films.size(); ++i)
                {
                    standard_floor[k][i] =
                        screens_for_sold(sold_max[i][kStandardFormat], c.screens, market_screens, c.avg_seats * shows_per_screen(*films[i], kStandardFormat));
                }
                keep_within(std::max<std::int64_t>(0, c.screens - reserved), standard_floor[k]);
                for (std::int64_t h : standard_floor[k]) reserved += h;
                std::int64_t room = std::max<std::int64_t>(0, c.screens - reserved);
                for (std::size_t x = 1; x < kFormatCount; ++x)
                {
                    const CircuitFormat& hall = premium[k][x];
                    if (hall.screens <= 0) continue;
                    std::vector<std::int64_t> extra(films.size(), 0);
                    std::int64_t floors = 0, wanted = 0;
                    for (std::size_t i = 0; i < films.size(); ++i)
                    {
                        const RunMarket& f = *films[i];
                        floors += floor[i][x];
                        const std::int64_t one_screen = hall.avg_seats * shows_per_screen(f, x) * days_in_window;
                        std::int64_t need = 0;
                        if (forecast_premium[i][x] <= 0 || one_screen <= 0 || expired(f)) continue;
                        if (!mul_div(forecast_premium[i][x], hall.screens, market_premium[x], need)) continue;
                        if (need * 10000 < kMinOccupancyToBookBp * one_screen) continue;
                        const std::int64_t screens = (need * kScreenHeadroomBp / 10000 + one_screen - 1) / one_screen;
                        extra[i] = std::max<std::int64_t>(0, std::min(hall.screens, screens) - floor[i][x]);
                        wanted += extra[i];
                    }
                    const std::int64_t free = std::min(room, std::max<std::int64_t>(0, hall.screens - floors));
                    if (wanted > free) extra = apportion(free, extra);
                    for (std::size_t i = 0; i < films.size(); ++i)
                    {
                        room -= extra[i];
                        given[k][i][x] = floor[i][x] + extra[i];
                        premium_seats[i][x] += given[k][i][x] * shows_per_screen(*films[i], x) * hall.avg_seats;
                    }
                }
            }

            // Pass 2: standard screens for everyone the premium halls do not seat.
            std::vector<std::int64_t> forecast_standard(films.size(), 0);
            for (std::size_t i = 0; i < films.size(); ++i)
            {
                forecast_standard[i] = forecast[i];
                for (std::size_t x = 1; x < kFormatCount; ++x)
                {
                    forecast_standard[i] -= std::min(forecast_premium[i][x], premium_seats[i][x] * days_in_window);
                }
                forecast_standard[i] = std::max(forecast_standard[i], sold_sum[i][kStandardFormat]);
            }
            std::vector<FormatAmounts> shows_total(films.size(), FormatAmounts{}), seats_total(films.size(), FormatAmounts{});
            for (std::size_t k = 0; k < circuits.size(); ++k)
            {
                const Circuit& c = circuits[k];
                const std::vector<std::int64_t>& floor = standard_floor[k];
                std::int64_t premium_used = 0;
                for (std::size_t i = 0; i < films.size(); ++i)
                {
                    for (std::size_t x = 1; x < kFormatCount; ++x) premium_used += given[k][i][x];
                }
                std::vector<std::int64_t> want(films.size(), 0);
                for (std::size_t i = 0; i < films.size(); ++i)
                {
                    const RunMarket& f = *films[i];
                    const std::int64_t slots = shows_per_screen(f, kStandardFormat);
                    if (slots == 0 || expired(f) || forecast_standard[i] <= 0) continue;
                    std::int64_t need = 0;
                    if (!mul_div(forecast_standard[i], c.screens, market_screens, need)) continue;
                    const std::int64_t one_screen = c.avg_seats * slots * days_in_window;
                    // Cinemas of the studio that made the film give it more halls and keep it longer, never more than half of them (ADR 0029).
                    const bool own = c.owner_id != 0 && c.owner_id == f.producer_id;
                    if (need * 10000 < (own ? kMinOccupancyToBookBp * kOwnMinOccupancyPct / 100 : kMinOccupancyToBookBp) * one_screen) continue;
                    std::int64_t raw = 0;
                    if (!mul_div(forecast_standard[i], c.screens * kScreenHeadroomBp / 10000, pool, raw)) raw = c.screens;
                    if (own) raw = raw * kOwnScreensPct / 100;
                    std::int64_t s = std::max<std::int64_t>(1, raw + 1);
                    s = std::min(s, std::max<std::int64_t>(1, c.screens * kMaxScreensPerFilmBp / 10000));
                    want[i] = s;
                }
                // Wanted screens fit the tracked share of the circuit; floors are kept whatever happens.
                const std::int64_t cap = std::max<std::int64_t>(1, c.screens * kMaxTrackedScreensBp / 10000 - premium_used);
                std::int64_t used = 0;
                for (std::int64_t s : want) used += s;
                if (used > cap) want = apportion(cap, want);
                std::int64_t floors = 0, extra = 0;
                std::vector<std::int64_t> above(films.size(), 0);
                for (std::size_t i = 0; i < films.size(); ++i)
                {
                    floors += floor[i];
                    above[i] = std::max<std::int64_t>(0, want[i] - floor[i]);
                    extra += above[i];
                }
                const std::int64_t room = std::max<std::int64_t>(0, c.screens - floors - premium_used);
                if (extra > room) above = apportion(room, above);

                for (std::size_t i = 0; i < films.size(); ++i)
                {
                    RunMarket& f = *films[i];
                    given[k][i][kStandardFormat] = floor[i] + above[i];
                    std::int64_t all = 0;
                    for (std::int64_t s : given[k][i]) all += s;
                    std::int64_t agreement = 0;
                    if (!agreement_for(t, f, c.id, all > 0, agreement, e)) return false;
                    if (agreement == 0) continue; // never showed it and does not now
                    for (std::size_t x = 0; x < kFormatCount; ++x)
                    {
                        if (x != kStandardFormat && f.masters[x] <= 0) continue;
                        const std::int64_t screens = given[k][i][x];
                        const std::int64_t shows = screens * shows_per_screen(f, x);
                        const std::int64_t seats = shows * (x == kStandardFormat ? c.avg_seats : premium[k][x].avg_seats);
                        if (x != kStandardFormat && screens == 0)
                        {
                            Sql zero(t.conn,
                                "UPDATE programme_week SET screens=0,shows_per_day=0,seats_per_day=0,set_at=? WHERE agreement_id=? AND week_start=? AND format=?;");
                            zero.i(t.today).i(agreement).i(from).t(format_rule(x).code);
                            if (!zero.exec(e)) return false;
                            continue;
                        }
                        Sql up(t.conn,
                            "INSERT INTO programme_week(agreement_id,week_start,format,screens,shows_per_day,seats_per_day,set_at) VALUES(?,?,?,?,?,?,?) "
                            "ON CONFLICT(agreement_id,week_start,format) DO UPDATE SET screens=excluded.screens,shows_per_day=excluded.shows_per_day,"
                            "seats_per_day=excluded.seats_per_day,set_at=excluded.set_at;");
                        up.i(agreement).i(from).t(format_rule(x).code).i(screens).i(shows).i(seats).i(t.today);
                        if (!up.exec(e)) return false;
                        shows_total[i][x] += shows;
                        seats_total[i][x] += seats;
                    }
                }
            }

            for (std::size_t i = 0; i < films.size(); ++i)
            {
                RunMarket& f = *films[i];
                const std::int64_t first = std::max(from, f.release_at);
                const std::int64_t last_day = std::min(to, f.release_at + f.weeks * 7 * kDay - kDay);
                ExtraByDay extras;
                if (t.with_extras.count(f.contract_id) != 0U && !extra_shows_between(t.conn, f.run_id, f.contract_id, first, last_day, extras, e)) return false;
                for (std::size_t x = 0; x < kFormatCount; ++x)
                {
                    if (x != kStandardFormat && f.masters[x] <= 0) continue;
                    const char* code = format_rule(x).code;
                    std::int64_t price = m.price;
                    if (x != kStandardFormat && !mul_div(m.price, t.market_formats[market_id][x].price_bp, 10000, price)) return fail(e, "Ticket price overflows.");
                    for (std::int64_t day = first; day <= last_day; day += kDay)
                    {
                        if (shows_total[i][x] <= 0)
                        {
                            // Unsold show days that lost their screens disappear; sold ones keep capacity.
                            Sql del(t.conn, "DELETE FROM show_day WHERE run_id=? AND market_id=? AND day=? AND format=? AND sold=0 AND recognized_at IS NULL;");
                            del.i(f.run_id).i(market_id).i(day).t(code);
                            if (!del.exec(e)) return false;
                            continue;
                        }
                        const auto more = extras.find({day, code});
                        const ExtraSeats added = more == extras.end() ? ExtraSeats{} : more->second;
                        Sql sd(t.conn,
                            "INSERT INTO show_day(run_id,market_id,day,format,contract_id,shows,capacity,price_minor,extra_shows,extra_seats) VALUES(?,?,?,?,?,?,?,?,?,?) "
                            "ON CONFLICT(run_id,market_id,day,format) DO UPDATE SET shows=max(excluded.shows,CASE WHEN sold>0 THEN 1 ELSE 0 END),"
                            "sold_out_shows=min(sold_out_shows,max(excluded.shows,CASE WHEN sold>0 THEN 1 ELSE 0 END)),"
                            "capacity=max(excluded.capacity,sold),extra_shows=excluded.extra_shows,extra_seats=excluded.extra_seats;");
                        sd.i(f.run_id).i(market_id).i(day).t(code).i(f.contract_id).i(shows_total[i][x] + added.shows).i(seats_total[i][x] + added.seats).i(price)
                            .i(added.shows).i(added.seats);
                        if (!sd.exec(e)) return false;
                    }
                }
            }
            return true;
        }

        // ------------------------------------------------ 2. openings and releases
        bool open_and_release(Tick& t, std::string* e)
        {
            // Bookings open: distributor release push, then opening-week commitments.
            std::set<std::int64_t> opening;
            for (RunMarket& r : t.rms)
            {
                if (r.status == "planned" && r.booking_opens_at <= t.today)
                {
                    CompanyLite d;
                    if (!load_company_lite(t.conn, r.distributor_id, d, e)) return false;
                    r.awareness = std::max(r.awareness, r.returning ? return_push_awareness(d.reputation) : opening_push(d.reputation, r.size.event_bp));
                    // T6.3: people who saw another film of the franchise not long ago are less curious.
                    std::int64_t tired = 0, hopes = r.anticipation;
                    if (!r.returning && !franchise_opening(t.conn, r.project_id, r.market_id, r.release_at, t.today, tired, hopes, e)) return false;
                    if (tired > 0) r.anticipation = hopes;
                    r.status = "booking";
                    r.dirty = true;
                    opening.insert(r.run_id);
                }
            }
            for (std::int64_t run_id : opening)
            {
                std::int64_t release_at = 0, producer = 0, project = 0;
                std::string title;
                bool returning = false;
                for (const RunMarket& r : t.rms)
                {
                    if (r.run_id != run_id) continue;
                    release_at = r.release_at;
                    producer = r.producer_id;
                    project = r.project_id;
                    title = r.title;
                    returning = r.returning;
                }
                if (returning && !pay_rerelease(t.conn, run_id, title, t.today, e)) return false;
                Sql u(t.conn, "UPDATE release_run SET status='booking' WHERE id=? AND status='planned';");
                u.i(run_id);
                if (!u.exec(e)) return false;
                Sql c(t.conn, "UPDATE distribution_contract SET status='active' WHERE run_id=? AND status='signed';");
                c.i(run_id);
                if (!c.exec(e)) return false;
                for (RunMarket& r : t.rms)
                {
                    if (r.run_id == run_id) r.run_status = "booking";
                }
                t.notify(producer, "release.bookings_open", "CineBook bookings open: " + title,
                                   "Tickets for " + title + " are on sale ahead of its " + cal::format_minute(release_at) +
                                       " release. CineBook shows the bookings hour by hour.",
                                   "{\"project_id\":" + num(project) + ",\"run_id\":" + num(run_id) + "}");
            }

            // Release day: the film is in cinemas.
            std::set<std::int64_t> released;
            for (RunMarket& r : t.rms)
            {
                if (r.status == "booking" && r.release_at <= t.today)
                {
                    std::int64_t shows = 0;
                    Sql q(t.conn, "SELECT COALESCE(sum(shows),0) FROM show_day WHERE run_id=? AND market_id=? AND day=?;");
                    q.i(r.run_id).i(r.market_id).i(t.today);
                    if (!q.one(shows, e)) return false;
                    if (shows > 0)
                    {
                        r.status = "playing";
                    }
                    else
                    {
                        r.status = "ended"; // no cinema programmed it
                        r.ended_at = t.today;
                    }
                    r.dirty = true;
                    released.insert(r.run_id);
                }
            }
            for (std::int64_t run_id : released)
            {
                std::int64_t project = 0, producer = 0;
                std::string title;
                bool returning = false;
                for (RunMarket& r : t.rms)
                {
                    if (r.run_id != run_id) continue;
                    r.run_status = "playing";
                    project = r.project_id;
                    producer = r.producer_id;
                    title = r.title;
                    returning = r.returning;
                }
                Sql u(t.conn, "UPDATE release_run SET status='playing' WHERE id=? AND status='booking';");
                u.i(run_id);
                if (!u.exec(e)) return false;
                Sql p(t.conn, "UPDATE project SET stage='released' WHERE id=? AND stage IN('release_ready','catalogue');");
                p.i(project);
                if (!p.exec(e)) return false;
                t.notify(producer, "release.opened", title + (returning ? " is back in cinemas" : " is in cinemas"),
                                   title + (returning ? " returned today." : " opened today.") +
                                       " Opening-weekend figures arrive on Monday; settlements post every Thursday.",
                                   "{\"project_id\":" + num(project) + ",\"run_id\":" + num(run_id) + "}");
            }
            return true;
        }

        // ------------------------------------------------ 3a. settlement
        struct Terms
        {
            std::int64_t id = 0;
            std::int64_t effective_from = 0;
            std::int64_t exhibitor_bp = 0;
            std::int64_t distributor_bp = 0;
        };

        bool post(SqliteConnection& conn, std::int64_t company, const std::string& currency, const std::string& key,
                  const std::string& group, const std::string& memo, std::int64_t at, std::vector<pc::LedgerLine> lines, std::string* e)
        {
            std::vector<pc::LedgerLine> kept;
            for (const pc::LedgerLine& l : lines)
            {
                if (l.debit_minor < 0 || l.credit_minor < 0)
                {
                    return fail(e, "Negative theatrical journal line on " + key + " (" + l.account_code + ": " + num(l.debit_minor) + "/" +
                                       num(l.credit_minor) + ")");
                }
                if (l.debit_minor != 0 || l.credit_minor != 0) kept.push_back(l);
            }
            if (kept.size() < 2U) return true;
            pc::LedgerPosting posting;
            posting.company_id = company;
            posting.currency_code = currency;
            posting.source_key = key;
            posting.business_group = group;
            posting.memo = memo;
            posting.at_minute = at;
            posting.lines = std::move(kept);
            return pc::post_entry(conn, posting, nullptr, e);
        }

        /** A chain that shows a film under one contract, with everything it offered over a number of days. */
        struct Offer
        {
            struct Week
            {
                std::int64_t start = 0;
                std::array<bool, kFormatCount> programmed{};
                FormatAmounts screens{}, shows{}, seats{}; // on one day
            };
            struct Extra // early and late shows (T6.8)
            {
                std::int64_t day = 0;
                std::size_t format = 0;
                std::int64_t halls = 0, per_hall = 0;
            };
            std::int64_t agreement_id = 0;
            std::int64_t circuit_id = 0;
            std::int64_t exhibitor_id = 0;
            std::vector<Week> weeks; // the one in force on the first day, and all later ones
            std::vector<Extra> extra;

            /** Seats on one day in one format; nothing if the programme of that week does not have the format. */
            std::optional<std::int64_t> seats_on(std::int64_t day, std::size_t format) const
            {
                const Week* week = nullptr;
                for (const Week& w : weeks)
                {
                    if (w.start <= day) week = &w;
                }
                if (week == nullptr || !week->programmed[format]) return std::nullopt;
                std::int64_t seats = week->seats[format];
                for (const Extra& x : extra)
                {
                    if (x.day != day || x.format != format || week->shows[format] <= 0) continue;
                    seats += std::min(x.halls, week->screens[format]) * x.per_hall * (week->seats[format] / week->shows[format]);
                }
                return seats;
            }
        };

        bool load_offers(SqliteConnection& conn, std::int64_t run_id, std::int64_t contract_id, std::int64_t from, std::int64_t to, std::vector<Offer>& out,
                         std::string* e)
        {
            {
                Sql q(conn,
                    "SELECT a.id,a.circuit_id,ci.exhibitor_id,p.week_start,p.format,p.screens,p.shows_per_day,p.seats_per_day FROM exhibition_agreement a "
                    "JOIN cinema_circuit ci ON ci.id=a.circuit_id JOIN programme_week p ON p.agreement_id=a.id WHERE a.run_id=?1 AND a.contract_id=?2 "
                    "AND p.week_start<=?4 AND p.week_start>=COALESCE((SELECT max(p2.week_start) FROM programme_week p2 WHERE p2.agreement_id=a.id AND "
                    "p2.week_start<=?3),p.week_start) ORDER BY a.circuit_id,p.week_start;");
                q.i(run_id).i(contract_id).i(from).i(to);
                while (q.next())
                {
                    if (out.empty() || out.back().agreement_id != q.col_i(0))
                    {
                        Offer o;
                        o.agreement_id = q.col_i(0);
                        o.circuit_id = q.col_i(1);
                        o.exhibitor_id = q.col_i(2);
                        out.push_back(std::move(o));
                    }
                    Offer& o = out.back();
                    if (o.weeks.empty() || o.weeks.back().start != q.col_i(3))
                    {
                        o.weeks.emplace_back();
                        o.weeks.back().start = q.col_i(3);
                    }
                    const std::size_t x = format_index(q.col_t(4));
                    if (x >= kFormatCount) return fail(e, "A programme in an unknown format.");
                    Offer::Week& w = o.weeks.back();
                    w.programmed[x] = true;
                    w.screens[x] = q.col_i(5);
                    w.shows[x] = q.col_i(6);
                    w.seats[x] = q.col_i(7);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (Offer& o : out)
            {
                Sql q(conn, "SELECT day,format,halls,per_hall FROM extra_show WHERE agreement_id=? AND day BETWEEN ? AND ?;");
                q.i(o.agreement_id).i(from).i(to);
                while (q.next()) o.extra.push_back(Offer::Extra{q.col_i(0), format_index(q.col_t(1)), q.col_i(2), q.col_i(3)});
                if (!q.ok()) return q.fail_into(e);
            }
            return true;
        }

        bool settle_contract(Tick& t, std::int64_t contract_id, std::map<std::int64_t, std::int64_t>& receipts_by_run, std::string* e)
        {
            std::int64_t run_id = 0, market_id = 0, distributor = 0, producer = 0, project_id = 0;
            std::string currency;
            {
                Sql q(t.conn,
                    "SELECT c.run_id,c.market_id,c.distributor_id,c.producer_id,c.currency_code,r.project_id FROM distribution_contract c "
                    "JOIN release_run r ON r.id=c.run_id WHERE c.id=?;");
                q.i(contract_id);
                if (q.next())
                {
                    run_id = q.col_i(0);
                    market_id = q.col_i(1);
                    distributor = q.col_i(2);
                    producer = q.col_i(3);
                    currency = q.col_t(4);
                    project_id = q.col_i(5);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (run_id == 0) return true;
            std::vector<Terms> terms;
            {
                Sql q(t.conn,
                    "SELECT id,effective_from,exhibitor_bp,distributor_bp FROM distribution_terms WHERE contract_id=? ORDER BY effective_from;");
                q.i(contract_id);
                while (q.next()) terms.push_back(Terms{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3)});
                if (!q.ok()) return q.fail_into(e);
            }
            if (terms.empty()) return fail(e, "Contract " + num(contract_id) + " has no signed terms.");
            struct Day // one format on one show day
            {
                std::int64_t day;
                std::size_t format;
                std::int64_t admissions, gross, tax, net;
            };
            std::vector<Day> days;
            {
                Sql q(t.conn,
                    "SELECT day,format,admissions,gross_minor,tax_minor,net_minor FROM show_day WHERE contract_id=? AND settlement_id IS NULL "
                    "AND recognized_at IS NOT NULL AND day<? ORDER BY day,format;");
                q.i(contract_id).i(t.today);
                while (q.next()) days.push_back(Day{q.col_i(0), format_index(q.col_t(1)), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5)});
                if (!q.ok()) return q.fail_into(e);
                for (const Day& d : days)
                {
                    if (d.format >= kFormatCount) return fail(e, "Receipts in an unknown format.");
                }
            }
            if (days.empty()) return true;

            CompanyLite prod;
            if (!load_company_lite(t.conn, producer, prod, e)) return false;
            ExchangeQuote rate;
            std::string rate_text;
            if (prod.currency != currency &&
                (!exchange_quote(t.conn, currency, prod.currency, rate, e) || !exchange_text(t.conn, currency, prod.currency, rate_text, e)))
            {
                return false;
            }

            std::vector<Offer> offers;
            if (!load_offers(t.conn, run_id, contract_id, days.front().day, days.back().day, offers, e)) return false;

            // Group consecutive days by the terms revision in force.
            std::size_t i = 0;
            while (i < days.size())
            {
                auto terms_for = [&](std::int64_t day) -> const Terms& {
                    const Terms* best = &terms.front();
                    for (const Terms& tm : terms)
                    {
                        if (tm.effective_from <= day) best = &tm;
                    }
                    return *best;
                };
                const Terms& tm = terms_for(days[i].day);
                std::size_t j = i;
                std::int64_t admissions = 0, gross = 0, tax = 0, net = 0;
                std::map<std::int64_t, FormatAmounts> weight; // circuit -> seats offered over the period, per format
                std::array<Day, kFormatCount> by_format{};
                std::array<bool, kFormatCount> present{};
                while (j < days.size() && &terms_for(days[j].day) == &tm)
                {
                    admissions += days[j].admissions;
                    gross += days[j].gross;
                    tax += days[j].tax;
                    net += days[j].net;
                    const std::size_t x = days[j].format;
                    present[x] = true;
                    by_format[x].admissions += days[j].admissions;
                    by_format[x].gross += days[j].gross;
                    by_format[x].tax += days[j].tax;
                    by_format[x].net += days[j].net;
                    for (const Offer& o : offers)
                    {
                        if (const std::optional<std::int64_t> seats = o.seats_on(days[j].day, x); seats.has_value()) weight[o.circuit_id][x] += *seats;
                    }
                    ++j;
                }
                const std::int64_t from = days[i].day, to = days[j - 1].day;

                std::int64_t exh = 0, dist = 0;
                if (!mul_div(net, tm.exhibitor_bp, 10000, exh) || !mul_div(net, tm.distributor_bp, 10000, dist)) return fail(e, "Settlement overflows.");
                const std::int64_t prod_share = net - exh - dist;
                std::int64_t home = prod_share;
                if (!rate.convert(prod_share, home)) return fail(e, "FX conversion overflows.");

                // Circuit allocation (largest remainder): each format's gross by the seats offered in that format,
                // tax by gross, exhibitor share by net.
                std::vector<std::int64_t> circuit_ids;
                for (const auto& entry : weight) circuit_ids.push_back(entry.first);
                if (circuit_ids.empty() && gross > 0) return fail(e, "Receipts without any programmed circuit.");
                std::vector<std::int64_t> gross_c(circuit_ids.size(), 0), adm_c(circuit_ids.size(), 0);
                for (std::size_t x = 0; x < kFormatCount; ++x)
                {
                    if (!present[x]) continue;
                    std::vector<std::int64_t> w, all;
                    std::int64_t offered = 0;
                    for (const auto& entry : weight)
                    {
                        w.push_back(entry.second[x]);
                        offered += entry.second[x];
                        std::int64_t seats = 0;
                        for (std::int64_t s : entry.second) seats += s;
                        all.push_back(seats);
                    }
                    const std::vector<std::int64_t>& share = offered > 0 ? w : all;
                    const std::vector<std::int64_t> g = apportion(by_format[x].gross, share);
                    const std::vector<std::int64_t> a = apportion(by_format[x].admissions, share);
                    for (std::size_t k = 0; k < circuit_ids.size(); ++k)
                    {
                        gross_c[k] += g[k];
                        adm_c[k] += a[k];
                    }
                }
                const std::vector<std::int64_t> tax_c = apportion(tax, gross_c);
                std::vector<std::int64_t> net_c(circuit_ids.size(), 0);
                for (std::size_t k = 0; k < circuit_ids.size(); ++k) net_c[k] = gross_c[k] - tax_c[k];
                const std::vector<std::int64_t> exh_c = apportion(exh, net_c);

                const std::string key = "settlement:" + num(contract_id) + ":" + num(tm.id) + ":" + num(from);
                Sql s(t.conn,
                    "INSERT INTO settlement(contract_id,terms_id,period_from,period_to,currency_code,admissions,gross_minor,tax_minor,net_minor,"
                    "exhibitor_minor,distributor_minor,producer_minor,producer_currency,fx_numerator,fx_denominator,producer_home_minor,settled_at,"
                    "source_key) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);");
                s.i(contract_id).i(tm.id).i(from).i(to).t(currency).i(admissions).i(gross).i(tax).i(net).i(exh).i(dist).i(prod_share)
                    .t(prod.currency).i(rate.numerator).i(rate.denominator).i(home).i(t.today).t(key);
                if (!s.exec(e)) return false;
                const std::int64_t sid = pc::last_insert_id(t.conn);
                for (std::size_t x = 0; x < kFormatCount; ++x)
                {
                    if (!present[x]) continue;
                    Sql sf(t.conn, "INSERT INTO settlement_format(settlement_id,format,admissions,gross_minor,tax_minor,net_minor) VALUES(?,?,?,?,?,?);");
                    sf.i(sid).t(format_rule(x).code).i(by_format[x].admissions).i(by_format[x].gross).i(by_format[x].tax).i(by_format[x].net);
                    if (!sf.exec(e)) return false;
                }
                std::int64_t line = 1;
                auto add_line = [&](const char* kind, std::optional<std::int64_t> company, std::optional<std::int64_t> circuit, std::int64_t amount,
                                    std::int64_t adm, std::int64_t g, std::int64_t tx) {
                    Sql l(t.conn,
                        "INSERT INTO settlement_line(settlement_id,line_no,kind,company_id,circuit_id,currency_code,amount_minor,admissions,gross_minor,"
                        "tax_minor) VALUES(?,?,?,?,?,?,?,?,?,?);");
                    l.i(sid).i(line++).t(kind).opt(company).opt(circuit).t(currency).i(amount).i(adm).i(g).i(tx);
                    return l.exec(e);
                };
                if (!add_line("tax", std::nullopt, std::nullopt, tax, 0, 0, 0)) return false;
                std::vector<std::int64_t> exhibitor_of(circuit_ids.size(), 0);
                for (std::size_t k = 0; k < circuit_ids.size(); ++k)
                {
                    for (const Offer& o : offers)
                    {
                        if (o.circuit_id == circuit_ids[k]) exhibitor_of[k] = o.exhibitor_id;
                    }
                    if (!add_line("exhibitor", exhibitor_of[k], circuit_ids[k], exh_c[k], adm_c[k], gross_c[k], tax_c[k])) return false;
                }
                if (!add_line("distributor", distributor, std::nullopt, dist, 0, 0, 0)) return false;
                if (!add_line("producer", producer, std::nullopt, prod_share, 0, 0, 0)) return false;

                Sql mark(t.conn,
                    "UPDATE show_day SET settlement_id=? WHERE contract_id=? AND day BETWEEN ? AND ? AND settlement_id IS NULL AND recognized_at IS NOT NULL;");
                mark.i(sid).i(contract_id).i(from).i(to);
                if (!mark.exec(e)) return false;

                // Books (one entry per party): each exhibitor banks the gross, remits ticket tax and the
                // distributor's pool and keeps its share; the distributor keeps its commission and pays
                // the producer. The settlement lines hold the full breakdown behind each entry.
                const std::string group = release_group(run_id);
                const std::string memo = "Settlement " + cal::format_minute(from) + " - " + cal::format_minute(to);
                for (std::size_t k = 0; k < circuit_ids.size(); ++k)
                {
                    const std::int64_t remitted = gross_c[k] - exh_c[k];
                    if (!post(t.conn, exhibitor_of[k], currency, "settle:" + num(sid) + ":exh:" + num(circuit_ids[k]), group,
                              memo + " (box office, tax and distributor remittance)", t.today,
                              {{pc::kAccountCash, gross_c[k], 0}, {pc::kAccountCash, 0, remitted}, {pc::kAccountExhibitionRevenue, 0, exh_c[k]}}, e))
                    {
                        return false;
                    }
                }
                if (!post(t.conn, distributor, currency, "settle:" + num(sid) + ":dist", group, memo + " (commission, producer paid)", t.today,
                          {{pc::kAccountCash, dist + prod_share, 0}, {pc::kAccountCash, 0, prod_share}, {pc::kAccountDistributionRevenue, 0, dist}}, e))
                {
                    return false;
                }
                const std::string pbase = "settle:" + num(sid) + ":prod";
                if (prod.currency == currency)
                {
                    if (!post(t.conn, producer, currency, pbase, group, memo + " (producer receipts)", t.today,
                              {{pc::kAccountCash, prod_share, 0}, {pc::kAccountTheatricalRevenue, 0, prod_share}}, e))
                    {
                        return false;
                    }
                }
                else
                {
                    if (!post(t.conn, producer, currency, pbase, group, memo + " (producer receipts, converted)", t.today,
                              {{pc::kAccountFxClearing, prod_share, 0}, {pc::kAccountTheatricalRevenue, 0, prod_share}}, e) ||
                        !post(t.conn, producer, prod.currency, pbase + ":fx", group,
                              memo + " (converted at " + rate_text + ")", t.today,
                              {{pc::kAccountCash, home, 0}, {pc::kAccountFxClearing, 0, home}}, e))
                    {
                        return false;
                    }
                }
                Sql rr(t.conn, "UPDATE release_run SET producer_receipts_minor=producer_receipts_minor+? WHERE id=?;");
                rr.i(home).i(run_id);
                if (!rr.exec(e)) return false;
                receipts_by_run[run_id] += home;
                if (!repay_advance(t.conn, run_id, home, pbase + ":advance", t.today, e)) return false;
                (void)project_id;
                i = j;
            }
            return true;
        }

        bool settle_all(Tick& t, std::string* e)
        {
            std::vector<std::int64_t> contracts;
            {
                Sql q(t.conn,
                    "SELECT DISTINCT contract_id FROM show_day WHERE settlement_id IS NULL AND recognized_at IS NOT NULL AND day<? ORDER BY contract_id;");
                q.i(t.today);
                while (q.next()) contracts.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            std::map<std::int64_t, std::int64_t> receipts;
            for (std::int64_t c : contracts)
            {
                if (!settle_contract(t, c, receipts, e)) return false;
            }
            // T7.7: whoever has a share of a film gets it as soon as the money is there.
            std::set<std::int64_t> runs;
            for (const auto& r : receipts) runs.insert(r.first);
            std::vector<SharePaid> paid;
            if (!pay_shares(t.conn, runs, t.today, paid, e)) return false;
            for (const SharePaid& s : paid)
            {
                if (!s.first) continue;
                t.notify(s.company_id, "film_share", s.title + " pays shares",
                         s.person + " gets " + share_text(s.share_bp, s.from) + ". The first payment for " + s.title + " was " + money(t.conn, s.amount_minor, s.currency) + "; more follows every week the film earns.",
                         "{\"project_id\":" + num(s.project_id) + ",\"person_id\":" + num(s.person_id) + "}");
            }
            return true;
        }

        // ------------------------------------------------ 3b. weekly programme and run ends
        bool weekly_programme(Tick& t, std::string* e)
        {
            const std::int64_t from = t.today + kDay;
            const std::int64_t to = t.today + 7 * kDay;
            // Last week's demand for display and forecasts.
            for (RunMarket& r : t.rms)
            {
                if (r.status != "playing") continue;
                std::int64_t d = 0;
                Sql q(t.conn, "SELECT COALESCE(sum(demand),0) FROM show_day WHERE run_id=? AND market_id=? AND day BETWEEN ? AND ?;");
                q.i(r.run_id).i(r.market_id).i(t.today - 7 * kDay).i(t.today - kDay);
                if (!q.one(d, e)) return false;
                r.last_week_demand = d;
                r.dirty = true;
            }
            std::set<std::int64_t> markets;
            for (const RunMarket& r : t.rms)
            {
                if (r.status == "booking" || r.status == "playing") markets.insert(r.market_id);
            }
            for (std::int64_t market_id : markets)
            {
                if (!programme_market(t, market_id, from, to, e)) return false;
            }
            // A film no circuit keeps for next week ends after today's shows.
            for (RunMarket& r : t.rms)
            {
                if (r.status != "playing") continue;
                std::int64_t shows = 0;
                Sql q(t.conn, "SELECT COALESCE(sum(shows),0) FROM show_day WHERE run_id=? AND market_id=? AND day BETWEEN ? AND ?;");
                q.i(r.run_id).i(r.market_id).i(from).i(to);
                if (!q.one(shows, e)) return false;
                if (shows == 0)
                {
                    r.status = "ended";
                    r.ended_at = from;
                    r.dirty = true;
                    Sql a(t.conn, "UPDATE exhibition_agreement SET status='ended' WHERE run_id=? AND contract_id=?;");
                    a.i(r.run_id).i(r.contract_id);
                    if (!a.exec(e)) return false;
                }
            }
            return true;
        }

        bool complete_runs(Tick& t, std::string* e)
        {
            std::map<std::int64_t, bool> all_ended;
            for (const RunMarket& r : t.rms)
            {
                if (r.run_status != "playing") continue;
                auto it = all_ended.find(r.run_id);
                const bool ended = r.status == "ended" || r.status == "cancelled";
                if (it == all_ended.end()) all_ended[r.run_id] = ended;
                else it->second = it->second && ended;
            }
            for (const auto& [run_id, ended] : all_ended)
            {
                if (!ended) continue;
                std::int64_t open_days = 0;
                Sql q(t.conn, "SELECT count(*) FROM show_day WHERE run_id=? AND settlement_id IS NULL AND (sold>0 OR day<?);");
                q.i(run_id).i(t.today);
                if (!q.one(open_days, e)) return false;
                if (open_days > 0) continue;
                std::int64_t project = 0, producer = 0, receipts = 0;
                std::string title;
                bool returning = false;
                {
                    Sql r(t.conn,
                        "SELECT r.project_id,r.producer_id,r.producer_receipts_minor,mv.title,r.kind='re_release' FROM release_run r JOIN movie mv ON mv.id=r.movie_id WHERE r.id=?;");
                    r.i(run_id);
                    if (r.next())
                    {
                        project = r.col_i(0);
                        producer = r.col_i(1);
                        receipts = r.col_i(2);
                        title = r.col_t(3);
                        returning = r.col_i(4) != 0;
                    }
                    if (!r.ok()) return r.fail_into(e);
                }
                CompanyLite prod;
                if (!load_company_lite(t.conn, producer, prod, e)) return false;
                std::int64_t costs = 0;
                if (returning)
                {
                    // T6.5: a return has its own costs and receipts. The film was judged after its first run and is not judged again.
                    if (!rerelease_costs(t.conn, run_id, costs, e)) return false;
                    Sql u(t.conn, "UPDATE release_run SET status='completed',ended_at=?,costs_minor=? WHERE id=?;");
                    u.i(t.today).i(costs).i(run_id);
                    if (!u.exec(e)) return false;
                }
                else
                {
                    Sql c(t.conn,
                        "SELECT COALESCE(sum(l.credit_minor),0) FROM journal_line l JOIN journal_entry je ON je.id=l.entry_id "
                        "JOIN account a ON a.id=l.account_id WHERE je.business_group=? AND je.company_id=? AND je.currency_code=? AND a.code=?;");
                    c.t("project:" + num(project)).i(producer).t(prod.currency).t(pc::kAccountCash);
                    if (!c.one(costs, e)) return false;
                }
                const char* verdict = nullptr;
                if (!returning)
                {
                    std::int64_t ratio = 0;
                    if (!mul_div(receipts, 10000, std::max<std::int64_t>(1, costs), ratio)) ratio = kVerdictBlockbusterBp;
                    verdict = ratio >= kVerdictBlockbusterBp ? "blockbuster"
                                          : ratio >= kVerdictHitBp       ? "hit"
                                          : ratio >= kVerdictAverageBp   ? "average"
                                          : ratio >= kVerdictFlopBp      ? "flop"
                                                                         : "disaster";
                    Sql u(t.conn, "UPDATE release_run SET status='completed',ended_at=?,costs_minor=?,verdict=? WHERE id=?;");
                    u.i(t.today).i(costs).t(verdict).i(run_id);
                    if (!u.exec(e)) return false;
                }
                // T7.10: what it sold in all countries together, at the rates of today
                if (!record_collection(t.conn, run_id, t.today, e)) return false;
                std::string collected;
                {
                    Sql k(t.conn, "SELECT countries,total_minor,currency_code FROM run_collection WHERE run_id=?;");
                    k.i(run_id);
                    if (k.next()) collected = " Its total collection is " + money(t.conn, k.col_i(1), k.col_t(2)) + (k.col_i(0) == 1 ? ", all of it in one country." : ", in " + num(k.col_i(0)) + " countries together.");
                    if (!k.ok()) return k.fail_into(e);
                }
                Sql c(t.conn, "UPDATE distribution_contract SET status='completed',ended_at=? WHERE run_id=? AND status IN('signed','active');");
                c.i(t.today).i(run_id);
                if (!c.exec(e)) return false;
                Sql p(t.conn, "UPDATE project SET stage='catalogue' WHERE id=? AND stage='released';");
                p.i(project);
                if (!p.exec(e)) return false;
                for (RunMarket& r : t.rms)
                {
                    if (r.run_id == run_id) r.run_status = "completed";
                }
                if (returning)
                {
                    std::string note;
                    if (!rerelease_report(t.conn, run_id, note, e)) return false;
                    t.notify(producer, "release.completed", title + ": the return to cinemas is over",
                             title + " has left cinemas again." + collected + " Producer receipts " + money(t.conn, receipts, prod.currency) + " against costs of " +
                                 money(t.conn, costs, prod.currency) + " for this return. " + note,
                             "{\"project_id\":" + num(project) + ",\"run_id\":" + num(run_id) + "}");
                    continue;
                }
                // T5: the result goes on the public record and moves reputation and talent popularity.
                ReleaseOutcome outcome;
                if (!apply_release_outcome(t.conn, run_id, verdict, t.today, outcome, e)) return false;
                {
                    std::int64_t movie = 0;
                    std::vector<Learned> learned;
                    Sql m(t.conn, "SELECT movie_id FROM release_run WHERE id=?;");
                    m.i(run_id);
                    if (!m.one(movie, e) || !learn_from_film(t.conn, movie, t.today, t.ectx.state().player_company_id, learned, e)) return false;
                    for (const Learned& l : learned)
                    {
                        if (!l.wished) continue;
                        t.notify(t.ectx.state().player_company_id, "wish.speciality", l.name + " is now at home in " + l.genre_name + " films",
                                 "Audiences liked several " + l.genre_name + " films with " + l.name + ", who is on your wishlist. In such a film they now work a little better than elsewhere.", "{\"person_id\":" + num(l.person_id) + "}");
                    }
                }
                {
                    PartnerVerdict partner; // T7.19: whoever paid a part of it is known for it as well
                    if (!partner_judged(t.conn, project, run_id, outcome.reputation_delta, t.today, partner, e)) return false;
                    if (partner.company_id != 0)
                    {
                        t.notify(partner.company_id, "partner.verdict", "The film you made with " + prod.name + " has left cinemas: " + title,
                                 title + " was " + (std::string(verdict) == "average" ? std::string("an average success") : std::string("a ") + verdict) + "." + collected + " Audience score " + num(outcome.audience_score) + ". Studio reputation " + points(partner.before) + " -> " +
                                     points(partner.after) + ", half as much as for the studio that made it.",
                                 "{\"project_id\":" + num(project) + ",\"run_id\":" + num(run_id) + "}");
                    }
                }
                std::string standing; // T6.3: what the film did to its franchise
                {
                    std::int64_t movie = 0;
                    Sql m(t.conn, "SELECT movie_id FROM release_run WHERE id=?;");
                    m.i(run_id);
                    if (!m.one(movie, e) || !franchise_judged(t.conn, movie, outcome.audience_score * 100, t.today, standing, e)) return false;
                }
                std::string moves;
                for (std::size_t i = 0; i < outcome.talent.size() && i < 3U; ++i)
                {
                    const TalentMove& m = outcome.talent[i];
                    moves += (i == 0U ? " Popularity: " : ", ") + m.name + " " + points(m.before) + " -> " + points(m.after);
                }
                t.notify(producer, "release.completed", title + ": theatrical run complete (" + verdict + ")",
                                   title + " has left cinemas." + collected + " Producer receipts " + money(t.conn, receipts, prod.currency) + " against costs " +
                                       money(t.conn, costs, prod.currency) + ". Audience score " + num(outcome.audience_score) +
                                       ". Studio reputation " + points(outcome.reputation_before) + " -> " + points(outcome.reputation_after) + "." +
                                       (moves.empty() ? std::string() : moves + ".") + standing +
                                       " Verdict thresholds and outcome rules are provisional.",
                                   "{\"project_id\":" + num(project) + ",\"run_id\":" + num(run_id) + ",\"verdict\":" + js(verdict) +
                                       ",\"audience_score\":" + num(outcome.audience_score) + ",\"reputation_before\":" + num(outcome.reputation_before) +
                                       ",\"reputation_after\":" + num(outcome.reputation_after) + "}");
            }
            return true;
        }

        // ------------------------------------------------ 4. bookings
        bool book(Tick& t, std::string* e)
        {
            // Market attraction per (market, day) for the booking horizon.
            std::map<std::pair<std::int64_t, std::int64_t>, Crowd> sums;
            for (const RunMarket& r : t.rms)
            {
                if (r.status != "booking" && r.status != "playing") continue;
                for (std::int64_t k = 0; k <= kBookingWindowDays; ++k)
                {
                    const std::int64_t day = t.today + k * kDay;
                    const auto key = std::make_pair(r.market_id, day);
                    if (sums.count(key) == 0U) sums[key] = market_attraction(t.rms, t.markets.at(r.market_id), day);
                }
            }
            for (RunMarket& r : t.rms)
            {
                if (r.status != "booking" && r.status != "playing") continue;
                const MarketParams& m = t.markets.at(r.market_id);
                struct Row
                {
                    std::int64_t day;
                    std::size_t format;
                    std::int64_t shows, capacity, price, sold, cancelled, gross, refunded, sold_out, demand;
                    std::int64_t latest_sold = 0, latest_cancelled = 0; // today
                };
                std::vector<Row> rows;
                {
                    Sql q(t.conn,
                        "SELECT day,format,shows,capacity,price_minor,sold,cancelled,gross_minor,refunded_minor,sold_out_shows FROM show_day "
                        "WHERE run_id=? AND market_id=? AND day BETWEEN ? AND ? AND recognized_at IS NULL ORDER BY day,format;");
                    q.i(r.run_id).i(r.market_id).i(t.today).i(t.today + kBookingWindowDays * kDay);
                    while (q.next())
                    {
                        rows.push_back(Row{q.col_i(0), format_index(q.col_t(1)), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_i(6), q.col_i(7),
                                           q.col_i(8), q.col_i(9), 0});
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                FormatAmounts day_sold{}, day_cancelled{}, day_gross{}, day_refunded{};
                const std::int64_t most = r.returning ? most_people_for(r, m) : 0;
                std::int64_t sold_before = 0; // tickets for the days before, which count towards the most a return can draw
                for (std::size_t i = 0; i < rows.size();)
                {
                    std::size_t j = i;
                    while (j < rows.size() && rows[j].day == rows[i].day) ++j;
                    const std::int64_t ahead = (rows[i].day - t.today) / kDay;
                    std::int64_t demand = demand_for(r, m, rows[i].day, sums[std::make_pair(r.market_id, rows[i].day)]);
                    if (most > 0) demand = std::min(demand, std::max<std::int64_t>(0, most - r.admissions_total - sold_before));
                    std::int64_t target = 0;
                    if (!mul_div(demand, kCumulativeAdvanceBp[ahead], 10000, target)) target = demand;
                    auto sell_up_to = [&](Row& row, std::int64_t goal) {
                        if (ahead == 1 && row.sold > 0)
                        {
                            const std::int64_t c = row.sold * kCancelBp / 10000;
                            row.sold -= c;
                            row.cancelled += c;
                            row.gross -= c * row.price;
                            row.refunded += c * row.price;
                            row.latest_cancelled = c;
                            day_cancelled[row.format] += c;
                            day_refunded[row.format] += c * row.price;
                        }
                        const std::int64_t sell = clampv(goal - row.sold, 0, row.capacity - row.sold);
                        row.sold += sell;
                        row.gross += sell * row.price;
                        row.latest_sold = sell;
                        day_sold[row.format] += sell;
                        day_gross[row.format] += sell * row.price;
                    };
                    // One audience, split by first choice: premium seats sell to those who prefer them, and
                    // everyone they cannot seat takes a standard ticket. No ticket is counted in two formats.
                    std::int64_t premium_sold = 0, premium_choice = 0;
                    Row* standard = nullptr;
                    for (std::size_t k = i; k < j; ++k)
                    {
                        Row& row = rows[k];
                        if (row.format >= kFormatCount) return fail(e, "Show day in an unknown format.");
                        if (row.format == kStandardFormat)
                        {
                            standard = &row;
                            continue;
                        }
                        std::int64_t goal = 0;
                        if (!mul_div(demand, r.preference[row.format], 10000, row.demand) ||
                            !mul_div(row.demand, kCumulativeAdvanceBp[ahead], 10000, goal))
                        {
                            return fail(e, "Premium demand overflows.");
                        }
                        sell_up_to(row, goal);
                        premium_sold += row.sold;
                        premium_choice += row.demand;
                    }
                    if (standard != nullptr)
                    {
                        standard->demand = std::max<std::int64_t>(0, demand - premium_choice);
                        sell_up_to(*standard, target - premium_sold);
                    }
                    for (std::size_t k = i; k < j; ++k)
                    {
                        Row& row = rows[k];
                        if (row.capacity > 0 && row.sold >= row.capacity)
                        {
                            row.sold_out = row.shows;
                        }
                        else if (ahead == 0 && row.capacity > 0)
                        {
                            const std::int64_t occ = row.sold * 10000 / row.capacity;
                            row.sold_out = occ > 8500 ? std::min(row.shows, row.shows * (occ - 8500) / 1500) : 0;
                        }
                        if (ahead > 0 && ahead < kBookingWindowDays && on_course_bp(row.sold, row.capacity, ahead) >= kNpcAsksBp) r.sells_out = true;
                        Sql u(t.conn,
                            "UPDATE show_day SET sold=?,cancelled=?,gross_minor=?,refunded_minor=?,demand=?,sold_out_shows=?,latest_sold=?,latest_cancelled=? "
                            "WHERE run_id=? AND market_id=? AND day=? AND format=?;");
                        u.i(row.sold).i(row.cancelled).i(row.gross).i(row.refunded).i(row.demand).i(row.sold_out).i(row.latest_sold).i(row.latest_cancelled).i(r.run_id)
                            .i(r.market_id).i(row.day).t(format_rule(row.format).code);
                        if (!u.exec(e)) return false;
                        sold_before += row.sold;
                    }
                    i = j;
                }
                std::int64_t net = 0, net_gross = 0;
                for (std::size_t x = 0; x < kFormatCount; ++x)
                {
                    net += day_sold[x] - day_cancelled[x];
                    net_gross += day_gross[x] - day_refunded[x];
                }
                if (net != 0 || net_gross != 0)
                {
                    r.booked = std::max<std::int64_t>(0, r.booked + net);
                    r.booked_gross = std::max<std::int64_t>(0, r.booked_gross + net_gross);
                    if (t.today < r.release_at)
                    {
                        r.advance = std::max<std::int64_t>(0, r.advance + net);
                        r.advance_gross = std::max<std::int64_t>(0, r.advance_gross + net_gross);
                    }
                    r.dirty = true;
                }
                const bool live = t.today >= r.booking_opens_at && t.today <= r.release_at + kLiveWindowDaysAfter * kDay;
                const std::vector<std::int64_t> weights(std::begin(kHourBp), std::end(kHourBp));
                for (std::size_t x = 0; x < kFormatCount; ++x)
                {
                    if (day_sold[x] == 0 && day_cancelled[x] == 0) continue;
                    const char* code = format_rule(x).code;
                    Sql bd(t.conn,
                        "INSERT INTO booking_day(run_id,market_id,day,format,sold,cancelled,gross_minor,refunded_minor) VALUES(?,?,?,?,?,?,?,?) "
                        "ON CONFLICT(run_id,market_id,day,format) DO UPDATE SET sold=sold+excluded.sold,cancelled=cancelled+excluded.cancelled,"
                        "gross_minor=gross_minor+excluded.gross_minor,refunded_minor=refunded_minor+excluded.refunded_minor;");
                    bd.i(r.run_id).i(r.market_id).i(t.today).t(code).i(day_sold[x]).i(day_cancelled[x]).i(day_gross[x]).i(day_refunded[x]);
                    if (!bd.exec(e)) return false;
                    if (!live) continue;
                    const std::vector<std::int64_t> hs = apportion(day_sold[x], weights);
                    const std::vector<std::int64_t> hc = apportion(day_cancelled[x], weights);
                    const std::vector<std::int64_t> hg = apportion(day_gross[x], weights);
                    const std::vector<std::int64_t> hr = apportion(day_refunded[x], weights);
                    for (std::size_t h = 0; h < 24U; ++h)
                    {
                        if (hs[h] == 0 && hc[h] == 0) continue;
                        Sql bh(t.conn,
                            "INSERT INTO booking_hour(run_id,market_id,hour_at,format,sold,cancelled,gross_minor,refunded_minor) VALUES(?,?,?,?,?,?,?,?) "
                            "ON CONFLICT(run_id,market_id,hour_at,format) DO UPDATE SET sold=sold+excluded.sold,cancelled=cancelled+excluded.cancelled,"
                            "gross_minor=gross_minor+excluded.gross_minor,refunded_minor=refunded_minor+excluded.refunded_minor;");
                        bh.i(r.run_id).i(r.market_id).i(t.today + static_cast<std::int64_t>(h) * 60).t(code).i(hs[h]).i(hc[h]).i(hg[h]).i(hr[h]);
                        if (!bh.exec(e)) return false;
                    }
                }
            }
            return true;
        }

        // ------------------------------------------------ extra shows and advance sales (T6.8, cinebook.h)
        /** 1240 as "1,240". */
        std::string grouped(std::int64_t v)
        {
            std::string s = num(v);
            for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<std::size_t>(i), ",");
            return s;
        }

        std::string run_payload(std::int64_t project_id, std::int64_t run_id) { return "{\"project_id\":" + num(project_id) + ",\"run_id\":" + num(run_id) + "}"; }

        /** Chains answer yesterday's requests before the day is booked, so tickets for the new shows sell at once. */
        bool chains_answer(Tick& t, std::string* e)
        {
            std::set<RunMarketKey> on_sale;
            for (const RunMarket& r : t.rms)
            {
                if (r.status == "booking" || r.status == "playing") on_sale.insert({r.run_id, r.market_id});
            }
            std::vector<ExtraShowsAnswer> answers;
            if (!answer_extra_show_requests(t.conn, t.today, on_sale, answers, e)) return false;
            // One letter for each film, however many countries were asked.
            for (std::size_t i = 0; i < answers.size(); ++i)
            {
                const std::int64_t run_id = answers[i].run_id;
                bool told = false;
                for (std::size_t k = 0; k < i; ++k) told = told || answers[k].run_id == run_id;
                if (told || answers[i].company_id != t.ectx.state().player_company_id) continue;
                std::string body;
                std::int64_t shows = 0;
                for (const ExtraShowsAnswer& a : answers)
                {
                    if (a.run_id != run_id) continue;
                    shows += a.shows;
                    body += body.empty() ? "" : "\n";
                    if (a.lapsed)
                    {
                        body += a.market_name + ": the film is no longer on sale there.";
                    }
                    else if (a.shows > 0)
                    {
                        body += a.market_name + ": " + num(a.agreed) + " of " + num(a.chains) + " cinema chains open early or late. " + grouped(a.shows) + " more shows with " +
                                grouped(a.seats) + " seats on " + num(a.days) + (a.days == 1 ? " day." : " days.");
                    }
                    else if (a.already > 0 && a.no_halls == 0)
                    {
                        body += a.market_name + ": the cinemas already open early and late for the film wherever it fills their halls.";
                    }
                    else if (a.no_halls > 0)
                    {
                        body += a.market_name + ": the cinemas would like to, but other films already have their early and late halls.";
                    }
                    else
                    {
                        body += a.market_name + ": no chain adds shows. No day is close enough to selling out yet.";
                    }
                }
                t.notify(answers[i].company_id, "release.extra_shows", (shows > 0 ? "Extra shows for " : "No extra shows for ") + answers[i].title, body,
                         run_payload(answers[i].project_id, run_id));
            }
            return true;
        }

        /** Rival studios ask for extra shows when seats run out; the player is told once and decides. */
        bool full_houses(Tick& t, std::string* e)
        {
            std::map<std::int64_t, std::vector<const RunMarket*>> mine;
            for (const RunMarket& r : t.rms)
            {
                if (!r.sells_out) continue;
                if (r.producer_id == t.ectx.state().player_company_id) mine[r.run_id].push_back(&r);
                else if (!npc_ask_extra_shows(t.conn, r.run_id, r.market_id, r.producer_id, t.today, e)) return false;
            }
            for (const auto& [run_id, places] : mine)
            {
                std::int64_t told = 0;
                {
                    Sql q(t.conn, "SELECT seats_short_at IS NOT NULL OR EXISTS(SELECT 1 FROM extra_show_request x WHERE x.run_id=r.id) FROM release_run r WHERE r.id=?;");
                    q.i(run_id);
                    if (!q.one(told, e)) return false;
                }
                if (told != 0) continue;
                Sql u(t.conn, "UPDATE release_run SET seats_short_at=? WHERE id=?;");
                u.i(t.today).i(run_id);
                if (!u.exec(e)) return false;
                std::string where;
                for (std::size_t i = 0; i < places.size(); ++i)
                {
                    where += (i == 0U ? "" : (i + 1U == places.size() ? " and " : ", ")) + t.markets.at(places[i]->market_id).name;
                }
                const RunMarket& r = *places.front();
                t.notify(r.producer_id, "release.seats_short", "Seats are running out: " + r.title,
                         r.title + " is on course to sell out in " + where + ". Ask the cinemas for extra shows in CineBook; every chain answers the next morning.",
                         run_payload(r.project_id, run_id));
            }
            return true;
        }

        /** Round numbers of the advance sale, until the day a film opens. */
        bool advance_milestones(Tick& t, std::string* e)
        {
            std::set<std::int64_t> done;
            for (const RunMarket& r : t.rms)
            {
                if (r.booking_opens_at >= t.today || r.release_at < t.today || !done.insert(r.run_id).second) continue;
                std::int64_t best = 0;
                if (!record_booking_milestones(t.conn, r.run_id, t.today, best, e)) return false;
                if (best == 0) continue;
                t.notify(r.producer_id, "release.advance_milestone", grouped(best) + " tickets sold in advance: " + r.title,
                         r.title + " has sold more than " + grouped(best) + " tickets before " + (r.release_at == t.today ? "its first show." : "it opens."),
                         run_payload(r.project_id, r.run_id));
            }
            return true;
        }

        bool opening_weekend_reports(Tick& t, std::string* e)
        {
            // Monday after a Friday release (or the fourth day of any release).
            std::set<std::int64_t> done;
            for (const RunMarket& r : t.rms)
            {
                if (r.run_status != "playing" || r.release_at + 3 * kDay != t.today || done.count(r.run_id) != 0U) continue;
                done.insert(r.run_id);
                std::int64_t admissions = 0;
                Sql q(t.conn, "SELECT COALESCE(sum(admissions),0) FROM show_day WHERE run_id=? AND day<? AND recognized_at IS NOT NULL;");
                q.i(r.run_id).i(t.today);
                if (!q.one(admissions, e)) return false;
                t.notify(r.producer_id, "release.opening_weekend", "Opening weekend: " + r.title,
                                   r.title + " drew " + num(admissions) + " admissions in its first three days across its markets.",
                                   "{\"project_id\":" + num(r.project_id) + ",\"run_id\":" + num(r.run_id) + "}");
            }
            return true;
        }
    }

    bool handle_release_daily(EventContext& ectx, std::string* error_message)
    {
        SqliteConnection& conn = ectx.conn();
        Tick t{ectx, conn, cal::start_of_day(ectx.event().due_minute), {}, {}, {}, {}, {}, {}, {}};
        if (!load_markets(conn, t.markets, error_message)) return false;
        if (!load_circuits(conn, t.circuits, error_message)) return false;
        if (!load_active_run_markets(conn, t.rms, error_message)) return false;
        for (const RunMarket& r : t.rms)
        {
            if (t.markets.count(r.market_id) == 0U) return fail(error_message, "Release market without exhibition parameters.");
        }
        {
            std::map<std::int64_t, FormatAmounts> masters;
            if (!load_market_formats(conn, t.market_formats, error_message) || !load_circuit_formats(conn, t.today, t.networks, error_message) ||
                !load_run_masters(conn, masters, error_message))
            {
                return false;
            }
            for (RunMarket& r : t.rms)
            {
                const auto it = masters.find(r.run_id);
                if (it == masters.end()) continue;
                r.masters = it->second;
                r.preference = premium_preferences(r.genre, r.masters, t.market_formats[r.market_id], r.second_genre);
            }
        }

        {
            Sql q(conn, "SELECT DISTINCT a.contract_id FROM extra_show x JOIN exhibition_agreement a ON a.id=x.agreement_id WHERE x.day>=?;");
            q.i(t.today);
            while (q.next()) t.with_extras.insert(q.col_i(0));
            if (!q.ok()) return q.fail_into(error_message);
        }

        if (!advance_milestones(t, error_message)) return false;
        if (!recognise(t, error_message)) return false;
        if (!refresh_audience(t, error_message)) return false;
        if (!open_and_release(t, error_message)) return false;
        const std::uint32_t weekday = cal::weekday_from_minute(t.today);
        if (weekday == kWeekdayThursday)
        {
            if (!settle_all(t, error_message)) return false;
            if (!weekly_programme(t, error_message)) return false;
            // What a run took is final once it completes, so it is written down first.
            for (RunMarket& r : t.rms)
            {
                if (r.dirty && !save_run_market(conn, r, error_message)) return false;
                r.dirty = false;
            }
            if (!complete_runs(t, error_message)) return false;
        }
        else if (weekday == kWeekdayFriday)
        {
            // Provisional programme for next week, so its show days can take advance bookings
            // (this is also when a film opening next Friday gets its first screens).
            std::set<std::int64_t> markets;
            for (const RunMarket& r : t.rms)
            {
                if (r.status == "booking" || r.status == "playing") markets.insert(r.market_id);
            }
            for (std::int64_t market_id : markets)
            {
                if (!programme_market(t, market_id, t.today + 7 * kDay, t.today + 13 * kDay, error_message)) return false;
            }
        }
        if (!chains_answer(t, error_message)) return false;
        if (!book(t, error_message)) return false;
        if (!full_houses(t, error_message)) return false;
        if (!opening_weekend_reports(t, error_message)) return false;
        if (!t.flush(error_message)) return false;
        for (const RunMarket& r : t.rms)
        {
            if (r.dirty && !save_run_market(conn, r, error_message)) return false;
        }
        {
            Sql d(conn, "DELETE FROM booking_hour WHERE hour_at<?;");
            d.i(t.today - kHourlyRetentionDays * kDay);
            if (!d.exec(error_message)) return false;
        }

        std::int64_t active = 0;
        {
            Sql q(conn, "SELECT count(*) FROM release_run WHERE status IN('planned','booking','playing');");
            if (!q.one(active, error_message)) return false;
        }
        if (active == 0) return true;
        return ectx.schedule(t.today + kDay, kPriorityReleaseDaily, kEventReleaseDaily, std::nullopt, "{}", error_message);
    }

    // =====================================================================
    // Clashes (T6.8)
    // =====================================================================

    namespace
    {
        /** Two leading figures are as much as a forecast can promise. */
        std::int64_t about(std::int64_t v)
        {
            std::int64_t unit = 1;
            while (v / unit >= 100) unit *= 10;
            return (v + unit / 2) / unit * unit;
        }

        std::int64_t week_demand(const std::vector<RunMarket>& rms, const RunMarket& film, const MarketParams& m, std::int64_t from, std::int64_t without)
        {
            std::int64_t sum = 0;
            for (std::int64_t day = from; day < from + 7 * kDay; day += kDay)
            {
                if (!plays_on(film, day)) continue;
                Crowd all;
                for (const RunMarket& r : rms)
                {
                    if (r.run_id == without || !plays_on(r, day)) continue;
                    const Crowd c = crowd_of(r, m, day);
                    all.plain += c.plain;
                    all.extra += c.extra;
                }
                sum += demand_for(film, m, day, all);
            }
            return sum;
        }
    }

    bool clash_outlook(SqliteConnection& conn, std::int64_t player, std::int64_t market_id, std::int64_t week_from, std::int64_t now, ClashOutlook& out, std::string* e)
    {
        out = ClashOutlook{};
        out.market_id = market_id;
        out.week_from = week_from;
        std::map<std::int64_t, MarketParams> markets;
        if (!load_markets(conn, markets, e)) return false;
        const auto mit = markets.find(market_id);
        if (mit == markets.end())
        {
            out.problem = "Unknown country.";
            return true;
        }
        if (week_from != cal::start_of_day(week_from) || cal::weekday_from_minute(week_from) != kWeekdayFriday)
        {
            out.problem = "A week in cinemas starts on a Friday.";
            return true;
        }
        const MarketParams& m = mit->second;
        for (std::int64_t day = week_from; day < week_from + 7 * kDay; day += kDay) out.visits += pool_day(m, day);
        {
            Sql q(conn, "SELECT COALESCE(sum(ci.screens),0) FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id WHERE ci.market_id=? AND co.status='active';");
            q.i(market_id);
            if (!q.one(out.screens, e)) return false;
        }
        {
            Sql q(conn,
                "SELECT sf.name,sum(cf.screens) FROM circuit_format cf JOIN cinema_circuit ci ON ci.id=cf.circuit_id JOIN screen_format sf ON sf.code=cf.format_code "
                "JOIN format_partner fp ON fp.format_code=cf.format_code WHERE ci.market_id=?1 AND fp.available_from<=?2 AND cf.effective_from=(SELECT max(y.effective_from) FROM circuit_format y "
                "WHERE y.circuit_id=cf.circuit_id AND y.format_code=cf.format_code AND y.effective_from<=?2) GROUP BY sf.code HAVING sum(cf.screens)>0 ORDER BY sf.position;");
            q.i(market_id).i(now);
            while (q.next()) out.premium_screens.emplace_back(q.col_t(0), q.col_i(1));
            if (!q.ok()) return q.fail_into(e);
        }

        std::vector<RunMarket> all, rms;
        if (!load_active_run_markets(conn, all, e)) return false;
        for (RunMarket& r : all)
        {
            if (r.market_id != market_id || r.release_at > week_from + 6 * kDay || r.release_at + r.weeks * 7 * kDay <= week_from) continue;
            if (r.status == "planned")
            {
                // Tickets are not on sale yet: count with the advertising its distributor will do.
                CompanyLite d;
                if (!load_company_lite(conn, r.distributor_id, d, e)) return false;
                r.awareness = std::max(r.awareness, r.returning ? return_push_awareness(d.reputation) : opening_push(d.reputation, r.size.event_bp));
                r.status = "booking";
            }
            if (r.status == "booking" || r.status == "playing") rms.push_back(std::move(r));
        }

        const RunMarket* mine = nullptr; // the player's film of the week: the one that opens, or the one that draws most
        std::vector<std::int64_t> expected(rms.size(), 0);
        std::int64_t mine_expected = 0;
        for (std::size_t i = 0; i < rms.size(); ++i)
        {
            expected[i] = week_demand(rms, rms[i], m, week_from, 0);
            if (rms[i].producer_id != player) continue;
            const bool opens = rms[i].release_at >= week_from;
            const bool better = mine == nullptr || (opens && mine->release_at < week_from) || (opens == (mine->release_at >= week_from) && expected[i] > mine_expected);
            if (!better) continue;
            mine = &rms[i];
            mine_expected = expected[i];
        }
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < rms.size(); ++i)
        {
            const RunMarket& r = rms[i];
            if (r.release_at >= week_from || r.producer_id == player || (out.visits > 0 && expected[i] * 10000 / out.visits >= kClashStillPlayingBp)) order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const bool oa = rms[a].release_at >= week_from, ob = rms[b].release_at >= week_from;
            return oa != ob ? oa : expected[a] > expected[b];
        });
        if (order.size() > kClashFilms) order.resize(kClashFilms);

        for (std::size_t i : order)
        {
            const RunMarket& r = rms[i];
            ClashFilm f;
            f.run_id = r.run_id;
            f.project_id = r.project_id;
            f.movie_id = r.movie_id;
            f.title = r.title;
            f.is_mine = r.producer_id == player;
            f.returning = r.returning;
            f.opens_here = r.release_at >= week_from;
            f.release_at = r.release_at;
            const std::int64_t alone = std::max(expected[i], week_demand({r}, r, m, week_from, 0));
            f.tickets_low = about(expected[i] * (100 - kClashSpreadPct) / 100);
            f.tickets_high = about(expected[i] * (100 + kClashSpreadPct) / 100);
            f.alone_low = about(alone * (100 - kClashSpreadPct) / 100);
            f.alone_high = about(alone * (100 + kClashSpreadPct) / 100);
            f.lost_pct = alone > 0 ? ((alone - expected[i]) * 100 + alone / 2) / alone : 0;
            if (mine != nullptr && mine->run_id != r.run_id && mine_expected > 0)
            {
                const std::int64_t gain = std::max<std::int64_t>(0, week_demand(rms, *mine, m, week_from, r.run_id) - mine_expected);
                f.costs_mine_pct = (gain * 100 + mine_expected / 2) / mine_expected;
            }
            {
                Sql q(conn, "SELECT " GREENLIGHT_GENRE_NAMES("mv", ", ") ",co.name,rm.status FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id JOIN genre g ON g.code=mv.genre_code "
                            "JOIN company co ON co.id=r.producer_id WHERE rm.run_id=? AND rm.market_id=?;");
                q.i(r.run_id).i(market_id);
                if (q.next())
                {
                    f.genre = q.col_t(0);
                    f.studio = q.col_t(1);
                    f.status = q.col_t(2);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT COALESCE(sum(capacity),0) FROM show_day WHERE run_id=? AND market_id=? AND day BETWEEN ? AND ?;");
                q.i(r.run_id).i(market_id).i(week_from).i(week_from + 6 * kDay);
                if (!q.one(f.seats, e)) return false;
            }
            {
                // Screens cinemas gave for the week, and the formats it could be shown in.
                Sql q(conn,
                    "SELECT sf.name,sf.kind='premium',(SELECT COALESCE(sum(p.screens),0) FROM programme_week p JOIN exhibition_agreement a ON a.id=p.agreement_id "
                    "WHERE a.run_id=?1 AND a.contract_id=?2 AND p.week_start=?3 AND p.format=sf.code),"
                    "EXISTS(SELECT 1 FROM movie_version v WHERE v.movie_id=?4 AND v.format=sf.code AND v.state='approved') FROM screen_format sf ORDER BY sf.position;");
                q.i(r.run_id).i(r.contract_id).i(week_from).i(r.movie_id);
                while (q.next())
                {
                    f.screens += q.col_i(2);
                    if (q.col_i(1) != 0 && (q.col_i(2) > 0 || (q.col_i(3) != 0 && f.seats == 0))) f.premium.emplace_back(q.col_t(0), q.col_i(2));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                // Days that are over; today's bookings are still coming in.
                Sql q(conn, "SELECT day,sum(sold-cancelled) FROM booking_day WHERE run_id=? AND market_id=? AND day BETWEEN ? AND ? AND day<? GROUP BY day ORDER BY day;");
                q.i(r.run_id).i(market_id).i(r.booking_opens_at).i(r.release_at - kDay).i(cal::start_of_day(now));
                while (q.next()) f.advance.push_back(std::max<std::int64_t>(0, q.col_i(1)));
                if (!q.ok()) return q.fail_into(e);
            }
            out.films.push_back(std::move(f));
        }
        return true;
    }

    void register_release_handlers(CareerCalendar& calendar) { calendar.register_handler(kEventReleaseDaily, &handle_release_daily); }

    // =====================================================================
    // NPC release planning
    // =====================================================================

    bool npc_plan_release(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        {
            std::int64_t active = 0;
            Sql q(conn, "SELECT count(*) FROM release_run WHERE project_id=? AND status IN('planned','booking','playing');");
            q.i(project_id);
            if (!q.one(active, e)) return false;
            if (active > 0) return true;
        }
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.stage != "release_ready") return true;
        // A film that was promised for a quarter does not come before it (T7.10).
        std::int64_t promised = 0;
        {
            Sql q(conn, "SELECT COALESCE(max(planned_for),0) FROM franchise_film WHERE project_id=?;");
            q.i(project_id);
            if (!q.one(promised, e)) return false;
            if (promised > ctx.now() + kNpcPhasePlanDays * kDay) return true;
        }
        CompanyLite c;
        if (!load_company_lite(conn, company_id, c, e)) return false;
        std::map<std::int64_t, MarketParams> markets;
        MoneyByMarket money;
        if (!load_markets(conn, markets, e) || !load_market_money(conn, money, e)) return false;

        // Markets with cinemas, home first, then by what their tickets bring in.
        std::vector<std::int64_t> order;
        {
            std::vector<std::pair<std::int64_t, std::int64_t>> sized;
            for (const auto& [id, m] : markets)
            {
                std::int64_t circuits = 0;
                Sql q(conn, "SELECT count(*) FROM cinema_circuit ci JOIN company co ON co.id=ci.exhibitor_id WHERE ci.market_id=? AND co.status='active';");
                q.i(id);
                if (!q.one(circuits, e)) return false;
                if (circuits == 0) continue;
                if (id == c.home_market_id) continue;
                sized.emplace_back(-tickets_counted_in(annual_admissions(m), money[id], money[c.home_market_id]), id);
            }
            std::sort(sized.begin(), sized.end());
            if (markets.count(c.home_market_id) != 0U) order.push_back(c.home_market_id);
            for (const auto& s : sized) order.push_back(s.second);
        }
        BudgetTier tier = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, tier);
        std::int64_t foreign = 0;
        switch (tier)
        {
        case BudgetTier::Micro:
        case BudgetTier::Low: foreign = risk_appetite >= 7000 ? 1 : 0; break;
        case BudgetTier::Mid: foreign = risk_appetite >= 4000 ? 1 : 0; break;
        case BudgetTier::High: foreign = 2; break;
        case BudgetTier::Tentpole:
        case BudgetTier::Mega: foreign = 99; break;
        }

        const bool home_has_cinemas = !order.empty() && order.front() == c.home_market_id;
        if (!home_has_cinemas) foreign = std::max<std::int64_t>(foreign, 1);
        StudioArgs args;
        args.project_id = project_id;
        std::int64_t foreign_added = 0;
        for (std::int64_t market_id : order)
        {
            const bool home = market_id == c.home_market_id;
            if (!home && foreign_added >= foreign) break;
            std::vector<std::pair<std::int64_t, std::int64_t>> dists; // (-reputation, id)
            {
                Sql q(conn,
                    "SELECT co.id,co.reputation FROM company co JOIN company_role r ON r.company_id=co.id AND r.role='distributor' "
                    "WHERE co.home_market_id=? AND co.status='active' AND co.id<>? ORDER BY co.id;");
                q.i(market_id).i(company_id);
                while (q.next()) dists.emplace_back(-q.col_i(1), q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            std::sort(dists.begin(), dists.end());
            bool placed = false;
            for (const auto& d : dists)
            {
                DistributionQuote quote;
                if (!quote_distribution(conn, project_id, market_id, d.second, quote, e)) return false;
                if (quote.accepts)
                {
                    args.assignments.emplace_back(market_id, d.second);
                    placed = true;
                    break;
                }
            }
            if (home && !placed) return true; // nobody will take it at home this month
            if (!home && placed) ++foreign_added;
        }
        if (args.assignments.empty()) return true;

        // The first Friday at least four weeks out, and after its festival, that is not crowded at home.
        std::int64_t premiere = 0;
        if (!npc_premiere(ctx, company_id, project_id, premiere, e)) return false;
        std::int64_t day = std::max(cal::start_of_day(ctx.now()) + kNpcReleaseLeadDays * kDay, cal::start_of_day(premiere) + (premiere > 0 ? kDay : 0));
        day = std::max(day, promised);
        while (cal::weekday_from_minute(day) != kWeekdayFriday) day += kDay;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            std::int64_t crowded = 0;
            Sql q(conn,
                "SELECT count(*) FROM release_run r JOIN release_market m ON m.run_id=r.id WHERE r.release_at=? AND m.market_id=? "
                "AND r.status IN('planned','booking','playing');");
            q.i(day).i(args.assignments.front().first);
            if (!q.one(crowded, e)) return false;
            if (crowded < kNpcMaxReleasesPerDay) break;
            day += 7 * kDay;
        }
        args.release_at = day;
        // What people abroad cannot follow is dubbed first where that pays; it is ready before bookings open.
        std::set<std::int64_t> abroad;
        for (const auto& [market_id, distributor] : args.assignments)
        {
            if (markets.at(market_id).language != p.language) abroad.insert(market_id);
        }
        if (!abroad.empty() && !npc_order_dubs(ctx, company_id, project_id, abroad, e)) return false;
        (void)apply_studio_action(ctx, company_id, StudioAction::PlanRelease, args);
        return true;
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    std::int64_t screens_for_visits(const std::string& market_code, bool real, std::int64_t visits, std::int64_t visits_at_start) noexcept
    {
        const MarketTemplate* country = real ? find_market_template(market_code) : nullptr;
        if (country == nullptr) return visits / kAdmissionsPerScreenYear;
        std::int64_t out = 0;
        return visits_at_start > 0 && mul_div(country->screens, visits, visits_at_start, out) ? out : country->screens;
    }

    bool ensure_release_operations(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Release operations upgrade failed: " + why);
        };
        std::string e;
        struct Rule
        {
            std::int64_t id;
            const char* module;
            const char* version;
            const char* status;
            std::string config;
        };
        const Rule rules[] = {
            {kRuleExhibition, "exhibition", kExhibitionVersion, "provisional",
             "{\"circuits\":\"one_per_exhibitor_home_market\",\"screens\":\"annual_admissions*demand/" + num(kAdmissionsPerScreenYear) +
                 "\",\"slots\":{\"standard\":[180,5],\"long\":[225,4]},\"turnaround_min\":20,\"headroom_bp\":16000,"
                 "\"max_film_bp\":5000,\"max_tracked_bp\":7000,\"min_occupancy_bp\":500}"},
            {kRuleDemand, "audience_demand", kDemandVersion, "provisional",
             "{\"pool\":\"population*admissions_per_capita*demand_index*weekday/365\",\"attraction\":\"awareness*appeal^2.5*novelty*language*repeat\","
             "\"appeal_pre\":[40,35,25],\"appeal_post\":[45,30,25],\"background\":\"500e6*sqrt(market/1.47e9)\",\"tracked_competition\":3,"
             "\"foreign_language_bp\":4500,\"reach_per_admission\":\"5+max(0,wom-5000)/100\",\"no_show_bp\":200,\"cancel_bp\":150,\"advance_cumulative_bp\":[10000,5000,3500,2500,1800,1200,600]}"},
            {kRuleSettlement, "settlement", kSettlementPolicyCode, "approved",
             "{\"approved\":\"by the owner on 2026-12-28\",\"basis\":\"net=gross-ticket_tax\",\"exhibitor_bp\":" + num(kExhibitorBp) + ",\"distributor_bp\":" + num(kDistributorBp) +
                 ",\"producer\":\"remainder\",\"weeks\":\"all alike\",\"cadence\":\"weekly_thursday\",\"fx\":\"stored_rate_at_settlement\",\"replaces\":16}"},
            {kRuleRelease, "release", kReleaseVersion, "provisional",
             "{\"lead_days\":[14,365],\"booking_window_days\":7,\"max_run_weeks\":16,\"verdict_bp\":{\"blockbuster\":30000,\"hit\":15000,"
             "\"average\":10000,\"flop\":5000},\"distributor_min_share_bp\":\"max(0,(rep-3000)/40)\",\"release_push\":\"2500+rep/4\"}"},
            {kRuleEvents, "audience_demand", kEventsVersion, "provisional",
             "{\"share\":\"pull/(pull+others+extra_of_others*crowding+background)\",\"pull\":\"attraction+extra\",\"extra\":\"attraction^2/1e8*draw*scale\",\"draw\":" + num(kEventDraw) +
                 ",\"crowding_pct\":" + num(kEventCrowdingPct) + ",\"background_divided_by\":" + num(kBackgroundShare) + ",\"reach_bp\":[" + num(reach_bp(BudgetTier::Micro)) + "," + num(reach_bp(BudgetTier::Low)) + "," +
                 num(reach_bp(BudgetTier::Mid)) + "," + num(reach_bp(BudgetTier::High)) + "," + num(reach_bp(BudgetTier::Tentpole)) + "," + num(reach_bp(BudgetTier::Mega)) + "]" + ",\"scale_bp\":{\"tentpole\":" +
                 num(event_scale_bp(BudgetTier::Tentpole)) + ",\"mega\":" + num(event_scale_bp(BudgetTier::Mega)) + "},\"foreign_event_bp\":" + num(kForeignEventBp) + ",\"foreign_size_bp\":" + num(kForeignSizeBp) + ",\"other_languages_bp\":" + num(kNotEnglishBp) + ",\"small_country_tickets\":" + num(kSmallCountryTickets) + ",\"distributor_min_share_times\":" + num(kRealisticMinShare) + ",\"most_people\":{\"population_pct\":" + num(kMostPeoplePct) + ",\"part_of_a_year\":" + num(kMostPeopleOfYear) + "},\"event_push\":" + num(kEventPushAwareness) + ",\"replaces\":15}"},
        };
        {
            // The shares were a test for a long time, and messages of that time say so (T7.16).
            Sql told(conn, "UPDATE inbox_item SET body=replace(replace(replace(body,' Settlement terms are TEST-ONLY until the real policy is approved.',''),' Settlement terms were TEST-ONLY.',''),'; settlement terms were TEST-ONLY.','.') "
                           "WHERE NOT EXISTS(SELECT 1 FROM rule_version WHERE id=?) AND body LIKE '%TEST-ONLY%';");
            told.i(kRuleSettlement);
            if (!told.exec(&e)) return abort(e);
        }
        for (const Rule& rule : rules)
        {
            Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(rule.id).t(rule.module).t(rule.version).t(rule.status).t(core::hash::to_hex64(core::hash::fnv1a64(rule.config))).t(rule.config);
            if (!ins.exec(&e)) return abort(e);
        }

        if (!ensure_outcome_rules(conn, &e)) return abort(e);

        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);

        // Market parameters and genre taste.
        struct MarketRow
        {
            std::int64_t id;
            std::string code;
            std::int64_t annual;
            std::int64_t demand;
        };
        std::vector<MarketRow> markets;
        {
            Sql q(conn,
                "SELECT m.id,m.code,s.population/1000*s.admissions_per_capita_milli,s.demand_index FROM market m JOIN market_snapshot s "
                "ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) ORDER BY m.id;");
            while (q.next()) markets.push_back(MarketRow{q.col_i(0), q.col_t(1), q.col_i(2), q.col_i(3)});
            if (!q.ok()) return abort(q.error());
        }
        std::int64_t scale = kOldMoneyScale;
        if (!money_scale(conn, scale, &e)) return abort(e);
        const bool new_economy = realistic(scale);
        bool real = false;
        if (!real_countries(conn, real, &e)) return abort(e);
        // The invented countries of careers made before the data pack "t6-datapack-2".
        const std::map<std::string, std::int64_t> older_tax = {{"VRD", 1800}, {"NVT", 700}, {"TNK", 1000}, {"VLM", 2000}, {"SLV", 1600}};
        const auto& genres = genre_catalogue();
        for (const MarketRow& m : markets)
        {
            std::int64_t have = 0;
            {
                Sql q(conn, "SELECT count(*) FROM market_exhibition WHERE market_id=?;");
                q.i(m.id);
                if (!q.one(have, &e)) return abort(e);
            }
            core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t4.market", static_cast<std::uint64_t>(m.id)));
            const MarketTemplate* country = find_market_template(m.code);
            const auto older = older_tax.find(m.code);
            const std::int64_t tax = country != nullptr ? country->ticket_tax_bp : (older != older_tax.end() ? older->second : uniform_i64(rng, 500, 2000));
            if (have == 0)
            {
                std::int64_t ratio = 0;
                if (!mul_div(std::max<std::int64_t>(1, m.annual), 1'000'000, kBackgroundReferenceAdmissions, ratio)) ratio = 1'000'000;
                std::int64_t background = std::max<std::int64_t>(1, kBackgroundAttractionBase / 1000 * isqrt(ratio));
                if (new_economy) background = std::max<std::int64_t>(1, background / kBackgroundShare * (country != nullptr ? country->other_films_bp : 10'000) / 10'000);
                Sql ins(conn, "INSERT INTO market_exhibition(market_id,ticket_tax_bp,background_attraction,rule_version_id) VALUES(?,?,?,?);");
                ins.i(m.id).i(tax).i(background).i(new_economy ? kRuleEvents : kRuleDemand);
                if (!ins.exec(&e)) return abort(e);
            }
            core::random::RandomEngine grng(core::hash::derive_seed32(state.seed, "t4.genre_affinity", static_cast<std::uint64_t>(m.id)));
            for (const GenreInfo& g : genres)
            {
                const std::int64_t affinity = uniform_i64(grng, 3000, 10000);
                Sql ins(conn, "INSERT OR IGNORE INTO market_genre_affinity(market_id,genre_code,affinity) VALUES(?,?,?);");
                ins.i(m.id).t(g.code).i(affinity);
                if (!ins.exec(&e)) return abort(e);
            }
        }

        // Exhibitor circuits, sized to each market's cinema-going.
        for (const MarketRow& m : markets)
        {
            struct Ex
            {
                std::int64_t id;
                std::string name;
                std::int64_t reputation;
                std::int64_t founded;
                bool has_circuit;
            };
            std::vector<Ex> exhibitors;
            {
                Sql q(conn,
                    "SELECT c.id,c.name,c.reputation,c.founded_at,EXISTS(SELECT 1 FROM cinema_circuit ci WHERE ci.exhibitor_id=c.id) FROM company c "
                    "JOIN company_role r ON r.company_id=c.id AND r.role='exhibitor' WHERE c.home_market_id=? ORDER BY c.id;");
                q.i(m.id);
                while (q.next()) exhibitors.push_back(Ex{q.col_i(0), q.col_t(1), q.col_i(2), q.col_i(3), q.col_i(4) != 0});
                if (!q.ok()) return abort(q.error());
            }
            if (exhibitors.empty()) continue;
            const std::int64_t visits = m.annual / 10'000 * m.demand;
            const std::int64_t target_screens = std::max<std::int64_t>(static_cast<std::int64_t>(exhibitors.size()) * 4, screens_for_visits(m.code, real, visits, visits));
            std::vector<std::int64_t> weights;
            for (const Ex& x : exhibitors) weights.push_back(1000 + x.reputation);
            const std::vector<std::int64_t> screens = apportion(target_screens, weights);
            for (std::size_t i = 0; i < exhibitors.size(); ++i)
            {
                const Ex& x = exhibitors[i];
                if (x.has_circuit) continue;
                core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t4.circuit", static_cast<std::uint64_t>(x.id)));
                const std::int64_t s = std::max<std::int64_t>(4, screens[i]);
                const std::int64_t per_venue = uniform_i64(rng, kScreensPerVenueLo, kScreensPerVenueHi);
                const std::int64_t venues = std::max<std::int64_t>(1, s / per_venue);
                const std::int64_t seats = uniform_i64(rng, kSeatsPerScreenLo, kSeatsPerScreenHi);
                Sql ins(conn,
                    "INSERT INTO cinema_circuit(exhibitor_id,market_id,name,venues,screens,avg_seats,format,opened_at) VALUES(?,?,?,?,?,?,'2d',?);");
                ins.i(x.id).i(m.id).t(x.name).i(venues).i(s).i(seats).i(x.founded);
                if (!ins.exec(&e)) return abort(e);
            }
        }

        // Careers saved mid-release resume the daily market.
        std::int64_t active = 0;
        {
            Sql q(conn, "SELECT count(*) FROM release_run WHERE status IN('planned','booking','playing');");
            if (!q.one(active, &e)) return abort(e);
        }
        bool pending = false;
        if (!event_pending(conn, kEventReleaseDaily, pending, &e)) return abort(e);
        if (active > 0 && !pending)
        {
            if (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_day(state.current_minute) + kDay, kPriorityReleaseDaily,
                                    kEventReleaseDaily, std::nullopt, "{}", nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
