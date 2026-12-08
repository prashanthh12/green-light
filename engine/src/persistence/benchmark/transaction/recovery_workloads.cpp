#include "recovery_workloads.h"
#include "transaction_fixture.h"
#include "../../sqlite/sqlite_transaction.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <csignal>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace greenlight::persistence::benchmark::tx
{
    namespace
    {
        void remove_sqlite_artifacts(const std::filesystem::path& db_path) noexcept
        {
            std::error_code ec;
            std::filesystem::remove(db_path, ec);
            std::filesystem::remove(db_path.string() + "-journal", ec);
            std::filesystem::remove(db_path.string() + "-wal", ec);
            std::filesystem::remove(db_path.string() + "-shm", ec);
        }

        bool signal_ready(const std::string& ready_file, const char* msg) noexcept
        {
            const std::string tmp_path = ready_file + ".tmp";
            {
                std::ofstream out(tmp_path, std::ios::trunc);
                if (!out) return false;
                out << msg << '\n';
                out.flush();
                if (!out) return false;
            }
            std::error_code ec;
            std::filesystem::rename(tmp_path, ready_file, ec);
            return !ec;
        }

        void wait_for_termination_signal() noexcept
        {
            // Keep child idle cleanly until the parent harness terminates it by PID/handle.
            std::this_thread::sleep_for(std::chrono::seconds(20));
        }

        const char* config_tag(const sqlite::SqliteDatabaseConfig& cfg) noexcept
        {
            if (cfg.journal_mode == sqlite::JournalMode::Wal)
            {
                return (cfg.synchronous == sqlite::SynchronousMode::Normal) ? "wal_normal" : "wal_full";
            }
            return (cfg.synchronous == sqlite::SynchronousMode::Extra) ? "delete_extra" : "delete_full";
        }
    }

    const char* crash_stage_name(CrashStage stage) noexcept
    {
        switch (stage)
        {
            case CrashStage::BeforeBegin: return "before_begin";
            case CrashStage::AfterBegin: return "after_begin";
            case CrashStage::AfterFirstMutation: return "after_first_mutation";
            case CrashStage::AfterAllWritesBeforeCommit: return "after_all_writes_before_commit";
            case CrashStage::AfterConfirmedCommit: return "after_confirmed_commit";
            case CrashStage::DuringSustainedWrites: return "during_sustained_writes";
            case CrashStage::AroundCheckpoint: return "around_checkpoint";
            default: return "unknown";
        }
    }

    bool parse_crash_stage(const std::string& name, CrashStage& out_stage) noexcept
    {
        for (int s = 0; s <= static_cast<int>(CrashStage::AroundCheckpoint); ++s)
        {
            const auto candidate = static_cast<CrashStage>(s);
            if (name == crash_stage_name(candidate))
            {
                out_stage = candidate;
                return true;
            }
        }
        return false;
    }

    int run_recovery_child_process(
        const std::string& db_path,
        const sqlite::SqliteDatabaseConfig& config,
        CrashStage stage,
        const std::string& ready_file
    )
    {
        sqlite::SqliteConnection conn;
        if (!conn.open(db_path) || !sqlite::apply_sqlite_configuration(conn, config))
        {
            return 2;
        }

        if (stage == CrashStage::BeforeBegin)
        {
            if (!signal_ready(ready_file, "READY:before_begin")) return 3;
            wait_for_termination_signal();
            return 0;
        }

        if (stage == CrashStage::AfterConfirmedCommit)
        {
            const AtomicStudioExpenseOp op{1LL, 1LL, 1U, 1U, 1U, 100000LL, 1U};
            const auto res = execute_atomic_studio_expense(conn, op);
            if (!res.committed) return 4;
            if (!signal_ready(ready_file, "READY:after_confirmed_commit")) return 3;
            wait_for_termination_signal();
            return 0;
        }

        if (stage == CrashStage::DuringSustainedWrites)
        {
            // Commit 3 full operations, then open a 4th partial write and pause before COMMIT.
            for (std::int64_t seq = 1; seq <= 3; ++seq)
            {
                const AtomicStudioExpenseOp op{seq, seq, 1U, 1U, static_cast<std::uint32_t>(seq), 50000LL, 1U};
                if (!execute_atomic_studio_expense(conn, op).committed) return 4;
            }
            if (!conn.execute("BEGIN IMMEDIATE;")) return 5;
            if (!conn.execute("UPDATE studio SET cash = cash - 75000 WHERE id = 1;") ||
                !conn.execute("INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) VALUES (999, 1, 1, 9, 75000, 1);"))
            {
                return 6;
            }
            if (!signal_ready(ready_file, "READY:during_sustained_writes")) return 3;
            wait_for_termination_signal();
            return 0;
        }

        if (stage == CrashStage::AroundCheckpoint)
        {
            for (std::int64_t seq = 1; seq <= 15; ++seq)
            {
                const AtomicStudioExpenseOp op{seq, seq, 1U, 1U, static_cast<std::uint32_t>(seq), 25000LL, 2U};
                if (!execute_atomic_studio_expense(conn, op).committed) return 4;
            }
            sqlite::WalCheckpointResult cp;
            (void)sqlite::run_wal_checkpoint(conn, SQLITE_CHECKPOINT_PASSIVE, cp);
            for (std::int64_t seq = 16; seq <= 20; ++seq)
            {
                const AtomicStudioExpenseOp op{seq, seq, 1U, 1U, static_cast<std::uint32_t>(seq), 25000LL, 2U};
                if (!execute_atomic_studio_expense(conn, op).committed) return 4;
            }
            // Start an uncommitted partial op #21 right around another checkpoint attempt.
            if (!conn.execute("BEGIN IMMEDIATE;") ||
                !conn.execute("UPDATE studio SET cash = cash - 10000 WHERE id = 1;"))
            {
                return 6;
            }
            if (!signal_ready(ready_file, "READY:around_checkpoint")) return 3;
            wait_for_termination_signal();
            return 0;
        }

        // Stages 2, 3, 4 operate step-by-step inside one explicit transaction without committing.
        if (!conn.execute("BEGIN IMMEDIATE;")) return 5;
        if (stage == CrashStage::AfterBegin)
        {
            if (!signal_ready(ready_file, "READY:after_begin")) return 3;
            wait_for_termination_signal();
            return 0;
        }

        if (!conn.execute("UPDATE studio SET cash = cash - 123456 WHERE id = 1;")) return 6;
        if (stage == CrashStage::AfterFirstMutation)
        {
            if (!signal_ready(ready_file, "READY:after_first_mutation")) return 3;
            wait_for_termination_signal();
            return 0;
        }

        if (!conn.execute("INSERT INTO tx_operation_guard(op_id, studio_id, created_day, amount_minor) VALUES (1, 1, 1, 123456);") ||
            !conn.execute("INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) VALUES (1, 1, 1, 1, 123456, 1);") ||
            !conn.execute("UPDATE tx_meta SET last_seq = 1, op_count = op_count + 1, total_spent_minor = total_spent_minor + 123456 WHERE id = 1;"))
        {
            return 7;
        }

        if (!signal_ready(ready_file, "READY:after_all_writes_before_commit")) return 3;
        wait_for_termination_signal();
        return 0;
    }

    CrashRecoveryCaseResult run_interrupted_recovery_case(
        const std::string& executable_path,
        const std::string& work_dir,
        const sqlite::SqliteDatabaseConfig& config,
        CrashStage stage
    )
    {
        CrashRecoveryCaseResult result;
        result.config_label = config.label;
        result.stage_name = crash_stage_name(stage);

        std::error_code ec;
        std::filesystem::create_directories(work_dir, ec);
        const std::filesystem::path dir(work_dir);
        const std::string tag = std::string(config_tag(config)) + "_" + result.stage_name;
        const std::filesystem::path db_path = dir / ("rec_" + tag + ".db");
        const std::filesystem::path ready_path = dir / ("rec_" + tag + ".ready");

        remove_sqlite_artifacts(db_path);
        std::filesystem::remove(ready_path, ec);
        std::filesystem::remove(ready_path.string() + ".tmp", ec);

        // 1. Seed baseline DB with deterministic MVP world (min studio cash = 10,000,000).
        constexpr std::int64_t kMinCash = 10000000LL;
        const auto world = build_tx_world(domain::world::WorldConfig::mvp(), 2026U, kMinCash);
        std::int64_t initial_studio1_cash = 0;
        for (const auto& s : world.studios)
        {
            if (s.id == 1U) initial_studio1_cash = s.cash;
        }

        {
            sqlite::SqliteConnection init_conn;
            std::string err;
            if (!init_conn.open(db_path.string()) ||
                !sqlite::apply_sqlite_configuration(init_conn, config, nullptr, &err) ||
                !create_tx_schema(init_conn, true, &err) ||
                !seed_tx_world(init_conn, world, true, &err) ||
                !create_tx_indexes(init_conn, IndexProfile::CoveringC4Nine, true, &err))
            {
                result.details = "Setup failed: " + err + " / " + init_conn.last_error();
                return result;
            }
            init_conn.close();
        }

        // 2. Spawn isolated child executable and terminate only that child at the exact stage.
#ifdef _WIN32
        std::string cmdline = "\"" + executable_path + "\" --mode=recovery-child" +
                              " --db=\"" + db_path.string() + "\"" +
                              " --cfg=" + config_tag(config) +
                              " --stage=" + result.stage_name +
                              " --ready=\"" + ready_path.string() + "\"";
        STARTUPINFOA si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::vector<char> mutable_cmd(cmdline.begin(), cmdline.end());
        mutable_cmd.push_back('\0');
        if (!CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        {
            result.details = "CreateProcessA failed.";
            return result;
        }
        result.child_launched = true;

        const auto wait_start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - wait_start < std::chrono::seconds(10))
        {
            if (std::filesystem::exists(ready_path, ec))
            {
                result.ready_observed = true;
                break;
            }
            if (WaitForSingleObject(pi.hProcess, 10) == WAIT_OBJECT_0)
            {
                break;
            }
        }

        if (TerminateProcess(pi.hProcess, 9) != 0 || WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0)
        {
            WaitForSingleObject(pi.hProcess, 2000);
            result.child_terminated = true;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
#else
        const pid_t pid = fork();
        if (pid < 0)
        {
            result.details = "fork() failed.";
            return result;
        }
        if (pid == 0)
        {
            const std::string db_arg = "--db=" + db_path.string();
            const std::string cfg_arg = std::string("--cfg=") + config_tag(config);
            const std::string stage_arg = "--stage=" + result.stage_name;
            const std::string ready_arg = "--ready=" + ready_path.string();
            execl(executable_path.c_str(),
                  executable_path.c_str(),
                  "--mode=recovery-child",
                  db_arg.c_str(),
                  cfg_arg.c_str(),
                  stage_arg.c_str(),
                  ready_arg.c_str(),
                  static_cast<char*>(nullptr));
            _exit(127);
        }
        result.child_launched = true;

        const auto wait_start = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - wait_start < std::chrono::seconds(10))
        {
            if (std::filesystem::exists(ready_path, ec))
            {
                result.ready_observed = true;
                break;
            }
            int status = 0;
            if (waitpid(pid, &status, WNOHANG) == pid)
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        kill(pid, SIGKILL);
        int status = 0;
        if (waitpid(pid, &status, 0) == pid)
        {
            result.child_terminated = true;
        }
#endif

        // 3. Reopen database after child process termination and verify recovery invariants.
        sqlite::SqliteConnection verify_conn;
        TxInvariantSummary inv;
        std::string err;
        if (!verify_conn.open(db_path.string()) ||
            !sqlite::apply_sqlite_configuration(verify_conn, config, nullptr, &err) ||
            !inspect_tx_invariants(verify_conn, inv, &err))
        {
            result.details = "Post-crash reopen/inspect failed: " + err + " / " + verify_conn.last_error();
            remove_sqlite_artifacts(db_path);
            std::filesystem::remove(ready_path, ec);
            return result;
        }
        result.reopen_ok = true;
        result.integrity_ok = inv.integrity_ok;
        result.foreign_keys_ok = inv.foreign_keys_ok;

        std::int64_t actual_studio1_cash = -1;
        (void)verify_conn.query_int64("SELECT cash FROM studio WHERE id = 1;", actual_studio1_cash);
        verify_conn.close();

        // Compute exact expected state depending on crash stage.
        std::uint64_t expected_fin_cnt = 0;
        std::int64_t expected_fin_sum = 0;
        std::int64_t expected_cash = initial_studio1_cash;
        std::int64_t expected_meta_ops = 0;
        if (stage == CrashStage::AfterConfirmedCommit)
        {
            expected_fin_cnt = 1;
            expected_fin_sum = 100000;
            expected_cash -= 100000;
            expected_meta_ops = 1;
        }
        else if (stage == CrashStage::DuringSustainedWrites)
        {
            expected_fin_cnt = 3;
            expected_fin_sum = 150000;
            expected_cash -= 150000;
            expected_meta_ops = 3;
        }
        else if (stage == CrashStage::AroundCheckpoint)
        {
            expected_fin_cnt = 20;
            expected_fin_sum = 500000;
            expected_cash -= 500000;
            expected_meta_ops = 20;
        }

        result.fin_count_after = inv.fin_count;
        result.fin_sum_after = inv.fin_sum;
        result.studio_cash_after = actual_studio1_cash;
        result.expected_cash_after = expected_cash;
        result.expected_fin_count_after = expected_fin_cnt;

        result.state_expected =
            (inv.fin_count == expected_fin_cnt) &&
            (inv.fin_sum == expected_fin_sum) &&
            (actual_studio1_cash == expected_cash) &&
            (inv.guard_count == expected_fin_cnt) &&
            (inv.meta_op_count == expected_meta_ops) &&
            (inv.meta_total_spent == expected_fin_sum);

        remove_sqlite_artifacts(db_path);
        std::filesystem::remove(ready_path, ec);
        return result;
    }

    std::vector<CrashRecoveryCaseResult> run_recovery_suite(
        const std::string& executable_path,
        const std::string& work_dir,
        const std::vector<sqlite::SqliteDatabaseConfig>& configs
    )
    {
        std::vector<CrashRecoveryCaseResult> all;
        const CrashStage stages[] = {
            CrashStage::BeforeBegin,
            CrashStage::AfterBegin,
            CrashStage::AfterFirstMutation,
            CrashStage::AfterAllWritesBeforeCommit,
            CrashStage::AfterConfirmedCommit,
            CrashStage::DuringSustainedWrites,
            CrashStage::AroundCheckpoint
        };

        for (const auto& cfg : configs)
        {
            for (const auto stage : stages)
            {
                // Checkpoint stage is meaningful for WAL configurations; skip on DELETE mode cleanly or test checkpoint fallback?
                if (stage == CrashStage::AroundCheckpoint && cfg.journal_mode != sqlite::JournalMode::Wal)
                {
                    continue;
                }
                all.push_back(run_interrupted_recovery_case(executable_path, work_dir, cfg, stage));
            }
        }
        return all;
    }
}
