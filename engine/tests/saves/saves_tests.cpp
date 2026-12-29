// T7.5 safe saves (SV-001 ..): earlier versions of a career, going back to one,
// deleting, a disk that is full, a power cut at any write, a game that is killed,
// and damaged files.
//
// Standalone harness in the project's test style: every case prints [PASS] or
// [FAIL] with its id, and the exit code is the number of failures.
// Pass a test directory as argv[1] and optionally ids (SV-001,SV-004) as argv[2].

#include "../../src/application/career/career_runtime.h"
#include "../../src/application/career/career_service.h"
#include "../../src/application/career/save_copies.h"
#include "../../src/core/calendar/civil_calendar.h"
#include "../../src/core/hash/fnv1a.h"
#include "../../src/core/platform/utf8_path.h"
#include "../../src/persistence/career/career_schema.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../support/fault_disk.h"
#include "../support/older_saves.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace greenlight;
namespace fs = std::filesystem;
namespace cal = core::calendar;
namespace dc = domain::career;
namespace ac = application::career;
namespace pc = persistence::career;
namespace sq = persistence::sqlite;
namespace plat = core::platform;
using persistence::sqlite::SqliteConnection;
using tests::FaultDisk;

namespace
{
    fs::path g_test_dir;
    std::string g_only;
    std::string g_program;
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

    std::string n(std::int64_t v) { return std::to_string(v); }
    std::string u8(const fs::path& p) { return plat::utf8_from_path(p); }

    fs::path fresh_dir(const std::string& name)
    {
        const fs::path p = g_test_dir / name;
        std::error_code ec;
        fs::remove_all(p, ec);
        fs::create_directories(p, ec);
        return p;
    }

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

    std::int64_t day_of(std::int64_t days) { return cal::minute_from_date(cal::CivilDate{2026, 1U, 1U}) + days * kDay; }

    ac::CommandResult advance(ac::CareerService& svc, std::int64_t target, const std::string& id = std::string())
    {
        ac::CareerCommand c;
        c.command_id = id.empty() ? "adv-" + n(++g_command_counter) : id;
        c.kind = ac::CommandKind::AdvanceTo;
        c.target_minute = target;
        return svc.execute(c);
    }

    bool advance_to(ac::CareerService& svc, std::int64_t target, std::string& why)
    {
        const ac::CommandResult r = advance(svc, target);
        CHECK(r.ok && r.status == "completed", "advance: " + r.status + " " + r.error + " " + r.technical);
        return true;
    }

    std::uint64_t fingerprint_of(ac::CareerService& svc)
    {
        std::uint64_t f = 0ULL;
        svc.fingerprint(f, nullptr);
        return f;
    }

    std::uint64_t fingerprint_of(const fs::path& file)
    {
        SqliteConnection c;
        pc::FingerprintReport report;
        if (!c.open(u8(file)) || !pc::compute_career_fingerprint(c, pc::FingerprintOptions::world_state(), report, nullptr)) return 0ULL;
        return report.fingerprint;
    }

    pc::CareerState state_of(ac::CareerService& svc)
    {
        pc::CareerState s;
        svc.read_state(s, nullptr);
        return s;
    }

    std::string text_scalar(SqliteConnection& conn, const std::string& sql)
    {
        std::string v;
        conn.query_text(sql.c_str(), v);
        return v;
    }

    void copy_tree(const fs::path& from, const fs::path& to)
    {
        std::error_code ec;
        fs::remove_all(to, ec);
        fs::copy(from, to, fs::copy_options::recursive, ec);
    }

    std::set<std::string> files_in(const fs::path& dir)
    {
        std::set<std::string> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        {
            if (it->is_regular_file()) out.insert(u8(fs::relative(it->path(), dir)));
        }
        return out;
    }

    std::string read_bytes(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    void write_bytes(const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary | std::ios::trunc) << bytes; }

    /** Copies at every occasion, as fast as they can be made. */
    ac::CopyRules at_once()
    {
        ac::CopyRules r;
        r.every_seconds = 0;
        r.spare_bytes = 0;
        return r;
    }

    std::vector<ac::SaveCopy> of_kind(const std::vector<ac::SaveCopy>& all, ac::CopyKind kind)
    {
        std::vector<ac::SaveCopy> out;
        for (const auto& c : all)
        {
            if (c.kind == kind) out.push_back(c);
        }
        return out;
    }

    /** Files that must never be left lying about. */
    bool tidy(const fs::path& root, std::string& why)
    {
        for (const std::string& f : files_in(root))
        {
            CHECK(f.find(".backup_tmp.") == std::string::npos && f.find(".ready") == std::string::npos && f.find(".creating") == std::string::npos &&
                      f.find(".import-") == std::string::npos && f.find(".deleted") == std::string::npos,
                  "left behind: " + f);
        }
        return true;
    }

    /** One small career that many cases begin with: forty days old, closed. Made once. */
    struct Base
    {
        fs::path root;
        std::string uuid;
        std::uint64_t at_40 = 0ULL;
        std::uint64_t at_100 = 0ULL; // where an undisturbed game is sixty days later
    };

    const Base& base()
    {
        static const Base b = []
        {
            Base x;
            x.root = fresh_dir("base");
            std::string e;
            {
                ac::CareerService svc(x.root);
                if (!svc.create_career(tiny_setup(), x.uuid, &e)) std::printf("       base: %s\n", e.c_str());
                advance(svc, day_of(40));
                x.at_40 = fingerprint_of(svc);
            }
            const fs::path other = fresh_dir("base_100");
            copy_tree(x.root, other);
            ac::CareerService svc(other);
            svc.open_career(x.uuid, &e);
            advance(svc, day_of(100));
            x.at_100 = fingerprint_of(svc);
            return x;
        }();
        return b;
    }

    fs::path from_base(const std::string& name)
    {
        const fs::path root = g_test_dir / name;
        copy_tree(base().root, root);
        return root;
    }

    // ------------------------------------------------------------------ copies

    bool sv001_kept(std::string& why)
    {
        const fs::path root = from_base("sv001");
        const std::string id = base().uuid;
        std::string e;
        ac::CareerService svc(root);
        CHECK(svc.open_career(id, &e) && !svc.copy_keeper().running() && ac::CareerService::list_copies(root, id).empty(), "nothing is copied unless asked for: " + e);
        svc.close_career();

        svc.keep_copies(at_once());
        CHECK(svc.open_career(id, &e), e);
        svc.copy_keeper().wait_until_idle();
        std::vector<ac::SaveCopy> copies = ac::CareerService::list_copies(root, id);
        CHECK(copies.size() == 1U && copies[0].kind == ac::CopyKind::Automatic && copies[0].readable && copies[0].studio_name == "Lantern Hall Pictures" && copies[0].current_minute == day_of(40) &&
                  copies[0].current_date == cal::format_date(cal::date_from_minute(day_of(40))) && copies[0].size_bytes > 100'000,
              "opening a career keeps a copy of it");
        const std::int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        CHECK(now - copies[0].made_unix >= 0 && now - copies[0].made_unix < 60, "made just now: " + n(copies[0].made_unix));
        const fs::path file = ac::save_copy_path(root / id, copies[0].file);
        CHECK(pc::validate_career_file(u8(file)).ok && fingerprint_of(file) == base().at_40, "it is the whole career");
        CHECK(svc.copy_keeper().report().state == ac::CopyState::Made && svc.copy_keeper().report().made == 1, "and the game knows");

        svc.close_career();
        CHECK(svc.open_career(id, &e), e);
        svc.copy_keeper().wait_until_idle();
        CHECK(ac::CareerService::list_copies(root, id).size() == 1U, "no second copy of the same");
        REQUIRE(advance_to(svc, day_of(45), why));
        svc.copy_keeper().wait_until_idle();
        copies = ac::CareerService::list_copies(root, id);
        CHECK(copies.size() == 2U && copies[0].current_minute == day_of(45), "what has changed is copied while it is played");
        const auto listed = ac::CareerService::list_careers(root);
        CHECK(listed.size() == 1U && listed[0].copies == 2 && listed[0].copies_bytes == copies[0].size_bytes + copies[1].size_bytes, "the list of careers counts them");

        // The usual rules: at most one in half an hour of play.
        svc.close_career();
        svc.keep_copies(ac::CopyRules());
        CHECK(svc.open_career(id, &e), e);
        REQUIRE(advance_to(svc, day_of(50), why));
        svc.copy_keeper().wait_until_idle();
        CHECK(ac::CareerService::list_copies(root, id).size() == 2U && svc.copy_keeper().report().made == 0, "too early for another one");
        return tidy(root, why);
    }

    bool sv002_while_it_runs(std::string& why)
    {
        const fs::path root = from_base("sv002");
        const std::string id = base().uuid;
        std::string e;
        ac::CopyRules rules = at_once();
        rules.pages_per_step = 5; // slow, so that a lot is written meanwhile
        rules.most_automatic = 1'000;
        ac::CareerService svc(root);
        svc.keep_copies(rules);
        CHECK(svc.open_career(id, &e), e);
        for (int d = 41; d <= 100; ++d)
        {
            REQUIRE(advance_to(svc, day_of(d), why));
            if (d % 10 == 0) svc.copy_keeper().wait_until_idle(); // at least six copies, on a busy computer too
        }
        CHECK(fingerprint_of(svc) == base().at_100, "the copies do not change the world");
        svc.close_career();

        const std::vector<ac::SaveCopy> copies = ac::CareerService::list_copies(root, id);
        CHECK(copies.size() >= 6U, n(static_cast<std::int64_t>(copies.size())) + " copies");
        const fs::path again = from_base("sv002_again");
        ac::CareerService other(again);
        CHECK(other.open_career(id, &e), e);
        for (auto c = copies.rbegin(); c != copies.rend(); ++c) // the oldest first
        {
            const fs::path file = ac::save_copy_path(root / id, c->file);
            const pc::CareerFileCheck check = pc::validate_career_file(u8(file));
            CHECK(c->readable && check.ok, "a copy made while the career was written: " + check.error);
            if ((c->current_minute - day_of(0)) % kDay != 0) continue; // of a moment in the middle of a day
            REQUIRE(advance_to(other, c->current_minute, why));
            CHECK(fingerprint_of(file) == fingerprint_of(other), "is the world of its day, " + c->current_date);
        }
        std::printf("       %zu copies in 60 days\n", copies.size());
        return true;
    }

    bool sv003_how_many(std::string& why)
    {
        const fs::path dir = fresh_dir("sv003") / "00000000-0000-4000-8000-000000000001";
        fs::create_directories(dir / "backups");
        const auto put = [&](const std::string& name, std::size_t bytes) { write_bytes(dir / "backups" / name, std::string(bytes, 'x')); };
        const auto names = [&] { return files_in(dir / "backups"); };
        for (int k = 1; k <= 5; ++k) put("auto_2026_12_0" + n(k) + "T10_00_00Z.sqlite3", 1000);
        for (int k = 1; k <= 3; ++k) put("replaced_2026_11_0" + n(k) + "T10_00_00Z.sqlite3", 1000);
        for (int k = 1; k <= 3; ++k) put("damaged_2026_11_0" + n(k) + "T10_00_00Z.sqlite3", 1000);
        put("pre_migration_2026_10_01T10_00_00Z.sqlite3", 1000);
        put("damaged_2026_11_01T10_00_00Z.sqlite3-wal", 10);
        put("my own notes.txt", 5);
        put("auto_2026_12_01.sqlite3", 5);
        const std::vector<ac::SaveCopy> all = ac::list_save_copies(dir, false);
        CHECK(all.size() == 12U && all.front().file == "auto_2026_12_05T10_00_00Z.sqlite3" && all.back().file == "pre_migration_2026_10_01T10_00_00Z.sqlite3", "newest first, and only copies");
        CHECK(all.front().made_unix == 1'796'464'800, "the time is in the name: " + n(all.front().made_unix));

        ac::CopyRules rules;
        ac::trim_save_copies(dir, rules);
        CHECK(names() == (std::set<std::string>{"auto_2026_12_03T10_00_00Z.sqlite3", "auto_2026_12_04T10_00_00Z.sqlite3", "auto_2026_12_05T10_00_00Z.sqlite3", "replaced_2026_11_02T10_00_00Z.sqlite3",
                                                "replaced_2026_11_03T10_00_00Z.sqlite3", "damaged_2026_11_03T10_00_00Z.sqlite3", "pre_migration_2026_10_01T10_00_00Z.sqlite3", "my own notes.txt",
                                                "auto_2026_12_01.sqlite3"}),
              "three automatic ones, two of the others, one damaged; nothing that is not a copy is touched");
        rules.most_bytes = 2'500;
        ac::trim_save_copies(dir, rules);
        CHECK(names().count("auto_2026_12_03T10_00_00Z.sqlite3") == 0U && names().count("auto_2026_12_04T10_00_00Z.sqlite3") == 1U, "large careers keep fewer");
        rules.most_bytes = 10;
        ac::trim_save_copies(dir, rules);
        CHECK(names().size() == 6U && names().count("auto_2026_12_05T10_00_00Z.sqlite3") == 1U && names().count("pre_migration_2026_10_01T10_00_00Z.sqlite3") == 1U, "the newest of each kind always stays");

        // Names come from the player's side of the game. Nothing leads out of the folder.
        write_bytes(dir / "secret.sqlite3", "x");
        for (const char* bad : {"", ".", "..", "../secret.sqlite3", "..\\secret.sqlite3", "auto_../../secret.sqlite3", "auto_2026_12_05T10_00_00Z.sqlite3/..", "secret.sqlite3", "my own notes.txt",
                                "auto_2026_12_05T10_00_00Z_.sqlite3", "auto_2026_12_05T10_00_00Z_x.sqlite3", "auto_2026_13_05T10_00_00Z.sqlite3", "auto_2026_12_09T10_00_00Z.sqlite3"})
        {
            CHECK(ac::save_copy_path(dir, bad).empty(), std::string("refused: ") + bad);
        }
        CHECK(!ac::save_copy_path(dir, "auto_2026_12_05T10_00_00Z.sqlite3").empty(), "a copy is found");
        const fs::path first = ac::new_save_copy_path(dir, ac::CopyKind::BeforeReturn);
        write_bytes(first, "x");
        const fs::path second = ac::new_save_copy_path(dir, ac::CopyKind::BeforeReturn);
        write_bytes(second, "x");
        CHECK(first != second && of_kind(ac::list_save_copies(dir, false), ac::CopyKind::BeforeReturn).size() == 2U, "two in one second");
        return true;
    }

    bool sv018_clock_set_back(std::string& why)
    {
        const fs::path dir = fresh_dir("sv018") / "00000000-0000-4000-8000-000000000001";
        fs::create_directories(dir / "backups");
        CHECK(ac::utc_file_stamp(1'796'464'800) == "2026_12_05T10_00_00Z" && ac::utc_file_stamp(1'830'297'599) == "2027_12_31T23_59_59Z", "the form of a time: " + ac::utc_file_stamp(1'830'297'599));
        // Three versions from before, made while the clock was ahead by an hour and more.
        const std::int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        std::set<std::string> before;
        for (int k = 1; k <= 3; ++k)
        {
            const std::string file = "auto_" + ac::utc_file_stamp(now + 3'600 * k) + ".sqlite3";
            write_bytes(dir / "backups" / file, "x");
            before.insert(file);
        }
        const fs::path fresh = ac::new_save_copy_path(dir, ac::CopyKind::Automatic);
        write_bytes(fresh, "x");
        std::vector<ac::SaveCopy> all = ac::list_save_copies(dir, false);
        CHECK(all.size() == 4U && all[0].file == u8(fresh.filename()) && all[0].made_unix == now + 3'600 * 3 + 1, "a new version is the newest");
        ac::trim_save_copies(dir, ac::CopyRules());
        all = ac::list_save_copies(dir, false);
        CHECK(all.size() == 3U && all[0].file == u8(fresh.filename()) && all.back().file != *before.begin(), "and it is the oldest that goes");
        write_bytes(ac::new_save_copy_path(dir, ac::CopyKind::BeforeReturn), "x");
        CHECK(ac::list_save_copies(dir, false).front().kind == ac::CopyKind::BeforeReturn, "for every kind");
        return true;
    }

    // ------------------------------------------------------------------ going back and deleting

    bool sv004_going_back(std::string& why)
    {
        const fs::path root = from_base("sv004");
        const std::string id = base().uuid;
        std::string e;
        ac::CareerService svc(root);
        svc.keep_copies(at_once());
        CHECK(svc.open_career(id, &e), e);
        svc.copy_keeper().wait_until_idle();
        const std::string first = ac::CareerService::list_copies(root, id).front().file;
        CHECK(!svc.return_to_copy(id, first, &e) && e == "Close the career first." && svc.is_open(), "not while it is played");
        svc.close_career();
        svc.keep_copies(ac::CopyRules()); // no more copies in between
        CHECK(svc.open_career(id, &e), e);
        REQUIRE(advance_to(svc, day_of(70), why));
        const std::uint64_t at_70 = fingerprint_of(svc);
        svc.close_career();

        CHECK(!svc.return_to_copy(id, "auto_2020_01_01T00_00_00Z.sqlite3", &e) && !svc.return_to_copy("nobody", first, &e), "only what is there");
        CHECK(svc.return_to_copy(id, first, &e), "back to day 40: " + e);
        REQUIRE(tidy(root, why));
        const auto kept = of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::BeforeReturn);
        CHECK(kept.size() == 1U && kept[0].current_minute == day_of(70), "what was there is kept");
        CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, "the career is what it was on day 40: " + e);
        REQUIRE(advance_to(svc, day_of(70), why));
        CHECK(fingerprint_of(svc) == at_70, "and goes the same way again");
        REQUIRE(advance_to(svc, day_of(75), why));
        svc.close_career();

        CHECK(svc.return_to_copy(id, kept[0].file, &e), "and forward again to day 70: " + e);
        CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == at_70, "as it was left");
        svc.close_career();
        CHECK(of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::BeforeReturn).size() == 2U, "day 75 is kept too");
        CHECK(svc.delete_copy(id, kept[0].file, &e) && ac::save_copy_path(root / id, kept[0].file).empty() && !svc.delete_copy(id, kept[0].file, &e), "a copy can be thrown away");
        CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == at_70, "which changes nothing for the career");
        return tidy(root, why);
    }

    bool sv005_stopped_between(std::string& why)
    {
        const std::string id = base().uuid;
        std::string e;
        const fs::path root = from_base("sv005");
        std::string file, log;
        {
            // The log of the career ten days on. It is good, and would change any save it is put beside.
            const fs::path other = from_base("sv005_log");
            SqliteConnection keeps; // so that closing does not fold the log in
            ac::CareerService svc(other);
            CHECK(keeps.open(u8(other / id / "career.sqlite3"), false) && svc.open_career(id, &e), e);
            REQUIRE(advance_to(svc, day_of(50), why));
            log = read_bytes(other / id / "career.sqlite3-wal");
            CHECK(log.size() > 10'000U, "a log: " + n(static_cast<std::int64_t>(log.size())));
        }
        {
            ac::CareerService svc(root);
            svc.keep_copies(at_once());
            CHECK(svc.open_career(id, &e), e);
            svc.copy_keeper().wait_until_idle();
            file = ac::CareerService::list_copies(root, id).front().file;
            svc.close_career();
            svc.keep_copies(ac::CopyRules());
            CHECK(svc.open_career(id, &e), e);
            REQUIRE(advance_to(svc, day_of(60), why));
            svc.close_career();
            // The game ends between the two steps: the old career is aside, the new one not yet in place.
            CHECK(!svc.return_to_copy(id, file, &e, true) && !fs::exists(root / id / "career.sqlite3") && fs::exists(root / id / "career.sqlite3.ready"), "stopped in between");
            const auto listed = ac::CareerService::list_careers(root);
            CHECK(listed.size() == 1U && !listed[0].readable && listed[0].studio_name == "Lantern Hall Pictures", "even now the career is listed");
            write_bytes(root / id / "career.sqlite3-wal", log); // and the log of the old save had not been moved yet
        }
        {
            ac::CareerService svc(root); // the next start
            CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, "the next start finishes it: " + e);
            svc.close_career();
            REQUIRE(tidy(root, why));
            CHECK(of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::BeforeReturn).size() == 1U, "and what was there is kept");
        }
        {
            // The game ends before anything was moved: the career stays what it is.
            fs::copy_file(ac::save_copy_path(root / id, file), root / id / "career.sqlite3.ready");
            write_bytes(root / id / "career.sqlite3.ready.backup_tmp.7", "half");
            fs::last_write_time(root / id / "career.sqlite3.ready.backup_tmp.7", fs::file_time_type::clock::now() - std::chrono::hours(2));
            ac::CareerService svc(root);
            REQUIRE(tidy(root, why));
            CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, "nothing has changed: " + e);
        }
        return true;
    }

    bool sv006_damaged(std::string& why)
    {
        const fs::path root = from_base("sv006");
        const std::string id = base().uuid;
        const fs::path career = root / id / "career.sqlite3", saved = root / "saved.glcareer";
        std::string e;
        ac::CareerService svc(root);
        svc.keep_copies(at_once());
        CHECK(svc.open_career(id, &e), e);
        svc.copy_keeper().wait_until_idle();
        CHECK(svc.export_career(u8(saved), &e), e);
        svc.close_career();
        const std::string file = ac::CareerService::list_copies(root, id).front().file;

        const std::string good = read_bytes(career);
        write_bytes(career, good.substr(0, 40'000) + std::string(good.size() - 40'000, '\x5A'));
        auto listed = ac::CareerService::list_careers(root);
        CHECK(listed.size() == 1U && listed[0].copies == 1, "a damaged career is still listed, with its copies");
        const bool opened = svc.open_career(id, &e);
        CHECK(!opened && e == "The save is damaged." && svc.last_trouble() == sq::Trouble::Damaged && !svc.last_technical().empty(), "opening says what is wrong: " + e);
        CHECK(svc.return_to_copy(id, file, &e), "a copy takes its place: " + e);
        CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, e);
        svc.close_career();
        auto aside = of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::Damaged);
        CHECK(aside.size() == 1U && !aside[0].readable, "the damaged file is kept aside");
        CHECK(!svc.return_to_copy(id, aside[0].file, &e) && e == "The save is damaged." && svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, "nobody can go back to that one, and trying costs nothing");
        svc.close_career();
        REQUIRE(tidy(root, why));

        // Not a database at all, and a file the player had saved. Before T7.5 the import was refused.
        write_bytes(career, std::string(50'000, 'z'));
        listed = ac::CareerService::list_careers(root);
        CHECK(listed.size() == 1U && !listed[0].readable && listed[0].studio_name == "Lantern Hall Pictures" && listed[0].error == "The save is damaged.", "its name comes from a copy");
        std::error_code ec;
        fs::permissions(saved, fs::perms::owner_write, fs::perm_options::remove, ec);
        const ac::ImportResult r = svc.import_career(u8(saved), true);
        fs::permissions(saved, fs::perms::owner_write, fs::perm_options::add, ec);
        CHECK(r.ok && svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, "a saved file can be imported over a damaged career, a write-protected one too: " + r.error);
        CHECK(advance(svc, day_of(41)).ok, "and it can be played");
        svc.close_career();
        CHECK(of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::Damaged).size() == 1U, "only the last damaged file is kept");

        // Gone altogether.
        fs::remove(career);
        listed = ac::CareerService::list_careers(root);
        CHECK(listed.size() == 1U && !listed[0].readable && listed[0].error == "The save is missing." && listed[0].studio_name == "Lantern Hall Pictures", "a missing career is listed as long as there are copies");
        CHECK(!svc.import_career(u8(saved), false).ok, "its copies are a reason to ask first");
        CHECK(svc.return_to_copy(id, file, &e) && svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, "and comes back: " + e);
        svc.close_career();
        return tidy(root, why);
    }

    bool sv007_deleting(std::string& why)
    {
        const fs::path root = from_base("sv007");
        const std::string id = base().uuid;
        std::string e, second;
        {
            ac::CareerService svc(root);
            svc.keep_copies(at_once());
            CHECK(svc.create_career(tiny_setup(7U), second, &e), e);
            CHECK(!svc.delete_career(second, &e) && e == "Close the career first.", "not while it is played: " + e);
            svc.close_career();
            CHECK(svc.open_career(id, &e), e);
            svc.copy_keeper().wait_until_idle();
            svc.close_career();
            for (const char* bad : {"", "..", "../sv007", "nobody", "00000000-0000-4000-8000-000000000009"}) CHECK(!svc.delete_career(bad, &e), std::string("refused: ") + bad);
            CHECK(ac::CareerService::list_careers(root).size() == 2U, "both are there");
            {
                SqliteConnection somebody; // another program that has the career open
                CHECK(somebody.open(u8(root / id / "career.sqlite3"), false) && text_scalar(somebody, "SELECT uuid FROM career;") == id, "open");
#if defined(_WIN32)
                CHECK(!svc.delete_career(id, &e) && ac::CareerService::list_copies(root, id).size() == 1U && svc.open_career(id, &e), "a career in use is not touched, nor its copies: " + e);
                svc.close_career();
#endif
            }
            CHECK(svc.delete_career(id, &e), e);
            CHECK(!fs::exists(root / id) && ac::CareerService::list_careers(root).size() == 1U && ac::CareerService::list_careers(root)[0].uuid == second, "gone with everything, and the other one stays");
            CHECK(!svc.open_career(id, &e) && !svc.delete_career(id, &e), "it cannot be opened or deleted again");
            CHECK(svc.open_career(second, &e), "the other career: " + e);
        }
        // The game ends in the middle of it.
        CHECK(!ac::delete_save(root / second, &e, true) && fs::exists(root / second / "backups") && ac::CareerService::list_careers(root).empty(), "half deleted is not listed");
        {
            ac::CareerService next(root);
            CHECK(!fs::exists(root / second), "the next start finishes it");
        }
        // Half deleted, and then the same career is imported again: it stays.
        const fs::path again = from_base("sv007_again"), saved = again / "saved.glcareer";
        fs::copy_file(again / id / "career.sqlite3", saved);
        {
            ac::CareerService svc(again);
            CHECK(!ac::delete_save(again / id, &e, true), "stopped half way");
            const ac::ImportResult r = svc.import_career(u8(saved), false);
            CHECK(r.ok && r.uuid == id && !ac::save_is_going(again / id), "nothing of the old one is in the way: " + r.error);
        }
        ac::CareerService next(again);
        CHECK(next.open_career(id, &e) && fingerprint_of(next) == base().at_40, "and the next start does not delete it: " + e);
        return true;
    }

    // ------------------------------------------------------------------ a full disk

    bool sv008_full_while_playing(std::string& why)
    {
        const std::string id = base().uuid;
        FaultDisk& disk = FaultDisk::get();
        int stopped = 0, same = 0, stopped_later = 0;
        for (int k = 0; k < 24; ++k)
        {
            disk.reset();
            const fs::path root = from_base("sv008");
            std::string e;
            ac::CareerService svc(root);
            if (k % 2 == 1) svc.keep_copies(at_once()); // the copies want room as well
            CHECK(svc.open_career(id, &e), e);
            disk.set_room(9'000LL * (k + 1) * (k + 1));
            const pc::CareerState before = state_of(svc);
            ac::CommandResult r = advance(svc, day_of(100), "the-same");
            if (!r.ok)
            {
                ++stopped;
                CHECK(r.status == "failed" && r.error_code == "disk_full" && r.error == "There is no room left on this device." && !r.technical.empty(), "in plain words: " + r.error_code + " " + r.error);
                const pc::CareerState now = state_of(svc);
                CHECK(now.current_minute >= before.current_minute && now.revision >= before.revision && text_scalar(svc.writer(), "PRAGMA quick_check(1);") == "ok", "what was reached stays");
                r = advance(svc, day_of(100), "the-same");
                CHECK(r.ok || r.error_code == "disk_full", "asking again changes nothing: " + r.error);
                // Another start of the game with the disk still full.
                svc.close_career();
                CHECK(svc.open_career(id, &e) || svc.last_trouble() == sq::Trouble::DiskFull, "opening on a full disk: " + e);
                if (svc.is_open()) CHECK(state_of(svc).revision >= now.revision, "nothing is lost by closing");
                else ++stopped_later;
            }
            svc.copy_keeper().stop();
            disk.set_room(-1);
            if (!svc.is_open()) CHECK(svc.open_career(id, &e), "with room again: " + e);
            r = advance(svc, day_of(100), "the-same");
            CHECK(r.ok, "and on it goes: " + r.error + " " + r.technical);
            same += fingerprint_of(svc) == base().at_100 ? 1 : 0;
            svc.close_career();
            REQUIRE(tidy(root, why));
        }
        CHECK(stopped >= 6 && same == 24, n(stopped) + " runs were stopped, " + n(same) + " of 24 end in the undisturbed world");
        std::printf("       %d of 24 runs were stopped by a full disk (%d could not be opened until there was room); all end in the same world\n", stopped, stopped_later);
        return true;
    }

    bool sv009_full_elsewhere(std::string& why)
    {
        const std::string id = base().uuid;
        FaultDisk& disk = FaultDisk::get();
        std::map<std::string, int> refused, done;
        const auto note = [&](const char* what, bool ok, ac::CareerService& svc, const std::string& e)
        {
            ++(ok ? done : refused)[what];
            CHECK(ok || (svc.last_trouble() == sq::Trouble::DiskFull && e == "There is no room left on this device."), std::string(what) + ": " + e + " / " + svc.last_technical());
            return true;
        };
        for (int k = 0; k < 12; ++k)
        {
            std::string e, uuid;
            const std::int64_t room = 240'000LL * k;
            { // a new career
                disk.reset();
                const fs::path root = fresh_dir("sv009_new");
                ac::CareerService svc(root);
                disk.set_room(room);
                const bool ok = svc.create_career(tiny_setup(), uuid, &e);
                REQUIRE(note("create", ok, svc, e));
                CHECK(ok == svc.is_open(), "open only when it was made");
                svc.close_career();
                CHECK(ok || files_in(root).empty(), "nothing is left of a career that could not be made");
            }
            { // saving a copy over an older one
                disk.reset();
                const fs::path root = from_base("sv009_export"), file = g_test_dir / "sv009.glcareer";
                ac::CareerService svc(root);
                CHECK(svc.open_career(id, &e), e);
                write_bytes(file, "an older copy");
                disk.set_room(room);
                const bool ok = svc.export_career(u8(file), &e);
                REQUIRE(note("export", ok, svc, e));
                CHECK(ok ? pc::validate_career_file(u8(file)).ok : read_bytes(file) == "an older copy", "a whole new one or the old one");
            }
            { // the automatic copy, and going back
                disk.reset();
                const fs::path root = from_base("sv009_back");
                ac::CareerService svc(root);
                svc.keep_copies(at_once());
                CHECK(svc.open_career(id, &e), e);
                svc.copy_keeper().wait_until_idle();
                REQUIRE(advance_to(svc, day_of(41), why));
                svc.copy_keeper().wait_until_idle();
                const auto copies = ac::CareerService::list_copies(root, id);
                disk.set_room(room);
                const ac::CommandResult r = advance(svc, day_of(42));
                svc.copy_keeper().wait_until_idle();
                const ac::CopyReport report = svc.copy_keeper().report();
                if (r.ok) ++(report.state == ac::CopyState::NoRoom ? refused : done)["copy"];
                CHECK(!r.ok || report.state == ac::CopyState::NoRoom || report.state == ac::CopyState::Made, "the copy: " + report.error);
                CHECK(ac::CareerService::list_copies(root, id).size() >= copies.size(), "no older copy is given up for one that failed");
                svc.close_career();
                disk.set_room(room);
                const std::uint64_t now = fingerprint_of(root / id / "career.sqlite3");
                const bool ok = svc.return_to_copy(id, copies.back().file, &e);
                REQUIRE(note("return", ok, svc, e));
                disk.set_room(-1);
                CHECK(fingerprint_of(root / id / "career.sqlite3") == (ok ? base().at_40 : now), "the earlier version or the present one, nothing in between");
                REQUIRE(tidy(root, why));
            }
        }
        for (int k = 0; k < 16; ++k)
        { // an older save that has to be brought up to date
            disk.reset();
            const fs::path root = from_base("sv009_old");
            std::string e;
            {
                SqliteConnection c;
                CHECK(c.open(u8(root / id / "career.sqlite3")) && older_saves::remove_businesses(c, &why), "schema 21: " + why);
                c.execute("PRAGMA wal_checkpoint(TRUNCATE);");
            }
            ac::CareerService svc(root);
            const auto size = static_cast<std::int64_t>(fs::file_size(root / id / "career.sqlite3"));
            const std::int64_t room = k < 8 ? size * k / 6 : size + 150'000LL + 100'000LL * (k - 7); // the update wants a few hundred KB more than the save, so this ends on both sides of it
            disk.set_room(room);
            const bool ok = svc.open_career(id, &e);
            REQUIRE(note("update", ok, svc, e));
            svc.close_career();
            disk.set_room(-1);
            CHECK(svc.open_career(id, &e), "with room it is brought up to date: " + e);
            const ac::CommandResult r = advance(svc, day_of(60));
            CHECK(r.ok, "and goes on: " + r.error);
            svc.close_career();
            REQUIRE(tidy(root, why));
        }
        std::string text;
        for (const char* what : {"create", "export", "copy", "return", "update"})
        {
            CHECK(refused[what] > 0 && done[what] > 0, std::string(what) + " was both refused and done");
            text += std::string(text.empty() ? "" : ", ") + what + " " + n(refused[what]) + " of " + n(refused[what] + done[what]);
        }
        std::printf("       stopped by a full disk: %s\n", text.c_str());
        return true;
    }

    // ------------------------------------------------------------------ power cuts and a killed game

    bool sv010_power(std::string& why)
    {
        const std::string id = base().uuid;
        FaultDisk& disk = FaultDisk::get();
        int cuts = 0, runs = 0;
        for (int k = 0; k < 36; ++k)
        {
            disk.reset();
            const fs::path root = from_base("sv010");
            std::string e;
            pc::CareerState last;
            {
                ac::CareerService svc(root);
                if (k % 3 == 0) svc.keep_copies(at_once());
                CHECK(svc.open_career(id, &e), e);
                last = state_of(svc);
                disk.cut_power(1 + k * k * 2);
                for (int d = 45; d <= 100; d += 5)
                {
                    const ac::CommandResult r = advance(svc, day_of(d), "to-" + n(d));
                    if (!r.ok) break;
                    last.revision = r.revision;
                    last.current_minute = r.current_minute;
                }
            }
            if (disk.dead()) ++cuts;
            disk.power_back(static_cast<std::uint64_t>(k) * 7919U + 1U);
            const std::uint64_t unsynced = static_cast<std::uint64_t>(k);

            ac::CareerService svc(root);
            CHECK(svc.open_career(id, &e), "after power cut " + n(static_cast<std::int64_t>(unsynced)) + ": " + e + " " + svc.last_technical());
            const pc::CareerState now = state_of(svc);
            CHECK(now.revision >= last.revision && now.current_minute >= last.current_minute, "whatever the player was told is saved: " + n(now.revision) + " of " + n(last.revision));
            CHECK(text_scalar(svc.writer(), "PRAGMA integrity_check(1);") == "ok", "whole");
            for (int d = 45; d <= 100; d += 5)
            {
                if (day_of(d) < now.current_minute) continue;
                const ac::CommandResult r = advance(svc, day_of(d), "to-" + n(d)); // the same commands: what was done is not done twice
                CHECK(r.ok, r.error);
            }
            CHECK(fingerprint_of(svc) == base().at_100, "the world goes on as if nothing had happened");
            svc.close_career();
            for (const auto& c : ac::CareerService::list_copies(root, id)) CHECK(c.readable && pc::validate_career_file(u8(ac::save_copy_path(root / id, c.file))).ok, "every copy is whole");
            ++runs;
        }
        CHECK(cuts >= 20, n(cuts) + " power cuts");
        std::printf("       %d power cuts in %d runs: nothing was lost\n", cuts, runs);
        return true;
    }

    bool sv011_power_elsewhere(std::string& why)
    {
        const std::string id = base().uuid;
        FaultDisk& disk = FaultDisk::get();
        int cuts = 0;
        for (int k = 0; k < 30; ++k)
        {
            disk.reset();
            const fs::path root = from_base("sv011");
            std::string e, uuid = id;
            {
                SqliteConnection c;
                CHECK(c.open(u8(root / id / "career.sqlite3")) && older_saves::remove_businesses(c, &why), "schema 21: " + why);
            }
            std::uint64_t before = fingerprint_of(root / id / "career.sqlite3");
            CHECK(before != 0ULL, "a fingerprint");
            const int what = k % 3;
            std::string copy;
            if (what == 1)
            {
                fs::create_directories(root / id / "backups");
                copy = "auto_2026_12_05T10_00_00Z.sqlite3";
                fs::copy_file(root / id / "career.sqlite3", root / id / "backups" / copy);
            }
            {
                ac::CareerService svc(root);
                disk.cut_power(1 + k * k / 2);
                if (what == 0) svc.open_career(id, &e);                // the save is brought up to date
                else if (what == 1) svc.return_to_copy(id, copy, &e);  // an earlier version takes its place
                else svc.create_career(tiny_setup(9U), uuid, &e);      // a second career is made
            }
            cuts += disk.dead() ? 1 : 0;
            disk.power_back(static_cast<std::uint64_t>(k) * 104729U + 3U);
            ac::CareerService svc(root);
            CHECK(svc.open_career(id, &e), std::string("the career opens after a power cut: ") + e + " " + svc.last_technical());
            CHECK(advance(svc, day_of(50)).ok && text_scalar(svc.writer(), "PRAGMA integrity_check(1);") == "ok", "and goes on");
            svc.close_career();
            for (const auto& l : ac::CareerService::list_careers(root)) CHECK(l.readable, "every career in the list can be read: " + l.error);
        }
        CHECK(cuts >= 15, n(cuts) + " power cuts");
        std::printf("       %d power cuts while a save was updated, exchanged or made\n", cuts);
        return true;
    }

    /** The other half of SV-012: plays until it is killed from inside, without closing anything. */
    int play_until_killed(const std::string& root, const std::string& uuid, int events)
    {
        ac::CareerService svc(plat::path_from_utf8(root));
        svc.keep_copies(at_once());
        std::string e;
        if (!svc.open_career(uuid, &e)) return 3;
        int seen = 0;
        for (int d = 45; d <= 400; d += 5)
        {
            ac::CareerCommand c;
            c.command_id = "kill-" + n(d);
            c.target_minute = day_of(d);
            const ac::CommandResult r = svc.execute(c, nullptr, [&](std::int64_t, std::int64_t) {
                if (++seen >= events) std::_Exit(9);
            });
            if (!r.ok) return 4;
        }
        return 0;
    }

    bool sv012_killed(std::string& why)
    {
        const std::string id = base().uuid;
        for (int k = 0; k < 6; ++k)
        {
            const fs::path root = from_base("sv012");
            const std::string inner = "\"" + g_program + "\" --play-until-killed \"" + u8(root) + "\" " + id + " " + n(3 + k * 45);
#if defined(_WIN32)
            const std::string line = "\"" + inner + "\""; // cmd takes the outer quotation marks away
#else
            const std::string line = inner;
#endif
            const int code = std::system(line.c_str());
            CHECK(code == 9 || code == 9 * 256, "the game was killed: " + n(code));
            ac::CareerService svc(root);
            std::string e;
            CHECK(svc.open_career(id, &e), "it opens again: " + e);
            const std::int64_t reached = state_of(svc).current_minute;
            CHECK(text_scalar(svc.writer(), "PRAGMA integrity_check(1);") == "ok" && reached >= day_of(40), "whole");
            if (reached <= day_of(100))
            {
                REQUIRE(advance_to(svc, day_of(100), why));
                CHECK(fingerprint_of(svc) == base().at_100, "and the world goes on the same way");
            }
            svc.close_career();
            for (const auto& c : ac::CareerService::list_copies(root, id)) CHECK(c.readable, "a finished copy can be read");
        }
        return true;
    }

    // ------------------------------------------------------------------ damaged files

    bool sv013_flipped(std::string& why)
    {
        const std::string id = base().uuid;
        const std::string good = read_bytes(base().root / id / "career.sqlite3");
        {
            // One word that no column may hold: SQLite does not see it through a read-only connection.
            const fs::path root = from_base("sv013");
            const std::string file = u8(root / id / "career.sqlite3");
            CHECK(pc::validate_career_file(file).ok, "the save is whole");
            {
                SqliteConnection c;
                CHECK(c.open(file) && c.execute("PRAGMA ignore_check_constraints=1;") && c.execute("UPDATE company SET is_player=7 WHERE id=(SELECT max(id) FROM company);"), "a value that cannot be: " + c.last_error());
            }
            const pc::CareerFileCheck check = pc::validate_career_file(file);
            CHECK(!check.ok && check.error.find("CHECK constraint") != std::string::npos, "is found: " + check.error);
            std::string e;
            ac::CareerService svc(root);
            svc.keep_copies(at_once());
            CHECK(svc.open_career(id, &e), e);
            svc.copy_keeper().wait_until_idle();
            CHECK(svc.copy_keeper().report().state == ac::CopyState::Damaged, "and the player is told: " + n(static_cast<int>(svc.copy_keeper().report().state)));
        }
        std::uint64_t x = 5ULL;
        int noticed = 0, played = 0, refused = 0, imported = 0;
        for (int k = 0; k < 40; ++k)
        {
            const fs::path root = from_base("sv013");
            std::string e;
            ac::CareerService svc(root);
            svc.keep_copies(at_once());
            CHECK(svc.open_career(id, &e), e);
            svc.copy_keeper().wait_until_idle();
            svc.close_career();
            const std::size_t copies = ac::CareerService::list_copies(root, id).size();
            CHECK(copies == 1U, "a good copy");

            std::string bad = good;
            for (int i = 0; i < (1 << (k % 8)); ++i)
            {
                x = core::hash::splitmix64(x);
                bad[static_cast<std::size_t>((x >> 8U) % bad.size())] ^= static_cast<char>(1U + (x & 0x7FU));
            }
            write_bytes(root / id / "career.sqlite3", bad);
            write_bytes(root / "bad.glcareer", bad);
            const bool sound = pc::validate_career_file(u8(root / "bad.glcareer")).ok;

            if (svc.open_career(id, &e))
            {
                ++played;
                const ac::CommandResult r = advance(svc, day_of(47));
                CHECK(r.ok || r.error_code == "save_damaged" || r.error_code == "advance_failed", "playing on: " + r.error_code + " " + r.error);
                svc.copy_keeper().wait_until_idle();
                const ac::CopyReport report = svc.copy_keeper().report();
                if (report.state == ac::CopyState::Damaged) ++noticed;
                CHECK(sound ? report.state == ac::CopyState::Made || !r.ok : report.state == ac::CopyState::Damaged, "every damage that can be found is found by the copy: " + n(static_cast<int>(report.state)) + " " + report.error);
                svc.close_career();
            }
            else
            {
                ++refused;
            }
            bool still = false;
            for (const auto& c : ac::CareerService::list_copies(root, id)) still = still || (c.readable && fingerprint_of(ac::save_copy_path(root / id, c.file)) == base().at_40);
            CHECK(still, "the good copy is still there");

            const fs::path other = fresh_dir("sv013_import");
            ac::CareerService importer(other);
            const ac::ImportResult r = importer.import_career(u8(root / "bad.glcareer"), true);
            CHECK(r.ok == sound && (r.ok || r.error == "This file is damaged." || r.error.find("game") != std::string::npos), "an import says so: " + r.error);
            CHECK(r.ok || files_in(other).empty(), "and leaves nothing");
            imported += r.ok ? 1 : 0;
        }
        CHECK(noticed > 0 && refused > 0, "damage is found when a career is opened or copied");
        std::printf("       40 damaged saves: %d did not open, %d opened (%d of them reported as damaged by the copy); %d changed so little that they are still whole\n", refused, played, noticed, imported);
        return true;
    }

    bool sv014_rubbish(std::string& why)
    {
        const fs::path root = from_base("sv014");
        const std::string id = base().uuid, half = "00000000-0000-4000-8000-000000000003", young = "00000000-0000-4000-8000-000000000004";
        const auto old_time = fs::file_time_type::clock::now() - std::chrono::hours(3);
        const auto put = [&](const fs::path& p, bool old)
        {
            fs::create_directories(p.parent_path());
            write_bytes(p, "half a file");
            if (old) fs::last_write_time(p, old_time);
        };
        put(root / half / "career.sqlite3.creating", true);
        put(root / young / "career.sqlite3.creating", false);
        put(root / ".import-1.sqlite3", true);
        put(root / ".import-2.sqlite3", false);
        put(root / id / "backups" / "auto_2026_12_05T10_00_00Z.sqlite3.backup_tmp.3", true);
        put(root / "notes.txt", true);
        put(root / "a folder of the player" / "career.sqlite3.creating", true);
        ac::CareerService svc(root);
        CHECK(!fs::exists(root / half) && !fs::exists(root / ".import-1.sqlite3") && files_in(root / id) == std::set<std::string>{"career.sqlite3"}, "what an earlier run left half written is gone");
        CHECK(fs::exists(root / young / "career.sqlite3.creating") && fs::exists(root / ".import-2.sqlite3"), "what is new may belong to a game that runs");
        CHECK(fs::exists(root / "notes.txt") && fs::exists(root / "a folder of the player" / "career.sqlite3.creating"), "what is not the game's stays");
        std::string e;
        CHECK(svc.open_career(id, &e) && fingerprint_of(svc) == base().at_40, e);
        return true;
    }

    // ------------------------------------------------------------------ the game's side

    bool wait_for_job(ac::CareerRuntime& rt, ac::CareerJob job, ac::CareerJobResult& out, std::string& why)
    {
        const std::uint64_t id = rt.submit(std::move(job));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (std::chrono::steady_clock::now() < deadline)
        {
            for (auto& r : rt.poll())
            {
                if (r.job_id != id) continue;
                out = std::move(r);
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        why = "a job timed out";
        return false;
    }

    bool sv015_runtime(std::string& why)
    {
        const fs::path root = from_base("sv015");
        const std::string id = base().uuid;
        ac::CareerRuntime rt(root, at_once());
        ac::CareerJobResult r;
        const auto job = [&](ac::CareerJobKind kind, const std::string& path = std::string())
        {
            ac::CareerJob j;
            j.kind = kind;
            j.uuid = id;
            j.path = path;
            return j;
        };
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::Open), r, why));
        CHECK(r.ok && rt.snapshot().open && rt.snapshot().free_bytes > 0, "open, and it knows how much room there is: " + r.error);
        pc::PageRequest page;
        page.kind = "events";
        CHECK(rt.page(page).ok, "the pages read");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (rt.snapshot().copy.made == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        CHECK(rt.snapshot().copy.made == 1 && rt.snapshot().copy.state == ac::CopyState::Made, "the copy is reported without a job");
        const std::string file = ac::CareerService::list_copies(root, id).front().file;
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::ReturnToCopy, file), r, why));
        CHECK(!r.ok && r.error == "Close the career first." && r.error_code.empty() && rt.snapshot().open && rt.page(page).ok, "refused while it is open, and nothing is disturbed");
        ac::CareerJob move;
        move.command.command_id = "sv015";
        move.command.target_minute = day_of(48);
        REQUIRE(wait_for_job(rt, move, r, why));
        CHECK(r.ok, r.error);
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::Close), r, why));
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::ReturnToCopy, file), r, why));
        CHECK(r.ok && r.uuid == id, r.error);
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::Open), r, why));
        CHECK(r.ok && rt.snapshot().summary.current_minute == day_of(40) && rt.page(page).ok, "back on day 40, and the pages read the new file");
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::Close), r, why));
        const auto kept = of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::BeforeReturn);
        CHECK(kept.size() == 1U, "the later version is kept");
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::DeleteCopy, kept[0].file), r, why));
        CHECK(r.ok && of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::BeforeReturn).empty(), r.error);
        write_bytes(root / id / "career.sqlite3", std::string(20'000, 'z'));
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::Open), r, why));
        CHECK(!r.ok && r.error_code == "save_damaged" && !r.technical.empty(), "a code for the page: " + r.error_code + " " + r.error);
        REQUIRE(wait_for_job(rt, job(ac::CareerJobKind::DeleteCareer), r, why));
        CHECK(r.ok && ac::CareerService::list_careers(root).empty(), r.error);
        return true;
    }

    bool sv016_closing_is_quick(std::string& why)
    {
        const fs::path root = from_base("sv016");
        const std::string id = base().uuid;
        std::string e;
        ac::CopyRules rules = at_once();
        rules.pages_per_step = 1; // as slow as the copy of a very large career
        double longest = 0.0;
        for (int k = 0; k < 10; ++k)
        {
            ac::CareerService svc(root);
            svc.keep_copies(rules);
            CHECK(svc.open_career(id, &e), e);
            std::this_thread::sleep_for(std::chrono::milliseconds(k));
            const auto started = std::chrono::steady_clock::now();
            svc.copy_keeper().stop();
            longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
            svc.close_career();
            REQUIRE(tidy(root, why));
        }
        CHECK(longest < 1'000.0, "a copy is given up at once: " + std::to_string(longest) + " ms");
        std::printf("       giving up a copy takes at most %.0f ms\n", longest);

        // An older save: the copy made before the update can be gone back to, and is updated again.
        ac::CareerService svc(root);
        {
            SqliteConnection c;
            CHECK(c.open(u8(root / id / "career.sqlite3")) && older_saves::remove_businesses(c, &why), "schema 21: " + why);
        }
        CHECK(svc.open_career(id, &e), e);
        REQUIRE(advance_to(svc, day_of(55), why));
        const std::uint64_t at_55 = fingerprint_of(svc);
        svc.close_career();
        const auto before = of_kind(ac::CareerService::list_copies(root, id), ac::CopyKind::BeforeUpdate);
        CHECK(before.size() == 1U && before[0].readable && before[0].current_minute == day_of(40), "kept before the update");
        CHECK(svc.return_to_copy(id, before[0].file, &e) && svc.open_career(id, &e), "back to before the update: " + e + " " + svc.last_technical());
        REQUIRE(advance_to(svc, day_of(55), why));
        CHECK(fingerprint_of(svc) == at_55, "updated again, with the same future");
        return true;
    }

    /**
     * What a step changes can be taken back until it is done. In an old large world that is more than the memory set
     * aside for it, and the rest goes to a temporary file. On phones this ended with a false "disk full".
     */
    bool sv017_large_step(std::string& why)
    {
        const fs::path root = fresh_dir("sv017");
        ac::CareerService svc(root); // names the folder for temporary files
        SqliteConnection c;
        CHECK(c.open(u8(root / "large.sqlite3")) && c.execute("PRAGMA journal_mode=WAL;") && c.execute("PRAGMA synchronous=OFF;"), c.last_error());
        CHECK(c.execute("CREATE TABLE t(id INTEGER PRIMARY KEY,v TEXT NOT NULL);"
                        "WITH RECURSIVE n(i) AS(SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<45000) INSERT INTO t SELECT i,printf('%.*c',1900,'a') FROM n;"), c.last_error());
        std::int64_t pages = 0, left = -1;
        CHECK(c.query_int64("PRAGMA page_count;", pages) && pages * 4096 > 80LL * 1024 * 1024, "more than 80 MB");
        for (int round = 0; round < 2; ++round)
        {
            CHECK(c.execute("BEGIN;") && c.execute("SAVEPOINT step;"), c.last_error());
            CHECK(c.execute("UPDATE t SET v=printf('%.*c',1900,'b');"), "one large change: " + c.last_error());
            CHECK(c.query_int64("SELECT count(*) FROM t WHERE v NOT LIKE 'b%';", left) && left == 0, "changed everywhere");
            CHECK(c.execute("ROLLBACK TO step;"), "taken back: " + c.last_error());
            CHECK(c.query_int64("SELECT count(*) FROM t WHERE v<>printf('%.*c',1900,'a');", left) && left == 0, "as before everywhere");
            CHECK(c.execute("RELEASE step;") && c.execute("COMMIT;"), c.last_error());
        }
        CHECK(c.execute("BEGIN;") && c.execute("SAVEPOINT step;") && c.execute("DELETE FROM t WHERE id%2=0;") && c.execute("RELEASE step;") && c.execute("COMMIT;"), c.last_error());
        CHECK(c.query_int64("SELECT count(*) FROM t;", left) && left == 22500, "half of it deleted");
        return true;
    }

    // ------------------------------------------------------------------ all of them

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)(std::string&);
        bool breaks_disk;
    };

    const TestCase kTests[] = {
        {"SV-001", "a career is copied when it is opened and while it is played, and only when something has changed", sv001_kept, false},
        {"SV-002", "copies made while the world runs are whole, and each is the world of one moment", sv002_while_it_runs, false},
        {"SV-003", "how many copies stay, how much room they take, and names that are refused", sv003_how_many, false},
        {"SV-004", "going back to an earlier version, and forward again", sv004_going_back, false},
        {"SV-005", "a game that ends while a version is exchanged loses nothing", sv005_stopped_between, false},
        {"SV-006", "a damaged or missing career comes back from a copy or a saved file", sv006_damaged, false},
        {"SV-007", "deleting a career takes everything of it and nothing else", sv007_deleting, false},
        {"SV-008", "a disk that is full while time runs: plain words, nothing lost, the same world afterwards", sv008_full_while_playing, true},
        {"SV-009", "a full disk while a career is made, saved, copied, exchanged or updated", sv009_full_elsewhere, true},
        {"SV-010", "a power cut at any write loses nothing the player was told is saved", sv010_power, true},
        {"SV-011", "a power cut while a save is updated, exchanged or made", sv011_power_elsewhere, true},
        {"SV-012", "a game that is killed goes on where it was", sv012_killed, false},
        {"SV-013", "saves with damaged bytes: noticed, never a crash, and the good copy stays", sv013_flipped, false},
        {"SV-014", "what an interrupted game left half written is cleared away, and nothing else", sv014_rubbish, false},
        {"SV-015", "the game's jobs: going back, deleting, codes for the pages, room on the device", sv015_runtime, false},
        {"SV-016", "closing does not wait for a copy; the copy from before an update works", sv016_closing_is_quick, false},
        {"SV-017", "a step larger than the memory for taking it back is done, or taken back, as a whole", sv017_large_step, false},
        {"SV-018", "a clock that was set back does not make a new version the oldest", sv018_clock_set_back, false},
    };
}

int main(int argc, char** argv)
{
    g_program = argv[0];
    if (argc == 5 && std::string(argv[1]) == "--play-until-killed") return play_until_killed(argv[2], argv[3], std::atoi(argv[4]));
    std::error_code ec;
    g_test_dir = fs::temp_directory_path(ec) / plat::path_from_utf8("greenlight_saves_tests_\xC3\x9C" "n" "\xC3\xAF" "c" "\xC3\xB8" "d" "\xC3\xA9");
    if (argc > 1 && argv[1][0] != '\0') g_test_dir = plat::path_from_utf8(argv[1]);
    if (argc > 2) g_only = argv[2];
    fs::remove_all(g_test_dir, ec);
    fs::create_directories(g_test_dir, ec);
    {
        SqliteConnection first; // makes the settings of the library before the breaking disk uses it
        first.open(":memory:");
    }

    int failures = 0;
    int ran = 0;
    for (const TestCase& t : kTests)
    {
        if (!g_only.empty() && ("," + g_only + ",").find(std::string(",") + t.id + ",") == std::string::npos) continue;
        ++ran;
        std::string why;
        const auto started = std::chrono::steady_clock::now();
        bool ok = false;
        base();
        if (t.breaks_disk) FaultDisk::get().install();
        try
        {
            ok = t.fn(why);
        }
        catch (const std::exception& ex)
        {
            why = std::string("exception: ") + ex.what();
        }
        if (t.breaks_disk) FaultDisk::get().remove();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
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
    std::printf("\n%d/%d save tests passed\n", ran - failures, ran);
    if (std::getenv("GREENLIGHT_KEEP_TEST_DIR") == nullptr) fs::remove_all(g_test_dir, ec);
    return failures;
}
