#include "greenlight_engine.h"
#include "../core/profiling/memory_profiler.h"
#include "sqlite3.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace godot;

namespace
{
    namespace dash = greenlight::application::dashboard;

    double ms_elapsed(
        std::chrono::steady_clock::time_point t0,
        std::chrono::steady_clock::time_point t1
    ) noexcept
    {
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    String to_hex_str(std::uint64_t value)
    {
        std::ostringstream oss;
        oss << "0x" << std::hex << std::setfill('0') << std::setw(16) << value;
        return String::utf8(oss.str().c_str());
    }

    std::string to_std_string(const String &s)
    {
        const CharString utf8 = s.utf8();
        return utf8.get_data() ? std::string(utf8.get_data()) : std::string();
    }

    Dictionary pack_submission(const dash::CommandSubmission &sub)
    {
        Dictionary d;
        d["accepted"] = sub.accepted;
        d["reject_reason"] = dash::reject_reason_name(sub.reject_reason);
        d["reject_code"] = static_cast<int64_t>(sub.reject_reason);
        d["job_id"] = static_cast<int64_t>(sub.job_id);
        d["dataset_generation"] = static_cast<int64_t>(sub.dataset_generation);
        d["pending_depth"] = static_cast<int64_t>(sub.pending_depth);
        d["message"] = String::utf8(sub.message.c_str());
        return d;
    }

    Dictionary pack_table_page(const dash::TablePageResult &page)
    {
        const auto p0 = std::chrono::steady_clock::now();
        Dictionary d;
        d["ok"] = page.ok;
        d["is_stale"] = page.is_stale;
        d["used_sqlite"] = page.used_sqlite;
        d["is_static_benchmark_fixture"] = page.is_static_benchmark_fixture;
        d["error"] = String::utf8(page.error.c_str());
        d["table_kind"] = static_cast<int64_t>(page.table_kind);
        d["dataset_generation"] = static_cast<int64_t>(page.dataset_generation);
        d["state_revision"] = static_cast<int64_t>(page.state_revision);
        d["query_token"] = static_cast<int64_t>(page.query_token);
        d["total_matching"] = static_cast<int64_t>(page.total_matching);
        d["offset"] = page.offset;
        d["page_size"] = static_cast<int64_t>(page.page_size);
        d["row_count"] = static_cast<int64_t>(page.row_count);
        d["backend_query_ms"] = page.backend_query_ms;

        const int64_t n = static_cast<int64_t>(page.col_ids.size());
        PackedInt64Array ids;
        PackedInt64Array col_a;
        PackedInt64Array col_b;
        PackedInt64Array col_c;
        PackedInt64Array col_d;
        PackedStringArray labels;

        ids.resize(n);
        col_a.resize(n);
        col_b.resize(n);
        col_c.resize(n);
        col_d.resize(n);
        labels.resize(n);

        if (n > 0)
        {
            int64_t *p_ids = ids.ptrw();
            int64_t *p_a = col_a.ptrw();
            int64_t *p_b = col_b.ptrw();
            int64_t *p_c = col_c.ptrw();
            int64_t *p_d = col_d.ptrw();
            for (int64_t i = 0; i < n; ++i)
            {
                const std::size_t idx = static_cast<std::size_t>(i);
                p_ids[i] = page.col_ids[idx];
                p_a[i] = page.col_a[idx];
                p_b[i] = page.col_b[idx];
                p_c[i] = page.col_c[idx];
                p_d[i] = page.col_d[idx];
                labels.set(i, String::utf8(page.col_labels[idx].c_str()));
            }
        }

        d["col_ids"] = ids;
        d["col_a"] = col_a;
        d["col_b"] = col_b;
        d["col_c"] = col_c;
        d["col_d"] = col_d;
        d["col_labels"] = labels;
        d["bridge_pack_ms"] = ms_elapsed(p0, std::chrono::steady_clock::now());
        return d;
    }

    Dictionary pack_chart_series(const std::vector<dash::ChartPoint2D> &pts)
    {
        const int64_t n = static_cast<int64_t>(pts.size());
        PackedInt64Array xs;
        PackedInt64Array ys1;
        PackedInt64Array ys2;
        xs.resize(n);
        ys1.resize(n);
        ys2.resize(n);
        if (n > 0)
        {
            int64_t *px = xs.ptrw();
            int64_t *py1 = ys1.ptrw();
            int64_t *py2 = ys2.ptrw();
            for (int64_t i = 0; i < n; ++i)
            {
                const std::size_t idx = static_cast<std::size_t>(i);
                px[i] = pts[idx].x;
                py1[i] = pts[idx].y_primary;
                py2[i] = pts[idx].y_secondary;
            }
        }
        Dictionary out;
        out["x"] = xs;
        out["y1"] = ys1;
        out["y2"] = ys2;
        return out;
    }

    Dictionary pack_summary(const dash::DashboardSummarySnapshot &s)
    {
        const auto p0 = std::chrono::steady_clock::now();
        Dictionary d;
        d["dataset_generation"] = static_cast<int64_t>(s.dataset_generation);
        d["state_revision"] = static_cast<int64_t>(s.state_revision);
        d["world_preset"] = static_cast<int64_t>(s.world_preset);
        d["seed"] = static_cast<int64_t>(s.seed);
        d["has_world"] = s.has_world;

        d["market_count"] = static_cast<int64_t>(s.market_count);
        d["studio_count"] = static_cast<int64_t>(s.studio_count);
        d["actor_count"] = static_cast<int64_t>(s.actor_count);
        d["director_count"] = static_cast<int64_t>(s.director_count);
        d["movie_count"] = static_cast<int64_t>(s.movie_count);
        d["screen_count"] = static_cast<int64_t>(s.screen_count);
        d["world_fingerprint_hex"] = to_hex_str(s.world_fingerprint);
        d["world_raw_bytes"] = static_cast<int64_t>(s.world_raw_bytes);
        d["world_alloc_bytes"] = static_cast<int64_t>(s.world_alloc_bytes);

        d["has_simulation"] = s.has_simulation;
        d["sustained_mode"] = s.sustained_mode;
        d["sim_day"] = static_cast<int64_t>(s.sim_day);
        d["sim_fingerprint_hex"] = to_hex_str(s.sim_fingerprint);
        d["active_productions"] = static_cast<int64_t>(s.active_productions);
        d["completed_productions"] = static_cast<int64_t>(s.completed_productions);
        d["studio_decisions_processed"] = static_cast<int64_t>(s.studio_decisions_processed);
        d["total_expenses_recorded"] = s.total_expenses_recorded;
        d["total_studio_cash"] = s.total_studio_cash;
        d["free_actors"] = static_cast<int64_t>(s.free_actors);
        d["free_directors"] = static_cast<int64_t>(s.free_directors);
        d["sim_estimated_bytes"] = static_cast<int64_t>(s.sim_estimated_bytes);

        PackedStringArray event_lines;
        event_lines.resize(static_cast<int64_t>(s.recent_events.size()));
        for (std::size_t i = 0U; i < s.recent_events.size(); ++i)
        {
            const auto &ev = s.recent_events[i];
            std::ostringstream oss;
            oss << "Day " << ev.day << " | Studio #" << ev.studio_id
                << " | Prod #" << ev.production_id << " | kind=" << static_cast<int>(ev.kind)
                << " | amt=" << ev.amount;
            event_lines.set(static_cast<int64_t>(i), String::utf8(oss.str().c_str()));
        }
        d["recent_events"] = event_lines;

        d["has_booking"] = s.has_booking;
        d["booking_fingerprint_hex"] = to_hex_str(s.booking_fingerprint);
        d["screening_count"] = static_cast<int64_t>(s.screening_count);
        d["booking_attempts"] = static_cast<int64_t>(s.booking_attempts);
        d["accepted_bookings"] = static_cast<int64_t>(s.accepted_bookings);
        d["rejected_bookings"] = static_cast<int64_t>(s.rejected_bookings);
        d["booked_tickets"] = static_cast<int64_t>(s.booked_tickets);
        d["booking_capacity"] = static_cast<int64_t>(s.booking_capacity);
        d["advance_gross_booked_minor"] = s.advance_gross_booked_minor;
        d["booking_occupancy_ratio"] = s.booking_occupancy_ratio;

        d["has_box_office"] = s.has_box_office;
        d["box_office_fingerprint_hex"] = to_hex_str(s.box_office_fingerprint);
        d["settled_screenings"] = static_cast<int64_t>(s.settled_screenings);
        d["box_office_tickets"] = static_cast<int64_t>(s.box_office_tickets);
        d["box_office_capacity"] = static_cast<int64_t>(s.box_office_capacity);
        d["recognized_box_office_gross_minor"] = s.recognized_box_office_gross_minor;
        d["box_office_occupancy_ratio"] = s.box_office_occupancy_ratio;
        d["box_office_currency"] = String::utf8(s.box_office_currency.c_str());

        d["has_sqlite"] = s.has_sqlite;
        d["sqlite_is_static_benchmark_fixture"] = s.sqlite_is_static_benchmark_fixture;
        d["sqlite_snapshot_generation"] = static_cast<int64_t>(s.sqlite_snapshot_generation);
        d["sqlite_snapshot_revision"] = static_cast<int64_t>(s.sqlite_snapshot_revision);
        d["sqlite_snapshot_sim_day"] = static_cast<int64_t>(s.sqlite_snapshot_sim_day);
        d["sqlite_db_path"] = String::utf8(s.sqlite_db_path.c_str());
        d["sqlite_financial_rows"] = static_cast<int64_t>(s.sqlite_financial_rows);
        d["sqlite_financial_sum_minor"] = s.sqlite_financial_sum_minor;
        d["sqlite_indexes_enabled"] = s.sqlite_indexes_enabled;
        d["sqlite_wal_mode"] = s.sqlite_wal_mode;
        d["sqlite_db_bytes"] = static_cast<int64_t>(s.sqlite_db_bytes);
        d["sqlite_wal_bytes"] = static_cast<int64_t>(s.sqlite_wal_bytes);
        d["sqlite_journal_mode"] = String::utf8(s.sqlite_journal_mode.c_str());
        d["sqlite_synchronous"] = s.sqlite_synchronous;

        d["hourly_booking_series"] = pack_chart_series(s.hourly_booking_series);
        d["daily_booking_series"] = pack_chart_series(s.daily_booking_series);
        d["daily_box_office_series"] = pack_chart_series(s.daily_box_office_series);
        d["studio_cash_histogram"] = pack_chart_series(s.studio_cash_histogram);

        const int64_t top_n = static_cast<int64_t>(s.top_movies.size());
        PackedInt64Array top_ids;
        PackedInt64Array top_gross;
        PackedInt64Array top_tickets;
        top_ids.resize(top_n);
        top_gross.resize(top_n);
        top_tickets.resize(top_n);
        if (top_n > 0)
        {
            int64_t *pi = top_ids.ptrw();
            int64_t *pg = top_gross.ptrw();
            int64_t *pt = top_tickets.ptrw();
            for (int64_t i = 0; i < top_n; ++i)
            {
                const auto &tm = s.top_movies[static_cast<std::size_t>(i)];
                pi[i] = tm.movie_id;
                pg[i] = tm.recognized_gross_minor;
                pt[i] = static_cast<int64_t>(tm.tickets_sold);
            }
        }
        Dictionary top_dict;
        top_dict["movie_ids"] = top_ids;
        top_dict["gross"] = top_gross;
        top_dict["tickets"] = top_tickets;
        d["top_movies"] = top_dict;

        const int64_t perf_n = static_cast<int64_t>(s.sim_perf_history.size());
        PackedInt64Array perf_days;
        PackedFloat64Array perf_ms;
        perf_days.resize(perf_n);
        perf_ms.resize(perf_n);
        if (perf_n > 0)
        {
            int64_t *pd = perf_days.ptrw();
            double *pm = perf_ms.ptrw();
            for (int64_t i = 0; i < perf_n; ++i)
            {
                const auto &pt = s.sim_perf_history[static_cast<std::size_t>(i)];
                pd[i] = static_cast<int64_t>(pt.day);
                pm[i] = pt.step_ms;
            }
        }
        Dictionary perf_dict;
        perf_dict["days"] = perf_days;
        perf_dict["step_ms"] = perf_ms;
        d["sim_perf_history"] = perf_dict;

        d["native_rss_bytes"] = static_cast<int64_t>(s.native_rss_bytes);
        d["native_peak_rss_bytes"] = static_cast<int64_t>(s.native_peak_rss_bytes);
        d["native_private_bytes"] = static_cast<int64_t>(s.native_private_bytes);
        d["bridge_pack_ms"] = ms_elapsed(p0, std::chrono::steady_clock::now());
        return d;
    }

    dash::TableQuerySpec make_query_spec(
        int table_kind,
        int sort_col,
        bool ascending,
        int64_t offset,
        int32_t page_size,
        int64_t filter_min,
        int64_t filter_parent_id,
        const String &filter_text,
        int64_t query_token,
        bool prefer_sqlite,
        int64_t expected_generation
    )
    {
        dash::TableQuerySpec spec;
        spec.table_kind = static_cast<dash::EntityTableKind>(std::clamp(table_kind, 0, 8));
        spec.sort_col = static_cast<dash::SortColumn>(std::clamp(sort_col, 0, 4));
        spec.sort_ascending = ascending;
        spec.offset = offset;
        spec.page_size = page_size;
        spec.filter_min_value = filter_min;
        spec.filter_parent_id = filter_parent_id;
        spec.filter_text = to_std_string(filter_text);
        spec.query_token = static_cast<std::uint64_t>(query_token);
        spec.prefer_sqlite_path = prefer_sqlite;
        spec.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
        return spec;
    }
}

GreenlightEngine::GreenlightEngine()
    : runtime_(std::make_unique<dash::DashboardRuntime>())
{
}

GreenlightEngine::~GreenlightEngine()
{
    if (runtime_)
    {
        runtime_->shutdown();
        runtime_.reset();
    }
}

void GreenlightEngine::_bind_methods()
{
    ClassDB::bind_method(D_METHOD("get_engine_status"), &GreenlightEngine::get_engine_status);
    ClassDB::bind_method(D_METHOD("get_engine_version"), &GreenlightEngine::get_engine_version);
    ClassDB::bind_method(
        D_METHOD("calculate_box_office", "tickets", "ticket_price"),
        &GreenlightEngine::calculate_box_office);
    ClassDB::bind_method(D_METHOD("test_database", "database_path"), &GreenlightEngine::test_database);
    ClassDB::bind_method(
        D_METHOD("test_transactions", "database_path"),
        &GreenlightEngine::test_transactions);

    ClassDB::bind_method(
        D_METHOD("set_benchmark_db_dir", "dir_path"),
        &GreenlightEngine::set_benchmark_db_dir);
    ClassDB::bind_method(D_METHOD("get_benchmark_db_dir"), &GreenlightEngine::get_benchmark_db_dir);
    ClassDB::bind_method(D_METHOD("on_app_paused"), &GreenlightEngine::on_app_paused);
    ClassDB::bind_method(D_METHOD("on_app_resumed"), &GreenlightEngine::on_app_resumed);
    ClassDB::bind_method(D_METHOD("shutdown"), &GreenlightEngine::shutdown);

    ClassDB::bind_method(
        D_METHOD("submit_create_world", "preset", "seed", "client_cmd_id"),
        &GreenlightEngine::submit_create_world, DEFVAL(2026), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_destroy_world", "client_cmd_id"),
        &GreenlightEngine::submit_destroy_world, DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_advance_simulation", "days", "sustained_mode", "expected_generation", "client_cmd_id"),
        &GreenlightEngine::submit_advance_simulation, DEFVAL(false), DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_booking_workload", "target_requests", "horizon_days", "compact_mode", "expected_generation", "client_cmd_id"),
        &GreenlightEngine::submit_booking_workload, DEFVAL(1), DEFVAL(true), DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_box_office_settlement", "horizon_days", "expected_generation", "client_cmd_id"),
        &GreenlightEngine::submit_box_office_settlement, DEFVAL(1), DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_populate_sqlite", "financial_count", "indexed", "wal_mode", "expected_generation", "client_cmd_id"),
        &GreenlightEngine::submit_populate_sqlite, DEFVAL(true), DEFVAL(true), DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_concurrent_write_burst", "batches", "batch_size", "sleep_ms", "expected_generation", "client_cmd_id"),
        &GreenlightEngine::submit_concurrent_write_burst, DEFVAL(0), DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("submit_async_table_query", "table_kind", "sort_col", "ascending", "offset", "page_size",
                 "filter_min", "filter_parent_id", "filter_text", "query_token", "prefer_sqlite",
                 "expected_generation", "client_cmd_id"),
        &GreenlightEngine::submit_async_table_query,
        DEFVAL(false), DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));

    ClassDB::bind_method(D_METHOD("cancel_job", "job_id"), &GreenlightEngine::cancel_job);
    ClassDB::bind_method(D_METHOD("cancel_all_jobs"), &GreenlightEngine::cancel_all_jobs);
    ClassDB::bind_method(
        D_METHOD("poll_completed_jobs", "max_count"),
        &GreenlightEngine::poll_completed_jobs, DEFVAL(16));

    ClassDB::bind_method(D_METHOD("get_summary_snapshot"), &GreenlightEngine::get_summary_snapshot);
    ClassDB::bind_method(D_METHOD("get_queue_stats"), &GreenlightEngine::get_queue_stats);
    ClassDB::bind_method(D_METHOD("get_native_memory_stats"), &GreenlightEngine::get_native_memory_stats);
    ClassDB::bind_method(
        D_METHOD("verify_reference_fingerprints"),
        &GreenlightEngine::verify_reference_fingerprints);

    ClassDB::bind_method(
        D_METHOD("query_table_page", "table_kind", "sort_col", "ascending", "offset", "page_size",
                 "filter_min", "filter_parent_id", "filter_text", "query_token", "prefer_sqlite",
                 "expected_generation"),
        &GreenlightEngine::query_table_page,
        DEFVAL(int64_t(0)), DEFVAL(int64_t(0)), DEFVAL(String()), DEFVAL(int64_t(0)),
        DEFVAL(false), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("should_route_query_async", "table_kind", "sort_col", "ascending", "offset", "page_size",
                 "filter_min", "filter_parent_id", "filter_text", "prefer_sqlite"),
        &GreenlightEngine::should_route_query_async,
        DEFVAL(int64_t(0)), DEFVAL(int64_t(0)), DEFVAL(String()), DEFVAL(false));
    ClassDB::bind_method(
        D_METHOD("verify_table_parity", "table_kind", "sort_col", "ascending", "offset", "page_size",
                 "filter_min", "filter_parent_id"),
        &GreenlightEngine::verify_table_parity, DEFVAL(int64_t(0)), DEFVAL(int64_t(0)));
    ClassDB::bind_method(
        D_METHOD("run_sqlite_concurrent_read_probe", "table_kind", "offset", "page_size", "iterations"),
        &GreenlightEngine::run_sqlite_concurrent_read_probe);
}

void GreenlightEngine::set_benchmark_db_dir(const String &dir_path)
{
    if (runtime_)
    {
        runtime_->set_benchmark_db_directory(to_std_string(dir_path));
    }
}

String GreenlightEngine::get_benchmark_db_dir() const
{
    return runtime_ ? String::utf8(runtime_->benchmark_db_directory().string().c_str()) : String();
}

void GreenlightEngine::on_app_paused()
{
    if (runtime_) runtime_->on_app_paused();
}

void GreenlightEngine::on_app_resumed()
{
    if (runtime_) runtime_->on_app_resumed();
}

void GreenlightEngine::shutdown()
{
    if (runtime_) runtime_->shutdown();
}

Dictionary GreenlightEngine::submit_create_world(int preset, int seed, int64_t client_cmd_id)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::CreateWorld;
    req.world_preset = static_cast<dash::WorldPreset>(std::clamp(preset, 0, 2));
    req.seed = static_cast<std::uint32_t>(std::max(0, seed));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_destroy_world(int64_t client_cmd_id)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::DestroyWorld;
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_advance_simulation(
    int64_t days,
    bool sustained_mode,
    int64_t expected_generation,
    int64_t client_cmd_id
)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::AdvanceSimulation;
    req.sim_days = static_cast<std::uint64_t>(std::max<int64_t>(0, days));
    req.sustained_mode = sustained_mode;
    req.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_booking_workload(
    int32_t target_requests,
    int32_t horizon_days,
    bool compact_mode,
    int64_t expected_generation,
    int64_t client_cmd_id
)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::RunBookingWorkload;
    req.booking_requests = static_cast<std::uint32_t>(std::max<int32_t>(1, target_requests));
    req.horizon_days = static_cast<std::uint32_t>(std::max<int32_t>(1, horizon_days));
    req.compact_mode = compact_mode;
    req.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_box_office_settlement(
    int32_t horizon_days,
    int64_t expected_generation,
    int64_t client_cmd_id
)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::RunBoxOfficeSettlement;
    req.horizon_days = static_cast<std::uint32_t>(std::max<int32_t>(1, horizon_days));
    req.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_populate_sqlite(
    int32_t financial_count,
    bool indexed,
    bool wal_mode,
    int64_t expected_generation,
    int64_t client_cmd_id
)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::PopulateSqliteBenchmark;
    req.sqlite_financial_count = static_cast<std::uint32_t>(std::max<int32_t>(0, financial_count));
    req.sqlite_indexed = indexed;
    req.sqlite_wal_mode = wal_mode;
    req.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_concurrent_write_burst(
    int32_t batches,
    int32_t batch_size,
    int32_t sleep_ms,
    int64_t expected_generation,
    int64_t client_cmd_id
)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::RunConcurrentWriteBurst;
    req.concurrent_batches = static_cast<std::uint32_t>(std::max<int32_t>(1, batches));
    req.concurrent_batch_size = static_cast<std::uint32_t>(std::max<int32_t>(1, batch_size));
    req.concurrent_sleep_ms = static_cast<std::uint32_t>(std::max<int32_t>(0, sleep_ms));
    req.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    return pack_submission(runtime_->submit_command(req));
}

Dictionary GreenlightEngine::submit_async_table_query(
    int table_kind,
    int sort_col,
    bool ascending,
    int64_t offset,
    int32_t page_size,
    int64_t filter_min,
    int64_t filter_parent_id,
    const String &filter_text,
    int64_t query_token,
    bool prefer_sqlite,
    int64_t expected_generation,
    int64_t client_cmd_id
)
{
    dash::CommandRequest req;
    req.type = dash::CommandType::AsyncTableQuery;
    req.expected_generation = static_cast<std::uint64_t>(std::max<int64_t>(0, expected_generation));
    req.client_command_id = static_cast<std::uint64_t>(std::max<int64_t>(0, client_cmd_id));
    req.query_spec = make_query_spec(
        table_kind, sort_col, ascending, offset, page_size,
        filter_min, filter_parent_id, filter_text, query_token, prefer_sqlite,
        expected_generation);
    return pack_submission(runtime_->submit_command(req));
}

bool GreenlightEngine::cancel_job(int64_t job_id)
{
    return runtime_ && job_id > 0 && runtime_->cancel_job(static_cast<std::uint64_t>(job_id));
}

int64_t GreenlightEngine::cancel_all_jobs()
{
    return runtime_ ? static_cast<int64_t>(runtime_->cancel_all_jobs()) : 0;
}

Array GreenlightEngine::poll_completed_jobs(int32_t max_count)
{
    Array out;
    if (!runtime_) return out;
    const auto jobs = runtime_->poll_completed_jobs(
        static_cast<std::size_t>(std::max<int32_t>(1, max_count)));
    for (const auto &job : jobs)
    {
        const auto b0 = std::chrono::steady_clock::now();
        Dictionary d;
        d["job_id"] = static_cast<int64_t>(job.job_id);
        d["client_command_id"] = static_cast<int64_t>(job.client_command_id);
        d["command_type"] = static_cast<int64_t>(job.command_type);
        d["dataset_generation"] = static_cast<int64_t>(job.dataset_generation);
        d["query_token"] = static_cast<int64_t>(job.query_token);
        d["status"] = dash::job_status_name(job.status);
        d["status_code"] = static_cast<int64_t>(job.status);
        d["state_partially_committed"] = job.state_partially_committed;
        d["cancellation_policy"] = String::utf8(job.cancellation_policy.c_str());
        d["error"] = String::utf8(job.error.c_str());
        d["queue_wait_ms"] = job.queue_wait_ms;
        d["native_compute_ms"] = job.native_compute_ms;
        d["sqlite_io_ms"] = job.sqlite_io_ms;
        d["snapshot_ms"] = job.snapshot_ms;
        d["total_ms"] = job.total_ms;
        d["output_fingerprint_hex"] = to_hex_str(job.output_fingerprint);
        d["concurrent_busy_count"] = static_cast<int64_t>(job.concurrent_busy_count);
        d["concurrent_retry_count"] = static_cast<int64_t>(job.concurrent_retry_count);
        d["has_table_page"] = job.has_table_page;
        if (job.has_table_page)
        {
            d["table_page"] = pack_table_page(job.table_page);
        }
        d["summary"] = pack_summary(job.summary);
        d["bridge_transfer_ms"] = ms_elapsed(b0, std::chrono::steady_clock::now());
        out.push_back(d);
    }
    return out;
}

Dictionary GreenlightEngine::get_summary_snapshot() const
{
    return runtime_ ? pack_summary(runtime_->get_summary_snapshot()) : Dictionary();
}

Dictionary GreenlightEngine::get_queue_stats() const
{
    Dictionary d;
    if (!runtime_) return d;
    const auto st = runtime_->get_queue_stats();
    d["pending_count"] = static_cast<int64_t>(st.pending_count);
    d["completed_count"] = static_cast<int64_t>(st.completed_count);
    d["current_generation"] = static_cast<int64_t>(st.current_generation);
    d["current_revision"] = static_cast<int64_t>(st.current_revision);
    d["active_job_id"] = static_cast<int64_t>(st.active_job_id);
    d["dropped_completed_count"] = static_cast<int64_t>(st.dropped_completed_count);
    d["last_dropped_job_id"] = static_cast<int64_t>(st.last_dropped_job_id);
    d["command_dedup_capacity"] = static_cast<int64_t>(st.command_dedup_capacity);
    d["command_dedup_is_bounded_window"] = st.command_dedup_is_bounded_window;
    d["worker_busy"] = st.worker_busy;
    d["paused"] = st.paused;
    d["shutting_down"] = st.shutting_down;
    return d;
}

Dictionary GreenlightEngine::get_native_memory_stats() const
{
    const auto m = greenlight::core::profiling::capture_process_memory();
    Dictionary d;
    d["rss_bytes"] = static_cast<int64_t>(m.current_rss_bytes);
    d["peak_rss_bytes"] = static_cast<int64_t>(m.peak_rss_bytes);
    d["private_bytes"] = static_cast<int64_t>(m.private_bytes);
    d["rss_mib"] = greenlight::core::profiling::bytes_to_mib(m.current_rss_bytes);
    d["peak_rss_mib"] = greenlight::core::profiling::bytes_to_mib(m.peak_rss_bytes);
    d["private_mib"] = greenlight::core::profiling::bytes_to_mib(m.private_bytes);
    return d;
}

Dictionary GreenlightEngine::verify_reference_fingerprints() const
{
    Dictionary d;
    if (!runtime_) return d;
    const auto chk = runtime_->verify_reference_fingerprints();
    d["has_world"] = chk.has_world;
    d["world_match"] = chk.world_match;
    d["actual_world_fp"] = to_hex_str(chk.actual_world_fp);
    d["expected_world_fp"] = to_hex_str(chk.expected_world_fp);
    d["has_sim"] = chk.has_sim;
    d["sim_match"] = chk.sim_match;
    d["actual_sim_fp"] = to_hex_str(chk.actual_sim_fp);
    d["expected_sim_fp"] = to_hex_str(chk.expected_sim_fp);
    d["has_booking"] = chk.has_booking;
    d["booking_match"] = chk.booking_match;
    d["actual_booking_fp"] = to_hex_str(chk.actual_booking_fp);
    d["has_box_office"] = chk.has_box_office;
    d["box_office_match"] = chk.box_office_match;
    d["actual_box_office_fp"] = to_hex_str(chk.actual_box_office_fp);
    d["expected_box_office_fp"] = to_hex_str(chk.expected_box_office_fp);
    return d;
}

Dictionary GreenlightEngine::query_table_page(
    int table_kind,
    int sort_col,
    bool ascending,
    int64_t offset,
    int32_t page_size,
    int64_t filter_min,
    int64_t filter_parent_id,
    const String &filter_text,
    int64_t query_token,
    bool prefer_sqlite,
    int64_t expected_generation
) const
{
    if (!runtime_) return Dictionary();
    const auto spec = make_query_spec(
        table_kind, sort_col, ascending, offset, page_size,
        filter_min, filter_parent_id, filter_text, query_token, prefer_sqlite,
        expected_generation);
    return pack_table_page(runtime_->query_table_page(spec));
}

bool GreenlightEngine::should_route_query_async(
    int table_kind,
    int sort_col,
    bool ascending,
    int64_t offset,
    int32_t page_size,
    int64_t filter_min,
    int64_t filter_parent_id,
    const String &filter_text,
    bool prefer_sqlite
) const
{
    if (!runtime_) return false;
    const auto spec = make_query_spec(
        table_kind, sort_col, ascending, offset, page_size,
        filter_min, filter_parent_id, filter_text, 0, prefer_sqlite, 0);
    return runtime_->should_route_query_async(spec);
}

Dictionary GreenlightEngine::verify_table_parity(
    int table_kind,
    int sort_col,
    bool ascending,
    int64_t offset,
    int32_t page_size,
    int64_t filter_min,
    int64_t filter_parent_id
) const
{
    Dictionary d;
    if (!runtime_) return d;
    const auto spec = make_query_spec(
        table_kind, sort_col, ascending, offset, page_size,
        filter_min, filter_parent_id, String(), 0, false, 0);
    const auto rep = runtime_->verify_native_sqlite_parity(spec);
    d["ok"] = rep.ok;
    d["exact_match"] = rep.exact_match;
    d["error"] = String::utf8(rep.error.c_str());
    d["native_ms"] = rep.native_page.backend_query_ms;
    d["sqlite_ms"] = rep.sqlite_page.backend_query_ms;
    d["total_matching"] = static_cast<int64_t>(rep.native_page.total_matching);
    return d;
}

Dictionary GreenlightEngine::run_sqlite_concurrent_read_probe(
    int table_kind,
    int64_t offset,
    int32_t page_size,
    int32_t iterations
) const
{
    Dictionary d;
    if (!runtime_) return d;
    const int32_t count = std::max<int32_t>(1, iterations);
    std::vector<double> lat;
    lat.reserve(static_cast<std::size_t>(count));
    int32_t ok_cnt = 0;
    int32_t fail_cnt = 0;
    int64_t prev_total = -1;
    bool monotonic = true;

    for (int32_t i = 0; i < count; ++i)
    {
        const auto spec = make_query_spec(
            table_kind, 0, true, offset, page_size, 0, 0, String(), i + 1, true, 0);
        const auto t0 = std::chrono::steady_clock::now();
        const auto page = runtime_->query_table_page(spec);
        const double ms = ms_elapsed(t0, std::chrono::steady_clock::now());
        if (page.ok)
        {
            ++ok_cnt;
            lat.push_back(ms);
            const int64_t cur_tot = static_cast<int64_t>(page.total_matching);
            if (prev_total >= 0 && cur_tot < prev_total)
            {
                monotonic = false;
            }
            prev_total = cur_tot;
        }
        else
        {
            ++fail_cnt;
        }
    }

    double p50 = 0.0;
    double p95 = 0.0;
    double max_ms = 0.0;
    if (!lat.empty())
    {
        std::sort(lat.begin(), lat.end());
        p50 = lat[lat.size() / 2U];
        p95 = lat[std::min<std::size_t>(lat.size() - 1U, static_cast<std::size_t>(0.95 * static_cast<double>(lat.size() - 1U)))];
        max_ms = lat.back();
    }
    d["ok_count"] = ok_cnt;
    d["fail_count"] = fail_cnt;
    d["monotonic"] = monotonic;
    d["median_ms"] = p50;
    d["p95_ms"] = p95;
    d["max_ms"] = max_ms;
    return d;
}

// =========================================================================
// Preserved T0 Foundation Methods
// =========================================================================

String GreenlightEngine::get_engine_status() const
{
    return "Greenlight Native Engine Connected";
}

String GreenlightEngine::get_engine_version() const
{
    return "0.1.0";
}

int64_t GreenlightEngine::calculate_box_office(
    int64_t tickets,
    int64_t ticket_price
) const
{
    if (tickets < 0 || ticket_price < 0)
    {
        return -1;
    }

    if (ticket_price != 0 &&
        tickets > std::numeric_limits<int64_t>::max() / ticket_price)
    {
        return -1;
    }

    return tickets * ticket_price;
}

String GreenlightEngine::test_database(const String &database_path) const
{
    sqlite3 *raw_db = nullptr;

    int result = sqlite3_open(
        database_path.utf8().get_data(),
        &raw_db
    );

    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>
        db(raw_db, sqlite3_close_v2);

    if (result != SQLITE_OK)
    {
        return String("SQLite open failed: ") +
            String::utf8(raw_db ? sqlite3_errmsg(raw_db) : "No database handle");
    }

    const char *sql = R"SQL(
        CREATE TABLE IF NOT EXISTS integration_test (
            id INTEGER PRIMARY KEY,
            studio_name TEXT NOT NULL,
            run_count INTEGER NOT NULL DEFAULT 0
        );

        INSERT INTO integration_test (
            id, studio_name, run_count
        )
        VALUES (1, 'Coastal Pictures', 1)
        ON CONFLICT(id) DO UPDATE SET
            run_count = run_count + 1;
    )SQL";

    result = sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr);
    if (result != SQLITE_OK)
    {
        return String("SQLite write failed: ") + String::utf8(sqlite3_errmsg(db.get()));
    }

    sqlite3_stmt *raw_stmt = nullptr;
    result = sqlite3_prepare_v2(
        db.get(),
        "SELECT studio_name, run_count FROM integration_test WHERE id = 1;",
        -1,
        &raw_stmt,
        nullptr
    );

    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(raw_stmt, sqlite3_finalize);
    if (result != SQLITE_OK)
    {
        return String("SQLite query failed: ") + String::utf8(sqlite3_errmsg(db.get()));
    }

    if (sqlite3_step(stmt.get()) != SQLITE_ROW)
    {
        return "SQLite read failed.";
    }

    const unsigned char *name = sqlite3_column_text(stmt.get(), 0);
    int64_t run_count = sqlite3_column_int64(stmt.get(), 1);

    return String("SQLite Connected Successfully\n") +
        "SQLite Version: " + String::utf8(sqlite3_libversion()) +
        "\nStudio: " + String::utf8(reinterpret_cast<const char *>(name)) +
        "\nDatabase Run Count: " + String::num_int64(run_count);
}

String GreenlightEngine::test_transactions(const String &database_path) const
{
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>
        db(nullptr, sqlite3_close_v2);

    auto open_db = [&]() -> bool
    {
        db.reset();
        sqlite3 *raw_db = nullptr;
        int result = sqlite3_open(database_path.utf8().get_data(), &raw_db);
        db.reset(raw_db);
        return result == SQLITE_OK;
    };

    if (!open_db()) return "FAIL: Cannot open transaction database.";

    auto execute = [&](const char *sql) -> bool
    {
        return sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    };

    auto check_balance = [&](int64_t expected) -> bool
    {
        sqlite3_stmt *raw_stmt = nullptr;
        int result = sqlite3_prepare_v2(
            db.get(),
            "SELECT balance FROM transaction_test WHERE id = 1;",
            -1,
            &raw_stmt,
            nullptr
        );
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(raw_stmt, sqlite3_finalize);
        if (result != SQLITE_OK) return false;
        if (sqlite3_step(stmt.get()) != SQLITE_ROW) return false;
        return sqlite3_column_int64(stmt.get(), 0) == expected;
    };

    if (!execute(R"SQL(
        CREATE TABLE IF NOT EXISTS transaction_test (
            id INTEGER PRIMARY KEY,
            balance INTEGER NOT NULL CHECK(balance >= 0)
        );
        INSERT INTO transaction_test (id, balance) VALUES (1, 1000000)
        ON CONFLICT(id) DO UPDATE SET balance = 1000000;
    )SQL"))
    {
        return "FAIL: Database initialization.";
    }

    if (!execute("BEGIN IMMEDIATE; UPDATE transaction_test SET balance = balance - 200000 WHERE id = 1; COMMIT;"))
    {
        return "FAIL: Transaction commit.";
    }
    if (!open_db() || !check_balance(800000)) return "FAIL: Committed balance not saved.";

    if (!execute("BEGIN IMMEDIATE; UPDATE transaction_test SET balance = balance - 300000 WHERE id = 1;"))
    {
        return "FAIL: Transaction update.";
    }
    if (!check_balance(500000)) return "FAIL: Uncommitted balance incorrect.";
    if (!execute("ROLLBACK;")) return "FAIL: Transaction rollback.";
    if (!open_db() || !check_balance(800000)) return "FAIL: Rollback balance incorrect.";

    return String(
        "PASS: Transaction commit\n"
        "PASS: Transaction rollback\n"
        "PASS: Transaction persistence\n"
        "Final Balance: INR 800000"
    );
}
