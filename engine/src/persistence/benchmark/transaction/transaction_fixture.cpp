#include "transaction_fixture.h"

#include "../../../application/world/world_generator.h"
#include "../sqlite_benchmark_schema.h"
#include "../../sqlite/sqlite_transaction.h"

#include <algorithm>
#include <limits>

namespace greenlight::persistence::benchmark::tx
{
    namespace
    {
        inline constexpr const char* kTxRuntimeSchemaSql = R"SQL(
            CREATE TABLE tx_meta (
                id INTEGER PRIMARY KEY CHECK(id = 1),
                current_day INTEGER NOT NULL CHECK(current_day >= 0),
                last_seq INTEGER NOT NULL CHECK(last_seq >= 0),
                op_count INTEGER NOT NULL CHECK(op_count >= 0),
                total_spent_minor INTEGER NOT NULL CHECK(total_spent_minor >= 0)
            );

            CREATE TABLE tx_operation_guard (
                op_id INTEGER PRIMARY KEY,
                studio_id INTEGER NOT NULL REFERENCES studio(id),
                created_day INTEGER NOT NULL CHECK(created_day >= 1),
                amount_minor INTEGER NOT NULL CHECK(amount_minor > 0)
            );

            CREATE TABLE tx_active_production (
                id INTEGER PRIMARY KEY,
                studio_id INTEGER NOT NULL REFERENCES studio(id),
                movie_id INTEGER NOT NULL REFERENCES movie(id),
                stage INTEGER NOT NULL CHECK(stage BETWEEN 1 AND 3),
                remaining_days INTEGER NOT NULL CHECK(remaining_days >= 0),
                budget_minor INTEGER NOT NULL CHECK(budget_minor >= 0)
            );

            CREATE TABLE tx_event_log (
                id INTEGER PRIMARY KEY,
                event_day INTEGER NOT NULL CHECK(event_day >= 1),
                studio_id INTEGER NOT NULL REFERENCES studio(id),
                kind INTEGER NOT NULL,
                payload INTEGER NOT NULL
            );
        )SQL";

        inline constexpr const char* kOriginalNineIndexesSql = R"SQL(
            CREATE INDEX idx_studio_market ON studio(market_id);
            CREATE INDEX idx_actor_market_pop ON actor(market_id, popularity DESC, id);
            CREATE INDEX idx_director_market_skill ON director(market_id, skill DESC, id);
            CREATE INDEX idx_movie_studio_year ON movie(studio_id, release_year DESC, id);
            CREATE INDEX idx_movie_actor_year ON movie(lead_actor_id, release_year DESC, id);
            CREATE INDEX idx_movie_director_year ON movie(director_id, release_year DESC, id);
            CREATE INDEX idx_screen_market_cap ON cinema_screen(market_id, seating_capacity);
            CREATE INDEX idx_fin_studio_day ON financial_record(studio_id, record_day, id);
            CREATE INDEX idx_fin_movie_day ON financial_record(movie_id, record_day, id);
        )SQL";

        inline constexpr const char* kTxRuntimeIndexesSql = R"SQL(
            CREATE INDEX idx_tx_active_studio ON tx_active_production(studio_id, id);
            CREATE INDEX idx_tx_event_day ON tx_event_log(event_day, id);
        )SQL";

        bool check_add_i64(std::int64_t a, std::int64_t b, std::int64_t& out) noexcept
        {
            if (b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) return false;
            if (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b) return false;
            out = a + b;
            return true;
        }
    }

    const char* index_profile_name(IndexProfile profile) noexcept
    {
        return (profile == IndexProfile::OriginalNine) ? "Original-9" : "C4-Covering-9";
    }

    domain::world::World build_tx_world(
        const domain::world::WorldConfig& cfg,
        std::uint32_t seed,
        std::int64_t min_studio_cash
    )
    {
        auto gen = application::world::generate_world(cfg, seed);
        if (!gen.ok)
        {
            return {};
        }
        if (min_studio_cash > 0)
        {
            for (auto& s : gen.world.studios)
            {
                if (s.cash < min_studio_cash)
                {
                    s.cash = min_studio_cash;
                }
            }
        }
        return gen.world;
    }

    bool create_tx_schema(
        sqlite::SqliteConnection& conn,
        bool include_runtime_tables,
        std::string* error_message
    )
    {
        if (!create_benchmark_schema(conn, error_message))
        {
            return false;
        }
        if (include_runtime_tables && !conn.execute(kTxRuntimeSchemaSql))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }
        return true;
    }

    bool create_tx_indexes(
        sqlite::SqliteConnection& conn,
        IndexProfile profile,
        bool include_runtime_indexes,
        std::string* error_message
    )
    {
        if (profile == IndexProfile::OriginalNine)
        {
            if (!conn.execute(kOriginalNineIndexesSql))
            {
                if (error_message != nullptr) *error_message = conn.last_error();
                return false;
            }
        }
        else
        {
            if (!create_benchmark_indexes(conn, error_message))
            {
                return false;
            }
        }

        if (include_runtime_indexes && !conn.execute(kTxRuntimeIndexesSql))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }
        return true;
    }

    bool seed_tx_world(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
        bool initialize_meta,
        std::string* error_message
    )
    {
        if (!insert_world_entities(conn, world, error_message))
        {
            return false;
        }
        if (initialize_meta)
        {
            sqlite::SqliteTransaction tx(conn);
            if (!tx.begin())
            {
                if (error_message != nullptr) *error_message = conn.last_error();
                return false;
            }
            if (!conn.execute("INSERT INTO tx_meta(id, current_day, last_seq, op_count, total_spent_minor) VALUES (1, 0, 0, 0, 0);") ||
                !tx.commit())
            {
                if (error_message != nullptr) *error_message = conn.last_error();
                return false;
            }
        }
        return true;
    }

    AtomicOpOutcome execute_atomic_studio_expense(
        sqlite::SqliteConnection& conn,
        const AtomicStudioExpenseOp& op,
        AtomicFailurePoint inject_failure
    )
    {
        AtomicOpOutcome out;

        if (op.op_id <= 0 || op.financial_id <= 0 || op.amount_minor <= 0 ||
            op.record_day == 0U || op.kind < 1U || op.kind > 4U)
        {
            out.rejected_boundary = true;
            out.error = "Input failed checked domain bounds.";
            return out;
        }

        sqlite::SqliteTransaction tx(conn);
        if (!tx.begin())
        {
            out.error = tx.last_error().empty() ? conn.last_error() : tx.last_error();
            return out;
        }

        if (inject_failure == AtomicFailurePoint::AfterBeginBeforeFundsCheck)
        {
            out.error = "Injected failure after BEGIN before funds validation.";
            return out;
        }

        // 1. Validate sufficient studio funds and checked total_spent addition.
        std::int64_t current_cash = 0;
        {
            auto q = conn.prepare("SELECT cash FROM studio WHERE id = ?;");
            if (!q.is_valid() || !q.bind_int64(1, op.studio_id))
            {
                out.error = conn.last_error();
                return out;
            }
            bool has_row = false;
            bool done = false;
            if (!q.step(has_row, done))
            {
                out.error = q.last_error();
                return out;
            }
            if (!has_row)
            {
                out.rejected_fk = true;
                out.error = "Referenced studio_id does not exist.";
                return out;
            }
            current_cash = q.column_int64(0);
        }

        if (current_cash < op.amount_minor)
        {
            out.rejected_insufficient_funds = true;
            out.error = "Insufficient studio cash.";
            return out;
        }

        std::int64_t existing_total_spent = 0;
        if (!conn.query_int64("SELECT total_spent_minor FROM tx_meta WHERE id = 1;", existing_total_spent))
        {
            out.error = conn.last_error();
            return out;
        }
        std::int64_t next_total_spent = 0;
        if (!check_add_i64(existing_total_spent, op.amount_minor, next_total_spent))
        {
            out.rejected_boundary = true;
            out.error = "Integer overflow in cumulative spent total.";
            return out;
        }

        // 2. Debit studio balance.
        {
            auto upd = conn.prepare("UPDATE studio SET cash = cash - ? WHERE id = ? AND cash >= ?;");
            if (!upd.is_valid() ||
                !upd.bind_int64(1, op.amount_minor) ||
                !upd.bind_int64(2, op.studio_id) ||
                !upd.bind_int64(3, op.amount_minor))
            {
                out.error = conn.last_error();
                return out;
            }
            bool has_row = false;
            bool done = false;
            if (!upd.step(has_row, done) || sqlite3_changes(conn.handle()) != 1)
            {
                out.rejected_insufficient_funds = true;
                out.error = "Concurrent debit or insufficient funds during UPDATE.";
                return out;
            }
        }

        if (inject_failure == AtomicFailurePoint::AfterStudioDebit)
        {
            out.error = "Injected failure after studio cash debit.";
            return out;
        }

        // 3. Record idempotency operation guard (rejects duplicate op_id).
        {
            auto guard = conn.prepare(
                "INSERT INTO tx_operation_guard(op_id, studio_id, created_day, amount_minor) "
                "VALUES (?, ?, ?, ?);"
            );
            if (!guard.is_valid() ||
                !guard.bind_int64(1, op.op_id) ||
                !guard.bind_int64(2, op.studio_id) ||
                !guard.bind_int64(3, op.record_day) ||
                !guard.bind_int64(4, op.amount_minor))
            {
                out.error = conn.last_error();
                return out;
            }
            bool has_row = false;
            bool done = false;
            if (!guard.step(has_row, done))
            {
                const int ext = sqlite3_extended_errcode(conn.handle());
                if (ext == SQLITE_CONSTRAINT_PRIMARYKEY || ext == SQLITE_CONSTRAINT_UNIQUE)
                {
                    out.rejected_duplicate_op = true;
                }
                else if (ext == SQLITE_CONSTRAINT_FOREIGNKEY)
                {
                    out.rejected_fk = true;
                }
                out.error = guard.last_error();
                return out;
            }
        }

        if (inject_failure == AtomicFailurePoint::AfterOperationGuard)
        {
            out.error = "Injected failure after tx_operation_guard insert.";
            return out;
        }

        // 4. Insert financial record (FK checked against studio & movie).
        {
            auto fin = conn.prepare(
                "INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) "
                "VALUES (?, ?, ?, ?, ?, ?);"
            );
            if (!fin.is_valid() ||
                !fin.bind_int64(1, op.financial_id) ||
                !fin.bind_int64(2, op.studio_id) ||
                !fin.bind_int64(3, op.movie_id) ||
                !fin.bind_int64(4, op.record_day) ||
                !fin.bind_int64(5, op.amount_minor) ||
                !fin.bind_int64(6, op.kind))
            {
                out.error = conn.last_error();
                return out;
            }
            bool has_row = false;
            bool done = false;
            if (!fin.step(has_row, done))
            {
                const int ext = sqlite3_extended_errcode(conn.handle());
                if (ext == SQLITE_CONSTRAINT_FOREIGNKEY)
                {
                    out.rejected_fk = true;
                }
                out.error = fin.last_error();
                return out;
            }
        }

        if (inject_failure == AtomicFailurePoint::AfterFinancialInsert)
        {
            out.error = "Injected failure after financial_record insert.";
            return out;
        }

        // 5. Update metadata and commit.
        {
            auto meta = conn.prepare(
                "UPDATE tx_meta SET last_seq = ?, op_count = op_count + 1, total_spent_minor = ? WHERE id = 1;"
            );
            if (!meta.is_valid() ||
                !meta.bind_int64(1, op.op_id) ||
                !meta.bind_int64(2, next_total_spent))
            {
                out.error = conn.last_error();
                return out;
            }
            bool has_row = false;
            bool done = false;
            if (!meta.step(has_row, done))
            {
                out.error = meta.last_error();
                return out;
            }
        }

        if (inject_failure == AtomicFailurePoint::BeforeCommit)
        {
            out.error = "Injected failure immediately before COMMIT.";
            return out;
        }

        if (!tx.commit())
        {
            out.error = tx.last_error();
            return out;
        }

        out.ok = true;
        out.committed = true;
        return out;
    }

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
        std::string* error_message
    )
    {
        if (world.studios.empty() || world.movies.empty() || day == 0U || records_per_day == 0U)
        {
            if (error_message != nullptr) *error_message = "Invalid sustained daily persistence arguments.";
            return false;
        }

        auto fail = [&](const std::string& msg)
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        sqlite::SqliteTransaction local_tx(conn);
        if (own_transaction && !local_tx.begin())
        {
            return fail(conn.last_error());
        }

        auto fin_stmt = conn.prepare(
            "INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) "
            "VALUES (?, ?, ?, ?, ?, ?);"
        );
        auto studio_upd = conn.prepare(
            "UPDATE studio SET cash = cash + ? WHERE id = ?;"
        );
        auto prod_upsert = conn.prepare(
            "INSERT INTO tx_active_production(id, studio_id, movie_id, stage, remaining_days, budget_minor) "
            "VALUES (?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET stage = excluded.stage, remaining_days = excluded.remaining_days, "
            "budget_minor = excluded.budget_minor, movie_id = excluded.movie_id;"
        );
        auto evt_stmt = conn.prepare(
            "INSERT INTO tx_event_log(id, event_day, studio_id, kind, payload) VALUES (?, ?, ?, ?, ?);"
        );
        auto meta_stmt = conn.prepare(
            "UPDATE tx_meta SET current_day = ?, last_seq = ?, op_count = op_count + ?, "
            "total_spent_minor = ? WHERE id = 1;"
        );

        if (!fin_stmt.is_valid() || !studio_upd.is_valid() ||
            !prod_upsert.is_valid() || !evt_stmt.is_valid() || !meta_stmt.is_valid())
        {
            return fail(conn.last_error());
        }

        const std::size_t n_studios = world.studios.size();
        const std::size_t n_movies = world.movies.size();
        std::int64_t day_amount = 0;

        for (std::uint32_t i = 0U; i < records_per_day; ++i)
        {
            const std::size_t s_idx = (static_cast<std::size_t>(day) * 7U + i * 13U) % n_studios;
            const std::size_t m_idx = (static_cast<std::size_t>(day) * 31U + i * 17U) % n_movies;
            const std::uint32_t studio_id = world.studios[s_idx].id;
            const std::uint32_t movie_id = world.movies[m_idx].id;

            const std::int64_t expense = 25000LL + static_cast<std::int64_t>((day + i) % 500U) * 100LL;
            const std::int64_t revenue = expense + 5000LL; // net positive keeps sustained cash healthy across 3,650 days
            const std::int64_t net_delta = revenue - expense;
            const std::uint32_t kind = 1U + ((day + i) % 4U);

            if (!fin_stmt.reset() ||
                !fin_stmt.bind_int64(1, next_fin_id++) ||
                !fin_stmt.bind_int64(2, studio_id) ||
                !fin_stmt.bind_int64(3, movie_id) ||
                !fin_stmt.bind_int64(4, day) ||
                !fin_stmt.bind_int64(5, expense) ||
                !fin_stmt.bind_int64(6, kind))
            {
                return fail(fin_stmt.last_error());
            }
            bool has_row = false;
            bool done = false;
            if (!fin_stmt.step(has_row, done)) return fail(fin_stmt.last_error());

            if (!studio_upd.reset() ||
                !studio_upd.bind_int64(1, net_delta) ||
                !studio_upd.bind_int64(2, studio_id))
            {
                return fail(studio_upd.last_error());
            }
            if (!studio_upd.step(has_row, done)) return fail(studio_upd.last_error());

            // Cycle synthetic production rows per slot.
            const std::int64_t prod_slot = 1LL + static_cast<std::int64_t>(s_idx % 256U);
            const std::int64_t stage = 1LL + static_cast<std::int64_t>((day + i) % 3U);
            const std::int64_t rem = static_cast<std::int64_t>((day + i) % 10U);
            if (!prod_upsert.reset() ||
                !prod_upsert.bind_int64(1, prod_slot) ||
                !prod_upsert.bind_int64(2, studio_id) ||
                !prod_upsert.bind_int64(3, movie_id) ||
                !prod_upsert.bind_int64(4, stage) ||
                !prod_upsert.bind_int64(5, rem) ||
                !prod_upsert.bind_int64(6, expense * 10LL))
            {
                return fail(prod_upsert.last_error());
            }
            if (!prod_upsert.step(has_row, done)) return fail(prod_upsert.last_error());

            if (!evt_stmt.reset() ||
                !evt_stmt.bind_int64(1, next_event_id++) ||
                !evt_stmt.bind_int64(2, day) ||
                !evt_stmt.bind_int64(3, studio_id) ||
                !evt_stmt.bind_int64(4, stage) ||
                !evt_stmt.bind_int64(5, expense))
            {
                return fail(evt_stmt.last_error());
            }
            if (!evt_stmt.step(has_row, done)) return fail(evt_stmt.last_error());

            if (!check_add_i64(day_amount, expense, day_amount))
            {
                return fail("Day amount overflow.");
            }
        }

        if (!check_add_i64(cumulative_tx_amount, day_amount, cumulative_tx_amount))
        {
            return fail("Cumulative amount overflow.");
        }
        cumulative_tx_records += records_per_day;

        if (!meta_stmt.reset() ||
            !meta_stmt.bind_int64(1, day) ||
            !meta_stmt.bind_int64(2, tx_seq) ||
            !meta_stmt.bind_int64(3, records_per_day) ||
            !meta_stmt.bind_int64(4, cumulative_tx_amount))
        {
            return fail(meta_stmt.last_error());
        }
        bool has_row = false;
        bool done = false;
        if (!meta_stmt.step(has_row, done)) return fail(meta_stmt.last_error());

        if (own_transaction && !local_tx.commit())
        {
            return fail(local_tx.last_error());
        }
        return true;
    }

    bool inspect_tx_invariants(
        sqlite::SqliteConnection& conn,
        TxInvariantSummary& out_summary,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg)
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        std::int64_t val = 0;
        if (!conn.query_int64("SELECT COUNT(*) FROM studio;", val)) return fail(conn.last_error());
        out_summary.studio_count = static_cast<std::uint64_t>(val);
        if (!conn.query_int64("SELECT COALESCE(MIN(cash), 0) FROM studio;", out_summary.min_studio_cash))
        {
            return fail(conn.last_error());
        }
        if (!conn.query_int64("SELECT COALESCE(SUM(cash), 0) FROM studio;", out_summary.total_studio_cash))
        {
            return fail(conn.last_error());
        }
        if (!conn.query_int64("SELECT COUNT(*) FROM financial_record;", val)) return fail(conn.last_error());
        out_summary.fin_count = static_cast<std::uint64_t>(val);
        if (!conn.query_int64("SELECT COALESCE(SUM(amount_minor), 0) FROM financial_record;", out_summary.fin_sum))
        {
            return fail(conn.last_error());
        }
        if (!conn.query_int64("SELECT COUNT(*) FROM tx_operation_guard;", val)) return fail(conn.last_error());
        out_summary.guard_count = static_cast<std::uint64_t>(val);
        if (!conn.query_int64("SELECT current_day FROM tx_meta WHERE id = 1;", out_summary.meta_current_day))
        {
            return fail(conn.last_error());
        }
        if (!conn.query_int64("SELECT op_count FROM tx_meta WHERE id = 1;", out_summary.meta_op_count))
        {
            return fail(conn.last_error());
        }
        if (!conn.query_int64("SELECT total_spent_minor FROM tx_meta WHERE id = 1;", out_summary.meta_total_spent))
        {
            return fail(conn.last_error());
        }
        if (!conn.query_int64("SELECT COUNT(*) FROM tx_event_log;", val)) return fail(conn.last_error());
        out_summary.event_count = static_cast<std::uint64_t>(val);
        if (!conn.query_int64("SELECT COUNT(*) FROM tx_active_production;", val)) return fail(conn.last_error());
        out_summary.active_prod_count = static_cast<std::uint64_t>(val);

        std::string integrity_str;
        if (!conn.query_text("PRAGMA integrity_check;", integrity_str))
        {
            return fail(conn.last_error());
        }
        out_summary.integrity_ok = (integrity_str == "ok");

        auto fk_stmt = conn.prepare("PRAGMA foreign_key_check;");
        if (!fk_stmt.is_valid()) return fail(conn.last_error());
        bool has_fk_row = false;
        bool fk_done = false;
        if (!fk_stmt.step(has_fk_row, fk_done)) return fail(fk_stmt.last_error());
        out_summary.foreign_keys_ok = (!has_fk_row && fk_done);

        return true;
    }
}
