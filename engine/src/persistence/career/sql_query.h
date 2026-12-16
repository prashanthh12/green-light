#ifndef GREENLIGHT_PERSISTENCE_CAREER_SQL_QUERY_H
#define GREENLIGHT_PERSISTENCE_CAREER_SQL_QUERY_H

#include "../sqlite/sqlite_connection.h"
#include "../sqlite/sqlite_statement.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace greenlight::persistence::career
{
    /**
     * Small one-shot statement helper for write-side services:
     *   Sql q(conn, "SELECT a,b FROM t WHERE id=?"); q.i(7);
     *   while (q.next()) { q.col_i(0); }  if (!q.ok()) ...
     * Binding errors and step errors are sticky; error() explains the first one.
     */
    class Sql
    {
    public:
        Sql(sqlite::SqliteConnection& conn, const char* sql) : conn_(conn)
        {
            // Reuse the connection's prepared statement when it is free; prepare a private one otherwise.
            cached_ = conn.acquire_cached(sql);
            if (cached_ != nullptr)
            {
                st_ = cached_;
                return;
            }
            own_ = conn.prepare(sql);
            st_ = &own_;
            if (!own_.is_valid()) set_error(conn.last_error());
        }

        ~Sql()
        {
            if (cached_ != nullptr) conn_.release_cached(cached_);
        }

        Sql(const Sql&) = delete;
        Sql& operator=(const Sql&) = delete;

        Sql& i(std::int64_t v) { if (ok_ && !st_->bind_int64(idx_++, v)) set_error(st_->last_error()); return *this; }
        Sql& t(std::string_view v) { if (ok_ && !st_->bind_text(idx_++, v)) set_error(st_->last_error()); return *this; }
        Sql& n() { if (ok_ && !st_->bind_null(idx_++)) set_error(st_->last_error()); return *this; }
        Sql& opt(const std::optional<std::int64_t>& v) { return v.has_value() ? i(*v) : n(); }

        /** Steps once; true when a row is available. */
        bool next()
        {
            if (!ok_ || done_) return false;
            bool has_row = false;
            bool done = false;
            if (!st_->step(has_row, done))
            {
                set_error(st_->last_error());
                return false;
            }
            done_ = done;
            return has_row;
        }

        /** Runs a statement that returns no rows. */
        bool exec(std::string* error_message = nullptr)
        {
            if (ok_ && !st_->step_done()) set_error(st_->last_error());
            if (!ok_ && error_message != nullptr) *error_message = error_;
            return ok_;
        }

        /** First column of the first row; false (with message) if there is no row. */
        bool one(std::int64_t& out, std::string* error_message = nullptr)
        {
            if (next())
            {
                out = st_->column_int64(0);
                return true;
            }
            if (ok_) set_error("Expected a row but the query returned none.");
            if (error_message != nullptr) *error_message = error_;
            return false;
        }

        std::int64_t col_i(int c) const noexcept { return st_->column_int64(c); }
        std::string col_t(int c) const { return st_->column_text(c); }
        bool col_null(int c) const noexcept { return st_->column_is_null(c); }
        std::optional<std::int64_t> col_opt(int c) const noexcept
        {
            if (st_->column_is_null(c)) return std::nullopt;
            return st_->column_int64(c);
        }

        bool ok() const noexcept { return ok_; }
        const std::string& error() const noexcept { return error_; }

        bool fail_into(std::string* error_message) const
        {
            if (error_message != nullptr) *error_message = error_;
            return false;
        }

    private:
        void set_error(const std::string& why)
        {
            if (ok_) error_ = why.empty() ? std::string("SQLite error") : why;
            ok_ = false;
        }

        sqlite::SqliteConnection& conn_;
        sqlite::SqliteStatement* cached_ = nullptr;
        sqlite::SqliteStatement own_;
        sqlite::SqliteStatement* st_ = nullptr;
        int idx_ = 1;
        bool ok_ = true;
        bool done_ = false;
        std::string error_;
    };

    inline std::int64_t last_insert_id(sqlite::SqliteConnection& conn)
    {
        return static_cast<std::int64_t>(sqlite3_last_insert_rowid(conn.handle()));
    }

    inline int rows_changed(sqlite::SqliteConnection& conn)
    {
        return sqlite3_changes(conn.handle());
    }
}

#endif
