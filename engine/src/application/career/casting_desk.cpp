#include "casting_desk.h"

#include "film_dates.h"

#include "crew.h"
#include "film_facts.h"
#include "film_plan.h"
#include "film_shares.h"
#include "long_term.h"
#include "people_traits.h"
#include "studio_rules.h"

#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    namespace
    {
        struct OrderName
        {
            CastingOrder order;
            const char* code;
        };
        constexpr std::array<OrderName, 5> kOrders{{{CastingOrder::BestFit, "fit"}, {CastingOrder::MostFamous, "famous"}, {CastingOrder::LowestFee, "cheap"}, {CastingOrder::KnowsTheKind, "kind"}, {CastingOrder::TopEarner, "earned"}}};

        constexpr std::int64_t kAmbitionReach = 500; // what the hidden ambition can add or take
    }

    const char* casting_order_code(CastingOrder order) noexcept
    {
        for (const OrderName& o : kOrders)
        {
            if (o.order == order) return o.code;
        }
        return "fit";
    }

    bool parse_casting_order(const std::string& code, CastingOrder& out) noexcept
    {
        for (const OrderName& o : kOrders)
        {
            if (code == o.code)
            {
                out = o.order;
                return true;
            }
        }
        return false;
    }

    std::int64_t chance_of_yes_bp(std::int64_t offered_bp, std::int64_t reputation) noexcept
    {
        // The sum of two unknowns, one three times as wide as the other: straight in the middle, rounded at the ends.
        const std::int64_t middle = std::min(offered_bp, kOfferRatioCapBp) - 10'000 + (reputation - 5'000) / 5 + kOfferWillingness;
        const std::int64_t wide = kOfferNoise, narrow = kAmbitionReach;
        const std::int64_t at = clamp_i64(middle, -(wide + narrow), wide + narrow);
        if (at <= -(wide - narrow)) return (at + wide + narrow) * (at + wide + narrow) * 10'000 / (8 * wide * narrow);
        if (at >= wide - narrow) return 10'000 - (wide + narrow - at) * (wide + narrow - at) * 10'000 / (8 * wide * narrow);
        return 5'000 + at * 10'000 / (2 * wide);
    }

    namespace
    {
        /** Public facts about one person, for a part in a film. */
        bool look_at(SqliteConnection& conn, std::int64_t company_id, const std::string& role_kind, const ProjectInfo& p, Candidate& c, std::string* e)
        {
            if (!talent_quote(conn, c.person_id, company_id, role_kind, c.asks_minor, e)) return false;
            Sql q(conn,
                "SELECT count(DISTINCT mc.movie_id),round(avg(h.audience_score)),"
                "count(DISTINCT CASE WHEN mv.genre_code IN(?1,?2) OR mv.second_genre_code IN(?1,?2) THEN mc.movie_id END),"
                "round(avg(CASE WHEN mv.genre_code IN(?1,?2) OR mv.second_genre_code IN(?1,?2) THEN h.audience_score END)),"
                "(SELECT count(DISTINCT own.movie_id) FROM movie_credit own JOIN movie om ON om.id=own.movie_id JOIN project pr ON pr.id=om.project_id WHERE own.person_id=?4 AND pr.lead_company_id=?3) "
                "FROM movie_credit mc JOIN public_release h ON h.movie_id=mc.movie_id JOIN movie mv ON mv.id=mc.movie_id WHERE mc.person_id=?4;");
            q.t(p.genre).t(p.second_genre).i(company_id).i(c.person_id);
            if (q.next())
            {
                c.films = q.col_i(0);
                if (!q.col_null(1)) c.score = q.col_i(1);
                c.kind_films = q.col_i(2);
                if (!q.col_null(3)) c.kind_score = q.col_i(3);
                c.with_you = q.col_i(4);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** Who suits the film: known, liked, at home in this kind of film, and not far too expensive for it. */
        std::int64_t fit_of(const Candidate& c, std::int64_t making)
        {
            const std::int64_t liked = c.score < 0 ? 4'000 : c.score * 100;
            const std::int64_t kind = c.kind_films == 0 ? 1'500 : clamp_i64((c.kind_score < 0 ? 5'000 : c.kind_score * 100) * 70 / 100 + std::min<std::int64_t>(c.kind_films, 5) * 600, 0, 10'000);
            std::int64_t fit = (c.fame * 40 + liked * 35 + kind * 25) / 100;
            const std::int64_t of_making = c.asks_minor / std::max<std::int64_t>(1, making / 10'000); // bp
            if (of_making > 4'000) fit -= std::min<std::int64_t>(6'000, (of_making - 4'000) / 2);
            fit += kNpcAtHomeMerit * c.home_bp / 10'000;
            if (c.returning) fit += 3'000;
            fit -= std::min(kWaitMostMerit, c.later_days * kWaitMeritPerDay);
            return clamp_i64(fit, 0, 10'000);
        }
    }

    bool casting_desk(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, const CastingSearch& search, CastingDesk& out, std::string* e)
    {
        out = {};
        std::int64_t performer = 0;
        bool series = false; // only a film that goes on from an earlier one makes somebody ask for a share
        {
            Sql q(conn,
                "SELECT r.project_id,r.role_kind,COALESCE(s.name,r.character_name,''),COALESCE((SELECT a.person_id FROM character_appearance a JOIN movie m ON m.id=a.movie_id "
                "WHERE a.character_id=pc.character_id ORDER BY m.created_at DESC,m.id DESC LIMIT 1),0),COALESCE(r.part_gender,'') FROM project_role r JOIN project p ON p.id=r.project_id "
                "LEFT JOIN project_character pc ON pc.project_role_id=r.id LEFT JOIN story_character s ON s.id=pc.character_id "
                "WHERE r.id=? AND p.lead_company_id=? AND r.dropped_at IS NULL;");
            q.i(search.role_id).i(company_id);
            if (q.next())
            {
                out.project_id = q.col_i(0);
                out.role_kind = q.col_t(1);
                out.character = q.col_t(2);
                performer = q.col_i(3);
                parse_gender(q.col_t(4), out.part);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (out.project_id == 0) return fail(e, "Your studio has no such part.");
        out.role_id = search.role_id;
        CompanyInfo c;
        ProjectInfo p;
        if (!follows_a_film(conn, out.project_id, series, e) || !load_company(conn, company_id, c, e) || !load_project(conn, out.project_id, p, e) || !load_production_dates(conn, p, e) ||
            !pc::available_cash(conn, company_id, c.currency, out.available_minor, e)) return false;
        out.making_minor = p.production_budget;
        if ((out.role_kind == "lead_actor" || out.role_kind == "supporting_actor") && !cost_worth(conn, company_id, kAuditionTickets, out.audition_minor, e)) return false;
        // A film that has not begun can wait for somebody; one that is being made cannot (ADR 0039).
        FilmDates team;
        std::int64_t planned = plan_anchor(p, now);
        const bool can_wait = p.stage == "development" && role_is_exclusive(out.role_kind);
        if (p.stage == "development")
        {
            if (!team.load(conn, p, now, e)) return false;
            out.starts_at = planned = std::max(planned, team.from(planned).at);
        }
        role_window(p, out.role_kind, planned, now, out.from, out.until);
        for (std::size_t i = 0; i < out.chances.size(); ++i) out.chances[i] = chance_of_yes_bp((kOfferFromPct + static_cast<std::int64_t>(i) * kOfferStepPct) * 100, c.reputation);
        {
            bool flag = false;
            if (!role_can_be_filled(p.stage, out.role_kind)) out.problem = "It is too late to fill this part.";
            if (!role_is_filled(conn, out.role_id, flag, e)) return false;
            if (flag) out.problem = "Somebody has signed for this part.";
            if (!role_has_pending_offer(conn, out.role_id, flag, e)) return false;
            if (flag) out.problem = "An offer for this part waits for an answer.";
        }

        const bool dates = role_is_exclusive(out.role_kind);
        const std::string profession = role_profession(out.role_kind);
        const std::int64_t count = clamp_i64(search.count, 1, kCastingMost);
        const std::string fame = "COALESCE((SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=" + num(c.home_market_id) + " ORDER BY pp.at_minute DESC LIMIT 1),0)";
        const std::string busy = "(SELECT max(x.ends_at) FROM resource_reservation x WHERE x.person_id=p.id AND x.state='active' AND x.exclusive=1 AND x.starts_at<?1 AND x.ends_at>?2 AND x.project_id<>?3)";
        const std::string age = "(?4-p.born_at)/525949";
        const std::string earned = "COALESCE((SELECT pe.before_minor+pe.earned_minor FROM person_earning pe WHERE pe.person_id=p.id),0)";
        std::string sql = "SELECT p.id,p.name,mk.code,mk.name," + age + "," + fame + " AS fame," + (dates ? busy : std::string("NULL")) + ",COALESCE(p.stops_at<=?4,0),"
                          "EXISTS(SELECT 1 FROM talent_contract k WHERE k.person_id=p.id AND k.project_id=?3 AND k.status<>'terminated')"
                          " OR EXISTS(SELECT 1 FROM talent_offer o JOIN project_role r ON r.id=o.project_role_id WHERE o.person_id=p.id AND r.project_id=?3 AND o.status='pending'),"
                          "EXISTS(SELECT 1 FROM talent_wish w WHERE w.company_id=?9 AND w.person_id=p.id),COALESCE(p.gender,''),"
                          "COALESCE((SELECT group_concat(s.genre_code, ',' ORDER BY s.place) FROM person_speciality s WHERE s.person_id=p.id),''),COALESCE((SELECT group_concat(g.name, ', ' ORDER BY s.place) FROM person_speciality s JOIN genre g ON g.code=s.genre_code WHERE s.person_id=p.id),'')," + earned + " AS earned"
                          " FROM person p JOIN market mk ON mk.id=p.home_market_id WHERE p.status='active' AND EXISTS(SELECT 1 FROM person_profession f WHERE f.person_id=p.id AND f.profession=?5)";
        if (!search.name.empty()) sql += " AND p.name LIKE '%'||replace(replace(replace(?6,'\\','\\\\'),'%','\\%'),'_','\\_')||'%' ESCAPE '\\'";
        else sql += " AND ?6=''";
        if (search.market_id > 0) sql += " AND p.home_market_id=" + num(search.market_id);
        // Whoever cannot play the part is not in the list, unless they were looked for by name or are on the wishlist: then it says why.
        const bool named = !search.name.empty() || search.only_wished;
        const Gender only = search.gender != Gender::Any ? search.gender : (named ? Gender::Any : out.part);
        if (only != Gender::Any) sql += std::string(" AND p.gender='") + gender_code(only) + "'";
        if (search.only_at_home) sql += " AND EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=p.id AND s.genre_code IN(?7,?8))";
        if (search.from_age > 0) sql += " AND " + age + ">=" + num(search.from_age);
        if (search.to_age > 0) sql += " AND " + age + "<=" + num(search.to_age);
        if (search.least_earned_minor > 0) sql += " AND " + earned + ">=" + num(search.least_earned_minor);
        if (search.most_earned_minor > 0) sql += " AND " + earned + "<" + num(search.most_earned_minor);
        if (search.only_wished) sql += " AND EXISTS(SELECT 1 FROM talent_wish w WHERE w.company_id=?9 AND w.person_id=p.id)";
        if (search.order == CastingOrder::KnowsTheKind)
        {
            sql += " ORDER BY (SELECT sum(CASE s.genre_code WHEN ?7 THEN 2 WHEN ?8 THEN 1 ELSE 0 END) FROM person_speciality s WHERE s.person_id=p.id) DESC,(SELECT count(DISTINCT mc.movie_id) FROM movie_credit mc JOIN movie mv ON mv.id=mc.movie_id JOIN public_release h ON h.movie_id=mv.id WHERE mc.person_id=p.id AND (mv.genre_code IN(?7,?8) OR mv.second_genre_code IN(?7,?8))) DESC,"
                   "fame DESC,p.id;";
        }
        else if (search.order == CastingOrder::TopEarner) sql += " AND ?7<>?8 ORDER BY earned DESC,fame DESC,p.id;";
        else sql += std::string(" AND ?7<>?8 ORDER BY fame ") + (search.order == CastingOrder::LowestFee ? "ASC" : "DESC") + ",p.id;";

        std::vector<Candidate> found;
        Sql q(conn, sql.c_str());
        q.i(out.until).i(out.from).i(p.id).i(now).t(profession).t(search.name).t(p.genre).t(p.second_genre.empty() ? "-" : p.second_genre).i(company_id);
        const std::int64_t looks = search.order == CastingOrder::BestFit ? std::max(kCastingLooksAt, count + 1) : count + 1 + (search.order == CastingOrder::LowestFee ? 20 : 0);
        bool performer_seen = performer == 0;
        while (q.next())
        {
            const bool returning = performer != 0 && q.col_i(0) == performer;
            if (static_cast<std::int64_t>(found.size()) >= looks && !(returning && !performer_seen))
            {
                if (performer_seen) break;
                continue; // whoever played the character last time is always worth a look
            }
            Candidate who;
            who.person_id = q.col_i(0);
            who.name = q.col_t(1);
            who.market_code = q.col_t(2);
            who.market_name = q.col_t(3);
            who.age = q.col_i(4);
            who.fame = q.col_i(5);
            who.returning = returning;
            who.wished = q.col_i(9) != 0;
            parse_gender(q.col_t(10), who.gender);
            who.home_bp = at_home_bp(split_codes(q.col_t(11)), p.genre, p.second_genre);
            who.specialities = q.col_t(12);
            who.earned_minor = q.col_i(13);
            if (returning) performer_seen = true;
            if (q.col_i(8) != 0) who.problem = "Already part of this film";
            else if (out.part != Gender::Any && who.gender != out.part) who.problem = part_problem(out.part, who.gender);
            else if (q.col_i(7) != 0) who.problem = "Takes no new films any more";
            else if (!q.col_null(6) && !can_wait) who.problem = "Works on another film until " + date_text(q.col_i(6));
            else if (!q.col_null(6))
            {
                FilmStart with;
                if (!team.with(conn, who.person_id, out.role_kind, planned, with, who.busy_until, e)) return false;
                who.starts_at = with.at;
                who.later_days = with.at == 0 ? 0 : (with.at - planned + kMinutesPerDay - 1) / kMinutesPerDay;
                if (with.at == 0) who.problem = "Is booked on other films for more than a year";
            }
            const bool all = search.only_wished || !search.name.empty() || returning;
            if (search.only_free && who.busy_until != 0 && !all) continue;
            if (!who.problem.empty() && !all) continue;
            if (who.problem.empty() && out.role_kind == "composer")
            {
                bool full = false;
                if (!composer_is_full(conn, who.person_id, full, e)) return false;
                if (full) who.problem = "Writes music for enough films already";
                if (full && !all) continue;
            }
            if (!look_at(conn, company_id, out.role_kind, p, who, e)) return false;
            if (search.most_fee_minor > 0 && who.asks_minor > search.most_fee_minor && search.name.empty()) continue;
            std::int64_t known = 0;
            if (series && shares_for_role(out.role_kind))
            {
                if (!share_fame(conn, who.person_id, company_id, known, e)) return false;
                who.share_likely = known >= kShareFame;
            }
            who.fit = fit_of(who, out.making_minor);
            found.push_back(std::move(who));
        }
        if (!q.ok()) return q.fail_into(e);
        const auto by = [&](auto key, bool up) {
            std::stable_sort(found.begin(), found.end(), [&](const Candidate& a, const Candidate& b) { return up ? key(a) < key(b) : key(b) < key(a); });
        };
        if (search.order == CastingOrder::BestFit) by([](const Candidate& x) { return x.fit; }, false);
        else if (search.order == CastingOrder::LowestFee) by([](const Candidate& x) { return x.asks_minor; }, true);
        // People who can be asked come first.
        std::stable_partition(found.begin(), found.end(), [](const Candidate& x) { return x.problem.empty() || x.returning; });
        out.more = static_cast<std::int64_t>(found.size()) > count;
        if (out.more) found.resize(static_cast<std::size_t>(count));
        out.people = std::move(found);
        return true;
    }
}
