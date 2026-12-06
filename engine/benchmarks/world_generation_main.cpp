#include "../src/application/world/world_fingerprint.h"
#include "../src/application/world/world_generator.h"
#include "../src/application/world/world_validator.h"
#include "../src/domain/world/world.h"
#include "../src/domain/world/world_config.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    using greenlight::application::world::compute_world_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::application::world::validate_world;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;

    struct TimingStats
    {
        double min_us = 0.0;
        double median_us = 0.0;
        double max_us = 0.0;
    };

    template <typename Fn>
    TimingStats measure_11_samples(Fn fn)
    {
        constexpr int kWarmupRuns = 3;
        constexpr int kMeasuredRuns = 11;

        for (int i = 0; i < kWarmupRuns; ++i)
        {
            fn();
        }

        std::vector<double> samples_us;
        samples_us.reserve(kMeasuredRuns);

        for (int i = 0; i < kMeasuredRuns; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            fn();
            const auto end = std::chrono::steady_clock::now();

            const double elapsed_us =
                std::chrono::duration<double, std::micro>(end - start).count();
            samples_us.push_back(elapsed_us);
        }

        std::sort(samples_us.begin(), samples_us.end());
        return TimingStats{
            .min_us = samples_us.front(),
            .median_us = samples_us[samples_us.size() / 2U],
            .max_us = samples_us.back()
        };
    }

    double bytes_to_decimal_mb(std::uint64_t bytes) noexcept
    {
        return static_cast<double>(bytes) / 1'000'000.0;
    }

    bool run_dataset_benchmark(
        const char* dataset_name,
        const WorldConfig& config,
        std::uint32_t seed
    )
    {
        // Pre-validate correctness and capture reference fingerprint outside timing.
        const auto reference = generate_world(config, seed);
        if (!reference.ok)
        {
            std::cerr << "FAIL: Generation error for " << dataset_name
                      << ": " << reference.error << '\n';
            return false;
        }

        const auto validation = validate_world(reference.world, config);
        if (!validation.valid)
        {
            std::cerr << "FAIL: Validation error for " << dataset_name
                      << ": " << validation.error << '\n';
            return false;
        }

        const std::uint64_t expected_fingerprint =
            compute_world_fingerprint(reference.world);

        // Prevent dead-code elimination without adding console I/O or validation to timing.
        volatile std::uint64_t sink = 0ULL;

        // 1. Measure World Generation + Destruction (batch size = 1).
        const TimingStats gen_stats = measure_11_samples([&]()
        {
            auto generated = generate_world(config, seed);
            std::uint64_t guard = generated.world.total_entities();
            if (!generated.world.screens.empty())
            {
                guard ^= generated.world.screens.back().seating_capacity;
            }
            sink = guard;
        });

        // 2. Measure Fingerprint Calculation separately on the pre-generated world.
        const TimingStats fp_stats = measure_11_samples([&]()
        {
            sink = compute_world_fingerprint(reference.world);
        });

        (void)sink;

        const std::uint64_t total_entities = reference.world.total_entities();
        const double entities_per_sec =
            gen_stats.median_us > 0.0
                ? (static_cast<double>(total_entities) * 1'000'000.0 / gen_stats.median_us)
                : 0.0;

        const std::uint64_t raw_bytes = reference.world.raw_entity_bytes();
        const std::uint64_t cap_bytes = reference.world.allocated_capacity_bytes();

        std::cout << "\n----------------------------------------\n";
        std::cout << "Dataset: " << dataset_name << '\n';
        std::cout << "Seed: " << seed << '\n';
        std::cout << "Entities:\n";
        std::cout << "  Markets:           " << reference.world.markets.size() << '\n';
        std::cout << "  Studios:           " << reference.world.studios.size() << '\n';
        std::cout << "  Actors:            " << reference.world.actors.size() << '\n';
        std::cout << "  Directors:         " << reference.world.directors.size() << '\n';
        std::cout << "  Historical movies: " << reference.world.movies.size() << '\n';
        std::cout << "  Cinema screens:    " << reference.world.screens.size() << '\n';
        std::cout << "  Total entities:    " << total_entities << '\n';

        std::cout << std::fixed << std::setprecision(3);
        std::cout << "Workload: World Generation + Destruction (warm-up=3, samples=11, batch=1)\n";
        std::cout << "  Min:    " << gen_stats.min_us << " us ("
                  << std::setprecision(4) << (gen_stats.min_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Median: " << gen_stats.median_us << " us ("
                  << std::setprecision(4) << (gen_stats.median_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Max:    " << gen_stats.max_us << " us ("
                  << std::setprecision(4) << (gen_stats.max_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Throughput: " << entities_per_sec << " entities/sec\n";

        std::cout << "Workload: World Fingerprint (warm-up=3, samples=11, batch=1)\n";
        std::cout << "  Min:    " << fp_stats.min_us << " us ("
                  << std::setprecision(4) << (fp_stats.min_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Median: " << fp_stats.median_us << " us ("
                  << std::setprecision(4) << (fp_stats.median_us / 1000.0) << " ms)\n";
        std::cout << std::setprecision(3);
        std::cout << "  Max:    " << fp_stats.max_us << " us ("
                  << std::setprecision(4) << (fp_stats.max_us / 1000.0) << " ms)\n";

        std::cout << "Estimated Entity Storage (does not include allocator/process RAM overhead):\n";
        std::cout << "  Raw entity storage:       " << raw_bytes << " bytes ("
                  << std::setprecision(4) << bytes_to_decimal_mb(raw_bytes) << " MB)\n";
        std::cout << "  Allocated vector capacity:" << cap_bytes << " bytes ("
                  << std::setprecision(4) << bytes_to_decimal_mb(cap_bytes) << " MB)\n";

        std::cout << "World Fingerprint: 0x" << std::hex << std::setw(16)
                  << std::setfill('0') << expected_fingerprint << std::dec
                  << std::setfill(' ') << " (" << expected_fingerprint << ")\n";
        std::cout << "Correctness: PASS\n";

        return true;
    }
}

int main()
{
    constexpr std::uint32_t kReferenceSeed = 2026U;

    std::cout << "========================================\n";
    std::cout << " THE GREENLIGHT WORLD GENERATION SUITE\n";
    std::cout << " Version: 0.1.0\n";
    std::cout << " T1.2 - Procedural Entity Generation\n";
    std::cout << "========================================\n";

    struct DatasetEntry
    {
        const char* name;
        WorldConfig config;
    };

    const DatasetEntry datasets[] = {
        {"MVP", WorldConfig::mvp()},
        {"Medium", WorldConfig::medium()},
        {"Stress", WorldConfig::stress()}
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(datasets) / sizeof(datasets[0]));

    for (const auto& entry : datasets)
    {
        if (run_dataset_benchmark(entry.name, entry.config, kReferenceSeed))
        {
            ++passed;
        }
    }

    std::cout << "\n========================================\n";
    std::cout << "WORLD BENCHMARK SUMMARY\n";
    std::cout << "Workloads passed: " << passed << "/" << total << '\n';
    std::cout << "========================================\n";

    return passed == total ? 0 : 1;
}
