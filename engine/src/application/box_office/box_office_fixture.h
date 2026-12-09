#ifndef GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_FIXTURE_H
#define GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_FIXTURE_H

#include "../../domain/box_office/box_office_types.h"
#include "../../domain/world/world.h"
#include "../booking/booking_config.h"
#include "../booking/booking_fixture.h"

#include <cstdint>
#include <vector>

namespace greenlight::application::box_office
{
    struct SettlementFixtureResult
    {
        std::uint32_t available_screens = 0U;
        std::uint32_t participating_screens = 0U;
        std::uint64_t booking_requests = 0ULL;
        std::uint64_t accepted_bookings = 0ULL;
        std::int64_t earliest_start_minute = 0LL;
        std::int64_t latest_end_minute = 0LL;
        std::int64_t total_booked_gross_minor = 0LL;
        std::vector<domain::box_office::FinalizedScreeningInput> inputs;
    };

    /**
     * Generates finalized T1.6 booking screening populations and maps every screening cleanly
     * into `FinalizedScreeningInput` without copying duplicate `BookingEngine` state.
     */
    SettlementFixtureResult generate_finalized_settlement_fixture(
        const domain::world::World& world,
        std::uint32_t participating_screens,
        std::uint32_t horizon_days,
        std::uint32_t booking_requests,
        std::uint32_t seed = 2026U,
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD,
        bool advance_booking_spread = false
    );

    /**
     * Generates one bounded 24-hour slice of finalized screenings for a rolling exhibition day
     * (`simulation_day >= epoch_release_offset_days`), using rotating active releases and
     * deterministic demand without allocating an entire multi-month schedule in memory.
     */
    void generate_rolling_day_settlement_inputs(
        const domain::world::World& world,
        std::int64_t exhibition_day,
        std::uint32_t participating_screens,
        std::uint32_t daily_booking_requests,
        std::uint64_t first_screening_id,
        std::uint32_t seed,
        domain::box_office::CurrencyCode currency,
        std::vector<domain::box_office::FinalizedScreeningInput>& out_day_inputs
    );
}

#endif
