#ifndef GREENLIGHT_CORE_SIMULATION_SIMULATION_EVENT_H
#define GREENLIGHT_CORE_SIMULATION_SIMULATION_EVENT_H

#include "../../domain/production/production_types.h"

#include <cstdint>

namespace greenlight::core::simulation
{
    enum class SimulationEventKind : std::uint8_t
    {
        ProductionInitiated = 0,
        ProductionStageChanged = 1,
        ProductionCompleted = 2,
        ExpenseRecorded = 3
    };

    struct SimulationEvent
    {
        std::uint64_t day = 0ULL;
        SimulationEventKind kind = SimulationEventKind::ProductionInitiated;
        std::uint32_t studio_id = 0U;
        std::uint64_t production_id = 0ULL;
        std::int64_t amount = 0;
        domain::production::ProductionStage stage =
            domain::production::ProductionStage::PreProduction;
    };
}

#endif
