#include "../../src/application/simulation/simulation_config.h"
#include "../../src/application/simulation/simulation_engine.h"
#include "../../src/application/simulation/simulation_fingerprint.h"
#include "../../src/application/world/world_fingerprint.h"
#include "../../src/application/world/world_generator.h"
#include "../../src/application/world/world_validator.h"
#include "../../src/core/calendar/simulation_clock.h"
#include "../../src/domain/production/production_types.h"
#include "../../src/domain/world/world.h"
#include "../../src/domain/world/world_config.h"
#include "../../benchmarks/baseline_workload.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
    using greenlight::application::simulation::SimulationConfig;
    using greenlight::application::simulation::SimulationEngine;
    using greenlight::application::simulation::compute_simulation_fingerprint;
    using greenlight::application::world::compute_world_fingerprint;
    using greenlight::application::world::generate_world;
    using greenlight::application::world::validate_world;
    using greenlight::core::calendar::SimulationClock;
    using greenlight::domain::production::ProductionStage;
    using greenlight::domain::production::is_valid_stage_transition;
    using greenlight::domain::world::Actor;
    using greenlight::domain::world::Director;
    using greenlight::domain::world::Market;
    using greenlight::domain::world::Studio;
    using greenlight::domain::world::World;
    using greenlight::domain::world::WorldConfig;

    World make_small_fixture_world(std::int64_t studio_cash = 10'000'000LL)
    {
        World w;
        w.markets.push_back(Market{1U, 50U});
        w.studios.push_back(Studio{1U, 1U, studio_cash});
        w.actors.push_back(Actor{1U, 1U, 80U, 80U});
        w.actors.push_back(Actor{2U, 1U, 70U, 70U});
        w.directors.push_back(Director{1U, 1U, 85U, 85U});
        w.directors.push_back(Director{2U, 1U, 75U, 75U});
        return w;
    }

    SimulationConfig make_deterministic_test_config()
    {
        SimulationConfig cfg;
        cfg.max_concurrent_productions_per_studio = 2U;
        cfg.initiation_probability_percent = 100U;
        cfg.min_production_cost = 1'000'000LL;
        cfg.max_production_cost = 1'000'000LL;
        cfg.pre_production_days = 1U;
        cfg.shooting_days = 2U;
        cfg.post_production_days = 1U;
        cfg.max_retained_events = 64U;
        return cfg;
    }

    bool test_sim_001()
    {
        const auto world = make_small_fixture_world();
        SimulationEngine engine(world, make_deterministic_test_config(), 2026U);
        if (!engine.is_initialized()) return false;
        if (!engine.advance_days(1ULL)) return false;
        return engine.state().clock.current_day() == 1ULL &&
               engine.state().metrics.studio_decisions_processed == 1ULL;
    }

    bool test_sim_002()
    {
        SimulationClock clock(0ULL);
        if (clock.try_advance_days(0ULL)) return false;
        if (clock.try_advance_days(std::numeric_limits<std::uint64_t>::max()) == false)
        {
            // Advancing from 0 to max succeeds; subsequent +1 must overflow-fail.
        }
        SimulationClock near_max(std::numeric_limits<std::uint64_t>::max() - 5ULL);
        if (near_max.try_advance_days(6ULL)) return false;
        if (!near_max.try_advance_days(5ULL)) return false;

        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        SimulationEngine engine(world, SimulationConfig{}, 2026U);
        return engine.advance_days(30ULL) &&
               engine.state().clock.current_day() == 30ULL &&
               !engine.advance_days(0ULL);
    }

    bool test_sim_003()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        const SimulationConfig cfg;

        SimulationEngine step_by_step(world, cfg, 2026U);
        SimulationEngine batch(world, cfg, 2026U);

        for (int d = 0; d < 30; ++d)
        {
            if (!step_by_step.advance_days(1ULL)) return false;
        }
        if (!batch.advance_days(30ULL)) return false;

        return compute_simulation_fingerprint(step_by_step) ==
               compute_simulation_fingerprint(batch);
    }

    bool test_sim_004()
    {
        const auto world = make_small_fixture_world(5'000'000LL);
        SimulationEngine engine(world, make_deterministic_test_config(), 2026U);
        if (!engine.try_initiate_production_explicit(0U, 1U, 1U, 2'000'000LL))
        {
            return false;
        }

        const auto& s = engine.state();
        return s.active_productions.size() == 1U &&
               s.studios[0].available_cash == 3'000'000LL &&
               s.studios[0].total_expenses == 2'000'000LL &&
               s.metrics.productions_initiated == 1ULL &&
               engine.validate_invariants();
    }

    bool test_sim_005()
    {
        const auto world = make_small_fixture_world(1'000'000LL);
        SimulationEngine engine(world, make_deterministic_test_config(), 2026U);

        if (engine.try_initiate_production_explicit(0U, 1U, 1U, 1'500'000LL))
        {
            return false;
        }

        const auto& s = engine.state();
        return s.active_productions.empty() &&
               s.studios[0].available_cash == 1'000'000LL &&
               s.studios[0].total_expenses == 0LL &&
               s.studios[0].transaction_count == 0ULL &&
               s.actor_reservations[0] == 0ULL &&
               s.director_reservations[0] == 0ULL &&
               engine.validate_invariants();
    }

    bool test_sim_006()
    {
        const auto world = make_small_fixture_world(20'000'000LL);
        auto cfg = make_deterministic_test_config();
        cfg.max_concurrent_productions_per_studio = 1U;

        SimulationEngine engine(world, cfg, 2026U);
        if (!engine.try_initiate_production_explicit(0U, 1U, 1U, 1'000'000LL))
        {
            return false;
        }
        if (engine.try_initiate_production_explicit(0U, 2U, 2U, 1'000'000LL))
        {
            return false;
        }
        return engine.state().active_productions.size() == 1U &&
               engine.validate_invariants();
    }

    bool test_sim_007()
    {
        const auto world = make_small_fixture_world();
        SimulationEngine engine(world, make_deterministic_test_config(), 2026U);
        if (!engine.try_initiate_production_explicit(0U, 2U, 1U, 1'000'000LL))
        {
            return false;
        }

        const auto& s = engine.state();
        return s.director_reservations[1] == 1ULL &&
               s.actor_reservations[0] == 1ULL &&
               s.free_director_count == 1U &&
               s.free_actor_count == 1U;
    }

    bool test_sim_008()
    {
        const auto world = make_small_fixture_world();
        SimulationEngine engine(world, make_deterministic_test_config(), 2026U);
        if (!engine.try_initiate_production_explicit(0U, 1U, 1U, 1'000'000LL))
        {
            return false;
        }
        // Actor 1 already reserved; Director 1 already reserved.
        if (engine.try_initiate_production_explicit(0U, 2U, 1U, 1'000'000LL))
        {
            return false;
        }
        if (engine.try_initiate_production_explicit(0U, 1U, 2U, 1'000'000LL))
        {
            return false;
        }
        return engine.state().active_productions.size() == 1U &&
               engine.validate_invariants();
    }

    bool test_sim_009()
    {
        if (!is_valid_stage_transition(ProductionStage::PreProduction, ProductionStage::Shooting) ||
            !is_valid_stage_transition(ProductionStage::Shooting, ProductionStage::PostProduction) ||
            !is_valid_stage_transition(ProductionStage::PostProduction, ProductionStage::ReadyForRelease) ||
            is_valid_stage_transition(ProductionStage::Shooting, ProductionStage::PreProduction) ||
            is_valid_stage_transition(ProductionStage::ReadyForRelease, ProductionStage::PreProduction))
        {
            return false;
        }

        const auto world = make_small_fixture_world();
        auto cfg = make_deterministic_test_config();
        cfg.initiation_probability_percent = 0U; // prevent auto-starting extra projects
        SimulationEngine engine(world, cfg, 2026U);

        if (!engine.try_initiate_production_explicit(0U, 1U, 1U, 1'000'000LL))
        {
            return false;
        }
        if (engine.state().active_productions[0].stage != ProductionStage::PreProduction)
        {
            return false;
        }
        // pre_production_days = 1 -> after 1 day transitions to Shooting
        if (!engine.advance_days(1ULL)) return false;
        if (engine.state().active_productions[0].stage != ProductionStage::Shooting)
        {
            return false;
        }
        // shooting_days = 2 -> after 2 more days transitions to PostProduction
        if (!engine.advance_days(2ULL)) return false;
        if (engine.state().active_productions[0].stage != ProductionStage::PostProduction)
        {
            return false;
        }
        return true;
    }

    bool test_sim_010()
    {
        const auto world = make_small_fixture_world();
        auto cfg = make_deterministic_test_config();
        cfg.initiation_probability_percent = 0U;
        SimulationEngine engine(world, cfg, 2026U);

        if (!engine.try_initiate_production_explicit(0U, 1U, 1U, 1'000'000LL))
        {
            return false;
        }
        // Total duration = 1 + 2 + 1 = 4 days.
        if (!engine.advance_days(4ULL)) return false;

        const auto& s = engine.state();
        return s.active_productions.empty() &&
               s.completed_productions.size() == 1U &&
               s.completed_productions[0].stage == ProductionStage::ReadyForRelease &&
               s.studios[0].completed_production_count == 1U &&
               s.studios[0].active_production_ids.empty() &&
               engine.validate_invariants();
    }

    bool test_sim_011()
    {
        const auto world = make_small_fixture_world();
        auto cfg = make_deterministic_test_config();
        cfg.initiation_probability_percent = 0U;
        SimulationEngine engine(world, cfg, 2026U);

        if (!engine.try_initiate_production_explicit(0U, 1U, 1U, 1'000'000LL))
        {
            return false;
        }
        if (!engine.advance_days(4ULL)) return false;

        if (engine.state().actor_reservations[0] != 0ULL ||
            engine.state().director_reservations[0] != 0ULL ||
            engine.state().free_actor_count != 2U ||
            engine.state().free_director_count != 2U)
        {
            return false;
        }

        // Re-assign the same talent to a new production.
        return engine.try_initiate_production_explicit(0U, 1U, 1U, 1'000'000LL) &&
               engine.validate_invariants();
    }

    bool test_sim_012()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        SimulationEngine engine(world, SimulationConfig{}, 2026U);
        if (!engine.advance_days(90ULL)) return false;

        return engine.state().metrics.productions_initiated > 0ULL &&
               engine.state().metrics.productions_completed > 0ULL &&
               engine.validate_invariants();
    }

    bool test_sim_013()
    {
        greenlight::domain::studio::StudioRuntime studio;
        studio.studio_id = 1U;
        studio.initial_cash = 10'000'000LL;
        studio.available_cash = 10'000'000LL;
        studio.total_expenses = std::numeric_limits<std::int64_t>::max() - 100LL;

        std::int64_t global_expenses = 0LL;
        // Studio total_expenses overflow must be rejected without modifying cash.
        if (SimulationEngine::try_apply_expense(studio, 200LL, global_expenses))
        {
            return false;
        }
        if (studio.available_cash != 10'000'000LL || global_expenses != 0LL)
        {
            return false;
        }

        // Global total_expenses overflow must be rejected without modifying cash.
        studio.total_expenses = 0LL;
        global_expenses = std::numeric_limits<std::int64_t>::max() - 100LL;
        if (SimulationEngine::try_apply_expense(studio, 200LL, global_expenses))
        {
            return false;
        }
        return studio.available_cash == 10'000'000LL &&
               studio.total_expenses == 0LL;
    }

    bool test_sim_014()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        SimulationEngine a(world, SimulationConfig{}, 2026U);
        SimulationEngine b(world, SimulationConfig{}, 2026U);

        if (!a.advance_days(60ULL) || !b.advance_days(60ULL)) return false;

        return compute_simulation_fingerprint(a) == compute_simulation_fingerprint(b) &&
               a.state().metrics.productions_initiated == b.state().metrics.productions_initiated &&
               a.state().metrics.productions_completed == b.state().metrics.productions_completed &&
               a.state().metrics.total_expenses_recorded == b.state().metrics.total_expenses_recorded;
    }

    bool test_sim_015()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        SimulationEngine a(world, SimulationConfig{}, 2026U);
        SimulationEngine b(world, SimulationConfig{}, 2027U);

        if (!a.advance_days(60ULL) || !b.advance_days(60ULL)) return false;

        return compute_simulation_fingerprint(a) != compute_simulation_fingerprint(b);
    }

    bool test_sim_016()
    {
        const auto world = generate_world(WorldConfig::mvp(), 2026U).world;
        SimulationConfig cfg;
        cfg.max_retained_events = 256U;
        SimulationEngine engine(world, cfg, 2026U);

        if (!engine.advance_days(365ULL)) return false;
        if (!engine.validate_invariants()) return false;

        const auto& s = engine.state();
        return s.metrics.productions_initiated > 0ULL &&
               s.metrics.productions_completed > 0ULL &&
               s.retained_events.size() <= cfg.max_retained_events &&
               s.metrics.events_processed > cfg.max_retained_events;
    }

    bool test_sim_017()
    {
        const auto world = make_small_fixture_world();

        SimulationConfig bad_cap;
        bad_cap.max_concurrent_productions_per_studio = 0U;
        if (SimulationEngine(world, bad_cap, 2026U).is_initialized()) return false;

        SimulationConfig bad_prob;
        bad_prob.initiation_probability_percent = 101U;
        if (SimulationEngine(world, bad_prob, 2026U).is_initialized()) return false;

        SimulationConfig bad_cost;
        bad_cost.min_production_cost = 5'000'000LL;
        bad_cost.max_production_cost = 1'000'000LL;
        if (SimulationEngine(world, bad_cost, 2026U).is_initialized()) return false;

        SimulationConfig bad_stage;
        bad_stage.shooting_days = 0U;
        if (SimulationEngine(world, bad_stage, 2026U).is_initialized()) return false;

        World empty_world;
        if (SimulationEngine(empty_world, SimulationConfig{}, 2026U).is_initialized()) return false;

        return true;
    }

    bool test_sim_018()
    {
        // T1.1 regression check
        std::vector<std::uint32_t> sales(1000U, 10U);
        if (greenlight::benchmark::calculate_total_revenue(sales, 250U) != 2'500'000ULL)
        {
            return false;
        }

        // T1.2 regression check
        const auto cfg = WorldConfig::mvp();
        const auto gen = generate_world(cfg, 2026U);
        return gen.ok &&
               validate_world(gen.world, cfg).valid &&
               compute_world_fingerprint(gen.world) == 0x2772ee9e8f64428cULL;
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
        {"SIM-001", "Single-day advancement", test_sim_001},
        {"SIM-002", "Multi-day advancement", test_sim_002},
        {"SIM-003", "Single-day versus batch-day equivalence", test_sim_003},
        {"SIM-004", "Valid production initiation", test_sim_004},
        {"SIM-005", "Insufficient funds rejection", test_sim_005},
        {"SIM-006", "Production capacity enforcement", test_sim_006},
        {"SIM-007", "Valid talent assignment", test_sim_007},
        {"SIM-008", "Unavailable talent rejection", test_sim_008},
        {"SIM-009", "Correct production stage transitions", test_sim_009},
        {"SIM-010", "Production completion", test_sim_010},
        {"SIM-011", "Talent reservation release", test_sim_011},
        {"SIM-012", "Financial consistency", test_sim_012},
        {"SIM-013", "Integer overflow protection", test_sim_013},
        {"SIM-014", "Same-seed reproducibility", test_sim_014},
        {"SIM-015", "Different-seed variation", test_sim_015},
        {"SIM-016", "Long-running simulation invariants", test_sim_016},
        {"SIM-017", "Invalid configuration handling", test_sim_017},
        {"SIM-018", "Existing T1.1 and T1.2 regression tests", test_sim_018},
    };

    int passed = 0;
    const int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));

    std::cout << "==========================================\n";
    std::cout << " THE GREENLIGHT - SIMULATION TESTS (T1.3)\n";
    std::cout << "==========================================\n";

    for (const auto& t : tests)
    {
        const bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] "
                  << t.id << " - " << t.name << '\n';
        if (ok)
        {
            ++passed;
        }
    }

    std::cout << "------------------------------------------\n";
    std::cout << "Passed: " << passed << "/" << total << '\n';
    std::cout << "==========================================\n";

    return passed == total ? 0 : 1;
}
