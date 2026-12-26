#include "awards.h"
#include "crew.h"

#include "exchange_rates.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "world_data_pack.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <vector>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;

    namespace
    {
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::int64_t kHour = cal::kCalMinutesPerHour;

        bool fail(std::string* e, std::string msg)
        {
            if (e != nullptr) *e = std::move(msg);
            return false;
        }
        std::int64_t clampv(std::int64_t v, std::int64_t lo, std::int64_t hi) { return v < lo ? lo : (v > hi ? hi : v); }
        std::string num(std::int64_t v) { return std::to_string(v); }

        OpResult from_error(const std::string& why)
        {
            if (pc::is_insufficient_funds(why))
            {
                const auto colon = why.find(':');
                return OpResult::error("insufficient_funds", colon == std::string::npos ? why : why.substr(colon + 1));
            }
            return OpResult::error("failed", why);
        }

        std::int64_t date_minute(std::int32_t year, std::uint32_t month, std::uint32_t day)
        {
            return cal::minute_from_date(cal::CivilDate{year, month, day});
        }

        struct CategoryDef
        {
            const char* code;
            const char* name;
            const char* subject_kind;
            const char* role_kind; // credited role judged (nullptr: the film)
            const char* component = nullptr; // T6.10: the part of the film judged; only films that have it can win
        };
        const CategoryDef kAwardCategories[] = {
            {"best_film", "Best Film", "movie", nullptr},
            {"best_director", "Best Director", "person", "director"},
            {"best_lead", "Best Lead Performance", "person", "lead_actor"},
            {"best_supporting", "Best Supporting Performance", "person", "supporting_actor"},
            {"best_screenplay", "Best Screenplay", "person", "writer"},
            {"best_cinematography", "Best Cinematography", "person", "cinematographer", "cinematography"},
            {"best_music", "Best Music", "person", "composer", "music"},
            {"best_editing", "Best Editing", "person", "editor", "editing"},
            {"best_effects", "Best Visual Effects", "movie", nullptr, "effects"},
        };
        const CategoryDef kFestivalCategories[] = {
            {"grand_prize", "Grand Prize", "movie", nullptr},
            {"jury_prize", "Jury Prize", "movie", nullptr},
        };

        // Fictional festivals, by season slot.
        struct FestivalDef
        {
            const char* name;
            const char* short_name;
            std::uint32_t month;
            std::uint32_t day;
        };
        const FestivalDef kFestivals[kFestivalSlots] = {
            {"Lumen Film Festival", "Lumen", 5U, 14U},
            {"Harbourlight Film Festival", "Harbourlight", 9U, 3U},
            {"Silver Reel Festival", "Silver Reel", 10U, 22U},
        };
        constexpr const char* kInternationalName = "Meridian Screen Awards";
        constexpr const char* kInternationalShort = "Meridian Awards";

        struct EventInfo
        {
            std::int64_t id = 0;
            std::int64_t body_id = 0;
            std::int64_t edition = 0;
            std::int64_t eligible_from = 0;
            std::int64_t eligible_until = 0;
            std::int64_t reminder_at = 0;
            std::int64_t entries_close_at = 0;
            std::int64_t nominations_at = 0;
            std::int64_t opens_at = 0;
            std::int64_t ceremony_at = 0;
            std::string status;
            std::string body_name;
            std::string scope;
            std::int64_t slot = 0;
            std::int64_t market_id = 0; // 0: international
            std::string market_name;

            bool festival() const { return scope == "festival"; }
            bool international() const { return scope == "international"; }
            std::string title() const { return body_name + " " + num(edition); }
        };

        bool load_event(SqliteConnection& conn, std::int64_t id, EventInfo& out, std::string* e)
        {
            Sql q(conn,
                "SELECT e.id,e.body_id,e.edition,e.eligible_from,e.eligible_until,e.reminder_at,e.entries_close_at,e.nominations_at,"
                "COALESCE(e.opens_at,0),e.ceremony_at,e.status,b.name,b.scope,b.slot,COALESCE(b.market_id,0),COALESCE(mk.name,'') "
                "FROM award_event e JOIN award_body b ON b.id=e.body_id LEFT JOIN market mk ON mk.id=b.market_id WHERE e.id=?;");
            q.i(id);
            if (!q.next()) return q.ok() ? fail(e, "Award event not found.") : q.fail_into(e);
            out.id = q.col_i(0);
            out.body_id = q.col_i(1);
            out.edition = q.col_i(2);
            out.eligible_from = q.col_i(3);
            out.eligible_until = q.col_i(4);
            out.reminder_at = q.col_i(5);
            out.entries_close_at = q.col_i(6);
            out.nominations_at = q.col_i(7);
            out.opens_at = q.col_i(8);
            out.ceremony_at = q.col_i(9);
            out.status = q.col_t(10);
            out.body_name = q.col_t(11);
            out.scope = q.col_t(12);
            out.slot = q.col_i(13);
            out.market_id = q.col_i(14);
            out.market_name = q.col_t(15);
            return true;
        }

        struct BodyInfo
        {
            std::int64_t id = 0;
            std::string scope;
            std::int64_t slot = 0;
        };

        bool load_body(SqliteConnection& conn, std::int64_t id, BodyInfo& out, std::string* e)
        {
            Sql q(conn, "SELECT id,scope,slot FROM award_body WHERE id=?;");
            q.i(id);
            if (!q.next()) return q.ok() ? fail(e, "Award body not found.") : q.fail_into(e);
            out.id = q.col_i(0);
            out.scope = q.col_t(1);
            out.slot = q.col_i(2);
            return true;
        }

        AwardSchedule schedule_for(const BodyInfo& b, std::int32_t year)
        {
            if (b.scope == "international") return international_schedule(year);
            if (b.scope == "festival") return festival_schedule(year, b.slot);
            return award_schedule(year, b.slot);
        }

        /** (kind, due, award_event_id) -> scheduled. Handlers use the event context, upgrades the career state. */
        using Scheduler = std::function<bool(const char* kind, std::int64_t due, std::int64_t award_event_id, std::string* e)>;

        bool has_event(SqliteConnection& conn, const char* kind, std::int64_t subject, bool& out, std::string* e)
        {
            Sql q(conn, "SELECT count(*) FROM scheduled_event WHERE kind=? AND subject_id=? AND state<>'cancelled';");
            q.t(kind).i(subject);
            std::int64_t n = 0;
            if (!q.one(n, e)) return false;
            out = n > 0;
            return true;
        }

        /** Schedules whichever of an open edition's events are missing (reminder only while still ahead). A `fresh` edition has none yet. */
        bool ensure_open_events(SqliteConnection& conn, const Scheduler& schedule, const EventInfo& ev, std::int64_t now, bool fresh, std::string* e)
        {
            struct Step
            {
                const char* kind;
                std::int64_t due;
                bool only_if_ahead;
            };
            const Step steps[] = {
                {kEventAwardReminder, ev.reminder_at, true},
                {kEventAwardEntries, ev.entries_close_at, false},
                {kEventAwardNominations, ev.nominations_at, false},
            };
            for (const Step& s : steps)
            {
                if (s.only_if_ahead && s.due <= now) continue;
                bool exists = false;
                if (!fresh && !has_event(conn, s.kind, ev.id, exists, e)) return false;
                if (!exists && !schedule(s.kind, std::max(now, s.due), ev.id, e)) return false;
            }
            return true;
        }

        /** Creates the body's edition for `year` (if missing) and schedules its events. */
        bool open_edition(SqliteConnection& conn, const Scheduler& schedule, std::int64_t body_id, std::int32_t year, std::int64_t now,
                          std::string* e)
        {
            BodyInfo b;
            if (!load_body(conn, body_id, b, e)) return false;
            const AwardSchedule s = schedule_for(b, year);
            bool fresh = false;
            {
                Sql ins(conn,
                    "INSERT OR IGNORE INTO award_event(body_id,edition,eligible_from,eligible_until,reminder_at,entries_close_at,nominations_at,"
                    "opens_at,ceremony_at,status,rule_version_id) VALUES(?,?,?,?,?,?,?,?,?,'open',?);");
                ins.i(body_id).i(year).i(s.eligible_from).i(s.eligible_until).i(s.reminder_at).i(s.entries_close_at).i(s.nominations_at)
                    .opt(s.opens_at > 0 ? std::optional<std::int64_t>(s.opens_at) : std::nullopt).i(s.ceremony_at).i(kRuleAwards);
                if (!ins.exec(e)) return false;
                fresh = sqlite3_changes(conn.handle()) > 0;
            }
            std::int64_t event_id = 0;
            {
                Sql q(conn, "SELECT id FROM award_event WHERE body_id=? AND edition=? AND status='open';");
                q.i(body_id).i(year);
                if (!q.next()) return q.ok() ? true : q.fail_into(e);
                event_id = q.col_i(0);
            }
            EventInfo ev;
            if (!load_event(conn, event_id, ev, e)) return false;
            return ensure_open_events(conn, schedule, ev, now, fresh, e);
        }

        std::int64_t latest_popularity(SqliteConnection& conn, std::int64_t person, std::int64_t market, std::string* e, bool& ok)
        {
            Sql q(conn, "SELECT rating FROM person_popularity WHERE person_id=? AND market_id=? ORDER BY at_minute DESC LIMIT 1;");
            q.i(person).i(market);
            std::int64_t v = 0;
            if (q.next()) v = q.col_i(0);
            ok = q.ok();
            if (!ok) q.fail_into(e);
            return v;
        }

        bool raise_popularity(SqliteConnection& conn, std::int64_t person, std::int64_t market, std::int64_t at, std::int64_t delta, std::string* e)
        {
            bool ok = true;
            const std::int64_t before = latest_popularity(conn, person, market, e, ok);
            if (!ok) return false;
            const std::int64_t after = clampv(before + delta, 0, 10000);
            if (after == before) return true;
            Sql ins(conn,
                "INSERT INTO person_popularity(person_id,market_id,at_minute,rating) VALUES(?,?,?,?) "
                "ON CONFLICT(person_id,market_id,at_minute) DO UPDATE SET rating=excluded.rating;");
            ins.i(person).i(market).i(at).i(after);
            return ins.exec(e);
        }

        bool move_reputation(SqliteConnection& conn, std::int64_t company, std::int64_t at, std::int64_t delta, const char* reason,
                             std::int64_t nomination_id, std::string* e)
        {
            std::int64_t before = 0;
            {
                Sql q(conn, "SELECT reputation FROM company WHERE id=?;");
                q.i(company);
                if (!q.one(before, e)) return false;
            }
            const std::int64_t after = clampv(before + delta, 0, 10000);
            {
                Sql u(conn, "UPDATE company SET reputation=? WHERE id=?;");
                u.i(after).i(company);
                if (!u.exec(e)) return false;
            }
            Sql h(conn,
                "INSERT INTO reputation_history(company_id,at_minute,before_rating,after_rating,reason,award_nomination_id,rule_version_id) "
                "VALUES(?,?,?,?,?,?,?);");
            h.i(company).i(at).i(before).i(after).t(reason).i(nomination_id).i(kRuleAwards);
            return h.exec(e);
        }

        /** Markets where the film played (international popularity). */
        bool played_markets(SqliteConnection& conn, std::int64_t movie_id, std::vector<std::int64_t>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT DISTINCT rm.market_id FROM release_market rm JOIN release_run r ON r.id=rm.run_id "
                "WHERE r.movie_id=? AND rm.status IN('playing','ended') AND rm.admissions_total>0 ORDER BY rm.market_id;");
            q.i(movie_id);
            while (q.next()) out.push_back(q.col_i(0));
            return q.ok() ? true : q.fail_into(e);
        }

        bool credited(SqliteConnection& conn, std::int64_t movie_id, const char* role, std::vector<std::int64_t>& out, std::string* e)
        {
            out.clear();
            Sql q(conn, "SELECT person_id FROM movie_credit WHERE movie_id=? AND role_kind=? ORDER BY billing_order,person_id;");
            q.i(movie_id).t(role);
            while (q.next()) out.push_back(q.col_i(0));
            return q.ok() ? true : q.fail_into(e);
        }

        /** Festival buzz: raises awareness and anticipation of the film's project in every market. */
        bool add_buzz(SqliteConnection& conn, std::int64_t movie_id, std::int64_t host_market, std::int64_t at, std::int64_t host,
                      std::int64_t abroad, std::string* e)
        {
            std::int64_t project = 0;
            {
                Sql q(conn, "SELECT project_id FROM movie WHERE id=?;");
                q.i(movie_id);
                if (!q.one(project, e)) return false;
            }
            std::vector<std::int64_t> markets;
            {
                Sql q(conn, "SELECT id FROM market ORDER BY id;");
                while (q.next()) markets.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            for (std::int64_t m : markets)
            {
                std::int64_t aw = 0, an = 0;
                {
                    Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
                    q.i(project).i(m);
                    if (q.next())
                    {
                        aw = q.col_i(0);
                        an = q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::int64_t gain = m == host_market ? host : abroad;
                Sql ins(conn,
                    "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) "
                    "VALUES(?,?,?,?,?,NULL,'festival');");
                ins.i(project).i(m).i(at).i(clampv(aw + gain, 0, 10000)).i(clampv(an + gain * 2 / 3, 0, 10000));
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        bool company_currency(SqliteConnection& conn, std::int64_t company, std::string& out, std::string* e)
        {
            Sql q(conn, "SELECT operating_currency FROM company WHERE id=?;");
            q.i(company);
            if (!q.next()) return q.ok() ? fail(e, "Company not found.") : q.fail_into(e);
            out = q.col_t(0);
            return true;
        }

        /** Pays the winner's prize to the producer: cash in, award prize revenue. It is worth so many tickets where the award is given. */
        bool pay_prize(SqliteConnection& conn, std::int64_t company, std::int64_t market, std::int64_t tickets, std::int64_t category_id, const std::string& memo,
                       std::int64_t at, std::int64_t& prize, std::string& currency, std::string* e)
        {
            prize = 0;
            if (!company_currency(conn, company, currency, e)) return false;
            if (!tickets_worth_in(conn, company, market, tickets, prize, e)) return false;
            if (prize <= 0) return true;
            pc::LedgerPosting p;
            p.company_id = company;
            p.currency_code = currency;
            p.source_key = "award_prize:" + num(category_id);
            p.business_group = "awards";
            p.memo = memo;
            p.at_minute = at;
            p.lines.push_back(pc::LedgerLine{pc::kAccountCash, prize, 0});
            p.lines.push_back(pc::LedgerLine{pc::kAccountAwardPrizes, 0, prize});
            return pc::post_entry(conn, p, nullptr, e);
        }

        // ------------------------------------------------------------ eligibility

        struct Film
        {
            std::int64_t movie_id = 0;
            std::int64_t project_id = 0;
            std::int64_t producer_id = 0;
            std::string title;
            std::int64_t audience = 5000;  // word of mouth (0..10000)
            std::int64_t taste = 0;        // the market's taste for the genre, centred on zero
            std::int64_t markets = 0;      // markets where it played (international)
            std::int64_t overall = 0;
            std::map<std::string, std::int64_t> components;
            std::optional<std::int64_t> campaign; // set when entered in this edition
        };

        /**
         * Films eligible for the edition, with their entry (if any). `company` and
         * `movie` narrow the search (0: any). Festivals apply the premiere rule:
         * the film has not opened or started streaming, and is not booked to,
         * before the festival.
         */
        bool load_films(SqliteConnection& conn, const EventInfo& ev, std::int64_t company, std::int64_t movie, std::vector<Film>& out,
                        std::string* e)
        {
            out.clear();
            std::vector<std::pair<std::size_t, std::int64_t>> assessments;
            const std::string entry_col = "(SELECT ae.campaign_minor FROM award_entry ae WHERE ae.award_event_id=? AND ae.movie_id=mv.id)";
            const std::string qa_col =
                "(SELECT qa.id FROM quality_assessment qa WHERE qa.movie_id=mv.id ORDER BY qa.assessed_at DESC,qa.id DESC LIMIT 1)";
            if (ev.festival())
            {
                const std::string text =
                    "SELECT mv.id,mv.project_id,p.lead_company_id,mv.title,"
                    "COALESCE((SELECT a.affinity FROM market_genre_affinity a WHERE a.market_id=? AND a.genre_code=mv.genre_code),?)," + qa_col +
                    "," + entry_col +
                    " FROM movie mv JOIN project p ON p.id=mv.project_id "
                    "WHERE p.origin='career' AND p.stage<>'cancelled' AND mv.created_at>=? AND mv.created_at<? "
                    "AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.movie_id=mv.id AND r.status<>'cancelled' AND r.release_at<?) "
                    "AND NOT EXISTS(SELECT 1 FROM rights_grant g WHERE g.movie_id=mv.id AND g.state<>'draft' AND g.starts_at<?) "
                    "AND (?=0 OR p.lead_company_id=?) AND (?=0 OR mv.id=?) ORDER BY mv.id;";
                Sql q(conn, text.c_str());
                q.i(ev.market_id).i(kTasteNeutralAffinity).i(ev.id).i(ev.eligible_from).i(ev.eligible_until).i(ev.opens_at).i(ev.opens_at).i(company).i(company)
                    .i(movie).i(movie);
                while (q.next())
                {
                    if (q.col_null(5)) continue; // never assessed: not finished
                    Film f;
                    f.movie_id = q.col_i(0);
                    f.project_id = q.col_i(1);
                    f.producer_id = q.col_i(2);
                    f.title = q.col_t(3);
                    f.taste = (q.col_i(4) - kTasteNeutralAffinity) / kTasteDivisor;
                    if (!q.col_null(6)) f.campaign = q.col_i(6);
                    assessments.emplace_back(out.size(), q.col_i(5));
                    out.push_back(std::move(f));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            else if (ev.international())
            {
                const std::string text =
                    "SELECT mv.id,mv.project_id,r.producer_id,mv.title,"
                    "sum(rm.admissions_total*COALESCE(rm.wom,5000))/sum(rm.admissions_total),count(DISTINCT rm.market_id)," + qa_col + "," +
                    entry_col +
                    " FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id "
                    "WHERE r.kind='original' AND r.release_at>=? AND r.release_at<? AND rm.status IN('playing','ended') AND rm.admissions_total>0 "
                    "AND (?=0 OR r.producer_id=?) AND (?=0 OR mv.id=?) GROUP BY mv.id ORDER BY mv.id;";
                Sql q(conn, text.c_str());
                q.i(ev.id).i(ev.eligible_from).i(ev.eligible_until).i(company).i(company).i(movie).i(movie);
                while (q.next())
                {
                    if (q.col_i(5) < kMinInternationalMarkets) continue;
                    Film f;
                    f.movie_id = q.col_i(0);
                    f.project_id = q.col_i(1);
                    f.producer_id = q.col_i(2);
                    f.title = q.col_t(3);
                    f.audience = q.col_i(4);
                    f.markets = q.col_i(5);
                    if (!q.col_null(7)) f.campaign = q.col_i(7);
                    if (!q.col_null(6)) assessments.emplace_back(out.size(), q.col_i(6));
                    out.push_back(std::move(f));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            else
            {
                const std::string text =
                    "SELECT mv.id,mv.project_id,r.producer_id,mv.title,"
                    "(SELECT rm2.wom FROM release_market rm2 JOIN release_run r2 ON r2.id=rm2.run_id WHERE r2.movie_id=mv.id AND r2.kind='original' AND rm2.market_id=rm.market_id "
                    "AND rm2.status IN('playing','ended') ORDER BY rm2.admissions_total DESC LIMIT 1),"
                    "COALESCE((SELECT a.affinity FROM market_genre_affinity a WHERE a.market_id=rm.market_id AND a.genre_code=mv.genre_code),?)," + qa_col +
                    "," + entry_col +
                    " FROM release_market rm JOIN release_run r ON r.id=rm.run_id JOIN movie mv ON mv.id=r.movie_id "
                    "WHERE r.kind='original' AND rm.market_id=? AND r.release_at>=? AND r.release_at<? AND rm.status IN('playing','ended') AND rm.admissions_total>0 "
                    "AND (?=0 OR r.producer_id=?) AND (?=0 OR mv.id=?) GROUP BY mv.id ORDER BY mv.id;";
                Sql q(conn, text.c_str());
                q.i(kTasteNeutralAffinity).i(ev.id).i(ev.market_id).i(ev.eligible_from).i(ev.eligible_until).i(company).i(company).i(movie).i(movie);
                while (q.next())
                {
                    Film f;
                    f.movie_id = q.col_i(0);
                    f.project_id = q.col_i(1);
                    f.producer_id = q.col_i(2);
                    f.title = q.col_t(3);
                    if (!q.col_null(4)) f.audience = q.col_i(4);
                    f.taste = (q.col_i(5) - kTasteNeutralAffinity) / kTasteDivisor;
                    if (!q.col_null(7)) f.campaign = q.col_i(7);
                    if (!q.col_null(6)) assessments.emplace_back(out.size(), q.col_i(6));
                    out.push_back(std::move(f));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [idx, assessment] : assessments)
            {
                Sql qa(conn, "SELECT overall_score FROM quality_assessment WHERE id=?;");
                qa.i(assessment);
                if (!qa.one(out[idx].overall, e)) return false;
                Sql qc(conn, "SELECT component,score FROM quality_component WHERE assessment_id=? ORDER BY component;");
                qc.i(assessment);
                while (qc.next()) out[idx].components[qc.col_t(0)] = qc.col_i(1);
                if (!qc.ok()) return qc.fail_into(e);
            }
            return true;
        }

        /** A film premieres at one festival: true when it was already entered at another festival edition. */
        bool at_another_festival(SqliteConnection& conn, std::int64_t movie_id, std::int64_t event_id, bool& out, std::string* e)
        {
            Sql q(conn,
                "SELECT count(*) FROM award_entry ae JOIN award_event ev ON ev.id=ae.award_event_id JOIN award_body b ON b.id=ev.body_id "
                "WHERE ae.movie_id=? AND b.scope='festival' AND ae.award_event_id<>?;");
            q.i(movie_id).i(event_id);
            std::int64_t n = 0;
            if (!q.one(n, e)) return false;
            out = n > 0;
            return true;
        }

        std::int64_t entry_tickets(const EventInfo& ev)
        {
            if (ev.festival()) return kFestivalEntryTickets;
            if (ev.international()) return kInternationalEntryTickets;
            return kNationalEntryTickets;
        }

        // ------------------------------------------------------------ judging

        struct Candidate
        {
            std::int64_t movie_id = 0;
            std::int64_t person_id = 0;  // 0 for the film itself
            std::int64_t producer_id = 0;
            std::int64_t score = 0;
        };

        std::int64_t attr(SqliteConnection& conn, std::int64_t person, const char* key, std::string* e, bool& ok)
        {
            Sql q(conn, "SELECT value FROM person_attribute WHERE person_id=? AND attribute_key=? ORDER BY at_minute DESC LIMIT 1;");
            q.i(person).t(key);
            std::int64_t v = 0;
            if (q.next()) v = q.col_i(0);
            ok = q.ok();
            if (!ok) q.fail_into(e);
            return v;
        }

        /** The jury's craft assessment of a film or of one credited person on it (0..10000). */
        bool craft_score(SqliteConnection& conn, const CategoryDef& cat, const Film& f, std::int64_t person, std::int64_t& out, std::string* e)
        {
            auto comp = [&](const char* k) -> std::int64_t
            {
                const auto it = f.components.find(k);
                return it == f.components.end() ? f.overall : it->second;
            };
            if (cat.role_kind == nullptr)
            {
                out = cat.component == nullptr ? f.overall : (comp(cat.component) * 85 + f.overall * 15) / 100;
                return true;
            }
            const std::string code = cat.code;
            bool ok = true;
            const std::int64_t craft = attr(conn, person, "craft", e, ok);
            if (!ok) return false;
            if (code == "best_director")
            {
                out = (comp("direction") * 60 + f.overall * 25 + craft * 15) / 100;
            }
            else if (code == "best_screenplay")
            {
                out = (comp("screenplay") * 60 + f.overall * 25 + craft * 15) / 100;
            }
            else if (cat.component != nullptr)
            {
                out = (comp(cat.component) * 60 + f.overall * 25 + craft * 15) / 100;
            }
            else
            {
                std::int64_t performance = craft;
                if (code == "best_lead")
                {
                    const std::int64_t presence = attr(conn, person, "screen_presence", e, ok);
                    if (!ok) return false;
                    performance = (craft * 60 + presence * 40) / 100;
                }
                out = (performance * 50 + comp("acting") * 30 + f.overall * 20) / 100;
            }
            return true;
        }

        /** The company that made a film's effects; 0 when nobody was hired. */
        bool effects_house_of(SqliteConnection& conn, std::int64_t movie, std::int64_t& out, std::string* e)
        {
            out = 0;
            Sql q(conn, "SELECT k.house_id FROM effects_contract k JOIN movie mv ON mv.project_id=k.project_id WHERE mv.id=? AND k.status<>'cancelled' AND k.status='delivered';");
            q.i(movie);
            if (q.next()) out = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        std::string list_line(const std::string& category, const std::string& person, const std::string& title)
        {
            return "\n- " + category + ": " + (person.empty() ? title : person + " (" + title + ")");
        }

        bool player_home(SqliteConnection& conn, std::int64_t player, std::int64_t& out, std::string* e)
        {
            Sql q(conn, "SELECT home_market_id FROM company WHERE id=?;");
            q.i(player);
            return q.one(out, e);
        }

        std::string company_name(SqliteConnection& conn, std::int64_t id)
        {
            Sql q(conn, "SELECT name FROM company WHERE id=?;");
            q.i(id);
            return q.next() ? q.col_t(0) : std::string();
        }

        Scheduler event_scheduler(EventContext& ctx)
        {
            return [&ctx](const char* kind, std::int64_t due, std::int64_t award_event_id, std::string* err)
            { return ctx.schedule(due, kPriorityAwards, kind, award_event_id, "{}", err); };
        }

        std::string event_payload(std::int64_t id, const std::string& extra = {})
        {
            return "{\"award_event_id\":" + num(id) + extra + "}";
        }

        /** Whether the player's studio is the one honoured: player mail is limited to its own interests and home market. */
        bool player_cares(const EventInfo& ev, std::int64_t home) { return ev.international() || ev.market_id == home; }
    }

    // ===================================================================== public

    AwardSchedule award_schedule(std::int32_t year, std::int64_t body_index) noexcept
    {
        const std::int64_t slot = ((body_index % kStaggerSlots) + kStaggerSlots) % kStaggerSlots;
        AwardSchedule s;
        s.eligible_from = date_minute(year, 1U, 1U);
        s.eligible_until = date_minute(year + 1, 1U, 1U);
        s.reminder_at = date_minute(year + 1, 1U, kReminderDayOfJanuary) + kReminderHour * kHour;
        s.entries_close_at = date_minute(year + 1, 1U, kEntriesCloseDayOfJanuary) + kEntriesHour * kHour;
        s.nominations_at = date_minute(year + 1, 1U, kNominationsDayOfJanuary) + slot * 2 * kDay + kNominationsHour * kHour;
        s.ceremony_at = date_minute(year + 1, 2U, kCeremonyDayOfFebruary) + slot * 3 * kDay + kCeremonyHour * kHour;
        return s;
    }

    AwardSchedule international_schedule(std::int32_t year) noexcept
    {
        AwardSchedule s = award_schedule(year, 0);
        s.nominations_at = date_minute(year + 1, 2U, kIntlNominationsDayOfFebruary) + kNominationsHour * kHour;
        s.ceremony_at = date_minute(year + 1, 3U, kIntlCeremonyDayOfMarch) + kCeremonyHour * kHour;
        return s;
    }

    AwardSchedule festival_schedule(std::int32_t year, std::int64_t slot) noexcept
    {
        const FestivalDef& f = kFestivals[((slot % kFestivalSlots) + kFestivalSlots) % kFestivalSlots];
        AwardSchedule s;
        s.opens_at = date_minute(year, f.month, f.day) + 10 * kHour;
        s.entries_close_at = s.opens_at - kFestivalEntriesDaysBefore * kDay + 8 * kHour; // 18:00
        s.eligible_until = s.entries_close_at;
        s.eligible_from = s.entries_close_at - kFestivalEligibleDays * kDay;
        s.reminder_at = s.entries_close_at - kFestivalReminderDaysBefore * kDay - 9 * kHour; // 09:00
        s.nominations_at = s.opens_at - kFestivalLineupDaysBefore * kDay;
        s.ceremony_at = s.opens_at + kFestivalDays * kDay + 10 * kHour; // 20:00 on closing night
        return s;
    }

    std::int64_t campaign_bonus(std::int64_t campaign_minor, std::int64_t half_saturation_minor) noexcept
    {
        if (campaign_minor <= 0) return 0;
        const std::int64_t half = std::max<std::int64_t>(1, half_saturation_minor);
        // Saturating: half the maximum at the half-saturation spend, never the maximum.
        const long double bonus = static_cast<long double>(kCampaignMaxBonus) * static_cast<long double>(campaign_minor) /
                                  static_cast<long double>(campaign_minor + half);
        return static_cast<std::int64_t>(bonus);
    }

    OpResult op_enter_award(StudioContext& ctx, std::int64_t actor, std::int64_t award_event_id, std::int64_t movie_id,
                            std::int64_t campaign_minor)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        EventInfo ev;
        if (!load_event(conn, award_event_id, ev, &e)) return OpResult::error("not_found", e);
        if (ev.status != "open" || ctx.now() > ev.entries_close_at)
        {
            return OpResult::error("invalid_stage", "Entries for the " + ev.title() + " are closed.");
        }
        if (campaign_minor < 0) return OpResult::error("invalid_command", "The campaign budget is out of range.");
        if (ev.festival() && campaign_minor > 0) return OpResult::error("invalid_command", "Festivals take no campaigns.");
        std::vector<Film> films;
        if (!load_films(conn, ev, 0, movie_id, films, &e)) return from_error(e);
        if (films.empty())
        {
            return OpResult::error("invalid_command", ev.festival() ? "This film cannot premiere at the " + ev.body_name +
                                                                          ": it must be finished and not open anywhere before the festival."
                                                                    : "This film is not eligible for the " + ev.title() + ".");
        }
        const Film& f = films.front();
        if (f.producer_id != actor) return OpResult::error("not_owner", "Only the film's studio can enter it.");
        if (f.campaign.has_value()) return OpResult::error("invalid_command", f.title + " is already entered.");
        if (ev.festival())
        {
            bool other = false;
            if (!at_another_festival(conn, movie_id, ev.id, other, &e)) return from_error(e);
            if (other) return OpResult::error("invalid_command", f.title + " was entered at another festival: a film premieres once.");
        }
        std::int64_t fee = 0, max_campaign = 0;
        if (!tickets_worth_in(conn, actor, ev.market_id, entry_tickets(ev), fee, &e)) return from_error(e);
        if (!cost_worth_in(conn, actor, ev.market_id, kMaxCampaignTickets, max_campaign, &e)) return from_error(e);
        if (campaign_minor > max_campaign) return OpResult::error("invalid_command", "The campaign budget is out of range.");
        std::string currency;
        if (!company_currency(conn, actor, currency, &e)) return from_error(e);
        std::int64_t available = 0;
        if (!pc::available_cash(conn, actor, currency, available, &e)) return from_error(e);
        if (available < fee + campaign_minor) return OpResult::error("insufficient_funds", "Available cash does not cover the entry.");

        Sql ins(conn,
            "INSERT INTO award_entry(award_event_id,movie_id,company_id,entered_at,fee_minor,campaign_minor,currency_code) VALUES(?,?,?,?,?,?,?);");
        ins.i(ev.id).i(movie_id).i(actor).i(ctx.now()).i(fee).i(campaign_minor).t(currency);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t entry_id = pc::last_insert_id(conn);
        const std::string key = "award_entry:" + num(entry_id);
        const std::string group = "project:" + num(f.project_id);
        if (fee > 0 && !pc::pay_expense(conn, actor, currency, pc::kAccountAwards, fee, key, group, "Entry: " + f.title + " at the " + ev.title(),
                                        ctx.now(), std::nullopt, nullptr, &e))
        {
            return from_error(e);
        }
        if (campaign_minor > 0 &&
            !pc::pay_expense(conn, actor, currency, pc::kAccountAwards, campaign_minor, key + ":campaign", group,
                             "Awards campaign: " + f.title + " at the " + ev.title(), ctx.now(), std::nullopt, nullptr, &e))
        {
            return from_error(e);
        }
        return OpResult::success(entry_id, "{\"entry_id\":" + num(entry_id) + ",\"fee_minor\":" + num(fee) + ",\"campaign_minor\":" +
                                               num(campaign_minor) + "}");
    }

    bool npc_premiere(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t& not_before, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        not_before = 0;
        std::int64_t movie = 0, focus = 5000;
        {
            Sql q(conn, "SELECT COALESCE((SELECT id FROM movie WHERE project_id=?1),0),COALESCE((SELECT quality_focus FROM studio_profile WHERE company_id=?2),5000);");
            q.i(project_id).i(company_id);
            if (q.next())
            {
                movie = q.col_i(0);
                focus = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (movie == 0) return true;
        std::int64_t entered = 0;
        {
            Sql q(conn,
                "SELECT count(*),COALESCE(max(CASE WHEN ev.status IN('open','nominated') THEN ev.ceremony_at END),0) FROM award_entry ae "
                "JOIN award_event ev ON ev.id=ae.award_event_id JOIN award_body b ON b.id=ev.body_id WHERE ae.movie_id=? AND b.scope='festival';");
            q.i(movie);
            if (q.next())
            {
                entered = q.col_i(0);
                not_before = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (entered > 0) return true; // a film premieres once
        std::vector<std::int64_t> soon;
        {
            Sql q(conn,
                "SELECT ev.id FROM award_event ev JOIN award_body b ON b.id=ev.body_id WHERE b.scope='festival' AND ev.status='open' "
                "AND ev.entries_close_at>=?1 AND ev.eligible_until>?1 AND ev.opens_at<=?2 ORDER BY ev.opens_at,ev.id;");
            q.i(ctx.now()).i(ctx.now() + kNpcFestivalWaitDays * kDay);
            while (q.next()) soon.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        if (soon.empty() || uniform_i64(ctx.rng(), 0, 9999) >= focus) return true;
        for (std::int64_t id : soon)
        {
            EventInfo ev;
            if (!load_event(conn, id, ev, e)) return false;
            StudioArgs args;
            args.award_event_id = id;
            args.movie_id = movie;
            const OpResult r = apply_studio_action(ctx, company_id, StudioAction::EnterAward, args);
            if (!r.ok && r.code == "failed") return fail(e, r.message);
            if (!r.ok) continue;
            not_before = ev.ceremony_at;
            return true;
        }
        return true;
    }

    bool award_entry_options(SqliteConnection& conn, std::int64_t player, std::int64_t now, std::int64_t award_event_id, AwardEntryOptions& out,
                             std::string* e)
    {
        out = AwardEntryOptions{};
        EventInfo ev;
        if (!load_event(conn, award_event_id, ev, e)) return false;
        out.award_event_id = ev.id;
        out.open = ev.status == "open" && now <= ev.entries_close_at;
        out.entries_close_at = ev.entries_close_at;
        out.campaigns_allowed = !ev.festival();
        if (!company_currency(conn, player, out.currency, e)) return false;
        if (!tickets_worth_in(conn, player, ev.market_id, entry_tickets(ev), out.fee_minor, e)) return false;
        if (!cost_worth_in(conn, player, ev.market_id, kAwardCampaignHalfTickets, out.campaign_half_minor, e)) return false;
        if (!cost_worth_in(conn, player, ev.market_id, kMaxCampaignTickets, out.campaign_max_minor, e)) return false;
        out.campaign_max_bonus = kCampaignMaxBonus;
        std::vector<Film> films;
        if (!load_films(conn, ev, player, 0, films, e)) return false;
        for (const Film& f : films)
        {
            AwardEntryOption o;
            o.movie_id = f.movie_id;
            o.title = f.title;
            o.entered = f.campaign.has_value();
            o.campaign_minor = f.campaign.value_or(0);
            if (!o.entered && ev.festival())
            {
                bool other = false;
                if (!at_another_festival(conn, f.movie_id, ev.id, other, e)) return false;
                if (other) o.blocked = "Entered at another festival";
            }
            out.films.push_back(std::move(o));
        }
        return true;
    }

    bool handle_award_reminder(EventContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        if (!ctx.event().subject_id.has_value()) return fail(e, "awards.reminder without an award event.");
        const std::int64_t player = ctx.state().player_company_id;
        AwardEntryOptions o;
        if (!award_entry_options(conn, player, ctx.event().due_minute, *ctx.event().subject_id, o, e)) return false;
        if (!o.open) return true;
        std::string lines;
        std::int64_t count = 0;
        for (const AwardEntryOption& f : o.films)
        {
            if (f.entered || !f.blocked.empty()) continue;
            ++count;
            lines += "\n- " + f.title;
        }
        if (count == 0) return true;
        EventInfo ev;
        if (!load_event(conn, o.award_event_id, ev, e)) return false;
        const std::string body =
            std::string(ev.festival() ? "Submissions" : "Entries") + " for the " + ev.title() + " close on " +
            cal::format_date(cal::date_from_minute(ev.entries_close_at)) + ". These films of yours can still be entered:" + lines +
            "\n\nOnly entered films are judged. Enter them on the Awards page.";
        return ctx.notify(player, "award_entries", ev.title() + ": entries close soon", body, event_payload(ev.id), {}, false, e);
    }

    bool handle_award_entries(EventContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        if (!ctx.event().subject_id.has_value()) return fail(e, "awards.entries without an award event.");
        EventInfo ev;
        if (!load_event(conn, *ctx.event().subject_id, ev, e)) return false;
        if (ev.status != "open") return true;
        const std::int64_t player = ctx.state().player_company_id;
        std::vector<Film> films;
        if (!load_films(conn, ev, 0, 0, films, e)) return false;

        // Each NPC studio's best film by public word of mouth (festivals: every film is considered).
        std::map<std::int64_t, std::int64_t> best;
        for (const Film& f : films)
        {
            if (f.producer_id == player || f.campaign.has_value()) continue;
            auto it = best.find(f.producer_id);
            if (it == best.end() || f.audience > it->second) best[f.producer_id] = f.audience;
        }
        StudioContext sctx = StudioContext::for_event(ctx);
        for (const Film& f : films)
        {
            if (f.producer_id == player || f.campaign.has_value()) continue;
            bool enter = false;
            std::int64_t campaign = 0;
            if (ev.festival())
            {
                bool other = false;
                if (!at_another_festival(conn, f.movie_id, ev.id, other, e)) return false;
                std::int64_t focus = 5000;
                Sql q(conn, "SELECT quality_focus FROM studio_profile WHERE company_id=?;");
                q.i(f.producer_id);
                if (q.next()) focus = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
                enter = !other && uniform_i64(ctx.rng(), 0, 9999) < focus;
            }
            else
            {
                enter = f.audience >= kNpcEntryMinAudience || f.audience == best[f.producer_id];
                if (enter && f.audience >= kNpcCampaignMinAudience)
                {
                    std::string currency;
                    std::int64_t available = 0, cap = 0;
                    if (!company_currency(conn, f.producer_id, currency, e)) return false;
                    if (!pc::available_cash(conn, f.producer_id, currency, available, e)) return false;
                    if (!cost_worth_in(conn, f.producer_id, ev.market_id, kNpcCampaignMaxTickets, cap, e)) return false;
                    campaign = std::max<std::int64_t>(0, std::min(available * kNpcCampaignCashPct / 100, cap));
                }
            }
            if (!enter) continue;
            StudioArgs args;
            args.award_event_id = ev.id;
            args.movie_id = f.movie_id;
            args.amount_minor = campaign;
            OpResult r = apply_studio_action(sctx, f.producer_id, StudioAction::EnterAward, args);
            if (!r.ok && campaign > 0 && r.code == "insufficient_funds")
            {
                args.amount_minor = 0;
                r = apply_studio_action(sctx, f.producer_id, StudioAction::EnterAward, args);
            }
            if (!r.ok && r.code == "failed") return fail(e, r.message);
        }
        return true;
    }

    bool handle_award_nominations(EventContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.event().due_minute;
        if (!ctx.event().subject_id.has_value()) return fail(e, "awards.nominations without an award event.");
        EventInfo ev;
        if (!load_event(conn, *ctx.event().subject_id, ev, e)) return false;
        if (ev.status != "open") return true; // already decided

        std::vector<Film> films;
        {
            std::vector<Film> all;
            if (!load_films(conn, ev, 0, 0, all, e)) return false;
            for (Film& f : all)
            {
                if (f.campaign.has_value()) films.push_back(std::move(f));
            }
        }
        std::int64_t entered = 0;
        {
            Sql q(conn, "SELECT count(*) FROM award_entry WHERE award_event_id=?;");
            q.i(ev.id);
            if (!q.one(entered, e)) return false;
        }
        const std::int64_t eligible = static_cast<std::int64_t>(films.size());
        const std::int64_t player = ctx.state().player_company_id;
        std::int64_t home = 0;
        if (!player_home(conn, player, home, e)) return false;
        std::int64_t player_entries = 0;
        for (const Film& f : films)
        {
            if (f.producer_id == player) ++player_entries;
        }

        if (eligible < kMinEligibleFilms)
        {
            Sql u(conn, "UPDATE award_event SET status='skipped',eligible_films=? WHERE id=?;");
            u.i(eligible).i(ev.id);
            if (!u.exec(e)) return false;
            // Festivals only write to the studios that entered; a national or the international award
            // that is not held is news to the player in its home market (or anywhere, internationally).
            std::int64_t player_entered = 0;
            {
                Sql q(conn, "SELECT count(*) FROM award_entry WHERE award_event_id=? AND company_id=?;");
                q.i(ev.id).i(player);
                if (!q.one(player_entered, e)) return false;
            }
            if (((!ev.festival() && player_cares(ev, home)) || player_entered > 0) &&
                !ctx.notify(player, "award_nominations", ev.title() + (ev.festival() ? ": no competition this year" : ": no awards this year"),
                            "Only " + num(eligible) + " qualifying film(s) were entered, fewer than the " + num(kMinEligibleFilms) + " the " +
                                ev.body_name + " need. Entry fees are not refunded. The next edition is open.",
                            event_payload(ev.id), {}, false, e))
            {
                return false;
            }
        }
        else
        {
            std::string mine, headline;
            std::int64_t my_count = 0;
            std::int64_t order = 0;
            const bool fest = ev.festival();
            const auto* cats = fest ? kFestivalCategories : kAwardCategories;
            const std::size_t cat_count = fest ? std::size(kFestivalCategories) : std::size(kAwardCategories);
            // Festivals: one competition lineup, judged once, nominated in both prize categories.
            std::vector<Candidate> lineup;
            for (std::size_t ci = 0; ci < cat_count; ++ci)
            {
                const CategoryDef& cat = cats[ci];
                std::vector<Candidate> pool;
                if (fest && ci > 0)
                {
                    pool = lineup;
                }
                else
                {
                    const std::int64_t audience_w = fest ? 0 : (cat.role_kind == nullptr && cat.component == nullptr ? kFilmAudienceWeightPct : kCraftAudienceWeightPct);
                    for (const Film& f : films)
                    {
                        std::int64_t half = 0, bonus = 0;
                        if (f.campaign.value_or(0) > 0)
                        {
                            if (!cost_worth_in(conn, f.producer_id, ev.market_id, kAwardCampaignHalfTickets, half, e)) return false;
                            bonus = campaign_bonus(*f.campaign, half);
                        }
                        std::vector<std::int64_t> people;
                        if (cat.component != nullptr && f.components.count(cat.component) == 0U) continue;
                        if (cat.role_kind == nullptr && cat.component != nullptr)
                        {
                            std::int64_t house = 0;
                            if (!effects_house_of(conn, f.movie_id, house, e)) return false;
                            if (house == 0) continue;
                        }
                        if (cat.role_kind == nullptr) people.push_back(0);
                        else if (!credited(conn, f.movie_id, cat.role_kind, people, e)) return false;
                        for (std::int64_t person : people)
                        {
                            std::int64_t craft = 0;
                            if (!craft_score(conn, cat, f, person, craft, e)) return false;
                            const std::int64_t noise = uniform_i64(ctx.rng(), -kNominationNoise, kNominationNoise);
                            const std::int64_t score =
                                clampv(craft * (100 - audience_w) / 100 + f.audience * audience_w / 100 + f.taste + bonus + noise, 0, 10000);
                            pool.push_back(Candidate{f.movie_id, person, f.producer_id, score});
                        }
                    }
                    std::sort(pool.begin(), pool.end(), [](const Candidate& a, const Candidate& b) {
                        if (a.score != b.score) return a.score > b.score;
                        if (a.movie_id != b.movie_id) return a.movie_id < b.movie_id;
                        return a.person_id < b.person_id;
                    });
                    const std::int64_t keep = fest ? kFestivalLineup : kMaxNominees;
                    if (static_cast<std::int64_t>(pool.size()) > keep) pool.resize(static_cast<std::size_t>(keep));
                    if (fest) lineup = pool;
                }
                // The year's films may have been made before there were music directors or effects companies to name.
                if (cat.component != nullptr && pool.empty()) continue;
                Sql ic(conn, "INSERT INTO award_category(award_event_id,code,name,subject_kind,display_order) VALUES(?,?,?,?,?);");
                ic.i(ev.id).t(cat.code).t(cat.name).t(cat.subject_kind).i(++order);
                if (!ic.exec(e)) return false;
                const std::int64_t category_id = pc::last_insert_id(conn);
                for (const Candidate& c : pool)
                {
                    Sql in(conn,
                        "INSERT INTO award_nomination(category_id,movie_id,person_id,company_id,jury_score,nominated_at) VALUES(?,?,?,?,?,?);");
                    in.i(category_id).i(c.movie_id).opt(c.person_id > 0 ? std::optional<std::int64_t>(c.person_id) : std::nullopt)
                        .i(c.producer_id).i(c.score).i(now);
                    if (!in.exec(e)) return false;
                    const std::int64_t nomination_id = pc::last_insert_id(conn);
                    if (fest && ci > 0) continue; // the lineup's effects apply once

                    std::string title, person_name;
                    {
                        Sql q(conn, "SELECT mv.title,COALESCE((SELECT p.name FROM person p WHERE p.id=?),'') FROM movie mv WHERE mv.id=?;");
                        q.i(c.person_id).i(c.movie_id);
                        if (!q.next()) return q.ok() ? fail(e, "Nominated film not found.") : q.fail_into(e);
                        title = q.col_t(0);
                        person_name = q.col_t(1);
                    }
                    if (fest)
                    {
                        if (!move_reputation(conn, c.producer_id, now, kFestivalReputationSelection, "festival_selection", nomination_id, e)) return false;
                        std::vector<std::int64_t> directors;
                        if (!credited(conn, c.movie_id, "director", directors, e)) return false;
                        for (std::int64_t d : directors)
                        {
                            if (!raise_popularity(conn, d, ev.market_id, now, kFestivalPopularitySelection, e)) return false;
                        }
                        if (!add_buzz(conn, c.movie_id, ev.market_id, now, kBuzzSelectionHost, kBuzzSelectionAbroad, e)) return false;
                    }
                    else if (ev.international())
                    {
                        if (!move_reputation(conn, c.producer_id, now, kIntlReputationPerNomination, "award_nomination", nomination_id, e)) return false;
                        if (c.person_id > 0)
                        {
                            std::vector<std::int64_t> markets;
                            if (!played_markets(conn, c.movie_id, markets, e)) return false;
                            for (std::int64_t m : markets)
                            {
                                if (!raise_popularity(conn, c.person_id, m, now, kIntlPopularityPerNomination, e)) return false;
                            }
                        }
                    }
                    else
                    {
                        if (!move_reputation(conn, c.producer_id, now, kReputationPerNomination, "award_nomination", nomination_id, e)) return false;
                        if (c.person_id > 0 && !raise_popularity(conn, c.person_id, ev.market_id, now, kPopularityPerNomination, e)) return false;
                    }
                    if (!fest && cat.role_kind == nullptr && cat.component != nullptr)
                    {
                        std::int64_t house = 0;
                        if (!effects_house_of(conn, c.movie_id, house, e)) return false;
                        if (house != 0 && house != c.producer_id && !move_reputation(conn, house, now, kHouseReputationPerNomination, "award_nomination", nomination_id, e)) return false;
                    }
                    if (c.producer_id == player)
                    {
                        ++my_count;
                        mine += fest ? "\n- " + title : list_line(cat.name, person_name, title);
                    }
                    if (cat.role_kind == nullptr && cat.component == nullptr) headline += "\n- " + title + " (" + company_name(conn, c.producer_id) + ")";
                }
            }
            {
                Sql u(conn, "UPDATE award_event SET status='nominated',eligible_films=? WHERE id=?;");
                u.i(eligible).i(ev.id);
                if (!u.exec(e)) return false;
            }
            if (!ctx.schedule(ev.ceremony_at, kPriorityAwards, kEventAwardCeremony, ev.id, "{}", e)) return false;
            if (my_count > 0 || player_entries > 0 || player_cares(ev, home))
            {
                std::string body;
                if (fest)
                {
                    body = num(eligible) + " films were submitted to the " + ev.body_name + " in " + in_sentence(ev.market_name) + ".";
                    body += my_count > 0 ? "\n\nSelected for the competition (" + num(my_count) + "):" + mine
                                         : (player_entries > 0 ? "\n\nYour submission(s) were not selected." : std::string());
                    body += "\n\nThe competition lineup:" + headline;
                    body += "\n\nThe festival opens on " + cal::format_date(cal::date_from_minute(ev.opens_at)) + "; prizes on closing night, " +
                            cal::format_date(cal::date_from_minute(ev.ceremony_at)) + ".";
                }
                else
                {
                    body = num(eligible) + (ev.international() ? " films released in at least two markets were entered."
                                                               : " films released in " + in_sentence(ev.market_name) + " during " + num(ev.edition) + " were entered.");
                    body += my_count > 0 ? "\n\nYour nominations (" + num(my_count) + "):" + mine
                                         : "\n\nYour studio received no nominations this year.";
                    body += "\n\nNominated for Best Film:" + headline;
                    body += "\n\nThe ceremony is on " + cal::format_date(cal::date_from_minute(ev.ceremony_at)) + ".";
                }
                if (!ctx.notify(player, "award_nominations", ev.title() + (fest ? ": competition lineup" : ": nominations announced"), body,
                                event_payload(ev.id, ",\"my_nominations\":" + num(my_count)), {}, false, e))
                {
                    return false;
                }
            }
        }

        // The next edition opens.
        return open_edition(conn, event_scheduler(ctx), ev.body_id, static_cast<std::int32_t>(ev.edition + 1), now, e);
    }

    bool handle_award_ceremony(EventContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.event().due_minute;
        if (!ctx.event().subject_id.has_value()) return fail(e, "awards.ceremony without an award event.");
        EventInfo ev;
        if (!load_event(conn, *ctx.event().subject_id, ev, e)) return false;
        if (ev.status != "nominated") return true;

        struct Nominee
        {
            std::int64_t id;
            std::int64_t category_id;
            std::string code;
            std::string category_name;
            std::int64_t movie_id;
            std::int64_t person_id;
            std::int64_t company_id;
            std::int64_t jury;
            std::string title;
        };
        std::vector<Nominee> nominees;
        {
            Sql q(conn,
                "SELECT n.id,c.id,c.code,c.name,n.movie_id,COALESCE(n.person_id,0),n.company_id,n.jury_score,mv.title FROM award_nomination n "
                "JOIN award_category c ON c.id=n.category_id JOIN movie mv ON mv.id=n.movie_id WHERE c.award_event_id=? ORDER BY c.display_order,n.id;");
            q.i(ev.id);
            while (q.next())
            {
                nominees.push_back({q.col_i(0), q.col_i(1), q.col_t(2), q.col_t(3), q.col_i(4), q.col_i(5), q.col_i(6), q.col_i(7), q.col_t(8)});
            }
            if (!q.ok()) return q.fail_into(e);
        }
        const std::int64_t player = ctx.state().player_company_id;
        std::int64_t my_nominations = 0;
        for (const Nominee& n : nominees)
        {
            if (n.company_id == player && (!ev.festival() || n.code == "grand_prize")) ++my_nominations;
        }

        auto apply_win = [&](const Nominee& w, std::int64_t final_score) -> bool
        {
            std::int64_t rep = 0, pop = 0, tickets = 0;
            const char* reason = "award_win";
            if (ev.festival())
            {
                const bool grand = w.code == "grand_prize";
                rep = grand ? kFestivalReputationGrandPrize : kFestivalReputationJuryPrize;
                pop = kFestivalPopularityPrize;
                tickets = grand ? kPrizeGrandPrizeTickets : kPrizeJuryPrizeTickets;
                reason = "festival_prize";
            }
            else
            {
                const bool film = w.code == "best_film";
                const bool intl = ev.international();
                rep = intl ? (film ? kIntlReputationBestFilmWin : kIntlReputationCraftWin) : (film ? kReputationBestFilmWin : kReputationCraftWin);
                pop = intl ? kIntlPopularityPerWin : kPopularityPerWin;
                tickets = (film ? kPrizeBestFilmTickets : kPrizeCategoryTickets) * (intl ? kIntlPrizeMultiplier : 1);
            }
            std::int64_t prize = 0;
            std::string currency;
            if (!pay_prize(conn, w.company_id, ev.market_id, tickets, w.category_id, w.category_name + ", " + ev.title() + ": " + w.title, now, prize, currency, e))
            {
                return false;
            }
            Sql ins(conn,
                "INSERT INTO award_result(category_id,nomination_id,final_score,finalized_at,prize_minor,prize_currency_code,rule_version_id) "
                "VALUES(?,?,?,?,?,?,?);");
            ins.i(w.category_id).i(w.id).i(final_score).i(now).i(prize).t(currency).i(kRuleAwards);
            if (!ins.exec(e)) return false;
            if (!move_reputation(conn, w.company_id, now, rep, reason, w.id, e)) return false;
            if (ev.festival())
            {
                std::vector<std::int64_t> directors;
                if (!credited(conn, w.movie_id, "director", directors, e)) return false;
                for (std::int64_t d : directors)
                {
                    if (!raise_popularity(conn, d, ev.market_id, now, pop, e)) return false;
                }
                const bool grand = w.code == "grand_prize";
                return add_buzz(conn, w.movie_id, ev.market_id, now, grand ? kBuzzGrandPrizeHost : kBuzzGrandPrizeHost / 2,
                                grand ? kBuzzGrandPrizeAbroad : kBuzzGrandPrizeAbroad / 2, e);
            }
            if (w.code == "best_effects")
            {
                std::int64_t house = 0;
                if (!effects_house_of(conn, w.movie_id, house, e)) return false;
                return house == 0 || house == w.company_id || move_reputation(conn, house, now, kHouseReputationPerWin, "award_win", w.id, e);
            }
            if (w.person_id <= 0) return true;
            if (!ev.international()) return raise_popularity(conn, w.person_id, ev.market_id, now, pop, e);
            std::vector<std::int64_t> markets;
            if (!played_markets(conn, w.movie_id, markets, e)) return false;
            for (std::int64_t m : markets)
            {
                if (!raise_popularity(conn, w.person_id, m, now, pop, e)) return false;
            }
            return true;
        };

        if (ev.festival())
        {
            // One closing-night vote over the lineup: the best wins the Grand Prize, the next the
            // Jury Prize. A film that broke the premiere rule after selection is out of contention.
            struct Vote
            {
                std::int64_t movie_id;
                std::int64_t score;
                std::size_t order;
            };
            std::vector<Vote> votes;
            for (std::size_t i = 0; i < nominees.size(); ++i)
            {
                const Nominee& n = nominees[i];
                if (n.code != "grand_prize") continue;
                const std::int64_t noise = uniform_i64(ctx.rng(), -kFinalVoteNoise, kFinalVoteNoise);
                std::int64_t opened = 0;
                Sql q(conn,
                    "SELECT (SELECT count(*) FROM release_run WHERE movie_id=? AND status<>'cancelled' AND release_at<?)+"
                    "(SELECT count(*) FROM rights_grant WHERE movie_id=? AND state<>'draft' AND starts_at<?);");
                q.i(n.movie_id).i(ev.opens_at).i(n.movie_id).i(ev.opens_at);
                if (!q.one(opened, e)) return false;
                if (opened == 0) votes.push_back(Vote{n.movie_id, n.jury + noise, i});
            }
            std::stable_sort(votes.begin(), votes.end(), [](const Vote& a, const Vote& b) { return a.score > b.score; });
            const char* codes[] = {"grand_prize", "jury_prize"};
            for (std::size_t place = 0; place < 2 && place < votes.size(); ++place)
            {
                for (const Nominee& n : nominees)
                {
                    if (n.code == codes[place] && n.movie_id == votes[place].movie_id)
                    {
                        if (!apply_win(n, votes[place].score)) return false;
                        break;
                    }
                }
            }
        }
        else
        {
            std::size_t i = 0;
            while (i < nominees.size())
            {
                const std::int64_t category = nominees[i].category_id;
                const Nominee* winner = nullptr;
                std::int64_t best = -1;
                for (; i < nominees.size() && nominees[i].category_id == category; ++i)
                {
                    const Nominee& n = nominees[i];
                    const std::int64_t final_score = n.jury + uniform_i64(ctx.rng(), -kFinalVoteNoise, kFinalVoteNoise);
                    if (final_score > best) // ties keep the earlier nomination
                    {
                        best = final_score;
                        winner = &n;
                    }
                }
                if (winner != nullptr && !apply_win(*winner, best)) return false;
            }
        }
        {
            Sql u(conn, "UPDATE award_event SET status='complete' WHERE id=?;");
            u.i(ev.id);
            if (!u.exec(e)) return false;
        }
        std::int64_t home = 0;
        if (!player_home(conn, player, home, e)) return false;
        if (my_nominations == 0 && !player_cares(ev, home)) return true;
        // No winners in the mail: the ceremony is where they are revealed.
        const std::string body =
            (ev.festival() ? "The " + ev.body_name + " awarded its prizes on closing night."
                           : "The " + ev.body_name + " for " + num(ev.edition) + " were presented tonight.") +
            (my_nominations > 0 ? (ev.festival() ? " Your studio had " + num(my_nominations) + " film(s) in competition."
                                                 : " Your studio was nominated " + num(my_nominations) + " time(s).")
                                : std::string()) +
            "\n\nWatch the ceremony on the Awards page, or read the results there.";
        return ctx.notify(player, "award_ceremony", ev.title() + (ev.festival() ? ": closing night" : ": the ceremony"), body,
                          event_payload(ev.id), {}, false, e);
    }

    void register_award_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventAwardReminder, &handle_award_reminder);
        calendar.register_handler(kEventAwardEntries, &handle_award_entries);
        calendar.register_handler(kEventAwardNominations, &handle_award_nominations);
        calendar.register_handler(kEventAwardCeremony, &handle_award_ceremony);
    }

    bool ensure_awards(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Awards upgrade failed: " + why);
        };
        std::string e;
        {
            const std::string config =
                "{\"bodies\":{\"national\":\"one_per_market\",\"international\":\"one_if_2plus_markets\",\"festivals\":\"up_to_3_largest_markets\"},"
                "\"entries\":{\"required\":true,\"fee_tickets\":{\"national\":" + num(kNationalEntryTickets) + ",\"international\":" +
                num(kInternationalEntryTickets) + ",\"festival\":" + num(kFestivalEntryTickets) + "},\"campaign\":{\"max_bonus\":" +
                num(kCampaignMaxBonus) + ",\"half_saturation_tickets\":" + num(kAwardCampaignHalfTickets) + ",\"max_tickets\":" +
                num(kMaxCampaignTickets) + "},\"npc\":{\"min_audience\":" + num(kNpcEntryMinAudience) + ",\"campaign_min_audience\":" +
                num(kNpcCampaignMinAudience) + ",\"campaign_cash_pct\":" + num(kNpcCampaignCashPct) + ",\"festival\":\"quality_focus_chance\"}},"
                "\"min_eligible_films\":" + num(kMinEligibleFilms) + ",\"nominees\":" + num(kMaxNominees) + ",\"festival_lineup\":" +
                num(kFestivalLineup) + ",\"categories\":[\"best_film\",\"best_director\",\"best_lead\",\"best_supporting\",\"best_screenplay\"],"
                "\"festival_categories\":[\"grand_prize\",\"jury_prize\"],"
                "\"jury\":{\"film\":\"overall*70%+audience*30%\",\"director\":\"(direction*60+overall*25+craft*15)%*85%+audience*15%\","
                "\"screenplay\":\"(screenplay*60+overall*25+craft*15)%*85%+audience*15%\","
                "\"performance\":\"(performance*50+acting*30+overall*20)%*85%+audience*15%\",\"festival\":\"overall\","
                "\"taste\":\"(genre_affinity-6500)/10\",\"nomination_noise\":" + num(kNominationNoise) + ",\"final_vote_noise\":" +
                num(kFinalVoteNoise) + "},\"effects\":{\"national\":{\"rep\":[" + num(kReputationPerNomination) + "," + num(kReputationBestFilmWin) +
                "," + num(kReputationCraftWin) + "],\"pop\":[" + num(kPopularityPerNomination) + "," + num(kPopularityPerWin) +
                "]},\"international\":{\"rep\":[" + num(kIntlReputationPerNomination) + "," + num(kIntlReputationBestFilmWin) + "," +
                num(kIntlReputationCraftWin) + "],\"pop\":[" + num(kIntlPopularityPerNomination) + "," + num(kIntlPopularityPerWin) +
                "]},\"festival\":{\"rep\":[" + num(kFestivalReputationSelection) + "," + num(kFestivalReputationGrandPrize) + "," +
                num(kFestivalReputationJuryPrize) + "],\"pop\":[" + num(kFestivalPopularitySelection) + "," + num(kFestivalPopularityPrize) +
                "],\"buzz\":[" + num(kBuzzSelectionHost) + "," + num(kBuzzSelectionAbroad) + "," + num(kBuzzGrandPrizeHost) + "," +
                num(kBuzzGrandPrizeAbroad) + "]}},\"prize_tickets\":{\"best_film\":" + num(kPrizeBestFilmTickets) + ",\"category\":" +
                num(kPrizeCategoryTickets) + ",\"international_x\":" + num(kIntlPrizeMultiplier) + ",\"grand_prize\":" +
                num(kPrizeGrandPrizeTickets) + ",\"jury_prize\":" + num(kPrizeJuryPrizeTickets) + "},"
                "\"calendar\":{\"reminder\":\"Jan 2 09:00\",\"entries\":\"Jan 12 18:00\",\"nominations\":\"Jan 20 10:00 +2d/body\","
                "\"ceremony\":\"Feb 21 20:00 +3d/body\",\"international\":\"Feb 6 / Mar 18\",\"festivals\":\"May 14, Sep 3, Oct 22; "
                "entries -35d, lineup -21d, prizes +9d\"}}";
            Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(kRuleAwards).t("awards").t(kAwardsVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
            if (!ins.exec(&e)) return abort(e);
        }
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);
        {
            // National bodies, staggered in market order.
            Sql ins(conn,
                "INSERT OR IGNORE INTO award_body(market_id,name,short_name,scope,slot,founded_at,rule_version_id) "
                "SELECT m.id,m.name||' Screen Honours',m.code||' Honours','national',"
                "(SELECT count(*) FROM market x WHERE x.id<m.id),?,? FROM market m ORDER BY m.id;");
            ins.i(state.start_minute).i(kRuleAwards);
            if (!ins.exec(&e)) return abort(e);
        }
        std::int64_t markets = 0;
        {
            Sql q(conn, "SELECT count(*) FROM market;");
            if (!q.one(markets, &e)) return abort(e);
        }
        if (markets >= kMinInternationalMarkets)
        {
            Sql ins(conn,
                "INSERT INTO award_body(market_id,name,short_name,scope,slot,founded_at,rule_version_id) "
                "SELECT NULL,?,?,'international',0,?,? WHERE NOT EXISTS(SELECT 1 FROM award_body WHERE scope='international');");
            ins.t(kInternationalName).t(kInternationalShort).i(state.start_minute).i(kRuleAwards);
            if (!ins.exec(&e)) return abort(e);
        }
        {
            // Festivals in the largest markets (admissions per year), one per season slot.
            std::int64_t existing = 0;
            {
                Sql q(conn, "SELECT count(*) FROM award_body WHERE scope='festival';");
                if (!q.one(existing, &e)) return abort(e);
            }
            if (existing == 0)
            {
                std::vector<std::pair<std::int64_t, std::string>> hosts;
                Sql q(conn,
                    "SELECT m.id,m.name FROM market m ORDER BY (SELECT s.population*s.admissions_per_capita_milli FROM market_snapshot s "
                    "WHERE s.market_id=m.id ORDER BY s.at_minute DESC LIMIT 1) DESC,m.id LIMIT ?;");
                q.i(kFestivalSlots);
                while (q.next()) hosts.emplace_back(q.col_i(0), q.col_t(1));
                if (!q.ok()) return abort(q.error());
                for (std::size_t slot = 0; slot < hosts.size(); ++slot)
                {
                    Sql ins(conn,
                        "INSERT INTO award_body(market_id,name,short_name,scope,slot,founded_at,rule_version_id) VALUES(?,?,?,'festival',?,?,?);");
                    ins.i(hosts[slot].first).t(kFestivals[slot].name).t(kFestivals[slot].short_name).i(static_cast<std::int64_t>(slot))
                        .i(state.start_minute).i(kRuleAwards);
                    if (!ins.exec(&e)) return abort(e);
                }
            }
        }
        std::vector<BodyInfo> bodies;
        {
            Sql q(conn, "SELECT id,scope,slot FROM award_body ORDER BY id;");
            while (q.next()) bodies.push_back(BodyInfo{q.col_i(0), q.col_t(1), q.col_i(2)});
            if (!q.ok()) return abort(q.error());
        }
        const std::int64_t now = state.current_minute;
        const std::int32_t year = cal::date_from_minute(now).year;
        const Scheduler schedule = [&](const char* kind, std::int64_t due, std::int64_t award_event_id, std::string* err)
        { return pc::schedule_event(conn, state, now, due, kPriorityAwards, kind, award_event_id, "{}", nullptr, err); };
        for (const BodyInfo& body : bodies)
        {
            // Every body always has one open edition with its calendar events.
            std::int64_t open_id = 0;
            {
                Sql q(conn, "SELECT id FROM award_event WHERE body_id=? AND status='open' ORDER BY edition DESC LIMIT 1;");
                q.i(body.id);
                if (q.next()) open_id = q.col_i(0);
                if (!q.ok()) return abort(q.error());
            }
            if (open_id > 0)
            {
                EventInfo ev;
                if (!load_event(conn, open_id, ev, &e) || !ensure_open_events(conn, schedule, ev, now, false, &e)) return abort(e);
            }
            else
            {
                // A festival whose entries already closed this year opens next year's edition.
                std::int32_t first = year;
                if (body.scope == "festival" && festival_schedule(year, body.slot).entries_close_at <= now) first = year + 1;
                if (!open_edition(conn, schedule, body.id, first, now, &e)) return abort(e);
            }
            std::vector<std::pair<std::int64_t, std::int64_t>> nominated;
            {
                Sql q(conn, "SELECT id,ceremony_at FROM award_event WHERE body_id=? AND status='nominated' ORDER BY id;");
                q.i(body.id);
                while (q.next()) nominated.emplace_back(q.col_i(0), q.col_i(1));
                if (!q.ok()) return abort(q.error());
            }
            for (const auto& [event_id, ceremony_at] : nominated)
            {
                bool exists = false;
                if (!has_event(conn, kEventAwardCeremony, event_id, exists, &e)) return abort(e);
                if (!exists && !schedule(kEventAwardCeremony, std::max(now, ceremony_at), event_id, &e)) return abort(e);
            }
        }
        if (!pc::write_career_progress(conn, state, &e)) return abort(e);
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
