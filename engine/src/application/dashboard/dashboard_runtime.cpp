#include "dashboard_runtime.h"

#include "../../core/calendar/simulation_clock.h"
#include "../../core/math/checked_arithmetic.h"
#include "../../core/profiling/memory_profiler.h"
#include "../../persistence/sqlite/sqlite_configuration.h"
#include "../../persistence/sqlite/sqlite_connection.h"
#include "../../persistence/sqlite/sqlite_statement.h"
#include "../../persistence/sqlite/sqlite_transaction.h"
#include "../booking/booking_aggregator.h"
#include "../booking/booking_config.h"
#include "../booking/booking_fingerprint.h"
#include "../booking/booking_fixture.h"
#include "../box_office/box_office_aggregator.h"
#include "../box_office/box_office_config.h"
#include "../box_office/box_office_fingerprint.h"
#include "../box_office/box_office_fixture.h"
#include "../simulation/simulation_config.h"
#include "../simulation/simulation_fingerprint.h"
#include "../simulation/sustained_benchmark_fixture.h"
#include "../world/world_fingerprint.h"
#include "../world/world_generator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numeric>
#include <sstream>

namespace greenlight::application::dashboard
{
    namespace
    {
        double elapsed_ms(
            std::chrono::steady_clock::time_point t0,
            std::chrono::steady_clock::time_point t1
        ) noexcept
        {
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        }

        domain::world::WorldConfig resolve_preset_config(WorldPreset preset) noexcept
        {
            switch (preset)
            {
                case WorldPreset::MVP: return domain::world::WorldConfig::mvp();
                case WorldPreset::Medium: return domain::world::WorldConfig::medium();
                case WorldPreset::Stress: return domain::world::WorldConfig::stress();
                default: return domain::world::WorldConfig::mvp();
            }
        }

        std::uint32_t default_booking_screens(
            WorldPreset preset,
            std::size_t available_screens
        ) noexcept
        {
            std::uint32_t target = 1000U;
            if (preset == WorldPreset::Medium) target = 10000U;
            else if (preset == WorldPreset::Stress) target = 50000U;
            return static_cast<std::uint32_t>(
                std::min<std::size_t>(available_screens, target));
        }

        std::uint64_t expected_world_fp_for_preset(WorldPreset preset, std::uint32_t seed) noexcept
        {
            if (seed != 2026U) return 0ULL;
            switch (preset)
            {
                case WorldPreset::MVP: return 0x2772ee9e8f64428cULL;
                case WorldPreset::Medium: return 0x49cc92420a475b31ULL;
                case WorldPreset::Stress: return 0xb58d88a35fd11af4ULL;
                default: return 0ULL;
            }
        }

        std::uint64_t expected_sim_fp_for_preset(
            WorldPreset preset,
            std::uint32_t seed,
            std::uint64_t day,
            bool sustained
        ) noexcept
        {
            if (seed != 2026U) return 0ULL;
            if (sustained && preset == WorldPreset::Stress)
            {
                if (day == 365ULL) return 0x2c3b7fdba3676cb4ULL;
                if (day == 3650ULL) return 0xa59225eef26e1a30ULL;
                return 0ULL;
            }
            if (sustained) return 0ULL;
            if (preset == WorldPreset::MVP)
            {
                if (day == 1ULL) return 0x36ae1591f3a44310ULL;
                if (day == 30ULL) return 0x99c007b7d117a2c8ULL;
                if (day == 365ULL) return 0x086c6e8f7670dbe6ULL;
                if (day == 3650ULL) return 0xda0734474cf8ad04ULL;
            }
            else if (preset == WorldPreset::Medium)
            {
                if (day == 1ULL) return 0xa520db278d56286cULL;
                if (day == 30ULL) return 0x4ec1b3395b10e763ULL;
                if (day == 365ULL) return 0xf0a70ad8dc38720bULL;
                if (day == 3650ULL) return 0x59b4a61021e512f7ULL;
            }
            else if (preset == WorldPreset::Stress)
            {
                if (day == 1ULL) return 0xdd5d128d26d2cfb1ULL;
                if (day == 30ULL) return 0x79a4ee639c42e54dULL;
                if (day == 365ULL) return 0x1c29ffbfe3d965d1ULL;
                if (day == 3650ULL) return 0xa839d96c56b36867ULL;
            }
            return 0ULL;
        }

        std::uint64_t expected_bo_fp_for_preset(
            WorldPreset preset,
            std::uint32_t seed,
            std::uint32_t requests,
            std::uint32_t horizon_days
        ) noexcept
        {
            if (seed != 2026U) return 0ULL;
            if (horizon_days == 1U)
            {
                if (preset == WorldPreset::MVP && requests == 10000U) return 0xdf3016d4f09b4808ULL;
                if (preset == WorldPreset::Medium && requests == 100000U) return 0x33f54c7558999698ULL;
                if (preset == WorldPreset::Stress && requests == 1000000U) return 0xf5de5e8040d90f6dULL;
            }
            else if (horizon_days == 7U)
            {
                if (preset == WorldPreset::MVP && requests == 100000U) return 0x47c4faccb6fbd68aULL;
                if (preset == WorldPreset::Stress && requests == 1000000U) return 0xee42d3ccc9fb68f0ULL;
            }
            return 0ULL;
        }

        std::string to_lower_copy(const std::string& s)
        {
            std::string out = s;
            for (char& ch : out)
            {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return out;
        }

        bool try_parse_u64_digits(const std::string& text, std::uint64_t& out_id) noexcept
        {
            const char* p = text.data();
            const char* end = p + text.size();
            while (p < end && !std::isdigit(static_cast<unsigned char>(*p)))
            {
                ++p;
            }
            if (p == end) return false;
            for (const char* q = p; q < end; ++q)
            {
                if (!std::isdigit(static_cast<unsigned char>(*q)) && !std::isspace(static_cast<unsigned char>(*q)))
                {
                    return false;
                }
            }
            std::uint64_t val = 0ULL;
            const auto res = std::from_chars(p, end, val);
            if (res.ec != std::errc{}) return false;
            out_id = val;
            return true;
        }

        std::string make_entity_label(const char* prefix, std::uint64_t id)
        {
            return std::string(prefix) + " #" + std::to_string(id);
        }

        bool matches_text_filter(
            const std::string& filter_lower,
            bool has_num,
            std::uint64_t filter_num,
            const char* prefix,
            std::uint64_t id,
            std::int64_t secondary_id = 0LL
        )
        {
            if (filter_lower.empty()) return true;
            if (has_num && (id == filter_num || static_cast<std::uint64_t>(secondary_id) == filter_num))
            {
                return true;
            }
            const std::string label_lower = to_lower_copy(make_entity_label(prefix, id));
            if (label_lower.find(filter_lower) != std::string::npos) return true;
            return std::to_string(id).find(filter_lower) != std::string::npos;
        }

        std::uint64_t query_file_size(const std::filesystem::path& p) noexcept
        {
            std::error_code ec;
            if (!std::filesystem::exists(p, ec) || ec) return 0ULL;
            const auto sz = std::filesystem::file_size(p, ec);
            return ec ? 0ULL : static_cast<std::uint64_t>(sz);
        }

        std::string format_hex(std::uint64_t val)
        {
            std::ostringstream oss;
            oss << "0x" << std::hex << val;
            return oss.str();
        }
    }

    DashboardRuntime::DashboardRuntime(
        std::size_t max_pending_commands,
        std::size_t max_completed_results
    )
        : max_pending_commands_(std::max<std::size_t>(1U, max_pending_commands)),
          max_completed_results_(std::max<std::size_t>(1U, max_completed_results))
    {
        benchmark_db_dir_ = std::filesystem::temp_directory_path() / "greenlight_t18_dashboard";
        auto empty_snap = std::make_shared<ImmutableDatasetSnapshot>();
        const auto mem = core::profiling::capture_process_memory();
        empty_snap->summary.native_rss_bytes = mem.current_rss_bytes;
        empty_snap->summary.native_peak_rss_bytes = mem.peak_rss_bytes;
        empty_snap->summary.native_private_bytes = mem.private_bytes;
        published_snapshot_ = std::move(empty_snap);

        worker_thread_ = std::thread(&DashboardRuntime::worker_loop, this);
    }

    DashboardRuntime::~DashboardRuntime()
    {
        shutdown();
    }

    void DashboardRuntime::set_benchmark_db_directory(const std::filesystem::path& dir_path)
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        benchmark_db_dir_ = dir_path;
    }

    std::filesystem::path DashboardRuntime::benchmark_db_directory() const
    {
        std::lock_guard<std::mutex> lock(path_mutex_);
        return benchmark_db_dir_;
    }

    CommandSubmission DashboardRuntime::submit_command(const CommandRequest& request)
    {
        CommandSubmission sub;

        if (request.type == CommandType::AsyncTableQuery)
        {
            if (request.query_spec.page_size <= 0 || request.query_spec.page_size > 500 ||
                request.query_spec.offset < 0)
            {
                sub.reject_reason = RejectReason::InvalidArguments;
                sub.message = "Invalid pagination parameters (offset >= 0, page_size in 1..500).";
                return sub;
            }
        }
        else if (request.type == CommandType::AdvanceSimulation && request.sim_days == 0ULL)
        {
            sub.reject_reason = RejectReason::InvalidArguments;
            sub.message = "sim_days must be > 0.";
            return sub;
        }
        else if (request.type == CommandType::PopulateSqliteBenchmark &&
                 request.sqlite_financial_count == 0U)
        {
            sub.reject_reason = RejectReason::InvalidArguments;
            sub.message = "sqlite_financial_count must be > 0.";
            return sub;
        }

        std::lock_guard<std::mutex> lock(mutex_);
        if (shutting_down_ || stop_requested_.load(std::memory_order_acquire))
        {
            sub.reject_reason = RejectReason::ShuttingDown;
            sub.message = "DashboardRuntime is shutting down.";
            return sub;
        }

        if (request.client_command_id != 0ULL &&
            active_or_recent_command_ids_.count(request.client_command_id) > 0U)
        {
            sub.reject_reason = RejectReason::DuplicateCommand;
            sub.message = "Duplicate client_command_id rejected.";
            return sub;
        }

        if (pending_queue_.size() >= max_pending_commands_)
        {
            sub.reject_reason = RejectReason::QueueFull;
            sub.pending_depth = pending_queue_.size();
            sub.message = "Command queue at capacity; backpressure engaged.";
            return sub;
        }

        if (request.client_command_id != 0ULL)
        {
            active_or_recent_command_ids_.insert(request.client_command_id);
            recent_command_fifo_.push_back(request.client_command_id);
            while (recent_command_fifo_.size() > 512U)
            {
                active_or_recent_command_ids_.erase(recent_command_fifo_.front());
                recent_command_fifo_.pop_front();
            }
        }

        const std::uint64_t job_id = next_job_id_++;
        std::uint64_t projected_gen = authoritative_generation_;
        if (request.type == CommandType::CreateWorld || request.type == CommandType::DestroyWorld)
        {
            projected_gen = ++authoritative_generation_;
        }

        QueuedCommand qcmd;
        qcmd.job_id = job_id;
        qcmd.submitted_at = std::chrono::steady_clock::now();
        qcmd.request = request;
        if (qcmd.request.expected_generation == 0ULL)
        {
            qcmd.request.expected_generation = projected_gen;
        }

        pending_queue_.push_back(std::move(qcmd));
        sub.accepted = true;
        sub.job_id = job_id;
        sub.dataset_generation = projected_gen;
        sub.pending_depth = pending_queue_.size();
        sub.message = "Accepted";
        cv_.notify_one();
        return sub;
    }

    bool DashboardRuntime::cancel_job(std::uint64_t job_id)
    {
        if (job_id == 0ULL) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = pending_queue_.begin(); it != pending_queue_.end(); ++it)
        {
                if (it->job_id == job_id)
                {
                    JobResult res;
                    res.job_id = it->job_id;
                    res.client_command_id = it->request.client_command_id;
                    res.command_type = it->request.type;
                    res.dataset_generation = it->request.expected_generation;
                    res.query_token = it->request.query_spec.query_token;
                    res.status = JobStatus::Cancelled;
                    res.state_partially_committed = false;
                    res.cancellation_policy = "no_partial_mutation_atomic_swap";
                    res.error = "Cancelled before execution.";
                    res.summary = get_summary_snapshot();
                    pending_queue_.erase(it);
                    push_completed_result_locked(std::move(res));
                    return true;
                }
        }
        if (active_job_id_ == job_id)
        {
            cancelled_job_id_.store(job_id, std::memory_order_release);
            return true;
        }
        return false;
    }

    std::size_t DashboardRuntime::cancel_all_jobs()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::size_t cancelled_pending = pending_queue_.size();
        const std::uint64_t high_water = next_job_id_;
        cancel_all_before_job_id_.store(high_water, std::memory_order_release);
            while (!pending_queue_.empty())
            {
                const auto& item = pending_queue_.front();
                JobResult res;
                res.job_id = item.job_id;
                res.client_command_id = item.request.client_command_id;
                res.command_type = item.request.type;
                res.dataset_generation = item.request.expected_generation;
                res.query_token = item.request.query_spec.query_token;
                res.status = JobStatus::Cancelled;
                res.state_partially_committed = false;
                res.cancellation_policy = "no_partial_mutation_atomic_swap";
                res.error = "Batch cancelled.";
                push_completed_result_locked(std::move(res));
                pending_queue_.pop_front();
            }
            return cancelled_pending + (active_job_id_ != 0ULL ? 1U : 0U);
        }

    void DashboardRuntime::on_app_paused()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            paused_ = true;
            cancel_all_before_job_id_.store(next_job_id_, std::memory_order_release);
            while (!pending_queue_.empty())
            {
                const auto& item = pending_queue_.front();
                JobResult res;
                res.job_id = item.job_id;
                res.client_command_id = item.request.client_command_id;
                res.command_type = item.request.type;
                res.dataset_generation = item.request.expected_generation;
                res.query_token = item.request.query_spec.query_token;
                res.status = JobStatus::Cancelled;
                res.state_partially_committed = false;
                res.cancellation_policy = "no_partial_mutation_atomic_swap";
                res.error = "Cancelled on application pause.";
                push_completed_result_locked(std::move(res));
                pending_queue_.pop_front();
            }
        }
        {
            std::lock_guard<std::mutex> klock(sort_cache_mutex_);
            std::vector<std::uint32_t>().swap(sort_cache_.indices);
            sort_cache_.generation = 0ULL;
            sort_cache_.state_revision = 0ULL;
        }
    }

        void DashboardRuntime::push_completed_result_locked(JobResult&& res)
        {
            if (completed_queue_.size() >= max_completed_results_)
            {
                last_dropped_job_id_ = completed_queue_.front().job_id;
                ++dropped_completed_count_;
                completed_queue_.pop_front();
            }
            completed_queue_.push_back(std::move(res));
        }

    void DashboardRuntime::on_app_resumed()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        paused_ = false;
        cv_.notify_one();
    }

    void DashboardRuntime::shutdown()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (shutting_down_) return;
            shutting_down_ = true;
            stop_requested_.store(true, std::memory_order_release);
            cancel_all_before_job_id_.store(next_job_id_, std::memory_order_release);
        }
        cv_.notify_all();
        if (worker_thread_.joinable())
        {
            worker_thread_.join();
        }
        clear_all_worker_state();
        std::lock_guard<std::mutex> slock(snapshot_mutex_);
        published_snapshot_ = std::make_shared<ImmutableDatasetSnapshot>();
    }

    bool DashboardRuntime::is_job_cancelled(std::uint64_t job_id) const noexcept
    {
        if (stop_requested_.load(std::memory_order_acquire)) return true;
        if (cancelled_job_id_.load(std::memory_order_acquire) == job_id) return true;
        if (job_id < cancel_all_before_job_id_.load(std::memory_order_acquire)) return true;
        return false;
    }

    void DashboardRuntime::clear_all_worker_state() noexcept
    {
        worker_box_office_.reset();
        worker_bo_movies_snap_.reset();
        std::vector<BoxOfficeMovieRankView>().swap(worker_top_movies_);
        worker_box_office_fp_ = 0ULL;
        worker_booking_.reset();
        worker_booking_screenings_snap_.reset();
        worker_booking_fp_ = 0ULL;
        worker_booking_reqs_ = 0U;
        worker_sim_.reset();
        worker_sim_perf_.clear();
        worker_sim_perf_.shrink_to_fit();
        worker_fin_records_.reset();
        worker_world_.reset();
        worker_world_fp_ = 0ULL;
        worker_sqlite_gen_ = 0ULL;
        worker_sqlite_rev_ = 0ULL;
        worker_sqlite_sim_day_ = 0ULL;
        worker_sqlite_rows_ = 0ULL;
        worker_sqlite_sum_ = 0LL;
        if (!worker_sqlite_db_path_.empty())
        {
            std::error_code ec;
            std::filesystem::remove(worker_sqlite_db_path_, ec);
            std::filesystem::remove(worker_sqlite_db_path_ + "-wal", ec);
            std::filesystem::remove(worker_sqlite_db_path_ + "-shm", ec);
            std::filesystem::remove(worker_sqlite_db_path_ + "-journal", ec);
            worker_sqlite_db_path_.clear();
        }
        {
            std::lock_guard<std::mutex> lock(sort_cache_mutex_);
            sort_cache_.indices.clear();
            sort_cache_.indices.shrink_to_fit();
            sort_cache_.generation = 0ULL;
            sort_cache_.state_revision = 0ULL;
        }
    }

    void DashboardRuntime::worker_loop()
    {
        while (true)
        {
            QueuedCommand cmd;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [&]() {
                    return shutting_down_ || (!paused_ && !pending_queue_.empty());
                });
                if (shutting_down_)
                {
                    break;
                }
                cmd = std::move(pending_queue_.front());
                pending_queue_.pop_front();
                active_job_id_ = cmd.job_id;
            }

            JobResult result = execute_command(cmd);

            {
                std::lock_guard<std::mutex> lock(mutex_);
                active_job_id_ = 0ULL;
                push_completed_result_locked(std::move(result));
            }
        }
    }

    JobResult DashboardRuntime::execute_command(const QueuedCommand& cmd)
    {
        const auto t_start = std::chrono::steady_clock::now();
        JobResult res;
        res.job_id = cmd.job_id;
        res.client_command_id = cmd.request.client_command_id;
        res.command_type = cmd.request.type;
        res.dataset_generation = cmd.request.expected_generation;
        res.query_token = cmd.request.query_spec.query_token;
        res.queue_wait_ms = elapsed_ms(cmd.submitted_at, t_start);

        if (is_job_cancelled(cmd.job_id))
        {
            res.status = JobStatus::Cancelled;
            res.state_partially_committed = false;
            res.cancellation_policy = "no_partial_mutation_atomic_swap";
            res.error = "Job cancelled prior to execution.";
            res.summary = get_summary_snapshot();
            res.total_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
            return res;
        }

        std::uint64_t current_gen = 0ULL;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            current_gen = authoritative_generation_;
        }

        if (cmd.request.type != CommandType::CreateWorld &&
            cmd.request.type != CommandType::DestroyWorld &&
            cmd.request.expected_generation != 0ULL &&
            cmd.request.expected_generation != current_gen)
        {
            res.status = JobStatus::RejectedStale;
            res.error = "Stale dataset generation superseded by newer world command.";
            res.summary = get_summary_snapshot();
            res.total_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
            return res;
        }

        bool publish_snapshot = true;

        switch (cmd.request.type)
        {
            case CommandType::CreateWorld:
            {
                clear_all_worker_state();
                const auto cfg = resolve_preset_config(cmd.request.world_preset);
                auto gen_res = world::generate_world(cfg, cmd.request.seed);
                if (!gen_res.ok)
                {
                    res.status = JobStatus::Failed;
                    res.error = gen_res.error;
                    publish_snapshot = false;
                    break;
                }
                if (is_job_cancelled(cmd.job_id))
                {
                    clear_all_worker_state();
                    res.status = JobStatus::Cancelled;
                    res.state_partially_committed = false;
                    res.cancellation_policy = "no_partial_mutation_atomic_swap";
                    res.error = "Cancelled during CreateWorld.";
                    publish_snapshot = false;
                    break;
                }
                worker_world_ = std::make_shared<const domain::world::World>(std::move(gen_res.world));
                worker_preset_ = cmd.request.world_preset;
                worker_seed_ = cmd.request.seed;
                worker_world_fp_ = world::compute_world_fingerprint(*worker_world_);

                simulation::SimulationConfig sim_cfg;
                worker_sim_ = std::make_unique<simulation::SimulationEngine>(
                    *worker_world_, sim_cfg, cmd.request.seed);
                worker_sim_sustained_ = false;
                res.output_fingerprint = worker_world_fp_;
                res.status = JobStatus::Succeeded;
                res.native_compute_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
                break;
            }
            case CommandType::DestroyWorld:
            {
                clear_all_worker_state();
                res.status = JobStatus::Succeeded;
                res.native_compute_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
                break;
            }
            case CommandType::AdvanceSimulation:
            {
                if (!worker_world_)
                {
                    res.status = JobStatus::Failed;
                    res.error = "No active world.";
                    publish_snapshot = false;
                    break;
                }
                if (cmd.request.sustained_mode && !worker_sim_sustained_)
                {
                    auto sust_world = simulation::make_sustained_benchmark_world(*worker_world_);
                    simulation::SimulationConfig sim_cfg;
                    worker_sim_ = std::make_unique<simulation::SimulationEngine>(
                        sust_world, sim_cfg, worker_seed_);
                    worker_sim_sustained_ = true;
                    worker_sim_perf_.clear();
                }
                else if (!worker_sim_)
                {
                    simulation::SimulationConfig sim_cfg;
                    worker_sim_ = std::make_unique<simulation::SimulationEngine>(
                        *worker_world_, sim_cfg, worker_seed_);
                    worker_sim_sustained_ = false;
                }

                // Chunk day execution so cancellation responds within milliseconds.
                std::uint64_t remaining = cmd.request.sim_days;
                const std::uint64_t chunk = (remaining >= 100ULL) ? 30ULL : 1ULL;
                std::string sim_err;
                bool cancelled = false;
                bool sim_ok = true;
                bool any_chunk_committed = false;
                while (remaining > 0ULL)
                {
                    if (is_job_cancelled(cmd.job_id))
                    {
                        cancelled = true;
                        break;
                    }
                    const std::uint64_t step = std::min<std::uint64_t>(remaining, chunk);
                    const auto s0 = std::chrono::steady_clock::now();
                    if (!worker_sim_->advance_days(step, &sim_err))
                    {
                        sim_ok = false;
                        break;
                    }
                    any_chunk_committed = true;
                    const double step_ms = elapsed_ms(s0, std::chrono::steady_clock::now());
                    if (worker_sim_perf_.size() >= 3650U)
                    {
                        worker_sim_perf_.erase(worker_sim_perf_.begin());
                    }
                    worker_sim_perf_.push_back(SimPerfPoint{
                        worker_sim_->state().clock.current_day(),
                        step_ms,
                        worker_sim_->state().active_productions.size(),
                        worker_sim_->state().completed_productions.size()
                    });
                    remaining -= step;
                }
                if (cancelled)
                {
                    res.status = JobStatus::Cancelled;
                    res.cancellation_policy = "committed_completed_chunks_only";
                    res.state_partially_committed = any_chunk_committed;
                    res.error = "Simulation advancement cancelled at chunk boundary.";
                    break;
                }
                if (!sim_ok)
                {
                    res.status = JobStatus::Failed;
                    res.error = sim_err;
                    break;
                }
                res.output_fingerprint = simulation::compute_simulation_fingerprint(*worker_sim_);
                res.status = JobStatus::Succeeded;
                res.native_compute_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
                break;
            }
            case CommandType::RunBookingWorkload:
            {
                if (!worker_world_)
                {
                    res.status = JobStatus::Failed;
                    res.error = "No active world.";
                    publish_snapshot = false;
                    break;
                }
                worker_booking_.reset();
                worker_booking_screenings_snap_.reset();
                worker_box_office_.reset();
                worker_bo_movies_snap_.reset();
                std::vector<BoxOfficeMovieRankView>().swap(worker_top_movies_);
                worker_box_office_fp_ = 0ULL;

                const std::uint32_t part_screens =
                    default_booking_screens(worker_preset_, worker_world_->screens.size());
                const std::uint32_t horizon = std::max<std::uint32_t>(1U, cmd.request.horizon_days);
                const std::uint32_t reqs_target = std::max<std::uint32_t>(1U, cmd.request.booking_requests);

                booking::BookingConfig bcfg;
                bcfg.retain_booking_records = !cmd.request.compact_mode;
                bcfg.expected_operation_capacity_hint = reqs_target;

                auto sched = booking::generate_screening_schedule(
                    *worker_world_, bcfg,
                    booking::ScheduleFixtureSpec{part_screens, horizon, worker_seed_, false});

                if (is_job_cancelled(cmd.job_id))
                {
                    res.status = JobStatus::Cancelled;
                    res.state_partially_committed = false;
                    res.cancellation_policy = "no_partial_mutation_atomic_swap";
                    res.error = "Cancelled after schedule generation.";
                    break;
                }

                auto b_eng = std::make_unique<booking::BookingEngine>(*worker_world_, bcfg);
                b_eng->reserve_capacity(sched.screenings.size(), reqs_target, 256U, 32U);
                if (!b_eng->is_initialized() || !b_eng->try_add_screenings(sched.screenings))
                {
                    res.status = JobStatus::Failed;
                    res.error = b_eng->init_error().empty() ? "Failed to add screenings." : b_eng->init_error();
                    break;
                }

                auto reqs = booking::generate_booking_requests(
                    *worker_world_, sched.screenings, bcfg,
                    booking::DemandFixtureSpec{
                        reqs_target,
                        worker_seed_,
                        booking::DemandIntensity::Normal,
                        horizon > 1U,
                        static_cast<std::int64_t>(horizon),
                        0U});
                {
                    decltype(sched.screenings)().swap(sched.screenings);
                }

                bool cancelled = false;
                for (std::size_t i = 0U; i < reqs.size(); ++i)
                {
                    if ((i & 4095U) == 0U && is_job_cancelled(cmd.job_id))
                    {
                        cancelled = true;
                        break;
                    }
                    (void)b_eng->process_request(reqs[i]);
                }
                {
                    decltype(reqs)().swap(reqs);
                }
                if (cancelled)
                {
                    res.status = JobStatus::Cancelled;
                    res.state_partially_committed = false;
                    res.cancellation_policy = "no_partial_mutation_atomic_swap";
                    res.error = "Booking execution cancelled.";
                    break;
                }
                worker_booking_ = std::move(b_eng);
                worker_booking_screenings_snap_ = std::make_shared<const std::vector<domain::exhibition::Screening>>(
                    worker_booking_->state().screenings);
                worker_booking_horizon_days_ = horizon;
                worker_booking_reqs_ = reqs_target;
                worker_booking_fp_ = booking::compute_booking_fingerprint(*worker_booking_);
                res.output_fingerprint = worker_booking_fp_;
                res.status = JobStatus::Succeeded;
                res.native_compute_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
                break;
            }
            case CommandType::RunBoxOfficeSettlement:
            {
                if (!worker_world_)
                {
                    res.status = JobStatus::Failed;
                    res.error = "No active world.";
                    publish_snapshot = false;
                    break;
                }
                worker_bo_movies_snap_.reset();
                std::vector<BoxOfficeMovieRankView>().swap(worker_top_movies_);
                std::vector<domain::box_office::FinalizedScreeningInput> inputs;
                std::int64_t cutoff_min = 0LL;
                std::uint32_t horizon = std::max<std::uint32_t>(1U, cmd.request.horizon_days);

                if (worker_booking_ && !worker_booking_->state().screenings.empty())
                {
                    const auto& scr = worker_booking_->state().screenings;
                    inputs.reserve(scr.size());
                    for (const auto& s : scr)
                    {
                        cutoff_min = std::max(cutoff_min, s.end_minute);
                        inputs.push_back(domain::box_office::make_settlement_input(
                            s, domain::box_office::CurrencyCode::SYN_USD, true, s.id));
                    }
                    horizon = worker_booking_horizon_days_;
                }
                else
                {
                    const std::uint32_t part_screens =
                        default_booking_screens(worker_preset_, worker_world_->screens.size());
                    const std::uint32_t reqs = (worker_preset_ == WorldPreset::Stress)
                        ? 1000000U
                        : (worker_preset_ == WorldPreset::Medium ? 100000U : 10000U);
                    auto fix = box_office::generate_finalized_settlement_fixture(
                        *worker_world_, part_screens, horizon, reqs, worker_seed_,
                        domain::box_office::CurrencyCode::SYN_USD, horizon > 1U);
                    cutoff_min = fix.latest_end_minute;
                    inputs = std::move(fix.inputs);
                    worker_booking_horizon_days_ = horizon;
                    worker_booking_reqs_ = reqs;
                }

                if (is_job_cancelled(cmd.job_id))
                {
                    res.status = JobStatus::Cancelled;
                    res.state_partially_committed = false;
                    res.cancellation_policy = "no_partial_mutation_atomic_swap";
                    res.error = "Box office cancelled before settlement.";
                    break;
                }

                box_office::BoxOfficeConfig bocfg;
                bocfg.retain_settlement_history = false;
                bocfg.expected_settlement_capacity_hint = inputs.size();
                auto bo_eng = std::make_unique<box_office::BoxOfficeEngine>(*worker_world_, bocfg);
                bo_eng->reserve_capacity(
                    inputs.size(), worker_world_->movies.size(), worker_world_->markets.size(), 0U);
                bo_eng->set_current_minute(cutoff_min);

                bool cancelled = false;
                for (std::size_t i = 0U; i < inputs.size(); ++i)
                {
                    if ((i & 4095U) == 0U && is_job_cancelled(cmd.job_id))
                    {
                        cancelled = true;
                        break;
                    }
                    (void)bo_eng->settle_screening(inputs[i]);
                }
                {
                    decltype(inputs)().swap(inputs);
                }
                if (cancelled)
                {
                    res.status = JobStatus::Cancelled;
                    res.state_partially_committed = false;
                    res.cancellation_policy = "no_partial_mutation_atomic_swap";
                    res.error = "Box office settlement cancelled.";
                    break;
                }
                worker_box_office_ = std::move(bo_eng);
                worker_box_office_fp_ = box_office::compute_box_office_fingerprint(*worker_box_office_);

                // Build zero-copy box_office_movies + top-16 leaderboards once per settlement.
                const auto lifetimes = box_office::retrieve_movie_lifetime_collections(
                    worker_box_office_->state(), domain::box_office::CurrencyCode::SYN_USD);
                auto bo_movies = std::make_shared<std::vector<BoxOfficeMovieRankView>>();
                bo_movies->reserve(lifetimes.size());
                for (const auto& lt : lifetimes)
                {
                    bo_movies->push_back(BoxOfficeMovieRankView{
                        lt.movie_id,
                        static_cast<std::uint32_t>(lt.settled_screenings),
                        lt.seat_capacity,
                        lt.tickets_sold,
                        box_office::compute_capacity_weighted_occupancy(lt.tickets_sold, lt.seat_capacity),
                        lt.recognized_gross_minor,
                        lt.opening_day_gross_minor,
                        lt.opening_3_day_gross_minor,
                        lt.release_day
                    });
                }
                std::sort(bo_movies->begin(), bo_movies->end(),
                    [](const BoxOfficeMovieRankView& a, const BoxOfficeMovieRankView& b) noexcept
                    {
                        return a.movie_id < b.movie_id;
                    });
                worker_top_movies_ = *bo_movies;
                const std::size_t top_k = std::min<std::size_t>(16U, worker_top_movies_.size());
                if (top_k > 0U)
                {
                    std::partial_sort(
                        worker_top_movies_.begin(),
                        worker_top_movies_.begin() + static_cast<std::ptrdiff_t>(top_k),
                        worker_top_movies_.end(),
                        [](const BoxOfficeMovieRankView& a, const BoxOfficeMovieRankView& b) noexcept
                        {
                            if (a.recognized_gross_minor != b.recognized_gross_minor)
                                return a.recognized_gross_minor > b.recognized_gross_minor;
                            return a.movie_id < b.movie_id;
                        });
                    worker_top_movies_.resize(top_k);
                }
                worker_bo_movies_snap_ = std::move(bo_movies);

                res.output_fingerprint = worker_box_office_fp_;
                res.status = JobStatus::Succeeded;
                res.native_compute_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
                break;
            }
            case CommandType::PopulateSqliteBenchmark:
            {
                if (!worker_world_)
                {
                    res.status = JobStatus::Failed;
                    res.error = "No active world.";
                    publish_snapshot = false;
                    break;
                }
                const auto db_dir = benchmark_db_directory();
                std::error_code ec;
                std::filesystem::create_directories(db_dir, ec);
                const std::string db_path = (db_dir / ("dashboard_gen_" +
                    std::to_string(current_gen) + ".db")).string();

                std::filesystem::remove(db_path, ec);
                std::filesystem::remove(db_path + "-wal", ec);
                std::filesystem::remove(db_path + "-shm", ec);
                std::filesystem::remove(db_path + "-journal", ec);

                auto fin_recs = persistence::benchmark::generate_financial_records(
                    *worker_world_, cmd.request.sqlite_financial_count, worker_seed_);
                worker_fin_records_ = std::make_shared<const std::vector<persistence::benchmark::FinancialRecord>>(
                    std::move(fin_recs));

                const auto io0 = std::chrono::steady_clock::now();
                persistence::sqlite::SqliteConnection conn;
                if (!conn.open(db_path, true))
                {
                    res.status = JobStatus::Failed;
                    res.error = conn.last_error();
                    break;
                }
                const auto cfg = cmd.request.sqlite_wal_mode
                    ? persistence::sqlite::SqliteDatabaseConfig::wal_full(5000, 1000)
                    : persistence::sqlite::SqliteDatabaseConfig::delete_full(5000);
                std::string sql_err;
                if (!persistence::sqlite::apply_sqlite_configuration(conn, cfg, nullptr, &sql_err) ||
                    !persistence::benchmark::create_benchmark_schema(conn, &sql_err) ||
                    !persistence::benchmark::insert_world_entities(conn, *worker_world_, &sql_err) ||
                    !persistence::benchmark::insert_financial_records(conn, *worker_fin_records_, &sql_err))
                {
                    res.status = JobStatus::Failed;
                    res.error = sql_err;
                    conn.close();
                    break;
                }
                if (cmd.request.sqlite_indexed &&
                    !persistence::benchmark::create_benchmark_indexes(conn, &sql_err))
                {
                    res.status = JobStatus::Failed;
                    res.error = sql_err;
                    conn.close();
                    break;
                }
                std::uint64_t rcount = 0ULL;
                std::int64_t rsum = 0LL;
                (void)persistence::benchmark::retrieve_financial_summary(conn, rcount, rsum, &sql_err);
                conn.close();

                worker_sqlite_db_path_ = db_path;
                worker_sqlite_gen_ = current_gen;
                worker_sqlite_rev_ = 0ULL; // Assigned current revision in rebuild_and_publish_snapshot
                worker_sqlite_sim_day_ = worker_sim_ ? worker_sim_->state().clock.current_day() : 0ULL;
                worker_sqlite_rows_ = rcount;
                worker_sqlite_sum_ = rsum;
                worker_sqlite_indexed_ = cmd.request.sqlite_indexed;
                worker_sqlite_wal_ = cmd.request.sqlite_wal_mode;

                res.sqlite_io_ms = elapsed_ms(io0, std::chrono::steady_clock::now());
                res.native_compute_ms = elapsed_ms(t_start, std::chrono::steady_clock::now()) - res.sqlite_io_ms;
                res.status = JobStatus::Succeeded;
                break;
            }
            case CommandType::RunConcurrentWriteBurst:
            {
                if (worker_sqlite_db_path_.empty())
                {
                    res.status = JobStatus::Failed;
                    res.error = "Populate SQLite database before running concurrent write burst.";
                    publish_snapshot = false;
                    break;
                }
                const auto io0 = std::chrono::steady_clock::now();
                persistence::sqlite::SqliteConnection conn;
                if (!conn.open(worker_sqlite_db_path_, true))
                {
                    res.status = JobStatus::Failed;
                    res.error = conn.last_error();
                    break;
                }
                std::string sql_err;
                (void)persistence::sqlite::apply_sqlite_configuration(
                    conn,
                    worker_sqlite_wal_
                        ? persistence::sqlite::SqliteDatabaseConfig::wal_full(5000, 1000)
                        : persistence::sqlite::SqliteDatabaseConfig::delete_full(5000),
                    nullptr, &sql_err);

                const std::uint32_t batches = std::max<std::uint32_t>(1U, cmd.request.concurrent_batches);
                const std::uint32_t bsize = std::max<std::uint32_t>(1U, cmd.request.concurrent_batch_size);
                bool cancelled = false;
                bool any_batch_committed = false;
                std::uint32_t busy_hits = 0U;

                std::uint64_t base_id = worker_sqlite_rows_ + 1ULL;
                const std::uint32_t studios_n = worker_world_
                    ? static_cast<std::uint32_t>(std::max<std::size_t>(1U, worker_world_->studios.size()))
                    : 1U;
                const std::uint32_t movies_n = worker_world_
                    ? static_cast<std::uint32_t>(std::max<std::size_t>(1U, worker_world_->movies.size()))
                    : 1U;

                for (std::uint32_t b = 0U; b < batches; ++b)
                {
                    if (is_job_cancelled(cmd.job_id))
                    {
                        cancelled = true;
                        break;
                    }
                    persistence::sqlite::SqliteTransaction tx(conn);
                    if (!tx.begin())
                    {
                        ++busy_hits;
                        continue;
                    }
                    auto stmt = conn.prepare(
                        "INSERT INTO financial_record (id, studio_id, movie_id, record_day, amount_minor, kind) "
                        "VALUES (?1, ?2, ?3, ?4, ?5, ?6);");
                    if (!stmt.is_valid())
                    {
                        tx.rollback();
                        res.status = JobStatus::Failed;
                        res.error = conn.last_error();
                        break;
                    }
                    for (std::uint32_t r = 0U; r < bsize; ++r)
                    {
                        const std::int64_t id = static_cast<std::int64_t>(base_id++);
                        stmt.reset();
                        (void)stmt.bind_int64(1, id);
                        (void)stmt.bind_int64(2, static_cast<std::int64_t>((id % studios_n) + 1U));
                        (void)stmt.bind_int64(3, static_cast<std::int64_t>((id % movies_n) + 1U));
                        (void)stmt.bind_int64(4, static_cast<std::int64_t>((b % 365U) + 1U));
                        (void)stmt.bind_int64(5, 12500LL);
                        (void)stmt.bind_int64(6, 1LL);
                        if (!stmt.step_done())
                        {
                            ++busy_hits;
                        }
                    }
                    if (!tx.commit())
                    {
                        ++busy_hits;
                    }
                    else
                    {
                        any_batch_committed = true;
                    }
                    if (cmd.request.concurrent_sleep_ms > 0U)
                    {
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(cmd.request.concurrent_sleep_ms));
                    }
                }

                std::uint64_t rcount = 0ULL;
                std::int64_t rsum = 0LL;
                (void)persistence::benchmark::retrieve_financial_summary(conn, rcount, rsum, &sql_err);
                conn.close();

                worker_sqlite_rev_ = 0ULL;
                worker_sqlite_rows_ = rcount;
                worker_sqlite_sum_ = rsum;
                res.concurrent_busy_count = busy_hits;
                res.sqlite_io_ms = elapsed_ms(io0, std::chrono::steady_clock::now());
                res.status = cancelled ? JobStatus::Cancelled : JobStatus::Succeeded;
                if (cancelled)
                {
                    res.cancellation_policy = "committed_completed_batches_only";
                    res.state_partially_committed = any_batch_committed;
                    res.error = "Concurrent write burst cancelled between batches.";
                }
                break;
            }
            case CommandType::AsyncTableQuery:
            {
                publish_snapshot = false;
                auto qspec = cmd.request.query_spec;
                if (!qspec.prefer_sqlite_path)
                {
                    qspec.build_full_sort_cache = true;
                }
                auto page = query_table_page(qspec);
                res.has_table_page = true;
                res.table_page = std::move(page);
                if (!res.table_page.ok)
                {
                    res.status = res.table_page.is_stale ? JobStatus::RejectedStale : JobStatus::Failed;
                    res.error = res.table_page.error;
                }
                else
                {
                    res.status = JobStatus::Succeeded;
                    res.native_compute_ms = res.table_page.backend_query_ms;
                }
                break;
            }
        }

        if (publish_snapshot)
        {
            double snap_ms = 0.0;
            rebuild_and_publish_snapshot(&snap_ms);
            res.snapshot_ms = snap_ms;
            res.summary = get_summary_snapshot();
        }
        else
        {
            // Keep scalar status without cloning multi-thousand-point chart series into completed_queue_
            res.summary = get_summary_snapshot();
            res.summary.hourly_booking_series.clear();
            res.summary.hourly_booking_series.shrink_to_fit();
            res.summary.daily_booking_series.clear();
            res.summary.daily_booking_series.shrink_to_fit();
            res.summary.daily_box_office_series.clear();
            res.summary.daily_box_office_series.shrink_to_fit();
            res.summary.sim_perf_history.clear();
            res.summary.sim_perf_history.shrink_to_fit();
            res.summary.studio_cash_histogram.clear();
            res.summary.studio_cash_histogram.shrink_to_fit();
            res.summary.top_movies.clear();
            res.summary.top_movies.shrink_to_fit();
        }
        res.total_ms = elapsed_ms(t_start, std::chrono::steady_clock::now());
        return res;
    }

    void DashboardRuntime::rebuild_and_publish_snapshot(double* out_snapshot_ms)
    {
        const auto s0 = std::chrono::steady_clock::now();
        auto snap = std::make_shared<ImmutableDatasetSnapshot>();

        std::uint64_t gen = 0ULL;
        std::uint64_t rev = 0ULL;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            gen = authoritative_generation_;
            rev = ++authoritative_revision_;
        }

        snap->summary.dataset_generation = gen;
        snap->summary.state_revision = rev;
        snap->summary.world_preset = worker_preset_;
        snap->summary.seed = worker_seed_;

        if (worker_world_)
        {
            snap->world = worker_world_;
            snap->summary.has_world = true;
            snap->summary.market_count = static_cast<std::uint32_t>(worker_world_->markets.size());
            snap->summary.studio_count = static_cast<std::uint32_t>(worker_world_->studios.size());
            snap->summary.actor_count = static_cast<std::uint32_t>(worker_world_->actors.size());
            snap->summary.director_count = static_cast<std::uint32_t>(worker_world_->directors.size());
            snap->summary.movie_count = static_cast<std::uint32_t>(worker_world_->movies.size());
            snap->summary.screen_count = static_cast<std::uint32_t>(worker_world_->screens.size());
            snap->summary.world_fingerprint = worker_world_fp_;
            snap->summary.world_raw_bytes = worker_world_->raw_entity_bytes();
            snap->summary.world_alloc_bytes = worker_world_->allocated_capacity_bytes();

            snap->studios.reserve(worker_world_->studios.size());
            std::int64_t total_cash = 0LL;
            if (worker_sim_)
            {
                const auto& st = worker_sim_->state();
                snap->summary.has_simulation = true;
                snap->summary.sustained_mode = worker_sim_sustained_;
                snap->summary.sim_day = st.clock.current_day();
                snap->summary.sim_fingerprint = simulation::compute_simulation_fingerprint(*worker_sim_);
                snap->summary.active_productions = st.active_productions.size();
                snap->summary.completed_productions = st.completed_productions.size();
                snap->summary.studio_decisions_processed = st.metrics.studio_decisions_processed;
                snap->summary.total_expenses_recorded = st.metrics.total_expenses_recorded;
                snap->summary.free_actors = st.free_actor_count;
                snap->summary.free_directors = st.free_director_count;
                snap->summary.sim_estimated_bytes = st.estimated_runtime_bytes();

                for (std::size_t i = 0U; i < worker_world_->studios.size() && i < st.studios.size(); ++i)
                {
                    const auto& wstudio = worker_world_->studios[i];
                    const auto& rstudio = st.studios[i];
                    snap->studios.push_back(StudioRuntimeView{
                        wstudio.id,
                        wstudio.market_id,
                        rstudio.available_cash,
                        static_cast<std::uint32_t>(rstudio.active_production_ids.size()),
                        static_cast<std::uint32_t>(rstudio.completed_production_count)
                    });
                    total_cash += rstudio.available_cash;
                }

                // Extract up to 24 newest events from ring buffer.
                const std::size_t ev_total = st.retained_events.size();
                const std::size_t keep = std::min<std::size_t>(ev_total, 24U);
                for (std::size_t i = 0U; i < keep; ++i)
                {
                    const std::size_t idx = (st.event_write_cursor + ev_total - 1U - i) % ev_total;
                    const auto& ev = st.retained_events[idx];
                    snap->summary.recent_events.push_back(SimEventView{
                        ev.day,
                        static_cast<std::uint8_t>(ev.kind),
                        ev.studio_id,
                        ev.production_id,
                        ev.amount,
                        static_cast<std::uint8_t>(ev.stage)
                    });
                }
            }
            else
            {
                for (const auto& wstudio : worker_world_->studios)
                {
                    snap->studios.push_back(StudioRuntimeView{
                        wstudio.id, wstudio.market_id, wstudio.cash, 0U, 0U
                    });
                    total_cash += wstudio.cash;
                }
            }
            snap->summary.total_studio_cash = total_cash;
            snap->summary.sim_perf_history = worker_sim_perf_;

            // Studio cash histogram across 16 percentile/rank buckets for lightweight charting.
            if (!snap->studios.empty())
            {
                std::vector<std::int64_t> cashes;
                cashes.reserve(snap->studios.size());
                for (const auto& st : snap->studios) cashes.push_back(st.cash);
                std::sort(cashes.begin(), cashes.end());
                const std::size_t buckets = std::min<std::size_t>(24U, cashes.size());
                for (std::size_t b = 0U; b < buckets; ++b)
                {
                    const std::size_t idx = (b * (cashes.size() - 1U)) / std::max<std::size_t>(1U, buckets - 1U);
                    snap->summary.studio_cash_histogram.push_back(
                        ChartPoint2D{static_cast<std::int64_t>(b), cashes[idx], 0LL});
                }
            }
        }

        if (worker_booking_)
        {
            const auto& bs = worker_booking_->state();
            snap->summary.has_booking = true;
            snap->summary.booking_fingerprint = worker_booking_fp_;
            snap->summary.screening_count = bs.screenings.size();
            snap->summary.booking_attempts = bs.totals.total_requests;
            snap->summary.accepted_bookings = bs.totals.accepted_bookings;
            snap->summary.rejected_bookings = bs.totals.total_requests - bs.totals.accepted_bookings;
            snap->summary.booked_tickets = bs.totals.tickets_accepted;
            snap->summary.booking_capacity = bs.totals.total_capacity;
            snap->summary.advance_gross_booked_minor = bs.totals.gross_booked_minor;
            snap->summary.booking_occupancy_ratio = booking::compute_capacity_weighted_occupancy(
                bs.totals.tickets_accepted, bs.totals.total_capacity);
            snap->booking_screenings = worker_booking_screenings_snap_;

            const auto hourly = booking::retrieve_hourly_aggregates(bs);
            for (const auto& h : hourly)
            {
                snap->summary.hourly_booking_series.push_back(ChartPoint2D{
                    h.bucket_index,
                    static_cast<std::int64_t>(h.tickets_accepted),
                    h.gross_booked_minor
                });
            }
            const auto daily = booking::retrieve_daily_aggregates(bs);
            for (const auto& d : daily)
            {
                snap->summary.daily_booking_series.push_back(ChartPoint2D{
                    d.bucket_index,
                    static_cast<std::int64_t>(d.tickets_accepted),
                    d.gross_booked_minor
                });
            }
        }

        if (worker_box_office_)
        {
            const auto& bos = worker_box_office_->state();
            snap->summary.has_box_office = true;
            snap->summary.box_office_fingerprint = worker_box_office_fp_;
            snap->summary.settled_screenings = bos.counters.recognized_screenings;
            for (const auto& ct : bos.currency_totals)
            {
                if (ct.currency == domain::box_office::CurrencyCode::SYN_USD ||
                    bos.currency_totals.size() == 1U)
                {
                    snap->summary.box_office_tickets = ct.total_tickets_sold;
                    snap->summary.box_office_capacity = ct.total_capacity;
                    snap->summary.recognized_box_office_gross_minor = ct.recognized_gross_minor;
                    snap->summary.box_office_occupancy_ratio =
                        box_office::compute_capacity_weighted_occupancy(ct.total_tickets_sold, ct.total_capacity);
                    snap->summary.box_office_currency =
                        domain::box_office::currency_code_name(ct.currency);
                    break;
                }
            }

            // Build daily box office series by day sorted asc.
            auto mdaily = box_office::retrieve_market_daily_collections(
                bos, domain::box_office::CurrencyCode::SYN_USD);
            // Group across markets per reporting_day for chart display.
            struct DayRoll { std::int64_t day = 0LL; std::int64_t tickets = 0LL; std::int64_t gross = 0LL; };
            std::vector<DayRoll> days_agg;
            std::sort(mdaily.begin(), mdaily.end(),
                [](const auto& a, const auto& b) { return a.reporting_day < b.reporting_day; });
            for (const auto& row : mdaily)
            {
                if (days_agg.empty() || days_agg.back().day != row.reporting_day)
                {
                    days_agg.push_back(DayRoll{
                        row.reporting_day,
                        static_cast<std::int64_t>(row.tickets_sold),
                        row.recognized_gross_minor
                    });
                }
                else
                {
                    days_agg.back().tickets += static_cast<std::int64_t>(row.tickets_sold);
                    days_agg.back().gross += row.recognized_gross_minor;
                }
            }
            for (const auto& da : days_agg)
            {
                snap->summary.daily_box_office_series.push_back(
                    ChartPoint2D{da.day, da.gross, da.tickets});
            }

            snap->box_office_movies = worker_bo_movies_snap_;
            snap->summary.top_movies = worker_top_movies_;
        }

        if (worker_fin_records_)
        {
            snap->financial_records = worker_fin_records_;
        }

        if (!worker_sqlite_db_path_.empty())
        {
            if (worker_sqlite_rev_ == 0ULL)
            {
                worker_sqlite_rev_ = rev;
            }
            snap->summary.has_sqlite = true;
            snap->summary.sqlite_is_static_benchmark_fixture = true;
            snap->summary.sqlite_snapshot_generation = worker_sqlite_gen_;
            snap->summary.sqlite_snapshot_revision = worker_sqlite_rev_;
            snap->summary.sqlite_snapshot_sim_day = worker_sqlite_sim_day_;
            snap->summary.sqlite_db_path = worker_sqlite_db_path_;
            snap->sqlite_db_path = worker_sqlite_db_path_;
            snap->summary.sqlite_financial_rows = worker_sqlite_rows_;
            snap->summary.sqlite_financial_sum_minor = worker_sqlite_sum_;
            snap->summary.sqlite_indexes_enabled = worker_sqlite_indexed_;
            snap->summary.sqlite_wal_mode = worker_sqlite_wal_;
            snap->summary.sqlite_db_bytes = query_file_size(worker_sqlite_db_path_);
            snap->summary.sqlite_wal_bytes = query_file_size(worker_sqlite_db_path_ + "-wal");
            snap->summary.sqlite_journal_mode = worker_sqlite_wal_ ? "wal" : "delete";
            snap->summary.sqlite_synchronous = 2;
        }

        const auto mem = core::profiling::capture_process_memory();
        snap->summary.native_rss_bytes = mem.current_rss_bytes;
        snap->summary.native_peak_rss_bytes = mem.peak_rss_bytes;
        snap->summary.native_private_bytes = mem.private_bytes;

        {
            std::lock_guard<std::mutex> slock(snapshot_mutex_);
            published_snapshot_ = std::move(snap);
        }
        {
            std::lock_guard<std::mutex> klock(sort_cache_mutex_);
            sort_cache_.generation = 0ULL;
            sort_cache_.state_revision = 0ULL;
            sort_cache_.indices.clear();
        }
        if (out_snapshot_ms != nullptr)
        {
            *out_snapshot_ms = elapsed_ms(s0, std::chrono::steady_clock::now());
        }
    }

    std::vector<JobResult> DashboardRuntime::poll_completed_jobs(std::size_t max_count)
    {
        std::vector<JobResult> out;
        std::lock_guard<std::mutex> lock(mutex_);
        const std::size_t n = std::min<std::size_t>(max_count, completed_queue_.size());
        out.reserve(n);
        for (std::size_t i = 0U; i < n; ++i)
        {
            out.push_back(std::move(completed_queue_.front()));
            completed_queue_.pop_front();
        }
        return out;
    }

    DashboardSummarySnapshot DashboardRuntime::get_summary_snapshot() const
    {
        std::shared_ptr<const ImmutableDatasetSnapshot> snap;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            snap = published_snapshot_;
        }
        DashboardSummarySnapshot copy = snap ? snap->summary : DashboardSummarySnapshot{};
        const auto mem = core::profiling::capture_process_memory();
        copy.native_rss_bytes = mem.current_rss_bytes;
        copy.native_peak_rss_bytes = mem.peak_rss_bytes;
        copy.native_private_bytes = mem.private_bytes;
        return copy;
    }

    RuntimeQueueStats DashboardRuntime::get_queue_stats() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        RuntimeQueueStats st;
        st.pending_count = pending_queue_.size();
        st.completed_count = completed_queue_.size();
        st.current_generation = authoritative_generation_;
        st.current_revision = authoritative_revision_;
        st.active_job_id = active_job_id_;
        st.dropped_completed_count = dropped_completed_count_;
        st.last_dropped_job_id = last_dropped_job_id_;
        st.command_dedup_capacity = 512U;
        st.command_dedup_is_bounded_window = true;
        st.worker_busy = (active_job_id_ != 0ULL) || !pending_queue_.empty();
        st.paused = paused_;
        st.shutting_down = shutting_down_;
        return st;
    }

    TablePageResult DashboardRuntime::query_table_page(const TableQuerySpec& spec) const
    {
        if (spec.page_size <= 0 || spec.page_size > 500 || spec.offset < 0)
        {
            TablePageResult bad;
            bad.ok = false;
            bad.error = "Invalid page parameters (offset >= 0, page_size in 1..500 required).";
            bad.table_kind = spec.table_kind;
            bad.query_token = spec.query_token;
            return bad;
        }

        std::shared_ptr<const ImmutableDatasetSnapshot> snap;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            snap = published_snapshot_;
        }
        if (!snap || !snap->summary.has_world)
        {
            TablePageResult empty;
            empty.ok = false;
            empty.error = "No active generated world dataset.";
            empty.table_kind = spec.table_kind;
            empty.query_token = spec.query_token;
            return empty;
        }

        if (spec.expected_generation != 0ULL &&
            spec.expected_generation != snap->summary.dataset_generation)
        {
            TablePageResult stale;
            stale.ok = false;
            stale.is_stale = true;
            stale.dataset_generation = snap->summary.dataset_generation;
            stale.state_revision = snap->summary.state_revision;
            stale.query_token = spec.query_token;
            stale.error = "Query expected superseded dataset generation.";
            return stale;
        }
        if (spec.expected_revision != 0ULL &&
            spec.expected_revision != snap->summary.state_revision)
        {
            TablePageResult stale;
            stale.ok = false;
            stale.is_stale = true;
            stale.dataset_generation = snap->summary.dataset_generation;
            stale.state_revision = snap->summary.state_revision;
            stale.query_token = spec.query_token;
            stale.error = "Query expected superseded state revision.";
            return stale;
        }

        if (spec.prefer_sqlite_path && !snap->sqlite_db_path.empty() &&
            (spec.table_kind == EntityTableKind::FinancialRecords ||
             spec.table_kind == EntityTableKind::Movies ||
             spec.table_kind == EntityTableKind::CinemaScreens ||
             spec.table_kind == EntityTableKind::Actors ||
             spec.table_kind == EntityTableKind::Studios))
        {
            return query_sqlite_database(snap, spec);
        }
        return query_native_snapshot(snap, spec);
    }

    bool DashboardRuntime::should_route_query_async(const TableQuerySpec& spec) const
    {
        std::shared_ptr<const ImmutableDatasetSnapshot> snap;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            snap = published_snapshot_;
        }
        if (!snap || !snap->summary.has_world)
        {
            return false;
        }
        std::size_t total_raw = 0U;
        switch (spec.table_kind)
        {
            case EntityTableKind::Studios: total_raw = snap->studios.size(); break;
            case EntityTableKind::Movies: total_raw = snap->world->movies.size(); break;
            case EntityTableKind::Actors: total_raw = snap->world->actors.size(); break;
            case EntityTableKind::Directors: total_raw = snap->world->directors.size(); break;
            case EntityTableKind::CinemaScreens: total_raw = snap->world->screens.size(); break;
            case EntityTableKind::CineBookScreenings:
                total_raw = snap->booking_screenings ? snap->booking_screenings->size() : 0U;
                break;
            case EntityTableKind::BoxOfficeMovies:
                total_raw = snap->box_office_movies ? snap->box_office_movies->size() : 0U;
                break;
            case EntityTableKind::FinancialRecords:
                total_raw = snap->financial_records ? snap->financial_records->size() : 0U;
                break;
            case EntityTableKind::Markets: total_raw = snap->world->markets.size(); break;
        }
        if (total_raw <= 50000U)
        {
            return false;
        }
        const std::string filter_lower = to_lower_copy(spec.filter_text);
        const bool no_filters = (spec.filter_min_value <= 0LL) &&
                                (spec.filter_parent_id == 0LL) &&
                                filter_lower.empty();
        if (no_filters && spec.sort_col == SortColumn::Id && spec.sort_ascending)
        {
            return false;
        }
        if (spec.prefer_sqlite_path && !snap->sqlite_db_path.empty())
        {
            return true;
        }
        {
            std::lock_guard<std::mutex> lock(sort_cache_mutex_);
            if (sort_cache_.generation == snap->summary.dataset_generation &&
                sort_cache_.state_revision == snap->summary.state_revision &&
                sort_cache_.table_kind == spec.table_kind &&
                sort_cache_.sort_col == spec.sort_col &&
                sort_cache_.sort_ascending == spec.sort_ascending &&
                sort_cache_.filter_min == spec.filter_min_value &&
                sort_cache_.filter_parent_id == spec.filter_parent_id &&
                sort_cache_.filter_text == filter_lower)
            {
                return false;
            }
        }
        const std::uint64_t end_off =
            static_cast<std::uint64_t>(std::max<std::int64_t>(0LL, spec.offset)) +
            static_cast<std::uint64_t>(std::max<std::int32_t>(1, spec.page_size));
        return end_off > 512ULL;
    }

    TablePageResult DashboardRuntime::query_native_snapshot(
        const std::shared_ptr<const ImmutableDatasetSnapshot>& snap,
        const TableQuerySpec& spec
    ) const
    {
        const auto q0 = std::chrono::steady_clock::now();
        TablePageResult out;
        out.ok = true;
        out.used_sqlite = false;
        out.is_static_benchmark_fixture = false;
        out.table_kind = spec.table_kind;
        out.dataset_generation = snap->summary.dataset_generation;
        out.state_revision = snap->summary.state_revision;
        out.query_token = spec.query_token;
        out.offset = spec.offset;
        out.page_size = spec.page_size;

        const std::string filter_lower = to_lower_copy(spec.filter_text);
        std::uint64_t filter_num = 0ULL;
        const bool has_num = try_parse_u64_digits(filter_lower, filter_num);

        auto get_row_fields = [&](std::size_t idx, std::int64_t& id, std::int64_t& a,
                                  std::int64_t& b, std::int64_t& c, std::int64_t& d,
                                  std::string* label) -> bool
        {
            switch (spec.table_kind)
            {
                case EntityTableKind::Studios:
                {
                    if (idx >= snap->studios.size()) return false;
                    const auto& s = snap->studios[idx];
                    id = s.id; a = s.cash; b = s.market_id;
                    c = s.active_productions; d = s.completed_productions;
                    if (label) *label = make_entity_label("Studio", s.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL || b == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Studio", s.id, b);
                }
                case EntityTableKind::Movies:
                {
                    if (idx >= snap->world->movies.size()) return false;
                    const auto& m = snap->world->movies[idx];
                    id = m.id; a = m.release_year; b = m.studio_id;
                    c = m.director_id; d = m.lead_actor_id;
                    if (label) *label = make_entity_label("Movie", m.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL || b == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Movie", m.id, b);
                }
                case EntityTableKind::Actors:
                {
                    if (idx >= snap->world->actors.size()) return false;
                    const auto& ac = snap->world->actors[idx];
                    id = ac.id; a = ac.popularity; b = ac.skill;
                    c = ac.market_id; d = ac.skill;
                    if (label) *label = make_entity_label("Actor", ac.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL || c == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Actor", ac.id, c);
                }
                case EntityTableKind::Directors:
                {
                    if (idx >= snap->world->directors.size()) return false;
                    const auto& dr = snap->world->directors[idx];
                    id = dr.id; a = dr.skill; b = dr.popularity;
                    c = dr.market_id; d = dr.popularity;
                    if (label) *label = make_entity_label("Director", dr.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL || c == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Director", dr.id, c);
                }
                case EntityTableKind::CinemaScreens:
                {
                    if (idx >= snap->world->screens.size()) return false;
                    const auto& sc = snap->world->screens[idx];
                    id = sc.id; a = sc.seating_capacity; b = sc.market_id;
                    c = sc.seating_capacity; d = sc.market_id;
                    if (label) *label = make_entity_label("Screen", sc.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL || b == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Screen", sc.id, b);
                }
                case EntityTableKind::CineBookScreenings:
                {
                    if (!snap->booking_screenings || idx >= snap->booking_screenings->size()) return false;
                    const auto& sh = (*snap->booking_screenings)[idx];
                    id = static_cast<std::int64_t>(sh.id);
                    a = sh.tickets_sold; b = sh.movie_id;
                    c = sh.ticket_price_minor; d = sh.gross_booked_minor;
                    if (label) *label = make_entity_label("Show", sh.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL || static_cast<std::int64_t>(sh.market_id) == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Show", sh.id, sh.movie_id);
                }
                case EntityTableKind::BoxOfficeMovies:
                {
                    if (!snap->box_office_movies || idx >= snap->box_office_movies->size()) return false;
                    const auto& bm = (*snap->box_office_movies)[idx];
                    id = bm.movie_id;
                    a = bm.recognized_gross_minor;
                    b = static_cast<std::int64_t>(bm.tickets_sold);
                    c = static_cast<std::int64_t>(bm.settled_screenings);
                    d = bm.opening_day_gross_minor;
                    if (label) *label = make_entity_label("Movie", bm.movie_id);
                    return a >= spec.filter_min_value &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Movie", bm.movie_id);
                }
                case EntityTableKind::FinancialRecords:
                {
                    if (!snap->financial_records || idx >= snap->financial_records->size()) return false;
                    const auto& fr = (*snap->financial_records)[idx];
                    id = fr.id; a = fr.amount_minor; b = fr.record_day;
                    c = fr.kind; d = fr.studio_id;
                    if (label) *label = make_entity_label("FinTx", fr.id);
                    return a >= spec.filter_min_value &&
                           (spec.filter_parent_id == 0LL ||
                            static_cast<std::int64_t>(fr.studio_id) == spec.filter_parent_id) &&
                           matches_text_filter(filter_lower, has_num, filter_num, "FinTx", fr.id, fr.movie_id);
                }
                case EntityTableKind::Markets:
                {
                    if (idx >= snap->world->markets.size()) return false;
                    const auto& mk = snap->world->markets[idx];
                    id = mk.id; a = mk.demand; b = mk.id; c = 0LL; d = 0LL;
                    if (label) *label = make_entity_label("Market", mk.id);
                    return a >= spec.filter_min_value &&
                           matches_text_filter(filter_lower, has_num, filter_num, "Market", mk.id);
                }
            }
            return false;
        };

        std::size_t total_raw = 0U;
        switch (spec.table_kind)
        {
            case EntityTableKind::Studios: total_raw = snap->studios.size(); break;
            case EntityTableKind::Movies: total_raw = snap->world->movies.size(); break;
            case EntityTableKind::Actors: total_raw = snap->world->actors.size(); break;
            case EntityTableKind::Directors: total_raw = snap->world->directors.size(); break;
            case EntityTableKind::CinemaScreens: total_raw = snap->world->screens.size(); break;
            case EntityTableKind::CineBookScreenings:
                total_raw = snap->booking_screenings ? snap->booking_screenings->size() : 0U;
                break;
            case EntityTableKind::BoxOfficeMovies:
                total_raw = snap->box_office_movies ? snap->box_office_movies->size() : 0U;
                break;
            case EntityTableKind::FinancialRecords:
                total_raw = snap->financial_records ? snap->financial_records->size() : 0U;
                break;
            case EntityTableKind::Markets: total_raw = snap->world->markets.size(); break;
        }

        const bool no_filters = (spec.filter_min_value <= 0LL) &&
                                (spec.filter_parent_id == 0LL) &&
                                filter_lower.empty();

        std::vector<std::uint32_t> page_indices;
        if (no_filters && spec.sort_col == SortColumn::Id && spec.sort_ascending)
        {
            out.total_matching = total_raw;
            const std::size_t start_idx =
                (static_cast<std::size_t>(spec.offset) < total_raw)
                    ? static_cast<std::size_t>(spec.offset)
                    : total_raw;
            const std::size_t take = std::min<std::size_t>(
                static_cast<std::size_t>(spec.page_size), total_raw - start_idx);
            page_indices.resize(take);
            std::iota(page_indices.begin(), page_indices.end(), static_cast<std::uint32_t>(start_idx));
        }
        else
        {
            bool cache_hit = false;
            {
                std::lock_guard<std::mutex> lock(sort_cache_mutex_);
                if (sort_cache_.generation == snap->summary.dataset_generation &&
                    sort_cache_.state_revision == snap->summary.state_revision &&
                    sort_cache_.table_kind == spec.table_kind &&
                    sort_cache_.sort_col == spec.sort_col &&
                    sort_cache_.sort_ascending == spec.sort_ascending &&
                    sort_cache_.filter_min == spec.filter_min_value &&
                    sort_cache_.filter_parent_id == spec.filter_parent_id &&
                    sort_cache_.filter_text == filter_lower)
                {
                    out.total_matching = sort_cache_.indices.size();
                    const std::size_t start_idx =
                        (static_cast<std::size_t>(spec.offset) < sort_cache_.indices.size())
                            ? static_cast<std::size_t>(spec.offset)
                            : sort_cache_.indices.size();
                    const std::size_t take = std::min<std::size_t>(
                        static_cast<std::size_t>(spec.page_size), sort_cache_.indices.size() - start_idx);
                    page_indices.assign(
                        sort_cache_.indices.begin() + static_cast<std::ptrdiff_t>(start_idx),
                        sort_cache_.indices.begin() + static_cast<std::ptrdiff_t>(start_idx + take));
                    cache_hit = true;
                }
            }

            if (!cache_hit)
            {
                struct SortPair
                {
                    std::int64_t key = 0LL;
                    std::int64_t id = 0LL;
                    std::uint32_t idx = 0U;
                };
                const bool asc = spec.sort_ascending;
                auto pair_before = [asc](const SortPair& lhs, const SortPair& rhs) noexcept
                {
                    if (lhs.key != rhs.key)
                    {
                        return asc ? (lhs.key < rhs.key) : (lhs.key > rhs.key);
                    }
                    return lhs.id < rhs.id;
                };
                auto extract_key_from_fields = [&](std::int64_t id, std::int64_t a,
                                                   std::int64_t b, std::int64_t c,
                                                   std::int64_t d) noexcept -> std::int64_t
                {
                    switch (spec.sort_col)
                    {
                        case SortColumn::Id: return id;
                        case SortColumn::PrimaryMetric: return a;
                        case SortColumn::SecondaryMetric: return b;
                        case SortColumn::TertiaryMetric: return c;
                        case SortColumn::QuaternaryMetric: return d;
                        default: return id;
                    }
                };

                const std::uint64_t req_end =
                    static_cast<std::uint64_t>(std::max<std::int64_t>(0LL, spec.offset)) +
                    static_cast<std::uint64_t>(std::max<std::int32_t>(1, spec.page_size));

                // Path 3: Bounded L1-cache K-Heap for cold prefix queries on large tables (<= 12 KB)
                if (!spec.build_full_sort_cache && total_raw > 2048U && req_end <= 512ULL)
                {
                    const std::size_t k = static_cast<std::size_t>(req_end);
                    std::vector<SortPair> heap;
                    heap.reserve(k + 1U);
                    std::size_t total_matched = 0U;

                    if (no_filters && spec.table_kind == EntityTableKind::FinancialRecords &&
                        snap->financial_records && spec.sort_col == SortColumn::PrimaryMetric)
                    {
                        // Ultra-tight zero-abstraction scan on 1M FinancialRecord structs
                        const auto& recs = *snap->financial_records;
                        total_matched = recs.size();
                        for (std::size_t i = 0U; i < recs.size(); ++i)
                        {
                            const SortPair cur{recs[i].amount_minor, recs[i].id, static_cast<std::uint32_t>(i)};
                            if (heap.size() < k)
                            {
                                heap.push_back(cur);
                                if (heap.size() == k) std::make_heap(heap.begin(), heap.end(), pair_before);
                            }
                            else if (pair_before(cur, heap.front()))
                            {
                                std::pop_heap(heap.begin(), heap.end(), pair_before);
                                heap.back() = cur;
                                std::push_heap(heap.begin(), heap.end(), pair_before);
                            }
                        }
                    }
                    else
                    {
                        std::int64_t id = 0LL, a = 0LL, b = 0LL, c = 0LL, d = 0LL;
                        for (std::size_t i = 0U; i < total_raw; ++i)
                        {
                            if (!get_row_fields(i, id, a, b, c, d, nullptr))
                            {
                                continue;
                            }
                            ++total_matched;
                            const std::int64_t key = extract_key_from_fields(id, a, b, c, d);
                            const SortPair cur{key, id, static_cast<std::uint32_t>(i)};
                            if (heap.size() < k)
                            {
                                heap.push_back(cur);
                                if (heap.size() == k) std::make_heap(heap.begin(), heap.end(), pair_before);
                            }
                            else if (pair_before(cur, heap.front()))
                            {
                                std::pop_heap(heap.begin(), heap.end(), pair_before);
                                heap.back() = cur;
                                std::push_heap(heap.begin(), heap.end(), pair_before);
                            }
                        }
                    }

                    std::sort(heap.begin(), heap.end(), pair_before);
                    out.total_matching = total_matched;
                    const std::size_t start_idx =
                        std::min<std::size_t>(static_cast<std::size_t>(spec.offset), heap.size());
                    const std::size_t take =
                        std::min<std::size_t>(static_cast<std::size_t>(spec.page_size), heap.size() - start_idx);
                    page_indices.reserve(take);
                    for (std::size_t i = start_idx; i < start_idx + take; ++i)
                    {
                        page_indices.push_back(heap[i].idx);
                    }
                }
                // Path 4: Deep uncached O(N) nth_element + partial_sort slice on >50k tables
                else if (!spec.build_full_sort_cache && total_raw > 50000U)
                {
                    std::vector<SortPair> pairs;
                    if (no_filters) pairs.reserve(total_raw);
                    else pairs.reserve(std::min<std::size_t>(total_raw, 1024U));

                    std::int64_t id = 0LL, a = 0LL, b = 0LL, c = 0LL, d = 0LL;
                    for (std::size_t i = 0U; i < total_raw; ++i)
                    {
                        if (!get_row_fields(i, id, a, b, c, d, nullptr)) continue;
                        pairs.push_back(SortPair{
                            extract_key_from_fields(id, a, b, c, d),
                            id,
                            static_cast<std::uint32_t>(i)
                        });
                    }
                    out.total_matching = pairs.size();
                    const std::size_t start_idx =
                        std::min<std::size_t>(static_cast<std::size_t>(spec.offset), pairs.size());
                    const std::size_t take =
                        std::min<std::size_t>(static_cast<std::size_t>(spec.page_size), pairs.size() - start_idx);
                    if (take > 0U && !(spec.sort_col == SortColumn::Id && spec.sort_ascending))
                    {
                        if (start_idx > 0U)
                        {
                            std::nth_element(
                                pairs.begin(),
                                pairs.begin() + static_cast<std::ptrdiff_t>(start_idx),
                                pairs.end(),
                                pair_before);
                        }
                        std::partial_sort(
                            pairs.begin() + static_cast<std::ptrdiff_t>(start_idx),
                            pairs.begin() + static_cast<std::ptrdiff_t>(start_idx + take),
                            pairs.end(),
                            pair_before);
                    }
                    page_indices.reserve(take);
                    for (std::size_t i = start_idx; i < start_idx + take; ++i)
                    {
                        page_indices.push_back(pairs[i].idx);
                    }
                }
                // Path 5: Full sort & SortCache warm (total_raw <= 50k or async pre-warm)
                else
                {
                    std::vector<std::uint32_t> sorted_indices;
                    if (spec.sort_col == SortColumn::Id && spec.sort_ascending)
                    {
                        sorted_indices.reserve(no_filters ? total_raw : std::min<std::size_t>(total_raw, 1024U));
                        std::int64_t id = 0LL, a = 0LL, b = 0LL, c = 0LL, d = 0LL;
                        for (std::size_t i = 0U; i < total_raw; ++i)
                        {
                            if (get_row_fields(i, id, a, b, c, d, nullptr))
                            {
                                sorted_indices.push_back(static_cast<std::uint32_t>(i));
                            }
                        }
                    }
                    else
                    {
                        std::vector<SortPair> pairs;
                        pairs.reserve(no_filters ? total_raw : std::min<std::size_t>(total_raw, 1024U));
                        std::int64_t id = 0LL, a = 0LL, b = 0LL, c = 0LL, d = 0LL;
                        for (std::size_t i = 0U; i < total_raw; ++i)
                        {
                            if (!get_row_fields(i, id, a, b, c, d, nullptr)) continue;
                            pairs.push_back(SortPair{
                                extract_key_from_fields(id, a, b, c, d),
                                id,
                                static_cast<std::uint32_t>(i)
                            });
                        }
                        std::sort(pairs.begin(), pairs.end(), pair_before);
                        sorted_indices.resize(pairs.size());
                        for (std::size_t i = 0U; i < pairs.size(); ++i)
                        {
                            sorted_indices[i] = pairs[i].idx;
                        }
                    }

                    out.total_matching = sorted_indices.size();
                    const std::size_t start_idx =
                        std::min<std::size_t>(static_cast<std::size_t>(spec.offset), sorted_indices.size());
                    const std::size_t take = std::min<std::size_t>(
                        static_cast<std::size_t>(spec.page_size), sorted_indices.size() - start_idx);
                    page_indices.assign(
                        sorted_indices.begin() + static_cast<std::ptrdiff_t>(start_idx),
                        sorted_indices.begin() + static_cast<std::ptrdiff_t>(start_idx + take));

                    if (sorted_indices.size() <= 1000000U)
                    {
                        std::lock_guard<std::mutex> lock(sort_cache_mutex_);
                        sort_cache_.generation = snap->summary.dataset_generation;
                        sort_cache_.state_revision = snap->summary.state_revision;
                        sort_cache_.table_kind = spec.table_kind;
                        sort_cache_.sort_col = spec.sort_col;
                        sort_cache_.sort_ascending = spec.sort_ascending;
                        sort_cache_.filter_min = spec.filter_min_value;
                        sort_cache_.filter_parent_id = spec.filter_parent_id;
                        sort_cache_.filter_text = filter_lower;
                        sort_cache_.indices = std::move(sorted_indices);
                    }
                }
            }
        }

        const std::size_t take = page_indices.size();
        out.col_ids.reserve(take);
        out.col_a.reserve(take);
        out.col_b.reserve(take);
        out.col_c.reserve(take);
        out.col_d.reserve(take);
        out.col_labels.reserve(take);

        for (std::uint32_t row_idx : page_indices)
        {
            std::int64_t id = 0LL, a = 0LL, b = 0LL, c = 0LL, d = 0LL;
            std::string label;
            (void)get_row_fields(row_idx, id, a, b, c, d, &label);
            out.col_ids.push_back(id);
            out.col_a.push_back(a);
            out.col_b.push_back(b);
            out.col_c.push_back(c);
            out.col_d.push_back(d);
            out.col_labels.push_back(std::move(label));
        }

        out.row_count = static_cast<std::int32_t>(out.col_ids.size());
        out.backend_query_ms = elapsed_ms(q0, std::chrono::steady_clock::now());
        return out;
    }

    TablePageResult DashboardRuntime::query_sqlite_database(
        const std::shared_ptr<const ImmutableDatasetSnapshot>& snap,
        const TableQuerySpec& spec
    ) const
    {
        const auto q0 = std::chrono::steady_clock::now();
        TablePageResult out;
        out.used_sqlite = true;
        out.is_static_benchmark_fixture = snap->summary.sqlite_is_static_benchmark_fixture;
        out.table_kind = spec.table_kind;
        out.dataset_generation = snap->summary.sqlite_snapshot_generation;
        out.state_revision = snap->summary.sqlite_snapshot_revision;
        out.query_token = spec.query_token;
        out.offset = spec.offset;
        out.page_size = spec.page_size;

        persistence::sqlite::SqliteConnection conn;
        if (!conn.open(snap->sqlite_db_path, false))
        {
            out.ok = false;
            out.error = "SQLite read-only open failed: " + conn.last_error();
            return out;
        }
        (void)conn.execute("PRAGMA busy_timeout = 5000;");
        (void)conn.execute("PRAGMA query_only = ON;");

        const char* table_name = "studio";
        const char* col_a_expr = "cash";
        const char* col_b_expr = "market_id";
        const char* col_c_expr = "0";
        const char* col_d_expr = "0";
        const char* min_col = "cash";
        const char* parent_col = "market_id";
        const char* prefix = "Studio";

        if (spec.table_kind == EntityTableKind::Movies)
        {
            table_name = "movie";
            col_a_expr = "release_year"; col_b_expr = "studio_id";
            col_c_expr = "director_id"; col_d_expr = "lead_actor_id";
            min_col = "release_year"; parent_col = "studio_id"; prefix = "Movie";
        }
        else if (spec.table_kind == EntityTableKind::Actors)
        {
            table_name = "actor";
            col_a_expr = "popularity"; col_b_expr = "skill";
            col_c_expr = "market_id"; col_d_expr = "skill";
            min_col = "popularity"; parent_col = "market_id"; prefix = "Actor";
        }
        else if (spec.table_kind == EntityTableKind::CinemaScreens)
        {
            table_name = "cinema_screen";
            col_a_expr = "seating_capacity"; col_b_expr = "market_id";
            col_c_expr = "seating_capacity"; col_d_expr = "market_id";
            min_col = "seating_capacity"; parent_col = "market_id"; prefix = "Screen";
        }
        else if (spec.table_kind == EntityTableKind::FinancialRecords)
        {
            table_name = "financial_record";
            col_a_expr = "amount_minor"; col_b_expr = "record_day";
            col_c_expr = "kind"; col_d_expr = "studio_id";
            min_col = "amount_minor"; parent_col = "studio_id"; prefix = "FinTx";
        }

        const char* order_expr = "id";
        if (spec.sort_col == SortColumn::PrimaryMetric) order_expr = col_a_expr;
        else if (spec.sort_col == SortColumn::SecondaryMetric) order_expr = col_b_expr;
        else if (spec.sort_col == SortColumn::TertiaryMetric) order_expr = col_c_expr;
        else if (spec.sort_col == SortColumn::QuaternaryMetric) order_expr = col_d_expr;

        const char* dir = spec.sort_ascending ? "ASC" : "DESC";

        std::string where_clause;
        int bind_min_idx = 0;
        int bind_parent_idx = 0;
        int next_idx = 1;
        if (spec.filter_min_value > 0LL)
        {
            bind_min_idx = next_idx++;
            where_clause = " WHERE " + std::string(min_col) + " >= ?" + std::to_string(bind_min_idx);
        }
        if (spec.filter_parent_id != 0LL)
        {
            bind_parent_idx = next_idx++;
            where_clause += where_clause.empty() ? " WHERE " : " AND ";
            where_clause += std::string(parent_col) + " = ?" + std::to_string(bind_parent_idx);
        }
        const int lim_idx = next_idx++;
        const int off_idx = next_idx++;

        const std::string count_sql =
            "SELECT COUNT(*) FROM " + std::string(table_name) + where_clause + ";";
        auto count_stmt = conn.prepare(count_sql.c_str());
        if (!count_stmt.is_valid())
        {
            out.ok = false;
            out.error = "Count prepare failed: " + conn.last_error();
            return out;
        }
        if (bind_min_idx > 0) (void)count_stmt.bind_int64(bind_min_idx, spec.filter_min_value);
        if (bind_parent_idx > 0) (void)count_stmt.bind_int64(bind_parent_idx, spec.filter_parent_id);
        {
            bool has_row = false;
            bool done = false;
            if (count_stmt.step(has_row, done) && has_row)
            {
                const std::int64_t total_val = count_stmt.column_int64(0);
                if (total_val >= 0LL)
                {
                    out.total_matching = static_cast<std::uint64_t>(total_val);
                }
            }
        }

        const std::string select_sql =
            "SELECT id, " + std::string(col_a_expr) + ", " + std::string(col_b_expr) + ", " +
            std::string(col_c_expr) + ", " + std::string(col_d_expr) + " FROM " +
            std::string(table_name) + where_clause +
            " ORDER BY " + std::string(order_expr) + " " + std::string(dir) +
            ", id ASC LIMIT ?" + std::to_string(lim_idx) + " OFFSET ?" + std::to_string(off_idx) + ";";

        auto sel_stmt = conn.prepare(select_sql.c_str());
        if (!sel_stmt.is_valid())
        {
            out.ok = false;
            out.error = "Select prepare failed: " + conn.last_error();
            return out;
        }
        if (bind_min_idx > 0) (void)sel_stmt.bind_int64(bind_min_idx, spec.filter_min_value);
        if (bind_parent_idx > 0) (void)sel_stmt.bind_int64(bind_parent_idx, spec.filter_parent_id);
        (void)sel_stmt.bind_int64(lim_idx, spec.page_size);
        (void)sel_stmt.bind_int64(off_idx, spec.offset);

        while (true)
        {
            bool has_row = false;
            bool done = false;
            if (!sel_stmt.step(has_row, done))
            {
                out.ok = false;
                out.error = "SQLite step failed: " + sel_stmt.last_error();
                break;
            }
            if (done)
            {
                out.ok = true;
                break;
            }
            if (has_row)
            {
                const std::int64_t id = sel_stmt.column_int64(0);
                const std::int64_t a = sel_stmt.column_int64(1);
                const std::int64_t b = sel_stmt.column_int64(2);
                const std::int64_t c = sel_stmt.column_int64(3);
                const std::int64_t d = sel_stmt.column_int64(4);
                out.col_ids.push_back(id);
                out.col_a.push_back(a);
                out.col_b.push_back(b);
                out.col_c.push_back(c);
                out.col_d.push_back(d);
                out.col_labels.push_back(make_entity_label(prefix, static_cast<std::uint64_t>(id)));
            }
        }
        conn.close();
        out.row_count = static_cast<std::int32_t>(out.col_ids.size());
        out.backend_query_ms = elapsed_ms(q0, std::chrono::steady_clock::now());
        return out;
    }

    ParityVerificationReport DashboardRuntime::verify_native_sqlite_parity(
        const TableQuerySpec& spec
    ) const
    {
        ParityVerificationReport rep;
        TableQuerySpec nat_spec = spec;
        nat_spec.prefer_sqlite_path = false;
        nat_spec.filter_text.clear();

        TableQuerySpec sql_spec = nat_spec;
        sql_spec.prefer_sqlite_path = true;

        std::shared_ptr<const ImmutableDatasetSnapshot> snap;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            snap = published_snapshot_;
        }
        if (!snap || !snap->summary.has_world || snap->sqlite_db_path.empty())
        {
            rep.ok = false;
            rep.error = "Requires active world and populated SQLite benchmark DB.";
            return rep;
        }
        rep.native_page = query_native_snapshot(snap, nat_spec);
        rep.sqlite_page = query_sqlite_database(snap, sql_spec);
        if (!rep.native_page.ok || !rep.sqlite_page.ok)
        {
            rep.ok = false;
            rep.error = !rep.native_page.ok ? rep.native_page.error : rep.sqlite_page.error;
            return rep;
        }
        if (spec.table_kind == EntityTableKind::Studios &&
            snap->summary.sim_day != snap->summary.sqlite_snapshot_sim_day)
        {
            rep.ok = true;
            rep.exact_match = false;
            rep.error = "SQLite studio table represents static fixture from sim_day=" +
                        std::to_string(snap->summary.sqlite_snapshot_sim_day) +
                        " while live in-memory simulation is at sim_day=" +
                        std::to_string(snap->summary.sim_day) + ".";
            return rep;
        }
        rep.ok = true;
        rep.exact_match =
            (rep.native_page.total_matching == rep.sqlite_page.total_matching) &&
            (rep.native_page.col_ids == rep.sqlite_page.col_ids) &&
            (rep.native_page.col_a == rep.sqlite_page.col_a) &&
            (rep.native_page.col_b == rep.sqlite_page.col_b) &&
            (rep.native_page.col_c == rep.sqlite_page.col_c) &&
            (rep.native_page.col_d == rep.sqlite_page.col_d);
        if (!rep.exact_match)
        {
            rep.error = "Row or total mismatch between native snapshot and SQLite reader query.";
        }
        return rep;
    }

    ReferenceFingerprintCheck DashboardRuntime::verify_reference_fingerprints() const
    {
        ReferenceFingerprintCheck chk;
        const auto snap = get_summary_snapshot();
        chk.has_world = snap.has_world;
        chk.actual_world_fp = snap.world_fingerprint;
        chk.expected_world_fp = expected_world_fp_for_preset(snap.world_preset, snap.seed);
        chk.world_match = chk.has_world && (chk.expected_world_fp != 0ULL &&
                          chk.actual_world_fp == chk.expected_world_fp);

        chk.has_sim = snap.has_simulation;
        chk.actual_sim_fp = snap.sim_fingerprint;
        chk.expected_sim_fp = expected_sim_fp_for_preset(
            snap.world_preset, snap.seed, snap.sim_day, snap.sustained_mode);
        chk.sim_match = chk.has_sim && (chk.expected_sim_fp != 0ULL &&
                        chk.actual_sim_fp == chk.expected_sim_fp);

        chk.has_booking = snap.has_booking;
        chk.actual_booking_fp = snap.booking_fingerprint;
        chk.booking_match = chk.has_booking && (chk.actual_booking_fp != 0ULL);

        std::uint32_t part_reqs = 0U;
        if (snap.world_preset == WorldPreset::MVP) part_reqs = 10000U;
        else if (snap.world_preset == WorldPreset::Medium) part_reqs = 100000U;
        else if (snap.world_preset == WorldPreset::Stress) part_reqs = 1000000U;
        chk.has_box_office = snap.has_box_office;
        chk.actual_box_office_fp = snap.box_office_fingerprint;
        chk.expected_box_office_fp = expected_bo_fp_for_preset(
            snap.world_preset, snap.seed, part_reqs, 1U);
        chk.box_office_match = chk.has_box_office && (chk.expected_box_office_fp != 0ULL &&
                               chk.actual_box_office_fp == chk.expected_box_office_fp);
        return chk;
    }
}
