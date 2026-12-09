#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_BOOKING_REPOSITORY_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_BOOKING_REPOSITORY_H

#include "../../../application/booking/booking_engine.h"
#include "../../../domain/exhibition/screening_types.h"
#include "../../sqlite/sqlite_connection.h"

#include <cstdint>
#include <string>
#include <vector>

namespace greenlight::persistence::benchmark::booking
{
    enum class BookingTxFailurePoint
    {
        None = 0,
        AfterCapacityUpdateBeforeOrderInsert = 1,
        BeforeCommit = 2
    };

    struct PersistedBookingTotals
    {
        std::uint64_t screening_count = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t total_tickets_sold = 0ULL;
        std::int64_t total_gross_booked_minor = 0LL;
        std::uint64_t order_count = 0ULL;
        std::uint64_t order_ticket_sum = 0ULL;
        std::int64_t order_gross_sum_minor = 0LL;
        bool integrity_ok = false;
        bool foreign_keys_ok = false;
    };

    /**
     * Creates benchmark-only isolated SQLite tables for T1.6 booking verification.
     */
    bool create_booking_benchmark_schema(
        sqlite::SqliteConnection& conn,
        std::string* error_message = nullptr
    );

    bool seed_screenings(
        sqlite::SqliteConnection& conn,
        const std::vector<domain::exhibition::Screening>& screenings,
        std::string* error_message = nullptr
    );

    /**
     * Atomically updates screening seat inventory and records the booking order inside
     * an explicit SQLite IMMEDIATE transaction, rejecting invalid/duplicate/capacity/window
     * requests or rolling back cleanly on fault injection / explicit rollback.
     */
    domain::exhibition::BookingResult execute_atomic_booking_transaction(
        sqlite::SqliteConnection& conn,
        const domain::exhibition::BookingRequest& request,
        std::uint32_t min_tickets_per_request,
        std::uint32_t max_tickets_per_request,
        BookingTxFailurePoint inject_failure = BookingTxFailurePoint::None,
        bool explicit_rollback = false
    );

    bool inspect_booking_db_totals(
        sqlite::SqliteConnection& conn,
        PersistedBookingTotals& out_totals,
        std::string* error_message = nullptr
    );

    bool verify_booking_db_parity(
        sqlite::SqliteConnection& conn,
        const application::booking::BookingEngine& reference_engine,
        std::string* error_message = nullptr
    );
}

#endif
