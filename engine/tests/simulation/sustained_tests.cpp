#include "../../src/application/simulation/simulation_config.h"
#include "../../src/application/simulation/simulation_engine.h"
#include "../../src/application/simulation/simulation_fingerprint.h"
#include "../../src/application/simulation/sustained_benchmark_fixture.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/domain/world/world_config.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace
{
    using greenlight::application::simulation::SimulationConfig;
    using greenlight::application::simulation::SimulationEngine;
    using greenlight::application::simulation::calculate_sustained_capital_requirement;
    using greenlight::application::simulation::compute_simulation_fingerprint;
    using greenlight::application::simulation::kSustainedBenchmarkStudioCash;
    using greenlight::application::simulation::make_sustained_benchmark_world;
    using greenlight::application::world::generate_world;
    using greenlight::domain::world::WorldConfig;

    bool test_sust_001()
    {
        const SimulationConfig cfg;
        const auto req = calculate_sustained_capital_requirement(
            cfg, 3650ULL, 500U, kSustainedBenchmarkStudioCash
        );
        if (!req.valid) return false;

        // Insufficient sustained capital must be rejected by helper.
        const auto underfunded = calculate_sustained_capital_requirement(
            cfg, 3650ULL, 500U, 100'000'000LL
        );
        if (underfunded.valid) return false;

        // Overflowing aggregate capital across studios must be rejected.
        const auto overflow = calculate_sustained_capital_requirement(
            cfg, 3650ULL, 500U, std::numeric_limits<std::int64_t>::max() / 10LL
        );
        return !overflow.valid;
    }

    bool test_sust_002()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        const SimulationConfig cfg;
        SimulationEngine engine(sustained_world, cfg, 2026U);
        if (!engine.is_initialized() || !engine.advance_days(3650ULL)) return false;

        for (const auto& studio : engine.state().studios)
        {
            if (studio.available_cash < cfg.max_production_cost)
            {
                return false;
            }
        }
        return true;
    }

    bool test_sust_003()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        const SimulationConfig cfg;
        SimulationEngine engine(sustained_world, cfg, 2026U);
        if (!engine.advance_days(3650ULL)) return false;

        std::uint64_t final_30d_initiated = 0ULL;
        std::uint64_t final_30d_completed = 0ULL;

        for (const auto& p : engine.state().active_productions)
        {
            if (p.start_day > 3620ULL) ++final_30d_initiated;
        }
        for (const auto& p : engine.state().completed_productions)
        {
            if (p.start_day > 3620ULL) ++final_30d_initiated;
            if (p.completion_day > 3620ULL) ++final_30d_completed;
        }

        return final_30d_initiated > 0ULL && final_30d_completed > 0ULL;
    }

    bool test_sust_004()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        SimulationEngine engine(sustained_world, SimulationConfig{}, 2026U);
        if (!engine.advance_days(3650ULL)) return false;

        const auto& s = engine.state();
        if (s.metrics.total_expenses_recorded < 0LL) return false;
        for (const auto& studio : s.studios)
        {
            if (studio.available_cash < 0LL || studio.total_expenses < 0LL)
            {
                return false;
            }
        }
        return true;
    }

    bool test_sust_005()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        SimulationEngine engine(sustained_world, SimulationConfig{}, 2026U);
        if (!engine.advance_days(3650ULL)) return false;

        return engine.validate_invariants();
    }

    bool test_sust_006()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        SimulationEngine engine(sustained_world, SimulationConfig{}, 2026U);
        if (!engine.advance_days(3650ULL)) return false;

        for (const auto& p : engine.state().completed_productions)
        {
            if (p.stage != greenlight::domain::production::ProductionStage::ReadyForRelease ||
                p.completion_day < p.start_day)
            {
                return false;
            }
        }
        return engine.validate_invariants();
    }

    bool test_sust_007()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        SimulationEngine engine(sustained_world, SimulationConfig{}, 2026U);
        if (!engine.advance_days(3650ULL)) return false;

        std::int64_t total_remaining = 0LL;
        std::int64_t total_initial = 0LL;
        for (const auto& studio : engine.state().studios)
        {
            total_remaining += studio.available_cash;
            total_initial += studio.initial_cash;
        }

        return (total_initial - total_remaining) ==
               engine.state().metrics.total_expenses_recorded &&
               engine.validate_invariants();
    }

    bool test_sust_008()
    {
        const auto base = generate_world(WorldConfig::stress(), 2026U);
        if (!base.ok) return false;

        const auto sustained_world = make_sustained_benchmark_world(base.world);
        SimulationEngine a(sustained_world, SimulationConfig{}, 2026U);
        SimulationEngine b(sustained_world, SimulationConfig{}, 2026U);

        if (!a.advance_days(365ULL) || !b.advance_days(365ULL)) return false;

        return compute_simulation_fingerprint(a) == compute_simulation_fingerprint(b);
    }
}

int main()
{
    struct TestCase
    {
        const char* id;
        const char* name;
        bool (*fn)();
    };

    const TestCase tests[] = {
        {"SUST-001", "Benchmark configuration is valid", test_sust_001},
        {"SUST-002", "Studios remain financially capable during the benchmark", test_sust_002},
        {"SUST-003", "Meaningful production activity occurs in final 30 days", test_sust_003},
        {"SUST-004", "No invalid balances or integer overflow", test_sust_004},
        {"SUST-005", "Talent reservation invariants remain valid", test_sust_005},
        {"SUST-006", "Production lifecycle invariants remain valid", test_sust_006},
        {"SUST-007", "Financial consistency is maintained", test_sust_007},
        {"SUST-008", "Same-seed determinism remains valid", test_sust_008},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - SUSTAINED ACTIVITY TESTS\n";
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok) ++passed;
    }

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    return passed == total ? 0 : 1;
}
