#ifndef GREENLIGHT_DOMAIN_WORLD_WORLD_CONFIG_H
#define GREENLIGHT_DOMAIN_WORLD_WORLD_CONFIG_H

#include "world_entities.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

namespace greenlight::domain::world
{
    /**
     * Configuration for procedural cinema world generation.
     */
    struct WorldConfig
    {
        std::uint32_t market_count = 0U;
        std::uint32_t studio_count = 0U;
        std::uint32_t actor_count = 0U;
        std::uint32_t director_count = 0U;
        std::uint32_t movie_count = 0U;
        std::uint32_t screen_count = 0U;

        static constexpr WorldConfig mvp() noexcept
        {
            return WorldConfig{
                .market_count = 5U,
                .studio_count = 25U,
                .actor_count = 200U,
                .director_count = 50U,
                .movie_count = 500U,
                .screen_count = 1000U
            };
        }

        static constexpr WorldConfig medium() noexcept
        {
            return WorldConfig{
                .market_count = 25U,
                .studio_count = 100U,
                .actor_count = 1000U,
                .director_count = 200U,
                .movie_count = 5000U,
                .screen_count = 20000U
            };
        }

        static constexpr WorldConfig stress() noexcept
        {
            return WorldConfig{
                .market_count = 195U,
                .studio_count = 500U,
                .actor_count = 5000U,
                .director_count = 1000U,
                .movie_count = 25000U,
                .screen_count = 200000U
            };
        }

        constexpr std::uint64_t total_entities() const noexcept
        {
            return static_cast<std::uint64_t>(market_count) +
                   static_cast<std::uint64_t>(studio_count) +
                   static_cast<std::uint64_t>(actor_count) +
                   static_cast<std::uint64_t>(director_count) +
                   static_cast<std::uint64_t>(movie_count) +
                   static_cast<std::uint64_t>(screen_count);
        }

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

            const bool has_market_dependents =
                studio_count > 0U ||
                actor_count > 0U ||
                director_count > 0U ||
                screen_count > 0U;

            if (has_market_dependents && market_count == 0U)
            {
                return fail("market_count must be > 0 when dependent entities are requested.");
            }

            if (movie_count > 0U &&
                (studio_count == 0U || director_count == 0U || actor_count == 0U))
            {
                return fail("studio_count, director_count, and actor_count must be > 0 when movie_count > 0.");
            }

            auto check_alloc = [](std::uint32_t count, std::size_t elem_size) noexcept -> bool
            {
                return static_cast<std::size_t>(count) <=
                       (std::numeric_limits<std::size_t>::max() / elem_size);
            };

            if (!check_alloc(market_count, sizeof(Market)) ||
                !check_alloc(studio_count, sizeof(Studio)) ||
                !check_alloc(actor_count, sizeof(Actor)) ||
                !check_alloc(director_count, sizeof(Director)) ||
                !check_alloc(movie_count, sizeof(Movie)) ||
                !check_alloc(screen_count, sizeof(CinemaScreen)))
            {
                return fail("Requested entity count exceeds safe allocation size.");
            }

            return true;
        }
    };
}

#endif
