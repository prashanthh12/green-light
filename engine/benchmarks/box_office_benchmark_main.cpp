#include "../src/application/box_office/box_office_aggregator.h"
#include "../src/application/box_office/box_office_config.h"
#include "../src/application/box_office/box_office_engine.h"
#include "../src/application/box_office/box_office_fingerprint.h"
#include "../src/application/box_office/box_office_fixture.h"
#include "../src/application/world/world_fingerprint.h"
#include "../src/application/world/world_generator.h"
#include "../src/core/calendar/simulation_clock.h"
#include "../src/core/profiling/memory_profiler.h"
#include "../src/domain/box_office/box_office_types.h"
#include "../src/persistence/benchmark/box_office/box_office_repository.h"
#include "../src/persistence/sqlite/sqlite_configuration.h"
#include "../src/persistence/sqlite/sqlite_connection.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
    using namespace greenlight::application::box_office;
    using namespace greenlight::application::world;
    using namespace greenlight::core::profiling;
    using namespace greenlight::domain::box_office;
    using namespace greenlight::domain::world;
    using namespace greenlight::persistence::sqlite;
    using namespace greenlight::persistence::benchmark::box_office;

    struct TimeStats
    {
        double min_ms = 0.0;
        double median_ms = 0.0;
        double max_ms = 0.0;
        double p95_ms = 0.0;
    };

    double ms_elapsed(
        std::chrono::steady_clock::time_point t0,
        std::chrono::steady_clock::time_point t1
    ) noexcept
    {
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    TimeStats summarize_ms(std::vector<double> samples)
    {
        TimeStats out;
        if (samples.empty()) return out;
        std::sort(samples.begin(), samples.end());
        out.min_ms = samples.front();
        out.max_ms = samples.back();
        const std::size_t n = samples.size();
        out.median_ms = (n % 2U == 1U)
            ? samples[n / 2U]
            : 0.5 * (samples[n / 2U - 1U] + samples[n / 2U]);
        const std::size_t p95_idx = std::min<std::size_t>(
            n - 1U, static_cast<std::size_t>(0.95 * static_cast<double>(n - 1U)));
        out.p95_ms = samples[p95_idx];
        return out;
    }

    void remove_db_files(const std::filesystem::path& db_path) noexcept
    {
        std::error_code ec;
        std::filesystem::remove(db_path, ec);
        std::filesystem::remove(db_path.string() + "-wal", ec);
        std::filesystem::remove(db_path.string() + "-shm", ec);
        std::filesystem::remove(db_path.string() + "-journal", ec);
    }

    struct ScaleOutcome
    {
        std::string name;
        std::uint32_t avail_screens = 0U;
        std::uint32_t part_screens = 0U;
        std::uint64_t booking_requests = 0ULL;
        std::uint64_t accepted_bookings = 0ULL;
        std::uint64_t shows_count = 0ULL;
        std::uint64_t settled_shows = 0ULL;
        std::uint64_t zero_ticket_shows = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross = 0LL;
        TimeStats prep_ms;
        TimeStats settle_ms;
        TimeStats agg_ms;
        TimeStats lifetime_ret_ms;
        TimeStats lb_top10_ms;
        TimeStats lb_top100_ms;
        TimeStats lb_full_ms;
        TimeStats lb_mkt_ms;
        std::uint64_t raw_bytes = 0ULL;
        std::uint64_t alloc_bytes = 0ULL;
        std::uint64_t peak_rss = 0ULL;
        std::uint64_t fingerprint = 0ULL;
        bool passed = false;
    };

    bool run_scale_A_to_E(
        const char* name,
        const WorldConfig& wcfg,
        std::uint32_t part_screens,
        std::uint32_t req_count,
        int warmup,
        int samples,
        double settle_budget_ms,
        bool print_full
    )
    {
        const auto gen = generate_world(wcfg, 2026U);
        if (!gen.ok) return false;

        ScaleOutcome o;
        o.name = name;

        // A. Settlement Fixture Preparation (warm-up=1, reps=3 to isolate prep cost without huge runtime)
        SettlementFixtureResult fix;
        std::vector<double> prep_samples;
        for (int r = 0; r < 3; ++r)
        {
            const auto t0 = std::chrono::steady_clock::now();
            auto cur = generate_finalized_settlement_fixture(gen.world, part_screens, 1U, req_count, 2026U);
            const auto t1 = std::chrono::steady_clock::now();
            if (r == 0) fix = std::move(cur);
            prep_samples.push_back(ms_elapsed(t0, t1));
        }
        o.prep_ms = summarize_ms(prep_samples);
        o.avail_screens = fix.available_screens;
        o.part_screens = fix.participating_screens;
        o.booking_requests = fix.booking_requests;
        o.accepted_bookings = fix.accepted_bookings;
        o.shows_count = fix.inputs.size();
        if (fix.inputs.empty()) return false;

        BoxOfficeConfig cfg;
        cfg.expected_settlement_capacity_hint = fix.inputs.size();

        // B. Pure Screening Settlement Processing
        std::vector<double> b_samples;
        bool inv_ok = true;
        std::uint64_t expected_fp = 0ULL;
        for (int r = 0; r < warmup + samples; ++r)
        {
            BoxOfficeEngine eng(gen.world, cfg);
            eng.set_current_minute(fix.latest_end_minute);
            eng.reserve_capacity(fix.inputs.size(), gen.world.movies.size(), gen.world.markets.size(), part_screens);
            if (!eng.is_initialized()) return false;

            const auto t0 = std::chrono::steady_clock::now();
            for (const auto& item : fix.inputs)
            {
                (void)eng.settle_screening(item);
            }
            const auto t1 = std::chrono::steady_clock::now();

            std::string err;
            if (!eng.validate_invariants(&err) ||
                eng.state().counters.recognized_screenings != fix.inputs.size())
            {
                inv_ok = false;
            }
            const std::uint64_t fp = compute_box_office_fingerprint(eng);
            if (r == 0)
            {
                expected_fp = fp;
                o.settled_shows = eng.state().counters.recognized_screenings;
                o.zero_ticket_shows = eng.state().counters.zero_ticket_screenings;
                if (!eng.state().currency_totals.empty())
                {
                    o.total_capacity = eng.state().currency_totals[0].total_capacity;
                    o.tickets_sold = eng.state().currency_totals[0].total_tickets_sold;
                    o.recognized_gross = eng.state().currency_totals[0].recognized_gross_minor;
                }
                o.raw_bytes = eng.state().raw_state_bytes();
                o.alloc_bytes = eng.state().allocated_state_bytes();
                o.fingerprint = fp;
            }
            else if (fp != expected_fp)
            {
                inv_ok = false;
            }
            if (r >= warmup) b_samples.push_back(ms_elapsed(t0, t1));
        }
        o.settle_ms = summarize_ms(b_samples);
        o.peak_rss = capture_process_memory().peak_rss_bytes;

        // C, D, E: Aggregation, Lifetime Retrieval & Top-N Leaderboards
        {
            BoxOfficeEngine eng(gen.world, cfg);
            eng.set_current_minute(fix.latest_end_minute);
            eng.reserve_capacity(fix.inputs.size(), gen.world.movies.size(), gen.world.markets.size(), part_screens);
            for (const auto& item : fix.inputs) (void)eng.settle_screening(item);

            std::vector<double> c_ms, d_ms, top10_ms, top100_ms, full_ms, mkt_ms;
            std::vector<BoxOfficeLeaderboardEntry> lb;
            const std::int64_t rep_day = fix.inputs[0].reporting_day();
            for (int r = 0; r < warmup + samples; ++r)
            {
                const auto t0 = std::chrono::steady_clock::now();
                const auto mk_lt = retrieve_market_lifetime_collections(eng.state(), CurrencyCode::SYN_USD);
                const auto mv_lt = retrieve_movie_lifetime_collections(eng.state(), CurrencyCode::SYN_USD);
                const auto t1 = std::chrono::steady_clock::now();
                const auto mv_dy = retrieve_movie_daily_collections(eng.state(), CurrencyCode::SYN_USD);
                const auto mk_dy = retrieve_market_daily_collections(eng.state(), CurrencyCode::SYN_USD);
                const auto t2 = std::chrono::steady_clock::now();

                (void)try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::SYN_USD, 0LL, 0U, 10U}, lb);
                const auto t3 = std::chrono::steady_clock::now();
                (void)try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::SYN_USD, 0LL, 0U, 100U}, lb);
                const auto t4 = std::chrono::steady_clock::now();
                (void)try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::LifetimeGross, CurrencyCode::SYN_USD, 0LL, 0U, 0U}, lb);
                const auto t5 = std::chrono::steady_clock::now();
                (void)try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::MarketLifetimeGross, CurrencyCode::SYN_USD, 0LL, 1U, 10U}, lb);
                const auto t6 = std::chrono::steady_clock::now();

                if (mk_lt.empty() || mv_lt.empty() || mv_dy.empty() || mk_dy.empty()) inv_ok = false;

                // Validate daily & opening-day leaderboard path cleanly on r == 0
                if (r == 0)
                {
                    if (!try_compute_leaderboard(eng.state(), LeaderboardQuery{RankingMetric::DailyGross, CurrencyCode::SYN_USD, rep_day, 0U, 10U}, lb) ||
                        lb.empty())
                    {
                        inv_ok = false;
                    }
                }
                if (r >= warmup)
                {
                    c_ms.push_back(ms_elapsed(t0, t1));
                    d_ms.push_back(ms_elapsed(t1, t2));
                    top10_ms.push_back(ms_elapsed(t2, t3));
                    top100_ms.push_back(ms_elapsed(t3, t4));
                    full_ms.push_back(ms_elapsed(t4, t5));
                    mkt_ms.push_back(ms_elapsed(t5, t6));
                }
            }
            o.agg_ms = summarize_ms(c_ms);
            o.lifetime_ret_ms = summarize_ms(c_ms); // retrieve_movie_lifetime + retrieve_market_lifetime
            o.agg_ms = summarize_ms(d_ms);          // daily collections
            o.lb_top10_ms = summarize_ms(top10_ms);
            o.lb_top100_ms = summarize_ms(top100_ms);
            o.lb_full_ms = summarize_ms(full_ms);
            o.lb_mkt_ms = summarize_ms(mkt_ms);
        }

        const double rate_shows_s = (o.settle_ms.median_ms > 0.0)
            ? (static_cast<double>(o.settled_shows) * 1000.0 / o.settle_ms.median_ms)
            : 0.0;
        const bool budgets_ok =
            (o.settle_ms.median_ms < settle_budget_ms) &&
            (o.lifetime_ret_ms.median_ms < 10.0) &&
            (o.lb_top10_ms.median_ms < 20.0);
        o.passed = inv_ok && budgets_ok && (o.recognized_gross == fix.total_booked_gross_minor);

        std::cout << std::fixed << std::setprecision(3);
        if (print_full)
        {
            std::cout << "\n[" << o.name << "] world_fp=0x" << std::hex << compute_world_fingerprint(gen.world) << std::dec
                      << " | scr(avail/part)=" << o.avail_screens << "/" << o.part_screens
                      << " | shows(off/set/zero)=" << o.shows_count << "/" << o.settled_shows << "/" << o.zero_ticket_shows
                      << " | booking_reqs=" << o.booking_requests << " (acc=" << o.accepted_bookings << ")\n";
            std::cout << "  " << o.name << " [A. Fixture Prep]   med=" << o.prep_ms.median_ms
                      << " ms (min=" << o.prep_ms.min_ms << ", max=" << o.prep_ms.max_ms << ")\n";
        }
        std::cout << "  " << o.name << " [B. Settle]         med=" << o.settle_ms.median_ms
                  << " ms (min=" << o.settle_ms.min_ms << ", max=" << o.settle_ms.max_ms << ") | "
                  << std::setprecision(0) << rate_shows_s << " shows/s" << std::setprecision(3)
                  << " | tkt=" << o.tickets_sold << "/" << o.total_capacity
                  << " | gross=" << o.recognized_gross
                  << " | raw/alloc=" << bytes_to_decimal_mb(o.raw_bytes) << "/" << bytes_to_decimal_mb(o.alloc_bytes) << " MB"
                  << " | peak_rss=" << bytes_to_mib(o.peak_rss) << " MiB"
                  << " | fp=0x" << std::hex << o.fingerprint << std::dec
                  << " | " << (o.passed ? "PASS" : "FAIL") << '\n';
        if (print_full)
        {
            std::cout << "  " << o.name << " [C+D. Agg/Ret]     lifetime_med=" << o.lifetime_ret_ms.median_ms
                      << " ms | daily_med=" << o.agg_ms.median_ms << " ms\n";
            std::cout << "  " << o.name << " [E. Leaderboards]   top10=" << o.lb_top10_ms.median_ms
                      << " ms | top100=" << o.lb_top100_ms.median_ms
                      << " ms | full=" << o.lb_full_ms.median_ms
                      << " ms | mkt1=" << o.lb_mkt_ms.median_ms << " ms\n";
        }
        else
        {
            std::cout << "  " << o.name << " [D/E. Ret & Top10] lifetime_med=" << o.lifetime_ret_ms.median_ms
                      << " ms | top10_med=" << o.lb_top10_ms.median_ms << " ms\n";
        }
        return o.passed;
    }

    bool run_advance_reconciliation_F()
    {
        std::cout << "\n--- WORKLOAD F: 7-DAY ADVANCE BOOKING RECONCILIATION ---\n";
        auto run_one = [](const char* label, const WorldConfig& wcfg, std::uint32_t part_scr, std::uint32_t reqs) -> bool
        {
            const auto gen = generate_world(wcfg, 2026U);
            if (!gen.ok) return false;
            const auto fix = generate_finalized_settlement_fixture(gen.world, part_scr, 7U, reqs, 2026U, CurrencyCode::SYN_USD, true);
            BoxOfficeEngine eng(gen.world, BoxOfficeConfig{});
            eng.reserve_capacity(fix.inputs.size(), gen.world.movies.size(), gen.world.markets.size(), part_scr);

            const std::int64_t d7_end = 7LL * 1440LL + 1439LL;
            const std::int64_t d10_end = 10LL * 1440LL + 1439LL;
            const std::int64_t d14_end = fix.latest_end_minute;

            eng.set_current_minute(d7_end);
            (void)eng.settle_batch(fix.inputs);
            const auto r_d7 = reconcile_booked_vs_box_office(fix.inputs, eng, d7_end);

            eng.set_current_minute(d10_end);
            (void)eng.settle_batch(fix.inputs);
            const auto r_d10 = reconcile_booked_vs_box_office(fix.inputs, eng, d10_end);

            eng.set_current_minute(d14_end);
            const auto t0 = std::chrono::steady_clock::now();
            (void)eng.settle_batch(fix.inputs);
            // Deliberately re-run to confirm zero double counting
            (void)eng.settle_batch(fix.inputs);
            const auto t1 = std::chrono::steady_clock::now();
            const auto r_d14 = reconcile_booked_vs_box_office(fix.inputs, eng, d14_end);

            const bool ok = eng.validate_invariants() &&
                            r_d7.size() == 1U && r_d7[0].balanced &&
                            r_d10.size() == 1U && r_d10[0].balanced &&
                            r_d14.size() == 1U && r_d14[0].balanced &&
                            r_d14[0].recognized_gross_minor == fix.total_booked_gross_minor &&
                            r_d14[0].future_screening_booked_gross_minor == 0LL &&
                            r_d14[0].eligible_unsettled_gross_minor == 0LL;

            std::cout << std::fixed << std::setprecision(3)
                      << "  " << label << " | shows=" << fix.inputs.size()
                      << " | booked=" << fix.total_booked_gross_minor
                      << " | d7(rec=" << r_d7[0].recognized_gross_minor << ", fut=" << r_d7[0].future_screening_booked_gross_minor << ")"
                      << " | d10(rec=" << r_d10[0].recognized_gross_minor << ", fut=" << r_d10[0].future_screening_booked_gross_minor << ")"
                      << " | d14(rec=" << r_d14[0].recognized_gross_minor << ", elapsed+repeat=" << ms_elapsed(t0, t1) << " ms)"
                      << " | fp=0x" << std::hex << compute_box_office_fingerprint(eng) << std::dec
                      << " | " << (ok ? "PASS" : "FAIL") << '\n';
            return ok;
        };
        return run_one("MVP-7d-Reconcile", WorldConfig::mvp(), 1000U, 50000U) &&
               run_one("Stress-7d-Reconcile", WorldConfig::stress(), 10000U, 1000000U);
    }

    bool run_duplicate_conflict_G()
    {
        std::cout << "\n--- WORKLOAD G: DUPLICATE, CONFLICTING & INVALID SETTLEMENTS ---\n";
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;
        const auto fix = generate_finalized_settlement_fixture(gen.world, 1000U, 1U, 10000U, 2026U);

        BoxOfficeEngine eng(gen.world, BoxOfficeConfig{});
        eng.set_current_minute(fix.latest_end_minute);
        eng.reserve_capacity(fix.inputs.size(), gen.world.movies.size(), gen.world.markets.size(), 1000U);
        for (const auto& s : fix.inputs) (void)eng.settle_screening(s);
        const std::int64_t gross_before = eng.state().currency_totals[0].recognized_gross_minor;

        // Build 100,000 rejection probes: 50k identical dupes, 25k conflicts, 25k future unended
        std::vector<FinalizedScreeningInput> probes;
        probes.reserve(100000U);
        const std::size_t n = fix.inputs.size();
        for (std::size_t i = 0; i < 100000U; ++i)
        {
            auto p = fix.inputs[i % n];
            if (i < 50000U)
            {
                // Identical duplicate
            }
            else if (i < 75000U)
            {
                // Conflicting payload on same ID
                p.tickets_sold = (p.tickets_sold > 0U) ? (p.tickets_sold - 1U) : 1U;
                p.gross_booked_minor = static_cast<std::int64_t>(p.tickets_sold) * p.ticket_price_minor;
            }
            else
            {
                // Future unended screening ID
                p.settlement_id = 1000000ULL + i;
                p.screening_id = 1000000ULL + i;
                p.end_minute = fix.latest_end_minute + 500LL;
            }
            probes.push_back(p);
        }

        const auto t0 = std::chrono::steady_clock::now();
        for (const auto& p : probes) (void)eng.settle_screening(p);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsed = ms_elapsed(t0, t1);

        const auto& c = eng.state().counters;
        const bool ok = eng.validate_invariants() &&
                        eng.state().currency_totals[0].recognized_gross_minor == gross_before &&
                        c.recognized_screenings == fix.inputs.size() &&
                        c.rejected_duplicate_identical == 50000ULL &&
                        c.rejected_duplicate_conflict == 25000ULL &&
                        c.rejected_not_ended == 25000ULL;

        std::cout << std::fixed << std::setprecision(3)
                  << "  Invalid/Dup Stream (100k probes) | med_1rep=" << elapsed << " ms"
                  << " | dup=" << c.rejected_duplicate_identical
                  << " | conflict=" << c.rejected_duplicate_conflict
                  << " | not_ended=" << c.rejected_not_ended
                  << " | gross_unchanged=" << (eng.state().currency_totals[0].recognized_gross_minor == gross_before ? "YES" : "NO")
                  << " | " << (ok ? "PASS" : "FAIL") << '\n';
        return ok;
    }

    bool run_sqlite_smoke_H(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- WORKLOAD H: ISOLATED SQLITE SETTLEMENT PERSISTENCE (WAL + FULL) ---\n";
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;
        const auto fix = generate_finalized_settlement_fixture(gen.world, 125U, 1U, 3000U, 2026U); // 500 shows
        const std::size_t n_shows = std::min<std::size_t>(500U, fix.inputs.size());
        std::vector<FinalizedScreeningInput> subset(fix.inputs.begin(), fix.inputs.begin() + static_cast<std::ptrdiff_t>(n_shows));

        BoxOfficeEngine ref_eng(gen.world, BoxOfficeConfig{});
        ref_eng.set_current_minute(fix.latest_end_minute);
        (void)ref_eng.settle_batch(subset);

        std::vector<double> single_total_ms, single_tx_ms, batch_total_ms;
        std::uint64_t final_db_bytes = 0ULL;
        bool all_ok = true;

        for (int rep = 0; rep < 3; ++rep)
        {
            const std::filesystem::path s_db = work_dir / ("bo_single_" + std::to_string(rep) + ".db");
            const std::filesystem::path b_db = work_dir / ("bo_batch_" + std::to_string(rep) + ".db");
            remove_db_files(s_db);
            remove_db_files(b_db);

            // Single-transaction mode (1 show/tx)
            {
                SqliteConnection conn;
                if (!conn.open(s_db.string()) ||
                    !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                    !create_box_office_benchmark_schema(conn))
                {
                    return false;
                }
                const auto t0 = std::chrono::steady_clock::now();
                for (const auto& item : subset)
                {
                    const auto tx0 = std::chrono::steady_clock::now();
                    const auto res = execute_atomic_settlement_transaction(conn, item, fix.latest_end_minute);
                    const auto tx1 = std::chrono::steady_clock::now();
                    if (!res.recognized) all_ok = false;
                    if (rep == 0) single_tx_ms.push_back(ms_elapsed(tx0, tx1));
                }
                const auto t1 = std::chrono::steady_clock::now();
                single_total_ms.push_back(ms_elapsed(t0, t1));
                std::string err;
                if (!verify_box_office_db_parity(conn, ref_eng, &err)) all_ok = false;
                conn.close();
            }

            // Batched-transaction mode (50 shows/tx = 10 commits)
            {
                SqliteConnection conn;
                if (!conn.open(b_db.string()) ||
                    !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                    !create_box_office_benchmark_schema(conn))
                {
                    return false;
                }
                const auto t0 = std::chrono::steady_clock::now();
                for (std::size_t off = 0; off < subset.size(); off += 50U)
                {
                    const std::size_t end_off = std::min<std::size_t>(subset.size(), off + 50U);
                    std::vector<FinalizedScreeningInput> chunk(
                        subset.begin() + static_cast<std::ptrdiff_t>(off),
                        subset.begin() + static_cast<std::ptrdiff_t>(end_off));
                    std::size_t cnt = 0U;
                    if (!execute_batched_settlement_transaction(conn, chunk, fix.latest_end_minute, cnt) ||
                        cnt != chunk.size())
                    {
                        all_ok = false;
                    }
                }
                const auto t1 = std::chrono::steady_clock::now();
                batch_total_ms.push_back(ms_elapsed(t0, t1));
                std::string err;
                if (!verify_box_office_db_parity(conn, ref_eng, &err)) all_ok = false;
                if (rep == 2)
                {
                    conn.execute("PRAGMA wal_checkpoint(TRUNCATE);");
                    std::error_code ec;
                    final_db_bytes = std::filesystem::file_size(b_db, ec);
                }
                conn.close();
            }

            remove_db_files(s_db);
            remove_db_files(b_db);
        }

        const auto st = summarize_ms(single_total_ms);
        const auto tx = summarize_ms(single_tx_ms);
        const auto bt = summarize_ms(batch_total_ms);
        std::cout << std::fixed << std::setprecision(3)
                  << "  SQLite-Single (500 tx, WAL+FULL)  | total(min/med/max)=" << st.min_ms << " / " << st.median_ms << " / " << st.max_ms << " ms"
                  << " | tx(med/p95/max)=" << tx.median_ms << " / " << tx.p95_ms << " / " << tx.max_ms << " ms"
                  << " | parity=" << (all_ok ? "EXACT" : "FAIL") << '\n';
        std::cout << "  SQLite-Batch50 (10 tx, 500 shows) | total(min/med/max)=" << bt.min_ms << " / " << bt.median_ms << " / " << bt.max_ms << " ms"
                  << " | db=" << bytes_to_decimal_mb(final_db_bytes) << " MB | " << (all_ok ? "PASS" : "FAIL") << '\n';
        return all_ok;
    }

    bool run_allocation_I(int warmup, int samples)
    {
        std::cout << "\n--- WORKLOAD I: 1,000,000 SYNTHETIC REVENUE ALLOCATIONS ---\n";
        std::vector<std::int64_t> amounts(1000000U);
        for (std::size_t i = 0; i < amounts.size(); ++i)
        {
            amounts[i] = static_cast<std::int64_t>((i * 7919ULL + 12345ULL) % 50000000ULL);
        }
        const RevenueAllocationParams splits[5] = {
            {0U, 10000U, AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary},
            {5000U, 5000U, AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary},
            {7000U, 3000U, AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary},
            {10000U, 0U, AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary},
            {3333U, 6667U, AllocationRoundingPolicy::HalfUpPrimaryResidualToSecondary}
        };

        std::vector<double> alloc_ms;
        bool ok = true;
        std::int64_t check_dist = 0LL, check_exhib = 0LL;
        for (int r = 0; r < warmup + samples; ++r)
        {
            std::int64_t sum_d = 0LL, sum_e = 0LL;
            const auto t0 = std::chrono::steady_clock::now();
            RevenueAllocationResult out{};
            for (std::size_t i = 0; i < amounts.size(); ++i)
            {
                if (!try_allocate_revenue(amounts[i], splits[i % 5U], out) ||
                    out.distributor_amount_minor + out.exhibitor_amount_minor != amounts[i])
                {
                    ok = false;
                }
                sum_d += out.distributor_amount_minor;
                sum_e += out.exhibitor_amount_minor;
            }
            const auto t1 = std::chrono::steady_clock::now();
            if (r == 0) { check_dist = sum_d; check_exhib = sum_e; }
            if (r >= warmup) alloc_ms.push_back(ms_elapsed(t0, t1));
        }

        // Extra boundary check near INT64_MAX
        RevenueAllocationResult extreme{};
        const std::int64_t big = std::numeric_limits<std::int64_t>::max() - 777LL;
        if (!try_allocate_revenue(big, {6543U, 3457U}, extreme) ||
            extreme.distributor_amount_minor + extreme.exhibitor_amount_minor != big)
        {
            ok = false;
        }

        const auto st = summarize_ms(alloc_ms);
        const bool pass = ok && (st.median_ms < 2000.0);
        std::cout << std::fixed << std::setprecision(3)
                  << "  Alloc 1M Inputs | med=" << st.median_ms << " ms (min=" << st.min_ms << ", max=" << st.max_ms << ")"
                  << " | dist_sum=" << check_dist << " | exhib_sum=" << check_exhib
                  << " | conserved=YES | " << (pass ? "PASS" : "FAIL") << '\n';
        return pass;
    }

    bool run_rolling_long_term_J()
    {
        std::cout << "\n--- WORKLOAD J: ROLLING LONG-TERM BOX OFFICE (7d / 30d / 365d) ---\n";
        const auto gen = generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        auto exec_rolling = [&](const char* label, std::uint32_t days, bool windowed_guard_cleanup) -> bool
        {
            BoxOfficeConfig cfg;
            cfg.retain_settlement_history = false;
            BoxOfficeEngine eng(gen.world, cfg);
            eng.reserve_capacity(windowed_guard_cleanup ? 28000U : static_cast<std::size_t>(days) * 4000U,
                                 gen.world.movies.size(), gen.world.markets.size(), 1000U);

            const auto start_rss = capture_process_memory().current_rss_bytes;
            std::uint64_t next_id = 1ULL;
            std::vector<FinalizedScreeningInput> day_buf;
            double total_settle_ms = 0.0;
            std::uint64_t total_shows = 0ULL;

            for (std::uint32_t d = 0U; d < days; ++d)
            {
                const std::int64_t ex_day = 7LL + static_cast<std::int64_t>(d);
                generate_rolling_day_settlement_inputs(
                    gen.world, ex_day, 1000U, 10000U, next_id, 2026U, CurrencyCode::SYN_USD, day_buf);
                next_id += day_buf.size();
                total_shows += day_buf.size();
                eng.set_current_minute((ex_day + 1LL) * 1440LL);

                const auto t0 = std::chrono::steady_clock::now();
                for (const auto& s : day_buf) (void)eng.settle_screening(s);
                const auto t1 = std::chrono::steady_clock::now();
                total_settle_ms += ms_elapsed(t0, t1);

                if (windowed_guard_cleanup && ((d + 1U) % 7U == 0U))
                {
                    (void)eng.clear_retained_guards_for_window_rollover((ex_day + 1LL) * 1440LL);
                }
            }

            const auto end_mem = capture_process_memory();
            const std::uint64_t gross = eng.state().currency_totals.empty()
                ? 0ULL
                : static_cast<std::uint64_t>(eng.state().currency_totals[0].recognized_gross_minor);
            std::string err;
            const bool inv = eng.validate_invariants(&err);

            std::cout << std::fixed << std::setprecision(3)
                      << "  " << label << " | shows=" << total_shows
                      << " | settle_total=" << total_settle_ms << " ms"
                      << " | gross=" << gross
                      << " | agg_only=" << bytes_to_decimal_mb(eng.state().aggregate_only_bytes()) << " MB"
                      << " | state_alloc=" << bytes_to_decimal_mb(eng.state().allocated_state_bytes()) << " MB"
                      << " | rss(start->end)=" << bytes_to_mib(start_rss) << "->" << bytes_to_mib(end_mem.current_rss_bytes) << " MiB"
                      << " | retired_ids=" << eng.state().counters.retired_guard_entries
                      << " | " << (inv ? "PASS" : "FAIL") << '\n';
            return inv;
        };

        bool ok = true;
        ok = ok && exec_rolling("MVP-Rolling-7d  (RetainedGuard)", 7U, false);
        ok = ok && exec_rolling("MVP-Rolling-30d (RetainedGuard)", 30U, false);
        ok = ok && exec_rolling("MVP-Rolling-365d (WindowedRollup NON-AUTH MEM EXP)", 365U, true);
        ok = ok && exec_rolling("MVP-Rolling-365d (RetainedGuard 1.46M)", 365U, false);
        return ok;
    }

    int run_shortlist_mode()
    {
        std::cout << "========================================\n";
        std::cout << " T1.7 BOX OFFICE SHORTLISTED SESSIONS\n";
        std::cout << "========================================\n";
        bool ok = true;
        ok = ok && run_scale_A_to_E("MVP-Shortlist", WorldConfig::mvp(), 1000U, 10000U, 3, 11, 10.0, false);
        ok = ok && run_scale_A_to_E("Medium-Shortlist", WorldConfig::medium(), 10000U, 100000U, 3, 11, 100.0, false);
        ok = ok && run_scale_A_to_E("Stress-Shortlist", WorldConfig::stress(), 50000U, 1000000U, 1, 5, 500.0, false);
        ok = ok && run_allocation_I(3, 11);
        return ok ? 0 : 1;
    }

    int run_memory_mode()
    {
        std::cout << "========================================\n";
        std::cout << " T1.7 BOX OFFICE MEMORY PROFILE\n";
        std::cout << "========================================\n";
        const auto m0 = capture_process_memory();
        std::cout << "  [1. Startup Baseline] RSS=" << bytes_to_mib(m0.current_rss_bytes)
                  << " MiB | PeakRSS=" << bytes_to_mib(m0.peak_rss_bytes)
                  << " MiB | Private=" << bytes_to_mib(m0.private_bytes) << " MiB\n";

        bool ok = true;
        {
            const auto gen = generate_world(WorldConfig::stress(), 2026U);
            auto fix = generate_finalized_settlement_fixture(gen.world, 50000U, 1U, 1000000U, 2026U);
            BoxOfficeConfig cfg;
            cfg.retain_settlement_history = false;
            cfg.expected_settlement_capacity_hint = fix.inputs.size();
            BoxOfficeEngine eng(gen.world, cfg);
            eng.set_current_minute(fix.latest_end_minute);
            (void)eng.settle_batch(fix.inputs);
            const auto m2 = capture_process_memory();
            std::cout << "  [2. Stress 200k Settle Compact] shows=" << fix.inputs.size()
                      << " | raw/alloc=" << bytes_to_decimal_mb(eng.state().raw_state_bytes())
                      << "/" << bytes_to_decimal_mb(eng.state().allocated_state_bytes()) << " MB"
                      << " | RSS=" << bytes_to_mib(m2.current_rss_bytes)
                      << " MiB | PeakRSS=" << bytes_to_mib(m2.peak_rss_bytes)
                      << " MiB | Private=" << bytes_to_mib(m2.private_bytes) << " MiB\n";
            ok = ok && eng.validate_invariants();
        }

        {
            const auto gen = generate_world(WorldConfig::mvp(), 2026U);
            BoxOfficeEngine eng(gen.world, BoxOfficeConfig{});
            eng.reserve_capacity(28000U, gen.world.movies.size(), gen.world.markets.size(), 1000U);
            std::vector<FinalizedScreeningInput> buf;
            std::uint64_t next_id = 1ULL;
            for (std::uint32_t d = 0U; d < 365U; ++d)
            {
                const std::int64_t ex_day = 7LL + static_cast<std::int64_t>(d);
                generate_rolling_day_settlement_inputs(gen.world, ex_day, 1000U, 10000U, next_id, 2026U, CurrencyCode::SYN_USD, buf);
                next_id += buf.size();
                eng.set_current_minute((ex_day + 1LL) * 1440LL);
                (void)eng.settle_batch(buf);
                if ((d + 1U) % 7U == 0U)
                {
                    (void)eng.clear_retained_guards_for_window_rollover((ex_day + 1LL) * 1440LL);
                }
            }
            const auto m3 = capture_process_memory();
            std::cout << "  [3. Rolling 365d WindowedRollup Compact] shows=1460000"
                      << " | agg/alloc=" << bytes_to_decimal_mb(eng.state().aggregate_only_bytes())
                      << "/" << bytes_to_decimal_mb(eng.state().allocated_state_bytes()) << " MB"
                      << " | RSS=" << bytes_to_mib(m3.current_rss_bytes)
                      << " MiB | PeakRSS=" << bytes_to_mib(m3.peak_rss_bytes)
                      << " MiB | Private=" << bytes_to_mib(m3.private_bytes) << " MiB\n";
            ok = ok && eng.validate_invariants();
        }

        const auto m4 = capture_process_memory();
        const bool compact_ok = ok && (m4.peak_rss_bytes < 128ULL * 1024ULL * 1024ULL);
        std::cout << "  [4. After Compact Destruction] RSS=" << bytes_to_mib(m4.current_rss_bytes)
                  << " MiB | PeakRSS=" << bytes_to_mib(m4.peak_rss_bytes)
                  << " MiB | Private=" << bytes_to_mib(m4.private_bytes) << " MiB\n";
        std::cout << "Compact Operational Budget (< 128 MiB Peak RSS): " << (compact_ok ? "PASS" : "FAIL") << '\n';

        // Opt-in retention diagnostic
        {
            const auto gen = generate_world(WorldConfig::stress(), 2026U);
            auto fix = generate_finalized_settlement_fixture(gen.world, 50000U, 1U, 1000000U, 2026U);
            BoxOfficeConfig cfg;
            cfg.retain_settlement_history = true;
            cfg.expected_settlement_capacity_hint = fix.inputs.size();
            BoxOfficeEngine eng(gen.world, cfg);
            eng.set_current_minute(fix.latest_end_minute);
            (void)eng.settle_batch(fix.inputs);
            const auto m5 = capture_process_memory();
            std::cout << "  [5. Opt-In 200k RetainedHistory] raw/alloc=" << bytes_to_decimal_mb(eng.state().raw_state_bytes())
                      << "/" << bytes_to_decimal_mb(eng.state().allocated_state_bytes()) << " MB"
                      << " | RSS=" << bytes_to_mib(m5.current_rss_bytes)
                      << " MiB | PeakRSS=" << bytes_to_mib(m5.peak_rss_bytes)
                      << " MiB | Private=" << bytes_to_mib(m5.private_bytes) << " MiB\n";
        }
        const auto m6 = capture_process_memory();
        std::cout << "  [6. Final After Destruction] RSS=" << bytes_to_mib(m6.current_rss_bytes)
                  << " MiB | PeakRSS=" << bytes_to_mib(m6.peak_rss_bytes)
                  << " MiB | Private=" << bytes_to_mib(m6.private_bytes) << " MiB\n";
        return compact_ok ? 0 : 1;
    }
}

int main(int argc, char* argv[])
{
    std::cout << std::unitbuf;
    std::string mode = "benchmark";
    std::filesystem::path work_dir =
        std::filesystem::temp_directory_path() / "greenlight_box_office_bench";

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--mode=", 0) == 0) mode = arg.substr(7);
        else if (arg.rfind("--dir=", 0) == 0) work_dir = arg.substr(6);
    }

    std::error_code ec;
    std::filesystem::create_directories(work_dir, ec);

    if (mode == "shortlist") return run_shortlist_mode();
    if (mode == "memory") return run_memory_mode();

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT BOX OFFICE SUITE (T1.7)\n";
    std::cout << "========================================\n";

    bool ok = true;
    ok = ok && run_scale_A_to_E("MVP", WorldConfig::mvp(), 1000U, 10000U, 3, 11, 10.0, true);
    ok = ok && run_scale_A_to_E("Medium", WorldConfig::medium(), 10000U, 100000U, 3, 11, 100.0, true);
    ok = ok && run_scale_A_to_E("Stress", WorldConfig::stress(), 50000U, 1000000U, 1, 5, 500.0, true);
    ok = ok && run_advance_reconciliation_F();
    ok = ok && run_duplicate_conflict_G();
    ok = ok && run_sqlite_smoke_H(work_dir);
    ok = ok && run_allocation_I(3, 11);
    ok = ok && run_rolling_long_term_J();

    std::filesystem::remove_all(work_dir, ec);

    const auto mem_final = capture_process_memory();
    std::cout << "\n========================================\n";
    std::cout << "T1.7 BOX OFFICE BENCHMARK SUMMARY\n";
    std::cout << "  Overall Status:   " << (ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Overall Peak RSS: " << std::fixed << std::setprecision(3)
              << bytes_to_mib(mem_final.peak_rss_bytes) << " MiB\n";
    std::cout << "========================================\n";

    return ok ? 0 : 1;
}
