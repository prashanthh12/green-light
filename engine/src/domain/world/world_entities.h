#ifndef GREENLIGHT_DOMAIN_WORLD_WORLD_ENTITIES_H
#define GREENLIGHT_DOMAIN_WORLD_WORLD_ENTITIES_H

#include <cstdint>

namespace greenlight::domain::world
{
    inline constexpr std::uint32_t kInvalidEntityId = 0U;

    inline constexpr std::uint32_t kMinMarketDemand = 1U;
    inline constexpr std::uint32_t kMaxMarketDemand = 100U;

    inline constexpr std::int64_t kMinStudioCash = 1'000'000LL;
    inline constexpr std::int64_t kMaxStudioCash = 100'000'000LL;

    inline constexpr std::uint32_t kMinTalentSkill = 1U;
    inline constexpr std::uint32_t kMaxTalentSkill = 100U;

    inline constexpr std::uint32_t kMinTalentPopularity = 1U;
    inline constexpr std::uint32_t kMaxTalentPopularity = 100U;

    inline constexpr std::uint32_t kMinHistoricalReleaseYear = 2000U;
    inline constexpr std::uint32_t kMaxHistoricalReleaseYear = 2025U;

    inline constexpr std::uint32_t kMinScreenCapacity = 50U;
    inline constexpr std::uint32_t kMaxScreenCapacity = 500U;

    struct Market
    {
        std::uint32_t id = kInvalidEntityId;
        std::uint32_t demand = 0U;
    };

    struct Studio
    {
        std::uint32_t id = kInvalidEntityId;
        std::uint32_t market_id = kInvalidEntityId;
        std::int64_t cash = 0;
    };

    struct Actor
    {
        std::uint32_t id = kInvalidEntityId;
        std::uint32_t market_id = kInvalidEntityId;
        std::uint32_t skill = 0U;
        std::uint32_t popularity = 0U;
    };

    struct Director
    {
        std::uint32_t id = kInvalidEntityId;
        std::uint32_t market_id = kInvalidEntityId;
        std::uint32_t skill = 0U;
        std::uint32_t popularity = 0U;
    };

    struct Movie
    {
        std::uint32_t id = kInvalidEntityId;
        std::uint32_t studio_id = kInvalidEntityId;
        std::uint32_t director_id = kInvalidEntityId;
        std::uint32_t lead_actor_id = kInvalidEntityId;
        std::uint32_t release_year = 0U;
    };

    struct CinemaScreen
    {
        std::uint32_t id = kInvalidEntityId;
        std::uint32_t market_id = kInvalidEntityId;
        std::uint32_t seating_capacity = 0U;
    };
}

#endif
