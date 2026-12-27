#include "people_traits.h"

#include "crew.h"
#include "film_facts.h"
#include "film_plan.h"

#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_repository.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <map>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    std::int64_t at_home_bp(const std::vector<std::string>& specialities, const std::string& genre, const std::string& second) noexcept
    {
        const auto knows = [&](const std::string& code) { return std::find(specialities.begin(), specialities.end(), code) != specialities.end(); };
        if (second.empty()) return knows(genre) ? 10'000 : 0;
        const bool first_known = knows(genre), second_known = knows(second);
        return first_known && second_known ? 10'000 : (first_known ? 6'667 : (second_known ? 3'333 : 0));
    }

    std::int64_t craft_in_film(std::int64_t craft, std::int64_t home_bp) noexcept
    {
        return clampv(craft - kElsewhereCraft + (kAtHomeCraft + kElsewhereCraft) * home_bp / 10'000, 0, 10'000);
    }

    std::vector<std::string> split_codes(const std::string& list)
    {
        std::vector<std::string> out;
        for (std::size_t from = 0; from < list.size();)
        {
            const std::size_t to = std::min(list.find(',', from), list.size());
            if (to > from) out.push_back(list.substr(from, to - from));
            from = to + 1;
        }
        return out;
    }

    bool load_specialities(SqliteConnection& conn, std::int64_t person_id, std::vector<std::string>& out, std::string* e)
    {
        out.clear();
        Sql q(conn, "SELECT genre_code FROM person_speciality WHERE person_id=? ORDER BY place;");
        q.i(person_id);
        while (q.next()) out.push_back(q.col_t(0));
        return q.ok() ? true : q.fail_into(e);
    }

    bool fit_craft_to_film(SqliteConnection& conn, std::int64_t person_id, const std::string& genre, const std::string& second, std::int64_t& craft, std::string* e)
    {
        std::vector<std::string> known;
        if (!load_specialities(conn, person_id, known, e)) return false;
        craft = craft_in_film(craft, at_home_bp(known, genre, second));
        return true;
    }

    Gender gender_of(std::uint32_t seed, std::int64_t person_id, const std::string& name, std::uint32_t style)
    {
        const Gender g = name_gender(name, style);
        if (g != Gender::Any) return g;
        return (core::hash::derive_seed32(seed, "t7.gender", static_cast<std::uint64_t>(person_id)) >> 9U) % 2U == 0U ? Gender::Female : Gender::Male;
    }

    namespace
    {
        struct Seen
        {
            std::int64_t films = 0;
            std::int64_t points = 0;
        };
        using Career = std::map<std::string, Seen>; // by genre

        /** Films a genre has been made of: the first genre of a film counts twice as much as the second, and a film people liked more than one they did not. */
        void add_film_to(Career& career, const std::string& genre, const std::string& second, std::int64_t score)
        {
            for (const auto& [code, weight] : {std::pair<const std::string&, std::int64_t>(genre, 2), std::pair<const std::string&, std::int64_t>(second, 1)})
            {
                if (code.empty()) continue;
                Seen& s = career[code];
                ++s.films;
                s.points += weight * (30 + score);
            }
        }

        /** What somebody is at home in: what they made most and best, or something people often make films of. */
        std::vector<std::string> choose(core::random::RandomEngine& rng, const Career& career, bool actor)
        {
            std::vector<const GenreInfo*> known;
            for (const GenreInfo& g : genre_catalogue()) if (career.count(g.code) > 0U) known.push_back(&g);
            std::stable_sort(known.begin(), known.end(), [&](const GenreInfo* a, const GenreInfo* b) { return career.at(a->code).points > career.at(b->code).points; });
            const auto draw = [&](const std::string& without)
            {
                std::int64_t total = 0;
                const auto counts = [&](const GenreInfo& g) { return g.code != without && !(actor && std::string(g.code) == "documentary"); };
                for (const GenreInfo& g : genre_catalogue()) if (counts(g)) total += g.weight;
                std::int64_t roll = uniform_i64(rng, 0, total - 1);
                for (const GenreInfo& g : genre_catalogue())
                {
                    if (!counts(g)) continue;
                    if (roll < g.weight) return std::string(g.code);
                    roll -= g.weight;
                }
                return std::string("drama");
            };
            // Every dice is thrown for everybody, so what one person learned moves nobody else's.
            const std::string any = draw("");
            const bool two = uniform_i64(rng, 0, 99) < kSecondSpecialityPct;
            const std::int64_t next = uniform_i64(rng, 0, 9'999);
            std::vector<std::string> out{known.empty() ? any : std::string(known.front()->code)};
            if (!two) return out;
            if (known.size() > 1U && career.at(known[1]->code).films >= 2) out.emplace_back(known[1]->code);
            else
            {
                std::vector<std::string> near = goes_well_with(out.front());
                if (actor) near.erase(std::remove(near.begin(), near.end(), "documentary"), near.end());
                out.push_back(near.empty() ? draw(out.front()) : near[static_cast<std::size_t>(next) % near.size()]);
            }
            return out;
        }

        struct Who
        {
            std::int64_t id = 0, market = 0, since = 0;
            std::string name;
            bool actor = false, no_gender = false, no_speciality = false;
        };

        bool settle(SqliteConnection& conn, std::uint32_t seed, const Who& who, std::uint32_t style, const Career& career, std::string* e)
        {
            if (who.no_gender)
            {
                Sql u(conn, "UPDATE person SET gender=? WHERE id=?;");
                u.t(gender_code(gender_of(seed, who.id, who.name, style))).i(who.id);
                if (!u.exec(e)) return false;
            }
            if (!who.no_speciality) return true;
            core::random::RandomEngine rng(core::hash::derive_seed32(seed, "t7.people", static_cast<std::uint64_t>(who.id)));
            std::int64_t place = 0;
            for (const std::string& code : choose(rng, career, who.actor))
            {
                Sql ins(conn, "INSERT INTO person_speciality(person_id,genre_code,place,since) VALUES(?,?,?,?);");
                ins.i(who.id).t(code).i(++place).i(who.since);
                if (!ins.exec(e)) return false;
            }
            return true;
        }

        constexpr const char* kWho = "SELECT p.id,p.home_market_id,p.name,EXISTS(SELECT 1 FROM person_profession f WHERE f.person_id=p.id AND f.profession='actor' AND f.is_primary=1),p.gender IS NULL,"
                                     "NOT EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=p.id),COALESCE(p.debut_at,?1) FROM person p ";

        Who read_who(Sql& q)
        {
            Who w;
            w.id = q.col_i(0);
            w.market = q.col_i(1);
            w.name = q.col_t(2);
            w.actor = q.col_i(3) != 0;
            w.no_gender = q.col_i(4) != 0;
            w.no_speciality = q.col_i(5) != 0;
            w.since = q.col_i(6);
            return w;
        }
    }

    bool give_traits(SqliteConnection& conn, std::uint32_t seed, std::int64_t person_id, std::int64_t now, std::string* e)
    {
        Who who;
        {
            Sql q(conn, (std::string(kWho) + "WHERE p.id=?2;").c_str());
            q.i(now).i(person_id);
            if (q.next()) who = read_who(q);
            if (!q.ok()) return q.fail_into(e);
        }
        return who.id == 0 ? fail(e, "Person not found.") : settle(conn, seed, who, name_style_of_market(conn, who.market), Career{}, e);
    }

    bool learn_from_film(SqliteConnection& conn, std::int64_t movie_id, std::int64_t now, std::int64_t wishlist_of, std::vector<Learned>& out, std::string* e)
    {
        out.clear();
        struct Lesson
        {
            std::int64_t person = 0, place = 0;
            std::string genre;
        };
        std::vector<Lesson> lessons;
        {
            // The first genre of the film comes first, so it wins when somebody has room for one more.
            Sql q(conn,
                "WITH kind(code,ord) AS (SELECT genre_code,1 FROM movie WHERE id=?1 UNION ALL SELECT second_genre_code,2 FROM movie WHERE id=?1 AND second_genre_code IS NOT NULL),"
                "team(id) AS (SELECT DISTINCT person_id FROM movie_credit WHERE movie_id=?1) "
                "SELECT t.id,k.code,p.name,g.name,(SELECT count(*) FROM person_speciality s WHERE s.person_id=t.id),"
                "EXISTS(SELECT 1 FROM talent_wish w WHERE w.company_id=?2 AND w.person_id=t.id) "
                "FROM team t CROSS JOIN kind k JOIN person p ON p.id=t.id JOIN genre g ON g.code=k.code "
                "WHERE NOT EXISTS(SELECT 1 FROM person_speciality s WHERE s.person_id=t.id AND s.genre_code=k.code) "
                "AND (SELECT count(*)>=?3 AND avg(score)>=?4 FROM (SELECT max(h.audience_score) AS score FROM movie_credit c JOIN movie m ON m.id=c.movie_id JOIN public_release h ON h.movie_id=m.id "
                "WHERE c.person_id=t.id AND k.code IN(m.genre_code,m.second_genre_code) GROUP BY m.id)) ORDER BY t.id,k.ord;");
            q.i(movie_id).i(wishlist_of).i(kLearnFilms).i(kLearnScore);
            while (q.next())
            {
                Lesson l{q.col_i(0), q.col_i(4) + 1, q.col_t(1)};
                if (!lessons.empty() && lessons.back().person == l.person) l.place = lessons.back().place + 1;
                if (l.place > kMostSpecialities) continue;
                out.push_back(Learned{l.person, q.col_t(2), q.col_t(3), q.col_i(5) != 0});
                lessons.push_back(std::move(l));
            }
            if (!q.ok()) return q.fail_into(e);
        }
        for (const Lesson& l : lessons)
        {
            Sql ins(conn, "INSERT INTO person_speciality(person_id,genre_code,place,since) VALUES(?,?,?,?);");
            ins.i(l.person).t(l.genre).i(l.place).i(now);
            if (!ins.exec(e)) return false;
        }
        return true;
    }

    // =====================================================================
    // Parts
    // =====================================================================

    std::string part_problem(Gender part, Gender person)
    {
        if (part == Gender::Any || part == person) return {};
        return part == Gender::Female ? "This part is written for a woman" : "This part is written for a man";
    }

    bool part_problem(SqliteConnection& conn, std::int64_t role_id, std::int64_t person_id, std::string& out, std::string* e)
    {
        out.clear();
        Sql q(conn, "SELECT COALESCE(r.part_gender,''),COALESCE(p.gender,'') FROM project_role r JOIN person p ON p.id=?2 WHERE r.id=?1;");
        q.i(role_id).i(person_id);
        if (q.next())
        {
            Gender part = Gender::Any, person = Gender::Any;
            parse_gender(q.col_t(0), part);
            parse_gender(q.col_t(1), person);
            out = part_problem(part, person);
        }
        return q.ok() ? true : q.fail_into(e);
    }

    OpResult op_set_part_gender(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, const std::string& code)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e, kind;
        std::int64_t project_id = 0;
        {
            Sql q(conn, "SELECT project_id,role_kind FROM project_role WHERE id=? AND dropped_at IS NULL;");
            q.i(role_id);
            if (q.next())
            {
                project_id = q.col_i(0);
                kind = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (project_id == 0) return OpResult::error("not_found", "This part does not exist.");
        CompanyInfo c;
        ProjectInfo p;
        if (!load_company(conn, actor, c, &e) || !load_project(conn, project_id, p, &e)) return from_error(e);
        if (c.id == 0 || !c.is_studio || !c.active || p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        if (kind != "lead_actor" && kind != "supporting_actor") return OpResult::error("invalid_command", "Only parts in front of the camera are written for a woman or a man.");
        if (p.stage != "development") return OpResult::error("invalid_stage", "Who plays what is settled once the film has the green light.");
        Gender g = Gender::Any;
        if (!parse_gender(code, g)) return OpResult::error("invalid_command", "A part is for a woman, for a man, or for anybody.");
        bool flag = false;
        if (!role_is_filled(conn, role_id, flag, &e)) return from_error(e);
        if (flag) return OpResult::error("invalid_stage", "Somebody has signed for this part.");
        if (!role_has_pending_offer(conn, role_id, flag, &e)) return from_error(e);
        if (flag) return OpResult::error("invalid_stage", "Withdraw the offer for this part first.");
        {
            // In a series somebody has already been this character.
            std::int64_t character = 0, played = 0;
            std::string name, was;
            Sql q(conn,
                "SELECT s.id,s.name,COALESCE(s.gender,''),EXISTS(SELECT 1 FROM character_appearance a WHERE a.character_id=s.id) FROM project_character pc JOIN story_character s ON s.id=pc.character_id WHERE pc.project_role_id=?;");
            q.i(role_id);
            if (q.next())
            {
                character = q.col_i(0);
                name = q.col_t(1);
                was = q.col_t(2);
                played = q.col_i(3);
            }
            if (!q.ok()) return from_error(q.error());
            if (character != 0 && played != 0 && !was.empty() && was != gender_code(g))
            {
                return OpResult::error("invalid_command", name + (was == "female" ? " is a woman in this series." : " is a man in this series."));
            }
            if (character != 0 && played == 0)
            {
                Sql u(conn, "UPDATE story_character SET gender=NULLIF(?,'') WHERE id=?;");
                u.t(gender_code(g)).i(character);
                if (!u.exec(&e)) return from_error(e);
            }
        }
        Sql u(conn, "UPDATE project_role SET part_gender=NULLIF(?,'') WHERE id=?;");
        u.t(gender_code(g)).i(role_id);
        return u.exec(&e) ? OpResult::success(role_id) : from_error(e);
    }

    bool character_problem(SqliteConnection& conn, std::int64_t role_id, std::int64_t character_id, std::string& out, std::string* e)
    {
        out.clear();
        Sql q(conn,
            "SELECT s.name,s.gender,p.name FROM story_character s JOIN project_role r ON r.id=?1 JOIN person p ON p.id=COALESCE((SELECT k.person_id FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated' LIMIT 1),"
            "(SELECT o.person_id FROM talent_offer o WHERE o.project_role_id=r.id AND o.status='pending' LIMIT 1)) WHERE s.id=?2 AND s.gender IS NOT NULL AND s.gender<>p.gender;");
        q.i(role_id).i(character_id);
        if (q.next()) out = q.col_t(0) + (q.col_t(1) == "female" ? " is a woman" : " is a man") + " in this series, and this part is " + q.col_t(2) + "'s.";
        return q.ok() ? true : q.fail_into(e);
    }

    bool parts_follow_characters(SqliteConnection& conn, std::int64_t project_id, std::int64_t role_id, std::string* e)
    {
        Sql parts(conn,
            "UPDATE project_role SET part_gender=(SELECT s.gender FROM project_character pc JOIN story_character s ON s.id=pc.character_id WHERE pc.project_role_id=project_role.id) "
            "WHERE project_id=?1 AND (?2=0 OR id=?2) AND EXISTS(SELECT 1 FROM project_character pc JOIN story_character s ON s.id=pc.character_id WHERE pc.project_role_id=project_role.id "
            "AND (s.gender IS NOT NULL OR EXISTS(SELECT 1 FROM character_appearance a WHERE a.character_id=s.id))) " // both women and men have been this character: anybody can
            "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=project_role.id AND k.status<>'terminated') "
            "AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.project_role_id=project_role.id AND o.status='pending');");
        parts.i(project_id).i(role_id);
        if (!parts.exec(e)) return false;
        Sql characters(conn,
            "UPDATE story_character SET gender=(SELECT r.part_gender FROM project_character pc JOIN project_role r ON r.id=pc.project_role_id WHERE pc.character_id=story_character.id AND pc.project_id=?1) "
            "WHERE gender IS NULL AND NOT EXISTS(SELECT 1 FROM character_appearance a WHERE a.character_id=story_character.id) AND id IN(SELECT pc.character_id FROM project_character pc JOIN project_role r ON r.id=pc.project_role_id WHERE pc.project_id=?1 AND (?2=0 OR r.id=?2) AND r.part_gender IS NOT NULL);");
        characters.i(project_id).i(role_id);
        return characters.exec(e);
    }

    bool rewrite_rival_part(StudioContext& ctx, std::int64_t role_id, std::int64_t home_market_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        std::string was;
        std::int64_t series = 0;
        {
            Sql q(conn, "SELECT COALESCE(part_gender,''),EXISTS(SELECT 1 FROM project_character pc WHERE pc.project_role_id=project_role.id) FROM project_role WHERE id=?;");
            q.i(role_id);
            if (q.next())
            {
                was = q.col_t(0);
                series = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        Gender g = Gender::Any;
        if (!parse_gender(was, g) || g == Gender::Any) return true;
        if (series != 0)
        {
            Sql u(conn, "UPDATE project_role SET part_gender=NULL WHERE id=?;");
            u.i(role_id);
            return u.exec(e);
        }
        const Gender now = g == Gender::Female ? Gender::Male : Gender::Female;
        const std::vector<CharacterIdea> ideas = character_ideas(core::hash::derive_seed32(ctx.state().seed, "t7.rewrite", static_cast<std::uint64_t>(role_id)), name_style_of_market(conn, home_market_id), 1, now);
        if (ideas.empty()) return true;
        Sql u(conn, "UPDATE project_role SET part_gender=?,character_name=? WHERE id=?;");
        u.t(gender_code(now)).t(ideas.front().name).i(role_id);
        return u.exec(e);
    }

    // =====================================================================
    // Setup
    // =====================================================================

    bool ensure_people_traits(SqliteConnection& conn, std::string* error_message)
    {
        std::int64_t have = 0;
        std::string e;
        {
            Sql q(conn, "SELECT count(*) FROM rule_version WHERE id=?;");
            q.i(kRulePeople);
            if (!q.one(have, error_message)) return false;
        }
        if (have > 0) return true;
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        const auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "People setup failed: " + why);
        };
        const std::string config = "{\"gender\":\"first name, else a dice of the career; changes nothing but who a part is for\",\"specialities\":{\"most\":" + num(kMostSpecialities) + ",\"second_pct\":" + num(kSecondSpecialityPct) +
                                   ",\"learn\":[" + num(kLearnFilms) + "," + num(kLearnScore) + "]},\"craft\":{\"at_home\":" + num(kAtHomeCraft) + ",\"elsewhere\":" + num(-kElsewhereCraft) +
                                   "},\"rivals\":{\"merit\":" + num(kNpcAtHomeMerit) + "}}";
        {
            Sql ins(conn, "INSERT INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(kRulePeople).t("people").t(kPeopleVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
            if (!ins.exec(&e)) return abort(e);
        }
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);
        std::map<std::int64_t, Career> careers;
        {
            Sql q(conn,
                "SELECT mc.person_id,mv.genre_code,COALESCE(mv.second_genre_code,''),max(h.audience_score) FROM movie_credit mc JOIN public_release h ON h.movie_id=mc.movie_id JOIN movie mv ON mv.id=mc.movie_id "
                "GROUP BY mc.person_id,mc.movie_id;");
            while (q.next()) add_film_to(careers[q.col_i(0)], q.col_t(1), q.col_t(2), q.col_i(3));
            if (!q.ok()) return abort(q.error());
        }
        std::vector<Who> people;
        {
            Sql q(conn, (std::string(kWho) + "ORDER BY p.id;").c_str());
            q.i(state.current_minute);
            while (q.next()) people.push_back(read_who(q));
            if (!q.ok()) return abort(q.error());
        }
        std::map<std::int64_t, std::uint32_t> styles;
        for (const Who& who : people)
        {
            const auto at = styles.find(who.market);
            const std::uint32_t style = at != styles.end() ? at->second : styles.emplace(who.market, name_style_of_market(conn, who.market)).first->second;
            if (!settle(conn, state.seed, who, style, careers[who.id], &e)) return abort(e);
        }
        // Characters are whoever played them. Where that was both women and men, anybody can.
        if (!conn.execute("UPDATE story_character SET gender=(SELECT CASE WHEN min(p.gender)=max(p.gender) THEN min(p.gender) END FROM character_appearance a JOIN person p ON p.id=a.person_id WHERE a.character_id=story_character.id) WHERE gender IS NULL;"))
        {
            return abort(conn.last_error());
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
