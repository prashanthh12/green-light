#include "sqlite_transaction.h"

namespace greenlight::persistence::sqlite
{
    SqliteTransaction::SqliteTransaction(SqliteConnection& conn) noexcept
        : conn_(conn)
    {
    }

    SqliteTransaction::~SqliteTransaction() noexcept
    {
        if (active_)
        {
            (void)rollback();
        }
    }

    bool SqliteTransaction::begin()
    {
        if (active_)
        {
            last_error_ = "Transaction is already active.";
            return false;
        }
        if (!conn_.execute("BEGIN IMMEDIATE;"))
        {
            last_error_ = conn_.last_error();
            return false;
        }
        active_ = true;
        last_error_.clear();
        return true;
    }

    bool SqliteTransaction::commit()
    {
        if (!active_)
        {
            last_error_ = "No active transaction to commit.";
            return false;
        }
        if (!conn_.execute("COMMIT;"))
        {
            last_error_ = conn_.last_error();
            return false;
        }
        active_ = false;
        last_error_.clear();
        return true;
    }

    bool SqliteTransaction::rollback() noexcept
    {
        if (!active_)
        {
            return false;
        }
        const bool ok = conn_.execute("ROLLBACK;");
        if (!ok)
        {
            last_error_ = conn_.last_error();
        }
        active_ = false;
        return ok;
    }

    bool SqliteTransaction::is_active() const noexcept
    {
        return active_;
    }

    const std::string& SqliteTransaction::last_error() const noexcept
    {
        return last_error_;
    }
}
