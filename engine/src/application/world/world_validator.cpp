#include "world_validator.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace greenlight::application::world
{
    namespace
    {
        template <typename T>
        constexpr bool in_range(T value, T min_val, T max_val) noexcept
        {
            return value >= min_val && value <= max_val;
        }

        template <typename Entity>
        bool collect_unique_valid_ids(
            const std::vector<Entity>& entities,
            const char* entity_name,
            std::vector<std::uint32_t>& out_sorted_ids,
            std::string& out_error
        )
        {
            out_sorted_ids.clear();
            out_sorted_ids.reserve(entities.size());

            for (const auto& entity : entities)
            {
                if (entity.id == domain::world::kInvalidEntityId)
                {
                    out_error = std::string(entity_name) + " contains invalid ID 0.";
                    return false;
                }
                out_sorted_ids.push_back(entity.id);
            }

            std::sort(out_sorted_ids.begin(), out_sorted_ids.end());
            if (std::adjacent_find(out_sorted_ids.begin(), out_sorted_ids.end()) !=
                out_sorted_ids.end())
            {
                out_error = std::string(entity_name) + " contains duplicate IDs.";
                return false;
            }

            return true;
        }

        bool id_exists(
            const std::vector<std::uint32_t>& sorted_ids,
            std::uint32_t id
        ) noexcept
        {
            return id != domain::world::kInvalidEntityId &&
                   std::binary_search(sorted_ids.begin(), sorted_ids.end(), id);
        }
    }

    ValidationResult validate_world(
        const domain::world::World& world,
        const domain::world::WorldConfig& expected_config
    )
    {
        ValidationResult result;

        if (!expected_config.is_valid(&result.error))
        {
            return result;
        }

        if (world.markets.size() != expected_config.market_count ||
            world.studios.size() != expected_config.studio_count ||
            world.actors.size() != expected_config.actor_count ||
            world.directors.size() != expected_config.director_count ||
            world.movies.size() != expected_config.movie_count ||
            world.screens.size() != expected_config.screen_count)
        {
            result.error = "World entity counts do not match expected configuration.";
            return result;
        }

        std::vector<std::uint32_t> market_ids;
        std::vector<std::uint32_t> studio_ids;
        std::vector<std::uint32_t> actor_ids;
        std::vector<std::uint32_t> director_ids;
        std::vector<std::uint32_t> movie_ids;
        std::vector<std::uint32_t> screen_ids;

        if (!collect_unique_valid_ids(world.markets, "Market", market_ids, result.error) ||
            !collect_unique_valid_ids(world.studios, "Studio", studio_ids, result.error) ||
            !collect_unique_valid_ids(world.actors, "Actor", actor_ids, result.error) ||
            !collect_unique_valid_ids(world.directors, "Director", director_ids, result.error) ||
            !collect_unique_valid_ids(world.movies, "Movie", movie_ids, result.error) ||
            !collect_unique_valid_ids(world.screens, "CinemaScreen", screen_ids, result.error))
        {
            return result;
        }

        for (const auto& market : world.markets)
        {
            if (!in_range(
                    market.demand,
                    domain::world::kMinMarketDemand,
                    domain::world::kMaxMarketDemand))
            {
                result.error = "Market demand out of range.";
                return result;
            }
        }

        for (const auto& studio : world.studios)
        {
            if (!id_exists(market_ids, studio.market_id))
            {
                result.error = "Studio references invalid market_id.";
                return result;
            }
            if (!in_range(
                    studio.cash,
                    domain::world::kMinStudioCash,
                    domain::world::kMaxStudioCash))
            {
                result.error = "Studio cash out of range.";
                return result;
            }
        }

        for (const auto& actor : world.actors)
        {
            if (!id_exists(market_ids, actor.market_id))
            {
                result.error = "Actor references invalid market_id.";
                return result;
            }
            if (!in_range(
                    actor.skill,
                    domain::world::kMinTalentSkill,
                    domain::world::kMaxTalentSkill) ||
                !in_range(
                    actor.popularity,
                    domain::world::kMinTalentPopularity,
                    domain::world::kMaxTalentPopularity))
            {
                result.error = "Actor attributes out of range.";
                return result;
            }
        }

        for (const auto& director : world.directors)
        {
            if (!id_exists(market_ids, director.market_id))
            {
                result.error = "Director references invalid market_id.";
                return result;
            }
            if (!in_range(
                    director.skill,
                    domain::world::kMinTalentSkill,
                    domain::world::kMaxTalentSkill) ||
                !in_range(
                    director.popularity,
                    domain::world::kMinTalentPopularity,
                    domain::world::kMaxTalentPopularity))
            {
                result.error = "Director attributes out of range.";
                return result;
            }
        }

        for (const auto& movie : world.movies)
        {
            if (!id_exists(studio_ids, movie.studio_id))
            {
                result.error = "Movie references invalid studio_id.";
                return result;
            }
            if (!id_exists(director_ids, movie.director_id))
            {
                result.error = "Movie references invalid director_id.";
                return result;
            }
            if (!id_exists(actor_ids, movie.lead_actor_id))
            {
                result.error = "Movie references invalid lead_actor_id.";
                return result;
            }
            if (!in_range(
                    movie.release_year,
                    domain::world::kMinHistoricalReleaseYear,
                    domain::world::kMaxHistoricalReleaseYear))
            {
                result.error = "Movie release_year out of range.";
                return result;
            }
        }

        for (const auto& screen : world.screens)
        {
            if (!id_exists(market_ids, screen.market_id))
            {
                result.error = "CinemaScreen references invalid market_id.";
                return result;
            }
            if (!in_range(
                    screen.seating_capacity,
                    domain::world::kMinScreenCapacity,
                    domain::world::kMaxScreenCapacity))
            {
                result.error = "CinemaScreen seating_capacity out of range.";
                return result;
            }
        }

        result.valid = true;
        return result;
    }
}
