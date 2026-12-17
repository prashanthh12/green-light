#include "career_runtime.h"

#include "../../core/platform/utf8_path.h"
#include <chrono>
#include <future>
#include <utility>

namespace greenlight::application::career
{
    namespace pc = persistence::career;

    const char* career_job_kind_name(CareerJobKind kind) noexcept
    {
        switch (kind)
        {
        case CareerJobKind::Create: return "create";
        case CareerJobKind::Open: return "open";
        case CareerJobKind::Close: return "close";
        case CareerJobKind::Command: return "command";
        case CareerJobKind::Export: return "export";
        case CareerJobKind::Import: return "import";
        }
        return "unknown";
    }

    CareerRuntime::CareerRuntime(std::filesystem::path careers_root)
        : root_(std::move(careers_root)), service_(std::make_unique<CareerService>(root_))
    {
        worker_ = std::thread([this]() { worker_loop(); });
    }

    CareerRuntime::~CareerRuntime()
    {
        shutdown();
    }

    std::uint64_t CareerRuntime::submit(CareerJob job)
    {
        std::uint64_t id = 0ULL;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_ || pending_.size() >= kMaxPending) return 0ULL;
            id = next_id_++;
            pending_.push_back(Pending{id, std::move(job)});
        }
        cv_.notify_one();
        return id;
    }

    std::vector<CareerJobResult> CareerRuntime::poll(std::size_t max_count)
    {
        std::vector<CareerJobResult> out;
        std::lock_guard<std::mutex> lock(mutex_);
        while (!completed_.empty() && out.size() < max_count)
        {
            out.push_back(std::move(completed_.front()));
            completed_.pop_front();
        }
        return out;
    }

    void CareerRuntime::request_cancel() noexcept
    {
        cancel_.store(true, std::memory_order_relaxed);
    }

    void CareerRuntime::shutdown()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_ && !worker_.joinable()) return;
            stopping_ = true;
        }
        cancel_.store(true, std::memory_order_relaxed);
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard<std::mutex> lock(reader_mutex_);
        reader_.close();
        reader_uuid_.clear();
    }

    CareerRuntimeSnapshot CareerRuntime::snapshot() const
    {
        std::lock_guard<std::mutex> lock(snapshot_mutex_);
        return snapshot_;
    }

    pc::QueryPage CareerRuntime::page(const pc::PageRequest& request)
    {
        std::string uuid;
        {
            std::lock_guard<std::mutex> lock(snapshot_mutex_);
            uuid = published_uuid_;
        }
        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (uuid.empty())
        {
            reader_.close();
            reader_uuid_.clear();
            pc::QueryPage none;
            none.error = "No career is open.";
            return none;
        }
        if (reader_uuid_ != uuid || !reader_.is_open())
        {
            reader_.close();
            reader_uuid_.clear();
            const std::filesystem::path db = root_ / uuid / "career.sqlite3";
            if (!reader_.open(core::platform::utf8_from_path(db), false) || !reader_.execute("PRAGMA query_only=1;") ||
                !reader_.execute("PRAGMA busy_timeout=2000;"))
            {
                pc::QueryPage failed;
                failed.error = "Unable to open read connection: " + reader_.last_error();
                reader_.close();
                return failed;
            }
            reader_uuid_ = uuid;
        }
        return pc::query_page(reader_, request);
    }

    bool CareerRuntime::run_on_worker(const std::function<void(CareerService&)>& fn)
    {
        auto done = std::make_shared<std::promise<void>>();
        std::future<void> finished = done->get_future();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return false;
            worker_calls_.push_back([fn, done](CareerService& service) {
                fn(service);
                done->set_value();
            });
        }
        cv_.notify_one();
        finished.wait();
        return true;
    }

    void CareerRuntime::publish_snapshot(bool busy, const std::string& running)
    {
        CareerRuntimeSnapshot next;
        next.busy = busy;
        next.running_job = running;
        next.open = service_->is_open();
        if (next.open)
        {
            std::string ignored;
            if (!service_->summary(next.summary, &ignored)) next.summary = pc::CareerSummary();
            next.progress_minute = next.summary.current_minute;
        }
        std::lock_guard<std::mutex> lock(snapshot_mutex_);
        snapshot_ = std::move(next);
        published_uuid_ = service_->is_open() ? service_->open_uuid() : std::string();
    }

    void CareerRuntime::worker_loop()
    {
        for (;;)
        {
            Pending job;
            std::function<void(CareerService&)> call;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return stopping_ || !pending_.empty() || !worker_calls_.empty(); });
                if (!worker_calls_.empty())
                {
                    call = std::move(worker_calls_.front());
                    worker_calls_.pop_front();
                }
                else if (!pending_.empty() && !stopping_)
                {
                    job = std::move(pending_.front());
                    pending_.pop_front();
                }
                else if (stopping_)
                {
                    break;
                }
            }

            if (call)
            {
                call(*service_);
                publish_snapshot(false, std::string());
                continue;
            }

            CareerJobResult result = run_job(job.id, job.job);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                // Bounded: Godot polls every frame, so dropping the oldest result is a last resort.
                if (completed_.size() >= kMaxCompleted) completed_.pop_front();
                completed_.push_back(std::move(result));
            }
        }

        // Drain unexecuted calls so no caller of run_on_worker waits forever.
        std::deque<std::function<void(CareerService&)>> leftover;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            leftover.swap(worker_calls_);
        }
        for (auto& call : leftover) call(*service_);

        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            reader_.close();
            reader_uuid_.clear();
        }
        service_->close_career();
        publish_snapshot(false, std::string());
    }

    CareerJobResult CareerRuntime::run_job(std::uint64_t id, const CareerJob& job)
    {
        const auto started = std::chrono::steady_clock::now();
        CareerJobResult result;
        result.job_id = id;
        result.kind = job.kind;

        // A cancel only targets work that is running; a fresh job starts clean.
        cancel_.store(false, std::memory_order_relaxed);
        publish_snapshot(true, career_job_kind_name(job.kind));

        // Lifecycle jobs replace or rename the database file: release the UI
        // reader first (Windows cannot rename over an open file).
        if (job.kind != CareerJobKind::Command)
        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            reader_.close();
            reader_uuid_.clear();
        }

        std::string error;
        switch (job.kind)
        {
        case CareerJobKind::Create:
        {
            std::string uuid;
            result.ok = service_->create_career(job.setup, uuid, &error);
            result.uuid = uuid;
            break;
        }
        case CareerJobKind::Open:
            result.ok = service_->open_career(job.uuid, &error);
            result.uuid = job.uuid;
            break;
        case CareerJobKind::Close:
            service_->close_career();
            result.ok = true;
            break;
        case CareerJobKind::Command:
        {
            const AdvanceProgress progress = [this](std::int64_t reached, std::int64_t events) {
                std::lock_guard<std::mutex> lock(snapshot_mutex_);
                snapshot_.progress_minute = reached;
                snapshot_.progress_events = events;
            };
            result.command = service_->execute(job.command, &cancel_, progress);
            result.ok = result.command.ok;
            result.status = result.command.status;
            result.error_code = result.command.error_code;
            error = result.command.error;
            result.uuid = service_->open_uuid();
            break;
        }
        case CareerJobKind::Export:
            result.ok = service_->export_career(job.path, &error);
            result.uuid = service_->open_uuid();
            break;
        case CareerJobKind::Import:
        {
            const ImportResult imported = service_->import_career(job.path, job.replace_existing);
            result.ok = imported.ok;
            result.uuid = imported.uuid;
            error = imported.error;
            break;
        }
        }

        if (result.status.empty()) result.status = result.ok ? "completed" : "failed";
        result.error = error;
        cancel_.store(false, std::memory_order_relaxed);
        publish_snapshot(false, std::string());
        result.elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        return result;
    }
}
