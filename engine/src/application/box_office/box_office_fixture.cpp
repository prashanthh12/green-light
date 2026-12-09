#include "box_office_fixture.h"
#include "../../core/calendar/simulation_clock.h"
#include "../../core/random/random_engine.h"
#include "../booking/booking_engine.h"

#include <algorithm>
#include <limits>

namespace greenlight::application::box_office
{
    SettlementFixtureResult generate_finalized_settlement_fixture(
        const domain::world::World& world,
        std::uint32_t participating_screens,
        std::uint32_t horizon_days,
        std::uint32_t booking_requests,
        std::uint32_t seed,
        domain::box_office::CurrencyCode currency,
        bool advance_booking_spread
    )
    {
        SettlementFixtureResult res;
        booking::BookingConfig bcfg;
        bcfg.expected_operation_capacity_hint = booking_requests;

        const auto sched = booking::generate_screening_schedule(
            world, bcfg, booking::ScheduleFixtureSpec{participating_screens, horizon_days, seed, false});
        res.available_screens = sched.available_screens;
        res.participating_screens = sched.participating_screens;

        booking::BookingEngine b_eng(world, bcfg);
        b_eng.reserve_capacity(sched.screenings.size(), booking_requests, 64U, 16U);
        if (!b_eng.is_initialized() || !b_eng.try_add_screenings(sched.screenings))
        {
            return res;
        }

        if (booking_requests > 0U && !sched.screenings.empty())
        {
            const auto reqs = booking::generate_booking_requests(
                world, sched.screenings, bcfg,
                booking::DemandFixtureSpec{
                    booking_requests,
                    seed,
                    booking::DemandIntensity::Normal,
                    advance_booking_spread,
                    static_cast<std::int64_t>(std::max<std::uint32_t>(1U, horizon_days)),
                    0U});
            res.booking_requests = reqs.size();
            for (const auto& r : reqs)
            {
                (void)b_eng.process_request(r);
            }
        }

        res.accepted_bookings = b_eng.state().totals.accepted_bookings;
        res.total_booked_gross_minor = b_eng.state().totals.gross_booked_minor;

        const auto& scr_vec = b_eng.state().screenings;
        res.inputs.reserve(scr_vec.size());
        if (!scr_vec.empty())
        {
            res.earliest_start_minute = std::numeric_limits<std::int64_t>::max();
            res.latest_end_minute = 0LL;
            for (const auto& s : scr_vec)
            {
                res.earliest_start_minute = std::min(res.earliest_start_minute, s.start_minute);
                res.latest_end_minute = std::max(res.latest_end_minute, s.end_minute);
                res.inputs.push_back(domain::box_office::make_settlement_input(s, currency, true, s.id));
            }
        }
        return res;
    }

    void generate_rolling_day_settlement_inputs(
        const domain::world::World& world,
        std::int64_t exhibition_day,
        std::uint32_t participating_screens,
        std::uint32_t daily_booking_requests,
        std::uint64_t first_screening_id,
        std::uint32_t seed,
        domain::box_office::CurrencyCode currency,
        std::vector<domain::box_office::FinalizedScreeningInput>& out_day_inputs
    )
    {
        out_day_inputs.clear();
        if (world.screens.empty() || world.movies.empty() || world.markets.empty() ||
            participating_screens == 0U || exhibition_day < 0LL)
        {
            return;
        }

        booking::BookingConfig cfg;
        const std::uint32_t part_screens = std::min<std::uint32_t>(
            participating_screens, static_cast<std::uint32_t>(world.screens.size()));
        const std::size_t shows_today =
            static_cast<std::size_t>(part_screens) * static_cast<std::size_t>(cfg.shows_per_screen_per_day);
        out_day_inputs.reserve(shows_today);

        const std::int64_t day_base = exhibition_day * core::calendar::kMinutesPerDay;
        const std::int64_t stride = cfg.screening_duration_minutes + cfg.turnaround_minutes;
        const std::size_t movie_count = world.movies.size();
        const std::size_t active_window_size = std::min<std::size_t>(movie_count, 40U);
        const std::size_t release_cohort_shift =
            static_cast<std::size_t>((exhibition_day / 7LL) * 5LL) % movie_count;

        core::random::RandomEngine rng(seed ^ static_cast<std::uint32_t>(exhibition_day * 2654435761ULL));

        std::uint64_t sid = first_screening_id;
        for (std::uint32_t i = 0U; i < part_screens; ++i)
        {
            const std::size_t scr_idx =
                (static_cast<std::size_t>(i) * world.screens.size()) / static_cast<std::size_t>(part_screens);
            const auto& scr = world.screens[scr_idx];

            std::int64_t price = cfg.min_ticket_price_minor;
            (void)rng.try_next_i64(cfg.min_ticket_price_minor, cfg.max_ticket_price_minor, price);

            for (std::uint32_t slot = 0U; slot < cfg.shows_per_screen_per_day; ++slot)
            {
                const std::int64_t start_min =
                    day_base + cfg.first_show_minute_of_day + static_cast<std::int64_t>(slot) * stride;
                const std::int64_t end_min = start_min + cfg.screening_duration_minutes;
                const std::size_t active_offset = (i * cfg.shows_per_screen_per_day + slot) % active_window_size;
                const std::size_t mov_idx = (release_cohort_shift + active_offset) % movie_count;

                domain::box_office::FinalizedScreeningInput item;
                item.settlement_id = sid;
                item.screening_id = sid;
                ++sid;
                item.movie_id = world.movies[mov_idx].id;
                item.screen_id = scr.id;
                item.market_id = scr.market_id;
                item.currency = currency;
                item.start_minute = start_min;
                item.end_minute = end_min;
                item.seat_capacity = scr.seating_capacity;
                item.tickets_sold = 0U;
                item.ticket_price_minor = price;
                item.gross_booked_minor = 0LL;
                item.booking_finalized = true;
                item.screening_eligible = true;
                out_day_inputs.push_back(item);
            }
        }

        // Apply deterministic synthetic daily ticket demand directly onto out_day_inputs bounded by capacity.
        const std::uint32_t cap_n = static_cast<std::uint32_t>(out_day_inputs.size());
        for (std::uint32_t r = 0U; r < daily_booking_requests && cap_n > 0U; ++r)
        {
            std::uint32_t target = 0U;
            std::uint32_t qty = 1U;
            (void)rng.try_next_u32(0U, cap_n - 1U, target);
            (void)rng.try_next_u32(cfg.min_tickets_per_request, cfg.max_tickets_per_request, qty);
            auto& s = out_day_inputs[target];
            if (s.seat_capacity - s.tickets_sold >= qty)
            {
                s.tickets_sold += qty;
                s.gross_booked_minor += static_cast<std::int64_t>(qty) * s.ticket_price_minor;
            }
        }
    }
}
