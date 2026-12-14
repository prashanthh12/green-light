#include "../src/application/dashboard/dashboard_runtime.h"
#include "../src/application/world/world_generator.h"
#include "../src/core/profiling/memory_profiler.h"
#include "../src/domain/world/world_config.h"
#include "../src/persistence/benchmark/sqlite_benchmark_repository.h"
#include "../src/persistence/sqlite/sqlite_configuration.h"
#include "../src/persistence/sqlite/sqlite_connection.h"
#include "../src/persistence/sqlite/sqlite_statement.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace
{
    using namespace greenlight;
    namespace bench = persistence::benchmark;
    namespace sqlite = persistence::sqlite;
    namespace prof = core::profiling;
    namespace dash = application::dashboard;

    double ms_since(
        std::chrono::steady_clock::time_point t0,
        std::chrono::steady_clock::time_point t1
    ) noexcept
    {
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    double median_of(std::vector<double> vals)
    {
        if (vals.empty()) return 0.0;
        std::sort(vals.begin(), vals.end());
        return vals[vals.size() / 2U];
    }

    struct FullPair24
    {
        std::int64_t amount = 0LL;
        std::int64_t id = 0LL;
        std::uint32_t idx = 0U;
    };

    struct CompactPair16
    {
        std::int64_t amount = 0LL;
        std::uint32_t id = 0U;
        std::uint32_t idx = 0U;
    };

    inline bool pair_before(
        std::int64_t a_amt, std::uint32_t a_id,
        std::int64_t b_amt, std::uint32_t b_id,
        bool asc
    ) noexcept
    {
        if (a_amt != b_amt)
        {
            return asc ? (a_amt < b_amt) : (a_amt > b_amt);
        }
        return a_id < b_id;
    }

    std::uint64_t hash_rows(
        const std::vector<bench::FinancialRecord>& recs,
        const std::vector<std::uint32_t>& slice
    ) noexcept
    {
        std::uint64_t h = 14695981039346656037ULL;
        auto mix = [&](std::uint64_t v) noexcept
        {
            h ^= v;
            h *= 1099511628211ULL;
        };
        mix(slice.size());
        for (std::uint32_t idx : slice)
        {
            const auto& r = recs[idx];
            mix(r.id);
            mix(static_cast<std::uint64_t>(r.amount_minor));
        }
        return h;
    }

    // Strategy A: Existing T1.8 24B full std::sort
    std::vector<std::uint32_t> sort_full_24b(
        const std::vector<bench::FinancialRecord>& recs,
        bool asc,
        std::int64_t offset,
        std::int32_t page_size,
        std::vector<std::uint32_t>* out_all = nullptr
    )
    {
        std::vector<FullPair24> pairs;
        pairs.reserve(recs.size());
        for (std::size_t i = 0U; i < recs.size(); ++i)
        {
            pairs.push_back(FullPair24{recs[i].amount_minor, recs[i].id, static_cast<std::uint32_t>(i)});
        }
        std::sort(pairs.begin(), pairs.end(), [asc](const FullPair24& a, const FullPair24& b) noexcept {
            if (a.amount != b.amount) return asc ? (a.amount < b.amount) : (a.amount > b.amount);
            return a.id < b.id;
        });
        const std::size_t start = std::min<std::size_t>(static_cast<std::size_t>(offset), pairs.size());
        const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(page_size), pairs.size() - start);
        std::vector<std::uint32_t> slice;
        slice.reserve(take);
        for (std::size_t i = 0U; i < take; ++i) slice.push_back(pairs[start + i].idx);
        if (out_all)
        {
            out_all->resize(pairs.size());
            for (std::size_t i = 0U; i < pairs.size(); ++i) (*out_all)[i] = pairs[i].idx;
        }
        return slice;
    }

    // Strategy B: Compact 16B std::partial_sort on prefix [0 .. offset+page_size)
    std::vector<std::uint32_t> sort_partial_16b(
        const std::vector<bench::FinancialRecord>& recs,
        bool asc,
        std::int64_t offset,
        std::int32_t page_size
    )
    {
        const std::size_t n = recs.size();
        const std::size_t start = std::min<std::size_t>(static_cast<std::size_t>(offset), n);
        const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(page_size), n - start);
        const std::size_t k = start + take;
        std::vector<CompactPair16> pairs(n);
        for (std::size_t i = 0U; i < n; ++i)
        {
            pairs[i] = CompactPair16{recs[i].amount_minor, recs[i].id, static_cast<std::uint32_t>(i)};
        }
        std::partial_sort(
            pairs.begin(),
            pairs.begin() + static_cast<std::ptrdiff_t>(k),
            pairs.end(),
            [asc](const CompactPair16& a, const CompactPair16& b) noexcept {
                return pair_before(a.amount, a.id, b.amount, b.id, asc);
            });
        std::vector<std::uint32_t> slice;
        slice.reserve(take);
        for (std::size_t i = start; i < k; ++i) slice.push_back(pairs[i].idx);
        return slice;
    }

    // Strategy C1: Bounded K-element L1-cache heap (exact order with <= ~4KB heap, no N-sized buffer!)
    std::vector<std::uint32_t> sort_bounded_heap_16b(
        const std::vector<bench::FinancialRecord>& recs,
        bool asc,
        std::int64_t offset,
        std::int32_t page_size
    )
    {
        const std::size_t n = recs.size();
        const std::size_t start = std::min<std::size_t>(static_cast<std::size_t>(offset), n);
        const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(page_size), n - start);
        const std::size_t k = start + take;
        if (k == 0U) return {};

        auto before = [asc](const CompactPair16& a, const CompactPair16& b) noexcept {
            return pair_before(a.amount, a.id, b.amount, b.id, asc);
        };
        // Max-heap ordered by `before`: heap root (front) is the WORST of top-K elements.
        std::vector<CompactPair16> heap;
        heap.reserve(k + 1U);
        for (std::size_t i = 0U; i < n; ++i)
        {
            const CompactPair16 cur{recs[i].amount_minor, recs[i].id, static_cast<std::uint32_t>(i)};
            if (heap.size() < k)
            {
                heap.push_back(cur);
                if (heap.size() == k)
                {
                    std::make_heap(heap.begin(), heap.end(), before);
                }
            }
            else if (before(cur, heap.front()))
            {
                std::pop_heap(heap.begin(), heap.end(), before);
                heap.back() = cur;
                std::push_heap(heap.begin(), heap.end(), before);
            }
        }
        std::sort(heap.begin(), heap.end(), before);
        std::vector<std::uint32_t> slice;
        slice.reserve(take);
        for (std::size_t i = start; i < k && i < heap.size(); ++i) slice.push_back(heap[i].idx);
        return slice;
    }

    // Strategy C2: O(N) nth_element + partial_sort slice for arbitrary deep offset [start .. start+take)
    std::vector<std::uint32_t> sort_nth_slice_16b(
        const std::vector<bench::FinancialRecord>& recs,
        bool asc,
        std::int64_t offset,
        std::int32_t page_size
    )
    {
        const std::size_t n = recs.size();
        const std::size_t start = std::min<std::size_t>(static_cast<std::size_t>(offset), n);
        const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(page_size), n - start);
        if (take == 0U) return {};

        std::vector<CompactPair16> pairs(n);
        for (std::size_t i = 0U; i < n; ++i)
        {
            pairs[i] = CompactPair16{recs[i].amount_minor, recs[i].id, static_cast<std::uint32_t>(i)};
        }
        auto before = [asc](const CompactPair16& a, const CompactPair16& b) noexcept {
            return pair_before(a.amount, a.id, b.amount, b.id, asc);
        };
        if (start > 0U)
        {
            std::nth_element(
                pairs.begin(),
                pairs.begin() + static_cast<std::ptrdiff_t>(start),
                pairs.end(),
                before);
        }
        std::partial_sort(
            pairs.begin() + static_cast<std::ptrdiff_t>(start),
            pairs.begin() + static_cast<std::ptrdiff_t>(start + take),
            pairs.end(),
            before);
        std::vector<std::uint32_t> slice;
        slice.reserve(take);
        for (std::size_t i = start; i < start + take; ++i) slice.push_back(pairs[i].idx);
        return slice;
    }

    std::uint64_t run_sqlite_order_query(
        sqlite::SqliteConnection& conn,
        bool asc,
        std::int64_t offset,
        std::int32_t page_size,
        std::vector<double>& samples,
        int reps,
        std::uint64_t& out_count
    )
    {
        const std::string sql = std::string(
            "SELECT id, amount_minor FROM financial_record ORDER BY amount_minor ") +
            (asc ? "ASC" : "DESC") + ", id ASC LIMIT ?1 OFFSET ?2;";
        std::uint64_t hash = 0ULL;
        samples.clear();
        for (int r = 0; r < reps; ++r)
        {
            const auto t0 = std::chrono::steady_clock::now();
            auto stmt = conn.prepare(sql.c_str());
            stmt.bind_int64(1, page_size);
            stmt.bind_int64(2, offset);
            std::uint64_t h = 14695981039346656037ULL;
            std::uint64_t cnt = 0ULL;
            std::vector<std::pair<std::uint32_t, std::int64_t>> rows;
            while (true)
            {
                bool has_row = false;
                bool done = false;
                if (!stmt.step(has_row, done) || done) break;
                if (has_row)
                {
                    rows.push_back({static_cast<std::uint32_t>(stmt.column_int64(0)), stmt.column_int64(1)});
                }
            }
            const auto t1 = std::chrono::steady_clock::now();
            samples.push_back(ms_since(t0, t1));
            h ^= rows.size();
            h *= 1099511628211ULL;
            for (const auto& p : rows)
            {
                h ^= p.first;
                h *= 1099511628211ULL;
                h ^= static_cast<std::uint64_t>(p.second);
                h *= 1099511628211ULL;
            }
            hash = h;
            out_count = cnt + rows.size();
        }
        return hash;
    }
}

int main()
{
    std::cout << "===========================================================\n";
    std::cout << " THE GREENLIGHT - T1.9 FINANCIAL SORT & INDEX BENCHMARK\n";
    std::cout << " sizeof(FinancialRecord)=" << sizeof(bench::FinancialRecord)
              << " B | sizeof(SortPair24)=" << sizeof(FullPair24)
              << " B | sizeof(CompactPair16)=" << sizeof(CompactPair16) << " B\n";
    std::cout << "===========================================================\n";

    auto m_start = prof::capture_process_memory();
    std::cout << "[MEM_STARTUP] rss_mib=" << prof::bytes_to_mib(m_start.current_rss_bytes) << "\n";

    auto cfg = domain::world::WorldConfig::stress();
    auto wres = application::world::generate_world(cfg, 2026U);
    if (!wres.ok)
    {
        std::cerr << "World gen failed\n";
        return 1;
    }
    const auto fin_recs = bench::generate_financial_records(wres.world, 1000000U, 2026U);
    auto m_fix = prof::capture_process_memory();
    std::cout << "[FIXTURE] recs=" << fin_recs.size()
              << " raw_mb=" << (static_cast<double>(fin_recs.size() * sizeof(bench::FinancialRecord)) / 1e6)
              << " rss_mib=" << prof::bytes_to_mib(m_fix.current_rss_bytes) << "\n";

    std::vector<std::uint32_t> cached_desc;
    std::uint64_t ref_desc_0 = 0ULL;

    // Warm full sort once to verify reference cache + peak
    const double full_warm_ms = [&]() {
        std::vector<double> ts;
        for (int r = 0; r < 3; ++r)
        {
            const auto t0 = std::chrono::steady_clock::now();
            auto sl = sort_full_24b(fin_recs, false, 0, 50, (r == 2) ? &cached_desc : nullptr);
            ts.push_back(ms_since(t0, std::chrono::steady_clock::now()));
            ref_desc_0 = hash_rows(fin_recs, sl);
        }
        return median_of(ts);
    }();
    auto m_full = prof::capture_process_memory();
    std::cout << "[STRAT_A_FULL24_COLD] med_ms=" << full_warm_ms
              << " peak_rss_mib=" << prof::bytes_to_mib(m_full.peak_rss_bytes) << "\n";

    // Compare A..D across top 25, 50, 100, 250 + deep 500,000 + deep tail 999,750
    struct SliceCase { const char* label; bool asc; std::int64_t off; std::int32_t psz; };
    const SliceCase cases[] = {
        {"DESC_Top25", false, 0, 25},
        {"DESC_Top50", false, 0, 50},
        {"DESC_Top100", false, 0, 100},
        {"DESC_Top250", false, 0, 250},
        {"ASC_Top50", true, 0, 50},
        {"DESC_Mid500k_p50", false, 500000, 50},
        {"DESC_Tail999750_p250", false, 999750, 250},
    };

    for (const auto& c : cases)
    {
        std::vector<double> t_a, t_b, t_c_heap, t_c_nth, t_d;
        std::uint64_t h_a = 0, h_b = 0, h_heap = 0, h_nth = 0, h_d = 0;

        for (int r = 0; r < 3; ++r)
        {
            auto t0 = std::chrono::steady_clock::now();
            auto s_a = sort_full_24b(fin_recs, c.asc, c.off, c.psz);
            t_a.push_back(ms_since(t0, std::chrono::steady_clock::now()));
            h_a = hash_rows(fin_recs, s_a);

            if (c.off + c.psz <= 1024)
            {
                t0 = std::chrono::steady_clock::now();
                auto s_b = sort_partial_16b(fin_recs, c.asc, c.off, c.psz);
                t_b.push_back(ms_since(t0, std::chrono::steady_clock::now()));
                h_b = hash_rows(fin_recs, s_b);

                t0 = std::chrono::steady_clock::now();
                auto s_h = sort_bounded_heap_16b(fin_recs, c.asc, c.off, c.psz);
                t_c_heap.push_back(ms_since(t0, std::chrono::steady_clock::now()));
                h_heap = hash_rows(fin_recs, s_h);
            }

            t0 = std::chrono::steady_clock::now();
            auto s_nth = sort_nth_slice_16b(fin_recs, c.asc, c.off, c.psz);
            t_c_nth.push_back(ms_since(t0, std::chrono::steady_clock::now()));
            h_nth = hash_rows(fin_recs, s_nth);

            if (!c.asc)
            {
                t0 = std::chrono::steady_clock::now();
                std::vector<std::uint32_t> s_d(
                    cached_desc.begin() + static_cast<std::ptrdiff_t>(c.off),
                    cached_desc.begin() + static_cast<std::ptrdiff_t>(c.off + c.psz));
                t_d.push_back(ms_since(t0, std::chrono::steady_clock::now()));
                h_d = hash_rows(fin_recs, s_d);
            }
        }
        bool parity = (h_a == h_nth) &&
                      (c.off + c.psz > 1024 || (h_b == h_a && h_heap == h_a)) &&
                      (c.asc || h_d == h_a);
        std::cout << "[SORT_CASE] " << c.label
                  << " A_full24=" << median_of(t_a) << "ms"
                  << " | B_partial16=" << (t_b.empty() ? -1.0 : median_of(t_b)) << "ms"
                  << " | C1_heap16=" << (t_c_heap.empty() ? -1.0 : median_of(t_c_heap)) << "ms"
                  << " | C2_nth16=" << median_of(t_c_nth) << "ms"
                  << " | D_cache=" << (t_d.empty() ? -1.0 : median_of(t_d)) << "ms"
                  << " | parity=" << (parity ? "PASS" : "FAIL") << "\n";
        if (!parity) return 2;
    }

    // Strategy E (C4-Covering-9) vs Strategy F (Candidate idx_fin_amount_id) in isolated temp DBs
#ifdef __ANDROID__
    const auto dir = std::filesystem::current_path() / "t19_sort_sql";
#else
    const auto dir = std::filesystem::temp_directory_path() / "greenlight_t19_sort_sql";
#endif
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::string db_e = (dir / "fin_c4_only.db").string();
    const std::string db_f = (dir / "fin_c4_plus_amt.db").string();

    auto build_db = [&](const std::string& path, bool add_amt_idx, double& out_insert_ms, double& out_idx_ms, std::uint64_t& out_bytes) {
        sqlite::SqliteConnection c;
        c.open(path, true);
        sqlite::apply_sqlite_configuration(c, sqlite::SqliteDatabaseConfig::wal_full(5000, 1000), nullptr, nullptr);
        bench::create_benchmark_schema(c, nullptr);
        bench::insert_world_entities(c, wres.world, nullptr);
        const auto ti0 = std::chrono::steady_clock::now();
        bench::insert_financial_records(c, fin_recs, nullptr);
        out_insert_ms = ms_since(ti0, std::chrono::steady_clock::now());
        const auto tx0 = std::chrono::steady_clock::now();
        bench::create_benchmark_indexes(c, nullptr);
        if (add_amt_idx)
        {
            (void)c.execute("CREATE INDEX idx_fin_amount_id ON financial_record(amount_minor DESC, id ASC);");
        }
        out_idx_ms = ms_since(tx0, std::chrono::steady_clock::now());
        c.close();
        out_bytes = std::filesystem::file_size(path, ec);
    };

    double ins_e = 0, idx_e = 0, ins_f = 0, idx_f = 0;
    std::uint64_t sz_e = 0, sz_f = 0;
    build_db(db_e, false, ins_e, idx_e, sz_e);
    build_db(db_f, true, ins_f, idx_f, sz_f);

    // Also measure pre-indexed insertion cost difference on 100k batch
    auto measure_preindexed_insert = [&](const std::string& p, bool add_amt) {
        std::filesystem::remove(p, ec);
        sqlite::SqliteConnection c;
        c.open(p, true);
        sqlite::apply_sqlite_configuration(c, sqlite::SqliteDatabaseConfig::wal_full(5000, 1000), nullptr, nullptr);
        bench::create_benchmark_schema(c, nullptr);
        bench::insert_world_entities(c, wres.world, nullptr);
        bench::create_benchmark_indexes(c, nullptr);
        if (add_amt) (void)c.execute("CREATE INDEX idx_fin_amount_id ON financial_record(amount_minor DESC, id ASC);");
        std::vector<bench::FinancialRecord> sub(fin_recs.begin(), fin_recs.begin() + 100000);
        const auto t0 = std::chrono::steady_clock::now();
        bench::insert_financial_records(c, sub, nullptr);
        const double dt = ms_since(t0, std::chrono::steady_clock::now());
        c.close();
        return dt;
    };
    const double pre_ins_e = measure_preindexed_insert((dir / "pre_e.db").string(), false);
    const double pre_ins_f = measure_preindexed_insert((dir / "pre_f.db").string(), true);

    std::cout << "[SQLITE_STORAGE] C4_bytes=" << sz_e << " (" << (sz_e / 1e6) << " MB, build=" << idx_e
              << "ms, pre_ins_100k=" << pre_ins_e << "ms) | C4+amt_bytes=" << sz_f
              << " (" << (sz_f / 1e6) << " MB, build=" << idx_f
              << "ms, pre_ins_100k=" << pre_ins_f << "ms, delta_mb="
              << (static_cast<double>(sz_f - sz_e) / 1e6) << ")\n";

    sqlite::SqliteConnection ce, cf;
    ce.open(db_e, false);
    cf.open(db_f, false);
    for (const auto& c : cases)
    {
        std::vector<double> se, sf;
        std::uint64_t cnt_e = 0, cnt_f = 0;
        const std::uint64_t he = run_sqlite_order_query(ce, c.asc, c.off, c.psz, se, 3, cnt_e);
        const std::uint64_t hf = run_sqlite_order_query(cf, c.asc, c.off, c.psz, sf, 3, cnt_f);
        auto nat_ref = sort_nth_slice_16b(fin_recs, c.asc, c.off, c.psz);
        const std::uint64_t hn = hash_rows(fin_recs, nat_ref);
        if (he != hn || hf != hn)
        {
            std::cerr << "SQLite hash mismatch on " << c.label << "!\n";
            return 3;
        }
        std::cout << "[SQLITE_CASE] " << c.label
                  << " E_c4_ms=" << median_of(se) << " | F_amt_idx_ms=" << median_of(sf)
                  << " | parity=PASS\n";
    }
    ce.close();
    cf.close();

    // Strategy G: End-to-end DashboardRuntime Async Table Query timing
    {
        dash::DashboardRuntime rt;
        rt.set_benchmark_db_directory(dir / "rt_db");
        application::dashboard::CommandRequest cw;
        cw.type = dash::CommandType::CreateWorld;
        cw.world_preset = dash::WorldPreset::Stress;
        cw.seed = 2026U;
        auto sc = rt.submit_command(cw);
        while (true)
        {
            auto b = rt.poll_completed_jobs(16U);
            bool done = false;
            for (const auto& r : b) if (r.job_id == sc.job_id) done = true;
            if (done) break;
        }
        dash::CommandRequest pop;
        pop.type = dash::CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 1000000U;
        pop.sqlite_indexed = true;
        pop.sqlite_wal_mode = true;
        auto sp = rt.submit_command(pop);
        while (true)
        {
            auto b = rt.poll_completed_jobs(16U);
            bool done = false;
            for (const auto& r : b) if (r.job_id == sp.job_id) done = true;
            if (done) break;
        }
        dash::CommandRequest aq;
        aq.type = dash::CommandType::AsyncTableQuery;
        aq.query_spec.table_kind = dash::EntityTableKind::FinancialRecords;
        aq.query_spec.sort_col = dash::SortColumn::PrimaryMetric;
        aq.query_spec.sort_ascending = false;
        aq.query_spec.offset = 0;
        aq.query_spec.page_size = 50;
        aq.query_spec.prefer_sqlite_path = false;
        auto sa = rt.submit_command(aq);
        while (true)
        {
            auto b = rt.poll_completed_jobs(16U);
            bool done = false;
            for (const auto& r : b)
            {
                if (r.job_id == sa.job_id)
                {
                    std::cout << "[STRAT_G_ASYNC_NATIVE] queue_wait_ms=" << r.queue_wait_ms
                              << " backend_ms=" << r.table_page.backend_query_ms
                              << " tot_ms=" << r.total_ms << " ok=" << (r.status == dash::JobStatus::Succeeded) << "\n";
                    done = true;
                }
            }
            if (done) break;
        }
        rt.shutdown();
    }

    std::filesystem::remove_all(dir, ec);
    return 0;
}
