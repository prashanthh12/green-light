#ifndef GREENLIGHT_DOMAIN_PRODUCTION_PRODUCTION_TYPES_H
#define GREENLIGHT_DOMAIN_PRODUCTION_PRODUCTION_TYPES_H

#include <cstdint>

namespace greenlight::domain::production
{
    inline constexpr std::uint64_t kInvalidProductionId = 0ULL;

    enum class ProductionStage : std::uint8_t
    {
        PreProduction = 0,
        Shooting = 1,
        PostProduction = 2,
        ReadyForRelease = 3
    };

    struct ProductionProject
    {
        std::uint64_t id = kInvalidProductionId;
        std::uint32_t studio_id = 0U;
        std::uint32_t director_id = 0U;
        std::uint32_t lead_actor_id = 0U;
        ProductionStage stage = ProductionStage::PreProduction;
        std::uint32_t stage_days_remaining = 0U;
        std::uint64_t start_day = 0ULL;
        std::uint64_t completion_day = 0ULL;
        std::int64_t budget_cost = 0;
    };

    constexpr bool is_valid_stage_transition(
        ProductionStage from,
        ProductionStage to
    ) noexcept
    {
        return (from == ProductionStage::PreProduction && to == ProductionStage::Shooting) ||
               (from == ProductionStage::Shooting && to == ProductionStage::PostProduction) ||
               (from == ProductionStage::PostProduction && to == ProductionStage::ReadyForRelease);
    }
}

#endif
