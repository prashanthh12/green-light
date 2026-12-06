#ifndef GREENLIGHT_APPLICATION_WORLD_WORLD_FINGERPRINT_H
#define GREENLIGHT_APPLICATION_WORLD_WORLD_FINGERPRINT_H

#include "../../domain/world/world.h"

#include <cstdint>

namespace greenlight::application::world
{
    /**
     * Computes a deterministic 64-bit FNV-1a fingerprint over collection
     * counts and all explicit entity fields in canonical order:
     * markets -> studios -> actors -> directors -> movies -> screens.
     *
     * Every fixed-width integer field is mixed in little-endian byte order
     * using unsigned arithmetic, independent of struct padding, pointers,
     * or platform-specific std::hash implementations.
     */
    std::uint64_t compute_world_fingerprint(
        const domain::world::World& world
    ) noexcept;
}

#endif
