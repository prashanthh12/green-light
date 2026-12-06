#include "simulation_fingerprint.h"

#include <cstdint>

namespace greenlight::application::simulation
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

        inline void mix_production(
            std::uint64_t& hash,
            const domain::production::ProductionProject& p
        ) noexcept
        {
            mix_u64(hash, p.id);
            mix_u32(hash, p.studio_id);
            mix_u32(hash, p.director_id);
            mix_u32(hash, p.lead_actor_id);
            mix_byte(hash, static_cast<std::uint8_t>(p.stage));
            mix_u32(hash, p.stage_days_remaining);
            mix_u64(hash, p.start_day);
            mix_u64(hash, p.completion_day);
            mix_i64(hash, p.budget_cost);
        }
    }

    std::uint64_t compute_simulation_fingerprint(
        const SimulationEngine& engine
    ) noexcept
    {
        std::uint64_t hash = kFnvOffsetBasis;
        const auto& state = engine.state();
        const auto& cfg = engine.config();

        mix_u32(hash, kSimulationFingerprintVersion);
        mix_u64(hash, state.clock.current_day());

        // Simulation configuration
        mix_u32(hash, cfg.max_concurrent_productions_per_studio);
        mix_u32(hash, cfg.initiation_probability_percent);
        mix_i64(hash, cfg.min_production_cost);
        mix_i64(hash, cfg.max_production_cost);
        mix_u32(hash, cfg.pre_production_days);
        mix_u32(hash, cfg.shooting_days);
        mix_u32(hash, cfg.post_production_days);
        mix_u64(hash, static_cast<std::uint64_t>(cfg.max_retained_events));

        // Complete current PRNG state
        mix_u64(hash, engine.rng().state_fingerprint());

        mix_u64(hash, state.next_production_id);

        mix_u64(hash, state.metrics.studio_decisions_processed);
        mix_u64(hash, state.metrics.productions_initiated);
        mix_u64(hash, state.metrics.productions_completed);
        mix_u64(hash, state.metrics.rejected_initiations);
        mix_u64(hash, state.metrics.expenses_recorded_count);
        mix_i64(hash, state.metrics.total_expenses_recorded);
        mix_u64(hash, state.metrics.events_processed);

        mix_u64(hash, static_cast<std::uint64_t>(state.studios.size()));
        for (const auto& studio : state.studios)
        {
            mix_u32(hash, studio.studio_id);
            mix_i64(hash, studio.initial_cash);
            mix_i64(hash, studio.available_cash);
            mix_i64(hash, studio.total_expenses);
            mix_u32(hash, studio.completed_production_count);
            mix_u32(hash, studio.production_capacity);
            mix_u64(hash, studio.transaction_count);
            mix_u64(hash, static_cast<std::uint64_t>(studio.active_production_ids.size()));
            for (const auto prod_id : studio.active_production_ids)
            {
                mix_u64(hash, prod_id);
            }
        }

        mix_u64(hash, static_cast<std::uint64_t>(state.active_productions.size()));
        for (const auto& prod : state.active_productions)
        {
            mix_production(hash, prod);
        }

        mix_u64(hash, static_cast<std::uint64_t>(state.completed_productions.size()));
        for (const auto& prod : state.completed_productions)
        {
            mix_production(hash, prod);
        }

        mix_u32(hash, state.free_actor_count);
        mix_u32(hash, state.free_director_count);

        mix_u64(hash, static_cast<std::uint64_t>(state.actor_reservations.size()));
        for (const auto res : state.actor_reservations)
        {
            mix_u64(hash, res);
        }

        mix_u64(hash, static_cast<std::uint64_t>(state.director_reservations.size()));
        for (const auto res : state.director_reservations)
        {
            mix_u64(hash, res);
        }

        mix_u64(hash, static_cast<std::uint64_t>(state.event_write_cursor));
        mix_u64(hash, static_cast<std::uint64_t>(state.retained_events.size()));
        for (const auto& ev : state.retained_events)
        {
            mix_u64(hash, ev.day);
            mix_byte(hash, static_cast<std::uint8_t>(ev.kind));
            mix_u32(hash, ev.studio_id);
            mix_u64(hash, ev.production_id);
            mix_i64(hash, ev.amount);
            mix_byte(hash, static_cast<std::uint8_t>(ev.stage));
        }

        return hash;
    }
}
