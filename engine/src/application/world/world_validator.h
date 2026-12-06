#ifndef GREENLIGHT_APPLICATION_WORLD_WORLD_VALIDATOR_H
#define GREENLIGHT_APPLICATION_WORLD_WORLD_VALIDATOR_H

#include "../../domain/world/world.h"
#include "../../domain/world/world_config.h"

#include <string>

namespace greenlight::application::world
{
    struct ValidationResult
    {
        bool valid = false;
        std::string error;
    };

    /**
     * Validates a generated or loaded world against expected counts,
     * unique non-zero IDs, referential integrity, and attribute bounds.
     */
    ValidationResult validate_world(
        const domain::world::World& world,
        const domain::world::WorldConfig& expected_config
    );
}

#endif
