#include "world_generator.h"

#include "../../core/random/random_engine.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace greenlight::application::world
{
    namespace
    {
        template <typename Entity>
        bool pick_random_entity_id(
            core::random::RandomEngine& rng,
            const std::vector<Entity>& entities,
            std::uint32_t& out_id
        ) noexcept
        {
            if (entities.empty())
            {
                return false;
            }

            std::uint32_t index = 0U;
            const std::uint32_t max_index =
                static_cast<std::uint32_t>(entities.size() - 1U);
            if (!rng.try_next_u32(0U, max_index, index))
            {
                return false;
            }

            out_id = entities[static_cast<std::size_t>(index)].id;
            return true;
        }
    }

    GenerationResult generate_world(
        const domain::world::WorldConfig& config,
        std::uint32_t seed
    )
    {
        GenerationResult result;
        if (!config.is_valid(&result.error))
        {
            return result;
        }

        core::random::RandomEngine rng(seed);
        auto& world = result.world;

        world.markets.reserve(config.market_count);
        world.studios.reserve(config.studio_count);
        world.actors.reserve(config.actor_count);
        world.directors.reserve(config.director_count);
        world.movies.reserve(config.movie_count);
        world.screens.reserve(config.screen_count);

        // 1. Cinema markets
        for (std::uint32_t i = 0U; i < config.market_count; ++i)
        {
            std::uint32_t demand = 0U;
            if (!rng.try_next_u32(
                    domain::world::kMinMarketDemand,
                    domain::world::kMaxMarketDemand,
                    demand))
            {
                result.error = "Failed to sample market demand.";
                return result;
            }

            world.markets.push_back(domain::world::Market{
                .id = i + 1U,
                .demand = demand
            });
        }

        // 2. Production houses (studios)
        for (std::uint32_t i = 0U; i < config.studio_count; ++i)
        {
            std::uint32_t market_id = domain::world::kInvalidEntityId;
            std::int64_t cash = 0;

            if (!pick_random_entity_id(rng, world.markets, market_id) ||
                !rng.try_next_i64(
                    domain::world::kMinStudioCash,
                    domain::world::kMaxStudioCash,
                    cash))
            {
                result.error = "Failed to sample studio attributes.";
                return result;
            }

            world.studios.push_back(domain::world::Studio{
                .id = i + 1U,
                .market_id = market_id,
                .cash = cash
            });
        }

        // 3. Actors
        for (std::uint32_t i = 0U; i < config.actor_count; ++i)
        {
            std::uint32_t market_id = domain::world::kInvalidEntityId;
            std::uint32_t skill = 0U;
            std::uint32_t popularity = 0U;

            if (!pick_random_entity_id(rng, world.markets, market_id) ||
                !rng.try_next_u32(
                    domain::world::kMinTalentSkill,
                    domain::world::kMaxTalentSkill,
                    skill) ||
                !rng.try_next_u32(
                    domain::world::kMinTalentPopularity,
                    domain::world::kMaxTalentPopularity,
                    popularity))
            {
                result.error = "Failed to sample actor attributes.";
                return result;
            }

            world.actors.push_back(domain::world::Actor{
                .id = i + 1U,
                .market_id = market_id,
                .skill = skill,
                .popularity = popularity
            });
        }

        // 4. Directors
        for (std::uint32_t i = 0U; i < config.director_count; ++i)
        {
            std::uint32_t market_id = domain::world::kInvalidEntityId;
            std::uint32_t skill = 0U;
            std::uint32_t popularity = 0U;

            if (!pick_random_entity_id(rng, world.markets, market_id) ||
                !rng.try_next_u32(
                    domain::world::kMinTalentSkill,
                    domain::world::kMaxTalentSkill,
                    skill) ||
                !rng.try_next_u32(
                    domain::world::kMinTalentPopularity,
                    domain::world::kMaxTalentPopularity,
                    popularity))
            {
                result.error = "Failed to sample director attributes.";
                return result;
            }

            world.directors.push_back(domain::world::Director{
                .id = i + 1U,
                .market_id = market_id,
                .skill = skill,
                .popularity = popularity
            });
        }

        // 5. Historical movies
        for (std::uint32_t i = 0U; i < config.movie_count; ++i)
        {
            std::uint32_t studio_id = domain::world::kInvalidEntityId;
            std::uint32_t director_id = domain::world::kInvalidEntityId;
            std::uint32_t lead_actor_id = domain::world::kInvalidEntityId;
            std::uint32_t release_year = 0U;

            if (!pick_random_entity_id(rng, world.studios, studio_id) ||
                !pick_random_entity_id(rng, world.directors, director_id) ||
                !pick_random_entity_id(rng, world.actors, lead_actor_id) ||
                !rng.try_next_u32(
                    domain::world::kMinHistoricalReleaseYear,
                    domain::world::kMaxHistoricalReleaseYear,
                    release_year))
            {
                result.error = "Failed to sample movie attributes.";
                return result;
            }

            world.movies.push_back(domain::world::Movie{
                .id = i + 1U,
                .studio_id = studio_id,
                .director_id = director_id,
                .lead_actor_id = lead_actor_id,
                .release_year = release_year
            });
        }

        // 6. Cinema screens
        for (std::uint32_t i = 0U; i < config.screen_count; ++i)
        {
            std::uint32_t market_id = domain::world::kInvalidEntityId;
            std::uint32_t capacity = 0U;

            if (!pick_random_entity_id(rng, world.markets, market_id) ||
                !rng.try_next_u32(
                    domain::world::kMinScreenCapacity,
                    domain::world::kMaxScreenCapacity,
                    capacity))
            {
                result.error = "Failed to sample screen attributes.";
                return result;
            }

            world.screens.push_back(domain::world::CinemaScreen{
                .id = i + 1U,
                .market_id = market_id,
                .seating_capacity = capacity
            });
        }

        result.ok = true;
        return result;
    }
}
