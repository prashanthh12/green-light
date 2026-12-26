#ifndef GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_CONFIGURATION_H
#define GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_CONFIGURATION_H

#include "sqlite_connection.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace greenlight::persistence::sqlite
{
    enum class JournalMode
    {
        Delete = 0,
        Wal = 1
    };

    enum class SynchronousMode
    {
        Normal = 1,
        Full = 2,
        Extra = 3
    };

    struct SqliteDatabaseConfig
    {
        JournalMode journal_mode = JournalMode::Delete;
        SynchronousMode synchronous = SynchronousMode::Full;
        bool foreign_keys = true;
        int busy_timeout_ms = 5000;
        int wal_autocheckpoint = 1000;
        std::int64_t page_size = 4096;
        std::int64_t cache_size = -2000;
        bool stable_plans = false; // one plan per statement: new values never make SQLite prepare it again
        std::string label = "DELETE_FULL";

        static SqliteDatabaseConfig delete_full(int busy_ms = 5000) noexcept;
        static SqliteDatabaseConfig delete_extra(int busy_ms = 5000) noexcept;
        static SqliteDatabaseConfig wal_full(int busy_ms = 5000, int autocheckpoint = 1000) noexcept;
        static SqliteDatabaseConfig wal_normal(int busy_ms = 5000, int autocheckpoint = 1000) noexcept;
        /** WAL+FULL as approved in T1, tuned for a world that is written all day (T6.9). What survives a crash is the same. */
        static SqliteDatabaseConfig career() noexcept;
    };

    struct EffectiveSqliteConfig
    {
        std::int64_t foreign_keys = 0;
        std::string journal_mode;
        std::int64_t synchronous = -1;
        std::int64_t page_size = 0;
        std::int64_t cache_size = 0;
        std::int64_t page_count = 0;
        std::int64_t freelist_count = 0;
        std::int64_t busy_timeout_ms = 0;
        std::int64_t wal_autocheckpoint = -1;
    };

    struct WalCheckpointResult
    {
        int rc = 0;
        int log_frames = -1;
        int checkpointed_frames = -1;
        bool busy_blocked = false;
    };

    const char* journal_mode_name(JournalMode mode) noexcept;
    const char* synchronous_mode_name(SynchronousMode mode) noexcept;

    /**
     * Applies explicit durability, journal, foreign key, busy timeout, cache/page,
     * and WAL autocheckpoint settings and verifies the resulting effective PRAGMAs.
     */
    bool apply_sqlite_configuration(
        SqliteConnection& conn,
        const SqliteDatabaseConfig& config,
        EffectiveSqliteConfig* out_effective = nullptr,
        std::string* error_message = nullptr
    );

    /**
     * Reads all effective configuration and space PRAGMA metrics from an open connection.
     */
    bool read_effective_sqlite_configuration(
        SqliteConnection& conn,
        EffectiveSqliteConfig& out_config,
        std::string* error_message = nullptr
    );

    /**
     * Executes sqlite3_wal_checkpoint_v2 on the main database with PASSIVE/FULL/RESTART/TRUNCATE.
     */
    bool run_wal_checkpoint(
        SqliteConnection& conn,
        int checkpoint_mode,
        WalCheckpointResult& out_result,
        std::string* error_message = nullptr
    );

    struct SqliteBackupOptions
    {
        int pages_per_step = 256;
        int max_busy_retries = 8;
        int retry_delay_ms = 15;
        bool fail_after_staging_before_replace = false;
        /** Set from another thread: the copy stops at the next step and leaves nothing behind (SQLITE_INTERRUPT). */
        const std::atomic<bool>* cancel = nullptr;
        /**
         * For a copy that is made while a game runs: what a step has written goes to the disk at once, and the copy then
         * rests as long as the step took. A large copy would otherwise fill the disk's queue, and the game would wait.
         */
        bool gentle = false;
        /** Looks at the finished copy before it takes its place, instead of the usual check of pages and references. */
        std::function<bool(SqliteConnection&, std::string*)> check;
    };

    struct SqliteBackupStats
    {
        int retries_used = 0;
        int last_rc = 0;
    };

    /**
     * Performs a consistent online backup from an open source connection (including WAL DBs)
     * into a newly created destination database file using SQLite's backup API, staging to a
     * sibling temporary file and atomically replacing any existing target only upon completion.
     */
    bool backup_sqlite_database(
        SqliteConnection& source,
        const std::string& destination_path,
        std::string* error_message = nullptr
    );

    bool backup_sqlite_database(
        SqliteConnection& source,
        const std::string& destination_path,
        const SqliteBackupOptions& options,
        SqliteBackupStats* out_stats = nullptr,
        std::string* error_message = nullptr
    );
}

#endif
