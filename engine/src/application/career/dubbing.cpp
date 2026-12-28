#include "dubbing.h"

#include "crew.h"
#include "exchange_rates.h"
#include "film_facts.h"
#include "rereleases.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;

    // =====================================================================
    // What people like
    // =====================================================================

    DubHabit dub_habit(const std::string& market_code) noexcept
    {
        for (const char* code : {"DEU", "FRA", "ITA", "ESP", "RUS", "BRA", "MEX"})
        {
            if (market_code == code) return DubHabit::Dubbed;
        }
        for (const char* code : {"USA", "GBR", "CAN", "AUS", "NGA", "KOR", "IDN", "EGY"})
        {
            if (market_code == code) return DubHabit::Subtitles;
        }
        return DubHabit::Both; // India, Japan, China, Turkey, and the invented countries of old careers
    }

    const char* dub_habit_code(DubHabit habit) noexcept
    {
        return habit == DubHabit::Dubbed ? "dubbed" : (habit == DubHabit::Both ? "both" : "subtitles");
    }

    // =====================================================================
    // What is there
    // =====================================================================

    namespace
    {
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;

        struct Known
        {
            std::string state; // active or done
            std::int64_t ready_at = 0, cost_minor = 0, rating = 0;
        };

        /** Every dub of a film, however it was ordered: before it opened, or years later for its return (T6.5). */
        bool load_known(SqliteConnection& conn, std::int64_t project_id, std::map<std::string, Known>& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT v.language_code,'done',v.approved_at,COALESCE((SELECT d.cost_minor FROM project_dub d WHERE d.output_version_id=v.id),(SELECT j.cost_minor FROM edition_job j WHERE j.output_version_id=v.id),0),"
                "COALESCE(v.presentation,0) FROM movie mv JOIN movie_version v ON v.movie_id=mv.id AND v.method='dub' WHERE mv.project_id=?1 "
                "UNION ALL SELECT d.language_code,'active',d.due_at,d.cost_minor,0 FROM project_dub d WHERE d.project_id=?1 AND d.state='active' "
                "UNION ALL SELECT j.language_code,'active',j.due_at,j.cost_minor,0 FROM movie mv JOIN edition_job j ON j.movie_id=mv.id AND j.kind='dub' AND j.state='active' WHERE mv.project_id=?1;");
            q.i(project_id);
            while (q.next()) out[q.col_t(0)] = Known{q.col_t(1), q.col_i(2), q.col_i(3), q.col_i(4)};
            return q.ok() ? true : q.fail_into(e);
        }

        std::string payload_of(std::int64_t project_id, std::int64_t movie_id)
        {
            return "{\"project_id\":" + num(project_id) + (movie_id != 0 ? ",\"movie_id\":" + num(movie_id) : std::string()) + "}";
        }

        std::string day_text(std::int64_t minute) { return date_text(minute); }
    }

    bool film_dubs(SqliteConnection& conn, std::int64_t project_id, std::map<std::string, std::int64_t>& out, std::string* e)
    {
        out.clear();
        std::map<std::string, Known> known;
        if (!load_known(conn, project_id, known, e)) return false;
        for (const auto& [language, k] : known) out[language] = k.ready_at;
        return true;
    }

    bool dub_price(SqliteConnection& conn, std::int64_t company_id, const std::string& language, std::int64_t minutes, std::int64_t& out_minor, std::string* e)
    {
        // Actors and studios are paid where the language is spoken, at the prices of its largest country.
        std::int64_t market = 0;
        {
            Sql q(conn,
                "SELECT m.id FROM market m JOIN market_snapshot s ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id) "
                "WHERE m.language_code=? ORDER BY s.population/1000*s.admissions_per_capita_milli DESC,m.id LIMIT 1;");
            q.t(language);
            if (q.next()) market = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (market == 0) return fail(e, "Nobody speaks this language in the cinemas of this world.");
        if (!cost_worth_in(conn, company_id, market, std::max<std::int64_t>(1, kDubPriceTickets * std::max<std::int64_t>(1, minutes) / kDubUsualMinutes), out_minor, e)) return false;
        out_minor = std::max<std::int64_t>(1, out_minor);
        return true;
    }

    bool dub_options(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, const std::set<std::int64_t>& only, DubOptions& out, std::string* e)
    {
        out = DubOptions{};
        studio_detail::ProjectInfo p;
        studio_detail::CompanyInfo c;
        if (!studio_detail::load_film_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.company_id != company_id) return true;
        if (!load_production_dates(conn, p, e) || !studio_detail::load_company(conn, company_id, c, e) || !pc::available_cash(conn, company_id, c.currency, out.available_minor, e)) return false;
        out.project_id = p.id;
        out.title = p.title;
        out.stage = p.stage;
        out.currency = c.currency;
        std::int64_t minutes = kDubUsualMinutes;
        {
            Sql q(conn, "SELECT id,runtime_minutes FROM movie WHERE project_id=?;");
            q.i(project_id);
            if (q.next())
            {
                out.movie_id = q.col_i(0);
                minutes = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT COALESCE(max(release_at),0) FROM release_run WHERE project_id=? AND status IN('planned','booking','playing');");
            q.i(project_id);
            if (!q.one(out.opens_at, e)) return false;
        }
        const bool edited = p.stage == "postproduction";
        if (p.stage == "cancelled") out.reason = "This film was cancelled.";
        else if (p.stage == "catalogue") out.reason = "Its run in cinemas is over. For a return to cinemas it can be dubbed in the Back Catalogue.";
        else if (!edited && p.stage != "release_ready" && p.stage != "released") out.reason = "Voices are recorded once the film is shot and being edited.";

        std::map<std::string, Known> known;
        std::map<std::int64_t, MarketFacts> facts;
        std::vector<DubOutlook> countries;
        // Voices are recorded beside the editing, but no dub is finished before the film is.
        const std::int64_t recorded = cal::start_of_day(now) + kDubWorkDays * kDay, ready = edited ? std::max(recorded, p.post_until) : recorded;
        if (!load_known(conn, project_id, known, e) || !load_markets(conn, facts, e)) return false;
        if (out.reason.empty() && !dub_outlook(conn, project_id, ready, now, countries, e)) return false;
        std::map<std::string, std::string> names;
        for (const DubOutlook& d : countries)
        {
            if (only.empty() || only.count(d.market_id) != 0U) names.emplace(facts.at(d.market_id).language, facts.at(d.market_id).language_name);
        }
        for (const auto& [id, m] : facts)
        {
            if (known.count(m.language) != 0U) names.emplace(m.language, m.language_name);
        }
        for (const auto& [language, name] : names)
        {
            DubOption o;
            o.language_code = language;
            o.name = name;
            bool all_events = true, opens = false;
            for (const DubOutlook& d : countries)
            {
                const MarketFacts& m = facts.at(d.market_id);
                if (m.language != language || (!only.empty() && only.count(d.market_id) == 0U)) continue;
                o.places.push_back(DubPlace{d.market_id, m.name, dub_habit(m.code), d.event, d.opens, d.subtitled_bp, d.dubbed_bp, d.extra_tickets});
                o.extra_tickets += d.extra_tickets;
                o.earns_minor += d.earns_minor;
                all_events = all_events && d.event;
                opens = opens || d.opens;
            }
            const auto k = known.find(language);
            if (k != known.end())
            {
                o.state = k->second.state;
                o.cost_minor = k->second.cost_minor;
                o.ready_at = o.state == "active" && edited ? std::max(k->second.ready_at, p.post_until) : k->second.ready_at;
                o.rating = k->second.rating;
                o.reason = o.state == "done" ? "It is finished." : "It is being made.";
            }
            else
            {
                if (!dub_price(conn, company_id, language, minutes, o.cost_minor, e)) return false;
                o.ready_at = ready;
                if (!out.reason.empty()) o.reason = out.reason;
                else if (all_events) o.reason = "Distributors there dub a film this large themselves.";
                else if (out.opens_at > 0 && !opens) o.reason = "This release has no cinemas where people speak it.";
            }
            o.can_order = o.reason.empty();
            o.worth_it = o.can_order && o.earns_minor >= scaled(o.cost_minor, kDubWorthBp, 10'000);
            out.languages.push_back(std::move(o));
        }
        // What pays best comes first, what is there already last.
        std::stable_sort(out.languages.begin(), out.languages.end(), [](const DubOption& a, const DubOption& b) {
            if (a.state.empty() != b.state.empty()) return a.state.empty();
            if (a.can_order != b.can_order) return a.can_order;
            return a.earns_minor - a.cost_minor > b.earns_minor - b.cost_minor;
        });
        return true;
    }

    // =====================================================================
    // Operations
    // =====================================================================

    OpResult op_order_dubs(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::vector<std::string>& languages)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::string e;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_film_project(conn, project_id, p, &e)) return from_error(e);
        if (p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        if (languages.empty()) return OpResult::error("invalid_command", "Choose at least one language.");
        DubOptions options;
        if (!dub_options(conn, actor, project_id, now, {}, options, &e)) return from_error(e);
        if (!options.reason.empty()) return OpResult::error("invalid_stage", options.reason);
        std::vector<const DubOption*> chosen;
        std::int64_t total = 0;
        for (const std::string& language : languages)
        {
            const auto o = std::find_if(options.languages.begin(), options.languages.end(), [&](const DubOption& x) { return x.language_code == language; });
            if (o == options.languages.end()) return OpResult::error("invalid_command", "Films are dubbed for the languages of other countries with cinemas.");
            if (!o->can_order) return OpResult::error("invalid_stage", o->name + ": " + o->reason);
            if (std::find(chosen.begin(), chosen.end(), &*o) != chosen.end()) return OpResult::error("invalid_command", "Each language is dubbed once.");
            chosen.push_back(&*o);
            total += o->cost_minor;
        }
        if (total > options.available_minor) return OpResult::error("insufficient_funds", "Available cash does not cover these dubs.");
        const std::int64_t due = cal::start_of_day(now) + kDubWorkDays * kDay;
        for (const DubOption* o : chosen)
        {
            Sql ins(conn, "INSERT INTO project_dub(project_id,company_id,language_code,cost_minor,currency_code,ordered_at,due_at,state,rule_version_id) VALUES(?,?,?,?,?,?,?,'active',?);");
            ins.i(project_id).i(actor).t(o->language_code).i(o->cost_minor).t(options.currency).i(now).i(due).i(kRuleDubbing);
            if (!ins.exec(&e)) return from_error(e);
            if (!pc::pay_expense(conn, actor, options.currency, pc::kAccountEditions, o->cost_minor, "dub:" + num(pc::last_insert_id(conn)), "project:" + num(project_id), o->name + " dub: " + options.title, now,
                                 std::nullopt, nullptr, &e))
            {
                return from_error(e);
            }
        }
        if (!ctx.schedule(due, kPriorityDubsDue, kEventDubsDue, project_id, "{}", &e) || !update_run_languages(conn, project_id, now, &e)) return from_error(e);
        return OpResult::success(project_id, "{\"dubs\":" + num(static_cast<std::int64_t>(chosen.size())) + ",\"cost_minor\":" + num(total) + ",\"ready_at\":" + num(chosen.front()->ready_at) + "}");
    }

    // =====================================================================
    // Events
    // =====================================================================

    namespace
    {
        /** Everything that is recorded becomes a version of the film, as soon as there is a film. */
        bool finish_dubs(StudioContext& ctx, std::int64_t project_id, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::int64_t movie = 0, company = 0, minutes = 0;
            std::string title;
            {
                Sql q(conn, "SELECT mv.id,p.lead_company_id,mv.runtime_minutes,mv.title FROM movie mv JOIN project p ON p.id=mv.project_id WHERE mv.project_id=?;");
                q.i(project_id);
                if (!q.next()) return q.ok() ? true : q.fail_into(e); // still being edited: they are finished with it
                movie = q.col_i(0);
                company = q.col_i(1);
                minutes = q.col_i(2);
                title = q.col_t(3);
            }
            std::vector<std::pair<std::int64_t, std::string>> due;
            std::vector<std::string> names;
            {
                Sql q(conn, "SELECT d.id,d.language_code,l.name FROM project_dub d JOIN language l ON l.code=d.language_code WHERE d.project_id=? AND d.state='active' AND d.due_at<=? ORDER BY l.name,d.id;");
                q.i(project_id).i(now);
                while (q.next())
                {
                    due.emplace_back(q.col_i(0), q.col_t(1));
                    names.push_back(q.col_t(2));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (due.empty()) return true;
            std::int64_t source = 0;
            if (!theatrical_version(conn, movie, source, e)) return false;
            for (const auto& [id, language] : due)
            {
                core::random::RandomEngine dice(core::hash::derive_seed32(ctx.state().seed, "t7.dub", static_cast<std::uint64_t>(id)));
                const std::int64_t rating = clampv(kDubRating + uniform_i64(dice, -kDubSpread, kDubSpread), 0, 10'000);
                Sql ins(conn, "INSERT INTO movie_version(movie_id,language_code,runtime_minutes,format,state,approved_at,method,source_version_id,presentation) VALUES(?,?,?,'2d','approved',?,'dub',?,?);");
                ins.i(movie).t(language).i(minutes).i(now).i(source).i(rating);
                if (!ins.exec(e)) return false;
                Sql u(conn, "UPDATE project_dub SET state='done',closed_at=?,output_version_id=? WHERE id=?;");
                u.i(now).i(pc::last_insert_id(conn)).i(id);
                if (!u.exec(e)) return false;
            }
            if (!update_run_languages(conn, project_id, now, e)) return false;
            // Where people speak one of these languages: is the film shown there, will it be, or was it?
            std::int64_t opens = 0, runs = 0;
            {
                Sql q(conn,
                    "SELECT COALESCE(max(CASE WHEN r.status IN('planned','booking','playing') AND rm.status IN('planned','booking','playing') AND m.language_code IN("
                    "SELECT d.language_code FROM project_dub d WHERE d.project_id=?1 AND d.state='done' AND d.closed_at=?2) THEN r.release_at END),0),count(CASE WHEN r.status<>'cancelled' THEN 1 END) "
                    "FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN market m ON m.id=rm.market_id WHERE r.project_id=?1;");
                q.i(project_id).i(now);
                if (q.next())
                {
                    opens = q.col_i(0);
                    runs = q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            const bool one = names.size() == 1U;
            const std::string there = std::string("Cinemas in countries that speak ") + (one ? "it" : "them");
            const std::string when = opens > now ? there + " show the film dubbed from its opening on " + day_text(opens) + "."
                                     : opens > 0 ? there + " show the film dubbed from today on."
                                     : runs > 0  ? "No cinema shows the film there now. The dub" + std::string(one ? " counts" : "s count") + " when it returns to cinemas."
                                                 : there + " can show the film dubbed from its first day.";
            return ctx.notify_player(company, "release.dubs", (one ? names.front() + " dub ready: " : num(static_cast<std::int64_t>(names.size())) + " dubs ready: ") + title, title + " now speaks " + joined(names) + ". " + when,
                                     payload_of(project_id, movie), e);
        }

        bool handle_dubs_due(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            return finish_dubs(ctx, ectx.event().subject_id.value_or(0), e);
        }
    }

    bool dubs_film_finished(StudioContext& ctx, std::int64_t project_id, std::string* e) { return finish_dubs(ctx, project_id, e); }

    bool dubs_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        Sql u(ctx.conn(), "UPDATE project_dub SET state='cancelled',closed_at=? WHERE project_id=? AND state='active';");
        u.i(ctx.now()).i(project_id);
        return u.exec(e);
    }

    // =====================================================================
    // Rival studios
    // =====================================================================

    bool npc_order_dubs(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, const std::set<std::int64_t>& markets, std::string* e)
    {
        if (markets.empty()) return true;
        DubOptions options;
        if (!dub_options(ctx.conn(), company_id, project_id, ctx.now(), markets, options, e)) return false;
        StudioArgs args;
        args.project_id = project_id;
        std::int64_t cash = options.available_minor;
        for (const DubOption& o : options.languages)
        {
            if (!o.worth_it || o.cost_minor > cash / kNpcDubCashPart) continue;
            args.languages.push_back(o.language_code);
            cash -= o.cost_minor;
        }
        if (!args.languages.empty()) (void)apply_studio_action(ctx, company_id, StudioAction::OrderDubs, args);
        return true;
    }

    // =====================================================================
    // Setup
    // =====================================================================

    void register_dubbing_handlers(CareerCalendar& calendar) { calendar.register_handler(kEventDubsDue, &handle_dubs_due); }

    bool ensure_dubbing(SqliteConnection& conn, std::string* error_message)
    {
        const std::string config = "{\"follow_bp\":{\"subtitles\":" + num(kForeignLanguageBp) + ",\"dub\":[" + num(dubbed_audience_bp(DubHabit::Dubbed)) + "," + num(dubbed_audience_bp(DubHabit::Both)) + "," +
                                   num(dubbed_audience_bp(DubHabit::Subtitles)) + "],\"event\":" + num(kForeignEventBp) + "},\"habit\":{\"dubbed\":[\"DEU\",\"FRA\",\"ITA\",\"ESP\",\"RUS\",\"BRA\",\"MEX\"],\"subtitles\":" +
                                   "[\"USA\",\"GBR\",\"CAN\",\"AUS\",\"NGA\",\"KOR\",\"IDN\",\"EGY\"],\"both\":\"others\"},\"work\":{\"tickets\":" + num(kDubPriceTickets) + ",\"days\":" + num(kDubWorkDays) +
                                   ",\"priced\":\"largest country of the language\"},\"worth_bp\":" + num(kDubWorthBp) + ",\"rivals_cash_part\":" + num(kNpcDubCashPart) + ",\"replaces\":\"the dubs of rule 24\"}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleDubbing).t("dubbing").t(kDubbingVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(error_message);
    }
}
