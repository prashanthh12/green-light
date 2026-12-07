#include "../../src/application/world/world_fingerprint.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/application/world/world_validator.h"
#include "../../src/domain/world/world_config.h"
#include "../../src/persistence/benchmark/sqlite_benchmark_repository.h"
#include "../../src/persistence/sqlite/sqlite_connection.h"
#include "../../src/persistence/sqlite/sqlite_statement.h"
#include "../../src/persistence/sqlite/sqlite_transaction.h"

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using greenlight::application::world::compute_world_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::application::world::validate_world;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;
    using greenlight::persistence::benchmark::QueryOutcome;
    using greenlight::persistence::benchmark::create_benchmark_indexes;
    using greenlight::persistence::benchmark::create_benchmark_schema;
    using greenlight::persistence::benchmark::execute_query_workload;
    using greenlight::persistence::benchmark::explain_query_plan;
    using greenlight::persistence::benchmark::generate_financial_records;
    using greenlight::persistence::benchmark::get_query_workloads;
    using greenlight::persistence::benchmark::insert_financial_records;
    using greenlight::persistence::benchmark::insert_world_entities;
    using greenlight::persistence::benchmark::retrieve_financial_summary;
    using greenlight::persistence::benchmark::retrieve_world_entities;
    using greenlight::persistence::benchmark::verify_database_integrity;
    using greenlight::persistence::benchmark::verify_queries_against_cpp_fixture;
    using greenlight::persistence::sqlite::SqliteConnection;
    using greenlight::persistence::sqlite::SqlitePragmaConfig;
    using greenlight::persistence::sqlite::SqliteTransaction;

    std::filesystem::path g_test_dir;

    std::string make_db_path(const char* name)
    {
        const auto p = g_test_dir / name;
        std::error_code ec;
        std::filesystem::remove(p, ec);
        std::filesystem::remove(p.string() + "-journal", ec);
        return p.string();
    }

    bool setup_world_db(
        const char* filename,
        const WorldConfig& cfg,
        std::uint32_t fin_count,
        SqliteConnection& out_conn,
        World& out_world,
        std::int64_t& out_fin_sum
    )
    {
        const auto gen = generate_world(cfg, 2026U);
        if (!gen.ok) return false;
        out_world = gen.world;

        const auto fin = generate_financial_records(out_world, fin_count, 2026U);
        if (fin.size() != fin_count) return false;
        out_fin_sum = 0LL;
        for (const auto& r : fin) out_fin_sum += r.amount_minor;

        const std::string path = make_db_path(filename);
        return out_conn.open(path) &&
               out_conn.configure_baseline() &&
               create_benchmark_schema(out_conn) &&
               insert_world_entities(out_conn, out_world) &&
               insert_financial_records(out_conn, fin);
    }

    bool test_db_001()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db001.db")) || !conn.configure_baseline()) return false;
        SqlitePragmaConfig cfg;
        return conn.read_effective_pragmas(cfg) && cfg.foreign_keys == 1;
    }

    bool test_db_002()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db002.db")) || !conn.configure_baseline()) return false;
        SqlitePragmaConfig cfg;
        return conn.read_effective_pragmas(cfg) &&
               cfg.journal_mode == "delete" &&
               cfg.synchronous == 2;
    }

    bool test_db_003()
    {
        SqliteConnection conn;
        if (conn.open("")) return false;
        if (conn.open(g_test_dir.string())) return false; // directory cannot be opened as DB file
        return !conn.is_open() && !conn.last_error().empty();
    }

    bool test_db_004()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db004.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn))
        {
            return false;
        }
        std::int64_t table_count = 0;
        return conn.query_int64(
                   "SELECT COUNT(*) FROM sqlite_master WHERE type='table';",
                   table_count
               ) &&
               table_count == 7 &&
               verify_database_integrity(conn);
    }

    bool test_db_005()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db005.db")) ||
            !conn.execute("CREATE TABLE t(a INTEGER, b INTEGER, c TEXT, d INTEGER);"))
        {
            return false;
        }
        auto ins = conn.prepare("INSERT INTO t(a, b, c, d) VALUES (?, ?, ?, ?);");
        if (!ins.is_valid() ||
            !ins.bind_int32(1, -42) ||
            !ins.bind_int64(2, 9'000'000'000LL) ||
            !ins.bind_text(3, "Coastal Pictures") ||
            !ins.bind_null(4) ||
            !ins.step_done())
        {
            return false;
        }

        auto sel = conn.prepare("SELECT a, b, c, d FROM t;");
        bool has_row = false;
        bool done = false;
        if (!sel.step(has_row, done) || !has_row) return false;

        std::int32_t a = 0;
        return sel.try_column_int32(0, a) &&
               a == -42 &&
               sel.column_int64(1) == 9'000'000'000LL &&
               sel.column_text(2) == "Coastal Pictures" &&
               sqlite3_column_type(nullptr, 0) != 0 && // no-op safety
               sel.column_int64(3) == 0;
    }

    bool test_db_006()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db006.db")) ||
            !conn.execute("CREATE TABLE nums(v INTEGER);"))
        {
            return false;
        }
        auto ins = conn.prepare("INSERT INTO nums(v) VALUES (?);");
        // Insert a negative number and a > INT32_MAX number.
        if (!ins.bind_int64(1, -5LL) || !ins.step_done()) return false;
        if (!ins.reset() || !ins.bind_int64(1, 5'000'000'000LL) || !ins.step_done()) return false;

        auto sel = conn.prepare("SELECT v FROM nums;");
        bool has_row = false;
        bool done = false;
        std::uint32_t u32 = 0U;
        std::int32_t i32 = 0;
        std::int64_t nonneg = 0LL;

        if (!sel.step(has_row, done) || !has_row) return false;
        if (sel.try_column_uint32(0, u32) || sel.try_column_nonneg_int64(0, nonneg)) return false;

        if (!sel.step(has_row, done) || !has_row) return false;
        if (sel.try_column_int32(0, i32) || sel.try_column_uint32(0, u32)) return false;

        return true;
    }

    bool test_db_007()
    {
        const std::string path = make_db_path("db007.db");
        {
            SqliteConnection conn;
            if (!conn.open(path) || !conn.configure_baseline() || !create_benchmark_schema(conn))
            {
                return false;
            }
            SqliteTransaction tx(conn);
            if (!tx.begin() ||
                !conn.execute("INSERT INTO market(id, demand) VALUES (1, 75);") ||
                !tx.commit())
            {
                return false;
            }
        }
        SqliteConnection reopened;
        std::int64_t demand = 0;
        return reopened.open(path, false) &&
               reopened.query_int64("SELECT demand FROM market WHERE id = 1;", demand) &&
               demand == 75;
    }

    bool test_db_008()
    {
        const std::string path = make_db_path("db008.db");
        SqliteConnection conn;
        if (!conn.open(path) || !conn.configure_baseline() || !create_benchmark_schema(conn))
        {
            return false;
        }
        {
            SqliteTransaction tx(conn);
            if (!tx.begin() || !conn.execute("INSERT INTO market(id, demand) VALUES (1, 50);"))
            {
                return false;
            }
            if (!tx.rollback()) return false;
        }
        {
            // Scope exit without commit must auto-rollback via RAII destructor.
            SqliteTransaction tx(conn);
            if (!tx.begin() || !conn.execute("INSERT INTO market(id, demand) VALUES (2, 60);"))
            {
                return false;
            }
        }
        std::int64_t cnt = -1;
        return conn.query_int64("SELECT COUNT(*) FROM market;", cnt) && cnt == 0;
    }

    bool test_db_009()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db009.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !conn.execute("INSERT INTO market(id, demand) VALUES (1, 50);"))
        {
            return false;
        }
        return !conn.execute("INSERT INTO studio(id, market_id, cash) VALUES (1, 999, 1000000);") &&
               !conn.execute("INSERT INTO actor(id, market_id, skill, popularity) VALUES (1, 999, 50, 50);") &&
               !conn.execute("INSERT INTO director(id, market_id, skill, popularity) VALUES (1, 999, 50, 50);") &&
               !conn.execute("INSERT INTO cinema_screen(id, market_id, seating_capacity) VALUES (1, 999, 100);");
    }

    bool test_db_010()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db010.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !conn.execute("INSERT INTO market(id, demand) VALUES (1, 50);") ||
            !conn.execute("INSERT INTO studio(id, market_id, cash) VALUES (1, 1, 1000000);") ||
            !conn.execute("INSERT INTO actor(id, market_id, skill, popularity) VALUES (1, 1, 50, 50);") ||
            !conn.execute("INSERT INTO director(id, market_id, skill, popularity) VALUES (1, 1, 50, 50);"))
        {
            return false;
        }
        return !conn.execute("INSERT INTO movie(id, studio_id, director_id, lead_actor_id, release_year) VALUES (1, 99, 1, 1, 2020);") &&
               !conn.execute("INSERT INTO movie(id, studio_id, director_id, lead_actor_id, release_year) VALUES (2, 1, 99, 1, 2020);") &&
               !conn.execute("INSERT INTO movie(id, studio_id, director_id, lead_actor_id, release_year) VALUES (3, 1, 1, 99, 2020);");
    }

    bool test_db_011()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db011.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !conn.execute("INSERT INTO market(id, demand) VALUES (1, 50);") ||
            !conn.execute("INSERT INTO studio(id, market_id, cash) VALUES (1, 1, 1000000);") ||
            !conn.execute("INSERT INTO actor(id, market_id, skill, popularity) VALUES (1, 1, 50, 50);") ||
            !conn.execute("INSERT INTO director(id, market_id, skill, popularity) VALUES (1, 1, 50, 50);") ||
            !conn.execute("INSERT INTO movie(id, studio_id, director_id, lead_actor_id, release_year) VALUES (1, 1, 1, 1, 2020);"))
        {
            return false;
        }
        return !conn.execute("INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) VALUES (1, 99, 1, 10, 5000, 1);") &&
               !conn.execute("INSERT INTO financial_record(id, studio_id, movie_id, record_day, amount_minor, kind) VALUES (2, 1, 99, 10, 5000, 1);");
    }

    bool test_db_012()
    {
        SqliteConnection conn;
        if (!conn.open(make_db_path("db012.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !conn.execute("INSERT INTO market(id, demand) VALUES (1, 50);"))
        {
            return false;
        }
        return !conn.execute("INSERT INTO market(id, demand) VALUES (1, 75);");
    }

    bool test_db_013()
    {
        SqliteConnection conn;
        World world;
        std::int64_t expected_sum = 0LL;
        if (!setup_world_db("db013_mvp.db", WorldConfig::mvp(), 10000U, conn, world, expected_sum))
        {
            return false;
        }

        World retrieved;
        std::uint64_t fin_cnt = 0ULL;
        std::int64_t fin_sum = 0LL;
        return retrieve_world_entities(conn, retrieved) &&
               retrieved.total_entities() == 1780ULL &&
               retrieve_financial_summary(conn, fin_cnt, fin_sum) &&
               fin_cnt == 10000ULL &&
               fin_sum == expected_sum &&
               (retrieved.total_entities() + fin_cnt) == 11780ULL;
    }

    bool test_db_014()
    {
        SqliteConnection conn;
        World world;
        std::int64_t expected_sum = 0LL;
        if (!setup_world_db("db014_medium.db", WorldConfig::medium(), 100000U, conn, world, expected_sum))
        {
            return false;
        }

        World retrieved;
        std::uint64_t fin_cnt = 0ULL;
        std::int64_t fin_sum = 0LL;
        return retrieve_world_entities(conn, retrieved) &&
               retrieved.total_entities() == 26325ULL &&
               retrieve_financial_summary(conn, fin_cnt, fin_sum) &&
               fin_cnt == 100000ULL &&
               fin_sum == expected_sum &&
               (retrieved.total_entities() + fin_cnt) == 126325ULL;
    }

    bool test_db_015()
    {
        {
            SqliteConnection conn;
            World world;
            std::int64_t sum = 0LL;
            if (!setup_world_db("db015_mvp.db", WorldConfig::mvp(), 10000U, conn, world, sum)) return false;
            World retrieved;
            if (!retrieve_world_entities(conn, retrieved) ||
                !validate_world(retrieved, WorldConfig::mvp()).valid ||
                compute_world_fingerprint(retrieved) != 0x2772ee9e8f64428cULL)
            {
                return false;
            }
        }
        {
            SqliteConnection conn;
            World world;
            std::int64_t sum = 0LL;
            if (!setup_world_db("db015_med.db", WorldConfig::medium(), 100000U, conn, world, sum)) return false;
            World retrieved;
            if (!retrieve_world_entities(conn, retrieved) ||
                !validate_world(retrieved, WorldConfig::medium()).valid ||
                compute_world_fingerprint(retrieved) != 0x49cc92420a475b31ULL)
            {
                return false;
            }
        }
        return true;
    }

    bool test_db_016()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        const auto a = generate_financial_records(world, 10000U, 2026U);
        const auto b = generate_financial_records(world, 10000U, 2026U);
        if (a.size() != 10000U || a.size() != b.size()) return false;

        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (a[i].id != b[i].id || a[i].studio_id != b[i].studio_id ||
                a[i].movie_id != b[i].movie_id || a[i].record_day != b[i].record_day ||
                a[i].amount_minor != b[i].amount_minor || a[i].kind != b[i].kind ||
                a[i].amount_minor < 1000LL || a[i].amount_minor > 1'000'000LL)
            {
                return false;
            }
        }
        return true;
    }

    bool test_db_017()
    {
        SqliteConnection conn;
        World world;
        std::int64_t sum = 0LL;
        if (!setup_world_db("db017.db", WorldConfig::mvp(), 10000U, conn, world, sum)) return false;

        const auto& specs = get_query_workloads();
        if (specs.size() != 20U) return false;
        for (std::size_t i = 0; i < specs.size(); ++i)
        {
            const auto out = execute_query_workload(conn, i);
            if (!out.ok || out.row_count == 0ULL) return false;
        }
        return true;
    }

    bool test_db_018()
    {
        SqliteConnection conn;
        World world;
        std::int64_t sum = 0LL;
        if (!setup_world_db("db018.db", WorldConfig::mvp(), 10000U, conn, world, sum)) return false;

        const auto& specs = get_query_workloads();
        std::vector<QueryOutcome> unindexed(specs.size());
        for (std::size_t i = 0; i < specs.size(); ++i)
        {
            unindexed[i] = execute_query_workload(conn, i);
            if (!unindexed[i].ok) return false;
        }

        if (!create_benchmark_indexes(conn)) return false;

        for (std::size_t i = 0; i < specs.size(); ++i)
        {
            const auto indexed = execute_query_workload(conn, i);
            if (!indexed.ok ||
                indexed.row_count != unindexed[i].row_count ||
                indexed.result_hash != unindexed[i].result_hash ||
                indexed.aggregate_sum != unindexed[i].aggregate_sum)
            {
                return false;
            }
        }
        return true;
    }

    bool test_db_019()
    {
        SqliteConnection conn;
        World world;
        std::int64_t sum = 0LL;
        if (!setup_world_db("db019.db", WorldConfig::mvp(), 10000U, conn, world, sum)) return false;

        const std::string unindexed_plan = explain_query_plan(conn, 7); // Q08 financial window
        if (!create_benchmark_indexes(conn)) return false;
        const std::string indexed_plan = explain_query_plan(conn, 7);

        return unindexed_plan.find("SCAN") != std::string::npos &&
               indexed_plan.find("USING INDEX") != std::string::npos;
    }

    bool test_db_020()
    {
        const std::string path = make_db_path("db020_portable.db");
        std::int64_t expected_sum = 0LL;
        {
            SqliteConnection conn;
            const auto gen = generate_world(WorldConfig::mvp(), 2026U);
            const auto fin = generate_financial_records(gen.world, 10000U, 2026U);
            for (const auto& r : fin) expected_sum += r.amount_minor;

            if (!gen.ok ||
                !conn.open(path) ||
                !conn.configure_baseline() ||
                !create_benchmark_schema(conn) ||
                !insert_world_entities(conn, gen.world) ||
                !insert_financial_records(conn, fin) ||
                !create_benchmark_indexes(conn))
            {
                return false;
            }
        }

        // Reopen in read-only mode after closing all connections (DELETE journal mode).
        SqliteConnection ro;
        World retrieved;
        std::uint64_t fin_cnt = 0ULL;
        std::int64_t fin_sum = 0LL;
        return ro.open(path, false) &&
               ro.execute("PRAGMA foreign_keys = ON;") &&
               verify_database_integrity(ro) &&
               retrieve_world_entities(ro, retrieved) &&
               compute_world_fingerprint(retrieved) == 0x2772ee9e8f64428cULL &&
               retrieve_financial_summary(ro, fin_cnt, fin_sum) &&
               fin_cnt == 10000ULL &&
               fin_sum == expected_sum;
    }

    bool test_db_021()
    {
        SqliteConnection conn;
        World world;
        std::int64_t sum = 0LL;
        if (!setup_world_db("db021.db", WorldConfig::mvp(), 10000U, conn, world, sum)) return false;
        if (!create_benchmark_indexes(conn)) return false;

        for (std::size_t q = 12; q < 20; ++q)
        {
            const auto res = execute_query_workload(conn, q);
            if (!res.ok || res.row_count == 0ULL) return false;
        }
        return true;
    }

    bool test_db_022()
    {
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        const auto fin = generate_financial_records(gen.world, 10000U, 2026U);
        if (!gen.ok || fin.size() != 10000U) return false;

        SqliteConnection conn;
        if (!conn.open(make_db_path("db022.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !insert_world_entities(conn, gen.world) ||
            !insert_financial_records(conn, fin))
        {
            return false;
        }

        std::string err;
        if (!verify_queries_against_cpp_fixture(conn, gen.world, fin, &err)) return false;
        if (!create_benchmark_indexes(conn)) return false;
        return verify_queries_against_cpp_fixture(conn, gen.world, fin, &err);
    }

    bool test_db_023()
    {
        SqliteConnection conn;
        World world;
        std::int64_t sum = 0LL;
        if (!setup_world_db("db023.db", WorldConfig::mvp(), 1000U, conn, world, sum)) return false;

        auto stmt = conn.prepare(
            "SELECT id FROM movie ORDER BY release_year DESC, id ASC LIMIT 50 OFFSET ?;"
        );
        if (!stmt.is_valid()) return false;

        auto count_page = [&](std::int64_t offset, std::vector<std::int64_t>& ids) -> bool
        {
            ids.clear();
            if (!stmt.reset() || !stmt.bind_int64(1, offset)) return false;
            bool has_row = false;
            bool done = false;
            while (stmt.step(has_row, done) && has_row)
            {
                ids.push_back(stmt.column_int64(0));
            }
            return done;
        };

        std::vector<std::int64_t> p0, p1, p_last, p_oob;
        // MVP has 500 movies: offset 0 -> 50, offset 50 -> 50, offset 475 -> 25, offset 500 -> 0
        return count_page(0, p0) && p0.size() == 50U &&
               count_page(50, p1) && p1.size() == 50U && p0.back() != p1.front() &&
               count_page(475, p_last) && p_last.size() == 25U &&
               count_page(500, p_oob) && p_oob.empty();
    }

    bool test_db_024()
    {
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        const auto fin = generate_financial_records(gen.world, 10000U, 2026U);
        if (!gen.ok || fin.size() != 10000U) return false;

        SqliteConnection conn;
        if (!conn.open(make_db_path("db024_preidx.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !create_benchmark_indexes(conn) ||
            !insert_world_entities(conn, gen.world) ||
            !insert_financial_records(conn, fin) ||
            !verify_database_integrity(conn))
        {
            return false;
        }

        World retrieved;
        return retrieve_world_entities(conn, retrieved) &&
               compute_world_fingerprint(retrieved) == 0x2772ee9e8f64428cULL;
    }

    bool test_db_025()
    {
        const std::string path = make_db_path("db025.db");
        {
            SqliteConnection conn;
            World world;
            std::int64_t sum = 0LL;
            if (!conn.open(path) || !conn.configure_baseline() || !create_benchmark_schema(conn))
            {
                return false;
            }
            const auto gen = generate_world(WorldConfig::mvp(), 2026U);
            const auto fin = generate_financial_records(gen.world, 10000U, 2026U);
            if (!gen.ok || !insert_world_entities(conn, gen.world) ||
                !insert_financial_records(conn, fin) || !create_benchmark_indexes(conn))
            {
                return false;
            }
        }

        // Verify no leftover journal file after clean close in DELETE mode.
        if (std::filesystem::exists(path + "-journal")) return false;

        SqliteConnection reopened;
        if (!reopened.open(path, false)) return false;
        greenlight::persistence::sqlite::SqlitePragmaConfig pragmas;
        if (!reopened.read_effective_pragmas(pragmas) ||
            pragmas.page_size <= 0 ||
            pragmas.page_count <= 0 ||
            reopened.read_compile_options().empty())
        {
            return false;
        }
        return execute_query_workload(reopened, 12).ok &&
               execute_query_workload(reopened, 19).ok;
    }

    bool test_db_026()
    {
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        const auto fin = generate_financial_records(gen.world, 10000U, 2026U);
        if (!gen.ok || fin.size() != 10000U) return false;

        // Independent C++ oracle for Q20 logical correctness (ordered by total DESC, movie_id ASC, LIMIT 100).
        struct MovieAgg
        {
            std::int64_t movie_id;
            std::int64_t count;
            std::int64_t total;
        };
        std::unordered_map<std::uint32_t, std::pair<std::int64_t, std::int64_t>> by_movie;
        for (const auto& r : fin)
        {
            auto& entry = by_movie[r.movie_id];
            entry.first += 1LL;
            entry.second += r.amount_minor;
        }
        std::vector<MovieAgg> expected;
        expected.reserve(by_movie.size());
        for (const auto& kv : by_movie)
        {
            expected.push_back(MovieAgg{kv.first, kv.second.first, kv.second.second});
        }
        std::sort(expected.begin(), expected.end(), [](const MovieAgg& a, const MovieAgg& b)
        {
            if (a.total != b.total) return a.total > b.total;
            return a.movie_id < b.movie_id;
        });
        if (expected.size() > 100U) expected.resize(100U);

        SqliteConnection conn;
        if (!conn.open(make_db_path("db026_covering.db")) ||
            !conn.configure_baseline() ||
            !create_benchmark_schema(conn) ||
            !insert_world_entities(conn, gen.world) ||
            !insert_financial_records(conn, fin))
        {
            return false;
        }

        const auto unidx_q20 = execute_query_workload(conn, 19);
        const auto unidx_plan = explain_query_plan(conn, 19);
        if (!create_benchmark_indexes(conn)) return false;
        const auto idx_q20 = execute_query_workload(conn, 19);
        const auto idx_plan = explain_query_plan(conn, 19);

        // 1. Verify logical correctness independently of EXPLAIN QUERY PLAN wording.
        auto stmt = conn.prepare(
            "SELECT movie_id, COUNT(*), COALESCE(SUM(amount_minor), 0) AS total "
            "FROM financial_record GROUP BY movie_id ORDER BY total DESC, movie_id ASC LIMIT 100;"
        );
        if (!stmt.is_valid()) return false;
        std::vector<MovieAgg> actual;
        bool has_row = false;
        bool done = false;
        while (stmt.step(has_row, done) && has_row)
        {
            actual.push_back(MovieAgg{
                stmt.column_int64(0),
                stmt.column_int64(1),
                stmt.column_int64(2)
            });
        }
        if (!done || actual.size() != expected.size()) return false;
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            if (actual[i].movie_id != expected[i].movie_id ||
                actual[i].count != expected[i].count ||
                actual[i].total != expected[i].total)
            {
                return false;
            }
        }
        const bool logical_ok = unidx_q20.ok &&
                                idx_q20.ok &&
                                unidx_q20.row_count == expected.size() &&
                                unidx_q20.result_hash == idx_q20.result_hash &&
                                unidx_q20.aggregate_sum == idx_q20.aggregate_sum;

        // 2. Version-specific planner performance regression check (SQLite 3.54.1 covering plan).
        const bool planner_regression_ok =
            unidx_plan.find("SCAN financial_record") != std::string::npos &&
            idx_plan.find("COVERING INDEX idx_fin_movie_day") != std::string::npos;

        return logical_ok && planner_regression_ok;
    }
}

int main(int argc, char* argv[])
{
    g_test_dir = std::filesystem::temp_directory_path() / "greenlight_sqlite_tests";
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--dir=", 0) == 0)
        {
            g_test_dir = arg.substr(6);
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(g_test_dir, ec);

    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)();
    };

    const TestCase tests[] = {
        {"DB-001", "Foreign keys enabled on baseline connection", test_db_001},
        {"DB-002", "Journal mode DELETE and synchronous FULL verified", test_db_002},
        {"DB-003", "Invalid database path rejected safely", test_db_003},
        {"DB-004", "Seven-table schema creation and integrity check", test_db_004},
        {"DB-005", "Prepared statement parameterized binding", test_db_005},
        {"DB-006", "Checked integer column conversion rejects overflow/negatives", test_db_006},
        {"DB-007", "Explicit transaction commit persists across reopen", test_db_007},
        {"DB-008", "Explicit rollback and RAII destructor rollback", test_db_008},
        {"DB-009", "Foreign key rejects invalid market_id on dependents", test_db_009},
        {"DB-010", "Foreign key rejects invalid movie references", test_db_010},
        {"DB-011", "Foreign key rejects invalid financial_record references", test_db_011},
        {"DB-012", "Primary key uniqueness rejects duplicate entity IDs", test_db_012},
        {"DB-013", "MVP insertion and retrieval counts (11,780 rows)", test_db_013},
        {"DB-014", "Medium insertion and retrieval counts (126,325 rows)", test_db_014},
        {"DB-015", "World round-trip fingerprint parity after SQLite round-trip", test_db_015},
        {"DB-016", "Financial fixture determinism and bounds", test_db_016},
        {"DB-017", "All 20 SQL query workloads succeed unindexed", test_db_017},
        {"DB-018", "All 20 SQL queries match exact unindexed vs indexed results", test_db_018},
        {"DB-019", "EXPLAIN QUERY PLAN confirms index usage after indexing", test_db_019},
        {"DB-020", "Closed DELETE-mode database reopens cleanly with intact fingerprint", test_db_020},
        {"DB-021", "Original Q13-Q20 query workloads execute cleanly", test_db_021},
        {"DB-022", "Independent C++ fixture verification matches SQLite Q01-Q20", test_db_022},
        {"DB-023", "Paginated movie query boundary and empty-page checks", test_db_023},
        {"DB-024", "Pre-indexed insertion preserves integrity and fingerprint", test_db_024},
        {"DB-025", "Reopened connection queries, no orphan journal, and PRAGMA metadata", test_db_025},
        {"DB-026", "Q20 uses covering index idx_fin_movie_day with exact parity", test_db_026},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - SQLITE TESTS (T1.4)\n";
    std::cout << " SQLite Version: " << SqliteConnection::sqlite_version() << '\n';
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok) ++passed;
    }

    std::filesystem::remove_all(g_test_dir, ec);

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    return passed == total ? 0 : 1;
}
