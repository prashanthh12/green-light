#ifndef GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_CONFIG_H
#define GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_CONFIG_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace greenlight::application::simulation
{
    /**
     * Temporary synthetic parameters for the T1.3 autonomous studio benchmark.
     * These values are benchmark fixtures, not approved final gameplay rules.
     */
    struct SimulationConfig
    {
        std::uint32_t max_concurrent_productions_per_studio = 2U;
        std::uint32_t initiation_probability_percent = 15U;
        std::int64_t min_production_cost = 500'000LL;
        std::int64_t max_production_cost = 5'000'000LL;
        std::uint32_t pre_production_days = 5U;
        std::uint32_t shooting_days = 10U;
        std::uint32_t post_production_days = 5U;
        std::size_t max_retained_events = 1024U;

        bool is_valid(std::string* error_message = nullptr) const
        {
            auto fail = [&](const char* message) -> bool
            {
                if (error_message != nullptr)
                {
                    *error_message = message;
                }
                return false;
            };

            if (max_concurrent_productions_per_studio == 0U)
            {
                return fail("max_concurrent_productions_per_studio must be > 0.");
            }
            if (initiation_probability_percent > 100U)
            {
                return fail("initiation_probability_percent must be <= 100.");
            }
            if (min_production_cost <= 0LL || min_production_cost > max_production_cost)
            {
                return fail("Production cost range is invalid.");
            }
            if (pre_production_days == 0U ||
                shooting_days == 0U ||
                post_production_days == 0U)
            {
                return fail("All production stage durations must be > 0.");
            }

            return true;
        }
    };
}

#endif
