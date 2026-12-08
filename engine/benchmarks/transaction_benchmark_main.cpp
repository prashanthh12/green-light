#include "../src/application/world/world_fingerprint.h"
#include "../src/core/profiling/memory_profiler.h"
#include "../src/domain/world/world_config.h"
#include "../src/persistence/benchmark/transaction/recovery_workloads.h"
#include "../src/persistence/benchmark/transaction/transaction_fixture.h"
#include "../src/persistence/benchmark/transaction/transaction_workloads.h"
#include "../src/persistence/sqlite/sqlite_configuration.h"
#include "../src/persistence/sqlite/sqlite_connection.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    using namespace greenlight::persistence::sqlite;
    using namespace greenlight::persistence::benchmark;
    using namespace greenlight::persistence::benchmark::tx;
    using greenlight::core::profiling::bytes_to_decimal_mb;
    using greenlight::core::profiling::bytes_to_mib;
    using greenlight::core::profiling::capture_process_memory;
    using greenlight::domain::world::WorldConfig;

    void print_config_matrix(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 6: JOURNAL & SYNCHRONOUS CONFIGURATION MATRIX ---\n";
        const SqliteDatabaseConfig configs[] = {
            SqliteDatabaseConfig::delete_full(),
            SqliteDatabaseConfig::delete_extra(),
            SqliteDatabaseConfig::wal_full(),
            SqliteDatabaseConfig::wal_normal()
        };

        for (const auto& cfg : configs)
        {
            const auto dbp = work_dir / ("cfg_" + cfg.label + ".db");
            std::error_code ec;
            std::filesystem::remove(dbp, ec);
            std::filesystem::remove(dbp.string() + "-wal", ec);
            std::filesystem::remove(dbp.string() + "-shm", ec);
            std::filesystem::remove(dbp.string() + "-journal", ec);

            SqliteConnection conn;
            EffectiveSqliteConfig eff;
            std::string err;
            if (!conn.open(dbp.string()) || !apply_sqlite_configuration(conn, cfg, &eff, &err))
            {
                std::cout << "  " << cfg.label << " | FAIL: " << err << '\n';
                continue;
            }
            if (cfg.label == "DELETE+FULL")
            {
                const auto opts = conn.read_compile_options();
                std::cout << "SQLite Version: " << SqliteConnection::sqlite_version()
                          << " | Compile Options: " << opts.size() << '\n';
            }
            std::cout << "  " << cfg.label
                      << " | journal=" << eff.journal_mode
                      << " | sync=" << eff.synchronous
                      << " | fk=" << eff.foreign_keys
                      << " | page=" << eff.page_size
                      << " | cache=" << eff.cache_size
                      << " | busy=" << eff.busy_timeout_ms << "ms"
                      << " | autockpt=" << eff.wal_autocheckpoint << '\n';
            conn.close();
            std::filesystem::remove(dbp, ec);
            std::filesystem::remove(dbp.string() + "-wal", ec);
            std::filesystem::remove(dbp.string() + "-shm", ec);
            std::filesystem::remove(dbp.string() + "-journal", ec);
        }
    }

    void print_batching_line(const BatchingResult& r)
    {
        std::cout << std::fixed << std::setprecision(3);
        std::cout << "  " << r.config_label
                  << " | idx=" << r.index_label
                  << " | rows=" << r.total_records
                  << " | batch=" << r.batch_size
                  << " | tx=" << r.tx_count
                  << " | min/med/max=" << r.total_time.min_ms << " / "
                  << r.total_time.median_ms << " / " << r.total_time.max_ms << " ms"
                  << " | commit(med/p95/max)=" << r.commit_latency.median_ms << " / "
                  << r.commit_latency.p95_ms << " / " << r.commit_latency.max_ms << " ms"
                  << " | " << std::setprecision(0) << r.rows_per_sec << " rows/s"
                  << std::setprecision(3)
                  << " | db=" << bytes_to_decimal_mb(r.db_bytes) << " MB"
                  << " | sidecar_peak=" << bytes_to_decimal_mb(r.max_sidecar_bytes) << " MB"
                  << " | " << (r.passed ? "PASS" : "FAIL") << '\n';
    }

    bool run_batching_screening(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 7: TRANSACTION BATCHING SCREENING MATRIX ---\n";
        std::cout << "  [Intentional Skips]:\n"
                  << "    - DELETE+FULL / DELETE+EXTRA @ 10,000 x batch=1 skipped (prohibitive ~10k sync dir fsyncs/rep);\n"
                  << "      screened at 1,000 x batch=1 as rollback-journal per-tx baseline.\n"
                  << "    - Medium (100,000) x batch in {1, 10}, DELETE+EXTRA @ 100,000 x batch=100, and\n"
                  << "      Stress (1,000,000) x batch <= 1,000 (plus DELETE+FULL @ batch <= 10,000) skipped\n"
                  << "      to avoid excessive repeated rollback-journal/fsync write amplification per Section 7.\n";

        bool all_ok = true;
        auto run_and_print = [&](const SqliteDatabaseConfig& cfg, IndexProfile ip,
                                 std::uint32_t count, std::uint32_t batch, int warmup, int samples)
        {
            const auto r = run_batching_benchmark_case(
                (work_dir / "batch").string(), cfg, ip, count, batch, warmup, samples);
            print_batching_line(r);
            if (!r.passed) all_ok = false;
        };

        const SqliteDatabaseConfig all4[] = {
            SqliteDatabaseConfig::delete_full(),
            SqliteDatabaseConfig::delete_extra(),
            SqliteDatabaseConfig::wal_full(),
            SqliteDatabaseConfig::wal_normal()
        };

        // Bounded rollback-journal single-record fsync probe (1,000 rows @ batch=1).
        run_and_print(SqliteDatabaseConfig::delete_full(), IndexProfile::CoveringC4Nine, 1000U, 1U, 0, 3);
        run_and_print(SqliteDatabaseConfig::delete_extra(), IndexProfile::CoveringC4Nine, 1000U, 1U, 0, 3);

        // Small (10,000 records): single-record for WAL modes + all batch sizes across 4 configs.
        run_and_print(SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 10000U, 1U, 0, 3);
        run_and_print(SqliteDatabaseConfig::wal_normal(), IndexProfile::CoveringC4Nine, 10000U, 1U, 1, 5);
        for (const auto& cfg : all4)
        {
            for (const std::uint32_t b : {10U, 100U, 1000U, 10000U})
            {
                const int smp = (b == 10U && cfg.journal_mode == JournalMode::Delete) ? 3 : 5;
                run_and_print(cfg, IndexProfile::CoveringC4Nine, 10000U, b, 1, smp);
            }
        }

        // Medium (100,000 records): intermediate batch sizes across configs (DELETE+EXTRA starts at batch=1000).
        for (const auto& cfg : all4)
        {
            for (const std::uint32_t b : {100U, 1000U, 10000U, 100000U})
            {
                if (b == 100U && cfg.journal_mode == JournalMode::Delete &&
                    cfg.synchronous == SynchronousMode::Extra)
                {
                    continue;
                }
                const int smp = (b == 100U) ? 3 : 5;
                const int wm = (b == 100U) ? 0 : 1;
                run_and_print(cfg, IndexProfile::CoveringC4Nine, 100000U, b, wm, smp);
            }
        }

        // Stress (1,000,000 records): promising large-batch configs + Section 5 Original-9 vs C4-9 comparison.
        for (const std::uint32_t b : {100000U, 1000000U})
        {
            run_and_print(SqliteDatabaseConfig::delete_full(), IndexProfile::CoveringC4Nine, 1000000U, b, 0, 3);
        }
        for (const std::uint32_t b : {10000U, 100000U, 1000000U})
        {
            run_and_print(SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 1000000U, b, 0, 3);
            run_and_print(SqliteDatabaseConfig::wal_normal(), IndexProfile::CoveringC4Nine, 1000000U, b, 1, 3);
        }
        std::cout << "  [Section 5 Index Comparison on Stress 1M (Original-9 vs C4-9 @ batch=100,000)]:\n";
        run_and_print(SqliteDatabaseConfig::delete_full(), IndexProfile::OriginalNine, 1000000U, 100000U, 0, 3);
        run_and_print(SqliteDatabaseConfig::wal_full(), IndexProfile::OriginalNine, 1000000U, 100000U, 0, 3);
        run_and_print(SqliteDatabaseConfig::wal_full(), IndexProfile::OriginalNine, 1000000U, 10000U, 0, 3);

        return all_ok;
    }

    bool run_incremental_matrix(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 8: INCREMENTAL SIMULATION PERSISTENCE (SUSTAINED ACTIVITY) ---\n";
        bool all_ok = true;
        auto run_and_print = [&](const char* label, const WorldConfig& wcfg,
                                 const SqliteDatabaseConfig& cfg, IndexProfile ip,
                                 std::uint32_t days, std::uint32_t commit_every,
                                 std::uint32_t recs_per_day, int warmup, int samples)
        {
            const auto r = run_incremental_simulation_case(
                (work_dir / "inc").string(), label, wcfg, cfg, ip,
                days, commit_every, recs_per_day, warmup, samples);
            std::cout << std::fixed << std::setprecision(3);
            std::cout << "  " << r.scenario_label
                      << " | " << r.config_label
                      << " | " << r.index_label
                      << " | " << r.days << "d (commit/" << r.commit_interval_days << "d, "
                      << r.records_per_day << " rec/d)"
                      << " | total(min/med/max)=" << r.total_time.min_ms << " / "
                      << r.total_time.median_ms << " / " << r.total_time.max_ms << " ms"
                      << " | commit(med/p95)=" << r.commit_latency.median_ms << " / "
                      << r.commit_latency.p95_ms << " ms"
                      << " | fin_rows=" << r.persisted_fin_rows
                      << " | db=" << bytes_to_decimal_mb(r.db_bytes) << " MB"
                      << " | wal_peak=" << bytes_to_decimal_mb(r.wal_bytes) << " MB"
                      << " | " << (r.invariants_ok ? "PASS" : "FAIL") << '\n';
            if (!r.invariants_ok) all_ok = false;
        };

        const SqliteDatabaseConfig cfgs4[] = {
            SqliteDatabaseConfig::delete_full(),
            SqliteDatabaseConfig::delete_extra(),
            SqliteDatabaseConfig::wal_full(),
            SqliteDatabaseConfig::wal_normal()
        };

        // 1-day atomic simulation tick across MVP (5 rec/d) and Stress (50 rec/d)
        for (const auto& cfg : cfgs4)
        {
            run_and_print("MVP-1d", WorldConfig::mvp(), cfg, IndexProfile::CoveringC4Nine, 1U, 1U, 5U, 1, 5);
        }
        for (const auto& cfg : cfgs4)
        {
            run_and_print("Stress-1d", WorldConfig::stress(), cfg, IndexProfile::CoveringC4Nine, 1U, 1U, 50U, 1, 5);
        }

        // 30-day per-day vs 30-day batched across MVP, Medium, Stress
        const SqliteDatabaseConfig cfgs3[] = {
            SqliteDatabaseConfig::delete_full(),
            SqliteDatabaseConfig::wal_full(),
            SqliteDatabaseConfig::wal_normal()
        };
        for (const auto& cfg : cfgs3)
        {
            run_and_print("MVP-30d-daily", WorldConfig::mvp(), cfg, IndexProfile::CoveringC4Nine, 30U, 1U, 5U, 1, 5);
            run_and_print("MVP-30d-batch", WorldConfig::mvp(), cfg, IndexProfile::CoveringC4Nine, 30U, 30U, 5U, 1, 5);
            run_and_print("Med-30d-daily", WorldConfig::medium(), cfg, IndexProfile::CoveringC4Nine, 30U, 1U, 20U, 1, 5);
            run_and_print("Stress-30d-daily", WorldConfig::stress(), cfg, IndexProfile::CoveringC4Nine, 30U, 1U, 50U, 1, 3);
            run_and_print("Stress-30d-batch", WorldConfig::stress(), cfg, IndexProfile::CoveringC4Nine, 30U, 30U, 50U, 1, 3);
        }

        // 365-day & 3,650-day sustained persistence + Original-9 vs C4-9 comparison
        run_and_print("MVP-365d-daily", WorldConfig::mvp(), SqliteDatabaseConfig::delete_full(), IndexProfile::CoveringC4Nine, 365U, 1U, 5U, 0, 3);
        run_and_print("MVP-365d-daily", WorldConfig::mvp(), SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 365U, 1U, 5U, 0, 3);
        run_and_print("MVP-365d-daily", WorldConfig::mvp(), SqliteDatabaseConfig::wal_full(), IndexProfile::OriginalNine, 365U, 1U, 5U, 0, 3);
        run_and_print("MVP-365d-batch30", WorldConfig::mvp(), SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 365U, 30U, 5U, 0, 3);
        run_and_print("MVP-365d-daily", WorldConfig::mvp(), SqliteDatabaseConfig::wal_normal(), IndexProfile::CoveringC4Nine, 365U, 1U, 5U, 0, 3);
        run_and_print("Stress-365d-daily", WorldConfig::stress(), SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 365U, 1U, 50U, 0, 3);
        run_and_print("MVP-3650d-daily", WorldConfig::mvp(), SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 3650U, 1U, 5U, 0, 3);
        run_and_print("MVP-3650d-batch30", WorldConfig::mvp(), SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 3650U, 30U, 5U, 0, 3);

        return all_ok;
    }

    bool run_concurrency_matrix(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 10: CONCURRENT READER/WRITER BENCHMARK (Medium 100k+ base) ---\n";
        bool all_ok = true;
        const SqliteDatabaseConfig cfgs[] = {
            SqliteDatabaseConfig::delete_full(5000),
            SqliteDatabaseConfig::wal_full(5000, 1000),
            SqliteDatabaseConfig::wal_normal(5000, 1000)
        };
        for (const auto& cfg : cfgs)
        {
            for (const int n_readers : {0, 1, 2, 4})
            {
                const auto r = run_concurrency_case(
                    (work_dir / "conc").string(), cfg, n_readers, 200, 20);
                std::cout << std::fixed << std::setprecision(3);
                std::cout << "  " << r.config_label
                          << " | readers=" << r.reader_threads
                          << " | w_commits=" << r.writer_commits
                          << " | w_tx/s=" << std::setprecision(1) << r.writer_tx_per_sec
                          << std::setprecision(3)
                          << " | w_commit(med/p95/max)=" << r.writer_commit.median_ms << " / "
                          << r.writer_commit.p95_ms << " / " << r.writer_commit.max_ms << " ms"
                          << " | r_queries=" << r.reader_queries
                          << " | r_lat(med/p95/p99/max)=" << r.reader_latency.median_ms << " / "
                          << r.reader_latency.p95_ms << " / " << r.reader_latency.p99_ms << " / "
                          << r.reader_latency.max_ms << " ms"
                          << " | busy=" << r.busy_count
                          << " | locked=" << r.locked_count
                          << " | retries=" << r.retry_count
                          << " | wait=" << r.lock_wait_ms << "ms"
                          << " | timeout=" << r.busy_timeout_ms << "ms"
                          << " | snaps=" << r.snapshot_checks << " (fail=" << r.snapshot_failures << ")"
                          << " | peak_rss=" << bytes_to_mib(r.peak_rss_bytes) << " MiB"
                          << " | " << (r.passed ? "PASS" : "FAIL") << '\n';
                for (const auto& rq : r.reader_by_query)
                {
                    std::cout << "    [" << rq.query_name
                              << "] n=" << rq.stats.sample_count
                              << " | med=" << rq.stats.median_ms
                              << " | p95=" << rq.stats.p95_ms
                              << " | p99=" << rq.stats.p99_ms
                              << " | max=" << rq.stats.max_ms << " ms\n";
                }
                if (!r.passed) all_ok = false;
            }
        }
        return all_ok;
    }

    bool run_checkpoint_matrix(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 11: WAL CHECKPOINT MANAGEMENT ---\n";
        const auto cases = run_wal_checkpoint_suite((work_dir / "ckpt").string());
        bool all_ok = !cases.empty();
        for (const auto& c : cases)
        {
            std::cout << std::fixed << std::setprecision(3);
            std::cout << "  " << c.scenario_label
                      << " | autockpt=" << c.autocheckpoint
                      << " | mode=" << c.explicit_mode
                      << " | write=" << c.write_total_ms << " ms"
                      << " | wal_before=" << c.wal_bytes_before << " B"
                      << " | wal_after=" << c.wal_bytes_after << " B"
                      << " | frames=" << c.frames_checkpointed << "/" << c.frames_in_wal
                      << " | ckpt=" << c.checkpoint_ms << " ms"
                      << " | blocked=" << (c.busy_blocked ? "YES" : "NO")
                      << " | db=" << bytes_to_decimal_mb(c.final_db_bytes) << " MB"
                      << " | " << (c.passed ? "PASS" : "FAIL") << '\n';
            if (!c.passed) all_ok = false;
        }
        return all_ok;
    }

    bool run_recovery_matrix(const std::string& exe_path, const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 12: INTERRUPTED PROCESS RECOVERY MATRIX ---\n";
        const std::vector<SqliteDatabaseConfig> cfgs = {
            SqliteDatabaseConfig::delete_full(),
            SqliteDatabaseConfig::wal_full()
        };
        const auto cases = run_recovery_suite(exe_path, (work_dir / "rec").string(), cfgs);
        bool all_ok = !cases.empty();
        for (const auto& c : cases)
        {
            std::cout << "  " << c.config_label
                      << " | stage=" << c.stage_name
                      << " | killed=" << (c.child_terminated ? "YES" : "NO")
                      << " | integrity=" << (c.integrity_ok ? "ok" : "FAIL")
                      << " | fk=" << (c.foreign_keys_ok ? "ok" : "FAIL")
                      << " | fin=" << c.fin_count_after << "/" << c.expected_fin_count_after
                      << " | cash=" << c.studio_cash_after << "/" << c.expected_cash_after
                      << " | " << (c.passed() ? "PASS" : "FAIL") << '\n';
            if (!c.passed()) all_ok = false;
        }
        return all_ok;
    }

    bool run_growth_matrix(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- SECTION 14: LONG-TERM DATABASE GROWTH (365d & 3,650d SUSTAINED) ---\n";
        bool all_ok = true;
        auto run_and_print = [&](const char* label, const SqliteDatabaseConfig& cfg,
                                 IndexProfile ip, std::uint32_t days)
        {
            const auto g = run_long_term_growth_case(
                (work_dir / "growth").string(), label, cfg, ip, days);
            std::cout << std::fixed << std::setprecision(3);
            std::cout << "  " << g.label
                      << " | " << g.config_label
                      << " | " << g.index_label
                      << " | " << g.days << "d"
                      << " | fin=" << g.fin_rows_start << "->" << g.fin_rows_end
                      << " | evts=" << g.event_rows_end
                      << " | db=" << bytes_to_decimal_mb(g.db_bytes_start) << "->"
                      << bytes_to_decimal_mb(g.db_bytes_end) << " MB"
                      << " | wal_hw=" << bytes_to_decimal_mb(g.wal_high_water_bytes) << " MB"
                      << " | pages=" << g.page_count_end << " (free=" << g.freelist_count_end << ")"
                      << " | Q08=" << g.q08_start_ms << "->" << g.q08_end_ms << "ms"
                      << " | Q12=" << g.q12_start_ms << "->" << g.q12_end_ms << "ms"
                      << " | Q20=" << g.q20_start_ms << "->" << g.q20_end_ms << "ms"
                      << " | peak_rss=" << bytes_to_mib(g.peak_rss_bytes) << " MiB"
                      << " | " << (g.passed ? "PASS" : "FAIL") << '\n';
            if (!g.passed) all_ok = false;
        };

        run_and_print("365d-Sustained", SqliteDatabaseConfig::delete_full(), IndexProfile::CoveringC4Nine, 365U);
        run_and_print("365d-Sustained", SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 365U);
        run_and_print("365d-Sustained", SqliteDatabaseConfig::wal_full(), IndexProfile::OriginalNine, 365U);
        run_and_print("3650d-Sustained", SqliteDatabaseConfig::wal_full(), IndexProfile::CoveringC4Nine, 3650U);
        run_and_print("3650d-Sustained", SqliteDatabaseConfig::wal_full(), IndexProfile::OriginalNine, 3650U);
        return all_ok;
    }

    int run_memory_mode(const std::filesystem::path& work_dir)
    {
        std::cout << "========================================\n";
        std::cout << " T1.5 TRANSACTION MEMORY PROFILE\n";
        std::cout << "========================================\n";
        const auto m0 = capture_process_memory();
        std::cout << "  [1. Startup] PeakRSS=" << bytes_to_mib(m0.peak_rss_bytes) << " MiB\n";

        const auto conc = run_concurrency_case(
            (work_dir / "mem_conc").string(), SqliteDatabaseConfig::wal_full(), 4, 200, 20);
        const auto m1 = capture_process_memory();
        std::cout << "  [2. After WAL+FULL 4-reader concurrency (Medium 100k+)] RSS="
                  << bytes_to_mib(m1.current_rss_bytes) << " MiB | PeakRSS="
                  << bytes_to_mib(m1.peak_rss_bytes) << " MiB | Private="
                  << bytes_to_mib(m1.private_bytes) << " MiB\n";

        const auto bat = run_batching_benchmark_case(
            (work_dir / "mem_stress").string(), SqliteDatabaseConfig::wal_full(),
            IndexProfile::CoveringC4Nine, 1000000U, 100000U, 0, 1);
        const auto m2 = capture_process_memory();
        std::cout << "  [3. After WAL+FULL 1M Stress batch insert] RSS="
                  << bytes_to_mib(m2.current_rss_bytes) << " MiB | PeakRSS="
                  << bytes_to_mib(m2.peak_rss_bytes) << " MiB | Private="
                  << bytes_to_mib(m2.private_bytes) << " MiB\n";
        std::cout << "Memory Budget (< 128 MiB Peak RSS): "
                  << ((m2.peak_rss_bytes < 128ULL * 1024ULL * 1024ULL && conc.passed && bat.passed) ? "PASS" : "FAIL")
                  << '\n';
        return (conc.passed && bat.passed) ? 0 : 1;
    }

    int run_shortlist_mode(const std::filesystem::path& work_dir)
    {
        std::cout << "========================================\n";
        std::cout << " T1.5 SHORTLISTED CONFIGURATIONS SESSION\n";
        std::cout << "========================================\n";
        bool ok = true;
        const SqliteDatabaseConfig shortlisted[] = {
            SqliteDatabaseConfig::delete_full(5000),
            SqliteDatabaseConfig::wal_full(5000, 1000),
            SqliteDatabaseConfig::wal_normal(5000, 1000)
        };
        for (const auto& cfg : shortlisted)
        {
            const auto b = run_batching_benchmark_case(
                (work_dir / "sl_batch").string(), cfg, IndexProfile::CoveringC4Nine,
                100000U, 1000U, 1, 5);
            print_batching_line(b);
            if (!b.passed) ok = false;

            const auto d1 = run_incremental_simulation_case(
                (work_dir / "sl_inc").string(), "Shortlist-MVP-1d", WorldConfig::mvp(),
                cfg, IndexProfile::CoveringC4Nine, 1U, 1U, 5U, 1, 5);
            const auto d_stress = run_incremental_simulation_case(
                (work_dir / "sl_inc").string(), "Shortlist-Stress-1d", WorldConfig::stress(),
                cfg, IndexProfile::CoveringC4Nine, 1U, 1U, 50U, 1, 5);
            const auto d30 = run_incremental_simulation_case(
                (work_dir / "sl_inc").string(), "Shortlist-MVP-30d", WorldConfig::mvp(),
                cfg, IndexProfile::CoveringC4Nine, 30U, 1U, 5U, 1, 5);
            std::cout << std::fixed << std::setprecision(3)
                      << "  " << cfg.label
                      << " | MVP-1d med=" << d1.total_time.median_ms << " ms"
                      << " | Stress-1d med=" << d_stress.total_time.median_ms << " ms"
                      << " | MVP-30d med=" << d30.total_time.median_ms << " ms\n";
            if (!d1.invariants_ok || !d_stress.invariants_ok || !d30.invariants_ok) ok = false;

            const auto c4 = run_concurrency_case(
                (work_dir / "sl_conc").string(), cfg, 4, 200, 20);
            std::cout << std::fixed << std::setprecision(3)
                      << "  " << cfg.label << " (4 readers)"
                      << " | w_tx/s=" << std::setprecision(1) << c4.writer_tx_per_sec
                      << std::setprecision(3)
                      << " | w_med=" << c4.writer_commit.median_ms << " ms"
                      << " | r_n=" << c4.reader_queries
                      << " | r_med/p95/p99/max=" << c4.reader_latency.median_ms << " / "
                      << c4.reader_latency.p95_ms << " / " << c4.reader_latency.p99_ms << " / "
                      << c4.reader_latency.max_ms << " ms"
                      << " | busy=" << c4.busy_count
                      << " | retries=" << c4.retry_count
                      << " | fails=" << c4.snapshot_failures
                      << " | " << (c4.passed ? "PASS" : "FAIL") << '\n';
            if (!c4.passed) ok = false;
        }
        return ok ? 0 : 1;
    }
}

int main(int argc, char* argv[])
{
    std::cout << std::unitbuf;
    std::string mode = "benchmark";
    std::string db_path;
    std::string cfg_name = "wal_full";
    std::string stage_name;
    std::string ready_file;
    std::string exe_path = (argc > 0 && argv[0] != nullptr) ? argv[0] : "greenlight_transaction_benchmark";
    std::filesystem::path work_dir =
        std::filesystem::temp_directory_path() / "greenlight_tx_bench";

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--mode=", 0) == 0) mode = arg.substr(7);
        else if (arg.rfind("--db=", 0) == 0) db_path = arg.substr(5);
        else if (arg.rfind("--cfg=", 0) == 0) cfg_name = arg.substr(6);
        else if (arg.rfind("--stage=", 0) == 0) stage_name = arg.substr(8);
        else if (arg.rfind("--ready=", 0) == 0) ready_file = arg.substr(8);
        else if (arg.rfind("--dir=", 0) == 0) work_dir = arg.substr(6);
    }

    if (mode == "recovery-child")
    {
        CrashStage st = CrashStage::BeforeBegin;
        if (!parse_crash_stage(stage_name, st)) return 10;
        SqliteDatabaseConfig cfg = SqliteDatabaseConfig::wal_full();
        if (cfg_name == "delete_full") cfg = SqliteDatabaseConfig::delete_full();
        else if (cfg_name == "delete_extra") cfg = SqliteDatabaseConfig::delete_extra();
        else if (cfg_name == "wal_normal") cfg = SqliteDatabaseConfig::wal_normal();
        return run_recovery_child_process(db_path, cfg, st, ready_file);
    }

    std::error_code ec;
    std::filesystem::create_directories(work_dir, ec);

    if (mode == "export-wal-backup")
    {
        std::uint64_t fin_cnt = 0;
        std::int64_t fin_sum = 0;
        std::uint64_t world_fp = 0;
        std::string err;
        if (!run_wal_backup_export((work_dir / "wal_exp").string(), db_path, 2026U,
                                   fin_cnt, fin_sum, world_fp, &err))
        {
            std::cerr << "FAIL export-wal-backup: " << err << '\n';
            return 1;
        }
        std::cout << "EXPORT WAL BACKUP OK: " << db_path
                  << " | fin_count=" << fin_cnt
                  << " | fin_sum=" << fin_sum
                  << " | world_fp=0x" << std::hex << world_fp << std::dec << '\n';
        return 0;
    }

    if (mode == "verify-wal-backup")
    {
        // Deterministic expected invariants for seed=2026 MVP + 25 committed WAL ops:
        const auto world = build_tx_world(WorldConfig::mvp(), 2026U, 2000000000LL);
        const auto fin = generate_financial_records(world, 10000U, 2026U);
        std::int64_t fin_sum = 250000LL;
        for (const auto& r : fin) fin_sum += r.amount_minor;
        const std::uint64_t world_fp = greenlight::application::world::compute_world_fingerprint(world);
        std::string err;
        if (!verify_backed_up_portable_db(db_path, 10025ULL, fin_sum, world_fp, &err))
        {
            std::cerr << "FAIL verify-wal-backup: " << err << '\n';
            return 1;
        }
        std::cout << "VERIFY WAL BACKUP OK: " << db_path
                  << " | fin_count=10025 | fin_sum=" << fin_sum
                  << " | world_fp=0x" << std::hex << world_fp << std::dec << '\n';
        return 0;
    }

    if (mode == "concurrency")
    {
        const bool ok = run_concurrency_matrix(work_dir);
        std::filesystem::remove_all(work_dir, ec);
        return ok ? 0 : 1;
    }

    if (mode == "memory")
    {
        return run_memory_mode(work_dir);
    }

    if (mode == "shortlist")
    {
        const int rc = run_shortlist_mode(work_dir);
        std::filesystem::remove_all(work_dir, ec);
        return rc;
    }

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT TRANSACTION SUITE (T1.5)\n";
    std::cout << "========================================\n";

    print_config_matrix(work_dir);
    const bool batch_ok = run_batching_screening(work_dir);
    const bool inc_ok = run_incremental_matrix(work_dir);
    const bool conc_ok = run_concurrency_matrix(work_dir);
    const bool cp_ok = run_checkpoint_matrix(work_dir);
    const bool rec_ok = run_recovery_matrix(exe_path, work_dir);
    const bool growth_ok = run_growth_matrix(work_dir);

    std::filesystem::remove_all(work_dir, ec);

    const auto mem_final = capture_process_memory();
    std::cout << "\n========================================\n";
    std::cout << "T1.5 TRANSACTION BENCHMARK SUMMARY\n";
    std::cout << "  Batching:    " << (batch_ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Incremental: " << (inc_ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Concurrency: " << (conc_ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Checkpoints: " << (cp_ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Recovery:    " << (rec_ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Growth:      " << (growth_ok ? "PASS" : "FAIL") << '\n';
    std::cout << std::fixed << std::setprecision(3)
              << "  Overall Peak RSS: " << bytes_to_mib(mem_final.peak_rss_bytes) << " MiB\n";
    std::cout << "========================================\n";

    return (batch_ok && inc_ok && conc_ok && cp_ok && rec_ok && growth_ok) ? 0 : 1;
}
