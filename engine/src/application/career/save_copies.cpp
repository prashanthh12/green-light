#include "save_copies.h"
#include "career_service.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/platform/file_sync.h"
#include "../../core/platform/file_time.h"
#include "../../core/platform/utf8_path.h"
#include "../../persistence/career/career_schema.h"
#include "../../persistence/sqlite/sqlite_configuration.h"
#include "../../persistence/sqlite/sqlite_connection.h"
#include "../../persistence/sqlite/sqlite_trouble.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <system_error>
#include <utility>

namespace greenlight::application::career
{
    namespace
    {
        namespace fs = std::filesystem;
        namespace plat = core::platform;
        namespace pc = persistence::career;
        namespace sq = persistence::sqlite;

        constexpr const char* kCareerFile = "career.sqlite3";
        constexpr const char* kReadyFile = "career.sqlite3.ready";
        constexpr const char* kCreatingFile = "career.sqlite3.creating";
        constexpr const char* kGoingFile = "career.sqlite3.deleted";
        constexpr const char* kCopies = "backups";
        constexpr const char* kExtension = ".sqlite3";
        constexpr std::int64_t kOldSeconds = 60 * 60; // half-written files younger than this may belong to somebody

        struct KindName
        {
            CopyKind kind;
            const char* name;
            const char* prefix; // of the file; two of them are older than T7.5
        };
        constexpr std::array<KindName, 5> kKinds = {{
            {CopyKind::Automatic, "automatic", "auto_"},
            {CopyKind::BeforeUpdate, "before_update", "pre_migration_"},
            {CopyKind::BeforeImport, "before_import", "replaced_"},
            {CopyKind::BeforeReturn, "before_return", "before_return_"},
            {CopyKind::Damaged, "damaged", "damaged_"},
        }};

        bool fail(std::string* error_message, std::string why)
        {
            if (error_message != nullptr) *error_message = std::move(why);
            return false;
        }

        bool fail(std::string* error_message, const char* what, const std::error_code& ec)
        {
            if (ec == std::errc::no_space_on_device) sq::note_trouble(sq::Trouble::DiskFull);
            else if (ec == std::errc::read_only_file_system) sq::note_trouble(sq::Trouble::WriteProtected);
            else if (ec == std::errc::io_error) sq::note_trouble(sq::Trouble::DiskError);
            return fail(error_message, std::string(what) + ": " + ec.message());
        }

        std::int64_t unix_now() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
        std::int64_t steady_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        std::int64_t size_of(const fs::path& file)
        {
            std::error_code ec;
            const auto size = fs::file_size(file, ec);
            return ec ? 0 : static_cast<std::int64_t>(size);
        }

        /** Another program, such as a virus scanner, may hold a file for a moment. */
        template <typename Work>
        bool patiently(const Work& work, std::error_code& ec)
        {
            for (int attempt = 0;; ++attempt)
            {
                ec.clear();
                work(ec);
                if (!ec) return true;
                if (attempt == 5) return false;
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
            }
        }

        bool move_file(const fs::path& from, const fs::path& to, std::error_code& ec)
        {
            return patiently([&](std::error_code& e) { fs::rename(from, to, e); }, ec);
        }

        /**
         * Puts a ready save in the career's place, which is empty. What may be left beside that place is the log of an
         * older save. It must never meet the new one, because SQLite would write its pages into it.
         */
        bool put_in_place(const fs::path& career_dir, std::error_code& ec)
        {
            const fs::path place = career_dir / kCareerFile;
            for (const char* suffix : {"-wal", "-shm", "-journal"})
            {
                const fs::path rest = plat::with_suffix(place, suffix);
                if (!patiently([&](std::error_code& e) { fs::remove(rest, e); }, ec)) return false;
            }
            return move_file(career_dir / kReadyFile, place, ec);
        }

        /** "2026_12_26T14_45_10Z", with "_2" and so on behind it when two were made in one second. */
        bool read_stamp(const std::string& s, std::int64_t& out_unix)
        {
            constexpr const char* shape = "dddd_dd_ddTdd_dd_ddZ";
            if (s.size() < 20U) return false;
            for (std::size_t i = 0; i < 20U; ++i)
            {
                const bool digit = s[i] >= '0' && s[i] <= '9';
                if (shape[i] == 'd' ? !digit : s[i] != shape[i]) return false;
            }
            for (std::size_t i = 20U; i < s.size(); ++i)
            {
                if (i == 20U ? s[i] != '_' : s[i] < '0' || s[i] > '9') return false;
            }
            if (s.size() == 21U || s.size() > 25U) return false;
            const auto number = [&s](std::size_t at, std::size_t count) { return std::stoi(s.substr(at, count)); };
            const int month = number(5, 2), day = number(8, 2);
            if (month < 1 || month > 12 || day < 1 || day > 31) return false;
            out_unix = core::calendar::days_from_civil_unix(number(0, 4), static_cast<std::uint32_t>(month), static_cast<std::uint32_t>(day)) * 86'400 +
                       number(11, 2) * 3'600 + number(14, 2) * 60 + number(17, 2);
            return true;
        }

        bool read_copy_name(const std::string& file, CopyKind& kind, std::int64_t& made_unix)
        {
            const std::string ending = kExtension;
            if (file.size() <= ending.size() || file.compare(file.size() - ending.size(), ending.size(), ending) != 0) return false;
            for (const KindName& k : kKinds)
            {
                const std::string prefix = k.prefix;
                if (file.compare(0, prefix.size(), prefix) != 0) continue;
                kind = k.kind;
                return read_stamp(file.substr(prefix.size(), file.size() - ending.size() - prefix.size()), made_unix);
            }
            return false;
        }

        bool read_career_row(sq::SqliteConnection& conn, SaveCopy& out)
        {
            auto st = conn.prepare("SELECT display_name,revision,current_minute FROM career WHERE id=1;");
            bool has_row = false, done = false;
            if (!st.is_valid() || !st.step(has_row, done) || !has_row) return false;
            out.studio_name = st.column_text(0);
            out.revision = st.column_int64(1);
            out.current_minute = st.column_int64(2);
            out.current_date = core::calendar::format_date(core::calendar::date_from_minute(out.current_minute));
            return true;
        }

        /**
         * Folds the log into the save, so that one file holds everything, and says whether the save can be read at all.
         * It is not checked further, which would take long: whoever goes back to it later gets it checked then.
         */
        bool fold_and_read(const fs::path& file)
        {
            sq::SqliteConnection conn;
            SaveCopy row;
            return conn.open(plat::utf8_from_path(file)) && conn.execute("PRAGMA wal_checkpoint(TRUNCATE);") && read_career_row(conn, row);
        }
    }

    const char* copy_kind_name(CopyKind kind) noexcept
    {
        for (const KindName& k : kKinds)
        {
            if (k.kind == kind) return k.name;
        }
        return "automatic";
    }

    const char* copy_state_name(CopyState state) noexcept
    {
        switch (state)
        {
        case CopyState::Made: return "made";
        case CopyState::NoRoom: return "no_room";
        case CopyState::Damaged: return "damaged";
        case CopyState::Failed: return "failed";
        case CopyState::None:
        default: return "none";
        }
    }

    std::string utc_file_stamp(std::int64_t unix_seconds)
    {
        const std::int64_t day = unix_seconds / 86'400, second = unix_seconds % 86'400;
        const core::calendar::CivilDate d = core::calendar::civil_from_days_unix(day);
        char s[40] = {};
        std::snprintf(s, sizeof(s), "%04d_%02u_%02uT%02d_%02d_%02dZ", static_cast<int>(d.year), static_cast<unsigned>(d.month), static_cast<unsigned>(d.day), static_cast<int>(second / 3'600),
            static_cast<int>(second / 60 % 60), static_cast<int>(second % 60));
        return s;
    }

    bool remove_save_files(const fs::path& file) noexcept
    {
        std::error_code ec;
        for (const char* suffix : {"-wal", "-shm", "-journal"}) fs::remove(plat::with_suffix(file, suffix), ec);
        patiently([&](std::error_code& e) { fs::remove(file, e); }, ec);
        return !fs::exists(file, ec);
    }

    std::vector<SaveCopy> list_save_copies(const fs::path& career_dir, bool look_inside)
    {
        std::vector<SaveCopy> out;
        std::error_code ec;
        for (fs::directory_iterator it(career_dir / kCopies, ec), end; !ec && it != end; it.increment(ec))
        {
            SaveCopy c;
            c.file = plat::utf8_from_path(it->path().filename());
            std::error_code type;
            if (!read_copy_name(c.file, c.kind, c.made_unix) || !it->is_regular_file(type)) continue;
            c.size_bytes = size_of(it->path()) + size_of(plat::with_suffix(it->path(), "-wal"));
            if (look_inside && c.kind != CopyKind::Damaged)
            {
                sq::SqliteConnection conn;
                c.readable = conn.open(plat::utf8_from_path(it->path()), false) && read_career_row(conn, c);
            }
            out.push_back(std::move(c));
        }
        std::sort(out.begin(), out.end(), [](const SaveCopy& a, const SaveCopy& b) { return a.made_unix != b.made_unix ? a.made_unix > b.made_unix : a.file > b.file; });
        return out;
    }

    fs::path save_copy_path(const fs::path& career_dir, const std::string& file)
    {
        CopyKind kind{};
        std::int64_t made = 0;
        std::error_code ec;
        if (!read_copy_name(file, kind, made)) return {}; // digits, letters and "_" only: never a way out of the folder
        const fs::path p = career_dir / kCopies / plat::path_from_utf8(file);
        return fs::is_regular_file(p, ec) ? p : fs::path();
    }

    fs::path new_save_copy_path(const fs::path& career_dir, CopyKind kind)
    {
        std::error_code ec;
        fs::create_directories(career_dir / kCopies, ec);
        // The clock of a device can be set back. A new version must still be the newest, or it would be listed below older ones and thrown away first.
        std::int64_t made = unix_now();
        const std::vector<SaveCopy> there = list_save_copies(career_dir, false);
        if (!there.empty() && there.front().made_unix > made) made = there.front().made_unix + 1;
        std::string name;
        for (const KindName& k : kKinds)
        {
            if (k.kind == kind) name = k.prefix + utc_file_stamp(made);
        }
        fs::path p = career_dir / kCopies / (name + kExtension);
        for (int more = 2; fs::exists(p, ec) && more < 1'000; ++more) p = career_dir / kCopies / (name + "_" + std::to_string(more) + kExtension);
        return p;
    }

    void trim_save_copies(const fs::path& career_dir, const CopyRules& rules)
    {
        const std::vector<SaveCopy> all = list_save_copies(career_dir, false);
        for (const KindName& k : kKinds)
        {
            const int most = k.kind == CopyKind::Automatic ? rules.most_automatic : k.kind == CopyKind::Damaged ? 1 : rules.most_other;
            int kept = 0;
            std::int64_t bytes = 0;
            for (const SaveCopy& c : all) // newest first
            {
                if (c.kind != k.kind) continue;
                bytes += c.size_bytes;
                if (kept == 0 || (kept < most && bytes <= rules.most_bytes)) ++kept;
                else remove_save_files(career_dir / kCopies / plat::path_from_utf8(c.file));
            }
        }
    }

    fs::path ready_save_path(const fs::path& career_dir) { return career_dir / kReadyFile; }

    bool install_ready_save(const fs::path& career_dir, CopyKind kind_of_old, std::string* error_message, bool stop_between)
    {
        const fs::path ready = career_dir / kReadyFile, final_path = career_dir / kCareerFile;
        std::error_code ec;
        if (!fs::is_regular_file(ready, ec)) return fail(error_message, "There is no save to put in place.");
        if (!plat::sync_file(ready)) return fail(error_message, "The new save could not be written to the disk.");

        fs::path aside;
        if (fs::exists(final_path, ec))
        {
            const sq::Trouble before = sq::trouble();
            const bool good = fold_and_read(final_path);
            sq::t_trouble = before; // that the old save is damaged is why it is replaced, and no failure
            aside = new_save_copy_path(career_dir, good ? kind_of_old : CopyKind::Damaged);
            if (!move_file(final_path, aside, ec)) return fail(error_message, "The present save could not be moved aside", ec);
            // A log that could not be folded in goes with its file.
            std::error_code log;
            if (fs::exists(plat::with_suffix(final_path, "-wal"), log) && !move_file(plat::with_suffix(final_path, "-wal"), plat::with_suffix(aside, "-wal"), log))
            {
                move_file(aside, final_path, ec);
                return fail(error_message, "The log of the present save could not be moved aside", log);
            }
        }
        if (stop_between) return fail(error_message, "Stopped between two steps (test).");
        if (!put_in_place(career_dir, ec))
        {
            std::error_code back;
            if (!aside.empty())
            {
                move_file(aside, final_path, back);
                move_file(plat::with_suffix(aside, "-wal"), plat::with_suffix(final_path, "-wal"), back);
            }
            return fail(error_message, "The new save could not be put in place", ec);
        }
        return true;
    }

    bool save_is_going(const fs::path& career_dir)
    {
        std::error_code ec;
        return fs::exists(career_dir / kGoingFile, ec);
    }

    bool delete_save(const fs::path& career_dir, std::string* error_message, bool stop_between)
    {
        std::error_code ec;
        const fs::path going = career_dir / kGoingFile;
        if (!save_is_going(career_dir))
        {
            // Moving the career away comes first: it fails if somebody still uses it, and then nothing is lost.
            const fs::path career = career_dir / kCareerFile;
            if (fs::exists(career, ec))
            {
                if (!move_file(career, going, ec)) return fail(error_message, "The career is in use", ec);
            }
            else if (!std::ofstream(going, std::ios::binary))
            {
                return fail(error_message, "The folder of the career cannot be changed.");
            }
        }
        if (stop_between) return fail(error_message, "Stopped between two steps (test).");
        // The mark goes last, so that a crash on the way never brings the career back.
        for (fs::directory_iterator it(career_dir, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code one;
            if (it->path().filename() != fs::path(kGoingFile)) fs::remove_all(it->path(), one);
        }
        patiently([&](std::error_code& e) { fs::remove_all(career_dir, e); }, ec);
        if (ec) return fail(error_message, "Some files of the career could not be removed", ec);
        return true;
    }

    void finish_interrupted_saves(const fs::path& careers_root)
    {
        const std::int64_t now = unix_now();
        const auto old = [now](const fs::path& p)
        {
            std::error_code ec;
            const auto t = fs::last_write_time(p, ec);
            return !ec && now - plat::unix_seconds_from_file_time(t) > kOldSeconds;
        };
        const auto half_copy = [](const fs::path& p) { return plat::utf8_from_path(p.filename()).find(".backup_tmp.") != std::string::npos; };

        std::vector<fs::path> rest; // collected first: a folder must not change while it is read
        std::error_code ec;
        for (fs::directory_iterator it(careers_root, ec), end; !ec && it != end; it.increment(ec))
        {
            const fs::path dir = it->path();
            const std::string name = plat::utf8_from_path(dir.filename());
            std::error_code e;
            if (!it->is_directory(e))
            {
                if (name.rfind(".import-", 0) == 0 && old(dir)) rest.push_back(dir);
                continue;
            }
            if (!CareerService::is_safe_uuid(name)) continue; // not a folder of the game
            const bool career = fs::exists(dir / kCareerFile, e);
            if (save_is_going(dir))
            {
                delete_save(dir, nullptr);
                continue;
            }
            if (fs::exists(dir / kReadyFile, e))
            {
                if (career) rest.push_back(dir / kReadyFile); // nothing had been moved yet
                else put_in_place(dir, e);
            }
            for (const fs::path& folder : {dir, dir / kCopies})
            {
                std::error_code inner;
                for (fs::directory_iterator f(folder, inner), last; !inner && f != last; f.increment(inner))
                {
                    if (half_copy(f->path()) && old(f->path())) rest.push_back(f->path());
                }
            }
            if (!career && fs::exists(dir / kCreatingFile, e) && !fs::exists(dir / kCareerFile, e) && !fs::exists(dir / kCopies, e) && old(dir / kCreatingFile))
            {
                rest.push_back(dir / kCreatingFile);
                rest.push_back(dir); // empty afterwards
            }
        }
        for (const fs::path& p : rest)
        {
            std::error_code e;
            if (fs::is_directory(p, e)) fs::remove(p, e);
            else remove_save_files(p);
        }
    }

    // ------------------------------------------------------------------ the thread

    void CopyKeeper::start(fs::path career_dir, const CopyRules& rules)
    {
        stop();
        dir_ = std::move(career_dir);
        rules_ = rules;
        stopping_ = false;
        next_ms_ = 0;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            report_ = {};
            copying_ = false;
            wanted_ = true;
        }
        thread_ = std::thread([this] { run(); });
    }

    void CopyKeeper::ask() noexcept
    {
        if (!running() || steady_ms() < next_ms_.load(std::memory_order_relaxed)) return;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            wanted_ = true;
        }
        changed_.notify_all();
    }

    void CopyKeeper::stop() noexcept
    {
        if (!thread_.joinable()) return;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_all();
        thread_.join();
    }

    CopyReport CopyKeeper::report() const
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return report_;
    }

    void CopyKeeper::wait_until_idle()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [this] { return !wanted_ && !copying_; });
    }

    void CopyKeeper::set_state(CopyState state, std::string error)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        report_.state = state;
        report_.error = std::move(error);
        if (state == CopyState::Made) ++report_.made;
    }

    void CopyKeeper::run()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (true)
        {
            changed_.wait(lock, [this] { return wanted_ || stopping_; });
            if (stopping_) return;
            wanted_ = false;
            copying_ = true;
            lock.unlock();
            make_copy();
            lock.lock();
            copying_ = false;
            changed_.notify_all();
        }
    }

    void CopyKeeper::make_copy()
    {
        const auto wait_for = [this](std::int64_t seconds) { next_ms_ = steady_ms() + std::max<std::int64_t>(0, seconds) * 1'000; };
        wait_for(rules_.every_seconds);
        std::vector<SaveCopy> copies = list_save_copies(dir_, false);
        copies.erase(std::remove_if(copies.begin(), copies.end(), [](const SaveCopy& c) { return c.kind != CopyKind::Automatic; }), copies.end());
        if (!copies.empty())
        {
            const std::int64_t age = unix_now() - copies.front().made_unix;
            if (age >= 0 && age < rules_.every_seconds) return wait_for(rules_.every_seconds - age);
        }

        sq::forget_trouble();
        sq::SqliteConnection source;
        SaveCopy now;
        std::int64_t pages = 0, page_bytes = 0;
        // One read transaction from beginning to end: the copy is the career of one moment, whatever is written meanwhile.
        if (!source.open(plat::utf8_from_path(dir_ / kCareerFile), false) || !source.execute("PRAGMA busy_timeout=2000;") || !source.execute("BEGIN;") || !read_career_row(source, now) ||
            !source.query_int64("PRAGMA page_count;", pages) || !source.query_int64("PRAGMA page_size;", page_bytes))
        {
            return set_state(sq::trouble() == sq::Trouble::Damaged ? CopyState::Damaged : CopyState::Failed, source.last_error());
        }
        sqlite3_progress_handler(source.handle(), 20'000, [](void* flag) { return static_cast<std::atomic<bool>*>(flag)->load(std::memory_order_relaxed) ? 1 : 0; }, &stopping_);
        if (!copies.empty())
        {
            sq::SqliteConnection newest;
            SaveCopy row;
            if (newest.open(plat::utf8_from_path(dir_ / kCopies / plat::path_from_utf8(copies.front().file)), false) && read_career_row(newest, row) && row.revision == now.revision &&
                row.current_minute == now.current_minute)
            {
                return; // nothing has happened since
            }
        }
        std::error_code ec;
        const fs::space_info space = fs::space(dir_, ec);
        if (!ec && static_cast<std::int64_t>(space.available) < pages * page_bytes + rules_.spare_bytes) return set_state(CopyState::NoRoom, "");

        sq::SqliteBackupOptions options;
        options.pages_per_step = rules_.pages_per_step;
        options.cancel = &stopping_;
        options.gentle = true;
        // The same check that a file to be imported goes through. It takes its time, but nobody waits for it:
        // the career is let go of first, or its log would grow all the while.
        options.check = [&source](sq::SqliteConnection& copy, std::string* why)
        {
            source.execute("COMMIT;");
            const pc::CareerFileCheck check = pc::validate_career_content(copy);
            *why = check.error;
            return check.ok;
        };
        std::string error;
        if (sq::backup_sqlite_database(source, plat::utf8_from_path(new_save_copy_path(dir_, CopyKind::Automatic)), options, nullptr, &error))
        {
            trim_save_copies(dir_, rules_);
            return set_state(CopyState::Made, "");
        }
        if (stopping_) return;
        const sq::Trouble trouble = sq::trouble();
        if (trouble == sq::Trouble::DiskFull) return set_state(CopyState::NoRoom, error);
        // Is it the copy or the career itself?
        bool damaged = false;
        if (trouble == sq::Trouble::Damaged)
        {
            sq::SqliteConnection career;
            if (career.open_for_check(plat::utf8_from_path(dir_ / kCareerFile)))
            {
                sqlite3_progress_handler(career.handle(), 20'000, [](void* flag) { return static_cast<std::atomic<bool>*>(flag)->load(std::memory_order_relaxed) ? 1 : 0; }, &stopping_);
                damaged = !pc::validate_career_content(career).ok;
            }
            else damaged = sq::trouble() == sq::Trouble::Damaged;
        }
        if (stopping_) return;
        set_state(damaged ? CopyState::Damaged : CopyState::Failed, error);
    }
}
