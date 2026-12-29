#include "talent_wishes.h"

#include "crew.h"
#include "film_dates.h"
#include "film_facts.h"
#include "long_term.h"
#include "people_traits.h"

#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <set>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    namespace
    {
        constexpr const char* kBusyUntil = "(SELECT max(x.ends_at) FROM resource_reservation x WHERE x.person_id=p.id AND x.state='active' AND x.exclusive=1 AND x.ends_at>?1)";

        OpResult own_studio(StudioContext& ctx, std::int64_t actor, CompanyInfo& c)
        {
            std::string e;
            if (!load_company(ctx.conn(), actor, c, &e)) return from_error(e);
            if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("invalid_command", "Only an active studio can do this.");
            return OpResult::success(c.id);
        }
    }

    OpResult op_add_wish(StudioContext& ctx, std::int64_t actor, std::int64_t person_id)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        const OpResult r = own_studio(ctx, actor, c);
        if (!r.ok) return r;
        std::string e, name, status;
        std::int64_t have = 0, already = 0, busy = 0, fame = 0;
        {
            Sql q(conn, (std::string("SELECT p.name,p.status,") + kBusyUntil + " IS NOT NULL,(SELECT count(*) FROM talent_wish w WHERE w.company_id=?2 AND w.person_id=p.id),(SELECT count(*) FROM talent_wish w WHERE w.company_id=?2) FROM person p WHERE p.id=?3;").c_str());
            q.i(ctx.now()).i(actor).i(person_id);
            if (q.next())
            {
                name = q.col_t(0);
                status = q.col_t(1);
                busy = q.col_i(2);
                already = q.col_i(3);
                have = q.col_i(4);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (name.empty()) return OpResult::error("not_found", "Person not found.");
        if (already > 0) return OpResult::error("invalid_command", name + " is on your wishlist already.");
        if (status != "active") return OpResult::error("invalid_command", name + " has stopped working.");
        if (have >= kMostWishes) return OpResult::error("invalid_command", "A wishlist holds " + num(kMostWishes) + " people. Take somebody off it first.");
        if (!person_popularity(conn, person_id, c.home_market_id, fame)) return OpResult::error("failed", conn.last_error());
        Sql ins(conn, "INSERT INTO talent_wish(company_id,person_id,added_at,fame_then,busy) VALUES(?,?,?,?,?);");
        ins.i(actor).i(person_id).i(ctx.now()).i(fame).i(busy);
        return ins.exec(&e) ? OpResult::success(person_id) : from_error(e);
    }

    OpResult op_remove_wish(StudioContext& ctx, std::int64_t actor, std::int64_t person_id)
    {
        CompanyInfo c;
        const OpResult r = own_studio(ctx, actor, c);
        if (!r.ok) return r;
        std::string e;
        std::int64_t have = 0;
        {
            Sql q(ctx.conn(), "SELECT count(*) FROM talent_wish WHERE company_id=? AND person_id=?;");
            q.i(actor).i(person_id);
            if (!q.one(have, &e)) return from_error(e);
        }
        if (have == 0) return OpResult::error("not_found", "This person is not on your wishlist.");
        Sql del(ctx.conn(), "DELETE FROM talent_wish WHERE company_id=? AND person_id=?;");
        del.i(actor).i(person_id);
        return del.exec(&e) ? OpResult::success(person_id) : from_error(e);
    }

    bool look_after_wishes(StudioContext& ctx, std::string* error_message)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t company = ctx.state().player_company_id;
        struct Seen
        {
            std::int64_t person = 0, leaves = 0;
            std::string name;
            bool was_busy = false, busy = false, told = false, active = false;
        };
        std::vector<Seen> seen;
        {
            Sql q(conn, (std::string("SELECT p.id,p.name,w.busy,") + kBusyUntil + " IS NOT NULL,w.told_leaving,p.status='active',COALESCE(p.stops_at,0) FROM talent_wish w JOIN person p ON p.id=w.person_id WHERE w.company_id=?2 ORDER BY p.id;").c_str());
            q.i(ctx.now()).i(company);
            while (q.next())
            {
                Seen s;
                s.person = q.col_i(0);
                s.name = q.col_t(1);
                s.was_busy = q.col_i(2) != 0;
                s.busy = q.col_i(3) != 0;
                s.told = q.col_i(4) != 0;
                s.active = q.col_i(5) != 0;
                s.leaves = q.col_i(6);
                seen.push_back(std::move(s));
            }
            if (!q.ok()) return q.fail_into(error_message);
        }
        std::vector<std::string> free, leaving;
        std::int64_t first_free = 0, first_leaving = 0;
        for (const Seen& s : seen)
        {
            const bool leaves = s.active && s.leaves > ctx.now() && !s.told;
            if (s.was_busy != s.busy || leaves)
            {
                Sql u(conn, "UPDATE talent_wish SET busy=?,told_leaving=max(told_leaving,?) WHERE company_id=? AND person_id=?;");
                u.i(s.busy ? 1 : 0).i(leaves ? 1 : 0).i(company).i(s.person);
                if (!u.exec(error_message)) return false;
            }
            if (leaves)
            {
                leaving.push_back(s.name + " (" + date_text(s.leaves) + ")");
                if (first_leaving == 0) first_leaving = s.person;
            }
            else if (s.was_busy && !s.busy && s.active && (s.leaves == 0 || s.leaves > ctx.now()))
            {
                free.push_back(s.name);
                if (first_free == 0) first_free = s.person;
            }
        }
        if (!free.empty())
        {
            const bool one = free.size() == 1U;
            if (!ctx.notify_player(company, "wish.free", (one ? free.front() + " is" : num(static_cast<std::int64_t>(free.size())) + " people are") + " free again",
                                   joined(free) + (one ? " has" : " have") + " finished the last film and can take new work. You put " + (one ? "this person" : "them") +
                                       " on your wishlist: open the Wishlist page to offer a part.",
                                   "{\"person_id\":" + num(first_free) + "}", error_message))
            {
                return false;
            }
        }
        if (leaving.empty()) return true;
        return ctx.notify_player(company, "wish.leaving", leaving.size() == 1U ? "Somebody on your wishlist says goodbye" : num(static_cast<std::int64_t>(leaving.size())) + " people on your wishlist say goodbye",
                                 "From the day named on they take no new films: " + joined(leaving) + ". If you want one more film with them, make an offer before then.", "{\"person_id\":" + num(first_leaving) + "}", error_message);
    }

    // =====================================================================
    // For the pages
    // =====================================================================

    namespace
    {
        struct OpenPart
        {
            WishPart part;
            bool waits = false;   // an offer for it waits for an answer
            bool can_wait = false; // the film has not begun, so it can wait for somebody (ADR 0039)
            std::string genre, second;
            ProjectInfo film;
            FilmDates team;
            std::int64_t planned = 0;
        };

        /** Every part of the studio's films that nobody has signed for and somebody still could. */
        bool open_parts(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::vector<OpenPart>& out, std::string* e)
        {
            out.clear();
            {
                Sql q(conn,
                    "SELECT r.id,r.project_id,p.working_title,r.role_kind,COALESCE(s.name,r.character_name,''),"
                    "(SELECT count(*) FROM project_role o WHERE o.project_id=r.project_id AND o.role_kind=r.role_kind AND o.dropped_at IS NULL AND o.billing_order<=r.billing_order),"
                    "(SELECT count(*) FROM project_role o WHERE o.project_id=r.project_id AND o.role_kind=r.role_kind AND o.dropped_at IS NULL),"
                    "EXISTS(SELECT 1 FROM talent_offer o WHERE o.project_role_id=r.id AND o.status='pending'),p.stage,COALESCE(r.part_gender,''),p.genre_code,COALESCE(p.second_genre_code,'') "
                    "FROM project_role r JOIN project p ON p.id=r.project_id LEFT JOIN project_character pc ON pc.project_role_id=r.id LEFT JOIN story_character s ON s.id=pc.character_id "
                    "WHERE p.lead_company_id=? AND p.stage IN('development','preproduction','shooting') AND r.dropped_at IS NULL "
                    "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated') ORDER BY p.id DESC,r.id;");
                q.i(company_id);
                while (q.next())
                {
                    OpenPart o;
                    o.part.role_id = q.col_i(0);
                    o.part.project_id = q.col_i(1);
                    o.part.title = q.col_t(2);
                    o.part.role_kind = q.col_t(3);
                    o.part.character = q.col_t(4);
                    o.part.number = q.col_i(5);
                    o.part.of_kind = q.col_i(6);
                    o.waits = q.col_i(7) != 0;
                    parse_gender(q.col_t(9), o.part.part);
                    o.genre = q.col_t(10);
                    o.second = q.col_t(11);
                    if (role_can_be_filled(q.col_t(8), o.part.role_kind)) out.push_back(std::move(o));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            const OpenPart* before = nullptr;
            for (OpenPart& o : out)
            {
                if (before != nullptr && before->part.project_id == o.part.project_id)
                {
                    o.film = before->film;
                    o.team = before->team;
                    o.planned = before->planned;
                }
                else
                {
                    if (!load_project(conn, o.part.project_id, o.film, e) || !load_production_dates(conn, o.film, e)) return false;
                    o.planned = plan_anchor(o.film, now);
                    if (o.film.stage == "development")
                    {
                        if (!o.team.load(conn, o.film, now, e)) return false;
                        o.planned = std::max(o.planned, o.team.from(o.planned).at);
                    }
                }
                before = &o;
                o.can_wait = o.film.stage == "development";
                role_window(o.film, o.part.role_kind, o.planned, now, o.part.from, o.part.until);
            }
            return true;
        }

        /** Why this person cannot be asked for this part now; the same reasons an offer would be refused for. */
        bool problem_with(SqliteConnection& conn, std::int64_t person_id, Gender gender, bool leaves, std::int64_t now, OpenPart& o, std::string* e)
        {
            std::string& out = o.part.problem;
            out.clear();
            o.part.busy_until = o.part.later_days = 0;
            bool flag = false;
            if (leaves)
            {
                out = "Takes no new films any more";
                return true;
            }
            if (!person_on_project(conn, person_id, o.part.project_id, flag, e)) return false;
            if (flag) out = "Already part of this film";
            else if (o.part.part != Gender::Any && o.part.part != gender) out = part_problem(o.part.part, gender);
            else if (o.waits) out = "An offer for this part waits for an answer";
            if (!out.empty()) return true;
            if (o.part.role_kind == "composer")
            {
                if (!composer_is_full(conn, person_id, flag, e)) return false;
                if (flag) out = "Writes music for enough films already";
            }
            else if (role_is_exclusive(o.part.role_kind) && o.can_wait)
            {
                FilmStart with;
                if (!o.team.with(conn, person_id, o.part.role_kind, o.planned, with, o.part.busy_until, e)) return false;
                if (with.at == 0) out = "Is booked on other films for more than a year";
                else if (o.part.busy_until != 0)
                {
                    o.part.starts_at = with.at;
                    o.part.later_days = (with.at - o.planned + kMinutesPerDay - 1) / kMinutesPerDay;
                    role_window(o.film, o.part.role_kind, with.at, now, o.part.from, o.part.until);
                }
            }
            else if (role_is_exclusive(o.part.role_kind))
            {
                Sql q(conn, "SELECT max(ends_at) FROM resource_reservation WHERE person_id=? AND state='active' AND exclusive=1 AND starts_at<? AND ends_at>? AND project_id<>?;");
                q.i(person_id).i(o.part.until).i(o.part.from).i(o.part.project_id);
                if (q.next() && !q.col_null(0)) out = "Works on another film until " + date_text(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            return true;
        }

        std::set<std::string> split(const std::string& list)
        {
            const std::vector<std::string> all = split_codes(list);
            return {all.begin(), all.end()};
        }

        /** The work somebody is asked for first when nothing else is said. */
        std::string first_role(const std::string& profession) { return profession == "actor" ? "lead_actor" : profession; }

        constexpr const char* kProfessions = "(SELECT group_concat(f.profession, ',' ORDER BY f.is_primary DESC,f.profession) FROM person_profession f WHERE f.person_id=p.id)";
        constexpr const char* kGenres = "COALESCE((SELECT group_concat(s.genre_code, ',' ORDER BY s.place) FROM person_speciality s WHERE s.person_id=p.id),'')";
        constexpr const char* kSpecialities = "COALESCE((SELECT group_concat(g.name, ', ' ORDER BY s.place) FROM person_speciality s JOIN genre g ON g.code=s.genre_code WHERE s.person_id=p.id),'')";
    }

    bool wish_list(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::vector<Wish>& out, std::string* e)
    {
        out.clear();
        CompanyInfo c;
        if (!load_company(conn, company_id, c, e)) return false;
        {
            Sql q(conn, (std::string("SELECT p.id,p.name,mk.code,mk.name,") + kProfessions + ",(COALESCE(p.retired_at,?1)-p.born_at)/525949,w.fame_then,w.added_at," + kBusyUntil +
                         ",COALESCE(p.stops_at,0),p.status<>'active',(SELECT count(DISTINCT mc.movie_id) FROM movie_credit mc JOIN public_release h ON h.movie_id=mc.movie_id WHERE mc.person_id=p.id),"
                         "(SELECT CAST(round(avg(h.audience_score)) AS INTEGER) FROM movie_credit mc JOIN public_release h ON h.movie_id=mc.movie_id WHERE mc.person_id=p.id),"
                         "(SELECT count(DISTINCT mv.id) FROM movie_credit mc JOIN movie mv ON mv.id=mc.movie_id JOIN project pr ON pr.id=mv.project_id WHERE mc.person_id=p.id AND pr.lead_company_id=?2),COALESCE(p.gender,'')," + kGenres + "," + kSpecialities +
                         ",COALESCE((SELECT pe.before_minor+pe.earned_minor FROM person_earning pe WHERE pe.person_id=p.id),0) FROM talent_wish w JOIN person p ON p.id=w.person_id JOIN market mk ON mk.id=p.home_market_id WHERE w.company_id=?2 ORDER BY w.added_at DESC,p.id;").c_str());
            q.i(now).i(company_id);
            while (q.next())
            {
                Wish w;
                w.person_id = q.col_i(0);
                w.name = q.col_t(1);
                w.market_code = q.col_t(2);
                w.market_name = q.col_t(3);
                w.professions = q.col_t(4);
                w.profession = w.professions.substr(0, w.professions.find(','));
                w.age = q.col_i(5);
                w.fame_then = q.col_i(6);
                w.added_at = q.col_i(7);
                w.busy_until = q.col_i(8);
                w.leaves_at = q.col_i(9);
                w.retired = q.col_i(10) != 0;
                w.films = q.col_i(11);
                if (!q.col_null(12)) w.score = q.col_i(12);
                w.with_you = q.col_i(13);
                parse_gender(q.col_t(14), w.gender);
                w.genres = q.col_t(15);
                w.specialities = q.col_t(16);
                w.earned_minor = q.col_i(17);
                out.push_back(std::move(w));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        std::vector<OpenPart> parts;
        if (!out.empty() && !open_parts(conn, company_id, now, parts, e)) return false;
        for (Wish& w : out)
        {
            if (!person_popularity(conn, w.person_id, c.home_market_id, w.fame)) return fail(e, conn.last_error());
            if (w.retired) continue;
            if (!talent_quote(conn, w.person_id, company_id, first_role(w.profession), w.asks_minor, e)) return false;
            const std::set<std::string> can = split(w.professions);
            for (OpenPart& o : parts)
            {
                if (can.count(role_profession(o.part.role_kind)) == 0U) continue;
                if (!problem_with(conn, w.person_id, w.gender, w.leaves_at != 0 && w.leaves_at <= now, now, o, e)) return false;
                if (o.part.problem.empty()) ++w.parts;
            }
        }
        return true;
    }

    bool wish_parts(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t person_id, std::vector<WishPart>& out, std::string* e)
    {
        out.clear();
        std::string professions, genres;
        Gender gender = Gender::Any;
        bool leaves = false;
        {
            Sql q(conn, (std::string("SELECT ") + kProfessions + ",p.status<>'active' OR COALESCE(p.stops_at<=?1,0),COALESCE(p.gender,'')," + kGenres + " FROM person p WHERE p.id=?2;").c_str());
            q.i(now).i(person_id);
            if (q.next())
            {
                professions = q.col_t(0);
                leaves = q.col_i(1) != 0;
                parse_gender(q.col_t(2), gender);
                genres = q.col_t(3);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (professions.empty()) return fail(e, "Person not found.");
        const std::set<std::string> can = split(professions);
        std::vector<OpenPart> parts;
        if (!open_parts(conn, company_id, now, parts, e)) return false;
        for (OpenPart& o : parts)
        {
            if (can.count(role_profession(o.part.role_kind)) == 0U) continue;
            if (!problem_with(conn, person_id, gender, leaves, now, o, e) || !talent_quote(conn, person_id, company_id, o.part.role_kind, o.part.asks_minor, e)) return false;
            o.part.home_bp = at_home_bp(split_codes(genres), o.genre, o.second);
            out.push_back(std::move(o.part));
        }
        // What can be offered now comes first.
        std::stable_partition(out.begin(), out.end(), [](const WishPart& p) { return p.problem.empty(); });
        return true;
    }
}
