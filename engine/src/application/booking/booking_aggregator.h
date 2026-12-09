#ifndef GREENLIGHT_APPLICATION_BOOKING_BOOKING_AGGREGATOR_H
#define GREENLIGHT_APPLICATION_BOOKING_BOOKING_AGGREGATOR_H

#include "booking_state.h"

#include <cstdint>
#include <vector>

namespace greenlight::application::booking
{
    struct ScreeningAggregate
    {
        std::uint64_t screening_id = 0ULL;
        std::uint32_t movie_id = 0U;
        std::uint32_t screen_id = 0U;
        std::uint32_t market_id = 0U;
        std::uint64_t tickets_sold = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t available_seats = 0ULL;
        double occupancy_ratio = 0.0;
        std::int64_t gross_booked_minor = 0LL;
    };

    struct EntityBookingAggregate
    {
        std::uint32_t entity_id = 0U;
        std::uint32_t parent_market_id = 0U;
        std::uint64_t screening_count = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t available_seats = 0ULL;
        double occupancy_ratio = 0.0;
        std::int64_t gross_booked_minor = 0LL;
    };

    struct AdvanceBookingSummary
    {
        std::uint32_t movie_id = 0U;
        std::uint64_t screening_count = 0ULL;
        std::uint64_t advance_tickets_booked = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        double occupancy_ratio = 0.0;
        // Distinct from realized box office (T1.7) until screenings actually complete.
        std::int64_t advance_gross_booked_minor = 0LL;
    };

    double compute_capacity_weighted_occupancy(
        std::uint64_t tickets_sold,
        std::uint64_t total_capacity
    ) noexcept;

    std::vector<ScreeningAggregate> compute_screening_aggregates(const BookingState& state);
    std::vector<EntityBookingAggregate> compute_movie_aggregates(const BookingState& state);
    std::vector<EntityBookingAggregate> compute_screen_aggregates(const BookingState& state);
    std::vector<EntityBookingAggregate> compute_market_aggregates(const BookingState& state);

    std::vector<BucketAccumulator> retrieve_hourly_aggregates(const BookingState& state);
    std::vector<BucketAccumulator> retrieve_daily_aggregates(const BookingState& state);

    bool try_get_hour_aggregate(
        const BookingState& state,
        std::int64_t hour_bucket,
        BucketAccumulator& out_bucket
    ) noexcept;

    bool try_get_day_aggregate(
        const BookingState& state,
        std::int64_t day_bucket,
        BucketAccumulator& out_bucket
    ) noexcept;

    AdvanceBookingSummary compute_advance_bookings_for_movie(
        const BookingState& state,
        std::uint32_t movie_id
    );
}

#endif
