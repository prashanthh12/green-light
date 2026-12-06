#ifndef GREENLIGHT_DOMAIN_WORLD_WORLD_H
#define GREENLIGHT_DOMAIN_WORLD_WORLD_H

#include "world_entities.h"

#include <cstdint>
#include <vector>

namespace greenlight::domain::world
{
    /**
     * Contiguous container for a generated cinema world snapshot.
     */
    struct World
    {
        std::vector<Market> markets;
        std::vector<Studio> studios;
        std::vector<Actor> actors;
        std::vector<Director> directors;
        std::vector<Movie> movies;
        std::vector<CinemaScreen> screens;

        std::uint64_t total_entities() const noexcept
        {
            return static_cast<std::uint64_t>(markets.size()) +
                   static_cast<std::uint64_t>(studios.size()) +
                   static_cast<std::uint64_t>(actors.size()) +
                   static_cast<std::uint64_t>(directors.size()) +
                   static_cast<std::uint64_t>(movies.size()) +
                   static_cast<std::uint64_t>(screens.size());
        }

        std::uint64_t raw_entity_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(markets.size()) * sizeof(Market) +
                   static_cast<std::uint64_t>(studios.size()) * sizeof(Studio) +
                   static_cast<std::uint64_t>(actors.size()) * sizeof(Actor) +
                   static_cast<std::uint64_t>(directors.size()) * sizeof(Director) +
                   static_cast<std::uint64_t>(movies.size()) * sizeof(Movie) +
                   static_cast<std::uint64_t>(screens.size()) * sizeof(CinemaScreen);
        }

        std::uint64_t allocated_capacity_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(markets.capacity()) * sizeof(Market) +
                   static_cast<std::uint64_t>(studios.capacity()) * sizeof(Studio) +
                   static_cast<std::uint64_t>(actors.capacity()) * sizeof(Actor) +
                   static_cast<std::uint64_t>(directors.capacity()) * sizeof(Director) +
                   static_cast<std::uint64_t>(movies.capacity()) * sizeof(Movie) +
                   static_cast<std::uint64_t>(screens.capacity()) * sizeof(CinemaScreen);
        }
    };
}

#endif
