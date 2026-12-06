#ifndef GREENLIGHT_APPLICATION_SIMULATION_SUSTAINED_BENCHMARK_FIXTURE_H
#define GREENLIGHT_APPLICATION_SIMULATION_SUSTAINED_BENCHMARK_FIXTURE_H

#include "../../domain/world/world.h"
#include "simulation_config.h"

#include <cstdint>
#include <limits>
#include <string>

namespace greenlight::application::simulation
{
    /**
     * Benchmark-only synthetic starting cash per studio for the 3650-day
     * sustained-activity stress fixture (2,000,000,000 units per studio).
     * Does not modify T1.2 world generation fixtures or represent final gameplay
     * economic rules.
     */
    inline constexpr std::int64_t kSustainedBenchmarkStudioCash = 2'000'000'000LL;

    struct SustainedCapitalRequirement
    {
        bool valid = false;
        std::uint64_t max_productions_per_studio = 0ULL;
        std::int64_t required_cash_per_studio = 0LL;
        std::int64_t total_world_cash = 0LL;
        std::string error;
    };

    inline SustainedCapitalRequirement calculate_sustained_capital_requirement(
        const SimulationConfig& config,
        std::uint64_t duration_days,
        std::size_t studio_count,
        std::int64_t proposed_cash_per_studio
    )
    {
        SustainedCapitalRequirement req;

        if (!config.is_valid(&req.error))
        {
            return req;
        }
        if (duration_days == 0ULL || studio_count == 0U)
        {
            req.error = "Duration and studio_count must be > 0.";
            return req;
        }
        if (proposed_cash_per_studio <= 0LL)
        {
            req.error = "proposed_cash_per_studio must be > 0.";
            return req;
        }

        const std::uint64_t cycle_days =
            static_cast<std::uint64_t>(config.pre_production_days) +
            static_cast<std::uint64_t>(config.shooting_days) +
            static_cast<std::uint64_t>(config.post_production_days);

        const std::uint64_t cycles = (duration_days / cycle_days) + 1ULL;
        if (cycles > std::numeric_limits<std::uint64_t>::max() /
                         config.max_concurrent_productions_per_studio)
        {
            req.error = "Max productions per studio calculation overflowed.";
            return req;
        }

        req.max_productions_per_studio =
            cycles * static_cast<std::uint64_t>(config.max_concurrent_productions_per_studio);

        if (req.max_productions_per_studio >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max() /
                                       config.max_production_cost))
        {
            req.error = "Required studio cash calculation overflowed int64_t.";
            return req;
        }

        req.required_cash_per_studio =
            static_cast<std::int64_t>(req.max_productions_per_studio) *
            config.max_production_cost;

        if (proposed_cash_per_studio < req.required_cash_per_studio)
        {
            req.error = "Proposed starting cash is below worst-case sustained requirement.";
            return req;
        }

        if (static_cast<std::uint64_t>(studio_count) >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max() /
                                       proposed_cash_per_studio))
        {
            req.error = "Aggregate starting capital across studios overflows int64_t.";
            return req;
        }

        req.total_world_cash =
            static_cast<std::int64_t>(studio_count) * proposed_cash_per_studio;
        req.valid = true;
        return req;
    }

    /**
     * Returns a copy of a generated world with benchmark-only sustained
     * starting capital applied to every studio. Leaves the original world intact.
     */
    inline domain::world::World make_sustained_benchmark_world(
        const domain::world::World& base_world,
        std::int64_t starting_cash_per_studio = kSustainedBenchmarkStudioCash
    )
    {
        domain::world::World sustained = base_world;
        for (auto& studio : sustained.studios)
        {
            studio.cash = starting_cash_per_studio;
        }
        return sustained;
    }
}

#endif
