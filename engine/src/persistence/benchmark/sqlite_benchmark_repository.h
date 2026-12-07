#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_SQLITE_BENCHMARK_REPOSITORY_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_SQLITE_BENCHMARK_REPOSITORY_H

#include "../../domain/world/world.h"
#include "../sqlite/sqlite_connection.h"
#include "../sqlite/sqlite_statement.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::persistence::benchmark
{
    struct FinancialRecord
    {
        std::uint32_t id = 0U;
        std::uint32_t studio_id = 0U;
        std::uint32_t movie_id = 0U;
        std::uint32_t record_day = 0U;
        std::int64_t amount_minor = 0LL;
        std::uint32_t kind = 0U;
    };

    struct QueryOutcome
    {
        bool ok = false;
        std::uint64_t row_count = 0ULL;
        std::uint64_t result_hash = 0ULL;
        std::int64_t aggregate_sum = 0LL;
        std::string error;
    };

    struct QueryWorkloadSpec
    {
        const char* id = nullptr;
        const char* description = nullptr;
        const char* sql = nullptr;
    };

    std::vector<FinancialRecord> generate_financial_records(
        const domain::world::World& world,
        std::uint32_t record_count,
        std::uint32_t seed
    );

    bool create_benchmark_schema(
        sqlite::SqliteConnection& conn,
        std::string* error_message = nullptr
    );

    bool create_benchmark_indexes(
        sqlite::SqliteConnection& conn,
        std::string* error_message = nullptr
    );

    bool insert_world_entities(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
        std::string* error_message = nullptr
    );

    bool insert_financial_records(
        sqlite::SqliteConnection& conn,
        const std::vector<FinancialRecord>& records,
        std::string* error_message = nullptr
    );

    bool retrieve_world_entities(
        sqlite::SqliteConnection& conn,
        domain::world::World& out_world,
        std::string* error_message = nullptr
    );

    bool retrieve_financial_summary(
        sqlite::SqliteConnection& conn,
        std::uint64_t& out_count,
        std::int64_t& out_total_amount,
        std::string* error_message = nullptr
    );

    bool verify_database_integrity(
        sqlite::SqliteConnection& conn,
        std::string* error_message = nullptr
    );

    const std::vector<QueryWorkloadSpec>& get_query_workloads();

    // Prepares, binds, executes, and finalizes the query in one call.
    QueryOutcome execute_query_workload(
        sqlite::SqliteConnection& conn,
        std::size_t query_index
    );

    // Prepares a reusable statement for query_index (outside timed execution).
    sqlite::SqliteStatement prepare_query_statement(
        sqlite::SqliteConnection& conn,
        std::size_t query_index
    );

    // Resets, binds, and executes an already-prepared statement (execute-only timing).
    QueryOutcome execute_prepared_query(
        sqlite::SqliteStatement& stmt,
        std::size_t query_index
    );

    std::string explain_query_plan(
        sqlite::SqliteConnection& conn,
        std::size_t query_index
    );

    // Independently computes Q01-Q20 results in C++ from in-memory fixtures and
    // verifies exact equality with SQLite query outcomes.
    bool verify_queries_against_cpp_fixture(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
        const std::vector<FinancialRecord>& records,
        std::string* error_message = nullptr
    );
}

#endif
