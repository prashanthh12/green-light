#ifndef GREENLIGHT_APPLICATION_BOOKING_BOOKING_FIXTURE_H
#define GREENLIGHT_APPLICATION_BOOKING_BOOKING_FIXTURE_H

#include "../../domain/exhibition/screening_types.h"
#include "../../domain/world/world.h"
#include "booking_config.h"

#include <cstdint>
#include <vector>

namespace greenlight::application::booking
{
    struct ScheduleFixtureSpec
    {
        std::uint32_t participating_screens = 0U;
        std::uint32_t horizon_days = 1U;
        std::uint32_t seed = 2026U;
        bool uniform_movie_stress = false;
    };

    struct ScheduleFixtureResult
    {
        std::uint32_t available_screens = 0U;
        std::uint32_t participating_screens = 0U;
        std::vector<domain::exhibition::Screening> screenings;
    };

    struct DemandFixtureSpec
    {
        std::uint32_t request_count = 0U;
        std::uint32_t seed = 2026U;
        DemandIntensity intensity = DemandIntensity::Normal;
        bool advance_booking_spread = false;
        std::int64_t advance_span_days = 1LL;
        std::uint32_t hot_screening_pool_limit = 0U; // 0 = all screenings; >0 focuses demand on hot subset
    };

    /**
     * Deterministically schedules synthetic non-overlapping screenings across
     * selected screens in `world`, leaving `world` immutable.
     */
    ScheduleFixtureResult generate_screening_schedule(
        const domain::world::World& world,
        const BookingConfig& config,
        const ScheduleFixtureSpec& spec
    );

    /**
     * Deterministically generates synthetic audience booking requests using
     * integer-only arithmetic and RandomEngine (no host clock or floats).
     */
    std::vector<domain::exhibition::BookingRequest> generate_booking_requests(
        const domain::world::World& world,
        const std::vector<domain::exhibition::Screening>& screenings,
        const BookingConfig& config,
        const DemandFixtureSpec& spec
    );
}

#endif
