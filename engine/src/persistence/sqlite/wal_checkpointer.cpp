#include "wal_checkpointer.h"

#include "sqlite3.h"

namespace greenlight::persistence::sqlite
{
    bool WalCheckpointer::start(SqliteConnection& writer, const std::string& path, std::string* error_message, int copy_pages, int most_pages)
    {
        stop();
        const auto fail = [&](const std::string& why) {
            copier_.close();
            if (error_message != nullptr) *error_message = why;
            return false;
        };
        if (!writer.is_open()) return fail("The writer is not open.");
        // FULL: the pages are on the disk before the log may be written over. A connection finds the log with its first read.
        std::int64_t objects = 0;
        if (!copier_.open(path) || !copier_.execute("PRAGMA synchronous=FULL;") || !copier_.query_int64("SELECT count(*) FROM sqlite_schema;", objects))
        {
            return fail(copier_.last_error());
        }
        copy_pages_ = copy_pages;
        most_pages_ = most_pages;
        wanted_ = copying_ = stopping_ = false;
        copies_ = waits_ = 0;
        thread_ = std::thread([this] { run(); });
        writer_ = writer.handle();
        sqlite3_wal_hook(writer_, &WalCheckpointer::on_commit, this); // replaces the automatic copy of the writer
        return true;
    }

    void WalCheckpointer::stop() noexcept
    {
        if (writer_ != nullptr) sqlite3_wal_hook(writer_, nullptr, nullptr);
        writer_ = nullptr;
        if (thread_.joinable())
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                stopping_ = true;
            }
            changed_.notify_all();
            thread_.join();
        }
        copier_.close();
    }

    std::int64_t WalCheckpointer::copies()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return copies_;
    }

    std::int64_t WalCheckpointer::waits()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return waits_;
    }

    /** Runs on the writer's thread after each commit. A copy that fails costs nothing but room: the log still holds everything, and the next commit asks again. */
    int WalCheckpointer::on_commit(void* self, sqlite3* writer, const char* schema, int pages)
    {
        auto& me = *static_cast<WalCheckpointer*>(self);
        if (pages < me.copy_pages_) return SQLITE_OK;
        std::unique_lock<std::mutex> lock(me.mutex_);
        if (pages < me.most_pages_)
        {
            if (!me.copying_) me.wanted_ = true;
            lock.unlock();
            me.changed_.notify_all();
            return SQLITE_OK;
        }
        ++me.waits_;
        me.wanted_ = false;
        me.changed_.wait(lock, [&me] { return !me.copying_; });
        lock.unlock();
        sqlite3_wal_checkpoint_v2(writer, schema, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
        return SQLITE_OK;
    }

    void WalCheckpointer::run()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (true)
        {
            changed_.wait(lock, [this] { return wanted_ || stopping_; });
            if (stopping_) return;
            wanted_ = false;
            copying_ = true;
            lock.unlock();
            sqlite3_wal_checkpoint_v2(copier_.handle(), "main", SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
            lock.lock();
            copying_ = false;
            ++copies_;
            changed_.notify_all();
        }
    }
}
