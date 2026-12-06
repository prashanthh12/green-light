#include "../src/application/simulation/simulation_config.h"
#include "../src/application/simulation/simulation_engine.h"
#include "../src/application/simulation/simulation_fingerprint.h"
#include "../src/application/simulation/sustained_benchmark_fixture.h"
#include "../src/application/world/world_generator.h"
#include "../src/domain/world/world_config.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
    using greenlight::application::simulation::SimulationConfig;
    using greenlight::application::simulation::SimulationEngine;
    using greenlight::application::simulation::calculate_sustained_capital_requirement;
    using greenlight::application::simulation::compute_simulation_fingerprint;
    using greenlight::application::simulation::kSustainedBenchmarkStudioCash;
    using greenlight::application::simulation::make_sustained_benchmark_world;
    using greenlight::application::world::generate_world;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;

    struct TimingStats
    {
        double min_us = 0.0;
        double median_us = 0.0;
        double max_us = 0.0;
    };

    double bytes_to_decimal_mb(std::uint64_t bytes) noexcept
    {
        return static_cast<double>(bytes) / 1'000'000.0;
    }

    bool run_simulation_scenario(
        const char* dataset_name,
        const World& world,
        const SimulationConfig& sim_config,
        std::uint32_t seed,
        std::uint64_t days,
        int warmup_runs,
        int measured_runs,
        bool report_sustained_details
    )
    {
        for (int i = 0; i < warmup_runs; ++i)
        {
            SimulationEngine engine(world, sim_config, seed);
            if (!engine.is_initialized() || !engine.advance_days(days))
            {
                std::cerr << "FAIL: Warm-up failed for " << dataset_name
                          << " (" << days << " days)\n";
                return false;
            }
        }

        std::vector<double> samples_us;
        samples_us.reserve(static_cast<std::size_t>(measured_runs));
        std::unique_ptr<SimulationEngine> last_engine;

        for (int i = 0; i < measured_runs; ++i)
        {
            auto engine = std::make_unique<SimulationEngine>(world, sim_config, seed);
            if (!engine->is_initialized())
            {
                std::cerr << "FAIL: Initialization failed.\n";
                return false;
            }

            const auto start = std::chrono::steady_clock::now();
            const bool ok = engine->advance_days(days);
            const auto end = std::chrono::steady_clock::now();

            if (!ok)
            {
                std::cerr << "FAIL: advance_days failed.\n";
                return false;
            }

            const double elapsed_us =
                std::chrono::duration<double, std::micro>(end - start).count();
            samples_us.push_back(elapsed_us);
            last_engine = std::move(engine);
        }

        std::string invariant_error;
        if (!last_engine->validate_invariants(&invariant_error))
        {
            std::cerr << "FAIL: Invariant error: " << invariant_error << '\n';
            return false;
        }

        std::sort(samples_us.begin(), samples_us.end());
        const TimingStats stats{
            .min_us = samples_us.front(),
            .median_us = samples_us[samples_us.size() / 2U],
            .max_us = samples_us.back()
        };

        const auto fp_start = std::chrono::steady_clock::now();
        const std::uint64_t fingerprint = compute_simulation_fingerprint(*last_engine);
        const auto fp_end = std::chrono::steady_clock::now();
        const double fp_us =
            std::chrono::duration<double, std::micro>(fp_end - fp_start).count();

        const auto& s = last_engine->state();
        const auto& m = s.metrics;
        const double avg_per_day_us = stats.median_us / static_cast<double>(days);
        const std::uint64_t world_bytes = world.allocated_capacity_bytes();
        const std::uint64_t runtime_bytes = s.estimated_runtime_bytes();

        std::cout << "\n----------------------------------------\n";
        std::cout << "Dataset: " << dataset_name << " | Days: " << days
                  << " | Seed: " << seed
                  << " (warmup=" << warmup_runs << ", samples=" << measured_runs << ")\n";
        std::cout << std::fixed << std::setprecision(3);
        std::cout << "  Min:     " << stats.min_us << " us ("
                  << std::setprecision(4) << (stats.min_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Median:  " << stats.median_us << " us ("
                  << std::setprecision(4) << (stats.median_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Max:     " << stats.max_us << " us ("
                  << std::setprecision(4) << (stats.max_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Avg/day: " << avg_per_day_us << " us ("
                  << std::setprecision(4) << (avg_per_day_us / 1000.0) << " ms/day)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Fingerprint time: " << fp_us << " us\n";

        std::cout << "Activity:\n";
        std::cout << "  Studio decisions:       " << m.studio_decisions_processed << '\n';
        std::cout << "  Productions initiated:  " << m.productions_initiated << '\n';
        std::cout << "  Productions completed:  " << m.productions_completed << '\n';
        std::cout << "  Active remaining:       " << s.active_productions.size() << '\n';
        std::cout << "  Rejected initiations:   " << m.rejected_initiations << '\n';
        std::cout << "  Expenses recorded:      " << m.expenses_recorded_count
                  << " (total: " << m.total_expenses_recorded << ")\n";
        std::cout << "  Events processed:       " << m.events_processed
                  << " (retained: " << s.retained_events.size() << ")\n";

        if (report_sustained_details)
        {
            std::int64_t remaining_capital = 0LL;
            std::size_t capable_min_cost = 0U;
            std::size_t capable_max_cost = 0U;
            for (const auto& studio : s.studios)
            {
                remaining_capital += studio.available_cash;
                if (studio.available_cash >= sim_config.min_production_cost)
                {
                    ++capable_min_cost;
                }
                if (studio.available_cash >= sim_config.max_production_cost)
                {
                    ++capable_max_cost;
                }
            }

            const std::uint64_t window_start = days > 30ULL ? (days - 30ULL) : 0ULL;
            std::uint64_t final_30d_initiated = 0ULL;
            std::uint64_t final_30d_completed = 0ULL;
            std::int64_t final_30d_expenses = 0LL;

            for (const auto& p : s.active_productions)
            {
                if (p.start_day > window_start)
                {
                    ++final_30d_initiated;
                    final_30d_expenses += p.budget_cost;
                }
            }
            for (const auto& p : s.completed_productions)
            {
                if (p.start_day > window_start)
                {
                    ++final_30d_initiated;
                    final_30d_expenses += p.budget_cost;
                }
                if (p.completion_day > window_start)
                {
                    ++final_30d_completed;
                }
            }

            std::cout << "Sustained Capital & Final 30-Day Activity:\n";
            std::cout << "  Remaining studio capital: " << remaining_capital << '\n';
            std::cout << "  Capable studios (>= min): " << capable_min_cost
                      << "/" << s.studios.size() << '\n';
            std::cout << "  Capable studios (>= max): " << capable_max_cost
                      << "/" << s.studios.size() << '\n';
            std::cout << "  Final 30d initiated:      " << final_30d_initiated << '\n';
            std::cout << "  Final 30d completed:      " << final_30d_completed << '\n';
            std::cout << "  Final 30d expenses:       " << final_30d_expenses << '\n';
        }

        std::cout << "Estimated Storage (allocated capacity; excludes allocator/process RAM):\n";
        std::cout << "  World entity storage:   " << world_bytes << " bytes ("
                  << std::setprecision(4) << bytes_to_decimal_mb(world_bytes) << " MB)\n";
        std::cout << "  Runtime state storage:  " << runtime_bytes << " bytes ("
                  << std::setprecision(4) << bytes_to_decimal_mb(runtime_bytes) << " MB)\n";
        std::cout << "  Combined storage:       " << (world_bytes + runtime_bytes) << " bytes ("
                  << std::setprecision(4) << bytes_to_decimal_mb(world_bytes + runtime_bytes)
                  << " MB)\n";

        std::cout << "Simulation Fingerprint: 0x" << std::hex << std::setw(16)
                  << std::setfill('0') << fingerprint << std::dec
                  << std::setfill(' ') << " (" << fingerprint << ")\n";
        std::cout << "Correctness: PASS\n";
        return true;
    }
}

int main()
{
    constexpr std::uint32_t kSeed = 2026U;
    const SimulationConfig sim_config;

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT SIMULATION SUITE (T1.3 / T1.3.1)\n";
    std::cout << " Version: 0.1.0\n";
    std::cout << " Autonomous Studio Simulation Benchmark\n";
    std::cout << "========================================\n";

    struct DatasetSpec
    {
        const char* name;
        WorldConfig config;
    };

    const DatasetSpec datasets[] = {
        {"MVP", WorldConfig::mvp()},
        {"Medium", WorldConfig::medium()},
        {"Stress", WorldConfig::stress()}
    };

    struct HorizonSpec
    {
        std::uint64_t days;
        int warmup;
        int samples;
    };

    const HorizonSpec horizons[] = {
        {1ULL, 3, 11},
        {30ULL, 3, 11},
        {365ULL, 3, 11},
        {3650ULL, 1, 5}
    };

    int passed = 0;
    int total = 0;

    World stress_base_world;
    for (const auto& ds : datasets)
    {
        const auto gen = generate_world(ds.config, kSeed);
        if (!gen.ok)
        {
            std::cerr << "FAIL: World generation failed for " << ds.name << '\n';
            return 1;
        }
        if (ds.config.studio_count == WorldConfig::stress().studio_count)
        {
            stress_base_world = gen.world;
        }

        for (const auto& h : horizons)
        {
            ++total;
            if (run_simulation_scenario(
                    ds.name,
                    gen.world,
                    sim_config,
                    kSeed,
                    h.days,
                    h.warmup,
                    h.samples,
                    false))
            {
                ++passed;
            }
        }
    }

    // Benchmark-only sustained-activity Stress scenarios (T1.3.1 Task B).
    const auto cap_req = calculate_sustained_capital_requirement(
        sim_config, 3650ULL, stress_base_world.studios.size(), kSustainedBenchmarkStudioCash
    );
    if (!cap_req.valid)
    {
        std::cerr << "FAIL: Sustained capital validation failed: " << cap_req.error << '\n';
        return 1;
    }

    const World sustained_stress_world =
        make_sustained_benchmark_world(stress_base_world, kSustainedBenchmarkStudioCash);

    const HorizonSpec sustained_horizons[] = {
        {365ULL, 3, 11},
        {3650ULL, 1, 5}
    };

    for (const auto& h : sustained_horizons)
    {
        ++total;
        if (run_simulation_scenario(
                "Stress-Sustained (benchmark-only)",
                sustained_stress_world,
                sim_config,
                kSeed,
                h.days,
                h.warmup,
                h.samples,
                true))
        {
            ++passed;
        }
    }

    std::cout << "\n========================================\n";
    std::cout << "SIMULATION BENCHMARK SUMMARY\n";
    std::cout << "Scenarios passed: " << passed << "/" << total << '\n';
    std::cout << "========================================\n";

    return passed == total ? 0 : 1;
}
