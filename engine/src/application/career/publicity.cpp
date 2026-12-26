#include "publicity.h"

#include "ancillary_rights.h"
#include "awards.h"
#include "businesses.h"
#include "crew.h"
#include "film_facts.h"
#include "media.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"

#include <algorithm>
#include <map>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    namespace cal = core::calendar;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using namespace studio_detail;

    // =====================================================================
    // Rules
    // =====================================================================

    const PublicityRule* publicity_rule(const std::string& code) noexcept
    {
        for (const PublicityRule& r : kPublicityRules)
        {
            if (code == r.code) return &r;
        }
        return nullptr;
    }

    std::int64_t songs_of_film(const std::string& market_code, const std::string& genre) noexcept
    {
        const std::int64_t music = music_matters_bp(market_code);
        return (music >= 2'500 ? 5 : (music >= 1'500 ? 4 : (music >= 1'000 ? 3 : 2))) + (genre == "musical" ? 1 : 0);
    }

    std::int64_t song_awareness(std::int64_t reaction, std::int64_t music_bp, std::int64_t genre_bp, std::int64_t number) noexcept
    {
        const std::int64_t r = clampv(reaction, 0, 10'000);
        std::int64_t gain = r * music_bp / 10'000 * (10'000 + clampv(genre_bp, 0, 30'000)) / 20'000 / 5;
        if (r >= kHitSong) gain *= 2; // a hit is heard by people who never think about films
        gain = std::min(gain, kSongMostAwareness);
        return gain * kSongWeightPct[static_cast<std::size_t>(clampv(number, 1, 8) - 1)] / 100;
    }

    std::int64_t song_value_bp(std::int64_t reaction) noexcept { return clampv((reaction - kWeakSong) / 4, -300, 1'500); }

    std::int64_t attention_bp(std::int64_t own_awareness, std::int64_t crowd) noexcept
    {
        const std::int64_t own = kAttentionBase + clampv(own_awareness, 0, 10'000);
        return std::max(kLeastAttentionBp, 10'000 * own / (own + std::max<std::int64_t>(0, crowd) / 2));
    }

    namespace
    {
        constexpr std::int64_t kDay = kMinutesPerDay;
        constexpr const char* kScenes = "('teaser','trailer','final_trailer')";
        constexpr std::int64_t kOpensAfterFinish = 60; // days from the last cut to the opening, as long as nothing is planned

        std::string payload_of(std::int64_t project_id, std::int64_t item_id) { return "{\"project_id\":" + num(project_id) + ",\"item_id\":" + num(item_id) + "}"; }

        std::int64_t hour_of(std::int64_t minute) { return cal::start_of_day(minute) + kPublicityHour * 60; }
        /** The first morning that is not before `minute`. */
        std::int64_t morning_from(std::int64_t minute) { return hour_of(minute) >= minute ? hour_of(minute) : hour_of(minute) + kDay; }

        std::string capitalized(std::string s)
        {
            if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
            return s;
        }

        std::string named(const PublicityRule& rule, const std::string& title) { return std::string(rule.code) == "song" ? "song \"" + title + "\"" : std::string(rule.name); }

        const char* reaction_words(std::int64_t reaction)
        {
            if (reaction >= kHitSong) return "People love it.";
            if (reaction >= 6'000) return "People like it.";
            if (reaction >= 4'500) return "People take note, no more and no less.";
            if (reaction >= 3'000) return "Few people care for it.";
            return "People make fun of it.";
        }

        /** Titles of songs, made of plain words; no real song is meant. */
        std::string song_title(std::uint32_t seed, std::int64_t project_id, std::int64_t number)
        {
            static const char* kFirst[] = {"Monsoon", "Midnight", "Golden", "Silent", "Paper", "Crimson", "Wandering", "Broken", "Silver", "Restless", "Electric", "Borrowed",
                                           "Burning", "Distant", "Velvet", "Hidden", "Morning", "Stolen", "Endless", "Winter", "Neon", "Gentle", "Wild", "Lonely"};
            static const char* kSecond[] = {"Heart", "Road", "Letters", "River", "Lanterns", "Promise", "Echo", "Garden", "Rain", "Sky", "Mirrors", "Footsteps",
                                            "Harbour", "Dreams", "Fire", "Window", "Melody", "Shadows", "Holiday", "Goodbye", "Carousel", "Summer", "Whisper", "Tide"};
            static const char* kForms[] = {"%1 %2", "%2 of the %1 Night", "Dance with My %1 %2", "%1 %2", "Come Back, %1 %2", "The Last %2"};
            core::random::RandomEngine rng(core::hash::derive_seed32(seed, "t6.song", static_cast<std::uint64_t>(project_id)));
            std::string title;
            for (std::int64_t i = 0; i < number; ++i)
            {
                title = kForms[uniform_index(rng, std::size(kForms))];
                const std::string first = kFirst[(uniform_index(rng, std::size(kFirst)) + static_cast<std::size_t>(i)) % std::size(kFirst)], second = kSecond[uniform_index(rng, std::size(kSecond))];
                for (std::size_t at = title.find("%1"); at != std::string::npos; at = title.find("%1")) title.replace(at, 2, first);
                for (std::size_t at = title.find("%2"); at != std::string::npos; at = title.find("%2")) title.replace(at, 2, second);
            }
            return title;
        }

        struct Item
        {
            std::int64_t id = 0, project = 0, company = 0, number = 1, planned_at = 0, release_at = 0;
            std::string kind, title, status;
        };

        bool load_items(SqliteConnection& conn, std::int64_t project_id, std::vector<Item>& out, std::string* e)
        {
            out.clear();
            Sql q(conn, "SELECT id,project_id,company_id,kind,number,title,status,planned_at,release_at FROM publicity_item WHERE project_id=? AND status<>'cancelled' ORDER BY id;");
            q.i(project_id);
            while (q.next())
            {
                Item x;
                x.id = q.col_i(0);
                x.project = q.col_i(1);
                x.company = q.col_i(2);
                x.kind = q.col_t(3);
                x.number = q.col_i(4);
                x.title = q.col_t(5);
                x.status = q.col_t(6);
                x.planned_at = q.col_i(7);
                x.release_at = q.col_i(8);
                out.push_back(std::move(x));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        const Item* find_item(const std::vector<Item>& items, const std::string& kind, std::int64_t number = 1)
        {
            const auto it = std::find_if(items.begin(), items.end(), [&](const Item& x) { return x.kind == kind && x.number == number; });
            return it == items.end() ? nullptr : &*it;
        }

        /** Everything that decides when something about a film can be shown. */
        struct Stand
        {
            ProjectInfo p;
            std::vector<Item> items;
            std::int64_t home = 0;
            std::string home_code;
            std::optional<std::int64_t> opening;
            // the music director
            std::int64_t composer = 0, composer_signed = 0, songs = 0;
            std::string composer_name;
            bool soundtrack_out = false;
            // the effects company, while it is still working
            std::int64_t effects_due = 0;
            std::string effects_house;

            std::int64_t finished_at(std::int64_t now) const { return p.stage == "release_ready" ? now : std::max(p.post_until, effects_due); }
        };

        bool load_stand(SqliteConnection& conn, std::int64_t project_id, Stand& s, std::string* e)
        {
            s = Stand{};
            if (!load_project(conn, project_id, s.p, e)) return false;
            if (s.p.id == 0) return true;
            if (!load_production_dates(conn, s.p, e) || !load_items(conn, project_id, s.items, e)) return false;
            {
                Sql q(conn, "SELECT m.id,m.code FROM company c JOIN market m ON m.id=c.home_market_id WHERE c.id=?;");
                q.i(s.p.company_id);
                if (q.next())
                {
                    s.home = q.col_i(0);
                    s.home_code = q.col_t(1);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT release_at FROM release_run WHERE project_id=? AND kind='original' AND status IN('planned','booking') ORDER BY id DESC LIMIT 1;");
                q.i(project_id);
                if (q.next()) s.opening = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT k.person_id,k.signed_at,pe.name FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id JOIN person pe ON pe.id=k.person_id "
                    "WHERE r.project_id=? AND r.role_kind='composer' AND k.status<>'terminated' ORDER BY k.id DESC LIMIT 1;");
                q.i(project_id);
                if (q.next())
                {
                    s.composer = q.col_i(0);
                    s.composer_signed = q.col_i(1);
                    s.composer_name = q.col_t(2);
                    s.songs = songs_of_film(s.home_code, s.p.genre);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn, "SELECT count(*) FROM ancillary_grant g JOIN movie mv ON mv.id=g.movie_id WHERE mv.project_id=? AND g.kind='music' AND g.state='active';");
                q.i(project_id);
                std::int64_t n = 0;
                if (!q.one(n, e)) return false;
                s.soundtrack_out = n > 0;
            }
            Sql q(conn, "SELECT k.status,k.work_days,k.due_at,c.name FROM effects_contract k JOIN company c ON c.id=k.house_id WHERE k.project_id=? AND k.status IN('signed','working');");
            q.i(project_id);
            if (q.next())
            {
                s.effects_due = q.col_t(0) == "working" ? q.col_i(2) : s.p.shoot_from + days(q.col_i(1));
                s.effects_house = q.col_t(3);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        struct Window
        {
            std::int64_t earliest = 0; // may be in the past: it can be shown at once
            std::optional<std::int64_t> latest;
            std::string problem, waits_for;

            void not_before(std::int64_t minute, const std::string& why)
            {
                if (minute <= earliest) return;
                earliest = minute;
                waits_for = why;
            }
            void not_after(std::int64_t minute) { latest = latest.has_value() ? std::min(*latest, minute) : minute; }
        };

        /** Why people cannot be shown anything of a film now; empty when they can. */
        std::string silent_because(const ProjectInfo& p)
        {
            if (p.stage == "cancelled") return "The film was cancelled.";
            if (p.stage == "released" || p.stage == "catalogue") return "The film has already opened.";
            if (p.stage == "development") return "First the film needs its green light.";
            if (p.stage == "suspended") return "Production stands still. Resume it first.";
            if (!p.announced_at.has_value()) return "Announce the film first.";
            return std::string();
        }

        /** When this can be shown. */
        Window window_of(const Stand& s, const PublicityRule& rule, std::int64_t number, std::int64_t now)
        {
            Window w;
            w.earliest = now;
            const ProjectInfo& p = s.p;
            const std::string kind = rule.code;
            const auto closed = [&](const std::string& why)
            {
                w.problem = why;
                return w;
            };
            const std::string silent = silent_because(p);
            if (!silent.empty()) return closed(silent);
            if (rule.step > 0)
            {
                for (const PublicityRule& later : kPublicityRules)
                {
                    if (later.step <= rule.step) continue;
                    const Item* x = find_item(s.items, later.code);
                    const bool out = (x != nullptr && x->status == "released") || (later.step == 3 && p.trailer_at.has_value());
                    if (out) return closed(std::string("People have already seen more: the ") + later.name + " is out.");
                    if (x != nullptr) w.not_after(x->release_at - kDay);
                }
            }
            if (kind == "teaser")
            {
                if (p.stage == "preproduction" || p.stage == "shooting")
                {
                    w.not_before(p.shoot_from + (p.shoot_until - p.shoot_from) * kTeaserShotPct / 100, "Enough scenes have to be shot first.");
                }
            }
            else if (kind == "song")
            {
                if (s.composer == 0) return closed("This film has no music director who writes songs for it.");
                if (s.soundtrack_out) return closed("The whole soundtrack is out already.");
                if (number > s.songs) return closed("There are no more songs.");
                if (p.stage != "release_ready")
                {
                    w.not_before(std::min(s.composer_signed + days(kFirstSongDays + (number - 1) * kNextSongDays), std::max(p.post_until, now)), s.composer_name + " is still working on it.");
                }
            }
            else if (kind == "trailer")
            {
                if (p.stage != "release_ready" && p.stage != "postproduction") w.not_before(p.shoot_until + days(kTrailerCutDays), "It is cut from the film after the last day of shooting.");
                else if (p.stage == "postproduction") w.not_before(p.shoot_until + days(kTrailerCutDays), "The first scenes are still being cut.");
                if (s.effects_due > 0) w.not_before(s.effects_due + kDay, s.effects_house + " has to finish the effects first.");
            }
            else if (kind == "final_trailer")
            {
                if (!s.opening.has_value()) return closed("Plan the opening first. The final trailer tells people when they can see the film.");
                if (p.stage != "release_ready") return closed("The final trailer is cut from the finished film.");
                const Item* first = find_item(s.items, "trailer");
                if (first == nullptr && !p.trailer_at.has_value()) return closed("The first trailer comes before it.");
                w.not_before(*s.opening - days(kFinalTrailerFrom), "It comes out in the last weeks before the opening.");
                w.not_before((first != nullptr ? first->release_at : *p.trailer_at) + days(kBetweenTrailers), "It has to be two weeks after the first trailer.");
                w.not_after(*s.opening - days(kFinalTrailerUntil));
            }
            if (s.opening.has_value()) w.not_after(*s.opening - kDay);
            if (w.latest.has_value() && *w.latest < std::max(w.earliest, now)) return closed(w.earliest > now && !w.waits_for.empty() ? w.waits_for + " There is no time left for it." : "There is no time left for it.");
            return w;
        }

        bool audience_here(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t& awareness, std::int64_t& anticipation, std::string* e)
        {
            awareness = anticipation = 0;
            Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
            q.i(project_id).i(market_id);
            if (q.next())
            {
                awareness = q.col_i(0);
                anticipation = q.col_i(1);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** How much the teasers and trailers of other films draw on each day (awareness, halved for a teaser). */
        struct Crowd
        {
            std::int64_t item = 0, project = 0, day = 0, weight = 0;
        };
        bool load_crowd(SqliteConnection& conn, std::int64_t market_id, std::int64_t from_day, std::int64_t until_day, std::int64_t skip_project, std::vector<Crowd>& out, std::string* e)
        {
            out.clear();
            Sql q(conn, (std::string("SELECT i.id,i.project_id,i.release_at,i.kind,COALESCE((SELECT a.awareness FROM audience_snapshot a WHERE a.project_id=i.project_id AND a.market_id=i.market_id ORDER BY a.id DESC LIMIT 1),0) "
                                     "FROM publicity_item i WHERE i.market_id=? AND i.release_at>=? AND i.release_at<? AND i.status<>'cancelled' AND i.kind IN") + kScenes + " AND i.project_id<>? ORDER BY i.release_at,i.id;").c_str());
            q.i(market_id).i(cal::start_of_day(from_day) - kDay).i(cal::start_of_day(until_day) + 2 * kDay).i(skip_project);
            while (q.next())
            {
                const std::int64_t pull = kAttentionBase + q.col_i(4);
                out.push_back(Crowd{q.col_i(0), q.col_i(1), cal::start_of_day(q.col_i(2)), q.col_t(3) == "teaser" ? pull * kTeaserCrowdPct / 100 : pull});
            }
            return q.ok() ? true : q.fail_into(e);
        }

        std::int64_t crowd_on(const std::vector<Crowd>& crowd, std::int64_t day, std::int64_t* largest = nullptr)
        {
            const std::int64_t d = cal::start_of_day(day);
            std::int64_t sum = 0, best = 0;
            for (const Crowd& c : crowd)
            {
                const std::int64_t part = c.day == d ? c.weight : (c.day == d - kDay || c.day == d + kDay ? c.weight / 2 : 0);
                sum += part;
                if (part > best)
                {
                    best = part;
                    if (largest != nullptr) *largest = c.item;
                }
            }
            return sum;
        }

        /** The quietest morning of the days between two dates; the middle of the week first. */
        std::int64_t quiet_day(const std::vector<Crowd>& crowd, std::int64_t from, std::int64_t until)
        {
            std::int64_t best = from, best_score = -1;
            for (std::int64_t day = from; day <= until; day += kDay)
            {
                const std::uint32_t weekday = cal::weekday_from_minute(day);
                const std::int64_t score = crowd_on(crowd, day) + (weekday >= 1U && weekday <= 3U ? 0 : 150);
                if (best_score < 0 || score < best_score)
                {
                    best = day;
                    best_score = score;
                }
            }
            return best;
        }

        /** The day a studio's own people would choose: early enough to be talked about, late enough to be remembered. */
        bool suggest_day(SqliteConnection& conn, const Stand& s, const PublicityRule& rule, std::int64_t number, const Window& w, std::int64_t now, std::int64_t& out, std::string* e)
        {
            const std::string kind = rule.code;
            const std::int64_t opening = s.opening.value_or(s.finished_at(now) + days(kOpensAfterFinish)), tomorrow = hour_of(now) + kDay;
            std::int64_t before = 0;
            if (kind == "teaser") before = 130;
            else if (kind == "song") before = std::max<std::int64_t>(12, 100 - (number - 1) * 20);
            else if (kind == "trailer") before = 75;
            else if (kind == "final_trailer") before = 24;
            std::int64_t from = std::max(tomorrow, morning_from(w.earliest));
            if (before > 0) from = std::max(from, hour_of(opening - days(before)));
            const std::int64_t last = w.latest.has_value() ? hour_of(*w.latest) : from + days(kPlanAheadDays);
            from = std::max(std::min(from, last), tomorrow);
            std::vector<Crowd> crowd;
            const std::int64_t until = std::max(from, std::min(from + 6 * kDay, last));
            if (rule.scenes && !load_crowd(conn, s.home, from, until, s.p.id, crowd, e)) return false;
            out = quiet_day(crowd, from, until);
            return true;
        }

        bool cost_of(SqliteConnection& conn, const ProjectInfo& p, const PublicityRule& rule, std::int64_t& out, std::string* e)
        {
            std::int64_t least = 0;
            if (!cost_worth(conn, p.company_id, rule.least_tickets, least, e)) return false;
            out = std::max(least, p.production_budget * rule.cost_permille / 1'000);
            return true;
        }

        /** The mean fame of the director and the leading actors in a country. */
        bool stars_of(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t& out, std::string* e)
        {
            std::vector<std::int64_t> people;
            {
                Sql q(conn, "SELECT k.person_id FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE r.project_id=? AND k.status<>'terminated' AND r.role_kind IN('director','lead_actor') ORDER BY k.id;");
                q.i(project_id);
                while (q.next()) people.push_back(q.col_i(0));
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t sum = 0;
            for (std::int64_t person : people)
            {
                std::int64_t fame = 0;
                if (!person_popularity(conn, person, market_id, fame)) return fail(e, conn.last_error());
                sum += fame;
            }
            out = people.empty() ? 0 : sum / static_cast<std::int64_t>(people.size());
            return true;
        }

        bool call_off(SqliteConnection& conn, std::int64_t item_id, const std::string& why, std::string* e)
        {
            Sql u(conn, "UPDATE publicity_item SET status='cancelled',note=? WHERE id=? AND status='planned';");
            u.t(why).i(item_id);
            return u.exec(e);
        }

        struct Shown
        {
            std::int64_t cost = 0, reaction = 0, attention = 10'000, awareness = 0, anticipation = 0, listeners = 0, rival = 0;
        };

        /** The day has come: the studio pays, the public sees it, and what people think is recorded. */
        bool show(StudioContext& ctx, const Stand& s, const PublicityRule& rule, const Item& item, Shown& out, std::string* e)
        {
            SqliteConnection& conn = ctx.conn();
            const ProjectInfo& p = s.p;
            const std::string kind = rule.code;
            const std::int64_t now = ctx.now();
            out = Shown{};
            if (!cost_of(conn, p, rule, out.cost, e)) return false;
            const std::string what = named(rule, item.title);
            if (!pc::pay_expense(conn, p.company_id, p.currency, pc::kAccountMarketing, out.cost, kind == "trailer" ? "trailer:" + num(p.id) : "publicity:" + num(item.id), "project:" + num(p.id),
                                 capitalized(what) + ": " + p.title, now, std::nullopt, nullptr, e)) return false;
            std::int64_t aw = 0, an = 0, gain = 0, hopes = 0, person = 0;
            if (!audience_here(conn, p.id, s.home, aw, an, e)) return false;
            if (rule.scenes)
            {
                std::vector<Crowd> crowd;
                if (!load_crowd(conn, s.home, now, now, p.id, crowd, e)) return false;
                out.attention = attention_bp(aw, crowd_on(crowd, now, &out.rival));
            }
            if (kind == "poster" || kind == "teaser")
            {
                std::int64_t stars = 0;
                if (!stars_of(conn, p.id, s.home, stars, e)) return false;
                if (kind == "poster")
                {
                    out.reaction = kPosterReactionBase + stars * kPosterReactionStarPct / 100 + uniform_i64(ctx.rng(), -kPosterNoise, kPosterNoise);
                    out.reaction = clampv(out.reaction, 0, 10'000);
                    gain = kPosterAwareness + out.reaction / kPosterPerReaction;
                    hopes = 20 + out.reaction / 250;
                }
                else
                {
                    CrewWork crew;
                    if (!load_crew_work(conn, p.id, crew, e)) return false;
                    const std::int64_t look = crew.applies ? crew.cinematography : 5'000; // films from before ADR 0024
                    {
                        Sql q(conn, "SELECT k.person_id FROM talent_contract k JOIN project_role r ON r.id=k.project_role_id WHERE r.project_id=? AND r.role_kind='cinematographer' AND k.status<>'terminated' LIMIT 1;");
                        q.i(p.id);
                        if (q.next()) person = q.col_i(0);
                        if (!q.ok()) return q.fail_into(e);
                    }
                    out.reaction = clampv(kTeaserReactionBase + look * kTeaserLookPct / 100 + stars * kTeaserStarPct / 100 + uniform_i64(ctx.rng(), -kTeaserNoise, kTeaserNoise), 0, 10'000);
                    gain = kTeaserAwareness + out.reaction / kTeaserPerReaction;
                    hopes = std::max<std::int64_t>(0, kTeaserHopes + (out.reaction - 5'000) / 25); // it shows too little to disappoint
                }
            }
            else if (kind == "song")
            {
                person = s.composer;
                std::int64_t craft = 5'000;
                {
                    Sql q(conn, "SELECT value FROM person_attribute WHERE person_id=? AND attribute_key='craft' ORDER BY at_minute DESC LIMIT 1;");
                    q.i(person);
                    if (q.next()) craft = q.col_i(0);
                    if (!q.ok()) return q.fail_into(e);
                }
                out.reaction = clampv((craft * kSongCraftPct + uniform_i64(ctx.rng(), 0, 10'000) * (100 - kSongCraftPct)) / 100, 0, 10'000);
                const std::int64_t music = music_matters_bp(s.home_code);
                gain = song_awareness(out.reaction, music, music_genre_bp(p.genre), item.number);
                hopes = out.reaction >= kWeakSong ? gain / 3 : -((kWeakSong - out.reaction) / 20);
                std::int64_t people = 0;
                Sql q(conn, "SELECT population FROM market_snapshot WHERE market_id=? ORDER BY at_minute DESC LIMIT 1;");
                q.i(s.home);
                if (q.next()) people = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
                out.listeners = scaled(scaled(scaled(people, out.reaction, 10'000), out.reaction, 10'000), kSongListenersBp * (2'000 + music) / 4'500, 10'000);
                // A studio with a label of its own gets its songs played more (T7.4).
                std::int64_t label = 0;
                Sql own(conn, "SELECT EXISTS(SELECT 1 FROM ownership WHERE owner_id=? AND kind='music' AND ended_at IS NULL);");
                own.i(p.company_id);
                if (!own.one(label, e)) return false;
                if (label != 0)
                {
                    gain = gain * kOwnSongsPct / 100;
                    out.listeners = out.listeners * kOwnSongsPct / 100;
                }
            }
            else
            {
                std::int64_t quality = 5'000;
                if (!film_so_far(conn, p, quality, e)) return false;
                hopes = kind == "trailer" ? (quality - 5'000) / 5 + uniform_i64(ctx.rng(), -kTrailerNoise, kTrailerNoise) : (quality - 5'000) / 8 + uniform_i64(ctx.rng(), -kFinalTrailerNoise, kFinalTrailerNoise);
                out.reaction = clampv(5'000 + hopes * (kind == "trailer" ? 5 : 8) / 2, 0, 10'000);
                gain = kind == "trailer" ? kTrailerAwareness : kFinalTrailerAwareness;
            }
            gain = scaled(gain, out.attention, 10'000);
            out.awareness = clampv(aw + gain, 0, 10'000) - aw;
            out.anticipation = clampv(an + hopes, 0, 10'000) - an;
            std::optional<std::int64_t> campaign;
            if (rule.step >= 3)
            {
                Sql c(conn, "INSERT INTO campaign(project_id,company_id,market_id,kind,budget_minor,spent_minor,currency_code,weeks,started_at,ends_at,status) VALUES(?,?,?,'trailer',?,?,?,0,?,?,'completed');");
                c.i(p.id).i(p.company_id).i(s.home).i(out.cost).i(out.cost).t(p.currency).i(now).i(now);
                if (!c.exec(e)) return false;
                campaign = pc::last_insert_id(conn);
            }
            Sql a(conn, "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) VALUES(?,?,?,?,?,?,?);");
            a.i(p.id).i(s.home).i(now).i(aw + out.awareness).i(an + out.anticipation).opt(campaign).t(rule.step >= 3 ? "trailer" : kind);
            if (!a.exec(e)) return false;
            if (kind == "trailer")
            {
                Sql t(conn, "UPDATE project_plan SET trailer_at=? WHERE project_id=?;");
                t.i(now).i(p.id);
                if (!t.exec(e)) return false;
            }
            Sql u(conn,
                "UPDATE publicity_item SET status='released',release_at=?,cost_minor=?,person_id=?,reaction=?,attention_bp=?,rival_item_id=?,awareness_gain=?,anticipation_gain=?,listeners=?,campaign_id=? WHERE id=?;");
            u.i(now).i(out.cost).opt(person == 0 ? std::nullopt : std::optional<std::int64_t>(person)).i(out.reaction).i(out.attention)
                .opt(out.rival == 0 || out.attention >= 9'500 ? std::nullopt : std::optional<std::int64_t>(out.rival)).i(out.awareness).i(out.anticipation)
                .opt(kind == "song" ? std::optional<std::int64_t>(out.listeners) : std::nullopt).opt(campaign).i(item.id);
            if (!u.exec(e)) return false;
            // What was planned to come before it has lost its point.
            for (const Item& x : s.items)
            {
                const PublicityRule* other = publicity_rule(x.kind);
                if (x.status == "planned" && x.id != item.id && other != nullptr && other->step > 0 && other->step < rule.step && !call_off(conn, x.id, std::string("The ") + rule.name + " came out first.", e)) return false;
            }
            return true;
        }

        std::string rival_text(SqliteConnection& conn, std::int64_t item_id)
        {
            Sql q(conn, "SELECT i.kind,p.working_title FROM publicity_item i JOIN project p ON p.id=i.project_id WHERE i.id=?;");
            q.i(item_id);
            if (!q.next()) return std::string();
            const PublicityRule* r = publicity_rule(q.col_t(0));
            return std::string("the ") + (r == nullptr ? "trailer" : r->name) + " of \"" + q.col_t(1) + "\"";
        }

        std::string shown_text(SqliteConnection& conn, const PublicityRule& rule, const Item& item, const Shown& r)
        {
            std::string s = reaction_words(r.reaction);
            if (std::string(rule.code) == "song")
            {
                if (r.reaction >= kHitSong) s = "It is a hit!";
                s += " About " + grouped(round_price(std::max<std::int64_t>(1, r.listeners), 1)) + " people will hear \"" + item.title + "\" in its first weeks.";
            }
            s += r.awareness >= 300 ? " Many more people know the film now." : (r.awareness >= 100 ? " More people know the film now." : " A few more people know the film now.");
            if (r.anticipation >= 200) s += " They look forward to it more than before.";
            else if (r.anticipation <= -200) s += " They look forward to it less than before.";
            if (r.rival != 0 && r.attention < 9'500) s += " It had to share the attention with " + rival_text(conn, r.rival) + ".";
            return s;
        }
    }

    // =====================================================================
    // Operations
    // =====================================================================

    OpResult op_plan_publicity(StudioContext& ctx, std::int64_t actor, const StudioArgs& args)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::string e;
        const PublicityRule* rule = publicity_rule(args.material);
        if (rule == nullptr) return OpResult::error("invalid_command", "Unknown kind of publicity.");
        CompanyInfo c;
        Stand s;
        if (!load_company(conn, actor, c, &e) || !load_stand(conn, args.project_id, s, &e)) return from_error(e);
        if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can do this.");
        if (s.p.id == 0) return OpResult::error("not_found", "Project not found.");
        if (s.p.company_id != actor) return OpResult::error("not_owner", "This project belongs to another studio.");
        const bool song = std::string(rule->code) == "song";
        const std::string the = song ? "This song" : std::string("The ") + rule->name;

        Item item;
        if (args.item_id != 0)
        {
            const auto it = std::find_if(s.items.begin(), s.items.end(), [&](const Item& x) { return x.id == args.item_id && x.kind == rule->code; });
            if (it == s.items.end()) return OpResult::error("not_found", the + " was not found.");
            item = *it;
        }
        else if (song)
        {
            item.number = 1;
            while (find_item(s.items, "song", item.number) != nullptr) ++item.number;
        }
        else if (const Item* x = find_item(s.items, rule->code)) item = *x;
        if (item.status == "released" || (rule->step == 3 && s.p.trailer_at.has_value())) return OpResult::error("invalid_command", the + " is already out.");

        const Window w = window_of(s, *rule, item.number, now);
        if (!w.problem.empty()) return OpResult::error("invalid_stage", w.problem);
        const bool at_once = args.release_at == 0;
        const std::int64_t at = at_once ? now : hour_of(args.release_at);
        if (at_once && w.earliest > now) return OpResult::error("invalid_stage", w.waits_for + " It can come out from " + date_text(morning_from(w.earliest)) + " on.");
        if (!at_once)
        {
            if (cal::start_of_day(at) <= cal::start_of_day(now)) return OpResult::error("invalid_command", "Choose a day from tomorrow on.");
            if (at > now + days(kPlanAheadDays)) return OpResult::error("invalid_command", "That is too far ahead.");
            if (at < w.earliest && cal::start_of_day(at) < cal::start_of_day(morning_from(w.earliest)))
            {
                return OpResult::error("invalid_stage", w.waits_for + " It can come out from " + date_text(morning_from(w.earliest)) + " on.");
            }
            if (w.latest.has_value() && cal::start_of_day(at) > cal::start_of_day(*w.latest)) return OpResult::error("invalid_command", "It has to come out by " + date_text(*w.latest) + ".");
            for (const Item& x : s.items)
            {
                const PublicityRule* before = publicity_rule(x.kind);
                if (x.status != "planned" || before == nullptr || before->step == 0 || before->step >= rule->step || cal::start_of_day(x.release_at) < cal::start_of_day(at)) continue;
                return OpResult::error("invalid_command", std::string("The ") + before->name + " comes out on " + date_text(x.release_at) + ". Choose a later day, or move it first.");
            }
        }
        std::string title = args.title;
        if (song)
        {
            while (!title.empty() && title.back() == ' ') title.pop_back();
            while (!title.empty() && title.front() == ' ') title.erase(title.begin());
            if (title.size() > 60U) return OpResult::error("invalid_command", "The title of a song has at most 60 characters.");
            if (title.empty()) title = item.title.empty() ? song_title(ctx.state().seed, s.p.id, item.number) : item.title;
        }
        else title.clear();

        if (item.id == 0)
        {
            Sql ins(conn, "INSERT INTO publicity_item(project_id,company_id,market_id,kind,number,title,status,planned_at,release_at,currency_code,rule_version_id) VALUES(?,?,?,?,?,?,'planned',?,?,?,?);");
            ins.i(s.p.id).i(actor).i(s.home).t(rule->code).i(item.number).t(title).i(now).i(at).t(s.p.currency).i(kRulePublicity);
            if (!ins.exec(&e)) return from_error(e);
            item.id = pc::last_insert_id(conn);
            item.kind = rule->code;
        }
        else
        {
            Sql u(conn, "UPDATE publicity_item SET release_at=?,title=? WHERE id=?;");
            u.i(at).t(title).i(item.id);
            if (!u.exec(&e)) return from_error(e);
        }
        item.title = title;
        if (!at_once)
        {
            if (!ctx.schedule(at, kPriorityPublicity, kEventPublicity, item.id, "{}", &e)) return from_error(e);
            return OpResult::success(item.id, "{\"item_id\":" + num(item.id) + ",\"release_at\":" + num(at) + "}");
        }
        Shown r;
        if (!show(ctx, s, *rule, item, r, &e)) return from_error(e);
        return OpResult::success(rule->step == 3 ? s.p.id : item.id, "{\"item_id\":" + num(item.id) + ",\"cost_minor\":" + num(r.cost) + ",\"reaction\":" + num(r.reaction) + ",\"attention_bp\":" + num(r.attention) +
                                                                       ",\"awareness_change\":" + num(r.awareness) + ",\"anticipation_change\":" + num(r.anticipation) + "}");
    }

    OpResult op_cancel_publicity(StudioContext& ctx, std::int64_t actor, std::int64_t item_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::string e;
        std::int64_t company = 0;
        std::string status;
        {
            Sql q(conn, "SELECT company_id,status FROM publicity_item WHERE id=?;");
            q.i(item_id);
            if (q.next())
            {
                company = q.col_i(0);
                status = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (company == 0) return OpResult::error("not_found", "This plan was not found.");
        if (company != actor) return OpResult::error("not_owner", "This plan belongs to another studio.");
        if (status != "planned") return OpResult::error("invalid_stage", status == "released" ? "It is already out." : "It was already called off.");
        if (!call_off(conn, item_id, "The studio changed its mind.", &e)) return from_error(e);
        return OpResult::success(item_id);
    }

    bool publicity_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* e)
    {
        Sql u(ctx.conn(), "UPDATE publicity_item SET status='cancelled',note='The film was cancelled.' WHERE project_id=? AND status<>'cancelled' AND status='planned';");
        u.i(project_id);
        return u.exec(e);
    }

    // =====================================================================
    // What the rest of the engine asks
    // =====================================================================

    bool hype_fades(SqliteConnection& conn, std::int64_t project_id, std::int64_t now, bool& out, std::string* e)
    {
        out = false;
        Sql q(conn,
            "SELECT max(release_at),EXISTS(SELECT 1 FROM campaign c WHERE c.project_id=?1 AND c.kind='campaign' AND c.status='active'),"
            "COALESCE((SELECT max(sh.held_at) FROM showcase_item i JOIN showcase sh ON sh.id=i.showcase_id WHERE i.project_id=?1 AND i.outcome='shown'),0) "
            "FROM publicity_item WHERE project_id=?1 AND status<>'cancelled' AND status='released' AND kind<>'poster';");
        q.i(project_id);
        if (q.next() && !q.col_null(0) && q.col_i(1) == 0) out = now - std::max(q.col_i(0), q.col_i(2)) > days(kHypeDays);
        return q.ok() ? true : q.fail_into(e);
    }

    bool songs_unheard_bp(SqliteConnection& conn, std::int64_t project_id, std::int64_t& out, std::string* e)
    {
        out = 10'000;
        Sql q(conn,
            "SELECT (SELECT count(*) FROM publicity_item i WHERE i.project_id=p.id AND i.kind='song' AND i.status<>'cancelled' AND i.status='released'),m.code,p.genre_code FROM project p JOIN company c ON c.id=p.lead_company_id "
            "JOIN market m ON m.id=c.home_market_id WHERE p.id=?;");
        q.i(project_id);
        if (q.next() && q.col_i(0) > 0)
        {
            const std::int64_t songs = songs_of_film(q.col_t(1), q.col_t(2));
            out = 10'000 * std::max<std::int64_t>(0, songs - q.col_i(0)) / songs;
        }
        return q.ok() ? true : q.fail_into(e);
    }

    bool songs_value_bp(SqliteConnection& conn, std::int64_t project_id, std::int64_t& out, std::string* e)
    {
        std::int64_t sum = 0;
        Sql q(conn, "SELECT reaction FROM publicity_item WHERE project_id=? AND kind='song' AND status<>'cancelled' AND status='released';");
        q.i(project_id);
        while (q.next()) sum += song_value_bp(q.col_i(0));
        out = 10'000 + clampv(sum, -kSongsMostValueBp / 5, kSongsMostValueBp);
        return q.ok() ? true : q.fail_into(e);
    }

    namespace
    {
        bool handle_publicity(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            const std::int64_t now = ctx.now(), id = ectx.event().subject_id.value_or(0);
            std::int64_t project = 0;
            {
                Sql q(conn, "SELECT project_id FROM publicity_item WHERE id=? AND status='planned' AND release_at<=?;"); // moved or called off since: nothing to do
                q.i(id).i(now);
                if (q.next()) project = q.col_i(0);
                if (!q.ok()) return q.fail_into(e);
            }
            if (project == 0) return true;
            Stand s;
            if (!load_stand(conn, project, s, e)) return false;
            const auto it = std::find_if(s.items.begin(), s.items.end(), [&](const Item& x) { return x.id == id; });
            if (it == s.items.end()) return true;
            const Item item = *it;
            const PublicityRule* rule = publicity_rule(item.kind);
            if (rule == nullptr) return fail(e, "Unknown kind of publicity.");
            const std::string what = named(*rule, item.title), title = capitalized(what) + " of " + s.p.title;
            std::string why;
            CompanyInfo c;
            if (!load_company(conn, s.p.company_id, c, e)) return false;
            const Window w = window_of(s, *rule, item.number, now);
            if (!c.active) why = "The studio has closed.";
            else if (!w.problem.empty()) why = w.problem;
            else if (w.earliest > now)
            {
                // Something it needs is late: it comes out as soon as it can.
                const std::int64_t next = morning_from(std::max(w.earliest, now + kDay));
                Sql u(conn, "UPDATE publicity_item SET release_at=?,moved_days=moved_days+? WHERE id=?;");
                u.i(next).i((next - now + kDay - 1) / kDay).i(id);
                return u.exec(e) && ctx.schedule(next, kPriorityPublicity, kEventPublicity, id, "{}", e) &&
                       ctx.notify_player(s.p.company_id, "publicity.moved", title + " has to wait", w.waits_for + " The new day is " + date_text(next) + ". You can choose another one under Productions.",
                                         payload_of(s.p.id, id), e);
            }
            if (why.empty())
            {
                Shown r;
                std::string problem;
                if (show(ctx, s, *rule, item, r, &problem))
                {
                    return ctx.notify_player(s.p.company_id, "publicity.out", title + " is out", shown_text(conn, *rule, item, r), payload_of(s.p.id, id), e);
                }
                if (!pc::is_insufficient_funds(problem)) return fail(e, problem);
                why = "There was not enough money for it.";
            }
            return call_off(conn, id, why, e) &&
                   ctx.notify_player(s.p.company_id, "publicity.off", title + " did not come out", why + " It cost nothing, and you can plan it again if there is time.", payload_of(s.p.id, id), e);
        }

        /** Where a rival studio stands between keeping a secret and telling everybody: 0 tells first, 99 last. */
        std::int64_t habit_of(const StudioContext& ctx, std::int64_t project_id)
        {
            return static_cast<std::int64_t>(core::hash::derive_seed32(ctx.state().seed, "t6.publicity", static_cast<std::uint64_t>(project_id)) % 100U);
        }

        bool rival_announces(const std::string& stage, BudgetTier tier, std::int64_t habit)
        {
            if (stage == "release_ready") return true;
            const std::int64_t size = tier_index(tier);
            const std::int64_t early = size >= tier_index(BudgetTier::Tentpole) ? 55 : (size >= tier_index(BudgetTier::High) ? 35 : (size >= tier_index(BudgetTier::Mid) ? 20 : 10));
            if (stage == "preproduction") return habit < early;
            return habit < early + 30; // while it is being shot or cut
        }
    }

    bool npc_publicity(StudioContext& ctx, const CompanyInfo& studio, std::int64_t project_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now(), habit = habit_of(ctx, project_id);
        bool reserved = false; // for the studio's showcase
        if (!reserved_for_showcase(conn, project_id, reserved, e)) return false;
        if (reserved) return true;
        StudioArgs args;
        args.project_id = project_id;
        ProjectInfo p;
        if (!load_project(conn, project_id, p, e)) return false;
        BudgetTier tier = BudgetTier::Mid;
        parse_budget_tier(p.budget_tier, tier);
        if (!p.announced_at.has_value())
        {
            if (!rival_announces(p.stage, tier, habit)) return true;
            if (!apply_studio_action(ctx, studio.id, StudioAction::Announce, args).ok) return true;
        }
        Stand s;
        if (!load_stand(conn, project_id, s, e)) return false;
        const std::int64_t size = tier_index(tier), mid = tier_index(BudgetTier::Mid), high = tier_index(BudgetTier::High), music = music_matters_bp(s.home_code);
        const std::int64_t songs = s.composer == 0 ? 0 : (music >= 1'000 || p.genre == "musical" ? s.songs : (size >= mid ? 1 : 0));
        std::vector<std::pair<const PublicityRule*, std::int64_t>> wishes;
        if (size >= mid) wishes.emplace_back(&kPublicityRules[0], 1);
        if (size >= high || (size == mid && habit % 2 == 0)) wishes.emplace_back(&kPublicityRules[1], 1);
        for (std::int64_t n = 1; n <= songs; ++n) wishes.emplace_back(&kPublicityRules[2], n);
        wishes.emplace_back(&kPublicityRules[3], 1);
        if (size >= mid) wishes.emplace_back(&kPublicityRules[4], 1);
        std::int64_t cash = 0;
        if (!pc::available_cash(conn, studio.id, studio.currency, cash, e)) return false;
        for (const auto& [rule, number] : wishes)
        {
            if (find_item(s.items, rule->code, number) != nullptr || (rule->step == 3 && s.p.trailer_at.has_value())) continue;
            const Window w = window_of(s, *rule, number, now);
            if (!w.problem.empty()) continue;
            std::int64_t cost = 0, at = 0;
            if (!cost_of(conn, s.p, *rule, cost, e) || !suggest_day(conn, s, *rule, number, w, now, at, e)) return false;
            if (at > now + 31 * kDay || (rule->step != 3 && cost > cash / 20)) continue; // there is time to decide next month
            args.material = rule->code;
            args.release_at = at;
            (void)apply_studio_action(ctx, studio.id, StudioAction::PlanPublicity, args);
            if (!load_items(conn, project_id, s.items, e)) return false;
        }
        return true;
    }

    // =====================================================================
    // What the player can plan
    // =====================================================================

    bool publicity_options(SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, PublicityOptions& out, std::string* e)
    {
        out = PublicityOptions{};
        Stand s;
        if (!load_stand(conn, project_id, s, e)) return false;
        if (s.p.id == 0 || s.p.company_id != company_id) return fail(e, "Project not found.");
        const ProjectInfo& p = s.p;
        out.project_id = p.id;
        out.currency = p.currency;
        out.songs_total = s.songs;
        out.music_bp = music_matters_bp(s.home_code);
        out.composer = s.composer_name;
        out.opening_at = s.opening;
        if (p.stage != "development" && p.stage != "cancelled") out.finished_at = s.finished_at(now);
        out.problem = silent_because(p);
        std::int64_t seed = 0;
        {
            Sql q(conn, "SELECT seed FROM career WHERE id=1;");
            if (!q.one(seed, e)) return false;
        }
        for (const PublicityRule& rule : kPublicityRules)
        {
            const bool song = std::string(rule.code) == "song";
            const std::int64_t count = song ? std::max<std::int64_t>(1, s.songs) : 1;
            for (std::int64_t n = 1; n <= count; ++n)
            {
                PublicityOption o;
                o.kind = rule.code;
                o.number = n;
                if (!cost_of(conn, p, rule, o.cost_minor, e)) return false;
                if (song && s.composer != 0) o.title = song_title(static_cast<std::uint32_t>(seed), p.id, n);
                const Item* x = find_item(s.items, rule.code, n);
                if (x != nullptr)
                {
                    o.item_id = x->id;
                    o.title = x->title;
                    o.release_at = x->release_at;
                }
                if (x != nullptr && x->status == "released") o.status = "released";
                else if (rule.step == 3 && p.trailer_at.has_value())
                {
                    o.status = "released";
                    o.release_at = p.trailer_at;
                }
                else
                {
                    Window w = window_of(s, rule, n, now);
                    for (const Item& before : s.items)
                    {
                        const PublicityRule* r = publicity_rule(before.kind);
                        if (rule.step > 0 && before.status == "planned" && r != nullptr && r->step > 0 && r->step < rule.step)
                        {
                            w.not_before(hour_of(before.release_at) + kDay, std::string("The ") + r->name + " comes out before it.");
                        }
                    }
                    if (w.problem.empty() && w.latest.has_value() && morning_from(w.earliest) > hour_of(*w.latest)) w.problem = "There is no time left for it.";
                    o.problem = w.problem;
                    o.waits_for = w.waits_for;
                    o.latest = w.latest;
                    o.earliest = w.earliest <= now ? now : morning_from(w.earliest);
                    o.status = x != nullptr ? "planned" : (!w.problem.empty() ? "blocked" : (w.earliest > now ? "waiting" : "open"));
                    if (w.problem.empty() && !suggest_day(conn, s, rule, n, w, now, o.suggested_at, e)) return false;
                }
                out.items.push_back(std::move(o));
            }
        }
        std::int64_t last = 0;
        for (const Item& x : s.items)
        {
            if (x.status == "released" && x.kind != "poster") last = std::max(last, x.release_at);
        }
        if (last > 0 && p.stage != "released" && p.stage != "catalogue") out.remembered_until = last + days(kHypeDays);
        if (!hype_fades(conn, p.id, now, out.forgetting, e)) return false;

        std::int64_t own = 0, hopes = 0;
        std::vector<Crowd> crowd;
        const std::int64_t until = now + 180 * kDay;
        if (!audience_here(conn, p.id, s.home, own, hopes, e) || !load_crowd(conn, s.home, now, until, p.id, crowd, e)) return false;
        Sql q(conn, (std::string("SELECT i.release_at,p.working_title,c.name,i.kind FROM publicity_item i JOIN project p ON p.id=i.project_id JOIN company c ON c.id=i.company_id "
                                 "WHERE i.market_id=? AND i.release_at>=? AND i.release_at<? AND i.status<>'cancelled' AND i.kind IN") + kScenes + " AND i.company_id<>? ORDER BY i.release_at,i.id LIMIT 60;").c_str());
        q.i(s.home).i(cal::start_of_day(now)).i(until).i(company_id);
        while (q.next())
        {
            PublicityRival r;
            r.release_at = q.col_i(0);
            r.title = q.col_t(1);
            r.studio = q.col_t(2);
            r.kind = q.col_t(3);
            out.rivals.push_back(std::move(r));
        }
        if (!q.ok()) return q.fail_into(e);
        for (std::int64_t day = cal::start_of_day(now); day < until; day += kDay)
        {
            const std::int64_t others = crowd_on(crowd, day);
            if (others > 0) out.crowded.emplace_back(day, attention_bp(own, others));
        }
        return true;
    }

    // =====================================================================
    // Setup
    // =====================================================================

    void register_publicity_handlers(CareerCalendar& calendar) { calendar.register_handler(kEventPublicity, &handle_publicity); }

    bool ensure_publicity(SqliteConnection& conn, std::string* error_message)
    {
        std::string kinds, weights;
        for (const PublicityRule& r : kPublicityRules)
        {
            kinds += std::string(kinds.empty() ? "" : ",") + "\"" + r.code + "\":[" + num(r.cost_permille) + "," + num(r.least_tickets) + "," + num(r.step) + "]";
        }
        for (std::int64_t w : kSongWeightPct) weights += std::string(weights.empty() ? "" : ",") + num(w);
        const std::string config =
            "{\"kinds_permille_tickets_step\":{" + kinds + "},\"ready\":{\"teaser_shot_pct\":" + num(kTeaserShotPct) + ",\"trailer_cut_days\":" + num(kTrailerCutDays) + ",\"song_days\":[" + num(kFirstSongDays) + "," +
            num(kNextSongDays) + "],\"final_days_before\":[" + num(kFinalTrailerFrom) + "," + num(kFinalTrailerUntil) + "],\"between_trailers\":" + num(kBetweenTrailers) + "},\"poster\":[" + num(kPosterReactionBase) + "," +
            num(kPosterReactionStarPct) + "," + num(kPosterNoise) + "," + num(kPosterAwareness) + "," + num(kPosterPerReaction) + "],\"teaser\":[" + num(kTeaserReactionBase) + "," + num(kTeaserLookPct) + "," +
            num(kTeaserStarPct) + "," + num(kTeaserNoise) + "," + num(kTeaserAwareness) + "," + num(kTeaserPerReaction) + "," + num(kTeaserHopes) + "],\"trailers\":[" + num(kTrailerAwareness) + "," +
            num(kFinalTrailerAwareness) + "," + num(kTrailerNoise) + "," + num(kFinalTrailerNoise) + "],\"songs\":{\"craft_pct\":" + num(kSongCraftPct) + ",\"hit\":" + num(kHitSong) + ",\"weak\":" + num(kWeakSong) +
            ",\"weights_pct\":[" + weights + "],\"most_awareness\":" + num(kSongMostAwareness) + ",\"listeners_bp\":" + num(kSongListenersBp) + ",\"most_value_bp\":" + num(kSongsMostValueBp) + "},\"attention\":[" +
            num(kAttentionBase) + "," + num(kLeastAttentionBp) + "," + num(kTeaserCrowdPct) + "],\"forgetting\":[" + num(kHypeDays) + "," + num(kForgetAwarenessBp) + "," + num(kForgetHopes) + "," + num(kForgetFloor) + "," +
            num(kForgetHopesFloor) + "],\"rivals_wait_for_a_festival_days\":" + num(kNpcFestivalWaitDays) + "}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRulePublicity).t("publicity").t(kPublicityVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        std::string e;
        return ins.exec(&e) ? true : fail(error_message, "Publicity setup failed: " + e);
    }
}
