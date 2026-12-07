#include "sqlite_benchmark_repository.h"
#include "sqlite_benchmark_schema.h"

#include "../../core/random/random_engine.h"
#include "../sqlite/sqlite_transaction.h"

#include <algorithm>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace greenlight::persistence::benchmark
{
    namespace
    {
        inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
        inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

        inline void mix_u64(std::uint64_t& hash, std::uint64_t value) noexcept
        {
            for (int shift = 0; shift < 64; shift += 8)
            {
                hash ^= static_cast<std::uint64_t>((value >> shift) & 0xFFULL);
                hash *= kFnvPrime;
            }
        }

        inline void mix_i64(std::uint64_t& hash, std::int64_t value) noexcept
        {
            mix_u64(hash, static_cast<std::uint64_t>(value));
        }

        const std::vector<QueryWorkloadSpec>& query_specs_storage()
        {
            static const std::vector<QueryWorkloadSpec> kSpecs = {
                {
                    "Q01",
                    "Studios in market ordered by ID",
                    "SELECT id, cash FROM studio WHERE market_id = ? ORDER BY id;"
                },
                {
                    "Q02",
                    "Top popular actors in market (popularity >= 50)",
                    "SELECT id, skill, popularity FROM actor "
                    "WHERE market_id = ? AND popularity >= ? "
                    "ORDER BY popularity DESC, id ASC LIMIT 50;"
                },
                {
                    "Q03",
                    "Top skilled directors in market (skill >= 50)",
                    "SELECT id, skill, popularity FROM director "
                    "WHERE market_id = ? AND skill >= ? "
                    "ORDER BY skill DESC, id ASC LIMIT 50;"
                },
                {
                    "Q04",
                    "Studio movies released >= 2010",
                    "SELECT id, director_id, lead_actor_id, release_year FROM movie "
                    "WHERE studio_id = ? AND release_year >= ? "
                    "ORDER BY release_year DESC, id ASC;"
                },
                {
                    "Q05",
                    "Actor filmography by lead_actor_id",
                    "SELECT id, studio_id, release_year FROM movie "
                    "WHERE lead_actor_id = ? ORDER BY release_year DESC, id ASC;"
                },
                {
                    "Q06",
                    "Director filmography by director_id",
                    "SELECT id, studio_id, release_year FROM movie "
                    "WHERE director_id = ? ORDER BY release_year DESC, id ASC;"
                },
                {
                    "Q07",
                    "Cinema screens in market with capacity >= 200",
                    "SELECT id, seating_capacity FROM cinema_screen "
                    "WHERE market_id = ? AND seating_capacity >= ? ORDER BY id;"
                },
                {
                    "Q08",
                    "Studio financial records in day window [1, 1825]",
                    "SELECT id, movie_id, amount_minor FROM financial_record "
                    "WHERE studio_id = ? AND record_day BETWEEN ? AND ? "
                    "ORDER BY record_day, id LIMIT 100;"
                },
                {
                    "Q09",
                    "Movie financial records ordered by day",
                    "SELECT id, studio_id, record_day, amount_minor FROM financial_record "
                    "WHERE movie_id = ? ORDER BY record_day, id;"
                },
                {
                    "Q10",
                    "Studio financial count and total aggregate",
                    "SELECT COUNT(*), COALESCE(SUM(amount_minor), 0) "
                    "FROM financial_record WHERE studio_id = ?;"
                },
                {
                    "Q11",
                    "Movie financial count and total aggregate",
                    "SELECT COUNT(*), COALESCE(SUM(amount_minor), 0) "
                    "FROM financial_record WHERE movie_id = ?;"
                },
                {
                    "Q12",
                    "Market movies joined with studio, director, actor, and financials",
                    "SELECT m.id, s.id, d.skill, a.popularity, COUNT(f.id), "
                    "COALESCE(SUM(f.amount_minor), 0) "
                    "FROM movie m "
                    "JOIN studio s ON s.id = m.studio_id "
                    "JOIN director d ON d.id = m.director_id "
                    "JOIN actor a ON a.id = m.lead_actor_id "
                    "LEFT JOIN financial_record f ON f.movie_id = m.id "
                    "WHERE s.market_id = ? AND m.release_year >= ? "
                    "GROUP BY m.id ORDER BY m.id LIMIT 50;"
                },
                {
                    "Q13",
                    "Studio lookup by primary key",
                    "SELECT id, market_id, cash FROM studio WHERE id = ?;"
                },
                {
                    "Q14",
                    "Complete studio filmography",
                    "SELECT id, director_id, lead_actor_id, release_year FROM movie "
                    "WHERE studio_id = ? ORDER BY release_year DESC, id ASC;"
                },
                {
                    "Q15",
                    "Global top 100 actors ordered by popularity",
                    "SELECT id, market_id, skill, popularity FROM actor "
                    "ORDER BY popularity DESC, id ASC LIMIT 100;"
                },
                {
                    "Q16",
                    "Top 100 studios ordered by cash",
                    "SELECT id, market_id, cash FROM studio "
                    "ORDER BY cash DESC, id ASC LIMIT 100;"
                },
                {
                    "Q17",
                    "Total cinema seating capacity by market",
                    "SELECT market_id, COUNT(*), COALESCE(SUM(seating_capacity), 0) "
                    "FROM cinema_screen GROUP BY market_id ORDER BY market_id ASC;"
                },
                {
                    "Q18",
                    "Paginated historical movie retrieval (page 2, limit 50)",
                    "SELECT id, studio_id, director_id, lead_actor_id, release_year FROM movie "
                    "ORDER BY release_year DESC, id ASC LIMIT 50 OFFSET ?;"
                },
                {
                    "Q19",
                    "Global financial transaction count and total",
                    "SELECT COUNT(*), COALESCE(SUM(amount_minor), 0) FROM financial_record;"
                },
                {
                    "Q20",
                    "High-cardinality per-movie financial totals (top 100)",
                    "SELECT movie_id, COUNT(*), COALESCE(SUM(amount_minor), 0) AS total "
                    "FROM financial_record GROUP BY movie_id "
                    "ORDER BY total DESC, movie_id ASC LIMIT 100;"
                }
            };
            return kSpecs;
        }

        bool bind_query_params(
            sqlite::SqliteStatement& stmt,
            std::size_t query_index
        ) noexcept
        {
            switch (query_index)
            {
                case 0: return stmt.bind_int64(1, 1);
                case 1: return stmt.bind_int64(1, 1) && stmt.bind_int64(2, 50);
                case 2: return stmt.bind_int64(1, 1) && stmt.bind_int64(2, 50);
                case 3: return stmt.bind_int64(1, 1) && stmt.bind_int64(2, 2010);
                case 4: return stmt.bind_int64(1, 1);
                case 5: return stmt.bind_int64(1, 1);
                case 6: return stmt.bind_int64(1, 1) && stmt.bind_int64(2, 200);
                case 7: return stmt.bind_int64(1, 1) && stmt.bind_int64(2, 1) && stmt.bind_int64(3, 1825);
                case 8: return stmt.bind_int64(1, 1);
                case 9: return stmt.bind_int64(1, 1);
                case 10: return stmt.bind_int64(1, 1);
                case 11: return stmt.bind_int64(1, 1) && stmt.bind_int64(2, 2010);
                case 12: return stmt.bind_int64(1, 1); // Q13: studio id = 1
                case 13: return stmt.bind_int64(1, 1); // Q14: studio_id = 1
                case 14: return true;                  // Q15: no params
                case 15: return true;                  // Q16: no params
                case 16: return true;                  // Q17: no params
                case 17: return stmt.bind_int64(1, 50); // Q18: offset 50
                case 18: return true;                  // Q19: no params
                case 19: return true;                  // Q20: no params
                default: return false;
            }
        }
    }

    std::vector<FinancialRecord> generate_financial_records(
        const domain::world::World& world,
        std::uint32_t record_count,
        std::uint32_t seed
    )
    {
        std::vector<FinancialRecord> records;
        if (record_count == 0U || world.studios.empty() || world.movies.empty())
        {
            return records;
        }

        records.reserve(record_count);
        core::random::RandomEngine rng(seed);
        const std::uint32_t max_studio_idx =
            static_cast<std::uint32_t>(world.studios.size() - 1U);
        const std::uint32_t max_movie_idx =
            static_cast<std::uint32_t>(world.movies.size() - 1U);

        for (std::uint32_t i = 0U; i < record_count; ++i)
        {
            std::uint32_t s_idx = 0U;
            std::uint32_t m_idx = 0U;
            std::uint32_t day = 0U;
            std::int64_t amount = 0LL;
            std::uint32_t kind = 0U;

            if (!rng.try_next_u32(0U, max_studio_idx, s_idx) ||
                !rng.try_next_u32(0U, max_movie_idx, m_idx) ||
                !rng.try_next_u32(1U, 3650U, day) ||
                !rng.try_next_i64(1000LL, 1'000'000LL, amount) ||
                !rng.try_next_u32(1U, 4U, kind))
            {
                records.clear();
                return records;
            }

            records.push_back(FinancialRecord{
                .id = i + 1U,
                .studio_id = world.studios[static_cast<std::size_t>(s_idx)].id,
                .movie_id = world.movies[static_cast<std::size_t>(m_idx)].id,
                .record_day = day,
                .amount_minor = amount,
                .kind = kind
            });
        }

        return records;
    }

    bool create_benchmark_schema(
        sqlite::SqliteConnection& conn,
        std::string* error_message
    )
    {
        if (!conn.execute(kBenchmarkSchemaSql))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }
        return true;
    }

    bool create_benchmark_indexes(
        sqlite::SqliteConnection& conn,
        std::string* error_message
    )
    {
        if (!conn.execute(kBenchmarkIndexesSql))
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }
        return true;
    }

    bool insert_world_entities(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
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

        {
            auto stmt = conn.prepare("INSERT INTO market (id, demand) VALUES (?, ?);");
            if (!stmt.is_valid()) return fail(conn.last_error());
            for (const auto& m : world.markets)
            {
                if (!stmt.reset() || !stmt.bind_uint32(1, m.id) ||
                    !stmt.bind_uint32(2, m.demand) || !stmt.step_done())
                {
                    return fail(stmt.last_error());
                }
            }
        }

        {
            auto stmt = conn.prepare("INSERT INTO studio (id, market_id, cash) VALUES (?, ?, ?);");
            if (!stmt.is_valid()) return fail(conn.last_error());
            for (const auto& s : world.studios)
            {
                if (!stmt.reset() || !stmt.bind_uint32(1, s.id) ||
                    !stmt.bind_uint32(2, s.market_id) || !stmt.bind_int64(3, s.cash) ||
                    !stmt.step_done())
                {
                    return fail(stmt.last_error());
                }
            }
        }

        {
            auto stmt = conn.prepare(
                "INSERT INTO actor (id, market_id, skill, popularity) VALUES (?, ?, ?, ?);"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            for (const auto& a : world.actors)
            {
                if (!stmt.reset() || !stmt.bind_uint32(1, a.id) ||
                    !stmt.bind_uint32(2, a.market_id) || !stmt.bind_uint32(3, a.skill) ||
                    !stmt.bind_uint32(4, a.popularity) || !stmt.step_done())
                {
                    return fail(stmt.last_error());
                }
            }
        }

        {
            auto stmt = conn.prepare(
                "INSERT INTO director (id, market_id, skill, popularity) VALUES (?, ?, ?, ?);"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            for (const auto& d : world.directors)
            {
                if (!stmt.reset() || !stmt.bind_uint32(1, d.id) ||
                    !stmt.bind_uint32(2, d.market_id) || !stmt.bind_uint32(3, d.skill) ||
                    !stmt.bind_uint32(4, d.popularity) || !stmt.step_done())
                {
                    return fail(stmt.last_error());
                }
            }
        }

        {
            auto stmt = conn.prepare(
                "INSERT INTO movie (id, studio_id, director_id, lead_actor_id, release_year) "
                "VALUES (?, ?, ?, ?, ?);"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            for (const auto& mv : world.movies)
            {
                if (!stmt.reset() || !stmt.bind_uint32(1, mv.id) ||
                    !stmt.bind_uint32(2, mv.studio_id) || !stmt.bind_uint32(3, mv.director_id) ||
                    !stmt.bind_uint32(4, mv.lead_actor_id) || !stmt.bind_uint32(5, mv.release_year) ||
                    !stmt.step_done())
                {
                    return fail(stmt.last_error());
                }
            }
        }

        {
            auto stmt = conn.prepare(
                "INSERT INTO cinema_screen (id, market_id, seating_capacity) VALUES (?, ?, ?);"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            for (const auto& sc : world.screens)
            {
                if (!stmt.reset() || !stmt.bind_uint32(1, sc.id) ||
                    !stmt.bind_uint32(2, sc.market_id) ||
                    !stmt.bind_uint32(3, sc.seating_capacity) || !stmt.step_done())
                {
                    return fail(stmt.last_error());
                }
            }
        }

        if (!tx.commit()) return fail(tx.last_error());
        return true;
    }

    bool insert_financial_records(
        sqlite::SqliteConnection& conn,
        const std::vector<FinancialRecord>& records,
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
            "INSERT INTO financial_record (id, studio_id, movie_id, record_day, amount_minor, kind) "
            "VALUES (?, ?, ?, ?, ?, ?);"
        );
        if (!stmt.is_valid()) return fail(conn.last_error());

        for (const auto& rec : records)
        {
            if (!stmt.reset() || !stmt.bind_uint32(1, rec.id) ||
                !stmt.bind_uint32(2, rec.studio_id) || !stmt.bind_uint32(3, rec.movie_id) ||
                !stmt.bind_uint32(4, rec.record_day) || !stmt.bind_int64(5, rec.amount_minor) ||
                !stmt.bind_uint32(6, rec.kind) || !stmt.step_done())
            {
                return fail(stmt.last_error());
            }
        }

        if (!tx.commit()) return fail(tx.last_error());
        return true;
    }

    bool retrieve_world_entities(
        sqlite::SqliteConnection& conn,
        domain::world::World& out_world,
        std::string* error_message
    )
    {
        auto fail = [&](const std::string& msg) -> bool
        {
            if (error_message != nullptr) *error_message = msg;
            return false;
        };

        out_world = domain::world::World{};

        {
            auto stmt = conn.prepare("SELECT id, demand FROM market ORDER BY id ASC;");
            if (!stmt.is_valid()) return fail(conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                domain::world::Market m;
                if (!stmt.try_column_uint32(0, m.id) || !stmt.try_column_uint32(1, m.demand))
                {
                    return fail("Invalid market integer value during retrieval.");
                }
                out_world.markets.push_back(m);
            }
            if (!done) return fail(stmt.last_error());
        }

        {
            auto stmt = conn.prepare("SELECT id, market_id, cash FROM studio ORDER BY id ASC;");
            if (!stmt.is_valid()) return fail(conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                domain::world::Studio s;
                if (!stmt.try_column_uint32(0, s.id) ||
                    !stmt.try_column_uint32(1, s.market_id) ||
                    !stmt.try_column_nonneg_int64(2, s.cash))
                {
                    return fail("Invalid studio integer value during retrieval.");
                }
                out_world.studios.push_back(s);
            }
            if (!done) return fail(stmt.last_error());
        }

        {
            auto stmt = conn.prepare(
                "SELECT id, market_id, skill, popularity FROM actor ORDER BY id ASC;"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                domain::world::Actor a;
                if (!stmt.try_column_uint32(0, a.id) || !stmt.try_column_uint32(1, a.market_id) ||
                    !stmt.try_column_uint32(2, a.skill) || !stmt.try_column_uint32(3, a.popularity))
                {
                    return fail("Invalid actor integer value during retrieval.");
                }
                out_world.actors.push_back(a);
            }
            if (!done) return fail(stmt.last_error());
        }

        {
            auto stmt = conn.prepare(
                "SELECT id, market_id, skill, popularity FROM director ORDER BY id ASC;"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                domain::world::Director d;
                if (!stmt.try_column_uint32(0, d.id) || !stmt.try_column_uint32(1, d.market_id) ||
                    !stmt.try_column_uint32(2, d.skill) || !stmt.try_column_uint32(3, d.popularity))
                {
                    return fail("Invalid director integer value during retrieval.");
                }
                out_world.directors.push_back(d);
            }
            if (!done) return fail(stmt.last_error());
        }

        {
            auto stmt = conn.prepare(
                "SELECT id, studio_id, director_id, lead_actor_id, release_year "
                "FROM movie ORDER BY id ASC;"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                domain::world::Movie mv;
                if (!stmt.try_column_uint32(0, mv.id) ||
                    !stmt.try_column_uint32(1, mv.studio_id) ||
                    !stmt.try_column_uint32(2, mv.director_id) ||
                    !stmt.try_column_uint32(3, mv.lead_actor_id) ||
                    !stmt.try_column_uint32(4, mv.release_year))
                {
                    return fail("Invalid movie integer value during retrieval.");
                }
                out_world.movies.push_back(mv);
            }
            if (!done) return fail(stmt.last_error());
        }

        {
            auto stmt = conn.prepare(
                "SELECT id, market_id, seating_capacity FROM cinema_screen ORDER BY id ASC;"
            );
            if (!stmt.is_valid()) return fail(conn.last_error());
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                domain::world::CinemaScreen sc;
                if (!stmt.try_column_uint32(0, sc.id) ||
                    !stmt.try_column_uint32(1, sc.market_id) ||
                    !stmt.try_column_uint32(2, sc.seating_capacity))
                {
                    return fail("Invalid cinema_screen integer value during retrieval.");
                }
                out_world.screens.push_back(sc);
            }
            if (!done) return fail(stmt.last_error());
        }

        return true;
    }

    bool retrieve_financial_summary(
        sqlite::SqliteConnection& conn,
        std::uint64_t& out_count,
        std::int64_t& out_total_amount,
        std::string* error_message
    )
    {
        auto stmt = conn.prepare(
            "SELECT COUNT(*), COALESCE(SUM(amount_minor), 0) FROM financial_record;"
        );
        if (!stmt.is_valid())
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }

        bool has_row = false;
        bool done = false;
        if (!stmt.step(has_row, done) || !has_row)
        {
            if (error_message != nullptr) *error_message = stmt.last_error();
            return false;
        }

        std::int64_t cnt = 0;
        if (!stmt.try_column_nonneg_int64(0, cnt) ||
            !stmt.try_column_nonneg_int64(1, out_total_amount))
        {
            if (error_message != nullptr) *error_message = "Invalid financial summary columns.";
            return false;
        }
        out_count = static_cast<std::uint64_t>(cnt);
        return true;
    }

    bool verify_database_integrity(
        sqlite::SqliteConnection& conn,
        std::string* error_message
    )
    {
        std::string integrity;
        if (!conn.query_text("PRAGMA integrity_check;", integrity) || integrity != "ok")
        {
            if (error_message != nullptr)
            {
                *error_message = "PRAGMA integrity_check failed: " + integrity;
            }
            return false;
        }

        auto fk_stmt = conn.prepare("PRAGMA foreign_key_check;");
        if (!fk_stmt.is_valid())
        {
            if (error_message != nullptr) *error_message = conn.last_error();
            return false;
        }

        bool has_row = false;
        bool done = false;
        if (!fk_stmt.step(has_row, done) || has_row)
        {
            if (error_message != nullptr)
            {
                *error_message = "PRAGMA foreign_key_check reported violations.";
            }
            return false;
        }
        return true;
    }

    const std::vector<QueryWorkloadSpec>& get_query_workloads()
    {
        return query_specs_storage();
    }

    sqlite::SqliteStatement prepare_query_statement(
        sqlite::SqliteConnection& conn,
        std::size_t query_index
    )
    {
        const auto& specs = query_specs_storage();
        if (query_index >= specs.size())
        {
            return {};
        }
        return conn.prepare(specs[query_index].sql);
    }

    QueryOutcome execute_prepared_query(
        sqlite::SqliteStatement& stmt,
        std::size_t query_index
    )
    {
        QueryOutcome outcome;
        if (!stmt.is_valid())
        {
            outcome.error = "Prepared statement is invalid.";
            return outcome;
        }

        if (!stmt.reset() || !bind_query_params(stmt, query_index))
        {
            outcome.error = stmt.last_error();
            return outcome;
        }

        std::uint64_t hash = kFnvOffsetBasis;
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            ++outcome.row_count;
            switch (query_index)
            {
                case 0:
                case 6:
                case 18:
                {
                    const std::int64_t c0 = stmt.column_int64(0);
                    const std::int64_t c1 = stmt.column_int64(1);
                    mix_i64(hash, c0);
                    mix_i64(hash, c1);
                    if (query_index == 18) outcome.aggregate_sum = c1;
                    break;
                }
                case 9:
                case 10:
                {
                    const std::int64_t cnt = stmt.column_int64(0);
                    const std::int64_t sum = stmt.column_int64(1);
                    outcome.aggregate_sum = sum;
                    mix_i64(hash, cnt);
                    mix_i64(hash, sum);
                    break;
                }
                case 1:
                case 2:
                case 4:
                case 5:
                case 7:
                case 12:
                case 15:
                case 16:
                case 19:
                {
                    const std::int64_t c0 = stmt.column_int64(0);
                    const std::int64_t c1 = stmt.column_int64(1);
                    const std::int64_t c2 = stmt.column_int64(2);
                    mix_i64(hash, c0);
                    mix_i64(hash, c1);
                    mix_i64(hash, c2);
                    if (query_index == 7 || query_index == 16 || query_index == 19)
                    {
                        outcome.aggregate_sum += c2;
                    }
                    break;
                }
                case 3:
                case 8:
                case 13:
                case 14:
                {
                    const std::int64_t c0 = stmt.column_int64(0);
                    const std::int64_t c1 = stmt.column_int64(1);
                    const std::int64_t c2 = stmt.column_int64(2);
                    const std::int64_t c3 = stmt.column_int64(3);
                    mix_i64(hash, c0);
                    mix_i64(hash, c1);
                    mix_i64(hash, c2);
                    mix_i64(hash, c3);
                    if (query_index == 8) outcome.aggregate_sum += c3;
                    break;
                }
                case 17:
                {
                    for (int c = 0; c < 5; ++c)
                    {
                        mix_i64(hash, stmt.column_int64(c));
                    }
                    break;
                }
                case 11:
                default:
                {
                    for (int c = 0; c < 6; ++c)
                    {
                        mix_i64(hash, stmt.column_int64(c));
                    }
                    outcome.aggregate_sum += stmt.column_int64(5);
                    break;
                }
            }
        }

        if (!done)
        {
            outcome.error = stmt.last_error();
            return outcome;
        }

        mix_u64(hash, outcome.row_count);
        outcome.result_hash = hash;
        outcome.ok = true;
        return outcome;
    }

    QueryOutcome execute_query_workload(
        sqlite::SqliteConnection& conn,
        std::size_t query_index
    )
    {
        auto stmt = prepare_query_statement(conn, query_index);
        if (!stmt.is_valid())
        {
            QueryOutcome outcome;
            outcome.error = conn.last_error();
            return outcome;
        }
        return execute_prepared_query(stmt, query_index);
    }

    std::string explain_query_plan(
        sqlite::SqliteConnection& conn,
        std::size_t query_index
    )
    {
        const auto& specs = query_specs_storage();
        if (query_index >= specs.size())
        {
            return "INVALID_INDEX";
        }

        const std::string explain_sql = std::string("EXPLAIN QUERY PLAN ") + specs[query_index].sql;
        auto stmt = conn.prepare(explain_sql.c_str());
        if (!stmt.is_valid() || !bind_query_params(stmt, query_index))
        {
            return "EXPLAIN_ERROR: " + conn.last_error();
        }

        std::ostringstream oss;
        bool has_row = false;
        bool done = false;
        bool first = true;
        while (stmt.step(has_row, done) && has_row)
        {
            if (!first) oss << " | ";
            first = false;
            oss << stmt.column_text(3);
        }
        return oss.str();
    }

    bool verify_queries_against_cpp_fixture(
        sqlite::SqliteConnection& conn,
        const domain::world::World& world,
        const std::vector<FinancialRecord>& records,
        std::string* error_message
    )
    {
        auto check = [&](std::size_t q_idx, std::uint64_t expected_rows,
                         std::uint64_t expected_hash, std::int64_t expected_sum,
                         bool check_sum) -> bool
        {
            const auto actual = execute_query_workload(conn, q_idx);
            if (!actual.ok ||
                actual.row_count != expected_rows ||
                actual.result_hash != expected_hash ||
                (check_sum && actual.aggregate_sum != expected_sum))
            {
                if (error_message != nullptr)
                {
                    *error_message = std::string("Mismatch on ") +
                                     query_specs_storage()[q_idx].id;
                }
                return false;
            }
            return true;
        };

        auto finish_hash = [](std::uint64_t hash, std::uint64_t rows)
        {
            mix_u64(hash, rows);
            return hash;
        };

        // Q01: Studios in market 1 ordered by ID
        {
            std::vector<domain::world::Studio> st;
            for (const auto& s : world.studios)
            {
                if (s.market_id == 1U) st.push_back(s);
            }
            std::sort(st.begin(), st.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
            std::uint64_t h = kFnvOffsetBasis;
            for (const auto& s : st)
            {
                mix_i64(h, s.id);
                mix_i64(h, s.cash);
            }
            if (!check(0, st.size(), finish_hash(h, st.size()), 0, false)) return false;
        }

        // Q02: Top popular actors in market 1 (popularity >= 50, limit 50)
        {
            std::vector<domain::world::Actor> act;
            for (const auto& a : world.actors)
            {
                if (a.market_id == 1U && a.popularity >= 50U) act.push_back(a);
            }
            std::sort(act.begin(), act.end(), [](const auto& a, const auto& b)
            {
                if (a.popularity != b.popularity) return a.popularity > b.popularity;
                return a.id < b.id;
            });
            const std::size_t n = std::min<std::size_t>(50U, act.size());
            std::uint64_t h = kFnvOffsetBasis;
            for (std::size_t i = 0; i < n; ++i)
            {
                mix_i64(h, act[i].id);
                mix_i64(h, act[i].skill);
                mix_i64(h, act[i].popularity);
            }
            if (!check(1, n, finish_hash(h, n), 0, false)) return false;
        }

        // Q03: Top skilled directors in market 1 (skill >= 50, limit 50)
        {
            std::vector<domain::world::Director> dir;
            for (const auto& d : world.directors)
            {
                if (d.market_id == 1U && d.skill >= 50U) dir.push_back(d);
            }
            std::sort(dir.begin(), dir.end(), [](const auto& a, const auto& b)
            {
                if (a.skill != b.skill) return a.skill > b.skill;
                return a.id < b.id;
            });
            const std::size_t n = std::min<std::size_t>(50U, dir.size());
            std::uint64_t h = kFnvOffsetBasis;
            for (std::size_t i = 0; i < n; ++i)
            {
                mix_i64(h, dir[i].id);
                mix_i64(h, dir[i].skill);
                mix_i64(h, dir[i].popularity);
            }
            if (!check(2, n, finish_hash(h, n), 0, false)) return false;
        }

        // Q04: Studio 1 movies released >= 2010
        {
            std::vector<domain::world::Movie> mv;
            for (const auto& m : world.movies)
            {
                if (m.studio_id == 1U && m.release_year >= 2010U) mv.push_back(m);
            }
            std::sort(mv.begin(), mv.end(), [](const auto& a, const auto& b)
            {
                if (a.release_year != b.release_year) return a.release_year > b.release_year;
                return a.id < b.id;
            });
            std::uint64_t h = kFnvOffsetBasis;
            for (const auto& m : mv)
            {
                mix_i64(h, m.id);
                mix_i64(h, m.director_id);
                mix_i64(h, m.lead_actor_id);
                mix_i64(h, m.release_year);
            }
            if (!check(3, mv.size(), finish_hash(h, mv.size()), 0, false)) return false;
        }

        // Q05: Actor 1 filmography
        {
            std::vector<domain::world::Movie> mv;
            for (const auto& m : world.movies)
            {
                if (m.lead_actor_id == 1U) mv.push_back(m);
            }
            std::sort(mv.begin(), mv.end(), [](const auto& a, const auto& b)
            {
                if (a.release_year != b.release_year) return a.release_year > b.release_year;
                return a.id < b.id;
            });
            std::uint64_t h = kFnvOffsetBasis;
            for (const auto& m : mv)
            {
                mix_i64(h, m.id);
                mix_i64(h, m.studio_id);
                mix_i64(h, m.release_year);
            }
            if (!check(4, mv.size(), finish_hash(h, mv.size()), 0, false)) return false;
        }

        // Q06: Director 1 filmography
        {
            std::vector<domain::world::Movie> mv;
            for (const auto& m : world.movies)
            {
                if (m.director_id == 1U) mv.push_back(m);
            }
            std::sort(mv.begin(), mv.end(), [](const auto& a, const auto& b)
            {
                if (a.release_year != b.release_year) return a.release_year > b.release_year;
                return a.id < b.id;
            });
            std::uint64_t h = kFnvOffsetBasis;
            for (const auto& m : mv)
            {
                mix_i64(h, m.id);
                mix_i64(h, m.studio_id);
                mix_i64(h, m.release_year);
            }
            if (!check(5, mv.size(), finish_hash(h, mv.size()), 0, false)) return false;
        }

        // Q07: Cinema screens in market 1 with capacity >= 200
        {
            std::vector<domain::world::CinemaScreen> sc;
            for (const auto& s : world.screens)
            {
                if (s.market_id == 1U && s.seating_capacity >= 200U) sc.push_back(s);
            }
            std::sort(sc.begin(), sc.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
            std::uint64_t h = kFnvOffsetBasis;
            for (const auto& s : sc)
            {
                mix_i64(h, s.id);
                mix_i64(h, s.seating_capacity);
            }
            if (!check(6, sc.size(), finish_hash(h, sc.size()), 0, false)) return false;
        }

        // Q08: Studio 1 financials in day window [1, 1825], limit 100
        {
            std::vector<FinancialRecord> fin;
            for (const auto& r : records)
            {
                if (r.studio_id == 1U && r.record_day >= 1U && r.record_day <= 1825U)
                {
                    fin.push_back(r);
                }
            }
            std::sort(fin.begin(), fin.end(), [](const auto& a, const auto& b)
            {
                if (a.record_day != b.record_day) return a.record_day < b.record_day;
                return a.id < b.id;
            });
            const std::size_t n = std::min<std::size_t>(100U, fin.size());
            std::uint64_t h = kFnvOffsetBasis;
            std::int64_t sum = 0LL;
            for (std::size_t i = 0; i < n; ++i)
            {
                mix_i64(h, fin[i].id);
                mix_i64(h, fin[i].movie_id);
                mix_i64(h, fin[i].amount_minor);
                sum += fin[i].amount_minor;
            }
            if (!check(7, n, finish_hash(h, n), sum, true)) return false;
        }

        // Q09: Movie 1 financials ordered by day, id
        {
            std::vector<FinancialRecord> fin;
            for (const auto& r : records)
            {
                if (r.movie_id == 1U) fin.push_back(r);
            }
            std::sort(fin.begin(), fin.end(), [](const auto& a, const auto& b)
            {
                if (a.record_day != b.record_day) return a.record_day < b.record_day;
                return a.id < b.id;
            });
            std::uint64_t h = kFnvOffsetBasis;
            std::int64_t sum = 0LL;
            for (const auto& r : fin)
            {
                mix_i64(h, r.id);
                mix_i64(h, r.studio_id);
                mix_i64(h, r.record_day);
                mix_i64(h, r.amount_minor);
                sum += r.amount_minor;
            }
            if (!check(8, fin.size(), finish_hash(h, fin.size()), sum, true)) return false;
        }

        // Q10: Studio 1 financial count and total
        {
            std::int64_t cnt = 0LL;
            std::int64_t sum = 0LL;
            for (const auto& r : records)
            {
                if (r.studio_id == 1U)
                {
                    ++cnt;
                    sum += r.amount_minor;
                }
            }
            std::uint64_t h = kFnvOffsetBasis;
            mix_i64(h, cnt);
            mix_i64(h, sum);
            if (!check(9, 1ULL, finish_hash(h, 1ULL), sum, true)) return false;
        }

        // Q11: Movie 1 financial count and total
        {
            std::int64_t cnt = 0LL;
            std::int64_t sum = 0LL;
            for (const auto& r : records)
            {
                if (r.movie_id == 1U)
                {
                    ++cnt;
                    sum += r.amount_minor;
                }
            }
            std::uint64_t h = kFnvOffsetBasis;
            mix_i64(h, cnt);
            mix_i64(h, sum);
            if (!check(10, 1ULL, finish_hash(h, 1ULL), sum, true)) return false;
        }

        // Q12: 5-table market 1 movies (>= 2010) joined with studio, director, actor, financials (limit 50)
        {
            std::unordered_map<std::uint32_t, domain::world::Studio> studio_by_id;
            studio_by_id.reserve(world.studios.size());
            for (const auto& s : world.studios) studio_by_id.emplace(s.id, s);

            std::unordered_map<std::uint32_t, std::uint32_t> dir_skill_by_id;
            dir_skill_by_id.reserve(world.directors.size());
            for (const auto& d : world.directors) dir_skill_by_id.emplace(d.id, d.skill);

            std::unordered_map<std::uint32_t, std::uint32_t> act_pop_by_id;
            act_pop_by_id.reserve(world.actors.size());
            for (const auto& a : world.actors) act_pop_by_id.emplace(a.id, a.popularity);

            std::vector<domain::world::Movie> mv;
            for (const auto& m : world.movies)
            {
                const auto s_it = studio_by_id.find(m.studio_id);
                if (s_it != studio_by_id.end() &&
                    s_it->second.market_id == 1U &&
                    m.release_year >= 2010U)
                {
                    mv.push_back(m);
                }
            }
            std::sort(mv.begin(), mv.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
            if (mv.size() > 50U) mv.resize(50U);

            std::unordered_map<std::uint32_t, std::pair<std::int64_t, std::int64_t>> fin_by_movie;
            for (const auto& m : mv) fin_by_movie.emplace(m.id, std::make_pair(0LL, 0LL));
            for (const auto& r : records)
            {
                const auto f_it = fin_by_movie.find(r.movie_id);
                if (f_it != fin_by_movie.end())
                {
                    f_it->second.first += 1LL;
                    f_it->second.second += r.amount_minor;
                }
            }

            std::uint64_t h = kFnvOffsetBasis;
            std::int64_t total_sum = 0LL;
            for (const auto& m : mv)
            {
                const auto& fin_agg = fin_by_movie[m.id];
                mix_i64(h, m.id);
                mix_i64(h, m.studio_id);
                mix_i64(h, dir_skill_by_id[m.director_id]);
                mix_i64(h, act_pop_by_id[m.lead_actor_id]);
                mix_i64(h, fin_agg.first);
                mix_i64(h, fin_agg.second);
                total_sum += fin_agg.second;
            }
            if (!check(11, mv.size(), finish_hash(h, mv.size()), total_sum, true)) return false;
        }

        // Q13: Studio lookup by PK (id = 1)
        {
            std::uint64_t h = kFnvOffsetBasis;
            std::uint64_t rows = 0ULL;
            for (const auto& s : world.studios)
            {
                if (s.id == 1U)
                {
                    ++rows;
                    mix_i64(h, s.id);
                    mix_i64(h, s.market_id);
                    mix_i64(h, s.cash);
                }
            }
            if (!check(12, rows, finish_hash(h, rows), 0, false)) return false;
        }

        // Q14: Complete studio filmography (studio_id = 1)
        {
            std::vector<domain::world::Movie> mv;
            for (const auto& m : world.movies)
            {
                if (m.studio_id == 1U) mv.push_back(m);
            }
            std::sort(mv.begin(), mv.end(), [](const auto& a, const auto& b)
            {
                if (a.release_year != b.release_year) return a.release_year > b.release_year;
                return a.id < b.id;
            });
            std::uint64_t h = kFnvOffsetBasis;
            for (const auto& m : mv)
            {
                mix_i64(h, m.id);
                mix_i64(h, m.director_id);
                mix_i64(h, m.lead_actor_id);
                mix_i64(h, m.release_year);
            }
            if (!check(13, mv.size(), finish_hash(h, mv.size()), 0, false)) return false;
        }

        // Q15: Global top 100 actors by popularity
        {
            auto actors = world.actors;
            std::sort(actors.begin(), actors.end(), [](const auto& a, const auto& b)
            {
                if (a.popularity != b.popularity) return a.popularity > b.popularity;
                return a.id < b.id;
            });
            const std::size_t n = std::min<std::size_t>(100U, actors.size());
            std::uint64_t h = kFnvOffsetBasis;
            for (std::size_t i = 0; i < n; ++i)
            {
                mix_i64(h, actors[i].id);
                mix_i64(h, actors[i].market_id);
                mix_i64(h, actors[i].skill);
                mix_i64(h, actors[i].popularity);
            }
            if (!check(14, n, finish_hash(h, n), 0, false)) return false;
        }

        // Q16: Top 100 studios by cash
        {
            auto studios = world.studios;
            std::sort(studios.begin(), studios.end(), [](const auto& a, const auto& b)
            {
                if (a.cash != b.cash) return a.cash > b.cash;
                return a.id < b.id;
            });
            const std::size_t n = std::min<std::size_t>(100U, studios.size());
            std::uint64_t h = kFnvOffsetBasis;
            for (std::size_t i = 0; i < n; ++i)
            {
                mix_i64(h, studios[i].id);
                mix_i64(h, studios[i].market_id);
                mix_i64(h, studios[i].cash);
            }
            if (!check(15, n, finish_hash(h, n), 0, false)) return false;
        }

        // Q17: Total cinema seating capacity by market
        {
            std::unordered_map<std::uint32_t, std::pair<std::int64_t, std::int64_t>> by_market;
            for (const auto& sc : world.screens)
            {
                auto& entry = by_market[sc.market_id];
                entry.first += 1LL;
                entry.second += static_cast<std::int64_t>(sc.seating_capacity);
            }
            std::vector<std::uint32_t> market_ids;
            market_ids.reserve(by_market.size());
            for (const auto& kv : by_market) market_ids.push_back(kv.first);
            std::sort(market_ids.begin(), market_ids.end());

            std::uint64_t h = kFnvOffsetBasis;
            std::int64_t total_cap = 0LL;
            for (const auto mid : market_ids)
            {
                const auto& entry = by_market[mid];
                mix_i64(h, mid);
                mix_i64(h, entry.first);
                mix_i64(h, entry.second);
                total_cap += entry.second;
            }
            if (!check(16, market_ids.size(), finish_hash(h, market_ids.size()), total_cap, true))
            {
                return false;
            }
        }

        // Q18: Paginated movies (page 2: OFFSET 50, LIMIT 50)
        {
            auto movies = world.movies;
            std::sort(movies.begin(), movies.end(), [](const auto& a, const auto& b)
            {
                if (a.release_year != b.release_year) return a.release_year > b.release_year;
                return a.id < b.id;
            });
            const std::size_t start = std::min<std::size_t>(50U, movies.size());
            const std::size_t end = std::min<std::size_t>(100U, movies.size());
            std::uint64_t h = kFnvOffsetBasis;
            for (std::size_t i = start; i < end; ++i)
            {
                mix_i64(h, movies[i].id);
                mix_i64(h, movies[i].studio_id);
                mix_i64(h, movies[i].director_id);
                mix_i64(h, movies[i].lead_actor_id);
                mix_i64(h, movies[i].release_year);
            }
            const std::uint64_t rows = end - start;
            if (!check(17, rows, finish_hash(h, rows), 0, false)) return false;
        }

        // Q19: Global financial transaction count and total
        {
            std::int64_t sum = 0LL;
            for (const auto& r : records) sum += r.amount_minor;
            std::uint64_t h = kFnvOffsetBasis;
            mix_i64(h, static_cast<std::int64_t>(records.size()));
            mix_i64(h, sum);
            if (!check(18, 1ULL, finish_hash(h, 1ULL), sum, true)) return false;
        }

        // Q20: High-cardinality per-movie financial totals (top 100)
        {
            std::unordered_map<std::uint32_t, std::pair<std::int64_t, std::int64_t>> by_movie;
            for (const auto& r : records)
            {
                auto& entry = by_movie[r.movie_id];
                entry.first += 1LL;
                entry.second += r.amount_minor;
            }
            struct MovieAgg
            {
                std::uint32_t movie_id;
                std::int64_t count;
                std::int64_t total;
            };
            std::vector<MovieAgg> aggs;
            aggs.reserve(by_movie.size());
            for (const auto& kv : by_movie)
            {
                aggs.push_back(MovieAgg{kv.first, kv.second.first, kv.second.second});
            }
            std::sort(aggs.begin(), aggs.end(), [](const auto& a, const auto& b)
            {
                if (a.total != b.total) return a.total > b.total;
                return a.movie_id < b.movie_id;
            });
            const std::size_t n = std::min<std::size_t>(100U, aggs.size());
            std::uint64_t h = kFnvOffsetBasis;
            std::int64_t sum_top = 0LL;
            for (std::size_t i = 0; i < n; ++i)
            {
                mix_i64(h, aggs[i].movie_id);
                mix_i64(h, aggs[i].count);
                mix_i64(h, aggs[i].total);
                sum_top += aggs[i].total;
            }
            if (!check(19, n, finish_hash(h, n), sum_top, true)) return false;
        }

        return true;
    }
}
