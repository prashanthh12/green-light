#include "cast_size.h"
#include "coproductions.h"
#include "crew.h"
#include "film_dates.h"
#include "film_plan.h"
#include "people_traits.h"
#include "publicity.h"
#include "studio_operations.h"

#include "exchange_rates.h"
#include "premium_formats.h"
#include "ancillary_rights.h"
#include "franchises.h"
#include "long_term.h"
#include "media.h"
#include "streaming_rights.h"
#include "release_operations.h"
#include "rereleases.h"
#include "studio_economy.h"

#include "../../core/hash/fnv1a.h"
#include "../../core/calendar/civil_calendar.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "world_data_pack.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>

/*
 * NPC studio decisions and the monthly talent pitches (ADR 0006 sections 3 and 8).
 *
 * An NPC studio sees what a real studio would: public popularity and track
 * records, asking fees, its own script estimates and finances. It never reads
 * hidden talent attributes or hidden quality. Every action goes through
 * apply_studio_action, the same validated path as the player's commands.
 */

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace studio_detail;

    namespace
    {
        namespace cal = core::calendar;

        constexpr std::int64_t kPitchesPerReviewMax = 3;
        constexpr std::int64_t kPitchOpenDays = 30;
        constexpr std::int64_t kCandidatePool = 40;

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        std::string num(std::int64_t v) { return std::to_string(v); }

        struct Profile
        {
            std::int64_t risk = 5000;
            std::int64_t focus = 5000;
            std::string genre1;
            std::string genre2;
            std::int64_t slate = 1;
        };

        bool load_profile(SqliteConnection& conn, std::int64_t company_id, std::optional<Profile>& out, std::string* e)
        {
            out.reset();
            Sql q(conn, "SELECT risk_appetite,quality_focus,genre_primary,genre_secondary,slate_target FROM studio_profile WHERE company_id=?;");
            q.i(company_id);
            if (q.next()) out = Profile{q.col_i(0), q.col_i(1), q.col_t(2), q.col_t(3), q.col_i(4)};
            return q.ok() ? true : q.fail_into(e);
        }

        BudgetTier tier_for_popularity(std::int64_t pop)
        {
            if (pop < 1500) return BudgetTier::Micro;
            if (pop < 3500) return BudgetTier::Low;
            if (pop < 6000) return BudgetTier::Mid;
            if (pop < 8500) return BudgetTier::High;
            return BudgetTier::Tentpole;
        }

        /** Rough all-in cost of a tier: production budget plus a typical talent package. */
        std::int64_t all_in_estimate(std::int64_t budget) { return budget * 16 / 10; }

        // ------------------------------------------------------------ pitches

        struct StudioPick
        {
            std::int64_t id;
            std::int64_t weight;
        };

        std::int64_t pick_weighted(core::random::RandomEngine& rng, const std::vector<StudioPick>& pool)
        {
            std::int64_t total = 0;
            for (const StudioPick& s : pool) total += s.weight;
            if (total <= 0) return 0;
            std::int64_t roll = uniform_i64(rng, 0, total - 1);
            for (const StudioPick& s : pool)
            {
                if (roll < s.weight) return s.id;
                roll -= s.weight;
            }
            return pool.back().id;
        }

        bool director_is_free(SqliteConnection& conn, std::int64_t person_id, std::int64_t now, bool& out, std::string* e)
        {
            Sql q(conn,
                "SELECT 1 FROM resource_reservation WHERE person_id=? AND state='active' AND exclusive=1 AND ends_at>? "
                "UNION ALL SELECT 1 FROM talent_offer WHERE person_id=? AND status='pending' "
                "UNION ALL SELECT 1 FROM project_pitch WHERE director_person_id=? AND status='pending' LIMIT 1;");
            q.i(person_id).i(now).i(person_id).i(person_id);
            out = !q.next();
            return q.ok() ? true : q.fail_into(e);
        }

        struct PitchDraft
        {
            std::int64_t director = 0;
            std::optional<std::int64_t> writer;
            std::string title;
            std::string genre;
            std::string second_genre;
            std::string logline;
            std::string tier;
            std::int64_t attempt = 1;
            std::optional<std::int64_t> previous;
        };

        bool insert_pitch(StudioContext& ctx, const PitchDraft& d, std::int64_t to_company, bool& player_pitched, std::string* e)
        {
            Sql ins(ctx.conn(),
                "INSERT INTO project_pitch(director_person_id,writer_person_id,title,genre_code,second_genre_code,logline,budget_tier,to_company_id,attempt,"
                "status,proposed_at,previous_pitch_id) VALUES(?,?,?,?,NULLIF(?,''),?,?,?,?,'pending',?,?);");
            ins.i(d.director).opt(d.writer).t(d.title).t(d.genre).t(d.second_genre).t(d.logline).t(d.tier).i(to_company).i(d.attempt).i(ctx.now()).opt(d.previous);
            if (!ins.exec(e)) return false;
            const std::int64_t pitch_id = pc::last_insert_id(ctx.conn());
            if (to_company != ctx.state().player_company_id) return true;
            player_pitched = true;
            std::string director;
            {
                Sql q(ctx.conn(), "SELECT name FROM person WHERE id=?;");
                q.i(d.director);
                if (q.next()) director = q.col_t(0);
                if (!q.ok()) return q.fail_into(e);
            }
            return ctx.notify_player(to_company, "pitch_received", director + " pitches \"" + d.title + "\"",
                d.logline + " Suggested scale: " + d.tier + " budget." + (d.writer.has_value() ? " A writer is attached." : "") +
                " The pitch stays open for " + num(kPitchOpenDays) + " days.",
                "{\"pitch_id\":" + num(pitch_id) + "}", e);
        }

        bool run_pitches(StudioContext& ctx, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now();
            std::vector<StudioPick> studios;
            {
                Sql q(conn,
                    "SELECT c.id,c.reputation FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' "
                    "WHERE c.status='active' ORDER BY c.id;");
                while (q.next()) studios.push_back({q.col_i(0), 1000 + q.col_i(1)});
                if (!q.ok()) return q.fail_into(e);
            }
            if (studios.empty()) return true;
            bool player_pitched = false;
            std::set<std::int64_t> pitched_now;

            // Unanswered pitches lapse; a declined or lapsed pitch moves on to another studio (max 3 attempts).
            Sql lapse(conn, "UPDATE project_pitch SET status='expired',responded_at=? WHERE status='pending' AND proposed_at<=?;");
            lapse.i(now).i(now - days(kPitchOpenDays));
            if (!lapse.exec(e)) return false;
            std::vector<PitchDraft> retries;
            std::vector<std::int64_t> retry_ids;
            {
                Sql q(conn,
                    "SELECT p.id,p.director_person_id,p.writer_person_id,p.title,p.genre_code,p.logline,p.budget_tier,p.attempt,COALESCE(p.second_genre_code,'') FROM project_pitch p "
                    "WHERE p.status IN('declined','expired') AND p.attempt<? AND p.chain_closed=0 "
                    "AND NOT EXISTS(SELECT 1 FROM project_pitch n WHERE n.previous_pitch_id=p.id) ORDER BY p.id;");
                q.i(kPitchAttempts);
                while (q.next())
                {
                    PitchDraft d;
                    d.director = q.col_i(1);
                    d.writer = q.col_opt(2);
                    d.title = q.col_t(3);
                    d.genre = q.col_t(4);
                    d.logline = q.col_t(5);
                    d.tier = q.col_t(6);
                    d.attempt = q.col_i(7) + 1;
                    d.previous = q.col_i(0);
                    d.second_genre = q.col_t(8);
                    retries.push_back(d);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (PitchDraft& d : retries)
            {
                bool free = false;
                {
                    Sql q(conn, "SELECT 1 FROM person WHERE id=? AND status='active' AND (stops_at IS NULL OR stops_at>?);");
                    q.i(d.director).i(now);
                    free = q.next();
                    if (!q.ok()) return q.fail_into(e);
                }
                if (free && !director_is_free(conn, d.director, now, free, e)) return false;
                if (d.writer.has_value())
                {
                    bool stopped = false;
                    if (!takes_no_new_work(conn, *d.writer, now, stopped, e)) return false;
                    if (stopped) d.writer.reset(); // the idea goes on without them
                }
                std::set<std::int64_t> tried;
                for (std::optional<std::int64_t> walk = d.previous; walk.has_value();)
                {
                    Sql q(conn, "SELECT to_company_id,previous_pitch_id FROM project_pitch WHERE id=?;");
                    q.i(*walk);
                    walk.reset();
                    if (q.next())
                    {
                        tried.insert(q.col_i(0));
                        walk = q.col_opt(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                std::vector<StudioPick> pool;
                for (const StudioPick& s : studios)
                {
                    const bool player = s.id == ctx.state().player_company_id;
                    if (tried.count(s.id) == 0U && pitched_now.count(s.id) == 0U && !(player && player_pitched)) pool.push_back(s);
                }
                if (!free || pool.empty())
                {
                    // Nobody left to pitch to (or the director is busy): the chain ends here.
                    Sql end(conn, "UPDATE project_pitch SET chain_closed=1 WHERE id=?;");
                    end.i(*d.previous);
                    if (!end.exec(e)) return false;
                    continue;
                }
                const std::int64_t to = pick_weighted(ctx.rng(), pool);
                pitched_now.insert(to);
                if (!insert_pitch(ctx, d, to, player_pitched, e)) return false;
            }

            // Fresh pitches from available directors.
            std::vector<std::int64_t> directors;
            {
                Sql q(conn,
                    "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='director' "
                    "WHERE p.status='active' AND (p.stops_at IS NULL OR p.stops_at>?) ORDER BY p.id;");
                q.i(now);
                while (q.next()) directors.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            std::vector<std::int64_t> writers;
            {
                Sql q(conn,
                    "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession='writer' "
                    "WHERE p.status='active' AND (p.stops_at IS NULL OR p.stops_at>?) ORDER BY p.id;");
                q.i(now);
                while (q.next()) writers.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            const std::int64_t wanted = std::min<std::int64_t>(kPitchesPerReviewMax, 1 + static_cast<std::int64_t>(studios.size()) / 10);
            const auto& genres = genre_catalogue();
            for (std::int64_t i = 0; i < wanted && !directors.empty(); ++i)
            {
                const std::uint32_t at = uniform_index(ctx.rng(), directors.size());
                const std::int64_t director = directors[at];
                directors.erase(directors.begin() + at);
                bool free = false;
                if (!director_is_free(conn, director, now, free, e)) return false;
                if (!free) continue;

                std::vector<StudioPick> pool;
                for (const StudioPick& s : studios)
                {
                    const bool player = s.id == ctx.state().player_company_id;
                    if (pitched_now.count(s.id) == 0U && !(player && player_pitched)) pool.push_back(s);
                }
                if (pool.empty()) break;
                const std::int64_t to = pick_weighted(ctx.rng(), pool);
                pitched_now.insert(to);

                PitchDraft d;
                d.director = director;
                const std::int64_t with_writer = uniform_i64(ctx.rng(), 0, 1);
                if (with_writer == 1 && !writers.empty()) d.writer = writers[uniform_index(ctx.rng(), writers.size())];
                const auto& g = genres[uniform_index(ctx.rng(), genres.size())];
                d.genre = g.code;
                {
                    // Which films mix two genres comes from a dice of its own, so the rest of the world stays as it was (T7.9).
                    core::random::RandomEngine mix(core::hash::derive_seed32(ctx.state().seed, "t7.mix.pitch", static_cast<std::uint64_t>(director * 1'000'003 + now)));
                    if (!choose_second_genre(conn, mix, d.genre, "", d.second_genre, e)) return false;
                }
                d.title = make_movie_title(ctx.rng());
                d.logline = make_logline(ctx.rng(), g.name);
                CompanyInfo c;
                if (!load_company(conn, to, c, e)) return false;
                std::int64_t pop = 0;
                if (!person_popularity(conn, director, c.home_market_id, pop)) return fail(e, conn.last_error());
                d.tier = budget_tier_name(tier_for_popularity(pop));
                if (!insert_pitch(ctx, d, to, player_pitched, e)) return false;
            }
            return true;
        }

        // ------------------------------------------------------------ casting

        /** Public talent information, read once per review (popularity and records do not change within it). */
        struct TalentMarket
        {
            std::vector<std::int64_t> actors;
            std::vector<std::int64_t> directors;
            std::vector<std::int64_t> writers;
            std::map<std::string, std::vector<std::int64_t>> crew;     // by profession (T6.10)
            std::unordered_map<std::int64_t, std::int64_t> popularity; // key person * 4096 + market
            std::unordered_map<std::int64_t, std::int64_t> track;      // person -> public track record
            std::unordered_map<std::int64_t, std::int64_t> home;       // person -> market they live in
            std::unordered_map<std::int64_t, Gender> gender;
            std::unordered_map<std::int64_t, std::vector<std::string>> known_for; // person -> the genres they are at home in
            MoneyByMarket money;
            std::map<std::int64_t, std::int64_t> yearly; // market -> tickets sold there in a year
            std::map<std::int64_t, std::int64_t> level;  // market -> what people ask there, next to the largest industries
            std::int64_t scale = kOldMoneyScale;         // how large amounts of money are (ADR 0019)

            const std::vector<std::int64_t>& of(const std::string& profession) const
            {
                const auto it = crew.find(profession);
                if (it != crew.end()) return it->second;
                return profession == "director" ? directors : profession == "writer" ? writers : actors;
            }
            std::int64_t pop(std::int64_t person, std::int64_t market) const
            {
                const auto it = popularity.find(person * 4096 + market);
                return it == popularity.end() ? 0 : it->second;
            }
            /** What a person asks a studio for, as in talent_quote; `ticket` is a ticket in the studio's money. */
            std::int64_t asks(const std::string& role_kind, std::int64_t person, std::int64_t record, std::int64_t studio_home, std::int64_t ticket) const
            {
                const std::int64_t here = asking_tickets(role_kind, pop(person, studio_home), record, scale);
                if (!realistic(scale)) return here * ticket_for(person, studio_home, ticket);
                const std::int64_t paid_here = here * level.at(studio_home) / 10'000 * ticket;
                const auto at = home.find(person);
                if (at == home.end() || at->second == studio_home) return paid_here;
                const std::int64_t there = std::max(here, asking_tickets(role_kind, pop(person, at->second), record, scale)) * level.at(at->second) / 10'000;
                return std::max(paid_here, tickets_paid_in(there, money.at(at->second), money.at(studio_home)));
            }
            /** A ticket in the money of a studio's home, at the better of the prices there and where the person lives. */
            std::int64_t ticket_for(std::int64_t person, std::int64_t studio_home, std::int64_t home_ticket) const
            {
                const auto at = home.find(person);
                if (at == home.end() || at->second == studio_home) return home_ticket;
                return std::max(home_ticket, tickets_paid_in(1, money.at(at->second), money.at(studio_home)));
            }
            bool can_play(std::int64_t person, Gender part) const
            {
                const auto it = gender.find(person);
                return part == Gender::Any || (it != gender.end() && it->second == part);
            }
            std::int64_t home_in(std::int64_t person, const ProjectInfo& film) const
            {
                const auto it = known_for.find(person);
                return it == known_for.end() ? 0 : at_home_bp(it->second, film.genre, film.second_genre);
            }
            std::int64_t record(std::int64_t person) const
            {
                const auto it = track.find(person);
                return it == track.end() ? track_from(0, 0) : it->second;
            }
        };

        bool load_talent_market(SqliteConnection& conn, std::int64_t now, TalentMarket& m, std::string* e)
        {
            bool by_country = false;
            for (const char* profession : kCrewRoles) m.crew[profession];
            if (!load_market_money(conn, m.money, e) || !money_scale(conn, m.scale, e) || !real_countries(conn, by_country, e)) return false;
            {
                Sql q(conn,
                    "SELECT m.id,s.population/1000*s.admissions_per_capita_milli/10000*s.demand_index FROM market m JOIN market_snapshot s "
                    "ON s.market_id=m.id AND s.at_minute=(SELECT max(y.at_minute) FROM market_snapshot y WHERE y.market_id=m.id);");
                while (q.next())
                {
                    m.yearly[q.col_i(0)] = q.col_i(1);
                    m.level[q.col_i(0)] = by_country ? pay_level_bp(q.col_i(1)) : 10'000;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT f.person_id,f.profession,p.home_market_id FROM person_profession f JOIN person p ON p.id=f.person_id "
                    "WHERE p.status='active' AND (p.stops_at IS NULL OR p.stops_at>?) ORDER BY f.person_id;");
                q.i(now);
                while (q.next())
                {
                    const std::string prof = q.col_t(1);
                    m.home[q.col_i(0)] = q.col_i(2);
                    if (prof == "actor") m.actors.push_back(q.col_i(0));
                    else if (prof == "director") m.directors.push_back(q.col_i(0));
                    else if (prof == "writer") m.writers.push_back(q.col_i(0));
                    else if (const auto at = m.crew.find(prof); at != m.crew.end()) at->second.push_back(q.col_i(0));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT id,gender FROM person WHERE status='active' AND gender IS NOT NULL;");
                while (q.next())
                {
                    Gender g = Gender::Any;
                    if (parse_gender(q.col_t(1), g)) m.gender[q.col_i(0)] = g;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT person_id,genre_code FROM person_speciality ORDER BY person_id,place;");
                while (q.next()) m.known_for[q.col_i(0)].push_back(q.col_t(1));
                if (!q.ok()) return q.fail_into(e);
            }
            {
                // Latest rating per person and market.
                Sql q(conn,
                    "SELECT p.id,m.id,r.rating FROM person p CROSS JOIN market m CROSS JOIN person_popularity r ON r.person_id=p.id AND r.market_id=m.id "
                    "AND r.at_minute=(SELECT max(x.at_minute) FROM person_popularity x WHERE x.person_id=p.id AND x.market_id=m.id);");
                while (q.next()) m.popularity[q.col_i(0) * 4096 + q.col_i(1)] = q.col_i(2);
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT mc.person_id,count(*),sum(h.audience_score) FROM movie_credit mc "
                    "JOIN public_release h ON h.movie_id=mc.movie_id GROUP BY mc.person_id;");
                while (q.next()) m.track[q.col_i(0)] = track_from(q.col_i(1), q.col_i(2));
                if (!q.ok()) return q.fail_into(e);
            }
            return true;
        }

        struct Candidate
        {
            std::int64_t id = 0;
            std::int64_t fee = 0;
            std::int64_t score = 0;
        };

        /** Offers one open role to the best affordable, available candidate (seeded pick among the top three). */
        bool cast_role(StudioContext& ctx, const TalentMarket& market, const CompanyInfo& c, const Profile& prof, const ProjectInfo& p,
                       std::int64_t role_id, const std::string& role_kind, std::int64_t fee_cap, std::int64_t price, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            std::int64_t start = 0, end = 0;
            role_window(p, role_kind, plan_anchor(p, ctx.now()), ctx.now(), start, end);
            const bool exclusive = role_is_exclusive(role_kind);
            const bool acting = role_kind == "lead_actor" || role_kind == "supporting_actor", crew = is_crew_role(role_kind);

            // Audiences want to see the face they know in a part, so a studio asks that person first, even for more money.
            std::int64_t returning = 0;
            if (acting && !franchise_performer(conn, role_id, returning, e)) return false;
            if (returning != 0)
            {
                std::int64_t refused = 0;
                Sql q(conn, "SELECT count(*) FROM talent_offer WHERE project_role_id=? AND person_id=? AND status<>'pending';");
                q.i(role_id).i(returning);
                if (!q.one(refused, e)) return false;
                if (refused > 0) returning = 0;
            }

            // A character of a series is who it is. Any other part is written anew for whoever the studio wants most.
            Gender written = Gender::Any, part = Gender::Any;
            if (acting)
            {
                Sql q(conn, "SELECT part_gender,EXISTS(SELECT 1 FROM project_character x WHERE x.project_role_id=project_role.id) FROM project_role WHERE id=? AND part_gender IS NOT NULL;");
                q.i(role_id);
                if (q.next())
                {
                    parse_gender(q.col_t(0), written);
                    if (q.col_i(1) != 0) part = written;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::vector<Candidate> ranked;
            for (std::int64_t person : market.of(role_profession(role_kind)))
            {
                if (!market.can_play(person, part)) continue;
                const std::int64_t pop = market.pop(person, c.home_market_id);
                const std::int64_t track = acting || crew || role_kind == "director" ? market.record(person) : 0;
                const std::int64_t fee = market.asks(role_kind, person, acting ? track : 0, c.home_market_id, price);
                if (fee > (person == returning ? fee_cap / 2 * 3 : fee_cap) || fee < kMinFeeMinor) continue;
                // Quality-focused studios weigh track record; others chase popularity. Cost always weighs in.
                const std::int64_t merit = (track * prof.focus + pop * (10000 - prof.focus)) / 10000 + kNpcAtHomeMerit * market.home_in(person, p) / 10000;
                const std::int64_t cost_pressure = fee * 3000 / std::max<std::int64_t>(1, fee_cap);
                ranked.push_back({person, fee, merit - cost_pressure + (person == returning ? 20'000 : 0)});
            }
            std::stable_sort(ranked.begin(), ranked.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });

            std::vector<Candidate> top;
            for (const Candidate& k : ranked)
            {
                // A film without a green light may still begin later: whoever has signed for one is not booked for the time right behind it (T7.19).
                Sql q(conn,
                    "SELECT (?1=1 AND EXISTS(SELECT 1 FROM resource_reservation r WHERE r.person_id=?2 AND r.state='active' AND r.exclusive=1 "
                    "AND r.starts_at<?4 AND r.project_id<>?5 AND (r.ends_at>?3 OR (SELECT w.stage FROM project w WHERE w.id=r.project_id)='development'))) "
                    "OR EXISTS(SELECT 1 FROM talent_contract t WHERE t.person_id=?2 AND t.project_id=?5 AND t.status<>'terminated') "
                    "OR EXISTS(SELECT 1 FROM talent_offer o WHERE o.person_id=?2 AND o.status='pending');");
                q.i(exclusive ? 1 : 0).i(k.id).i(start).i(end).i(p.id);
                std::int64_t busy = 0;
                if (!q.one(busy, e)) return false;
                if (busy != 0) continue;
                bool full = false;
                if (role_kind == "composer" && !composer_is_full(conn, k.id, full, e)) return false;
                if (full) continue;
                top.push_back(k);
                if (top.size() == 3U) break;
            }
            if (top.empty()) return part == Gender::Any || rewrite_rival_part(ctx, role_id, c.home_market_id, e);
            const std::int64_t weights[] = {3, 2, 1};
            std::int64_t total = 0;
            for (std::size_t i = 0; i < top.size(); ++i) total += weights[i];
            std::int64_t roll = uniform_i64(ctx.rng(), 0, total - 1);
            std::size_t pick = 0;
            while (pick + 1 < top.size() && roll >= weights[pick])
            {
                roll -= weights[pick];
                ++pick;
            }
            if (returning != 0 && top.front().id == returning) pick = 0;
            const Candidate& chosen = top[pick];
            if (!market.can_play(chosen.id, written) && !rewrite_rival_part(ctx, role_id, c.home_market_id, e)) return false;
            StudioArgs args;
            args.role_id = role_id;
            args.person_id = chosen.id;
            args.amount_minor = chosen.fee * (100 + prof.risk / 1000) / 100;
            (void)apply_studio_action(ctx, c.id, StudioAction::MakeOffer, args);
            return true;
        }

        bool develop_project(StudioContext& ctx, const TalentMarket& market, const CompanyInfo& c, const Profile& prof,
                             const ProjectInfo& p, std::int64_t price, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            StudioArgs args;
            args.project_id = p.id;
            if (ctx.now() - p.created_at > days(kNpcStaleDevelopmentDays))
            {
                (void)apply_studio_action(ctx, c.id, StudioAction::CancelProject, args);
                return true;
            }
            std::optional<std::pair<std::int64_t, std::int64_t>> estimate;
            if (!latest_script_estimate(conn, p.id, estimate, e)) return false;
            // A rewrite takes up to kRevisionDaysHi and is seen at the next monthly review; only ask for one while
            // there is still time to greenlight before the project goes stale.
            const bool time_for_rewrite =
                ctx.now() - p.created_at + days(kRevisionDaysHi + 31) < days(kNpcStaleDevelopmentDays);
            bool rewriting = p.draft_due;
            if (estimate.has_value() && !p.draft_due && p.revisions < kMaxRevisions && time_for_rewrite &&
                (estimate->first + estimate->second) / 2 < prof.focus * 8 / 10)
            {
                rewriting = apply_studio_action(ctx, c.id, StudioAction::RequestRevision, args).ok;
            }

            struct OpenRole
            {
                std::int64_t id;
                std::string kind;
                bool required;
            };
            std::vector<OpenRole> open;
            bool required_open = false;
            {
                Sql q(conn,
                    "SELECT r.id,r.role_kind,r.required FROM project_role r WHERE r.project_id=? AND r.dropped_at IS NULL "
                    "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated') ORDER BY r.id;");
                q.i(p.id);
                while (q.next())
                {
                    open.push_back({q.col_i(0), q.col_t(1), q.col_i(2) != 0});
                    required_open = required_open || q.col_i(2) != 0;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            // A large cast shares what a cast of the usual size is paid (ADR 0031).
            std::map<std::string, std::int64_t> parts;
            for (const PartRange& r : kPartRanges)
            {
                if (!count_parts(conn, p.id, r.role_kind, parts[r.role_kind], e)) return false;
            }
            for (const OpenRole& role : open)
            {
                if (!role.required && required_open) continue; // optional parts wait for the core team
                bool pending = false;
                if (!role_has_pending_offer(conn, role.id, pending, e)) return false;
                if (pending) continue;
                std::int64_t available = 0;
                if (!pc::available_cash(conn, c.id, c.currency, available, e)) return false;
                const std::int64_t share = role.kind == "director" || role.kind == "lead_actor" ? 4 : 8;
                std::int64_t cap = std::max<std::int64_t>(0, available) / 10000 * prof.risk / share;
                if (realistic(market.scale)) cap = std::min(cap, p.production_budget / 100 * (share == 4 ? kNpcStarPayPct : (is_crew_role(role.kind) ? kNpcCrewPayPct : kNpcOtherPayPct)));
                if (const PartRange* usual = part_range(role.kind); usual != nullptr && parts[role.kind] > usual->usual) cap = cap * usual->usual / parts[role.kind];
                if (!cast_role(ctx, market, c, prof, p, role.id, role.kind, cap, price, e)) return false;
            }
            if (!required_open && estimate.has_value() && !rewriting)
            {
                FilmDates dates;
                if (!dates.load(conn, p, ctx.now(), e)) return false;
                const FilmStart start = dates.from(ctx.now());
                bool talking = false; // T7.19: with a studio that may pay a part of it
                if (!npc_find_partner(ctx, c, p, talking, e)) return false;
                if (!talking && start.at != 0 && start.at <= ctx.now() + days(kRivalWaitsDays) && apply_studio_action(ctx, c.id, StudioAction::Greenlight, args).ok &&
                    (!npc_order_capture(ctx, c.id, p.id, prof.risk, e) || !npc_ask_effects(ctx, c.id, p, e)))
                {
                    return false;
                }
            }
            return true;
        }

        /** T6.10: a film in production still looks for people behind the camera and for a company that makes its effects. */
        bool complete_team(StudioContext& ctx, const TalentMarket& market, const CompanyInfo& c, const Profile& prof, ProjectInfo& p, std::int64_t price, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            if (!load_production_dates(conn, p, e)) return false;
            std::vector<std::pair<std::int64_t, std::string>> open;
            {
                Sql q(conn,
                    "SELECT r.id,r.role_kind FROM project_role r WHERE r.project_id=? AND r.role_kind IN('cinematographer','composer','editor') "
                    "AND NOT EXISTS(SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated') "
                    "AND NOT EXISTS(SELECT 1 FROM talent_offer o WHERE o.project_role_id=r.id AND o.status='pending') ORDER BY r.id;");
                q.i(p.id);
                while (q.next()) open.emplace_back(q.col_i(0), q.col_t(1));
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [role, kind] : open)
            {
                if (!role_can_be_filled(p.stage, kind)) continue;
                std::int64_t available = 0;
                if (!pc::available_cash(conn, c.id, c.currency, available, e)) return false;
                std::int64_t cap = std::max<std::int64_t>(0, available) / 10000 * prof.risk / 8;
                if (realistic(market.scale)) cap = std::min(cap, p.production_budget / 100 * kNpcCrewPayPct);
                if (!cast_role(ctx, market, c, prof, p, role, kind, cap, price, e)) return false;
            }
            std::int64_t signed_effects = 0;
            Sql q(conn, "SELECT EXISTS(SELECT 1 FROM effects_contract WHERE project_id=?1 AND status<>'cancelled') OR EXISTS(SELECT 1 FROM effects_request WHERE project_id=?1 AND status='asked');");
            q.i(p.id);
            return q.one(signed_effects, e) && (signed_effects != 0 || npc_ask_effects(ctx, c.id, p, e));
        }

        /** Whether the audience at home can carry films of this size. */
        bool carries(const TalentMarket& market, const CompanyInfo& c, BudgetTier tier)
        {
            const auto home = market.yearly.find(c.home_market_id);
            return home_carries(market.scale, home == market.yearly.end() ? kGiantHomeTickets : home->second, tier);
        }

        /** What a studio pays in all for a film of this size, with the people who make it. */
        std::int64_t whole_price(const TalentMarket& market, BudgetTier tier, std::int64_t price) { return all_in_estimate(tier_tickets(tier) * market.scale * price); }

        /** Whether a studio with this much to spend makes films of this size. */
        bool fits(const TalentMarket& market, const CompanyInfo& c, BudgetTier tier, std::int64_t price, std::int64_t spendable)
        {
            return whole_price(market, tier, price) <= spendable && carries(market, c, tier);
        }

        /** T7.2: how many films of the two largest sizes a studio has in the works. */
        struct LargeFilms
        {
            std::int64_t megas = 0, both = 0;
            bool full_for(BudgetTier t) const { return (t == BudgetTier::Mega && megas >= kMegasInWorks) || (tier_index(t) >= tier_index(BudgetTier::Tentpole) && both >= kLargeInWorks); }
        };

        bool load_large_films(SqliteConnection& conn, std::int64_t company_id, LargeFilms& out, std::string* e)
        {
            out = {};
            Sql q(conn,
                "SELECT COALESCE(sum(l.budget_tier='mega'),0),count(*) FROM project p JOIN project_plan l ON l.project_id=p.id WHERE p.lead_company_id=? AND p.origin='career' "
                "AND p.stage NOT IN('released','catalogue','cancelled') AND l.budget_tier IN('tentpole','mega');");
            q.i(company_id);
            if (q.next())
            {
                out.megas = q.col_i(0);
                out.both = q.col_i(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** T7.2: not every film of a rich studio is as large as it could be. */
        BudgetTier size_of_next(StudioContext& ctx, BudgetTier largest)
        {
            std::int64_t index = tier_index(largest), roll = uniform_i64(ctx.rng(), 0, 99);
            for (const std::int64_t pct : kSizeMixPct[static_cast<std::size_t>(index)])
            {
                if (roll < pct || index == 0) break;
                roll -= pct;
                --index;
            }
            return kAllTiers[index];
        }

        /**
         * T7.2: the size a studio would borrow for. Nobody borrows only to be larger: it is the size of its last films when there is no longer enough
         * money for one, and for a bold studio one size more after a success.
         */
        bool size_worth_a_loan(StudioContext& ctx, const TalentMarket& market, const CompanyInfo& c, const Profile& prof, const std::optional<BudgetTier>& largest, std::optional<BudgetTier>& out, std::string* e)
        {
            out.reset();
            std::int64_t sum = 0, films = 0;
            {
                Sql q(ctx.conn(), "SELECT l.budget_tier FROM project_plan l JOIN project p ON p.id=l.project_id WHERE p.lead_company_id=? AND p.origin='career' AND l.greenlit_at IS NOT NULL ORDER BY l.greenlit_at DESC,p.id DESC LIMIT 3;");
                q.i(c.id);
                while (q.next())
                {
                    BudgetTier t = BudgetTier::Micro;
                    parse_budget_tier(q.col_t(0), t);
                    sum += tier_index(t);
                    ++films;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t wanted = films == 0 ? 0 : (sum + films / 2) / films;
            if (prof.risk >= kAmbitionRisk)
            {
                Sql q(ctx.conn(), "SELECT verdict IN('hit','blockbuster') FROM release_run WHERE producer_id=? AND kind='original' AND status='completed' ORDER BY ended_at DESC,id DESC LIMIT 1;");
                q.i(c.id);
                if (q.next()) wanted += q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            wanted = std::min(wanted, tier_index(BudgetTier::Mega));
            while (wanted > 0 && !carries(market, c, kAllTiers[wanted])) --wanted;
            if (!largest.has_value() || tier_index(*largest) < wanted) out = kAllTiers[wanted];
            return true;
        }

        bool market_project(StudioContext& ctx, const TalentMarket& market, const CompanyInfo& c, const Profile& prof, const ProjectInfo& p, std::string* e)
        {
            StudioArgs args;
            args.project_id = p.id;
            bool reserved = false; // for the studio's showcase
            if (!reserved_for_showcase(ctx.conn(), p.id, reserved, e)) return false;
            if (reserved || !p.announced_at.has_value() || !p.trailer_at.has_value()) return true; // first the trailer, chosen by npc_publicity
            std::int64_t campaigns = 0;
            {
                Sql q(ctx.conn(), "SELECT count(*) FROM campaign WHERE project_id=? AND kind='campaign';");
                q.i(p.id);
                if (!q.one(campaigns, e)) return false;
            }
            if (campaigns > 0) return true;
            std::int64_t available = 0;
            if (!pc::available_cash(ctx.conn(), c.id, c.currency, available, e)) return false;
            const std::int64_t budget = std::min(realistic(market.scale) ? p.production_budget / 100 * kNpcCampaignPct : p.production_budget / 10, std::max<std::int64_t>(0, available) / 10000 * prof.risk / 4);
            if (budget < 4) return true;
            args.market_id = c.home_market_id;
            args.amount_minor = budget;
            args.weeks = 4;
            (void)apply_studio_action(ctx, c.id, StudioAction::StartCampaign, args);
            return true;
        }

        bool start_new_project(StudioContext& ctx, const TalentMarket& market, const CompanyInfo& c, const Profile& prof, std::int64_t price, std::string* e)
        {
            // Directors are the scarce resource: a studio that is still looking for one does not open another project.
            {
                Sql q(ctx.conn(),
                    "SELECT count(*) FROM project p JOIN project_role r ON r.project_id=p.id AND r.role_kind='director' AND r.required=1 "
                    "WHERE p.lead_company_id=? AND p.stage='development' AND NOT EXISTS("
                    "SELECT 1 FROM talent_contract k WHERE k.project_role_id=r.id AND k.status<>'terminated');");
                q.i(c.id);
                std::int64_t waiting = 0;
                if (!q.one(waiting, e)) return false;
                if (waiting > 0) return true;
            }
            std::int64_t available = 0;
            if (!pc::available_cash(ctx.conn(), c.id, c.currency, available, e)) return false;
            const std::int64_t spendable = std::max<std::int64_t>(0, available) / 10000 * std::max(prof.risk, kLeastShareBp);
            LargeFilms works;
            if (!load_large_films(ctx.conn(), c.id, works, e)) return false;
            std::optional<BudgetTier> tier;
            for (auto it = std::rbegin(kAllTiers); it != std::rend(kAllTiers); ++it)
            {
                if (!works.full_for(*it) && fits(market, c, *it, price, spendable))
                {
                    tier = *it;
                    break;
                }
            }
            std::optional<BudgetTier> hoped;
            if (!size_worth_a_loan(ctx, market, c, prof, tier, hoped, e)) return false;
            bool borrowed = false;
            if (hoped.has_value() && !works.full_for(*hoped))
            {
                const std::int64_t needed = whole_price(market, *hoped, price) / std::max(prof.risk, kAmbitionRisk) * 10'000;
                if (!npc_borrow(ctx, c.id, needed - std::max<std::int64_t>(0, available), borrowed, e)) return false;
                if (borrowed) tier = hoped;
            }
            if (!tier.has_value()) return true;
            // The studio's own series first, when their audience has rested; those films are rather large.
            const BudgetTier size = borrowed ? *tier : size_of_next(ctx, *tier), of_series = borrowed ? *tier : std::max(size, size_of_next(ctx, *tier));
            bool started = false;
            if (!npc_franchise_film(ctx, c.id, budget_tier_name(of_series), started, e)) return false;
            if (started) return true;
            const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
            std::string genre = roll < 50 ? prof.genre1 : prof.genre2;
            if (roll >= 80)
            {
                const auto& genres = genre_catalogue();
                genre = genres[uniform_index(ctx.rng(), genres.size())].code;
            }
            StudioArgs args;
            args.title = make_movie_title(ctx.rng());
            args.genre = genre;
            {
                core::random::RandomEngine mix(core::hash::derive_seed32(ctx.state().seed, "t7.mix.film", static_cast<std::uint64_t>(c.id * 1'000'003 + ctx.now())));
                if (!choose_second_genre(ctx.conn(), mix, genre, genre == prof.genre1 ? prof.genre2 : prof.genre1, args.second_genre, e)) return false;
            }
            args.budget_tier = budget_tier_name(size);
            (void)apply_studio_action(ctx, c.id, StudioAction::CreateProject, args);
            return true;
        }
    }

    namespace
    {
        bool run_studio_ai_with(StudioContext& ctx, const TalentMarket& market, std::int64_t company_id, std::string* e);
    }

    bool run_studio_ai(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        TalentMarket market;
        if (!load_talent_market(ctx.conn(), ctx.now(), market, e)) return false;
        return run_studio_ai_with(ctx, market, company_id, e);
    }

    namespace
    {
    bool run_studio_ai_with(StudioContext& ctx, const TalentMarket& market, std::int64_t company_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        CompanyInfo c;
        if (!load_company(conn, company_id, c, e)) return false;
        if (c.id == 0 || c.is_player || !c.is_studio || !c.active) return true;
        std::optional<Profile> prof;
        if (!load_profile(conn, company_id, prof, e)) return false;
        if (!prof.has_value()) return true;
        bool closing = false; // it begins nothing new
        if (!studio_is_closing(conn, company_id, closing, e)) return false;
        if (closing) prof->slate = 0;
        std::int64_t price = 0;
        if (!tickets_worth(conn, company_id, 1, price, e)) return false;

        // 1. Pitches addressed to this studio.
        std::vector<std::pair<std::int64_t, std::string>> pitches;
        {
            Sql q(conn, "SELECT id,budget_tier||'|'||genre_code FROM project_pitch WHERE to_company_id=? AND status='pending' ORDER BY id;");
            q.i(company_id);
            while (q.next()) pitches.emplace_back(q.col_i(0), q.col_t(1));
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [pitch_id, key] : pitches)
        {
            const std::string tier_name = key.substr(0, key.find('|'));
            const std::string genre = key.substr(key.find('|') + 1);
            BudgetTier tier = BudgetTier::Mid;
            parse_budget_tier(tier_name, tier);
            std::int64_t active = 0, available = 0;
            if (!count_active_projects(conn, company_id, active, e)) return false;
            if (!pc::available_cash(conn, company_id, c.currency, available, e)) return false;
            LargeFilms works;
            if (!load_large_films(conn, company_id, works, e)) return false;
            const bool affordable = !works.full_for(tier) && fits(market, c, tier, price, std::max<std::int64_t>(0, available) / 10000 * std::max(prof->risk, kLeastShareBp));
            const bool liked = genre == prof->genre1 || genre == prof->genre2;
            const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
            StudioArgs args;
            args.pitch_id = pitch_id;
            const bool accept = active < prof->slate && affordable && (liked || roll < 30);
            const OpResult r = apply_studio_action(ctx, company_id, accept ? StudioAction::AcceptPitch : StudioAction::DeclinePitch, args);
            if (accept && !r.ok) (void)apply_studio_action(ctx, company_id, StudioAction::DeclinePitch, args);
        }

        // 2. Now and then a studio shows the public what it has, all on one day.
        if (!npc_showcase(ctx, company_id, e)) return false;

        // 3. Existing projects.
        std::vector<std::pair<std::int64_t, bool>> projects; // and whether it was planned with a crew
        {
            Sql q(conn,
                "SELECT id,EXISTS(SELECT 1 FROM project_role r WHERE r.project_id=project.id AND r.role_kind='editor') FROM project WHERE lead_company_id=? AND origin='career' "
                "AND stage IN('development','suspended','release_ready','preproduction','shooting','postproduction') ORDER BY id;");
            q.i(company_id);
            while (q.next()) projects.emplace_back(q.col_i(0), q.col_i(1) != 0);
            if (!q.ok()) return q.fail_into(e);
        }
        for (const auto& [id, crewed] : projects)
        {
            ProjectInfo p;
            if (!load_project(conn, id, p, e)) return false;
            if (p.id == 0) continue;
            StudioArgs args;
            args.project_id = id;
            if (p.stage == "development" && closing)
            {
                (void)apply_studio_action(ctx, company_id, StudioAction::CancelProject, args);
            }
            else if (p.stage == "development")
            {
                if (!develop_project(ctx, market, c, *prof, p, price, e)) return false;
            }
            else if (p.stage == "preproduction" || p.stage == "shooting" || p.stage == "postproduction")
            {
                if (crewed && p.stage != "postproduction" && !complete_team(ctx, market, c, *prof, p, price, e)) return false;
                if (!npc_publicity(ctx, c, id, e)) return false; // posters, teasers, songs and the first trailer
            }
            else if (p.stage == "suspended")
            {
                if (!apply_studio_action(ctx, company_id, StudioAction::ResumeProject, args).ok)
                {
                    (void)apply_studio_action(ctx, company_id, StudioAction::CancelProject, args);
                }
            }
            else
            {
                // Premium masters are ordered as soon as the film is finished, so they are ready for its opening.
                if (!npc_order_masters(ctx, company_id, id, prof->risk, e)) return false;
                // Once the trailer is out the studio books a theatrical release (T4) about a month ahead,
                // runs its campaign into the opening and shows the final trailer in between.
                if (p.trailer_at.has_value() && !npc_plan_release(ctx, company_id, id, prof->risk, e)) return false;
                if (!market_project(ctx, market, c, *prof, p, e) || !npc_publicity(ctx, c, id, e)) return false;
            }
        }

        // 4. A finished film nobody streams yet is offered to the platform that should value it most.
        if (!npc_license_films(ctx, company_id, e)) return false;

        // 5. Television, music and merchandise rights are offered too.
        if (!npc_trade_rights(ctx, company_id, e)) return false;

        // 6. Old films come back when there is a reason, and the best prints are looked after.
        if (!npc_rereleases(ctx, company_id, e)) return false;

        // 7. A new project when the slate has room.
        std::int64_t active = 0;
        if (!count_active_projects(conn, company_id, active, e)) return false;
        if (active < prof->slate && !start_new_project(ctx, market, c, *prof, price, e)) return false;
        return true;
    }
    }

    bool handle_industry_review(EventContext& ectx, std::string* error_message)
    {
        StudioContext ctx = StudioContext::for_event(ectx);
        if (!run_pitches(ctx, error_message)) return false;
        std::vector<std::int64_t> studios;
        {
            Sql q(ctx.conn(),
                "SELECT c.id FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' "
                "WHERE c.is_player=0 AND c.status='active' ORDER BY c.id;");
            while (q.next()) studios.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(error_message);
        }
        TalentMarket market;
        if (!load_talent_market(ctx.conn(), ctx.now(), market, error_message)) return false;
        for (std::int64_t id : studios)
        {
            if (!run_studio_ai_with(ctx, market, id, error_message)) return false;
        }
        return ctx.schedule(cal::start_of_next_month(ctx.now()), kPriorityIndustryReview, kEventIndustryReview, std::nullopt, "{}",
                            error_message);
    }
}
