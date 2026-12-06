#ifndef GREENLIGHT_DOMAIN_STUDIO_STUDIO_RUNTIME_H
#define GREENLIGHT_DOMAIN_STUDIO_STUDIO_RUNTIME_H

#include <cstdint>
#include <vector>

namespace greenlight::domain::studio
{
    /**
     * Lightweight runtime state for autonomous studio simulation benchmarks.
     * Kept separate from final production accounting models.
     */
    struct StudioRuntime
    {
        std::uint32_t studio_id = 0U;
        std::int64_t initial_cash = 0;
        std::int64_t available_cash = 0;
        std::int64_t total_expenses = 0;
        std::vector<std::uint64_t> active_production_ids;
        std::uint32_t completed_production_count = 0U;
        std::uint32_t production_capacity = 2U;
        std::uint64_t transaction_count = 0ULL;
    };
}

#endif
