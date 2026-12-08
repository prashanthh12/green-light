#include "transaction_workloads.h"

#include "../../../application/world/world_fingerprint.h"
#include "../../../core/profiling/memory_profiler.h"
#include "../sqlite_benchmark_repository.h"
#include "../../sqlite/sqlite_transaction.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <thread>

namespace greenlight::persistence::benchmark::tx
{
    namespace
    {
        std::uint64_t file_size_or_zero(const std::filesystem::path& p) noexcept
        {
            std::error_code ec;
            const auto sz = std::filesystem::file_size(p, ec);
            return ec ? 0ULL : static_cast<std::uint64_t>(sz);
        }

        std::uint64_t sidecar_bytes(const std::filesystem::path& db_path) noexcept
        {
            return file_size_or_zero(db_path.string() + "-wal") +
                   file_size_or_zero(db_path.string() + "-journal");
        }

        void remove_all_db_files(const std::filesystem::path& db_path) noexcept
        {
            std::error_code ec;
            std::filesystem::remove(db_path, ec);
            std::filesystem::remove(db_path.string() + "-journal", ec);
            std::filesystem::remove(db_path.string() + "-wal", ec);
            std::filesystem::remove(db_path.string() + "-shm", ec);
        }

        double ms_between(
            std::chrono::steady_clock::time_point t0,
            std::chrono::steady_clock::time_point t1
        ) noexcept
        {
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        }
    }

    LatencyStats compute_latency_stats(std::vector<double> samples)
    {
        LatencyStats st;
        if (samples.empty()) return st;
        std::sort(samples.begin(), samples.end());
        st.sample_count = samples.size();
        st.min_ms = samples.front();
        st.median_ms = samples[samples.size() / 2U];
        const auto p_idx = [&](double q) -> std::size_t
        {
            const double raw = q * static_cast<double>(samples.size() - 1U);
            return static_cast<std::size_t>(std::floor(raw));
        };
        st.p95_ms = samples[p_idx(0.95)];
        st.p99_ms = samples[p_idx(0.99)];
        st.max_ms = samples.back();
        return st;
    }

    BatchingResult run_batching_benchmark_case(
        const std::string& work_dir,
        const sqlite::SqliteDatabaseConfig& config,
        IndexProfile index_profile,
        std::uint32_t record_count,
        std::uint32_t batch_size,
        int warmup,
        int samples
    )
    {
        BatchingResult res;
        res.config_label = config.label;
        res.index_label = index_profile_name(index_profile);
        res.total_records = record_count;
        res.batch_size = batch_size;
        res.samples = samples;

        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const std::filesystem::path db_path =
            std::filesystem::path(work_dir) / "batch_bench.db";

        const auto world = build_tx_world(domain::world::WorldConfig::mvp(), 2026U);
        const auto records = generate_financial_records(world, record_count, 2026U);
        if (world.studios.empty() || records.size() != record_count)
        {
            res.details = "Fixture generation failed.";
            return res;
        }
        std::int64_t expected_sum = 0;
        for (const auto& r : records) expected_sum += r.amount_minor;

        std::vector<double> total_samples;
        std::vector<double> last_commit_latencies;
        std::uint64_t last_tx_count = 0;
        std::uint64_t last_db_bytes = 0;
        std::uint64_t last_max_sidecar = 0;

        const int total_runs = warmup + samples;
        for (int run = 0; run < total_runs; ++run)
        {
            remove_all_db_files(db_path);
            sqlite::SqliteConnection conn;
            std::string err;
            if (!conn.open(db_path.string()) ||
                !sqlite::apply_sqlite_configuration(conn, config, nullptr, &err) ||
                !create_tx_schema(conn, false, &err) ||
                !seed_tx_world(conn, world, false, &err) ||
                !create_tx_indexes(conn, index_profile, false, &err))
            {
                res.details = "Setup failed: " + err;
                return res;
            }

            std::vector<double> commit_times;
            std::uint64_t tx_cnt = 0;
            std::uint64_t max_sidecar = 0;

            const auto t_all0 = std::chrono::steady_clock::now();
            auto stmt = conn.prepare(
                "INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) "
                "VALUES (?, ?, ?, ?, ?, ?);"
            );
            if (!stmt.is_valid())
            {
                res.details = conn.last_error();
                return res;
            }

            std::size_t idx = 0;
            while (idx < records.size())
            {
                const std::size_t batch_end =
                    std::min<std::size_t>(records.size(), idx + batch_size);
                sqlite::SqliteTransaction tx(conn);
                if (!tx.begin())
                {
                    res.details = conn.last_error();
                    return res;
                }
                for (; idx < batch_end; ++idx)
                {
                    const auto& r = records[idx];
                    if (!stmt.reset() ||
                        !stmt.bind_int64(1, r.id) ||
                        !stmt.bind_int64(2, r.studio_id) ||
                        !stmt.bind_int64(3, r.movie_id) ||
                        !stmt.bind_int64(4, r.record_day) ||
                        !stmt.bind_int64(5, r.amount_minor) ||
                        !stmt.bind_int64(6, r.kind))
                    {
                        res.details = stmt.last_error();
                        return res;
                    }
                    bool has_row = false;
                    bool done = false;
                    if (!stmt.step(has_row, done))
                    {
                        res.details = stmt.last_error();
                        return res;
                    }
                }
                const auto tc0 = std::chrono::steady_clock::now();
                if (!tx.commit())
                {
                    res.details = tx.last_error();
                    return res;
                }
                const auto tc1 = std::chrono::steady_clock::now();
                commit_times.push_back(ms_between(tc0, tc1));
                ++tx_cnt;

                // Sample sidecar size periodically cleanly (avoid statting 10k times in batch=1).
                if (tx_cnt == 1 || (idx == records.size()) || (tx_cnt % 50U == 0U))
                {
                    max_sidecar = std::max(max_sidecar, sidecar_bytes(db_path));
                }
            }
            stmt = {};
            const auto t_all1 = std::chrono::steady_clock::now();

            // Validate persisted count & sum outside the timed block.
            std::int64_t actual_cnt = 0;
            std::int64_t actual_sum = 0;
            if (!conn.query_int64("SELECT COUNT(*) FROM financial_record;", actual_cnt) ||
                !conn.query_int64("SELECT COALESCE(SUM(amount_minor), 0) FROM financial_record;", actual_sum))
            {
                res.details = conn.last_error();
                return res;
            }
            if (static_cast<std::uint64_t>(actual_cnt) != record_count || actual_sum != expected_sum)
            {
                res.details = "Persisted financial count or sum mismatch.";
                return res;
            }
            res.persisted_count = static_cast<std::uint64_t>(actual_cnt);
            res.persisted_sum = actual_sum;

            max_sidecar = std::max(max_sidecar, sidecar_bytes(db_path));
            conn.close();

            if (run >= warmup)
            {
                total_samples.push_back(ms_between(t_all0, t_all1));
                if (run == total_runs - 1)
                {
                    last_commit_latencies = std::move(commit_times);
                    last_tx_count = tx_cnt;
                    last_db_bytes = file_size_or_zero(db_path);
                    last_max_sidecar = max_sidecar;
                }
            }
        }
        remove_all_db_files(db_path);

        res.total_time = compute_latency_stats(total_samples);
        res.commit_latency = compute_latency_stats(last_commit_latencies);
        res.tx_count = last_tx_count;
        res.rows_per_sec = (res.total_time.median_ms > 0.0)
            ? (static_cast<double>(record_count) * 1000.0 / res.total_time.median_ms)
            : 0.0;
        res.db_bytes = last_db_bytes;
        res.max_sidecar_bytes = last_max_sidecar;
        res.passed = true;
        return res;
    }

    IncrementalSimResult run_incremental_simulation_case(
        const std::string& work_dir,
        const char* scenario_label,
        const domain::world::WorldConfig& world_cfg,
        const sqlite::SqliteDatabaseConfig& config,
        IndexProfile index_profile,
        std::uint32_t days,
        std::uint32_t commit_interval_days,
        std::uint32_t records_per_day,
        int warmup,
        int samples
    )
    {
        IncrementalSimResult res;
        res.scenario_label = scenario_label;
        res.config_label = config.label;
        res.index_label = index_profile_name(index_profile);
        res.days = days;
        res.commit_interval_days = std::max<std::uint32_t>(1U, commit_interval_days);
        res.records_per_day = records_per_day;
        res.samples = samples;

        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const std::filesystem::path db_path =
            std::filesystem::path(work_dir) / "inc_sim_bench.db";

        const auto world = build_tx_world(world_cfg, 2026U, 2000000000LL);
        std::int64_t initial_cash_sum = 0;
        for (const auto& s : world.studios) initial_cash_sum += s.cash;

        std::vector<double> total_ms_list;
        std::vector<double> day_ms_list;
        std::vector<double> commit_ms_list;
        std::uint64_t last_fin_cnt = 0;
        std::uint64_t last_db_b = 0;
        std::uint64_t last_wal_b = 0;

        for (int run = 0; run < warmup + samples; ++run)
        {
            remove_all_db_files(db_path);
            sqlite::SqliteConnection conn;
            std::string err;
            if (!conn.open(db_path.string()) ||
                !sqlite::apply_sqlite_configuration(conn, config, nullptr, &err) ||
                !create_tx_schema(conn, true, &err) ||
                !seed_tx_world(conn, world, true, &err) ||
                !create_tx_indexes(conn, index_profile, true, &err))
            {
                res.details = "Setup failed: " + err;
                return res;
            }

            std::int64_t next_fin_id = 1;
            std::int64_t next_evt_id = 1;
            std::uint64_t cum_recs = 0;
            std::int64_t cum_amt = 0;
            std::int64_t tx_seq = 0;

            std::vector<double> run_day_ms;
            std::vector<double> run_commit_ms;
            std::uint64_t peak_wal = 0;

            const auto t0 = std::chrono::steady_clock::now();
            std::uint32_t day = 1U;
            while (day <= days)
            {
                const std::uint32_t end_day =
                    std::min<std::uint32_t>(days, day + res.commit_interval_days - 1U);
                sqlite::SqliteTransaction batch_tx(conn);
                if (!batch_tx.begin())
                {
                    res.details = conn.last_error();
                    return res;
                }
                for (; day <= end_day; ++day)
                {
                    const auto td0 = std::chrono::steady_clock::now();
                    ++tx_seq;
                    if (!execute_sustained_daily_persistence(
                            conn, world, day, next_fin_id, next_evt_id,
                            cum_recs, cum_amt, records_per_day, tx_seq, false, &err))
                    {
                        res.details = err;
                        return res;
                    }
                    const auto td1 = std::chrono::steady_clock::now();
                    if (run >= warmup)
                    {
                        run_day_ms.push_back(ms_between(td0, td1));
                    }
                }
                const auto tc0 = std::chrono::steady_clock::now();
                if (!batch_tx.commit())
                {
                    res.details = batch_tx.last_error();
                    return res;
                }
                const auto tc1 = std::chrono::steady_clock::now();
                if (run >= warmup)
                {
                    run_commit_ms.push_back(ms_between(tc0, tc1));
                }
                peak_wal = std::max(peak_wal, file_size_or_zero(db_path.string() + "-wal"));
            }
            const auto t1 = std::chrono::steady_clock::now();

            TxInvariantSummary inv;
            if (!inspect_tx_invariants(conn, inv, &err))
            {
                res.details = err;
                return res;
            }
            const bool ok = inv.integrity_ok &&
                            inv.foreign_keys_ok &&
                            inv.min_studio_cash >= 0 &&
                            inv.fin_count == cum_recs &&
                            inv.fin_sum == cum_amt &&
                            inv.meta_current_day == static_cast<std::int64_t>(days) &&
                            inv.total_studio_cash >= initial_cash_sum;
            if (!ok)
            {
                res.details = "Incremental invariant verification failed.";
                return res;
            }

            conn.close();
            if (run >= warmup)
            {
                total_ms_list.push_back(ms_between(t0, t1));
                day_ms_list.insert(day_ms_list.end(), run_day_ms.begin(), run_day_ms.end());
                commit_ms_list.insert(commit_ms_list.end(), run_commit_ms.begin(), run_commit_ms.end());
                last_fin_cnt = inv.fin_count;
                last_db_b = file_size_or_zero(db_path);
                last_wal_b = peak_wal;
            }
        }
        remove_all_db_files(db_path);

        res.total_time = compute_latency_stats(total_ms_list);
        res.daily_update = compute_latency_stats(day_ms_list);
        res.commit_latency = compute_latency_stats(commit_ms_list);
        res.persisted_fin_rows = last_fin_cnt;
        res.db_bytes = last_db_b;
        res.wal_bytes = last_wal_b;
        res.invariants_ok = true;
        return res;
    }

    ConcurrencyResult run_concurrency_case(
        const std::string& work_dir,
        const sqlite::SqliteDatabaseConfig& config,
        int reader_threads,
        int write_commits,
        int max_app_retries
    )
    {
        ConcurrencyResult res;
        res.config_label = config.label;
        res.reader_threads = reader_threads;
        res.busy_timeout_ms = config.busy_timeout_ms;

        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const std::filesystem::path db_path =
            std::filesystem::path(work_dir) / "concurrency_bench.db";
        remove_all_db_files(db_path);

        // Seed Medium dataset (126k+ rows + sustained studio cash) so reader scans are realistic.
        const auto world = build_tx_world(domain::world::WorldConfig::medium(), 2026U, 2000000000LL);
        const auto base_fin = generate_financial_records(world, 100000U, 2026U);
        std::int64_t initial_cash_sum = 0;
        for (const auto& s : world.studios) initial_cash_sum += s.cash;
        std::int64_t base_fin_sum = 0;
        for (const auto& f : base_fin) base_fin_sum += f.amount_minor;

        {
            sqlite::SqliteConnection init_conn;
            std::string err;
            if (!init_conn.open(db_path.string()) ||
                !sqlite::apply_sqlite_configuration(init_conn, config, nullptr, &err) ||
                !create_tx_schema(init_conn, true, &err) ||
                !seed_tx_world(init_conn, world, true, &err) ||
                !insert_financial_records(init_conn, base_fin, &err) ||
                !create_tx_indexes(init_conn, IndexProfile::CoveringC4Nine, true, &err))
            {
                res.details = "Init failed: " + err;
                return res;
            }
            init_conn.close();
        }

        std::atomic<bool> stop_readers{false};
        std::atomic<std::uint64_t> busy_events{0};
        std::atomic<std::uint64_t> locked_events{0};
        std::atomic<std::uint64_t> retries{0};
        std::atomic<std::uint64_t> total_lock_wait_us{0};
        std::atomic<std::uint64_t> snap_checks{0};
        std::atomic<std::uint64_t> snap_failures{0};

        struct ReaderMetrics
        {
            std::vector<double> query_ms;
            std::vector<double> per_query_ms[5];
        };
        std::vector<ReaderMetrics> reader_metrics(static_cast<std::size_t>(reader_threads));
        std::vector<std::thread> readers;

        // Interactive dashboard query indices from T1.4 repository: Q13(12), Q14(13), Q08(7), Q11(10), Q18(17)
        constexpr std::size_t kDashboardQueries[5] = {12, 13, 7, 10, 17};
        constexpr const char* kDashboardQueryNames[5] = {"Q13", "Q14", "Q08", "Q11", "Q18"};

        for (int t = 0; t < reader_threads; ++t)
        {
            readers.emplace_back([&, t]()
            {
                sqlite::SqliteConnection rconn;
                if (!rconn.open(db_path.string(), false))
                {
                    snap_failures.fetch_add(1);
                    return;
                }
                sqlite3_busy_timeout(rconn.handle(), config.busy_timeout_ms);
                (void)rconn.execute("PRAGMA foreign_keys = ON;");

                auto inv_stmt = rconn.prepare(
                    "SELECT (SELECT SUM(cash) FROM studio) + (SELECT total_spent_minor FROM tx_meta WHERE id = 1);"
                );

                std::size_t iter = 0;
                while (!stop_readers.load(std::memory_order_acquire))
                {
                    const std::size_t q_slot = iter % 5U;
                    const std::size_t q_idx = kDashboardQueries[q_slot];
                    const auto q0 = std::chrono::steady_clock::now();
                    auto stmt = prepare_query_statement(rconn, q_idx);
                    if (!stmt.is_valid())
                    {
                        const int rc = sqlite3_errcode(rconn.handle());
                        if (rc == SQLITE_BUSY) busy_events.fetch_add(1);
                        if (rc == SQLITE_LOCKED) locked_events.fetch_add(1);
                        if (iter == 0)
                        {
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        }
                        ++iter;
                        continue;
                    }

                    bool ok = false;
                    for (int attempt = 0; attempt <= max_app_retries; ++attempt)
                    {
                        const auto out = execute_prepared_query(stmt, q_idx);
                        if (out.ok)
                        {
                            ok = true;
                            break;
                        }
                        const int rc = sqlite3_errcode(rconn.handle());
                        if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
                        {
                            if (rc == SQLITE_BUSY) busy_events.fetch_add(1);
                            else locked_events.fetch_add(1);
                            retries.fetch_add(1);
                            const auto w0 = std::chrono::steady_clock::now();
                            std::this_thread::sleep_for(std::chrono::microseconds(250));
                            const auto w1 = std::chrono::steady_clock::now();
                            total_lock_wait_us.fetch_add(
                                static_cast<std::uint64_t>(
                                    std::chrono::duration_cast<std::chrono::microseconds>(w1 - w0).count()));
                        }
                        else
                        {
                            break;
                        }
                    }
                    const auto q1 = std::chrono::steady_clock::now();
                    if (ok)
                    {
                        const double elapsed = ms_between(q0, q1);
                        reader_metrics[static_cast<std::size_t>(t)].query_ms.push_back(elapsed);
                        reader_metrics[static_cast<std::size_t>(t)].per_query_ms[q_slot].push_back(elapsed);
                    }

                    // Periodic snapshot consistency invariant inside reader connection.
                    if ((iter % 10U) == 0U && inv_stmt.is_valid())
                    {
                        (void)inv_stmt.reset();
                        bool has_row = false, done = false;
                        if (inv_stmt.step(has_row, done) && has_row)
                        {
                            snap_checks.fetch_add(1);
                            if (inv_stmt.column_int64(0) != initial_cash_sum)
                            {
                                snap_failures.fetch_add(1);
                            }
                        }
                    }
                    ++iter;
                }
            });
        }

        // Authoritative writer thread commits deterministic atomic expense operations.
        std::vector<double> writer_commit_ms;
        writer_commit_ms.reserve(static_cast<std::size_t>(write_commits));
        bool writer_ok = true;
        const auto tw_start = std::chrono::steady_clock::now();
        {
            sqlite::SqliteConnection wconn;
            std::string err;
            if (!wconn.open(db_path.string()) ||
                !sqlite::apply_sqlite_configuration(wconn, config, nullptr, &err))
            {
                res.details = "Writer open/config failed: " + err;
                writer_ok = false;
            }
            else
            {
                for (int i = 1; i <= write_commits; ++i)
                {
                    const AtomicStudioExpenseOp op{
                        static_cast<std::int64_t>(i),
                        100000LL + static_cast<std::int64_t>(i),
                        static_cast<std::uint32_t>(1 + ((i - 1) % static_cast<int>(world.studios.size()))),
                        static_cast<std::uint32_t>(1 + ((i - 1) % static_cast<int>(world.movies.size()))),
                        static_cast<std::uint32_t>(1 + ((i - 1) % 3650)),
                        10000LL,
                        1U
                    };

                    bool op_done = false;
                    const auto tc0 = std::chrono::steady_clock::now();
                    for (int attempt = 0; attempt <= max_app_retries; ++attempt)
                    {
                        const auto outcome = execute_atomic_studio_expense(wconn, op);
                        if (outcome.committed)
                        {
                            op_done = true;
                            break;
                        }
                        const int rc = sqlite3_errcode(wconn.handle());
                        if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
                        {
                            if (rc == SQLITE_BUSY) busy_events.fetch_add(1);
                            else locked_events.fetch_add(1);
                            retries.fetch_add(1);
                            const auto w0 = std::chrono::steady_clock::now();
                            std::this_thread::sleep_for(std::chrono::microseconds(250));
                            const auto w1 = std::chrono::steady_clock::now();
                            total_lock_wait_us.fetch_add(
                                static_cast<std::uint64_t>(
                                    std::chrono::duration_cast<std::chrono::microseconds>(w1 - w0).count()));
                        }
                        else
                        {
                            res.details = "Writer failure: " + outcome.error;
                            break;
                        }
                    }
                    const auto tc1 = std::chrono::steady_clock::now();
                    if (!op_done)
                    {
                        writer_ok = false;
                        break;
                    }
                    writer_commit_ms.push_back(ms_between(tc0, tc1));
                }
            }
            wconn.close();
        }
        const auto tw_end = std::chrono::steady_clock::now();

        stop_readers.store(true, std::memory_order_release);
        for (auto& th : readers)
        {
            if (th.joinable()) th.join();
        }

        // Verify post-concurrency invariants.
        {
            sqlite::SqliteConnection vconn;
            TxInvariantSummary inv;
            std::string err;
            if (!vconn.open(db_path.string()) ||
                !sqlite::apply_sqlite_configuration(vconn, config, nullptr, &err) ||
                !inspect_tx_invariants(vconn, inv, &err) ||
                !inv.integrity_ok ||
                !inv.foreign_keys_ok ||
                inv.fin_count != 100000ULL + static_cast<std::uint64_t>(write_commits) ||
                inv.total_studio_cash + inv.meta_total_spent != initial_cash_sum ||
                inv.fin_sum != base_fin_sum + static_cast<std::int64_t>(write_commits) * 10000LL)
            {
                writer_ok = false;
                if (res.details.empty()) res.details = "Post-concurrency invariant mismatch: " + err;
            }
            vconn.close();
        }
        remove_all_db_files(db_path);

        std::vector<double> all_reader_ms;
        std::vector<double> merged_by_query[5];
        for (const auto& rm : reader_metrics)
        {
            all_reader_ms.insert(all_reader_ms.end(), rm.query_ms.begin(), rm.query_ms.end());
            for (std::size_t q = 0; q < 5U; ++q)
            {
                merged_by_query[q].insert(
                    merged_by_query[q].end(), rm.per_query_ms[q].begin(), rm.per_query_ms[q].end());
            }
        }

        const auto mem = core::profiling::capture_process_memory();
        res.writer_commits = writer_commit_ms.size();
        res.writer_total_ms = ms_between(tw_start, tw_end);
        res.writer_tx_per_sec = (res.writer_total_ms > 0.0)
            ? (static_cast<double>(res.writer_commits) * 1000.0 / res.writer_total_ms)
            : 0.0;
        res.writer_commit = compute_latency_stats(writer_commit_ms);
        res.reader_queries = all_reader_ms.size();
        res.reader_latency = compute_latency_stats(all_reader_ms);
        res.reader_by_query.clear();
        for (std::size_t q = 0; q < 5U; ++q)
        {
            if (!merged_by_query[q].empty())
            {
                ReaderQueryTypeStats qstats;
                qstats.query_name = kDashboardQueryNames[q];
                qstats.stats = compute_latency_stats(merged_by_query[q]);
                res.reader_by_query.push_back(std::move(qstats));
            }
        }
        res.busy_count = busy_events.load();
        res.locked_count = locked_events.load();
        res.retry_count = retries.load();
        res.lock_wait_ms = static_cast<double>(total_lock_wait_us.load()) / 1000.0;
        res.snapshot_checks = snap_checks.load();
        res.snapshot_failures = snap_failures.load();
        res.peak_rss_bytes = mem.peak_rss_bytes;
        res.passed = writer_ok && (res.snapshot_failures == 0ULL);
        return res;
    }

    std::vector<CheckpointCaseResult> run_wal_checkpoint_suite(const std::string& work_dir)
    {
        std::vector<CheckpointCaseResult> results;
        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const auto world = build_tx_world(domain::world::WorldConfig::mvp(), 2026U, 2000000000LL);
        const auto fin = generate_financial_records(world, 5000U, 2026U);

        auto run_case = [&](const char* label, int autocp, int cp_mode, bool hold_reader) -> CheckpointCaseResult
        {
            CheckpointCaseResult cr;
            cr.scenario_label = label;
            cr.autocheckpoint = autocp;
            switch (cp_mode)
            {
                case SQLITE_CHECKPOINT_PASSIVE: cr.explicit_mode = "PASSIVE"; break;
                case SQLITE_CHECKPOINT_FULL: cr.explicit_mode = "FULL"; break;
                case SQLITE_CHECKPOINT_TRUNCATE: cr.explicit_mode = "TRUNCATE"; break;
                default: cr.explicit_mode = "NONE(AutoOnly)"; break;
            }

            const std::filesystem::path dbp = std::filesystem::path(work_dir) / "wal_cp_test.db";
            remove_all_db_files(dbp);

            const auto cfg = sqlite::SqliteDatabaseConfig::wal_full(2000, autocp);
            sqlite::SqliteConnection wconn;
            std::string err;
            if (!wconn.open(dbp.string()) ||
                !sqlite::apply_sqlite_configuration(wconn, cfg, nullptr, &err) ||
                !create_tx_schema(wconn, true, &err) ||
                !seed_tx_world(wconn, world, true, &err) ||
                !create_tx_indexes(wconn, IndexProfile::CoveringC4Nine, true, &err))
            {
                return cr;
            }

            sqlite::SqliteConnection rconn;
            if (hold_reader)
            {
                if (!rconn.open(dbp.string(), false) ||
                    !rconn.execute("BEGIN;") ||
                    !rconn.execute("SELECT COUNT(*) FROM studio;"))
                {
                    return cr;
                }
            }

            // Commit writes across 50 small batches so WAL frames accumulate deterministically.
            const auto tw0 = std::chrono::steady_clock::now();
            for (int b = 0; b < 50; ++b)
            {
                const int start = b * 100;
                sqlite::SqliteTransaction tx(wconn);
                if (!tx.begin()) return cr;
                auto stmt = wconn.prepare(
                    "INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) "
                    "VALUES (?, ?, ?, ?, ?, ?);"
                );
                for (int k = 0; k < 100; ++k)
                {
                    const auto& r = fin[static_cast<std::size_t>(start + k)];
                    (void)stmt.reset();
                    (void)stmt.bind_int64(1, r.id);
                    (void)stmt.bind_int64(2, r.studio_id);
                    (void)stmt.bind_int64(3, r.movie_id);
                    (void)stmt.bind_int64(4, r.record_day);
                    (void)stmt.bind_int64(5, r.amount_minor);
                    (void)stmt.bind_int64(6, r.kind);
                    bool hr = false, dn = false;
                    if (!stmt.step(hr, dn)) return cr;
                }
                if (!tx.commit()) return cr;
            }
            const auto tw1 = std::chrono::steady_clock::now();
            cr.write_total_ms = ms_between(tw0, tw1);

            const std::filesystem::path walp(dbp.string() + "-wal");
            cr.wal_bytes_before = file_size_or_zero(walp);

            if (cp_mode >= 0)
            {
                sqlite::WalCheckpointResult cp;
                const auto tc0 = std::chrono::steady_clock::now();
                const bool ok = sqlite::run_wal_checkpoint(wconn, cp_mode, cp);
                const auto tc1 = std::chrono::steady_clock::now();
                cr.checkpoint_ms = ms_between(tc0, tc1);
                cr.frames_in_wal = cp.log_frames;
                cr.frames_checkpointed = cp.checkpointed_frames;
                cr.busy_blocked = cp.busy_blocked;
                cr.passed = ok;
            }
            else
            {
                cr.passed = true;
            }
            cr.wal_bytes_after = file_size_or_zero(walp);
            cr.final_db_bytes = file_size_or_zero(dbp);

            if (hold_reader)
            {
                (void)rconn.execute("COMMIT;");
                rconn.close();
            }
            wconn.close();
            remove_all_db_files(dbp);
            return cr;
        };

        results.push_back(run_case("AutoCheckpoint=1000 (default)", 1000, -1, false));
        results.push_back(run_case("AutoCheckpoint=100 (frequent)", 100, -1, false));
        results.push_back(run_case("AutoCheckpoint=0 + Explicit PASSIVE", 0, SQLITE_CHECKPOINT_PASSIVE, false));
        results.push_back(run_case("AutoCheckpoint=0 + Explicit FULL", 0, SQLITE_CHECKPOINT_FULL, false));
        results.push_back(run_case("AutoCheckpoint=0 + Explicit TRUNCATE", 0, SQLITE_CHECKPOINT_TRUNCATE, false));
        results.push_back(run_case("Long-Lived Reader + Explicit FULL (blocked)", 0, SQLITE_CHECKPOINT_FULL, true));
        results.push_back(run_case("Long-Lived Reader + Explicit TRUNCATE (blocked)", 0, SQLITE_CHECKPOINT_TRUNCATE, true));
        return results;
    }

    bool run_wal_backup_export(
        const std::string& work_dir,
        const std::string& backup_db_path,
        std::uint32_t seed,
        std::uint64_t& out_fin_count,
        std::int64_t& out_fin_sum,
        std::uint64_t& out_world_fp,
        std::string* error_message
    )
    {
        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const std::filesystem::path live_db = std::filesystem::path(work_dir) / "wal_live_src.db";
        remove_all_db_files(live_db);
        remove_all_db_files(backup_db_path);

        const auto world = build_tx_world(domain::world::WorldConfig::mvp(), seed, 2000000000LL);
        const auto fin = generate_financial_records(world, 10000U, seed);
        out_world_fp = application::world::compute_world_fingerprint(world);

        // Configure live WAL+FULL with autocheckpoint=0 so committed WAL frames remain uncheckpointed.
        const auto wal_cfg = sqlite::SqliteDatabaseConfig::wal_full(5000, 0);
        sqlite::SqliteConnection src;
        if (!src.open(live_db.string()) ||
            !sqlite::apply_sqlite_configuration(src, wal_cfg, nullptr, error_message) ||
            !create_tx_schema(src, true, error_message) ||
            !seed_tx_world(src, world, true, error_message) ||
            !insert_financial_records(src, fin, error_message) ||
            !create_tx_indexes(src, IndexProfile::CoveringC4Nine, true, error_message))
        {
            return false;
        }

        // Perform 25 committed atomic operations staying in live WAL before taking online backup.
        std::int64_t extra_sum = 0;
        for (int i = 1; i <= 25; ++i)
        {
            const AtomicStudioExpenseOp op{
                static_cast<std::int64_t>(i),
                10000LL + static_cast<std::int64_t>(i),
                1U,
                1U,
                static_cast<std::uint32_t>(i),
                10000LL,
                1U
            };
            const auto op_res = execute_atomic_studio_expense(src, op);
            if (!op_res.committed)
            {
                if (error_message != nullptr) *error_message = op_res.error;
                return false;
            }
            extra_sum += 10000LL;
        }

        out_fin_count = 10025ULL;
        out_fin_sum = extra_sum;
        for (const auto& r : fin) out_fin_sum += r.amount_minor;

        // Take online consistent backup WHILE live WAL contains committed uncheckpointed transactions.
        if (!sqlite::backup_sqlite_database(src, backup_db_path, error_message))
        {
            src.close();
            remove_all_db_files(live_db);
            return false;
        }

        src.close();
        remove_all_db_files(live_db);
        return !std::filesystem::exists(backup_db_path + "-wal") &&
               !std::filesystem::exists(backup_db_path + "-journal");
    }

    bool verify_backed_up_portable_db(
        const std::string& db_path,
        std::uint64_t expected_fin_count,
        std::int64_t expected_fin_sum,
        std::uint64_t expected_world_fp,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg)
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        if (std::filesystem::exists(db_path + "-wal") ||
            std::filesystem::exists(db_path + "-journal"))
        {
            return fail("Portable backup has unexpected WAL/journal sidecar.");
        }

        sqlite::SqliteConnection conn;
        if (!conn.open(db_path, false) || !conn.execute("PRAGMA foreign_keys = ON;"))
        {
            return fail(conn.last_error());
        }

        TxInvariantSummary inv;
        if (!inspect_tx_invariants(conn, inv, error_message)) return false;
        if (!inv.integrity_ok || !inv.foreign_keys_ok)
        {
            return fail("Backup DB failed integrity or foreign-key check.");
        }
        if (inv.fin_count != expected_fin_count || inv.fin_sum != expected_fin_sum)
        {
            return fail("Backup DB financial count/sum mismatch.");
        }

        domain::world::World retrieved;
        if (!retrieve_world_entities(conn, retrieved, error_message)) return false;
        // Undo the 25 studio debits on studio 1 only conceptually when checking topology;
        // verify structural world + studio count & exact studio 1 cash matches expected_cash!
        // Note: world_fp in portable backup differs on studio 1 cash by 250,000 compared to base world,
        // so re-add 250,000 when checking base world topology fingerprint!
        for (auto& s : retrieved.studios)
        {
            if (s.id == 1U) s.cash += 250000LL;
        }
        if (application::world::compute_world_fingerprint(retrieved) != expected_world_fp)
        {
            return fail("World topology/cash invariant fingerprint mismatch in backup DB.");
        }
        return true;
    }

    GrowthResult run_long_term_growth_case(
        const std::string& work_dir,
        const char* label,
        const sqlite::SqliteDatabaseConfig& config,
        IndexProfile index_profile,
        std::uint32_t days
    )
    {
        GrowthResult res;
        res.label = label;
        res.config_label = config.label;
        res.index_label = index_profile_name(index_profile);
        res.days = days;

        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const std::filesystem::path db_path =
            std::filesystem::path(work_dir) / "growth_bench.db";
        remove_all_db_files(db_path);

        const auto world = build_tx_world(domain::world::WorldConfig::mvp(), 2026U, 2000000000LL);
        const auto init_fin = generate_financial_records(world, 10000U, 2026U);

        sqlite::SqliteConnection conn;
        std::string err;
        if (!conn.open(db_path.string()) ||
            !sqlite::apply_sqlite_configuration(conn, config, nullptr, &err) ||
            !create_tx_schema(conn, true, &err) ||
            !seed_tx_world(conn, world, true, &err) ||
            !insert_financial_records(conn, init_fin, &err) ||
            !create_tx_indexes(conn, index_profile, true, &err))
        {
            return res;
        }

        auto measure_query_ms = [&](std::size_t q_idx) -> double
        {
            const auto q0 = std::chrono::steady_clock::now();
            (void)execute_query_workload(conn, q_idx);
            const auto q1 = std::chrono::steady_clock::now();
            return ms_between(q0, q1);
        };

        res.fin_rows_start = 10000ULL;
        if (config.journal_mode == sqlite::JournalMode::Wal)
        {
            sqlite::WalCheckpointResult cp;
            (void)sqlite::run_wal_checkpoint(conn, SQLITE_CHECKPOINT_TRUNCATE, cp);
        }
        res.db_bytes_start = file_size_or_zero(db_path);
        res.q08_start_ms = measure_query_ms(7);
        res.q12_start_ms = measure_query_ms(11);
        res.q20_start_ms = measure_query_ms(19);

        std::int64_t next_fin_id = 10001;
        std::int64_t next_evt_id = 1;
        std::uint64_t cum_recs = 0;
        std::int64_t cum_amt = 0;
        std::int64_t tx_seq = 0;
        std::uint64_t wal_hw = 0;

        // 25 sustained transactions/day -> 91,250 new rows in 3,650 days (no auto-delete, no auto-VACUUM).
        for (std::uint32_t day = 1U; day <= days; ++day)
        {
            ++tx_seq;
            if (!execute_sustained_daily_persistence(
                    conn, world, day, next_fin_id, next_evt_id,
                    cum_recs, cum_amt, 25U, tx_seq, true, &err))
            {
                return res;
            }
            if ((day % 25U) == 0U || day == days)
            {
                wal_hw = std::max(wal_hw, file_size_or_zero(db_path.string() + "-wal"));
            }
        }

        if (config.journal_mode == sqlite::JournalMode::Wal)
        {
            sqlite::WalCheckpointResult cp;
            (void)sqlite::run_wal_checkpoint(conn, SQLITE_CHECKPOINT_TRUNCATE, cp);
        }

        TxInvariantSummary inv;
        sqlite::EffectiveSqliteConfig eff;
        if (!inspect_tx_invariants(conn, inv, &err) ||
            !sqlite::read_effective_sqlite_configuration(conn, eff, &err))
        {
            return res;
        }

        res.q08_end_ms = measure_query_ms(7);
        res.q12_end_ms = measure_query_ms(11);
        res.q20_end_ms = measure_query_ms(19);
        res.fin_rows_end = inv.fin_count;
        res.event_rows_end = inv.event_count;
        res.wal_high_water_bytes = wal_hw;
        res.page_count_end = eff.page_count;
        res.freelist_count_end = eff.freelist_count;

        conn.close();
        res.db_bytes_end = file_size_or_zero(db_path);
        const auto mem = core::profiling::capture_process_memory();
        res.peak_rss_bytes = mem.peak_rss_bytes;
        res.passed = inv.integrity_ok && inv.foreign_keys_ok &&
                     inv.fin_count == (10000ULL + static_cast<std::uint64_t>(days) * 25ULL);
        remove_all_db_files(db_path);
        return res;
    }
}
