#ifndef GREENLIGHT_PERSISTENCE_SQLITE_WAL_CHECKPOINTER_H
#define GREENLIGHT_PERSISTENCE_SQLITE_WAL_CHECKPOINTER_H

#include "sqlite_connection.h"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace greenlight::persistence::sqlite
{
    /**
     * Copies the write-ahead log into the database on a thread of its own
     * (ADR 0007, amendment for T7.1), so that the writer does not wait for the
     * disk each time. A commit is as safe as before: it reaches the log on the
     * disk before the writer goes on. The copy only makes room in the log.
     *
     * The writer never stops writing while it simulates, so the log would grow
     * for ever. At `most_pages` the writer waits for the copy under way and
     * copies the little that is left itself; then the log starts again.
     */
    class WalCheckpointer
    {
    public:
        static constexpr int kCopyPages = 8'000;  // a copy begins once the log holds this many pages (4 KB each)
        static constexpr int kMostPages = 32'000; // the log never holds many more than this

        WalCheckpointer() = default;
        ~WalCheckpointer() { stop(); }
        WalCheckpointer(const WalCheckpointer&) = delete;
        WalCheckpointer& operator=(const WalCheckpointer&) = delete;

        /** Takes over from the writer's own automatic copy. The writer must stay open until stop(). */
        bool start(SqliteConnection& writer, const std::string& path, std::string* error_message, int copy_pages = kCopyPages, int most_pages = kMostPages);

        /** Waits for a copy under way, ends the thread and closes its connection. Call it before the writer closes. */
        void stop() noexcept;

        bool running() const noexcept { return thread_.joinable(); }
        std::int64_t copies();  // made on the thread
        std::int64_t waits();   // times the writer had to wait

    private:
        static int on_commit(void* self, sqlite3* writer, const char* schema, int pages);
        void run();

        SqliteConnection copier_;
        sqlite3* writer_ = nullptr;
        int copy_pages_ = kCopyPages;
        int most_pages_ = kMostPages;

        std::thread thread_;
        std::mutex mutex_; // guards everything below
        std::condition_variable changed_;
        bool wanted_ = false;
        bool copying_ = false;
        bool stopping_ = false;
        std::int64_t copies_ = 0;
        std::int64_t waits_ = 0;
    };
}

#endif
