#include "simulation_engine.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace greenlight::application::simulation
{
    SimulationEngine::SimulationEngine(
        const domain::world::World& world,
        const SimulationConfig& config,
        std::uint32_t seed
    )
        : config_(config), rng_(seed)
    {
        if (!config_.is_valid(&init_error_))
        {
            return;
        }

        if (world.studios.empty() || world.actors.empty() || world.directors.empty())
        {
            init_error_ = "World must contain at least one studio, actor, and director.";
            return;
        }

        state_.studios.reserve(world.studios.size());
        for (const auto& world_studio : world.studios)
        {
            if (world_studio.id == 0U || world_studio.cash < 0LL)
            {
                init_error_ = "World contains invalid studio ID or negative cash.";
                return;
            }

            domain::studio::StudioRuntime runtime;
            runtime.studio_id = world_studio.id;
            runtime.initial_cash = world_studio.cash;
            runtime.available_cash = world_studio.cash;
            runtime.production_capacity = config_.max_concurrent_productions_per_studio;
            runtime.active_production_ids.reserve(config_.max_concurrent_productions_per_studio);
            state_.studios.push_back(std::move(runtime));
        }

        // Sort studios by studio_id to guarantee stable processing order.
        std::sort(
            state_.studios.begin(),
            state_.studios.end(),
            [](const auto& a, const auto& b)
            {
                return a.studio_id < b.studio_id;
            }
        );

        state_.actor_reservations.assign(world.actors.size(), 0ULL);
        state_.director_reservations.assign(world.directors.size(), 0ULL);
        state_.free_actor_count = static_cast<std::uint32_t>(world.actors.size());
        state_.free_director_count = static_cast<std::uint32_t>(world.directors.size());

        const std::size_t expected_max_active =
            state_.studios.size() * config_.max_concurrent_productions_per_studio;
        state_.active_productions.reserve(expected_max_active);

        if (config_.max_retained_events > 0U)
        {
            state_.retained_events.reserve(config_.max_retained_events);
        }

        initialized_ = true;
    }

    bool SimulationEngine::is_initialized() const noexcept
    {
        return initialized_;
    }

    const std::string& SimulationEngine::init_error() const noexcept
    {
        return init_error_;
    }

    const SimulationConfig& SimulationEngine::config() const noexcept
    {
        return config_;
    }

    const SimulationState& SimulationEngine::state() const noexcept
    {
        return state_;
    }

    const core::random::RandomEngine& SimulationEngine::rng() const noexcept
    {
        return rng_;
    }

    bool SimulationEngine::try_restore_snapshot(
        const SimulationState& snapshot_state,
        const SimulationConfig& snapshot_config,
        const std::vector<std::uint8_t>& rng_state_bytes,
        std::string* error_message
    )
    {
        if (!snapshot_config.is_valid(error_message))
        {
            return false;
        }

        core::random::RandomEngine restored_rng(0U);
        if (!restored_rng.restore_state(rng_state_bytes, error_message))
        {
            return false;
        }

        // Copy inputs first so aliasing (e.g. passing this->state()) is safe.
        SimulationConfig next_config = snapshot_config;
        SimulationState next_state = snapshot_state;

        SimulationConfig prev_config = config_;
        core::random::RandomEngine prev_rng = rng_;
        SimulationState prev_state = std::move(state_);
        bool prev_init = initialized_;

        config_ = next_config;
        rng_ = restored_rng;
        state_ = std::move(next_state);
        initialized_ = true;

        if (!validate_invariants(error_message))
        {
            config_ = prev_config;
            rng_ = prev_rng;
            state_ = std::move(prev_state);
            initialized_ = prev_init;
            return false;
        }

        return true;
    }

    bool SimulationEngine::advance_days(
        std::uint64_t days,
        std::string* error_message
    )
    {
        if (!initialized_)
        {
            if (error_message != nullptr)
            {
                *error_message = "SimulationEngine is not initialized.";
            }
            return false;
        }

        if (!state_.clock.try_advance_days(days, error_message))
        {
            return false;
        }

        // Undo clock increment if we want day-by-day clock tracking; instead,
        // track day step-by-step from current_day - days + 1 .. current_day.
        const std::uint64_t end_day = state_.clock.current_day();
        const std::uint64_t start_day = end_day - days + 1ULL;

        // Temporarily restore clock and advance 1 day per step so events see exact day.
        state_.clock = core::calendar::SimulationClock(start_day - 1ULL);
        for (std::uint64_t step = 0ULL; step < days; ++step)
        {
            if (!state_.clock.try_advance_days(1ULL, error_message))
            {
                return false;
            }
            advance_single_day();
        }

        return true;
    }

    bool SimulationEngine::try_apply_expense(
        domain::studio::StudioRuntime& studio,
        std::int64_t cost,
        std::int64_t& global_total_expenses,
        std::string* error_message
    ) noexcept
    {
        auto fail = [&](const char* msg) -> bool
        {
            if (error_message != nullptr)
            {
                *error_message = msg;
            }
            return false;
        };

        if (cost <= 0LL)
        {
            return fail("Expense cost must be positive.");
        }
        if (studio.available_cash < cost)
        {
            return fail("Insufficient studio funds.");
        }
        if (studio.total_expenses > std::numeric_limits<std::int64_t>::max() - cost)
        {
            return fail("Studio total_expenses integer overflow.");
        }
        if (global_total_expenses > std::numeric_limits<std::int64_t>::max() - cost)
        {
            return fail("Global total_expenses integer overflow.");
        }

        studio.available_cash -= cost;
        studio.total_expenses += cost;
        studio.transaction_count += 1ULL;
        global_total_expenses += cost;
        return true;
    }

    bool SimulationEngine::try_initiate_production_explicit(
        std::size_t studio_index,
        std::uint32_t director_id,
        std::uint32_t lead_actor_id,
        std::int64_t cost,
        std::string* error_message
    )
    {
        auto fail = [&](const char* msg) -> bool
        {
            state_.metrics.rejected_initiations += 1ULL;
            if (error_message != nullptr)
            {
                *error_message = msg;
            }
            return false;
        };

        if (!initialized_)
        {
            return fail("SimulationEngine is not initialized.");
        }
        if (studio_index >= state_.studios.size())
        {
            return fail("Invalid studio index.");
        }

        auto& studio = state_.studios[studio_index];
        if (studio.active_production_ids.size() >= studio.production_capacity)
        {
            return fail("Studio production capacity reached.");
        }

        if (director_id == 0U ||
            static_cast<std::size_t>(director_id) > state_.director_reservations.size())
        {
            return fail("Invalid director_id.");
        }
        if (lead_actor_id == 0U ||
            static_cast<std::size_t>(lead_actor_id) > state_.actor_reservations.size())
        {
            return fail("Invalid lead_actor_id.");
        }

        const std::size_t dir_idx = static_cast<std::size_t>(director_id - 1U);
        const std::size_t act_idx = static_cast<std::size_t>(lead_actor_id - 1U);

        if (state_.director_reservations[dir_idx] != 0ULL)
        {
            return fail("Director is already reserved.");
        }
        if (state_.actor_reservations[act_idx] != 0ULL)
        {
            return fail("Lead actor is already reserved.");
        }

        if (!try_apply_expense(
                studio,
                cost,
                state_.metrics.total_expenses_recorded,
                error_message))
        {
            state_.metrics.rejected_initiations += 1ULL;
            return false;
        }

        const std::uint64_t prod_id = state_.next_production_id++;
        const std::uint64_t current_day = state_.clock.current_day();

        state_.director_reservations[dir_idx] = prod_id;
        state_.actor_reservations[act_idx] = prod_id;
        state_.free_director_count -= 1U;
        state_.free_actor_count -= 1U;

        domain::production::ProductionProject project;
        project.id = prod_id;
        project.studio_id = studio.studio_id;
        project.director_id = director_id;
        project.lead_actor_id = lead_actor_id;
        project.stage = domain::production::ProductionStage::PreProduction;
        project.stage_days_remaining = config_.pre_production_days;
        project.start_day = current_day;
        project.budget_cost = cost;

        state_.active_productions.push_back(project);
        studio.active_production_ids.push_back(prod_id);

        state_.metrics.productions_initiated += 1ULL;
        state_.metrics.expenses_recorded_count += 1ULL;

        record_event(core::simulation::SimulationEvent{
            .day = current_day,
            .kind = core::simulation::SimulationEventKind::ProductionInitiated,
            .studio_id = studio.studio_id,
            .production_id = prod_id,
            .amount = 0LL,
            .stage = domain::production::ProductionStage::PreProduction
        });

        record_event(core::simulation::SimulationEvent{
            .day = current_day,
            .kind = core::simulation::SimulationEventKind::ExpenseRecorded,
            .studio_id = studio.studio_id,
            .production_id = prod_id,
            .amount = cost,
            .stage = domain::production::ProductionStage::PreProduction
        });

        return true;
    }

    void SimulationEngine::advance_single_day()
    {
        advance_active_productions();
        evaluate_autonomous_studios();
    }

    void SimulationEngine::advance_active_productions()
    {
        const std::uint64_t current_day = state_.clock.current_day();
        std::size_t write_idx = 0U;

        for (std::size_t i = 0U; i < state_.active_productions.size(); ++i)
        {
            auto& prod = state_.active_productions[i];

            if (prod.stage_days_remaining > 0U)
            {
                prod.stage_days_remaining -= 1U;
            }

            bool completed = false;
            if (prod.stage_days_remaining == 0U)
            {
                if (prod.stage == domain::production::ProductionStage::PreProduction)
                {
                    prod.stage = domain::production::ProductionStage::Shooting;
                    prod.stage_days_remaining = config_.shooting_days;
                    record_event(core::simulation::SimulationEvent{
                        .day = current_day,
                        .kind = core::simulation::SimulationEventKind::ProductionStageChanged,
                        .studio_id = prod.studio_id,
                        .production_id = prod.id,
                        .amount = 0LL,
                        .stage = prod.stage
                    });
                }
                else if (prod.stage == domain::production::ProductionStage::Shooting)
                {
                    prod.stage = domain::production::ProductionStage::PostProduction;
                    prod.stage_days_remaining = config_.post_production_days;
                    record_event(core::simulation::SimulationEvent{
                        .day = current_day,
                        .kind = core::simulation::SimulationEventKind::ProductionStageChanged,
                        .studio_id = prod.studio_id,
                        .production_id = prod.id,
                        .amount = 0LL,
                        .stage = prod.stage
                    });
                }
                else if (prod.stage == domain::production::ProductionStage::PostProduction)
                {
                    prod.stage = domain::production::ProductionStage::ReadyForRelease;
                    prod.completion_day = current_day;
                    completed = true;
                }
            }

            if (completed)
            {
                release_talent(prod.director_id, prod.lead_actor_id, prod.id);

                // Studio IDs are sequential 1..N in sorted order; use binary search if sparse.
                if (prod.studio_id > 0U &&
                    static_cast<std::size_t>(prod.studio_id) <= state_.studios.size() &&
                    state_.studios[static_cast<std::size_t>(prod.studio_id - 1U)].studio_id == prod.studio_id)
                {
                    auto& studio = state_.studios[static_cast<std::size_t>(prod.studio_id - 1U)];
                    auto& ids = studio.active_production_ids;
                    ids.erase(std::remove(ids.begin(), ids.end(), prod.id), ids.end());
                    studio.completed_production_count += 1U;
                }

                state_.metrics.productions_completed += 1ULL;
                state_.completed_productions.push_back(prod);

                record_event(core::simulation::SimulationEvent{
                    .day = current_day,
                    .kind = core::simulation::SimulationEventKind::ProductionCompleted,
                    .studio_id = prod.studio_id,
                    .production_id = prod.id,
                    .amount = 0LL,
                    .stage = domain::production::ProductionStage::ReadyForRelease
                });
            }
            else
            {
                if (write_idx != i)
                {
                    state_.active_productions[write_idx] = std::move(prod);
                }
                ++write_idx;
            }
        }

        state_.active_productions.resize(write_idx);
    }

    void SimulationEngine::evaluate_autonomous_studios()
    {
        for (std::size_t idx = 0U; idx < state_.studios.size(); ++idx)
        {
            state_.metrics.studio_decisions_processed += 1ULL;
            const auto& studio = state_.studios[idx];

            if (studio.active_production_ids.size() >= studio.production_capacity ||
                studio.available_cash < config_.min_production_cost ||
                state_.free_actor_count == 0U ||
                state_.free_director_count == 0U)
            {
                continue;
            }

            std::uint32_t roll = 0U;
            if (!rng_.try_next_u32(1U, 100U, roll))
            {
                continue;
            }

            if (roll > config_.initiation_probability_percent)
            {
                continue;
            }

            std::int64_t cost = 0LL;
            if (!rng_.try_next_i64(
                    config_.min_production_cost,
                    config_.max_production_cost,
                    cost))
            {
                continue;
            }

            if (studio.available_cash < cost)
            {
                state_.metrics.rejected_initiations += 1ULL;
                continue;
            }

            std::uint32_t director_id = 0U;
            std::uint32_t actor_id = 0U;
            if (!pick_available_director(director_id) ||
                !pick_available_actor(actor_id))
            {
                state_.metrics.rejected_initiations += 1ULL;
                continue;
            }

            try_initiate_production_explicit(idx, director_id, actor_id, cost, nullptr);
        }
    }

    bool SimulationEngine::pick_available_actor(std::uint32_t& out_actor_id) noexcept
    {
        if (state_.free_actor_count == 0U || state_.actor_reservations.empty())
        {
            return false;
        }

        const std::size_t count = state_.actor_reservations.size();
        std::uint32_t start = 0U;
        if (!rng_.try_next_u32(0U, static_cast<std::uint32_t>(count - 1U), start))
        {
            return false;
        }

        for (std::size_t offset = 0U; offset < count; ++offset)
        {
            const std::size_t idx = (static_cast<std::size_t>(start) + offset) % count;
            if (state_.actor_reservations[idx] == 0ULL)
            {
                out_actor_id = static_cast<std::uint32_t>(idx + 1U);
                return true;
            }
        }
        return false;
    }

    bool SimulationEngine::pick_available_director(std::uint32_t& out_director_id) noexcept
    {
        if (state_.free_director_count == 0U || state_.director_reservations.empty())
        {
            return false;
        }

        const std::size_t count = state_.director_reservations.size();
        std::uint32_t start = 0U;
        if (!rng_.try_next_u32(0U, static_cast<std::uint32_t>(count - 1U), start))
        {
            return false;
        }

        for (std::size_t offset = 0U; offset < count; ++offset)
        {
            const std::size_t idx = (static_cast<std::size_t>(start) + offset) % count;
            if (state_.director_reservations[idx] == 0ULL)
            {
                out_director_id = static_cast<std::uint32_t>(idx + 1U);
                return true;
            }
        }
        return false;
    }

    void SimulationEngine::release_talent(
        std::uint32_t director_id,
        std::uint32_t lead_actor_id,
        std::uint64_t production_id
    ) noexcept
    {
        if (director_id > 0U &&
            static_cast<std::size_t>(director_id) <= state_.director_reservations.size())
        {
            auto& slot = state_.director_reservations[static_cast<std::size_t>(director_id - 1U)];
            if (slot == production_id)
            {
                slot = 0ULL;
                state_.free_director_count += 1U;
            }
        }

        if (lead_actor_id > 0U &&
            static_cast<std::size_t>(lead_actor_id) <= state_.actor_reservations.size())
        {
            auto& slot = state_.actor_reservations[static_cast<std::size_t>(lead_actor_id - 1U)];
            if (slot == production_id)
            {
                slot = 0ULL;
                state_.free_actor_count += 1U;
            }
        }
    }

    void SimulationEngine::record_event(const core::simulation::SimulationEvent& event)
    {
        state_.metrics.events_processed += 1ULL;

        if (config_.max_retained_events == 0U)
        {
            return;
        }

        if (state_.retained_events.size() < config_.max_retained_events)
        {
            state_.retained_events.push_back(event);
        }
        else
        {
            state_.retained_events[state_.event_write_cursor] = event;
            state_.event_write_cursor =
                (state_.event_write_cursor + 1U) % config_.max_retained_events;
        }
    }

    bool SimulationEngine::validate_invariants(std::string* error_message) const
    {
        auto fail = [&](const char* msg) -> bool
        {
            if (error_message != nullptr)
            {
                *error_message = msg;
            }
            return false;
        };

        std::int64_t sum_studio_expenses = 0LL;
        std::uint64_t sum_studio_completed = 0ULL;
        std::uint64_t sum_studio_active = 0ULL;

        for (const auto& studio : state_.studios)
        {
            if (studio.available_cash < 0LL || studio.total_expenses < 0LL)
            {
                return fail("Negative studio cash or expenses.");
            }
            if (studio.initial_cash - studio.available_cash != studio.total_expenses)
            {
                return fail("Studio cash delta does not match total_expenses.");
            }
            if (studio.active_production_ids.size() > studio.production_capacity)
            {
                return fail("Studio exceeded production capacity.");
            }
            sum_studio_expenses += studio.total_expenses;
            sum_studio_completed += studio.completed_production_count;
            sum_studio_active += studio.active_production_ids.size();
        }

        if (sum_studio_expenses != state_.metrics.total_expenses_recorded)
        {
            return fail("Global expenses mismatch.");
        }
        if (sum_studio_active != state_.active_productions.size())
        {
            return fail("Active production count mismatch.");
        }
        if (sum_studio_completed != state_.completed_productions.size() ||
            sum_studio_completed != state_.metrics.productions_completed)
        {
            return fail("Completed production count mismatch.");
        }
        if (state_.metrics.productions_initiated !=
            state_.active_productions.size() + state_.completed_productions.size())
        {
            return fail("Initiated != active + completed.");
        }

        std::uint32_t reserved_actors = 0U;
        for (const auto prod_id : state_.actor_reservations)
        {
            if (prod_id != 0ULL) ++reserved_actors;
        }
        std::uint32_t reserved_directors = 0U;
        for (const auto prod_id : state_.director_reservations)
        {
            if (prod_id != 0ULL) ++reserved_directors;
        }

        if (reserved_actors != state_.active_productions.size() ||
            reserved_directors != state_.active_productions.size())
        {
            return fail("Talent reservation count does not match active productions.");
        }

        return true;
    }
}
