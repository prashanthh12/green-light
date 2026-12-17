#include "sqlite_connection.h"

#include <utility>

namespace greenlight::persistence::sqlite
{
    SqliteConnection::~SqliteConnection() noexcept
    {
        close();
    }

    SqliteConnection::SqliteConnection(SqliteConnection&& other) noexcept
        : db_(other.db_), last_error_(std::move(other.last_error_)), cache_(std::move(other.cache_))
    {
        other.db_ = nullptr;
        other.cache_.clear();
    }

    SqliteConnection& SqliteConnection::operator=(SqliteConnection&& other) noexcept
    {
        if (this != &other)
        {
            close();
            db_ = other.db_;
            last_error_ = std::move(other.last_error_);
            cache_ = std::move(other.cache_);
            other.db_ = nullptr;
            other.cache_.clear();
        }
        return *this;
    }

    bool SqliteConnection::open(const std::string& path, bool read_write_create)
    {
        close();
        if (path.empty())
        {
            last_error_ = "Database path must not be empty.";
            return false;
        }

        const int flags = read_write_create
            ? (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE)
            : SQLITE_OPEN_READONLY;

        sqlite3* raw = nullptr;
        const int rc = sqlite3_open_v2(path.c_str(), &raw, flags, nullptr);
        db_ = raw;
        if (rc != SQLITE_OK)
        {
            last_error_ = (raw != nullptr) ? sqlite3_errmsg(raw) : sqlite3_errstr(rc);
            close();
            return false;
        }

        last_error_.clear();
        return true;
    }

    void SqliteConnection::close() noexcept
    {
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
        auto it = cache_.find(sql);
        if (it == cache_.end())
        {
            auto entry = std::make_unique<CachedStatement>();
            entry->statement = prepare(sql);
            if (!entry->statement.is_valid()) return nullptr;
            it = cache_.emplace(sql, std::move(entry)).first;
        }
        if (it->second->busy) return nullptr;
        it->second->busy = true;
        return &it->second->statement;
    }

    void SqliteConnection::release_cached(SqliteStatement* statement) noexcept
    {
        if (statement == nullptr) return;
        statement->reset();
        statement->clear_bindings();
        for (auto& kv : cache_)
        {
            if (&kv.second->statement == statement)
            {
                kv.second->busy = false;
                return;
            }
        }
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
        if (db_ == nullptr)
        {
            last_error_ = "Database is not open.";
            return {};
        }

        sqlite3_stmt* raw_stmt = nullptr;
        const int rc = sqlite3_prepare_v2(db_, sql, -1, &raw_stmt, nullptr);
        if (rc != SQLITE_OK)
        {
            last_error_ = sqlite3_errmsg(db_);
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
