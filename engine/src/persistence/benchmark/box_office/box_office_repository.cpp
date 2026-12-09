#include "box_office_repository.h"
#include "../../../core/math/checked_arithmetic.h"
#include "../../sqlite/sqlite_transaction.h"

#include <algorithm>
#include <vector>

namespace greenlight::persistence::benchmark::box_office
{
    namespace
    {
        inline constexpr const char* kBoxOfficeSchemaSql = R"SQL(
            CREATE TABLE bo_screening_settlement (
                settlement_id INTEGER PRIMARY KEY,
                screening_id INTEGER UNIQUE NOT NULL,
                movie_id INTEGER NOT NULL,
                screen_id INTEGER NOT NULL,
                market_id INTEGER NOT NULL,
                currency_code TEXT NOT NULL,
                start_minute INTEGER NOT NULL CHECK(start_minute >= 0),
                end_minute INTEGER NOT NULL CHECK(end_minute > start_minute),
                reporting_day INTEGER NOT NULL CHECK(reporting_day >= 0),
                seat_capacity INTEGER NOT NULL CHECK(seat_capacity > 0),
                tickets_sold INTEGER NOT NULL CHECK(tickets_sold >= 0 AND tickets_sold <= seat_capacity),
                ticket_price_minor INTEGER NOT NULL CHECK(ticket_price_minor > 0),
                recognized_gross_minor INTEGER NOT NULL CHECK(recognized_gross_minor = tickets_sold * ticket_price_minor),
                input_digest INTEGER NOT NULL
            );

            CREATE TABLE bo_movie_daily (
                movie_id INTEGER NOT NULL,
                reporting_day INTEGER NOT NULL,
                currency_code TEXT NOT NULL,
                settled_screenings INTEGER NOT NULL CHECK(settled_screenings >= 0),
                seat_capacity INTEGER NOT NULL CHECK(seat_capacity >= 0),
                tickets_sold INTEGER NOT NULL CHECK(tickets_sold >= 0),
                recognized_gross_minor INTEGER NOT NULL CHECK(recognized_gross_minor >= 0),
                PRIMARY KEY (movie_id, reporting_day, currency_code)
            );

            CREATE TABLE bo_market_daily (
                market_id INTEGER NOT NULL,
                reporting_day INTEGER NOT NULL,
                currency_code TEXT NOT NULL,
                settled_screenings INTEGER NOT NULL CHECK(settled_screenings >= 0),
                seat_capacity INTEGER NOT NULL CHECK(seat_capacity >= 0),
                tickets_sold INTEGER NOT NULL CHECK(tickets_sold >= 0),
                recognized_gross_minor INTEGER NOT NULL CHECK(recognized_gross_minor >= 0),
                PRIMARY KEY (market_id, reporting_day, currency_code)
            );

            CREATE TABLE bo_movie_lifetime (
                movie_id INTEGER NOT NULL,
                currency_code TEXT NOT NULL,
                release_day INTEGER NOT NULL CHECK(release_day >= 0),
                settled_screenings INTEGER NOT NULL CHECK(settled_screenings >= 0),
                seat_capacity INTEGER NOT NULL CHECK(seat_capacity >= 0),
                tickets_sold INTEGER NOT NULL CHECK(tickets_sold >= 0),
                recognized_gross_minor INTEGER NOT NULL CHECK(recognized_gross_minor >= 0),
                PRIMARY KEY (movie_id, currency_code)
            );

            CREATE INDEX idx_bo_settlement_movie_day ON bo_screening_settlement(movie_id, reporting_day);
        )SQL";

        struct PreparedSettlementStatements
        {
            sqlite::SqliteStatement find_by_settlement;
            sqlite::SqliteStatement find_by_screening;
            sqlite::SqliteStatement insert_settlement;
            sqlite::SqliteStatement upsert_movie_daily;
            sqlite::SqliteStatement upsert_market_daily;
            sqlite::SqliteStatement upsert_movie_lifetime;
            bool valid = false;
        };

        bool prepare_settlement_statements(
            sqlite::SqliteConnection& conn,
            PreparedSettlementStatements& stmts
        )
        {
            stmts.find_by_settlement = conn.prepare(
                "SELECT screening_id, input_digest FROM bo_screening_settlement WHERE settlement_id = ?;");
            stmts.find_by_screening = conn.prepare(
                "SELECT settlement_id, input_digest FROM bo_screening_settlement WHERE screening_id = ?;");
            stmts.insert_settlement = conn.prepare(
                "INSERT INTO bo_screening_settlement("
                "settlement_id, screening_id, movie_id, screen_id, market_id, currency_code, "
                "start_minute, end_minute, reporting_day, seat_capacity, tickets_sold, "
                "ticket_price_minor, recognized_gross_minor, input_digest) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
            stmts.upsert_movie_daily = conn.prepare(
                "INSERT INTO bo_movie_daily(movie_id, reporting_day, currency_code, "
                "settled_screenings, seat_capacity, tickets_sold, recognized_gross_minor) "
                "VALUES (?, ?, ?, 1, ?, ?, ?) "
                "ON CONFLICT(movie_id, reporting_day, currency_code) DO UPDATE SET "
                "settled_screenings = settled_screenings + 1, "
                "seat_capacity = seat_capacity + excluded.seat_capacity, "
                "tickets_sold = tickets_sold + excluded.tickets_sold, "
                "recognized_gross_minor = recognized_gross_minor + excluded.recognized_gross_minor;");
            stmts.upsert_market_daily = conn.prepare(
                "INSERT INTO bo_market_daily(market_id, reporting_day, currency_code, "
                "settled_screenings, seat_capacity, tickets_sold, recognized_gross_minor) "
                "VALUES (?, ?, ?, 1, ?, ?, ?) "
                "ON CONFLICT(market_id, reporting_day, currency_code) DO UPDATE SET "
                "settled_screenings = settled_screenings + 1, "
                "seat_capacity = seat_capacity + excluded.seat_capacity, "
                "tickets_sold = tickets_sold + excluded.tickets_sold, "
                "recognized_gross_minor = recognized_gross_minor + excluded.recognized_gross_minor;");
            stmts.upsert_movie_lifetime = conn.prepare(
                "INSERT INTO bo_movie_lifetime(movie_id, currency_code, release_day, "
                "settled_screenings, seat_capacity, tickets_sold, recognized_gross_minor) "
                "VALUES (?, ?, ?, 1, ?, ?, ?) "
                "ON CONFLICT(movie_id, currency_code) DO UPDATE SET "
                "release_day = MIN(release_day, excluded.release_day), "
                "settled_screenings = settled_screenings + 1, "
                "seat_capacity = seat_capacity + excluded.seat_capacity, "
                "tickets_sold = tickets_sold + excluded.tickets_sold, "
                "recognized_gross_minor = recognized_gross_minor + excluded.recognized_gross_minor;");

            stmts.valid = stmts.find_by_settlement.is_valid() &&
                          stmts.find_by_screening.is_valid() &&
                          stmts.insert_settlement.is_valid() &&
                          stmts.upsert_movie_daily.is_valid() &&
                          stmts.upsert_market_daily.is_valid() &&
                          stmts.upsert_movie_lifetime.is_valid();
            return stmts.valid;
        }

        domain::box_office::SettlementResult apply_settlement_step(
            PreparedSettlementStatements& stmts,
            const domain::box_office::FinalizedScreeningInput& input,
            std::int64_t current_simulation_minute,
            BoxOfficeTxFailurePoint inject_failure
        )
        {
            using domain::box_office::SettlementResult;
            using domain::box_office::SettlementStatusCode;

            auto rej = [](SettlementStatusCode c, const char* msg) noexcept -> SettlementResult
            {
                return SettlementResult{false, c, 0LL, 0LL, msg};
            };

            if (input.settlement_id == 0ULL || input.screening_id == 0ULL ||
                input.movie_id == 0U || input.screen_id == 0U || input.market_id == 0U ||
                !input.screening_eligible ||
                input.start_minute < 0LL || input.end_minute <= input.start_minute)
            {
                return rej(SettlementStatusCode::InvalidInput, "Invalid SQLite settlement input.");
            }
            if (!domain::box_office::is_valid_currency(input.currency))
            {
                return rej(SettlementStatusCode::InvalidMonetaryValue, "Invalid currency.");
            }
            if (input.seat_capacity == 0U || input.tickets_sold > input.seat_capacity)
            {
                return rej(SettlementStatusCode::InvalidCapacityOrTickets, "Invalid capacity or tickets sold.");
            }
            std::int64_t expected_gross = 0LL;
            if (input.ticket_price_minor <= 0LL || input.gross_booked_minor < 0LL ||
                !core::math::check_mul_i64(
                    static_cast<std::int64_t>(input.tickets_sold),
                    input.ticket_price_minor,
                    expected_gross))
            {
                return rej(SettlementStatusCode::ArithmeticOverflow, "Invalid or overflowing ticket math.");
            }
            if (expected_gross != input.gross_booked_minor)
            {
                return rej(SettlementStatusCode::InvalidMonetaryValue, "Gross mismatch.");
            }
            if (!input.booking_finalized)
            {
                return rej(SettlementStatusCode::BookingStateNotFinalized, "Booking state not finalized.");
            }
            if (input.end_minute > current_simulation_minute)
            {
                return rej(SettlementStatusCode::ScreeningNotEnded, "Screening has not ended.");
            }

            const std::uint64_t digest_u64 =
                application::box_office::BoxOfficeEngine::compute_input_digest(input);
            const std::int64_t digest_i64 = static_cast<std::int64_t>(digest_u64);
            const std::int64_t st_id_i64 = static_cast<std::int64_t>(input.settlement_id);
            const std::int64_t sc_id_i64 = static_cast<std::int64_t>(input.screening_id);

            // Check by settlement_id
            stmts.find_by_settlement.reset();
            stmts.find_by_settlement.bind_int64(1, st_id_i64);
            bool has_row = false, done = false;
            if (!stmts.find_by_settlement.step(has_row, done))
            {
                return rej(SettlementStatusCode::InvalidInput, "SQLite settlement lookup failed.");
            }
            bool matched_by_settlement = false;
            if (has_row)
            {
                const std::int64_t existing_sc = stmts.find_by_settlement.column_int64(0);
                const std::int64_t existing_dig = stmts.find_by_settlement.column_int64(1);
                if (existing_sc != sc_id_i64 || existing_dig != digest_i64)
                {
                    return rej(SettlementStatusCode::DuplicateConflict, "Conflicting settlement_id in SQLite.");
                }
                matched_by_settlement = true;
            }

            // Check by screening_id
            stmts.find_by_screening.reset();
            stmts.find_by_screening.bind_int64(1, sc_id_i64);
            has_row = false;
            done = false;
            if (!stmts.find_by_screening.step(has_row, done))
            {
                return rej(SettlementStatusCode::InvalidInput, "SQLite screening lookup failed.");
            }
            if (has_row)
            {
                const std::int64_t existing_st = stmts.find_by_screening.column_int64(0);
                const std::int64_t existing_dig = stmts.find_by_screening.column_int64(1);
                if (existing_st != st_id_i64 || existing_dig != digest_i64)
                {
                    return rej(SettlementStatusCode::DuplicateConflict, "Conflicting screening_id in SQLite.");
                }
                return rej(SettlementStatusCode::DuplicateIdentical, "Duplicate identical settlement in SQLite.");
            }
            if (matched_by_settlement)
            {
                return rej(SettlementStatusCode::DuplicateConflict, "Inconsistent settlement/screening index state.");
            }

            const std::int64_t rep_day = input.reporting_day();
            const std::string cur_name = domain::box_office::currency_code_name(input.currency);

            stmts.insert_settlement.reset();
            stmts.insert_settlement.bind_int64(1, st_id_i64);
            stmts.insert_settlement.bind_int64(2, sc_id_i64);
            stmts.insert_settlement.bind_uint32(3, input.movie_id);
            stmts.insert_settlement.bind_uint32(4, input.screen_id);
            stmts.insert_settlement.bind_uint32(5, input.market_id);
            stmts.insert_settlement.bind_text(6, cur_name);
            stmts.insert_settlement.bind_int64(7, input.start_minute);
            stmts.insert_settlement.bind_int64(8, input.end_minute);
            stmts.insert_settlement.bind_int64(9, rep_day);
            stmts.insert_settlement.bind_uint32(10, input.seat_capacity);
            stmts.insert_settlement.bind_uint32(11, input.tickets_sold);
            stmts.insert_settlement.bind_int64(12, input.ticket_price_minor);
            stmts.insert_settlement.bind_int64(13, input.gross_booked_minor);
            stmts.insert_settlement.bind_int64(14, digest_i64);
            if (!stmts.insert_settlement.step_done())
            {
                return rej(SettlementStatusCode::InvalidInput, "Failed inserting bo_screening_settlement.");
            }

            if (inject_failure == BoxOfficeTxFailurePoint::AfterSettlementInsertBeforeDailyUpdate)
            {
                return rej(SettlementStatusCode::InvalidInput, "Injected failure after settlement insert.");
            }

            stmts.upsert_movie_daily.reset();
            stmts.upsert_movie_daily.bind_uint32(1, input.movie_id);
            stmts.upsert_movie_daily.bind_int64(2, rep_day);
            stmts.upsert_movie_daily.bind_text(3, cur_name);
            stmts.upsert_movie_daily.bind_uint32(4, input.seat_capacity);
            stmts.upsert_movie_daily.bind_uint32(5, input.tickets_sold);
            stmts.upsert_movie_daily.bind_int64(6, input.gross_booked_minor);
            if (!stmts.upsert_movie_daily.step_done())
            {
                return rej(SettlementStatusCode::InvalidInput, "Failed upserting bo_movie_daily.");
            }

            stmts.upsert_market_daily.reset();
            stmts.upsert_market_daily.bind_uint32(1, input.market_id);
            stmts.upsert_market_daily.bind_int64(2, rep_day);
            stmts.upsert_market_daily.bind_text(3, cur_name);
            stmts.upsert_market_daily.bind_uint32(4, input.seat_capacity);
            stmts.upsert_market_daily.bind_uint32(5, input.tickets_sold);
            stmts.upsert_market_daily.bind_int64(6, input.gross_booked_minor);
            if (!stmts.upsert_market_daily.step_done())
            {
                return rej(SettlementStatusCode::InvalidInput, "Failed upserting bo_market_daily.");
            }

            if (inject_failure == BoxOfficeTxFailurePoint::AfterDailyUpdateBeforeLifetimeUpdate)
            {
                return rej(SettlementStatusCode::InvalidInput, "Injected failure after daily aggregate updates.");
            }

            stmts.upsert_movie_lifetime.reset();
            stmts.upsert_movie_lifetime.bind_uint32(1, input.movie_id);
            stmts.upsert_movie_lifetime.bind_text(2, cur_name);
            stmts.upsert_movie_lifetime.bind_int64(3, rep_day);
            stmts.upsert_movie_lifetime.bind_uint32(4, input.seat_capacity);
            stmts.upsert_movie_lifetime.bind_uint32(5, input.tickets_sold);
            stmts.upsert_movie_lifetime.bind_int64(6, input.gross_booked_minor);
            if (!stmts.upsert_movie_lifetime.step_done())
            {
                return rej(SettlementStatusCode::InvalidInput, "Failed upserting bo_movie_lifetime.");
            }

            if (inject_failure == BoxOfficeTxFailurePoint::BeforeCommit)
            {
                return rej(SettlementStatusCode::InvalidInput, "Injected failure before commit.");
            }

            return SettlementResult{
                true,
                SettlementStatusCode::Recognized,
                input.gross_booked_minor,
                rep_day,
                "Recognized"
            };
        }
    }

    bool create_box_office_benchmark_schema(
        sqlite::SqliteConnection& conn,
        std::string* error_message
    )
    {
        if (!conn.execute(kBoxOfficeSchemaSql))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }
        return true;
    }

    domain::box_office::SettlementResult execute_atomic_settlement_transaction(
        sqlite::SqliteConnection& conn,
        const domain::box_office::FinalizedScreeningInput& input,
        std::int64_t current_simulation_minute,
        BoxOfficeTxFailurePoint inject_failure,
        bool explicit_rollback
    )
    {
        using domain::box_office::SettlementResult;
        using domain::box_office::SettlementStatusCode;

        sqlite::SqliteTransaction tx(conn);
        if (!tx.begin())
        {
            return SettlementResult{false, SettlementStatusCode::InvalidInput, 0LL, 0LL, "Failed BEGIN IMMEDIATE."};
        }

        PreparedSettlementStatements stmts;
        if (!prepare_settlement_statements(conn, stmts))
        {
            (void)tx.rollback();
            return SettlementResult{false, SettlementStatusCode::InvalidInput, 0LL, 0LL, "Failed preparing settlement SQL."};
        }

        const auto res = apply_settlement_step(
            stmts, input, current_simulation_minute, inject_failure);
        if (!res.recognized)
        {
            (void)tx.rollback();
            return res;
        }
        if (explicit_rollback)
        {
            (void)tx.rollback();
            return SettlementResult{false, SettlementStatusCode::InvalidInput, 0LL, res.reporting_day, "Explicit rollback."};
        }
        if (!tx.commit())
        {
            (void)tx.rollback();
            return SettlementResult{false, SettlementStatusCode::InvalidInput, 0LL, res.reporting_day, "Commit failed."};
        }
        return res;
    }

    bool execute_batched_settlement_transaction(
        sqlite::SqliteConnection& conn,
        const std::vector<domain::box_office::FinalizedScreeningInput>& batch,
        std::int64_t current_simulation_minute,
        std::size_t& out_recognized_count,
        std::string* error_message
    )
    {
        out_recognized_count = 0U;
        sqlite::SqliteTransaction tx(conn);
        if (!tx.begin())
        {
            if (error_message != nullptr) *error_message = tx.last_error();
            return false;
        }

        PreparedSettlementStatements stmts;
        if (!prepare_settlement_statements(conn, stmts))
        {
            (void)tx.rollback();
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }

        for (const auto& item : batch)
        {
            const auto res = apply_settlement_step(
                stmts, item, current_simulation_minute, BoxOfficeTxFailurePoint::None);
            if (res.recognized) ++out_recognized_count;
        }
        if (!tx.commit())
        {
            (void)tx.rollback();
            if (error_message != nullptr) *error_message = tx.last_error();
            return false;
        }
        return true;
    }

    bool inspect_box_office_db_totals(
        sqlite::SqliteConnection& conn,
        PersistedBoxOfficeTotals& out_totals,
        std::string* error_message
    )
    {
        out_totals = PersistedBoxOfficeTotals{};
        auto capture_err = [&]() noexcept
        {
            if (error_message != nullptr) *error_message = conn.last_error();
        };

        {
            auto s = conn.prepare(
                "SELECT COUNT(*), COALESCE(SUM(seat_capacity),0), COALESCE(SUM(tickets_sold),0), COALESCE(SUM(recognized_gross_minor),0) FROM bo_screening_settlement;");
            bool has = false, done = false;
            if (!s.is_valid() || !s.step(has, done) || !has)
            {
                capture_err();
                return false;
            }
            out_totals.settlement_count = static_cast<std::uint64_t>(s.column_int64(0));
            out_totals.total_capacity = static_cast<std::uint64_t>(s.column_int64(1));
            out_totals.total_tickets_sold = static_cast<std::uint64_t>(s.column_int64(2));
            out_totals.total_recognized_gross_minor = s.column_int64(3);
        }
        {
            auto s = conn.prepare("SELECT COUNT(*), COALESCE(SUM(recognized_gross_minor),0) FROM bo_movie_daily;");
            bool has = false, done = false;
            if (!s.is_valid() || !s.step(has, done) || !has) return false;
            out_totals.movie_daily_rows = static_cast<std::uint64_t>(s.column_int64(0));
            out_totals.movie_daily_gross_sum_minor = s.column_int64(1);
        }
        {
            auto s = conn.prepare("SELECT COUNT(*), COALESCE(SUM(recognized_gross_minor),0) FROM bo_market_daily;");
            bool has = false, done = false;
            if (!s.is_valid() || !s.step(has, done) || !has) return false;
            out_totals.market_daily_rows = static_cast<std::uint64_t>(s.column_int64(0));
            out_totals.market_daily_gross_sum_minor = s.column_int64(1);
        }
        {
            auto s = conn.prepare("SELECT COUNT(*), COALESCE(SUM(recognized_gross_minor),0) FROM bo_movie_lifetime;");
            bool has = false, done = false;
            if (!s.is_valid() || !s.step(has, done) || !has) return false;
            out_totals.movie_lifetime_rows = static_cast<std::uint64_t>(s.column_int64(0));
            out_totals.movie_lifetime_gross_sum_minor = s.column_int64(1);
        }

        std::string ic;
        if (!conn.query_text("PRAGMA integrity_check;", ic)) return false;
        out_totals.integrity_ok = (ic == "ok");

        auto fk = conn.prepare("PRAGMA foreign_key_check;");
        bool fk_row = false, fk_done = false;
        if (!fk.is_valid() || !fk.step(fk_row, fk_done)) return false;
        out_totals.foreign_keys_ok = !fk_row;
        return true;
    }

    bool verify_box_office_db_parity(
        sqlite::SqliteConnection& conn,
        const application::box_office::BoxOfficeEngine& reference_engine,
        std::string* error_message
    )
    {
        PersistedBoxOfficeTotals db_tot;
        if (!inspect_box_office_db_totals(conn, db_tot, error_message)) return false;
        if (!db_tot.integrity_ok || !db_tot.foreign_keys_ok)
        {
            if (error_message != nullptr) *error_message = "SQLite integrity_check or foreign_key_check failed.";
            return false;
        }

        const auto& st = reference_engine.state();
        std::uint64_t ref_cap = 0ULL, ref_tkt = 0ULL;
        std::int64_t ref_gross = 0LL;
        for (const auto& ct : st.currency_totals)
        {
            ref_cap += ct.total_capacity;
            ref_tkt += ct.total_tickets_sold;
            ref_gross += ct.recognized_gross_minor;
        }
        if (db_tot.settlement_count != st.counters.recognized_screenings ||
            db_tot.total_capacity != ref_cap ||
            db_tot.total_tickets_sold != ref_tkt ||
            db_tot.total_recognized_gross_minor != ref_gross ||
            db_tot.movie_daily_gross_sum_minor != ref_gross ||
            db_tot.market_daily_gross_sum_minor != ref_gross ||
            db_tot.movie_lifetime_gross_sum_minor != ref_gross)
        {
            if (error_message != nullptr) *error_message = "Persisted SQLite totals diverge from BoxOfficeEngine totals.";
            return false;
        }

        // Verify per-movie lifetime parity.
        auto stmt = conn.prepare(
            "SELECT movie_id, currency_code, settled_screenings, seat_capacity, tickets_sold, recognized_gross_minor "
            "FROM bo_movie_lifetime ORDER BY currency_code, movie_id;");
        if (!stmt.is_valid()) return false;

        std::vector<application::box_office::MovieLifetimeAggregate> ref_movies = st.movie_lifetime;
        std::sort(ref_movies.begin(), ref_movies.end(),
                  [](const auto& a, const auto& b) noexcept
                  {
                      const std::string sa = domain::box_office::currency_code_name(a.currency);
                      const std::string sb = domain::box_office::currency_code_name(b.currency);
                      if (sa != sb) return sa < sb;
                      return a.movie_id < b.movie_id;
                  });

        std::size_t idx = 0U;
        while (true)
        {
            bool has_row = false, done = false;
            if (!stmt.step(has_row, done)) return false;
            if (!has_row) break;
            if (idx >= ref_movies.size())
            {
                if (error_message != nullptr) *error_message = "Extra rows in bo_movie_lifetime.";
                return false;
            }
            const auto& rm = ref_movies[idx++];
            if (static_cast<std::uint32_t>(stmt.column_int64(0)) != rm.movie_id ||
                stmt.column_text(1) != domain::box_office::currency_code_name(rm.currency) ||
                static_cast<std::uint64_t>(stmt.column_int64(2)) != rm.settled_screenings ||
                static_cast<std::uint64_t>(stmt.column_int64(3)) != rm.seat_capacity ||
                static_cast<std::uint64_t>(stmt.column_int64(4)) != rm.tickets_sold ||
                stmt.column_int64(5) != rm.recognized_gross_minor)
            {
                if (error_message != nullptr) *error_message = "Row mismatch in bo_movie_lifetime.";
                return false;
            }
        }
        return idx == ref_movies.size();
    }
}
