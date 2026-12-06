#ifndef GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_FINGERPRINT_H
#define GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_FINGERPRINT_H

#include "simulation_engine.h"

#include <cstdint>

namespace greenlight::application::simulation
{
    /**
     * Fingerprint format version.
     * v1: Initial T1.3 fingerprint (included initial RNG seed only).
     * v2: T1.3.1 hardened fingerprint (includes full PRNG state, SimulationConfig,
     *     free talent counts, event buffer cursor, and retained events).
     */
    inline constexpr std::uint32_t kSimulationFingerprintVersion = 2U;

    /**
     * Computes a deterministic 64-bit FNV-1a fingerprint over the complete
     * simulation state: fingerprint version, clock, config, next_production_id,
     * full PRNG state fingerprint, metrics, studios, active/completed productions,
     * talent reservations, and retained events.
     */
    std::uint64_t compute_simulation_fingerprint(
        const SimulationEngine& engine
    ) noexcept;
}

#endif
