// T7.17 the player's own studio in one report: board, goals, badges, rights (MS-001 ..).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (MS-001,MS-004) as argv[2].

#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/my_studio.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace greenlight;
namespace fs = std::filesystem;
namespace cal = core::calendar;
namespace dc = domain::career;
namespace ac = application::career;
namespace pc = persistence::career;
namespace plat = core::platform;
using persistence::sqlite::SqliteConnection;


namespace
{
    fs::path g_test_dir;
    std::string g_only;
    int g_command_counter = 0;

    constexpr std::int64_t kDay = cal::kCalMinutesPerDay;

#define CHECK(cond, msg)                                                                                     \
    do                                                                                                       \
    {                                                                                                        \
        if (!(cond))                                                                                         \
        {                                                                                                    \
            why = std::string(msg) + " [" #cond "]";                                                         \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

#define REQUIRE(expr)                                                                                        \
    do                                                                                                       \
    {                                                                                                        \
        if (!(expr)) return false;                                                                           \
    } while (false)

    double elapsed_ms(std::chrono::steady_clock::time_point since)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
    }

    dc::CareerSetup setup(dc::WorldSize size, dc::CapitalTier capital, std::uint32_t seed = 2026U, const std::string& home = "IND")
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = home;
        s.capital_tier = capital;
        s.start_year = 2026;
        s.seed = seed;
        s.world_size = size;
        return s;
    }

    fs::path fresh_dir(const std::string& name)
    {
        const fs::path p = g_test_dir / name;
        std::error_code ec;
        fs::remove_all(p, ec);
        fs::create_directories(p, ec);
        return p;
    }

    std::int64_t scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::int64_t v = -1;
        if (!conn.query_int64(sql.c_str(), v)) return -999999;
        return v;
    }

    std::string text_scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::string v;
        conn.query_text(sql.c_str(), v);
        return v;
    }

    std::string n(std::int64_t v) { return std::to_string(v); }

    pc::CareerState state_of(ac::CareerService& svc)
    {
        pc::CareerState s;
        svc.read_state(s, nullptr);
        return s;
    }

    std::uint64_t fingerprint_of(ac::CareerService& svc)
    {
        std::uint64_t f = 0ULL;
        svc.fingerprint(f, nullptr);
        return f;
    }

    bool create(ac::CareerService& svc, const dc::CareerSetup& s, std::string& why)
    {
        std::string uuid, e;
        if (!svc.create_career(s, uuid, &e))
        {
            why = "create_career failed: " + e;
            return false;
        }
        return true;
    }

    bool advance_to(ac::CareerService& svc, std::int64_t target, std::string& why)
    {
        ac::CareerCommand c;
        c.command_id = "adv-" + n(++g_command_counter);
        c.kind = ac::CommandKind::AdvanceTo;
        c.target_minute = target;
        const ac::CommandResult r = svc.execute(c);
        if (!r.ok || r.status != "completed")
        {
            why = "advance failed: " + r.status + " " + r.error;
            return false;
        }
        return true;
    }


    // ------------------------------------------------------------- the lists

    struct Cell
    {
        bool none = true;
        std::int64_t i = 0;
        std::string t;
    };
    using Fields = std::map<std::string, Cell>;

    /** Every row of a list, by the names of its columns. */
    std::vector<Fields> rows_of(SqliteConnection& conn, pc::PageRequest request, std::string& why)
    {
        std::vector<Fields> out;
        request.limit = 200;
        for (request.offset = 0;; request.offset += request.limit)
        {
            const pc::QueryPage page = pc::query_page(conn, request);
            if (!page.ok)
            {
                why = request.kind + ": " + page.error;
                return {};
            }
            for (const pc::QueryRow& row : page.rows)
            {
                Fields f;
                for (const auto& [name, value] : row) f[name] = Cell{value.kind == pc::QueryValue::Kind::Null, value.i, value.s};
                out.push_back(std::move(f));
            }
            if (page.rows.size() < 200U)
            {
                if (static_cast<std::int64_t>(out.size()) != page.total) why = request.kind + ": counted " + n(page.total) + " rows, sent " + n(static_cast<std::int64_t>(out.size()));
                return out;
            }
        }
    }

    pc::PageRequest ask(const std::string& kind, std::int64_t entity = 0, const std::string& role = "", const std::string& sort = "", bool ascending = true)
    {
        pc::PageRequest r;
        r.kind = kind;
        r.entity_id = entity;
        r.role = role;
        r.sort = sort;
        r.ascending = ascending;
        return r;
    }

    // ------------------------------------------------------------- a world

    /**
     * Three and a half years with everybody at work. The player only looks on, so a rival's career stands in for theirs: `play_as` makes
     * the busiest studio of the player's country the player's own, in this test's copy of the save.
     */
    struct World
    {
        std::unique_ptr<ac::CareerService> svc;
        std::int64_t player = 0, now = 0;
        SqliteConnection& conn() { return svc->writer(); }
    };

    bool build(World& w, const std::string& name, std::string& why, std::int32_t until_year = 2029, unsigned month = 7U)
    {
        w.svc = std::make_unique<ac::CareerService>(fresh_dir(name));
        REQUIRE(create(*w.svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Indie), why));
        REQUIRE(advance_to(*w.svc, cal::minute_from_date(cal::CivilDate{until_year, month, 1U}), why));
        const pc::CareerState s = state_of(*w.svc);
        w.player = s.player_company_id;
        w.now = s.current_minute;
        return true;
    }

    bool play_as_the_busiest(World& w, std::string& why)
    {
        const std::int64_t busiest = scalar(w.conn(),
            "SELECT p.lead_company_id FROM release_run r JOIN project p ON p.id=r.project_id JOIN company c ON c.id=p.lead_company_id WHERE r.status='completed' AND c.status='active' "
            "AND c.home_market_id=(SELECT x.home_market_id FROM company x WHERE x.id=" + n(w.player) + ") GROUP BY 1 ORDER BY count(*) DESC,1 LIMIT 1;");
        CHECK(busiest > 0 && busiest != w.player, "a busy studio in the player's country");
        CHECK(w.conn().execute(("UPDATE company SET is_player=(id=" + n(busiest) + ") WHERE id IN(" + n(w.player) + "," + n(busiest) + ");").c_str()) &&
              w.conn().execute(("UPDATE career SET player_company_id=" + n(busiest) + ";").c_str()), "its career stands in for the player's");
        w.player = busiest;
        return true;
    }

    const ac::StudioGoal* goal(const ac::MyStudio& s, const std::string& code)
    {
        const auto g = std::find_if(s.goals.begin(), s.goals.end(), [&](const ac::StudioGoal& x) { return x.code == code; });
        return g == s.goals.end() ? nullptr : &*g;
    }

    const ac::FilmBadge* badge(const std::vector<ac::FilmBadge>& all, const std::string& code)
    {
        const auto b = std::find_if(all.begin(), all.end(), [&](const ac::FilmBadge& x) { return x.code == code; });
        return b == all.end() ? nullptr : &*b;
    }

    // --------------------------------------------------------------- cases

    bool ms001_board(std::string& why)
    {
        World w;
        REQUIRE(build(w, "board", why));
        SqliteConnection& c = w.conn();
        const std::vector<Fields> board = rows_of(c, ask("studio_board"), why);
        CHECK(why.empty() && !board.empty(), "the board");
        CHECK(static_cast<std::int64_t>(board.size()) == scalar(c, "SELECT count(*) FROM company c JOIN company_role r ON r.company_id=c.id AND r.role='studio' WHERE c.status='active';"), "every open studio, once");

        // Every figure from the lists other pages show.
        std::map<std::int64_t, std::int64_t> total, tickets, films, best;
        for (const Fields& f : rows_of(c, ask("collections"), why))
        {
            const std::int64_t id = f.at("studio_id").i;
            total[id] += f.at("total_minor").i;
            tickets[id] += f.at("lifetime_admissions").i;
            ++films[id];
            best[id] = std::max(best[id], f.at("total_minor").i);
        }
        CHECK(why.empty(), "collections");
        const std::string year = n(cal::minute_from_date(cal::CivilDate{2029, 1U, 1U}));
        std::int64_t sold_this_year = 0;
        const std::int64_t last_year = scalar(c, "SELECT max(year) FROM studio_year;");
        for (const Fields& s : board)
        {
            const std::int64_t id = s.at("id").i;
            const std::string who = s.at("name").t + ": ";
            CHECK(s.at("total_minor").i == total[id] && s.at("admissions").i == tickets[id] && s.at("films").i == films[id] && s.at("best_minor").i == best[id], who + "totals as on the Box Office page");
            const std::int64_t year_tickets = scalar(c, "SELECT COALESCE(sum(d.admissions),0) FROM show_day d JOIN release_run r ON r.id=d.run_id WHERE r.producer_id=" + n(id) + " AND d.day>=" + year + " AND d.recognized_at IS NOT NULL;");
            CHECK(s.at("year_admissions").i == year_tickets, who + "tickets since the new year (" + n(s.at("year_admissions").i) + ", " + n(year_tickets) + ")");
            CHECK((s.at("year_minor").i > 0) == (year_tickets > 0), who + "money for them");
            sold_this_year += year_tickets;
            CHECK(s.at("prizes").i == scalar(c, "SELECT count(*) FROM award_result r JOIN award_nomination x ON x.id=r.nomination_id WHERE x.company_id=" + n(id) + ";"), who + "prizes");
            CHECK(s.at("reputation").i == scalar(c, "SELECT reputation FROM company WHERE id=" + n(id) + ";"), who + "reputation");
            CHECK((s.at("last_place").none ? 0 : s.at("last_place").i) == scalar(c, "SELECT COALESCE(max(place),0) FROM studio_year WHERE admissions>0 AND year=" + n(last_year) + " AND company_id=" + n(id) + ";"), who + "place of last year, if it sold anything");
            const std::int64_t scored = scalar(c, "SELECT count(*) FROM public_release h JOIN movie m ON m.id=h.movie_id JOIN project p ON p.id=m.project_id WHERE p.lead_company_id=" + n(id) + ";");
            CHECK(s.at("scored").i == scored && s.at("score_place").none == (scored < pc::kScoredFilms), who + "a place by score only from three films on");
            CHECK(s.at("is_mine").i == (id == w.player ? 1 : 0), who + "whose it is");
        }
        CHECK(sold_this_year > 0, "films sold tickets this year");

        // A place is one more than the number of studios that are better.
        for (const auto& [figure, place] : std::map<std::string, std::string>{{"total_minor", "total_place"}, {"year_minor", "year_place"}, {"admissions", "tickets_place"}, {"films", "films_place"}, {"best_minor", "best_place"},
                                                                             {"prizes", "prizes_place"}, {"reputation", "reputation_place"}, {"score", "score_place"}})
        {
            for (const Fields& s : board)
            {
                if (figure != "score") CHECK(s.at(place).none == (s.at(figure).i == 0), s.at("name").t + ": a place by " + place + " only with something to show");
                if (s.at(place).none) continue;
                std::int64_t better = 0;
                for (const Fields& o : board) better += !o.at(place).none && o.at(figure).i > s.at(figure).i ? 1 : 0;
                CHECK(s.at(place).i == better + 1, s.at("name").t + ": " + place + " " + n(s.at(place).i) + ", " + n(better) + " are better");
            }
        }
        for (const std::string sort : {"total", "year", "tickets", "films", "best", "prizes", "reputation", "score"})
        {
            std::int64_t before = 0;
            bool open = false;
            for (const Fields& s : rows_of(c, ask("studio_board", 0, "", sort), why))
            {
                const Cell& p = s.at(sort == "best" ? "best_place" : sort + "_place");
                CHECK(p.none || (!open && p.i >= before), "sorted by " + sort);
                open = open || p.none;
                before = p.i;
            }
            CHECK(why.empty(), "sort " + sort);
        }
        pc::PageRequest home = ask("studio_board");
        home.market_id = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(w.player) + ";");
        for (const Fields& s : rows_of(c, home, why)) CHECK(s.at("market_id").i == home.market_id && (s.at("total_place").none || s.at("total_place").i >= 1), "only studios of one country, with their places in the world");
        CHECK(why.empty(), "one country");
        CHECK(rows_of(c, ask("studio_board", w.player), why).size() == 1U && why.empty(), "one studio");
        return true;
    }

    bool ms002_countries(std::string& why)
    {
        World w;
        REQUIRE(build(w, "countries", why));
        SqliteConnection& c = w.conn();
        CHECK(rows_of(c, ask("studio_countries"), why).empty() && why.empty(), "a studio without films sold nothing anywhere");
        REQUIRE(play_as_the_busiest(w, why));
        const std::vector<Fields> mine = rows_of(c, ask("studio_countries"), why);
        CHECK(why.empty() && mine.size() >= 3U, "countries");
        std::int64_t tickets = 0, before = INT64_MAX;
        for (const Fields& f : mine)
        {
            const std::string market = n(f.at("market_id").i), who = f.at("market_name").t + ": ";
            const std::string mine_there = " FROM movie_market_run v JOIN movie m ON m.id=v.movie_id JOIN project p ON p.id=m.project_id WHERE p.lead_company_id=" + n(w.player) + " AND v.market_id=" + market;
            CHECK(f.at("gross_minor").i == scalar(c, "SELECT sum(v.gross_minor)" + mine_there + ";") && f.at("admissions").i == scalar(c, "SELECT sum(v.admissions)" + mine_there + ";"), who + "what was sold there");
            CHECK(f.at("films").i == scalar(c, "SELECT count(DISTINCT v.movie_id)" + mine_there + ";"), who + "films");
            CHECK(f.at("best_movie_id").i == scalar(c, "SELECT v.movie_id" + mine_there + " GROUP BY v.movie_id ORDER BY sum(v.gross_minor) DESC LIMIT 1;"), who + "the best of them");
            CHECK(f.at("worth_minor").i <= before, who + "the largest first");
            CHECK(f.at("is_home").i == 0 || f.at("worth_minor").i == f.at("gross_minor").i, who + "money at home is what it is");
            before = f.at("worth_minor").i;
            tickets += f.at("admissions").i;
        }
        CHECK(tickets == rows_of(c, ask("studio_board", w.player), why).at(0).at("admissions").i, "all countries together make the studio's tickets");
        return true;
    }

    bool ms003_goals(std::string& why)
    {
        World w;
        REQUIRE(build(w, "goals", why));
        REQUIRE(play_as_the_busiest(w, why));
        SqliteConnection& c = w.conn();
        ac::MyStudio s;
        std::string e;
        CHECK(ac::my_studio(c, w.player, w.now, s, &e), e);
        CHECK(s.goals.size() >= 20U, "goals");
        const std::string id = n(w.player), own = "(SELECT m.id FROM movie m JOIN project p ON p.id=m.project_id WHERE p.lead_company_id=" + id + ")";
        const std::string runs = " FROM release_run WHERE producer_id=" + id + " AND kind='original' AND status='completed' AND verdict";
        const auto value = [&](const char* code) { return goal(s, code) == nullptr ? std::int64_t{-1} : goal(s, code)->value; };

        // Each one counted again, another way.
        std::int64_t cents = 0, tickets = 0, best = 0, club = 0;
        for (const Fields& f : rows_of(c, ask("collections", 0, "mine"), why))
        {
            cents += f.at("total_cents").i;
            tickets += f.at("lifetime_admissions").i;
            best = std::max(best, f.at("total_cents").i);
            club += f.at("total_cents").i >= ac::kClubCents ? 1 : 0;
        }
        CHECK(why.empty(), "collections");
        CHECK(value("released") == static_cast<std::int64_t>(s.films.size()) && value("released") == scalar(c, "SELECT count(DISTINCT movie_id) FROM movie_market_run WHERE movie_id IN" + own + ";"), "films");
        CHECK(value("collection") == cents && value("biggest") == best && value("tickets") == tickets && value("club") == club, "money and tickets as on the Box Office page");
        CHECK(value("hits") == scalar(c, "SELECT count(*)" + runs + " IN('hit','blockbuster');") && value("blockbusters") == scalar(c, "SELECT count(*)" + runs + "='blockbuster';"), "verdicts");
        CHECK(value("loved") == scalar(c, "SELECT count(*) FROM film_result WHERE audience_score>=80 AND movie_id IN" + own + ";"), "audiences");
        CHECK(value("genres") == scalar(c, "SELECT count(*) FROM (SELECT genre_code FROM movie WHERE id IN(SELECT movie_id FROM movie_market_run WHERE movie_id IN" + own +
                                                ") UNION SELECT second_genre_code FROM movie WHERE second_genre_code IS NOT NULL AND id IN(SELECT movie_id FROM movie_market_run WHERE movie_id IN" + own + "));"), "genres");
        CHECK(value("prizes") == scalar(c, "SELECT count(*) FROM award_result r JOIN award_nomination x ON x.id=r.nomination_id WHERE x.company_id=" + id + ";"), "prizes");
        CHECK(value("records") == scalar(c, "SELECT count(*) FROM industry_record WHERE movie_id IN" + own + ";"), "records");
        CHECK(value("place") == scalar(c, "SELECT COALESCE(min(y.place),0) FROM studio_year y WHERE y.admissions>0 AND y.company_id=" + id + " AND y.place*2<=(SELECT count(*) FROM studio_year z WHERE z.year=y.year);"), "the best place of a year, in the better half of the table");
        CHECK(value("reputation") >= scalar(c, "SELECT reputation FROM company WHERE id=" + id + ";"), "the best reputation so far is at least the one of today");
        CHECK(value("rights_sold") == scalar(c, "SELECT (SELECT count(*) FROM rights_grant WHERE grantor_id=" + id + " AND state<>'draft')+(SELECT count(*) FROM ancillary_grant WHERE grantor_id=" + id + " AND state<>'draft');"), "agreements");
        CHECK(value("companies") == 0, "rivals found no companies");

        std::int64_t reached = 0;
        for (const ac::StudioGoal& g : s.goals)
        {
            const bool low = g.unit == "place";
            CHECK(!g.name.empty() && !g.group.empty() && !g.levels.empty(), g.code + " has a name and levels");
            bool open = false;
            std::int64_t before = -1, target = 0;
            for (const ac::GoalLevel& l : g.levels)
            {
                const std::string which = g.code + " " + n(l.target) + ": ";
                CHECK(target == 0 || (low ? l.target < target : l.target > target), which + "each level is harder than the one before");
                target = l.target;
                CHECK(!l.text.empty() && l.text.find('%') == std::string::npos, which + "text " + l.text);
                CHECK(l.reached == (low ? g.value > 0 && g.value <= l.target : g.value >= l.target), which + "reached or not");
                CHECK(!l.reached || !open, which + "no level is skipped");
                open = open || !l.reached;
                if (!l.reached) CHECK(!l.reached_at.has_value() && l.movie_id == 0, which + "no day before it is reached");
                if (l.reached && l.reached_at.has_value())
                {
                    CHECK(*l.reached_at >= before && *l.reached_at <= w.now, which + "days in order");
                    before = *l.reached_at;
                }
                CHECK(l.movie_id == 0 || !l.title.empty(), which + "the film has a name");
                reached += l.reached ? 1 : 0;
            }
        }
        CHECK(reached >= 15, "a busy studio reached some goals (" + n(reached) + ")");
        // The day of the tenth film is the day the tenth film opened.
        for (const ac::GoalLevel& l : goal(s, "released")->levels)
        {
            if (!l.reached) continue;
            CHECK(l.reached_at == scalar(c, "SELECT o FROM (SELECT min(opened_at) AS o FROM movie_market_run WHERE movie_id IN" + own + " GROUP BY movie_id) ORDER BY o LIMIT 1 OFFSET " + n(l.target - 1) + ";"), "the day of film " + n(l.target));
        }
        return true;
    }

    bool ms004_badges(std::string& why)
    {
        World w;
        REQUIRE(build(w, "badges", why));
        SqliteConnection& c = w.conn();
        std::string e;
        std::map<std::string, std::int64_t> seen;
        std::int64_t films = 0, plain = 0;
        for (const Fields& studio : rows_of(c, ask("studio_board"), why))
        {
            ac::MyStudio s;
            CHECK(ac::my_studio(c, studio.at("id").i, w.now, s, &e), e);
            CHECK(static_cast<std::int64_t>(s.films.size()) == studio.at("films").i, studio.at("name").t + ": films");
            for (const ac::StudioFilm& f : s.films)
            {
                ++films;
                plain += f.badges.empty() ? 1 : 0;
                std::int64_t weight = INT64_MAX;
                for (const ac::FilmBadge& b : f.badges)
                {
                    CHECK(!b.text.empty() && b.detail.size() > 5U && b.detail.back() == '.', f.title + ": " + b.code + " says what it is for: " + b.detail);
                    CHECK(b.weight <= weight, f.title + ": the best badge first");
                    weight = b.weight;
                    ++seen[b.code];
                }
                CHECK((badge(f.badges, "club") != nullptr) == (f.total_cents >= ac::kClubCents), f.title + ": the $100 million club");
                CHECK((badge(f.badges, "loved") != nullptr) == (f.audience_score.value_or(0) >= ac::kLovedScore), f.title + ": audiences");
                CHECK((badge(f.badges, "praised") != nullptr) == (f.critics.value_or(0) >= ac::kPraisedScore), f.title + ": critics");
                CHECK((badge(f.badges, "prizes") != nullptr) == (f.prizes > 0), f.title + ": prizes");
                CHECK((badge(f.badges, "verdict") != nullptr) == (f.verdict == "hit" || f.verdict == "blockbuster"), f.title + ": verdict");
                CHECK((badge(f.badges, "year") != nullptr) == (f.year_place <= ac::kBadgePlace && f.year_films >= ac::kBadgeAmong), f.title + ": place of the year");
            }
            // One film alone says the same as the whole studio.
            if (!s.films.empty())
            {
                std::vector<ac::FilmBadge> alone;
                CHECK(ac::film_badges(c, s.films.front().movie_id, alone, &e), e);
                CHECK(alone.size() == s.films.front().badges.size(), s.films.front().title + ": the same badges in its own profile");
                for (std::size_t i = 0; i < alone.size(); ++i) CHECK(alone[i].text == s.films.front().badges[i].text && alone[i].detail == s.films.front().badges[i].detail, s.films.front().title + ": badge " + alone[i].text);
            }
        }
        CHECK(why.empty(), "the board");
        for (const char* code : {"verdict", "club", "year", "ever", "prizes", "best", "records", "loved", "praised", "advance"}) CHECK(seen[code] > 0, std::string("some film has the badge ") + code);
        // Exactly one film can be the first of a year and of all time (as long as no two sold the same).
        CHECK(seen["ever"] >= ac::kBadgePlace && seen["ever"] <= ac::kBadgePlace + 2, "ten films of all time (" + n(seen["ever"]) + ")");
        CHECK(plain * 3 > films, "a badge is something special: " + n(plain) + " of " + n(films) + " films have none");
        std::vector<ac::FilmBadge> none;
        const std::int64_t unseen = scalar(c, "SELECT m.id FROM movie m WHERE NOT EXISTS(SELECT 1 FROM movie_market_run v WHERE v.movie_id=m.id) LIMIT 1;");
        CHECK(unseen <= 0 || (ac::film_badges(c, unseen, none, &e) && none.empty()), "no badge before the first day in cinemas");
        CHECK(ac::film_badges(c, 99'999'999, none, &e) && none.empty(), "nor for a film that does not exist");
        return true;
    }

    bool ms005_rights(std::string& why)
    {
        World w;
        REQUIRE(build(w, "rights", why));
        REQUIRE(play_as_the_busiest(w, why));
        SqliteConnection& c = w.conn();
        ac::MyStudio s;
        std::string e;
        CHECK(ac::my_studio(c, w.player, w.now, s, &e), e);
        std::map<std::int64_t, std::int64_t> streaming, others, offers;
        for (const Fields& f : rows_of(c, ask("license_films"), why))
        {
            streaming[f.at("movie_id").i] = f.at("earned_minor").i;
            offers[f.at("movie_id").i] += f.at("offers").i;
        }
        for (const Fields& f : rows_of(c, ask("rights_films"), why))
        {
            others[f.at("movie_id").i] = f.at("earned_minor").i;
            offers[f.at("movie_id").i] += f.at("offers").i;
        }
        CHECK(why.empty() && streaming.size() == s.rights.size(), "every finished film (" + n(static_cast<std::int64_t>(s.rights.size())) + ")");
        std::int64_t sum = 0, running = 0, active = 0, newest = INT64_MAX;
        std::set<std::string> states;
        for (const ac::RightsFilm& f : s.rights)
        {
            CHECK(f.finished_at <= newest, "the newest first");
            newest = f.finished_at;
            const std::int64_t old_rights = scalar(c, "SELECT COALESCE(sum(k.amount_minor),0) FROM ancillary_payment k JOIN ancillary_grant g ON g.id=k.grant_id WHERE g.kind='remake' AND k.state='paid' AND g.movie_id=" + n(f.movie_id) + ";");
            CHECK(f.rights[0].earned_minor == streaming[f.movie_id] && f.earned_minor() - f.rights[0].earned_minor + old_rights == others[f.movie_id], f.title + ": earned as on the pages for rights");
            std::int64_t waiting = 0;
            for (std::size_t k = 0; k < ac::kRightKinds; ++k)
            {
                const ac::FilmRight& r = f.rights[k];
                const std::string which = f.title + " " + ac::kRightKindCodes[k] + ": ";
                const std::string table = k == 0 ? "rights_grant WHERE movie_id=" + n(f.movie_id) : "ancillary_grant WHERE kind='" + std::string(ac::kRightKindCodes[k]) + "' AND movie_id=" + n(f.movie_id);
                const std::string runs = " AND state<>'draft' AND ends_at>" + n(w.now);
                const std::int64_t live = scalar(c, "SELECT count(*) FROM " + table + runs + ";");
                const std::int64_t over = scalar(c, "SELECT count(*) FROM " + table + " AND state<>'draft' AND ends_at<=" + n(w.now) + ";");
                CHECK(r.deals == live && (live > 0) == (r.state == "active" || r.state == "signed"), which + "agreements " + r.state);
                CHECK((live > 0) == (r.countries > 0) || r.state == "ended", which + "countries");
                if (live > 0)
                {
                    CHECK(!r.holders.empty() && r.until_at.has_value() && *r.until_at == scalar(c, "SELECT min(ends_at) FROM " + table + runs + ";"), which + "until the first of them ends");
                }
                if (live == 0 && over > 0) CHECK((r.state == "ended" || r.state == "talks" || r.state == "offer") && !r.holders.empty() && *r.until_at <= w.now, which + "over");
                states.insert(r.state);
                running += live;
                active += r.state == "active" ? 1 : 0;
                waiting += r.offers;
                sum += r.earned_minor;
            }
            CHECK(waiting == offers[f.movie_id], f.title + ": offers that wait");
        }
        CHECK(active > 0 && states.count("free") == 1U && sum > 0, "sold and free rights");
        std::int64_t kinds = 0, years = 0;
        for (const std::int64_t k : s.sum.earned_minor) kinds += k;
        for (const auto& y : s.sum.years) years += y.second;
        CHECK(kinds == sum && years == sum && s.sum.running == running, "the sums are the sums of the films");
        CHECK(s.sum.year_minor <= sum && (s.sum.years.empty() || s.sum.years.back().first <= 2029), "this year is a part of it");
        const std::string id = n(w.player);
        CHECK(s.sum.coming_minor == scalar(c, "SELECT (SELECT COALESCE(sum(k.amount_minor),0) FROM license_payment k JOIN rights_grant g ON g.id=k.grant_id WHERE k.state='scheduled' AND g.grantor_id=" + id +
                                                  ")+(SELECT COALESCE(sum(k.amount_minor),0) FROM ancillary_payment k JOIN ancillary_grant g ON g.id=k.grant_id WHERE k.state='scheduled' AND g.grantor_id=" + id + ");"), "agreed and not paid yet");
        // Every licence of one film runs out: it is free again, and the report says who had it.
        const std::int64_t film = scalar(c, "SELECT movie_id FROM rights_grant WHERE grantor_id=" + id + " AND state IN('signed','streaming') ORDER BY id LIMIT 1;");
        const std::int64_t gone = scalar(c, "SELECT count(*) FROM rights_grant WHERE state IN('signed','streaming') AND movie_id=" + n(film) + ";");
        const std::int64_t last = scalar(c, "SELECT max(ends_at) FROM rights_grant WHERE state<>'draft' AND movie_id=" + n(film) + ";");
        CHECK(film > 0 && gone > 0 && c.execute(("UPDATE rights_grant SET state='streaming' WHERE state='signed' AND movie_id=" + n(film) + ";").c_str()) &&
              c.execute(("UPDATE rights_grant SET state='expired' WHERE state='streaming' AND movie_id=" + n(film) + ";").c_str()), "a film that streams: " + c.last_error());
        CHECK(ac::my_studio(c, w.player, w.now, s, &e), e);
        for (const ac::RightsFilm& f : s.rights)
        {
            if (f.movie_id != film) continue;
            const ac::FilmRight& r = f.rights[0];
            CHECK((r.state == "ended" || r.state == "talks" || r.state == "offer") && r.deals == 0 && r.until_at == last && !r.holders.empty(), f.title + " streams no more: " + r.state);
        }
        CHECK(s.sum.running == running - gone, "fewer agreements run");
        return true;
    }

    bool ms006_only_looks(std::string& why)
    {
        ac::CareerService svc(fresh_dir("new"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Indie), why));
        const std::int64_t player = state_of(svc).player_company_id, now = state_of(svc).current_minute;
        const std::uint64_t before = fingerprint_of(svc);
        ac::MyStudio s;
        std::string e;
        CHECK(ac::my_studio(svc.writer(), player, now, s, &e), e);
        CHECK(s.films.empty() && s.rights.empty() && s.sum.running == 0 && s.sum.years.empty() && !s.currency.empty(), "a studio of today has made nothing yet");
        const std::int64_t countries = scalar(svc.writer(), "SELECT count(*) FROM market;");
        for (const ac::StudioGoal& g : s.goals)
        {
            CHECK(g.reached() == 0 && (g.value == 0 || g.code == "reputation"), g.code + " begins at nothing");
            if (g.code == "countries") CHECK(!g.levels.empty() && g.levels.back().target <= countries, "no goal asks for more countries than there are (" + n(countries) + ")");
        }
        const std::vector<Fields> board = rows_of(svc.writer(), ask("studio_board", player), why);
        CHECK(why.empty() && board.size() == 1U && board[0].at("films").i == 0 && board[0].at("reputation_place").i >= 1, "it stands in the table");
        for (const char* place : {"total_place", "year_place", "tickets_place", "films_place", "best_place", "prizes_place"}) CHECK(board[0].at(place).none, std::string("nothing made is no ") + place);
        CHECK(board[0].at("score_place").none && board[0].at("best_movie_id").none, "and none by score");
        CHECK(fingerprint_of(svc) == before, "looking changes nothing");
        return true;
    }

    bool ms007_words(std::string& why)
    {
        const std::vector<std::pair<std::int64_t, std::string>> cases{{0, "0"}, {5, "5"}, {999, "999"}, {250'000, "250,000"}, {1'000'000, "1 million"}, {1'500'000, "1.5 million"}, {2'590'000, "2.5 million"},
                                                                     {250'000'000, "250 million"}, {999'999'999, "999.9 million"}, {1'000'000'000, "1 billion"}, {25'000'000'000, "25 billion"}, {1'250'000'000'000, "1,250 billion"}};
        for (const auto& [amount, words] : cases) CHECK(ac::amount_words(amount) == words, n(amount) + " is " + words + ", not " + ac::amount_words(amount));
        return true;
    }

    // ---------------------------------------------------------------- frame

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"MS-001", "the board of all studios: figures of other pages, places, sorts", ms001_board},
        {"MS-002", "what a studio's films sold in each country", ms002_countries},
        {"MS-003", "goals: how far, reached on which day, with which film", ms003_goals},
        {"MS-004", "badges of films, for every studio and one film alone", ms004_badges},
        {"MS-005", "every right of every film: free, sold to whom, until when, for how much", ms005_rights},
        {"MS-006", "a new studio has reached nothing, and looking changes nothing", ms006_only_looks},
        {"MS-007", "large numbers in words", ms007_words},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_mystudio_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && ("," + g_only + ",").find("," + std::string(t.id) + ",") == std::string::npos) continue;
        ++ran;
        std::string why;
        const auto started = std::chrono::steady_clock::now();
        bool ok = false;
        try
        {
            ok = t.fn(why);
        }
        catch (const std::exception& ex)
        {
            why = std::string("exception: ") + ex.what();
        }
        const double ms = elapsed_ms(started);
        if (ok)
        {
            std::printf("[PASS] %s - %s (%.0f ms)\n", t.id, t.name, ms);
        }
        else
        {
            ++failures;
            std::printf("[FAIL] %s - %s: %s\n", t.id, t.name, why.c_str());
        }
        std::fflush(stdout);
    }
    std::printf("\n%d/%d my studio tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
