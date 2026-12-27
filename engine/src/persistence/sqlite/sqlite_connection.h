#ifndef GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_CONNECTION_H
#define GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_CONNECTION_H

#include "sqlite_statement.h"
#include "sqlite3.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace greenlight::persistence::sqlite
{
    struct SqlitePragmaConfig
    {
        std::int64_t foreign_keys = 0;
        std::string journal_mode;
        std::int64_t synchronous = -1;
        std::int64_t page_size = 0;
        std::int64_t cache_size = 0;
        std::int64_t page_count = 0;
    };

    /**
     * Where the library puts temporary files, except on Windows, where every account has a folder for them. Counts
     * once, for the whole program, and before anything else uses the library.
     */
    void keep_temporary_files_in(const std::string& folder) noexcept;

    /**
     * Non-copyable, movable RAII wrapper around an on-disk sqlite3 connection.
     * It has no lock of its own: only one thread may use a connection at any time.
     */
    class SqliteConnection
    {
    public:
        SqliteConnection() noexcept = default;
        ~SqliteConnection() noexcept;

        SqliteConnection(const SqliteConnection&) = delete;
        SqliteConnection& operator=(const SqliteConnection&) = delete;

        SqliteConnection(SqliteConnection&& other) noexcept;
        SqliteConnection& operator=(SqliteConnection&& other) noexcept;

        bool open(const std::string& path, bool read_write_create = true);
        /**
         * For checking a file from beginning to end: nothing can be written through it. A connection that is
         * read-only will not do, because SQLite leaves out the CHECK constraints there: integrity_check on it
         * calls a file sound whose columns hold values that no column may have.
         */
        bool open_for_check(const std::string& path);
        void close() noexcept;

        bool is_open() const noexcept;
        sqlite3* handle() const noexcept;
        const std::string& last_error() const noexcept;

        bool configure_baseline();
        bool read_effective_pragmas(SqlitePragmaConfig& out_config);

        bool execute(const char* sql);
        SqliteStatement prepare(const char* sql);

        bool query_int64(const char* sql, std::int64_t& out_value);
        bool query_text(const char* sql, std::string& out_value);
        std::vector<std::string> read_compile_options();

        static const char* sqlite_version() noexcept;

        /**
         * Prepared-statement cache for hot paths that run the same SQL many
         * times. acquire_cached returns a reset statement for exclusive use, or
         * nullptr when the SQL is already in use (the caller then prepares its
         * own) or cannot be prepared (see last_error()). Every acquired
         * statement must be handed back with release_cached, which takes the
         * same time however many statements are cached. close() finalizes the
         * cache before closing the database.
         */
        SqliteStatement* acquire_cached(const char* sql);
        void release_cached(SqliteStatement* statement) noexcept;
        std::size_t cached_statement_count() const noexcept { return cache_.size(); }

    private:
        bool open_with(const std::string& path, int mode);

        /** A statement of the cache. acquire_cached hands out its base, so release_cached finds it without a search. */
        struct CachedStatement : SqliteStatement
        {
            explicit CachedStatement(SqliteStatement&& prepared) noexcept : SqliteStatement(std::move(prepared)) {}
            bool busy = false;
            const std::string* text = nullptr; // the key it is cached under
        };

        SqliteStatement prepare_with(const char* sql, unsigned int flags);

        sqlite3* db_ = nullptr;
        std::string last_error_;
        std::unordered_map<std::string, std::unique_ptr<CachedStatement>> cache_;
        /** The last cached statement asked for from each address: most SQL is a literal that is passed again and again. */
        std::array<CachedStatement*, 1024> recent_{};
    };
}

#endif
