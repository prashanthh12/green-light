#include "../../src/application/dashboard/dashboard_runtime.h"
#include "../../src/core/profiling/memory_profiler.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace greenlight::application::dashboard;

    struct TestRunner
    {
        int passed = 0;
        int failed = 0;

        void record(const char* id, const char* name, bool ok, const std::string& detail = "")
        {
            if (ok)
            {
                ++passed;
                std::cout << "[PASS] " << id << " - " << name << '\n';
            }
            else
            {
                ++failed;
                std::cout << "[FAIL] " << id << " - " << name;
                if (!detail.empty()) std::cout << " (" << detail << ")";
                std::cout << '\n';
            }
        }
    };

    bool wait_for_job(
        DashboardRuntime& rt,
        std::uint64_t job_id,
        JobResult& out_res,
        int timeout_ms = 20000
    )
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline)
        {
            const auto batch = rt.poll_completed_jobs(32U);
            for (const auto& r : batch)
            {
                if (r.job_id == job_id)
                {
                    out_res = r;
                    return true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    }

    bool wait_for_many_jobs(
        DashboardRuntime& rt,
        const std::vector<std::uint64_t>& job_ids,
        std::vector<JobResult>& out_results,
        int timeout_ms = 30000
    )
    {
        out_results.clear();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (out_results.size() < job_ids.size() && std::chrono::steady_clock::now() < deadline)
        {
            const auto batch = rt.poll_completed_jobs(64U);
            for (const auto& r : batch)
            {
                for (const auto target_id : job_ids)
                {
                    if (r.job_id == target_id)
                    {
                        out_results.push_back(r);
                        break;
                    }
                }
            }
            if (out_results.size() < job_ids.size())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        return out_results.size() == job_ids.size();
    }

    CommandRequest make_world_cmd(WorldPreset preset, std::uint64_t cmd_id = 0ULL)
    {
        CommandRequest req;
        req.type = CommandType::CreateWorld;
        req.world_preset = preset;
        req.seed = 2026U;
        req.client_command_id = cmd_id;
        return req;
    }
}

int main(int argc, char* argv[])
{
    std::filesystem::path work_dir =
        std::filesystem::temp_directory_path() / "greenlight_integration_tests";
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--dir=", 0) == 0)
        {
            work_dir = arg.substr(6);
        }
    }
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - INTEGRATION TESTS (T1.8)\n";
    std::cout << "==========================================\n";

    TestRunner tr;

    // IT-001: Native world creation & T1.2 fingerprint parity
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);

        auto s_mvp = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult r_mvp;
        bool ok = s_mvp.accepted && wait_for_job(rt, s_mvp.job_id, r_mvp) &&
                  r_mvp.status == JobStatus::Succeeded &&
                  r_mvp.summary.studio_count == 25U &&
                  r_mvp.summary.screen_count == 1000U &&
                  r_mvp.output_fingerprint == 0x2772ee9e8f64428cULL;

        auto s_med = rt.submit_command(make_world_cmd(WorldPreset::Medium));
        JobResult r_med;
        ok = ok && s_med.accepted && wait_for_job(rt, s_med.job_id, r_med) &&
             r_med.status == JobStatus::Succeeded &&
             r_med.summary.movie_count == 5000U &&
             r_med.output_fingerprint == 0x49cc92420a475b31ULL;

        auto s_str = rt.submit_command(make_world_cmd(WorldPreset::Stress));
        JobResult r_str;
        ok = ok && s_str.accepted && wait_for_job(rt, s_str.job_id, r_str) &&
             r_str.status == JobStatus::Succeeded &&
             r_str.summary.screen_count == 200000U &&
             r_str.output_fingerprint == 0xb58d88a35fd11af4ULL;

        tr.record("IT-001", "Native world creation and T1.2 fingerprint parity", ok);
    }

    // IT-002 & IT-003: Paginated retrieval across entities & invalid bounds
    {
        DashboardRuntime rt;
        auto sub = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jr;
        bool ok = sub.accepted && wait_for_job(rt, sub.job_id, jr);

        const std::vector<EntityTableKind> tables = {
            EntityTableKind::Studios, EntityTableKind::Movies, EntityTableKind::Actors,
            EntityTableKind::Directors, EntityTableKind::CinemaScreens, EntityTableKind::Markets
        };
        for (const auto tbl : tables)
        {
            TableQuerySpec q;
            q.table_kind = tbl;
            q.offset = 0;
            q.page_size = 25;
            const auto p = rt.query_table_page(q);
            ok = ok && p.ok && p.row_count > 0 && p.row_count <= 25;
        }
        TableQuerySpec empty_tail;
        empty_tail.table_kind = EntityTableKind::Studios;
        empty_tail.offset = 99999;
        empty_tail.page_size = 50;
        const auto p_empty = rt.query_table_page(empty_tail);
        ok = ok && p_empty.ok && p_empty.row_count == 0 && p_empty.total_matching == 25ULL;
        tr.record("IT-002", "Paginated entity retrieval across all world tables", ok);

        TableQuerySpec bad1; bad1.page_size = 0;
        TableQuerySpec bad2; bad2.page_size = 999;
        TableQuerySpec bad3; bad3.offset = -10;
        DashboardRuntime empty_rt;
        const auto no_world = empty_rt.query_table_page(TableQuerySpec{});
        const bool bad_ok = !rt.query_table_page(bad1).ok &&
                            !rt.query_table_page(bad2).ok &&
                            !rt.query_table_page(bad3).ok &&
                            !no_world.ok;
        tr.record("IT-003", "Invalid pagination parameters and empty runtime rejected", bad_ok);
    }

    // IT-004 & IT-005: Deterministic sorting, tie-breaking, and text/numeric filters
    {
        DashboardRuntime rt;
        auto sub = rt.submit_command(make_world_cmd(WorldPreset::Medium));
        JobResult jr;
        bool ok = sub.accepted && wait_for_job(rt, sub.job_id, jr);

        TableQuerySpec qdesc;
        qdesc.table_kind = EntityTableKind::Actors;
        qdesc.sort_col = SortColumn::PrimaryMetric; // popularity
        qdesc.sort_ascending = false;
        qdesc.offset = 0;
        qdesc.page_size = 100;
        const auto p_desc = rt.query_table_page(qdesc);
        ok = ok && p_desc.ok && p_desc.row_count == 100;
        for (int i = 1; i < p_desc.row_count; ++i)
        {
            if (p_desc.col_a[i - 1] < p_desc.col_a[i]) ok = false;
            if (p_desc.col_a[i - 1] == p_desc.col_a[i] && p_desc.col_ids[i - 1] >= p_desc.col_ids[i])
            {
                ok = false; // Ascending ID tie-breaker violated
            }
        }
        tr.record("IT-004", "Stable deterministic sorting with ascending ID tie-breakers", ok);

        TableQuerySpec qfilt;
        qfilt.table_kind = EntityTableKind::CinemaScreens;
        qfilt.filter_min_value = 300;
        qfilt.filter_parent_id = 3;
        qfilt.filter_text = "Screen";
        qfilt.page_size = 100;
        const auto pf = rt.query_table_page(qfilt);
        bool f_ok = pf.ok && pf.total_matching > 0ULL && pf.row_count > 0;
        for (int i = 0; i < pf.row_count; ++i)
        {
            if (pf.col_a[i] < 300 || pf.col_b[i] != 3) f_ok = false;
        }
        tr.record("IT-005", "Text, numeric min, and parent ID filtering accuracy", f_ok);
    }

    // IT-006: Native vs SQLite query parity
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        auto sub_w = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sub_w.accepted && wait_for_job(rt, sub_w.job_id, jw);

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 10000U;
        pop.sqlite_indexed = true;
        pop.sqlite_wal_mode = true;
        auto sub_p = rt.submit_command(pop);
        JobResult jp;
        ok = ok && sub_p.accepted && wait_for_job(rt, sub_p.job_id, jp) &&
             jp.status == JobStatus::Succeeded && jp.summary.has_sqlite;

        for (const auto tbl : {EntityTableKind::Movies, EntityTableKind::CinemaScreens, EntityTableKind::FinancialRecords})
        {
            TableQuerySpec sp;
            sp.table_kind = tbl;
            sp.sort_col = SortColumn::PrimaryMetric;
            sp.sort_ascending = false;
            sp.filter_parent_id = 2;
            sp.offset = 5;
            sp.page_size = 25;
            const auto rep = rt.verify_native_sqlite_parity(sp);
            ok = ok && rep.ok && rep.exact_match;
        }
        tr.record("IT-006", "Native snapshot vs SQLite indexed query result parity", ok);
    }

    // IT-007 & IT-011: Dataset replacement & stale generation/query rejection
    {
        DashboardRuntime rt;
        auto s1 = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult j1;
        bool ok = s1.accepted && wait_for_job(rt, s1.job_id, j1);
        const std::uint64_t old_gen = j1.summary.dataset_generation;

        auto s2 = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult j2;
        ok = ok && s2.accepted && wait_for_job(rt, s2.job_id, j2);
        const std::uint64_t new_gen = j2.summary.dataset_generation;
        ok = ok && (new_gen > old_gen);

        TableQuerySpec stale_q;
        stale_q.expected_generation = old_gen;
        const auto qr = rt.query_table_page(stale_q);
        ok = ok && !qr.ok && qr.is_stale;

        CommandRequest async_stale;
        async_stale.type = CommandType::AdvanceSimulation;
        async_stale.sim_days = 10;
        async_stale.expected_generation = old_gen;
        auto sa = rt.submit_command(async_stale);
        JobResult ja;
        ok = ok && sa.accepted && wait_for_job(rt, sa.job_id, ja) &&
             ja.status == JobStatus::RejectedStale;
        tr.record("IT-007", "Dataset replacement and stale generation rejection", ok);

        CommandRequest aq;
        aq.type = CommandType::AsyncTableQuery;
        aq.query_spec.table_kind = EntityTableKind::Studios;
        aq.query_spec.expected_generation = new_gen;
        aq.query_spec.query_token = 777ULL;
        auto saq = rt.submit_command(aq);
        JobResult jaq;
        const bool aq_ok = saq.accepted && wait_for_job(rt, saq.job_id, jaq) &&
                           jaq.status == JobStatus::Succeeded && jaq.has_table_page &&
                           jaq.query_token == 777ULL && jaq.table_page.row_count == 25;
        tr.record("IT-008", "Asynchronous query delivery with token and generation matching", aq_ok);
    }

    // IT-009 & IT-010: Bounded command queue backpressure & duplicate command ID
    {
        DashboardRuntime rt(2U, 8U); // tight queue limit
        // Keep worker busy first
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::Medium, 1001ULL));
        CommandRequest sim;
        sim.type = CommandType::AdvanceSimulation;
        sim.sim_days = 3650;
        sim.client_command_id = 1002ULL;
        auto s_busy = rt.submit_command(sim);
        sim.client_command_id = 1003ULL;
        auto s_q1 = rt.submit_command(sim);
        sim.client_command_id = 1004ULL;
        auto s_q2 = rt.submit_command(sim); // may overflow queue (capacity 2)
        // Saturate until QueueFull happens cleanly
        bool saw_full = (!s_q2.accepted && s_q2.reject_reason == RejectReason::QueueFull);
        for (int k = 0; k < 8 && !saw_full; ++k)
        {
            sim.client_command_id = 2000ULL + static_cast<std::uint64_t>(k);
            const auto sk = rt.submit_command(sim);
            if (!sk.accepted && sk.reject_reason == RejectReason::QueueFull)
            {
                saw_full = true;
            }
        }
        tr.record("IT-009", "Bounded pending command queue backpressure enforcement", saw_full);

        // Wait or drain first, then check duplicate command ID rejection
        rt.cancel_all_jobs();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        (void)rt.poll_completed_jobs(32U);
        auto dup_try = rt.submit_command(make_world_cmd(WorldPreset::MVP, 1001ULL));
        const bool dup_ok = !dup_try.accepted && dup_try.reject_reason == RejectReason::DuplicateCommand;
        tr.record("IT-010", "Duplicate client_command_id rejected without re-execution", dup_ok);
        (void)sw;
        (void)s_busy;
        (void)s_q1;
    }

    // IT-011: Mid-run cancellation consistency
    {
        DashboardRuntime rt;
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::Stress));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw);

        CommandRequest sim;
        sim.type = CommandType::AdvanceSimulation;
        sim.sim_days = 36500ULL;
        sim.sustained_mode = true;
        auto ss = rt.submit_command(sim);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        const bool cancelled_req = rt.cancel_job(ss.job_id);
        JobResult js;
        ok = ok && cancelled_req && wait_for_job(rt, ss.job_id, js) &&
             js.status == JobStatus::Cancelled;
        // Post-cancel summary stays valid & can execute subsequent normal command cleanly
        CommandRequest next_sim;
        next_sim.type = CommandType::AdvanceSimulation;
        next_sim.sim_days = 1ULL;
        auto sn = rt.submit_command(next_sim);
        JobResult jn;
        ok = ok && sn.accepted && wait_for_job(rt, sn.job_id, jn) && jn.status == JobStatus::Succeeded;
        tr.record("IT-011", "Mid-execution job cancellation preserves valid runtime state", ok);
    }

    // IT-012 & IT-013: Simulation v2, Booking & Box Office fingerprint parity
    {
        DashboardRuntime rt;
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw);

        CommandRequest sim;
        sim.type = CommandType::AdvanceSimulation;
        sim.sim_days = 30ULL;
        auto ssim = rt.submit_command(sim);
        JobResult jsim;
        ok = ok && ssim.accepted && wait_for_job(rt, ssim.job_id, jsim) &&
             jsim.status == JobStatus::Succeeded &&
             jsim.output_fingerprint == 0x99c007b7d117a2c8ULL;
        tr.record("IT-012", "Simulation v2 deterministic fingerprint parity (MVP 30d)", ok);

        CommandRequest bk;
        bk.type = CommandType::RunBookingWorkload;
        bk.booking_requests = 10000U;
        bk.horizon_days = 1U;
        auto sbk = rt.submit_command(bk);
        JobResult jbk;
        bool bo_ok = sbk.accepted && wait_for_job(rt, sbk.job_id, jbk) &&
                     jbk.status == JobStatus::Succeeded &&
                     jbk.summary.accepted_bookings == 10000ULL;

        CommandRequest bo;
        bo.type = CommandType::RunBoxOfficeSettlement;
        bo.horizon_days = 1U;
        auto sbo = rt.submit_command(bo);
        JobResult jbo;
        bo_ok = bo_ok && sbo.accepted && wait_for_job(rt, sbo.job_id, jbo) &&
                jbo.status == JobStatus::Succeeded &&
                jbo.output_fingerprint == 0xdf3016d4f09b4808ULL &&
                jbo.summary.recognized_box_office_gross_minor == 107598413LL &&
                rt.verify_reference_fingerprints().box_office_match;
        tr.record("IT-013", "Booking and Box Office fingerprint & aggregate parity", bo_ok);
    }

    // IT-014: SQLite error handling on invalid path + isolated failure recovery
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw);

        // Point db_dir to an existing regular file so directory creation/open fails
        const auto bad_file = work_dir / "not_a_dir.tmp";
        {
            std::FILE* f = std::fopen(bad_file.string().c_str(), "wb");
            if (f) { std::fputs("x", f); std::fclose(f); }
        }
        rt.set_benchmark_db_directory(bad_file);

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 1000U;
        auto sp = rt.submit_command(pop);
        JobResult jp;
        ok = ok && sp.accepted && wait_for_job(rt, sp.job_id, jp) &&
             jp.status == JobStatus::Failed && !jp.error.empty() &&
             rt.get_summary_snapshot().has_world;
        tr.record("IT-014", "Database error handling isolates failure without state corruption", ok);
    }

    // IT-015: Concurrent SQLite reader queries during WAL background writes
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw);

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 10000U;
        pop.sqlite_indexed = true;
        pop.sqlite_wal_mode = true;
        auto sp = rt.submit_command(pop);
        JobResult jp;
        ok = ok && sp.accepted && wait_for_job(rt, sp.job_id, jp) && jp.status == JobStatus::Succeeded;

        CommandRequest burst;
        burst.type = CommandType::RunConcurrentWriteBurst;
        burst.concurrent_batches = 10U;
        burst.concurrent_batch_size = 200U;
        burst.concurrent_sleep_ms = 5U;
        auto sb = rt.submit_command(burst);

        std::uint64_t prev_total = 0ULL;
        int reader_probes = 0;
        bool reader_ok = true;
        for (int k = 0; k < 15; ++k)
        {
            TableQuerySpec rq;
            rq.table_kind = EntityTableKind::FinancialRecords;
            rq.prefer_sqlite_path = true;
            rq.page_size = 25;
            const auto res = rt.query_table_page(rq);
            if (!res.ok || res.total_matching < prev_total)
            {
                reader_ok = false;
            }
            prev_total = res.total_matching;
            ++reader_probes;
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        JobResult jb;
        ok = ok && sb.accepted && wait_for_job(rt, sb.job_id, jb) &&
             jb.status == JobStatus::Succeeded && reader_ok && reader_probes == 15 &&
             jb.summary.sqlite_financial_rows == 12000ULL;
        tr.record("IT-015", "Concurrent WAL readers succeed safely during background writes", ok);
    }

    // IT-016 & IT-017: Shutdown during pending work + Pause/Resume + Repeated destroy cycles
    {
        {
            DashboardRuntime rt;
            (void)rt.submit_command(make_world_cmd(WorldPreset::Medium));
            CommandRequest sim;
            sim.type = CommandType::AdvanceSimulation;
            sim.sim_days = 3650ULL;
            sim.sustained_mode = true;
            (void)rt.submit_command(sim);
            (void)rt.submit_command(sim);
            rt.shutdown();
            const auto post = rt.submit_command(make_world_cmd(WorldPreset::MVP));
            tr.record("IT-016", "Safe worker shutdown during queued and running work",
                      !post.accepted && post.reject_reason == RejectReason::ShuttingDown);
        }

        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        bool cyc_ok = true;
        for (int c = 0; c < 6; ++c)
        {
            auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
            JobResult jw;
            cyc_ok = cyc_ok && sw.accepted && wait_for_job(rt, sw.job_id, jw) &&
                     jw.status == JobStatus::Succeeded;
            rt.on_app_paused();
            CommandRequest pending_sim;
            pending_sim.type = CommandType::AdvanceSimulation;
            pending_sim.sim_days = 10ULL;
            auto sp = rt.submit_command(pending_sim);
            rt.on_app_resumed();
            JobResult jp;
            cyc_ok = cyc_ok && sp.accepted && wait_for_job(rt, sp.job_id, jp);

            CommandRequest d;
            d.type = CommandType::DestroyWorld;
            auto sd = rt.submit_command(d);
            JobResult jd;
            cyc_ok = cyc_ok && sd.accepted && wait_for_job(rt, sd.job_id, jd) &&
                     !jd.summary.has_world;
        }
        tr.record("IT-017", "Pause/resume lifecycle and repeated world create/destroy cleanup", cyc_ok);
    }

    // IT-018: Completed queue overflow observability + 512-entry command dedup wrap-around
    {
        DashboardRuntime rt(32U, 4U);
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw) && jw.status == JobStatus::Succeeded;

        // Submit 8 async queries and wait until worker completes them without polling
        std::vector<std::uint64_t> qjobs;
        for (int i = 0; i < 8; ++i)
        {
            CommandRequest q;
            q.type = CommandType::AsyncTableQuery;
            q.query_spec.table_kind = EntityTableKind::Studios;
            q.query_spec.page_size = 5;
            q.query_spec.query_token = static_cast<std::uint64_t>(i + 1);
            auto sq = rt.submit_command(q);
            ok = ok && sq.accepted;
            qjobs.push_back(sq.job_id);
        }
        for (int w = 0; w < 200; ++w)
        {
            const auto st = rt.get_queue_stats();
            if (!st.worker_busy && st.dropped_completed_count >= 4ULL)
            {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const auto st_ov = rt.get_queue_stats();
        const auto drained = rt.poll_completed_jobs(16U);
        ok = ok && st_ov.dropped_completed_count == 4ULL &&
             st_ov.last_dropped_job_id == qjobs[3] &&
             drained.size() == 4U &&
             st_ov.command_dedup_is_bounded_window &&
             st_ov.command_dedup_capacity == 512U;

        // Verify 512-entry bounded FIFO dedup window wraps cleanly
        for (std::uint64_t cid = 1ULL; cid <= 512ULL; ++cid)
        {
            CommandRequest q;
            q.type = CommandType::AsyncTableQuery;
            q.client_command_id = cid;
            q.query_spec.table_kind = EntityTableKind::Markets;
            q.query_spec.page_size = 5;
            const auto sq = rt.submit_command(q);
            ok = ok && sq.accepted;
            if ((cid % 12U) == 0ULL)
            {
                JobResult tmp;
                ok = ok && wait_for_job(rt, sq.job_id, tmp);
                (void)rt.poll_completed_jobs(32U);
            }
        }
        while (rt.get_queue_stats().worker_busy)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            (void)rt.poll_completed_jobs(32U);
        }
        // cid=1 still in 512-entry window -> rejected before 513th pushes it out
        CommandRequest dup1;
        dup1.type = CommandType::AsyncTableQuery;
        dup1.client_command_id = 1ULL;
        dup1.query_spec.table_kind = EntityTableKind::Markets;
        dup1.query_spec.page_size = 5;
        const auto rdup = rt.submit_command(dup1);
        ok = ok && !rdup.accepted && rdup.reject_reason == RejectReason::DuplicateCommand;

        CommandRequest push513 = dup1;
        push513.client_command_id = 513ULL;
        ok = ok && rt.submit_command(push513).accepted;
        // Now cid=1 has wrapped out of the 512-entry window -> accepted again
        ok = ok && rt.submit_command(dup1).accepted;
        tr.record("IT-018", "Completed-queue overflow tracking and 512-entry dedup FIFO rollover", ok);
    }

    // IT-019: State revision tracking, sort cache invalidation, and static SQLite revision guard
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw);
        const std::uint64_t rev_init = jw.summary.state_revision;

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 1000U;
        pop.sqlite_indexed = true;
        pop.sqlite_wal_mode = true;
        auto sp = rt.submit_command(pop);
        JobResult jp;
        ok = ok && sp.accepted && wait_for_job(rt, sp.job_id, jp) &&
             jp.summary.sqlite_is_static_benchmark_fixture &&
             jp.summary.sqlite_snapshot_sim_day == 0ULL;

        // Warm native sort cache on Studios Cash DESC before advancing simulation
        TableQuerySpec st_q;
        st_q.table_kind = EntityTableKind::Studios;
        st_q.sort_col = SortColumn::PrimaryMetric;
        st_q.sort_ascending = false;
        st_q.page_size = 10;
        const auto st_before = rt.query_table_page(st_q);
        ok = ok && st_before.ok && !st_before.is_static_benchmark_fixture;

        // Verify parity succeeds at sim_day == 0 (same revision baseline)
        const auto par0 = rt.verify_native_sqlite_parity(st_q);
        ok = ok && par0.ok && par0.exact_match;

        // Advance simulation -> increments state_revision & modifies studio cash in memory
        CommandRequest sim;
        sim.type = CommandType::AdvanceSimulation;
        sim.sim_days = 30ULL;
        auto ssim = rt.submit_command(sim);
        JobResult jsim;
        ok = ok && ssim.accepted && wait_for_job(rt, ssim.job_id, jsim) &&
             jsim.summary.state_revision > rev_init;

        // Stale revision check rejects old revision query
        TableQuerySpec rev_stale = st_q;
        rev_stale.expected_revision = rev_init;
        const auto res_stale = rt.query_table_page(rev_stale);
        ok = ok && !res_stale.ok && res_stale.is_stale;

        // Native studios query reflects new cash/revision; parity explicitly refuses static SQLite fixture match
        const auto st_after = rt.query_table_page(st_q);
        const auto par_after = rt.verify_native_sqlite_parity(st_q);
        ok = ok && st_after.ok && st_after.state_revision == jsim.summary.state_revision &&
             par_after.ok && !par_after.exact_match &&
             par_after.error.find("static fixture") != std::string::npos &&
             par_after.sqlite_page.is_static_benchmark_fixture;
        tr.record("IT-019", "State revision invalidation and static SQLite revision guard", ok);
    }

    // IT-020: Explicit cancellation policies (partial chunk commit vs atomic no-mutation swap)
    {
        DashboardRuntime rt;
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::Stress));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw);

        // 1. Mid-flight AdvanceSimulation cancellation keeps completed chunks applied
        CommandRequest long_sim;
        long_sim.type = CommandType::AdvanceSimulation;
        long_sim.sim_days = 36500ULL;
        long_sim.sustained_mode = true;
        auto s_sim = rt.submit_command(long_sim);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        (void)rt.cancel_job(s_sim.job_id);
        JobResult j_sim;
        ok = ok && wait_for_job(rt, s_sim.job_id, j_sim) &&
             (j_sim.status == JobStatus::Cancelled || j_sim.status == JobStatus::Succeeded);
        if (j_sim.status == JobStatus::Cancelled)
        {
            ok = ok && j_sim.cancellation_policy == "committed_completed_chunks_only" &&
                 j_sim.summary.sim_day == rt.get_summary_snapshot().sim_day &&
                 (!j_sim.state_partially_committed || j_sim.summary.sim_day > 0ULL);
        }

        // 2. Cancelled RunBookingWorkload preserves previous unmutated booking state
        CommandRequest bk;
        bk.type = CommandType::RunBookingWorkload;
        bk.booking_requests = 1000000U;
        bk.horizon_days = 1U;
        auto s_bk = rt.submit_command(bk);
        (void)rt.cancel_job(s_bk.job_id);
        JobResult j_bk;
        ok = ok && wait_for_job(rt, s_bk.job_id, j_bk);
        if (j_bk.status == JobStatus::Cancelled)
        {
            ok = ok && !j_bk.state_partially_committed &&
                 j_bk.cancellation_policy == "no_partial_mutation_atomic_swap" &&
                 !j_bk.summary.has_booking;
        }
        tr.record("IT-020", "Cancellation commits chunks in Sim and leaves Booking atomic", ok);
    }

    // IT-021: Rapid overlapping dataset replacement + stale async/sync queries (non-touchscreen)
    {
        DashboardRuntime rt;
        auto s1 = rt.submit_command(make_world_cmd(WorldPreset::Medium));
        const std::uint64_t gen1 = s1.dataset_generation;
        CommandRequest stale_sim;
        stale_sim.type = CommandType::AdvanceSimulation;
        stale_sim.sim_days = 10ULL;
        stale_sim.expected_generation = gen1;
        auto s_stale_sim = rt.submit_command(stale_sim);

        // Immediately replace world before queued job finishes
        auto s2 = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        const std::uint64_t gen2 = s2.dataset_generation;

        CommandRequest stale_aq;
        stale_aq.type = CommandType::AsyncTableQuery;
        stale_aq.expected_generation = gen1;
        stale_aq.query_spec.expected_generation = gen1;
        stale_aq.query_spec.query_token = 77ULL;
        auto saq = rt.submit_command(stale_aq);

        std::vector<JobResult> collected;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(20000);
        while (collected.size() < 4U && std::chrono::steady_clock::now() < deadline)
        {
            auto b = rt.poll_completed_jobs(32U);
            for (auto& r : b) collected.push_back(std::move(r));
            if (collected.size() < 4U) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        bool saw_s2 = false;
        bool saw_saq_stale = false;
        bool saw_sim_stale = false;
        for (const auto& r : collected)
        {
            if (r.job_id == s2.job_id && r.status == JobStatus::Succeeded &&
                r.summary.dataset_generation == gen2) saw_s2 = true;
            if (r.job_id == saq.job_id && r.status == JobStatus::RejectedStale) saw_saq_stale = true;
            if (r.job_id == s_stale_sim.job_id && r.status == JobStatus::RejectedStale) saw_sim_stale = true;
        }
        bool ok = (gen2 > gen1) && saw_s2 && saw_saq_stale && saw_sim_stale;

        TableQuerySpec sync_stale;
        sync_stale.expected_generation = gen1;
        const auto psync = rt.query_table_page(sync_stale);
        ok = ok && !psync.ok && psync.is_stale &&
             rt.get_summary_snapshot().studio_count == 25U;
        tr.record("IT-021", "Overlapping dataset replacement rejects stale commands and queries", ok);
    }

    // IT-022: T1.9 bounded K-heap, deep nth_element, SQLite parity, async routing & cache invalidation
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        auto sub_w = rt.submit_command(make_world_cmd(WorldPreset::Medium));
        JobResult jw;
        bool ok = sub_w.accepted && wait_for_job(rt, sub_w.job_id, jw, 30000) &&
                  jw.status == JobStatus::Succeeded;

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 100000U;
        pop.sqlite_indexed = true;
        pop.sqlite_wal_mode = true;
        auto sub_p = rt.submit_command(pop);
        JobResult jp;
        ok = ok && sub_p.accepted && wait_for_job(rt, sub_p.job_id, jp, 45000) &&
             jp.status == JobStatus::Succeeded && jp.summary.sqlite_financial_rows == 100000ULL;

        const std::uint64_t gen1 = jp.summary.dataset_generation;
        for (const std::int32_t ps : {25, 50, 100, 250})
        {
            for (const bool asc : {false, true})
            {
                TableQuerySpec q;
                q.table_kind = EntityTableKind::FinancialRecords;
                q.sort_col = SortColumn::PrimaryMetric;
                q.sort_ascending = asc;
                q.offset = 0;
                q.page_size = ps;
                q.expected_generation = gen1;
                if (rt.should_route_query_async(q)) ok = false; // Prefix <= 512 uses sync K-heap
                const auto parity = rt.verify_native_sqlite_parity(q);
                if (!parity.ok || !parity.exact_match || parity.native_page.row_count != ps)
                {
                    ok = false;
                }
            }
        }

        // Prefix window tail (200..450 <= 512) + filtered prefix + empty filter
        TableQuerySpec qtail;
        qtail.table_kind = EntityTableKind::FinancialRecords;
        qtail.sort_col = SortColumn::PrimaryMetric;
        qtail.sort_ascending = false;
        qtail.offset = 200;
        qtail.page_size = 250;
        if (rt.should_route_query_async(qtail) || !rt.verify_native_sqlite_parity(qtail).exact_match)
        {
            ok = false;
        }

        TableQuerySpec qfilt = qtail;
        qfilt.offset = 0;
        qfilt.page_size = 50;
        qfilt.filter_parent_id = 3;
        qfilt.filter_min_value = 1000;
        if (rt.should_route_query_async(qfilt) || !rt.verify_native_sqlite_parity(qfilt).exact_match)
        {
            ok = false;
        }

        TableQuerySpec qempty;
        qempty.table_kind = EntityTableKind::FinancialRecords;
        qempty.sort_col = SortColumn::PrimaryMetric;
        qempty.filter_min_value = 9000000000000LL;
        qempty.page_size = 50;
        const auto p_empty = rt.query_table_page(qempty);
        if (!p_empty.ok || p_empty.total_matching != 0ULL || p_empty.row_count != 0) ok = false;

        // Deep slice (>512 on >50k table): should route async, matches Path 4 (nth_element), Path 5 (Async cache), SQLite
        TableQuerySpec qdeep;
        qdeep.table_kind = EntityTableKind::FinancialRecords;
        qdeep.sort_col = SortColumn::PrimaryMetric;
        qdeep.sort_ascending = false;
        qdeep.offset = 50000;
        qdeep.page_size = 50;
        qdeep.expected_generation = gen1;
        if (!rt.should_route_query_async(qdeep)) ok = false;

        TableQuerySpec qsqlite = qdeep;
        qsqlite.prefer_sqlite_path = true;
        if (!rt.should_route_query_async(qsqlite)) ok = false;

        const auto p_nth = rt.query_table_page(qdeep);
        ok = ok && p_nth.ok && p_nth.row_count == 50 && p_nth.total_matching == 100000ULL;

        CommandRequest async_req;
        async_req.type = CommandType::AsyncTableQuery;
        async_req.expected_generation = gen1;
        async_req.query_spec = qdeep;
        async_req.query_spec.query_token = 555ULL;
        auto sub_a = rt.submit_command(async_req);
        JobResult ja;
        ok = ok && sub_a.accepted && wait_for_job(rt, sub_a.job_id, ja, 30000) &&
             ja.status == JobStatus::Succeeded && ja.has_table_page && ja.table_page.ok;

        ok = ok && (p_nth.col_ids == ja.table_page.col_ids) &&
             (p_nth.col_a == ja.table_page.col_a) &&
             (p_nth.col_d == ja.table_page.col_d);

        // Cache populated by AsyncTableQuery -> routing policy now serves deep slice synchronously
        if (rt.should_route_query_async(qdeep)) ok = false;
        const auto p_cached = rt.query_table_page(qdeep);
        ok = ok && p_cached.ok && (p_cached.col_ids == ja.table_page.col_ids);

        const auto deep_parity = rt.verify_native_sqlite_parity(qdeep);
        ok = ok && deep_parity.ok && deep_parity.exact_match;

        // Advancing simulation invalidates sort_cache revision -> routes async again for uncached deep slice
        CommandRequest sim;
        sim.type = CommandType::AdvanceSimulation;
        sim.sim_days = 1ULL;
        sim.expected_generation = gen1;
        auto sub_s = rt.submit_command(sim);
        JobResult js;
        ok = ok && sub_s.accepted && wait_for_job(rt, sub_s.job_id, js, 30000) &&
             js.status == JobStatus::Succeeded;
        ok = ok && rt.should_route_query_async(qdeep);

        tr.record("IT-022", "Bounded K-heap, deep nth_element, async cache & routing policy parity", ok);
    }

    // IT-023: Pause cache eviction, resume recovery, and async query generation superseding
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::Medium));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw, 30000);

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 100000U;
        pop.sqlite_indexed = false;
        pop.sqlite_wal_mode = true;
        auto sp = rt.submit_command(pop);
        JobResult jp;
        ok = ok && sp.accepted && wait_for_job(rt, sp.job_id, jp, 30000);
        const std::uint64_t gen1 = jp.summary.dataset_generation;

        // Warm sort cache then trigger pause eviction
        CommandRequest aq;
        aq.type = CommandType::AsyncTableQuery;
        aq.expected_generation = gen1;
        aq.query_spec.table_kind = EntityTableKind::FinancialRecords;
        aq.query_spec.sort_col = SortColumn::PrimaryMetric;
        aq.query_spec.offset = 40000;
        aq.query_spec.page_size = 50;
        aq.query_spec.expected_generation = gen1;
        aq.query_spec.query_token = 701ULL;
        auto sa = rt.submit_command(aq);
        JobResult ja;
        ok = ok && sa.accepted && wait_for_job(rt, sa.job_id, ja, 30000) &&
             !rt.should_route_query_async(aq.query_spec);

        rt.on_app_paused();
        ok = ok && rt.get_queue_stats().paused && rt.should_route_query_async(aq.query_spec);
        rt.on_app_resumed();
        ok = ok && !rt.get_queue_stats().paused;

        // Supersede generation during queued async query
        CommandRequest aq2 = aq;
        aq2.query_spec.query_token = 702ULL;
        auto s_replace = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        auto s_old_aq = rt.submit_command(aq2);
        std::vector<JobResult> pair_res;
        ok = ok && s_replace.accepted && s_old_aq.accepted &&
             wait_for_many_jobs(rt, {s_replace.job_id, s_old_aq.job_id}, pair_res, 30000);
        JobResult jr_old;
        JobResult jr_new;
        bool saw_new = false, saw_old = false;
        for (const auto& r : pair_res)
        {
            if (r.job_id == s_replace.job_id) { jr_new = r; saw_new = true; }
            if (r.job_id == s_old_aq.job_id) { jr_old = r; saw_old = true; }
        }
        ok = ok && saw_new && saw_old &&
             jr_new.status == JobStatus::Succeeded &&
             jr_old.status == JobStatus::RejectedStale;

        tr.record("IT-023", "Pause cache eviction and async query superseding on world switch", ok);
    }

    // IT-024: Queue stress cancellation + clean shutdown during active SQLite ingestion
    {
        DashboardRuntime rt(16U, 32U);
        rt.set_benchmark_db_directory(work_dir);
        auto sw = rt.submit_command(make_world_cmd(WorldPreset::MVP));
        JobResult jw;
        bool ok = sw.accepted && wait_for_job(rt, sw.job_id, jw, 20000);

        std::vector<std::uint64_t> burst_ids;
        for (int i = 0; i < 10; ++i)
        {
            CommandRequest burst;
            burst.type = CommandType::RunConcurrentWriteBurst;
            burst.concurrent_batches = 12U;
            burst.concurrent_batch_size = 50U;
            burst.concurrent_sleep_ms = 2U;
            auto sb = rt.submit_command(burst);
            if (sb.accepted) burst_ids.push_back(sb.job_id);
        }
        const std::size_t cancelled_n = rt.cancel_all_jobs();
        ok = ok && !burst_ids.empty() && cancelled_n > 0U;

        const auto drain_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(20000);
        while (std::chrono::steady_clock::now() < drain_deadline)
        {
            (void)rt.poll_completed_jobs(64U);
            const auto qs = rt.get_queue_stats();
            if (!qs.worker_busy && qs.pending_count == 0U) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        const auto qs_after = rt.get_queue_stats();
        ok = ok && !qs_after.worker_busy && qs_after.pending_count == 0U && qs_after.active_job_id == 0ULL;

        // Shutdown while PopulateSqliteBenchmark is running
        DashboardRuntime rt_shut;
        rt_shut.set_benchmark_db_directory(work_dir);
        auto sw2 = rt_shut.submit_command(make_world_cmd(WorldPreset::Medium));
        JobResult jw2;
        ok = ok && sw2.accepted && wait_for_job(rt_shut, sw2.job_id, jw2, 30000);

        CommandRequest pop;
        pop.type = CommandType::PopulateSqliteBenchmark;
        pop.sqlite_financial_count = 100000U;
        pop.sqlite_indexed = true;
        pop.sqlite_wal_mode = true;
        auto sp_shut = rt_shut.submit_command(pop);
        ok = ok && sp_shut.accepted;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        rt_shut.shutdown();

        const auto after_shut = rt_shut.submit_command(make_world_cmd(WorldPreset::MVP));
        ok = ok && !after_shut.accepted && after_shut.reject_reason == RejectReason::ShuttingDown &&
             rt_shut.get_queue_stats().shutting_down;

        tr.record("IT-024", "Worker burst cancellation and safe shutdown during SQLite write", ok);
    }

    // IT-025: 100-command lifecycle churn stability & clean destruction without leak
    {
        DashboardRuntime rt;
        rt.set_benchmark_db_directory(work_dir);
        bool ok = true;
        for (int round = 0; round < 20 && ok; ++round)
        {
            auto s1 = rt.submit_command(make_world_cmd(WorldPreset::MVP));
            JobResult j1;
            if (!s1.accepted || !wait_for_job(rt, s1.job_id, j1, 20000) || j1.status != JobStatus::Succeeded)
            {
                ok = false; break;
            }
            CommandRequest sim;
            sim.type = CommandType::AdvanceSimulation;
            sim.sim_days = 3ULL;
            auto s2 = rt.submit_command(sim);

            CommandRequest bk;
            bk.type = CommandType::RunBookingWorkload;
            bk.booking_requests = 2000U;
            auto s3 = rt.submit_command(bk);

            CommandRequest bo;
            bo.type = CommandType::RunBoxOfficeSettlement;
            auto s4 = rt.submit_command(bo);

            std::vector<JobResult> trio_res;
            if (!s2.accepted || !s3.accepted || !s4.accepted ||
                !wait_for_many_jobs(rt, {s2.job_id, s3.job_id, s4.job_id}, trio_res, 20000))
            {
                ok = false; break;
            }
            for (const auto& r : trio_res)
            {
                if (r.status != JobStatus::Succeeded) ok = false;
            }
            if (!ok) break;
            const auto p = rt.query_table_page(TableQuerySpec{});
            if (!p.ok) { ok = false; break; }

            CommandRequest dw;
            dw.type = CommandType::DestroyWorld;
            auto s5 = rt.submit_command(dw);
            JobResult j5;
            if (!s5.accepted || !wait_for_job(rt, s5.job_id, j5, 20000) ||
                j5.summary.has_world)
            {
                ok = false; break;
            }
        }
        const auto qs = rt.get_queue_stats();
        const auto snap = rt.get_summary_snapshot();
        ok = ok && !snap.has_world && !qs.worker_busy && qs.pending_count == 0U;
        tr.record("IT-025", "100-command create/sim/book/settle/destroy churn stability", ok);
    }

    std::filesystem::remove_all(work_dir, ec);

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << tr.passed << "/" << (tr.passed + tr.failed) << '\n';
    std::cout << "==========================================\n";
    return (tr.failed == 0) ? 0 : 1;
}
