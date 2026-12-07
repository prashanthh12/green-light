#include "../src/application/world/world_fingerprint.h"
#include "../src/application/world/world_generator.h"
#include "../src/application/world/world_validator.h"
#include "../src/core/profiling/memory_profiler.h"
#include "../src/domain/world/world.h"
#include "../src/domain/world/world_config.h"
#include "../src/persistence/benchmark/sqlite_benchmark_repository.h"
#include "../src/persistence/sqlite/sqlite_connection.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{
    using greenlight::application::world::compute_world_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::application::world::validate_world;
    using greenlight::core::profiling::ProcessMemorySnapshot;
    using greenlight::core::profiling::bytes_to_decimal_mb;
    using greenlight::core::profiling::bytes_to_mib;
    using greenlight::core::profiling::capture_process_memory;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;
    using greenlight::persistence::benchmark::FinancialRecord;
    using greenlight::persistence::benchmark::QueryOutcome;
    using greenlight::persistence::benchmark::create_benchmark_indexes;
    using greenlight::persistence::benchmark::create_benchmark_schema;
    using greenlight::persistence::benchmark::execute_prepared_query;
    using greenlight::persistence::benchmark::execute_query_workload;
    using greenlight::persistence::benchmark::explain_query_plan;
    using greenlight::persistence::benchmark::generate_financial_records;
    using greenlight::persistence::benchmark::get_query_workloads;
    using greenlight::persistence::benchmark::insert_financial_records;
    using greenlight::persistence::benchmark::insert_world_entities;
    using greenlight::persistence::benchmark::prepare_query_statement;
    using greenlight::persistence::benchmark::retrieve_financial_summary;
    using greenlight::persistence::benchmark::retrieve_world_entities;
    using greenlight::persistence::benchmark::verify_database_integrity;
    using greenlight::persistence::benchmark::verify_queries_against_cpp_fixture;
    using greenlight::persistence::sqlite::SqliteConnection;
    using greenlight::persistence::sqlite::SqlitePragmaConfig;

    struct TimingStats
    {
        double min_val = 0.0;
        double median_val = 0.0;
        double max_val = 0.0;
    };

    TimingStats summarize(std::vector<double>& samples)
    {
        std::sort(samples.begin(), samples.end());
        return TimingStats{
            .min_val = samples.front(),
            .median_val = samples[samples.size() / 2U],
            .max_val = samples.back()
        };
    }

    template <typename Fn>
    TimingStats measure_us(int warmup, int samples, Fn fn)
    {
        for (int i = 0; i < warmup; ++i)
        {
            fn();
        }
        std::vector<double> values;
        values.reserve(static_cast<std::size_t>(samples));
        for (int i = 0; i < samples; ++i)
        {
            const auto t0 = std::chrono::steady_clock::now();
            fn();
            const auto t1 = std::chrono::steady_clock::now();
            values.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
        return summarize(values);
    }

    std::uint64_t get_file_size_bytes(const std::filesystem::path& p) noexcept
    {
        std::error_code ec;
        const auto sz = std::filesystem::file_size(p, ec);
        return ec ? 0ULL : static_cast<std::uint64_t>(sz);
    }

    void remove_db_files(const std::filesystem::path& p) noexcept
    {
        std::error_code ec;
        std::filesystem::remove(p, ec);
        std::filesystem::remove(p.string() + "-journal", ec);
    }

    void print_memory_line(const char* stage, const ProcessMemorySnapshot& snap)
    {
        std::cout << "  [" << stage << "] platform=" << snap.platform_name;
        if (!snap.available)
        {
            std::cout << " UNAVAILABLE\n";
            return;
        }
        std::cout << std::fixed << std::setprecision(3);
        if (snap.has_current_rss)
        {
            std::cout << " | RSS=" << snap.current_rss_bytes << " B ("
                      << bytes_to_mib(snap.current_rss_bytes) << " MiB)";
        }
        if (snap.has_peak_rss)
        {
            std::cout << " | PeakRSS=" << snap.peak_rss_bytes << " B ("
                      << bytes_to_mib(snap.peak_rss_bytes) << " MiB)";
        }
        if (snap.has_private_bytes)
        {
            std::cout << " | Private=" << snap.private_bytes << " B ("
                      << bytes_to_mib(snap.private_bytes) << " MiB)";
        }
        if (snap.has_max_rss_rusage)
        {
            std::cout << " | rusage_maxrss=" << snap.max_rss_rusage_bytes << " B ("
                      << bytes_to_mib(snap.max_rss_rusage_bytes) << " MiB)";
        }
        std::cout << '\n';
    }

    bool resolve_dataset(
        const std::string& scenario,
        WorldConfig& out_cfg,
        std::uint32_t& out_fin_count,
        std::uint64_t& out_expected_fp,
        const char*& out_label
    )
    {
        if (scenario == "mvp")
        {
            out_cfg = WorldConfig::mvp();
            out_fin_count = 10000U;
            out_expected_fp = 0x2772ee9e8f64428cULL;
            out_label = "MVP";
            return true;
        }
        if (scenario == "medium")
        {
            out_cfg = WorldConfig::medium();
            out_fin_count = 100000U;
            out_expected_fp = 0x49cc92420a475b31ULL;
            out_label = "Medium";
            return true;
        }
        if (scenario == "stress")
        {
            out_cfg = WorldConfig::stress();
            out_fin_count = 1000000U;
            out_expected_fp = 0xb58d88a35fd11af4ULL;
            out_label = "Stress";
            return true;
        }
        return false;
    }

    bool run_dataset_benchmark(
        const char* name,
        const WorldConfig& cfg,
        std::uint32_t financial_count,
        const std::filesystem::path& work_dir
    )
    {
        constexpr std::uint32_t kSeed = 2026U;
        const auto gen = generate_world(cfg, kSeed);
        if (!gen.ok)
        {
            std::cerr << "FAIL: World generation failed for " << name << '\n';
            return false;
        }
        const std::uint64_t expected_fp = compute_world_fingerprint(gen.world);
        const auto fin_records = generate_financial_records(gen.world, financial_count, kSeed);
        if (fin_records.size() != financial_count)
        {
            std::cerr << "FAIL: Financial generation failed for " << name << '\n';
            return false;
        }

        // Measure 3 independent fresh-DB load repetitions for min/median/max init/insert/index/retrieve.
        constexpr int kLoadReps = 3;
        std::vector<double> init_ms_samples, schema_ms_samples, world_ins_samples, fin_ins_samples;
        std::vector<double> idx_create_samples, retrieval_samples;
        std::uint64_t size_before_idx = 0ULL;
        std::uint64_t size_after_idx = 0ULL;

        const auto db_path = work_dir / (std::string("bench_") + name + ".db");
        std::string err;

        for (int rep = 0; rep < kLoadReps; ++rep)
        {
            remove_db_files(db_path);
            SqliteConnection rep_conn;

            const auto t_init0 = std::chrono::steady_clock::now();
            if (!rep_conn.open(db_path.string()) || !rep_conn.configure_baseline())
            {
                std::cerr << "FAIL: DB open/config failed.\n";
                return false;
            }
            const auto t_sch0 = std::chrono::steady_clock::now();
            if (!create_benchmark_schema(rep_conn, &err))
            {
                std::cerr << "FAIL: Schema creation failed: " << err << '\n';
                return false;
            }
            const auto t_sch1 = std::chrono::steady_clock::now();

            schema_ms_samples.push_back(
                std::chrono::duration<double, std::milli>(t_sch1 - t_sch0).count()
            );
            init_ms_samples.push_back(
                std::chrono::duration<double, std::milli>(t_sch1 - t_init0).count()
            );

            const auto tw0 = std::chrono::steady_clock::now();
            if (!insert_world_entities(rep_conn, gen.world, &err)) return false;
            const auto tw1 = std::chrono::steady_clock::now();
            world_ins_samples.push_back(
                std::chrono::duration<double, std::milli>(tw1 - tw0).count()
            );

            const auto tf0 = std::chrono::steady_clock::now();
            if (!insert_financial_records(rep_conn, fin_records, &err)) return false;
            const auto tf1 = std::chrono::steady_clock::now();
            fin_ins_samples.push_back(
                std::chrono::duration<double, std::milli>(tf1 - tf0).count()
            );

            size_before_idx = get_file_size_bytes(db_path);

            if (rep < kLoadReps - 1)
            {
                const auto ti0 = std::chrono::steady_clock::now();
                if (!create_benchmark_indexes(rep_conn, &err)) return false;
                const auto ti1 = std::chrono::steady_clock::now();
                idx_create_samples.push_back(
                    std::chrono::duration<double, std::milli>(ti1 - ti0).count()
                );
                size_after_idx = get_file_size_bytes(db_path);

                World tmp_world;
                const auto tr0 = std::chrono::steady_clock::now();
                if (!retrieve_world_entities(rep_conn, tmp_world, &err)) return false;
                const auto tr1 = std::chrono::steady_clock::now();
                retrieval_samples.push_back(
                    std::chrono::duration<double, std::milli>(tr1 - tr0).count()
                );
            }
            rep_conn.close();
        }

        // Open the final unindexed DB from rep == kLoadReps - 1 for unindexed vs indexed query profiling.
        SqliteConnection conn;
        if (!conn.open(db_path.string()) || !conn.configure_baseline()) return false;
        SqlitePragmaConfig pragmas;
        if (!conn.read_effective_pragmas(pragmas)) return false;

        if (!verify_queries_against_cpp_fixture(conn, gen.world, fin_records, &err))
        {
            std::cerr << "FAIL: C++ fixture verification (unindexed) failed: " << err << '\n';
            return false;
        }

        const auto& specs = get_query_workloads();
        std::vector<TimingStats> unindexed_times(specs.size());
        std::vector<QueryOutcome> unindexed_outcomes(specs.size());
        std::vector<std::string> unindexed_plans(specs.size());
        std::vector<int> unidx_sample_counts(specs.size(), 11);

        for (std::size_t q = 0; q < specs.size(); ++q)
        {
            unindexed_plans[q] = explain_query_plan(conn, q);

            const auto probe_t0 = std::chrono::steady_clock::now();
            unindexed_outcomes[q] = execute_query_workload(conn, q);
            const auto probe_t1 = std::chrono::steady_clock::now();
            const double probe_ms =
                std::chrono::duration<double, std::milli>(probe_t1 - probe_t0).count();

            if (!unindexed_outcomes[q].ok)
            {
                std::cerr << "FAIL: Unindexed query " << specs[q].id << " failed.\n";
                return false;
            }

            const int warmup = (probe_ms > 500.0) ? 1 : 3;
            const int samples = (probe_ms > 500.0) ? 3 : 11;
            unidx_sample_counts[q] = samples;
            unindexed_times[q] = measure_us(warmup, samples, [&]()
            {
                (void)execute_query_workload(conn, q);
            });
        }

        // Create indexes on the final DB and time it.
        const auto ti0 = std::chrono::steady_clock::now();
        if (!create_benchmark_indexes(conn, &err)) return false;
        const auto ti1 = std::chrono::steady_clock::now();
        idx_create_samples.push_back(
            std::chrono::duration<double, std::milli>(ti1 - ti0).count()
        );
        size_after_idx = get_file_size_bytes(db_path);

        if (!verify_queries_against_cpp_fixture(conn, gen.world, fin_records, &err))
        {
            std::cerr << "FAIL: C++ fixture verification (indexed) failed: " << err << '\n';
            return false;
        }

        // Indexed queries: both prepare+execute AND execute-only (reused prepared stmt).
        std::vector<TimingStats> indexed_times(specs.size());
        std::vector<TimingStats> reuse_times(specs.size());
        std::vector<QueryOutcome> indexed_outcomes(specs.size());
        std::vector<std::string> indexed_plans(specs.size());

        for (std::size_t q = 0; q < specs.size(); ++q)
        {
            indexed_plans[q] = explain_query_plan(conn, q);
            indexed_outcomes[q] = execute_query_workload(conn, q);
            if (!indexed_outcomes[q].ok ||
                indexed_outcomes[q].row_count != unindexed_outcomes[q].row_count ||
                indexed_outcomes[q].result_hash != unindexed_outcomes[q].result_hash ||
                indexed_outcomes[q].aggregate_sum != unindexed_outcomes[q].aggregate_sum)
            {
                std::cerr << "FAIL: Indexed vs unindexed mismatch on " << specs[q].id << '\n';
                return false;
            }

            indexed_times[q] = measure_us(3, 11, [&]()
            {
                (void)execute_query_workload(conn, q);
            });

            auto reused_stmt = prepare_query_statement(conn, q);
            if (!reused_stmt.is_valid()) return false;
            reuse_times[q] = measure_us(3, 11, [&]()
            {
                (void)execute_prepared_query(reused_stmt, q);
            });
        }

        // Final world retrieval sample.
        World retrieved;
        const auto tr0 = std::chrono::steady_clock::now();
        if (!retrieve_world_entities(conn, retrieved, &err)) return false;
        const auto tr1 = std::chrono::steady_clock::now();
        retrieval_samples.push_back(
            std::chrono::duration<double, std::milli>(tr1 - tr0).count()
        );

        const std::uint64_t retrieved_fp = compute_world_fingerprint(retrieved);
        if (!validate_world(retrieved, cfg).valid || retrieved_fp != expected_fp)
        {
            std::cerr << "FAIL: Round-trip world fingerprint mismatch!\n";
            return false;
        }

        std::uint64_t db_fin_count = 0ULL;
        std::int64_t db_fin_sum = 0LL;
        if (!retrieve_financial_summary(conn, db_fin_count, db_fin_sum, &err) ||
            db_fin_count != financial_count ||
            !verify_database_integrity(conn, &err))
        {
            return false;
        }
        conn.close();

        // Reopened-connection cold vs warm query comparison on representative queries.
        const std::size_t cold_queries[] = {7, 11, 12, 14, 18, 19}; // Q08, Q12, Q13, Q15, Q19, Q20
        double reopened_first_ms[6]{};
        double reopened_warm_ms[6]{};
        {
            SqliteConnection reopened;
            if (!reopened.open(db_path.string(), false) ||
                !reopened.execute("PRAGMA foreign_keys = ON;"))
            {
                return false;
            }
            for (std::size_t idx = 0; idx < 6; ++idx)
            {
                const std::size_t q = cold_queries[idx];
                const auto c0 = std::chrono::steady_clock::now();
                const auto res = execute_query_workload(reopened, q);
                const auto c1 = std::chrono::steady_clock::now();
                if (!res.ok || res.result_hash != indexed_outcomes[q].result_hash) return false;
                reopened_first_ms[idx] =
                    std::chrono::duration<double, std::milli>(c1 - c0).count();
                reopened_warm_ms[idx] = measure_us(1, 5, [&]()
                {
                    (void)execute_query_workload(reopened, q);
                }).median_val / 1000.0;
            }
        }

        // Pre-indexed insertion test (schema + indexes created BEFORE inserting rows).
        const auto preidx_db = work_dir / (std::string("preidx_") + name + ".db");
        remove_db_files(preidx_db);
        double preidx_world_ms = 0.0;
        double preidx_fin_ms = 0.0;
        {
            SqliteConnection pre_conn;
            if (!pre_conn.open(preidx_db.string()) ||
                !pre_conn.configure_baseline() ||
                !create_benchmark_schema(pre_conn, &err) ||
                !create_benchmark_indexes(pre_conn, &err))
            {
                return false;
            }
            const auto pw0 = std::chrono::steady_clock::now();
            if (!insert_world_entities(pre_conn, gen.world, &err)) return false;
            const auto pw1 = std::chrono::steady_clock::now();
            preidx_world_ms = std::chrono::duration<double, std::milli>(pw1 - pw0).count();

            const auto pf0 = std::chrono::steady_clock::now();
            if (!insert_financial_records(pre_conn, fin_records, &err)) return false;
            const auto pf1 = std::chrono::steady_clock::now();
            preidx_fin_ms = std::chrono::duration<double, std::milli>(pf1 - pf0).count();
        }
        remove_db_files(preidx_db);
        remove_db_files(db_path);

        const auto schema_stats = summarize(schema_ms_samples);
        const auto init_stats = summarize(init_ms_samples);
        const auto world_stats = summarize(world_ins_samples);
        const auto fin_stats = summarize(fin_ins_samples);
        const auto idx_stats = summarize(idx_create_samples);
        const auto ret_stats = summarize(retrieval_samples);
        const std::uint64_t total_rows = gen.world.total_entities() + financial_count;

        std::cout << "\n========================================\n";
        std::cout << "DATASET: " << name
                  << " (World=" << gen.world.total_entities()
                  << ", Financial=" << financial_count
                  << ", TotalRows=" << total_rows << ")\n";
        std::cout << "PRAGMAs: foreign_keys=" << pragmas.foreign_keys
                  << ", journal_mode=" << pragmas.journal_mode
                  << ", synchronous=" << pragmas.synchronous
                  << ", page_size=" << pragmas.page_size
                  << ", cache_size=" << pragmas.cache_size
                  << ", page_count=" << pragmas.page_count << '\n';
        std::cout << std::fixed << std::setprecision(3);
        std::cout << "Lifecycle Timings (3 fresh-DB reps: min / median / max ms):\n";
        std::cout << "  Schema creation:  " << schema_stats.min_val << " / "
                  << schema_stats.median_val << " / " << schema_stats.max_val << " ms\n";
        std::cout << "  Full DB init:     " << init_stats.min_val << " / "
                  << init_stats.median_val << " / " << init_stats.max_val << " ms\n";
        std::cout << "  World insert:     " << world_stats.min_val << " / "
                  << world_stats.median_val << " / " << world_stats.max_val << " ms ("
                  << (static_cast<double>(gen.world.total_entities()) * 1000.0 / world_stats.median_val)
                  << " rows/s)\n";
        std::cout << "  Financial insert: " << fin_stats.min_val << " / "
                  << fin_stats.median_val << " / " << fin_stats.max_val << " ms ("
                  << (static_cast<double>(financial_count) * 1000.0 / fin_stats.median_val)
                  << " rows/s)\n";
        std::cout << "  Index creation:   " << idx_stats.min_val << " / "
                  << idx_stats.median_val << " / " << idx_stats.max_val << " ms\n";
        std::cout << "  World retrieval:  " << ret_stats.min_val << " / "
                  << ret_stats.median_val << " / " << ret_stats.max_val << " ms\n";
        std::cout << "Pre-Indexed Insert (indexes created before load):\n";
        std::cout << "  Pre-idx world insert:     " << preidx_world_ms << " ms\n";
        std::cout << "  Pre-idx financial insert: " << preidx_fin_ms << " ms\n";
        std::cout << "Database File Size:\n";
        std::cout << "  Before indexes:   " << size_before_idx << " B ("
                  << std::setprecision(4) << bytes_to_decimal_mb(size_before_idx) << " MB)\n";
        std::cout << "  After indexes:    " << size_after_idx << " B ("
                  << std::setprecision(4) << bytes_to_decimal_mb(size_after_idx) << " MB)\n";
        std::cout << "Financial Aggregate: count=" << db_fin_count << ", sum=" << db_fin_sum << '\n';
        std::cout << "World Round-Trip Fingerprint: 0x" << std::hex << std::setw(16)
                  << std::setfill('0') << retrieved_fp << std::dec << std::setfill(' ')
                  << " (MATCH + C++ Fixture Verified)\n";

        std::cout << "Queries (20 Workloads: Unindexed vs Indexed [prepare+exec] vs Prepared-Reuse [exec-only]):\n";
        for (std::size_t q = 0; q < specs.size(); ++q)
        {
            const double unidx_us = unindexed_times[q].median_val;
            const double idx_us = indexed_times[q].median_val;
            const double reuse_us = reuse_times[q].median_val;
            const double speedup = (idx_us > 0.0) ? (unidx_us / idx_us) : 0.0;
            std::cout << std::setprecision(3);
            std::cout << "  " << specs[q].id << " | rows=" << unindexed_outcomes[q].row_count
                      << " | unidx(n=" << unidx_sample_counts[q] << ")=" << unidx_us
                      << " us (" << (unidx_us / 1000.0) << " ms)"
                      << " | idx=" << idx_us << " us (" << (idx_us / 1000.0) << " ms)"
                      << " | reuse=" << reuse_us << " us"
                      << " | speedup=" << std::setprecision(2) << speedup << "x"
                      << " | hash=0x" << std::hex << indexed_outcomes[q].result_hash << std::dec
                      << "\n    Unindexed Plan: " << unindexed_plans[q]
                      << "\n    Indexed Plan:   " << indexed_plans[q] << '\n';
        }

        std::cout << std::setprecision(3);
        std::cout << "Reopened-Connection Query Check (cold first call -> warm median ms):\n";
        for (std::size_t idx = 0; idx < 6; ++idx)
        {
            std::cout << "  " << specs[cold_queries[idx]].id
                      << ": cold=" << reopened_first_ms[idx]
                      << " ms -> warm=" << reopened_warm_ms[idx] << " ms\n";
        }

        std::cout << "Correctness: PASS\n";
        return true;
    }

    int run_memory_scenario(
        const char* name,
        const WorldConfig& cfg,
        std::uint32_t financial_count,
        const std::filesystem::path& work_dir
    )
    {
        std::cout << "========================================\n";
        std::cout << "SQLITE MEMORY PROFILE: " << name << '\n';
        std::cout << "========================================\n";

        print_memory_line("1. Startup", capture_process_memory());

        auto world = std::make_unique<World>(generate_world(cfg, 2026U).world);
        auto fin = std::make_unique<std::vector<FinancialRecord>>(
            generate_financial_records(*world, financial_count, 2026U)
        );
        print_memory_line("2. World & financial fixture generated", capture_process_memory());
        std::cout << std::fixed << std::setprecision(4);
        std::cout << "     Estimated world vector capacity: "
                  << world->allocated_capacity_bytes() << " B ("
                  << bytes_to_decimal_mb(world->allocated_capacity_bytes()) << " MB)\n";

        const auto db_path = work_dir / (std::string("mem_") + name + ".db");
        remove_db_files(db_path);

        auto conn = std::make_unique<SqliteConnection>();
        if (!conn->open(db_path.string()) || !conn->configure_baseline() ||
            !create_benchmark_schema(*conn))
        {
            std::cerr << "FAIL: DB setup error.\n";
            return 1;
        }
        print_memory_line("3. Database connection established", capture_process_memory());

        if (!insert_world_entities(*conn, *world)) return 1;
        print_memory_line("4. World insertion completed", capture_process_memory());

        if (!insert_financial_records(*conn, *fin)) return 1;
        print_memory_line("5. Financial insertion completed", capture_process_memory());

        if (!create_benchmark_indexes(*conn)) return 1;
        print_memory_line("6. Index creation completed", capture_process_memory());

        auto retrieved = std::make_unique<World>();
        if (!retrieve_world_entities(*conn, *retrieved)) return 1;
        print_memory_line("7. World retrieval completed", capture_process_memory());
        std::cout << "     Database file size (after indexes): "
                  << get_file_size_bytes(db_path) << " B ("
                  << bytes_to_decimal_mb(get_file_size_bytes(db_path)) << " MB)\n";

        conn->close();
        conn.reset();
        retrieved.reset();
        fin.reset();
        world.reset();
        remove_db_files(db_path);

        const auto after_close = capture_process_memory();
        print_memory_line("8. Database closed & objects destroyed", after_close);
        if (after_close.has_peak_rss)
        {
            std::cout << std::setprecision(3)
                      << "  [9. Peak resident memory] " << after_close.peak_rss_bytes
                      << " B (" << bytes_to_mib(after_close.peak_rss_bytes) << " MiB, "
                      << bytes_to_decimal_mb(after_close.peak_rss_bytes) << " MB)\n";
        }
        std::cout << "Correctness: PASS\n";
        return 0;
    }

    int run_export_db(const std::string& scenario, const std::string& db_path)
    {
        WorldConfig cfg;
        std::uint32_t fin_count = 0U;
        std::uint64_t expected_fp = 0ULL;
        const char* label = nullptr;
        if (!resolve_dataset(scenario, cfg, fin_count, expected_fp, label))
        {
            std::cerr << "Unknown export scenario: " << scenario << '\n';
            return 1;
        }

        remove_db_files(db_path);
        const auto gen = generate_world(cfg, 2026U);
        const auto fin = generate_financial_records(gen.world, fin_count, 2026U);
        if (!gen.ok || fin.size() != fin_count) return 1;

        SqliteConnection conn;
        std::string err;
        if (!conn.open(db_path) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn, &err) ||
            !insert_world_entities(conn, gen.world, &err) ||
            !insert_financial_records(conn, fin, &err) ||
            !create_benchmark_indexes(conn, &err) ||
            !verify_database_integrity(conn, &err))
        {
            std::cerr << "FAIL: export-db error: " << err << " / " << conn.last_error() << '\n';
            return 1;
        }
        conn.close();

        if (std::filesystem::exists(db_path + "-journal"))
        {
            std::cerr << "FAIL: Active journal remains after closing DELETE-mode DB.\n";
            return 1;
        }

        std::cout << "EXPORT DB OK (" << label << "): " << db_path
                  << " (size=" << get_file_size_bytes(db_path)
                  << " B, fp=0x" << std::hex << expected_fp << std::dec << ")\n";
        return 0;
    }

    int run_verify_db(const std::string& scenario, const std::string& db_path)
    {
        WorldConfig cfg;
        std::uint32_t fin_count = 0U;
        std::uint64_t expected_fp = 0ULL;
        const char* label = nullptr;
        if (!resolve_dataset(scenario, cfg, fin_count, expected_fp, label))
        {
            std::cerr << "Unknown verify scenario: " << scenario << '\n';
            return 1;
        }

        if (std::filesystem::exists(db_path + "-journal"))
        {
            std::cerr << "FAIL: Unexpected journal file present next to portable DB.\n";
            return 1;
        }

        SqliteConnection conn;
        std::string err;
        if (!conn.open(db_path, false) ||
            !conn.execute("PRAGMA foreign_keys = ON;") ||
            !verify_database_integrity(conn, &err))
        {
            std::cerr << "FAIL: verify-db open/integrity error: " << err << '\n';
            return 1;
        }

        World retrieved;
        std::uint64_t fin_cnt = 0ULL;
        std::int64_t fin_sum = 0LL;
        if (!retrieve_world_entities(conn, retrieved, &err) ||
            !validate_world(retrieved, cfg).valid ||
            compute_world_fingerprint(retrieved) != expected_fp ||
            !retrieve_financial_summary(conn, fin_cnt, fin_sum, &err) ||
            fin_cnt != fin_count)
        {
            std::cerr << "FAIL: verify-db content/fingerprint mismatch.\n";
            return 1;
        }

        const auto& specs = get_query_workloads();
        std::uint64_t query_hash_acc = 0ULL;
        for (std::size_t q = 0; q < specs.size(); ++q)
        {
            const auto res = execute_query_workload(conn, q);
            if (!res.ok || res.row_count == 0ULL) return 1;
            query_hash_acc ^= res.result_hash;
        }

        std::cout << "VERIFY DB OK (" << label << "): " << db_path
                  << " | entities=" << retrieved.total_entities()
                  << " | fin_rows=" << fin_cnt
                  << " | fin_sum=" << fin_sum
                  << " | fp=0x" << std::hex << compute_world_fingerprint(retrieved)
                  << " | qhash=0x" << query_hash_acc << std::dec << '\n';
        return 0;
    }

    void print_compile_options(const std::filesystem::path& work_dir)
    {
        const auto probe_db = work_dir / "compile_opts_probe.db";
        remove_db_files(probe_db);
        SqliteConnection conn;
        if (conn.open(probe_db.string()))
        {
            const auto opts = conn.read_compile_options();
            std::cout << "SQLite Compile Options (" << opts.size() << "):\n  ";
            for (std::size_t i = 0; i < opts.size(); ++i)
            {
                if (i > 0) std::cout << ", ";
                std::cout << opts[i];
            }
            std::cout << '\n';
            conn.close();
        }
        remove_db_files(probe_db);
    }

    QueryOutcome run_custom_q20_sql(SqliteConnection& conn, const char* sql)
    {
        QueryOutcome out;
        auto stmt = conn.prepare(sql);
        if (!stmt.is_valid())
        {
            out.error = conn.last_error();
            return out;
        }
        std::uint64_t hash = 14695981039346656037ULL;
        const auto mix = [&](std::int64_t v)
        {
            const auto uv = static_cast<std::uint64_t>(v);
            for (int b = 0; b < 8; ++b)
            {
                hash ^= ((uv >> (b * 8)) & 0xFFULL);
                hash *= 1099511628211ULL;
            }
        };
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            ++out.row_count;
            const std::int64_t c0 = stmt.column_int64(0);
            const std::int64_t c1 = stmt.column_int64(1);
            const std::int64_t c2 = stmt.column_int64(2);
            mix(c0);
            mix(c1);
            mix(c2);
            out.aggregate_sum += c2;
        }
        if (!done)
        {
            out.error = stmt.last_error();
            return out;
        }
        mix(static_cast<std::int64_t>(out.row_count));
        out.result_hash = hash;
        out.ok = true;
        return out;
    }

    std::string explain_custom_sql(SqliteConnection& conn, const char* sql)
    {
        const std::string query = std::string("EXPLAIN QUERY PLAN ") + sql;
        auto stmt = conn.prepare(query.c_str());
        if (!stmt.is_valid()) return "EXPLAIN_FAILED";
        std::string plan;
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            if (!plan.empty()) plan += " | ";
            plan += stmt.column_text(3);
        }
        return plan;
    }

    void print_sqlite_stat1(SqliteConnection& conn)
    {
        auto stmt = conn.prepare("SELECT tbl, COALESCE(idx, '<table-only>'), stat FROM sqlite_stat1 ORDER BY tbl, idx;");
        if (!stmt.is_valid())
        {
            std::cout << "  sqlite_stat1: <not present>\n";
            return;
        }
        std::cout << "  sqlite_stat1:\n";
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            std::cout << "    " << stmt.column_text(0)
                      << " | " << stmt.column_text(1)
                      << " | " << stmt.column_text(2) << '\n';
        }
    }

    void bench_custom_q20(
        const char* label,
        SqliteConnection& conn,
        const char* sql,
        std::uint64_t expected_hash
    )
    {
        const std::string plan = explain_custom_sql(conn, sql);
        const auto probe0 = std::chrono::steady_clock::now();
        const QueryOutcome check = run_custom_q20_sql(conn, sql);
        const auto probe1 = std::chrono::steady_clock::now();
        const double probe_ms =
            std::chrono::duration<double, std::milli>(probe1 - probe0).count();
        const int warmup = (probe_ms > 1000.0) ? 1 : 1;
        const int samples = (probe_ms > 1000.0) ? 3 : 5;

        const TimingStats exec_stats = measure_us(warmup, samples, [&]()
        {
            (void)run_custom_q20_sql(conn, sql);
        });

        auto reused = conn.prepare(sql);
        const TimingStats reuse_stats = measure_us(warmup, samples, [&]()
        {
            (void)reused.reset();
            bool has_row = false;
            bool done = false;
            while (reused.step(has_row, done) && has_row) {}
        });

        std::cout << std::fixed << std::setprecision(3);
        std::cout << "  [" << label << "] rows=" << check.row_count
                  << " | hash=0x" << std::hex << check.result_hash << std::dec
                  << (check.result_hash == expected_hash ? " (MATCH)" : " (MISMATCH!)")
                  << " | exec(n=" << samples << ") min/med/max="
                  << (exec_stats.min_val / 1000.0) << " / "
                  << (exec_stats.median_val / 1000.0) << " / "
                  << (exec_stats.max_val / 1000.0) << " ms"
                  << " | reuse_med=" << (reuse_stats.median_val / 1000.0) << " ms\n"
                  << "    Plan: " << plan << '\n';
    }

    void bench_all_queries_quick(const char* label, SqliteConnection& conn)
    {
        const auto& specs = get_query_workloads();
        std::cout << "  Query Sweep (" << label << ", warmup=1, n=5 for Q01-Q19; Q20 measured above):\n";
        for (std::size_t q = 0; q + 1 < specs.size(); ++q)
        {
            const std::string plan = explain_query_plan(conn, q);
            const auto t0 = std::chrono::steady_clock::now();
            const QueryOutcome out = execute_query_workload(conn, q);
            const auto t1 = std::chrono::steady_clock::now();
            const double first_ms =
                std::chrono::duration<double, std::milli>(t1 - t0).count();
            const int reps = (first_ms > 1000.0) ? 3 : 5;
            const TimingStats st = measure_us(1, reps, [&]()
            {
                (void)execute_query_workload(conn, q);
            });
            std::cout << std::fixed << std::setprecision(3);
            std::cout << "    " << specs[q].id
                      << " | med=" << (st.median_val / 1000.0) << " ms"
                      << " | hash=0x" << std::hex << out.result_hash << std::dec
                      << " | Plan: " << plan << '\n';
        }
    }

    int run_q20_study(const std::filesystem::path& work_dir)
    {
        constexpr std::uint32_t kSeed = 2026U;
        constexpr std::uint32_t kFinCount = 1000000U;
        constexpr std::uint64_t kExpectedQ20Hash = 0x448b60c0b9b90a94ULL;
        const char* kOrigQ20Sql =
            "SELECT movie_id, COUNT(*), COALESCE(SUM(amount_minor), 0) AS total "
            "FROM financial_record GROUP BY movie_id ORDER BY total DESC, movie_id ASC LIMIT 100;";
        const char* kNotIdxQ20Sql =
            "SELECT movie_id, COUNT(*), COALESCE(SUM(amount_minor), 0) AS total "
            "FROM financial_record NOT INDEXED GROUP BY movie_id ORDER BY total DESC, movie_id ASC LIMIT 100;";

        const auto gen = generate_world(WorldConfig::stress(), kSeed);
        const auto fin = generate_financial_records(gen.world, kFinCount, kSeed);
        if (!gen.ok || fin.size() != kFinCount) return 1;

        std::cout << "========================================\n";
        std::cout << " Q20 STRESS STUDY (1,231,695 rows)\n";
        std::cout << "========================================\n";

        // Helper lambda to create a fresh unindexed Stress DB
        auto build_base = [&](const std::filesystem::path& dbp, SqliteConnection& c) -> bool
        {
            remove_db_files(dbp);
            std::string err;
            return c.open(dbp.string()) && c.configure_baseline() &&
                   create_benchmark_schema(c, &err) &&
                   insert_world_entities(c, gen.world, &err) &&
                   insert_financial_records(c, fin, &err);
        };

        // 0. Unindexed baseline + cardinality stats
        const auto base_db = work_dir / "q20_base.db";
        std::uint64_t unidx_bytes = 0ULL;
        {
            SqliteConnection conn;
            if (!build_base(base_db, conn)) return 1;
            conn.close();
            unidx_bytes = get_file_size_bytes(base_db);
            SqliteConnection c2;
            if (!c2.open(base_db.string()) || !c2.configure_baseline()) return 1;
            {
                auto st = c2.prepare("SELECT COUNT(*), COUNT(DISTINCT movie_id), COUNT(DISTINCT studio_id), MIN(record_day), MAX(record_day) FROM financial_record;");
                bool has_row = false, done = false;
                if (st.step(has_row, done) && has_row)
                {
                    std::cout << "Table stats: rows=" << st.column_int64(0)
                              << ", distinct_movie_id=" << st.column_int64(1)
                              << ", distinct_studio_id=" << st.column_int64(2)
                              << ", day_range=[" << st.column_int64(3) << ", " << st.column_int64(4) << "]\n";
                }
            }
            std::cout << "Base Unindexed Size: " << unidx_bytes << " B ("
                      << std::fixed << std::setprecision(4) << bytes_to_decimal_mb(unidx_bytes) << " MB)\n";
            bench_custom_q20("C0: Unindexed Baseline", c2, kOrigQ20Sql, kExpectedQ20Hash);
            c2.close();
        }
        remove_db_files(base_db);

        // Helper for indexed candidate measurement
        auto measure_candidate = [&](
            const char* cname,
            const char* fin_idx_sql,
            bool test_not_indexed,
            bool test_analyze_and_sweep
        ) -> bool
        {
            std::cout << "\n----------------------------------------\n";
            std::cout << "CANDIDATE: " << cname << '\n';
            std::cout << "Index DDL: " << fin_idx_sql << '\n';

            const auto dbp = work_dir / "q20_cand.db";
            const char* kCommonWorldIdx =
                "CREATE INDEX idx_studio_market ON studio(market_id);"
                "CREATE INDEX idx_actor_market_pop ON actor(market_id, popularity DESC, id);"
                "CREATE INDEX idx_director_market_skill ON director(market_id, skill DESC, id);"
                "CREATE INDEX idx_movie_studio_year ON movie(studio_id, release_year DESC, id);"
                "CREATE INDEX idx_movie_actor_year ON movie(lead_actor_id, release_year DESC, id);"
                "CREATE INDEX idx_movie_director_year ON movie(director_id, release_year DESC, id);"
                "CREATE INDEX idx_screen_market_cap ON cinema_screen(market_id, seating_capacity);";

            // Pre-indexed insert measurement
            remove_db_files(dbp);
            double preidx_fin_ms = 0.0;
            {
                SqliteConnection pc;
                std::string err;
                if (!pc.open(dbp.string()) || !pc.configure_baseline() ||
                    !create_benchmark_schema(pc, &err) ||
                    !pc.execute(kCommonWorldIdx) || !pc.execute(fin_idx_sql) ||
                    !insert_world_entities(pc, gen.world, &err))
                {
                    return false;
                }
                const auto pf0 = std::chrono::steady_clock::now();
                if (!insert_financial_records(pc, fin, &err)) return false;
                const auto pf1 = std::chrono::steady_clock::now();
                preidx_fin_ms = std::chrono::duration<double, std::milli>(pf1 - pf0).count();
                pc.close();
            }
            remove_db_files(dbp);

            // Post-load index creation & size
            SqliteConnection conn;
            if (!build_base(dbp, conn)) return false;
            const auto ti0 = std::chrono::steady_clock::now();
            if (!conn.execute(kCommonWorldIdx) || !conn.execute(fin_idx_sql)) return false;
            const auto ti1 = std::chrono::steady_clock::now();
            const double idx_ms = std::chrono::duration<double, std::milli>(ti1 - ti0).count();
            conn.close();
            const std::uint64_t idx_bytes = get_file_size_bytes(dbp);

            std::cout << std::fixed << std::setprecision(3);
            std::cout << "  Index build time: " << idx_ms << " ms | Pre-idx fin insert: "
                      << preidx_fin_ms << " ms\n";
            std::cout << "  Post-idx Size:    " << idx_bytes << " B ("
                      << std::setprecision(4) << bytes_to_decimal_mb(idx_bytes) << " MB, delta vs unidx +"
                      << (idx_bytes - unidx_bytes) << " B)\n";

            if (!conn.open(dbp.string()) || !conn.configure_baseline()) return false;
            bench_custom_q20("No ANALYZE - Q20", conn, kOrigQ20Sql, kExpectedQ20Hash);
            if (test_not_indexed)
            {
                bench_custom_q20("No ANALYZE - Q20 NOT INDEXED", conn, kNotIdxQ20Sql, kExpectedQ20Hash);
            }
            if (test_analyze_and_sweep)
            {
                bench_all_queries_quick("No ANALYZE", conn);
                const auto ta0 = std::chrono::steady_clock::now();
                if (!conn.execute("ANALYZE;")) return false;
                const auto ta1 = std::chrono::steady_clock::now();
                std::cout << std::fixed << std::setprecision(3)
                          << "  ANALYZE time:     "
                          << std::chrono::duration<double, std::milli>(ta1 - ta0).count() << " ms\n";
                print_sqlite_stat1(conn);
                bench_custom_q20("With ANALYZE - Q20", conn, kOrigQ20Sql, kExpectedQ20Hash);
                if (test_not_indexed)
                {
                    bench_custom_q20("With ANALYZE - Q20 NOT INDEXED", conn, kNotIdxQ20Sql, kExpectedQ20Hash);
                }
                bench_all_queries_quick("With ANALYZE", conn);
            }
            conn.close();
            remove_db_files(dbp);
            return true;
        };

        // C1+C2+C3: Original 9 indexes (+ ANALYZE + NOT INDEXED + full Q01-Q20 sweep)
        if (!measure_candidate(
                "Original 9 Indexes (idx_fin_movie_day(movie_id, record_day, id))",
                "CREATE INDEX idx_fin_studio_day ON financial_record(studio_id, record_day, id);"
                "CREATE INDEX idx_fin_movie_day ON financial_record(movie_id, record_day, id);",
                true,
                true))
        {
            return 1;
        }

        // C4: Extended covering idx_fin_movie_day(movie_id, record_day, id, amount_minor)
        if (!measure_candidate(
                "Extended idx_fin_movie_day(movie_id, record_day, id, amount_minor)",
                "CREATE INDEX idx_fin_studio_day ON financial_record(studio_id, record_day, id);"
                "CREATE INDEX idx_fin_movie_day ON financial_record(movie_id, record_day, id, amount_minor);",
                false,
                true))
        {
            return 1;
        }

        // C5: Additional dedicated covering idx_fin_movie_amount(movie_id, amount_minor)
        if (!measure_candidate(
                "Extra Covering Index idx_fin_movie_amount(movie_id, amount_minor)",
                "CREATE INDEX idx_fin_studio_day ON financial_record(studio_id, record_day, id);"
                "CREATE INDEX idx_fin_movie_day ON financial_record(movie_id, record_day, id);"
                "CREATE INDEX idx_fin_movie_amount ON financial_record(movie_id, amount_minor);",
                false,
                true))
        {
            return 1;
        }

        return 0;
    }
}

int main(int argc, char* argv[])
{
    std::string mode = "benchmark";
    std::string scenario = "mvp";
    std::string db_path;
    std::filesystem::path work_dir =
        std::filesystem::temp_directory_path() / "greenlight_sqlite_bench";

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--mode=", 0) == 0) mode = arg.substr(7);
        else if (arg.rfind("--scenario=", 0) == 0) scenario = arg.substr(11);
        else if (arg.rfind("--dir=", 0) == 0) work_dir = arg.substr(6);
        else if (arg.rfind("--db=", 0) == 0) db_path = arg.substr(5);
    }

    std::error_code ec;
    std::filesystem::create_directories(work_dir, ec);

    if (mode == "q20-study") return run_q20_study(work_dir);
    if (mode == "export-db") return run_export_db(scenario, db_path);
    if (mode == "verify-db") return run_verify_db(scenario, db_path);
    if (mode == "memory")
    {
        if (scenario == "mvp") return run_memory_scenario("MVP", WorldConfig::mvp(), 10000U, work_dir);
        if (scenario == "medium") return run_memory_scenario("Medium", WorldConfig::medium(), 100000U, work_dir);
        if (scenario == "stress") return run_memory_scenario("Stress", WorldConfig::stress(), 1000000U, work_dir);
        std::cerr << "Unknown memory scenario: " << scenario << '\n';
        return 1;
    }

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT SQLITE SUITE (T1.4 FINAL)\n";
    std::cout << " SQLite Version: " << SqliteConnection::sqlite_version() << '\n';
    std::cout << "========================================\n";
    print_compile_options(work_dir);

    int passed = 0;
    if (run_dataset_benchmark("MVP", WorldConfig::mvp(), 10000U, work_dir)) ++passed;
    if (run_dataset_benchmark("Medium", WorldConfig::medium(), 100000U, work_dir)) ++passed;
    if (run_dataset_benchmark("Stress", WorldConfig::stress(), 1000000U, work_dir)) ++passed;

    std::filesystem::remove_all(work_dir, ec);

    std::cout << "\n========================================\n";
    std::cout << "SQLITE BENCHMARK SUMMARY\n";
    std::cout << "Datasets passed: " << passed << "/3\n";
    std::cout << "========================================\n";

    return passed == 3 ? 0 : 1;
}
