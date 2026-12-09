#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_BOX_OFFICE_REPOSITORY_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_BOX_OFFICE_REPOSITORY_H

#include "../../../application/box_office/box_office_engine.h"
#include "../../../domain/box_office/box_office_types.h"
#include "../../sqlite/sqlite_connection.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::persistence::benchmark::box_office
{
    enum class BoxOfficeTxFailurePoint
    {
        None = 0,
        AfterSettlementInsertBeforeDailyUpdate = 1,
        AfterDailyUpdateBeforeLifetimeUpdate = 2,
        BeforeCommit = 3
    };

    struct PersistedBoxOfficeTotals
    {
        std::uint64_t settlement_count = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t total_tickets_sold = 0ULL;
        std::int64_t total_recognized_gross_minor = 0LL;
        std::int64_t movie_daily_gross_sum_minor = 0LL;
        std::int64_t market_daily_gross_sum_minor = 0LL;
        std::int64_t movie_lifetime_gross_sum_minor = 0LL;
        std::uint64_t movie_daily_rows = 0ULL;
        std::uint64_t market_daily_rows = 0ULL;
        std::uint64_t movie_lifetime_rows = 0ULL;
        bool integrity_ok = false;
        bool foreign_keys_ok = false;
    };

    bool create_box_office_benchmark_schema(
        sqlite::SqliteConnection& conn,
        std::string* error_message = nullptr
    );

    domain::box_office::SettlementResult execute_atomic_settlement_transaction(
        sqlite::SqliteConnection& conn,
        const domain::box_office::FinalizedScreeningInput& input,
        std::int64_t current_simulation_minute,
        BoxOfficeTxFailurePoint inject_failure = BoxOfficeTxFailurePoint::None,
        bool explicit_rollback = false
    );

    bool execute_batched_settlement_transaction(
        sqlite::SqliteConnection& conn,
        const std::vector<domain::box_office::FinalizedScreeningInput>& batch,
        std::int64_t current_simulation_minute,
        std::size_t& out_recognized_count,
        std::string* error_message = nullptr
    );

    bool inspect_box_office_db_totals(
        sqlite::SqliteConnection& conn,
        PersistedBoxOfficeTotals& out_totals,
        std::string* error_message = nullptr
    );

    bool verify_box_office_db_parity(
        sqlite::SqliteConnection& conn,
        const application::box_office::BoxOfficeEngine& reference_engine,
        std::string* error_message = nullptr
    );
}

#endif
