#include "media.h"
#include "cast_size.h"
#include "crew.h"
#include "publicity.h"

#include "film_dates.h"
#include "film_facts.h"
#include "franchise_phases.h"
#include "long_term.h"
#include "talent_wishes.h"
#include "world_data_pack.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../persistence/career/career_ledger.h"
#include "../../persistence/career/sql_query.h"
#include "../../persistence/career/genre_sql.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <set>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;
    using persistence::sqlite::SqliteConnection;
    using pc::Sql;
    using namespace rights_detail;
    using studio_detail::CompanyInfo;
    using studio_detail::ProjectInfo;

    std::int64_t review_score(std::int64_t overall, std::int64_t focus, std::int64_t strictness, std::int64_t noise) noexcept
    {
        const std::int64_t v = (overall * (100 - kReviewFocusPct) + focus * kReviewFocusPct) / 100 - strictness + noise;
        return clampv(v / 100, 0, 100);
    }

    std::int64_t review_effect(std::int64_t average) noexcept { return clampv((average * 100 - 5'000) / kReviewDivisor, -kReviewMaxEffect, kReviewMaxEffect); }

    bool parse_showcase_scale(const std::string& code, ShowcaseScale& out) noexcept
    {
        for (std::size_t i = 0; i < 3U; ++i)
        {
            if (code != kShowcaseScales[i].code) continue;
            out = static_cast<ShowcaseScale>(i);
            return true;
        }
        return false;
    }

    std::int64_t showcase_share_bp(std::int64_t items) noexcept { return items <= 0 ? 0 : 100'000 / (6 + 4 * items); }

    std::int64_t showcase_position_bp(std::int64_t position, std::int64_t items) noexcept
    {
        if (items > 1 && position == items) return kClosingBp;
        return items > 2 && position == 1 ? kOpeningBp : 10'000;
    }

    std::int64_t showcase_rest_bp(std::optional<std::int64_t> days_since_last) noexcept
    {
        if (!days_since_last.has_value() || *days_since_last >= kShowcaseRestDays) return 10'000;
        return 4'000 + 6'000 * std::max<std::int64_t>(0, *days_since_last) / kShowcaseRestDays;
    }

    namespace
    {
        namespace cal = core::calendar;
        constexpr std::int64_t kDay = cal::kCalMinutesPerDay;
        constexpr std::uint32_t kMonday = 0U, kSaturday = 5U;
        constexpr std::int64_t kNeutral = 5'000;

        const ShowcaseScaleRule& rule_of(ShowcaseScale s) { return kShowcaseScales[static_cast<std::size_t>(s)]; }

        /** What the public knows of: announced, or given the green light. */
        const std::string kPublicProject = "(pl.announced_at IS NOT NULL OR pl.greenlit_at IS NOT NULL)";
        constexpr const char* kPublicSince = "min(COALESCE(pl.announced_at,pl.greenlit_at),COALESCE(pl.greenlit_at,pl.announced_at))";

        // ------------------------------------------------------------ words

        std::string quoted(const std::string& title) { return "\"" + title + "\""; }

        std::string lower(std::string s)
        {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        /** "a thriller film", "an action film". */
        std::string a_film(const std::string& genre)
        {
            const std::string g = lower(genre);
            const bool vowel = !g.empty() && std::string("aeiou").find(g.front()) != std::string::npos;
            return (vowel ? "an " : "a ") + g + " film";
        }

        std::string people_text(std::int64_t v) { return grouped(round_price(v, 1)); }

        std::string relation_text(const std::string& relation)
        {
            if (relation == "prequel") return "a prequel";
            if (relation == "spin_off") return "a spin-off";
            if (relation == "crossover") return "a crossover";
            if (relation == "reboot") return "a new beginning";
            return relation == "original" ? "the first film" : "a sequel";
        }

        template <std::size_t N> const char* pick_line(const std::array<const char*, N>& lines, std::int64_t key) { return lines[static_cast<std::size_t>(key) % N]; }

        // ------------------------------------------------------------ small lookups

        bool text_of(SqliteConnection& conn, const char* sql, std::int64_t id, std::string& out, std::string* e)
        {
            Sql q(conn, sql);
            q.i(id);
            if (q.next()) out = q.col_t(0);
            return q.ok() ? true : q.fail_into(e);
        }

        struct Faces
        {
            std::vector<std::string> directors, leads;
            std::int64_t star = 0; // how much the names pull in the studio's home market (cast_size.h)
            std::string text() const
            {
                std::string s;
                if (!directors.empty()) s = "directed by " + joined(directors);
                if (!leads.empty()) s += (s.empty() ? "with " : ", with ") + joined(leads);
                return s;
            }
        };

        /** The director and leading actors signed for a project. */
        bool faces_of(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, Faces& out, std::string* e)
        {
            out = Faces{};
            {
                Sql q(conn,
                    "SELECT p.name,ro.role_kind FROM talent_contract k JOIN project_role ro ON ro.id=k.project_role_id JOIN person p ON p.id=k.person_id "
                    "WHERE k.project_id=? AND k.status<>'terminated' AND ro.role_kind IN('director','lead_actor') ORDER BY ro.role_kind,ro.billing_order,k.id;");
                q.i(project_id);
                while (q.next())
                {
                    (q.col_t(1) == "director" ? out.directors : out.leads).push_back(q.col_t(0));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            TeamFame names;
            if (!project_fame(conn, project_id, market_id, names, e)) return false;
            out.star = names.total();
            return true;
        }

        bool audience_of(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t& awareness, std::int64_t& anticipation, bool& found,
                         std::string* e)
        {
            awareness = anticipation = 0;
            found = false;
            Sql q(conn, "SELECT awareness,anticipation FROM audience_snapshot WHERE project_id=? AND market_id=? ORDER BY id DESC LIMIT 1;");
            q.i(project_id).i(market_id);
            if (q.next())
            {
                awareness = q.col_i(0);
                anticipation = q.col_i(1);
                found = true;
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool add_snapshot(SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t at, std::int64_t awareness, std::int64_t anticipation,
                          const char* source, std::string* e)
        {
            Sql ins(conn, "INSERT INTO audience_snapshot(project_id,market_id,at_minute,awareness,anticipation,campaign_id,source) VALUES(?,?,?,?,?,NULL,?);");
            ins.i(project_id).i(market_id).i(at).i(clampv(awareness, 0, 10'000)).i(clampv(anticipation, 0, 10'000)).t(source);
            return ins.exec(e);
        }

        // ------------------------------------------------------------ the news desk

        struct Story
        {
            const char* topic = "";
            const char* reliability = "reported";
            const char* key = "";
            const char* source = "";
            std::int64_t source_id = 0;
            std::string headline, body;
            std::int64_t weight = 30;
            std::int64_t company = 0, project = 0, movie = 0, person = 0, market = 0, rumour = 0;
        };

        std::optional<std::int64_t> ref(std::int64_t id) { return id == 0 ? std::nullopt : std::optional<std::int64_t>(id); }

        bool write_story(SqliteConnection& conn, std::int64_t now, const Story& s, bool& fresh, std::string* e)
        {
            Sql ins(conn,
                "INSERT INTO news_item(published_at,topic,reliability,template_key,source_kind,source_id,headline,body,weight,company_id,project_id,movie_id,person_id,market_id,rumour_id,rule_version_id) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(template_key,source_kind,source_id) DO NOTHING;");
            ins.i(now).t(s.topic).t(s.reliability).t(s.key).t(s.source).i(s.source_id).t(s.headline).t(s.body).i(clampv(s.weight, 0, 100)).opt(ref(s.company)).opt(ref(s.project))
                .opt(ref(s.movie)).opt(ref(s.person)).opt(ref(s.market)).opt(ref(s.rumour)).i(kRuleMedia);
            if (!ins.exec(e)) return false;
            fresh = pc::rows_changed(conn) > 0;
            return true;
        }

        /** One day's work of the news desk. It covers every record from `from` to `now`, both included; writing a story twice does nothing. */
        struct Desk
        {
            StudioContext& ctx;
            SqliteConnection& conn;
            std::int64_t from, now, player;
            struct Letters
            {
                std::vector<std::string> titles, bodies;
                std::string payload;
            };
            std::map<std::string, Letters> letters; // one letter a day for each kind of news about the player

            bool publish(const Story& s, bool& fresh, std::string* e) { return write_story(conn, now, s, fresh, e); }
            bool publish(const Story& s, std::string* e)
            {
                bool fresh = false;
                return write_story(conn, now, s, fresh, e);
            }

            void write(std::int64_t company, const std::string& kind, const std::string& title, const std::string& body, const std::string& payload)
            {
                if (company != player) return;
                Letters& l = letters[kind];
                l.titles.push_back(title);
                l.bodies.push_back(body);
                if (l.payload.empty()) l.payload = payload;
            }

            bool flush(std::string* e)
            {
                for (const auto& [kind, l] : letters)
                {
                    std::string title = l.titles.front(), body;
                    if (l.titles.size() > 1U) title += " and " + num(static_cast<std::int64_t>(l.titles.size()) - 1) + " more";
                    for (std::size_t i = 0; i < l.bodies.size(); ++i) body += (i == 0U ? "" : "\n\n") + l.bodies[i];
                    if (!ctx.notify_player(player, kind, title, body, l.payload, e)) return false;
                }
                letters.clear();
                return true;
            }
        };

        std::string film_payload(std::int64_t project, std::int64_t movie)
        {
            return "{\"project_id\":" + num(project) + (movie != 0 ? ",\"movie_id\":" + num(movie) : std::string()) + "}";
        }

        struct ProjectRow
        {
            std::int64_t project = 0, company = 0, home = 0, movie = 0, source = 0;
            std::string studio, title, genre, tier;
        };

        /** Projects picked by `where`; `source` is the id the story is about. Bind ?1 = from, ?2 = now. */
        bool project_rows(Desk& d, const std::string& source, const std::string& join, const std::string& where, std::vector<ProjectRow>& out, std::string* e)
        {
            const std::string sql = "SELECT p.id,p.lead_company_id,co.home_market_id,COALESCE(mv.id,0)," + source +
                                    ",co.name,COALESCE(mv.title,p.working_title)," GREENLIGHT_GENRE_NAMES("p", " and ") ",pl.budget_tier FROM " + join +
                                    " JOIN company co ON co.id=p.lead_company_id JOIN genre g ON g.code=p.genre_code LEFT JOIN movie mv ON mv.project_id=p.id WHERE " + where +
                                    " ORDER BY " + source + ";";
            Sql q(d.conn, sql.c_str());
            q.i(d.from).i(d.now);
            while (q.next())
            {
                ProjectRow r;
                r.project = q.col_i(0);
                r.company = q.col_i(1);
                r.home = q.col_i(2);
                r.movie = q.col_i(3);
                r.source = q.col_i(4);
                r.studio = q.col_t(5);
                r.title = q.col_t(6);
                r.genre = q.col_t(7);
                r.tier = q.col_t(8);
                out.push_back(std::move(r));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        Story film_story(const ProjectRow& r, const char* topic, const char* reliability, const char* key, const char* source, std::int64_t weight)
        {
            Story s;
            s.topic = topic;
            s.reliability = reliability;
            s.key = key;
            s.source = source;
            s.source_id = r.source;
            s.weight = weight;
            s.company = r.company;
            s.project = r.project;
            s.movie = r.movie;
            return s;
        }

        // ---- films on their way

        /** Posters, teasers and songs (ADR 0025). Everybody writes about a hit; a song few people heard is no news. */
        bool cover_publicity(Desk& d, std::string* e)
        {
            struct Shown
            {
                std::int64_t item, reaction, listeners, person;
                std::string kind, title, name;
            };
            std::vector<Shown> shown;
            {
                Sql q(d.conn,
                    "SELECT i.id,i.kind,i.title,i.reaction,COALESCE(i.listeners,0),COALESCE(i.person_id,0),COALESCE(pe.name,'') FROM publicity_item i LEFT JOIN person pe ON pe.id=i.person_id "
                    "WHERE i.status='released' AND i.release_at BETWEEN ? AND ? AND i.kind IN('poster','teaser','song') ORDER BY i.release_at,i.id;");
                q.i(d.from).i(d.now);
                while (q.next()) shown.push_back(Shown{q.col_i(0), q.col_i(3), q.col_i(4), q.col_i(5), q.col_t(1), q.col_t(2), q.col_t(6)});
                if (!q.ok()) return q.fail_into(e);
            }
            std::int64_t home = 0; // where the player lives
            if (!shown.empty())
            {
                Sql q(d.conn, "SELECT home_market_id FROM company WHERE id=?;");
                q.i(d.player);
                if (!q.one(home, e)) return false;
            }
            for (const Shown& x : shown)
            {
                std::vector<ProjectRow> rows;
                if (!project_rows(d, "i.id", "publicity_item i JOIN project p ON p.id=i.project_id JOIN project_plan pl ON pl.project_id=p.id", "i.release_at BETWEEN ?1 AND ?2 AND i.id=" + num(x.item), rows, e)) return false;
                if (rows.empty()) continue;
                const ProjectRow& r = rows.front();
                const bool own = r.company == d.player, loved = x.reaction >= kHitSong, liked = x.reaction >= 6'000, weak = x.reaction < kWeakSong;
                if (x.kind == "song" && !loved && !own && (r.home != home || x.reaction < 5'000)) continue;
                Story s = film_story(r, "trailer", "official", x.kind == "poster" ? "publicity.poster" : (x.kind == "teaser" ? "publicity.teaser" : "publicity.song"), "publicity_item",
                                     x.kind == "poster" ? 18 + x.reaction / 500 : (x.kind == "teaser" ? 25 + x.reaction / 400 : (loved ? 55 : 22 + x.reaction / 500)));
                if (x.kind == "poster")
                {
                    Faces f;
                    if (!faces_of(d.conn, r.project, r.home, f, e)) return false;
                    s.headline = pick_line(std::array<const char*, 3>{"First look at ", "The first poster of ", "This is "}, r.source) + quoted(r.title);
                    s.body = r.studio + " shows the poster of " + quoted(r.title) + (f.leads.empty() ? std::string() : " with " + joined(f.leads)) + ". " +
                             (loved ? "Fans hang it on their walls." : (liked ? "People like what they see." : (weak ? "Hardly anybody stops to look." : "It gives a first idea of the film.")));
                }
                else if (x.kind == "teaser")
                {
                    s.headline = "The teaser of " + quoted(r.title) + (loved ? " makes everybody curious" : (weak ? " says little" : " is out"));
                    s.body = r.studio + " shows a few seconds of " + quoted(r.title) + (x.name.empty() ? std::string() : ", filmed by " + x.name) + ". " +
                             (loved ? "People watch it again and again." : (liked ? "People want to see more." : (weak ? "Few people pass it on." : "It shows a mood, not the story.")));
                }
                else
                {
                    s.person = x.person;
                    s.headline = loved ? quoted(x.title) + " is a hit" : "New song from " + quoted(r.title) + ": " + quoted(x.title);
                    s.body = x.name + " wrote " + quoted(x.title) + " for " + r.studio + "'s " + quoted(r.title) + ". " +
                             (loved ? "About " + grouped(round_price(std::max<std::int64_t>(1, x.listeners), 1)) + " people hear it in its first weeks. Now they all know the film." :
                                      (liked ? "It is played a lot." : (weak ? "It is soon forgotten." : "Some people sing along.")));
                }
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        bool cover_projects(Desk& d, std::string* e)
        {
            const std::string plan_join = "project_plan pl JOIN project p ON p.id=pl.project_id";
            std::vector<ProjectRow> rows;
            if (!project_rows(d, "p.id", plan_join, "pl.greenlit_at BETWEEN ?1 AND ?2 AND p.stage<>'cancelled'", rows, e)) return false;
            for (const ProjectRow& r : rows)
            {
                Faces f;
                if (!faces_of(d.conn, r.project, r.home, f, e)) return false;
                Story s = film_story(r, "project", "official", "project.greenlit", "project_plan", 25 + f.star / 300 + (r.tier == "mega" ? 30 : r.tier == "tentpole" ? 15 : (r.tier == "high" ? 8 : 0)));
                s.headline = pick_line(std::array<const char*, 3>{"Green light for ", "It is going ahead: ", "Cameras get ready for "}, r.project) + quoted(r.title);
                s.body = r.studio + " will make " + quoted(r.title) + ", " + a_film(r.genre) + (f.text().empty() ? std::string() : " " + f.text()) + ". Preparations start now.";
                if (!d.publish(s, e)) return false;
            }

            // Announcements and trailers; what a showcase presented is written up with the showcase.
            const std::string campaign_join = "campaign ca JOIN project p ON p.id=ca.project_id JOIN project_plan pl ON pl.project_id=p.id";
            const std::string not_shown = " AND NOT EXISTS(SELECT 1 FROM showcase_item si JOIN showcase sh ON sh.id=si.showcase_id WHERE si.project_id=p.id AND si.outcome='shown' "
                                          "AND si.kind<>'first_look' AND sh.held_at=ca.started_at)";
            rows.clear();
            if (!project_rows(d, "ca.id", campaign_join, "ca.kind='announcement' AND ca.started_at BETWEEN ?1 AND ?2" + not_shown, rows, e)) return false;
            for (const ProjectRow& r : rows)
            {
                Faces f;
                if (!faces_of(d.conn, r.project, r.home, f, e)) return false;
                std::string series;
                {
                    Sql q(d.conn, "SELECT x.relation,f.name FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=? AND x.relation<>'original';");
                    q.i(r.project);
                    if (q.next()) series = " It is " + relation_text(q.col_t(0)) + " in the " + q.col_t(1) + " series.";
                    if (!q.ok()) return q.fail_into(e);
                }
                Story s = film_story(r, "project", "official", "project.announced", "campaign", 35 + f.star / 250 + (series.empty() ? 0 : 10));
                s.headline = r.studio + pick_line(std::array<const char*, 3>{" announces ", " presents ", " reveals "}, r.source) + quoted(r.title);
                s.body = quoted(r.title) + " is " + a_film(r.genre) + (f.text().empty() ? std::string() : " " + f.text()) + "." + series;
                if (!d.publish(s, e)) return false;
            }
            rows.clear();
            if (!project_rows(d, "ca.id", campaign_join, "ca.kind='trailer' AND ca.started_at BETWEEN ?1 AND ?2" + not_shown, rows, e)) return false;
            for (const ProjectRow& r : rows)
            {
                std::int64_t change = 0;
                {
                    Sql q(d.conn,
                        "SELECT a.anticipation-COALESCE((SELECT b.anticipation FROM audience_snapshot b WHERE b.project_id=a.project_id AND b.market_id=a.market_id AND b.id<a.id ORDER BY b.id DESC LIMIT 1),0) "
                        "FROM audience_snapshot a WHERE a.project_id=? AND a.campaign_id=? AND a.source='trailer';");
                    q.i(r.project).i(r.source);
                    if (q.next()) change = q.col_i(0);
                    if (!q.ok()) return q.fail_into(e);
                }
                std::int64_t last = 0;
                std::string rival;
                {
                    Sql q(d.conn,
                        "SELECT i.kind='final_trailer',COALESCE(p.working_title,'') FROM publicity_item i LEFT JOIN publicity_item o ON o.id=i.rival_item_id LEFT JOIN project p ON p.id=o.project_id "
                        "WHERE i.project_id=? AND i.campaign_id=?;");
                    q.i(r.project).i(r.source);
                    if (q.next())
                    {
                        last = q.col_i(0);
                        rival = q.col_t(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::string the = last != 0 ? "The final trailer of " : "The trailer of ";
                const std::int64_t much = last != 0 ? 180 : 300;
                Story s = film_story(r, "trailer", "official", "project.trailer", "campaign", 35 + std::min<std::int64_t>(25, std::abs(change) / 40));
                s.headline = change >= much ? the + quoted(r.title) + " excites people" : (change <= -much ? the + quoted(r.title) + " leaves people cold" : the + quoted(r.title) + " is out");
                s.body = r.studio + (last != 0 ? " shows " + quoted(r.title) + " one last time before it opens. " : " shows the first scenes of " + quoted(r.title) + ". ") +
                         (rival.empty() ? std::string() : "It had to share the day with " + quoted(rival) + ". ") +
                         (change >= much ? "More people look forward to the film now." : (change <= -much ? "Fewer people look forward to the film now." : "People take note, no more and no less."));
                if (!d.publish(s, e)) return false;
            }
            if (!cover_publicity(d, e)) return false;

            rows.clear();
            if (!project_rows(d, "p.id", plan_join, "pl.cancelled_at BETWEEN ?1 AND ?2 AND " + kPublicProject, rows, e)) return false;
            for (const ProjectRow& r : rows)
            {
                Story s = film_story(r, "project", "official", "project.cancelled", "project_plan", 40);
                s.headline = r.studio + " gives up " + quoted(r.title);
                s.body = r.studio + " will not finish " + quoted(r.title) + ", " + a_film(r.genre) + " it had promised.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        /** Well-known names who join a film the public already knows of. */
        bool cover_casting(Desk& d, std::string* e)
        {
            struct Row
            {
                ProjectRow r;
                std::int64_t person;
                std::string name, role;
            };
            std::vector<Row> rows;
            {
                const std::string sql = std::string("SELECT k.id,p.id,p.lead_company_id,co.home_market_id,co.name,p.working_title,k.person_id,pe.name,ro.role_kind FROM talent_contract k JOIN project p ON p.id=k.project_id "
                                                    "JOIN project_plan pl ON pl.project_id=p.id JOIN project_role ro ON ro.id=k.project_role_id JOIN person pe ON pe.id=k.person_id JOIN company co ON co.id=p.lead_company_id "
                                                    "WHERE k.signed_at BETWEEN ? AND ? AND k.status<>'terminated' AND ro.role_kind IN('director','lead_actor','composer') AND ") + kPublicSince + "<=k.signed_at ORDER BY k.id;";
                Sql q(d.conn, sql.c_str());
                q.i(d.from).i(d.now);
                while (q.next())
                {
                    Row x;
                    x.r.source = q.col_i(0);
                    x.r.project = q.col_i(1);
                    x.r.company = q.col_i(2);
                    x.r.home = q.col_i(3);
                    x.r.studio = q.col_t(4);
                    x.r.title = q.col_t(5);
                    x.person = q.col_i(6);
                    x.name = q.col_t(7);
                    x.role = q.col_t(8);
                    rows.push_back(std::move(x));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Row& x : rows)
            {
                std::int64_t pop = 0;
                if (!studio_detail::person_popularity(d.conn, x.person, x.r.home, pop)) return fail(e, d.conn.last_error());
                if (pop < kRumourMinPopularity && x.r.company != d.player) continue;
                Story s = film_story(x.r, "casting", "official", "casting.signed", "talent_contract", 25 + pop / 200);
                s.person = x.person;
                const bool music = x.role == "composer";
                s.headline = x.name + (x.role == "director" ? " will direct " : (music ? " will write the music for " : " joins ")) + quoted(x.r.title);
                s.body = x.r.studio + " has signed " + x.name + (x.role == "director" ? " to direct " : (music ? " as music director of " : " for a leading part in ")) + quoted(x.r.title) + ".";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        // ---- cinemas

        bool market_names(SqliteConnection& conn, std::int64_t run, std::string& out, std::string* e)
        {
            std::vector<std::string> names;
            Sql q(conn, "SELECT m.name FROM release_market rm JOIN market m ON m.id=rm.market_id WHERE rm.run_id=? ORDER BY m.id;");
            q.i(run);
            while (q.next()) names.push_back(in_sentence(q.col_t(0)));
            if (!q.ok()) return q.fail_into(e);
            out = names.size() > 4U ? num(static_cast<std::int64_t>(names.size())) + " markets" : joined(names);
            return true;
        }

        struct RunRow
        {
            ProjectRow r;
            std::int64_t release_at = 0, marathon = 0;
            bool returning = false;
        };

        bool run_rows(Desk& d, const std::string& where, std::vector<RunRow>& out, std::string* e, std::int64_t from, std::int64_t to)
        {
            const std::string sql = "SELECT r.id,r.project_id,r.producer_id,co.home_market_id,r.movie_id,co.name,mv.title," GREENLIGHT_GENRE_NAMES("mv", " and ") ",r.release_at,COALESCE(r.marathon_id,0),r.kind='re_release' FROM release_run r "
                                    "JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id JOIN genre g ON g.code=mv.genre_code WHERE " + where + " ORDER BY r.id;";
            Sql q(d.conn, sql.c_str());
            q.i(from).i(to);
            while (q.next())
            {
                RunRow x;
                x.r.source = q.col_i(0);
                x.r.project = q.col_i(1);
                x.r.company = q.col_i(2);
                x.r.home = q.col_i(3);
                x.r.movie = q.col_i(4);
                x.r.studio = q.col_t(5);
                x.r.title = q.col_t(6);
                x.r.genre = q.col_t(7);
                x.release_at = q.col_i(8);
                x.marathon = q.col_i(9);
                x.returning = q.col_i(10) != 0;
                out.push_back(std::move(x));
            }
            return q.ok() ? true : q.fail_into(e);
        }

        bool cover_dates(Desk& d, std::string* e)
        {
            std::vector<RunRow> runs;
            if (!run_rows(d, "r.planned_at BETWEEN ?1 AND ?2 AND r.status<>'cancelled'", runs, e, d.from, d.now)) return false;
            for (const RunRow& x : runs)
            {
                std::string where;
                if (!market_names(d.conn, x.r.source, where, e)) return false;
                if (x.marathon != 0)
                {
                    std::string name;
                    if (!text_of(d.conn, "SELECT name FROM marathon WHERE id=?;", x.marathon, name, e)) return false;
                    Story s = film_story(x.r, "release", "official", "release.marathon", "marathon", 35);
                    s.source_id = x.marathon;
                    s.headline = quoted(name) + " brings old favourites back on " + date_text(x.release_at);
                    s.body = x.r.studio + " shows films of one series together again, in " + where + ".";
                    if (!d.publish(s, e)) return false;
                    continue;
                }
                Story s = film_story(x.r, "release", "official", "release.dated", "release_run", x.returning ? 25 : 35);
                s.headline = quoted(x.r.title) + (x.returning ? " returns to cinemas on " : " opens on ") + date_text(x.release_at);
                s.body = x.r.studio + (x.returning ? " brings the film back in " : " shows its " + lower(x.r.genre) + " film in ") + where + ".";
                if (!d.publish(s, e)) return false;
            }
            runs.clear();
            if (!run_rows(d, "r.ended_at BETWEEN ?1 AND ?2 AND r.status='cancelled'", runs, e, d.from, d.now)) return false;
            for (const RunRow& x : runs)
            {
                Story s = film_story(x.r, "release", "official", "release.withdrawn", "release_run", 35);
                s.headline = quoted(x.r.title) + " will not open on " + date_text(x.release_at);
                s.body = x.r.studio + " takes the film off the calendar.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        // ---- records

        struct Feat
        {
            const char* kind;
            std::int64_t market, movie, run, admissions, gross, set_at;
        };

        std::string feat_text(const std::string& kind)
        {
            if (kind == "opening_day") return "the best first day";
            if (kind == "opening_weekend") return "the best opening weekend";
            return kind == "first_run" ? "the most tickets for one film" : "the busiest day in cinemas";
        }

        bool consider_record(Desk& d, const Feat& f, std::string* e)
        {
            if (f.admissions <= 0) return true;
            std::int64_t id = 0, held = 0, set_at = 0, since = 0, holder = 0;
            {
                Sql q(d.conn,
                    "SELECT id,admissions,set_at,COALESCE(movie_id,0),(SELECT min(o.recorded_at) FROM industry_record o WHERE o.market_id=r.market_id AND o.kind=r.kind) FROM industry_record r "
                    "WHERE market_id=? AND kind=? ORDER BY id DESC LIMIT 1;");
                q.i(f.market).t(f.kind);
                if (q.next())
                {
                    id = q.col_i(0);
                    held = q.col_i(1);
                    set_at = q.col_i(2);
                    holder = q.col_i(3);
                    since = q.col_i(4);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (id != 0 && f.admissions <= held) return true; // who reached it first keeps it
            Sql ins(d.conn,
                "INSERT INTO industry_record(kind,market_id,movie_id,run_id,admissions,gross_minor,currency_code,set_at,recorded_at,previous_id,rule_version_id) "
                "VALUES(?,?,?,?,?,?,(SELECT currency_code FROM market WHERE id=?2),?,?,?,?);");
            ins.t(f.kind).i(f.market).opt(ref(f.movie)).opt(ref(f.run)).i(f.admissions).i(f.gross).i(f.set_at).i(d.now).opt(ref(id)).i(kRuleMedia);
            if (!ins.exec(e)) return false;
            const std::int64_t record = pc::last_insert_id(d.conn);
            const std::string kind = f.kind;
            // In the first year every busy day would be a record.
            if (id == 0 || (kind != "first_run" && d.now - since < kRecordQuietDays * kDay)) return true;
            if (kind == "cinema_day" && f.set_at - set_at < kCinemaDayRestDays * kDay) return true;
            std::string market, title, studio, before;
            std::int64_t company = 0, project = 0;
            if (!text_of(d.conn, "SELECT name FROM market WHERE id=?;", f.market, market, e)) return false;
            market = in_sentence(market);
            if (holder != 0 && !text_of(d.conn, "SELECT title FROM movie WHERE id=?;", holder, before, e)) return false;
            if (f.movie != 0)
            {
                Sql q(d.conn, "SELECT mv.title,co.name,co.id,p.id FROM movie mv JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id WHERE mv.id=?;");
                q.i(f.movie);
                if (q.next())
                {
                    title = q.col_t(0);
                    studio = q.col_t(1);
                    company = q.col_i(2);
                    project = q.col_i(3);
                }
                if (!q.ok()) return q.fail_into(e);
            }
            Story s;
            s.topic = "record";
            s.key = "record.broken";
            s.source = "industry_record";
            s.source_id = record;
            s.weight = kind == "first_run" ? 90 : (kind == "cinema_day" ? 60 : 80);
            s.company = company;
            s.project = project;
            s.movie = f.movie;
            s.market = f.market;
            if (kind == "cinema_day")
            {
                s.headline = "Cinemas in " + market + " have never been so full";
                s.body = grouped(f.admissions) + " tickets were sold on " + date_text(f.set_at) + ", all films together. The old record was " + grouped(held) + ", on " + date_text(set_at) + ".";
            }
            else
            {
                s.headline = kind == "first_run" ? "Nothing has ever sold more tickets in " + market + " than " + quoted(title) :
                                                   quoted(title) + " sets a record in " + market;
                s.body = studio + "'s film has " + feat_text(kind) + " " + market + " has seen: " + grouped(f.admissions) + " tickets. The old record was " + grouped(held) +
                         (before.empty() || holder == f.movie ? std::string() : ", by " + quoted(before)) + ".";
            }
            if (!d.publish(s, e)) return false;
            d.write(company, "media.record", "A record: " + quoted(title), s.headline + ". " + s.body, film_payload(project, f.movie));
            return true;
        }

        bool cover_cinemas(Desk& d, std::string* e)
        {
            const std::int64_t today = cal::start_of_day(d.now);
            // First days, opening weekends and the whole of yesterday.
            std::vector<Feat> feats;
            for (const auto& [kind, days] : {std::pair<const char*, std::int64_t>{"opening_day", 1}, std::pair<const char*, std::int64_t>{"opening_weekend", 3}})
            {
                Sql q(d.conn,
                    "SELECT s.market_id,r.movie_id,r.id,COALESCE(sum(s.admissions),0),sum(s.gross_minor),r.release_at FROM release_run r JOIN show_day s ON s.run_id=r.id AND s.day<?2 AND s.recognized_at IS NOT NULL "
                    "WHERE r.release_at=?1 AND r.kind='original' AND r.status IN('playing','completed') GROUP BY s.market_id,r.id ORDER BY 4 DESC,r.id;");
                q.i(today - days * kDay).i(today);
                while (q.next()) feats.push_back(Feat{kind, q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5)});
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(d.conn,
                    "SELECT m.id,COALESCE(sum(s.admissions),0),COALESCE(sum(s.gross_minor),0) FROM market m CROSS JOIN show_day s ON s.market_id=m.id AND s.day=? AND s.recognized_at IS NOT NULL GROUP BY m.id ORDER BY m.id;");
                q.i(today - kDay);
                while (q.next()) feats.push_back(Feat{"cinema_day", q.col_i(0), 0, 0, q.col_i(1), q.col_i(2), today - kDay});
                if (!q.ok()) return q.fail_into(e);
            }
            // The biggest comes first, so only the best film of a day can take a record.
            for (const Feat& f : feats)
            {
                if (!consider_record(d, f, e)) return false;
            }

            // Opening weekends.
            std::vector<RunRow> runs;
            if (!run_rows(d, "r.release_at BETWEEN ?1 AND ?2 AND r.kind='original' AND r.status IN('playing','completed')", runs, e, today - 3 * kDay, today - 3 * kDay)) return false;
            for (const RunRow& x : runs)
            {
                std::string where, market;
                if (!market_names(d.conn, x.r.source, where, e)) return false;
                std::int64_t main_market = 0, sold = 0, wom = 0, weight = 0;
                {
                    Sql q(d.conn, "SELECT market_id,admissions_total,wom FROM release_market WHERE run_id=? ORDER BY market_id=? DESC,admissions_total DESC,market_id;");
                    q.i(x.r.source).i(x.r.home);
                    while (q.next())
                    {
                        if (main_market == 0) main_market = q.col_i(0);
                        sold += q.col_i(1);
                        if (q.col_null(2)) continue;
                        wom += q.col_i(2) / 100 * q.col_i(1);
                        weight += q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                std::int64_t rank = 0;
                {
                    Sql q(d.conn,
                        "SELECT count(*) FROM (SELECT run_id,sum(admissions) AS n FROM show_day WHERE market_id=?1 AND day BETWEEN ?2 AND ?3 AND recognized_at IS NOT NULL GROUP BY run_id) "
                        "WHERE n>=(SELECT COALESCE(sum(admissions),0) FROM show_day WHERE market_id=?1 AND day BETWEEN ?2 AND ?3 AND recognized_at IS NOT NULL AND run_id=?4);");
                    q.i(main_market).i(x.release_at).i(today - kDay).i(x.r.source);
                    if (!q.one(rank, e)) return false;
                }
                if (!text_of(d.conn, "SELECT name FROM market WHERE id=?;", main_market, market, e)) return false;
                market = in_sentence(market);
                Story s = film_story(x.r, "box_office", "reported", "box_office.opening", "release_run", rank == 1 ? 60 : (rank <= 3 ? 45 : 25));
                s.market = main_market;
                s.headline = sold == 0 ? "Nobody comes to see " + quoted(x.r.title) : (rank == 1 ? quoted(x.r.title) + " opens at number one in " + market :
                             (rank <= 5 ? quoted(x.r.title) + " opens at number " + num(rank) + " in " + market : quoted(x.r.title) + " opens quietly"));
                s.body = grouped(sold) + " people saw " + x.r.studio + "'s film in its first three days, in " + where + "." +
                         (weight > 0 ? " They give it " + num(wom / weight) + " out of 100." : std::string());
                if (!d.publish(s, e)) return false;
            }

            // Runs that are over.
            runs.clear();
            if (!run_rows(d, "r.ended_at BETWEEN ?1 AND ?2 AND r.kind='original' AND r.status='completed'", runs, e, d.from, d.now)) return false;
            for (const RunRow& x : runs)
            {
                std::int64_t total = 0, score = 0;
                bool found = false;
                {
                    Sql q(d.conn, "SELECT total_admissions,audience_score FROM film_result WHERE run_id=?;");
                    q.i(x.r.source);
                    if (q.next())
                    {
                        total = q.col_i(0);
                        score = q.col_i(1);
                        found = true;
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                std::vector<Feat> totals;
                {
                    Sql q(d.conn, "SELECT market_id,admissions_total,gross_total_minor FROM release_market WHERE run_id=? ORDER BY market_id;");
                    q.i(x.r.source);
                    while (q.next()) totals.push_back(Feat{"first_run", q.col_i(0), x.r.movie, x.r.source, q.col_i(1), q.col_i(2), today});
                    if (!q.ok()) return q.fail_into(e);
                }
                for (const Feat& f : totals)
                {
                    if (!consider_record(d, f, e)) return false;
                }
                if (!found) continue;
                Story s = film_story(x.r, "box_office", "reported", "box_office.final", "release_run", 25 + (score >= 75 ? 15 : 0));
                s.headline = score >= 75 ? "A favourite says goodbye: " + quoted(x.r.title) : (score <= 40 ? "Few will miss " + quoted(x.r.title) : quoted(x.r.title) + " leaves cinemas");
                s.body = grouped(total) + " people saw it. Audiences give it " + num(score) + " out of 100.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        // ---- milestones

        bool add_milestone(Desk& d, const char* kind, std::int64_t company, std::int64_t movie, std::int64_t person, std::int64_t value, std::int64_t& id, std::string* e)
        {
            Sql ins(d.conn, "INSERT INTO milestone(kind,company_id,movie_id,person_id,value,reached_at,rule_version_id) VALUES(?,?,?,?,?,?,?) "
                            "ON CONFLICT(kind,COALESCE(company_id,person_id,movie_id),value) DO NOTHING;");
            ins.t(kind).opt(ref(company)).i(movie).opt(ref(person)).i(value).i(d.now).i(kRuleMedia);
            if (!ins.exec(e)) return false;
            id = pc::rows_changed(d.conn) > 0 ? pc::last_insert_id(d.conn) : 0;
            return true;
        }

        /** The highest step passed between two figures, 0 if none. */
        template <std::size_t N> std::int64_t step_passed(const std::array<std::int64_t, N>& steps, std::int64_t before, std::int64_t after)
        {
            std::int64_t best = 0;
            for (std::int64_t s : steps)
            {
                if (before < s && s <= after) best = s;
            }
            return best;
        }

        bool cover_milestones(Desk& d, std::string* e)
        {
            constexpr std::array<std::int64_t, 9> kFilms = {1, 10, 25, 50, 100, 150, 200, 300, 500};
            constexpr std::array<std::int64_t, 8> kStudioPeople = {10'000'000, 25'000'000, 50'000'000, 100'000'000, 250'000'000, 500'000'000, 1'000'000'000, 2'500'000'000};
            constexpr std::array<std::int64_t, 6> kFilmPeople = {5'000'000, 10'000'000, 25'000'000, 50'000'000, 100'000'000, 250'000'000};
            constexpr std::array<std::int64_t, 4> kPersonFilms = {25, 50, 75, 100};
            struct Done
            {
                std::int64_t movie = 0, company = 0, project = 0, people = 0;
                bool first = false;
                std::string title, studio;
            };
            std::vector<Done> done;
            {
                Sql q(d.conn,
                    "SELECT r.movie_id,r.producer_id,r.project_id,(SELECT COALESCE(sum(rm.admissions_total),0) FROM release_market rm WHERE rm.run_id=r.id),r.kind='original',mv.title,co.name FROM release_run r "
                    "JOIN movie mv ON mv.id=r.movie_id JOIN company co ON co.id=r.producer_id WHERE r.ended_at BETWEEN ? AND ? AND r.status='completed' ORDER BY r.id;");
                q.i(cal::start_of_day(d.now)).i(d.now);
                while (q.next())
                {
                    Done x;
                    x.movie = q.col_i(0);
                    x.company = q.col_i(1);
                    x.project = q.col_i(2);
                    x.people = q.col_i(3);
                    x.first = q.col_i(4) != 0;
                    x.title = q.col_t(5);
                    x.studio = q.col_t(6);
                    done.push_back(std::move(x));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            if (done.empty()) return true;
            struct Studio
            {
                std::int64_t films = 0, people = 0;
                const Done* last = nullptr;
            };
            std::map<std::int64_t, Studio> studios;
            std::map<std::int64_t, std::pair<std::int64_t, const Done*>> people; // person -> films finished today
            const auto tell = [&](const Done& x, std::int64_t id, std::int64_t person, std::int64_t weight, const std::string& headline, const std::string& body)
            {
                Story s;
                s.topic = "milestone";
                s.key = "milestone.reached";
                s.source = "milestone";
                s.source_id = id;
                s.headline = headline;
                s.body = body;
                s.weight = weight;
                s.company = x.company;
                s.project = x.project;
                s.movie = x.movie;
                s.person = person;
                if (!d.publish(s, e)) return false;
                if (person == 0) d.write(x.company, "media.milestone", headline, body, film_payload(x.project, x.movie));
                return true;
            };
            for (const Done& x : done)
            {
                Studio& st = studios[x.company];
                st.films += x.first ? 1 : 0;
                st.people += x.people;
                st.last = &x;
                std::int64_t life = 0;
                {
                    Sql q(d.conn, "SELECT COALESCE((SELECT h.admissions FROM historical_release h WHERE h.movie_id=?1),0)+COALESCE((SELECT sum(rm.admissions_total) FROM release_run r JOIN release_market rm "
                                  "ON rm.run_id=r.id WHERE r.movie_id=?1 AND r.status='completed'),0);");
                    q.i(x.movie);
                    if (!q.one(life, e)) return false;
                }
                const std::int64_t step = step_passed(kFilmPeople, life - x.people, life);
                std::int64_t id = 0;
                if (step > 0 && !add_milestone(d, "film_audience", 0, x.movie, 0, step, id, e)) return false;
                if (id != 0 && !tell(x, id, 0, 45 + (step >= 25'000'000 ? 20 : 0), grouped(step) + " people have seen " + quoted(x.title), x.studio + "'s film has passed " + grouped(step) + " tickets in all its runs together."))
                {
                    return false;
                }
                if (!x.first) continue;
                Sql q(d.conn, "SELECT DISTINCT person_id FROM movie_credit WHERE movie_id=? AND role_kind IN('director','lead_actor') ORDER BY person_id;");
                q.i(x.movie);
                while (q.next())
                {
                    auto& p = people[q.col_i(0)];
                    ++p.first;
                    p.second = &x;
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [company, st] : studios)
            {
                std::int64_t films = 0, total = 0, id = 0;
                {
                    Sql q(d.conn,
                        "SELECT (SELECT count(*) FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=?1),"
                        "COALESCE((SELECT sum(h.admissions) FROM project p JOIN movie mv ON mv.project_id=p.id JOIN historical_release h ON h.movie_id=mv.id WHERE p.lead_company_id=?1),0)"
                        "+COALESCE((SELECT sum(rm.admissions_total) FROM release_run r JOIN release_market rm ON rm.run_id=r.id WHERE r.producer_id=?1 AND r.status='completed'),0);");
                    q.i(company);
                    if (q.next())
                    {
                        films = q.col_i(0);
                        total = q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                std::int64_t step = step_passed(kFilms, films - st.films, films);
                if (step > 0 && !add_milestone(d, "studio_films", company, st.last->movie, 0, step, id, e)) return false;
                if (id != 0 && !tell(*st.last, id, 0, 40, step == 1 ? st.last->studio + " finishes its first film run" : st.last->studio + " has released " + num(step) + " films",
                                     step == 1 ? "With " + quoted(st.last->title) + " a new studio has shown its first film to the public." : quoted(st.last->title) + " is number " + num(films) + " in the studio's history."))
                {
                    return false;
                }
                step = step_passed(kStudioPeople, total - st.people, total);
                id = 0;
                if (step > 0 && !add_milestone(d, "studio_audience", company, st.last->movie, 0, step, id, e)) return false;
                if (id != 0 && !tell(*st.last, id, 0, 50, grouped(step) + " people have watched a film by " + st.last->studio, "All its films together have passed " + grouped(step) + " cinema tickets."))
                {
                    return false;
                }
            }
            for (const auto& [person, count] : people)
            {
                std::int64_t films = 0, id = 0;
                {
                    Sql q(d.conn, "SELECT count(DISTINCT mc.movie_id) FROM movie_credit mc WHERE mc.person_id=? AND "
                            "(EXISTS(SELECT 1 FROM historical_release h WHERE h.movie_id=mc.movie_id) OR EXISTS(SELECT 1 FROM film_result f WHERE f.movie_id=mc.movie_id));");
                    q.i(person);
                    if (!q.one(films, e)) return false;
                }
                const std::int64_t step = step_passed(kPersonFilms, films - count.first, films);
                if (step == 0) continue;
                std::string name;
                if (!add_milestone(d, "person_films", 0, count.second->movie, person, step, id, e) || !text_of(d.conn, "SELECT name FROM person WHERE id=?;", person, name, e)) return false;
                if (id != 0 && !tell(*count.second, id, person, 40, name + " has made " + num(step) + " films", quoted(count.second->title) + " is the latest in a long career.")) return false;
            }
            return true;
        }

        // ---- awards, deals, series and old films

        bool cover_awards(Desk& d, std::string* e)
        {
            struct Edition
            {
                std::int64_t id = 0, market = 0;
                std::string name, scope;
            };
            const auto editions = [&](const char* sql, std::vector<Edition>& out)
            {
                Sql q(d.conn, sql);
                q.i(d.from).i(d.now);
                while (q.next()) out.push_back(Edition{q.col_i(0), q.col_i(1), q.col_t(2), q.col_t(3)});
                return q.ok() ? true : q.fail_into(e);
            };
            std::vector<Edition> list;
            if (!editions("SELECT ev.id,COALESCE(b.market_id,0),b.name,b.scope FROM award_event ev JOIN award_body b ON b.id=ev.body_id WHERE ev.nominations_at BETWEEN ? AND ? AND ev.status IN('nominated','complete') ORDER BY ev.id;", list)) return false;
            for (const Edition& x : list)
            {
                std::string title, studio;
                std::int64_t most = 0, films = 0, movie = 0, company = 0, project = 0;
                {
                    Sql q(d.conn,
                        "SELECT n.movie_id,mv.title,co.name,co.id,mv.project_id,count(*),(SELECT count(DISTINCT o.movie_id) FROM award_nomination o JOIN award_category oc ON oc.id=o.category_id WHERE oc.award_event_id=?1) "
                        "FROM award_nomination n JOIN award_category c ON c.id=n.category_id JOIN movie mv ON mv.id=n.movie_id JOIN company co ON co.id=n.company_id WHERE c.award_event_id=?1 "
                        "GROUP BY n.movie_id ORDER BY count(*) DESC,n.movie_id LIMIT 1;");
                    q.i(x.id);
                    if (q.next())
                    {
                        movie = q.col_i(0);
                        title = q.col_t(1);
                        studio = q.col_t(2);
                        company = q.col_i(3);
                        project = q.col_i(4);
                        most = q.col_i(5);
                        films = q.col_i(6);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                if (movie == 0) continue;
                const bool festival = x.scope == "festival";
                Story s;
                s.topic = "awards";
                s.reliability = "official";
                s.key = "awards.nominations";
                s.source = "award_event";
                s.source_id = x.id;
                s.weight = festival ? 35 : 50;
                s.market = x.market;
                if (festival)
                {
                    s.headline = x.name + " presents its competition";
                    s.body = num(films) + (films == 1 ? " film competes" : " films compete") + " for the prizes, among them " + quoted(title) + " by " + studio + ".";
                }
                else
                {
                    s.company = company;
                    s.project = project;
                    s.movie = movie;
                    s.headline = quoted(title) + " leads the nominations of the " + x.name;
                    s.body = studio + "'s film is nominated " + num(most) + (most == 1 ? " time" : " times") + ". " + num(films) + (films == 1 ? " film is" : " films are") + " in the running.";
                }
                if (!d.publish(s, e)) return false;
            }
            list.clear();
            if (!editions("SELECT ev.id,COALESCE(b.market_id,0),b.name,b.scope FROM award_event ev JOIN award_body b ON b.id=ev.body_id WHERE ev.ceremony_at BETWEEN ? AND ? AND ev.status='complete' ORDER BY ev.id;", list)) return false;
            for (const Edition& x : list)
            {
                struct Win
                {
                    std::int64_t movie, company, project;
                    std::string category, title, studio, person;
                    bool top;
                };
                std::vector<Win> wins;
                {
                    Sql q(d.conn,
                        "SELECT n.movie_id,n.company_id,mv.project_id,c.name,mv.title,co.name,COALESCE((SELECT p.name FROM person p WHERE p.id=n.person_id),''),c.code IN('best_film','grand_prize') FROM award_result r "
                        "JOIN award_nomination n ON n.id=r.nomination_id JOIN award_category c ON c.id=r.category_id JOIN movie mv ON mv.id=n.movie_id JOIN company co ON co.id=n.company_id "
                        "WHERE c.award_event_id=? ORDER BY c.code IN('best_film','grand_prize') DESC,c.display_order;");
                    q.i(x.id);
                    while (q.next()) wins.push_back(Win{q.col_i(0), q.col_i(1), q.col_i(2), q.col_t(3), q.col_t(4), q.col_t(5), q.col_t(6), q.col_i(7) != 0});
                    if (!q.ok()) return q.fail_into(e);
                }
                if (wins.empty()) continue;
                const Win& top = wins.front();
                Story s;
                s.topic = "awards";
                s.reliability = "official";
                s.key = "awards.results";
                s.source = "award_event";
                s.source_id = x.id;
                s.weight = x.scope == "festival" ? 55 : 75;
                s.market = x.market;
                s.company = top.company;
                s.project = top.project;
                s.movie = top.movie;
                s.headline = quoted(top.title) + " wins " + top.category + " at the " + x.name;
                for (const Win& w : wins) s.body += (s.body.empty() ? "" : " ") + w.category + ": " + (w.person.empty() ? quoted(w.title) + " (" + w.studio + ")" : w.person + " for " + quoted(w.title)) + ".";
                if (!d.publish(s, e)) return false;
                // The first prize of a studio that started from nothing.
                std::set<std::int64_t> told;
                for (const Win& w : wins)
                {
                    if (!told.insert(w.company).second) continue;
                    std::int64_t older = 0, id = 0;
                    {
                        Sql q(d.conn,
                            "SELECT EXISTS(SELECT 1 FROM project p JOIN movie mv ON mv.project_id=p.id JOIN historical_release h ON h.movie_id=mv.id WHERE p.lead_company_id=?1) OR EXISTS(SELECT 1 FROM award_result r "
                            "JOIN award_nomination n ON n.id=r.nomination_id JOIN award_category c ON c.id=r.category_id WHERE n.company_id=?1 AND c.award_event_id<>?2 AND r.finalized_at<=?3);");
                        q.i(w.company).i(x.id).i(d.now);
                        if (!q.one(older, e)) return false;
                    }
                    if (older != 0) continue;
                    if (!add_milestone(d, "first_award", w.company, w.movie, 0, 1, id, e)) return false;
                    if (id == 0) continue;
                    Story m;
                    m.topic = "milestone";
                    m.key = "milestone.reached";
                    m.source = "milestone";
                    m.source_id = id;
                    m.weight = 55;
                    m.company = w.company;
                    m.project = w.project;
                    m.movie = w.movie;
                    m.headline = w.studio + " wins its first prize";
                    m.body = w.category + " for " + quoted(w.title) + " at the " + x.name + ".";
                    if (!d.publish(m, e)) return false;
                    d.write(w.company, "media.milestone", m.headline, m.body, film_payload(w.project, w.movie));
                }
            }
            return true;
        }

        bool cover_deals(Desk& d, std::string* e)
        {
            struct Deal
            {
                std::int64_t id, movie, project, owner, from_day, until;
                std::string title, studio, partner, language, where;
            };
            std::vector<Deal> deals;
            {
                const std::string sql = std::string("SELECT g.id,g.movie_id,mv.project_id,g.grantor_id,g.starts_at,g.ends_at,mv.title,co.name,pt.name,"
                    "(SELECT group_concat(") + in_sentence_sql("m.name") + ",', ') FROM rights_market rm JOIN market m ON m.id=rm.market_id WHERE rm.grant_id=g.id),(SELECT count(*) FROM rights_market rm WHERE rm.grant_id=g.id) "
                    "FROM rights_grant g JOIN movie mv ON mv.id=g.movie_id JOIN company co ON co.id=g.grantor_id JOIN company pt ON pt.id=g.grantee_id WHERE g.signed_at BETWEEN ? AND ? AND g.state<>'draft' ORDER BY g.id;";
                Sql q(d.conn, sql.c_str());
                q.i(d.from).i(d.now);
                while (q.next())
                {
                    deals.push_back(Deal{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_t(6), q.col_t(7), q.col_t(8), "", q.col_i(10) > 4 ? num(q.col_i(10)) + " markets" : q.col_t(9)});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Deal& x : deals)
            {
                Story s;
                s.topic = "deal";
                s.reliability = "official";
                s.key = "deal.streaming";
                s.source = "rights_grant";
                s.source_id = x.id;
                s.weight = 25;
                s.company = x.owner;
                s.project = x.project;
                s.movie = x.movie;
                s.headline = x.partner + " will stream " + quoted(x.title);
                s.body = "The film by " + x.studio + " can be watched from " + date_text(x.from_day) + " until " + date_text(x.until) + ", in " + x.where + ". Neither side names the price.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        /** T7.19: two studios make a film together. Known as soon as the film is, or once they sign, if everybody knows it already. */
        bool cover_partners(Desk& d, std::string* e)
        {
            struct Pair
            {
                std::int64_t id, project, movie, lead;
                std::string title, studio, partner;
            };
            std::vector<Pair> pairs;
            {
                const std::string known = std::string("max(x.signed_at,") + kPublicSince + ")";
                const std::string sql = "SELECT x.id,p.id,COALESCE(mv.id,0),x.lead_id,COALESCE(mv.title,p.working_title),l.name,o.name FROM coproduction x JOIN project p ON p.id=x.project_id JOIN project_plan pl ON pl.project_id=p.id "
                                        "JOIN company l ON l.id=x.lead_id JOIN company o ON o.id=x.partner_id LEFT JOIN movie mv ON mv.project_id=p.id WHERE x.status<>'ended' AND " + kPublicProject + " AND " + known + " BETWEEN ?1 AND ?2 ORDER BY x.id;";
                Sql q(d.conn, sql.c_str());
                q.i(d.from).i(d.now);
                while (q.next()) pairs.push_back(Pair{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_t(4), q.col_t(5), q.col_t(6)});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Pair& x : pairs)
            {
                Story s;
                s.topic = "deal";
                s.reliability = "official";
                s.key = "deal.partners";
                s.source = "coproduction";
                s.source_id = x.id;
                s.weight = 30;
                s.company = x.lead;
                s.project = x.project;
                s.movie = x.movie;
                s.headline = x.studio + " and " + x.partner + " make " + quoted(x.title) + " together";
                s.body = x.studio + " leads the film and " + x.partner + " pays a part of it. Neither side says how large that part is.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        bool cover_series(Desk& d, std::string* e)
        {
            struct Plan
            {
                std::int64_t id, company;
                std::string title, relation, franchise, studio, genre;
                bool dropped;
            };
            std::vector<Plan> plans;
            {
                Sql q(d.conn,
                    "SELECT x.id,f.owner_id,x.title,x.relation,f.name,co.name," GREENLIGHT_GENRE_NAMES("x", " and ") ",0 FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN company co ON co.id=f.owner_id JOIN genre g ON g.code=x.genre_code "
                    "WHERE x.announced_at BETWEEN ?1 AND ?2 AND x.project_id IS NULL AND x.dropped_at IS NULL "
                    "AND NOT EXISTS(SELECT 1 FROM franchise_phase h WHERE h.id=x.phase_id AND h.announced_at=x.announced_at) " // one story for the whole phase
                    "AND NOT EXISTS(SELECT 1 FROM showcase_item si JOIN showcase sh ON sh.id=si.showcase_id WHERE si.film_id=x.id AND si.outcome='shown' AND sh.held_at=x.announced_at) "
                    "UNION ALL SELECT x.id,f.owner_id,x.title,x.relation,f.name,co.name," GREENLIGHT_GENRE_NAMES("x", " and ") ",1 FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN company co ON co.id=f.owner_id JOIN genre g ON g.code=x.genre_code "
                    "WHERE x.dropped_at BETWEEN ?1 AND ?2 AND x.announced_at IS NOT NULL ORDER BY 1;");
                q.i(d.from).i(d.now);
                while (q.next()) plans.push_back(Plan{q.col_i(0), q.col_i(1), q.col_t(2), q.col_t(3), q.col_t(4), q.col_t(5), q.col_t(6), q.col_i(7) != 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Plan& x : plans)
            {
                Story s;
                s.topic = "franchise";
                s.reliability = "official";
                s.key = x.dropped ? "franchise.dropped" : "franchise.promised";
                s.source = "franchise_film";
                s.source_id = x.id;
                s.weight = x.dropped ? 40 : 45;
                s.company = x.company;
                s.headline = x.dropped ? "No " + quoted(x.title) + " after all" : x.studio + " promises " + quoted(x.title);
                s.body = x.dropped ? x.studio + " drops the film it had promised for the " + x.franchise + " series." :
                                     quoted(x.title) + " is " + relation_text(x.relation) + " in the " + x.franchise + " series, " + a_film(x.genre) + ". Work on it has not begun.";
                if (!d.publish(s, e)) return false;
            }
            std::vector<std::pair<ProjectRow, std::string>> viral;
            {
                Sql q(d.conn,
                    "SELECT t.id,mv.id,mv.project_id,co.id,mv.title,co.name,t.cause FROM viral_moment t JOIN movie mv ON mv.id=t.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id "
                    "WHERE t.at_minute BETWEEN ? AND ? ORDER BY t.id;");
                q.i(d.from).i(d.now);
                while (q.next())
                {
                    ProjectRow r;
                    r.source = q.col_i(0);
                    r.movie = q.col_i(1);
                    r.project = q.col_i(2);
                    r.company = q.col_i(3);
                    r.title = q.col_t(4);
                    r.studio = q.col_t(5);
                    viral.emplace_back(std::move(r), q.col_t(6));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [r, cause] : viral)
            {
                Story s = film_story(r, "talk", "reported", "talk.viral", "viral_moment", 40);
                s.headline = "Suddenly everybody talks about " + quoted(r.title);
                s.body = cause + " " + r.studio + " made the film years ago.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        /** T7.10: phases of a franchise that were announced or are over, and a letter about the player's own. */
        bool cover_phases(Desk& d, std::string* e)
        {
            struct Phase
            {
                std::int64_t id, company, franchise, ordinal, total;
                std::string name, series, studio, outcome, currency;
                bool over;
            };
            std::vector<Phase> phases;
            {
                Sql q(d.conn,
                    "SELECT h.id,f.owner_id,f.id,h.ordinal,h.name,f.name,co.name,COALESCE(h.outcome,''),o.over,"
                    "(SELECT COALESCE(sum(k.total_minor),0) FROM franchise_film x JOIN movie mv ON mv.project_id=x.project_id JOIN run_collection k ON k.movie_id=mv.id WHERE x.phase_id=h.id),"
                    "(SELECT m.currency_code FROM career k JOIN company c ON c.id=k.player_company_id JOIN market m ON m.id=c.home_market_id WHERE k.id=1) "
                    "FROM (SELECT id,0 AS over FROM franchise_phase WHERE announced_at BETWEEN ?1 AND ?2 UNION ALL SELECT id,1 FROM franchise_phase WHERE ended_at BETWEEN ?1 AND ?2) o "
                    "JOIN franchise_phase h ON h.id=o.id JOIN franchise f ON f.id=h.franchise_id JOIN company co ON co.id=f.owner_id ORDER BY o.over,h.id;");
                q.i(d.from).i(d.now);
                while (q.next()) phases.push_back(Phase{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(9), q.col_t(4), q.col_t(5), q.col_t(6), q.col_t(7), q.col_t(10), q.col_i(8) != 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Phase& x : phases)
            {
                std::vector<std::string> films;
                std::int64_t shown = 0, dropped = 0;
                {
                    Sql q(d.conn,
                        "SELECT COALESCE(p.working_title,x.title),x.planned_for,x.dropped_at IS NOT NULL FROM franchise_film x LEFT JOIN project p ON p.id=x.project_id WHERE x.phase_id=? AND x.planned_for IS NOT NULL ORDER BY x.planned_for,x.id;");
                    q.i(x.id);
                    while (q.next())
                    {
                        films.push_back(quoted(q.col_t(0)) + (x.over ? std::string() : " for " + quarter_text(q.col_i(1))));
                        if (q.col_i(2) != 0) ++dropped;
                        else ++shown;
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::string count = num(static_cast<std::int64_t>(films.size())), title = "Phase " + num(x.ordinal) + ", " + x.name + ",";
                Story s;
                s.topic = "franchise";
                s.reliability = "official";
                s.key = x.over ? "franchise.phase_over" : "franchise.phase";
                s.source = "franchise_phase";
                s.source_id = x.id;
                s.weight = x.over ? 45 : 60;
                s.company = x.company;
                std::string letter;
                if (!x.over)
                {
                    s.headline = x.studio + " announces " + count + " films of " + x.series;
                    s.body = title + " brings " + joined(films) + ".";
                    letter = "People now wait for every film of " + title + " and look forward to each a little more. Keep to the quarters: " + joined(films) + ".";
                }
                else
                {
                    const std::string all = shown == 0 ? std::string() : " Its films collected " + money(d.conn, x.total, x.currency) + " in all countries together.";
                    s.headline = x.outcome == "given_up" ? "No " + x.name + " after all" : "The end of " + x.name;
                    s.body = title + (x.outcome == "kept" ? " of " + x.series + " is over. Every film came as " + x.studio + " had promised."
                                      : x.outcome == "given_up" ? " of " + x.series + " was promised by " + x.studio + ", but none of its films was made."
                                      : dropped > 0 ? " of " + x.series + " is over. Not every film that " + x.studio + " had promised was made." : " of " + x.series + " is over. Not every film came when " + x.studio + " had promised it.") + all;
                    letter = s.body + (x.outcome == "kept" ? " People think a little better of " + x.series + " for it." : "");
                }
                bool fresh = false;
                if (!d.publish(s, fresh, e)) return false;
                if (fresh) d.write(x.company, x.over ? "franchise.phase_over" : "franchise.phase", x.over ? x.series + ": " + x.name + " is over" : x.series + ": " + x.name + " is announced", letter,
                                   "{\"franchise_id\":" + num(x.franchise) + ",\"phase_id\":" + num(x.id) + "}");
            }
            return true;
        }

        /** Where somebody new comes from, as the press puts it. */
        const char* origin_text(const std::string& origin)
        {
            constexpr std::array<std::pair<const char*, const char*>, 14> kOrigins = {{{"acting_school", "acting school"},
                                                                                      {"theatre", "the stage"},
                                                                                      {"short_films", "short films"},
                                                                                      {"television", "television"},
                                                                                      {"music", "music"},
                                                                                      {"modelling", "modelling"},
                                                                                      {"film_school", "film school"},
                                                                                      {"commercials", "commercials"},
                                                                                      {"novels", "novels"},
                                                                                      {"camera_crew", "work on camera crews"},
                                                                                      {"photography", "photography"},
                                                                                      {"music_school", "music school"},
                                                                                      {"bands", "bands"},
                                                                                      {"cutting_room", "work as an assistant editor"}}};
            for (const auto& [code, text] : kOrigins)
            {
                if (origin == code) return text;
            }
            return "journalism";
        }

        std::string with_article(const std::string& profession)
        {
            const std::string words = role_words(profession);
            return (words.front() == 'a' || words.front() == 'e' ? "an " : "a ") + words;
        }

        /** T6.7: who stops and who begins, which studios open and close, and where more or fewer people go to the cinema. */
        bool cover_industry(Desk& d, std::string* e)
        {
            struct Item
            {
                std::int64_t id = 0, market = 0, person = 0, company = 0, value = 0, fame = 0, age = 0, founded = 0;
                bool ours = false;
                std::string kind, detail, name, studio, where, craft, best;
            };
            std::vector<Item> items;
            {
                static const std::string sql = "SELECT i.id,i.kind,i.market_id,COALESCE(i.person_id,0),COALESCE(i.company_id,0),COALESCE(i.value,0),COALESCE(i.detail,''),COALESCE(p.name,''),COALESCE(c.name,'')," + in_sentence_sql("m.name") +
                    ",COALESCE((SELECT f.profession FROM person_profession f WHERE f.person_id=p.id AND f.is_primary=1),''),"
                    "COALESCE((SELECT x.rating FROM person_popularity x WHERE x.person_id=p.id AND x.market_id=p.home_market_id ORDER BY x.at_minute DESC LIMIT 1),0),COALESCE((i.at_minute-p.born_at)/525949,0),COALESCE(c.founded_at,0),"
                    "COALESCE((SELECT mv.title FROM movie_credit k JOIN movie mv ON mv.id=k.movie_id JOIN public_release h ON h.movie_id=mv.id WHERE k.person_id=p.id ORDER BY h.admissions DESC,mv.id LIMIT 1),''),"
                    "EXISTS(SELECT 1 FROM movie_credit k JOIN movie mv ON mv.id=k.movie_id JOIN project r ON r.id=mv.project_id WHERE k.person_id=p.id AND r.lead_company_id=?3) "
                    "FROM industry_change i JOIN market m ON m.id=i.market_id LEFT JOIN person p ON p.id=i.person_id LEFT JOIN company c ON c.id=i.company_id "
                    "WHERE i.at_minute BETWEEN ?1 AND ?2 AND i.kind NOT IN('studio_growing','studio_shrinking') ORDER BY i.id;";
                Sql q(d.conn, sql.c_str());
                q.i(d.from).i(d.now).i(d.player);
                while (q.next())
                {
                    Item x;
                    x.id = q.col_i(0);
                    x.kind = q.col_t(1);
                    x.market = q.col_i(2);
                    x.person = q.col_i(3);
                    x.company = q.col_i(4);
                    x.value = q.col_i(5);
                    x.detail = q.col_t(6);
                    x.name = q.col_t(7);
                    x.studio = q.col_t(8);
                    x.where = q.col_t(9);
                    x.craft = q.col_t(10);
                    x.fame = q.col_i(11);
                    x.age = q.col_i(12);
                    x.founded = q.col_i(13);
                    x.best = q.col_t(14);
                    x.ours = q.col_i(15) != 0;
                    items.push_back(std::move(x));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            const auto films = [](std::int64_t n) { return n == 1 ? std::string("1 film") : num(n) + " films"; };
            for (const Item& x : items)
            {
                Story s;
                s.topic = "industry";
                s.reliability = "official";
                s.source = "industry_change";
                s.source_id = x.id;
                s.person = x.person;
                s.company = x.company;
                s.market = x.market;
                const std::string best = x.best.empty() ? "" : " The one most people saw is " + quoted(x.best) + ".";
                if (x.kind == "retiring")
                {
                    s.key = "industry.retiring";
                    s.weight = 40 + x.fame / 400;
                    s.headline = x.name + " will stop after this year";
                    s.body = std::string("The ") + role_words(x.craft) + " from " + x.where + ", " + num(x.age) + " years old, takes on new work until " + date_text(x.value) + ". What is signed by then will be finished." + best;
                    if (x.ours) d.write(d.player, "industry.people", s.headline, s.body, "{\"person_id\":" + num(x.person) + "}");
                }
                else if (x.kind == "retired")
                {
                    if (x.fame < kNotedPerson && !x.ours) continue;
                    s.key = "industry.retired";
                    s.weight = 25 + x.fame / 250;
                    s.headline = x.name + " has retired";
                    s.body = std::string("The ") + role_words(x.craft) + " from " + x.where + " leaves film at the age of " + num(x.age) + " after " + films(x.value) + "." + best;
                    if (x.ours) d.write(d.player, "industry.people", s.headline, s.body, "{\"person_id\":" + num(x.person) + "}");
                }
                else if (x.kind == "newcomer")
                {
                    if (x.fame < kNotedNewcomer) continue;
                    s.key = "industry.newcomer";
                    s.reliability = "reported";
                    s.weight = 15 + x.fame / 250;
                    s.headline = x.name + " wants to work in film";
                    s.body = "People in " + x.where + " may know the name from " + origin_text(x.detail) + ". The " + num(x.age) + "-year-old is looking for a first film as " + with_article(x.craft) + ".";
                }
                else if (x.kind == "new_profession")
                {
                    s.key = "industry.new_profession";
                    s.weight = 20 + x.fame / 250;
                    s.headline = x.name + " wants to direct";
                    s.body = "After " + films(x.value) + " as " + with_article(x.craft) + ", the " + num(x.age) + "-year-old from " + x.where + " is looking for a film to direct." + best;
                }
                else if (x.kind == "studio_founded")
                {
                    s.key = "industry.studio_founded";
                    s.weight = 40;
                    s.headline = x.person != 0 ? x.name + " founds " + x.studio : x.studio + " opens in " + x.where;
                    s.body = x.person != 0 ? std::string("The ") + role_words(x.craft) + " has started a film studio in " + x.where + ". " + x.studio + " is looking for its first project." : "A new film studio has started work in " + x.where + " and is looking for its first project.";
                    if (x.detail == "wealthy") s.body += " It has far more money behind it than most newcomers.";
                }
                else if (x.kind == "effects_founded")
                {
                    s.key = "industry.effects_founded";
                    s.weight = 25;
                    s.headline = x.studio + " opens in " + x.where;
                    s.body = "The new company makes visual effects and is looking for its first film.";
                }
                else if (x.kind == "effects_closed")
                {
                    s.key = "industry.effects_closed";
                    s.weight = 25;
                    s.headline = x.studio + " closes";
                    s.body = "The effects company from " + x.where + " has had no work for years" + (x.value > 0 ? ". It worked on " + films(x.value) + "." : ".");
                }
                else
                {
                    s.key = "industry.studio_closed";
                    s.weight = 50;
                    const std::int64_t years = (d.now - x.founded) / 525'949;
                    s.headline = x.studio + " closes";
                    s.body = "The studio from " + x.where + (x.detail == "owners" ? " closes after too many films that failed: its owners give up after " : " has run out of money after ") + (years < 1 ? std::string("less than a year") : (years == 1 ? std::string("one year") : num(years) + " years")) +
                             (x.value > 0 ? " and " + films(x.value) + ". Its films stay in its name, and deals already signed run to their end." : ". It never showed a film.");
                }
                s.weight = std::min<std::int64_t>(80, s.weight);
                if (!d.publish(s, e)) return false;
            }

            if (cal::start_of_day(d.now) != cal::minute_from_date(cal::CivilDate{cal::date_from_minute(d.now).year, 1U, 1U})) return true;
            struct Turn
            {
                std::int64_t market, year, now, before, screens, screens_before;
                std::string where;
            };
            std::vector<Turn> turns;
            {
                static const std::string sql = "SELECT y.market_id,y.year,y.admissions_per_capita_milli,b.admissions_per_capita_milli,y.screens,b.screens," + in_sentence_sql("m.name") +
                    " FROM market_year y JOIN market_year b ON b.market_id=y.market_id AND b.year=y.year-1 JOIN market m ON m.id=y.market_id WHERE y.year=? ORDER BY y.market_id;";
                Sql q(d.conn, sql.c_str());
                q.i(cal::date_from_minute(d.now).year - 1);
                while (q.next()) turns.push_back(Turn{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_i(4), q.col_i(5), q.col_t(6)});
                if (!q.ok()) return q.fail_into(e);
            }
            const auto visits = [](std::int64_t milli) { return num(milli / 1'000) + "." + (milli % 1'000 < 100 ? "0" : "") + num(milli % 1'000 / 10); };
            for (const Turn& t : turns)
            {
                const std::int64_t change = t.before <= 0 ? 0 : (t.now - t.before) * 10'000 / t.before;
                if (change < kNotedTurnBp && change > -kNotedTurnBp) continue;
                Story s;
                s.topic = "industry";
                s.key = "industry.cinema_going";
                s.source = "market_year";
                s.source_id = t.market * 10'000 + t.year;
                s.market = t.market;
                s.weight = 35;
                s.headline = (change > 0 ? "People in " + t.where + " go to the cinema more often" : "People in " + t.where + " go to the cinema less often");
                s.body = "In " + num(t.year) + " each person bought " + visits(t.now) + " tickets, after " + visits(t.before) + " the year before. " +
                         (t.screens == t.screens_before ? "The number of screens stayed at " + grouped(t.screens) + "." : "Cinemas there now have " + grouped(t.screens) + " screens, " + (t.screens > t.screens_before ? "up from " : "down from ") + grouped(t.screens_before) + ".");
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        bool cover_showcases(Desk& d, std::string* e)
        {
            struct Show
            {
                std::int64_t id, company, held_at, viewers;
                std::string name, studio, status;
            };
            std::vector<Show> shows;
            {
                Sql q(d.conn,
                    "SELECT s.id,s.company_id,s.held_at,COALESCE(s.viewers,0),s.name,co.name,s.status FROM showcase s JOIN company co ON co.id=s.company_id "
                    "WHERE (s.status='planned' AND s.booked_at BETWEEN ?1 AND ?2) OR (s.status<>'planned' AND s.closed_at BETWEEN ?1 AND ?2) ORDER BY s.id;");
                q.i(d.from).i(d.now);
                while (q.next()) shows.push_back(Show{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_t(4), q.col_t(5), q.col_t(6)});
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Show& x : shows)
            {
                Story s;
                s.topic = "showcase";
                s.reliability = "official";
                s.source = "showcase";
                s.source_id = x.id;
                s.company = x.company;
                if (x.status == "planned")
                {
                    s.key = "showcase.booked";
                    s.weight = 40;
                    s.headline = x.studio + " invites everybody to " + quoted(x.name);
                    s.body = "On " + date_text(x.held_at) + " the studio shows what it is working on. It does not say yet what that is.";
                    if (!d.publish(s, e)) return false;
                    continue;
                }
                if (x.status == "cancelled")
                {
                    s.key = "showcase.cancelled";
                    s.weight = 35;
                    s.headline = x.studio + " calls off " + quoted(x.name);
                    s.body = "There will be no show on " + date_text(x.held_at) + ".";
                    if (!d.publish(s, e)) return false;
                    continue;
                }
                struct Item
                {
                    std::int64_t id, project, movie, reaction;
                    std::string kind, title;
                };
                std::vector<Item> items;
                {
                    Sql q(d.conn,
                        "SELECT i.id,COALESCE(i.project_id,0),COALESCE((SELECT mv.id FROM movie mv WHERE mv.project_id=i.project_id),0),i.reaction,i.kind,i.title FROM showcase_item i WHERE i.showcase_id=? AND i.outcome='shown' ORDER BY i.position;");
                    q.i(x.id);
                    while (q.next()) items.push_back(Item{q.col_i(0), q.col_i(1), q.col_i(2), q.col_i(3), q.col_t(4), q.col_t(5)});
                    if (!q.ok()) return q.fail_into(e);
                }
                const Item* best = nullptr;
                for (const Item& i : items)
                {
                    if (best == nullptr || i.reaction > best->reaction) best = &i;
                    const std::string mood = i.reaction >= 7'000 ? "The audience cheers." : (i.reaction >= 5'500 ? "People like what they see." : (i.reaction >= 4'000 ? "The applause is polite." : "The hall stays quiet."));
                    Story o;
                    o.topic = i.kind == "trailer" ? "trailer" : (i.kind == "film_plan" ? "franchise" : "project");
                    o.reliability = "official";
                    o.key = "showcase.item";
                    o.source = "showcase_item";
                    o.source_id = i.id;
                    o.company = x.company;
                    o.project = i.project;
                    o.movie = i.movie;
                    o.weight = 30 + i.reaction / 250;
                    o.headline = i.kind == "first_look" ? "First pictures of " + quoted(i.title) : (i.kind == "trailer" ? "The trailer of " + quoted(i.title) + " is out" :
                                 (i.kind == "film_plan" ? x.studio + " promises " + quoted(i.title) : x.studio + " reveals " + quoted(i.title)));
                    o.body = "Shown at " + quoted(x.name) + ". " + mood;
                    if (!d.publish(o, e)) return false;
                }
                s.key = "showcase.held";
                s.weight = items.empty() ? 40 : 55;
                s.headline = items.empty() ? x.studio + " had nothing to show" : x.studio + " shows " + num(static_cast<std::int64_t>(items.size())) + (items.size() == 1U ? " film" : " films") + " at " + quoted(x.name);
                s.body = people_text(x.viewers) + " people watched." + (best == nullptr ? std::string(" They wonder why they were invited.") : " The loudest applause went to " + quoted(best->title) + ".");
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        // ------------------------------------------------------------ reviews

        const char* praise(const std::string& focus, bool good)
        {
            if (focus == "screenplay") return good ? "The story holds until the last minute." : "The story never finds its feet.";
            if (focus == "direction") return good ? "The director is in full control." : "The director loses the thread.";
            if (focus == "acting") return good ? "The cast is a joy to watch." : "The cast never convinces.";
            if (focus == "cinematography") return good ? "Every picture could hang on a wall." : "The camera shows little worth seeing.";
            if (focus == "music") return good ? "The music stays with you for days." : "The music does nothing for the film.";
            if (focus == "editing") return good ? "Not a minute is wasted." : "It is far too long for what it tells.";
            if (focus == "effects") return good ? "The effects are a sight to see." : "The effects fool nobody.";
            return good ? "It looks and sounds wonderful." : "It looks unfinished.";
        }

        const char* verdict_words(std::int64_t score, std::int64_t key)
        {
            if (score >= 75) return pick_line(std::array<const char*, 3>{"A film to remember.", "One of the best of the year.", "Do not miss this one."}, key);
            if (score >= 60) return pick_line(std::array<const char*, 3>{"Well worth the ticket.", "A good evening out.", "Better than expected."}, key);
            if (score >= 45) return pick_line(std::array<const char*, 3>{"It has its moments.", "Neither good nor bad.", "You could do worse."}, key);
            if (score >= 30) return pick_line(std::array<const char*, 3>{"A missed chance.", "Too little for too long.", "It never comes alive."}, key);
            return pick_line(std::array<const char*, 3>{"Hard to sit through.", "A waste of everybody's time.", "Stay at home."}, key);
        }

        /** Critics see a new film shortly before it opens. What they write moves the hopes for it. */
        bool write_reviews(Desk& d, std::string* e)
        {
            const std::int64_t today = cal::start_of_day(d.now);
            std::vector<RunRow> runs;
            if (!run_rows(d, "r.release_at BETWEEN ?1 AND ?2 AND r.kind='original' AND r.status IN('planned','booking') AND NOT EXISTS(SELECT 1 FROM press_review v WHERE v.movie_id=r.movie_id)", runs, e, today + 1,
                          today + kReviewLeadDays * kDay))
            {
                return false;
            }
            for (const RunRow& x : runs)
            {
                std::int64_t overall = kNeutral;
                std::map<std::string, std::int64_t> parts;
                {
                    Sql q(d.conn,
                        "SELECT a.overall_score,c.component,c.score FROM quality_assessment a LEFT JOIN quality_component c ON c.assessment_id=a.id "
                        "WHERE a.id=(SELECT id FROM quality_assessment WHERE movie_id=? ORDER BY assessed_at DESC,id DESC LIMIT 1);");
                    q.i(x.r.movie);
                    while (q.next())
                    {
                        overall = q.col_i(0);
                        if (!q.col_null(1)) parts[q.col_t(1)] = q.col_i(2);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                struct Outlet
                {
                    std::int64_t id, market, strictness, score;
                    std::string name, focus, line;
                };
                std::vector<Outlet> outlets;
                {
                    Sql q(d.conn, "SELECT o.id,COALESCE(o.market_id,0),o.strictness,o.name,o.focus FROM press_outlet o WHERE o.market_id IS NULL OR EXISTS(SELECT 1 FROM release_market rm WHERE rm.run_id=? AND rm.market_id=o.market_id) ORDER BY o.id;");
                    q.i(x.r.source);
                    while (q.next()) outlets.push_back(Outlet{q.col_i(0), q.col_i(1), q.col_i(2), 0, q.col_t(3), q.col_t(4), ""});
                    if (!q.ok()) return q.fail_into(e);
                }
                if (outlets.empty()) continue;
                std::int64_t sum = 0, first = 0;
                const Outlet *best = nullptr, *worst = nullptr;
                for (Outlet& o : outlets)
                {
                    const auto part = parts.find(o.focus);
                    std::int64_t focus = part == parts.end() ? overall : part->second;
                    std::string talks_about = o.focus;
                    if (o.focus == "technical" && parts.count("cinematography") != 0U)
                    {
                        // Who writes about how a film looks and sounds writes about what stands out most.
                        std::int64_t total = 0, count = 0, most = -1;
                        for (const char* craft : {"technical", "cinematography", "music", "editing", "effects"})
                        {
                            const auto at = parts.find(craft);
                            if (at == parts.end()) continue;
                            total += at->second;
                            ++count;
                            const std::int64_t apart = at->second > kNeutral ? at->second - kNeutral : kNeutral - at->second;
                            if (apart <= most) continue;
                            most = apart;
                            talks_about = craft;
                        }
                        focus = total / count;
                    }
                    const std::int64_t judged = talks_about == o.focus ? focus : parts[talks_about];
                    o.score = review_score(overall, focus, o.strictness, uniform_i64(d.ctx.rng(), -kReviewNoise, kReviewNoise));
                    o.line = std::string(verdict_words(o.score, o.id + x.r.movie)) + " " + praise(talks_about, judged >= kNeutral);
                    sum += o.score;
                    if (best == nullptr || o.score > best->score) best = &o;
                    if (worst == nullptr || o.score < worst->score) worst = &o;
                    Sql ins(d.conn, "INSERT INTO press_review(movie_id,outlet_id,published_at,score,line,rule_version_id) VALUES(?,?,?,?,?,?);");
                    ins.i(x.r.movie).i(o.id).i(d.now).i(o.score).t(o.line).i(kRuleMedia);
                    if (!ins.exec(e)) return false;
                    if (first == 0) first = pc::last_insert_id(d.conn);
                }
                const std::int64_t average = sum / static_cast<std::int64_t>(outlets.size());

                // Each market reads its own papers and the international ones.
                struct Market
                {
                    std::int64_t id, awareness, anticipation;
                };
                std::vector<Market> markets;
                {
                    Sql q(d.conn, "SELECT market_id,awareness,anticipation FROM release_market WHERE run_id=? AND status IN('planned','booking') ORDER BY market_id;");
                    q.i(x.r.source);
                    while (q.next()) markets.push_back(Market{q.col_i(0), q.col_i(1), q.col_i(2)});
                    if (!q.ok()) return q.fail_into(e);
                }
                for (const Market& m : markets)
                {
                    std::int64_t local = 0, count = 0, awareness = 0, anticipation = 0;
                    for (const Outlet& o : outlets)
                    {
                        if (o.market != 0 && o.market != m.id) continue;
                        local += o.score;
                        ++count;
                    }
                    if (count == 0) continue;
                    bool found = false;
                    if (!audience_of(d.conn, x.r.project, m.id, awareness, anticipation, found, e)) return false;
                    if (!found)
                    {
                        awareness = m.awareness;
                        anticipation = m.anticipation;
                    }
                    if (!add_snapshot(d.conn, x.r.project, m.id, d.now, awareness + kReviewAwareness, anticipation + review_effect(local / count), "reviews", e)) return false;
                }
                Story s = film_story(x.r, "reviews", "reported", "reviews.published", "press_review", 30 + std::abs(average - 50) * 3 / 4);
                s.source_id = first;
                s.headline = average >= 75 ? "Critics love " + quoted(x.r.title) : (average >= 60 ? "Critics like " + quoted(x.r.title) : (average >= 45 ? "Critics are divided over " + quoted(x.r.title) :
                             (average >= 30 ? "Critics are not convinced by " + quoted(x.r.title) : "Critics tear " + quoted(x.r.title) + " apart")));
                s.body = "On average " + num(static_cast<std::int64_t>(outlets.size())) + " reviews give it " + num(average) + " out of 100. " + best->name + " (" + num(best->score) + "): " + best->line +
                         (worst == best ? std::string() : " " + worst->name + " (" + num(worst->score) + "): " + worst->line);
                if (!d.publish(s, e)) return false;
                d.write(x.r.company, "media.reviews", s.headline, s.body + " People who read them now expect " + (review_effect(average) > 0 ? "more" : (review_effect(average) < 0 ? "less" : "neither more nor less")) + " of the film.",
                        film_payload(x.r.project, x.r.movie));
            }
            return true;
        }

        // ------------------------------------------------------------ rumours

        struct Rumour
        {
            std::int64_t id = 0, company = 0, person = 0, project = 0, movie = 0, platform = 0, started = 0, expires = 0;
            std::string claim, genre, text, studio;
            bool denied = false;
        };

        /** The public fact that settles a rumour: the project that proves it (0 if none), or that it was wrong. */
        bool check_rumour(SqliteConnection& conn, const Rumour& r, bool& confirmed, bool& wrong, std::int64_t& project, std::string* e)
        {
            confirmed = wrong = false;
            project = 0;
            if (r.claim == "project")
            {
                const std::string sql = std::string("SELECT p.id FROM project p JOIN project_plan pl ON pl.project_id=p.id WHERE p.lead_company_id=?1 AND ?2 IN(p.genre_code,p.second_genre_code) AND ") + kPublicProject + " AND " + kPublicSince +
                                        ">=?3 ORDER BY " + kPublicSince + ",p.id LIMIT 1;";
                Sql q(conn, sql.c_str());
                q.i(r.company).t(r.genre).i(r.started);
                if (q.next())
                {
                    confirmed = true;
                    project = q.col_i(0);
                }
                return q.ok() ? true : q.fail_into(e);
            }
            if (r.claim == "casting")
            {
                // The contract counts from the day the public knows of the film it is for.
                const std::string sql = std::string("SELECT p.id FROM talent_contract k JOIN project p ON p.id=k.project_id JOIN project_plan pl ON pl.project_id=p.id WHERE k.person_id=?1 AND k.company_id=?2 AND k.status<>'terminated' "
                                                    "AND (?3=0 OR p.id=?3) AND ") + kPublicProject + " AND max(k.signed_at," + kPublicSince + ")>=?4 ORDER BY k.id LIMIT 1;";
                Sql q(conn, sql.c_str());
                q.i(r.person).i(r.company).i(r.project).i(r.started);
                if (q.next())
                {
                    confirmed = true;
                    project = q.col_i(0);
                }
                if (!q.ok()) return q.fail_into(e);
                if (confirmed || r.project == 0) return true;
                Sql s(conn, "SELECT stage IN('shooting','postproduction','release_ready','released','catalogue','cancelled') FROM project WHERE id=?;");
                s.i(r.project);
                if (s.next()) wrong = s.col_i(0) != 0;
                return s.ok() ? true : s.fail_into(e);
            }
            if (r.claim == "sequel")
            {
                Sql q(conn,
                    "SELECT COALESCE(n.project_id,0) FROM movie mv JOIN franchise_film x ON x.project_id=mv.project_id JOIN franchise_film n ON n.franchise_id=x.franchise_id AND n.id<>x.id AND n.relation<>'original' "
                    "LEFT JOIN project_plan pl ON pl.project_id=n.project_id WHERE mv.id=?1 AND n.dropped_at IS NULL AND COALESCE(min(COALESCE(n.announced_at,pl.greenlit_at),COALESCE(pl.greenlit_at,n.announced_at)),-1)>=?2 "
                    "ORDER BY n.id LIMIT 1;");
                q.i(r.movie).i(r.started);
                if (q.next())
                {
                    confirmed = true;
                    project = q.col_i(0);
                }
                return q.ok() ? true : q.fail_into(e);
            }
            Sql q(conn, "SELECT grantee_id FROM rights_grant WHERE movie_id=? AND signed_at>=? AND state<>'draft' ORDER BY signed_at,id;");
            q.i(r.movie).i(r.started);
            while (q.next())
            {
                if (q.col_i(0) == r.platform) confirmed = true;
                else wrong = true;
            }
            if (confirmed) wrong = false;
            return q.ok() ? true : q.fail_into(e);
        }

        bool settle_rumours(Desk& d, std::string* e)
        {
            std::vector<Rumour> open;
            {
                Sql q(d.conn,
                    "SELECT r.id,r.company_id,COALESCE(r.person_id,0),COALESCE(r.project_id,0),COALESCE(r.movie_id,0),COALESCE(r.platform_id,0),r.started_at,r.expires_at,r.claim,COALESCE(r.genre_code,''),r.text,"
                    "r.denied_at IS NOT NULL,co.name FROM rumour r JOIN company co ON co.id=r.company_id WHERE r.status='open' ORDER BY r.id;");
                while (q.next())
                {
                    Rumour r;
                    r.id = q.col_i(0);
                    r.company = q.col_i(1);
                    r.person = q.col_i(2);
                    r.project = q.col_i(3);
                    r.movie = q.col_i(4);
                    r.platform = q.col_i(5);
                    r.started = q.col_i(6);
                    r.expires = q.col_i(7);
                    r.claim = q.col_t(8);
                    r.genre = q.col_t(9);
                    r.text = q.col_t(10);
                    r.denied = q.col_i(11) != 0;
                    r.studio = q.col_t(12);
                    open.push_back(std::move(r));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Rumour& r : open)
            {
                bool confirmed = false, wrong = false;
                std::int64_t proof = 0;
                if (!check_rumour(d.conn, r, confirmed, wrong, proof, e)) return false;
                const bool faded = !confirmed && !wrong && r.expires <= d.now;
                if (!confirmed && !wrong && !faded) continue;
                {
                    Sql u(d.conn, "UPDATE rumour SET status=?,closed_at=? WHERE id=?;");
                    u.t(confirmed ? "confirmed" : (wrong ? "wrong" : "faded")).i(d.now).i(r.id);
                    if (!u.exec(e)) return false;
                }
                // How it ends for the film, if the public knows of one that has not opened yet.
                const std::int64_t project = confirmed ? proof : r.project;
                if (project != 0)
                {
                    std::int64_t waiting = 0, market = 0;
                    {
                        Sql q(d.conn, "SELECT p.stage IN('development','preproduction','shooting','postproduction','release_ready') AND pl.announced_at IS NOT NULL,co.home_market_id FROM project p "
                                      "JOIN project_plan pl ON pl.project_id=p.id JOIN company co ON co.id=p.lead_company_id WHERE p.id=?;");
                        q.i(project);
                        if (q.next())
                        {
                            waiting = q.col_i(0);
                            market = q.col_i(1);
                        }
                        if (!q.ok()) return q.fail_into(e);
                    }
                    const std::int64_t heard = confirmed && !r.denied ? kRumourHeard : 0;
                    const std::int64_t hopes = confirmed ? (r.denied ? -kRumourDenialCost : 0) : (r.denied ? 0 : -kRumourLetdown);
                    if (waiting != 0 && (heard != 0 || hopes != 0))
                    {
                        std::int64_t awareness = 0, anticipation = 0;
                        bool found = false;
                        if (!audience_of(d.conn, project, market, awareness, anticipation, found, e)) return false;
                        if (found && !add_snapshot(d.conn, project, market, d.now, awareness + heard, anticipation + hopes, "rumour", e)) return false;
                    }
                }
                if (faded) continue; // people simply stop talking about it
                Story s;
                s.topic = "rumour";
                s.key = confirmed ? "rumour.confirmed" : "rumour.wrong";
                s.source = "rumour";
                s.source_id = r.id;
                s.rumour = r.id;
                s.weight = confirmed ? 45 : 30;
                s.company = r.company;
                s.project = project;
                s.movie = r.movie;
                s.person = r.person;
                s.headline = confirmed ? "It was true: " + r.text : "It was only talk: " + r.text;
                s.body = confirmed ? (r.denied ? r.studio + " had denied it. People remember." : "What people had been saying is now public knowledge.") : "What people had been saying about " + r.studio + " did not happen.";
                if (!d.publish(s, e)) return false;
            }
            return true;
        }

        bool said_lately(SqliteConnection& conn, const Rumour& r, std::int64_t now, bool& out, std::string* e)
        {
            std::int64_t n = 0;
            Sql q(conn, "SELECT count(*) FROM rumour WHERE company_id=? AND claim=? AND COALESCE(genre_code,'')=? AND COALESCE(person_id,0)=? AND COALESCE(movie_id,0)=? AND (status='open' OR started_at>?);");
            q.i(r.company).t(r.claim).t(r.genre).i(r.person).i(r.movie).i(now - kRumourRestDays * kDay);
            if (!q.one(n, e)) return false;
            out = n > 0;
            return true;
        }

        /** Whether the public already knows of a film after this one, so that there is nothing to guess. */
        bool next_film_known(SqliteConnection& conn, const Rumour& r, bool& out, std::string* e)
        {
            out = false;
            if (r.claim != "sequel") return true;
            const std::string sql = "SELECT count(*) FROM movie mv JOIN franchise_film x ON x.project_id=mv.project_id JOIN franchise_film n ON n.franchise_id=x.franchise_id AND n.id>x.id AND n.dropped_at IS NULL "
                                    "LEFT JOIN project_plan pl ON pl.project_id=n.project_id WHERE mv.id=? AND (n.announced_at IS NOT NULL OR " + kPublicProject + ");";
            std::int64_t n = 0;
            Sql q(conn, sql.c_str());
            q.i(r.movie);
            if (!q.one(n, e)) return false;
            out = n > 0;
            return true;
        }

        /** One row of `sql`, picked at random. The query returns ids; ?1 and ?2 are optional. */
        bool pick_id(Desk& d, const std::string& sql, std::int64_t a, std::int64_t b, int binds, std::int64_t& out, std::string* e)
        {
            std::vector<std::int64_t> ids;
            Sql q(d.conn, sql.c_str());
            if (binds > 0) q.i(a);
            if (binds > 1) q.i(b);
            while (q.next()) ids.push_back(q.col_i(0));
            if (!q.ok()) return q.fail_into(e);
            out = ids.empty() ? 0 : ids[uniform_index(d.ctx.rng(), ids.size())];
            return true;
        }

        /** Something a studio has not told anybody. */
        bool leak(Desk& d, std::int64_t kind, Rumour& r, std::string* e)
        {
            std::int64_t id = 0;
            if (kind == 0)
            {
                r.claim = "project";
                if (!pick_id(d, "SELECT p.id FROM project p JOIN project_plan pl ON pl.project_id=p.id WHERE p.stage='development' AND NOT " + kPublicProject + " AND p.created_at<=? ORDER BY p.id;", d.now - kRumourSecretDays * kDay, 0, 1, id, e)) return false;
                if (id == 0) return true;
                Sql q(d.conn, "SELECT lead_company_id,genre_code FROM project WHERE id=?;");
                q.i(id);
                if (q.next())
                {
                    r.company = q.col_i(0);
                    r.genre = q.col_t(1);
                }
                return q.ok() ? true : q.fail_into(e);
            }
            if (kind == 1)
            {
                r.claim = "casting";
                // An offer that is still open, or a contract for a film nobody knows of yet.
                if (!pick_id(d,
                             "SELECT o.id FROM project p CROSS JOIN project_plan pl ON pl.project_id=p.id CROSS JOIN project_role ro ON ro.project_id=p.id CROSS JOIN talent_offer o ON o.project_role_id=ro.id WHERE ro.role_kind IN('director','lead_actor') AND p.stage='development' "
                             "AND (o.status='pending' OR (o.status='accepted' AND NOT " + kPublicProject + ")) AND (SELECT pp.rating FROM person_popularity pp JOIN company co ON co.home_market_id=pp.market_id WHERE pp.person_id=o.person_id "
                             "AND co.id=o.company_id ORDER BY pp.at_minute DESC LIMIT 1)>=? ORDER BY o.id;",
                             kRumourMinPopularity, 0, 1, id, e))
                {
                    return false;
                }
                if (id == 0) return true;
                const std::string sql = "SELECT o.company_id,o.person_id,CASE WHEN " + kPublicProject + " THEN p.id ELSE 0 END FROM talent_offer o JOIN project_role ro ON ro.id=o.project_role_id JOIN project p ON p.id=ro.project_id "
                                        "JOIN project_plan pl ON pl.project_id=p.id WHERE o.id=?;";
                Sql q(d.conn, sql.c_str());
                q.i(id);
                if (q.next())
                {
                    r.company = q.col_i(0);
                    r.person = q.col_i(1);
                    r.project = q.col_i(2);
                }
                return q.ok() ? true : q.fail_into(e);
            }
            if (kind == 2)
            {
                r.claim = "sequel";
                if (!pick_id(d,
                             "SELECT n.id FROM franchise_film n LEFT JOIN project_plan pl ON pl.project_id=n.project_id WHERE n.relation<>'original' AND n.announced_at IS NULL AND n.dropped_at IS NULL AND pl.greenlit_at IS NULL "
                             "AND n.created_at<=? AND NOT EXISTS(SELECT 1 FROM project p WHERE p.id=n.project_id AND p.stage<>'development') ORDER BY n.id;",
                             d.now - kRumourSecretDays * kDay, 0, 1, id, e))
                {
                    return false;
                }
                if (id == 0) return true;
                Sql q(d.conn,
                    "SELECT f.owner_id,mv.id FROM franchise_film n JOIN franchise f ON f.id=n.franchise_id JOIN franchise_film x ON x.franchise_id=n.franchise_id JOIN movie mv ON mv.project_id=x.project_id JOIN public_release h ON h.movie_id=mv.id "
                    "WHERE n.id=? ORDER BY h.released_at DESC,mv.id LIMIT 1;");
                q.i(id);
                if (q.next())
                {
                    r.company = q.col_i(0);
                    r.movie = q.col_i(1);
                }
                return q.ok() ? true : q.fail_into(e);
            }
            r.claim = "licence";
            if (!pick_id(d, "SELECT id FROM license_negotiation WHERE status='open' AND kind='new' ORDER BY id;", 0, 0, 0, id, e)) return false;
            if (id == 0) return true;
            Sql q(d.conn, "SELECT producer_id,movie_id,platform_id FROM license_negotiation WHERE id=?;");
            q.i(id);
            if (q.next())
            {
                r.company = q.col_i(0);
                r.movie = q.col_i(1);
                r.platform = q.col_i(2);
            }
            return q.ok() ? true : q.fail_into(e);
        }

        /** Something that would fit what everybody knows. */
        bool guess(Desk& d, std::int64_t kind, Rumour& r, std::string* e)
        {
            std::int64_t id = 0;
            if (kind <= 1)
            {
                if (!pick_id(d, "SELECT c.id FROM company c JOIN company_role ro ON ro.company_id=c.id AND ro.role='studio' WHERE c.status='active' ORDER BY c.id;", 0, 0, 0, id, e)) return false;
                if (id == 0) return true;
                r.company = id;
                if (kind == 0)
                {
                    r.claim = "project";
                    // Something like the film it showed last.
                    return text_of(d.conn, "SELECT mv.genre_code FROM project p JOIN movie mv ON mv.project_id=p.id JOIN public_release h ON h.movie_id=mv.id WHERE p.lead_company_id=? ORDER BY h.released_at DESC,mv.id DESC LIMIT 1;", id, r.genre, e);
                }
                r.claim = "casting";
                return pick_id(d,
                               "SELECT p.id FROM person p JOIN person_profession f ON f.person_id=p.id AND f.profession IN('actor','director') JOIN company c ON c.id=?1 WHERE p.status='active' AND p.stops_at IS NULL AND "
                               "(SELECT pp.rating FROM person_popularity pp WHERE pp.person_id=p.id AND pp.market_id=c.home_market_id ORDER BY pp.at_minute DESC LIMIT 1)>=?2 GROUP BY p.id ORDER BY p.id;",
                               id, kRumourMinPopularity, 2, r.person, e);
            }
            if (kind == 2)
            {
                r.claim = "sequel";
                if (!pick_id(d, "SELECT mv.id FROM public_release h JOIN movie mv ON mv.id=h.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id AND co.status='active' "
                                "WHERE h.released_at>? AND h.audience_score>=70 ORDER BY mv.id;", d.now - 1'095 * kDay, 0, 1, r.movie, e)) return false;
            }
            else
            {
                r.claim = "licence";
                if (!pick_id(d, "SELECT mv.id FROM public_release h JOIN movie mv ON mv.id=h.movie_id JOIN project p ON p.id=mv.project_id JOIN company co ON co.id=p.lead_company_id AND co.status='active' "
                                "WHERE h.released_at>? AND h.audience_score>=60 AND NOT EXISTS(SELECT 1 FROM rights_grant g WHERE g.movie_id=mv.id) ORDER BY mv.id;", d.now - 1'095 * kDay, 0, 1, r.movie, e)) return false;
                if (r.movie == 0) return true;
                if (!pick_id(d, "SELECT c.id FROM platform_profile pf JOIN company c ON c.id=pf.company_id AND c.status='active' WHERE EXISTS(SELECT 1 FROM platform_subscribers ps WHERE ps.platform_id=c.id AND ps.subscribers>0) ORDER BY c.id;", 0, 0, 0, r.platform, e)) return false;
            }
            if (r.movie == 0) return true;
            Sql q(d.conn, "SELECT p.lead_company_id FROM movie mv JOIN project p ON p.id=mv.project_id WHERE mv.id=?;");
            q.i(r.movie);
            if (q.next()) r.company = q.col_i(0);
            return q.ok() ? true : q.fail_into(e);
        }

        bool start_rumour(Desk& d, std::string* e)
        {
            Rumour r;
            const bool guessed = uniform_i64(d.ctx.rng(), 0, 99) < kRumourGuessPct;
            const std::int64_t kind = uniform_i64(d.ctx.rng(), 0, 3);
            if (!(guessed ? guess(d, kind, r, e) : leak(d, kind, r, e))) return false;
            const bool complete = r.company != 0 && (r.claim != "project" || !r.genre.empty()) && (r.claim != "casting" || r.person != 0) && ((r.claim != "sequel" && r.claim != "licence") || r.movie != 0) &&
                                  (r.claim != "licence" || r.platform != 0);
            if (!complete) return true; // nothing to say this time
            bool said = false, confirmed = false, wrong = false, known = false;
            std::int64_t proof = 0;
            r.started = d.now;
            if (!said_lately(d.conn, r, d.now, said, e) || !check_rumour(d.conn, r, confirmed, wrong, proof, e) || !next_film_known(d.conn, r, known, e)) return false;
            if (said || confirmed || wrong || known) return true;
            std::string film, person, platform, genre, named;
            if (!text_of(d.conn, "SELECT name FROM company WHERE id=?;", r.company, r.studio, e)) return false;
            if (r.movie != 0 && !text_of(d.conn, "SELECT title FROM movie WHERE id=?;", r.movie, film, e)) return false;
            if (r.person != 0 && !text_of(d.conn, "SELECT name FROM person WHERE id=?;", r.person, person, e)) return false;
            if (r.platform != 0 && !text_of(d.conn, "SELECT name FROM company WHERE id=?;", r.platform, platform, e)) return false;
            if (r.project != 0 && !text_of(d.conn, "SELECT working_title FROM project WHERE id=?;", r.project, named, e)) return false;
            if (!r.genre.empty())
            {
                Sql q(d.conn, "SELECT name FROM genre WHERE code=?;");
                q.t(r.genre);
                if (q.next()) genre = q.col_t(0);
                if (!q.ok()) return q.fail_into(e);
            }
            std::string body;
            if (r.claim == "project")
            {
                r.text = r.studio + " works on " + a_film(genre);
                body = "People close to the studio are said to know more. " + r.studio + " has announced nothing.";
            }
            else if (r.claim == "casting")
            {
                r.text = person + " works with " + r.studio + (named.empty() ? std::string() : " on " + quoted(named));
                body = "The two are said to have met more than once. Nobody has signed anything in public.";
            }
            else if (r.claim == "sequel")
            {
                r.text = "another film follows " + quoted(film);
                body = "The film found its audience, and " + r.studio + " is said to have plans. The studio has announced nothing.";
            }
            else
            {
                r.text = platform + " wants to stream " + quoted(film);
                body = "Talks are said to be going on. Neither side comments.";
            }
            const std::size_t claim = r.claim == "project" ? 0U : (r.claim == "casting" ? 1U : (r.claim == "sequel" ? 2U : 3U));
            {
                Sql ins(d.conn,
                    "INSERT INTO rumour(claim,company_id,genre_code,person_id,project_id,movie_id,platform_id,text,basis,started_at,expires_at,status,rule_version_id) "
                    "VALUES(?,?,NULLIF(?,''),?,?,?,?,?,?,?,?,'open',?);");
                ins.t(r.claim).i(r.company).t(r.genre).opt(ref(r.person)).opt(ref(r.project)).opt(ref(r.movie)).opt(ref(r.platform)).t(r.text).t(guessed ? "guess" : "leak").i(d.now)
                    .i(d.now + kRumourDays[claim] * kDay).i(kRuleMedia);
                if (!ins.exec(e)) return false;
            }
            r.id = pc::last_insert_id(d.conn);
            Story s;
            s.topic = "rumour";
            s.reliability = "rumour";
            s.key = "rumour.started";
            s.source = "rumour";
            s.source_id = r.id;
            s.rumour = r.id;
            s.weight = r.claim == "sequel" ? 40 : 30;
            s.company = r.company;
            s.project = r.project;
            s.movie = r.movie;
            s.person = r.person;
            s.headline = "People say " + r.text;
            s.body = body;
            if (!d.publish(s, e)) return false;
            d.write(r.company, "media.rumour", s.headline,
                    body + " You can deny it on the News page. If it turns out to be true, people will hold the denial against the film. If it is wrong and nobody denies it, some will be let down.",
                    "{\"rumour_id\":" + num(r.id) + "}");
            return true;
        }

        bool weekly_rumours(Desk& d, std::string* e)
        {
            std::int64_t studios = 0;
            {
                Sql q(d.conn, "SELECT count(*) FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active';");
                if (!q.one(studios, e)) return false;
            }
            const std::int64_t chances = std::max<std::int64_t>(1, studios / kStudiosPerRumour);
            for (std::int64_t i = 0; i < chances; ++i)
            {
                if (uniform_i64(d.ctx.rng(), 0, 99) < kRumourChancePct && !start_rumour(d, e)) return false;
            }
            // Other studios sometimes deny what is said about them, true or not.
            std::vector<std::pair<std::int64_t, std::int64_t>> open;
            {
                Sql q(d.conn, "SELECT id,company_id FROM rumour WHERE status='open' AND denied_at IS NULL AND started_at BETWEEN ? AND ? AND company_id<>? ORDER BY id;");
                q.i(d.now - 28 * kDay).i(d.now - 7 * kDay).i(d.player);
                while (q.next()) open.emplace_back(q.col_i(0), q.col_i(1));
                if (!q.ok()) return q.fail_into(e);
            }
            for (const auto& [id, company] : open)
            {
                if (uniform_i64(d.ctx.rng(), 0, 99) >= kNpcDenialPct) continue;
                StudioArgs a;
                a.rumour_id = id;
                const OpResult r = apply_studio_action(d.ctx, company, StudioAction::DenyRumour, a);
                if (!r.ok && r.code == "failed") return fail(e, r.message);
            }
            return true;
        }

        // ------------------------------------------------------------ what people say

        bool weekly_talk(Desk& d, std::string* e)
        {
            SqliteConnection& conn = d.conn;
            const std::int64_t today = cal::start_of_day(d.now), week = today - 7 * kDay;
            std::map<std::int64_t, MarketFacts> markets;
            if (!load_markets(conn, markets, e)) return false;
            struct Talk
            {
                std::int64_t project, market, mentions, mood;
                const char* phase;
            };
            std::vector<Talk> talk;
            struct Waiting
            {
                std::int64_t project, market, awareness, anticipation;
            };
            std::vector<Waiting> films;
            {
                Sql q(conn,
                    "SELECT p.id,co.home_market_id FROM project_plan pl JOIN project p ON p.id=pl.project_id JOIN company co ON co.id=p.lead_company_id WHERE pl.announced_at IS NOT NULL AND pl.announced_at<=? "
                    "AND p.stage IN('development','preproduction','shooting','postproduction','release_ready') ORDER BY p.id;");
                q.i(d.now);
                while (q.next()) films.push_back(Waiting{q.col_i(0), q.col_i(1), 0, 0});
                if (!q.ok()) return q.fail_into(e);
            }
            for (Waiting& f : films)
            {
                bool found = false;
                if (!audience_of(conn, f.project, f.market, f.awareness, f.anticipation, found, e)) return false;
                if (!found) continue;
                std::int64_t latest = 0, fresh = 0;
                {
                    Sql q(conn, "SELECT COALESCE(max(published_at),0),COALESCE(sum(published_at>?1),0) FROM news_item WHERE project_id=?2 AND topic<>'talk';");
                    q.i(week).i(f.project);
                    if (q.next())
                    {
                        latest = q.col_i(0);
                        fresh = q.col_i(1);
                    }
                    if (!q.ok()) return q.fail_into(e);
                }
                const std::int64_t people = scaled(markets[f.market].population, f.awareness, 10'000);
                const std::int64_t mood = clampv(4'200 + f.anticipation / 2 + uniform_i64(d.ctx.rng(), -250, 250), 0, 10'000);
                talk.push_back(Talk{f.project, f.market, round_price(scaled(people, 40 + 60 * std::min<std::int64_t>(4, fresh), 100'000), 1), mood, "waiting"});
                std::int64_t awareness = f.awareness, anticipation = f.anticipation;
                bool forgotten = false; // what was shown too early
                if (!hype_fades(conn, f.project, d.now, forgotten, e)) return false;
                if (forgotten)
                {
                    awareness = std::max(std::min(awareness, kForgetFloor), awareness - std::max<std::int64_t>(1, awareness * kForgetAwarenessBp / 10'000));
                    anticipation = std::max(std::min(anticipation, kForgetHopesFloor), anticipation - kForgetHopes);
                }
                else if (latest > 0 && d.now - latest <= kFreshNewsDays * kDay) awareness += kTalkAwareness * mood / kNeutral;
                if (!forgotten && latest > 0 && d.now - latest > kStaleNewsDays * kDay && anticipation > kSilenceFloor) anticipation = std::max(kSilenceFloor, anticipation - kSilenceCost);
                if ((awareness != f.awareness || anticipation != f.anticipation) && !add_snapshot(conn, f.project, f.market, d.now, awareness, anticipation, "talk", e)) return false;
            }
            {
                Sql q(conn,
                    "SELECT r.project_id,rm.market_id,rm.awareness,COALESCE(rm.wom,5000),COALESCE((SELECT sum(s.admissions) FROM show_day s WHERE s.run_id=r.id AND s.market_id=rm.market_id AND s.day BETWEEN ?1 AND ?2 "
                    "AND s.recognized_at IS NOT NULL),0) AS seen FROM release_run r JOIN release_market rm ON rm.run_id=r.id WHERE r.release_at BETWEEN ?3 AND ?2 AND r.kind='original' AND r.status IN('playing','completed') "
                    "ORDER BY r.project_id,rm.market_id;");
                q.i(week).i(today - kDay).i(today - kTalkWeeks * 7 * kDay);
                while (q.next())
                {
                    const std::int64_t market = q.col_i(1), seen = q.col_i(4);
                    if (seen <= 0) continue;
                    const std::int64_t people = scaled(markets[market].population, q.col_i(2), 10'000);
                    talk.push_back(Talk{q.col_i(0), market, round_price(seen / 20 + scaled(people, 20, 100'000), 1), clampv(q.col_i(3) + uniform_i64(d.ctx.rng(), -150, 150), 0, 10'000), "playing"});
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (const Talk& t : talk)
            {
                Sql ins(conn, "INSERT INTO social_summary(market_id,week_start,project_id,phase,mentions,sentiment) VALUES(?,?,?,?,?,?) ON CONFLICT DO NOTHING;");
                ins.i(t.market).i(week).i(t.project).t(t.phase).i(std::max<std::int64_t>(0, t.mentions)).i(t.mood);
                if (!ins.exec(e)) return false;
            }

            // The talk of the week where the player lives.
            Story s;
            {
                Sql q(conn,
                    "SELECT t.project_id,COALESCE(mv.id,0),COALESCE(mv.title,p.working_title),co.name,co.id,t.mentions,t.sentiment,t.phase='playing',m.id,m.name FROM company me JOIN market m ON m.id=me.home_market_id "
                    "JOIN social_summary t ON t.market_id=m.id AND t.week_start=? JOIN project p ON p.id=t.project_id JOIN company co ON co.id=p.lead_company_id LEFT JOIN movie mv ON mv.project_id=p.id WHERE me.id=? "
                    "ORDER BY t.mentions DESC,t.project_id LIMIT 1;");
                q.i(week).i(d.player);
                if (!q.next()) return q.ok() ? true : q.fail_into(e);
                const std::int64_t mood = q.col_i(6);
                s.project = q.col_i(0);
                s.movie = q.col_i(1);
                s.company = q.col_i(4);
                s.market = q.col_i(8);
                s.headline = quoted(q.col_t(2)) + " is the talk of " + in_sentence(q.col_t(9));
                s.body = grouped(q.col_i(5)) + " people wrote about " + q.col_t(3) + "'s film this week. " +
                         (mood >= 7'000 ? "Most of them love it." : (mood >= 5'800 ? "The mood is warm." : (mood >= 4'600 ? "Opinions are mixed." : (mood >= 3'500 ? "The mood is cool." : "Most of them are angry."))));
            }
            s.topic = "talk";
            s.key = "talk.week";
            s.source = "social_summary";
            s.source_id = week;
            s.weight = 20;
            return d.publish(s, e);
        }

        bool handle_media_daily(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            const std::int64_t now = ctx.now();
            Desk d{ctx, ctx.conn(), now - kDay, now, ctx.state().player_company_id, {}};
            if (!cover_projects(d, e) || !cover_casting(d, e) || !cover_dates(d, e) || !write_reviews(d, e) || !cover_cinemas(d, e) || !cover_milestones(d, e) || !cover_awards(d, e) || !cover_deals(d, e) || !cover_partners(d, e) ||
                !cover_series(d, e) || !cover_phases(d, e) || !cover_showcases(d, e) || !cover_industry(d, e) || !settle_rumours(d, e))
            {
                return false;
            }
            if (cal::weekday_from_minute(now) == kMonday && (!weekly_talk(d, e) || !weekly_rumours(d, e))) return false;
            if (!d.flush(e) || !move_waiting_films(ctx, e) || !look_after_wishes(ctx, e)) return false;
            return ctx.schedule(cal::start_of_day(now) + kDay, kPriorityMediaDaily, kEventMediaDaily, std::nullopt, "{}", e);
        }
    }

    // =====================================================================
    // Commands
    // =====================================================================

    OpResult op_deny_rumour(StudioContext& ctx, std::int64_t actor, std::int64_t rumour_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::int64_t company = 0;
        std::string status;
        bool denied = false;
        {
            Sql q(conn, "SELECT company_id,status,denied_at IS NOT NULL FROM rumour WHERE id=?;");
            q.i(rumour_id);
            if (q.next())
            {
                company = q.col_i(0);
                status = q.col_t(1);
                denied = q.col_i(2) != 0;
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (company == 0) return OpResult::error("not_found", "Nobody says that.");
        if (company != actor) return OpResult::error("not_owner", "This rumour is about another studio.");
        if (status != "open") return OpResult::error("invalid_stage", "Nobody talks about this any more.");
        if (denied) return OpResult::error("invalid_command", "The studio has already denied it.");
        std::string e;
        Sql u(conn, "UPDATE rumour SET denied_at=? WHERE id=?;");
        u.i(ctx.now()).i(rumour_id);
        if (!u.exec(&e)) return from_error(e);
        CompanyInfo c;
        std::string text;
        if (!studio_detail::load_company(conn, actor, c, &e) || !text_of(conn, "SELECT text FROM rumour WHERE id=?;", rumour_id, text, &e)) return from_error(e);
        Story s;
        s.topic = "rumour";
        s.reliability = "official";
        s.key = "rumour.denied";
        s.source = "rumour";
        s.source_id = rumour_id;
        s.rumour = rumour_id;
        s.weight = 35;
        s.company = actor;
        s.headline = c.name + ": it is not true that " + text;
        s.body = "The studio answers what people have been saying. Whoever said it first stands by it.";
        bool fresh = false;
        return write_story(conn, ctx.now(), s, fresh, &e) ? OpResult::success(rumour_id) : from_error(e);
    }

    // =====================================================================
    // Showcases
    // =====================================================================

    namespace
    {
        constexpr std::int64_t kBasePull = 3'000, kPlanPull = 3'500;

        /** How much people want to see this, from public facts: who is in it, its series and its size. */
        bool pull_of(SqliteConnection& conn, const std::string& kind, std::int64_t id, std::int64_t market_id, std::int64_t& out, std::string* e)
        {
            std::optional<std::int64_t> standing;
            {
                Sql q(conn, kind == "film_plan" ? "SELECT f.standing FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.id=?;" :
                                                  "SELECT f.standing FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id WHERE x.project_id=?;");
                q.i(id);
                if (q.next()) standing = q.col_opt(0);
                if (!q.ok()) return q.fail_into(e);
            }
            const std::int64_t series = standing.has_value() ? (*standing - 4'000) / 3 : 0;
            if (kind == "film_plan")
            {
                out = clampv(kPlanPull + series, 0, 10'000);
                return true;
            }
            Faces f;
            std::string tier;
            if (!faces_of(conn, id, market_id, f, e) || !text_of(conn, "SELECT budget_tier FROM project_plan WHERE project_id=?;", id, tier, e)) return false;
            const std::int64_t size = tier == "mega" ? 1'200 : tier == "tentpole" ? 700 : (tier == "high" ? 300 : (tier == "low" ? -200 : (tier == "micro" ? -500 : 0)));
            out = clampv(kBasePull + f.star * 45 / 100 + series + size + (kind == "first_look" ? 300 : 0), 0, 10'000);
            return true;
        }

        /** Whether people already say this, and the studio has let them. */
        bool rumoured(SqliteConnection& conn, std::int64_t company_id, const std::string& kind, std::int64_t id, bool& out, std::string* e)
        {
            Sql q(conn, kind == "film_plan" ?
                            "SELECT EXISTS(SELECT 1 FROM rumour r JOIN movie mv ON mv.id=r.movie_id JOIN franchise_film o ON o.project_id=mv.project_id JOIN franchise_film x ON x.franchise_id=o.franchise_id "
                            "WHERE r.status='open' AND r.denied_at IS NULL AND r.claim='sequel' AND r.company_id=?1 AND x.id=?2);" :
                            "SELECT EXISTS(SELECT 1 FROM rumour r JOIN project p ON p.id=?2 WHERE r.status='open' AND r.denied_at IS NULL AND r.claim='project' AND r.company_id=?1 AND r.genre_code IN(p.genre_code,p.second_genre_code)) OR "
                            "EXISTS(SELECT 1 FROM rumour r JOIN movie mv ON mv.id=r.movie_id JOIN franchise_film o ON o.project_id=mv.project_id JOIN franchise_film x ON x.franchise_id=o.franchise_id "
                            "WHERE r.status='open' AND r.denied_at IS NULL AND r.claim='sequel' AND r.company_id=?1 AND x.project_id=?2);");
            q.i(company_id).i(id);
            std::int64_t n = 0;
            if (!q.one(n, e)) return false;
            out = n != 0;
            return true;
        }

        /** Everything a studio could put into a line-up. */
        bool showable(SqliteConnection& conn, const CompanyInfo& c, std::int64_t now, std::vector<ShowcaseOption>& out, std::string* e)
        {
            {
                Sql q(conn,
                    "SELECT p.id,p.working_title," GREENLIGHT_GENRE_NAMES("p", ", ") ",p.stage,pl.announced_at IS NOT NULL,pl.trailer_at IS NOT NULL,"
                    "(SELECT t.planned_end FROM production_task t WHERE t.project_id=p.id AND t.kind='preproduction'),(SELECT t.planned_end FROM production_task t WHERE t.project_id=p.id AND t.kind='postproduction'),"
                    "EXISTS(SELECT 1 FROM showcase_item i WHERE i.project_id=p.id AND i.kind='first_look' AND i.outcome='shown') FROM project p JOIN project_plan pl ON pl.project_id=p.id JOIN genre g ON g.code=p.genre_code "
                    "WHERE p.lead_company_id=? AND p.origin='career' AND p.stage IN('development','preproduction','shooting','postproduction','release_ready') ORDER BY p.id;");
                q.i(c.id);
                while (q.next())
                {
                    ShowcaseOption o;
                    o.id = q.col_i(0);
                    o.title = q.col_t(1);
                    o.genre = q.col_t(2);
                    o.stage = q.col_t(3);
                    const bool announced = q.col_i(4) != 0, trailer = q.col_i(5) != 0;
                    if (!announced)
                    {
                        o.kind = "reveal";
                        out.push_back(o);
                    }
                    if (!trailer && (o.stage == "release_ready" || o.stage == "postproduction"))
                    {
                        ShowcaseOption t = o;
                        t.kind = "trailer"; // a trailer announces a film that nobody has heard of
                        if (o.stage != "release_ready") t.ready_at = std::max(now, q.col_i(7));
                        out.push_back(std::move(t));
                    }
                    if (announced && q.col_i(8) == 0 && o.stage != "development" && o.stage != "release_ready")
                    {
                        ShowcaseOption t = o;
                        t.kind = "first_look";
                        t.finished_at = std::max(now, q.col_i(7));
                        if (o.stage == "preproduction") t.ready_at = std::max(now, q.col_i(6));
                        out.push_back(std::move(t));
                    }
                }
                if (!q.ok()) return q.fail_into(e);
            }
            {
                Sql q(conn,
                    "SELECT x.id,x.title," GREENLIGHT_GENRE_NAMES("x", ", ") " FROM franchise_film x JOIN franchise f ON f.id=x.franchise_id JOIN genre g ON g.code=x.genre_code WHERE f.owner_id=? AND x.project_id IS NULL AND x.announced_at IS NULL AND x.dropped_at IS NULL ORDER BY x.id;");
                q.i(c.id);
                while (q.next())
                {
                    ShowcaseOption o;
                    o.kind = "film_plan";
                    o.id = q.col_i(0);
                    o.title = q.col_t(1);
                    o.genre = q.col_t(2);
                    o.stage = "planned";
                    out.push_back(std::move(o));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            for (ShowcaseOption& o : out)
            {
                if (!pull_of(conn, o.kind, o.id, c.home_market_id, o.pull, e)) return false;
                if ((o.kind == "reveal" || o.kind == "film_plan") && !rumoured(conn, c.id, o.kind, o.id, o.rumoured, e)) return false;
            }
            return true;
        }

        bool days_since_last(SqliteConnection& conn, std::int64_t company_id, std::int64_t at, std::optional<std::int64_t>& out, std::string* e)
        {
            Sql q(conn, "SELECT max(held_at) FROM showcase WHERE company_id=? AND status='held';");
            q.i(company_id);
            if (q.next() && !q.col_null(0)) out = (at - q.col_i(0)) / kDay;
            return q.ok() ? true : q.fail_into(e);
        }

        /** The home market, then the others by the number of people. */
        std::vector<std::int64_t> watching(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t home, const ShowcaseScaleRule& rule)
        {
            std::vector<std::int64_t> others;
            for (const auto& m : markets)
            {
                if (m.first != home) others.push_back(m.first);
            }
            std::stable_sort(others.begin(), others.end(), [&](std::int64_t a, std::int64_t b) { return markets.at(a).population > markets.at(b).population; });
            if (static_cast<std::int64_t>(others.size()) > rule.foreign_markets) others.resize(static_cast<std::size_t>(rule.foreign_markets));
            others.insert(others.begin(), home);
            return others;
        }

        std::int64_t fame_bp(std::int64_t reputation) { return 5'000 + reputation / 2; }

        std::int64_t viewers_of(const std::map<std::int64_t, MarketFacts>& markets, std::int64_t home, const ShowcaseScaleRule& rule, std::int64_t reputation, std::int64_t rest, std::int64_t pull)
        {
            std::int64_t sum = 0;
            for (std::int64_t m : watching(markets, home, rule)) sum += scaled(scaled(markets.at(m).population, rule.viewers_bp, 10'000), m == home ? 10'000 : rule.foreign_bp, 10'000);
            return round_price(scaled(scaled(scaled(sum, fame_bp(reputation), 10'000), rest, 10'000), kNeutral + pull, 10'000), 1);
        }
    }

    bool showcase_options(SqliteConnection& conn, std::int64_t company_id, std::int64_t now, ShowcaseOptions& out, std::string* e)
    {
        CompanyInfo c;
        if (!studio_detail::load_company(conn, company_id, c, e)) return false;
        if (c.id == 0 || !c.is_studio) return fail(e, "Studio not found.");
        out.currency = c.currency;
        if (!pc::available_cash(conn, c.id, c.currency, out.available_minor, e)) return false;
        out.earliest = cal::start_of_day(now) + kShowcaseMinDays * kDay;
        out.latest = cal::start_of_day(now) + kShowcaseMaxDays * kDay;
        std::optional<std::int64_t> since;
        if (!days_since_last(conn, c.id, out.earliest, since, e)) return false;
        out.rest_bp = showcase_rest_bp(since);
        std::string planned;
        if (!text_of(conn, "SELECT name FROM showcase WHERE company_id=? AND status='planned';", c.id, planned, e)) return false;
        if (!planned.empty()) out.problem = quoted(planned) + " is already being prepared.";
        std::map<std::int64_t, MarketFacts> markets;
        if (!load_markets(conn, markets, e) || !showable(conn, c, now, out.items, e)) return false;
        if (out.problem.empty() && out.items.empty()) out.problem = "The studio has nothing new to show.";
        for (const ShowcaseScaleRule& rule : kShowcaseScales)
        {
            ShowcaseOptions::Scale s;
            s.code = rule.code;
            s.min_items = rule.min_items;
            if (!cost_worth(conn, c.id, rule.cost_tickets, s.cost_minor, e)) return false;
            s.viewers = viewers_of(markets, c.home_market_id, rule, c.reputation, out.rest_bp, kNeutral);
            s.markets = static_cast<std::int64_t>(watching(markets, c.home_market_id, rule).size());
            out.scales.push_back(std::move(s));
        }
        return true;
    }

    OpResult op_plan_showcase(StudioContext& ctx, std::int64_t actor, const std::string& name, const std::string& scale, std::int64_t held_at,
                              const std::vector<std::pair<std::string, std::int64_t>>& items)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        std::string e;
        CompanyInfo c;
        if (!studio_detail::load_company(conn, actor, c, &e)) return from_error(e);
        if (c.id == 0 || !c.is_studio || !c.active) return OpResult::error("not_owner", "Only an active studio can hold a showcase.");
        ShowcaseScale kind{};
        if (!parse_showcase_scale(scale, kind)) return OpResult::error("invalid_command", "Choose a stream, a theatre or an arena.");
        const ShowcaseScaleRule& rule = rule_of(kind);
        std::string title = name;
        while (!title.empty() && title.back() == ' ') title.pop_back();
        while (!title.empty() && title.front() == ' ') title.erase(title.begin());
        if (title.size() < kMinShowcaseName || title.size() > kMaxShowcaseName) return OpResult::error("invalid_command", "The name needs 3 to 48 characters.");
        const std::int64_t today = cal::start_of_day(now);
        if (held_at != cal::start_of_day(held_at) || held_at < today + kShowcaseMinDays * kDay || held_at > today + kShowcaseMaxDays * kDay)
        {
            return OpResult::error("invalid_command", "A showcase is held 21 to 180 days from now.");
        }
        if (items.empty() || static_cast<std::int64_t>(items.size()) > kMaxShowcaseItems) return OpResult::error("invalid_command", "A line-up has 1 to 8 films.");
        if (static_cast<std::int64_t>(items.size()) < rule.min_items) return OpResult::error("invalid_command", "This stage needs at least " + num(rule.min_items) + " films.");
        {
            Sql q(conn, "SELECT 1 FROM showcase WHERE company_id=? AND status='planned';");
            q.i(actor);
            if (q.next()) return OpResult::error("invalid_stage", "Another showcase is already being prepared.");
            if (!q.ok()) return from_error(q.error());
        }
        std::vector<ShowcaseOption> options, chosen;
        if (!showable(conn, c, now, options, &e)) return from_error(e);
        std::set<std::pair<bool, std::int64_t>> seen;
        for (const auto& [item, id] : items)
        {
            const auto o = std::find_if(options.begin(), options.end(), [&, k = item, i = id](const ShowcaseOption& x) { return x.kind == k && x.id == i; });
            if (o == options.end()) return OpResult::error("invalid_command", "One of these films cannot be shown that way.");
            if (!seen.insert({o->kind == "film_plan", id}).second) return OpResult::error("invalid_command", "Every film has one place in the line-up.");
            if (o->ready_at.has_value() && *o->ready_at > held_at) return OpResult::error("invalid_stage", quoted(o->title) + " will not be ready by then.");
            chosen.push_back(*o);
        }
        std::int64_t cost = 0, available = 0;
        if (!cost_worth(conn, actor, rule.cost_tickets, cost, &e) || !pc::available_cash(conn, actor, c.currency, available, &e)) return from_error(e);
        if (available < cost) return OpResult::error("insufficient_funds", "Available cash does not cover the showcase.");
        Sql ins(conn, "INSERT INTO showcase(company_id,name,scale,booked_at,held_at,cost_minor,currency_code,status,rule_version_id) VALUES(?,?,?,?,?,?,?,'planned',?);");
        ins.i(actor).t(title).t(rule.code).i(now).i(held_at).i(cost).t(c.currency).i(kRuleMedia);
        if (!ins.exec(&e)) return from_error(e);
        const std::int64_t id = pc::last_insert_id(conn);
        std::int64_t position = 0;
        for (const ShowcaseOption& o : chosen)
        {
            const bool plan = o.kind == "film_plan";
            Sql row(conn, "INSERT INTO showcase_item(showcase_id,position,kind,project_id,film_id,title,outcome) VALUES(?,?,?,?,?,?,'pending');");
            row.i(id).i(++position).t(o.kind).opt(plan ? std::nullopt : ref(o.id)).opt(plan ? ref(o.id) : std::nullopt).t(o.title);
            if (!row.exec(&e)) return from_error(e);
        }
        const std::string key = "showcase:" + num(id);
        if (!pc::pay_expense(conn, actor, c.currency, pc::kAccountMarketing, cost, key, key, "Showcase: " + title, now, std::nullopt, nullptr, &e)) return from_error(e);
        if (!ctx.schedule(held_at, kPriorityShowcase, kEventShowcase, id, "{}", &e)) return from_error(e);
        return OpResult::success(id, "{\"showcase_id\":" + num(id) + ",\"cost_minor\":" + num(cost) + "}");
    }

    OpResult op_cancel_showcase(StudioContext& ctx, std::int64_t actor, std::int64_t showcase_id)
    {
        SqliteConnection& conn = ctx.conn();
        std::int64_t company = 0;
        std::string status, e;
        {
            Sql q(conn, "SELECT company_id,status FROM showcase WHERE id=?;");
            q.i(showcase_id);
            if (q.next())
            {
                company = q.col_i(0);
                status = q.col_t(1);
            }
            if (!q.ok()) return from_error(q.error());
        }
        if (company == 0) return OpResult::error("not_found", "Showcase not found.");
        if (company != actor) return OpResult::error("not_owner", "This showcase belongs to another studio.");
        if (status != "planned") return OpResult::error("invalid_stage", "This showcase is over.");
        Sql items(conn, "UPDATE showcase_item SET outcome='dropped',note='The showcase was called off.' WHERE showcase_id=?;");
        items.i(showcase_id);
        Sql u(conn, "UPDATE showcase SET status='cancelled',closed_at=? WHERE id=?;");
        u.i(ctx.now()).i(showcase_id);
        if (!items.exec(&e) || !u.exec(&e)) return from_error(e);
        return OpResult::success(showcase_id); // the money is spent
    }

    bool reserved_for_showcase(SqliteConnection& conn, std::int64_t project_id, bool& out, std::string* e)
    {
        std::int64_t n = 0;
        Sql q(conn, "SELECT count(*) FROM showcase_item i JOIN showcase s ON s.id=i.showcase_id WHERE i.project_id=? AND i.kind IN('reveal','trailer') AND s.status='planned';");
        q.i(project_id);
        if (!q.one(n, e)) return false;
        out = n > 0;
        return true;
    }

    namespace
    {
        bool handle_showcase(EventContext& ectx, std::string* e)
        {
            StudioContext ctx = StudioContext::for_event(ectx);
            SqliteConnection& conn = ctx.conn();
            const std::int64_t id = ectx.event().subject_id.value_or(0), now = ctx.now();
            std::int64_t company = 0;
            std::string name, scale;
            {
                Sql q(conn, "SELECT company_id,name,scale FROM showcase WHERE id=? AND status='planned';");
                q.i(id);
                if (!q.next()) return q.ok() ? true : q.fail_into(e); // called off
                company = q.col_i(0);
                name = q.col_t(1);
                scale = q.col_t(2);
            }
            CompanyInfo c;
            ShowcaseScale kind{};
            std::map<std::int64_t, MarketFacts> markets;
            if (!studio_detail::load_company(conn, company, c, e) || !load_markets(conn, markets, e)) return false;
            if (!parse_showcase_scale(scale, kind)) return fail(e, "Unknown showcase scale.");
            const ShowcaseScaleRule& rule = rule_of(kind);
            struct Item
            {
                std::int64_t id = 0, project = 0, film = 0, pull = 0, reaction = 0;
                std::string kind, title;
                bool shown = false;
            };
            std::vector<Item> items;
            {
                Sql q(conn, "SELECT id,kind,COALESCE(project_id,0),COALESCE(film_id,0),title FROM showcase_item WHERE showcase_id=? AND outcome='pending' ORDER BY position;");
                q.i(id);
                while (q.next())
                {
                    Item x;
                    x.id = q.col_i(0);
                    x.kind = q.col_t(1);
                    x.project = q.col_i(2);
                    x.film = q.col_i(3);
                    x.title = q.col_t(4);
                    items.push_back(std::move(x));
                }
                if (!q.ok()) return q.fail_into(e);
            }
            // 1. Each film is announced or shown under the same rules as on any other day.
            std::vector<Item*> shown;
            std::map<std::int64_t, std::int64_t> surprise; // item -> extra
            for (Item& x : items)
            {
                StudioArgs a;
                a.project_id = x.project;
                a.film_id = x.film;
                std::string problem;
                bool known = false;
                std::int64_t change = 0;
                if ((x.kind == "reveal" || x.kind == "film_plan") && !rumoured(conn, company, x.kind, x.kind == "film_plan" ? x.film : x.project, known, e)) return false;
                const auto act = [&](StudioAction action)
                {
                    const OpResult r = apply_studio_action(ctx, company, action, a);
                    if (r.ok) return r;
                    if (r.code == "failed") problem = "!" + r.message;
                    else problem = r.message;
                    return r;
                };
                if (!c.active) problem = "The studio has closed.";
                else if (x.kind == "reveal") act(StudioAction::Announce);
                else if (x.kind == "film_plan") act(StudioAction::AnnounceFilm);
                else
                {
                    ProjectInfo p;
                    if (!studio_detail::load_project(conn, x.project, p, e)) return false;
                    if (p.stage == "released" || p.stage == "catalogue") problem = "The film is already in cinemas.";
                    else if (x.kind == "first_look")
                    {
                        if (p.stage != "shooting" && p.stage != "postproduction" && p.stage != "release_ready") problem = "There are no pictures to show yet.";
                    }
                    else if (p.stage != "release_ready") problem = "The film is not finished yet.";
                    else if (p.announced_at.has_value() || act(StudioAction::Announce).ok)
                    {
                        std::int64_t before = 0, after = 0, skip = 0;
                        bool found = false;
                        if (!audience_of(conn, x.project, c.home_market_id, skip, before, found, e)) return false;
                        if (act(StudioAction::ReleaseTrailer).ok)
                        {
                            if (!audience_of(conn, x.project, c.home_market_id, skip, after, found, e)) return false;
                            change = after - before;
                        }
                    }
                }
                if (!problem.empty() && problem.front() == '!') return fail(e, problem.substr(1));
                if (!problem.empty())
                {
                    Sql u(conn, "UPDATE showcase_item SET outcome='dropped',note=? WHERE id=?;");
                    u.t(problem).i(x.id);
                    if (!u.exec(e)) return false;
                    continue;
                }
                if (!pull_of(conn, x.kind, x.kind == "film_plan" ? x.film : x.project, c.home_market_id, x.pull, e)) return false;
                if (x.kind == "reveal" || x.kind == "film_plan") surprise[x.id] = known ? 0 : kSurprise;
                else if (x.kind == "trailer") surprise[x.id] = change * 2; // a trailer shows what the film is like
                x.shown = true;
                shown.push_back(&x);
            }

            // 2. What people made of it, market by market.
            std::optional<std::int64_t> since;
            if (!days_since_last(conn, company, now, since, e)) return false;
            const std::int64_t rest = showcase_rest_bp(since), count = static_cast<std::int64_t>(shown.size()), share = showcase_share_bp(count);
            const std::int64_t strength = scaled(scaled(scaled(rule.awareness, fame_bp(c.reputation), 10'000), rest, 10'000), share, 10'000);
            const std::vector<std::int64_t> audience = watching(markets, c.home_market_id, rule);
            std::int64_t position = 0, pulls = 0, loud = 0, weights = 0;
            for (Item* x : shown)
            {
                ++position;
                const std::int64_t place = showcase_position_bp(position, count);
                x->reaction = clampv(x->pull + surprise[x->id] + uniform_i64(ctx.rng(), -kShowcaseNoise, kShowcaseNoise), 0, 10'000);
                pulls += x->pull;
                loud += x->reaction * place;
                weights += place;
                Sql u(conn, "UPDATE showcase_item SET outcome='shown',reaction=? WHERE id=?;");
                u.i(x->reaction).i(x->id);
                if (!u.exec(e)) return false;
                if (x->project == 0) continue; // a promise has no audience of its own yet; the film will be waited for
                for (std::int64_t m : audience)
                {
                    const std::int64_t reach = m == c.home_market_id ? 10'000 : rule.foreign_bp;
                    std::int64_t awareness = 0, anticipation = 0;
                    bool found = false;
                    if (!audience_of(conn, x->project, m, awareness, anticipation, found, e)) return false;
                    if (!found) anticipation = 1'000; // like any film people hear of for the first time
                    const std::int64_t gain = scaled(scaled(scaled(scaled(strength, place, 10'000), kNeutral + x->reaction / 2, 10'000), reach, 10'000), 10'000 - awareness, 10'000);
                    const std::int64_t hopes = scaled(scaled((x->reaction - 4'500) / 4, share, 10'000), reach, 10'000);
                    if (!add_snapshot(conn, x->project, m, now, awareness + gain, anticipation + hopes, "showcase", e)) return false;
                    Sql f(conn, "INSERT INTO showcase_effect(item_id,market_id,awareness_gain,anticipation_gain) VALUES(?,?,?,?);");
                    f.i(x->id).i(m).i(clampv(awareness + gain, 0, 10'000) - awareness).i(clampv(anticipation + hopes, 0, 10'000) - anticipation);
                    if (!f.exec(e)) return false;
                }
            }
            const std::int64_t viewers = viewers_of(markets, c.home_market_id, rule, c.reputation, rest, count > 0 ? pulls / count : 0);
            {
                Sql u(conn, "UPDATE showcase SET status='held',closed_at=?,viewers=?,reception=? WHERE id=?;");
                u.i(now).i(viewers).opt(weights > 0 ? std::optional<std::int64_t>(loud / weights) : std::nullopt).i(id);
                if (!u.exec(e)) return false;
            }
            std::string body = people_text(viewers) + " people watched " + name + ".";
            for (const Item& x : items) body += "\n" + quoted(x.title) + ": " + (x.shown ? (x.reaction >= 7'000 ? "loved" : (x.reaction >= 5'500 ? "liked" : (x.reaction >= 4'000 ? "politely received" : "met with silence"))) : std::string("not shown"));
            return ctx.notify_player(company, "media.showcase", name + " is over", body + "\nWatch it again on the News page.", "{\"showcase_id\":" + num(id) + "}", e);
        }
    }

    bool npc_showcase(StudioContext& ctx, std::int64_t company_id, std::string* e)
    {
        SqliteConnection& conn = ctx.conn();
        const std::int64_t now = ctx.now();
        const std::int64_t roll = uniform_i64(ctx.rng(), 0, 99);
        if (roll >= kNpcShowcasePct) return true;
        ShowcaseOptions o;
        if (!showcase_options(conn, company_id, now, o, e)) return false;
        std::optional<std::int64_t> since;
        if (!o.problem.empty() || !days_since_last(conn, company_id, now, since, e)) return o.problem.empty() ? false : true;
        if (since.has_value() && *since < kNpcShowcaseRestDays) return true;
        std::int64_t held = cal::start_of_day(now) + 30 * kDay;
        while (cal::weekday_from_minute(held) != kSaturday) held += kDay;
        // One place per film: a finished film shows its trailer, a secret one is revealed.
        std::vector<ShowcaseOption> line;
        for (const ShowcaseOption& x : o.items)
        {
            if (x.ready_at.has_value() && *x.ready_at > held - 14 * kDay) continue;
            if (x.finished_at.has_value() && *x.finished_at < held) continue; // by then it may be in cinemas
            const auto same = std::find_if(line.begin(), line.end(), [&](const ShowcaseOption& y) { return y.id == x.id && (y.kind == "film_plan") == (x.kind == "film_plan"); });
            if (same == line.end()) line.push_back(x);
            else if (x.kind == "trailer") *same = x;
        }
        std::stable_sort(line.begin(), line.end(), [](const ShowcaseOption& a, const ShowcaseOption& b) { return a.pull > b.pull; });
        if (static_cast<std::int64_t>(line.size()) > kMaxShowcaseItems) line.resize(static_cast<std::size_t>(kMaxShowcaseItems));
        CompanyInfo c;
        if (!studio_detail::load_company(conn, company_id, c, e)) return false;
        const std::int64_t films = static_cast<std::int64_t>(line.size());
        const std::size_t scale = films >= 5 && c.reputation >= 7'000 && o.available_minor >= kNpcShowcaseCash * o.scales[2].cost_minor ? 2U :
                                  (films >= 3 && c.reputation >= 5'000 && o.available_minor >= kNpcShowcaseCash * o.scales[1].cost_minor ? 1U : 0U);
        if (films < 2 || o.available_minor < kNpcShowcaseCash * o.scales[scale].cost_minor) return true;
        // The strongest film closes the show and the second strongest opens it.
        std::rotate(line.begin(), line.begin() + 1, line.end());
        StudioArgs a;
        a.title = c.name + (scale == 2U ? " Live" : (scale == 1U ? " Showcase" : " Presents"));
        if (a.title.size() > kMaxShowcaseName) a.title = c.name.substr(0, kMaxShowcaseName);
        a.scale = o.scales[scale].code;
        a.release_at = held;
        for (const ShowcaseOption& x : line) a.items.emplace_back(x.kind, x.id);
        const OpResult r = apply_studio_action(ctx, company_id, StudioAction::PlanShowcase, a);
        return r.ok || r.code != "failed" ? true : fail(e, r.message);
    }

    void register_media_handlers(CareerCalendar& calendar)
    {
        calendar.register_handler(kEventMediaDaily, &handle_media_daily);
        calendar.register_handler(kEventShowcase, &handle_showcase);
    }

    // =====================================================================
    // Upgrade and new-career setup
    // =====================================================================

    bool ensure_media(SqliteConnection& conn, std::string* error_message)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
        auto abort = [&](const std::string& why)
        {
            conn.execute("ROLLBACK;");
            return fail(error_message, "News setup failed: " + why);
        };
        std::string e;
        std::string scales;
        for (const ShowcaseScaleRule& r : kShowcaseScales)
        {
            scales += (scales.empty() ? "" : ",") + std::string("\"") + r.code + "\":[" + num(r.cost_tickets) + "," + num(r.min_items) + "," + num(r.awareness) + "," + num(r.viewers_bp) + "," + num(r.foreign_markets) + "," +
                      num(r.foreign_bp) + "]";
        }
        const std::string config =
            "{\"reviews\":{\"lead_days\":" + num(kReviewLeadDays) + ",\"noise\":" + num(kReviewNoise) + ",\"focus_pct\":" + num(kReviewFocusPct) + ",\"effect\":[" + num(kReviewDivisor) + "," + num(kReviewMaxEffect) + "],\"awareness\":" +
            num(kReviewAwareness) + ",\"inputs\":\"finished_film\"},\"rumours\":{\"chance_pct\":" + num(kRumourChancePct) + ",\"studios_per_chance\":" + num(kStudiosPerRumour) + ",\"guess_pct\":" + num(kRumourGuessPct) +
            ",\"secret_days\":" + num(kRumourSecretDays) + ",\"rest_days\":" + num(kRumourRestDays) + ",\"days\":[" + num(kRumourDays[0]) + "," + num(kRumourDays[1]) + "," + num(kRumourDays[2]) + "," + num(kRumourDays[3]) +
            "],\"min_popularity\":" + num(kRumourMinPopularity) + ",\"heard\":" + num(kRumourHeard) + ",\"denial_cost\":" + num(kRumourDenialCost) + ",\"letdown\":" + num(kRumourLetdown) + ",\"npc_denial_pct\":" + num(kNpcDenialPct) +
            ",\"settled_by\":\"public_facts\"},\"talk\":{\"weeks\":" + num(kTalkWeeks) + ",\"fresh_days\":" + num(kFreshNewsDays) + ",\"stale_days\":" + num(kStaleNewsDays) + ",\"awareness\":" + num(kTalkAwareness) + ",\"silence\":[" +
            num(kSilenceCost) + "," + num(kSilenceFloor) + "]},\"showcase\":{\"scales\":{" + scales + "},\"days\":[" + num(kShowcaseMinDays) + "," + num(kShowcaseMaxDays) + "],\"max_items\":" + num(kMaxShowcaseItems) + ",\"rest_days\":" +
            num(kShowcaseRestDays) + ",\"surprise\":" + num(kSurprise) + ",\"noise\":" + num(kShowcaseNoise) + ",\"closing_bp\":" + num(kClosingBp) + ",\"opening_bp\":" + num(kOpeningBp) + ",\"npc\":[" + num(kNpcShowcasePct) + "," +
            num(kNpcShowcaseRestDays) + "," + num(kNpcShowcaseCash) + "]},\"records\":{\"measure\":\"tickets\",\"tie\":\"first_keeps\",\"quiet_days\":" + num(kRecordQuietDays) + ",\"busy_day_rest\":" + num(kCinemaDayRestDays) + "}}";
        Sql ins(conn, "INSERT OR IGNORE INTO rule_version(id,module,version,status,config_hash,config_json) VALUES(?,?,?,?,?,?);");
        ins.i(kRuleMedia).t("media").t(kMediaVersion).t("provisional").t(core::hash::to_hex64(core::hash::fnv1a64(config))).t(config);
        if (!ins.exec(&e)) return abort(e);
        pc::CareerState state;
        if (!pc::read_career_state(conn, state, &e)) return abort(e);

        std::int64_t outlets = 0;
        {
            Sql q(conn, "SELECT count(*) FROM press_outlet;");
            if (!q.one(outlets, &e)) return abort(e);
        }
        if (outlets == 0)
        {
            constexpr std::array<const char*, 4> kFocus = {"screenplay", "direction", "acting", "technical"};
            constexpr std::array<const char*, 3> kWorld = {"The Silver Ledger", "Nightframe", "Reel and Reason"};
            constexpr std::array<const char*, 4> kLocal = {" Screen Post", " Film Courier", " Evening Reel", " Cinema Gazette"};
            std::vector<std::pair<std::string, std::int64_t>> names;
            for (const char* n : kWorld) names.emplace_back(n, 0);
            {
                Sql q(conn, "SELECT id,name FROM market ORDER BY id;");
                while (q.next()) names.emplace_back(q.col_t(1) + kLocal[static_cast<std::size_t>(q.col_i(0)) % kLocal.size()], q.col_i(0));
                if (!q.ok()) return abort(q.error());
            }
            std::uint64_t index = 0;
            for (const auto& [name, market] : names)
            {
                core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, "media.outlet", ++index));
                Sql o(conn, "INSERT INTO press_outlet(name,market_id,focus,strictness,rule_version_id) VALUES(?,?,?,?,?);");
                o.t(name).opt(ref(market)).t(kFocus[uniform_index(rng, kFocus.size())]).i(uniform_i64(rng, -600, 900)).i(kRuleMedia);
                if (!o.exec(&e)) return abort(e);
            }
            // The most tickets any film sold in each market before anybody kept count.
            Sql r(conn,
                "INSERT INTO industry_record(kind,market_id,movie_id,run_id,admissions,gross_minor,currency_code,set_at,recorded_at,previous_id,rule_version_id) "
                "SELECT 'first_run',market_id,movie_id,run_id,admissions,gross_minor,currency_code,opened_at,?1,NULL,?2 FROM (SELECT x.*,row_number() OVER (PARTITION BY x.market_id ORDER BY x.admissions DESC,x.movie_id) AS place "
                "FROM movie_market_run x WHERE x.kind='original' AND x.status='completed' AND x.admissions>0) WHERE place=1 ORDER BY market_id;");
            r.i(state.current_minute).i(kRuleMedia);
            if (!r.exec(&e)) return abort(e);
        }
        bool pending = false;
        if (!event_pending(conn, kEventMediaDaily, pending, &e)) return abort(e);
        if (!pending)
        {
            if (!pc::schedule_event(conn, state, state.current_minute, cal::start_of_day(state.current_minute) + kDay, kPriorityMediaDaily, kEventMediaDaily, std::nullopt, "{}", nullptr, &e) ||
                !pc::write_career_progress(conn, state, &e))
            {
                return abort(e);
            }
        }
        if (!conn.execute("COMMIT;")) return abort(conn.last_error());
        return true;
    }
}
