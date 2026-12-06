#ifndef GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_STATE_H
#define GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_STATE_H

#include "../../core/calendar/simulation_clock.h"
#include "../../core/simulation/simulation_event.h"
#include "../../domain/production/production_types.h"
#include "../../domain/studio/studio_runtime.h"

#include <cstdint>
#include <vector>

namespace greenlight::application::simulation
{
    struct SimulationMetrics
    {
        std::uint64_t studio_decisions_processed = 0ULL;
        std::uint64_t productions_initiated = 0ULL;
        std::uint64_t productions_completed = 0ULL;
        std::uint64_t rejected_initiations = 0ULL;
        std::uint64_t expenses_recorded_count = 0ULL;
        std::int64_t total_expenses_recorded = 0LL;
        std::uint64_t events_processed = 0ULL;
    };

    struct SimulationState
    {
        core::calendar::SimulationClock clock;
        std::vector<domain::studio::StudioRuntime> studios;
        std::vector<domain::production::ProductionProject> active_productions;
        std::vector<domain::production::ProductionProject> completed_productions;

        // Indexed by (entity_id - 1): 0 = available, otherwise reserving production ID.
        std::vector<std::uint64_t> actor_reservations;
        std::vector<std::uint64_t> director_reservations;
        std::uint32_t free_actor_count = 0U;
        std::uint32_t free_director_count = 0U;

        std::uint64_t next_production_id = 1ULL;
        SimulationMetrics metrics;

        // Bounded circular retention buffer for recent simulation events.
        std::vector<core::simulation::SimulationEvent> retained_events;
        std::size_t event_write_cursor = 0U;

        std::uint64_t estimated_runtime_bytes() const noexcept
        {
            std::uint64_t bytes =
                static_cast<std::uint64_t>(studios.capacity()) *
                    sizeof(domain::studio::StudioRuntime) +
                static_cast<std::uint64_t>(active_productions.capacity()) *
                    sizeof(domain::production::ProductionProject) +
                static_cast<std::uint64_t>(completed_productions.capacity()) *
                    sizeof(domain::production::ProductionProject) +
                static_cast<std::uint64_t>(actor_reservations.capacity()) *
                    sizeof(std::uint64_t) +
                static_cast<std::uint64_t>(director_reservations.capacity()) *
                    sizeof(std::uint64_t) +
                static_cast<std::uint64_t>(retained_events.capacity()) *
                    sizeof(core::simulation::SimulationEvent);

            for (const auto& studio : studios)
            {
                bytes += static_cast<std::uint64_t>(studio.active_production_ids.capacity()) *
                         sizeof(std::uint64_t);
            }
            return bytes;
        }
    };
}

#endif
