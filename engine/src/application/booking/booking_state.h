#ifndef GREENLIGHT_APPLICATION_BOOKING_BOOKING_STATE_H
#define GREENLIGHT_APPLICATION_BOOKING_BOOKING_STATE_H

#include "../../domain/exhibition/screening_types.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace greenlight::application::booking
{
    struct AcceptedBookingRecord
    {
        std::uint64_t operation_id = 0ULL;
        std::uint64_t screening_id = 0ULL;
        std::uint32_t movie_id = 0U;
        std::uint32_t screen_id = 0U;
        std::uint32_t market_id = 0U;
        std::uint32_t quantity = 0U;
        std::int64_t unit_price_minor = 0LL;
        std::int64_t gross_amount_minor = 0LL;
        std::int64_t booking_minute = 0LL;
        std::int64_t hour_bucket = 0LL;
        std::int64_t day_bucket = 0LL;
    };

    struct BucketAccumulator
    {
        std::int64_t bucket_index = 0LL;
        std::uint64_t request_count = 0ULL;
        std::uint64_t accepted_bookings = 0ULL;
        std::uint64_t rejected_requests = 0ULL;
        std::uint64_t tickets_requested = 0ULL;
        std::uint64_t tickets_accepted = 0ULL;
        std::uint64_t tickets_rejected = 0ULL;
        std::int64_t gross_booked_minor = 0LL;
    };

    struct BookingTotals
    {
        std::uint64_t total_requests = 0ULL;
        std::uint64_t accepted_bookings = 0ULL;
        std::uint64_t rejected_requests = 0ULL;
        std::uint64_t rejected_invalid_screening = 0ULL;
        std::uint64_t rejected_invalid_quantity = 0ULL;
        std::uint64_t rejected_booking_not_open = 0ULL;
        std::uint64_t rejected_booking_closed = 0ULL;
        std::uint64_t rejected_insufficient_capacity = 0ULL;
        std::uint64_t rejected_duplicate = 0ULL;
        std::uint64_t rejected_arithmetic_overflow = 0ULL;
        std::uint64_t rejected_invalid_state = 0ULL;
        std::uint64_t tickets_requested = 0ULL;
        std::uint64_t tickets_accepted = 0ULL;
        std::uint64_t tickets_rejected = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t sold_out_screenings = 0ULL;
        std::int64_t gross_booked_minor = 0LL;
    };

    /**
     * Contiguous open-addressing hash set retaining 100% of accepted operation IDs.
     * Avoids per-node heap allocation; grows at 70% load factor without discarding IDs.
     */
    class FlatOperationIdSet
    {
    public:
        void reserve(std::size_t expected_elements)
        {
            if (expected_elements == 0U) return;
            std::size_t cap = 16U;
            const std::size_t target = (expected_elements * 10U) / 7U + 16U;
            while (cap < target) cap <<= 1U;
            if (cap > slots_.size())
            {
                rehash(cap);
            }
        }

        bool contains(std::uint64_t id) const noexcept
        {
            if (id == 0ULL) return has_zero_;
            if (slots_.empty()) return false;
            const std::size_t mask = slots_.size() - 1U;
            std::size_t idx = static_cast<std::size_t>(mix64(id)) & mask;
            while (true)
            {
                const std::uint64_t k = slots_[idx];
                if (k == 0ULL) return false;
                if (k == id) return true;
                idx = (idx + 1U) & mask;
            }
        }

        bool insert(std::uint64_t id)
        {
            if (id == 0ULL)
            {
                if (has_zero_) return false;
                has_zero_ = true;
                ++count_;
                return true;
            }
            if (slots_.empty() || (count_ + 1U) * 10U >= slots_.size() * 7U)
            {
                const std::size_t new_cap = slots_.empty() ? 1024U : (slots_.size() << 1U);
                rehash(new_cap);
            }
            const std::size_t mask = slots_.size() - 1U;
            std::size_t idx = static_cast<std::size_t>(mix64(id)) & mask;
            while (true)
            {
                const std::uint64_t k = slots_[idx];
                if (k == 0ULL)
                {
                    slots_[idx] = id;
                    ++count_;
                    return true;
                }
                if (k == id) return false;
                idx = (idx + 1U) & mask;
            }
        }

        std::size_t size() const noexcept { return count_; }
        std::uint64_t allocated_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(slots_.capacity()) * sizeof(std::uint64_t);
        }

        void collect_sorted_ids(std::vector<std::uint64_t>& out_ids) const;

    private:
        static std::uint64_t mix64(std::uint64_t x) noexcept
        {
            x ^= x >> 33;
            x *= 0xff51afd7ed558ccdULL;
            x ^= x >> 33;
            x *= 0xc4ceb9fe1a85ec53ULL;
            x ^= x >> 33;
            return x;
        }

        void rehash(std::size_t new_capacity)
        {
            std::vector<std::uint64_t> next(new_capacity, 0ULL);
            const std::size_t mask = new_capacity - 1U;
            for (const std::uint64_t k : slots_)
            {
                if (k == 0ULL) continue;
                std::size_t idx = static_cast<std::size_t>(mix64(k)) & mask;
                while (next[idx] != 0ULL) idx = (idx + 1U) & mask;
                next[idx] = k;
            }
            slots_.swap(next);
        }

        std::vector<std::uint64_t> slots_;
        std::size_t count_ = 0U;
        bool has_zero_ = false;
    };

    /**
     * Contiguous open-addressing map (uint64_t id -> size_t vector index),
     * avoiding per-node unordered_map allocations for 200k+ screenings or screens.
     */
    class FlatIdIndexMap
    {
    public:
        void reserve(std::size_t expected)
        {
            if (expected == 0U) return;
            std::size_t cap = 16U;
            const std::size_t target = (expected * 10U) / 7U + 16U;
            while (cap < target) cap <<= 1U;
            if (cap > keys_.size())
            {
                rehash(cap);
            }
        }

        bool find(std::uint64_t key, std::size_t& out_index) const noexcept
        {
            if (key == 0ULL || keys_.empty()) return false;
            const std::size_t mask = keys_.size() - 1U;
            std::size_t idx = static_cast<std::size_t>(mix64(key)) & mask;
            while (true)
            {
                const std::uint64_t k = keys_[idx];
                if (k == 0ULL) return false;
                if (k == key)
                {
                    out_index = static_cast<std::size_t>(values_[idx]);
                    return true;
                }
                idx = (idx + 1U) & mask;
            }
        }

        bool insert(std::uint64_t key, std::size_t value)
        {
            if (key == 0ULL) return false;
            if (keys_.empty() || (count_ + 1U) * 10U >= keys_.size() * 7U)
            {
                rehash(keys_.empty() ? 256U : (keys_.size() << 1U));
            }
            const std::size_t mask = keys_.size() - 1U;
            std::size_t idx = static_cast<std::size_t>(mix64(key)) & mask;
            while (true)
            {
                const std::uint64_t k = keys_[idx];
                if (k == 0ULL)
                {
                    keys_[idx] = key;
                    values_[idx] = static_cast<std::uint32_t>(value);
                    ++count_;
                    return true;
                }
                if (k == key) return false;
                idx = (idx + 1U) & mask;
            }
        }

        std::uint64_t allocated_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(keys_.capacity()) * sizeof(std::uint64_t) +
                   static_cast<std::uint64_t>(values_.capacity()) * sizeof(std::uint32_t);
        }

    private:
        static std::uint64_t mix64(std::uint64_t x) noexcept
        {
            x ^= x >> 33;
            x *= 0xff51afd7ed558ccdULL;
            x ^= x >> 33;
            x *= 0xc4ceb9fe1a85ec53ULL;
            x ^= x >> 33;
            return x;
        }

        void rehash(std::size_t new_capacity)
        {
            std::vector<std::uint64_t> next_k(new_capacity, 0ULL);
            std::vector<std::uint32_t> next_v(new_capacity, 0U);
            const std::size_t mask = new_capacity - 1U;
            for (std::size_t i = 0; i < keys_.size(); ++i)
            {
                if (keys_[i] == 0ULL) continue;
                std::size_t idx = static_cast<std::size_t>(mix64(keys_[i])) & mask;
                while (next_k[idx] != 0ULL) idx = (idx + 1U) & mask;
                next_k[idx] = keys_[i];
                next_v[idx] = values_[i];
            }
            keys_.swap(next_k);
            values_.swap(next_v);
        }

        std::vector<std::uint64_t> keys_;
        std::vector<std::uint32_t> values_;
        std::size_t count_ = 0U;
    };

    struct BookingState
    {
        std::vector<domain::exhibition::Screening> screenings;
        FlatIdIndexMap screening_index;
        FlatOperationIdSet accepted_operation_ids;
        std::vector<AcceptedBookingRecord> retained_bookings;
        std::vector<BucketAccumulator> hourly_buckets;
        std::vector<BucketAccumulator> daily_buckets;
        BookingTotals totals;
        std::int64_t latest_processed_minute = 0LL;

        std::uint64_t raw_state_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(screenings.size()) *
                       sizeof(domain::exhibition::Screening) +
                   static_cast<std::uint64_t>(retained_bookings.size()) *
                       sizeof(AcceptedBookingRecord) +
                   static_cast<std::uint64_t>(hourly_buckets.size() + daily_buckets.size()) *
                       sizeof(BucketAccumulator) +
                   static_cast<std::uint64_t>(accepted_operation_ids.size()) * sizeof(std::uint64_t);
        }

        std::uint64_t allocated_state_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(screenings.capacity()) *
                       sizeof(domain::exhibition::Screening) +
                   screening_index.allocated_bytes() +
                   accepted_operation_ids.allocated_bytes() +
                   static_cast<std::uint64_t>(retained_bookings.capacity()) *
                       sizeof(AcceptedBookingRecord) +
                   static_cast<std::uint64_t>(hourly_buckets.capacity() + daily_buckets.capacity()) *
                       sizeof(BucketAccumulator);
        }
    };
}

#endif
