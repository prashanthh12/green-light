#include "sqlite_connection.h"
#include "sqlite_trouble.h"

#include <utility>

namespace greenlight::persistence::sqlite
{
    namespace
    {
        /**
         * Undo data of a savepoint stays in memory up to this size, in one block of which only the part in use takes
         * real memory. More than that goes to a temporary file, and then every later statement of the transaction
         * writes there: the busiest minute of a ten-year-old world needs 24 to 32 MB. Nothing of it is needed after a
         * crash, so this changes speed and nothing else (T6.9).
         *
         * Everywhere but on Windows it has to be less than 128 KB. The library moves the block to the file in one
         * write and cuts the size of a write to 17 bits, so nothing at all was written of 64 MB, and that was taken
         * for a full disk (T7.5). A temporary file costs little there.
         */
#ifdef _WIN32
        constexpr int kUndoBytesInMemory = 64 * 1024 * 1024;
#else
        constexpr int kUndoBytesInMemory = 128 * 1024 - 1;
#endif

        /** Small blocks every connection keeps ready for running statements, so that they need not ask the system for memory. */
        constexpr int kReadyBlockBytes = 1'200;
        constexpr int kReadyBlocks = 200;

        /**
         * Settings of the library itself. They have to be made before it is used for the first time; if that is too
         * late, its defaults stay and everything works as well, only slower.
         */
        void configure_library() noexcept
        {
            static const bool done = []() noexcept {
                sqlite3_config(SQLITE_CONFIG_STMTJRNL_SPILL, kUndoBytesInMemory);
                sqlite3_config(SQLITE_CONFIG_MEMSTATUS, 0); // nobody asks how much memory it uses, and counting takes a lock each time
                return true;
            }();
            (void)done;
        }
    }

    void keep_temporary_files_in(const std::string& folder) noexcept
    {
#ifdef _WIN32
        (void)folder; // every account has a folder for them
#else
        // An app on an older phone has none, and without one a large step fails. The files have no name there, so
        // nothing of them can be left behind.
        static const bool done = [&folder]() noexcept {
            configure_library();
            sqlite3_temp_directory = sqlite3_mprintf("%s", folder.c_str());
            return true;
        }();
        (void)done;
#endif
    }

    SqliteConnection::~SqliteConnection() noexcept
    {
        close();
    }

    SqliteConnection::SqliteConnection(SqliteConnection&& other) noexcept
        : db_(other.db_), last_error_(std::move(other.last_error_)), cache_(std::move(other.cache_)), recent_(other.recent_)
    {
        other.db_ = nullptr;
        other.cache_.clear();
        other.recent_.fill(nullptr);
    }

    SqliteConnection& SqliteConnection::operator=(SqliteConnection&& other) noexcept
    {
        if (this != &other)
        {
            close();
            db_ = other.db_;
            last_error_ = std::move(other.last_error_);
            cache_ = std::move(other.cache_);
            recent_ = other.recent_;
            other.db_ = nullptr;
            other.cache_.clear();
            other.recent_.fill(nullptr);
        }
        return *this;
    }

    bool SqliteConnection::open(const std::string& path, bool read_write_create)
    {
        return open_with(path, read_write_create ? (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE) : SQLITE_OPEN_READONLY);
    }

    bool SqliteConnection::open_for_check(const std::string& path)
    {
        return open_with(path, SQLITE_OPEN_READWRITE) && execute("PRAGMA query_only=1;");
    }

    bool SqliteConnection::open_with(const std::string& path, int mode)
    {
        close();
        if (path.empty())
        {
            last_error_ = "Database path must not be empty.";
            return false;
        }

        // No lock inside the connection: like the statements it keeps, it belongs to one thread at a time.
        const int flags = SQLITE_OPEN_NOMUTEX | mode;

        configure_library();

        sqlite3* raw = nullptr;
        const int rc = sqlite3_open_v2(path.c_str(), &raw, flags, nullptr);
        db_ = raw;
        if (rc != SQLITE_OK)
        {
            last_error_ = (raw != nullptr) ? sqlite3_errmsg(raw) : sqlite3_errstr(rc);
            note_trouble(rc);
            close();
            return false;
        }
        sqlite3_db_config(db_, SQLITE_DBCONFIG_LOOKASIDE, nullptr, kReadyBlockBytes, kReadyBlocks);

        last_error_.clear();
        return true;
    }

    void SqliteConnection::close() noexcept
    {
        recent_.fill(nullptr);
        cache_.clear(); // finalizes every cached statement first
        if (db_ != nullptr)
        {
            sqlite3_close_v2(db_);
            db_ = nullptr;
        }
    }

    SqliteStatement* SqliteConnection::acquire_cached(const char* sql)
    {
        if (db_ == nullptr || sql == nullptr) return nullptr;
        // The address saves hashing the text, but is only a hint: another text may have been built at the same place.
        CachedStatement*& recent = recent_[(reinterpret_cast<std::uintptr_t>(sql) >> 3) % recent_.size()];
        if (recent == nullptr || *recent->text != sql)
        {
            auto it = cache_.find(sql);
            if (it == cache_.end())
            {
                auto entry = std::make_unique<CachedStatement>(prepare_with(sql, SQLITE_PREPARE_PERSISTENT));
                if (!entry->is_valid()) return nullptr;
                it = cache_.emplace(sql, std::move(entry)).first;
                it->second->text = &it->first;
            }
            recent = it->second.get();
        }
        if (recent->busy) return nullptr;
        recent->busy = true;
        return recent;
    }

    void SqliteConnection::release_cached(SqliteStatement* statement) noexcept
    {
        if (statement == nullptr) return;
        statement->reset();
        statement->clear_bindings();
        static_cast<CachedStatement*>(statement)->busy = false;
    }

    bool SqliteConnection::is_open() const noexcept
    {
        return db_ != nullptr;
    }

    sqlite3* SqliteConnection::handle() const noexcept
    {
        return db_;
    }

    const std::string& SqliteConnection::last_error() const noexcept
    {
        return last_error_;
    }

    bool SqliteConnection::configure_baseline()
    {
        if (!execute("PRAGMA foreign_keys = ON;") ||
            !execute("PRAGMA journal_mode = DELETE;") ||
            !execute("PRAGMA synchronous = FULL;"))
        {
            return false;
        }

        SqlitePragmaConfig cfg;
        if (!read_effective_pragmas(cfg))
        {
            return false;
        }

        if (cfg.foreign_keys != 1 ||
            cfg.journal_mode != "delete" ||
            cfg.synchronous != 2)
        {
            last_error_ = "Effective SQLite PRAGMA configuration did not match baseline.";
            return false;
        }

        return true;
    }

    bool SqliteConnection::read_effective_pragmas(SqlitePragmaConfig& out_config)
    {
        return query_int64("PRAGMA foreign_keys;", out_config.foreign_keys) &&
               query_text("PRAGMA journal_mode;", out_config.journal_mode) &&
               query_int64("PRAGMA synchronous;", out_config.synchronous) &&
               query_int64("PRAGMA page_size;", out_config.page_size) &&
               query_int64("PRAGMA cache_size;", out_config.cache_size) &&
               query_int64("PRAGMA page_count;", out_config.page_count);
    }

    bool SqliteConnection::execute(const char* sql)
    {
        if (db_ == nullptr)
        {
            last_error_ = "Database is not open.";
            return false;
        }

        char* err_msg = nullptr;
        const int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &err_msg);
        if (rc != SQLITE_OK)
        {
            note_trouble(rc);
            if (err_msg != nullptr)
            {
                last_error_ = err_msg;
                sqlite3_free(err_msg);
            }
            else
            {
                last_error_ = sqlite3_errmsg(db_);
            }
            return false;
        }

        last_error_.clear();
        return true;
    }

    SqliteStatement SqliteConnection::prepare(const char* sql)
    {
        return prepare_with(sql, 0U);
    }

    SqliteStatement SqliteConnection::prepare_with(const char* sql, unsigned int flags)
    {
        if (db_ == nullptr)
        {
            last_error_ = "Database is not open.";
            return {};
        }

        sqlite3_stmt* raw_stmt = nullptr;
        const int rc = sqlite3_prepare_v3(db_, sql, -1, flags, &raw_stmt, nullptr);
        if (rc != SQLITE_OK)
        {
            last_error_ = sqlite3_errmsg(db_);
            note_trouble(rc);
            if (raw_stmt != nullptr)
            {
                sqlite3_finalize(raw_stmt);
            }
            return {};
        }

        last_error_.clear();
        return SqliteStatement(db_, raw_stmt);
    }

    bool SqliteConnection::query_int64(const char* sql, std::int64_t& out_value)
    {
        auto stmt = prepare(sql);
        if (!stmt.is_valid())
        {
            return false;
        }

        bool has_row = false;
        bool done = false;
        if (!stmt.step(has_row, done) || !has_row)
        {
            last_error_ = stmt.last_error().empty() ? "Query returned no rows." : stmt.last_error();
            return false;
        }

        out_value = stmt.column_int64(0);
        return true;
    }

    bool SqliteConnection::query_text(const char* sql, std::string& out_value)
    {
        auto stmt = prepare(sql);
        if (!stmt.is_valid())
        {
            return false;
        }

        bool has_row = false;
        bool done = false;
        if (!stmt.step(has_row, done) || !has_row)
        {
            last_error_ = stmt.last_error().empty() ? "Query returned no rows." : stmt.last_error();
            return false;
        }

        out_value = stmt.column_text(0);
        return true;
    }

    std::vector<std::string> SqliteConnection::read_compile_options()
    {
        std::vector<std::string> options;
        auto stmt = prepare("PRAGMA compile_options;");
        if (!stmt.is_valid())
        {
            return options;
        }
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            options.push_back(stmt.column_text(0));
        }
        return options;
    }

    const char* SqliteConnection::sqlite_version() noexcept
    {
        return sqlite3_libversion();
    }
}
