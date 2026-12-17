#ifndef GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_STATEMENT_H
#define GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_STATEMENT_H

#include "sqlite3.h"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace greenlight::persistence::sqlite
{
    /**
     * Non-copyable, movable RAII wrapper around sqlite3_stmt with
     * parameterized binding and checked integer column extraction.
     */
    class SqliteStatement
    {
    public:
        SqliteStatement() noexcept = default;
        SqliteStatement(sqlite3* db, sqlite3_stmt* stmt) noexcept;
        ~SqliteStatement() noexcept;

        SqliteStatement(const SqliteStatement&) = delete;
        SqliteStatement& operator=(const SqliteStatement&) = delete;

        SqliteStatement(SqliteStatement&& other) noexcept;
        SqliteStatement& operator=(SqliteStatement&& other) noexcept;

        bool is_valid() const noexcept;
        const std::string& last_error() const noexcept;

        bool reset() noexcept;
        bool clear_bindings() noexcept;

        bool bind_null(int index) noexcept;
        bool bind_int32(int index, std::int32_t value) noexcept;
        bool bind_uint32(int index, std::uint32_t value) noexcept;
        bool bind_int64(int index, std::int64_t value) noexcept;
        bool bind_text(int index, std::string_view value) noexcept;

        // Returns true if SQLITE_ROW; sets out_done=true if SQLITE_DONE; false on error.
        bool step(bool& out_has_row, bool& out_done) noexcept;
        bool step_done() noexcept;

        std::int64_t column_int64(int col) const noexcept;
        bool try_column_int32(int col, std::int32_t& out_value) const noexcept;
        bool try_column_uint32(int col, std::uint32_t& out_value) const noexcept;
        bool try_column_nonneg_int64(int col, std::int64_t& out_value) const noexcept;
        std::string column_text(int col) const;

        // SQLITE_INTEGER / SQLITE_FLOAT / SQLITE_TEXT / SQLITE_BLOB / SQLITE_NULL
        int column_type(int col) const noexcept;
        bool column_is_null(int col) const noexcept;
        std::string column_blob(int col) const;
        bool bind_blob(int index, const void* data, int size) noexcept;
        int column_count() const noexcept;
        std::string column_name(int col) const;

    private:
        void finalize() noexcept;
        bool capture_sqlite_error(int rc) noexcept;

        sqlite3* db_ = nullptr;
        sqlite3_stmt* stmt_ = nullptr;
        std::string last_error_;
    };
}

#endif
