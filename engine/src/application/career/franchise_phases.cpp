#include "franchise_phases.h"

#include "crew.h"
#include "film_facts.h"
#include "franchises.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <map>
#include <set>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    namespace
    {
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::int64_t kYear = 365 * kDay;

        struct Phase
        {
            std::int64_t id = 0, franchise = 0, ordinal = 0, owner = 0;
            std::string name, franchise_name;
            std::optional<std::int64_t> announced, ended, standing;
        };

        bool load_phase(SqliteConnection& conn, std::int64_t id, Phase& out, std::string* e)
        {
            out = {};
            Sql q(conn, "SELECT h.id,h.franchise_id,h.ordinal,h.name,h.announced_at,h.ended_at,f.owner_id,f.name,f.standing FROM franchise_phase h JOIN franchise f ON f.id=h.franchise_id WHERE h.id=?;");
            q.i(id);
            if (q.next())
            {
                out.id = q.col_i(0);
                out.franchise = q.col_i(1);
                out.ordinal = q.col_i(2);
                out.name = q.col_t(3);
                out.announced = q.col_opt(4);
                out.ended = q.col_opt(5);
                out.owner = q.col_i(6);
                out.franchise_name = q.col_t(7);
                out.standing = q.col_opt(8);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** A film of a franchise that the public has not seen and that no cinema has a day for. */
        struct Coming
        {
            std::int64_t id = 0, project = 0, follows = 0, phase = 0, planned_for = 0, soonest = 0;
            std::string title, relation;
            bool phase_public = false; // promised as part of a phase that was announced
            bool told = false;         // the public knows of it
            std::string problem;
        };

        bool coming_films(SqliteConnection& conn, std::int64_t franchise_id, std::int64_t owner_id, std::int64_t now, std::vector<Coming>& out, std::string* e)
        {
            out.clear();
            {
                Sql q(conn,
                    "SELECT x.id,COALESCE(x.project_id,0),COALESCE(x.follows_id,0),COALESCE(x.phase_id,0),COALESCE(x.planned_for,0),COALESCE(p.working_title,x.title),x.relation,"
                    "h.announced_at IS NOT NULL,x.announced_at IS NOT NULL,"
                    "CASE WHEN x.project_id IS NULL AND o.owner_id<>?2 AND NOT EXISTS(SELECT 1 FROM crossover_permit k WHERE k.film_id=x.id AND k.state='active') THEN c.name END "
                    "FROM franchise_film x LEFT JOIN project p ON p.id=x.project_id LEFT JOIN franchise_phase h ON h.id=x.phase_id LEFT JOIN franchise o ON o.id=x.partner_id LEFT JOIN company c ON c.id=o.owner_id "
                    "WHERE x.franchise_id=?1 AND x.dropped_at IS NULL AND NOT EXISTS(SELECT 1 FROM movie mv JOIN public_release r ON r.movie_id=mv.id WHERE mv.project_id=x.project_id) "
                    "AND NOT EXISTS(SELECT 1 FROM release_run r WHERE r.project_id=x.project_id AND r.status<>'cancelled') ORDER BY x.continuity,x.story_order,x.id;");
                q.i(franchise_id).i(owner_id);
                while (q.next())
                {
                    Coming x;
                    x.id = q.col_i(0);
                    x.project = q.col_i(1);
                    x.follows = q.col_i(2);
                    x.phase = q.col_i(3);
                    x.planned_for = q.col_i(4);
                    x.title = q.col_t(5);
                    x.relation = q.col_t(6);
                    x.phase_public = q.col_i(7) != 0;
                    x.told = q.col_i(8) != 0;
                    if (!q.col_null(9)) x.problem = "Ask " + q.col_t(9) + " for permission first.";
                    out.push_back(std::move(x));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (Coming& x : out)
            {
                x.soonest = quarter_of(now + kPhaseSoonestDays * kDay);
                if (x.project == 0) continue;
                ProjectInfo p;
                if (!load_project(conn, x.project, p, e) || !load_production_dates(conn, p, e)) return false;
                const std::int64_t done = p.post_until != 0 ? p.post_until : plan_anchor(p, now) + (p.pre_days + p.shoot_days + p.post_days) * kDay;
                x.soonest = quarter_of(std::max(done, now) + 30 * kDay);
            }
            return true;
        }
    }

    std::int64_t quarter_of(std::int64_t minute) noexcept
    {
        const cal::CivilDate d = cal::date_from_minute(minute);
        return cal::minute_from_date(cal::CivilDate{d.year, (d.month - 1U) / 3U * 3U + 1U, 1U});
    }

    std::int64_t next_quarter(std::int64_t minute) noexcept
    {
        const cal::CivilDate d = cal::date_from_minute(quarter_of(minute));
        return cal::minute_from_date(d.month >= 10U ? cal::CivilDate{d.year + 1, 1U, 1U} : cal::CivilDate{d.year, d.month + 3U, 1U});
    }

    std::string quarter_text(std::int64_t minute)
    {
        static const char* const names[] = {"January to March ", "April to June ", "July to September ", "October to December "};
        const cal::CivilDate d = cal::date_from_minute(minute);
        return names[(d.month - 1U) / 3U] + num(d.year);
    }

    // =====================================================================
    // Telling the public
    // =====================================================================

    OpResult op_announce_phase(StudioContext& ctx, std::int64_t actor, std::int64_t phase_id, const std::vector<std::pair<std::int64_t, std::int64_t>>& films)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::string e;
        CompanyInfo c;
        Phase phase;
        if (!load_company(conn, actor, c, &e) || !load_phase(conn, phase_id, phase, &e)) return from_error(e);
        if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("invalid_command", "Only an active studio can do this.");
        if (phase.id == 0) return OpResult::error("not_found", "Phase not found.");
        if (phase.owner != actor) return OpResult::error("not_owner", "This franchise belongs to another studio.");
        if (phase.announced.has_value()) return OpResult::error("invalid_stage", "The public knows about " + phase.name + " already.");
        const auto count = static_cast<std::int64_t>(films.size());
        if (count < kPhaseFewestFilms || count > kPhaseMostFilms)
        {
            return OpResult::error("invalid_command", "A phase is announced with " + num(kPhaseFewestFilms) + " to " + num(kPhaseMostFilms) + " films.");
        }
        std::vector<Coming> coming;
        if (!coming_films(conn, phase.franchise, actor, now, coming, &e)) return from_error(e);
        std::map<std::int64_t, std::int64_t> wanted;
        for (const auto& [film, quarter] : films)
        {
            if (!wanted.emplace(film, quarter).second) return OpResult::error("invalid_command", "A film can be in a phase only once.");
        }
        for (const auto& [film, quarter] : wanted)
        {
            const auto x = std::find_if(coming.begin(), coming.end(), [&](const Coming& o) { return o.id == film; });
            if (x == coming.end()) return OpResult::error("invalid_command", "Choose films of " + phase.franchise_name + " that are still to come and have no opening day yet.");
            if (x->phase_public && x->phase != phase.id) return OpResult::error("invalid_command", "\"" + x->title + "\" was promised as part of another phase.");
            if (!x->problem.empty()) return OpResult::error("invalid_stage", "\"" + x->title + "\": " + x->problem);
            if (quarter_of(quarter) != quarter) return OpResult::error("invalid_command", "A film is promised for a quarter of a year.");
            if (quarter < x->soonest) return OpResult::error("invalid_command", "\"" + x->title + "\" cannot be ready before " + quarter_text(x->soonest) + ".");
            if (quarter > now + kPhaseYears * kYear) return OpResult::error("invalid_command", "Nobody plans more than " + num(kPhaseYears) + " years ahead.");
            const auto before = wanted.find(x->follows);
            if (before != wanted.end() && x->relation != "prequel" && quarter < before->second)
            {
                const auto y = std::find_if(coming.begin(), coming.end(), [&](const Coming& o) { return o.id == before->first; });
                return OpResult::error("invalid_command", "\"" + x->title + "\" grows out of \"" + y->title + "\" and cannot come before it.");
            }
        }
        for (const Coming& x : coming)
        {
            const auto it = wanted.find(x.id);
            if (it == wanted.end())
            {
                if (x.phase != phase.id) continue;
                Sql out(conn, "UPDATE franchise_film SET phase_id=NULL WHERE id=?;"); // left out of the announcement: not part of the phase
                out.i(x.id);
                if (!out.exec(&e)) return from_error(e);
                continue;
            }
            Sql in(conn, "UPDATE franchise_film SET phase_id=?,planned_for=?,announced_at=COALESCE(announced_at,?) WHERE id=?;");
            in.i(phase.id).i(it->second).i(now).i(x.id);
            if (!in.exec(&e)) return from_error(e);
            // Whoever knows the film already hears now that it is part of something larger.
            if (x.project != 0 && !add_phase_hopes(conn, x.project, now, &e)) return from_error(e);
        }
        Sql u(conn, "UPDATE franchise_phase SET announced_at=? WHERE id=?;");
        u.i(now).i(phase.id);
        if (!u.exec(&e)) return from_error(e);
        return OpResult::success(phase.id, "{\"phase_id\":" + num(phase.id) + ",\"films\":" + num(count) + "}");
    }

    // =====================================================================
    // Keeping the promise
    // =====================================================================

    bool promise_of(SqliteConnection& conn, std::int64_t film_id, std::int64_t release_at, Promise& out, std::string* e)
    {
        out = {};
        Sql q(conn, "SELECT x.planned_for FROM franchise_film x JOIN franchise_phase h ON h.id=x.phase_id AND h.announced_at IS NOT NULL WHERE x.id=? AND x.planned_for IS NOT NULL;");
        q.i(film_id);
        if (q.next()) out.planned_for = q.col_i(0);
        if (!q.ok()) return q.fail_into(e);
        if (out.planned_for == 0) return true;
        out.late_days = std::max<std::int64_t>(0, (release_at - next_quarter(out.planned_for)) / kDay + 1);
        if (release_at < next_quarter(out.planned_for)) out.late_days = 0;
        if (out.late_days > kPhaseLateDays) out.loss = kPhaseLateHopes;
        return true;
    }

    bool phase_hopes(SqliteConnection& conn, std::int64_t film_id, std::int64_t& out, std::string* e)
    {
        Promise p;
        if (!promise_of(conn, film_id, 0, p, e)) return false;
        out = p.planned_for != 0 ? kPhaseHopes : 0;
        return true;
    }

    bool add_phase_hopes(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string* e)
    {
        Sql hopes(conn,
            "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) SELECT s.project_id,s.market_id,?1,s.awareness,min(10000,s.anticipation+?2),NULL,'franchise' "
            "FROM audience_snapshot s JOIN project_plan l ON l.project_id=s.project_id AND l.announced_at IS NOT NULL WHERE s.project_id=?3 "
            "AND s.id=(SELECT max(y.id) FROM audience_snapshot y WHERE y.project_id=s.project_id AND y.market_id=s.market_id) ORDER BY s.market_id;");
        hopes.i(now).i(kPhaseHopes).i(project_id);
        return hopes.exec(e);
    }

    bool give_up_phases(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::string* e)
    {
        std::vector<std::int64_t> films;
        {
            Sql q(conn,
                "SELECT x.id FROM franchise_film x JOIN franchise_phase h ON h.id=x.phase_id JOIN franchise f ON f.id=x.franchise_id "
                "WHERE f.owner_id=? AND h.announced_at IS NOT NULL AND h.ended_at IS NULL AND x.project_id IS NULL AND x.dropped_at IS NULL ORDER BY x.id;");
            q.i(company_id);
            while (q.next()) films.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const std::int64_t film : films)
        {
            Sql u(conn, "UPDATE franchise_film SET dropped_at=? WHERE id=?;");
            u.i(now).i(film);
            if (!u.exec(e) || !settle_phase(conn, film, now, e)) return false;
        }
        return true;
    }

    bool settle_phase(SqliteConnection& conn, std::int64_t film_id, std::int64_t now, std::string* e)
    {
        std::int64_t phase_id = 0;
        {
            Sql q(conn, "SELECT h.id FROM franchise_film x JOIN franchise_phase h ON h.id=x.phase_id WHERE x.id=? AND h.announced_at IS NOT NULL AND h.ended_at IS NULL;");
            q.i(film_id);
            if (q.next()) phase_id = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (phase_id == 0) return true;
        std::int64_t open = 0, shown = 0, dropped = 0;
        bool late = false;
        {
            Sql q(conn,
                "SELECT x.id,x.dropped_at IS NOT NULL,h.movie_id IS NOT NULL,COALESCE((SELECT min(r.release_at) FROM release_run r WHERE r.movie_id=mv.id AND r.kind='original' AND r.status<>'cancelled'),0) "
                "FROM franchise_film x LEFT JOIN movie mv ON mv.project_id=x.project_id LEFT JOIN public_release h ON h.movie_id=mv.id WHERE x.phase_id=? AND x.planned_for IS NOT NULL ORDER BY x.id;");
            q.i(phase_id);
            while (q.next())
            {
                if (q.col_i(1) != 0) ++dropped;
                else if (q.col_i(2) == 0) ++open;
                else
                {
                    ++shown;
                    Promise p;
                    if (!promise_of(conn, q.col_i(0), q.col_i(3), p, e)) return false;
                    late = late || p.loss > 0;
                }
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (open > 0) return true;
        const bool kept = shown > 0 && !late && dropped == 0;
        Sql u(conn, "UPDATE franchise_phase SET ended_at=?,outcome=? WHERE id=?;");
        u.i(now).t(kept ? "kept" : (shown == 0 ? "given_up" : "broken")).i(phase_id);
        if (!u.exec(e)) return false;
        if (!kept) return true;
        Phase phase;
        if (!load_phase(conn, phase_id, phase, e)) return false;
        const std::int64_t before = phase.standing.value_or(kNeutralStanding), after = std::min<std::int64_t>(10'000, before + kPhaseKeptStanding);
        Sql h(conn, "INSERT INTO franchise_standing(franchise_id,film_id,reason,at_minute,before_standing,after_standing) VALUES(?,?,'phase_kept',?,?,?);");
        h.i(phase.franchise).i(film_id).i(now).i(before).i(after);
        if (!h.exec(e)) return false;
        Sql s(conn, "UPDATE franchise SET standing=? WHERE id=?;");
        s.i(after).i(phase.franchise);
        return s.exec(e);
    }

    // =====================================================================
    // For the pages
    // =====================================================================

    bool phase_choices(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t phase_id, std::vector<PhaseFilm>& out, std::string* e)
    {
        out.clear();
        Phase phase;
        if (!load_phase(conn, phase_id, phase, e)) return false;
        if (phase.id == 0 || phase.owner != company_id) return fail(e, "Your studio has no such phase.");
        std::vector<Coming> coming;
        if (!coming_films(conn, phase.franchise, company_id, now, coming, e)) return false;
        std::int64_t next = quarter_of(now + 2 * kYear);
        for (const Coming& x : coming)
        {
            if (x.phase_public && x.phase != phase.id) continue;
            PhaseFilm f;
            f.film_id = x.id;
            f.title = x.title;
            f.relation = x.relation;
            f.state = x.project != 0 ? "in_production" : (x.told ? "announced" : "planned");
            f.in_phase = x.phase == phase.id;
            f.follows_id = x.follows;
            f.soonest = x.soonest;
            f.problem = x.problem;
            // A year between two films lets people look forward to the next one.
            f.planned_for = x.planned_for != 0 ? std::max(x.planned_for, x.soonest) : (x.project != 0 ? x.soonest : std::max(next, x.soonest));
            next = quarter_of(f.planned_for + kYear + 10 * kDay);
            out.push_back(std::move(f));
        }
        return true;
    }

    bool ensure_franchise_phases(SqliteConnection& conn, std::string* e)
    {
        const std::string config = "{\"films\":[" + num(kPhaseFewestFilms) + "," + num(kPhaseMostFilms) + "],\"soonest_days\":" + num(kPhaseSoonestDays) + ",\"years\":" + num(kPhaseYears) + ",\"hopes\":" + num(kPhaseHopes) +
                                   ",\"late\":{\"days\":" + num(kPhaseLateDays) + ",\"hopes\":" + num(kPhaseLateHopes) + "},\"kept_standing\":" + num(kPhaseKeptStanding) + ",\"rivals\":{\"standing\":" + num(kNpcPhaseStanding) +
                                   ",\"films\":" + num(kNpcPhaseSeries) + ",\"pct\":" + num(kNpcPhasePct) + ",\"days\":[" + num(kNpcPhaseFirstDays) + "," + num(kNpcPhaseGapDays) + "," + num(kNpcPhaseStartDays) + "," + num(kNpcPhasePlanDays) + "]}}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleFranchisePhases).t("franchise_phases").t(kFranchisePhasesVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        return ins.exec(e);
    }
}
