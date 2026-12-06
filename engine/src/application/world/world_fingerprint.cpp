#include "world_fingerprint.h"

#include <cstdint>

namespace greenlight::application::world
{
    namespace
    {
        inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
        inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

        inline void mix_byte(std::uint64_t& hash, std::uint8_t byte) noexcept
        {
            hash ^= static_cast<std::uint64_t>(byte);
            hash *= kFnvPrime;
        }

        inline void mix_u32(std::uint64_t& hash, std::uint32_t value) noexcept
        {
            for (int shift = 0; shift < 32; shift += 8)
            {
                mix_byte(hash, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
            }
        }

        inline void mix_u64(std::uint64_t& hash, std::uint64_t value) noexcept
        {
            for (int shift = 0; shift < 64; shift += 8)
            {
                mix_byte(hash, static_cast<std::uint8_t>((value >> shift) & 0xFFULL));
            }
        }

        inline void mix_i64(std::uint64_t& hash, std::int64_t value) noexcept
        {
            mix_u64(hash, static_cast<std::uint64_t>(value));
        }
    }

    std::uint64_t compute_world_fingerprint(
        const domain::world::World& world
    ) noexcept
    {
        std::uint64_t hash = kFnvOffsetBasis;

        // Mix collection counts first so empty/repartitioned collections differ.
        mix_u64(hash, static_cast<std::uint64_t>(world.markets.size()));
        mix_u64(hash, static_cast<std::uint64_t>(world.studios.size()));
        mix_u64(hash, static_cast<std::uint64_t>(world.actors.size()));
        mix_u64(hash, static_cast<std::uint64_t>(world.directors.size()));
        mix_u64(hash, static_cast<std::uint64_t>(world.movies.size()));
        mix_u64(hash, static_cast<std::uint64_t>(world.screens.size()));

        for (const auto& market : world.markets)
        {
            mix_u32(hash, market.id);
            mix_u32(hash, market.demand);
        }

        for (const auto& studio : world.studios)
        {
            mix_u32(hash, studio.id);
            mix_u32(hash, studio.market_id);
            mix_i64(hash, studio.cash);
        }

        for (const auto& actor : world.actors)
        {
            mix_u32(hash, actor.id);
            mix_u32(hash, actor.market_id);
            mix_u32(hash, actor.skill);
            mix_u32(hash, actor.popularity);
        }

        for (const auto& director : world.directors)
        {
            mix_u32(hash, director.id);
            mix_u32(hash, director.market_id);
            mix_u32(hash, director.skill);
            mix_u32(hash, director.popularity);
        }

        for (const auto& movie : world.movies)
        {
            mix_u32(hash, movie.id);
            mix_u32(hash, movie.studio_id);
            mix_u32(hash, movie.director_id);
            mix_u32(hash, movie.lead_actor_id);
            mix_u32(hash, movie.release_year);
        }

        for (const auto& screen : world.screens)
        {
            mix_u32(hash, screen.id);
            mix_u32(hash, screen.market_id);
            mix_u32(hash, screen.seating_capacity);
        }

        return hash;
    }
}
