#include "../src/application/simulation/simulation_config.h"
#include "../src/application/simulation/simulation_engine.h"
#include "../src/application/simulation/sustained_benchmark_fixture.h"
#include "../src/application/world/world_generator.h"
#include "../src/core/profiling/memory_profiler.h"
#include "../src/domain/world/world.h"
#include "../src/domain/world/world_config.h"

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>

namespace
{
    using greenlight::application::simulation::SimulationConfig;
    using greenlight::application::simulation::SimulationEngine;
    using greenlight::application::simulation::kSustainedBenchmarkStudioCash;
    using greenlight::application::simulation::make_sustained_benchmark_world;
    using greenlight::application::world::generate_world;
    using greenlight::core::profiling::ProcessMemorySnapshot;
    using greenlight::core::profiling::bytes_to_decimal_mb;
    using greenlight::core::profiling::bytes_to_mib;
    using greenlight::core::profiling::capture_process_memory;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;

    void print_snapshot(const char* label, const ProcessMemorySnapshot& snap)
    {
        std::cout << "  [" << label << "] platform=" << snap.platform_name;
        if (!snap.available)
        {
            std::cout << " UNAVAILABLE (" << snap.error << ")\n";
            return;
        }

        std::cout << std::fixed << std::setprecision(3);
        if (snap.has_current_rss)
        {
            std::cout << " | RSS=" << snap.current_rss_bytes << " B ("
                      << bytes_to_mib(snap.current_rss_bytes) << " MiB, "
                      << bytes_to_decimal_mb(snap.current_rss_bytes) << " MB)";
        }
        else
        {
            std::cout << " | RSS=N/A";
        }

        if (snap.has_peak_rss)
        {
            std::cout << " | PeakRSS=" << snap.peak_rss_bytes << " B ("
                      << bytes_to_mib(snap.peak_rss_bytes) << " MiB, "
                      << bytes_to_decimal_mb(snap.peak_rss_bytes) << " MB)";
        }
        else
        {
            std::cout << " | PeakRSS=N/A";
        }

        if (snap.has_private_bytes)
        {
            std::cout << " | Private=" << snap.private_bytes << " B ("
                      << bytes_to_mib(snap.private_bytes) << " MiB)";
        }
        else
        {
            std::cout << " | Private=N/A";
        }

        if (snap.has_max_rss_rusage)
        {
            std::cout << " | rusage_maxrss=" << snap.max_rss_rusage_bytes << " B ("
                      << bytes_to_mib(snap.max_rss_rusage_bytes) << " MiB)";
        }

        std::cout << '\n';
    }

    int run_lifecycle_scenario(
        const char* name,
        const WorldConfig& world_cfg,
        bool sustained_cash,
        std::uint64_t horizon_days
    )
    {
        std::cout << "========================================\n";
        std::cout << "MEMORY SCENARIO: " << name << '\n';
        std::cout << "========================================\n";

        const auto startup = capture_process_memory();
        print_snapshot("1. Startup baseline", startup);
        if (!startup.available || !startup.has_current_rss || startup.current_rss_bytes == 0ULL)
        {
            std::cerr << "FAIL: Process memory profiler unavailable.\n";
            return 1;
        }

        auto gen = generate_world(world_cfg, 2026U);
        if (!gen.ok)
        {
            std::cerr << "FAIL: World generation failed: " << gen.error << '\n';
            return 1;
        }

        std::unique_ptr<World> world = std::make_unique<World>(
            sustained_cash ? make_sustained_benchmark_world(gen.world, kSustainedBenchmarkStudioCash)
                           : std::move(gen.world)
        );
        gen.world = World{};

        const auto after_world = capture_process_memory();
        print_snapshot("2. World generated (live)", after_world);
        std::cout << std::fixed << std::setprecision(4);
        std::cout << "     Estimated raw entity storage:       "
                  << world->raw_entity_bytes() << " B ("
                  << bytes_to_decimal_mb(world->raw_entity_bytes()) << " MB)\n";
        std::cout << "     Estimated allocated vector capacity:"
                  << world->allocated_capacity_bytes() << " B ("
                  << bytes_to_decimal_mb(world->allocated_capacity_bytes()) << " MB)\n";

        const SimulationConfig sim_cfg;
        auto sim = std::make_unique<SimulationEngine>(*world, sim_cfg, 2026U);
        if (!sim->is_initialized())
        {
            std::cerr << "FAIL: Simulation init failed.\n";
            return 1;
        }

        const auto after_sim_init = capture_process_memory();
        print_snapshot("3. Simulation initialized (live)", after_sim_init);
        std::cout << "     Estimated runtime capacity:         "
                  << sim->state().estimated_runtime_bytes() << " B ("
                  << bytes_to_decimal_mb(sim->state().estimated_runtime_bytes()) << " MB)\n";

        const std::uint64_t first_leg = horizon_days >= 365ULL ? 365ULL : horizon_days;
        if (!sim->advance_days(first_leg))
        {
            std::cerr << "FAIL: Simulation failed at " << first_leg << " days.\n";
            return 1;
        }
        const auto after_365 = capture_process_memory();
        print_snapshot("4. 365-day simulation completed (live)", after_365);
        std::cout << "     Estimated runtime capacity:         "
                  << sim->state().estimated_runtime_bytes() << " B ("
                  << bytes_to_decimal_mb(sim->state().estimated_runtime_bytes()) << " MB)\n";

        if (horizon_days > first_leg)
        {
            if (!sim->advance_days(horizon_days - first_leg))
            {
                std::cerr << "FAIL: Simulation failed at " << horizon_days << " days.\n";
                return 1;
            }
            const auto after_3650 = capture_process_memory();
            print_snapshot("5. 3650-day simulation completed (live)", after_3650);
            std::cout << "     Estimated runtime capacity:         "
                      << sim->state().estimated_runtime_bytes() << " B ("
                      << bytes_to_decimal_mb(sim->state().estimated_runtime_bytes()) << " MB)\n";
        }

        sim.reset();
        world.reset();

        const auto after_destroy = capture_process_memory();
        print_snapshot("6. After simulation & world destruction", after_destroy);

        if (after_destroy.has_peak_rss && after_destroy.has_current_rss &&
            after_destroy.peak_rss_bytes < after_destroy.current_rss_bytes)
        {
            std::cerr << "FAIL: Peak RSS < Current RSS.\n";
            return 1;
        }

        std::cout << "Correctness: PASS\n";
        return 0;
    }

    int run_growth_scenario()
    {
        std::cout << "========================================\n";
        std::cout << "MEMORY GROWTH TEST (REPEATED CYCLES)\n";
        std::cout << "========================================\n";

        print_snapshot("Baseline", capture_process_memory());

        // 1. Repeated Medium world generation + destruction (20 cycles).
        for (int cycle = 1; cycle <= 20; ++cycle)
        {
            auto gen = generate_world(WorldConfig::medium(), 2026U + static_cast<std::uint32_t>(cycle));
            if (!gen.ok || gen.world.total_entities() != 26325ULL) return 1;
            gen.world = World{};

            if (cycle == 1 || cycle == 5 || cycle == 10 || cycle == 15 || cycle == 20)
            {
                const std::string label = "Medium world cycle " + std::to_string(cycle);
                print_snapshot(label.c_str(), capture_process_memory());
            }
        }

        // 2. Repeated Medium simulation init + 30d run + destruction (20 cycles).
        const auto base_med = generate_world(WorldConfig::medium(), 2026U);
        if (!base_med.ok) return 1;
        const SimulationConfig cfg;

        for (int cycle = 1; cycle <= 20; ++cycle)
        {
            auto sim = std::make_unique<SimulationEngine>(
                base_med.world, cfg, 2026U + static_cast<std::uint32_t>(cycle)
            );
            if (!sim->is_initialized() || !sim->advance_days(30ULL)) return 1;
            sim.reset();

            if (cycle == 1 || cycle == 5 || cycle == 10 || cycle == 15 || cycle == 20)
            {
                const std::string label = "Medium sim30d cycle " + std::to_string(cycle);
                print_snapshot(label.c_str(), capture_process_memory());
            }
        }

        // 3. Repeated Stress world generation + destruction (5 cycles).
        for (int cycle = 1; cycle <= 5; ++cycle)
        {
            auto gen = generate_world(WorldConfig::stress(), 2026U + static_cast<std::uint32_t>(cycle));
            if (!gen.ok || gen.world.total_entities() != 231695ULL) return 1;
            gen.world = World{};

            const std::string label = "Stress world cycle " + std::to_string(cycle);
            print_snapshot(label.c_str(), capture_process_memory());
        }

        std::cout << "MEMORY GROWTH TEST: PASS\n";
        return 0;
    }
}

int main(int argc, char* argv[])
{
    std::string scenario = "mvp";
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg(argv[i]);
        if (arg.rfind("--scenario=", 0) == 0)
        {
            scenario = arg.substr(11);
        }
    }

    if (scenario == "mvp")
    {
        return run_lifecycle_scenario("MVP (3650d)", WorldConfig::mvp(), false, 3650ULL);
    }
    if (scenario == "medium")
    {
        return run_lifecycle_scenario("Medium (3650d)", WorldConfig::medium(), false, 3650ULL);
    }
    if (scenario == "stress-365")
    {
        return run_lifecycle_scenario("Stress (365d)", WorldConfig::stress(), false, 365ULL);
    }
    if (scenario == "stress-sustained-3650")
    {
        return run_lifecycle_scenario(
            "Stress-Sustained (3650d, benchmark-only)",
            WorldConfig::stress(),
            true,
            3650ULL
        );
    }
    if (scenario == "growth")
    {
        return run_growth_scenario();
    }

    std::cerr << "Unknown --scenario=" << scenario
              << " (expected mvp, medium, stress-365, stress-sustained-3650, or growth)\n";
    return 1;
}
