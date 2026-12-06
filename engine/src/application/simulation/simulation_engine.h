#ifndef GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_ENGINE_H
#define GREENLIGHT_APPLICATION_SIMULATION_SIMULATION_ENGINE_H

#include "../../core/random/random_engine.h"
#include "../../domain/world/world.h"
#include "simulation_config.h"
#include "simulation_state.h"

#include <cstdint>
#include <string>

namespace greenlight::application::simulation
{
    /**
     * Deterministic single-threaded autonomous studio simulation prototype.
     */
    class SimulationEngine
    {
    public:
        SimulationEngine(
            const domain::world::World& world,
            const SimulationConfig& config,
            std::uint32_t seed
        );

        bool is_initialized() const noexcept;
        const std::string& init_error() const noexcept;

        const SimulationConfig& config() const noexcept;
        const SimulationState& state() const noexcept;
        const core::random::RandomEngine& rng() const noexcept;

        /**
         * Restores a complete simulation snapshot (runtime state + serialized RNG
         * state). Leaves the existing engine untouched if validation or RNG
         * deserialization fails.
         */
        bool try_restore_snapshot(
            const SimulationState& snapshot_state,
            const SimulationConfig& snapshot_config,
            const std::vector<std::uint8_t>& rng_state_bytes,
            std::string* error_message = nullptr
        );

        bool advance_days(std::uint64_t days, std::string* error_message = nullptr);

        bool try_initiate_production_explicit(
            std::size_t studio_index,
            std::uint32_t director_id,
            std::uint32_t lead_actor_id,
            std::int64_t cost,
            std::string* error_message = nullptr
        );

        static bool try_apply_expense(
            domain::studio::StudioRuntime& studio,
            std::int64_t cost,
            std::int64_t& global_total_expenses,
            std::string* error_message = nullptr
        ) noexcept;

        bool validate_invariants(std::string* error_message = nullptr) const;

    private:
        void advance_single_day();
        void advance_active_productions();
        void evaluate_autonomous_studios();

        bool pick_available_actor(std::uint32_t& out_actor_id) noexcept;
        bool pick_available_director(std::uint32_t& out_director_id) noexcept;
        void release_talent(
            std::uint32_t director_id,
            std::uint32_t lead_actor_id,
            std::uint64_t production_id
        ) noexcept;

        void record_event(const core::simulation::SimulationEvent& event);

        SimulationConfig config_;
        core::random::RandomEngine rng_;
        SimulationState state_;
        bool initialized_ = false;
        std::string init_error_;
    };
}

#endif
