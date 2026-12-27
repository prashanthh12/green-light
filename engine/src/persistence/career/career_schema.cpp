#include "career_schema.h"

#include "../../core/hash/fnv1a.h"
#include "../../core/platform/utf8_path.h"
#include "../sqlite/sqlite_configuration.h"
#include "../sqlite/sqlite_statement.h"
#include "../sqlite/sqlite_trouble.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <utility>

namespace greenlight::persistence::career
{
    namespace
    {
        struct EmbeddedMigration
        {
            int version;
            const char* name;
            const char* checksum;
            const char* const* chunks;
            unsigned chunk_count;
        };

#include "career_migrations_embedded.inc"

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        std::string quote_ident(const std::string& name)
        {
            std::string out = "\"";
            for (char c : name)
            {
                if (c == '"') out += "\"\"";
                else out += c;
            }
            out += "\"";
            return out;
        }

        bool count_query(sqlite::SqliteConnection& conn, const char* sql, std::int64_t& out)
        {
            return conn.query_int64(sql, out);
        }

        /** Hash of the schema objects (tables, indexes, triggers) in sqlite_master. */
        bool schema_signature(sqlite::SqliteConnection& conn, std::uint64_t& out, std::string* error_message)
        {
            auto stmt = conn.prepare(
                "SELECT type,name,tbl_name,COALESCE(sql,'') FROM sqlite_master "
                "WHERE name NOT LIKE 'sqlite_%' ORDER BY type,name;");
            if (!stmt.is_valid()) return fail(error_message, conn.last_error());
            core::hash::Fnv1a64 h;
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                for (int c = 0; c < 4; ++c) h.add_string(stmt.column_text(c));
            }
            if (!done) return fail(error_message, stmt.last_error());
            out = h.value();
            return true;
        }

        bool expected_schema_signature(int version, std::uint64_t& out, std::string* error_message)
        {
            const auto& all = career_migrations();
            if (version < 1 || version > static_cast<int>(all.size()))
            {
                return fail(error_message, "Unsupported schema version for signature.");
            }
            std::vector<Migration> subset(all.begin(), all.begin() + version);
            sqlite::SqliteConnection mem;
            if (!mem.open(":memory:")) return fail(error_message, mem.last_error());
            if (!mem.execute("PRAGMA foreign_keys=ON;")) return fail(error_message, mem.last_error());
            if (!migrate_career_database(mem, subset, std::string(), nullptr, error_message)) return false;
            return schema_signature(mem, out, error_message);
        }

        bool is_safe_uuid(const std::string& s)
        {
            if (s.size() != 36U) return false;
            for (std::size_t i = 0; i < s.size(); ++i)
            {
                const char c = s[i];
                const bool dash_pos = (i == 8U || i == 13U || i == 18U || i == 23U);
                if (dash_pos)
                {
                    if (c != '-') return false;
                }
                else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                {
                    return false;
                }
            }
            return true;
        }
    }

    std::string utc_timestamp_now()
    {
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm tm_utc{};
#if defined(_WIN32)
        gmtime_s(&tm_utc, &now);
#else
        gmtime_r(&now, &tm_utc);
#endif
        char buf[32] = {};
        std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        return std::string(buf);
    }

    const std::vector<Migration>& career_migrations()
    {
        static const std::vector<Migration> migrations = []()
        {
            std::vector<Migration> out;
            for (const auto& em : kEmbeddedMigrations)
            {
                Migration m;
                m.version = em.version;
                m.name = em.name;
                m.checksum = em.checksum;
                for (unsigned i = 0; i < em.chunk_count; ++i) m.sql += em.chunks[i];
                out.push_back(std::move(m));
            }
            return out;
        }();
        return migrations;
    }

    int latest_career_schema_version()
    {
        const auto& all = career_migrations();
        return all.empty() ? 0 : all.back().version;
    }

    bool read_user_version(sqlite::SqliteConnection& conn, int& out_version, std::string* error_message)
    {
        std::int64_t v = 0;
        if (!conn.query_int64("PRAGMA user_version;", v)) return fail(error_message, conn.last_error());
        if (v < 0 || v > 1000000) return fail(error_message, "Invalid schema user_version.");
        out_version = static_cast<int>(v);
        return true;
    }

    bool verify_migration_history(
        sqlite::SqliteConnection& conn,
        const std::vector<Migration>& migrations,
        int& out_version,
        std::string* error_message
    )
    {
        int version = 0;
        if (!read_user_version(conn, version, error_message)) return false;
        out_version = version;
        if (version == 0) return true;

        const int latest = migrations.empty() ? 0 : migrations.back().version;
        if (version > latest)
        {
            return fail(error_message,
                "This career was played with a newer version of the game (save version " + std::to_string(version) +
                ", this game knows " + std::to_string(latest) + ").");
        }

        std::int64_t has_history = 0;
        if (!count_query(conn,
                "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='migration_history';",
                has_history) || has_history != 1)
        {
            return fail(error_message, "Career database is missing migration_history.");
        }

        auto stmt = conn.prepare("SELECT version,name,checksum FROM migration_history ORDER BY version;");
        if (!stmt.is_valid()) return fail(error_message, conn.last_error());
        int expected = 1;
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            const std::int64_t v = stmt.column_int64(0);
            if (v != expected || expected > version)
            {
                return fail(error_message, "migration_history is not contiguous with user_version.");
            }
            const Migration& m = migrations[static_cast<std::size_t>(expected - 1)];
            if (stmt.column_text(1) != m.name || stmt.column_text(2) != m.checksum)
            {
                return fail(error_message,
                    "Migration " + std::to_string(expected) + " checksum mismatch: the save was created "
                    "by an incompatible schema.");
            }
            ++expected;
        }
        if (!done) return fail(error_message, stmt.last_error());
        if (expected - 1 != version)
        {
            return fail(error_message, "migration_history does not cover user_version.");
        }
        return true;
    }

    bool migrate_career_database(
        sqlite::SqliteConnection& conn,
        const std::vector<Migration>& migrations,
        const std::string& backup_path,
        MigrationReport* out_report,
        std::string* error_message
    )
    {
        if (!conn.is_open()) return fail(error_message, "Database is not open.");
        for (std::size_t i = 0; i < migrations.size(); ++i)
        {
            if (migrations[i].version != static_cast<int>(i) + 1)
            {
                return fail(error_message, "Migrations must be numbered contiguously from 1.");
            }
        }

        int current = 0;
        if (!verify_migration_history(conn, migrations, current, error_message)) return false;

        if (current == 0)
        {
            std::int64_t objects = 0;
            if (!count_query(conn, "SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%';", objects))
            {
                return fail(error_message, conn.last_error());
            }
            if (objects != 0)
            {
                return fail(error_message, "Database is not empty and is not a Greenlight career database.");
            }
        }

        MigrationReport report;
        report.from_version = current;
        const int target = migrations.empty() ? 0 : migrations.back().version;

        if (current > 0 && current < target && !backup_path.empty())
        {
            std::string backup_error;
            if (!sqlite::backup_sqlite_database(conn, backup_path, &backup_error))
            {
                return fail(error_message, "Pre-migration backup failed: " + backup_error);
            }
            report.backup_path = backup_path;
        }

        const std::string applied_at = utc_timestamp_now();
        for (const Migration& m : migrations)
        {
            if (m.version <= current) continue;

            if (!conn.execute("BEGIN IMMEDIATE;")) return fail(error_message, conn.last_error());
            auto abort = [&](const std::string why) // a copy: undoing clears the connection's last error
            {
                conn.execute("ROLLBACK;");
                return fail(error_message, "Migration " + std::to_string(m.version) + "_" + m.name + " failed: " + why);
            };

            if (m.version == 1 &&
                !conn.execute(
                    "CREATE TABLE migration_history("
                    "version INTEGER PRIMARY KEY, name TEXT NOT NULL, checksum TEXT NOT NULL, "
                    "applied_at_utc TEXT NOT NULL);"))
            {
                return abort(conn.last_error());
            }
            if (!conn.execute(m.sql.c_str())) return abort(conn.last_error());

            auto ins = conn.prepare(
                "INSERT INTO migration_history(version,name,checksum,applied_at_utc) VALUES(?,?,?,?);");
            if (!ins.is_valid() ||
                !ins.bind_int64(1, m.version) ||
                !ins.bind_text(2, m.name) ||
                !ins.bind_text(3, m.checksum) ||
                !ins.bind_text(4, applied_at) ||
                !ins.step_done())
            {
                return abort(ins.is_valid() ? ins.last_error() : conn.last_error());
            }

            const std::string pragma = "PRAGMA user_version=" + std::to_string(m.version) + ";";
            if (!conn.execute(pragma.c_str())) return abort(conn.last_error());
            if (!conn.execute("COMMIT;")) return abort(conn.last_error());
            report.applied.push_back(m.version);
            current = m.version;
        }

        report.to_version = current;
        if (out_report != nullptr) *out_report = std::move(report);
        return true;
    }

    FingerprintOptions FingerprintOptions::world_state()
    {
        FingerprintOptions o;
        o.excluded_tables = {"migration_history", "processed_command"};
        o.excluded_columns = {
            "career.uuid",
            "career.revision",
            "career.created_at_utc",
            "decision.command_id",
        };
        return o;
    }

    bool compute_career_fingerprint(
        sqlite::SqliteConnection& conn,
        const FingerprintOptions& options,
        FingerprintReport& out_report,
        std::string* error_message
    )
    {
        std::vector<std::string> tables;
        {
            auto stmt = conn.prepare(
                "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' ORDER BY name;");
            if (!stmt.is_valid()) return fail(error_message, conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row) tables.push_back(stmt.column_text(0));
            if (!done) return fail(error_message, stmt.last_error());
        }

        core::hash::Fnv1a64 h;
        FingerprintReport report;
        for (const std::string& table : tables)
        {
            if (options.excluded_tables.count(table) != 0U) continue;

            struct Col
            {
                std::string name;
                int pk;
            };
            std::vector<Col> cols;
            {
                const std::string sql = "PRAGMA table_info(" + quote_ident(table) + ");";
                auto stmt = conn.prepare(sql.c_str());
                if (!stmt.is_valid()) return fail(error_message, conn.last_error());
                bool has_row = false;
                bool done = false;
                while (stmt.step(has_row, done) && has_row)
                {
                    cols.push_back(Col{stmt.column_text(1), static_cast<int>(stmt.column_int64(5))});
                }
                if (!done) return fail(error_message, stmt.last_error());
            }

            std::vector<Col> pk_cols;
            for (const Col& c : cols) if (c.pk > 0) pk_cols.push_back(c);
            std::sort(pk_cols.begin(), pk_cols.end(), [](const Col& a, const Col& b) { return a.pk < b.pk; });

            std::string select;
            std::vector<std::string> included;
            for (const Col& c : cols)
            {
                if (options.excluded_columns.count(table + "." + c.name) != 0U) continue;
                included.push_back(c.name);
                if (!select.empty()) select += ",";
                select += quote_ident(c.name);
            }
            if (included.empty()) continue;

            std::string order;
            for (const Col& c : pk_cols)
            {
                if (!order.empty()) order += ",";
                order += quote_ident(c.name);
            }
            if (order.empty()) order = "rowid";

            const std::string sql = "SELECT " + select + " FROM " + quote_ident(table) + " ORDER BY " + order + ";";
            auto stmt = conn.prepare(sql.c_str());
            if (!stmt.is_valid()) return fail(error_message, conn.last_error());

            h.add_string(table);
            for (const std::string& name : included) h.add_string(name);

            bool has_row = false;
            bool done = false;
            const int ncols = static_cast<int>(included.size());
            while (stmt.step(has_row, done) && has_row)
            {
                ++report.rows;
                h.add_byte(0xA5U);
                for (int c = 0; c < ncols; ++c)
                {
                    const int type = stmt.column_type(c);
                    h.add_byte(static_cast<std::uint8_t>(type));
                    switch (type)
                    {
                    case SQLITE_INTEGER:
                        h.add_i64(stmt.column_int64(c));
                        break;
                    case SQLITE_TEXT:
                        h.add_string(stmt.column_text(c));
                        break;
                    case SQLITE_BLOB:
                        h.add_string(stmt.column_blob(c));
                        break;
                    case SQLITE_FLOAT:
                        // The career schema stores no REAL values; reject rather than
                        // hash a platform-formatted float.
                        return fail(error_message, "Fingerprint encountered REAL value in " + table + ".");
                    default:
                        break; // NULL: the type tag alone
                    }
                }
            }
            if (!done) return fail(error_message, stmt.last_error());
            ++report.tables;
        }

        report.fingerprint = h.value();
        out_report = report;
        return true;
    }

    CareerFileCheck validate_career_file(const std::string& path)
    {
        CareerFileCheck check;
        const auto reject = [&](std::string why)
        {
            check.error = std::move(why);
            return check;
        };

        std::error_code ec;
        const std::filesystem::path p = core::platform::path_from_utf8(path);
        if (path.empty() || !std::filesystem::is_regular_file(p, ec)) return reject("There is no such file.");
        const auto size = std::filesystem::file_size(p, ec);
        if (ec) return reject("Unable to read save file size.");
        check.file_bytes = static_cast<std::uint64_t>(size);
        if (size < 512U) return reject("This file is not a career of this game.");
        if (static_cast<std::uint64_t>(size) > kMaxCareerFileBytes) return reject("The file is larger than any career can be.");

        {
            std::ifstream in(p, std::ios::binary);
            char header[16] = {};
            in.read(header, 16);
            if (!in || std::string(header, 16) != std::string("SQLite format 3\0", 16))
            {
                return reject("This file is not a career of this game.");
            }
        }

        sqlite::SqliteConnection conn;
        if (!conn.open_for_check(path)) return reject("Unable to open save file: " + conn.last_error());
        // Untrusted file: never let its schema (views/triggers) invoke functions.
        if (!conn.execute("PRAGMA trusted_schema=OFF;")) return reject("Unable to harden save file connection.");
        const std::uint64_t bytes = check.file_bytes;
        check = validate_career_content(conn);
        check.file_bytes = bytes;
        return check;
    }

    CareerFileCheck validate_career_content(sqlite::SqliteConnection& conn)
    {
        CareerFileCheck check;
        const auto reject = [&](std::string why)
        {
            check.ok = false;
            check.error = std::move(why);
            return check;
        };
        const auto damaged = [&](std::string why)
        {
            sqlite::note_trouble(sqlite::Trouble::Damaged);
            return reject(std::move(why));
        };

        std::string integrity;
        if (!conn.query_text("PRAGMA integrity_check(1);", integrity) || integrity != "ok")
        {
            return damaged("Save file failed integrity_check: " + integrity);
        }

        {
            auto fk = conn.prepare("PRAGMA foreign_key_check;");
            bool has_row = false;
            bool done = false;
            if (!fk.is_valid() || !fk.step(has_row, done)) return reject("Unable to run foreign_key_check.");
            if (has_row) return damaged("Save file has foreign key violations.");
        }

        std::string err;
        int version = 0;
        if (!verify_migration_history(conn, career_migrations(), version, &err)) return reject(err);
        if (version < 1) return reject("This file is not a career of this game.");
        check.schema_version = version;

        std::uint64_t actual_sig = 0ULL;
        std::uint64_t expected_sig = 0ULL;
        if (!schema_signature(conn, actual_sig, &err)) return reject(err);
        if (!expected_schema_signature(version, expected_sig, &err)) return reject(err);
        if (actual_sig != expected_sig) return damaged("Save file schema objects do not match its declared version.");

        {
            auto stmt = conn.prepare(
                "SELECT c.uuid,c.display_name,c.current_minute,c.player_company_id,"
                "(SELECT is_player FROM company WHERE id=c.player_company_id) "
                "FROM career c WHERE c.id=1;");
            bool has_row = false;
            bool done = false;
            if (!stmt.is_valid() || !stmt.step(has_row, done) || !has_row) return damaged("Save file has no career record.");
            check.career_uuid = stmt.column_text(0);
            check.display_name = stmt.column_text(1);
            check.current_minute = stmt.column_int64(2);
            if (stmt.column_int64(4) != 1) return reject("Career player company is invalid.");
        }
        if (!is_safe_uuid(check.career_uuid)) return reject("Career identifier is malformed.");

        std::int64_t bad = 0;
        if (!conn.query_int64(
                "SELECT count(*) FROM journal_entry e WHERE e.state<>'posted' OR "
                "(SELECT COALESCE(sum(debit_minor),0)-COALESCE(sum(credit_minor),0) FROM journal_line l WHERE l.entry_id=e.id)<>0;",
                bad) || bad != 0)
        {
            return damaged("Save file ledger is unbalanced or has unposted entries.");
        }
        if (check.schema_version >= 16 &&
            (!conn.query_int64(
                 "SELECT (SELECT count(*) FROM (SELECT account_id,sum(debit_minor-credit_minor) AS total FROM journal_line GROUP BY account_id) l LEFT JOIN account_total t ON t.account_id=l.account_id "
                 "WHERE t.balance_minor IS NOT l.total)+(SELECT count(*) FROM account_total t WHERE t.balance_minor<>0 AND NOT EXISTS(SELECT 1 FROM journal_line l WHERE l.account_id=t.account_id));",
                 bad) ||
             bad != 0))
        {
            return damaged("Save file balances do not match its ledger.");
        }
        if (!conn.query_int64(
                "SELECT count(*) FROM scheduled_event, career WHERE state='pending' AND due_minute<career.current_minute;",
                bad) || bad != 0)
        {
            return damaged("Save file has overdue unprocessed events.");
        }
        if (!conn.query_int64("SELECT count(*) FROM company c WHERE NOT EXISTS(SELECT 1 FROM company_role r WHERE r.company_id=c.id);", bad) ||
            bad != 0)
        {
            return damaged("Save file has companies without a role.");
        }

        check.ok = true;
        return check;
    }
}
