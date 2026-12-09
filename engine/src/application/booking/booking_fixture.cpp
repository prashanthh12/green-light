#include "booking_fixture.h"
#include "../../core/calendar/simulation_clock.h"
#include "../../core/random/random_engine.h"

#include <algorithm>

namespace greenlight::application::booking
{
    namespace
    {
        std::uint32_t compute_screening_weight(
            const domain::world::World& world,
            const domain::exhibition::Screening& s,
            const std::vector<std::uint32_t>& market_demand_by_id,
            const std::vector<std::uint32_t>& movie_pop_by_id,
            DemandIntensity intensity
        ) noexcept
        {
            const std::uint32_t mkt_dem =
                (s.market_id < market_demand_by_id.size()) ? market_demand_by_id[s.market_id] : 50U;
            const std::uint32_t mov_pop =
                (s.movie_id < movie_pop_by_id.size()) ? movie_pop_by_id[s.movie_id] : 50U;
            const std::uint32_t cap_tier = std::max<std::uint32_t>(1U, s.seat_capacity / 50U);

            std::uint32_t base = 10U + mkt_dem + mov_pop + cap_tier * 5U;
            if (intensity == DemandIntensity::Low) base = std::max<std::uint32_t>(1U, base / 2U);
            else if (intensity == DemandIntensity::High) base = base * 2U;
            else if (intensity == DemandIntensity::Saturation) base = base * 3U;
            (void)world;
            return base;
        }
    }

    ScheduleFixtureResult generate_screening_schedule(
        const domain::world::World& world,
        const BookingConfig& config,
        const ScheduleFixtureSpec& spec
    )
    {
        ScheduleFixtureResult result;
        result.available_screens = static_cast<std::uint32_t>(world.screens.size());
        if (world.screens.empty() || world.movies.empty() || world.markets.empty() ||
            spec.participating_screens == 0U || spec.horizon_days == 0U)
        {
            return result;
        }

        const std::uint32_t part_screens = std::min<std::uint32_t>(
            spec.participating_screens, result.available_screens);
        result.participating_screens = part_screens;

        core::random::RandomEngine rng(spec.seed ^ 0x517cc1b7U);

        // Select participating screen indices evenly across world.screens.
        std::vector<std::size_t> selected_screen_indices;
        selected_screen_indices.reserve(part_screens);
        if (part_screens == result.available_screens)
        {
            for (std::size_t i = 0; i < world.screens.size(); ++i)
            {
                selected_screen_indices.push_back(i);
            }
        }
        else
        {
            const std::size_t total = world.screens.size();
            for (std::uint32_t i = 0; i < part_screens; ++i)
            {
                const std::size_t idx =
                    (static_cast<std::size_t>(i) * total) / static_cast<std::size_t>(part_screens);
                selected_screen_indices.push_back(idx);
            }
        }

        const std::size_t total_shows =
            static_cast<std::size_t>(part_screens) *
            static_cast<std::size_t>(config.shows_per_screen_per_day) *
            static_cast<std::size_t>(spec.horizon_days);
        result.screenings.reserve(total_shows);

        const std::int64_t stride = config.screening_duration_minutes + config.turnaround_minutes;
        const std::size_t movie_count = world.movies.size();
        std::uint64_t next_id = 1ULL;

        for (const std::size_t scr_idx : selected_screen_indices)
        {
            const auto& screen = world.screens[scr_idx];

            // Assign base movie deterministically per screen so screenings distribute across catalog.
            std::uint32_t movie_offset = 0U;
            if (!spec.uniform_movie_stress && movie_count > 1U)
            {
                (void)rng.try_next_u32(
                    0U, static_cast<std::uint32_t>(movie_count - 1U), movie_offset);
            }

            std::int64_t screen_price = config.min_ticket_price_minor;
            (void)rng.try_next_i64(
                config.min_ticket_price_minor, config.max_ticket_price_minor, screen_price);

            for (std::uint32_t day = 0U; day < spec.horizon_days; ++day)
            {
                const std::int64_t release_day = config.epoch_release_offset_days + static_cast<std::int64_t>(day);
                const std::int64_t day_base_min = release_day * core::calendar::kMinutesPerDay;

                for (std::uint32_t slot = 0U; slot < config.shows_per_screen_per_day; ++slot)
                {
                    const std::int64_t start_min =
                        day_base_min + config.first_show_minute_of_day + static_cast<std::int64_t>(slot) * stride;
                    const std::int64_t end_min = start_min + config.screening_duration_minutes;
                    const std::int64_t open_min =
                        std::max<std::int64_t>(0LL, start_min - config.advance_booking_window_minutes);

                    const std::size_t assigned_movie_idx = spec.uniform_movie_stress
                        ? 0U
                        : ((static_cast<std::size_t>(movie_offset) + slot + day) % movie_count);

                    domain::exhibition::Screening s;
                    s.id = next_id++;
                    s.movie_id = world.movies[assigned_movie_idx].id;
                    s.screen_id = screen.id;
                    s.market_id = screen.market_id;
                    s.booking_open_minute = open_min;
                    s.start_minute = start_min;
                    s.end_minute = end_min;
                    s.seat_capacity = screen.seating_capacity;
                    s.tickets_sold = 0U;
                    s.ticket_price_minor = screen_price;
                    s.gross_booked_minor = 0LL;
                    s.status = domain::exhibition::ScreeningStatus::Scheduled;
                    result.screenings.push_back(s);
                }
            }
        }

        return result;
    }

    std::vector<domain::exhibition::BookingRequest> generate_booking_requests(
        const domain::world::World& world,
        const std::vector<domain::exhibition::Screening>& screenings,
        const BookingConfig& config,
        const DemandFixtureSpec& spec
    )
    {
        std::vector<domain::exhibition::BookingRequest> requests;
        if (screenings.empty() || spec.request_count == 0U)
        {
            return requests;
        }

        // Lookup lookup arrays for fast integer weight calculation.
        std::uint32_t max_market_id = 0U;
        for (const auto& m : world.markets) max_market_id = std::max(max_market_id, m.id);
        std::vector<std::uint32_t> market_demand(static_cast<std::size_t>(max_market_id) + 1U, 50U);
        for (const auto& m : world.markets) market_demand[m.id] = m.demand;

        std::uint32_t max_actor_id = 0U;
        for (const auto& a : world.actors) max_actor_id = std::max(max_actor_id, a.id);
        std::vector<std::uint32_t> actor_pop(static_cast<std::size_t>(max_actor_id) + 1U, 50U);
        for (const auto& a : world.actors) actor_pop[a.id] = a.popularity;

        std::uint32_t max_movie_id = 0U;
        for (const auto& mv : world.movies) max_movie_id = std::max(max_movie_id, mv.id);
        std::vector<std::uint32_t> movie_pop(static_cast<std::size_t>(max_movie_id) + 1U, 50U);
        for (const auto& mv : world.movies)
        {
            movie_pop[mv.id] = (mv.lead_actor_id < actor_pop.size()) ? actor_pop[mv.lead_actor_id] : 50U;
        }

        const std::size_t pool_count = (spec.hot_screening_pool_limit > 0U &&
                                        spec.hot_screening_pool_limit < screenings.size())
            ? static_cast<std::size_t>(spec.hot_screening_pool_limit)
            : screenings.size();

        // Build cumulative integer weight table across candidate screenings for O(log N) demand pick.
        std::vector<std::uint64_t> prefix_weights;
        prefix_weights.reserve(pool_count);
        std::uint64_t total_weight = 0ULL;
        for (std::size_t i = 0; i < pool_count; ++i)
        {
            const std::uint32_t w = compute_screening_weight(
                world, screenings[i], market_demand, movie_pop, spec.intensity);
            total_weight += static_cast<std::uint64_t>(w);
            prefix_weights.push_back(total_weight);
        }

        core::random::RandomEngine rng(spec.seed);
        requests.reserve(spec.request_count);

        const std::uint32_t min_qty = (spec.intensity == DemandIntensity::Saturation)
            ? std::min<std::uint32_t>(4U, config.max_tickets_per_request)
            : config.min_tickets_per_request;
        const std::uint32_t max_qty = config.max_tickets_per_request;

        for (std::uint32_t i = 0U; i < spec.request_count; ++i)
        {
            std::int64_t draw = 0LL;
            (void)rng.try_next_i64(0LL, static_cast<std::int64_t>(total_weight - 1ULL), draw);
            const auto it = std::upper_bound(
                prefix_weights.begin(), prefix_weights.end(), static_cast<std::uint64_t>(draw));
            const std::size_t s_idx = static_cast<std::size_t>(it - prefix_weights.begin());
            const auto& target = screenings[s_idx < pool_count ? s_idx : 0U];

            std::uint32_t qty = min_qty;
            (void)rng.try_next_u32(min_qty, max_qty, qty);

            std::int64_t req_minute = target.booking_open_minute;
            if (target.start_minute > target.booking_open_minute)
            {
                const std::int64_t span = target.start_minute - target.booking_open_minute;
                if (spec.advance_booking_spread)
                {
                    const std::int64_t clamped_span =
                        std::min<std::int64_t>(span, std::max<std::int64_t>(1LL, spec.advance_span_days) * core::calendar::kMinutesPerDay);
                    const std::int64_t win_start =
                        std::max<std::int64_t>(target.booking_open_minute, target.start_minute - clamped_span);
                    const std::int64_t prog =
                        (static_cast<std::int64_t>(i) * (target.start_minute - win_start)) /
                        static_cast<std::int64_t>(spec.request_count);
                    req_minute = std::min<std::int64_t>(target.start_minute - 1LL, win_start + prog);
                }
                else
                {
                    // Same-day/near-release deterministic minute window cleanly inside [open, start).
                    std::int64_t off = 0LL;
                    const std::int64_t window = std::min<std::int64_t>(span, core::calendar::kMinutesPerDay);
                    const std::int64_t start_floor = target.start_minute - window;
                    (void)rng.try_next_i64(start_floor, target.start_minute - 1LL, off);
                    req_minute = off;
                }
            }

            domain::exhibition::BookingRequest req;
            req.operation_id = static_cast<std::uint64_t>(i) + 1ULL;
            req.screening_id = target.id;
            req.booking_minute = req_minute;
            req.quantity = qty;
            requests.push_back(req);
        }

        // Ensure non-decreasing chronological order with stable tie-breaking on operation_id.
        std::sort(requests.begin(), requests.end(),
                  [](const domain::exhibition::BookingRequest& a,
                     const domain::exhibition::BookingRequest& b) noexcept
                  {
                      if (a.booking_minute != b.booking_minute)
                      {
                          return a.booking_minute < b.booking_minute;
                      }
                      return a.operation_id < b.operation_id;
                  });
        for (std::size_t i = 0; i < requests.size(); ++i)
        {
            requests[i].operation_id = static_cast<std::uint64_t>(i) + 1ULL;
        }

        return requests;
    }
}
