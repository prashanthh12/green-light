#include "sqlite_configuration.h"
#include "sqlite_trouble.h"

#include "../../core/platform/file_sync.h"
#include "../../core/platform/utf8_path.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

namespace greenlight::persistence::sqlite
{
    SqliteDatabaseConfig SqliteDatabaseConfig::delete_full(int busy_ms) noexcept
    {
        SqliteDatabaseConfig cfg;
        cfg.journal_mode = JournalMode::Delete;
        cfg.synchronous = SynchronousMode::Full;
        cfg.busy_timeout_ms = busy_ms;
        cfg.label = "DELETE+FULL";
        return cfg;
    }

    SqliteDatabaseConfig SqliteDatabaseConfig::delete_extra(int busy_ms) noexcept
    {
        SqliteDatabaseConfig cfg;
        cfg.journal_mode = JournalMode::Delete;
        cfg.synchronous = SynchronousMode::Extra;
        cfg.busy_timeout_ms = busy_ms;
        cfg.label = "DELETE+EXTRA";
        return cfg;
    }

    SqliteDatabaseConfig SqliteDatabaseConfig::wal_full(int busy_ms, int autocheckpoint) noexcept
    {
        SqliteDatabaseConfig cfg;
        cfg.journal_mode = JournalMode::Wal;
        cfg.synchronous = SynchronousMode::Full;
        cfg.busy_timeout_ms = busy_ms;
        cfg.wal_autocheckpoint = autocheckpoint;
        cfg.label = "WAL+FULL";
        return cfg;
    }

    SqliteDatabaseConfig SqliteDatabaseConfig::wal_normal(int busy_ms, int autocheckpoint) noexcept
    {
        SqliteDatabaseConfig cfg;
        cfg.journal_mode = JournalMode::Wal;
        cfg.synchronous = SynchronousMode::Normal;
        cfg.busy_timeout_ms = busy_ms;
        cfg.wal_autocheckpoint = autocheckpoint;
        cfg.label = "WAL+NORMAL";
        return cfg;
    }

    SqliteDatabaseConfig SqliteDatabaseConfig::career() noexcept
    {
        SqliteDatabaseConfig cfg = wal_full();
        cfg.cache_size = -96'000; // the working set of a large world after ten years (T7.1)
        cfg.wal_autocheckpoint = 8'000;
        cfg.stable_plans = true;
        cfg.label = "WAL+FULL career";
        return cfg;
    }

    const char* journal_mode_name(JournalMode mode) noexcept
    {
        return (mode == JournalMode::Wal) ? "wal" : "delete";
    }

    const char* synchronous_mode_name(SynchronousMode mode) noexcept
    {
        switch (mode)
        {
            case SynchronousMode::Normal: return "NORMAL";
            case SynchronousMode::Full: return "FULL";
            case SynchronousMode::Extra: return "EXTRA";
            default: return "FULL";
        }
    }

    bool read_effective_sqlite_configuration(
        SqliteConnection& conn,
        EffectiveSqliteConfig& out_config,
        std::string* error_message
    )
    {
        if (!conn.is_open())
        {
            if (error_message != nullptr) *error_message = "Connection is not open.";
            return false;
        }

        SqlitePragmaConfig base;
        if (!conn.read_effective_pragmas(base))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }

        out_config.foreign_keys = base.foreign_keys;
        out_config.journal_mode = base.journal_mode;
        out_config.synchronous = base.synchronous;
        out_config.page_size = base.page_size;
        out_config.cache_size = base.cache_size;
        out_config.page_count = base.page_count;

        if (!conn.query_int64("PRAGMA freelist_count;", out_config.freelist_count) ||
            !conn.query_int64("PRAGMA busy_timeout;", out_config.busy_timeout_ms) ||
            !conn.query_int64("PRAGMA wal_autocheckpoint;", out_config.wal_autocheckpoint))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }

        return true;
    }

    bool apply_sqlite_configuration(
        SqliteConnection& conn,
        const SqliteDatabaseConfig& config,
        EffectiveSqliteConfig* out_effective,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg)
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        if (!conn.is_open())
        {
            return fail("Database connection is not open.");
        }

        if (sqlite3_busy_timeout(conn.handle(), config.busy_timeout_ms) != SQLITE_OK)
        {
            return fail("Failed to apply sqlite3_busy_timeout.");
        }

        char sql_buf[128];
        if (config.page_size > 0)
        {
            std::snprintf(sql_buf, sizeof(sql_buf), "PRAGMA page_size = %lld;",
                          static_cast<long long>(config.page_size));
            if (!conn.execute(sql_buf)) return fail(conn.last_error());
        }

        std::snprintf(sql_buf, sizeof(sql_buf), "PRAGMA cache_size = %lld;",
                      static_cast<long long>(config.cache_size));
        if (!conn.execute(sql_buf)) return fail(conn.last_error());

        if (config.stable_plans)
        {
            int on = 0;
            if (sqlite3_db_config(conn.handle(), SQLITE_DBCONFIG_ENABLE_QPSG, 1, &on) != SQLITE_OK || on != 1)
            {
                return fail("Failed to turn on stable query plans.");
            }
        }

        if (!conn.execute(config.foreign_keys ? "PRAGMA foreign_keys = ON;" : "PRAGMA foreign_keys = OFF;"))
        {
            return fail(conn.last_error());
        }

        std::snprintf(sql_buf, sizeof(sql_buf), "PRAGMA journal_mode = %s;",
                      journal_mode_name(config.journal_mode));
        if (!conn.execute(sql_buf)) return fail(conn.last_error());

        std::snprintf(sql_buf, sizeof(sql_buf), "PRAGMA synchronous = %s;",
                      synchronous_mode_name(config.synchronous));
        if (!conn.execute(sql_buf)) return fail(conn.last_error());

        std::snprintf(sql_buf, sizeof(sql_buf), "PRAGMA wal_autocheckpoint = %d;",
                      config.wal_autocheckpoint);
        if (!conn.execute(sql_buf)) return fail(conn.last_error());

        EffectiveSqliteConfig effective;
        if (!read_effective_sqlite_configuration(conn, effective, error_message))
        {
            return false;
        }

        const std::string expected_jm = journal_mode_name(config.journal_mode);
        const std::int64_t expected_sync = static_cast<std::int64_t>(config.synchronous);
        const std::int64_t expected_fk = config.foreign_keys ? 1LL : 0LL;

        if (effective.journal_mode != expected_jm ||
            effective.synchronous != expected_sync ||
            effective.foreign_keys != expected_fk ||
            effective.busy_timeout_ms != static_cast<std::int64_t>(config.busy_timeout_ms) ||
            effective.wal_autocheckpoint != static_cast<std::int64_t>(config.wal_autocheckpoint))
        {
            return fail("Effective SQLite configuration mismatch after PRAGMA application.");
        }

        if (out_effective != nullptr)
        {
            *out_effective = effective;
        }
        return true;
    }

    bool run_wal_checkpoint(
        SqliteConnection& conn,
        int checkpoint_mode,
        WalCheckpointResult& out_result,
        std::string* error_message
    )
    {
        if (!conn.is_open())
        {
            if (error_message != nullptr) *error_message = "Connection is not open.";
            return false;
        }

        out_result = WalCheckpointResult{};
        out_result.rc = sqlite3_wal_checkpoint_v2(
            conn.handle(),
            "main",
            checkpoint_mode,
            &out_result.log_frames,
            &out_result.checkpointed_frames
        );
        out_result.busy_blocked = (out_result.rc == SQLITE_BUSY);
        if (out_result.rc != SQLITE_OK && out_result.rc != SQLITE_BUSY)
        {
            if (error_message != nullptr)
            {
                *error_message = sqlite3_errmsg(conn.handle());
            }
            return false;
        }
        return true;
    }

    bool backup_sqlite_database(
        SqliteConnection& source,
        const std::string& destination_path,
        std::string* error_message
    )
    {
        return backup_sqlite_database(
            source, destination_path, SqliteBackupOptions{}, nullptr, error_message);
    }

    bool backup_sqlite_database(
        SqliteConnection& source,
        const std::string& destination_path,
        const SqliteBackupOptions& options,
        SqliteBackupStats* out_stats,
        std::string* error_message
    )
    {
        SqliteBackupStats stats;
        auto finish_stats = [&]() noexcept
        {
            if (out_stats != nullptr)
            {
                *out_stats = stats;
            }
        };

        auto fail = [&](const std::string& msg, int rc = SQLITE_ERROR)
        {
            stats.last_rc = rc;
            finish_stats();
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        if (!source.is_open()) return fail("Source connection is not open.", SQLITE_MISUSE);
        if (destination_path.empty()) return fail("Destination backup path is empty.", SQLITE_MISUSE);

        auto remove_db_and_sidecars = [](const std::filesystem::path& p) noexcept
        {
            std::error_code ec;
            std::filesystem::remove(p, ec);
            std::filesystem::remove(core::platform::with_suffix(p, "-wal"), ec);
            std::filesystem::remove(core::platform::with_suffix(p, "-shm"), ec);
            std::filesystem::remove(core::platform::with_suffix(p, "-journal"), ec);
        };

        const std::filesystem::path final_path = core::platform::path_from_utf8(destination_path);
        const char* raw_src_filename = sqlite3_db_filename(source.handle(), "main");
        if (raw_src_filename != nullptr && raw_src_filename[0] != '\0')
        {
            const std::filesystem::path src_path = core::platform::path_from_utf8(raw_src_filename);
            std::error_code cmp_ec;
            const auto canon_src = std::filesystem::weakly_canonical(src_path, cmp_ec);
            std::error_code dst_ec;
            const auto canon_dst = std::filesystem::weakly_canonical(final_path, dst_ec);
            if ((!cmp_ec && !dst_ec && canon_src == canon_dst) ||
                std::filesystem::equivalent(src_path, final_path, cmp_ec))
            {
                return fail("Destination backup path aliases active source database.", SQLITE_MISUSE);
            }

            const char* suffixes[] = {"-wal", "-shm", "-journal"};
            for (const char* sfx : suffixes)
            {
                const std::filesystem::path sidecar_p = core::platform::with_suffix(src_path, sfx);
                std::error_code s_ec;
                const auto canon_side = std::filesystem::weakly_canonical(sidecar_p, s_ec);
                if ((!s_ec && !dst_ec && canon_side == canon_dst) ||
                    std::filesystem::equivalent(sidecar_p, final_path, s_ec))
                {
                    return fail("Destination backup path aliases source SQLite sidecar.", SQLITE_MISUSE);
                }
            }
        }

        static std::atomic<std::uint64_t> backup_temp_seq{0};
        std::filesystem::path staging_path;
        for (int attempt = 0; attempt < 32; ++attempt)
        {
            const std::uint64_t seq = backup_temp_seq.fetch_add(1, std::memory_order_relaxed) + 1ULL;
            std::filesystem::path candidate = core::platform::path_from_utf8(destination_path + ".backup_tmp." + std::to_string(seq));
            std::error_code ex_ec;
            if (!std::filesystem::exists(candidate, ex_ec))
            {
                staging_path = std::move(candidate);
                break;
            }
        }
        if (staging_path.empty())
        {
            return fail("Unable to allocate unique backup staging filename.", SQLITE_CANTOPEN);
        }

        struct StagingCleanupGuard
        {
            std::filesystem::path path;
            bool keep = false;
            void (*cleanup_fn)(const std::filesystem::path&) noexcept = nullptr;

            ~StagingCleanupGuard() noexcept
            {
                if (!keep && cleanup_fn != nullptr)
                {
                    cleanup_fn(path);
                }
            }
        };

        remove_db_and_sidecars(staging_path);
        StagingCleanupGuard staging_guard{staging_path, false, remove_db_and_sidecars};

        SqliteConnection dest;
        if (!dest.open(core::platform::utf8_from_path(staging_path), true))
        {
            return fail("Failed to open staging backup destination: " + dest.last_error(), SQLITE_CANTOPEN);
        }

        const auto cancelled = [&options]() noexcept { return options.cancel != nullptr && options.cancel->load(std::memory_order_relaxed); };
        if (options.cancel != nullptr)
        {
            sqlite3_progress_handler(dest.handle(), 20'000, [](void* flag) { return static_cast<const std::atomic<bool>*>(flag)->load(std::memory_order_relaxed) ? 1 : 0; },
                                     const_cast<std::atomic<bool>*>(options.cancel));
        }

        const int pages_per_step = (options.pages_per_step == 0) ? -1 : options.pages_per_step;
        sqlite3_backup* backup = nullptr;
        int init_rc = SQLITE_OK;
        while (true)
        {
            backup = sqlite3_backup_init(dest.handle(), "main", source.handle(), "main");
            if (backup != nullptr)
            {
                break;
            }
            init_rc = sqlite3_errcode(dest.handle());
            if ((init_rc == SQLITE_BUSY || init_rc == SQLITE_LOCKED) &&
                stats.retries_used < options.max_busy_retries)
            {
                ++stats.retries_used;
                if (options.retry_delay_ms > 0)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(options.retry_delay_ms));
                }
                continue;
            }
            return fail(std::string("sqlite3_backup_init failed: ") + sqlite3_errmsg(dest.handle()),
                        init_rc != SQLITE_OK ? init_rc : SQLITE_ERROR);
        }

        int step_rc = SQLITE_OK;
        while (true)
        {
            if (cancelled())
            {
                step_rc = SQLITE_INTERRUPT;
                break;
            }
            const auto step_started = std::chrono::steady_clock::now();
            step_rc = sqlite3_backup_step(backup, pages_per_step);
            if (step_rc == SQLITE_DONE)
            {
                break;
            }
            if (step_rc == SQLITE_OK)
            {
                if (options.gentle)
                {
                    core::platform::sync_file(staging_path);
                    std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(std::chrono::steady_clock::now() - step_started, std::chrono::milliseconds(250)));
                }
                continue;
            }
            if ((step_rc == SQLITE_BUSY || step_rc == SQLITE_LOCKED) &&
                stats.retries_used < options.max_busy_retries)
            {
                ++stats.retries_used;
                if (options.retry_delay_ms > 0)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(options.retry_delay_ms));
                }
                continue;
            }
            break;
        }

        const int finish_rc = sqlite3_backup_finish(backup);
        backup = nullptr;

        if (step_rc != SQLITE_DONE || finish_rc != SQLITE_OK)
        {
            const int failure_rc = (step_rc != SQLITE_DONE) ? step_rc : finish_rc;
            note_trouble(failure_rc);
            return fail(std::string("SQLite online backup failed: step=") +
                            sqlite3_errstr(step_rc) + ", finish=" + sqlite3_errstr(finish_rc),
                        failure_rc);
        }

        // Persist backup in clean DELETE mode with foreign_keys, integrity, and FK constraints
        // verified before promoting over any existing backup target.
        std::string integrity_str;
        if (!dest.execute("PRAGMA journal_mode = DELETE;") ||
            !dest.execute("PRAGMA synchronous = FULL;") ||
            !dest.execute("PRAGMA foreign_keys = ON;") ||
            (!options.check && (!dest.query_text("PRAGMA integrity_check(1);", integrity_str) || integrity_str != "ok")))
        {
            if (cancelled()) return fail("Cancelled.", SQLITE_INTERRUPT);
            if (!integrity_str.empty() && integrity_str != "ok") note_trouble(Trouble::Damaged);
            return fail("Failed to finalize staging backup pragmas/integrity: " + (integrity_str.empty() || integrity_str == "ok" ? dest.last_error() : integrity_str),
                        SQLITE_CORRUPT);
        }

        if (options.check)
        {
            std::string why;
            if (!options.check(dest, &why)) return cancelled() ? fail("Cancelled.", SQLITE_INTERRUPT) : fail(why, SQLITE_CORRUPT);
        }
        else
        {
            auto fk_stmt = dest.prepare("PRAGMA foreign_key_check;");
            bool has_fk_row = false;
            bool fk_done = false;
            if (!fk_stmt.is_valid() || !fk_stmt.step(has_fk_row, fk_done) || has_fk_row || !fk_done)
            {
                return fail("Staging backup failed foreign_key_check validation.", SQLITE_CONSTRAINT);
            }
        }

        dest.close();

        std::error_code ec;
        std::filesystem::remove(core::platform::with_suffix(staging_path, "-wal"), ec);
        std::filesystem::remove(core::platform::with_suffix(staging_path, "-shm"), ec);
        std::filesystem::remove(core::platform::with_suffix(staging_path, "-journal"), ec);

        if (options.fail_after_staging_before_replace)
        {
            return fail("Injected backup failure before replacing destination file.", SQLITE_ABORT);
        }

        // Clean any stale destination sidecars only after the staging DB is completely closed and valid.
        std::filesystem::remove(core::platform::with_suffix(final_path, "-wal"), ec);
        std::filesystem::remove(core::platform::with_suffix(final_path, "-shm"), ec);
        std::filesystem::remove(core::platform::with_suffix(final_path, "-journal"), ec);

        std::filesystem::rename(staging_path, final_path, ec);
        if (ec)
        {
            return fail("Failed to move staged backup to destination: " + ec.message(), SQLITE_IOERR);
        }

        staging_guard.keep = true;
        stats.last_rc = SQLITE_OK;
        finish_stats();
        return true;
    }
}
