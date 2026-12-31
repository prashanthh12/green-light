// T7.12 long careers stay quick: how lists find their rows, and what a step of time writes (RP-001 ..).
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (RP-001,RP-004) as argv[2].

#include "../../src/application/career/career_service.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/older_saves.h"
#include "../../third_party/sqlite/sqlite3.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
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

    dc::CareerSetup setup(dc::WorldSize size, dc::CapitalTier capital, std::uint32_t seed = 2026U)
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = "IND";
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

    bool advance_days(ac::CareerService& svc, std::int64_t d, std::string& why)
    {
        return advance_to(svc, state_of(svc).current_minute + d * kDay, why);
    }

    bool has_index(SqliteConnection& c, const std::string& name)
    {
        return scalar(c, "SELECT count(*) FROM sqlite_master WHERE type='index' AND name='" + name + "';") == 1;
    }

    /** A closed career in which the rival with the most films is the player's studio, so that its lists have something in them. */
    bool grown_career(const fs::path& root, int months, std::string& uuid, std::string& why)
    {
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Mvp, dc::CapitalTier::Major, 7U), why));
            uuid = svc.open_uuid();
            REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, months), why));
        }
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
        const std::int64_t busiest = scalar(c, "SELECT p.lead_company_id FROM movie m JOIN project p ON p.id=m.project_id JOIN company co ON co.id=p.lead_company_id AND co.status='active' "
                                              "GROUP BY 1 ORDER BY count(*) DESC,1 LIMIT 1;");
        CHECK(busiest > 0, "somebody made films");
        for (const std::string& sql : {std::string("UPDATE company SET is_player=0 WHERE is_player=1;"), "UPDATE company SET is_player=1 WHERE id=" + n(busiest) + ";",
                                       "UPDATE career SET player_company_id=" + n(busiest) + ";"})
        {
            CHECK(c.execute(sql.c_str()), "take over the busiest studio: " + c.last_error());
        }
        return true;
    }

    struct List
    {
        const char* kind;
        std::vector<const char*> sorts;
        std::vector<const char*> roles = {""};
    };

    /** The lists that grow with a career, with every order a page can put them in. */
    const std::vector<List>& lists()
    {
        static const std::vector<List> kLists = {
            {"companies", {"name", "reputation", "projects"}},
            {"people", {"name", "popularity", "credits"}},
            {"movies", {"released", "title", "admissions", "gross", "score", "total"}},
            {"projects", {"created", "title", "stage"}, {"", "active", "unopened", "finished"}},
            {"coming_films", {"day", "title", "studio", "countries"}, {"", "mine", "rivals"}},
            {"coming_fridays", {"day", "films"}},
            {"industry_projects", {"greenlit", "title", "studio", "stage"}, {"", "undated"}},
            {"releases", {"release", "admissions", "title", "total"}, {"", "mine", "active"}},
            {"library", {"released", "admissions", "score", "title", "total"}, {"", "resting"}},
            {"rereleases", {"release", "admissions"}},
            {"license_films", {"finished", "title", "earned", "views", "offers"}},
            {"rights_films", {"finished", "title", "earned", "offers"}},
            {"rights_deals", {"signed", "starts", "ends", "kind", "title", "units"}, {"", "mine", "live"}},
            {"rights_grants", {"title", "starts", "ends", "views"}},
            {"news", {"published"}, {"", "front", "mine", "official", "reported"}},
            {"franchises", {"name", "films", "total"}},
            {"franchise_films", {"story", "release", "created"}},
            {"franchise_candidates", {"made", "score"}},
            {"award_editions", {"ceremony", "entries"}},
            {"collections", {"total", "admissions", "countries", "opened"}, {"", "mine", "playing", "year"}},
        };
        return kLists;
    }

    pc::PageRequest list_request(const List& l, const char* role, const char* sort, bool ascending, std::int64_t offset, std::int32_t limit)
    {
        pc::PageRequest r;
        r.kind = l.kind;
        r.role = role;
        r.sort = sort;
        r.ascending = ascending;
        r.offset = offset;
        r.limit = limit;
        return r;
    }

    std::string text_of(const pc::QueryRow& row)
    {
        std::string s;
        for (const auto& [name, v] : row) s += name + "=" + (v.kind == pc::QueryValue::Kind::Int ? n(v.i) : v.kind == pc::QueryValue::Kind::Null ? "-" : v.s) + ";";
        return s;
    }

    std::vector<std::string>* g_statements = nullptr;

    int keep_statement(unsigned, void*, void* statement, void*)
    {
        if (g_statements != nullptr) g_statements->push_back(sqlite3_sql(static_cast<sqlite3_stmt*>(statement)));
        return 0;
    }

    /** The parts of a statement's plan that read a table from its first to its last row, without an index. */
    std::string whole_reads(SqliteConnection& c, const std::string& sql, const std::set<std::string>& tables)
    {
        // A plan names a table by its alias, so the aliases are looked up in the text: "commitment m" or "commitment AS m".
        std::string found;
        auto st = c.prepare(("EXPLAIN QUERY PLAN " + sql).c_str());
        bool has_row = false, done = false;
        while (st.step(has_row, done) && has_row)
        {
            const std::string line = st.column_text(3);
            if (line.rfind("SCAN ", 0) != 0 || line.find(" USING ") != std::string::npos) continue;
            const std::string name = line.substr(5, line.find(' ', 5) == std::string::npos ? std::string::npos : line.find(' ', 5) - 5);
            for (const std::string& t : tables)
            {
                if (name == t || sql.find(t + " " + name + " ") != std::string::npos || sql.find(t + " " + name + ")") != std::string::npos) found += t + " in " + sql.substr(0, 160) + "\n";
            }
        }
        return found;
    }

    // =====================================================================
    // RP-001
    // =====================================================================

    bool rp001_older_save(std::string& why)
    {
        const fs::path root = fresh_dir("rp001");
        std::string uuid, e;
        std::uint64_t print = 0;
        const std::vector<std::string> names = {"commitment_open_by_project", "scheduled_event_by_subject", "exhibition_agreement_showing", "news_item_front"};
        {
            ac::CareerService svc(root);
            REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
            uuid = svc.open_uuid();
            REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 4), why));
            for (const std::string& name : names) CHECK(has_index(svc.writer(), name), "a new career has " + name);
            print = fingerprint_of(svc);
        }
        {
            SqliteConnection c;
            CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
            REQUIRE(older_saves::remove_faster_lookups(c, &why));
            CHECK(scalar(c, "PRAGMA user_version;") == 27 && !has_index(c, names[0]), "a file of schema 27");
        }
        std::uint64_t later = 0;
        {
            ac::CareerService svc(root);
            CHECK(svc.open_career(uuid, &e), "open the older save: " + e);
            CHECK(scalar(svc.writer(), "PRAGMA user_version;") == 30, "upgraded to schema 30");
            for (const std::string& name : names) CHECK(has_index(svc.writer(), name), "and has " + name);
            CHECK(older_saves::forget_test_terms(svc.writer()) && fingerprint_of(svc) == print, "in the same world");
            REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 2), why));
            later = fingerprint_of(svc);
        }
        ac::CareerService svc(fresh_dir("rp001_new"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 4), why));
        REQUIRE(advance_to(svc, cal::add_months(state_of(svc).current_minute, 2), why));
        CHECK(fingerprint_of(svc) == later, "which goes on like one that always had them");
        return true;
    }

    // =====================================================================
    // RP-002
    // =====================================================================

    bool rp002_pages(std::string& why)
    {
        const fs::path root = fresh_dir("rp002");
        std::string uuid, e;
        REQUIRE(grown_career(root, 15, uuid, why));
        ac::CareerService svc(root);
        CHECK(svc.open_career(uuid, &e), "open: " + e);
        std::int64_t asked = 0, filled = 0;
        for (const List& l : lists())
        {
            bool any = false;
            for (const char* role : l.roles)
            {
                for (const char* sort : l.sorts)
                {
                    for (const bool ascending : {false, true})
                    {
                        const std::string what = std::string(l.kind) + "/" + role + "/" + sort + (ascending ? " up" : " down");
                        const pc::QueryPage whole = svc.page(list_request(l, role, sort, ascending, 0, 60));
                        CHECK(whole.ok, what + ": " + whole.error);
                        CHECK(static_cast<std::int64_t>(whole.rows.size()) == std::min<std::int64_t>(60, whole.total), what + ": as many rows as it says");
                        std::vector<std::string> together;
                        for (std::int64_t from = 0; from < 60; from += 20)
                        {
                            const pc::QueryPage part = svc.page(list_request(l, role, sort, ascending, from, 20));
                            CHECK(part.ok && part.total == whole.total, what + ": a page further on: " + part.error);
                            for (const pc::QueryRow& row : part.rows) together.push_back(text_of(row));
                        }
                        CHECK(together.size() == whole.rows.size(), what + ": three pages hold what one long page does");
                        for (std::size_t i = 0; i < together.size(); ++i) CHECK(together[i] == text_of(whole.rows[i]), what + ": row " + n(static_cast<std::int64_t>(i)));
                        ++asked;
                        any = any || !whole.rows.empty();
                    }
                }
            }
            if (any) ++filled;
        }
        CHECK(asked > 100 && filled >= 16, "lists with something in them: " + n(filled));
        // A page behind the end is empty, not an error.
        const pc::QueryPage behind = svc.page(list_request(lists()[2], "", "released", false, 100'000, 20));
        CHECK(behind.ok && behind.rows.empty() && behind.total > 0, "a page behind the end");
        return true;
    }

    // =====================================================================
    // RP-003
    // =====================================================================

    bool rp003_no_whole_tables(std::string& why)
    {
        const fs::path root = fresh_dir("rp003");
        std::string uuid, e;
        REQUIRE(grown_career(root, 15, uuid, why));
        SqliteConnection c;
        CHECK(c.open(plat::utf8_from_path(root / plat::path_from_utf8(uuid) / "career.sqlite3")), "open the file");
        // Tables that hold every day, bill, article or event of a career. A page may not read one of them from end to end.
        const std::set<std::string> big = {"commitment", "scheduled_event", "show_day", "release_week", "news_item", "license_payment", "ancillary_payment", "journal_line", "journal_entry",
                                           "exhibition_agreement", "programme_week", "film_result", "audience_snapshot", "talent_offer"};
        const std::int64_t market = scalar(c, "SELECT home_market_id FROM company WHERE id=(SELECT player_company_id FROM career);");
        std::vector<pc::PageRequest> requests;
        for (const List& l : lists())
        {
            for (const char* role : l.roles) requests.push_back(list_request(l, role, "", false, 0, 50));
        }
        for (const auto& [kind, role] : {std::pair<const char*, const char*>{"box_office_formats", "premium"}, {"box_office_chart", ""}, {"circuits", ""}, {"format_networks", ""}})
        {
            pc::PageRequest r;
            r.kind = kind;
            r.role = role;
            r.market_id = market;
            requests.push_back(r);
        }
        std::vector<std::string> statements;
        sqlite3_trace_v2(c.handle(), SQLITE_TRACE_STMT, keep_statement, nullptr);
        g_statements = &statements;
        for (const pc::PageRequest& r : requests)
        {
            const pc::QueryPage page = pc::query_page(c, r);
            if (!page.ok) why = r.kind + ": " + page.error;
        }
        g_statements = nullptr;
        sqlite3_trace_v2(c.handle(), 0, nullptr, nullptr);
        REQUIRE(why.empty());
        CHECK(statements.size() > requests.size() * 2U, "every question was seen");
        std::string found;
        for (const std::string& sql : statements)
        {
            if (sql.rfind("SELECT", 0) == 0) found += whole_reads(c, sql, big);
        }
        CHECK(found.empty(), "a page reads a whole table: " + found);
        // The check itself notices one.
        CHECK(!whole_reads(c, "SELECT count(*) FROM commitment m WHERE m.amount_minor=5;", big).empty(), "the check works");
        return true;
    }

    // =====================================================================
    // RP-004
    // =====================================================================

    int g_commits = 0;
    bool g_refuse = false;

    int on_commit(void*)
    {
        ++g_commits;
        return g_refuse ? 1 : 0;
    }

    bool rp004_one_commit(std::string& why)
    {
        ac::CareerService svc(fresh_dir("rp004"));
        REQUIRE(create(svc, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        REQUIRE(advance_to(svc, state_of(svc).current_minute + 5 * kDay, why));
        SqliteConnection& c = svc.writer();
        const auto records = [&] { return scalar(c, "SELECT count(*) FROM processed_command;"); };
        const auto go = [&](const std::string& id, std::int64_t to) {
            ac::CareerCommand cmd;
            cmd.command_id = id;
            cmd.kind = ac::CommandKind::AdvanceTo;
            cmd.target_minute = to;
            return svc.execute(cmd);
        };
        sqlite3_commit_hook(c.handle(), on_commit, nullptr);
        const std::int64_t day = state_of(svc).current_minute;
        std::int64_t before = records();
        g_commits = 0;
        ac::CommandResult r = go("one-day", day + kDay);
        CHECK(r.ok && r.current_minute == day + kDay && records() == before + 1, "a day passes and is recorded: " + r.error);
        CHECK(g_commits == 1, "in one commit, not " + n(g_commits));
        const ac::CommandResult again = go("one-day", day + kDay);
        CHECK(again.duplicate && again.result_json == r.result_json && again.revision == r.revision, "the record tells the same as the answer");
        g_commits = 0;
        r = go("no-time", day + kDay);
        CHECK(r.ok && r.events_processed == 0 && records() == before + 2 && g_commits == 1, "an advance to now is recorded as well");

        // The disk refuses the only commit: neither the day nor its record stays, and the same order can be given again.
        const std::uint64_t print = fingerprint_of(svc);
        const std::int64_t revision = state_of(svc).revision;
        before = records();
        g_refuse = true;
        r = go("refused", day + 2 * kDay);
        g_refuse = false;
        CHECK(!r.ok && r.status == "failed", "a refused commit is a failure");
        CHECK(fingerprint_of(svc) == print && state_of(svc).revision == revision && records() == before, "nothing of the day is left");
        r = go("refused", day + 2 * kDay);
        CHECK(r.ok && !r.duplicate && r.current_minute == day + 2 * kDay, "the same order works later: " + r.error);
        sqlite3_commit_hook(c.handle(), nullptr, nullptr);

        // Day by day or all at once, the world is the same.
        REQUIRE(advance_to(svc, day + 30 * kDay, why));
        ac::CareerService other(fresh_dir("rp004_other"));
        REQUIRE(create(other, setup(dc::WorldSize::Tiny, dc::CapitalTier::Major), why));
        while (state_of(other).current_minute < day + 30 * kDay) REQUIRE(advance_to(other, state_of(other).current_minute + kDay, why));
        CHECK(fingerprint_of(other) == fingerprint_of(svc), "the same world after a month of single days");
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"RP-001", "a schema 27 save gets the new lookups and stays the same world", rp001_older_save},
        {"RP-002", "a list shows the same rows page by page as in one piece", rp002_pages},
        {"RP-003", "no list reads a table that grows with every year from end to end", rp003_no_whole_tables},
        {"RP-004", "a step of time and its record are one commit", rp004_one_commit},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_speed_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && ("," + g_only + ",").find(std::string(",") + t.id + ",") == std::string::npos) continue;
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
    std::printf("\n%d/%d release performance tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
