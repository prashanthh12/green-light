#ifndef GREENLIGHT_PERSISTENCE_CAREER_CAREER_SCHEMA_H
#define GREENLIGHT_PERSISTENCE_CAREER_CAREER_SCHEMA_H

#include "../sqlite/sqlite_connection.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace greenlight::persistence::career
{
    /** One numbered, reviewed schema migration (see database/migrations/). */
    struct Migration
    {
        int version = 0;
        std::string name;
        std::string checksum; // FNV-1a 64 hex of the LF-normalised SQL text
        std::string sql;
    };

    /** Real-world UTC time (ISO-8601) for audit columns; never simulation time. */
    std::string utc_timestamp_now();

    /** Embedded migrations shipped with this engine build, ordered 1..N. */
    const std::vector<Migration>& career_migrations();

    /** Latest schema version this engine can open. */
    int latest_career_schema_version();

    struct MigrationReport
    {
        int from_version = 0;
        int to_version = 0;
        std::vector<int> applied;
        std::string backup_path;
    };

    /**
     * Brings `conn` up to the last migration in `migrations`.
     *
     * - A fresh (empty) database is initialised from version 0.
     * - An existing career database must have a migration_history whose
     *   checksums match the embedded migrations it claims to have applied.
     * - A database newer than this engine is rejected, never downgraded.
     * - Before upgrading an existing database, a backup is written to
     *   `backup_path` (when non-empty) through the SQLite backup API.
     * - Each migration commits its DDL, history row and user_version
     *   atomically; a failure rolls that migration back.
     */
    bool migrate_career_database(
        sqlite::SqliteConnection& conn,
        const std::vector<Migration>& migrations,
        const std::string& backup_path,
        MigrationReport* out_report,
        std::string* error_message
    );

    bool read_user_version(sqlite::SqliteConnection& conn, int& out_version, std::string* error_message);

    /**
     * Verifies applied migration checksums against `migrations` without
     * modifying the database (used when opening and when importing).
     */
    bool verify_migration_history(
        sqlite::SqliteConnection& conn,
        const std::vector<Migration>& migrations,
        int& out_version,
        std::string* error_message
    );

    struct FingerprintOptions
    {
        std::set<std::string> excluded_tables;
        std::set<std::string> excluded_columns; // "table.column"

        /**
         * Canonical world-state fingerprint: excludes real-time stamps, the
         * career UUID, the commit revision counter and client command ids,
         * which identify a save rather than describe its world.
         */
        static FingerprintOptions world_state();
    };

    struct FingerprintReport
    {
        std::uint64_t fingerprint = 0ULL;
        std::uint64_t tables = 0ULL;
        std::uint64_t rows = 0ULL;
    };

    /**
     * Deterministic FNV-1a 64 over every user table in name order, each row in
     * primary-key order, each value with a type tag. Identical worlds hash
     * identically on every platform.
     */
    bool compute_career_fingerprint(
        sqlite::SqliteConnection& conn,
        const FingerprintOptions& options,
        FingerprintReport& out_report,
        std::string* error_message
    );

    struct CareerFileCheck
    {
        bool ok = false;
        int schema_version = 0;
        std::string career_uuid;
        std::string display_name;
        std::int64_t current_minute = 0;
        std::uint64_t file_bytes = 0ULL;
        std::string error;
    };

    inline constexpr std::uint64_t kMaxCareerFileBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;

    /**
     * Read-only validation of a career database file before it is activated:
     * size bound, SQLite header, integrity_check, foreign_key_check, supported
     * schema version with matching migration checksums, singleton career row
     * and ledger/identity invariants. Never executes SQL from the file.
     */
    CareerFileCheck validate_career_file(const std::string& path);
    /** The same for a career that is open already: pages, references, tables, books and events. */
    CareerFileCheck validate_career_content(sqlite::SqliteConnection& conn);
}

#endif
