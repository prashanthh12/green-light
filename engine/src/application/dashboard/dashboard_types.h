#ifndef GREENLIGHT_APPLICATION_DASHBOARD_DASHBOARD_TYPES_H
#define GREENLIGHT_APPLICATION_DASHBOARD_DASHBOARD_TYPES_H

#include "../../domain/box_office/box_office_types.h"
#include "../../domain/exhibition/screening_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::application::dashboard
{
    enum class WorldPreset : std::uint8_t
    {
        MVP = 0,
        Medium = 1,
        Stress = 2
    };

    enum class EntityTableKind : std::uint8_t
    {
        Studios = 0,
        Movies = 1,
        Actors = 2,
        Directors = 3,
        CinemaScreens = 4,
        CineBookScreenings = 5,
        BoxOfficeMovies = 6,
        FinancialRecords = 7,
        Markets = 8
    };

    enum class SortColumn : std::uint8_t
    {
        Id = 0,
        PrimaryMetric = 1,   // cash / release_year / popularity / capacity / tickets_sold / recognized_gross / amount / demand
        SecondaryMetric = 2, // market_id / studio_id / skill / movie_id / start_minute / day / tickets_sold
        TertiaryMetric = 3,  // active_prods / director_id / price / screenings / kind / occupancy
        QuaternaryMetric = 4 // completed_prods / lead_actor_id / gross_booked / open_day_gross / studio_id
    };

    enum class CommandType : std::uint8_t
    {
        CreateWorld = 0,
        DestroyWorld = 1,
        AdvanceSimulation = 2,
        RunBookingWorkload = 3,
        RunBoxOfficeSettlement = 4,
        PopulateSqliteBenchmark = 5,
        RunConcurrentWriteBurst = 6,
        AsyncTableQuery = 7
    };

    enum class RejectReason : std::uint8_t
    {
        None = 0,
        QueueFull = 1,
        DuplicateCommand = 2,
        ShuttingDown = 3,
        InvalidArguments = 4,
        NoActiveWorld = 5
    };

    enum class JobStatus : std::uint8_t
    {
        Pending = 0,
        Running = 1,
        Succeeded = 2,
        Cancelled = 3,
        RejectedStale = 4,
        Failed = 5
    };

    struct SimEventView
    {
        std::uint64_t day = 0ULL;
        std::uint8_t kind = 0U;
        std::uint32_t studio_id = 0U;
        std::uint64_t production_id = 0ULL;
        std::int64_t amount = 0LL;
        std::uint8_t stage = 0U;
    };

    struct ChartPoint2D
    {
        std::int64_t x = 0LL;
        std::int64_t y_primary = 0LL;
        std::int64_t y_secondary = 0LL;
    };

    struct SimPerfPoint
    {
        std::uint64_t day = 0ULL;
        double step_ms = 0.0;
        std::uint64_t active_productions = 0ULL;
        std::uint64_t completed_productions = 0ULL;
    };

    struct BoxOfficeMovieRankView
    {
        std::uint32_t movie_id = 0U;
        std::uint32_t settled_screenings = 0U;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        double occupancy_ratio = 0.0;
        std::int64_t recognized_gross_minor = 0LL;
        std::int64_t opening_day_gross_minor = 0LL;
        std::int64_t opening_3_day_gross_minor = 0LL;
        std::int64_t release_day = 0LL;
    };

    struct DashboardSummarySnapshot
    {
        std::uint64_t dataset_generation = 0ULL;
        std::uint64_t state_revision = 0ULL;
        WorldPreset world_preset = WorldPreset::MVP;
        std::uint32_t seed = 2026U;
        bool has_world = false;

        std::uint32_t market_count = 0U;
        std::uint32_t studio_count = 0U;
        std::uint32_t actor_count = 0U;
        std::uint32_t director_count = 0U;
        std::uint32_t movie_count = 0U;
        std::uint32_t screen_count = 0U;
        std::uint64_t world_fingerprint = 0ULL;
        std::uint64_t world_raw_bytes = 0ULL;
        std::uint64_t world_alloc_bytes = 0ULL;

        bool has_simulation = false;
        bool sustained_mode = false;
        std::uint64_t sim_day = 0ULL;
        std::uint64_t sim_fingerprint = 0ULL;
        std::uint64_t active_productions = 0ULL;
        std::uint64_t completed_productions = 0ULL;
        std::uint64_t studio_decisions_processed = 0ULL;
        std::int64_t total_expenses_recorded = 0LL;
        std::int64_t total_studio_cash = 0LL;
        std::uint64_t free_actors = 0ULL;
        std::uint64_t free_directors = 0ULL;
        std::uint64_t sim_estimated_bytes = 0ULL;
        std::vector<SimEventView> recent_events;

        bool has_booking = false;
        std::uint64_t booking_fingerprint = 0ULL;
        std::uint64_t screening_count = 0ULL;
        std::uint64_t booking_attempts = 0ULL;
        std::uint64_t accepted_bookings = 0ULL;
        std::uint64_t rejected_bookings = 0ULL;
        std::uint64_t booked_tickets = 0ULL;
        std::uint64_t booking_capacity = 0ULL;
        std::int64_t advance_gross_booked_minor = 0LL;
        double booking_occupancy_ratio = 0.0;

        bool has_box_office = false;
        std::uint64_t box_office_fingerprint = 0ULL;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t box_office_tickets = 0ULL;
        std::uint64_t box_office_capacity = 0ULL;
        std::int64_t recognized_box_office_gross_minor = 0LL;
        double box_office_occupancy_ratio = 0.0;
        std::string box_office_currency = "SYN_USD";

        bool has_sqlite = false;
        bool sqlite_is_static_benchmark_fixture = false;
        std::uint64_t sqlite_snapshot_generation = 0ULL;
        std::uint64_t sqlite_snapshot_revision = 0ULL;
        std::uint64_t sqlite_snapshot_sim_day = 0ULL;
        std::string sqlite_db_path;
        std::uint64_t sqlite_financial_rows = 0ULL;
        std::int64_t sqlite_financial_sum_minor = 0LL;
        bool sqlite_indexes_enabled = false;
        bool sqlite_wal_mode = true;
        std::uint64_t sqlite_db_bytes = 0ULL;
        std::uint64_t sqlite_wal_bytes = 0ULL;
        std::string sqlite_journal_mode;
        std::int64_t sqlite_synchronous = -1;

        std::vector<ChartPoint2D> hourly_booking_series;
        std::vector<ChartPoint2D> daily_booking_series;
        std::vector<ChartPoint2D> daily_box_office_series;
        std::vector<BoxOfficeMovieRankView> top_movies;
        std::vector<SimPerfPoint> sim_perf_history;
        std::vector<ChartPoint2D> studio_cash_histogram;

        std::uint64_t native_rss_bytes = 0ULL;
        std::uint64_t native_peak_rss_bytes = 0ULL;
        std::uint64_t native_private_bytes = 0ULL;
    };

    struct TableQuerySpec
    {
        EntityTableKind table_kind = EntityTableKind::Studios;
        std::uint64_t expected_generation = 0ULL; // 0 = accept active generation
        std::uint64_t expected_revision = 0ULL;   // 0 = accept active revision
        std::uint64_t query_token = 0ULL;
        SortColumn sort_col = SortColumn::Id;
        bool sort_ascending = true;
        std::int64_t offset = 0LL;
        std::int32_t page_size = 50;
        std::int64_t filter_min_value = 0LL;
        std::int64_t filter_parent_id = 0LL; // 0 = all
        std::string filter_text;
        bool prefer_sqlite_path = false;
        bool build_full_sort_cache = false;
    };

    struct TablePageResult
    {
        bool ok = false;
        bool is_stale = false;
        bool used_sqlite = false;
        bool is_static_benchmark_fixture = false;
        std::string error;
        EntityTableKind table_kind = EntityTableKind::Studios;
        std::uint64_t dataset_generation = 0ULL;
        std::uint64_t state_revision = 0ULL;
        std::uint64_t query_token = 0ULL;
        std::uint64_t total_matching = 0ULL;
        std::int64_t offset = 0LL;
        std::int32_t page_size = 0;
        std::int32_t row_count = 0;
        double backend_query_ms = 0.0;

        // Compact parallel columns avoiding Godot nested dictionary churn.
        std::vector<std::int64_t> col_ids;
        std::vector<std::int64_t> col_a;
        std::vector<std::int64_t> col_b;
        std::vector<std::int64_t> col_c;
        std::vector<std::int64_t> col_d;
        std::vector<std::string> col_labels;
    };

    struct CommandRequest
    {
        CommandType type = CommandType::CreateWorld;
        std::uint64_t client_command_id = 0ULL;
        std::uint64_t expected_generation = 0ULL;
        WorldPreset world_preset = WorldPreset::MVP;
        std::uint32_t seed = 2026U;
        std::uint64_t sim_days = 1ULL;
        bool sustained_mode = false;
        std::uint32_t booking_requests = 10000U;
        std::uint32_t horizon_days = 1U;
        bool compact_mode = true;
        std::uint32_t sqlite_financial_count = 10000U;
        bool sqlite_indexed = true;
        bool sqlite_wal_mode = true;
        std::uint32_t concurrent_batches = 25U;
        std::uint32_t concurrent_batch_size = 200U;
        std::uint32_t concurrent_sleep_ms = 0U;
        TableQuerySpec query_spec;
    };

    struct CommandSubmission
    {
        bool accepted = false;
        RejectReason reject_reason = RejectReason::None;
        std::uint64_t job_id = 0ULL;
        std::uint64_t dataset_generation = 0ULL;
        std::size_t pending_depth = 0U;
        std::string message;
    };

    struct JobResult
    {
        std::uint64_t job_id = 0ULL;
        std::uint64_t client_command_id = 0ULL;
        CommandType command_type = CommandType::CreateWorld;
        std::uint64_t dataset_generation = 0ULL;
        std::uint64_t query_token = 0ULL;
        JobStatus status = JobStatus::Pending;
        bool state_partially_committed = false;
        std::string cancellation_policy = "none";
        std::string error;

        double queue_wait_ms = 0.0;
        double native_compute_ms = 0.0;
        double sqlite_io_ms = 0.0;
        double snapshot_ms = 0.0;
        double total_ms = 0.0;

        std::uint64_t output_fingerprint = 0ULL;
        std::uint32_t concurrent_busy_count = 0U;
        std::uint32_t concurrent_retry_count = 0U;
        bool has_table_page = false;
        TablePageResult table_page;
        DashboardSummarySnapshot summary;
    };

    struct RuntimeQueueStats
    {
        std::size_t pending_count = 0U;
        std::size_t completed_count = 0U;
        std::uint64_t current_generation = 0ULL;
        std::uint64_t current_revision = 0ULL;
        std::uint64_t active_job_id = 0ULL;
        std::uint64_t dropped_completed_count = 0ULL;
        std::uint64_t last_dropped_job_id = 0ULL;
        std::size_t command_dedup_capacity = 512U;
        bool command_dedup_is_bounded_window = true;
        bool worker_busy = false;
        bool paused = false;
        bool shutting_down = false;
    };

    struct ParityVerificationReport
    {
        bool ok = false;
        bool exact_match = false;
        std::string error;
        TablePageResult native_page;
        TablePageResult sqlite_page;
    };

    struct ReferenceFingerprintCheck
    {
        bool has_world = false;
        bool world_match = false;
        std::uint64_t actual_world_fp = 0ULL;
        std::uint64_t expected_world_fp = 0ULL;

        bool has_sim = false;
        bool sim_match = false;
        std::uint64_t actual_sim_fp = 0ULL;
        std::uint64_t expected_sim_fp = 0ULL;

        bool has_booking = false;
        bool booking_match = false;
        std::uint64_t actual_booking_fp = 0ULL;
        std::uint64_t expected_booking_fp = 0ULL;

        bool has_box_office = false;
        bool box_office_match = false;
        std::uint64_t actual_box_office_fp = 0ULL;
        std::uint64_t expected_box_office_fp = 0ULL;
    };

    inline const char* reject_reason_name(RejectReason reason) noexcept
    {
        switch (reason)
        {
            case RejectReason::None: return "None";
            case RejectReason::QueueFull: return "QueueFull";
            case RejectReason::DuplicateCommand: return "DuplicateCommand";
            case RejectReason::ShuttingDown: return "ShuttingDown";
            case RejectReason::InvalidArguments: return "InvalidArguments";
            case RejectReason::NoActiveWorld: return "NoActiveWorld";
            default: return "Unknown";
        }
    }

    inline const char* job_status_name(JobStatus status) noexcept
    {
        switch (status)
        {
            case JobStatus::Pending: return "Pending";
            case JobStatus::Running: return "Running";
            case JobStatus::Succeeded: return "Succeeded";
            case JobStatus::Cancelled: return "Cancelled";
            case JobStatus::RejectedStale: return "RejectedStale";
            case JobStatus::Failed: return "Failed";
            default: return "Unknown";
        }
    }
}

#endif
