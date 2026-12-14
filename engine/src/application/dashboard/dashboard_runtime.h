#ifndef GREENLIGHT_APPLICATION_DASHBOARD_DASHBOARD_RUNTIME_H
#define GREENLIGHT_APPLICATION_DASHBOARD_DASHBOARD_RUNTIME_H

#include "../../domain/world/world.h"
#include "../../domain/world/world_config.h"
#include "../../persistence/benchmark/sqlite_benchmark_repository.h"
#include "../booking/booking_engine.h"
#include "../box_office/box_office_engine.h"
#include "../simulation/simulation_engine.h"
#include "dashboard_types.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace greenlight::application::dashboard
{
    /**
     * Single-writer bounded async orchestration runtime bridging T1.2–T1.7 pure C++20
     * simulation and SQLite benchmark engines to Godot or standalone C++ tests.
     *
     * Ownership rules:
     * - Exactly one worker thread owns and mutates World/Simulation/Booking/BoxOffice/WriterDB.
     * - Read-only interactive queries operate on immutable shared_ptr snapshots or isolated
     *   short-lived read-only SQLite WAL reader connections (never sharing handles across threads).
     */
    class DashboardRuntime
    {
    public:
        static constexpr std::size_t kDefaultMaxPendingCommands = 16U;
        static constexpr std::size_t kDefaultMaxCompletedResults = 32U;

        explicit DashboardRuntime(
            std::size_t max_pending_commands = kDefaultMaxPendingCommands,
            std::size_t max_completed_results = kDefaultMaxCompletedResults
        );
        ~DashboardRuntime();

        DashboardRuntime(const DashboardRuntime&) = delete;
        DashboardRuntime& operator=(const DashboardRuntime&) = delete;

        void set_benchmark_db_directory(const std::filesystem::path& dir_path);
        std::filesystem::path benchmark_db_directory() const;

        CommandSubmission submit_command(const CommandRequest& request);
        bool cancel_job(std::uint64_t job_id);
        std::size_t cancel_all_jobs();

        void on_app_paused();
        void on_app_resumed();
        void shutdown();

        std::vector<JobResult> poll_completed_jobs(std::size_t max_count = 16U);
        DashboardSummarySnapshot get_summary_snapshot() const;
        RuntimeQueueStats get_queue_stats() const;

        TablePageResult query_table_page(const TableQuerySpec& spec) const;
        bool should_route_query_async(const TableQuerySpec& spec) const;
        ParityVerificationReport verify_native_sqlite_parity(const TableQuerySpec& spec) const;
        ReferenceFingerprintCheck verify_reference_fingerprints() const;

    private:
        struct QueuedCommand
        {
            std::uint64_t job_id = 0ULL;
            std::chrono::steady_clock::time_point submitted_at;
            CommandRequest request;
        };

        struct StudioRuntimeView
        {
            std::uint32_t id = 0U;
            std::uint32_t market_id = 0U;
            std::int64_t cash = 0LL;
            std::uint32_t active_productions = 0U;
            std::uint32_t completed_productions = 0U;
        };

        struct ImmutableDatasetSnapshot
        {
            DashboardSummarySnapshot summary;
            std::shared_ptr<const domain::world::World> world;
            std::vector<StudioRuntimeView> studios;
            std::shared_ptr<const std::vector<persistence::benchmark::FinancialRecord>> financial_records;
            std::shared_ptr<const std::vector<domain::exhibition::Screening>> booking_screenings;
            std::shared_ptr<const std::vector<BoxOfficeMovieRankView>> box_office_movies;
            std::vector<BoxOfficeMovieRankView> top_movies;
            std::string sqlite_db_path;
        };

        struct CachedSortOrder
        {
            std::uint64_t generation = 0ULL;
            std::uint64_t state_revision = 0ULL;
            EntityTableKind table_kind = EntityTableKind::Studios;
            SortColumn sort_col = SortColumn::Id;
            bool sort_ascending = true;
            std::int64_t filter_min = 0LL;
            std::int64_t filter_parent_id = 0LL;
            std::string filter_text;
            std::vector<std::uint32_t> indices;
        };

        void worker_loop();
        void push_completed_result_locked(JobResult&& res);
        JobResult execute_command(const QueuedCommand& cmd);
        void rebuild_and_publish_snapshot(double* out_snapshot_ms);
        bool is_job_cancelled(std::uint64_t job_id) const noexcept;
        void clear_all_worker_state() noexcept;

        TablePageResult query_native_snapshot(
            const std::shared_ptr<const ImmutableDatasetSnapshot>& snap,
            const TableQuerySpec& spec
        ) const;

        TablePageResult query_sqlite_database(
            const std::shared_ptr<const ImmutableDatasetSnapshot>& snap,
            const TableQuerySpec& spec
        ) const;

        const std::size_t max_pending_commands_;
        const std::size_t max_completed_results_;

        mutable std::mutex mutex_;
        std::condition_variable cv_;
        std::deque<QueuedCommand> pending_queue_;
        std::deque<JobResult> completed_queue_;
        std::unordered_set<std::uint64_t> active_or_recent_command_ids_;
        std::deque<std::uint64_t> recent_command_fifo_;

        std::uint64_t next_job_id_ = 1ULL;
        std::uint64_t authoritative_generation_ = 0ULL;
        std::uint64_t authoritative_revision_ = 0ULL;
        std::uint64_t active_job_id_ = 0ULL;
        std::uint64_t dropped_completed_count_ = 0ULL;
        std::uint64_t last_dropped_job_id_ = 0ULL;
        bool paused_ = false;
        bool shutting_down_ = false;

        std::atomic<std::uint64_t> cancelled_job_id_{0ULL};
        std::atomic<std::uint64_t> cancel_all_before_job_id_{0ULL};
        std::atomic<bool> stop_requested_{false};

        mutable std::mutex path_mutex_;
        std::filesystem::path benchmark_db_dir_;

        mutable std::mutex snapshot_mutex_;
        std::shared_ptr<const ImmutableDatasetSnapshot> published_snapshot_;
        mutable std::mutex sort_cache_mutex_;
        mutable CachedSortOrder sort_cache_;

        // Worker-thread exclusively owned mutable state:
        std::shared_ptr<const domain::world::World> worker_world_;
        WorldPreset worker_preset_ = WorldPreset::MVP;
        std::uint32_t worker_seed_ = 2026U;
        std::uint64_t worker_world_fp_ = 0ULL;
        std::unique_ptr<simulation::SimulationEngine> worker_sim_;
        std::vector<SimPerfPoint> worker_sim_perf_;
        bool worker_sim_sustained_ = false;
        std::unique_ptr<booking::BookingEngine> worker_booking_;
        std::shared_ptr<const std::vector<domain::exhibition::Screening>> worker_booking_screenings_snap_;
        std::uint32_t worker_booking_horizon_days_ = 1U;
        std::uint32_t worker_booking_reqs_ = 0U;
        std::uint64_t worker_booking_fp_ = 0ULL;
        std::unique_ptr<box_office::BoxOfficeEngine> worker_box_office_;
        std::shared_ptr<const std::vector<BoxOfficeMovieRankView>> worker_bo_movies_snap_;
        std::vector<BoxOfficeMovieRankView> worker_top_movies_;
        std::uint64_t worker_box_office_fp_ = 0ULL;
        std::shared_ptr<const std::vector<persistence::benchmark::FinancialRecord>> worker_fin_records_;
        std::string worker_sqlite_db_path_;
        std::uint64_t worker_sqlite_gen_ = 0ULL;
        std::uint64_t worker_sqlite_rev_ = 0ULL;
        std::uint64_t worker_sqlite_sim_day_ = 0ULL;
        std::uint64_t worker_sqlite_rows_ = 0ULL;
        std::int64_t worker_sqlite_sum_ = 0LL;
        bool worker_sqlite_indexed_ = false;
        bool worker_sqlite_wal_ = true;

        std::thread worker_thread_;
    };
}

#endif
