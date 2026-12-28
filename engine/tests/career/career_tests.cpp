// T2 career, living world, calendar and persistence tests (CR-001 .. CR-031).
//
// Standalone harness in the project's test style: every case prints
// [PASS] or [FAIL] with its id, and the exit code is the number of failures.

#include "../../src/application/career/career_calendar.h"
#include "../../src/application/career/career_runtime.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/career_world_builder.h"
#include "../../src/application/career/exchange_rates.h"
#include "../../src/application/career/studio_operations.h"
#include "../../src/application/career/world_data_pack.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/hash/fnv1a.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_ledger.h"
#include "../../src/persistence/career/career_queries.h"
#include "../../src/persistence/career/career_repository.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../../src/persistence/sqlite/wal_checkpointer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <tuple>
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

    std::string u8(const fs::path& p) { return plat::utf8_from_path(p); }

    // Golden world-state fingerprints for MVP / IND / seed 2026 / start 2026.
    // Android ARM64 must print the same values (T2 exit gate).
    constexpr std::uint64_t kGoldenMvpCreated = 0x099ca934eadb1dcaULL; // everybody is a woman or a man and at home in some genres (ADR 0036)
    constexpr std::uint64_t kGoldenMvpOneYear = 0x844e9f9a7b563b3eULL; // and works a little better there; parts are written for women and for men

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

    dc::CareerSetup tiny_setup(std::uint32_t seed = 2026U)
    {
        dc::CareerSetup s;
        s.studio_name = "Lantern Hall Pictures";
        s.founder_name = "Avel Moreno";
        s.home_market_code = "IND";
        s.capital_tier = dc::CapitalTier::Established;
        s.start_year = 2026;
        s.seed = seed;
        s.world_size = dc::WorldSize::Tiny;
        return s;
    }

    dc::CareerSetup mvp_setup()
    {
        dc::CareerSetup s = tiny_setup(2026U);
        s.world_size = dc::WorldSize::Mvp;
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

    std::int64_t start_2026() { return cal::minute_from_date(cal::CivilDate{2026, 1U, 1U}); }
    std::int64_t day_of(std::int64_t days) { return start_2026() + days * kDay; }

    ac::CareerCommand advance_cmd(const std::string& id, std::int64_t target, bool stop_on_inbox = false)
    {
        ac::CareerCommand c;
        c.command_id = id;
        c.kind = ac::CommandKind::AdvanceTo;
        c.target_minute = target;
        c.stop_on_inbox = stop_on_inbox;
        return c;
    }

    std::string n(std::int64_t v) { return std::to_string(v); }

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

    std::uint64_t fingerprint_of(ac::CareerService& svc)
    {
        std::uint64_t f = 0ULL;
        std::string e;
        if (!svc.fingerprint(f, &e)) return 0ULL;
        return f;
    }

    pc::CareerState state_of(ac::CareerService& svc)
    {
        pc::CareerState s;
        svc.read_state(s, nullptr);
        return s;
    }

    /** Schedules an event exactly as a handler would, in its own transaction. */
    bool schedule_test_event(SqliteConnection& conn, std::int64_t due, std::int32_t priority, const std::string& kind,
                             std::string& why)
    {
        if (!conn.execute("BEGIN IMMEDIATE;")) return (why = conn.last_error(), false);
        pc::CareerState st;
        std::string e;
        if (!pc::read_career_state(conn, st, &e) ||
            !pc::schedule_event(conn, st, st.current_minute, due, priority, kind, std::nullopt, "{}", nullptr, &e) ||
            !pc::write_career_progress(conn, st, &e))
        {
            conn.execute("ROLLBACK;");
            why = "schedule_test_event: " + e;
            return false;
        }
        if (!conn.execute("COMMIT;")) return (why = conn.last_error(), false);
        return true;
    }

    const pc::QueryValue* field(const pc::QueryRow& row, const std::string& name)
    {
        for (const auto& kv : row)
        {
            if (kv.first == name) return &kv.second;
        }
        return nullptr;
    }

    std::int64_t int_field(const pc::QueryRow& row, const std::string& name)
    {
        const pc::QueryValue* v = field(row, name);
        return v == nullptr ? -1 : v->i;
    }

    bool create_career(ac::CareerService& svc, const dc::CareerSetup& setup, std::string& uuid, std::string& why)
    {
        std::string e;
        if (!svc.create_career(setup, uuid, &e))
        {
            why = "create_career failed: " + e;
            return false;
        }
        return true;
    }

    bool write_bytes(const fs::path& p, const std::string& bytes)
    {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(out);
    }

    std::string read_bytes(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    std::size_t count_entries(const fs::path& dir)
    {
        std::size_t n = 0U;
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) ++n;
        return n;
    }

    double elapsed_ms(std::chrono::steady_clock::time_point since)
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
    }

    // ------------------------------------------------------------------ schema

    bool cr001_migrations_apply(std::string& why)
    {
        const auto& migrations = pc::career_migrations();
        CHECK(migrations.size() == 28U, "twenty-eight reviewed migrations embedded");
        for (std::size_t i = 0; i < migrations.size(); ++i)
        {
            CHECK(migrations[i].version == static_cast<int>(i) + 1, "contiguous versions");
            CHECK(core::hash::to_hex64(core::hash::fnv1a64(migrations[i].sql)) == migrations[i].checksum,
                  "embedded SQL matches its recorded checksum");
        }
        SqliteConnection c;
        CHECK(c.open(":memory:"), "open memory db");
        pc::MigrationReport report;
        std::string e;
        CHECK(pc::migrate_career_database(c, migrations, std::string(), &report, &e), "migrate: " + e);
        CHECK(report.from_version == 0 && report.to_version == 28, "report versions");
        CHECK((report.applied == std::vector<int>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28}), "all applied");
        int v = 0;
        CHECK(pc::read_user_version(c, v, &e) && v == pc::latest_career_schema_version(), "user_version is latest");
        CHECK(scalar(c, "SELECT count(*) FROM migration_history;") == 28, "history rows");
        for (const auto& m : migrations)
        {
            const std::string got = text_scalar(c, "SELECT checksum FROM migration_history WHERE version=" + std::to_string(m.version) + ";");
            CHECK(got == m.checksum, "history checksum recorded");
        }
        CHECK(scalar(c, "SELECT count(*) FROM pragma_foreign_key_check;") == 0, "no FK violations");
        CHECK(scalar(c, "SELECT count(*) FROM sqlite_master WHERE type='table' AND name IN ('career','scheduled_event','journal_line','movie','historical_release');") == 5,
              "core tables exist");
        return true;
    }

    bool cr002_reopen_and_tamper(std::string& why)
    {
        const fs::path dir = fresh_dir("cr002");
        const std::string path = u8(dir / "c.sqlite3");
        std::string e;
        {
            SqliteConnection c;
            CHECK(c.open(path), "open");
            CHECK(pc::migrate_career_database(c, pc::career_migrations(), std::string(), nullptr, &e), "first migrate: " + e);
        }
        {
            SqliteConnection c;
            CHECK(c.open(path), "reopen");
            pc::MigrationReport report;
            CHECK(pc::migrate_career_database(c, pc::career_migrations(), u8(dir / "b.sqlite3"), &report, &e), "reopen migrate: " + e);
            CHECK(report.applied.empty(), "nothing re-applied");
            CHECK(report.from_version == 28 && report.to_version == 28, "version stable");
            CHECK(!fs::exists(dir / "b.sqlite3"), "no backup when nothing to apply");
            CHECK(c.execute("UPDATE migration_history SET checksum='0000000000000000' WHERE version=2;"), "tamper");
        }
        {
            SqliteConnection c;
            CHECK(c.open(path), "reopen tampered");
            CHECK(!pc::migrate_career_database(c, pc::career_migrations(), std::string(), nullptr, &e), "tampered history rejected");
            CHECK(e.find("checksum") != std::string::npos, "error names checksum: " + e);
            int v = 0;
            CHECK(!pc::verify_migration_history(c, pc::career_migrations(), v, &e), "verify rejects tamper");
        }
        return true;
    }

    bool cr003_newer_version_rejected(std::string& why)
    {
        SqliteConnection c;
        CHECK(c.open(":memory:"), "open");
        std::string e;
        CHECK(pc::migrate_career_database(c, pc::career_migrations(), std::string(), nullptr, &e), "migrate: " + e);
        CHECK(c.execute("INSERT INTO migration_history(version,name,checksum,applied_at_utc) VALUES(29,'future','ffffffffffffffff','2099-01-01T00:00:00Z');"),
              "insert future history");
        CHECK(c.execute("PRAGMA user_version=29;"), "bump version");
        CHECK(!pc::migrate_career_database(c, pc::career_migrations(), std::string(), nullptr, &e), "newer schema rejected");
        CHECK(e.find("newer") != std::string::npos, "error says newer: " + e);
        int v = 0;
        CHECK(pc::read_user_version(c, v, &e) && v == 29, "file untouched");

        SqliteConnection d;
        CHECK(d.open(":memory:"), "open unversioned");
        CHECK(d.execute("CREATE TABLE stranger(x INTEGER);"), "foreign table");
        CHECK(!pc::migrate_career_database(d, pc::career_migrations(), std::string(), nullptr, &e), "non-empty unversioned db rejected");
        return true;
    }

    bool cr004_failed_migration_rolls_back(std::string& why)
    {
        const fs::path dir = fresh_dir("cr004");
        const std::string path = u8(dir / "c.sqlite3");
        const std::string backup = u8(dir / "pre_migration.sqlite3");
        std::string e;
        std::vector<pc::Migration> migrations = pc::career_migrations();
        {
            SqliteConnection c;
            CHECK(c.open(path), "open");
            CHECK(pc::migrate_career_database(c, migrations, std::string(), nullptr, &e), "base migrate: " + e);
            CHECK(c.execute("INSERT INTO currency(code,name,symbol,minor_scale) VALUES('QZZ','Test Mark','T',2);"), "seed row");
        }
        pc::Migration broken;
        broken.version = 29;
        broken.name = "broken_test";
        broken.sql = "CREATE TABLE half_done(id INTEGER PRIMARY KEY);\nINSERT INTO no_such_table VALUES(1);\n";
        broken.checksum = core::hash::to_hex64(core::hash::fnv1a64(broken.sql));
        migrations.push_back(broken);
        {
            SqliteConnection c;
            CHECK(c.open(path), "reopen");
            pc::MigrationReport report;
            CHECK(!pc::migrate_career_database(c, migrations, backup, &report, &e), "broken migration fails");
            CHECK(e.find("no_such_table") != std::string::npos, "and the reason is named: " + e);
            int v = 0;
            CHECK(pc::read_user_version(c, v, &e) && v == 28, "user_version rolled back to 28");
            CHECK(scalar(c, "SELECT count(*) FROM sqlite_master WHERE name='half_done';") == 0, "partial DDL rolled back");
            CHECK(scalar(c, "SELECT count(*) FROM migration_history;") == 28, "history unchanged");
            CHECK(scalar(c, "SELECT count(*) FROM currency WHERE code='QZZ';") == 1, "existing data intact");
            CHECK(text_scalar(c, "PRAGMA integrity_check;") == "ok", "database intact");
        }
        CHECK(fs::exists(plat::path_from_utf8(backup)), "pre-migration backup written");
        SqliteConnection b;
        CHECK(b.open(backup, false), "open backup");
        CHECK(scalar(b, "SELECT count(*) FROM currency WHERE code='QZZ';") == 1, "backup holds pre-migration data");
        return true;
    }

    // ------------------------------------------------------------ calendar/setup

    bool cr005_civil_calendar(std::string& why)
    {
        const std::int64_t first = cal::epoch_day_from_date(cal::CivilDate{1900, 1U, 1U});
        const std::int64_t last = cal::epoch_day_from_date(cal::CivilDate{2400, 12U, 31U});
        CHECK(first == 0, "epoch is 1900-01-01");
        cal::CivilDate prev = cal::date_from_epoch_day(first);
        for (std::int64_t d = first + 1; d <= last; ++d)
        {
            const cal::CivilDate cur = cal::date_from_epoch_day(d);
            if (cal::epoch_day_from_date(cur) != d || !cal::is_valid_date(cur))
            {
                why = "round trip failed at day " + std::to_string(d);
                return false;
            }
            const bool next_day = (cur.year == prev.year && cur.month == prev.month && cur.day == prev.day + 1U) ||
                                  (cur.day == 1U && ((cur.month == prev.month + 1U && cur.year == prev.year) ||
                                                     (cur.month == 1U && prev.month == 12U && cur.year == prev.year + 1)));
            if (!next_day)
            {
                why = "dates not consecutive at " + cal::format_date(cur);
                return false;
            }
            prev = cur;
        }
        CHECK(cal::is_leap_year(2000) && cal::is_leap_year(2024) && !cal::is_leap_year(1900) && !cal::is_leap_year(2100), "leap rules");
        CHECK(!cal::is_valid_date(cal::CivilDate{2023, 2U, 29U}) && cal::is_valid_date(cal::CivilDate{2024, 2U, 29U}), "Feb 29");
        CHECK(cal::weekday_from_minute(0) == 0U, "1900-01-01 is Monday");
        CHECK(cal::weekday_from_minute(cal::minute_from_date(cal::CivilDate{2000, 2U, 29U})) == 1U, "2000-02-29 is Tuesday");
        CHECK(cal::weekday_from_minute(cal::minute_from_date(cal::CivilDate{2026, 12U, 14U}, 23U, 59U)) == 0U, "2026-12-14 is Monday");
        const std::int64_t jan31 = cal::minute_from_date(cal::CivilDate{2024, 1U, 31U}, 9U, 30U);
        CHECK(cal::format_minute(cal::add_months(jan31, 1)) == "2024-02-29 09:30", "add_months clamps to month end");
        CHECK(cal::format_minute(cal::start_of_next_month(cal::minute_from_date(cal::CivilDate{2024, 12U, 15U}, 8U))) == "2025-01-01 00:00",
              "next month crosses year");
        CHECK(cal::format_minute(cal::start_of_next_year(cal::minute_from_date(cal::CivilDate{2026, 1U, 1U}))) == "2027-01-01 00:00",
              "next year from Jan 1");
        CHECK(cal::completed_years_between(cal::minute_from_date(cal::CivilDate{2000, 2U, 29U}),
                                           cal::minute_from_date(cal::CivilDate{2026, 2U, 28U})) == 25,
              "age before leap birthday");
        CHECK(cal::completed_years_between(cal::minute_from_date(cal::CivilDate{2000, 2U, 29U}),
                                           cal::minute_from_date(cal::CivilDate{2026, 3U, 1U})) == 26,
              "age after leap birthday");
        CHECK(cal::start_of_day(cal::minute_from_date(cal::CivilDate{2026, 5U, 5U}, 17U, 3U)) ==
                  cal::minute_from_date(cal::CivilDate{2026, 5U, 5U}),
              "start of day");
        return true;
    }

    bool cr006_setup_validation(std::string& why)
    {
        std::string e;
        CHECK(ac::validate_career_setup(tiny_setup(), &e), "default setup valid: " + e);
        auto rejects = [&](dc::CareerSetup s) { return !ac::validate_career_setup(s, &e); };
        dc::CareerSetup s = tiny_setup();
        s.studio_name = "";
        CHECK(rejects(s), "empty studio name");
        s = tiny_setup();
        s.studio_name = std::string(49U, 'x');
        CHECK(rejects(s), "studio name over 48");
        s = tiny_setup();
        s.studio_name = " Padded";
        CHECK(rejects(s), "leading space");
        s = tiny_setup();
        s.founder_name = "Bad\nName";
        CHECK(rejects(s), "control character");
        s = tiny_setup();
        s.home_market_code = "XXX";
        CHECK(rejects(s), "unknown market");
        s = tiny_setup();
        s.start_year = 1969;
        CHECK(rejects(s), "start year too early");
        s = tiny_setup();
        s.start_year = 2061;
        CHECK(rejects(s), "start year too late");
        s = tiny_setup();
        s.capital_tier = dc::CapitalTier::Custom;
        s.custom_capital_tickets_worth = dc::kMinCustomTicketsWorth - 1;
        CHECK(rejects(s), "custom capital below range");
        s.custom_capital_tickets_worth = dc::kMaxCustomTicketsWorth + 1;
        CHECK(rejects(s), "custom capital above range");
        s.custom_capital_tickets_worth = dc::kMinCustomTicketsWorth;
        CHECK(ac::validate_career_setup(s, &e), "custom capital at minimum accepted");
        s = tiny_setup();
        s.difficulty = "hard";
        CHECK(rejects(s), "unapproved difficulty");

        const auto choices = ac::list_home_market_choices(2026);
        CHECK(choices.size() == 19U, "nineteen curated home markets");
        for (const auto& c : choices)
        {
            CHECK(c.currency_code.size() == 3U && !c.continent.empty() && !c.currency_symbol.empty(), "continent and currency of " + c.code);
            CHECK(c.capital_presets.size() == 3U, "three capital presets");
            for (const auto& p : c.capital_presets)
            {
                CHECK(p.amount_minor == p.tickets_worth * c.avg_ticket_price_minor, "capital = tickets worth x ticket price");
            }
        }
        return true;
    }

    // ------------------------------------------------------------------- world

    bool cr007_seed_determinism(std::string& why)
    {
        const fs::path root = fresh_dir("cr007");
        std::uint64_t a = 0ULL;
        std::uint64_t b = 0ULL;
        std::uint64_t c = 0ULL;
        std::string ua;
        std::string ub;
        {
            ac::CareerService svc(root);
            if (!create_career(svc, tiny_setup(77U), ua, why)) return false;
            a = fingerprint_of(svc);
        }
        {
            ac::CareerService svc(root);
            if (!create_career(svc, tiny_setup(77U), ub, why)) return false;
            b = fingerprint_of(svc);
        }
        {
            ac::CareerService svc(root);
            std::string uc;
            if (!create_career(svc, tiny_setup(78U), uc, why)) return false;
            c = fingerprint_of(svc);
        }
        CHECK(ua != ub, "distinct career identities");
        CHECK(a != 0ULL && a == b, "same seed, same world");
        CHECK(a != c, "different seed, different world");

        const ac::WorldBuildResult w1 = ac::build_career_world(tiny_setup(77U));
        const ac::WorldBuildResult w2 = ac::build_career_world(tiny_setup(77U));
        CHECK(w1.ok && w2.ok, "builds succeed");
        CHECK(w1.world.people.size() == w2.world.people.size() && w1.world.movies.size() == w2.world.movies.size(), "same sizes");
        for (std::size_t i = 0; i < w1.world.movies.size(); ++i)
        {
            CHECK(w1.world.movies[i].title == w2.world.movies[i].title && w1.world.movies[i].gross_minor == w2.world.movies[i].gross_minor,
                  "identical movie rows");
        }
        return true;
    }

    bool cr008_world_validation(std::string& why)
    {
        for (const dc::WorldSize size : {dc::WorldSize::Tiny, dc::WorldSize::Mvp})
        {
            dc::CareerSetup s = tiny_setup(2026U);
            s.world_size = size;
            const ac::WorldBuildResult r = ac::build_career_world(s);
            CHECK(r.ok, "build: " + r.error);
            const dc::WorldCounts n = dc::WorldCounts::for_size(size);
            const ac::CareerWorld& w = r.world;
            CHECK(w.markets.size() == n.markets, "market count");
            CHECK(w.movies.size() == n.historical_movies, "historical movie count");
            CHECK(w.people.size() == n.actors + n.directors + n.writers, "people count");
            CHECK(w.companies.size() == 1U + n.npc_studios + n.distributors + n.exhibitors + n.ott_platforms, "company count");
            CHECK(w.popularity.size() == w.people.size() * w.markets.size(), "popularity covers every person x market");
            CHECK(w.player_company_id == 1 && w.companies[0].is_player, "player is company 1");
            CHECK(w.start_minute == start_2026(), "starts 2026-01-01");
            std::string e;
            CHECK(ac::validate_career_world(w, &e), "validates: " + e);
        }

        const ac::WorldBuildResult base = ac::build_career_world(tiny_setup());
        CHECK(base.ok, "base build");
        std::string e;
        ac::CareerWorld bad = base.world;
        bad.movies[0].studio_id = 9999;
        CHECK(!ac::validate_career_world(bad, &e), "dangling studio rejected");
        bad = base.world;
        bad.movies[0].credits[0].person_id = 9999;
        CHECK(!ac::validate_career_world(bad, &e), "dangling credit rejected");
        bad = base.world;
        bad.people[3].id = 77777;
        CHECK(!ac::validate_career_world(bad, &e), "non-contiguous ids rejected");
        bad = base.world;
        bad.movies[0].released_at = bad.start_minute + kDay;
        CHECK(!ac::validate_career_world(bad, &e), "history after career start rejected");
        bad = base.world;
        bad.popularity.pop_back();
        CHECK(!ac::validate_career_world(bad, &e), "missing popularity rejected");
        return true;
    }

    bool cr009_opening_ledger(std::string& why)
    {
        const fs::path root = fresh_dir("cr009");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        SqliteConnection& c = svc.writer();
        const std::int64_t companies = scalar(c, "SELECT count(*) FROM company;");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry;") == companies, "one opening entry per company");
        CHECK(scalar(c, "SELECT count(*) FROM journal_entry WHERE state<>'posted';") == 0, "all entries posted");
        CHECK(scalar(c, "SELECT count(*) FROM (SELECT entry_id FROM journal_line GROUP BY entry_id HAVING sum(debit_minor)<>sum(credit_minor));") == 0,
              "every entry balances");
        CHECK(scalar(c, "SELECT sum(debit_minor)-sum(credit_minor) FROM journal_line;") == 0, "ledger balances overall");

        std::int64_t cash = 0;
        std::string e;
        CHECK(pc::read_company_cash(c, 1, cash, &e), "player cash: " + e);
        std::int64_t expected = -1;
        for (const auto& choice : ac::list_home_market_choices(2026))
        {
            if (choice.code != "IND") continue;
            for (const auto& p : choice.capital_presets)
            {
                if (p.tier == dc::CapitalTier::Established) expected = p.amount_minor;
            }
        }
        CHECK(cash > 0 && cash == expected, "player opening cash equals the Established preset");

        CHECK(!c.execute("UPDATE journal_line SET debit_minor=debit_minor+1 WHERE entry_id=1 AND line_no=1;"), "posted line immutable");
        CHECK(!c.execute("DELETE FROM journal_line WHERE entry_id=1;"), "posted lines undeletable");
        CHECK(!c.execute("UPDATE journal_entry SET memo='edited' WHERE id=1;"), "posted entry immutable");
        CHECK(!c.execute("DELETE FROM journal_entry WHERE id=1;"), "posted entry undeletable");
        CHECK(scalar(c, "SELECT sum(debit_minor)-sum(credit_minor) FROM journal_line;") == 0, "still balanced");
        return true;
    }

    bool cr029_real_places(std::string& why)
    {
        // Country, continent, currency and its decimals, language, as the standards have them.
        const std::vector<std::string> expected = {
            "IND India|Asia|INR 2|hin", "USA United States|North America|USD 2|eng", "JPN Japan|Asia|JPY 0|jpn",
            "DEU Germany|Europe|EUR 2|deu", "BRA Brazil|South America|BRL 2|por", "NGA Nigeria|Africa|NGN 2|eng",
            "AUS Australia|Oceania|AUD 2|eng", "CHN China|Asia|CNY 2|zho", "KOR South Korea|Asia|KRW 0|kor",
            "GBR United Kingdom|Europe|GBP 2|eng", "MEX Mexico|North America|MXN 2|spa", "EGY Egypt|Africa|EGP 2|ara",
            "FRA France|Europe|EUR 2|fra", "ITA Italy|Europe|EUR 2|ita", "ESP Spain|Europe|EUR 2|spa",
            "RUS Russia|Europe|RUB 2|rus", "IDN Indonesia|Asia|IDR 0|ind", "TUR Turkey|Asia|TRY 2|tur", "CAN Canada|North America|CAD 2|eng"};
        const auto& templates = ac::curated_market_templates();
        CHECK(templates.size() == expected.size(), "nineteen countries");
        std::set<std::string> continents;
        for (std::size_t i = 0; i < templates.size(); ++i)
        {
            const auto& t = templates[i];
            const std::string row = std::string(t.code) + " " + t.name + "|" + t.continent + "|" + t.currency_code + " " + std::to_string(t.minor_scale) + "|" + t.language_code;
            CHECK(row == expected[i], "country " + row);
            CHECK(ac::find_market_template(t.code) == &t && t.name_style < ac::kNameStyleCount && ac::name_style_of(t.code, 1) == t.name_style && t.screens > 300, "lookups for " + row);
            continents.insert(t.continent);
        }
        CHECK(continents.size() == 6U, "every inhabited continent");
        CHECK(ac::find_market_template("VRD") == nullptr, "invented countries belong to older careers only");
        CHECK(ac::in_sentence("United States") == "the United States" && ac::in_sentence("India") == "India", "articles");

        const auto choices = ac::list_home_market_choices(2026);
        CHECK(choices.size() == templates.size() && choices.front().code == "IND" && choices.front().continent == "Asia", "home countries");

        // The largest world holds all of them; languages and currencies that countries share appear once.
        dc::CareerSetup medium = tiny_setup();
        medium.world_size = dc::WorldSize::Medium;
        const ac::WorldBuildResult big = ac::build_career_world(medium);
        CHECK(big.error.empty() && big.world.markets.size() == templates.size(), "medium world: " + big.error);
        CHECK(big.world.languages.size() == 14U && big.world.currencies.size() == 16U, "languages and currencies of the medium world");
        // A player's home is always there: in a world with five countries it takes the last place.
        for (const auto& t : templates)
        {
            dc::CareerSetup home = tiny_setup();
            home.home_market_code = t.code;
            const ac::WorldBuildResult r = ac::build_career_world(home);
            std::string why;
            CHECK(r.error.empty() && r.world.markets.size() == 5U && ac::validate_career_world(r.world, &why), std::string("at home in ") + t.name + ": " + r.error + why);
            const auto& mine = r.world.markets[static_cast<std::size_t>(r.world.player_market_id - 1)];
            CHECK(mine.code == t.code && mine.name_style == t.name_style && r.world.markets.front().code == "IND", "the home of the player");
        }
        medium.home_market_code = "PRT";
        CHECK(!ac::build_career_world(medium).error.empty(), "a home country is one of the list");

        // Companies stay invented, whatever the word lists could spell.
        core::random::RandomEngine rng(77U);
        for (int i = 0; i < 60'000; ++i)
        {
            const std::string name = ac::make_company_name(rng, static_cast<ac::CompanyKind>(i % 7), static_cast<std::uint32_t>(i) % ac::kNameStyleCount);
            for (const char* real : {"Pinewood", "Goldcrest", "Sunrise", "Riverside", "Brightlight", "Starlight", "Moonlight", "Northlight", "Stargate"})
            {
                CHECK(name.rfind(real, 0U) != 0U, "a real company: " + name);
            }
            CHECK(name != "StarPlus" && name != "StarPlay" && name != "RedPlay", "a real platform: " + name);
        }

        // The read model knows the continent; a career with an invented country simply has none.
        ac::CareerService svc(fresh_dir("cr029"));
        std::string uuid, e;
        CHECK(svc.create_career(tiny_setup(), uuid, &e), "create: " + e);
        SqliteConnection& c = svc.writer();
        CHECK(c.execute("UPDATE market SET code='SLV',name='Solvante' WHERE code='BRA';"), "one invented country");
        pc::PageRequest q;
        q.kind = "markets";
        q.limit = 50;
        q.sort = "continent";
        const pc::QueryPage page = svc.page(q);
        CHECK(page.ok && page.rows.size() == 5U, "markets: " + page.error);
        std::string seen;
        for (const pc::QueryRow& row : page.rows)
        {
            for (const auto& [column, value] : row)
            {
                if (column == "name") seen += value.s + ":";
                if (column == "continent") seen += value.s + ";";
            }
        }
        CHECK(seen == "Solvante:;India:Asia;Japan:Asia;Germany:Europe;United States:North America;", "continents, sorted: " + seen);

        // A career made with the invented countries keeps them, reopens and plays on.
        CHECK(c.execute("UPDATE market SET code=CASE code WHEN 'IND' THEN 'VRD' WHEN 'USA' THEN 'NVT' WHEN 'JPN' THEN 'TNK' WHEN 'DEU' THEN 'VLM' ELSE code END;"), "an older career: " + c.last_error());
        svc.close_career();
        CHECK(svc.open_career(uuid, &e), "reopen: " + e);
        const ac::CommandResult later = svc.execute(advance_cmd("cr029-later", day_of(430)));
        CHECK(later.ok, "fourteen months: " + later.error);
        CHECK(text_scalar(svc.writer(), "SELECT group_concat(code) FROM (SELECT code FROM market ORDER BY id);") == "VRD,NVT,TNK,VLM,SLV", "its countries stay");
        CHECK(text_scalar(svc.writer(), "PRAGMA integrity_check;") == "ok" && scalar(svc.writer(), "SELECT count(*) FROM release_run;") > 0, "films open there");
        return true;
    }

    /** The log is copied into the save on a thread of its own: nothing committed is ever missing, and the log does not grow for ever. */
    bool cr032_log_thread(std::string& why)
    {
        const fs::path dir = fresh_dir("cr032");
        fs::create_directories(dir);
        const fs::path file = dir / "log.sqlite3", log = dir / "log.sqlite3-wal";
        std::error_code ec;
        std::string e;
        SqliteConnection writer;
        CHECK(writer.open(plat::utf8_from_path(file)), writer.last_error());
        CHECK(persistence::sqlite::apply_sqlite_configuration(writer, persistence::sqlite::SqliteDatabaseConfig::career(), nullptr, &e), e);
        CHECK(writer.execute("CREATE TABLE t(id INTEGER PRIMARY KEY,v BLOB NOT NULL);"), writer.last_error());
        persistence::sqlite::WalCheckpointer copier;
        CHECK(copier.start(writer, plat::utf8_from_path(file), &e, 40, 160) && copier.running(), "the thread starts: " + e);
        CHECK(scalar(writer, "PRAGMA wal_autocheckpoint;") == 0, "the writer no longer copies by itself");
        std::uintmax_t largest = 0;
        for (int i = 1; i <= 600; ++i)
        {
            CHECK(writer.execute("INSERT INTO t(v) VALUES(randomblob(20000));"), writer.last_error()); // five pages and more in each commit
            if (i % 3 == 0) CHECK(writer.execute(("UPDATE t SET v=zeroblob(20000) WHERE id=" + n(i / 2) + ";").c_str()), writer.last_error());
            largest = std::max(largest, fs::file_size(log, ec));
            if (i % 150 != 0) continue;
            // The power goes off now, perhaps in the middle of a copy: the files as they are hold every commit so far.
            const fs::path lost = dir / ("lost" + n(i));
            fs::create_directories(lost);
            fs::copy_file(file, lost / "log.sqlite3", ec);
            CHECK(!ec, "copy: " + ec.message());
            fs::copy_file(log, lost / "log.sqlite3-wal", ec);
            CHECK(!ec, "copy: " + ec.message());
            SqliteConnection after;
            CHECK(after.open(plat::utf8_from_path(lost / "log.sqlite3")), after.last_error());
            CHECK(scalar(after, "SELECT count(*) FROM t;") == i && scalar(after, "SELECT max(id) FROM t;") == i, "all " + n(i) + " commits are there");
            CHECK(text_scalar(after, "PRAGMA integrity_check;") == "ok", "and whole");
        }
        CHECK(copier.copies() > 0, "the thread made copies");
        CHECK(largest > 40U * 4096U && largest < 400U * 4200U, "the log starts again: at most " + n(static_cast<std::int64_t>(largest / 1024U)) + " KB");
        copier.stop();
        CHECK(!copier.running(), "the thread ends");
        copier.stop(); // twice does no harm
        CHECK(writer.execute("PRAGMA wal_checkpoint(TRUNCATE);") && fs::file_size(log, ec) == 0U, "the last copy empties the log");
        CHECK(scalar(writer, "SELECT count(*) FROM t;") == 600 && text_scalar(writer, "PRAGMA integrity_check;") == "ok", "nothing is lost");
        writer.close();
        persistence::sqlite::WalCheckpointer none;
        CHECK(!none.start(writer, plat::utf8_from_path(file), &e) && !none.running() && !e.empty(), "without a writer it says so");
        return true;
    }

    bool cr031_connection(std::string& why)
    {
        ac::CareerService svc(fresh_dir("cr031"));
        std::string uuid, e;
        CHECK(svc.create_career(tiny_setup(), uuid, &e), "create: " + e);
        SqliteConnection& c = svc.writer();
        int stable = 0;
        CHECK(sqlite3_db_config(c.handle(), SQLITE_DBCONFIG_ENABLE_QPSG, -1, &stable) == SQLITE_OK && stable == 1, "plans do not depend on the values bound to them");
        CHECK(text_scalar(c, "PRAGMA journal_mode;") == "wal" && scalar(c, "PRAGMA synchronous;") == 2 && scalar(c, "PRAGMA foreign_keys;") == 1, "every commit reaches the disk");
        CHECK(scalar(c, "PRAGMA cache_size;") == -96'000, "room for a living world");
        CHECK(scalar(c, "PRAGMA wal_autocheckpoint;") == 0, "the writer leaves copying its log to a thread of its own (CR-032)");
        const ac::CommandResult moved = svc.execute(advance_cmd("cr031-months", day_of(75)));
        CHECK(moved.ok, "two months: " + moved.error);
        std::int64_t kept = 0, again = 0;
        for (sqlite3_stmt* s = sqlite3_next_stmt(c.handle(), nullptr); s != nullptr; s = sqlite3_next_stmt(c.handle(), s))
        {
            ++kept;
            again += sqlite3_stmt_status(s, SQLITE_STMTSTATUS_REPREPARE, 0);
        }
        CHECK(kept > 100 && again == 0, n(kept) + " statements, prepared again " + n(again) + " times");

        // The table itself refuses to book the same thing twice, and the player is told which.
        pc::LedgerPosting posting;
        posting.company_id = scalar(c, "SELECT player_company_id FROM career;");
        posting.currency_code = text_scalar(c, "SELECT currency_code FROM market WHERE id=(SELECT home_market_id FROM company WHERE id=" + n(posting.company_id) + ");");
        posting.source_key = "cr031:once";
        posting.business_group = "test";
        posting.memo = "Test";
        posting.at_minute = scalar(c, "SELECT current_minute FROM career;");
        posting.lines = {{pc::kAccountCash, 500, 0}, {pc::kAccountEquity, 0, 500}};
        CHECK(pc::post_entry(c, posting, nullptr, &e), "once: " + e);
        const std::string entries = "SELECT count(*) FROM journal_entry;", lines = "SELECT count(*) FROM journal_line;";
        const std::int64_t entries_before = scalar(c, entries), lines_before = scalar(c, lines);
        CHECK(!pc::post_entry(c, posting, nullptr, &e) && e == "Source key cr031:once was already posted.", "twice: " + e);
        CHECK(scalar(c, entries) == entries_before && scalar(c, lines) == lines_before, "nothing of the second one stays");

        // The cache remembers where a text stood, but finds a statement by what it says.
        using persistence::sqlite::SqliteStatement;
        const auto value_of = [](SqliteStatement& s) {
            bool row = false, done = false;
            return s.step(row, done) && row ? s.column_int64(0) : -1;
        };
        SqliteConnection first;
        CHECK(first.open(u8(fresh_dir("cr031_cache") / "a.sqlite3")), "open");
        std::string text = "SELECT 1001;";
        SqliteStatement* one = first.acquire_cached(text.c_str());
        CHECK(one != nullptr && value_of(*one) == 1001, "a statement");
        CHECK(first.acquire_cached(text.c_str()) == nullptr, "one user at a time");
        text[10] = '2'; // the same place, another text
        SqliteStatement* two = first.acquire_cached(text.c_str());
        CHECK(two != nullptr && two != one && value_of(*two) == 1002, "another text at the same address");
        first.release_cached(one);
        first.release_cached(two);
        const std::string elsewhere = "SELECT 1001;";
        SqliteStatement* same = first.acquire_cached(elsewhere.c_str());
        CHECK(same == one && value_of(*same) == 1001 && first.cached_statement_count() == 2, "the same text at another address");
        first.release_cached(same);
        for (int i = 0; i < 3'000; ++i) // more texts than places to remember, all built in the same buffer
        {
            text = "SELECT " + std::to_string(5'000 + i % 1'500) + ";";
            SqliteStatement* s = first.acquire_cached(text.c_str());
            CHECK(s != nullptr && value_of(*s) == 5'000 + i % 1'500, "statement " + std::to_string(i));
            first.release_cached(s);
        }
        CHECK(first.cached_statement_count() == 1'502, "each text once");
        SqliteConnection second = std::move(first);
        SqliteStatement* after = second.acquire_cached(elsewhere.c_str());
        CHECK(after == one && value_of(*after) == 1001 && first.acquire_cached(elsewhere.c_str()) == nullptr, "a moved connection takes its statements along");
        second.release_cached(after);
        second.close();
        CHECK(second.cached_statement_count() == 0 && second.acquire_cached(elsewhere.c_str()) == nullptr, "nothing is left after closing");
        CHECK(second.open(u8(fresh_dir("cr031_again") / "b.sqlite3")), "open again");
        after = second.acquire_cached(elsewhere.c_str());
        CHECK(after != nullptr && value_of(*after) == 1001, "and it works again");
        second.release_cached(after);
        return true;
    }

    bool cr030_exchange_rates(std::string& why)
    {
        // The published rates of 23 December 2026, and tickets priced with them.
        std::map<std::string, ac::MarketMoney> by_code;
        for (const auto& t : ac::curated_market_templates())
        {
            ac::MarketMoney m;
            m.currency = t.currency_code;
            m.unit = t.minor_scale == 0U ? 1 : 100;
            m.ticket_minor = t.avg_ticket_price_minor;
            m.per_dollar_micro = t.per_dollar_micro;
            by_code[t.code] = m;
        }
        const ac::MarketMoney &india = by_code.at("IND"), &usa = by_code.at("USA"), &japan = by_code.at("JPN"), &germany = by_code.at("DEU");
        CHECK(ac::exchange_text(india, usa) == "1 USD = 92.85 INR" && ac::exchange_text(usa, india) == "1 USD = 92.85 INR", "rupee: " + ac::exchange_text(india, usa));
        CHECK(ac::exchange_text(germany, usa) == "1 EUR = 1.0678 USD" && ac::exchange_text(japan, usa) == "1 USD = 161.76 JPY" && ac::exchange_text(japan, india) == "1 INR = 1.7422 JPY",
              "euro and yen: " + ac::exchange_text(germany, usa) + ", " + ac::exchange_text(japan, usa) + ", " + ac::exchange_text(japan, india));
        CHECK(ac::exchange_text(by_code.at("GBR"), usa) == "1 GBP = 1.2762 USD" && ac::exchange_text(by_code.at("BRA"), usa) == "1 USD = 5.65 BRL" &&
                  ac::exchange_text(by_code.at("NGA"), usa) == "1 USD = 1398.09 NGN", "pound, real and naira");
        CHECK(ac::exchange_text(by_code.at("RUS"), usa) == "1 USD = 82.76 RUB" && ac::exchange_text(by_code.at("IDN"), usa) == "1 USD = 18425.65 IDR" && ac::exchange_text(by_code.at("TUR"), usa) == "1 USD = 51.46 TRY" &&
                  ac::exchange_text(by_code.at("CAN"), usa) == "1 USD = 1.4381 CAD", "rouble, rupiah, lira and Canadian dollar");
        for (const char* code : {"FRA", "ITA", "ESP"}) CHECK(by_code.at(code).per_dollar_micro == germany.per_dollar_micro && ac::quote_between(by_code.at(code), germany)(12'345) == 12'345, std::string("the euro of ") + code);
        CHECK(ac::tickets_counted_in(3'000, germany, by_code.at("FRA")) == 4'000, "a German ticket costs more than a French one");
        CHECK(ac::quote_between(usa, india)(100'00) == 928'497 && ac::quote_between(india, usa)(9'284'979) == 100'000, "$100 in rupees, and Rs 92,849.79 in dollars");
        CHECK(ac::quote_between(usa, japan)(100) == 161 && ac::quote_between(japan, usa)(1'000) == 618, "a currency without decimals");
        CHECK(india.ticket_value() == 1'938'615 && usa.ticket_value() == 12'500'000, "an Indian ticket costs $1.94, an American one $12.50");
        CHECK(ac::tickets_counted_in(1'000'000, usa, india) == 6'447'902 && ac::tickets_counted_in(777, india, india) == 777, "a million American tickets are worth 6.4 million Indian ones");
        CHECK(ac::tickets_paid_in(2, usa, india) == 232'124 && ac::tickets_paid_in(2, india, india) == 36'000, "the price of two tickets");
        CHECK(ac::list_home_market_choices(2026).front().per_dollar_micro == 92'849'785 && ac::list_home_market_choices(2026)[1].per_dollar_micro == ac::kOneDollarMicro, "the published rate in 2026");
        const std::int64_t later_rate = ac::list_home_market_choices(2036).front().per_dollar_micro, earlier = ac::list_home_market_choices(1996).front().per_dollar_micro;
        CHECK(later_rate > 117'000'000 && later_rate < 119'000'000 && earlier > 44'000'000 && earlier < 47'000'000, "other years follow inflation: " + n(later_rate) + " " + n(earlier));

        // A new career starts with them and moves them every month by the difference in inflation.
        ac::CareerService svc(fresh_dir("cr030"));
        std::string uuid, e;
        CHECK(svc.create_career(tiny_setup(), uuid, &e), "create: " + e);
        const std::string rupee = "SELECT per_dollar_micro FROM exchange_rate WHERE currency_code='INR' ORDER BY at_minute DESC LIMIT 1;";
        const std::int64_t home_of_rupee = scalar(svc.writer(), "SELECT id FROM market WHERE currency_code='INR';");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM exchange_rate;") == 5 && scalar(svc.writer(), rupee) == 92'849'785, "five rates at the start");
        ac::MoneyByMarket before, after;
        CHECK(ac::load_market_money(svc.writer(), before, &e), e);
        const ac::CommandResult moved = svc.execute(advance_cmd("cr030-year", day_of(370)));
        CHECK(moved.ok, "a year: " + moved.error);
        SqliteConnection& c = svc.writer();
        CHECK(scalar(c, "SELECT count(*) FROM exchange_rate;") == 5 * 13 && scalar(c, "SELECT count(*) FROM exchange_rate WHERE currency_code='USD' AND per_dollar_micro<>1000000;") == 0, "a rate a month");
        CHECK(ac::load_market_money(c, after, &e), e);
        for (const auto& [id, then] : before)
        {
            // Prices and rates move together, so a ticket gains on the dollar only what American tickets do.
            const double gain = static_cast<double>(after.at(id).ticket_value()) / static_cast<double>(then.ticket_value());
            CHECK(gain > 1.015 && gain < 1.05, then.currency + " kept its real price: " + std::to_string(gain));
        }
        CHECK(scalar(c, rupee) > 94'000'000 && scalar(c, rupee) < 96'000'000, "the rupee follows its inflation: " + n(scalar(c, rupee)));
        CHECK(!c.execute("UPDATE exchange_rate SET per_dollar_micro=1;") && !c.execute("DELETE FROM exchange_rate;"), "past rates stay");
        {
            // One event reads them once. Whoever changes them says so, and nothing is remembered after the event.
            ac::MoneyByMarket first, again;
            SqliteConnection other;
            CHECK(c.execute("SAVEPOINT prices;"), c.last_error());
            {
                const ac::PriceMemory memory(c);
                CHECK(ac::PriceMemory::of(c) == &memory && ac::PriceMemory::of(other) == nullptr && ac::load_market_money(c, first, &e), "a memory for this connection: " + e);
                CHECK(c.execute(("INSERT INTO exchange_rate(currency_code,at_minute,per_dollar_micro) VALUES('INR'," + n(day_of(3'000)) + ",99000000);").c_str()), c.last_error());
                CHECK(ac::load_market_money(c, again, &e) && again.at(home_of_rupee).per_dollar_micro == first.at(home_of_rupee).per_dollar_micro, "read once: " + e);
                ac::PriceMemory::forget(c);
                CHECK(ac::load_market_money(c, again, &e) && again.at(home_of_rupee).per_dollar_micro == 99'000'000, "read again after a change: " + e);
            }
            CHECK(ac::PriceMemory::of(c) == nullptr && c.execute("ROLLBACK TO prices;") && c.execute("RELEASE prices;"), "the event is over");
            CHECK(ac::load_market_money(c, again, &e) && again.at(home_of_rupee).per_dollar_micro == first.at(home_of_rupee).per_dollar_micro, "and was taken back: " + e);
        }

        // People from abroad ask for what they could earn at home, if that is more (the studio is Indian).
        const std::int64_t player = scalar(c, "SELECT player_company_id FROM career;"), home = scalar(c, "SELECT home_market_id FROM company WHERE id=" + n(player) + ";");
        const std::int64_t american = scalar(c, "SELECT id FROM company WHERE home_market_id=2 AND is_player=0 ORDER BY id LIMIT 1;");
        CHECK(home == 1 && american > 0, "an Indian and an American company");
        // Small film industries pay less, at home and for people from there (ADR 0023).
        std::map<std::int64_t, std::int64_t> level;
        for (const auto& [id, now] : after)
        {
            level[id] = ac::pay_level_bp(scalar(c, "SELECT population/1000*admissions_per_capita_milli/10000*demand_index FROM market_snapshot WHERE market_id=" + n(id) + " ORDER BY at_minute DESC LIMIT 1;"));
        }
        CHECK(level.at(1) == 10'000 && level.at(2) == 10'000 && level.at(3) < 7'000, "full pay in India and the United States, less in Japan: " + n(level.at(3)));
        std::int64_t seen = 0;
        const std::string directors = " FROM person_profession f JOIN person p ON p.id=f.person_id WHERE f.profession='director' AND p.status='active'";
        for (std::int64_t i = 0; i < scalar(c, "SELECT count(*)" + directors + ";"); ++i)
        {
            const std::int64_t person = scalar(c, "SELECT f.person_id" + directors + " ORDER BY f.person_id LIMIT 1 OFFSET " + n(i) + ";");
            const std::int64_t lives = scalar(c, "SELECT home_market_id FROM person WHERE id=" + n(person) + ";");
            auto ask = [&](std::int64_t company, std::int64_t market)
            {
                std::int64_t pop = 0, fee = 0, fame = 0;
                ac::studio_detail::person_popularity(c, person, market, pop);
                ac::studio_detail::person_popularity(c, person, lives, fame); // what they are worth at home counts too (ADR 0019)
                const std::int64_t tickets = ac::studio_detail::asking_tickets("director", pop, 0, ac::kMoneyScale);
                const std::int64_t at_home = std::max(tickets, ac::studio_detail::asking_tickets("director", fame, 0, ac::kMoneyScale));
                const std::int64_t expected = lives == market ? ac::tickets_paid_in(tickets * level.at(market) / 10'000, after.at(market), after.at(market))
                    : std::max(ac::tickets_paid_in(tickets * level.at(market) / 10'000, after.at(market), after.at(market)), ac::tickets_paid_in(at_home * level.at(lives) / 10'000, after.at(lives), after.at(market)));
                return ac::talent_quote(c, person, company, "director", fee, &e) && fee == expected;
            };
            CHECK(ask(player, home) && ask(american, 2), "what a director asks at home and abroad");
            if (lives == 2) ++seen;
        }
        CHECK(seen > 0, "an American director among them");

        // The screens quote them the way people do.
        pc::PageRequest q;
        q.kind = "markets";
        q.limit = 50;
        std::string quoted;
        for (int pass = 0; pass < 2; ++pass)
        {
            const pc::QueryPage page = svc.page(q);
            CHECK(page.ok && !page.rows.empty(), q.kind + ": " + page.error);
            for (const pc::QueryRow& row : page.rows)
            {
                for (const auto& [column, value] : row) if (column == "exchange_rate") quoted += value.s + ";";
            }
            q.kind = "market_history";
            q.entity_id = 2;
            q.sort = "at";
            quoted += "|";
        }
        CHECK(quoted.rfind(";$1 = \xE2\x82\xB9" "9", 0U) == 0U && quoted.find("|$1 = \xE2\x82\xB9" "92.85;") != std::string::npos, "rates on the World page: " + quoted);

        // A career from before the rates goes on comparing ticket prices.
        CHECK(c.execute("DROP TRIGGER exchange_rate_kept;") && c.execute("DELETE FROM exchange_rate;"), "an older career");
        ac::MoneyByMarket older;
        CHECK(ac::load_market_money(c, older, &e), e);
        for (const auto& [id, m] : older)
        {
            CHECK(m.ticket_value() == ac::kOneDollarMicro && ac::tickets_counted_in(12'345, m, older.at(1)) == 12'345 && ac::tickets_paid_in(10, m, older.at(1)) == 10 * older.at(1).ticket_minor,
                  "a ticket is worth a ticket in " + m.currency);
        }
        const ac::CommandResult on = svc.execute(advance_cmd("cr030-older", day_of(460)));
        CHECK(on.ok && scalar(c, "SELECT count(*) FROM exchange_rate;") == 0, "and plays on: " + on.error);
        return true;
    }

    bool cr010_failed_create_leaves_nothing(std::string& why)
    {
        const fs::path root = fresh_dir("cr010");
        ac::CareerService svc(root);
        std::string uuid;
        std::string e;
        ac::CreateOptions opt;
        opt.fail_before_publish = true;
        CHECK(!svc.create_career(tiny_setup(), uuid, &e, opt), "injected failure reported");
        CHECK(e.find("Injected") != std::string::npos, "error explains: " + e);
        CHECK(uuid.empty() && !svc.is_open(), "nothing opened");
        CHECK(count_entries(root) == 0U, "no career directory left behind");

        dc::CareerSetup bad = tiny_setup();
        bad.home_market_code = "ZZZ";
        CHECK(!svc.create_career(bad, uuid, &e), "invalid setup rejected");
        CHECK(count_entries(root) == 0U, "invalid setup writes nothing");
        CHECK(ac::CareerService::list_careers(root).empty(), "listing empty");
        return true;
    }

    // ---------------------------------------------------------- events/commands

    bool cr011_event_ordering(std::string& why)
    {
        const fs::path root = fresh_dir("cr011");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;

        using Seen = std::tuple<std::int64_t, std::int32_t, std::int64_t, std::string>;
        std::vector<Seen> seen;
        svc.calendar().register_handler("test.order", [&seen](ac::EventContext& ctx, std::string*)
        {
            seen.emplace_back(ctx.event().due_minute, ctx.event().priority, ctx.event().sequence, ctx.event().kind);
            return true;
        });
        svc.calendar().register_handler("market.monthly_review", [&seen](ac::EventContext& ctx, std::string* err)
        {
            seen.emplace_back(ctx.event().due_minute, ctx.event().priority, ctx.event().sequence, ctx.event().kind);
            return ac::handle_market_monthly_review(ctx, err);
        });

        SqliteConnection& w = svc.writer();
        const std::int64_t feb1 = cal::minute_from_date(cal::CivilDate{2026, 2U, 1U});
        if (!schedule_test_event(w, day_of(3), 10, "test.order", why)) return false;
        if (!schedule_test_event(w, day_of(2), 50, "test.order", why)) return false;
        if (!schedule_test_event(w, day_of(2), 10, "test.order", why)) return false;
        if (!schedule_test_event(w, day_of(2), 10, "test.order", why)) return false;
        if (!schedule_test_event(w, day_of(3), 5, "test.order", why)) return false;
        if (!schedule_test_event(w, feb1, 200, "test.order", why)) return false;
        if (!schedule_test_event(w, feb1, 10, "test.order", why)) return false;

        const ac::CommandResult r = svc.execute(advance_cmd("order-1", feb1 + 60));
        CHECK(r.ok && r.status == "completed", "advance: " + r.error);
        CHECK(seen.size() == 8U, "all eight events ran once");
        CHECK(std::is_sorted(seen.begin(), seen.end()), "ordered by (due, priority, sequence)");
        CHECK(std::get<3>(seen[5]) == "test.order" && std::get<1>(seen[5]) == 10, "priority 10 before the review");
        CHECK(std::get<3>(seen[6]) == "market.monthly_review", "review at priority 100");
        CHECK(std::get<1>(seen[7]) == 200, "priority 200 last");
        CHECK(std::get<2>(seen[0]) < std::get<2>(seen[1]), "equal (due, priority) ordered by sequence");
        CHECK(r.current_minute == feb1 + 60, "clock reached target");
        return true;
    }

    bool cr012_no_skipped_events(std::string& why)
    {
        const fs::path root = fresh_dir("cr012");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        SqliteConnection& c = svc.writer();
        const std::int64_t markets = scalar(c, "SELECT count(*) FROM market;");
        const std::int64_t jan1_2027 = cal::minute_from_date(cal::CivilDate{2027, 1U, 1U});
        const std::int64_t target = jan1_2027 + kDay;

        const ac::CommandResult r = svc.execute(advance_cmd("year-1", target));
        CHECK(r.ok && r.status == "completed", "advance one year: " + r.error);
        // T2 world events; T3 adds studio events (industry reviews, offers, drafts) on top.
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='processed' AND kind IN ('market.monthly_review','world.year_start');") == 13,
              "12 market reviews + 1 year start");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='processed' AND kind='industry.monthly_review';") == 12,
              "12 industry reviews");
        CHECK(r.events_processed == scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='processed';"), "every processed event counted");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='pending' AND due_minute<=" + std::to_string(target) + ";") == 0,
              "nothing due is left pending");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='processed' AND processed_at<>due_minute;") == 0,
              "every event processed at its due minute");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='processed' AND kind='market.monthly_review';") == 12, "12 reviews");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='processed' AND kind='world.year_start';") == 1, "1 year start");
        CHECK(scalar(c, "SELECT count(DISTINCT at_minute) FROM market_snapshot;") == 13, "initial + 12 monthly snapshots");
        CHECK(scalar(c, "SELECT count(*) FROM market_snapshot;") == 13 * markets, "every market reviewed every month");
        CHECK(scalar(c, "SELECT count(*) FROM inbox_item WHERE title LIKE 'Industry outlook 2027%';") == 1, "year outlook delivered");
        CHECK(scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='pending' AND kind IN "
                       "('market.monthly_review','world.year_start','industry.monthly_review');") == 3,
              "next market review, next year start and next industry review pending");
        CHECK(scalar(c, "SELECT min(due_minute) FROM scheduled_event WHERE state='pending' AND kind IN "
                        "('market.monthly_review','world.year_start','industry.monthly_review');") ==
                  cal::minute_from_date(cal::CivilDate{2027, 2U, 1U}),
              "next world review is 2027-02-01");
        CHECK(scalar(c, "SELECT min(due_minute) FROM scheduled_event WHERE state='pending';") > target, "nothing pending before the target");

        // stop_on_inbox pauses exactly at the outlook, then resumes.
        const fs::path root2 = fresh_dir("cr012b");
        ac::CareerService svc2(root2);
        std::string uuid2;
        if (!create_career(svc2, tiny_setup(), uuid2, why)) return false;
        // Whatever mail this world brings (pitches, nominations, news), every pause is at the minute it arrived; one of them is the outlook.
        ac::CommandResult p2;
        int resumes = 0;
        bool outlook = false;
        do
        {
            p2 = svc2.execute(advance_cmd("inbox-" + std::to_string(1 + resumes), day_of(400), true));
            ++resumes;
            if (p2.ok && p2.status == "paused_inbox")
            {
                CHECK(scalar(svc2.writer(), "SELECT count(*) FROM inbox_item WHERE created_at=" + std::to_string(p2.current_minute) + ";") > 0, "paused where mail arrived");
                outlook = outlook || p2.current_minute == jan1_2027;
            }
        } while (p2.ok && p2.status == "paused_inbox" && resumes < 60);
        CHECK(outlook, "paused at 2027-01-01 for the outlook: " + text_scalar(svc2.writer(), "SELECT group_concat(kind||'/'||title||'@'||created_at,' | ') FROM inbox_item;"));
        CHECK(p2.ok && p2.status == "completed" && p2.current_minute == day_of(400), "resumed to target");
        CHECK(fingerprint_of(svc2) != 0ULL, "fingerprint available");
        const ac::CommandResult r2 = svc.execute(advance_cmd("year-2", day_of(400)));
        CHECK(r2.ok, "first career to day 400");
        CHECK(fingerprint_of(svc) == fingerprint_of(svc2), "paused/resumed run equals straight run");
        return true;
    }

    bool cr013_step_equivalence(std::string& why)
    {
        const fs::path root = fresh_dir("cr013");
        const std::int64_t target = day_of(400);
        std::vector<std::uint64_t> prints;

        auto run = [&](const char* label, const std::vector<std::int64_t>& steps, bool stop_on_inbox) -> bool
        {
            ac::CareerService svc(root);
            std::string uuid;
            if (!create_career(svc, tiny_setup(4242U), uuid, why)) return false;
            int n = 0;
            for (const std::int64_t step : steps)
            {
                for (int guard = 0; guard < 50; ++guard)
                {
                    const ac::CommandResult r = svc.execute(advance_cmd(std::string(label) + "-" + std::to_string(++n), step, stop_on_inbox));
                    if (!r.ok)
                    {
                        why = std::string(label) + " step failed: " + r.error;
                        return false;
                    }
                    if (r.status == "completed") break;
                }
            }
            if (state_of(svc).current_minute != target)
            {
                why = std::string(label) + " did not reach the target";
                return false;
            }
            prints.push_back(fingerprint_of(svc));
            return true;
        };

        std::vector<std::int64_t> daily;
        for (int d = 1; d <= 70; ++d) daily.push_back(day_of(d));
        daily.push_back(target);
        std::vector<std::int64_t> weekly;
        for (std::int64_t m = start_2026() + cal::kCalMinutesPerWeek; m < target; m += cal::kCalMinutesPerWeek) weekly.push_back(m);
        weekly.push_back(target);
        std::vector<std::int64_t> monthly;
        for (int k = 1; cal::add_months(start_2026(), k) < target; ++k) monthly.push_back(cal::add_months(start_2026(), k) + 7 * 60);
        monthly.push_back(target);

        if (!run("daily", daily, false)) return false;
        if (!run("weekly", weekly, false)) return false;
        if (!run("monthly", monthly, false)) return false;
        if (!run("jump", {target}, false)) return false;
        if (!run("inbox", {target}, true)) return false;
        for (const std::uint64_t f : prints)
        {
            CHECK(f != 0ULL && f == prints[0], "day/week/month/jump/inbox-paused runs end in the same world");
        }
        return true;
    }

    bool cr014_save_close_reload(std::string& why)
    {
        const fs::path root = fresh_dir("cr014");
        std::string uuid;
        std::uint64_t before_close = 0ULL;
        std::int64_t minute_before = 0;
        {
            ac::CareerService svc(root);
            if (!create_career(svc, tiny_setup(31U), uuid, why)) return false;
            CHECK(svc.execute(advance_cmd("a1", day_of(40))).ok, "advance 40 days");
            before_close = fingerprint_of(svc);
            minute_before = state_of(svc).current_minute;
            svc.close_career();
            CHECK(!svc.is_open(), "closed");
        }
        const fs::path db = root / uuid / "career.sqlite3";
        std::error_code ec;
        const bool wal_empty = !fs::exists(plat::with_suffix(db, "-wal")) || fs::file_size(plat::with_suffix(db, "-wal"), ec) == 0U;
        CHECK(wal_empty, "WAL folded back on close");
        const pc::CareerFileCheck check = pc::validate_career_file(u8(db));
        CHECK(check.ok, "closed career validates: " + check.error);
        CHECK(check.career_uuid == uuid && check.current_minute == minute_before, "file identity and clock");

        std::uint64_t resumed = 0ULL;
        {
            ac::CareerService svc(root);
            std::string e;
            CHECK(svc.open_career(uuid, &e), "reopen: " + e);
            CHECK(fingerprint_of(svc) == before_close, "reloaded world identical");
            CHECK(state_of(svc).current_minute == minute_before, "clock restored");
            CHECK(svc.execute(advance_cmd("a2", day_of(100))).ok, "continue to day 100");
            resumed = fingerprint_of(svc);
        }
        std::uint64_t straight = 0ULL;
        {
            ac::CareerService svc(root);
            std::string other;
            if (!create_career(svc, tiny_setup(31U), other, why)) return false;
            CHECK(svc.execute(advance_cmd("b1", day_of(100))).ok, "straight to day 100");
            straight = fingerprint_of(svc);
        }
        CHECK(resumed == straight, "save/close/reload does not change the simulation");

        ac::CareerService svc(root);
        std::string e;
        CHECK(!svc.open_career("../../etc", &e), "path-like identifier rejected");
        CHECK(!svc.open_career("00000000-0000-4000-8000-000000000000", &e), "missing career rejected");
        return true;
    }

    bool cr015_blocking_decision(std::string& why)
    {
        const fs::path root = fresh_dir("cr015");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        svc.calendar().register_handler("test.decision", [](ac::EventContext& ctx, std::string* err)
        {
            return ctx.notify(ctx.state().player_company_id, "test.decision", "Distributor offer", "Accept the offer?",
                              "{}", {"accept", "decline"}, true, err);
        });
        if (!schedule_test_event(svc.writer(), day_of(3), 10, "test.decision", why)) return false;

        const ac::CommandResult r1 = svc.execute(advance_cmd("d1", day_of(10)));
        CHECK(r1.ok && r1.status == "paused_decision", "paused at decision: " + r1.status);
        CHECK(r1.current_minute == day_of(3), "clock stopped at the decision");
        pc::CareerSummary sum;
        std::string e;
        CHECK(svc.summary(sum, &e) && sum.blocking_decisions == 1, "summary shows blocking decision");

        const ac::CommandResult r2 = svc.execute(advance_cmd("d2", day_of(10)));
        CHECK(r2.ok && r2.status == "paused_decision" && r2.events_processed == 0 && r2.current_minute == day_of(3),
              "time cannot pass an unresolved blocking decision");

        pc::PageRequest pending;
        pending.kind = "inbox";
        pending.role = "pending";
        const pc::QueryPage page = svc.page(pending);
        CHECK(page.ok && page.total == 1, "inbox lists the pending decision");
        const std::int64_t decision_id = int_field(page.rows[0], "decision_id");
        CHECK(decision_id > 0, "decision id exposed");

        ac::CareerCommand bad;
        bad.command_id = "resolve-bad";
        bad.kind = ac::CommandKind::ResolveDecision;
        bad.entity_id = decision_id;
        bad.option_key = "maybe";
        const ac::CommandResult rb = svc.execute(bad);
        CHECK(!rb.ok && rb.error_code == "invalid_command", "option not offered is rejected");

        ac::CareerCommand ok = bad;
        ok.command_id = "resolve-1";
        ok.option_key = "accept";
        const ac::CommandResult ro = svc.execute(ok);
        CHECK(ro.ok && ro.status == "completed", "decision resolved: " + ro.error);
        CHECK(text_scalar(svc.writer(), "SELECT resolution FROM decision WHERE id=" + std::to_string(decision_id) + ";") == "accept",
              "resolution stored");
        ac::CareerCommand again = ok;
        again.command_id = "resolve-2";
        CHECK(!svc.execute(again).ok, "a resolved decision cannot be resolved twice");

        const ac::CommandResult r3 = svc.execute(advance_cmd("d3", day_of(10)));
        CHECK(r3.ok && r3.status == "completed" && r3.current_minute == day_of(10), "time resumes after resolution");
        CHECK(svc.summary(sum, &e) && sum.blocking_decisions == 0 && sum.pending_decisions == 0, "no decisions pending");
        return true;
    }

    bool cr016_duplicate_and_conflict(std::string& why)
    {
        const fs::path root = fresh_dir("cr016");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;

        const ac::CommandResult r1 = svc.execute(advance_cmd("adv-1", day_of(1)));
        CHECK(r1.ok && !r1.duplicate && r1.status == "completed", "first execution");
        const pc::CareerState s1 = state_of(svc);
        const std::int64_t recorded = scalar(svc.writer(), "SELECT count(*) FROM processed_command;");

        const ac::CommandResult r2 = svc.execute(advance_cmd("adv-1", day_of(1)));
        CHECK(r2.ok && r2.duplicate && r2.status == "completed", "replay returns the stored result");
        CHECK(r2.result_json == r1.result_json, "same result payload");
        const pc::CareerState s2 = state_of(svc);
        CHECK(s2.revision == s1.revision && s2.current_minute == s1.current_minute, "replay changes nothing");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM processed_command;") == recorded, "no second record");

        const ac::CommandResult r3 = svc.execute(advance_cmd("adv-1", day_of(2)));
        CHECK(!r3.ok && r3.error_code == "command_conflict", "same id, different request rejected");
        CHECK(state_of(svc).current_minute == day_of(1), "conflict changes nothing");

        const std::int64_t welcome = scalar(svc.writer(), "SELECT min(id) FROM inbox_item;");
        ac::CareerCommand read;
        read.command_id = "read-1";
        read.kind = ac::CommandKind::MarkInboxRead;
        read.entity_id = welcome;
        CHECK(svc.execute(read).ok, "mark read");
        CHECK(svc.execute(read).duplicate, "mark read replay is a duplicate");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM inbox_item WHERE read_at IS NULL;") == 0, "welcome read");

        ac::CareerCommand bad = advance_cmd("bad id!", day_of(3));
        CHECK(svc.execute(bad).error_code == "invalid_command", "malformed id rejected");
        bad.command_id = std::string(65U, 'a');
        CHECK(svc.execute(bad).error_code == "invalid_command", "overlong id rejected");
        return true;
    }

    bool cr017_stale_revision(std::string& why)
    {
        const fs::path root = fresh_dir("cr017");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        const std::int64_t rev0 = state_of(svc).revision;

        ac::CareerCommand c1 = advance_cmd("s1", day_of(2));
        c1.expected_revision = rev0;
        const ac::CommandResult r1 = svc.execute(c1);
        CHECK(r1.ok && r1.revision > rev0, "matching revision accepted");

        ac::CareerCommand c2 = advance_cmd("s2", day_of(4));
        c2.expected_revision = rev0;
        const ac::CommandResult r2 = svc.execute(c2);
        CHECK(!r2.ok && r2.error_code == "stale_revision", "stale revision rejected");
        CHECK(r2.revision == r1.revision, "rejection reports the live revision");
        CHECK(state_of(svc).current_minute == day_of(2), "stale command changed nothing");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM processed_command WHERE command_id='s2';") == 0, "stale command not recorded");

        c2.expected_revision = r1.revision;
        const ac::CommandResult r3 = svc.execute(c2);
        CHECK(r3.ok && r3.current_minute == day_of(4), "same intent retried with a fresh revision");
        return true;
    }

    bool cr018_past_target_and_loop_guard(std::string& why)
    {
        const fs::path root = fresh_dir("cr018");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        CHECK(svc.execute(advance_cmd("p1", day_of(1))).ok, "advance");
        const ac::CommandResult past = svc.execute(advance_cmd("p2", day_of(1) - 1));
        CHECK(!past.ok && past.error_code == "invalid_command", "past target rejected");
        const ac::CommandResult same = svc.execute(advance_cmd("p3", day_of(1)));
        CHECK(same.ok && same.status == "completed" && same.events_processed == 0, "advance to now is a no-op");

        svc.calendar().register_handler("test.loop", [](ac::EventContext& ctx, std::string* err)
        {
            return ctx.schedule(ctx.event().due_minute, 10, "test.loop", std::nullopt, "{}", err);
        });
        if (!schedule_test_event(svc.writer(), day_of(2), 10, "test.loop", why)) return false;
        const pc::CareerState before = state_of(svc);
        const std::uint64_t fp_before = fingerprint_of(svc);

        const ac::CommandResult loop = svc.execute(advance_cmd("loop-1", day_of(5)));
        CHECK(!loop.ok && loop.status == "failed" && loop.error_code == "advance_failed", "runaway handler fails the advance");
        CHECK(loop.error.find("events at one minute") != std::string::npos, "loop guard named: " + loop.error);
        const pc::CareerState after = state_of(svc);
        CHECK(after.current_minute == before.current_minute && after.revision == before.revision &&
                  after.next_sequence == before.next_sequence,
              "the failed minute rolled back completely");
        CHECK(fingerprint_of(svc) == fp_before, "world unchanged");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM scheduled_event WHERE kind='test.loop' AND state='pending';") == 1, "original event still pending");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM processed_command WHERE command_id='loop-1';") == 0, "failed advance not recorded");
        return true;
    }

    // ------------------------------------------------- persistence/read models

    bool cr019_export_import(std::string& why)
    {
        const fs::path root = fresh_dir("cr019");
        const fs::path root2 = fresh_dir("cr019_other");
        const fs::path out = fresh_dir("cr019_exports") / "career_export.sqlite3";
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(5U), uuid, why)) return false;
        CHECK(svc.execute(advance_cmd("e1", day_of(20))).ok, "advance");
        const std::uint64_t original = fingerprint_of(svc);

        std::string e;
        CHECK(svc.export_career(u8(out), &e), "export: " + e);
        const pc::CareerFileCheck check = pc::validate_career_file(u8(out));
        CHECK(check.ok && check.career_uuid == uuid && check.schema_version == 28, "export validates: " + check.error);
        CHECK(!fs::exists(plat::with_suffix(out, "-wal")), "export is a single self-contained file");

        {
            ac::CareerService other(root2);
            const ac::ImportResult imp = other.import_career(u8(out), false);
            CHECK(imp.ok && imp.uuid == uuid, "import into another library: " + imp.error);
            CHECK(other.open_career(uuid, &e), "open imported: " + e);
            CHECK(fingerprint_of(other) == original, "imported world identical");
            CHECK(other.execute(advance_cmd("e2", day_of(30))).ok, "imported career keeps running");
        }

        const ac::ImportResult open_clash = svc.import_career(u8(out), true);
        CHECK(!open_clash.ok, "cannot import over the open career");
        svc.close_career();
        const ac::ImportResult exists = svc.import_career(u8(out), false);
        CHECK(!exists.ok, "existing career not replaced without consent");
        const ac::ImportResult replaced = svc.import_career(u8(out), true);
        CHECK(replaced.ok, "replace with consent: " + replaced.error);
        bool backup_found = false;
        std::error_code ec;
        for (fs::directory_iterator it(root / uuid / "backups", ec), end; !ec && it != end; it.increment(ec))
        {
            if (u8(it->path().filename()).rfind("replaced_", 0) == 0) backup_found = true;
        }
        CHECK(backup_found, "replaced career backed up first");
        CHECK(svc.open_career(uuid, &e), "open replaced: " + e);
        CHECK(fingerprint_of(svc) == original, "replacement content matches the export");
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            CHECK(u8(it->path().filename()).rfind(".import-", 0) != 0, "no staging files left");
        }
        return true;
    }

    bool cr020_malformed_imports(std::string& why)
    {
        const fs::path root = fresh_dir("cr020");
        const fs::path work = fresh_dir("cr020_files");
        const fs::path good = work / "good.sqlite3";
        std::string uuid;
        {
            ac::CareerService svc(root);
            if (!create_career(svc, tiny_setup(9U), uuid, why)) return false;
            std::string e;
            CHECK(svc.export_career(u8(good), &e), "export: " + e);
            svc.close_career();
            std::error_code ec;
            fs::remove_all(root / uuid, ec);
        }
        const std::string good_bytes = read_bytes(good);
        CHECK(good_bytes.size() > 4096U, "export has content");

        auto variant = [&](const std::string& name, const char* sql) -> fs::path
        {
            const fs::path p = work / name;
            std::error_code ec;
            fs::copy_file(good, p, fs::copy_options::overwrite_existing, ec);
            SqliteConnection c;
            c.open(u8(p));
            c.execute("PRAGMA foreign_keys=OFF;");
            c.execute(sql);
            return p;
        };

        std::string noise(8192U, '\0');
        std::uint64_t x = 0x9E3779B97F4A7C15ULL;
        for (char& ch : noise)
        {
            x = core::hash::splitmix64(x);
            ch = static_cast<char>(x & 0xFFU);
        }
        const fs::path random_file = work / "random.bin";
        write_bytes(random_file, noise);
        const fs::path tiny_file = work / "tiny.bin";
        write_bytes(tiny_file, "SQLite format 3");
        const fs::path truncated = work / "truncated.sqlite3";
        write_bytes(truncated, good_bytes.substr(0, good_bytes.size() / 2U));
        const fs::path foreign = work / "foreign.sqlite3";
        {
            SqliteConnection c;
            c.open(u8(foreign));
            c.execute("CREATE TABLE foo(x INTEGER); INSERT INTO foo VALUES(1);");
        }

        struct Bad
        {
            const char* what;
            fs::path path;
        };
        const std::vector<Bad> bad = {
            {"random bytes", random_file},
            {"tiny file", tiny_file},
            {"truncated database", truncated},
            {"unrelated schema", foreign},
            {"missing file", work / "does_not_exist.sqlite3"},
            {"foreign key violation", variant("fk.sqlite3", "UPDATE person SET home_market_id=999 WHERE id=1;")},
            {"newer schema version", variant("newer.sqlite3", "PRAGMA user_version=29;")},
            {"tampered schema", variant("schema.sqlite3", "CREATE TABLE smuggled(x INTEGER);")},
            {"tampered checksum", variant("checksum.sqlite3", "UPDATE migration_history SET checksum='0' WHERE version=1;")},
            {"unsafe identity", variant("uuid.sqlite3", "UPDATE career SET uuid='../../outside' WHERE id=1;")},
            {"no player studio", variant("player.sqlite3", "UPDATE company SET is_player=0;")},
            {"overdue event", variant("overdue.sqlite3", "UPDATE scheduled_event SET due_minute=0 WHERE state='pending';")},
        };
        ac::CareerService svc(root);
        for (const Bad& b : bad)
        {
            const ac::ImportResult r = svc.import_career(u8(b.path), true);
            if (r.ok)
            {
                why = std::string("accepted malformed import: ") + b.what;
                return false;
            }
        }
        CHECK(ac::CareerService::list_careers(root).empty(), "no career installed by any malformed import");
        CHECK(count_entries(root) == 0U, "no staging files left");
        const ac::ImportResult r = svc.import_career(u8(good), false);
        CHECK(r.ok && r.uuid == uuid, "the untouched export still imports: " + r.error);
        CHECK(read_bytes(good) == good_bytes, "import never writes to the source file");
        return true;
    }

    bool cr021_failed_handler_rolls_back(std::string& why)
    {
        const fs::path root = fresh_dir("cr021");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        svc.calendar().register_handler("test.ok", [](ac::EventContext& ctx, std::string* err)
        {
            return ctx.notify(ctx.state().player_company_id, "test.ok", "Fine", "Fine", "{}", {}, false, err);
        });
        svc.calendar().register_handler("test.fail", [](ac::EventContext& ctx, std::string* err)
        {
            // Side effects first, then failure: all of it must vanish.
            if (!ctx.notify(ctx.state().player_company_id, "test.fail", "Half", "Half", "{}", {}, false, err)) return false;
            if (!ctx.schedule(ctx.event().due_minute + kDay, 10, "test.ok", std::nullopt, "{}", err)) return false;
            *err = "simulated handler fault";
            return false;
        });
        if (!schedule_test_event(svc.writer(), day_of(2), 10, "test.ok", why)) return false;
        if (!schedule_test_event(svc.writer(), day_of(3), 10, "test.fail", why)) return false;

        CHECK(svc.execute(advance_cmd("f1", day_of(2))).ok, "advance to day 2");
        const pc::CareerState s0 = state_of(svc);
        const std::uint64_t fp0 = fingerprint_of(svc);
        const std::int64_t inbox0 = scalar(svc.writer(), "SELECT count(*) FROM inbox_item;");

        const ac::CommandResult r = svc.execute(advance_cmd("f2", day_of(5)));
        CHECK(!r.ok && r.status == "failed", "fault reported");
        CHECK(r.error.find("simulated handler fault") != std::string::npos, "handler error surfaced: " + r.error);
        const pc::CareerState s1 = state_of(svc);
        CHECK(s1.current_minute == s0.current_minute && s1.revision == s0.revision && s1.next_sequence == s0.next_sequence,
              "clock, revision and sequence restored");
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM inbox_item;") == inbox0, "half-written inbox item rolled back");
        CHECK(fingerprint_of(svc) == fp0, "world identical to the last committed minute");
        CHECK(text_scalar(svc.writer(), "PRAGMA integrity_check;") == "ok", "database intact");

        std::atomic<bool> cancel{true};
        svc.calendar().register_handler("test.fail", [](ac::EventContext&, std::string*) { return true; });
        const ac::CommandResult c = svc.execute(advance_cmd("f3", day_of(5)), &cancel);
        CHECK(c.ok && c.status == "cancelled" && c.current_minute == s0.current_minute, "pre-cancelled advance does nothing");
        const ac::CommandResult go = svc.execute(advance_cmd("f4", day_of(5)));
        CHECK(go.ok && go.status == "completed" && go.current_minute == day_of(5), "fixed handler continues");
        return true;
    }

    bool cr022_hidden_attributes(std::string& why)
    {
        const fs::path root = fresh_dir("cr022");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;
        CHECK(scalar(svc.writer(), "SELECT count(*) FROM person_attribute WHERE visibility='hidden';") > 0, "hidden attributes exist");

        const std::set<std::string> forbidden = {"craft", "potential", "professionalism", "ambition", "reliability",
                                                 "screen_presence", "quality", "share_ppm", "value", "visibility"};
        const std::int64_t person = scalar(svc.writer(), "SELECT person_id FROM movie_credit ORDER BY id LIMIT 1;");
        for (const char* kind : {"people", "movies", "filmography", "companies", "markets", "inbox", "events", "accounts"})
        {
            pc::PageRequest req;
            req.kind = kind;
            req.limit = 500;
            req.entity_id = std::string(kind) == "filmography" ? person : 0;
            const pc::QueryPage page = svc.page(req);
            CHECK(page.ok, std::string("page ") + kind + ": " + page.error);
            for (const auto& row : page.rows)
            {
                for (const auto& col : row)
                {
                    if (forbidden.count(col.first) != 0U || col.first.find("attribute") != std::string::npos)
                    {
                        why = std::string("read model ") + kind + " exposes hidden column " + col.first;
                        return false;
                    }
                }
            }
        }
        return true;
    }

    bool cr023_pagination(std::string& why)
    {
        const fs::path root = fresh_dir("cr023");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, tiny_setup(), uuid, why)) return false;

        struct Case
        {
            const char* kind;
            const char* sort;
            bool asc;
        };
        for (const Case& k : {Case{"people", "popularity", false}, Case{"people", "born", true}, Case{"movies", "score", false},
                              Case{"movies", "gross", true}, Case{"companies", "reputation", false}, Case{"companies", "name", true}})
        {
            pc::PageRequest all;
            all.kind = k.kind;
            all.sort = k.sort;
            all.ascending = k.asc;
            all.limit = 500;
            const pc::QueryPage full = svc.page(all);
            CHECK(full.ok && full.total == static_cast<std::int64_t>(full.rows.size()) && full.total > 0, std::string("full page ") + k.kind);
            std::vector<std::int64_t> expected;
            for (const auto& row : full.rows) expected.push_back(int_field(row, "id"));

            std::vector<std::int64_t> walked;
            pc::PageRequest req = all;
            req.limit = 7;
            for (req.offset = 0; req.offset < full.total; req.offset += req.limit)
            {
                const pc::QueryPage p = svc.page(req);
                CHECK(p.ok && p.total == full.total, "consistent total");
                for (const auto& row : p.rows) walked.push_back(int_field(row, "id"));
            }
            CHECK(walked == expected, std::string("paged walk equals one full page for ") + k.kind + "/" + k.sort);
            std::set<std::int64_t> unique(walked.begin(), walked.end());
            CHECK(unique.size() == walked.size(), "no duplicates across pages");
            CHECK(svc.page(all).rows.size() == full.rows.size(), "repeatable");
        }

        SqliteConnection& c = svc.writer();
        pc::PageRequest dir;
        dir.kind = "people";
        dir.role = "director";
        dir.limit = 500;
        CHECK(svc.page(dir).total == scalar(c, "SELECT count(DISTINCT person_id) FROM person_profession WHERE profession='director';"),
              "profession filter");
        pc::PageRequest market;
        market.kind = "companies";
        market.market_id = 1;
        market.limit = 500;
        CHECK(svc.page(market).total == scalar(c, "SELECT count(*) FROM company WHERE home_market_id=1;"), "market filter");
        pc::PageRequest text;
        text.kind = "people";
        text.text = "a";
        text.limit = 500;
        const pc::QueryPage tp = svc.page(text);
        CHECK(tp.ok && tp.total > 0 && tp.total <= scalar(c, "SELECT count(*) FROM person;"), "text filter");
        pc::PageRequest hist;
        hist.kind = "market_history";
        hist.entity_id = 1;
        const pc::QueryPage hp = svc.page(hist);
        CHECK(hp.ok && hp.total == 1, "one snapshot before time passes");
        CHECK(field(hp.rows[0], "snapshot_at_date") != nullptr, "market history carries a display date");
        pc::PageRequest events;
        events.kind = "events";
        const pc::QueryPage ev = svc.page(events);
        CHECK(ev.ok && ev.total == 8 + scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='pending' AND kind LIKE 'awards.%';") &&
                  scalar(c, "SELECT count(*) FROM scheduled_event WHERE state='pending' AND kind='awards.nominations';") ==
                      scalar(c, "SELECT count(*) FROM award_body;"),
              "pending events at start: market review, year start, industry review, premium screen review, platform review, newcomers and retirements, cinema openings, effects companies and each award body's entry and nomination events");
        CHECK(field(ev.rows[0], "due_minute_date") != nullptr, "display date added");

        pc::PageRequest bad;
        bad.kind = "people";
        bad.sort = "craft";
        CHECK(!svc.page(bad).ok, "non-whitelisted sort rejected");
        bad.sort.clear();
        bad.limit = 0;
        CHECK(!svc.page(bad).ok, "limit 0 rejected");
        bad.limit = 501;
        CHECK(!svc.page(bad).ok, "limit 501 rejected");
        bad.limit = 10;
        bad.kind = "person_attribute";
        CHECK(!svc.page(bad).ok, "unknown kind rejected");
        bad.kind = "people";
        bad.text = "x' OR 1=1 --";
        const pc::QueryPage inj = svc.page(bad);
        CHECK(inj.ok && inj.total == 0, "search text is bound, not interpolated");
        return true;
    }

    bool cr024_career_listing(std::string& why)
    {
        const fs::path root = fresh_dir("cr024");
        std::string a;
        std::string b;
        {
            ac::CareerService svc(root);
            if (!create_career(svc, tiny_setup(1U), a, why)) return false;
            svc.close_career();
            dc::CareerSetup s = tiny_setup(2U);
            s.studio_name = "Second Reel Studio";
            if (!create_career(svc, s, b, why)) return false;
            CHECK(svc.execute(advance_cmd("l1", day_of(15))).ok, "advance second");
            // Stays open: listing must work beside the live writer.
            std::error_code ec;
            fs::create_directories(root / "not-a-uuid", ec);
            fs::create_directories(root / "00000000-0000-4000-8000-000000000001", ec);
            fs::create_directories(root / "00000000-0000-4000-8000-000000000002", ec);
            write_bytes(root / "00000000-0000-4000-8000-000000000002" / "career.sqlite3", std::string(4096U, 'x'));

            const auto list = ac::CareerService::list_careers(root);
            CHECK(list.size() == 3U, "two careers + one unreadable");
            int readable = 0;
            for (const auto& l : list)
            {
                if (!l.readable)
                {
                    CHECK(l.uuid == "00000000-0000-4000-8000-000000000002" && !l.error.empty(), "corrupt career flagged");
                    continue;
                }
                ++readable;
                if (l.uuid == b)
                {
                    CHECK(l.studio_name == "Second Reel Studio" && l.current_date == "2026-01-16", "listing reflects live progress");
                }
                if (l.uuid == a) CHECK(l.studio_name == "Lantern Hall Pictures" && l.current_date == "2026-01-01", "first career");
            }
            CHECK(readable == 2, "both careers readable");
        }
        return true;
    }

    bool cr025_golden_fingerprint(std::string& why)
    {
        const fs::path root = fresh_dir("cr025");
        ac::CareerService svc(root);
        std::string uuid;
        if (!create_career(svc, mvp_setup(), uuid, why)) return false;
        pc::CareerSummary sum;
        std::string e;
        CHECK(svc.summary(sum, &e), "summary: " + e);
        std::cout << "       " << sum.markets << " markets, " << sum.companies << " companies, " << sum.people << " people, " << sum.movies << " films\n";
        CHECK(sum.markets == 5 && sum.companies == 96 && sum.people == 454 && sum.movies == 500, "MVP fixture counts");
        const std::uint64_t created = fingerprint_of(svc);
        CHECK(svc.execute(advance_cmd("g1", cal::minute_from_date(cal::CivilDate{2027, 1U, 2U}))).ok, "advance one year");
        const std::uint64_t one_year = fingerprint_of(svc);
        std::cout << "       golden MVP/IND/seed 2026 created=" << core::hash::to_hex64(created)
                  << " one_year=" << core::hash::to_hex64(one_year) << "\n";
        if (kGoldenMvpCreated != 0ULL) CHECK(created == kGoldenMvpCreated, "created world matches golden");
        if (kGoldenMvpOneYear != 0ULL) CHECK(one_year == kGoldenMvpOneYear, "one-year world matches golden");
        return true;
    }

    // ------------------------------------------------------ runtime/performance

    bool wait_for_job(ac::CareerRuntime& rt, std::uint64_t id, ac::CareerJobResult& out, std::string& why)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
        while (std::chrono::steady_clock::now() < deadline)
        {
            for (auto& r : rt.poll())
            {
                if (r.job_id == id)
                {
                    out = std::move(r);
                    return true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        why = "job " + std::to_string(id) + " timed out";
        return false;
    }

    bool cr026_async_runtime(std::string& why)
    {
        const fs::path root = fresh_dir("cr026");
        ac::CareerRuntime rt(root);
        CHECK(!rt.snapshot().open, "starts closed");

        ac::CareerJob create;
        create.kind = ac::CareerJobKind::Create;
        create.setup = tiny_setup();
        const std::uint64_t cid = rt.submit(create);
        CHECK(cid != 0ULL, "create queued");
        ac::CareerJobResult res;
        if (!wait_for_job(rt, cid, res, why)) return false;
        CHECK(res.ok && !res.uuid.empty(), "create completed: " + res.error);
        const std::string uuid = res.uuid;
        const ac::CareerRuntimeSnapshot snap = rt.snapshot();
        CHECK(snap.open && !snap.busy && snap.summary.uuid == uuid, "snapshot shows open career");

        std::string setup_error;
        CHECK(rt.run_on_worker([&](ac::CareerService& svc)
        {
            svc.calendar().register_handler("test.slow", [](ac::EventContext&, std::string*)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
                return true;
            });
            for (int d = 1; d <= 150 && setup_error.empty(); ++d)
            {
                schedule_test_event(svc.writer(), day_of(d), 10, "test.slow", setup_error);
            }
        }), "worker call");
        CHECK(setup_error.empty(), setup_error);

        ac::CareerJob adv;
        adv.kind = ac::CareerJobKind::Command;
        adv.command = advance_cmd("rt-1", day_of(200));
        const std::uint64_t aid = rt.submit(adv);
        CHECK(aid != 0ULL, "advance queued");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (rt.snapshot().progress_events < 5 && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const ac::CareerRuntimeSnapshot mid = rt.snapshot();
        CHECK(mid.busy && mid.progress_events >= 5, "progress visible while running");
        pc::PageRequest req;
        req.kind = "events";
        const pc::QueryPage during = rt.page(req);
        CHECK(during.ok, "UI reads while the writer works: " + during.error);
        rt.request_cancel();
        if (!wait_for_job(rt, aid, res, why)) return false;
        CHECK(res.ok && res.status == "cancelled", "advance cancelled: " + res.status + " " + res.error);
        CHECK(res.command.current_minute > start_2026() && res.command.current_minute < day_of(200), "stopped part way");
        CHECK(rt.snapshot().summary.current_minute == res.command.current_minute, "snapshot matches committed time");

        adv.command = advance_cmd("rt-2", day_of(200));
        const std::uint64_t aid2 = rt.submit(adv);
        if (!wait_for_job(rt, aid2, res, why)) return false;
        CHECK(res.ok && res.status == "completed" && res.command.current_minute == day_of(200), "resumed to target");
        CHECK(rt.snapshot().summary.current_minute == day_of(200), "snapshot updated");

        ac::CareerJob close;
        close.kind = ac::CareerJobKind::Close;
        if (!wait_for_job(rt, rt.submit(close), res, why)) return false;
        CHECK(res.ok && !rt.snapshot().open, "closed");
        CHECK(!rt.page(req).ok, "no reads after close");

        ac::CareerJob open;
        open.kind = ac::CareerJobKind::Open;
        open.uuid = uuid;
        if (!wait_for_job(rt, rt.submit(open), res, why)) return false;
        CHECK(res.ok && rt.snapshot().open && rt.snapshot().summary.current_minute == day_of(200), "reopened");
        CHECK(rt.page(req).ok, "reads after reopen");

        rt.shutdown();
        CHECK(rt.submit(close) == 0ULL, "no jobs after shutdown");
        CHECK(!rt.snapshot().open, "shutdown closes the career");
        return true;
    }

    bool cr027_attempt(const char* dir, double& year_ms, std::string& why)
    {
        const fs::path root = fresh_dir(dir);
        auto t = std::chrono::steady_clock::now();
        const ac::WorldBuildResult built = ac::build_career_world(mvp_setup());
        const double build_ms = elapsed_ms(t);
        CHECK(built.ok, "build");

        ac::CareerService svc(root);
        std::string uuid;
        t = std::chrono::steady_clock::now();
        if (!create_career(svc, mvp_setup(), uuid, why)) return false;
        const double create_ms = elapsed_ms(t);

        t = std::chrono::steady_clock::now();
        CHECK(svc.execute(advance_cmd("t1", day_of(1))).ok, "day");
        const double day_ms = elapsed_ms(t);
        t = std::chrono::steady_clock::now();
        CHECK(svc.execute(advance_cmd("t2", cal::minute_from_date(cal::CivilDate{2026, 2U, 2U}))).ok, "month");
        const double month_ms = elapsed_ms(t);
        t = std::chrono::steady_clock::now();
        CHECK(svc.execute(advance_cmd("t3", cal::minute_from_date(cal::CivilDate{2027, 2U, 2U}))).ok, "year");
        year_ms = elapsed_ms(t);

        pc::PageRequest req;
        req.kind = "people";
        req.limit = 100;
        t = std::chrono::steady_clock::now();
        const pc::QueryPage p = svc.page(req);
        const double page_ms = elapsed_ms(t);
        CHECK(p.ok, "page");

        std::uint64_t bytes = 0ULL;
        std::error_code ec;
        bytes = fs::file_size(svc.career_path(uuid), ec);
        std::printf("       MVP build %.1f ms | create+write %.1f ms | advance day %.2f ms, month %.2f ms, year %.1f ms | "
                    "people page %.2f ms | db %.0f KiB\n",
                    build_ms, create_ms, day_ms, month_ms, year_ms, page_ms, static_cast<double>(bytes) / 1024.0);
        // Smoke ceilings only: real budgets are measured per device in the T2 report.
        CHECK(create_ms < 20000.0, "career creation within smoke ceiling");
        CHECK(page_ms < 1000.0, "page within smoke ceiling");
        return true;
    }

    bool cr027_timing_smoke(std::string& why)
    {
        constexpr double kYearCeilingMs = 10000.0;
        double year_ms = 0.0;
        if (!cr027_attempt("cr027", year_ms, why)) return false;
        // A busy PC can slow one run down; code that got slower is slow both times.
        if (year_ms >= kYearCeilingMs)
        {
            double again_ms = 0.0;
            if (!cr027_attempt("cr027b", again_ms, why)) return false;
            year_ms = std::min(year_ms, again_ms);
        }
        CHECK(year_ms < kYearCeilingMs, "one-year advance within smoke ceiling");
        return true;
    }

    bool cr028_listing_modified_time(std::string& why)
    {
        const fs::path root = fresh_dir("cr028");
        std::string a;
        std::string b;
        {
            ac::CareerService svc(root);
            if (!create_career(svc, tiny_setup(1U), a, why)) return false;
            svc.close_career();
            if (!create_career(svc, tiny_setup(2U), b, why)) return false;
            svc.close_career();
        }
        // The file clock's epoch is not 1970 on every standard library, so compare with the system clock.
        const auto seconds_from_now = [](const ac::CareerListing& l)
        {
            const auto now = std::chrono::system_clock::now().time_since_epoch();
            return l.modified_unix - static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::seconds>(now).count());
        };
        constexpr std::int64_t kTolerance = 300;
        constexpr std::int64_t kDaySeconds = 86400;

        auto list = ac::CareerService::list_careers(root);
        CHECK(list.size() == 2U, "two careers listed");
        for (const auto& l : list)
        {
            const std::int64_t off = seconds_from_now(l);
            CHECK(off >= -kTolerance && off <= kTolerance, "fresh career modified now, off by " + std::to_string(off) + " s");
        }

        const fs::path db_a = root / a / "career.sqlite3";
        const fs::path db_b = root / b / "career.sqlite3";
        const auto file_now = fs::file_time_type::clock::now();
        std::error_code ec;
        fs::last_write_time(db_a, file_now - std::chrono::hours(48), ec);
        CHECK(!ec, "age first career");
        fs::last_write_time(db_b, file_now - std::chrono::hours(24), ec);
        CHECK(!ec, "age second career");
        list = ac::CareerService::list_careers(root);
        CHECK(list.size() == 2U && list[0].uuid == b && list[1].uuid == a, "most recently played first");
        CHECK(list[0].modified_unix - list[1].modified_unix == kDaySeconds, "one day apart");
        const std::int64_t aged = seconds_from_now(list[1]) + 2 * kDaySeconds;
        CHECK(aged >= -kTolerance && aged <= kTolerance, "two days old, off by " + std::to_string(aged) + " s");

        // Recent play may only be in the write-ahead log.
        CHECK(write_bytes(plat::with_suffix(db_a, "-wal"), std::string()), "write newer -wal");
        list = ac::CareerService::list_careers(root);
        CHECK(list.size() == 2U && list[0].uuid == a && list[1].uuid == b, "newer -wal counts as played");
        const std::int64_t wal = seconds_from_now(list[0]);
        CHECK(wal >= -kTolerance && wal <= kTolerance, "-wal time used, off by " + std::to_string(wal) + " s");
        return true;
    }

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
    };

    const TestCase kTests[] = {
        {"CR-001", "migrations apply in order with matching checksums", cr001_migrations_apply},
        {"CR-002", "reopen applies nothing; tampered history rejected", cr002_reopen_and_tamper},
        {"CR-003", "newer or foreign schema rejected", cr003_newer_version_rejected},
        {"CR-004", "failed migration rolls back and keeps a backup", cr004_failed_migration_rolls_back},
        {"CR-005", "civil calendar round trip, leap years, weekdays", cr005_civil_calendar},
        {"CR-006", "career setup validation and presets", cr006_setup_validation},
        {"CR-007", "same seed same world, different seed different world", cr007_seed_determinism},
        {"CR-008", "world fixture counts and validation", cr008_world_validation},
        {"CR-009", "opening ledger balanced, posted and immutable", cr009_opening_ledger},
        {"CR-010", "failed creation leaves no career behind", cr010_failed_create_leaves_nothing},
        {"CR-011", "events run in (due, priority, sequence) order", cr011_event_ordering},
        {"CR-012", "advancing never skips a due event", cr012_no_skipped_events},
        {"CR-013", "day/week/month/jump advances are equivalent", cr013_step_equivalence},
        {"CR-014", "save, close and reload parity", cr014_save_close_reload},
        {"CR-015", "blocking decision pauses time until resolved", cr015_blocking_decision},
        {"CR-016", "duplicate commands replay; conflicting reuse rejected", cr016_duplicate_and_conflict},
        {"CR-017", "stale revision rejected without side effects", cr017_stale_revision},
        {"CR-018", "past targets rejected; same-minute loop guarded", cr018_past_target_and_loop_guard},
        {"CR-019", "export/import round trip and safe replace", cr019_export_import},
        {"CR-020", "malformed imports rejected without side effects", cr020_malformed_imports},
        {"CR-021", "failed handler rolls back the whole minute", cr021_failed_handler_rolls_back},
        {"CR-022", "read models never expose hidden attributes", cr022_hidden_attributes},
        {"CR-023", "pagination complete, stable and validated", cr023_pagination},
        {"CR-024", "career listing beside a live writer", cr024_career_listing},
        {"CR-025", "golden MVP fingerprint for cross-platform parity", cr025_golden_fingerprint},
        {"CR-026", "async runtime create/advance/cancel/reopen", cr026_async_runtime},
        {"CR-027", "timing smoke for creation and advancement", cr027_timing_smoke},
        {"CR-028", "listing reports Unix modified times, newest first", cr028_listing_modified_time},
        {"CR-029", "real countries, continents and currencies; invented companies", cr029_real_places},
        {"CR-030", "real exchange rates, prices abroad and older careers without rates", cr030_exchange_rates},
        {"CR-031", "a career's connection: durable, statements found by their text and prepared once", cr031_connection},
        {"CR-032", "the log is copied into the save on a thread of its own, and no commit is ever missing", cr032_log_thread},
    };
}

int main(int argc, char** argv)
{
    std::error_code ec;
    // "Ünïcødé" folder: every case exercises UTF-8 path handling (non-ASCII user folders).
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_career_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1) g_test_dir = plat::path_from_utf8(argv[1]);
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);

    int failures = 0;
    for (const TestCase& t : kTests)
    {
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
    std::printf("\n%d/%zu career tests passed\n", static_cast<int>(std::size(kTests)) - failures, std::size(kTests));
    fs::remove_all(g_test_dir, ec);
    return failures;
}
