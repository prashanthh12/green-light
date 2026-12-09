#ifndef GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_STATE_H
#define GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_STATE_H

#include "../../domain/box_office/box_office_types.h"
#include "../booking/booking_state.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace greenlight::application::box_office
{
    /**
     * Open-addressing `(uint64 key -> uint64 digest)` guard map storing settled
     * identity hashes without per-node allocations or silent eviction.
     * Key 0 is invalid and excluded.
     */
    class FlatSettlementDigestMap
    {
    public:
        void reserve(std::size_t expected_elements)
        {
            if (expected_elements == 0U) return;
            std::size_t cap = 256U;
            const std::size_t target = (expected_elements * 10U) / 7U + 16U;
            while (cap < target) cap <<= 1U;
            if (cap > keys_.size()) rehash(cap);
        }

        enum class LookupStatus : std::uint8_t
        {
            Absent = 0,
            IdenticalMatch = 1,
            Conflict = 2
        };

        LookupStatus inspect(std::uint64_t key, std::uint64_t digest) const noexcept
        {
            if (key == 0ULL || keys_.empty()) return LookupStatus::Absent;
            const std::size_t mask = keys_.size() - 1U;
            std::size_t idx = static_cast<std::size_t>(mix64(key)) & mask;
            while (true)
            {
                const std::uint64_t k = keys_[idx];
                if (k == 0ULL) return LookupStatus::Absent;
                if (k == key)
                {
                    return (digests_[idx] == digest)
                        ? LookupStatus::IdenticalMatch
                        : LookupStatus::Conflict;
                }
                idx = (idx + 1U) & mask;
            }
        }

        bool insert_new(std::uint64_t key, std::uint64_t digest)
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
                    digests_[idx] = digest;
                    ++count_;
                    return true;
                }
                if (k == key) return false;
                idx = (idx + 1U) & mask;
            }
        }

        template <typename Fn>
        void for_each(Fn&& fn) const
        {
            for (std::size_t i = 0; i < keys_.size(); ++i)
            {
                if (keys_[i] != 0ULL) fn(keys_[i], digests_[i]);
            }
        }

        void clear() noexcept
        {
            keys_.clear();
            digests_.clear();
            count_ = 0U;
        }

        void shrink_to_fit() noexcept
        {
            keys_.shrink_to_fit();
            digests_.shrink_to_fit();
        }

        std::size_t size() const noexcept { return count_; }
        std::size_t capacity() const noexcept { return keys_.size(); }

        std::uint64_t allocated_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(keys_.capacity()) * sizeof(std::uint64_t) +
                   static_cast<std::uint64_t>(digests_.capacity()) * sizeof(std::uint64_t);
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
            std::vector<std::uint64_t> next_d(new_capacity, 0ULL);
            const std::size_t mask = new_capacity - 1U;
            for (std::size_t i = 0; i < keys_.size(); ++i)
            {
                if (keys_[i] == 0ULL) continue;
                std::size_t idx = static_cast<std::size_t>(mix64(keys_[i])) & mask;
                while (next_k[idx] != 0ULL) idx = (idx + 1U) & mask;
                next_k[idx] = keys_[i];
                next_d[idx] = digests_[i];
            }
            keys_.swap(next_k);
            digests_.swap(next_d);
        }

        std::vector<std::uint64_t> keys_;
        std::vector<std::uint64_t> digests_;
        std::size_t count_ = 0U;
    };

    struct MovieDailyAggregate
    {
        std::uint32_t movie_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::int64_t reporting_day = 0LL;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct MovieWeeklyAggregate
    {
        std::uint32_t movie_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::int64_t week_index = 0LL;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct MovieLifetimeAggregate
    {
        std::uint32_t movie_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        bool has_release_day = false;
        bool has_explicit_release_day = false;
        std::int64_t release_day = 0LL;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
        std::int64_t opening_day_gross_minor = 0LL;
        std::int64_t opening_3_day_gross_minor = 0LL;
        std::int64_t first_7_day_gross_minor = 0LL;
    };

    struct MarketDailyAggregate
    {
        std::uint32_t market_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::int64_t reporting_day = 0LL;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct MarketLifetimeAggregate
    {
        std::uint32_t market_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct MovieMarketLifetimeAggregate
    {
        std::uint32_t movie_id = 0U;
        std::uint32_t market_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct ScreenLifetimeAggregate
    {
        std::uint32_t screen_id = 0U;
        std::uint32_t market_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t seat_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct CurrencyTotals
    {
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t zero_ticket_screenings = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t total_tickets_sold = 0ULL;
        std::int64_t recognized_gross_minor = 0LL;
    };

    struct BoxOfficeCounters
    {
        std::uint64_t total_attempts = 0ULL;
        std::uint64_t recognized_screenings = 0ULL;
        std::uint64_t zero_ticket_screenings = 0ULL;
        std::uint64_t rejected_invalid_input = 0ULL;
        std::uint64_t rejected_invalid_entity = 0ULL;
        std::uint64_t rejected_invalid_capacity_or_tickets = 0ULL;
        std::uint64_t rejected_invalid_monetary = 0ULL;
        std::uint64_t rejected_not_ended = 0ULL;
        std::uint64_t rejected_not_finalized = 0ULL;
        std::uint64_t rejected_duplicate_identical = 0ULL;
        std::uint64_t rejected_duplicate_conflict = 0ULL;
        std::uint64_t rejected_mixed_currency = 0ULL;
        std::uint64_t rejected_overflow = 0ULL;
        std::uint64_t retired_guard_entries = 0ULL;
    };

    struct BoxOfficeState
    {
        FlatSettlementDigestMap settled_settlement_digests;
        FlatSettlementDigestMap settled_screening_digests;
        std::vector<domain::box_office::ScreeningSettlementRecord> retained_settlements;

        std::vector<CurrencyTotals> currency_totals;
        std::vector<MovieLifetimeAggregate> movie_lifetime;
        std::vector<MovieDailyAggregate> movie_daily;
        std::vector<MarketLifetimeAggregate> market_lifetime;
        std::vector<MarketDailyAggregate> market_daily;
        std::vector<MovieMarketLifetimeAggregate> movie_market_lifetime;
        std::vector<ScreenLifetimeAggregate> screen_lifetime;

        BoxOfficeCounters counters;
        std::int64_t current_simulation_minute = 0LL;
        bool has_sealed_window_cutoff = false;
        std::int64_t sealed_end_minute_inclusive = -1LL;

        std::uint64_t raw_state_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(settled_settlement_digests.size()) * (2ULL * sizeof(std::uint64_t)) +
                   static_cast<std::uint64_t>(settled_screening_digests.size()) * (2ULL * sizeof(std::uint64_t)) +
                   static_cast<std::uint64_t>(retained_settlements.size()) * sizeof(domain::box_office::ScreeningSettlementRecord) +
                   static_cast<std::uint64_t>(currency_totals.size()) * sizeof(CurrencyTotals) +
                   static_cast<std::uint64_t>(movie_lifetime.size()) * sizeof(MovieLifetimeAggregate) +
                   static_cast<std::uint64_t>(movie_daily.size()) * sizeof(MovieDailyAggregate) +
                   static_cast<std::uint64_t>(market_lifetime.size()) * sizeof(MarketLifetimeAggregate) +
                   static_cast<std::uint64_t>(market_daily.size()) * sizeof(MarketDailyAggregate) +
                   static_cast<std::uint64_t>(movie_market_lifetime.size()) * sizeof(MovieMarketLifetimeAggregate) +
                   static_cast<std::uint64_t>(screen_lifetime.size()) * sizeof(ScreenLifetimeAggregate);
        }

        std::uint64_t allocated_state_bytes() const noexcept
        {
            return settled_settlement_digests.allocated_bytes() +
                   settled_screening_digests.allocated_bytes() +
                   static_cast<std::uint64_t>(retained_settlements.capacity()) * sizeof(domain::box_office::ScreeningSettlementRecord) +
                   static_cast<std::uint64_t>(currency_totals.capacity()) * sizeof(CurrencyTotals) +
                   static_cast<std::uint64_t>(movie_lifetime.capacity()) * sizeof(MovieLifetimeAggregate) +
                   static_cast<std::uint64_t>(movie_daily.capacity()) * sizeof(MovieDailyAggregate) +
                   static_cast<std::uint64_t>(market_lifetime.capacity()) * sizeof(MarketLifetimeAggregate) +
                   static_cast<std::uint64_t>(market_daily.capacity()) * sizeof(MarketDailyAggregate) +
                   static_cast<std::uint64_t>(movie_market_lifetime.capacity()) * sizeof(MovieMarketLifetimeAggregate) +
                   static_cast<std::uint64_t>(screen_lifetime.capacity()) * sizeof(ScreenLifetimeAggregate);
        }

        std::uint64_t aggregate_only_bytes() const noexcept
        {
            return static_cast<std::uint64_t>(currency_totals.capacity()) * sizeof(CurrencyTotals) +
                   static_cast<std::uint64_t>(movie_lifetime.capacity()) * sizeof(MovieLifetimeAggregate) +
                   static_cast<std::uint64_t>(movie_daily.capacity()) * sizeof(MovieDailyAggregate) +
                   static_cast<std::uint64_t>(market_lifetime.capacity()) * sizeof(MarketLifetimeAggregate) +
                   static_cast<std::uint64_t>(market_daily.capacity()) * sizeof(MarketDailyAggregate) +
                   static_cast<std::uint64_t>(movie_market_lifetime.capacity()) * sizeof(MovieMarketLifetimeAggregate) +
                   static_cast<std::uint64_t>(screen_lifetime.capacity()) * sizeof(ScreenLifetimeAggregate);
        }
    };
}

#endif
