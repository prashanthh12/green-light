#ifndef GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_TRANSACTION_H
#define GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_TRANSACTION_H

#include "sqlite_connection.h"

#include <string>

namespace greenlight::persistence::sqlite
{
    /**
     * Non-copyable RAII transaction guard.
     * Automatically issues ROLLBACK on destruction if not explicitly committed.
     */
    class SqliteTransaction
    {
    public:
        explicit SqliteTransaction(SqliteConnection& conn) noexcept;
        ~SqliteTransaction() noexcept;

        SqliteTransaction(const SqliteTransaction&) = delete;
        SqliteTransaction& operator=(const SqliteTransaction&) = delete;

        bool begin();
        bool commit();
        bool rollback() noexcept;

        bool is_active() const noexcept;
        const std::string& last_error() const noexcept;

    private:
        SqliteConnection& conn_;
        bool active_ = false;
        std::string last_error_;
    };
}

#endif
