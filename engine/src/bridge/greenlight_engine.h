#ifndef GREENLIGHT_ENGINE_H
#define GREENLIGHT_ENGINE_H

#include "../application/dashboard/dashboard_runtime.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_int64_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <memory>

namespace godot
{
    class GreenlightEngine : public RefCounted
    {
        GDCLASS(GreenlightEngine, RefCounted)

    protected:
        static void _bind_methods();

    public:
        GreenlightEngine();
        ~GreenlightEngine() override;

        // T0 preserved diagnostic methods
        String get_engine_status() const;
        String get_engine_version() const;
        int64_t calculate_box_office(int64_t tickets, int64_t ticket_price) const;
        String test_database(const String &database_path) const;
        String test_transactions(const String &database_path) const;

        // T1.8 lifecycle & configuration
        void set_benchmark_db_dir(const String &dir_path);
        String get_benchmark_db_dir() const;
        void on_app_paused();
        void on_app_resumed();
        void shutdown();

        // Bounded asynchronous command submission
        Dictionary submit_create_world(int preset, int seed = 2026, int64_t client_cmd_id = 0);
        Dictionary submit_destroy_world(int64_t client_cmd_id = 0);
        Dictionary submit_advance_simulation(
            int64_t days,
            bool sustained_mode = false,
            int64_t expected_generation = 0,
            int64_t client_cmd_id = 0
        );
        Dictionary submit_booking_workload(
            int32_t target_requests,
            int32_t horizon_days = 1,
            bool compact_mode = true,
            int64_t expected_generation = 0,
            int64_t client_cmd_id = 0
        );
        Dictionary submit_box_office_settlement(
            int32_t horizon_days = 1,
            int64_t expected_generation = 0,
            int64_t client_cmd_id = 0
        );
        Dictionary submit_populate_sqlite(
            int32_t financial_count,
            bool indexed = true,
            bool wal_mode = true,
            int64_t expected_generation = 0,
            int64_t client_cmd_id = 0
        );
        Dictionary submit_concurrent_write_burst(
            int32_t batches,
            int32_t batch_size,
            int32_t sleep_ms = 0,
            int64_t expected_generation = 0,
            int64_t client_cmd_id = 0
        );
        Dictionary submit_async_table_query(
            int table_kind,
            int sort_col,
            bool ascending,
            int64_t offset,
            int32_t page_size,
            int64_t filter_min,
            int64_t filter_parent_id,
            const String &filter_text,
            int64_t query_token,
            bool prefer_sqlite = false,
            int64_t expected_generation = 0,
            int64_t client_cmd_id = 0
        );

        bool cancel_job(int64_t job_id);
        int64_t cancel_all_jobs();
        Array poll_completed_jobs(int32_t max_count = 16);

        // Read-only immutable snapshots & paginated typed table queries
        Dictionary get_summary_snapshot() const;
        Dictionary get_queue_stats() const;
        Dictionary get_native_memory_stats() const;
        Dictionary verify_reference_fingerprints() const;

        Dictionary query_table_page(
            int table_kind,
            int sort_col,
            bool ascending,
            int64_t offset,
            int32_t page_size,
            int64_t filter_min = 0,
            int64_t filter_parent_id = 0,
            const String &filter_text = String(),
            int64_t query_token = 0,
            bool prefer_sqlite = false,
            int64_t expected_generation = 0
        ) const;

        bool should_route_query_async(
            int table_kind,
            int sort_col,
            bool ascending,
            int64_t offset,
            int32_t page_size,
            int64_t filter_min = 0,
            int64_t filter_parent_id = 0,
            const String &filter_text = String(),
            bool prefer_sqlite = false
        ) const;

        Dictionary verify_table_parity(
            int table_kind,
            int sort_col,
            bool ascending,
            int64_t offset,
            int32_t page_size,
            int64_t filter_min = 0,
            int64_t filter_parent_id = 0
        ) const;

        Dictionary run_sqlite_concurrent_read_probe(
            int table_kind,
            int64_t offset,
            int32_t page_size,
            int32_t iterations
        ) const;

    private:
        std::unique_ptr<greenlight::application::dashboard::DashboardRuntime> runtime_;
    };
}

#endif
