#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_TRANSACTION_FIXTURE_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_TRANSACTION_FIXTURE_H

#include "../../../domain/world/world.h"
#include "../../../domain/world/world_config.h"
#include "../sqlite_benchmark_repository.h"
#include "../../sqlite/sqlite_connection.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::persistence::benchmark::tx
{
    enum class IndexProfile
    {
        OriginalNine = 0,
        CoveringC4Nine = 1
    };

    enum class AtomicFailurePoint
    {
        None = 0,
        AfterBeginBeforeFundsCheck = 1,
        AfterStudioDebit = 2,
        AfterOperationGuard = 3,
        AfterFinancialInsert = 4,
        BeforeCommit = 5
    };

    struct AtomicStudioExpenseOp
    {
        std::int64_t op_id = 0;
        std::int64_t financial_id = 0;
        std::uint32_t studio_id = 0;
        std::uint32_t movie_id = 0;
        std::uint32_t record_day = 1;
        std::int64_t amount_minor = 0;
        std::uint32_t kind = 1;
    };

    struct AtomicOpOutcome
    {
        bool ok = false;
        bool committed = false;
        bool rejected_insufficient_funds = false;
        bool rejected_duplicate_op = false;
        bool rejected_boundary = false;
        bool rejected_fk = false;
        std::string error;
    };

    struct TxInvariantSummary
    {
        std::uint64_t studio_count = 0;
        std::int64_t min_studio_cash = 0;
        std::int64_t total_studio_cash = 0;
        std::uint64_t fin_count = 0;
        std::int64_t fin_sum = 0;
        std::uint64_t guard_count = 0;
        std::int64_t meta_current_day = 0;
        std::int64_t meta_op_count = 0;
        std::int64_t meta_total_spent = 0;
        std::uint64_t event_count = 0;
        std::uint64_t active_prod_count = 0;
        bool integrity_ok = false;
        bool foreign_keys_ok = false;
    };

    const char* index_profile_name(IndexProfile profile) noexcept;

    /**
     * Generates a benchmark world with optional sustained studio starting capital.
     */
    domain::world::World build_tx_world(
        const domain::world::WorldConfig& cfg,
        std::uint32_t seed,
        std::int64_t min_studio_cash = 0
    );

    /**
     * Creates T1.4 seven-table schema plus isolated T1.5 runtime transaction tables.
     */
    bool create_tx_schema(
        sqlite::SqliteConnection& conn,
        bool include_runtime_tables = true,
        std::string* error_message = nullptr
    );

    /**
     * Creates either the Original T1.4 nine indexes or the approved C4 covering nine indexes.
     */
    bool create_tx_indexes(
        sqlite::SqliteConnection& conn,
        IndexProfile profile,
        bool include_runtime_indexes = true,
        std::string* error_message = nullptr
    );

    /**
     * Seeds world entities (and initializes tx_meta row id=1 if runtime tables exist).
     */
    bool seed_tx_world(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
        bool initialize_meta = true,
        std::string* error_message = nullptr
    );

    /**
     * Executes a deterministic, 5-step atomic studio expense operation in an immediate transaction.
     */
    AtomicOpOutcome execute_atomic_studio_expense(
        sqlite::SqliteConnection& conn,
        const AtomicStudioExpenseOp& op,
        AtomicFailurePoint inject_failure = AtomicFailurePoint::None
    );

    /**
     * Executes one synthetic simulation day of sustained persistence work inside the caller's
     * active transaction (or in its own transaction if own_transaction is true).
     */
    bool execute_sustained_daily_persistence(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
        std::uint32_t day,
        std::int64_t& next_fin_id,
        std::int64_t& next_event_id,
        std::uint64_t& cumulative_tx_records,
        std::int64_t& cumulative_tx_amount,
        std::uint32_t records_per_day,
        std::int64_t tx_seq,
        bool own_transaction,
        std::string* error_message = nullptr
    );

    /**
     * Reads table counts, balances, metadata, integrity_check, and foreign_key_check.
     */
    bool inspect_tx_invariants(
        sqlite::SqliteConnection& conn,
        TxInvariantSummary& out_summary,
        std::string* error_message = nullptr
    );
}

#endif
