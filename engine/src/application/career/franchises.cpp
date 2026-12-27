#include "franchises.h"

#include "cast_size.h"
#include "film_facts.h"
#include "film_plan.h"
#include "franchise_phases.h"
#include "people_traits.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;

    namespace
    {
        namespace cal = core::calendar;
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::int64_t kYear = 365 * kDay;
        constexpr std::int64_t kStartAnticipation = 2'500;   // of a film the market has not heard about (t4-demand-1)

        // NPC studios
        constexpr std::int64_t kNpcNextFilmPct = 40;         // chance a month, with room on the slate, to continue one of its series
        constexpr std::int64_t kNpcFoundPct = 15;            // and to turn one of its hits into a series
        constexpr std::int64_t kNpcMinStanding = 5'500;
        constexpr std::int64_t kNpcHitScore = 62;            // audience score of a film worth a sequel
        constexpr std::int64_t kNpcHitAdmissions = 30'000;
        constexpr std::int64_t kNpcRestDays = 300;           // after the last opening before work on the next film starts
        constexpr std::int64_t kNpcRebootYears = 8;          // a series asleep for so long starts again from the beginning

        // Series that existed before the career
        constexpr std::int64_t kHistoryFilmsPerFranchise = 70;
        constexpr std::int64_t kHistoryMaxFranchises = 40;
        constexpr std::int64_t kHistoryMinScore = 55;

        // ------------------------------------------------------------ text

        bool clean_text(const std::string& raw, std::size_t max, std::string& out)
        {
            std::size_t a = 0, b = raw.size();
            while (a < b && (raw[a] == ' ' || raw[a] == '\t')) ++a;
            while (b > a && (raw[b - 1] == ' ' || raw[b - 1] == '\t')) --b;
            out = raw.substr(a, b - a);
            if (out.size() > max) return false;
            return std::none_of(out.begin(), out.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20U || c == 0x7F; });
        }

        std::string points(std::int64_t v) { return num((v + 50) / 100); }

        std::string payload(std::int64_t franchise_id, std::int64_t film_id, std::int64_t talk_id = 0)
        {
            std::string s = "{\"franchise_id\":" + num(franchise_id) + ",\"film_id\":" + num(film_id);
            if (talk_id > 0) s += ",\"talk_id\":" + num(talk_id);
            return s + "}";
        }

        // ------------------------------------------------------------ rows

        struct Franchise
        {
            std::int64_t id = 0;
            std::string name;
            std::int64_t owner_id = 0;
            std::string owner;
            bool owner_active = false;
            std::optional<std::int64_t> standing;
        };

        bool load_franchise(SqliteConnection& conn, std::int64_t id, std::optional<Franchise>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT f.id,f.name,f.owner_id,co.name,co.status='active',f.standing FROM franchise f JOIN company co ON co.id=f.owner_id WHERE f.id=?;");
            q.i(id);
            if (q.next()) out = Franchise{q.col_i(0), q.col_t(1), q.col_i(2), q.col_t(3), q.col_i(4) != 0, q.col_opt(5)};
            return q.ok() ? true : q.fail_into(e);
        }

        /** A film of a franchise, planned or made. */
        struct Entry
        {
            std::int64_t id = 0;
            std::int64_t franchise_id = 0;
            FilmRelation relation = FilmRelation::Original;
            std::int64_t follows = 0;
            std::int64_t partner = 0;
            std::int64_t continuity = 1;
            std::int64_t story_order = 1;
            std::string title;
            std::string genre;
            std::string second_genre;
            std::optional<std::int64_t> announced;
            std::optional<std::int64_t> dropped;
            std::int64_t project = 0;
            std::int64_t movie = 0;
            std::string stage;          // of the project
            std::optional<std::int64_t> cast_counted;
            std::int64_t buzz = 0;
        };

        constexpr const char* kEntryById =
            "SELECT f.id,f.franchise_id,f.relation,COALESCE(f.follows_id,0),COALESCE(f.partner_id,0),f.continuity,f.story_order,COALESCE(mv.title,p.working_title,f.title),"
            "COALESCE(mv.genre_code,p.genre_code,f.genre_code),f.announced_at,f.dropped_at,COALESCE(f.project_id,0),COALESCE(mv.id,0),COALESCE(p.stage,''),f.cast_counted_at,f.buzz"
            ",CASE WHEN mv.id IS NOT NULL THEN mv.second_genre_code WHEN p.id IS NOT NULL THEN p.second_genre_code ELSE f.second_genre_code END "
            "FROM franchise_film f LEFT JOIN project p ON p.id=f.project_id LEFT JOIN movie mv ON mv.project_id=f.project_id WHERE f.id=?;";
        constexpr const char* kEntryByProject =
            "SELECT f.id,f.franchise_id,f.relation,COALESCE(f.follows_id,0),COALESCE(f.partner_id,0),f.continuity,f.story_order,COALESCE(mv.title,p.working_title,f.title),"
            "COALESCE(mv.genre_code,p.genre_code,f.genre_code),f.announced_at,f.dropped_at,COALESCE(f.project_id,0),COALESCE(mv.id,0),COALESCE(p.stage,''),f.cast_counted_at,f.buzz"
            ",CASE WHEN mv.id IS NOT NULL THEN mv.second_genre_code WHEN p.id IS NOT NULL THEN p.second_genre_code ELSE f.second_genre_code END "
            "FROM franchise_film f LEFT JOIN project p ON p.id=f.project_id LEFT JOIN movie mv ON mv.project_id=f.project_id WHERE f.project_id=?;";

        bool read_entry(SqliteConnection& conn, const char* sql, std::int64_t key, std::optional<Entry>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, sql);
            q.i(key);
            if (q.next())
            {
                Entry x;
                x.id = q.col_i(0);
                x.franchise_id = q.col_i(1);
                if (!parse_relation(q.col_t(2), x.relation)) return fail(e, "Unknown relation between films.");
                x.follows = q.col_i(3);
                x.partner = q.col_i(4);
                x.continuity = q.col_i(5);
                x.story_order = q.col_i(6);
                x.title = q.col_t(7);
                x.genre = q.col_t(8);
                x.announced = q.col_opt(9);
                x.dropped = q.col_opt(10);
                x.project = q.col_i(11);
                x.movie = q.col_i(12);
                x.stage = q.col_t(13);
                x.cast_counted = q.col_opt(14);
                x.buzz = q.col_i(15);
                x.second_genre = q.col_t(16);
                out = std::move(x);
            }
            return q.ok() ? true : q.fail_into(e);
        }
        bool load_entry(SqliteConnection& conn, std::int64_t id, std::optional<Entry>& out, std::string* e) { return read_entry(conn, kEntryById, id, out, e); }
        bool entry_of_project(SqliteConnection& conn, std::int64_t project_id, std::optional<Entry>& out, std::string* e)
        {
            return read_entry(conn, kEntryByProject, project_id, out, e);
        }

        OpResult own_studio(StudioContext& ctx, std::int64_t actor, studio_detail::CompanyInfo& c)
        {
            std::string e;
            if (!studio_detail::load_company(ctx.conn(), actor, c, &e)) return from_error(e);
            if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("invalid_command", "Only an active studio can do this.");
            return OpResult::success(c.id);
        }

        OpResult own_franchise(StudioContext& ctx, std::int64_t actor, std::int64_t id, Franchise& out)
        {
            studio_detail::CompanyInfo c;
            OpResult r = own_studio(ctx, actor, c);
            if (!r.ok) return r;
            std::string e;
            std::optional<Franchise> f;
            if (!load_franchise(ctx.conn(), id, f, &e)) return from_error(e);
            if (!f.has_value()) return OpResult::error("not_found", "Franchise not found.");
            if (f->owner_id != actor) return OpResult::error("not_owner", "This franchise belongs to " + f->owner + ".");
            out = *f;
            return OpResult::success(id);
        }

        /** An own film that is still a plan. */
        OpResult own_plan(StudioContext& ctx, std::int64_t actor, std::int64_t film_id, Franchise& f, Entry& out)
        {
            std::string e;
            std::optional<Entry> x;
            if (!load_entry(ctx.conn(), film_id, x, &e)) return from_error(e);
            if (!x.has_value()) return OpResult::error("not_found", "Planned film not found.");
            OpResult r = own_franchise(ctx, actor, x->franchise_id, f);
            if (!r.ok) return r;
            if (x->dropped.has_value()) return OpResult::error("invalid_stage", "\"" + x->title + "\" was dropped.");
            if (x->project != 0) return OpResult::error("invalid_stage", "\"" + x->title + "\" is already being made.");
            out = std::move(*x);
            return OpResult::success(film_id);
        }

        // ------------------------------------------------------------ audience interest

        /** Moves what a market knows of a project and hopes for; the latest snapshot stays the only truth. */
        bool add_interest(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t now, std::int64_t awareness, std::int64_t anticipation,
                          std::int64_t* out, std::string* e)
        {
            std::int64_t aw = 0, an = kStartAnticipation;
            {
                Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
                q.i(project_id).i(market_id);
                if (q.next())
                {
                    aw = q.col_i(0);
                    an = q.col_i(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            aw = clampv(aw + awareness, 0, 10'000);
            an = clampv(an + anticipation, 0, 10'000);
            if (out != nullptr) *out = an;
            Sql ins(conn, "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) VALUES(?,?,?,?,?,NULL,'franchise');");
            ins.i(project_id).i(market_id).i(now).i(aw).i(an);
            return ins.exec(e);
        }

        struct Recent
        {
            std::int64_t loss = 0;
            std::string title;
            std::int64_t days = 0;
        };

        /** Films of the same franchise that opened in the market during the two years up to `opening`. */
        bool fatigue_in(SqliteConnection& conn, std::int64_t skip_film, std::int64_t franchise_id, std::int64_t partner_id, FilmRelation relation, std::int64_t market_id,
                        std::int64_t opening, Recent& out, std::string* e)
        {
            out = Recent{};
            std::optional<Franchise> f;
            if (!load_franchise(conn, franchise_id, f, e)) return false;
            if (!f.has_value()) return true;
            const std::int64_t standing = f->standing.value_or(kNeutralStanding);
            Sql q(conn,
                "SELECT title,opened,mine FROM (SELECT mv.title AS title,mv.id AS movie_id,(x.franchise_id=?1 OR COALESCE(x.partner_id,0)=?1) AS mine,"
                "(SELECT max(o.opened) FROM (SELECT r.release_at AS opened FROM release_run r JOIN release_market rm ON rm.run_id=r.id AND rm.market_id=?3 "
                " WHERE r.movie_id=mv.id AND r.kind='original' AND rm.status<>'cancelled' AND r.release_at<=?4 UNION ALL SELECT h.released_at FROM historical_release h "
                " WHERE h.movie_id=mv.id AND h.market_id=?3 AND h.released_at<=?4) o) AS opened FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id "
                "WHERE x.id<>?5 AND (x.franchise_id IN(?1,?2) OR x.partner_id IN(?1,?2))) WHERE opened>?6 ORDER BY opened DESC,movie_id;");
            q.i(franchise_id).i(partner_id).i(market_id).i(opening).i(skip_film).i(opening - kFatigueDays * kDay);
            while (q.next())
            {
                const std::int64_t days = (opening - q.col_i(1)) / kDay;
                if (out.title.empty())
                {
                    out.title = q.col_t(0);
                    out.days = days;
                }
                out.loss += fatigue_from(days, standing, relation) * (q.col_i(2) != 0 ? 100 : kPartnerFatiguePct) / 100;
            }
            out.loss = clampv(out.loss, 0, kFatigueCap);
            return q.ok() ? true : q.fail_into(e);
        }

        // ------------------------------------------------------------ characters

        bool add_character(SqliteConnection& conn, std::int64_t franchise_id, const std::string& name, std::int64_t now, std::int64_t& out, std::string* e)
        {
            Sql ins(conn, "INSERT INTO story_character(franchise_id,name,created_at) VALUES(?,?,?);");
            ins.i(franchise_id).t(name).i(now);
            if (!ins.exec(e)) return false;
            out = pc::last_insert_id(conn);
            return true;
        }

        bool add_appearance(SqliteConnection& conn, std::int64_t movie_id, std::int64_t character_id, std::int64_t person_id, const std::string& role_kind,
                            std::int64_t billing, std::string* e)
        {
            Sql ins(conn, "INSERT INTO character_appearance(movie_id,character_id,person_id,role_kind,billing_order) VALUES(?,?,?,?,?);");
            ins.i(movie_id).i(character_id).i(person_id).t(role_kind).i(billing);
            if (!ins.exec(e)) return false;
            // Whoever is seen first as a character decides whether that is a woman or a man.
            Sql u(conn, "UPDATE story_character SET gender=(SELECT gender FROM person WHERE id=?1) WHERE id=?2 AND gender IS NULL AND (SELECT count(*) FROM character_appearance WHERE character_id=?2)=1;");
            u.i(person_id).i(character_id);
            return u.exec(e);
        }

        struct Performer
        {
            std::int64_t person = 0;
            std::string name;
            bool active = false;
        };

        /** Who played the character last, in any finished film but the given project's own. */
        bool last_performer(SqliteConnection& conn, std::int64_t character_id, std::int64_t skip_project, Performer& out, std::string* e)
        {
            out = Performer{};
            Sql q(conn,
                "SELECT a.person_id,p.name,p.status='active' FROM character_appearance a JOIN movie mv ON mv.id=a.movie_id JOIN person p ON p.id=a.person_id "
                "WHERE a.character_id=? AND mv.project_id<>? ORDER BY mv.created_at DESC,mv.id DESC LIMIT 1;");
            q.i(character_id).i(skip_project);
            if (q.next()) out = Performer{q.col_i(0), q.col_t(1), q.col_i(2) != 0};
            return q.ok() ? true : q.fail_into(e);
        }

        struct Part
        {
            std::int64_t character = 0;
            std::string kind;
            std::int64_t billing = 1;
        };

        /** The franchise's own characters in a film, main parts first; a film still being made counts as cast so far. */
        bool parts_of(SqliteConnection& conn, const Entry& film, std::int64_t franchise_id, std::vector<Part>& out, std::string* e)
        {
            out.clear();
            if (film.project == 0) return true;
            Sql q(conn,
                film.movie != 0 ? "SELECT a.character_id,a.role_kind,a.billing_order FROM character_appearance a JOIN story_character c ON c.id=a.character_id "
                                  "WHERE a.movie_id=? AND c.franchise_id=? AND a.role_kind<>'cameo' ORDER BY a.role_kind='lead_actor' DESC,a.billing_order,a.character_id;"
                                : "SELECT a.character_id,r.role_kind,r.billing_order FROM project_character a JOIN story_character c ON c.id=a.character_id JOIN project_role r "
                                  "ON r.id=a.project_role_id WHERE a.project_id=? AND c.franchise_id=? ORDER BY r.role_kind='lead_actor' DESC,r.billing_order,a.character_id;");
            q.i(film.movie != 0 ? film.movie : film.project).i(franchise_id);
            while (q.next()) out.push_back(Part{q.col_i(0), q.col_t(1), q.col_i(2)});
            return q.ok() ? true : q.fail_into(e);
        }

        /** The character people would name first: most leading roles, then the oldest. */
        bool main_character(SqliteConnection& conn, std::int64_t franchise_id, std::int64_t& out, std::string* e)
        {
            out = 0;
            Sql q(conn,
                "SELECT c.id FROM story_character c WHERE c.franchise_id=? ORDER BY (SELECT count(*) FROM character_appearance a WHERE a.character_id=c.id AND a.role_kind='lead_actor') DESC,c.id LIMIT 1;");
            q.i(franchise_id);
            if (q.next()) out = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        bool set_part(SqliteConnection& conn, std::int64_t project_id, const std::string& kind, std::int64_t billing, std::int64_t character_id, std::string* e)
        {
            if (character_id == 0) return true;
            if (!studio_detail::open_part(conn, project_id, kind, billing, e)) return false; // a larger cast than a new film starts with
            Sql ins(conn,
                "INSERT OR IGNORE INTO project_character(project_role_id,project_id,character_id) SELECT id,project_id,? FROM project_role WHERE project_id=? AND role_kind=? AND billing_order=?;");
            ins.i(character_id).i(project_id).t(kind).i(billing);
            return ins.exec(e);
        }

        /** The characters a new film starts with; the studio can change them until the greenlight. */
        bool first_parts(SqliteConnection& conn, const Entry& film, std::int64_t project_id, std::string* e)
        {
            std::vector<Part> parts;
            if (film.follows != 0)
            {
                std::optional<Entry> before;
                if (!load_entry(conn, film.follows, before, e)) return false;
                if (before.has_value() && !parts_of(conn, *before, film.franchise_id, parts, e)) return false;
            }
            std::int64_t lead = 0;
            if (parts.empty())
            {
                if (!main_character(conn, film.franchise_id, lead, e)) return false;
                return set_part(conn, project_id, "lead_actor", 1, lead, e);
            }
            if (film.relation == FilmRelation::SpinOff)
            {
                // A side character moves to the front.
                lead = parts.front().character;
                for (const Part& p : parts)
                {
                    if (p.kind == "lead_actor" && p.billing == 1) continue;
                    lead = p.character;
                    break;
                }
                return set_part(conn, project_id, "lead_actor", 1, lead, e);
            }
            if (film.relation == FilmRelation::Crossover)
            {
                std::int64_t guest = 0;
                if (!main_character(conn, film.partner, guest, e)) return false;
                return set_part(conn, project_id, "lead_actor", 1, parts.front().character, e) && set_part(conn, project_id, "lead_actor", 2, guest, e);
            }
            for (const Part& p : parts)
            {
                if (!set_part(conn, project_id, p.kind, p.billing, p.character, e)) return false;
            }
            return true;
        }

        /** Audiences react once to who plays whom: when the film is public and its cast can no longer change. */
        bool count_cast(StudioContext& ctx, const Entry& film, std::vector<std::string>& lines, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (film.cast_counted.has_value() || !film.announced.has_value() || film.project == 0) return true;
            studio_detail::ProjectInfo p;
            if (!studio_detail::load_project(conn, film.project, p, e)) return false;
            if (!p.greenlit_at.has_value() || !p.announced_at.has_value()) return true;
            {
                Sql u(conn, "UPDATE franchise_film SET cast_counted_at=? WHERE id=?;");
                u.i(ctx.now()).i(film.id);
                if (!u.exec(e)) return false;
            }
            if (film.relation == FilmRelation::Original || film.relation == FilmRelation::Reboot) return true; // new faces are the point of a reboot
            struct Cast
            {
                std::int64_t character;
                std::string name;
                std::string kind;
                std::int64_t billing;
                std::int64_t person;
                std::string actor;
            };
            std::vector<Cast> cast;
            {
                Sql q(conn,
                    "SELECT pc.character_id,c.name,r.role_kind,r.billing_order,k.person_id,p.name FROM project_character pc JOIN story_character c ON c.id=pc.character_id "
                    "JOIN project_role r ON r.id=pc.project_role_id JOIN talent_contract k ON k.project_role_id=r.id AND k.status<>'terminated' JOIN person p ON p.id=k.person_id "
                    "WHERE pc.project_id=? ORDER BY r.role_kind='lead_actor' DESC,r.billing_order,r.id;");
                q.i(film.project);
                while (q.next()) cast.push_back(Cast{q.col_i(0), q.col_t(1), q.col_t(2), q.col_i(3), q.col_i(4), q.col_t(5)});
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t change = 0;
            for (const Cast& c : cast)
            {
                Performer before;
                if (!last_performer(conn, c.character, film.project, before, e)) return false;
                if (before.person == 0) continue;
                const bool lead = c.kind == "lead_actor";
                if (before.person == c.person)
                {
                    if (!lead) continue;
                    change += kReturningLead;
                    lines.push_back("Fans are glad that " + c.actor + " returns as " + c.name + ".");
                }
                else if (before.active)
                {
                    std::int64_t loss = lead ? kRecastLead : kRecastSupporting;
                    if (film.relation == FilmRelation::Prequel) loss /= 2; // a younger face is expected
                    change -= loss;
                    lines.push_back("Fans miss " + before.name + ": " + c.actor + " now plays " + c.name + ".");
                }
            }
            if (change == 0) return true;
            std::vector<std::int64_t> markets;
            {
                Sql q(conn, "SELECT DISTINCT market_id FROM audience_snapshot WHERE project_id=? ORDER BY market_id;");
                q.i(film.project);
                while (q.next()) markets.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            for (std::int64_t m : markets)
            {
                if (!add_interest(conn, film.project, m, ctx.now(), 0, change, nullptr, e)) return false;
            }
            return true;
        }

        std::string sentences(const std::vector<std::string>& lines)
        {
            std::string s;
            for (const std::string& l : lines) s += (s.empty() ? "" : " ") + l;
            return s;
        }

        // ------------------------------------------------------------ crossover talks

        struct Talk
        {
            std::int64_t id = 0;
            std::int64_t franchise_id = 0;
            std::int64_t film_id = 0;
            std::int64_t owner_id = 0;
            std::int64_t asker_id = 0;
            std::int64_t mood = 10'000;
            std::string status;
            std::string awaiting;
            std::int64_t side(const std::string& s) const { return s == "owner" ? owner_id : asker_id; }
        };
        struct Offer
        {
            std::int64_t revision = 0;
            std::string from;
            bool is_final = false;
            std::int64_t fee = 0;
            std::int64_t expires_at = 0;
        };

        bool load_talk(SqliteConnection& conn, std::int64_t id, std::optional<Talk>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT id,franchise_id,film_id,owner_id,asker_id,mood_bp,status,COALESCE(awaiting,'') FROM crossover_talk WHERE id=?;");
            q.i(id);
            if (q.next()) out = Talk{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_t(6), q.col_t(7)};
            return q.ok() ? true : q.fail_into(e);
        }

        bool latest_offer(SqliteConnection& conn, std::int64_t talk_id, Offer& out, std::string* e)
        {
            Sql q(conn, "SELECT revision,from_side,is_final,fee_minor,expires_at FROM crossover_offer WHERE talk_id=? ORDER BY revision DESC LIMIT 1;");
            q.i(talk_id);
            if (q.next())
            {
                out = Offer{q.col_i(0), q.col_t(1), q.col_i(2) != 0, q.col_i(3), q.col_i(4)};
                return true;
            }
            return q.ok() ? fail(e, "Crossover talks without an offer.") : q.fail_into(e);
        }

        bool offers_from(SqliteConnection& conn, std::int64_t talk_id, const char* side, std::int64_t& count, std::int64_t& last, std::string* e)
        {
            Sql q(conn, "SELECT count(*),COALESCE(max(CASE WHEN revision=(SELECT max(x.revision) FROM crossover_offer x WHERE x.talk_id=o.talk_id AND x.from_side=o.from_side) "
                        "THEN fee_minor END),0) FROM crossover_offer o WHERE talk_id=? AND from_side=?;");
            q.i(talk_id).t(side);
            if (!q.next()) return q.fail_into(e);
            count = q.col_i(0);
            last = q.col_i(1);
            return true;
        }

        struct Sides
        {
            studio_detail::CompanyInfo owner, asker;
            ExchangeQuote to_asker, to_owner;
        };

        bool load_sides(SqliteConnection& conn, std::int64_t owner_id, std::int64_t asker_id, Sides& s, std::string* e)
        {
            if (!studio_detail::load_company(conn, owner_id, s.owner, e) || !studio_detail::load_company(conn, asker_id, s.asker, e)) return false;
            return exchange_quote(conn, s.owner.currency, s.asker.currency, s.to_asker, e) && exchange_quote(conn, s.asker.currency, s.owner.currency, s.to_owner, e);
        }

        std::int64_t for_asker(const Sides& s, std::int64_t fee) { return std::max<std::int64_t>(1, s.to_asker(fee)); }

        /** A fair fee in the owner's currency for a studio of this reputation. */
        bool fair_fee(SqliteConnection& conn, const Franchise& partner, std::int64_t reputation, std::int64_t& out, std::string* e)
        {
            std::int64_t admissions = 0;
            {
                Sql q(conn,
                    "SELECT COALESCE(sum(h.admissions),0) FROM franchise_film f JOIN movie mv ON mv.project_id=f.project_id JOIN public_release h ON h.movie_id=mv.id WHERE f.franchise_id=?;");
                q.i(partner.id);
                if (!q.one(admissions, e)) return false;
            }
            std::int64_t scale = 1;
            if (!money_scale(conn, scale, e)) return false;
            return tickets_worth(conn, partner.owner_id, scaled(crossover_value(admissions, partner.standing, scale), crossover_trust_bp(reputation), 10'000), out, e);
        }

        bool active_permit(SqliteConnection& conn, std::int64_t film_id, std::int64_t now, std::int64_t& out, std::string* e)
        {
            out = 0;
            Sql q(conn, "SELECT id FROM crossover_permit WHERE film_id=? AND state='active' AND ends_at>?;");
            q.i(film_id).i(now);
            if (q.next()) out = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        bool drop_entry(SqliteConnection& conn, std::int64_t film_id, std::int64_t now, std::string* e)
        {
            Sql p(conn, "UPDATE crossover_permit SET state='ended' WHERE film_id=? AND state='active';");
            p.i(film_id);
            if (!p.exec(e)) return false;
            Sql u(conn, "UPDATE franchise_film SET dropped_at=? WHERE id=? AND project_id IS NULL AND dropped_at IS NULL;");
            u.i(now).i(film_id);
            return u.exec(e) && settle_phase(conn, film_id, now, e);
        }

        /** A phase of this franchise that a film can still join. */
        OpResult open_phase(SqliteConnection& conn, std::int64_t franchise_id, std::int64_t phase_id)
        {
            Sql q(conn, "SELECT name,announced_at IS NOT NULL FROM franchise_phase WHERE id=? AND franchise_id=?;");
            q.i(phase_id).i(franchise_id);
            if (!q.next()) return q.ok() ? OpResult::error("invalid_command", "This phase belongs to another franchise.") : from_error(q.error());
            if (q.col_i(1) != 0) return OpResult::error("invalid_stage", "The films of " + q.col_t(0) + " are public already. Add a new phase for more films.");
            return OpResult::success(phase_id);
        }

        /** Two different genres that exist, or only one. */
        OpResult known_genres(SqliteConnection& conn, const std::string& genre, const std::string& second)
        {
            if (second == genre) return OpResult::error("invalid_command", "Choose two different genres, or only one.");
            for (const std::string* code : {&genre, &second})
            {
                if (code == &second && second.empty()) continue;
                std::int64_t known = 0;
                std::string e;
                Sql q(conn, "SELECT count(*) FROM genre WHERE code=?;");
                q.t(*code);
                if (!q.one(known, &e)) return from_error(e);
                if (known == 0) return OpResult::error("invalid_command", "Unknown genre.");
            }
            return OpResult::success(0);
        }

        /** Ends talks without a signature. An NPC studio then gives up the crossover it had in mind. */
        bool end_talk(StudioContext& ctx, const Talk& talk, const char* status, const std::string& reason, std::string* e)
        {
            Sql u(ctx.conn(), "UPDATE crossover_talk SET status=?,awaiting=NULL,closed_at=?,reason=? WHERE id=? AND status='open';");
            u.t(status).i(ctx.now()).t(reason).i(talk.id);
            if (!u.exec(e)) return false;
            return talk.asker_id == ctx.state().player_company_id || drop_entry(ctx.conn(), talk.film_id, ctx.now(), e);
        }

        bool put_offer(StudioContext& ctx, const Talk& talk, const std::string& from, bool is_final, std::int64_t fee, const std::string& currency, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t revision = 0;
            {
                Sql q(conn, "SELECT COALESCE(max(revision),0)+1 FROM crossover_offer WHERE talk_id=?;");
                q.i(talk.id);
                if (!q.one(revision, e)) return false;
            }
            const std::int64_t today = cal::start_of_day(ctx.now());
            const std::int64_t expires = today + kCrossoverOfferDays * kDay;
            Sql ins(conn, "INSERT INTO crossover_offer(talk_id,revision,from_side,is_final,fee_minor,currency_code,created_at,expires_at) VALUES(?,?,?,?,?,?,?,?);");
            ins.i(talk.id).i(revision).t(from).i(is_final ? 1 : 0).i(fee).t(currency).i(ctx.now()).i(expires);
            if (!ins.exec(e)) return false;
            const std::string other = from == "owner" ? "asker" : "owner";
            Sql u(conn, "UPDATE crossover_talk SET awaiting=? WHERE id=?;");
            u.t(other).i(talk.id);
            if (!u.exec(e)) return false;
            const std::string mark = "{\"revision\":" + num(revision) + "}";
            if (talk.side(other) != ctx.state().player_company_id)
            {
                // drawn one after the other: inside one sum each compiler may choose its own order
                const std::int64_t days = uniform_i64(ctx.rng(), kCrossoverReplyLo, kCrossoverReplyHi), hour = uniform_i64(ctx.rng(), 9, 17);
                const std::int64_t due = today + days * kDay + hour * 60;
                if (!ctx.schedule(due, kPriorityCrossoverTurn, kEventCrossoverTurn, talk.id, mark, e)) return false;
            }
            return ctx.schedule(expires, kPriorityCrossoverLapse, kEventCrossoverLapse, talk.id, mark, e);
        }

        /** When the same two studios may talk about the same characters again; 0: now. */
        bool talks_rest(SqliteConnection& conn, std::int64_t franchise_id, std::int64_t asker_id, std::int64_t now, std::int64_t& until, std::string* e)
        {
            until = 0;
            Sql q(conn, "SELECT max(closed_at) FROM crossover_talk WHERE franchise_id=? AND asker_id=? AND status IN('declined','withdrawn','expired');");
            q.i(franchise_id).i(asker_id);
            if (q.next() && !q.col_null(0) && q.col_i(0) + kCrossoverRetryDays * kDay > now) until = q.col_i(0) + kCrossoverRetryDays * kDay;
            return q.ok() ? true : q.fail_into(e);
        }

        /** Why the studio cannot ask for this crossover's permission now; empty when it can. */
        bool asking_problem(SqliteConnection& conn, const Entry& film, const Franchise& partner, std::int64_t actor, std::int64_t now, std::string& why, std::string* e)
        {
            why.clear();
            std::int64_t permit = 0, open = 0, until = 0;
            if (!active_permit(conn, film.id, now, permit, e) || !talks_rest(conn, partner.id, actor, now, until, e)) return false;
            {
                Sql q(conn, "SELECT count(*) FROM crossover_talk WHERE film_id=? AND status='open';");
                q.i(film.id);
                if (!q.one(open, e)) return false;
            }
            if (partner.owner_id == actor) why = "Both franchises are yours, so no permission is needed.";
            else if (permit != 0) why = "You already hold the permission for this film.";
            else if (open != 0) why = "You are already talking with " + partner.owner + " about this film.";
            else if (!partner.owner_active) why = partner.owner + " has closed, and nobody can give its permission.";
            else if (until != 0) why = "Talks with " + partner.owner + " about these characters just ended. Ask again after " + date_text(until) + ".";
            return true;
        }

        // ------------------------------------------------------------ titles

        std::string without_article(const std::string& title) { return title.rfind("The ", 0) == 0 ? title.substr(4) : title; }

        /** The title a series goes by: that of its first film. */
        bool root_title(SqliteConnection& conn, std::int64_t franchise_id, std::string& out, std::string* e)
        {
            out.clear();
            Sql q(conn,
                "SELECT COALESCE(mv.title,f.title) FROM franchise_film f LEFT JOIN movie mv ON mv.project_id=f.project_id WHERE f.franchise_id=? AND f.relation='original' ORDER BY f.id LIMIT 1;");
            q.i(franchise_id);
            if (q.next()) out = q.col_t(0);
            return q.ok() ? true : q.fail_into(e);
        }

        std::string second_title(core::random::RandomEngine& rng, const std::string& root, FilmRelation relation, std::int64_t number, const std::string& other)
        {
            if (relation == FilmRelation::Reboot) return root;
            if (relation == FilmRelation::Crossover) return without_article(root) + " Meets " + without_article(other);
            const std::string made = make_movie_title(rng);
            const std::int64_t roll = uniform_i64(rng, 0, 99);
            if (relation == FilmRelation::SpinOff) return made + ": " + without_article(root) + " Tales";
            if (relation == FilmRelation::Prequel) return root + ": " + "Before " + made;
            return roll < 60 ? root + " " + num(number) : root + ": " + made;
        }

        std::string series_name(core::random::RandomEngine& rng, const std::string& root)
        {
            constexpr std::array<const char*, 4> kSuffix = {"Saga", "Chronicles", "Cycle", "Series"};
            return without_article(root) + " " + kSuffix[uniform_index(rng, kSuffix.size())];
        }

        bool free_name(SqliteConnection& conn, std::string& name, std::string* e)
        {
            const std::string base = name;
            for (std::int64_t i = 2; i < 100; ++i)
            {
                std::int64_t taken = 0;
                Sql q(conn, "SELECT count(*) FROM franchise WHERE name=? COLLATE NOCASE;");
                q.t(name);
                if (!q.one(taken, e)) return false;
                if (taken == 0) return true;
                name = base + " " + num(i);
            }
            return fail(e, "No free name for a franchise.");
        }

        const char* default_logline(FilmRelation r)
        {
            switch (r)
            {
            case FilmRelation::Sequel: return "The story goes on after ";
            case FilmRelation::Prequel: return "What happened before ";
            case FilmRelation::SpinOff: return "A new story from the world of ";
            case FilmRelation::Crossover: return "Two worlds meet after ";
            case FilmRelation::Reboot: return "A new telling of ";
            case FilmRelation::Original:
            default: return "";
            }
        }
    }

    // =====================================================================
    // Public rules
    // =====================================================================

    const char* relation_code(FilmRelation r) noexcept
    {
        switch (r)
        {
        case FilmRelation::Sequel: return "sequel";
        case FilmRelation::Prequel: return "prequel";
        case FilmRelation::SpinOff: return "spin_off";
        case FilmRelation::Crossover: return "crossover";
        case FilmRelation::Reboot: return "reboot";
        case FilmRelation::Original:
        default: return "original";
        }
    }

    const char* relation_name(FilmRelation r) noexcept
    {
        switch (r)
        {
        case FilmRelation::Sequel: return "Sequel";
        case FilmRelation::Prequel: return "Prequel";
        case FilmRelation::SpinOff: return "Spin-off";
        case FilmRelation::Crossover: return "Crossover";
        case FilmRelation::Reboot: return "Reboot";
        case FilmRelation::Original:
        default: return "First film";
        }
    }

    bool parse_relation(const std::string& code, FilmRelation& out) noexcept
    {
        for (FilmRelation r : kAllRelations)
        {
            if (code == relation_code(r))
            {
                out = r;
                return true;
            }
        }
        return false;
    }

    std::int64_t standing_after(const std::optional<std::int64_t>& before, std::int64_t score, FilmRelation relation) noexcept
    {
        const std::int64_t s = clampv(score, 0, 10'000);
        if (!before.has_value()) return s;
        const std::int64_t b = relation == FilmRelation::Reboot ? (*before + kNeutralStanding) / 2 : *before;
        return clampv(b + (s - b) * standing_weight_pct(relation) / 100, 0, 10'000);
    }

    std::int64_t franchise_goods_bp(const std::optional<std::int64_t>& standing, std::int64_t films) noexcept
    {
        if (!standing.has_value() || films < 2) return 10'000;
        return 10'000 + clampv((*standing - 4'000) * std::min<std::int64_t>(films, 6) / 12, 0, 3'000);
    }

    std::int64_t teaser_buzz(std::int64_t score, bool cameo) noexcept { return clampv((score - 4'500) / 8 + (cameo ? kCameoBuzz : 0), 0, kMaxBuzz); }

    std::int64_t crossover_value(std::int64_t admissions, const std::optional<std::int64_t>& standing, std::int64_t money_scale) noexcept
    {
        const std::int64_t liked = 4'000 + standing.value_or(kNeutralStanding) * 12 / 10; // 40% to 160%
        return std::min(kCrossoverBaseTickets * money_scale + scaled(scaled(admissions, kCrossoverAdmissionsBp, 10'000), liked, 10'000), kCrossoverMaxTickets * money_scale);
    }

    // =====================================================================
    // Franchises, phases and characters
    // =====================================================================

    OpResult op_create_franchise(StudioContext& ctx, std::int64_t actor, const std::string& raw_name, const std::string& raw_theme, std::int64_t movie_id,
                                 const std::string& raw_hero)
    {
        SqliteConnection& conn = ctx.conn();
        studio_detail::CompanyInfo c;
        OpResult r = own_studio(ctx, actor, c);
        if (!r.ok) return r;
        std::string e, name, theme, hero;
        if (!clean_text(raw_name, kMaxFranchiseName, name) || name.empty()) return OpResult::error("invalid_command", "A franchise name needs 1-60 characters.");
        if (!clean_text(raw_theme, kMaxTheme, theme)) return OpResult::error("invalid_command", "A theme is at most 240 characters.");
        if (!clean_text(raw_hero, kMaxCharacterName, hero)) return OpResult::error("invalid_command", "A character name is at most 48 characters.");
        {
            std::int64_t taken = 0;
            Sql q(conn, "SELECT count(*) FROM franchise WHERE name=? COLLATE NOCASE;");
            q.t(name);
            if (!q.one(taken, &e)) return from_error(e);
            if (taken > 0) return OpResult::error("invalid_command", "There is already a franchise called " + name + ".");
        }
        std::int64_t project = 0, lead = 0;
        std::string title, genre, second_genre;
        struct Known
        {
            std::string name, kind;
            std::int64_t person = 0, billing = 0;
        };
        std::vector<Known> known; // the characters of the film, besides the lead's
        if (movie_id != 0)
        {
            Sql q(conn,
                "SELECT p.id,p.lead_company_id,mv.title,mv.genre_code,"
                "COALESCE((SELECT f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=p.id),''),"
                "COALESCE((SELECT mc.person_id FROM movie_credit mc WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' AND mc.billing_order=1),0),COALESCE(mv.second_genre_code,'') "
                "FROM movie mv JOIN project p ON p.id=mv.project_id WHERE mv.id=?;");
            q.i(movie_id);
            if (!q.next()) return q.ok() ? OpResult::error("not_found", "Film not found.") : from_error(q.error());
            if (q.col_i(1) != actor) return OpResult::error("not_owner", "This film belongs to another studio.");
            if (!q.col_t(4).empty()) return OpResult::error("invalid_command", "\"" + q.col_t(2) + "\" already belongs to " + q.col_t(4) + ".");
            project = q.col_i(0);
            title = q.col_t(2);
            genre = q.col_t(3);
            lead = q.col_i(5);
            second_genre = q.col_t(6);
        }
        if (movie_id != 0)
        {
            Sql q(conn, "SELECT character_name,role_kind,person_id,billing_order FROM movie_credit WHERE movie_id=? AND character_name IS NOT NULL ORDER BY role_kind,billing_order;");
            q.i(movie_id);
            while (q.next())
            {
                Known k{q.col_t(0), q.col_t(1), q.col_i(2), q.col_i(3)};
                if (k.kind != "lead_actor" || k.billing != 1) known.push_back(std::move(k));
                else if (hero.empty() || !c.is_player) hero = k.name;
            }
            if (!q.ok()) return from_error(q.error());
            if (!c.is_player) known.clear(); // rivals carry on with their hero alone
        }
        Sql ins(conn, "INSERT INTO franchise(name,theme,owner_id,origin,created_at,standing,rule_version_id) VALUES(?,?,?,'career',?,NULL,?);");
        ins.t(name).t(theme).i(actor).i(ctx.now()).i(kRuleFranchise);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        std::int64_t character = 0;
        if (!hero.empty() && !add_character(conn, id, hero, ctx.now(), character, &e)) return from_error(e);
        if (movie_id != 0)
        {
            Sql film(conn,
                "INSERT INTO franchise_film(franchise_id,relation,continuity,story_order,title,genre_code,second_genre_code,created_at,project_id) VALUES(?,'original',1,1,?,?,NULLIF(?,''),?,?);");
            film.i(id).t(title).t(genre).t(second_genre).i(ctx.now()).i(project);
            if (!film.exec(&e)) return from_error(e);
            if (character != 0 && lead != 0 && !add_appearance(conn, movie_id, character, lead, "lead_actor", 1, &e)) return from_error(e);
            for (const Known& k : known)
            {
                std::int64_t taken = 0, more = 0;
                Sql q(conn, "SELECT count(*) FROM story_character WHERE franchise_id=? AND name=? COLLATE NOCASE;");
                q.i(id).t(k.name);
                if (!q.one(taken, &e)) return from_error(e);
                if (taken == 0 && (!add_character(conn, id, k.name, ctx.now(), more, &e) || !add_appearance(conn, movie_id, more, k.person, k.kind, k.billing, &e))) return from_error(e);
            }
            std::int64_t score = -1;
            {
                Sql q(conn, "SELECT audience_score FROM public_release WHERE movie_id=?;");
                q.i(movie_id);
                if (q.next()) score = q.col_i(0) * 100;
                if (!q.ok()) return from_error(q.error());
            }
            std::string note;
            if (score >= 0 && !franchise_judged(conn, movie_id, score, ctx.now(), note, &e)) return from_error(e);
        }
        return OpResult::success(id, "{\"franchise_id\":" + num(id) + "}");
    }

    OpResult op_add_phase(StudioContext& ctx, std::int64_t actor, std::int64_t franchise_id, const std::string& raw_name)
    {
        Franchise f;
        OpResult r = own_franchise(ctx, actor, franchise_id, f);
        if (!r.ok) return r;
        std::string name, e;
        if (!clean_text(raw_name, kMaxFranchiseName, name) || name.empty()) return OpResult::error("invalid_command", "A phase name needs 1-60 characters.");
        std::int64_t have = 0;
        {
            Sql q(ctx.conn(), "SELECT count(*) FROM franchise_phase WHERE franchise_id=?;");
            q.i(franchise_id);
            if (!q.one(have, &e)) return from_error(e);
        }
        if (have >= kMaxPhases) return OpResult::error("invalid_command", "A franchise has at most " + num(kMaxPhases) + " phases.");
        Sql ins(ctx.conn(), "INSERT INTO franchise_phase(franchise_id,ordinal,name) VALUES(?,?,?);");
        ins.i(franchise_id).i(have + 1).t(name);
        if (!ins.exec(&e)) return from_error(e);
        return OpResult::success(pc::last_insert_id(ctx.conn()));
    }

    OpResult op_add_character(StudioContext& ctx, std::int64_t actor, std::int64_t franchise_id, const std::string& raw_name, std::int64_t movie_id, std::int64_t person_id)
    {
        SqliteConnection& conn = ctx.conn();
        Franchise f;
        OpResult r = own_franchise(ctx, actor, franchise_id, f);
        if (!r.ok) return r;
        std::string name, e;
        if (!clean_text(raw_name, kMaxCharacterName, name) || name.empty()) return OpResult::error("invalid_command", "A character name needs 1-48 characters.");
        {
            Sql q(conn, "SELECT count(*),COALESCE(sum(name=?1 COLLATE NOCASE),0) FROM story_character WHERE franchise_id=?2;");
            q.t(name).i(franchise_id);
            if (!q.next()) return from_error(q.error());
            if (q.col_i(1) > 0) return OpResult::error("invalid_command", f.name + " already has a character called " + name + ".");
            if (q.col_i(0) >= kMaxCharacters) return OpResult::error("invalid_command", "A franchise has at most " + num(kMaxCharacters) + " characters.");
        }
        std::string kind;
        std::int64_t billing = 1;
        if (movie_id != 0 || person_id != 0)
        {
            // Naming a part that somebody already played.
            Sql q(conn,
                "SELECT mc.role_kind,mc.billing_order,p.name,mv.title,(SELECT c.name FROM character_appearance a JOIN story_character c ON c.id=a.character_id "
                "WHERE a.movie_id=mv.id AND a.person_id=p.id LIMIT 1) FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id "
                "JOIN movie_credit mc ON mc.movie_id=mv.id AND mc.role_kind IN('lead_actor','supporting_actor') JOIN person p ON p.id=mc.person_id "
                "WHERE x.franchise_id=? AND mv.id=? AND mc.person_id=? ORDER BY mc.role_kind,mc.billing_order LIMIT 1;");
            q.i(franchise_id).i(movie_id).i(person_id);
            if (!q.next()) return q.ok() ? OpResult::error("invalid_command", "This person did not act in that film of the franchise.") : from_error(q.error());
            if (!q.col_null(4)) return OpResult::error("invalid_command", q.col_t(2) + " already played " + q.col_t(4) + " in \"" + q.col_t(3) + "\".");
            kind = q.col_t(0);
            billing = q.col_i(1);
        }
        std::int64_t id = 0;
        if (!add_character(conn, franchise_id, name, ctx.now(), id, &e)) return from_error(e);
        if (!kind.empty() && !add_appearance(conn, movie_id, id, person_id, kind, billing, &e)) return from_error(e);
        return OpResult::success(id);
    }

    // =====================================================================
    // Plans
    // =====================================================================

    OpResult op_plan_film(StudioContext& ctx, std::int64_t actor, const FilmPlan& plan)
    {
        SqliteConnection& conn = ctx.conn();
        Franchise f;
        OpResult r = own_franchise(ctx, actor, plan.franchise_id, f);
        if (!r.ok) return r;
        std::string e, title;
        if (!clean_text(plan.title, 80U, title) || title.empty()) return OpResult::error("invalid_command", "A title needs 1-80 characters.");
        std::int64_t open = 0, live = 0, newest = 0;
        {
            Sql q(conn, "SELECT count(*),COALESCE(sum(project_id IS NULL),0) FROM franchise_film WHERE franchise_id=? AND dropped_at IS NULL;");
            q.i(f.id);
            if (!q.next()) return from_error(q.error());
            live = q.col_i(0);
            open = q.col_i(1);
        }
        if (open >= kMaxPlannedFilms) return OpResult::error("invalid_command", "A franchise has at most " + num(kMaxPlannedFilms) + " films in planning.");
        if (plan.phase_id != 0)
        {
            r = open_phase(conn, f.id, plan.phase_id);
            if (!r.ok) return r;
        }
        std::int64_t continuity = 1, order = 1, follows = 0;
        std::string genre = plan.genre, second_genre = plan.second_genre;
        if (plan.relation == FilmRelation::Original)
        {
            if (live > 0) return OpResult::error("invalid_command", f.name + " already has its first film. Choose how the new film relates to it.");
            if (plan.follows_id != 0) return OpResult::error("invalid_command", "The first film follows no other.");
            Sql q(conn, "SELECT COALESCE(max(continuity),0)+1 FROM franchise_film WHERE franchise_id=?;"); // after a dropped first plan
            q.i(f.id);
            if (!q.one(continuity, &e)) return from_error(e);
        }
        else
        {
            {
                // A sequel goes on from the end of the story; a reboot tells the first film again.
                Sql q(conn, plan.relation == FilmRelation::Reboot
                                ? "SELECT id FROM franchise_film WHERE franchise_id=? AND dropped_at IS NULL ORDER BY relation='original' DESC,id LIMIT 1;"
                                : "SELECT id FROM franchise_film WHERE franchise_id=? AND dropped_at IS NULL ORDER BY continuity DESC,story_order DESC,id DESC LIMIT 1;");
                q.i(f.id);
                if (q.next()) newest = q.col_i(0);
                if (!q.ok()) return from_error(q.error());
            }
            follows = plan.follows_id != 0 ? plan.follows_id : newest;
            std::optional<Entry> before;
            if (follows == 0) return OpResult::error("invalid_command", "Plan the first film of " + f.name + " before films that grow out of it.");
            if (!load_entry(conn, follows, before, &e)) return from_error(e);
            if (!before.has_value() || before->franchise_id != f.id || before->dropped.has_value())
            {
                return OpResult::error("invalid_command", "Choose a film of " + f.name + " that this one grows out of.");
            }
            if (genre.empty())
            {
                genre = before->genre;
                second_genre = before->second_genre;
            }
            if (plan.relation == FilmRelation::Reboot)
            {
                Sql q(conn, "SELECT max(continuity)+1 FROM franchise_film WHERE franchise_id=?;");
                q.i(f.id);
                if (!q.one(continuity, &e)) return from_error(e);
            }
            else
            {
                continuity = before->continuity;
                order = plan.relation == FilmRelation::Prequel ? before->story_order : before->story_order + 1;
            }
        }
        r = known_genres(conn, genre, second_genre);
        if (!r.ok) return r;
        if (plan.relation == FilmRelation::Crossover)
        {
            std::optional<Franchise> partner;
            if (!load_franchise(conn, plan.partner_id, partner, &e)) return from_error(e);
            if (!partner.has_value() || partner->id == f.id) return OpResult::error("invalid_command", "Choose the other franchise of the crossover.");
            std::int64_t seen = 0;
            Sql q(conn, "SELECT count(*) FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id JOIN public_release h ON h.movie_id=mv.id WHERE x.franchise_id=?;");
            q.i(partner->id);
            if (!q.one(seen, &e)) return from_error(e);
            if (seen == 0) return OpResult::error("invalid_command", "Audiences do not know " + partner->name + " yet.");
        }
        else if (plan.partner_id != 0) return OpResult::error("invalid_command", "Only a crossover has a second franchise.");

        {
            Sql q(conn, "UPDATE franchise_film SET story_order=story_order+1 WHERE franchise_id=? AND continuity=? AND story_order>=?;");
            q.i(f.id).i(continuity).i(order);
            if (!q.exec(&e)) return from_error(e);
        }
        Sql ins(conn,
            "INSERT INTO franchise_film(franchise_id,phase_id,relation,follows_id,partner_id,continuity,story_order,title,genre_code,second_genre_code,created_at) VALUES(?,?,?,?,?,?,?,?,?,NULLIF(?,''),?);");
        ins.i(f.id).opt(plan.phase_id != 0 ? std::optional<std::int64_t>(plan.phase_id) : std::nullopt).t(relation_code(plan.relation))
            .opt(follows != 0 ? std::optional<std::int64_t>(follows) : std::nullopt).opt(plan.partner_id != 0 ? std::optional<std::int64_t>(plan.partner_id) : std::nullopt)
            .i(continuity).i(order).t(title).t(genre).t(second_genre).i(ctx.now());
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        return OpResult::success(id, "{\"film_id\":" + num(id) + "}");
    }

    OpResult op_change_plan(StudioContext& ctx, std::int64_t actor, const PlanChange& change)
    {
        SqliteConnection& conn = ctx.conn();
        Franchise f;
        Entry x;
        OpResult r = own_plan(ctx, actor, change.film_id, f, x);
        if (!r.ok) return r;
        std::string e, title;
        if (!clean_text(change.title, 80U, title) || title.empty()) return OpResult::error("invalid_command", "A title needs 1-80 characters.");
        if (title != x.title && x.announced.has_value()) return OpResult::error("invalid_stage", "The public knows this film as \"" + x.title + "\". The title stays.");
        const std::string genre = change.genre.empty() ? x.genre : change.genre, second = change.genre.empty() ? x.second_genre : change.second_genre;
        r = known_genres(conn, genre, second);
        if (!r.ok) return r;
        std::int64_t phase = 0, told = 0;
        std::string phase_name;
        {
            Sql q(conn, "SELECT COALESCE(x.phase_id,0),h.announced_at IS NOT NULL,COALESCE(h.name,'') FROM franchise_film x LEFT JOIN franchise_phase h ON h.id=x.phase_id WHERE x.id=?;");
            q.i(x.id);
            if (q.next())
            {
                phase = q.col_i(0);
                told = q.col_i(1);
                phase_name = q.col_t(2);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (change.phase_id != phase)
        {
            if (told != 0) return OpResult::error("invalid_stage", "\"" + x.title + "\" was promised as part of " + phase_name + " and stays in it.");
            if (change.phase_id != 0)
            {
                r = open_phase(conn, f.id, change.phase_id);
                if (!r.ok) return r;
            }
        }
        Sql u(conn, "UPDATE franchise_film SET title=?,genre_code=?,second_genre_code=NULLIF(?,''),phase_id=NULLIF(?,0) WHERE id=?;");
        u.t(title).t(genre).t(second).i(change.phase_id).i(x.id);
        return u.exec(&e) ? OpResult::success(x.id) : from_error(e);
    }

    OpResult op_announce_film(StudioContext& ctx, std::int64_t actor, std::int64_t film_id)
    {
        Franchise f;
        Entry x;
        OpResult r = own_plan(ctx, actor, film_id, f, x);
        if (!r.ok) return r;
        if (x.announced.has_value()) return OpResult::error("invalid_command", "The public already knows about \"" + x.title + "\".");
        Sql u(ctx.conn(), "UPDATE franchise_film SET announced_at=? WHERE id=?;");
        u.i(ctx.now()).i(film_id);
        std::string e;
        return u.exec(&e) ? OpResult::success(film_id) : from_error(e);
    }

    OpResult op_drop_film(StudioContext& ctx, std::int64_t actor, std::int64_t film_id)
    {
        SqliteConnection& conn = ctx.conn();
        Franchise f;
        Entry x;
        OpResult r = own_plan(ctx, actor, film_id, f, x);
        if (!r.ok) return r;
        std::string e;
        {
            Sql q(conn, "SELECT title FROM franchise_film WHERE follows_id=? AND dropped_at IS NULL ORDER BY id LIMIT 1;");
            q.i(film_id);
            if (q.next()) return OpResult::error("invalid_stage", "\"" + q.col_t(0) + "\" grows out of this film. Drop it first.");
            if (!q.ok()) return from_error(q.error());
        }
        std::int64_t talk_id = 0;
        {
            Sql q(conn, "SELECT id FROM crossover_talk WHERE film_id=? AND status='open';");
            q.i(film_id);
            if (q.next()) talk_id = q.col_i(0);
            if (!q.ok()) return from_error(q.error());
        }
        if (talk_id != 0)
        {
            r = op_decline_crossover(ctx, actor, talk_id);
            if (!r.ok) return r;
        }
        if (!drop_entry(conn, film_id, ctx.now(), &e)) return from_error(e);
        if (x.announced.has_value() && f.standing.has_value())
        {
            const std::int64_t after = std::max<std::int64_t>(0, *f.standing - kDroppedPlanCost);
            Sql h(conn, "INSERT INTO franchise_standing(franchise_id,film_id,reason,at_minute,before_standing,after_standing) VALUES(?,?,'dropped_plan',?,?,?);");
            h.i(f.id).i(film_id).i(ctx.now()).i(*f.standing).i(after);
            if (!h.exec(&e)) return from_error(e);
            Sql u(conn, "UPDATE franchise SET standing=? WHERE id=?;");
            u.i(after).i(f.id);
            if (!u.exec(&e)) return from_error(e);
        }
        return OpResult::success(film_id);
    }

    OpResult op_start_film(StudioContext& ctx, std::int64_t actor, std::int64_t film_id, const std::string& budget_tier, const std::string& logline)
    {
        SqliteConnection& conn = ctx.conn();
        Franchise f;
        Entry x;
        OpResult r = own_plan(ctx, actor, film_id, f, x);
        if (!r.ok) return r;
        std::string e, before;
        if (x.follows != 0)
        {
            std::optional<Entry> earlier;
            if (!load_entry(conn, x.follows, earlier, &e)) return from_error(e);
            if (!earlier.has_value() || earlier->project == 0)
            {
                return OpResult::error("invalid_stage", "Start \"" + (earlier.has_value() ? earlier->title : std::string("the earlier film")) + "\" first: this film grows out of it.");
            }
            before = earlier->title;
        }
        if (x.partner != 0)
        {
            std::optional<Franchise> partner;
            std::int64_t permit = 0;
            if (!load_franchise(conn, x.partner, partner, &e) || !active_permit(conn, x.id, ctx.now(), permit, &e)) return from_error(e);
            if (partner->owner_id != actor && permit == 0)
            {
                return OpResult::error("invalid_stage", "Ask " + partner->owner + " for permission first: the characters of " + partner->name + " are theirs.");
            }
        }
        studio_detail::NewProject film;
        film.title = x.title;
        film.genre = x.genre;
        film.second_genre = x.second_genre;
        film.budget_tier = budget_tier;
        film.logline = logline.empty() && !before.empty() ? default_logline(x.relation) + ("\"" + before + "\".") : logline;
        film.origin_kind = "franchise";
        r = studio_detail::create_project(ctx, actor, film);
        if (!r.ok) return r;
        Sql u(conn, "UPDATE franchise_film SET project_id=? WHERE id=?;");
        u.i(r.entity_id).i(film_id);
        if (!u.exec(&e) || !first_parts(conn, x, r.entity_id, &e) || !parts_follow_characters(conn, r.entity_id, 0, &e)) return from_error(e);
        return r;
    }

    bool clean_character_name(const std::string& raw, std::string& out) { return clean_text(raw, kMaxCharacterName, out); }

    OpResult name_franchise_part(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t role_id, const std::string& name, bool& series)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Entry> x;
        series = false;
        if (!entry_of_project(conn, project_id, x, &e)) return from_error(e);
        if (!x.has_value()) return OpResult::success(role_id);
        series = true;
        if (name.empty()) return op_cast_character(ctx, actor, role_id, 0);
        std::int64_t character = 0;
        {
            Sql q(conn, "SELECT id FROM story_character WHERE franchise_id IN(?1,?2) AND name=?3 COLLATE NOCASE ORDER BY franchise_id<>?1 LIMIT 1;");
            q.i(x->franchise_id).i(x->partner).t(name);
            if (q.next()) character = q.col_i(0);
            if (!q.ok()) return from_error(q.error());
        }
        if (character == 0)
        {
            const OpResult added = op_add_character(ctx, actor, x->franchise_id, name, 0, 0);
            if (!added.ok) return added;
            character = added.entity_id;
        }
        return op_cast_character(ctx, actor, role_id, character);
    }

    OpResult op_cast_character(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, std::int64_t character_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e, kind;
        std::int64_t project = 0;
        {
            Sql q(conn, "SELECT project_id,role_kind FROM project_role WHERE id=? AND dropped_at IS NULL;");
            q.i(role_id);
            if (q.next())
            {
                project = q.col_i(0);
                kind = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (project == 0) return OpResult::error("not_found", "Role not found.");
        std::optional<Entry> x;
        if (!entry_of_project(conn, project, x, &e)) return from_error(e);
        if (!x.has_value()) return OpResult::error("invalid_command", "This film does not belong to a franchise.");
        Franchise f;
        OpResult r = own_franchise(ctx, actor, x->franchise_id, f);
        if (!r.ok) return r;
        if (x->stage != "development") return OpResult::error("invalid_stage", "The characters are settled once the film has the green light.");
        if (kind != "lead_actor" && kind != "supporting_actor") return OpResult::error("invalid_command", "Only actors play characters.");
        if (character_id != 0)
        {
            std::int64_t of = 0;
            Sql q(conn, "SELECT franchise_id FROM story_character WHERE id=?;");
            q.i(character_id);
            if (q.next()) of = q.col_i(0);
            if (!q.ok()) return from_error(q.error());
            if (of == 0 || (of != x->franchise_id && of != x->partner)) return OpResult::error("invalid_command", "This character belongs to another franchise.");
            std::string problem;
            if (!character_problem(conn, role_id, character_id, problem, &e)) return from_error(e);
            if (!problem.empty()) return OpResult::error("invalid_command", problem);
        }
        Sql del(conn, "DELETE FROM project_character WHERE project_role_id=? OR (project_id=? AND character_id=?);");
        del.i(role_id).i(project).i(character_id);
        if (!del.exec(&e)) return from_error(e);
        if (character_id != 0)
        {
            Sql ins(conn, "INSERT INTO project_character(project_role_id,project_id,character_id) VALUES(?,?,?);");
            ins.i(role_id).i(project).i(character_id);
            if (!ins.exec(&e) || !parts_follow_characters(conn, project, role_id, &e)) return from_error(e);
        }
        return OpResult::success(role_id);
    }

    OpResult op_tease_film(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t film_id, std::int64_t character_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Entry> x, target;
        if (!entry_of_project(conn, project_id, x, &e) || !load_entry(conn, film_id, target, &e)) return from_error(e);
        if (!x.has_value()) return OpResult::error("invalid_command", "This film does not belong to a franchise.");
        Franchise f;
        OpResult r = own_franchise(ctx, actor, x->franchise_id, f);
        if (!r.ok) return r;
        if (x->stage != "preproduction" && x->stage != "shooting" && x->stage != "postproduction")
        {
            return OpResult::error("invalid_stage", "A scene after the credits is made with the film, between its green light and its final cut.");
        }
        if (!target.has_value() || target->franchise_id != f.id || target->id == x->id) return OpResult::error("invalid_command", "Choose another planned film of " + f.name + ".");
        if (target->dropped.has_value() || target->movie != 0) return OpResult::error("invalid_stage", "\"" + target->title + "\" no longer needs an introduction.");
        {
            std::int64_t have = 0;
            Sql q(conn, "SELECT count(*) FROM franchise_teaser WHERE project_id=?;");
            q.i(project_id);
            if (!q.one(have, &e)) return from_error(e);
            if (have > 0) return OpResult::error("invalid_command", "This film already has a scene after its credits.");
        }
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_project(conn, project_id, p, &e)) return from_error(e);
        std::int64_t cost = std::max<std::int64_t>(1, p.production_budget * kTeaserPct / 100), person = 0;
        if (character_id != 0)
        {
            std::int64_t mine = 0, here = 0;
            Sql q(conn, "SELECT (SELECT count(*) FROM story_character WHERE id=?1 AND franchise_id=?2),(SELECT count(*) FROM project_character WHERE project_id=?3 AND character_id=?1);");
            q.i(character_id).i(f.id).i(project_id);
            if (!q.next()) return from_error(q.error());
            mine = q.col_i(0);
            here = q.col_i(1);
            if (mine == 0) return OpResult::error("invalid_command", "This character belongs to another franchise.");
            if (here != 0) return OpResult::error("invalid_command", "This character is already part of the film.");
            Performer who;
            if (!last_performer(conn, character_id, project_id, who, &e)) return from_error(e);
            if (who.person == 0) return OpResult::error("invalid_command", "Nobody has played this character yet.");
            if (!who.active) return OpResult::error("invalid_command", who.name + " no longer works in films.");
            std::int64_t fee = 0;
            if (!talent_quote(conn, who.person, actor, "lead_actor", fee, &e)) return from_error(e);
            cost += std::max<std::int64_t>(1, fee * kCameoFeePct / 100);
            person = who.person;
        }
        if (!pc::pay_expense(conn, actor, p.currency, pc::kAccountProduction, cost, "teaser:" + num(project_id), "project:" + num(project_id), "Scene after the credits: " + p.title,
                             ctx.now(), std::nullopt, nullptr, &e))
        {
            return from_error(e);
        }
        Sql ins(conn, "INSERT INTO franchise_teaser(project_id,film_id,character_id,person_id,cost_minor,added_at) VALUES(?,?,?,?,?,?);");
        ins.i(project_id).i(film_id).opt(character_id != 0 ? std::optional<std::int64_t>(character_id) : std::nullopt)
            .opt(person != 0 ? std::optional<std::int64_t>(person) : std::nullopt).i(cost).i(ctx.now());
        if (!ins.exec(&e)) return from_error(e);
        return OpResult::success(project_id, "{\"cost_minor\":" + num(cost) + "}");
    }

    // =====================================================================
    // Crossovers
    // =====================================================================

    OpResult op_offer_crossover(StudioContext& ctx, std::int64_t actor, std::int64_t film_id, std::int64_t talk_id, std::int64_t fee_minor)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Talk> talk;
        std::string side = "asker";
        bool is_final = false;
        if (talk_id != 0)
        {
            if (!load_talk(conn, talk_id, talk, &e)) return from_error(e);
            if (!talk.has_value()) return OpResult::error("not_found", "Talks not found.");
            if (actor != talk->owner_id && actor != talk->asker_id) return OpResult::error("not_owner", "These talks are between other studios.");
            if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
            side = actor == talk->owner_id ? "owner" : "asker";
            if (talk->awaiting != side) return OpResult::error("invalid_stage", "It is the other studio's turn to answer.");
            Offer last;
            std::int64_t mine = 0, before = 0;
            if (!latest_offer(conn, talk->id, last, &e) || !offers_from(conn, talk->id, side.c_str(), mine, before, &e)) return from_error(e);
            if (last.is_final) return OpResult::error("invalid_stage", "This was their final offer: accept it or decline.");
            if (mine >= kCrossoverRounds) return OpResult::error("invalid_stage", "You have made all your offers: accept or decline.");
            if (mine > 0 && side == "asker" && fee_minor <= before) return OpResult::error("invalid_command", "Offer more than last time.");
            if (mine > 0 && side == "owner" && fee_minor >= before) return OpResult::error("invalid_command", "Ask for less than last time.");
            is_final = mine + 1 >= kCrossoverRounds;
            film_id = talk->film_id;
        }
        std::optional<Entry> x;
        std::optional<Franchise> partner;
        if (!load_entry(conn, film_id, x, &e)) return from_error(e);
        if (!x.has_value()) return OpResult::error("not_found", "Planned film not found.");
        if (!talk.has_value())
        {
            Franchise f;
            Entry plan;
            OpResult r = own_plan(ctx, actor, film_id, f, plan);
            if (!r.ok) return r;
            if (x->relation != FilmRelation::Crossover) return OpResult::error("invalid_command", "Only a crossover needs another studio's permission.");
        }
        if (!load_franchise(conn, x->partner, partner, &e)) return from_error(e);
        if (!partner.has_value()) return OpResult::error("not_found", "Franchise not found.");
        if (fee_minor <= 0 || fee_minor > 10'000'000'000'000LL) return OpResult::error("invalid_command", "The fee is outside the allowed range.");
        Sides s;
        if (!load_sides(conn, partner->owner_id, talk.has_value() ? talk->asker_id : actor, s, &e)) return from_error(e);
        if (side == "asker")
        {
            std::int64_t available = 0;
            if (!pc::available_cash(conn, actor, s.asker.currency, available, &e)) return from_error(e);
            if (for_asker(s, fee_minor) > available) return OpResult::error("insufficient_funds", "The studio cannot pay this fee.");
        }
        if (!talk.has_value())
        {
            std::string why;
            if (!asking_problem(conn, *x, *partner, actor, ctx.now(), why, &e)) return from_error(e);
            if (!why.empty()) return OpResult::error("invalid_command", why);
            Talk t{0, partner->id, film_id, partner->owner_id, actor, uniform_i64(ctx.rng(), 8'500, 12'000), "open", "asker"};
            Sql ins(conn, "INSERT INTO crossover_talk(franchise_id,film_id,owner_id,asker_id,opened_at,mood_bp,status,awaiting) VALUES(?,?,?,?,?,?,'open','asker');");
            ins.i(t.franchise_id).i(t.film_id).i(t.owner_id).i(t.asker_id).i(ctx.now()).i(t.mood);
            if (!ins.exec(&e)) return from_error(e);
            t.id = pc::last_insert_id(conn);
            talk = t;
        }
        if (!put_offer(ctx, *talk, side, is_final, fee_minor, s.owner.currency, &e)) return from_error(e);
        const bool to_owner = side == "asker";
        const std::string from = to_owner ? s.asker.name : s.owner.name;
        const std::string fee = money(conn, to_owner ? fee_minor : for_asker(s, fee_minor), to_owner ? s.owner.currency : s.asker.currency);
        const std::string body = to_owner ? from + " wants to use the characters of " + partner->name + " in one film, \"" + x->title + "\", and offers " + fee +
                                                ". You keep the franchise. How audiences like that film will also move the standing of yours."
                                          : from + " asks for " + fee + " for the characters of " + partner->name + " in \"" + x->title + "\".";
        if (!ctx.notify_player(talk->side(to_owner ? "owner" : "asker"), "franchise.crossover_offer",
                               to_owner ? from + " proposes a crossover with " + partner->name : from + " answers about " + partner->name,
                               body + (is_final ? " This is a final offer." : "") + " The offer stands until " + date_text(cal::start_of_day(ctx.now()) + kCrossoverOfferDays * kDay) + ".",
                               payload(x->franchise_id, x->id, talk->id), &e))
        {
            return from_error(e);
        }
        return OpResult::success(talk->id, "{\"talk_id\":" + num(talk->id) + "}");
    }

    OpResult op_accept_crossover(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Talk> talk;
        if (!load_talk(conn, talk_id, talk, &e)) return from_error(e);
        if (!talk.has_value()) return OpResult::error("not_found", "Talks not found.");
        if (actor != talk->owner_id && actor != talk->asker_id) return OpResult::error("not_owner", "These talks are between other studios.");
        if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
        if (talk->side(talk->awaiting) != actor) return OpResult::error("invalid_stage", "It is the other studio's turn to answer.");
        Offer o;
        std::optional<Entry> x;
        std::optional<Franchise> partner;
        Sides s;
        if (!latest_offer(conn, talk->id, o, &e) || !load_entry(conn, talk->film_id, x, &e) || !load_franchise(conn, talk->franchise_id, partner, &e) ||
            !load_sides(conn, talk->owner_id, talk->asker_id, s, &e))
        {
            return from_error(e);
        }
        if (!x.has_value() || x->dropped.has_value() || !partner.has_value()) return OpResult::error("invalid_stage", "The crossover is no longer planned.");
        const std::int64_t now = ctx.now();
        const std::int64_t ends = cal::add_months(cal::start_of_day(now), static_cast<std::int32_t>(kCrossoverMonths));
        const std::int64_t asker_fee = for_asker(s, o.fee);
        Sql ins(conn,
            "INSERT INTO crossover_permit(talk_id,franchise_id,film_id,owner_id,holder_id,signed_at,ends_at,fee_minor,currency_code,holder_fee_minor,holder_currency,state,rule_version_id) "
            "VALUES(?,?,?,?,?,?,?,?,?,?,?,'active',?);");
        ins.i(talk->id).i(talk->franchise_id).i(talk->film_id).i(talk->owner_id).i(talk->asker_id).i(now).i(ends).i(o.fee).t(s.owner.currency).i(asker_fee).t(s.asker.currency)
            .i(kRuleFranchise);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t permit = pc::last_insert_id(conn);
        const std::string group = "crossover:" + num(permit);
        const std::string memo = "Characters of " + partner->name + " in " + x->title;
        if (!pc::pay_expense(conn, talk->asker_id, s.asker.currency, pc::kAccountRightsPurchases, asker_fee, group + ":paid", group, memo, now, std::nullopt, nullptr, &e))
        {
            return from_error(e);
        }
        pc::LedgerPosting income;
        income.company_id = talk->owner_id;
        income.currency_code = s.owner.currency;
        income.source_key = group + ":received";
        income.business_group = group;
        income.memo = memo;
        income.at_minute = now;
        income.lines = {{pc::kAccountCash, o.fee, 0}, {pc::kAccountCrossovers, 0, o.fee}};
        if (!pc::post_entry(conn, income, nullptr, &e)) return from_error(e);
        Sql u(conn, "UPDATE crossover_talk SET status='signed',awaiting=NULL,closed_at=? WHERE id=?;");
        u.i(now).i(talk->id);
        if (!u.exec(&e)) return from_error(e);
        if (!ctx.schedule(ends, kPriorityCrossoverEnd, kEventCrossoverEnd, permit, "{}", &e)) return from_error(e);
        const bool by_owner = actor == talk->owner_id;
        if (!ctx.notify_player(by_owner ? talk->asker_id : talk->owner_id, "franchise.crossover_signed",
                               by_owner ? s.owner.name + " allows your crossover" : s.asker.name + " accepts your terms",
                               by_owner ? "You may use the characters of " + partner->name + " in \"" + x->title + "\" for " + money(conn, asker_fee, s.asker.currency) +
                                              ". Give the film its green light by " + date_text(ends) + "."
                                        : s.asker.name + " paid " + money(conn, o.fee, s.owner.currency) + " to use the characters of " + partner->name + " in \"" + x->title + "\".",
                               payload(x->franchise_id, x->id, talk->id), &e))
        {
            return from_error(e);
        }
        return OpResult::success(permit, "{\"permit_id\":" + num(permit) + "}");
    }

    OpResult op_decline_crossover(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::optional<Talk> talk;
        if (!load_talk(conn, talk_id, talk, &e)) return from_error(e);
        if (!talk.has_value()) return OpResult::error("not_found", "Talks not found.");
        if (actor != talk->owner_id && actor != talk->asker_id) return OpResult::error("not_owner", "These talks are between other studios.");
        if (talk->status != "open") return OpResult::error("invalid_stage", "These talks have ended.");
        const bool my_turn = talk->side(talk->awaiting) == actor;
        if (!my_turn && actor == talk->owner_id) return OpResult::error("invalid_stage", "It is the other studio's turn to answer.");
        std::optional<Entry> x;
        std::optional<Franchise> partner;
        studio_detail::CompanyInfo who;
        if (!load_entry(conn, talk->film_id, x, &e) || !load_franchise(conn, talk->franchise_id, partner, &e) || !studio_detail::load_company(conn, actor, who, &e) ||
            !end_talk(ctx, *talk, my_turn ? "declined" : "withdrawn", "", &e))
        {
            return from_error(e);
        }
        if (!ctx.notify_player(actor == talk->owner_id ? talk->asker_id : talk->owner_id, "franchise.crossover_declined", who.name + " says no to the crossover",
                               actor == talk->owner_id ? who.name + " does not lend the characters of " + partner->name + " to \"" + x->title + "\". You can ask again after " +
                                                             date_text(ctx.now() + kCrossoverRetryDays * kDay) + "."
                                                       : who.name + " no longer wants the characters of " + partner->name + ".",
                               payload(x->franchise_id, x->id, talk->id), &e))
        {
            return from_error(e);
        }
        return OpResult::success(talk->id);
    }

    bool crossover_quote(SqliteConnection& conn, std::int64_t actor, std::int64_t film_id, std::int64_t now, CrossoverQuote& out, std::string* e)
    {
        out = CrossoverQuote{};
        std::optional<Entry> x;
        std::optional<Franchise> own, partner;
        if (!load_entry(conn, film_id, x, e)) return false;
        if (!x.has_value() || x->partner == 0) return fail(e, "This film is not a crossover.");
        if (!load_franchise(conn, x->franchise_id, own, e) || !load_franchise(conn, x->partner, partner, e)) return false;
        if (!own.has_value() || !partner.has_value() || own->owner_id != actor) return fail(e, "This film belongs to another studio.");
        out.film_id = film_id;
        out.partner_id = partner->id;
        out.partner = partner->name;
        out.owner_id = partner->owner_id;
        out.owner = partner->owner;
        out.own = partner->owner_id == actor;
        Sides s;
        std::int64_t fair = 0;
        if (!load_sides(conn, partner->owner_id, actor, s, e) || !fair_fee(conn, *partner, s.asker.reputation, fair, e) || !asking_problem(conn, *x, *partner, actor, now, out.problem, e)) return false;
        out.currency = s.owner.currency;
        out.own_currency = s.asker.currency;
        const std::int64_t unit = unit_of(conn, s.owner.currency);
        out.low_minor = std::max<std::int64_t>(1, round_price(fair * 80 / 100, unit));
        out.high_minor = std::max<std::int64_t>(1, round_price(fair * 130 / 100, unit));
        out.own_low_minor = for_asker(s, out.low_minor);
        out.own_high_minor = for_asker(s, out.high_minor);
        return true;
    }

    // =====================================================================
    // Inside the studio's own rules
    // =====================================================================

    bool franchise_blocks_greenlight(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string& reason, std::string* e)
    {
        reason.clear();
        std::optional<Entry> x;
        if (!entry_of_project(conn, project_id, x, e)) return false;
        if (!x.has_value() || x->partner == 0) return true;
        std::optional<Franchise> own, partner;
        std::int64_t permit = 0;
        if (!load_franchise(conn, x->franchise_id, own, e) || !load_franchise(conn, x->partner, partner, e) || !active_permit(conn, x->id, now, permit, e)) return false;
        if (partner->owner_id != own->owner_id && permit == 0)
        {
            reason = "The permission to use the characters of " + partner->name + " has ended. Ask " + partner->owner + " again before making this film.";
        }
        return true;
    }

    bool franchise_greenlit(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        std::optional<Entry> x;
        if (!entry_of_project(ctx.conn(), project_id, x, e)) return false;
        if (!x.has_value()) return true;
        Sql u(ctx.conn(), "UPDATE crossover_permit SET state='used' WHERE film_id=? AND state='active';");
        u.i(x->id);
        if (!u.exec(e)) return false;
        std::vector<std::string> lines;
        if (!count_cast(ctx, *x, lines, e)) return false;
        if (lines.empty()) return true;
        studio_detail::ProjectInfo p;
        if (!studio_detail::load_project(ctx.conn(), project_id, p, e)) return false;
        return ctx.notify_player(p.company_id, "franchise.cast", "The cast of " + x->title + " is public", sentences(lines), payload(x->franchise_id, x->id), e);
    }

    bool franchise_film_finished(StudioContext& ctx, std::int64_t project_id, std::int64_t movie_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        struct Cast
        {
            std::int64_t character, person, billing;
            std::string kind;
        };
        std::vector<Cast> cast;
        {
            Sql q(conn,
                "SELECT pc.character_id,k.person_id,r.billing_order,r.role_kind FROM project_character pc JOIN project_role r ON r.id=pc.project_role_id "
                "JOIN talent_contract k ON k.project_role_id=r.id AND k.status<>'terminated' WHERE pc.project_id=? ORDER BY r.id;");
            q.i(project_id);
            while (q.next()) cast.push_back(Cast{q.col_i(0), q.col_i(1), q.col_i(2), q.col_t(3)});
            if (!q.ok()) return q.fail_into(e);
        }
        {
            Sql q(conn, "SELECT character_id,person_id FROM franchise_teaser WHERE project_id=? AND character_id IS NOT NULL;");
            q.i(project_id);
            if (q.next()) cast.push_back(Cast{q.col_i(0), q.col_i(1), 1, "cameo"});
            if (!q.ok()) return q.fail_into(e);
        }
        for (const Cast& c : cast)
        {
            if (!add_appearance(conn, movie_id, c.character, c.person, c.kind, c.billing, e)) return false;
        }
        return true;
    }

    bool franchise_announced(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::optional<Entry> x;
        if (!entry_of_project(conn, project_id, x, e)) return false;
        if (!x.has_value()) return true;
        const bool waited_for = x->announced.has_value();
        if (!waited_for)
        {
            Sql u(conn, "UPDATE franchise_film SET announced_at=? WHERE id=?;");
            u.i(now).i(x->id);
            if (!u.exec(e)) return false;
            x->announced = now;
        }
        std::int64_t promised = 0; // T7.10: part of a phase that was announced as a whole
        if (!phase_hopes(conn, x->id, promised, e)) return false;
        if (x->relation == FilmRelation::Original) return promised == 0 || add_phase_hopes(conn, project_id, now, e);

        std::optional<Franchise> own, partner;
        std::map<std::int64_t, MarketFacts> markets;
        studio_detail::ProjectInfo p;
        studio_detail::CompanyInfo studio;
        if (!load_franchise(conn, x->franchise_id, own, e) || !load_markets(conn, markets, e) || !studio_detail::load_project(conn, project_id, p, e)) return false;
        if (!studio_detail::load_company(conn, p.company_id, studio, e) || (x->partner != 0 && !load_franchise(conn, x->partner, partner, e))) return false;
        const std::int64_t pull = relation_pull_pct(x->relation);

        // How many people know the best-known earlier film, market by market.
        std::map<std::int64_t, std::int64_t> known;
        std::vector<std::pair<std::int64_t, bool>> earlier;
        {
            Sql q(conn,
                "SELECT mv.id,x.franchise_id=?1 OR COALESCE(x.partner_id,0)=?1 FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id "
                "WHERE (x.franchise_id IN(?1,?2) OR x.partner_id=?1) AND x.id<>?3 ORDER BY mv.id;");
            q.i(x->franchise_id).i(x->partner).i(x->id);
            while (q.next()) earlier.emplace_back(q.col_i(0), q.col_i(1) != 0);
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [movie, mine] : earlier)
        {
            std::optional<Film> f;
            if (!load_film(conn, movie, now, f, e)) return false;
            if (!f.has_value() || !f->seen) continue;
            for (const auto& m : markets)
            {
                const auto sold = f->admissions.find(m.first);
                if (m.first != studio.home_market_id && (sold == f->admissions.end() || sold->second <= 0)) continue;
                std::int64_t& best = known[m.first];
                best = std::max(best, known_in(*f, markets, m.first) * (mine ? 100 : 70) / 100);
            }
        }
        std::int64_t standing = own->standing.value_or(kNeutralStanding);
        if (partner.has_value()) standing = (standing + partner->standing.value_or(kNeutralStanding)) / 2;
        const std::int64_t hopes = (standing - kNeutralStanding) * kFranchiseHopesPct / 100 * pull / 100 + x->buzz + (waited_for ? kPlannedHopes : 0) + promised;
        known.emplace(studio.home_market_id, 0);
        for (const auto& [market, people] : known)
        {
            if (!add_interest(conn, project_id, market, now, people * kFranchiseKnownPct / 100 * pull / 100, hopes, nullptr, e)) return false;
        }

        std::vector<std::string> lines;
        const std::int64_t home = known.at(studio.home_market_id) * kFranchiseKnownPct / 100 * pull / 100;
        if (home >= 50) lines.push_back("About " + points(home) + "% of people at home hear of it at once, because they know the earlier films.");
        if (hopes >= 50) lines.push_back("Hopes rise by " + points(hopes) + " points.");
        else if (hopes <= -50) lines.push_back("Hopes fall by " + points(-hopes) + " points: the last films disappointed people.");
        if (x->buzz > 0) lines.push_back("The scene after the credits did its work.");
        if (!count_cast(ctx, *x, lines, e)) return false;
        if (lines.empty()) return true;
        return ctx.notify_player(p.company_id, "franchise.hopes", "What people expect from " + x->title, sentences(lines), payload(x->franchise_id, x->id), e);
    }

    bool franchise_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        std::optional<Entry> x;
        if (!entry_of_project(ctx.conn(), project_id, x, e)) return false;
        if (!x.has_value() || x->movie != 0) return true;
        Sql u(ctx.conn(), "UPDATE franchise_film SET project_id=NULL,cast_counted_at=NULL WHERE id=?;");
        u.i(x->id);
        if (!u.exec(e)) return false;
        Sql c(ctx.conn(), "DELETE FROM project_character WHERE project_id=?;");
        c.i(project_id);
        if (!c.exec(e)) return false;
        std::optional<Franchise> f;
        if (!load_franchise(ctx.conn(), x->franchise_id, f, e)) return false;
        // An NPC studio that gives up a film gives up the plan as well, unless something already grows out of it.
        if (f->owner_id == ctx.state().player_company_id) return true;
        std::int64_t later = 0;
        Sql q(ctx.conn(), "SELECT count(*) FROM franchise_film WHERE follows_id=? AND dropped_at IS NULL;");
        q.i(x->id);
        if (!q.one(later, e)) return false;
        return later > 0 || drop_entry(ctx.conn(), x->id, ctx.now(), e);
    }

    bool franchise_opening(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t release_at, std::int64_t now, std::int64_t& loss,
                           std::int64_t& anticipation, std::string* e)
    {
        loss = 0;
        std::optional<Entry> x;
        if (!entry_of_project(conn, project_id, x, e)) return false;
        if (!x.has_value()) return true;
        Recent r;
        if (!fatigue_in(conn, x->id, x->franchise_id, x->partner, x->relation, market_id, release_at, r, e)) return false;
        Promise promise; // T7.10: much later than the studio had promised
        if (!promise_of(conn, x->id, release_at, promise, e)) return false;
        loss = r.loss + promise.loss;
        return loss <= 0 || add_interest(conn, project_id, market_id, now, 0, -loss, &anticipation, e);
    }

    bool franchise_judged(SqliteConnection& conn, std::int64_t movie_id, std::int64_t score, std::int64_t now, std::string& note, std::string* e)
    {
        note.clear();
        std::int64_t project = 0;
        {
            Sql q(conn, "SELECT project_id FROM movie WHERE id=?;");
            q.i(movie_id);
            if (!q.one(project, e)) return false;
        }
        std::optional<Entry> x;
        if (!entry_of_project(conn, project, x, e)) return false;
        if (!x.has_value()) return true;
        for (std::int64_t id : {x->franchise_id, x->partner})
        {
            if (id == 0) continue;
            std::optional<Franchise> f;
            if (!load_franchise(conn, id, f, e)) return false;
            std::int64_t done = 0;
            {
                Sql q(conn, "SELECT count(*) FROM franchise_standing WHERE franchise_id=? AND film_id=? AND reason='film';");
                q.i(id).i(x->id);
                if (!q.one(done, e)) return false;
            }
            if (done > 0) continue;
            const std::int64_t after = standing_after(f->standing, score, x->relation);
            Sql h(conn, "INSERT INTO franchise_standing(franchise_id,film_id,reason,at_minute,before_standing,after_standing) VALUES(?,?,'film',?,?,?);");
            h.i(id).i(x->id).i(now).opt(f->standing).i(after);
            if (!h.exec(e)) return false;
            Sql u(conn, "UPDATE franchise SET standing=? WHERE id=?;");
            u.i(after).i(id);
            if (!u.exec(e)) return false;
            if (id == x->franchise_id)
            {
                note = " Standing of " + f->name + (f->standing.has_value() ? " " + points(*f->standing) + " -> " : " is now ") + points(after) + ".";
            }
        }
        if (!settle_phase(conn, x->id, now, e)) return false; // T7.10: it may have been the last film of a phase
        std::int64_t teased = 0;
        bool cameo = false;
        {
            Sql q(conn, "SELECT t.film_id,t.character_id IS NOT NULL FROM franchise_teaser t WHERE t.project_id=?;");
            q.i(project);
            if (q.next())
            {
                teased = q.col_i(0);
                cameo = q.col_i(1) != 0;
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (teased == 0) return true;
        Sql u(conn, "UPDATE franchise_film SET buzz=min(buzz+?,?) WHERE id=?;");
        u.i(teaser_buzz(score, cameo)).i(kMaxBuzz).i(teased);
        return u.exec(e);
    }

    bool franchise_performer(SqliteConnection& conn, std::int64_t role_id, std::int64_t& person_id, std::string* e)
    {
        person_id = 0;
        std::int64_t character = 0, project = 0;
        {
            Sql q(conn, "SELECT character_id,project_id FROM project_character WHERE project_role_id=?;");
            q.i(role_id);
            if (q.next())
            {
                character = q.col_i(0);
                project = q.col_i(1);
            }
            if (!q.ok()) return q.fail_into(e);
        }
        if (character == 0) return true;
        std::optional<Entry> x;
        if (!entry_of_project(conn, project, x, e)) return false;
        if (!x.has_value() || x->relation == FilmRelation::Reboot) return true;
        Performer who;
        if (!last_performer(conn, character, project, who, e)) return false;
        if (who.active) person_id = who.person;
        return true;
    }

    bool franchise_outlook(SqliteConnection& conn, std::int64_t project_id, std::int64_t franchise_id, std::int64_t release_at, FranchiseOutlook& out, std::string* e)
    {
        out = FranchiseOutlook{};
        Entry x;
        x.franchise_id = franchise_id;
        x.relation = FilmRelation::Sequel;
        if (project_id != 0)
        {
            std::optional<Entry> found;
            if (!entry_of_project(conn, project_id, found, e)) return false;
            if (!found.has_value()) return true;
            x = *found;
        }
        std::optional<Franchise> f;
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_franchise(conn, x.franchise_id, f, e) || !load_markets(conn, markets, e)) return false;
        if (!f.has_value()) return true;
        out.franchise_id = f->id;
        out.franchise = f->name;
        out.relation = relation_code(x.relation);
        out.standing = f->standing;
        for (const auto& [id, facts] : markets)
        {
            Recent r;
            if (!fatigue_in(conn, x.id, x.franchise_id, x.partner, x.relation, id, release_at, r, e)) return false;
            out.markets.push_back(FranchiseOutlook::Market{id, facts.name, r.loss, r.title, r.days});
        }
        if (x.id == 0) return true;
        Promise promise;
        if (!promise_of(conn, x.id, release_at, promise, e)) return false;
        out.planned_for = promise.planned_for;
        out.late_loss = promise.loss;
        return true;
    }

    // =====================================================================
    // NPC studios
    // =====================================================================

    namespace
    {
        struct Series
        {
            std::int64_t id = 0;
            std::int64_t films = 0;
            std::int64_t last_opening = 0;
            std::int64_t newest_film = 0;
            std::int64_t standing = 0;
        };

        /** T7.10: a series that people like gets a whole phase, two or three films announced at once. Work on each begins in time for its quarter. */
        bool npc_new_phase(StudioContext& ctx, std::int64_t company_id, const Series& series, bool& announced, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            announced = false;
            std::string root;
            if (!root_title(conn, series.id, root, e)) return false;
            const auto does = [&](StudioAction action, const StudioArgs& a, OpResult& r)
            {
                r = apply_studio_action(ctx, company_id, action, a);
                return r.ok || r.code != "failed" || fail(e, r.message);
            };
            OpResult r;
            StudioArgs a;
            a.franchise_id = series.id;
            a.title = make_movie_title(ctx.rng());
            if (!does(StudioAction::AddPhase, a, r)) return false;
            if (!r.ok) return true; // it has had all the phases a franchise can have
            StudioArgs all;
            all.phase_id = r.entity_id;
            const std::int64_t films = kPhaseFewestFilms + uniform_i64(ctx.rng(), 0, 1);
            std::int64_t follows = series.newest_film, quarter = quarter_of(ctx.now() + kNpcPhaseFirstDays * kDay);
            for (std::int64_t i = 0; i < films; ++i)
            {
                const std::int64_t roll = i == 0 ? 0 : uniform_i64(ctx.rng(), 0, 99); // the story goes on first
                const FilmRelation relation = roll < 80 ? FilmRelation::Sequel : (roll < 88 ? FilmRelation::Prequel : FilmRelation::SpinOff);
                StudioArgs plan;
                plan.franchise_id = series.id;
                plan.phase_id = all.phase_id;
                plan.follows_id = follows;
                plan.relation = relation_code(relation);
                plan.title = second_title(ctx.rng(), root, relation, series.films + 1 + i, "");
                if (!does(StudioAction::PlanFilm, plan, r)) return false;
                if (!r.ok) continue;
                all.assignments.emplace_back(r.entity_id, quarter);
                if (relation == FilmRelation::Sequel) follows = r.entity_id;
                quarter = quarter_of(quarter + kNpcPhaseGapDays * kDay);
            }
            if (!does(StudioAction::AnnouncePhase, all, r)) return false;
            announced = r.ok;
            return true;
        }

        /** T7.10: a film in which two series meet has something of both, where people like the mix. */
        bool crossover_genres(StudioContext& ctx, std::int64_t follows_id, std::int64_t partner_id, std::string& genre, std::string& second, std::string* e)
        {
            std::string other;
            {
                Sql q(ctx.conn(),
                    "SELECT x.genre_code,(SELECT o.genre_code FROM franchise_film o WHERE o.franchise_id=?2 AND o.dropped_at IS NULL ORDER BY o.relation='original' DESC,o.id LIMIT 1) FROM franchise_film x WHERE x.id=?1;");
                q.i(follows_id).i(partner_id);
                if (q.next())
                {
                    genre = q.col_t(0);
                    other = q.col_t(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t gain = -1;
            if (!other.empty() && other != genre && !mix_gain(ctx.conn(), genre, other, gain, e)) return false;
            if (gain >= 0) second = other;
            else genre.clear(); // both genres of the film it follows
            return true;
        }

        /** A new film in an own franchise, started at once; a crossover with another studio waits for its permission. */
        bool npc_next_film(StudioContext& ctx, std::int64_t company_id, const Series& series, const std::string& budget_tier, bool& started, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
            FilmPlan plan;
            plan.franchise_id = series.id;
            plan.follows_id = series.newest_film;
            plan.relation = roll < 68 ? FilmRelation::Sequel : (roll < 77 ? FilmRelation::Prequel : (roll < 86 ? FilmRelation::SpinOff : FilmRelation::Crossover));
            if (now - series.last_opening > kNpcRebootYears * kYear)
            {
                plan.relation = FilmRelation::Reboot;
                plan.follows_id = 0;
            }
            std::optional<Franchise> partner;
            std::string root, other;
            if (!root_title(conn, series.id, root, e)) return false;
            if (plan.relation == FilmRelation::Crossover)
            {
                std::vector<std::int64_t> candidates;
                Sql q(conn,
                    "SELECT f.id FROM franchise f JOIN company co ON co.id=f.owner_id WHERE f.id<>?1 AND co.status='active' AND f.standing>=5500 AND NOT EXISTS("
                    "SELECT 1 FROM crossover_talk t WHERE t.franchise_id=f.id AND t.asker_id=?2 AND t.opened_at>?3) ORDER BY f.owner_id=?2 DESC,f.standing DESC,f.id LIMIT 5;");
                q.i(series.id).i(company_id).i(now - kCrossoverRetryDays * kDay);
                while (q.next()) candidates.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
                if (candidates.empty()) plan.relation = FilmRelation::Sequel;
                else
                {
                    plan.partner_id = candidates[uniform_index(ctx.rng(), candidates.size())];
                    if (!load_franchise(conn, plan.partner_id, partner, e) || !root_title(conn, plan.partner_id, other, e)) return false;
                }
            }
            plan.title = second_title(ctx.rng(), root, plan.relation, series.films + 1, other);
            StudioArgs a;
            a.franchise_id = plan.franchise_id;
            a.follows_id = plan.follows_id;
            a.partner_id = plan.partner_id;
            a.relation = relation_code(plan.relation);
            a.title = plan.title;
            if (partner.has_value() && !crossover_genres(ctx, plan.follows_id, plan.partner_id, a.genre, a.second_genre, e)) return false;
            OpResult r = apply_studio_action(ctx, company_id, StudioAction::PlanFilm, a);
            if (!r.ok) return r.code == "failed" ? fail(e, r.message) : true;
            const std::int64_t film = r.entity_id;
            StudioArgs next;
            next.film_id = film;
            if (partner.has_value() && partner->owner_id != company_id)
            {
                std::int64_t fair = 0;
                studio_detail::CompanyInfo me, owner;
                if (!studio_detail::load_company(conn, company_id, me, e) || !studio_detail::load_company(conn, partner->owner_id, owner, e)) return false;
                if (!fair_fee(conn, *partner, me.reputation, fair, e)) return false;
                next.amount_minor = std::max<std::int64_t>(1, round_price(fair * uniform_i64(ctx.rng(), 75, 100) / 100, unit_of(conn, owner.currency)));
                r = apply_studio_action(ctx, company_id, StudioAction::OfferCrossover, next);
                if (r.ok) return true;
                return r.code == "failed" ? fail(e, r.message) : drop_entry(conn, film, now, e);
            }
            next.budget_tier = budget_tier;
            r = apply_studio_action(ctx, company_id, StudioAction::StartFilm, next);
            started = r.ok;
            if (r.ok) return true;
            return r.code == "failed" ? fail(e, r.message) : drop_entry(conn, film, now, e);
        }
    }

    bool npc_franchise_film(StudioContext& ctx, std::int64_t company_id, const std::string& budget_tier, bool& started, std::string* e)
    {
        started = false;
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        // 1. A plan that is ready, such as a crossover that was allowed, or a film of a phase whose quarter comes near.
        std::int64_t ready = 0;
        {
            Sql q(conn,
                "SELECT x.id FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id LEFT JOIN franchise o ON o.id=x.partner_id LEFT JOIN franchise_film b ON b.id=x.follows_id "
                "WHERE f.owner_id=?1 AND x.project_id IS NULL AND x.dropped_at IS NULL AND (x.planned_for IS NULL OR x.planned_for<=?3) AND (x.follows_id IS NULL OR b.project_id IS NOT NULL) AND (o.id IS NULL OR o.owner_id=?1 OR "
                "EXISTS(SELECT 1 FROM crossover_permit k WHERE k.film_id=x.id AND k.state='active' AND k.ends_at>?2)) ORDER BY x.planned_for IS NULL,x.planned_for,x.id LIMIT 1;");
            q.i(company_id).i(now + 120 * kDay).i(now + kNpcPhaseStartDays * kDay);
            if (q.next()) ready = q.col_i(0);
            if (!q.ok()) return q.fail_into(e);
        }
        if (ready != 0)
        {
            StudioArgs a;
            a.film_id = ready;
            a.budget_tier = budget_tier;
            const OpResult r = apply_studio_action(ctx, company_id, StudioAction::StartFilm, a);
            started = r.ok;
            return r.ok || r.code != "failed" ? true : fail(e, r.message);
        }

        // 2. A series whose audience has rested, or a hit that could become one.
        std::vector<Series> series;
        {
            Sql q(conn,
                "SELECT id,films,last_opening,newest,standing FROM (SELECT f.id AS id,f.standing AS standing,(SELECT count(*) FROM franchise_film x WHERE x.franchise_id=f.id AND x.project_id IS NOT NULL) AS films,"
                "(SELECT max(h.released_at) FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id JOIN public_release h ON h.movie_id=mv.id WHERE x.franchise_id=f.id) AS last_opening,"
                "(SELECT x.id FROM franchise_film x WHERE x.franchise_id=f.id AND x.dropped_at IS NULL ORDER BY x.continuity DESC,x.story_order DESC,x.id DESC LIMIT 1) AS newest "
                "FROM franchise f WHERE f.owner_id=?1 AND f.standing IS NOT NULL AND NOT EXISTS(SELECT 1 FROM franchise_film x LEFT JOIN project p ON p.id=x.project_id "
                "WHERE x.franchise_id=f.id AND x.dropped_at IS NULL AND (x.project_id IS NULL OR p.stage NOT IN('catalogue')))) "
                "WHERE last_opening<=?2 AND newest IS NOT NULL AND (standing>=?3 OR last_opening<=?4) ORDER BY standing DESC,id LIMIT 3;");
            q.i(company_id).i(now - kNpcRestDays * kDay).i(kNpcMinStanding).i(now - kNpcRebootYears * kYear);
            while (q.next()) series.push_back(Series{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4)});
            if (!q.ok()) return q.fail_into(e);
        }
        std::vector<std::pair<std::int64_t, std::string>> hits;
        {
            Sql q(conn,
                "SELECT mv.id,mv.title FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=? AND p.stage='catalogue' "
                "AND h.audience_score>=? AND h.admissions>=? AND h.released_at BETWEEN ? AND ? AND NOT EXISTS(SELECT 1 FROM franchise_film x WHERE x.project_id=p.id) "
                "ORDER BY h.audience_score DESC,h.admissions DESC,mv.id LIMIT 3;");
            q.i(company_id).i(kNpcHitScore).i(kNpcHitAdmissions).i(now - 5 * kYear).i(now - kNpcRestDays * kDay);
            while (q.next()) hits.emplace_back(q.col_i(0), q.col_t(1));
            if (!q.ok()) return q.fail_into(e);
        }
        if (series.empty() && hits.empty()) return true;
        const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
        if (!series.empty() && roll < kNpcNextFilmPct)
        {
            const Series& next = series[uniform_index(ctx.rng(), series.size())];
            if (next.standing >= kNpcPhaseStanding && next.films >= kNpcPhaseSeries && now - next.last_opening <= kNpcRebootYears * kYear && uniform_i64(ctx.rng(), 0, 99) < kNpcPhasePct)
            {
                bool announced = false;
                if (!npc_new_phase(ctx, company_id, next, announced, e)) return false;
                if (announced) return true; // the studio makes something else in the meantime
            }
            return npc_next_film(ctx, company_id, next, budget_tier, started, e);
        }
        if (hits.empty() || roll < kNpcNextFilmPct || roll >= kNpcNextFilmPct + kNpcFoundPct) return true;

        const auto& hit = hits[uniform_index(ctx.rng(), hits.size())];
        studio_detail::CompanyInfo c;
        if (!studio_detail::load_company(conn, company_id, c, e)) return false;
        StudioArgs a;
        a.movie_id = hit.first;
        a.title = series_name(ctx.rng(), hit.second);
        if (!free_name(conn, a.title, e)) return false;
        Gender star = Gender::Any;
        {
            Sql q(conn, "SELECT p.gender FROM movie_credit mc JOIN person p ON p.id=mc.person_id WHERE mc.movie_id=? AND mc.role_kind='lead_actor' AND mc.billing_order=1 AND p.gender IS NOT NULL LIMIT 1;");
            q.i(hit.first);
            if (q.next()) parse_gender(q.col_t(0), star);
            if (!q.ok()) return q.fail_into(e);
        }
        a.hero = make_person_name(ctx.rng(), name_style_of_market(conn, c.home_market_id), star);
        const OpResult r = apply_studio_action(ctx, company_id, StudioAction::CreateFranchise, a);
        if (!r.ok) return r.code == "failed" ? fail(e, r.message) : true;
        Series fresh;
        fresh.id = r.entity_id;
        fresh.films = 1;
        fresh.last_opening = now;
        return npc_next_film(ctx, company_id, fresh, budget_tier, started, e);
    }

    // =====================================================================
    // Events
    // =====================================================================

    namespace
    {
        bool npc_does(StudioContext& ctx, std::int64_t company_id, StudioAction action, const StudioArgs& args, const Talk& talk, std::string* e)
        {
            const OpResult r = apply_studio_action(ctx, company_id, action, args);
            if (r.ok) return true;
            return r.code == "failed" ? fail(e, r.message) : end_talk(ctx, talk, "withdrawn", r.message, e);
        }

        bool handle_crossover_turn(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            std::optional<Talk> talk;
            Offer o;
            if (!load_talk(conn, ectx.event().subject_id.value_or(0), talk, e)) return false;
            if (!talk.has_value() || talk->status != "open") return true;
            if (!latest_offer(conn, talk->id, o, e)) return false;
            const std::int64_t me = talk->side(talk->awaiting);
            if (payload_revision(ectx.event().payload_json) != o.revision || me == ctx.state().player_company_id) return true;
            std::optional<Franchise> partner;
            Sides s;
            std::int64_t fair = 0, mine = 0, before = 0;
            if (!load_franchise(conn, talk->franchise_id, partner, e) || !load_sides(conn, talk->owner_id, talk->asker_id, s, e) || !fair_fee(conn, *partner, s.asker.reputation, fair, e) ||
                !offers_from(conn, talk->id, talk->awaiting.c_str(), mine, before, e))
            {
                return false;
            }
            StudioArgs a;
            a.negotiation_id = talk->id;
            const std::int64_t unit = unit_of(conn, s.owner.currency);
            if (talk->awaiting == "owner")
            {
                const std::int64_t limit = std::max<std::int64_t>(1, scaled(fair, talk->mood, 10'000));
                if (!s.owner.active) return npc_does(ctx, me, StudioAction::DeclineCrossover, a, *talk, e);
                if (o.fee >= limit) return npc_does(ctx, me, StudioAction::AcceptCrossover, a, *talk, e);
                if (o.is_final || mine >= kCrossoverRounds || o.fee < limit * 40 / 100) return npc_does(ctx, me, StudioAction::DeclineCrossover, a, *talk, e);
                a.amount_minor = std::max<std::int64_t>(o.fee, round_price(mine == 0 ? limit * 115 / 100 : limit, unit));
                if (mine > 0 && a.amount_minor >= before) return npc_does(ctx, me, StudioAction::DeclineCrossover, a, *talk, e);
                return npc_does(ctx, me, StudioAction::OfferCrossover, a, *talk, e);
            }
            std::int64_t cash = 0;
            if (!pc::available_cash(conn, me, s.asker.currency, cash, e)) return false;
            const std::int64_t purse = s.to_owner(std::max<std::int64_t>(0, cash) * 40 / 100);
            const std::int64_t most = std::min(scaled(fair, talk->mood * 12 / 10, 10'000), purse);
            if (o.fee <= most) return npc_does(ctx, me, StudioAction::AcceptCrossover, a, *talk, e);
            a.amount_minor = round_price(most, unit);
            if (o.is_final || mine >= kCrossoverRounds || a.amount_minor <= before || a.amount_minor <= 0) return npc_does(ctx, me, StudioAction::DeclineCrossover, a, *talk, e);
            return npc_does(ctx, me, StudioAction::OfferCrossover, a, *talk, e);
        }

        bool handle_crossover_lapse(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            std::optional<Talk> talk;
            Offer o;
            if (!load_talk(ctx.conn(), ectx.event().subject_id.value_or(0), talk, e)) return false;
            if (!talk.has_value() || talk->status != "open") return true;
            if (!latest_offer(ctx.conn(), talk->id, o, e)) return false;
            if (payload_revision(ectx.event().payload_json) != o.revision) return true;
            std::optional<Franchise> partner;
            std::optional<Entry> x;
            if (!load_franchise(ctx.conn(), talk->franchise_id, partner, e) || !load_entry(ctx.conn(), talk->film_id, x, e) ||
                !end_talk(ctx, *talk, "expired", "The offer was not answered in time.", e))
            {
                return false;
            }
            const std::int64_t player = ctx.state().player_company_id;
            if (player != talk->owner_id && player != talk->asker_id) return true;
            return ctx.notify_player(player, "franchise.crossover_lapsed", "Crossover talks about " + partner->name + " ended", "The last offer for \"" + x->title + "\" was not answered in time.",
                                     payload(x->franchise_id, x->id, talk->id), e);
        }

        bool handle_crossover_end(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            std::int64_t film = 0, holder = 0, franchise = 0;
            {
                Sql q(conn, "SELECT film_id,holder_id,franchise_id FROM crossover_permit WHERE id=? AND state='active';");
                q.i(ectx.event().subject_id.value_or(0));
                if (!q.next()) return q.ok() ? true : q.fail_into(e);
                film = q.col_i(0);
                holder = q.col_i(1);
                franchise = q.col_i(2);
            }
            Sql u(conn, "UPDATE crossover_permit SET state='ended' WHERE id=?;");
            u.i(*ectx.event().subject_id);
            if (!u.exec(e)) return false;
            std::optional<Entry> x;
            std::optional<Franchise> partner;
            if (!load_entry(conn, film, x, e) || !load_franchise(conn, franchise, partner, e)) return false;
            if (holder != ctx.state().player_company_id) return drop_entry(conn, film, ctx.now(), e); // a rival gives up a plan it never started
            return ctx.notify_player(holder, "franchise.permit_ended", "Permission ended: " + partner->name,
                                     "\"" + x->title + "\" did not get its green light in time, so you may no longer use the characters of " + partner->name + ". Ask " + partner->owner + " again.",
                                     payload(x->franchise_id, x->id), e);
        }
    }

    void register_franchise_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventCrossoverTurn, &handle_crossover_turn);
        calendar.register_handler(kEventCrossoverLapse, &handle_crossover_lapse);
        calendar.register_handler(kEventCrossoverEnd, &handle_crossover_end);
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    bool ensure_franchises(SqliteConnection& conn, bool new_world, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "Franchise setup failed: " + why);
        };
        std::string e;
        std::int64_t have = 0;
        {
            Sql q(conn, "SELECT count(*) FROM rule_version WHERE id=?;");
            q.i(kRuleFranchise);
            if (!q.one(have, &e)) return abort(e);
        }
        if (have > 0)
        {
            conn.execute("ROLLBACK;");
            return true;
        }
        {
            std::string config = "{\"known_pct\":" + num(kFranchiseKnownPct) + ",\"hopes_pct\":" + num(kFranchiseHopesPct) + ",\"relations\":{";
            for (FilmRelation r : kAllRelations)
            {
                config += std::string(r == FilmRelation::Original ? "" : ",") + "\"" + relation_code(r) + "\":{\"pull_pct\":" + num(relation_pull_pct(r)) + ",\"weight_pct\":" +
                          num(standing_weight_pct(r)) + ",\"fatigue_pct\":" + num(relation_fatigue_pct(r)) + "}";
            }
            config += "},\"plan\":{\"hopes\":" + num(kPlannedHopes) + ",\"dropped\":" + num(kDroppedPlanCost) + "},\"fatigue\":{\"days\":" + num(kFatigueDays) + ",\"max\":" + num(kFatigueMax) +
                      ",\"cap\":" + num(kFatigueCap) + ",\"partner_pct\":" + num(kPartnerFatiguePct) + "},\"cast\":{\"returning\":" + num(kReturningLead) + ",\"recast_lead\":" +
                      num(kRecastLead) + ",\"recast_supporting\":" + num(kRecastSupporting) + "},\"teaser\":{\"budget_pct\":" + num(kTeaserPct) + ",\"cameo_fee_pct\":" + num(kCameoFeePct) +
                      ",\"max\":" + num(kMaxBuzz) + "},\"crossover\":{\"base\":" + num(kCrossoverBaseTickets) + ",\"admissions_bp\":" + num(kCrossoverAdmissionsBp) + ",\"max\":" +
                      num(kCrossoverMaxTickets) + ",\"months\":" + num(kCrossoverMonths) + ",\"rounds\":" + num(kCrossoverRounds) + ",\"trust_bp\":[" + num(crossover_trust_bp(0)) + "," +
                      num(crossover_trust_bp(10'000)) + "]},\"quality\":\"unchanged\",\"inputs\":\"public_facts\"}";
            Sql ins(conn, "INSERT INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
            ins.i(kRuleFranchise).t("franchises").t(kFranchiseVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
            if (!ins.exec(&e)) return abort(e);
        }
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);

        // Runs of well-liked films of one studio, genre and language, one to seven years apart.
        struct Old
        {
            std::int64_t movie, project, studio, market, released, score, lead;
            std::string title, genre;
            Gender star = Gender::Any; // whoever led it
        };
        std::map<std::pair<std::int64_t, std::string>, std::vector<Old>> shelves;
        std::int64_t films = 0;
        {
            Sql q(conn,
                "SELECT mv.id,p.id,p.lead_company_id,co.home_market_id,h.released_at,h.audience_score,(SELECT mc.person_id FROM movie_credit mc WHERE mc.movie_id=mv.id AND mc.role_kind='lead_actor' "
                "AND mc.billing_order=1),mv.title,mv.genre_code FROM historical_release h JOIN movie mv ON mv.id=h.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id "
                "ORDER BY h.released_at,mv.id;");
            while (q.next())
            {
                ++films;
                Old o{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_i(6), q.col_t(7), q.col_t(8)};
                if (o.score >= kHistoryMinScore && o.genre != "documentary" && o.lead != 0) shelves[{o.studio, o.genre}].push_back(std::move(o));
            }
            if (!q.ok()) return abort(q.error());
        }
        for (auto& [key, shelf] : shelves)
        {
            for (Old& o : shelf)
            {
                std::string name;
                std::int64_t home = 0;
                Sql q(conn, "SELECT name,home_market_id FROM person WHERE id=?;");
                q.i(o.lead);
                if (q.next())
                {
                    name = q.col_t(0);
                    home = q.col_i(1);
                }
                if (!q.ok()) return abort(q.error());
                o.star = gender_of(state.seed, o.lead, name, name_style_of_market(conn, home)); // what everybody is given later in the setup
            }
        }
        std::vector<std::vector<Old>> runs;
        for (auto& [key, shelf] : shelves)
        {
            std::vector<Old> run;
            for (const Old& o : shelf)
            {
                if (!run.empty() && o.released - run.back().released < 330 * kDay) continue;
                if (!run.empty() && o.released - run.back().released > 7 * kYear)
                {
                    if (run.size() > 1U) break;
                    run.clear();
                }
                if (run.size() < 5U) run.push_back(o);
            }
            if (run.size() > 1U) runs.push_back(std::move(run));
        }
        core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "t6.franchises", 0U));
        const std::int64_t wanted = std::min(clampv(films / kHistoryFilmsPerFranchise, 1, kHistoryMaxFranchises), static_cast<std::int64_t>(runs.size()));
        for (std::int64_t i = 0; i < wanted; ++i)
        {
            const std::uint32_t at = uniform_index(rng, runs.size());
            const std::vector<Old> run = runs[at];
            runs.erase(runs.begin() + at);
            const Old& first = run.front();
            std::string name = series_name(rng, first.title);
            if (!free_name(conn, name, &e)) return abort(e);
            const std::string hero = make_person_name(rng, name_style_of_market(conn, first.market), first.star);
            Sql ins(conn, "INSERT INTO franchise(name,theme,owner_id,origin,created_at,standing,rule_version_id) VALUES(?,'',?,'generated_history',?,NULL,?);");
            ins.t(name).i(first.studio).i(first.released).i(kRuleFranchise);
            if (!ins.exec(&e)) return abort(e);
            const std::int64_t id = pc::last_insert_id(conn);
            std::int64_t character = 0, before = 0;
            if (!add_character(conn, id, hero, first.released, character, &e)) return abort(e);
            for (std::size_t k = 0; k < run.size(); ++k)
            {
                const Old& o = run[k];
                std::string title = o.title;
                if (new_world && k > 0)
                {
                    title = second_title(rng, first.title, FilmRelation::Sequel, static_cast<std::int64_t>(k) + 1, "");
                    Sql m(conn, "UPDATE movie SET title=? WHERE id=?;");
                    m.t(title).i(o.movie);
                    Sql p(conn, "UPDATE project SET working_title=? WHERE id=?;");
                    p.t(title).i(o.project);
                    if (!m.exec(&e) || !p.exec(&e)) return abort(e);
                }
                Sql film(conn,
                    "INSERT INTO franchise_film(franchise_id,relation,follows_id,continuity,story_order,title,genre_code,created_at,announced_at,project_id) VALUES(?,?,?,1,?,?,?,?,?,?);");
                film.i(id).t(k == 0 ? "original" : "sequel").opt(before != 0 ? std::optional<std::int64_t>(before) : std::nullopt).i(static_cast<std::int64_t>(k) + 1).t(title).t(o.genre)
                    .i(o.released).i(o.released).i(o.project);
                if (!film.exec(&e)) return abort(e);
                before = pc::last_insert_id(conn);
                std::string note;
                // A film led by a woman was not about the man of the first one, nor the other way round.
                if ((o.star == first.star && !add_appearance(conn, o.movie, character, o.lead, "lead_actor", 1, &e)) || !franchise_judged(conn, o.movie, o.score * 100, o.released, note, &e)) return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
