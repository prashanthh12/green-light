#include "film_dates.h"

#include "film_facts.h"

#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace studio_detail;

    std::string name_of_person(SqliteConnection& conn, std::int64_t person_id)
    {
        Sql q(conn, "SELECT name FROM person WHERE id=?;");
        q.i(person_id);
        return q.next() ? q.col_t(0) : std::string();
    }

    bool FilmDates::add(SqliteConnection& conn, std::int64_t person_id, const std::string& role_kind, std::vector<Block>& out, std::string* e) const
    {
        if (!role_is_exclusive(role_kind)) return true;
        std::int64_t start = 0, end = 0;
        role_window(film_, role_kind, 0, 0, start, end); // counted from the start of pre-production
        Sql q(conn, "SELECT starts_at,ends_at FROM resource_reservation WHERE person_id=? AND state='active' AND exclusive=1 AND project_id<>? AND ends_at>?;");
        q.i(person_id).i(film_.id).i(now_ - days(kLaterThanAskedDays));
        while (q.next()) out.push_back({q.col_i(0) - end, q.col_i(1) - start, person_id, q.col_i(1)});
        return q.ok() ? true : q.fail_into(e);
    }

    bool FilmDates::load(SqliteConnection& conn, const ProjectInfo& film, std::int64_t now, std::string* e)
    {
        film_ = film;
        now_ = now;
        team_.clear();
        std::vector<std::pair<std::int64_t, std::string>> signed_up;
        {
            Sql q(conn, "SELECT k.person_id,r.role_kind FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.project_id=? AND k.status='active' ORDER BY r.id;");
            q.i(film.id);
            while (q.next()) signed_up.emplace_back(q.col_i(0), q.col_t(1));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [person, role] : signed_up)
        {
            if (!add(conn, person, role, team_, e)) return false;
        }
        return true;
    }

    FilmStart FilmDates::search(std::vector<Block> blocks, std::int64_t earliest, std::int64_t person, std::int64_t* busy_until) const
    {
        std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.after != b.after ? a.after < b.after : a.before < b.before; });
        FilmStart s;
        s.at = earliest;
        for (const Block& b : blocks)
        {
            if (b.after >= s.at) break; // everything from here on begins later
            if (b.before <= s.at) continue;
            s = {b.before, b.person, b.until};
            if (busy_until != nullptr && b.person == person) *busy_until = b.until;
        }
        if (s.at > std::max(earliest, now_ + days(kFilmWaitsDays))) s.at = 0;
        return s;
    }

    FilmStart FilmDates::from(std::int64_t earliest) const { return search(team_, earliest, 0, nullptr); }

    bool FilmDates::with(SqliteConnection& conn, std::int64_t person_id, const std::string& role_kind, std::int64_t earliest, FilmStart& out, std::int64_t& busy_until, std::string* e) const
    {
        busy_until = 0;
        std::vector<Block> all = team_;
        if (!add(conn, person_id, role_kind, all, e)) return false;
        out = search(std::move(all), earliest, person_id, &busy_until);
        return true;
    }

    bool keep_film_dates(SqliteConnection& conn, const ProjectInfo& film, std::int64_t now, std::int64_t earliest, FilmStart& out, std::string* e)
    {
        FilmDates dates;
        if (!dates.load(conn, film, now, e)) return false;
        out = dates.from(earliest);
        if (out.at == 0) return true;
        std::vector<std::pair<std::int64_t, std::string>> contracts;
        {
            Sql q(conn, "SELECT k.id,r.role_kind FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE k.project_id=? AND k.status='active' AND r.role_kind<>'writer' ORDER BY k.id;");
            q.i(film.id);
            while (q.next()) contracts.emplace_back(q.col_i(0), q.col_t(1));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [contract, role] : contracts)
        {
            std::int64_t start = 0, end = 0;
            role_window(film, role, out.at, now, start, end);
            Sql u(conn, "UPDATE resource_reservation SET starts_at=?,ends_at=? WHERE contract_id=? AND state='active';");
            u.i(start).i(end).i(contract);
            if (!u.exec(e)) return false;
        }
        Sql u(conn, "UPDATE project_plan SET planned_preproduction_at=? WHERE project_id=? AND planned_preproduction_at<>?;");
        u.i(out.at).i(film.id).i(out.at);
        return u.exec(e);
    }

    bool move_waiting_films(StudioContext& ctx, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::vector<std::int64_t> late;
        {
            // By studio and stage: the films of a long career are many, those in development are few.
            Sql q(conn,
                "SELECT p.id FROM company co CROSS JOIN project p ON p.lead_company_id=co.id AND p.stage='development' CROSS JOIN project_plan l ON l.project_id=p.id "
                "WHERE l.planned_preproduction_at<=? AND EXISTS(SELECT 1 FROM talent_contract k JOIN resource_reservation x ON x.contract_id=k.id WHERE k.project_id=p.id AND k.status='active' "
                "AND x.state='active' AND x.exclusive=1) ORDER BY p.id;");
            q.i(now);
            while (q.next()) late.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const std::int64_t id : late)
        {
            ProjectInfo p;
            FilmStart start;
            if (!load_project(conn, id, p, e) || !keep_film_dates(conn, p, now, now + days(kHeldDays), start, e)) return false;
            if (start.at == 0 || start.waits_for == 0) continue;
            if (!ctx.notify_player(p.company_id, "production_update", p.title + " starts later",
                                   "The film has not begun on the planned day, and " + name_of_person(conn, start.waits_for) + " works on another film until " + rights_detail::date_text(start.until) +
                                       ". Everybody who has signed now keeps the time from " + rights_detail::date_text(start.at) + " on free for you.",
                                   "{\"project_id\":" + std::to_string(p.id) + "}", e))
            {
                return false;
            }
        }
        return true;
    }

    bool film_outlook(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, FilmOutlook& out, std::string* e)
    {
        out = {};
        ProjectInfo p;
        if (!load_project(conn, project_id, p, e)) return false;
        if (p.id == 0 || p.company_id != company_id)
        {
            if (e != nullptr) *e = "Your studio has no such film.";
            return false;
        }
        if (p.stage != "development") return true;
        FilmDates dates;
        if (!dates.load(conn, p, now, e)) return false;
        out.waiting = true;
        out.today = dates.from(now);
        if (out.today.waits_for != 0) out.waits_for = name_of_person(conn, out.today.waits_for);
        if (out.today.at == 0) return true;
        out.shoot_at = out.today.at + days(p.pre_days);
        out.finished_at = out.shoot_at + days(p.shoot_days + p.post_days);
        return true;
    }
}
