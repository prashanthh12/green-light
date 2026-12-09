#include "booking_repository.h"
#include "../../sqlite/sqlite_transaction.h"

#include <limits>

namespace greenlight::persistence::benchmark::booking
{
    namespace
    {
        inline constexpr const char* kBookingSchemaSql = R"SQL(
            CREATE TABLE bk_screening (
                id INTEGER PRIMARY KEY,
                movie_id INTEGER NOT NULL,
                screen_id INTEGER NOT NULL,
                market_id INTEGER NOT NULL,
                booking_open_minute INTEGER NOT NULL CHECK(booking_open_minute >= 0),
                start_minute INTEGER NOT NULL CHECK(start_minute >= booking_open_minute),
                end_minute INTEGER NOT NULL CHECK(end_minute > start_minute),
                seat_capacity INTEGER NOT NULL CHECK(seat_capacity > 0),
                tickets_sold INTEGER NOT NULL CHECK(tickets_sold >= 0 AND tickets_sold <= seat_capacity),
                ticket_price_minor INTEGER NOT NULL CHECK(ticket_price_minor > 0),
                gross_booked_minor INTEGER NOT NULL CHECK(gross_booked_minor >= 0),
                status INTEGER NOT NULL CHECK(status BETWEEN 0 AND 3)
            );

            CREATE TABLE bk_booking_order (
                operation_id INTEGER PRIMARY KEY,
                screening_id INTEGER NOT NULL REFERENCES bk_screening(id),
                quantity INTEGER NOT NULL CHECK(quantity > 0),
                unit_price_minor INTEGER NOT NULL CHECK(unit_price_minor > 0),
                gross_amount_minor INTEGER NOT NULL CHECK(gross_amount_minor > 0),
                booking_minute INTEGER NOT NULL CHECK(booking_minute >= 0)
            );

            CREATE INDEX idx_bk_order_screening ON bk_booking_order(screening_id, operation_id);
        )SQL";

        bool check_mul_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
        {
            if (a < 0LL || b < 0LL) return false;
            if (a == 0LL || b == 0LL) { out = 0LL; return true; }
            if (a > std::numeric_limits<std::int64_t>::max() / b) return false;
            out = a * b;
            return true;
        }

        bool check_add_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
        {
            if (b > 0LL && a > std::numeric_limits<std::int64_t>::max() - b) return false;
            if (b < 0LL && a < std::numeric_limits<std::int64_t>::min() - b) return false;
            out = a + b;
            return true;
        }
    }

    bool create_booking_benchmark_schema(
        sqlite::SqliteConnection& conn,
        std::string* error_message
    )
    {
        if (!conn.execute(kBookingSchemaSql))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }
        return true;
    }

    bool seed_screenings(
        sqlite::SqliteConnection& conn,
        const std::vector<domain::exhibition::Screening>& screenings,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        sqlite::SqliteTransaction tx(conn);
        if (!tx.begin()) return fail(tx.last_error());

        auto stmt = conn.prepare(
            "INSERT INTO bk_screening(id, movie_id, screen_id, market_id, booking_open_minute, "
            "start_minute, end_minute, seat_capacity, tickets_sold, ticket_price_minor, gross_booked_minor, status) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);"
        );
        if (!stmt.is_valid()) return fail(conn.last_error());

        for (const auto& s : screenings)
        {
            if (!stmt.reset() ||
                !stmt.bind_int64(1, static_cast<std::int64_t>(s.id)) ||
                !stmt.bind_uint32(2, s.movie_id) ||
                !stmt.bind_uint32(3, s.screen_id) ||
                !stmt.bind_uint32(4, s.market_id) ||
                !stmt.bind_int64(5, s.booking_open_minute) ||
                !stmt.bind_int64(6, s.start_minute) ||
                !stmt.bind_int64(7, s.end_minute) ||
                !stmt.bind_uint32(8, s.seat_capacity) ||
                !stmt.bind_uint32(9, s.tickets_sold) ||
                !stmt.bind_int64(10, s.ticket_price_minor) ||
                !stmt.bind_int64(11, s.gross_booked_minor) ||
                !stmt.bind_int32(12, static_cast<std::int32_t>(s.status)) ||
                !stmt.step_done())
            {
                return fail(stmt.last_error());
            }
        }

        if (!tx.commit()) return fail(tx.last_error());
        return true;
    }

    domain::exhibition::BookingResult execute_atomic_booking_transaction(
        sqlite::SqliteConnection& conn,
        const domain::exhibition::BookingRequest& request,
        std::uint32_t min_tickets_per_request,
        std::uint32_t max_tickets_per_request,
        BookingTxFailurePoint inject_failure,
        bool explicit_rollback
    )
    {
        using domain::exhibition::BookingResult;
        using domain::exhibition::BookingStatusCode;

        BookingResult res;
        if (request.operation_id == 0ULL || request.booking_minute < 0LL)
        {
            res.status = BookingStatusCode::InvalidState;
            res.rejection_reason = "Invalid operation ID or negative timestamp.";
            return res;
        }
        if (request.quantity < min_tickets_per_request || request.quantity > max_tickets_per_request)
        {
            res.status = BookingStatusCode::InvalidQuantity;
            res.rejection_reason = "Quantity outside limits.";
            return res;
        }

        sqlite::SqliteTransaction tx(conn);
        if (!tx.begin())
        {
            res.status = BookingStatusCode::InvalidState;
            res.rejection_reason = tx.last_error();
            return res;
        }

        // 1. Check duplicate operation ID.
        {
            auto dup = conn.prepare("SELECT 1 FROM bk_booking_order WHERE operation_id = ?;");
            if (!dup.is_valid() || !dup.bind_int64(1, static_cast<std::int64_t>(request.operation_id)))
            {
                res.status = BookingStatusCode::InvalidState;
                res.rejection_reason = conn.last_error();
                return res;
            }
            bool has_row = false, done = false;
            if (!dup.step(has_row, done))
            {
                res.status = BookingStatusCode::InvalidState;
                res.rejection_reason = dup.last_error();
                return res;
            }
            if (has_row)
            {
                res.status = BookingStatusCode::DuplicateOperation;
                res.rejection_reason = "Duplicate operation ID in database.";
                return res;
            }
        }

        // 2. Inspect target screening state and window.
        std::int64_t open_min = 0, start_min = 0, cap = 0, sold = 0, price = 0, gross = 0, status = 0;
        {
            auto q = conn.prepare(
                "SELECT booking_open_minute, start_minute, seat_capacity, tickets_sold, "
                "ticket_price_minor, gross_booked_minor, status FROM bk_screening WHERE id = ?;"
            );
            if (!q.is_valid() || !q.bind_int64(1, static_cast<std::int64_t>(request.screening_id)))
            {
                res.status = BookingStatusCode::InvalidState;
                res.rejection_reason = conn.last_error();
                return res;
            }
            bool has_row = false, done = false;
            if (!q.step(has_row, done))
            {
                res.status = BookingStatusCode::InvalidState;
                res.rejection_reason = q.last_error();
                return res;
            }
            if (!has_row)
            {
                res.status = BookingStatusCode::InvalidScreening;
                res.rejection_reason = "Screening not found in database.";
                return res;
            }
            open_min = q.column_int64(0);
            start_min = q.column_int64(1);
            cap = q.column_int64(2);
            sold = q.column_int64(3);
            price = q.column_int64(4);
            gross = q.column_int64(5);
            status = q.column_int64(6);
        }

        if (status == static_cast<std::int64_t>(domain::exhibition::ScreeningStatus::Closed))
        {
            res.status = BookingStatusCode::BookingClosed;
            res.rejection_reason = "Screening is closed.";
            return res;
        }
        if (request.booking_minute < open_min)
        {
            res.status = BookingStatusCode::BookingNotOpen;
            res.rejection_reason = "Booking not open.";
            return res;
        }
        if (request.booking_minute >= start_min)
        {
            res.status = BookingStatusCode::BookingClosed;
            res.rejection_reason = "Booking closed at screening start.";
            return res;
        }

        const std::int64_t qty_i64 = static_cast<std::int64_t>(request.quantity);
        if (cap - sold < qty_i64)
        {
            res.status = BookingStatusCode::InsufficientCapacity;
            res.rejection_reason = "Insufficient capacity.";
            return res;
        }

        std::int64_t booking_gross = 0, next_gross = 0;
        if (!check_mul_i64(qty_i64, price, booking_gross) ||
            !check_add_i64(gross, booking_gross, next_gross))
        {
            res.status = BookingStatusCode::ArithmeticOverflow;
            res.rejection_reason = "Monetary overflow.";
            return res;
        }

        // 3. Update screening capacity and booked gross.
        {
            const std::int32_t next_status = (sold + qty_i64 == cap)
                ? static_cast<std::int32_t>(domain::exhibition::ScreeningStatus::SoldOut)
                : static_cast<std::int32_t>(domain::exhibition::ScreeningStatus::Open);

            auto upd = conn.prepare(
                "UPDATE bk_screening SET tickets_sold = tickets_sold + ?, "
                "gross_booked_minor = ?, status = ? "
                "WHERE id = ? AND tickets_sold + ? <= seat_capacity;"
            );
            if (!upd.is_valid() ||
                !upd.bind_int64(1, qty_i64) ||
                !upd.bind_int64(2, next_gross) ||
                !upd.bind_int32(3, next_status) ||
                !upd.bind_int64(4, static_cast<std::int64_t>(request.screening_id)) ||
                !upd.bind_int64(5, qty_i64) ||
                !upd.step_done())
            {
                res.status = BookingStatusCode::InvalidState;
                res.rejection_reason = conn.last_error();
                return res;
            }
            if (sqlite3_changes(conn.handle()) != 1)
            {
                res.status = BookingStatusCode::InsufficientCapacity;
                res.rejection_reason = "Capacity update conflict.";
                return res;
            }
        }

        if (inject_failure == BookingTxFailurePoint::AfterCapacityUpdateBeforeOrderInsert)
        {
            res.status = BookingStatusCode::InvalidState;
            res.rejection_reason = "Injected failure after capacity update before order insert.";
            return res;
        }

        // 4. Insert operation guard / order row.
        {
            auto ins = conn.prepare(
                "INSERT INTO bk_booking_order(operation_id, screening_id, quantity, "
                "unit_price_minor, gross_amount_minor, booking_minute) VALUES (?, ?, ?, ?, ?, ?);"
            );
            if (!ins.is_valid() ||
                !ins.bind_int64(1, static_cast<std::int64_t>(request.operation_id)) ||
                !ins.bind_int64(2, static_cast<std::int64_t>(request.screening_id)) ||
                !ins.bind_int64(3, qty_i64) ||
                !ins.bind_int64(4, price) ||
                !ins.bind_int64(5, booking_gross) ||
                !ins.bind_int64(6, request.booking_minute) ||
                !ins.step_done())
            {
                res.status = BookingStatusCode::DuplicateOperation;
                res.rejection_reason = conn.last_error();
                return res;
            }
        }

        if (inject_failure == BookingTxFailurePoint::BeforeCommit)
        {
            res.status = BookingStatusCode::InvalidState;
            res.rejection_reason = "Injected failure before COMMIT.";
            return res;
        }

        if (explicit_rollback)
        {
            (void)tx.rollback();
            res.status = BookingStatusCode::InvalidState;
            res.rejection_reason = "Explicit rollback requested.";
            return res;
        }

        if (!tx.commit())
        {
            res.status = BookingStatusCode::InvalidState;
            res.rejection_reason = tx.last_error();
            return res;
        }

        res.accepted = true;
        res.status = BookingStatusCode::Accepted;
        res.accepted_quantity = request.quantity;
        res.gross_amount_minor = booking_gross;
        return res;
    }

    bool inspect_booking_db_totals(
        sqlite::SqliteConnection& conn,
        PersistedBookingTotals& out_totals,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        out_totals = PersistedBookingTotals{};
        {
            auto q = conn.prepare(
                "SELECT COUNT(*), COALESCE(SUM(seat_capacity), 0), "
                "COALESCE(SUM(tickets_sold), 0), COALESCE(SUM(gross_booked_minor), 0) "
                "FROM bk_screening;"
            );
            bool has_row = false, done = false;
            if (!q.is_valid() || !q.step(has_row, done) || !has_row)
            {
                return fail(conn.last_error());
            }
            out_totals.screening_count = static_cast<std::uint64_t>(q.column_int64(0));
            out_totals.total_capacity = static_cast<std::uint64_t>(q.column_int64(1));
            out_totals.total_tickets_sold = static_cast<std::uint64_t>(q.column_int64(2));
            out_totals.total_gross_booked_minor = q.column_int64(3);
        }

        {
            auto q = conn.prepare(
                "SELECT COUNT(*), COALESCE(SUM(quantity), 0), COALESCE(SUM(gross_amount_minor), 0) "
                "FROM bk_booking_order;"
            );
            bool has_row = false, done = false;
            if (!q.is_valid() || !q.step(has_row, done) || !has_row)
            {
                return fail(conn.last_error());
            }
            out_totals.order_count = static_cast<std::uint64_t>(q.column_int64(0));
            out_totals.order_ticket_sum = static_cast<std::uint64_t>(q.column_int64(1));
            out_totals.order_gross_sum_minor = q.column_int64(2);
        }

        std::string integrity;
        if (!conn.query_text("PRAGMA integrity_check;", integrity)) return fail(conn.last_error());
        out_totals.integrity_ok = (integrity == "ok");

        auto fk = conn.prepare("PRAGMA foreign_key_check;");
        bool has_fk = false, fk_done = false;
        if (!fk.is_valid() || !fk.step(has_fk, fk_done)) return fail(conn.last_error());
        out_totals.foreign_keys_ok = (!has_fk && fk_done);

        return true;
    }

    bool verify_booking_db_parity(
        sqlite::SqliteConnection& conn,
        const application::booking::BookingEngine& reference_engine,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        PersistedBookingTotals db_tot;
        if (!inspect_booking_db_totals(conn, db_tot, error_message)) return false;
        if (!db_tot.integrity_ok || !db_tot.foreign_keys_ok)
        {
            return fail("Database failed integrity_check or foreign_key_check.");
        }

        const auto& ref = reference_engine.state().totals;
        if (db_tot.screening_count != reference_engine.state().screenings.size() ||
            db_tot.total_capacity != ref.total_capacity ||
            db_tot.total_tickets_sold != ref.tickets_accepted ||
            db_tot.total_gross_booked_minor != ref.gross_booked_minor ||
            db_tot.order_count != ref.accepted_bookings ||
            db_tot.order_ticket_sum != ref.tickets_accepted ||
            db_tot.order_gross_sum_minor != ref.gross_booked_minor)
        {
            return fail("Global booking DB totals diverge from in-memory reference.");
        }

        // Per-screening verification.
        auto stmt = conn.prepare(
            "SELECT id, tickets_sold, gross_booked_minor, status FROM bk_screening ORDER BY id ASC;"
        );
        if (!stmt.is_valid()) return fail(conn.last_error());

        std::size_t row_count = 0;
        bool has_row = false, done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            ++row_count;
            const std::uint64_t sid = static_cast<std::uint64_t>(stmt.column_int64(0));
            const std::uint32_t db_sold = static_cast<std::uint32_t>(stmt.column_int64(1));
            const std::int64_t db_gross = stmt.column_int64(2);
            const auto db_status = static_cast<domain::exhibition::ScreeningStatus>(stmt.column_int64(3));

            const auto* s = reference_engine.find_screening(sid);
            if (s == nullptr || s->tickets_sold != db_sold ||
                s->gross_booked_minor != db_gross || s->status != db_status)
            {
                return fail("Per-screening DB state diverges from in-memory reference.");
            }
        }
        if (!done || row_count != reference_engine.state().screenings.size())
        {
            return fail("Screening count mismatch during per-screening DB parity check.");
        }
        return true;
    }
}
