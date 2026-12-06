#ifndef GREENLIGHT_APPLICATION_WORLD_WORLD_GENERATOR_H
#define GREENLIGHT_APPLICATION_WORLD_WORLD_GENERATOR_H

#include "../../domain/world/world.h"
#include "../../domain/world/world_config.h"

#include <cstdint>
#include <string>

namespace greenlight::application::world
{
    struct GenerationResult
    {
        bool ok = false;
        domain::world::World world;
        std::string error;
    };

    /**
     * Procedurally generates a cinema world in dependency order using a
     * deterministic seed.
     */
    GenerationResult generate_world(
        const domain::world::WorldConfig& config,
        std::uint32_t seed
    );
}

#endif
