#include "sqlite_statement.h"
#include "sqlite_trouble.h"

#include <utility>

namespace greenlight::persistence::sqlite
{
    SqliteStatement::SqliteStatement(sqlite3* db, sqlite3_stmt* stmt) noexcept
        : db_(db), stmt_(stmt)
    {
    }

    SqliteStatement::~SqliteStatement() noexcept
    {
        finalize();
    }

    SqliteStatement::SqliteStatement(SqliteStatement&& other) noexcept
        : db_(other.db_), stmt_(other.stmt_), last_error_(std::move(other.last_error_))
    {
        other.db_ = nullptr;
        other.stmt_ = nullptr;
    }

    SqliteStatement& SqliteStatement::operator=(SqliteStatement&& other) noexcept
    {
        if (this != &other)
        {
            finalize();
            db_ = other.db_;
            stmt_ = other.stmt_;
            last_error_ = std::move(other.last_error_);
            other.db_ = nullptr;
            other.stmt_ = nullptr;
        }
        return *this;
    }

    void SqliteStatement::finalize() noexcept
    {
        if (stmt_ != nullptr)
        {
            sqlite3_finalize(stmt_);
            stmt_ = nullptr;
        }
        db_ = nullptr;
    }

    bool SqliteStatement::is_valid() const noexcept
    {
        return stmt_ != nullptr;
    }

    const std::string& SqliteStatement::last_error() const noexcept
    {
        return last_error_;
    }

    bool SqliteStatement::capture_sqlite_error(int rc) noexcept
    {
        if (rc == SQLITE_OK)
        {
            return true;
        }
        last_error_ = (db_ != nullptr) ? sqlite3_errmsg(db_) : sqlite3_errstr(rc);
        note_trouble(rc);
        return false;
    }

    bool SqliteStatement::reset() noexcept
    {
        if (stmt_ == nullptr)
        {
            last_error_ = "Statement is null.";
            return false;
        }
        return capture_sqlite_error(sqlite3_reset(stmt_));
    }

    bool SqliteStatement::clear_bindings() noexcept
    {
        if (stmt_ == nullptr)
        {
            last_error_ = "Statement is null.";
            return false;
        }
        return capture_sqlite_error(sqlite3_clear_bindings(stmt_));
    }

    bool SqliteStatement::bind_null(int index) noexcept
    {
        if (stmt_ == nullptr) return false;
        return capture_sqlite_error(sqlite3_bind_null(stmt_, index));
    }

    bool SqliteStatement::bind_int32(int index, std::int32_t value) noexcept
    {
        if (stmt_ == nullptr) return false;
        return capture_sqlite_error(sqlite3_bind_int(stmt_, index, value));
    }

    bool SqliteStatement::bind_uint32(int index, std::uint32_t value) noexcept
    {
        if (stmt_ == nullptr) return false;
        return capture_sqlite_error(
            sqlite3_bind_int64(stmt_, index, static_cast<sqlite3_int64>(value))
        );
    }

    bool SqliteStatement::bind_int64(int index, std::int64_t value) noexcept
    {
        if (stmt_ == nullptr) return false;
        return capture_sqlite_error(
            sqlite3_bind_int64(stmt_, index, static_cast<sqlite3_int64>(value))
        );
    }

    bool SqliteStatement::bind_text(int index, std::string_view value) noexcept
    {
        if (stmt_ == nullptr) return false;
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        {
            last_error_ = "Text length exceeds SQLite int limit.";
            return false;
        }
        return capture_sqlite_error(
            sqlite3_bind_text(
                stmt_,
                index,
                value.data(),
                static_cast<int>(value.size()),
                SQLITE_TRANSIENT
            )
        );
    }

    bool SqliteStatement::step(bool& out_has_row, bool& out_done) noexcept
    {
        out_has_row = false;
        out_done = false;
        if (stmt_ == nullptr)
        {
            last_error_ = "Statement is null.";
            return false;
        }

        const int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW)
        {
            out_has_row = true;
            return true;
        }
        if (rc == SQLITE_DONE)
        {
            out_done = true;
            return true;
        }

        return capture_sqlite_error(rc);
    }

    bool SqliteStatement::step_done() noexcept
    {
        bool has_row = false;
        bool done = false;
        if (!step(has_row, done))
        {
            return false;
        }
        if (!done)
        {
            last_error_ = "Expected SQLITE_DONE but statement produced a row.";
            return false;
        }
        return true;
    }

    std::int64_t SqliteStatement::column_int64(int col) const noexcept
    {
        return static_cast<std::int64_t>(sqlite3_column_int64(stmt_, col));
    }

    bool SqliteStatement::try_column_int32(int col, std::int32_t& out_value) const noexcept
    {
        if (sqlite3_column_type(stmt_, col) != SQLITE_INTEGER)
        {
            return false;
        }
        const std::int64_t raw = column_int64(col);
        if (raw < static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()) ||
            raw > static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()))
        {
            return false;
        }
        out_value = static_cast<std::int32_t>(raw);
        return true;
    }

    bool SqliteStatement::try_column_uint32(int col, std::uint32_t& out_value) const noexcept
    {
        if (sqlite3_column_type(stmt_, col) != SQLITE_INTEGER)
        {
            return false;
        }
        const std::int64_t raw = column_int64(col);
        if (raw < 0LL ||
            raw > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max()))
        {
            return false;
        }
        out_value = static_cast<std::uint32_t>(raw);
        return true;
    }

    bool SqliteStatement::try_column_nonneg_int64(int col, std::int64_t& out_value) const noexcept
    {
        if (sqlite3_column_type(stmt_, col) != SQLITE_INTEGER)
        {
            return false;
        }
        const std::int64_t raw = column_int64(col);
        if (raw < 0LL)
        {
            return false;
        }
        out_value = raw;
        return true;
    }

    std::string SqliteStatement::column_text(int col) const
    {
        const unsigned char* txt = sqlite3_column_text(stmt_, col);
        const int bytes = sqlite3_column_bytes(stmt_, col);
        if (txt == nullptr || bytes <= 0)
        {
            return {};
        }
        return std::string(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(bytes));
    }

    int SqliteStatement::column_type(int col) const noexcept
    {
        return (stmt_ != nullptr) ? sqlite3_column_type(stmt_, col) : SQLITE_NULL;
    }

    bool SqliteStatement::column_is_null(int col) const noexcept
    {
        return column_type(col) == SQLITE_NULL;
    }

    std::string SqliteStatement::column_blob(int col) const
    {
        const void* data = sqlite3_column_blob(stmt_, col);
        const int bytes = sqlite3_column_bytes(stmt_, col);
        if (data == nullptr || bytes <= 0)
        {
            return {};
        }
        return std::string(static_cast<const char*>(data), static_cast<std::size_t>(bytes));
    }

    bool SqliteStatement::bind_blob(int index, const void* data, int size) noexcept
    {
        const int rc = sqlite3_bind_blob(stmt_, index, data, size, SQLITE_TRANSIENT);
        return capture_sqlite_error(rc);
    }

    int SqliteStatement::column_count() const noexcept
    {
        return (stmt_ != nullptr) ? sqlite3_column_count(stmt_) : 0;
    }

    std::string SqliteStatement::column_name(int col) const
    {
        const char* name = (stmt_ != nullptr) ? sqlite3_column_name(stmt_, col) : nullptr;
        return name != nullptr ? std::string(name) : std::string();
    }
}
