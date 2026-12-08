#include "../../src/application/world/world_fingerprint.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/persistence/benchmark/sqlite_benchmark_repository.h"
#include "../../src/persistence/benchmark/transaction/recovery_workloads.h"
#include "../../src/persistence/benchmark/transaction/transaction_fixture.h"
#include "../../src/persistence/benchmark/transaction/transaction_workloads.h"
#include "../../src/persistence/sqlite/sqlite_configuration.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../../src/persistence/sqlite/sqlite_transaction.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace greenlight::persistence::sqlite;
    using namespace greenlight::persistence::benchmark;
    using namespace greenlight::persistence::benchmark::tx;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;

    std::filesystem::path g_test_dir;
    std::string g_exe_path;

    void clean_db(const std::filesystem::path& p) noexcept
    {
        std::error_code ec;
        std::filesystem::remove(p, ec);
        std::filesystem::remove(p.string() + "-journal", ec);
        std::filesystem::remove(p.string() + "-wal", ec);
        std::filesystem::remove(p.string() + "-shm", ec);
    }

    std::string make_db_path(const char* name)
    {
        const auto p = g_test_dir / name;
        clean_db(p);
        return p.string();
    }

    bool seed_atomic_db(
        const char* db_name,
        const SqliteDatabaseConfig& cfg,
        SqliteConnection& conn,
        World& out_world,
        std::int64_t& out_initial_cash_sum,
        std::int64_t min_cash = 10000000LL
    )
    {
        out_world = build_tx_world(WorldConfig::mvp(), 2026U, min_cash);
        out_initial_cash_sum = 0;
        for (const auto& s : out_world.studios) out_initial_cash_sum += s.cash;

        return conn.open(make_db_path(db_name)) &&
               apply_sqlite_configuration(conn, cfg) &&
               create_tx_schema(conn, true) &&
               seed_tx_world(conn, out_world, true) &&
               create_tx_indexes(conn, IndexProfile::CoveringC4Nine, true);
    }

    bool verify_config_effective(const char* file, const SqliteDatabaseConfig& cfg)
    {
        SqliteConnection conn;
        EffectiveSqliteConfig eff;
        if (!conn.open(make_db_path(file)) || !apply_sqlite_configuration(conn, cfg, &eff))
        {
            return false;
        }
        return eff.foreign_keys == 1 &&
               eff.journal_mode == journal_mode_name(cfg.journal_mode) &&
               eff.synchronous == static_cast<std::int64_t>(cfg.synchronous) &&
               eff.page_size == 4096 &&
               eff.cache_size == -2000;
    }

    bool test_tx_001() { return verify_config_effective("tx001.db", SqliteDatabaseConfig::delete_full()); }
    bool test_tx_002() { return verify_config_effective("tx002.db", SqliteDatabaseConfig::delete_extra()); }
    bool test_tx_003() { return verify_config_effective("tx003.db", SqliteDatabaseConfig::wal_full()); }
    bool test_tx_004() { return verify_config_effective("tx004.db", SqliteDatabaseConfig::wal_normal()); }

    bool test_tx_005()
    {
        const std::string p = make_db_path("tx005.db");
        {
            SqliteConnection conn;
            if (!conn.open(p) || !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full()) ||
                !create_tx_schema(conn, false))
            {
                return false;
            }
            SqliteTransaction tx(conn);
            if (!tx.begin() ||
                !conn.execute("INSERT INTO market(id, demand) VALUES (1, 77);") ||
                !tx.commit())
            {
                return false;
            }
        }
        SqliteConnection ro;
        std::int64_t dem = 0;
        return ro.open(p, false) && ro.query_int64("SELECT demand FROM market WHERE id = 1;", dem) && dem == 77;
    }

    bool test_tx_006()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("tx006.db")) ||
            !apply_sqlite_configuration(conn, SqliteDatabaseConfig::delete_full()) ||
            !create_tx_schema(conn, false))
        {
            return false;
        }
        SqliteTransaction tx(conn);
        if (!tx.begin() ||
            !conn.execute("INSERT INTO market(id, demand) VALUES (1, 55);") ||
            !tx.rollback())
        {
            return false;
        }
        std::int64_t cnt = -1;
        return conn.query_int64("SELECT COUNT(*) FROM market;", cnt) && cnt == 0;
    }

    bool test_tx_007()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("tx007.db")) ||
            !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full()) ||
            !create_tx_schema(conn, false))
        {
            return false;
        }
        {
            SqliteTransaction tx(conn);
            if (!tx.begin() || !conn.execute("INSERT INTO market(id, demand) VALUES (2, 66);"))
            {
                return false;
            }
        }
        std::int64_t cnt = -1;
        return conn.query_int64("SELECT COUNT(*) FROM market;", cnt) && cnt == 0;
    }

    bool test_tx_008()
    {
        const auto res = run_batching_benchmark_case(
            (g_test_dir / "tx008_work").string(),
            SqliteDatabaseConfig::wal_full(),
            IndexProfile::CoveringC4Nine,
            1000U,
            100U,
            0,
            1
        );
        return res.passed && res.tx_count == 10 && res.persisted_count == 1000;
    }

    bool test_tx_009()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx009.db", SqliteDatabaseConfig::wal_full(), conn, world, init_sum)) return false;

        const AtomicStudioExpenseOp op{1LL, 1LL, 1U, 1U, 1U, 250000LL, 1U};
        const auto res = execute_atomic_studio_expense(conn, op);
        TxInvariantSummary inv;
        return res.committed &&
               inspect_tx_invariants(conn, inv) &&
               inv.integrity_ok &&
               inv.foreign_keys_ok &&
               inv.fin_count == 1 &&
               inv.fin_sum == 250000 &&
               inv.guard_count == 1 &&
               inv.meta_op_count == 1 &&
               inv.meta_total_spent == 250000 &&
               inv.total_studio_cash + inv.meta_total_spent == init_sum;
    }

    bool test_tx_010()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx010.db", SqliteDatabaseConfig::delete_full(), conn, world, init_sum, 5000LL))
        {
            return false;
        }

        std::int64_t studio1_cash = 0;
        if (!conn.query_int64("SELECT cash FROM studio WHERE id = 1;", studio1_cash)) return false;

        const AtomicStudioExpenseOp op{1LL, 1LL, 1U, 1U, 1U, studio1_cash + 1LL, 1U};
        const auto res = execute_atomic_studio_expense(conn, op);
        TxInvariantSummary inv;
        std::int64_t cash_after = 0;
        return !res.committed &&
               res.rejected_insufficient_funds &&
               conn.query_int64("SELECT cash FROM studio WHERE id = 1;", cash_after) &&
               cash_after == studio1_cash &&
               inspect_tx_invariants(conn, inv) &&
               inv.fin_count == 0 &&
               inv.guard_count == 0 &&
               inv.total_studio_cash == init_sum;
    }

    bool test_tx_011()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx011.db", SqliteDatabaseConfig::wal_full(), conn, world, init_sum)) return false;

        // First execute a valid op, then try boundary failures: zero, negative, and overflow total.
        if (!execute_atomic_studio_expense(conn, {1LL, 1LL, 1U, 1U, 1U, 1000LL, 1U}).committed) return false;
        if (!conn.execute("UPDATE tx_meta SET total_spent_minor = 9223372036854775000 WHERE id = 1;"))
        {
            return false;
        }
        const auto r_zero = execute_atomic_studio_expense(conn, {2LL, 2LL, 1U, 1U, 1U, 0LL, 1U});
        const auto r_neg = execute_atomic_studio_expense(conn, {3LL, 3LL, 1U, 1U, 1U, -500LL, 1U});
        const auto r_ovf = execute_atomic_studio_expense(conn, {4LL, 4LL, 1U, 1U, 1U, 5000LL, 1U});
        std::int64_t fin_cnt = 0;
        return !r_zero.committed && r_zero.rejected_boundary &&
               !r_neg.committed && r_neg.rejected_boundary &&
               !r_ovf.committed && r_ovf.rejected_boundary &&
               conn.query_int64("SELECT COUNT(*) FROM financial_record;", fin_cnt) &&
               fin_cnt == 1;
    }

    bool test_tx_012()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx012.db", SqliteDatabaseConfig::wal_full(), conn, world, init_sum)) return false;

        const AtomicStudioExpenseOp op{1LL, 1LL, 1U, 1U, 1U, 100000LL, 1U};
        const auto res = execute_atomic_studio_expense(conn, op, AtomicFailurePoint::AfterStudioDebit);
        TxInvariantSummary inv;
        return !res.committed &&
               inspect_tx_invariants(conn, inv) &&
               inv.fin_count == 0 &&
               inv.guard_count == 0 &&
               inv.meta_op_count == 0 &&
               inv.total_studio_cash == init_sum;
    }

    bool test_tx_013()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx013.db", SqliteDatabaseConfig::delete_full(), conn, world, init_sum)) return false;

        const AtomicFailurePoint pts[] = {
            AtomicFailurePoint::AfterOperationGuard,
            AtomicFailurePoint::AfterFinancialInsert,
            AtomicFailurePoint::BeforeCommit
        };
        for (int i = 0; i < 3; ++i)
        {
            const AtomicStudioExpenseOp op{i + 1, i + 1, 1U, 1U, 1U, 50000LL, 1U};
            const auto res = execute_atomic_studio_expense(conn, op, pts[i]);
            TxInvariantSummary inv;
            if (res.committed || !inspect_tx_invariants(conn, inv) ||
                inv.fin_count != 0 || inv.guard_count != 0 || inv.total_studio_cash != init_sum)
            {
                return false;
            }
        }
        return true;
    }

    bool test_tx_014()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx014.db", SqliteDatabaseConfig::wal_full(), conn, world, init_sum)) return false;

        // Invalid movie_id (999999) triggers FK error AFTER studio debit & guard insert -> full rollback.
        const AtomicStudioExpenseOp bad_movie{1LL, 1LL, 1U, 999999U, 1U, 50000LL, 1U};
        const auto res = execute_atomic_studio_expense(conn, bad_movie);
        TxInvariantSummary inv;
        return !res.committed &&
               res.rejected_fk &&
               inspect_tx_invariants(conn, inv) &&
               inv.fin_count == 0 &&
               inv.guard_count == 0 &&
               inv.total_studio_cash == init_sum;
    }

    bool test_tx_015()
    {
        SqliteConnection conn;
        World world;
        std::int64_t init_sum = 0;
        if (!seed_atomic_db("tx015.db", SqliteDatabaseConfig::wal_full(), conn, world, init_sum)) return false;

        const AtomicStudioExpenseOp first{42LL, 1LL, 1U, 1U, 1U, 120000LL, 1U};
        const AtomicStudioExpenseOp dup{42LL, 2LL, 1U, 1U, 2U, 99000LL, 1U};
        const auto r1 = execute_atomic_studio_expense(conn, first);
        const auto r2 = execute_atomic_studio_expense(conn, dup);
        TxInvariantSummary inv;
        return r1.committed &&
               !r2.committed &&
               r2.rejected_duplicate_op &&
               inspect_tx_invariants(conn, inv) &&
               inv.fin_count == 1 &&
               inv.fin_sum == 120000 &&
               inv.total_studio_cash + 120000 == init_sum;
    }

    bool test_tx_016()
    {
        const std::string p = make_db_path("tx016.db");
        World world;
        std::int64_t init_sum = 0;
        {
            SqliteConnection setup;
            world = build_tx_world(WorldConfig::mvp(), 2026U, 10000000LL);
            for (const auto& s : world.studios) init_sum += s.cash;
            if (!setup.open(p) || !apply_sqlite_configuration(setup, SqliteDatabaseConfig::wal_full()) ||
                !create_tx_schema(setup, true) || !seed_tx_world(setup, world, true))
            {
                return false;
            }
        }

        SqliteConnection writer, reader;
        if (!writer.open(p) || !apply_sqlite_configuration(writer, SqliteDatabaseConfig::wal_full()) ||
            !reader.open(p, false))
        {
            return false;
        }

        // Start a snapshot transaction on reader BEFORE writer modifies DB.
        if (!reader.execute("BEGIN;") || !reader.execute("SELECT COUNT(*) FROM studio;")) return false;
        std::int64_t r_fin_before = -1;
        if (!reader.query_int64("SELECT COUNT(*) FROM financial_record;", r_fin_before) || r_fin_before != 0)
        {
            return false;
        }

        // Writer commits atomic op while reader still holds old snapshot.
        if (!execute_atomic_studio_expense(writer, {1LL, 1LL, 1U, 1U, 1U, 200000LL, 1U}).committed)
        {
            return false;
        }

        std::int64_t r_fin_during = -1;
        if (!reader.query_int64("SELECT COUNT(*) FROM financial_record;", r_fin_during) || r_fin_during != 0)
        {
            return false;
        }
        (void)reader.execute("COMMIT;");

        // New snapshot after COMMIT must see exact committed state and invariant sum.
        std::int64_t r_fin_after = -1;
        std::int64_t r_inv = 0;
        return reader.query_int64("SELECT COUNT(*) FROM financial_record;", r_fin_after) &&
               r_fin_after == 1 &&
               reader.query_int64("SELECT (SELECT SUM(cash) FROM studio) + (SELECT total_spent_minor FROM tx_meta WHERE id = 1);", r_inv) &&
               r_inv == init_sum;
    }

    bool test_tx_017()
    {
        const std::string p = make_db_path("tx017.db");
        {
            SqliteConnection init;
            if (!init.open(p) || !apply_sqlite_configuration(init, SqliteDatabaseConfig::wal_full()) ||
                !create_tx_schema(init, false))
            {
                return false;
            }
        }

        SqliteConnection holder, contender;
        const auto cfg_short_busy = SqliteDatabaseConfig::wal_full(30, 1000);
        if (!holder.open(p) || !apply_sqlite_configuration(holder, cfg_short_busy) ||
            !contender.open(p) || !apply_sqlite_configuration(contender, cfg_short_busy))
        {
            return false;
        }

        SqliteTransaction tx(holder);
        if (!tx.begin() || !holder.execute("INSERT INTO market(id, demand) VALUES (1, 50);"))
        {
            return false;
        }

        const auto t0 = std::chrono::steady_clock::now();
        const bool second_ok = contender.execute("BEGIN IMMEDIATE;");
        const int err_code = sqlite3_errcode(contender.handle());
        const auto elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();

        if (!tx.commit()) return false;
        // Now contender must acquire lock cleanly after holder committed.
        const bool after_ok = contender.execute("BEGIN IMMEDIATE;") &&
                              contender.execute("INSERT INTO market(id, demand) VALUES (2, 60);") &&
                              contender.execute("COMMIT;");

        return !second_ok &&
               err_code == SQLITE_BUSY &&
               elapsed_ms >= 20.0 &&
               elapsed_ms < 2000.0 &&
               after_ok;
    }

    bool test_tx_018()
    {
        const auto res = run_concurrency_case(
            (g_test_dir / "tx018_conc").string(),
            SqliteDatabaseConfig::wal_full(5000, 1000),
            4,
            150,
            10
        );
        return res.passed && res.writer_commits == 150 && res.reader_queries > 0 && res.snapshot_failures == 0;
    }

    bool test_tx_019()
    {
        const auto cases = run_wal_checkpoint_suite((g_test_dir / "tx019_cp").string());
        bool saw_truncate_unblocked = false;
        bool saw_full_unblocked = false;
        for (const auto& c : cases)
        {
            if (c.scenario_label.find("Long-Lived Reader") != std::string::npos)
            {
                continue;
            }
            if (!c.passed || c.busy_blocked) return false;
            if (c.explicit_mode == "TRUNCATE")
            {
                if (c.wal_bytes_after != 0) return false;
                saw_truncate_unblocked = true;
            }
            if (c.explicit_mode == "FULL")
            {
                if (c.frames_checkpointed != c.frames_in_wal || c.frames_in_wal <= 0) return false;
                saw_full_unblocked = true;
            }
        }
        return saw_truncate_unblocked && saw_full_unblocked;
    }

    bool test_tx_020()
    {
        const auto cases = run_wal_checkpoint_suite((g_test_dir / "tx020_reader_cp").string());
        for (const auto& c : cases)
        {
            if (c.scenario_label.find("Long-Lived Reader") != std::string::npos &&
                c.explicit_mode == "TRUNCATE")
            {
                return c.passed && c.busy_blocked && c.wal_bytes_after > 0;
            }
        }
        return false;
    }

    bool test_tx_021()
    {
        const std::vector<CrashStage> uncommitted = {
            CrashStage::AfterFirstMutation,
            CrashStage::AfterAllWritesBeforeCommit
        };
        for (const auto st : uncommitted)
        {
            const auto r_del = run_interrupted_recovery_case(
                g_exe_path, (g_test_dir / "tx021_rec").string(),
                SqliteDatabaseConfig::delete_full(), st);
            const auto r_wal = run_interrupted_recovery_case(
                g_exe_path, (g_test_dir / "tx021_rec").string(),
                SqliteDatabaseConfig::wal_full(), st);
            if (!r_del.passed() || !r_wal.passed()) return false;
        }
        return true;
    }

    bool test_tx_022()
    {
        const std::vector<CrashStage> committed = {
            CrashStage::AfterConfirmedCommit,
            CrashStage::DuringSustainedWrites
        };
        for (const auto st : committed)
        {
            const auto r_del = run_interrupted_recovery_case(
                g_exe_path, (g_test_dir / "tx022_rec").string(),
                SqliteDatabaseConfig::delete_full(), st);
            const auto r_wal = run_interrupted_recovery_case(
                g_exe_path, (g_test_dir / "tx022_rec").string(),
                SqliteDatabaseConfig::wal_full(), st);
            if (!r_del.passed() || !r_wal.passed()) return false;
        }
        const auto r_cp = run_interrupted_recovery_case(
            g_exe_path, (g_test_dir / "tx022_rec").string(),
            SqliteDatabaseConfig::wal_full(), CrashStage::AroundCheckpoint);
        return r_cp.passed();
    }

    bool test_tx_023()
    {
        const std::string backup_path = make_db_path("tx023_backup.db");
        std::uint64_t fin_cnt = 0;
        std::int64_t fin_sum = 0;
        std::uint64_t world_fp = 0;
        std::string err;
        return run_wal_backup_export(
                   (g_test_dir / "tx023_src").string(), backup_path, 2026U,
                   fin_cnt, fin_sum, world_fp, &err) &&
               verify_backed_up_portable_db(backup_path, fin_cnt, fin_sum, world_fp, &err);
    }

    bool test_tx_024()
    {
        const auto res = run_long_term_growth_case(
            (g_test_dir / "tx024_growth").string(),
            "TX024_365d",
            SqliteDatabaseConfig::wal_full(),
            IndexProfile::CoveringC4Nine,
            365U
        );
        return res.passed && res.fin_rows_end == 10000ULL + 365ULL * 25ULL;
    }

    bool test_tx_025()
    {
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        const auto fin = generate_financial_records(gen.world, 10000U, 2026U);
        if (!gen.ok || fin.size() != 10000U) return false;

        SqliteConnection conn;
        if (!conn.open(make_db_path("tx025_t14.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !insert_world_entities(conn, gen.world) ||
            !insert_financial_records(conn, fin) ||
            !create_benchmark_indexes(conn))
        {
            return false;
        }

        World retrieved;
        std::string err;
        return retrieve_world_entities(conn, retrieved, &err) &&
               greenlight::application::world::compute_world_fingerprint(retrieved) == 0x2772ee9e8f64428cULL &&
               verify_queries_against_cpp_fixture(conn, gen.world, fin, &err);
    }

    bool test_tx_026()
    {
        auto has_temp_files = [](const std::string& target_path) -> bool
        {
            const std::filesystem::path p(target_path);
            const std::filesystem::path dir = p.parent_path();
            const std::string prefix = p.filename().string() + ".backup_tmp";
            std::error_code ec;
            if (dir.empty() || !std::filesystem::exists(dir, ec)) return false;
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
            {
                const std::string name = entry.path().filename().string();
                if (name.rfind(prefix, 0) == 0) return true;
            }
            return false;
        };

        // 1. Unopen source connection must fail cleanly without creating target or temp files.
        const std::string unopen_target = make_db_path("tx026_unopen.db");
        {
            SqliteConnection unopen_src;
            SqliteBackupStats st;
            std::string err;
            if (backup_sqlite_database(unopen_src, unopen_target, SqliteBackupOptions{}, &st, &err) ||
                std::filesystem::exists(unopen_target) ||
                has_temp_files(unopen_target))
            {
                return false;
            }
        }

        // 2. Build a DELETE-mode source DB (busy_timeout=0) to exercise deterministic busy contention,
        // and seed a pre-existing valid backup file at tx026_existing.db.
        const std::string src_del_path = make_db_path("tx026_src_del.db");
        const std::string backup_path = make_db_path("tx026_existing.db");
        const auto mvp = build_tx_world(WorldConfig::mvp(), 2026U, 2000000000LL);
        const auto base_fin = generate_financial_records(mvp, 1000U, 2026U);
        std::int64_t expected_base_sum = 0;
        for (const auto& f : base_fin) expected_base_sum += f.amount_minor;
        const std::uint64_t mvp_fp = greenlight::application::world::compute_world_fingerprint(mvp);

        SqliteConnection src_del;
        if (!src_del.open(src_del_path) ||
            !apply_sqlite_configuration(src_del, SqliteDatabaseConfig::delete_full(0)) ||
            !create_tx_schema(src_del, true) ||
            !seed_tx_world(src_del, mvp, true) ||
            !insert_financial_records(src_del, base_fin) ||
            !create_tx_indexes(src_del, IndexProfile::CoveringC4Nine, true))
        {
            return false;
        }

        // Source/destination path aliasing & sidecar collision must fail safely without altering source.
        {
            SqliteBackupStats alias_st;
            std::string alias_err;
            const std::filesystem::path rel_alias =
                std::filesystem::path(src_del_path).parent_path() / "." / std::filesystem::path(src_del_path).filename();
            if (backup_sqlite_database(src_del, src_del_path, SqliteBackupOptions{}, &alias_st, &alias_err) ||
                alias_st.last_rc != SQLITE_MISUSE ||
                backup_sqlite_database(src_del, rel_alias.string(), SqliteBackupOptions{}, &alias_st, &alias_err) ||
                alias_st.last_rc != SQLITE_MISUSE ||
                backup_sqlite_database(src_del, src_del_path + "-wal", SqliteBackupOptions{}, &alias_st, &alias_err) ||
                alias_st.last_rc != SQLITE_MISUSE ||
                has_temp_files(src_del_path))
            {
                return false;
            }
        }

        // Create initial valid backup baseline (1,000 financial records).
        {
            std::string err;
            if (!backup_sqlite_database(src_del, backup_path, &err) ||
                !std::filesystem::exists(backup_path) ||
                has_temp_files(backup_path))
            {
                return false;
            }
        }

        auto verify_backup_count_sum = [&](std::uint64_t exp_count, std::int64_t exp_sum) -> bool
        {
            if (std::filesystem::exists(backup_path + "-wal") ||
                std::filesystem::exists(backup_path + "-journal") ||
                has_temp_files(backup_path))
            {
                return false;
            }
            SqliteConnection v;
            TxInvariantSummary inv;
            if (!v.open(backup_path, false) || !v.execute("PRAGMA foreign_keys = ON;") ||
                !inspect_tx_invariants(v, inv) || !inv.integrity_ok || !inv.foreign_keys_ok)
            {
                return false;
            }
            return inv.fin_count == exp_count && inv.fin_sum == exp_sum;
        };

        if (!verify_backup_count_sum(1000ULL, expected_base_sum))
        {
            return false;
        }

        // 3. Invalid non-existent parent directory fails cleanly and preserves source DB.
        {
            const auto bad_path = (g_test_dir / "missing_parent_dir_tx026" / "bad_backup.db").string();
            SqliteBackupStats st;
            std::string err;
            if (backup_sqlite_database(src_del, bad_path, SqliteBackupOptions{}, &st, &err) ||
                st.last_rc == SQLITE_OK ||
                has_temp_files(bad_path))
            {
                return false;
            }
        }

        // 4. Persistent EXCLUSIVE lock exceeds bounded retry budget:
        //    must fail cleanly, report BUSY/LOCKED, clean temp files, preserve source DB,
        //    AND leave the pre-existing valid backup file untouched!
        {
            SqliteConnection blocker;
            if (!blocker.open(src_del_path) ||
                sqlite3_busy_timeout(blocker.handle(), 0) != SQLITE_OK ||
                !blocker.execute("BEGIN EXCLUSIVE;"))
            {
                return false;
            }

            SqliteBackupOptions exhaust_opts;
            exhaust_opts.pages_per_step = 16;
            exhaust_opts.max_busy_retries = 2;
            exhaust_opts.retry_delay_ms = 10;

            SqliteBackupStats st;
            std::string err;
            const bool ok = backup_sqlite_database(src_del, backup_path, exhaust_opts, &st, &err);
            (void)blocker.execute("COMMIT;");
            blocker.close();

            if (ok || st.retries_used != 2 ||
                (st.last_rc != SQLITE_BUSY && st.last_rc != SQLITE_LOCKED) ||
                has_temp_files(backup_path) ||
                !verify_backup_count_sum(1000ULL, expected_base_sum))
            {
                return false;
            }
        }

        // 5. Transient EXCLUSIVE lock releases within bounded retry budget:
        //    must observe busy retries and then complete cleanly!
        {
            std::promise<bool> lock_ready_promise;
            auto lock_ready = lock_ready_promise.get_future();
            std::thread holder([&]()
            {
                SqliteConnection c;
                if (!c.open(src_del_path) ||
                    sqlite3_busy_timeout(c.handle(), 0) != SQLITE_OK ||
                    !c.execute("BEGIN EXCLUSIVE;"))
                {
                    lock_ready_promise.set_value(false);
                    return;
                }
                lock_ready_promise.set_value(true);
                std::this_thread::sleep_for(std::chrono::milliseconds(55));
                (void)c.execute("COMMIT;");
                c.close();
            });

            if (!lock_ready.get())
            {
                holder.join();
                return false;
            }

            SqliteBackupOptions retry_opts;
            retry_opts.pages_per_step = 16;
            retry_opts.max_busy_retries = 30;
            retry_opts.retry_delay_ms = 10;

            SqliteBackupStats st;
            std::string err;
            const bool ok = backup_sqlite_database(src_del, backup_path, retry_opts, &st, &err);
            holder.join();

            if (!ok || st.retries_used < 1 || st.last_rc != SQLITE_OK ||
                !verify_backup_count_sum(1000ULL, expected_base_sum))
            {
                return false;
            }
        }

        // Verify source DELETE DB remained uncorrupted across failed + retried backups.
        {
            TxInvariantSummary src_inv;
            if (!inspect_tx_invariants(src_del, src_inv) ||
                !src_inv.integrity_ok || !src_inv.foreign_keys_ok ||
                src_inv.fin_count != 1000ULL || src_inv.fin_sum != expected_base_sum)
            {
                return false;
            }
            src_del.close();
        }

        // 6. Foreign-key violation in a separate corrupt source must be caught before overwriting valid backup.
        {
            const std::string fk_bad_src_path = make_db_path("tx026_fk_bad.db");
            SqliteConnection fk_bad;
            if (!fk_bad.open(fk_bad_src_path) ||
                !apply_sqlite_configuration(fk_bad, SqliteDatabaseConfig::wal_full(5000, 0)) ||
                !create_tx_schema(fk_bad, true) ||
                !seed_tx_world(fk_bad, mvp, true) ||
                !fk_bad.execute("PRAGMA foreign_keys = OFF;") ||
                !fk_bad.execute("INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) VALUES (1, 999999, 1, 1, 100, 1);"))
            {
                return false;
            }
            SqliteBackupStats fk_st;
            std::string fk_err;
            if (backup_sqlite_database(fk_bad, backup_path, SqliteBackupOptions{}, &fk_st, &fk_err) ||
                fk_st.last_rc != SQLITE_CONSTRAINT ||
                has_temp_files(backup_path) ||
                !verify_backup_count_sum(1000ULL, expected_base_sum))
            {
                return false;
            }
        }

        // 7. Mid-replacement failure on live WAL+FULL source protects pre-existing valid 1,000-row backup,
        //    cleans staging file, preserves 10,025-row source, and subsequent clean backup succeeds atomically.
        const std::string wal_src_path = make_db_path("tx026_src_wal.db");
        const auto full_fin = generate_financial_records(mvp, 10000U, 2026U);
        SqliteConnection wal_src;
        if (!wal_src.open(wal_src_path) ||
            !apply_sqlite_configuration(wal_src, SqliteDatabaseConfig::wal_full(5000, 0)) ||
            !create_tx_schema(wal_src, true) ||
            !seed_tx_world(wal_src, mvp, true) ||
            !insert_financial_records(wal_src, full_fin) ||
            !create_tx_indexes(wal_src, IndexProfile::CoveringC4Nine, true))
        {
            return false;
        }

        std::int64_t full_sum = 0;
        for (const auto& f : full_fin) full_sum += f.amount_minor;
        for (int i = 1; i <= 25; ++i)
        {
            const AtomicStudioExpenseOp op{i, 10000LL + i, 1U, 1U, static_cast<std::uint32_t>(i), 10000LL, 1U};
            if (!execute_atomic_studio_expense(wal_src, op).committed) return false;
            full_sum += 10000LL;
        }

        SqliteBackupOptions abort_opts;
        abort_opts.fail_after_staging_before_replace = true;
        SqliteBackupStats abort_st;
        std::string err;
        if (backup_sqlite_database(wal_src, backup_path, abort_opts, &abort_st, &err) ||
            abort_st.last_rc != SQLITE_ABORT ||
            has_temp_files(backup_path) ||
            !verify_backup_count_sum(1000ULL, expected_base_sum))
        {
            return false;
        }

        // Now complete real WAL online backup replacing backup_path atomically, leaving wal_src untouched.
        if (!backup_sqlite_database(wal_src, backup_path, &err) ||
            has_temp_files(backup_path) ||
            !verify_backed_up_portable_db(backup_path, 10025ULL, full_sum, mvp_fp, &err))
        {
            return false;
        }

        TxInvariantSummary wal_inv;
        return inspect_tx_invariants(wal_src, wal_inv) &&
               wal_inv.integrity_ok && wal_inv.foreign_keys_ok &&
               wal_inv.fin_count == 10025ULL && wal_inv.fin_sum == full_sum;
    }
}

int main(int argc, char* argv[])
{
    std::string mode = "test";
    std::string db_path;
    std::string cfg_name = "wal_full";
    std::string stage_name;
    std::string ready_file;
    g_exe_path = (argc > 0 && argv[0] != nullptr) ? argv[0] : "greenlight_transaction_tests";
    g_test_dir = std::filesystem::temp_directory_path() / "greenlight_transaction_tests";

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--mode=", 0) == 0) mode = arg.substr(7);
        else if (arg.rfind("--db=", 0) == 0) db_path = arg.substr(5);
        else if (arg.rfind("--cfg=", 0) == 0) cfg_name = arg.substr(6);
        else if (arg.rfind("--stage=", 0) == 0) stage_name = arg.substr(8);
        else if (arg.rfind("--ready=", 0) == 0) ready_file = arg.substr(8);
        else if (arg.rfind("--dir=", 0) == 0) g_test_dir = arg.substr(6);
    }

    if (mode == "recovery-child")
    {
        CrashStage st = CrashStage::BeforeBegin;
        if (!parse_crash_stage(stage_name, st)) return 10;
        SqliteDatabaseConfig cfg = SqliteDatabaseConfig::wal_full();
        if (cfg_name == "delete_full") cfg = SqliteDatabaseConfig::delete_full();
        else if (cfg_name == "delete_extra") cfg = SqliteDatabaseConfig::delete_extra();
        else if (cfg_name == "wal_normal") cfg = SqliteDatabaseConfig::wal_normal();
        return run_recovery_child_process(db_path, cfg, st, ready_file);
    }

    std::error_code ec;
    std::filesystem::create_directories(g_test_dir, ec);

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)();
    };

    const TestCase tests[] = {
        {"TX-001", "Effective DELETE FULL configuration", test_tx_001},
        {"TX-002", "Effective DELETE EXTRA configuration", test_tx_002},
        {"TX-003", "Effective WAL FULL configuration", test_tx_003},
        {"TX-004", "Effective WAL NORMAL configuration", test_tx_004},
        {"TX-005", "Single transaction commit", test_tx_005},
        {"TX-006", "Explicit rollback", test_tx_006},
        {"TX-007", "RAII rollback", test_tx_007},
        {"TX-008", "Batched insertion correctness", test_tx_008},
        {"TX-009", "Atomic studio expense operation", test_tx_009},
        {"TX-010", "Insufficient funds rejection", test_tx_010},
        {"TX-011", "Integer boundary handling", test_tx_011},
        {"TX-012", "Failure after first mutation", test_tx_012},
        {"TX-013", "Failure before commit", test_tx_013},
        {"TX-014", "Foreign-key failure rollback", test_tx_014},
        {"TX-015", "Duplicate operation rejection", test_tx_015},
        {"TX-016", "Reader snapshot consistency", test_tx_016},
        {"TX-017", "Bounded busy handling", test_tx_017},
        {"TX-018", "Concurrent reader/writer integrity", test_tx_018},
        {"TX-019", "WAL checkpoint correctness", test_tx_019},
        {"TX-020", "Long-lived reader checkpoint behaviour", test_tx_020},
        {"TX-021", "Recovery after uncommitted process termination", test_tx_021},
        {"TX-022", "Recovery after committed process termination", test_tx_022},
        {"TX-023", "Database backup and restore integrity", test_tx_023},
        {"TX-024", "Long-running financial invariants", test_tx_024},
        {"TX-025", "Existing T1.4 regression compatibility", test_tx_025},
        {"TX-026", "Backup busy retry, cleanup, source preservation, and overwrite protection", test_tx_026},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - TRANSACTION TESTS (T1.5)\n";
    std::cout << " SQLite Version: " << SqliteConnection::sqlite_version() << '\n';
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok) ++passed;
    }

    std::filesystem::remove_all(g_test_dir, ec);

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    return passed == total ? 0 : 1;
}
