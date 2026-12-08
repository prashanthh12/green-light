#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_RECOVERY_WORKLOADS_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_RECOVERY_WORKLOADS_H

#include "../../sqlite/sqlite_configuration.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::persistence::benchmark::tx
{
    enum class CrashStage
    {
        BeforeBegin = 0,
        AfterBegin = 1,
        AfterFirstMutation = 2,
        AfterAllWritesBeforeCommit = 3,
        AfterConfirmedCommit = 4,
        DuringSustainedWrites = 5,
        AroundCheckpoint = 6
    };

    struct CrashRecoveryCaseResult
    {
        std::string config_label;
        std::string stage_name;
        bool child_launched = false;
        bool ready_observed = false;
        bool child_terminated = false;
        bool reopen_ok = false;
        bool integrity_ok = false;
        bool foreign_keys_ok = false;
        bool state_expected = false;
        std::uint64_t fin_count_after = 0;
        std::int64_t fin_sum_after = 0;
        std::int64_t studio_cash_after = 0;
        std::int64_t expected_cash_after = 0;
        std::uint64_t expected_fin_count_after = 0;
        std::string details;

        bool passed() const noexcept
        {
            return child_launched && ready_observed && child_terminated &&
                   reopen_ok && integrity_ok && foreign_keys_ok && state_expected;
        }
    };

    const char* crash_stage_name(CrashStage stage) noexcept;
    bool parse_crash_stage(const std::string& name, CrashStage& out_stage) noexcept;

    /**
     * Child-process entry point executed when invoked with --mode=recovery-child.
     */
    int run_recovery_child_process(
        const std::string& db_path,
        const sqlite::SqliteDatabaseConfig& config,
        CrashStage stage,
        const std::string& ready_file
    );

    /**
     * Initializes an isolated temp DB with MVP world (studio 1 cash = initial_cash),
     * launches a child process with executable_path --mode=recovery-child ..., waits for
     * the stage signal, terminates ONLY that child process, reopens and checks invariants.
     */
    CrashRecoveryCaseResult run_interrupted_recovery_case(
        const std::string& executable_path,
        const std::string& work_dir,
        const sqlite::SqliteDatabaseConfig& config,
        CrashStage stage
    );

    /**
     * Runs the full 7-stage interrupted process recovery matrix for one or more configurations.
     */
    std::vector<CrashRecoveryCaseResult> run_recovery_suite(
        const std::string& executable_path,
        const std::string& work_dir,
        const std::vector<sqlite::SqliteDatabaseConfig>& configs
    );
}

#endif
