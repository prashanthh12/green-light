#include "booking_aggregator.h"

#include <algorithm>

namespace greenlight::application::booking
{
    namespace
    {
        template <typename ExtractKeyFn, typename ExtractParentFn>
        std::vector<EntityBookingAggregate> aggregate_by_entity(
            const BookingState& state,
            ExtractKeyFn key_fn,
            ExtractParentFn parent_fn
        )
        {
            std::vector<EntityBookingAggregate> result;
            if (state.screenings.empty()) return result;

            std::uint32_t max_id = 0U;
            for (const auto& s : state.screenings)
            {
                max_id = std::max(max_id, key_fn(s));
            }

            if (max_id <= 1000000U)
            {
                std::vector<std::uint32_t> slot_map(static_cast<std::size_t>(max_id) + 1U, 0U);
                result.reserve(std::min<std::size_t>(state.screenings.size(), 65536U));
                for (const auto& s : state.screenings)
                {
                    const std::uint32_t key = key_fn(s);
                    std::uint32_t& pos = slot_map[key];
                    if (pos == 0U)
                    {
                        pos = static_cast<std::uint32_t>(result.size()) + 1U;
                        result.push_back(EntityBookingAggregate{
                            key, parent_fn(s), 0ULL, 0ULL, 0ULL, 0ULL, 0.0, 0LL});
                    }
                    auto& agg = result[static_cast<std::size_t>(pos - 1U)];
                    ++agg.screening_count;
                    agg.tickets_sold += static_cast<std::uint64_t>(s.tickets_sold);
                    agg.total_capacity += static_cast<std::uint64_t>(s.seat_capacity);
                    agg.available_seats += static_cast<std::uint64_t>(s.remaining_capacity());
                    agg.gross_booked_minor += s.gross_booked_minor;
                }
            }
            else
            {
                FlatIdIndexMap map;
                for (const auto& s : state.screenings)
                {
                    const std::uint32_t key = key_fn(s);
                    std::size_t idx = 0U;
                    if (!map.find(key, idx))
                    {
                        idx = result.size();
                        result.push_back(EntityBookingAggregate{
                            key, parent_fn(s), 0ULL, 0ULL, 0ULL, 0ULL, 0.0, 0LL});
                        (void)map.insert(key, idx);
                    }
                    auto& agg = result[idx];
                    ++agg.screening_count;
                    agg.tickets_sold += static_cast<std::uint64_t>(s.tickets_sold);
                    agg.total_capacity += static_cast<std::uint64_t>(s.seat_capacity);
                    agg.available_seats += static_cast<std::uint64_t>(s.remaining_capacity());
                    agg.gross_booked_minor += s.gross_booked_minor;
                }
            }

            for (auto& agg : result)
            {
                agg.occupancy_ratio =
                    compute_capacity_weighted_occupancy(agg.tickets_sold, agg.total_capacity);
            }
            std::sort(result.begin(), result.end(),
                      [](const EntityBookingAggregate& a, const EntityBookingAggregate& b) noexcept
                      {
                          return a.entity_id < b.entity_id;
                      });
            return result;
        }
    }

    double compute_capacity_weighted_occupancy(
        std::uint64_t tickets_sold,
        std::uint64_t total_capacity
    ) noexcept
    {
        if (total_capacity == 0ULL) return 0.0;
        return static_cast<double>(tickets_sold) / static_cast<double>(total_capacity);
    }

    std::vector<ScreeningAggregate> compute_screening_aggregates(const BookingState& state)
    {
        std::vector<ScreeningAggregate> out;
        out.reserve(state.screenings.size());
        for (const auto& s : state.screenings)
        {
            out.push_back(ScreeningAggregate{
                s.id,
                s.movie_id,
                s.screen_id,
                s.market_id,
                static_cast<std::uint64_t>(s.tickets_sold),
                static_cast<std::uint64_t>(s.seat_capacity),
                static_cast<std::uint64_t>(s.remaining_capacity()),
                compute_capacity_weighted_occupancy(s.tickets_sold, s.seat_capacity),
                s.gross_booked_minor
            });
        }
        std::sort(out.begin(), out.end(),
                  [](const ScreeningAggregate& a, const ScreeningAggregate& b) noexcept
                  {
                      return a.screening_id < b.screening_id;
                  });
        return out;
    }

    std::vector<EntityBookingAggregate> compute_movie_aggregates(const BookingState& state)
    {
        return aggregate_by_entity(
            state,
            [](const domain::exhibition::Screening& s) noexcept { return s.movie_id; },
            [](const domain::exhibition::Screening&) noexcept { return 0U; });
    }

    std::vector<EntityBookingAggregate> compute_screen_aggregates(const BookingState& state)
    {
        return aggregate_by_entity(
            state,
            [](const domain::exhibition::Screening& s) noexcept { return s.screen_id; },
            [](const domain::exhibition::Screening& s) noexcept { return s.market_id; });
    }

    std::vector<EntityBookingAggregate> compute_market_aggregates(const BookingState& state)
    {
        return aggregate_by_entity(
            state,
            [](const domain::exhibition::Screening& s) noexcept { return s.market_id; },
            [](const domain::exhibition::Screening& s) noexcept { return s.market_id; });
    }

    std::vector<BucketAccumulator> retrieve_hourly_aggregates(const BookingState& state)
    {
        auto out = state.hourly_buckets;
        std::sort(out.begin(), out.end(),
                  [](const BucketAccumulator& a, const BucketAccumulator& b) noexcept
                  {
                      return a.bucket_index < b.bucket_index;
                  });
        return out;
    }

    std::vector<BucketAccumulator> retrieve_daily_aggregates(const BookingState& state)
    {
        auto out = state.daily_buckets;
        std::sort(out.begin(), out.end(),
                  [](const BucketAccumulator& a, const BucketAccumulator& b) noexcept
                  {
                      return a.bucket_index < b.bucket_index;
                  });
        return out;
    }

    bool try_get_hour_aggregate(
        const BookingState& state,
        std::int64_t hour_bucket,
        BucketAccumulator& out_bucket
    ) noexcept
    {
        for (const auto& b : state.hourly_buckets)
        {
            if (b.bucket_index == hour_bucket)
            {
                out_bucket = b;
                return true;
            }
        }
        return false;
    }

    bool try_get_day_aggregate(
        const BookingState& state,
        std::int64_t day_bucket,
        BucketAccumulator& out_bucket
    ) noexcept
    {
        for (const auto& b : state.daily_buckets)
        {
            if (b.bucket_index == day_bucket)
            {
                out_bucket = b;
                return true;
            }
        }
        return false;
    }

    AdvanceBookingSummary compute_advance_bookings_for_movie(
        const BookingState& state,
        std::uint32_t movie_id
    )
    {
        AdvanceBookingSummary summary;
        summary.movie_id = movie_id;
        for (const auto& s : state.screenings)
        {
            if (s.movie_id != movie_id) continue;
            ++summary.screening_count;
            summary.advance_tickets_booked += static_cast<std::uint64_t>(s.tickets_sold);
            summary.total_capacity += static_cast<std::uint64_t>(s.seat_capacity);
            summary.advance_gross_booked_minor += s.gross_booked_minor;
        }
        summary.occupancy_ratio =
            compute_capacity_weighted_occupancy(summary.advance_tickets_booked, summary.total_capacity);
        return summary;
    }
}
