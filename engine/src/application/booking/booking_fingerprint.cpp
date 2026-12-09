#include "booking_fingerprint.h"
#include "booking_aggregator.h"

#include <algorithm>
#include <vector>

namespace greenlight::application::booking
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

        void mix_buckets(std::uint64_t& hash, const std::vector<BucketAccumulator>& buckets) noexcept
        {
            mix_u64(hash, static_cast<std::uint64_t>(buckets.size()));
            for (const auto& b : buckets)
            {
                mix_i64(hash, b.bucket_index);
                mix_u64(hash, b.request_count);
                mix_u64(hash, b.accepted_bookings);
                mix_u64(hash, b.rejected_requests);
                mix_u64(hash, b.tickets_requested);
                mix_u64(hash, b.tickets_accepted);
                mix_u64(hash, b.tickets_rejected);
                mix_i64(hash, b.gross_booked_minor);
            }
        }
    }

    std::uint64_t compute_booking_fingerprint(const BookingEngine& engine)
    {
        std::uint64_t hash = kFnvOffsetBasis;
        const auto& state = engine.state();
        const auto& totals = state.totals;

        mix_u32(hash, kBookingFingerprintVersion);
        mix_u64(hash, totals.total_requests);
        mix_u64(hash, totals.accepted_bookings);
        mix_u64(hash, totals.rejected_requests);
        mix_u64(hash, totals.rejected_invalid_screening);
        mix_u64(hash, totals.rejected_invalid_quantity);
        mix_u64(hash, totals.rejected_booking_not_open);
        mix_u64(hash, totals.rejected_booking_closed);
        mix_u64(hash, totals.rejected_insufficient_capacity);
        mix_u64(hash, totals.rejected_duplicate);
        mix_u64(hash, totals.rejected_arithmetic_overflow);
        mix_u64(hash, totals.rejected_invalid_state);
        mix_u64(hash, totals.tickets_requested);
        mix_u64(hash, totals.tickets_accepted);
        mix_u64(hash, totals.tickets_rejected);
        mix_u64(hash, totals.total_capacity);
        mix_u64(hash, totals.sold_out_screenings);
        mix_i64(hash, totals.gross_booked_minor);
        mix_i64(hash, state.latest_processed_minute);

        // Canonical ascending order over screenings (regardless of insertion order).
        std::vector<std::size_t> order(state.screenings.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(),
                  [&](std::size_t a, std::size_t b) noexcept
                  {
                      return state.screenings[a].id < state.screenings[b].id;
                  });
        mix_u64(hash, static_cast<std::uint64_t>(order.size()));
        for (const std::size_t idx : order)
        {
            const auto& s = state.screenings[idx];
            mix_u64(hash, s.id);
            mix_u32(hash, s.movie_id);
            mix_u32(hash, s.screen_id);
            mix_u32(hash, s.market_id);
            mix_i64(hash, s.booking_open_minute);
            mix_i64(hash, s.start_minute);
            mix_i64(hash, s.end_minute);
            mix_u32(hash, s.seat_capacity);
            mix_u32(hash, s.tickets_sold);
            mix_i64(hash, s.ticket_price_minor);
            mix_i64(hash, s.gross_booked_minor);
            mix_byte(hash, static_cast<std::uint8_t>(s.status));
        }

        // Canonical sorted order over accepted operation IDs.
        std::vector<std::uint64_t> op_ids;
        state.accepted_operation_ids.collect_sorted_ids(op_ids);
        mix_u64(hash, static_cast<std::uint64_t>(op_ids.size()));
        for (const std::uint64_t op_id : op_ids)
        {
            mix_u64(hash, op_id);
        }

        // Canonical sorted hourly and daily bucket summaries.
        mix_buckets(hash, retrieve_hourly_aggregates(state));
        mix_buckets(hash, retrieve_daily_aggregates(state));

        return hash;
    }
}
