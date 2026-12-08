#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_TRANSACTION_WORKLOADS_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_TRANSACTION_WORKLOADS_H

#include "transaction_fixture.h"
#include "../../sqlite/sqlite_configuration.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::persistence::benchmark::tx
{
    struct LatencyStats
    {
        std::size_t sample_count = 0;
        double min_ms = 0.0;
        double median_ms = 0.0;
        double p95_ms = 0.0;
        double p99_ms = 0.0;
        double max_ms = 0.0;
    };

    struct BatchingResult
    {
        std::string config_label;
        std::string index_label;
        std::uint32_t total_records = 0;
        std::uint32_t batch_size = 0;
        std::uint64_t tx_count = 0;
        int samples = 0;
        LatencyStats total_time;
        LatencyStats commit_latency;
        double rows_per_sec = 0.0;
        std::uint64_t db_bytes = 0;
        std::uint64_t max_sidecar_bytes = 0;
        std::uint64_t persisted_count = 0;
        std::int64_t persisted_sum = 0;
        bool passed = false;
        std::string details;
    };

    struct IncrementalSimResult
    {
        std::string scenario_label;
        std::string config_label;
        std::string index_label;
        std::uint32_t days = 0;
        std::uint32_t commit_interval_days = 1;
        std::uint32_t records_per_day = 0;
        int samples = 0;
        LatencyStats total_time;
        LatencyStats commit_latency;
        LatencyStats daily_update;
        std::uint64_t persisted_fin_rows = 0;
        std::uint64_t db_bytes = 0;
        std::uint64_t wal_bytes = 0;
        bool invariants_ok = false;
        std::string details;
    };

    struct ReaderQueryTypeStats
    {
        std::string query_name;
        LatencyStats stats;
    };

    struct ConcurrencyResult
    {
        std::string config_label;
        int reader_threads = 0;
        int busy_timeout_ms = 0;
        std::uint64_t writer_commits = 0;
        double writer_total_ms = 0.0;
        double writer_tx_per_sec = 0.0;
        LatencyStats writer_commit;
        std::uint64_t reader_queries = 0;
        LatencyStats reader_latency;
        std::vector<ReaderQueryTypeStats> reader_by_query;
        std::uint64_t busy_count = 0;
        std::uint64_t locked_count = 0;
        std::uint64_t retry_count = 0;
        double lock_wait_ms = 0.0;
        std::uint64_t snapshot_checks = 0;
        std::uint64_t snapshot_failures = 0;
        std::uint64_t peak_rss_bytes = 0;
        bool passed = false;
        std::string details;
    };

    struct CheckpointCaseResult
    {
        std::string scenario_label;
        int autocheckpoint = 1000;
        std::string explicit_mode;
        std::uint64_t wal_bytes_before = 0;
        std::uint64_t wal_bytes_after = 0;
        int frames_in_wal = 0;
        int frames_checkpointed = 0;
        double checkpoint_ms = 0.0;
        double write_total_ms = 0.0;
        std::uint64_t final_db_bytes = 0;
        bool busy_blocked = false;
        bool passed = false;
    };

    struct GrowthResult
    {
        std::string label;
        std::string config_label;
        std::string index_label;
        std::uint32_t days = 0;
        std::uint64_t fin_rows_start = 0;
        std::uint64_t fin_rows_end = 0;
        std::uint64_t event_rows_end = 0;
        std::uint64_t db_bytes_start = 0;
        std::uint64_t db_bytes_end = 0;
        std::uint64_t wal_high_water_bytes = 0;
        std::int64_t page_count_end = 0;
        std::int64_t freelist_count_end = 0;
        double q08_start_ms = 0.0;
        double q08_end_ms = 0.0;
        double q12_start_ms = 0.0;
        double q12_end_ms = 0.0;
        double q20_start_ms = 0.0;
        double q20_end_ms = 0.0;
        std::uint64_t peak_rss_bytes = 0;
        bool passed = false;
    };

    LatencyStats compute_latency_stats(std::vector<double> samples);

    BatchingResult run_batching_benchmark_case(
        const std::string& work_dir,
        const sqlite::SqliteDatabaseConfig& config,
        IndexProfile index_profile,
        std::uint32_t record_count,
        std::uint32_t batch_size,
        int warmup,
        int samples
    );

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
    );

    ConcurrencyResult run_concurrency_case(
        const std::string& work_dir,
        const sqlite::SqliteDatabaseConfig& config,
        int reader_threads,
        int write_commits,
        int max_app_retries
    );

    std::vector<CheckpointCaseResult> run_wal_checkpoint_suite(
        const std::string& work_dir
    );

    bool run_wal_backup_export(
        const std::string& work_dir,
        const std::string& backup_db_path,
        std::uint32_t seed,
        std::uint64_t& out_fin_count,
        std::int64_t& out_fin_sum,
        std::uint64_t& out_world_fp,
        std::string* error_message = nullptr
    );

    bool verify_backed_up_portable_db(
        const std::string& db_path,
        std::uint64_t expected_fin_count,
        std::int64_t expected_fin_sum,
        std::uint64_t expected_world_fp,
        std::string* error_message = nullptr
    );

    GrowthResult run_long_term_growth_case(
        const std::string& work_dir,
        const char* label,
        const sqlite::SqliteDatabaseConfig& config,
        IndexProfile index_profile,
        std::uint32_t days
    );
}

#endif
