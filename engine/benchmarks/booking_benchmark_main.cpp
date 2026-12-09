#include "../src/application/booking/booking_aggregator.h"
#include "../src/application/booking/booking_config.h"
#include "../src/application/booking/booking_engine.h"
#include "../src/application/booking/booking_fingerprint.h"
#include "../src/application/booking/booking_fixture.h"
#include "../src/application/world/world_fingerprint.h"
#include "../src/application/world/world_generator.h"
#include "../src/core/profiling/memory_profiler.h"
#include "../src/domain/world/world_config.h"
#include "../src/persistence/benchmark/booking/booking_repository.h"
#include "../src/persistence/sqlite/sqlite_configuration.h"
#include "../src/persistence/sqlite/sqlite_connection.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{
    using namespace greenlight::application::booking;
    using namespace greenlight::domain::exhibition;
    using namespace greenlight::domain::world;
    using namespace greenlight::core::profiling;
    using namespace greenlight::persistence::sqlite;
    using namespace greenlight::persistence::benchmark::booking;

    struct TimeStats
    {
        double min_ms = 0.0;
        double median_ms = 0.0;
        double p95_ms = 0.0;
        double max_ms = 0.0;
    };

    TimeStats summarize_ms(std::vector<double> samples)
    {
        TimeStats st;
        if (samples.empty()) return st;
        std::sort(samples.begin(), samples.end());
        st.min_ms = samples.front();
        st.median_ms = samples[samples.size() / 2U];
        const std::size_t p95_idx =
            static_cast<std::size_t>(std::floor(0.95 * static_cast<double>(samples.size() - 1U)));
        st.p95_ms = samples[p95_idx];
        st.max_ms = samples.back();
        return st;
    }

    double ms_elapsed(
        std::chrono::steady_clock::time_point t0,
        std::chrono::steady_clock::time_point t1
    ) noexcept
    {
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    void remove_db_files(const std::filesystem::path& p) noexcept
    {
        std::error_code ec;
        std::filesystem::remove(p, ec);
        std::filesystem::remove(p.string() + "-wal", ec);
        std::filesystem::remove(p.string() + "-shm", ec);
        std::filesystem::remove(p.string() + "-journal", ec);
    }

    struct BookingRunOutcome
    {
        std::string label;
        std::uint32_t avail_screens = 0U;
        std::uint32_t part_screens = 0U;
        std::size_t screening_count = 0U;
        std::size_t request_count = 0U;
        TimeStats proc_ms;
        double req_per_sec = 0.0;
        BookingTotals totals;
        std::uint64_t raw_bytes = 0ULL;
        std::uint64_t alloc_bytes = 0ULL;
        std::uint64_t peak_rss = 0ULL;
        std::uint64_t fingerprint = 0ULL;
        bool passed = false;
    };

    void print_booking_line(const BookingRunOutcome& o)
    {
        std::cout << std::fixed << std::setprecision(3);
        std::cout << "  " << o.label
                  << " | avail_scr=" << o.avail_screens
                  << " | part_scr=" << o.part_screens
                  << " | shows=" << o.screening_count
                  << " | reqs=" << o.request_count
                  << " | med=" << o.proc_ms.median_ms << " ms (min=" << o.proc_ms.min_ms
                  << ", max=" << o.proc_ms.max_ms << ")"
                  << " | " << std::setprecision(0) << o.req_per_sec << " req/s"
                  << std::setprecision(3)
                  << " | acc/rej=" << o.totals.accepted_bookings << "/" << o.totals.rejected_requests
                  << " | tkt(req/acc/rej)=" << o.totals.tickets_requested << "/"
                  << o.totals.tickets_accepted << "/" << o.totals.tickets_rejected
                  << " | cap=" << o.totals.total_capacity
                  << " | sold_out=" << o.totals.sold_out_screenings
                  << " | gross=" << o.totals.gross_booked_minor
                  << " | raw/alloc=" << bytes_to_decimal_mb(o.raw_bytes) << "/"
                  << bytes_to_decimal_mb(o.alloc_bytes) << " MB"
                  << " | peak_rss=" << bytes_to_mib(o.peak_rss) << " MiB"
                  << " | fp=0x" << std::hex << o.fingerprint << std::dec
                  << " | " << (o.passed ? "PASS" : "FAIL") << '\n';
    }

    bool run_dataset_A_to_E(
        const char* name,
        const WorldConfig& wcfg,
        std::uint32_t part_screens,
        std::uint32_t req_count,
        int warmup,
        int samples,
        bool print_details = true
    )
    {
        const auto gen = greenlight::application::world::generate_world(wcfg, 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        cfg.expected_operation_capacity_hint = req_count;
        const auto world_fp = greenlight::application::world::compute_world_fingerprint(gen.world);

        // A. Screening Fixture Generation
        ScheduleFixtureResult sched;
        std::vector<double> a_samples;
        for (int r = 0; r < warmup + samples; ++r)
        {
            const auto t0 = std::chrono::steady_clock::now();
            auto s = generate_screening_schedule(
                gen.world, cfg, ScheduleFixtureSpec{part_screens, 1U, 2026U, false});
            const auto t1 = std::chrono::steady_clock::now();
            if (r >= warmup) a_samples.push_back(ms_elapsed(t0, t1));
            if (r == 0) sched = std::move(s);
        }
        const auto a_stats = summarize_ms(a_samples);

        // B. Booking Request Generation
        std::vector<BookingRequest> reqs;
        std::vector<double> b_samples;
        for (int r = 0; r < warmup + samples; ++r)
        {
            const auto t0 = std::chrono::steady_clock::now();
            auto generated = generate_booking_requests(
                gen.world, sched.screenings, cfg,
                DemandFixtureSpec{req_count, 2026U, DemandIntensity::Normal, false, 1LL, 0U});
            const auto t1 = std::chrono::steady_clock::now();
            if (r >= warmup) b_samples.push_back(ms_elapsed(t0, t1));
            if (r == 0) reqs = std::move(generated);
        }
        const auto b_stats = summarize_ms(b_samples);

        // C. Pre-generated Request Processing (fresh engine prepared outside timed section)
        BookingRunOutcome c_out;
        c_out.label = std::string(name) + " [C. Process Pre-Generated]";
        c_out.avail_screens = sched.available_screens;
        c_out.part_screens = sched.participating_screens;
        c_out.screening_count = sched.screenings.size();
        c_out.request_count = reqs.size();

        std::vector<double> c_samples;
        bool inv_ok = true;
        std::uint64_t expected_fp = 0ULL;
        for (int r = 0; r < warmup + samples; ++r)
        {
            BookingEngine eng(gen.world, cfg);
            eng.reserve_capacity(sched.screenings.size(), reqs.size(), 64U, 16U);
            if (!eng.is_initialized() || !eng.try_add_screenings(sched.screenings))
            {
                return false;
            }

            const auto t0 = std::chrono::steady_clock::now();
            for (const auto& req : reqs)
            {
                (void)eng.process_request(req);
            }
            const auto t1 = std::chrono::steady_clock::now();

            std::string err;
            if (!eng.validate_invariants(&err))
            {
                inv_ok = false;
            }
            const std::uint64_t fp = compute_booking_fingerprint(eng);
            if (r == 0)
            {
                expected_fp = fp;
                c_out.totals = eng.state().totals;
                c_out.raw_bytes = eng.state().raw_state_bytes();
                c_out.alloc_bytes = eng.state().allocated_state_bytes();
                c_out.fingerprint = fp;
            }
            else if (fp != expected_fp)
            {
                inv_ok = false;
            }
            if (r >= warmup) c_samples.push_back(ms_elapsed(t0, t1));
        }
        c_out.proc_ms = summarize_ms(c_samples);
        c_out.req_per_sec = (c_out.proc_ms.median_ms > 0.0)
            ? (static_cast<double>(reqs.size()) * 1000.0 / c_out.proc_ms.median_ms)
            : 0.0;
        c_out.peak_rss = capture_process_memory().peak_rss_bytes;
        c_out.passed = inv_ok && (c_out.totals.accepted_bookings + c_out.totals.rejected_requests == reqs.size());

        // E. Hourly, Daily & Market/Movie Aggregation (computed before D so pre-generated reqs can be released)
        std::vector<double> e_hourly_ms, e_daily_ms, e_entity_ms;
        {
            BookingEngine eng(gen.world, cfg);
            eng.reserve_capacity(sched.screenings.size(), reqs.size(), 64U, 16U);
            if (!eng.try_add_screenings(sched.screenings)) return false;
            for (const auto& req : reqs) (void)eng.process_request(req);

            std::size_t h_cnt = 0, d_cnt = 0, mv_cnt = 0;
            for (int r = 0; r < warmup + samples; ++r)
            {
                const auto t0 = std::chrono::steady_clock::now();
                const auto h_agg = retrieve_hourly_aggregates(eng.state());
                const auto t1 = std::chrono::steady_clock::now();
                const auto d_agg = retrieve_daily_aggregates(eng.state());
                const auto t2 = std::chrono::steady_clock::now();
                const auto mv_agg = compute_movie_aggregates(eng.state());
                const auto mk_agg = compute_market_aggregates(eng.state());
                const auto t3 = std::chrono::steady_clock::now();
                h_cnt = h_agg.size();
                d_cnt = d_agg.size();
                mv_cnt = mv_agg.size() + mk_agg.size();
                if (r >= warmup)
                {
                    e_hourly_ms.push_back(ms_elapsed(t0, t1));
                    e_daily_ms.push_back(ms_elapsed(t1, t2));
                    e_entity_ms.push_back(ms_elapsed(t2, t3));
                }
            }
            if (h_cnt == 0U || d_cnt == 0U || mv_cnt == 0U) inv_ok = false;
        }
        const auto eh_stats = summarize_ms(e_hourly_ms);
        const auto ed_stats = summarize_ms(e_daily_ms);
        const auto ee_stats = summarize_ms(e_entity_ms);

        // Release pre-generated requests before End-to-End (D) generates its own batch.
        const std::size_t req_total_count = reqs.size();
        {
            std::vector<BookingRequest> empty_reqs;
            reqs.swap(empty_reqs);
        }

        // D. End-to-End Demand Generation + Booking Processing
        std::vector<double> d_samples;
        std::uint64_t d_fp = 0ULL;
        for (int r = 0; r < warmup + samples; ++r)
        {
            BookingEngine eng(gen.world, cfg);
            eng.reserve_capacity(sched.screenings.size(), req_total_count, 64U, 16U);
            if (!eng.try_add_screenings(sched.screenings)) return false;

            const auto t0 = std::chrono::steady_clock::now();
            const auto generated = generate_booking_requests(
                gen.world, sched.screenings, cfg,
                DemandFixtureSpec{req_count, 2026U, DemandIntensity::Normal, false, 1LL, 0U});
            for (const auto& req : generated) (void)eng.process_request(req);
            const auto t1 = std::chrono::steady_clock::now();

            d_fp = compute_booking_fingerprint(eng);
            if (d_fp != expected_fp || !eng.validate_invariants()) inv_ok = false;
            if (r >= warmup) d_samples.push_back(ms_elapsed(t0, t1));
        }
        const auto d_stats = summarize_ms(d_samples);
        c_out.peak_rss = capture_process_memory().peak_rss_bytes;

        if (print_details)
        {
            std::cout << std::fixed << std::setprecision(3);
            std::cout << "\n[" << name << "] world_fp=0x" << std::hex << world_fp << std::dec
                      << " | avail_scr=" << sched.available_screens
                      << " | part_scr=" << sched.participating_screens
                      << " | shows=" << sched.screenings.size() << '\n';
            std::cout << "  " << name << " [A. Schedule Gen] med=" << a_stats.median_ms
                      << " ms (min=" << a_stats.min_ms << ", max=" << a_stats.max_ms << ")\n";
            std::cout << "  " << name << " [B. Demand Gen]   med=" << b_stats.median_ms
                      << " ms (min=" << b_stats.min_ms << ", max=" << b_stats.max_ms
                      << ") | reqs=" << req_total_count << '\n';
            print_booking_line(c_out);
            std::cout << "  " << name << " [D. End-to-End]   med=" << d_stats.median_ms
                      << " ms (min=" << d_stats.min_ms << ", max=" << d_stats.max_ms
                      << ") | parity=" << (d_fp == expected_fp ? "EXACT" : "DIFF") << '\n';
            std::cout << "  " << name << " [E. Aggregation]  hourly_med=" << eh_stats.median_ms
                      << " ms | daily_med=" << ed_stats.median_ms
                      << " ms | movie+market_med=" << ee_stats.median_ms << " ms\n";
        }
        else
        {
            print_booking_line(c_out);
            std::cout << "  " << name << " [E. Hourly Agg]   med=" << eh_stats.median_ms << " ms\n";
        }
        return inv_ok && c_out.passed && (eh_stats.median_ms < 20.0);
    }

    bool run_saturation_F()
    {
        std::cout << "\n--- WORKLOAD F: SATURATION & SOLD-OUT BEHAVIOUR ---\n";
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        cfg.expected_operation_capacity_hint = 100000ULL;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{250U, 1U, 2026U, false}); // 1,000 shows
        const auto reqs = generate_booking_requests(
            gen.world, sched.screenings, cfg,
            DemandFixtureSpec{100000U, 2026U, DemandIntensity::Saturation, false, 1LL, 250U});

        BookingRunOutcome out;
        out.label = "MVP-Sat [F. Saturation]";
        out.avail_screens = sched.available_screens;
        out.part_screens = sched.participating_screens;
        out.screening_count = sched.screenings.size();
        out.request_count = reqs.size();

        std::vector<double> samples;
        bool ok = true;
        for (int r = 0; r < 14; ++r)
        {
            BookingEngine eng(gen.world, cfg);
            eng.reserve_capacity(sched.screenings.size(), reqs.size(), 64U, 16U);
            if (!eng.try_add_screenings(sched.screenings)) return false;

            const auto t0 = std::chrono::steady_clock::now();
            for (const auto& req : reqs) (void)eng.process_request(req);
            const auto t1 = std::chrono::steady_clock::now();

            if (!eng.validate_invariants()) ok = false;
            if (r == 0)
            {
                out.totals = eng.state().totals;
                out.raw_bytes = eng.state().raw_state_bytes();
                out.alloc_bytes = eng.state().allocated_state_bytes();
                out.fingerprint = compute_booking_fingerprint(eng);
            }
            if (r >= 3) samples.push_back(ms_elapsed(t0, t1));
        }
        out.proc_ms = summarize_ms(samples);
        out.req_per_sec = static_cast<double>(reqs.size()) * 1000.0 / out.proc_ms.median_ms;
        out.peak_rss = capture_process_memory().peak_rss_bytes;
        out.passed = ok &&
                     out.totals.sold_out_screenings > 0ULL &&
                     out.totals.rejected_insufficient_capacity > 0ULL &&
                     out.totals.tickets_accepted <= out.totals.total_capacity;
        print_booking_line(out);
        const double occ_pct =
            (out.totals.total_capacity > 0ULL)
                ? (100.0 * static_cast<double>(out.totals.tickets_accepted) /
                   static_cast<double>(out.totals.total_capacity))
                : 0.0;
        std::uint64_t hot_cap = 0ULL;
        std::uint64_t hot_sold = 0ULL;
        const std::size_t hot_n = std::min<std::size_t>(250U, sched.screenings.size());
        BookingEngine cap_probe(gen.world, cfg);
        cap_probe.reserve_capacity(sched.screenings.size(), reqs.size(), 64U, 16U);
        (void)cap_probe.try_add_screenings(sched.screenings);
        for (const auto& req : reqs) (void)cap_probe.process_request(req);
        for (std::size_t i = 0; i < hot_n; ++i)
        {
            hot_cap += cap_probe.state().screenings[i].seat_capacity;
            hot_sold += cap_probe.state().screenings[i].tickets_sold;
        }
        const double hot_occ_pct =
            (hot_cap > 0ULL) ? (100.0 * static_cast<double>(hot_sold) / static_cast<double>(hot_cap)) : 0.0;
        std::cout << std::fixed << std::setprecision(2)
                  << "    Sat Breakdown: hot_pool=" << hot_n << "/" << sched.screenings.size()
                  << " | hot_cap=" << hot_cap << " (" << hot_occ_pct << "% sold)"
                  << " | overall_occ=" << occ_pct << "%"
                  << " | rej_reason(cap=" << out.totals.rejected_insufficient_capacity
                  << ", closed=" << out.totals.rejected_booking_closed
                  << ", not_open=" << out.totals.rejected_booking_not_open
                  << ", dup=" << out.totals.rejected_duplicate
                  << ", qty=" << out.totals.rejected_invalid_quantity << ")\n"
                  << std::setprecision(3);
        return out.passed;
    }

    bool run_advance_7d_G(
        const char* label,
        const WorldConfig& wcfg,
        std::uint32_t part_screens,
        std::uint32_t req_count,
        int warmup,
        int samples
    )
    {
        const auto gen = greenlight::application::world::generate_world(wcfg, 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        cfg.expected_operation_capacity_hint = req_count;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{part_screens, 7U, 2026U, false});
        const auto reqs = generate_booking_requests(
            gen.world, sched.screenings, cfg,
            DemandFixtureSpec{req_count, 2026U, DemandIntensity::Normal, true, 7LL, 0U});

        BookingRunOutcome out;
        out.label = std::string(label) + " [G. 7-Day Advance]";
        out.avail_screens = sched.available_screens;
        out.part_screens = sched.participating_screens;
        out.screening_count = sched.screenings.size();
        out.request_count = reqs.size();

        std::vector<double> t_samples;
        bool ok = true;
        std::size_t daily_buckets = 0, hourly_buckets = 0;
        for (int r = 0; r < warmup + samples; ++r)
        {
            BookingEngine eng(gen.world, cfg);
            eng.reserve_capacity(sched.screenings.size(), reqs.size(), 256U, 32U);
            if (!eng.try_add_screenings(sched.screenings)) return false;

            const auto t0 = std::chrono::steady_clock::now();
            for (const auto& req : reqs) (void)eng.process_request(req);
            const auto t1 = std::chrono::steady_clock::now();

            if (!eng.validate_invariants()) ok = false;
            if (r == 0)
            {
                out.totals = eng.state().totals;
                out.raw_bytes = eng.state().raw_state_bytes();
                out.alloc_bytes = eng.state().allocated_state_bytes();
                out.fingerprint = compute_booking_fingerprint(eng);
                daily_buckets = eng.state().daily_buckets.size();
                hourly_buckets = eng.state().hourly_buckets.size();
            }
            if (r >= warmup) t_samples.push_back(ms_elapsed(t0, t1));
        }
        out.proc_ms = summarize_ms(t_samples);
        out.req_per_sec = static_cast<double>(reqs.size()) * 1000.0 / out.proc_ms.median_ms;
        out.peak_rss = capture_process_memory().peak_rss_bytes;
        out.passed = ok && daily_buckets >= 7U && hourly_buckets >= 24U;
        print_booking_line(out);
        std::cout << "    7d Buckets: hourly=" << hourly_buckets << " | daily=" << daily_buckets << '\n';
        return out.passed;
    }

    bool run_sqlite_smoke_H(const std::filesystem::path& work_dir)
    {
        std::cout << "\n--- WORKLOAD H: ISOLATED SQLITE BOOKING TRANSACTIONS (WAL + FULL) ---\n";
        const auto gen = greenlight::application::world::generate_world(WorldConfig::mvp(), 2026U);
        if (!gen.ok) return false;

        BookingConfig cfg;
        const auto sched = generate_screening_schedule(
            gen.world, cfg, ScheduleFixtureSpec{100U, 1U, 2026U, false}); // 400 shows
        const auto reqs = generate_booking_requests(
            gen.world, sched.screenings, cfg,
            DemandFixtureSpec{500U, 2026U, DemandIntensity::Normal, false, 1LL, 0U});

        std::vector<double> total_ms;
        std::vector<double> commit_ms;
        std::uint64_t final_acc = 0, final_rej = 0, final_tkt = 0;
        std::int64_t final_gross = 0;
        std::uint64_t db_bytes = 0;
        bool all_ok = true;

        const std::filesystem::path db_path = work_dir / "bk_smoke_wal.db";
        for (int rep = 0; rep < 6; ++rep) // 1 warmup + 5 measured
        {
            remove_db_files(db_path);
            BookingEngine ref_eng(gen.world, cfg);
            if (!ref_eng.try_add_screenings(sched.screenings)) return false;

            SqliteConnection conn;
            if (!conn.open(db_path.string()) ||
                !apply_sqlite_configuration(conn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                !create_booking_benchmark_schema(conn) ||
                !seed_screenings(conn, sched.screenings))
            {
                return false;
            }

            std::vector<double> rep_commits;
            rep_commits.reserve(reqs.size());

            const auto t0 = std::chrono::steady_clock::now();
            for (const auto& req : reqs)
            {
                const auto tc0 = std::chrono::steady_clock::now();
                const auto db_res = execute_atomic_booking_transaction(
                    conn, req, cfg.min_tickets_per_request, cfg.max_tickets_per_request);
                const auto tc1 = std::chrono::steady_clock::now();
                const auto mem_res = ref_eng.process_request(req);
                if (db_res.accepted != mem_res.accepted ||
                    db_res.status != mem_res.status ||
                    db_res.gross_amount_minor != mem_res.gross_amount_minor)
                {
                    all_ok = false;
                }
                if (rep == 5) rep_commits.push_back(ms_elapsed(tc0, tc1));
            }
            const auto t1 = std::chrono::steady_clock::now();
            conn.close();

            SqliteConnection vconn;
            std::string err;
            if (!vconn.open(db_path.string(), false) ||
                !apply_sqlite_configuration(vconn, SqliteDatabaseConfig::wal_full(5000, 1000)) ||
                !verify_booking_db_parity(vconn, ref_eng, &err))
            {
                all_ok = false;
            }
            vconn.close();

            if (rep >= 1) total_ms.push_back(ms_elapsed(t0, t1));
            if (rep == 5)
            {
                commit_ms = std::move(rep_commits);
                final_acc = ref_eng.state().totals.accepted_bookings;
                final_rej = ref_eng.state().totals.rejected_requests;
                final_tkt = ref_eng.state().totals.tickets_accepted;
                final_gross = ref_eng.state().totals.gross_booked_minor;
                std::error_code ec;
                db_bytes = std::filesystem::file_size(db_path, ec);
            }
            remove_db_files(db_path);
        }

        const auto t_stats = summarize_ms(total_ms);
        const auto c_stats = summarize_ms(commit_ms);
        const double tx_s = static_cast<double>(reqs.size()) * 1000.0 / t_stats.median_ms;
        std::cout << std::fixed << std::setprecision(3);
        std::cout << "  MVP-SQLite-Smoke | WAL+FULL | shows=" << sched.screenings.size()
                  << " | reqs=" << reqs.size()
                  << " | total(min/med/max)=" << t_stats.min_ms << " / " << t_stats.median_ms
                  << " / " << t_stats.max_ms << " ms"
                  << " | tx(med/p95/max)=" << c_stats.median_ms << " / " << c_stats.p95_ms
                  << " / " << c_stats.max_ms << " ms"
                  << " | " << std::setprecision(0) << tx_s << " tx/s"
                  << std::setprecision(3)
                  << " | acc/rej=" << final_acc << "/" << final_rej
                  << " | tkt=" << final_tkt
                  << " | gross=" << final_gross
                  << " | db=" << bytes_to_decimal_mb(db_bytes) << " MB"
                  << " | parity=" << (all_ok ? "EXACT" : "FAIL")
                  << " | " << (all_ok ? "PASS" : "FAIL") << '\n';
        return all_ok;
    }

    int run_memory_mode(const std::filesystem::path& work_dir)
    {
        (void)work_dir;
        std::cout << "========================================\n";
        std::cout << " T1.6 BOOKING PROCESS MEMORY PROFILE\n";
        std::cout << "========================================\n";
        const auto m0 = capture_process_memory();
        std::cout << "  [1. Startup Baseline] RSS=" << bytes_to_mib(m0.current_rss_bytes)
                  << " MiB | PeakRSS=" << bytes_to_mib(m0.peak_rss_bytes)
                  << " MiB | Private=" << bytes_to_mib(m0.private_bytes) << " MiB\n";

        auto profile_stress = [&](const char* stage, std::uint32_t part_scr,
                                  std::uint32_t days, std::uint32_t reqs_n, bool retain_recs)
        {
            const auto gen = greenlight::application::world::generate_world(WorldConfig::stress(), 2026U);
            BookingConfig cfg;
            cfg.retain_booking_records = retain_recs;
            cfg.expected_operation_capacity_hint = reqs_n;
            const auto sched = generate_screening_schedule(
                gen.world, cfg, ScheduleFixtureSpec{part_scr, days, 2026U, false});
            const auto reqs = generate_booking_requests(
                gen.world, sched.screenings, cfg,
                DemandFixtureSpec{reqs_n, 2026U, DemandIntensity::Normal, days > 1U, days, 0U});
            BookingEngine eng(gen.world, cfg);
            eng.reserve_capacity(sched.screenings.size(), reqs.size(), 256U, 32U);
            (void)eng.try_add_screenings(sched.screenings);
            for (const auto& r : reqs) (void)eng.process_request(r);
            const auto m = capture_process_memory();
            std::cout << "  [" << stage << "] shows=" << sched.screenings.size()
                      << " | raw/alloc=" << bytes_to_decimal_mb(eng.state().raw_state_bytes())
                      << "/" << bytes_to_decimal_mb(eng.state().allocated_state_bytes()) << " MB"
                      << " | RSS=" << bytes_to_mib(m.current_rss_bytes) << " MiB"
                      << " | PeakRSS=" << bytes_to_mib(m.peak_rss_bytes) << " MiB"
                      << " | Private=" << bytes_to_mib(m.private_bytes) << " MiB\n";
            return eng.validate_invariants();
        };

        bool ok = true;
        ok = ok && profile_stress("2. Stress 1d Compact (50k scr, 1M req)", 50000U, 1U, 1000000U, false);
        ok = ok && profile_stress("3. Stress 7d Advance Compact (10k scr, 280k shows, 1M req)", 10000U, 7U, 1000000U, false);

        const auto m_compact_after = capture_process_memory();
        const bool compact_budget_ok =
            ok && (m_compact_after.peak_rss_bytes < 128ULL * 1024ULL * 1024ULL);
        std::cout << "  [4. After Compact Destruction] RSS=" << bytes_to_mib(m_compact_after.current_rss_bytes)
                  << " MiB | PeakRSS=" << bytes_to_mib(m_compact_after.peak_rss_bytes)
                  << " MiB | Private=" << bytes_to_mib(m_compact_after.private_bytes) << " MiB\n";
        std::cout << "Compact Operational Budget (< 128 MiB Peak RSS): "
                  << (compact_budget_ok ? "PASS" : "FAIL") << '\n';

        ok = ok && profile_stress("5. Opt-In Audit Retained Records (50k scr, 1M 72B structs)", 50000U, 1U, 1000000U, true);
        const auto m_after = capture_process_memory();
        std::cout << "  [6. After Audit Destruction] RSS=" << bytes_to_mib(m_after.current_rss_bytes)
                  << " MiB | PeakRSS=" << bytes_to_mib(m_after.peak_rss_bytes)
                  << " MiB | Private=" << bytes_to_mib(m_after.private_bytes) << " MiB\n";
        return (ok && compact_budget_ok) ? 0 : 1;
    }

    int run_shortlist_mode()
    {
        std::cout << "========================================\n";
        std::cout << " T1.6 BOOKING SHORTLISTED SESSIONS\n";
        std::cout << "========================================\n";
        bool ok = true;
        ok = ok && run_dataset_A_to_E("MVP-Shortlist", WorldConfig::mvp(), 1000U, 10000U, 3, 11, false);
        ok = ok && run_dataset_A_to_E("Medium-Shortlist", WorldConfig::medium(), 10000U, 100000U, 3, 11, false);
        ok = ok && run_dataset_A_to_E("Stress-Shortlist", WorldConfig::stress(), 50000U, 1000000U, 1, 5, false);
        ok = ok && run_advance_7d_G("Stress-7d-Shortlist", WorldConfig::stress(), 10000U, 1000000U, 1, 5);
        return ok ? 0 : 1;
    }
}

int main(int argc, char* argv[])
{
    std::cout << std::unitbuf;
    std::string mode = "benchmark";
    std::filesystem::path work_dir =
        std::filesystem::temp_directory_path() / "greenlight_booking_bench";

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--mode=", 0) == 0) mode = arg.substr(7);
        else if (arg.rfind("--dir=", 0) == 0) work_dir = arg.substr(6);
    }

    std::error_code ec;
    std::filesystem::create_directories(work_dir, ec);

    if (mode == "shortlist")
    {
        return run_shortlist_mode();
    }
    if (mode == "memory")
    {
        return run_memory_mode(work_dir);
    }

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT BOOKING SUITE (T1.6)\n";
    std::cout << "========================================\n";

    bool ok = true;
    ok = ok && run_dataset_A_to_E("MVP", WorldConfig::mvp(), 1000U, 10000U, 3, 11, true);
    ok = ok && run_dataset_A_to_E("Medium", WorldConfig::medium(), 10000U, 100000U, 3, 11, true);
    ok = ok && run_dataset_A_to_E("Stress", WorldConfig::stress(), 50000U, 1000000U, 1, 5, true);

    ok = ok && run_saturation_F();

    std::cout << "\n--- WORKLOAD G: SEVEN-DAY ADVANCE BOOKING ---\n";
    ok = ok && run_advance_7d_G("MVP-7d", WorldConfig::mvp(), 1000U, 50000U, 3, 11);
    ok = ok && run_advance_7d_G("Stress-7d", WorldConfig::stress(), 10000U, 1000000U, 1, 5);

    ok = ok && run_sqlite_smoke_H(work_dir);

    std::filesystem::remove_all(work_dir, ec);

    const auto mem_final = capture_process_memory();
    std::cout << "\n========================================\n";
    std::cout << "T1.6 BOOKING BENCHMARK SUMMARY\n";
    std::cout << "  Overall Status:   " << (ok ? "PASS" : "FAIL") << '\n';
    std::cout << "  Overall Peak RSS: " << std::fixed << std::setprecision(3)
              << bytes_to_mib(mem_final.peak_rss_bytes) << " MiB\n";
    std::cout << "========================================\n";

    return ok ? 0 : 1;
}
