#include "box_office_fingerprint.h"
#include "box_office_aggregator.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace greenlight::application::box_office
{
    namespace
    {
        inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
        inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

        inline void mix_byte(std::uint64_t& h, std::uint8_t b) noexcept
        {
            h ^= static_cast<std::uint64_t>(b);
            h *= kFnvPrime;
        }

        inline void mix_u16(std::uint64_t& h, std::uint16_t v) noexcept
        {
            mix_byte(h, static_cast<std::uint8_t>(v & 0xFFU));
            mix_byte(h, static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
        }

        inline void mix_u32(std::uint64_t& h, std::uint32_t v) noexcept
        {
            for (int shift = 0; shift < 32; shift += 8)
            {
                mix_byte(h, static_cast<std::uint8_t>((v >> shift) & 0xFFU));
            }
        }

        inline void mix_u64(std::uint64_t& h, std::uint64_t v) noexcept
        {
            for (int shift = 0; shift < 64; shift += 8)
            {
                mix_byte(h, static_cast<std::uint8_t>((v >> shift) & 0xFFULL));
            }
        }

        inline void mix_i64(std::uint64_t& h, std::int64_t v) noexcept
        {
            mix_u64(h, static_cast<std::uint64_t>(v));
        }
    }

    std::uint64_t compute_box_office_fingerprint(const BoxOfficeEngine& engine)
    {
        std::uint64_t h = kFnvOffsetBasis;
        const auto& cfg = engine.config();
        const auto& st = engine.state();
        const auto& c = st.counters;

        mix_u32(h, kBoxOfficeFingerprintVersion);
        mix_u16(h, static_cast<std::uint16_t>(cfg.primary_currency));
        mix_byte(h, cfg.enforce_single_currency ? 1U : 0U);
        mix_byte(h, cfg.track_screen_aggregates ? 1U : 0U);
        mix_byte(h, cfg.track_movie_market_aggregates ? 1U : 0U);
        mix_i64(h, st.current_simulation_minute);

        mix_u64(h, c.total_attempts);
        mix_u64(h, c.recognized_screenings);
        mix_u64(h, c.zero_ticket_screenings);
        mix_u64(h, c.rejected_invalid_input);
        mix_u64(h, c.rejected_invalid_entity);
        mix_u64(h, c.rejected_invalid_capacity_or_tickets);
        mix_u64(h, c.rejected_invalid_monetary);
        mix_u64(h, c.rejected_not_ended);
        mix_u64(h, c.rejected_not_finalized);
        mix_u64(h, c.rejected_duplicate_identical);
        mix_u64(h, c.rejected_duplicate_conflict);
        mix_u64(h, c.rejected_mixed_currency);
        mix_u64(h, c.rejected_overflow);
        mix_u64(h, c.retired_guard_entries);

        // Currency totals
        auto cur_totals = st.currency_totals;
        std::sort(cur_totals.begin(), cur_totals.end(),
                  [](const CurrencyTotals& a, const CurrencyTotals& b) noexcept
                  {
                      return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                  });
        mix_u64(h, static_cast<std::uint64_t>(cur_totals.size()));
        for (const auto& ct : cur_totals)
        {
            mix_u16(h, static_cast<std::uint16_t>(ct.currency));
            mix_u64(h, ct.settled_screenings);
            mix_u64(h, ct.zero_ticket_screenings);
            mix_u64(h, ct.total_capacity);
            mix_u64(h, ct.total_tickets_sold);
            mix_i64(h, ct.recognized_gross_minor);
        }

        // Settled identities + payload digests in canonical ID order
        std::vector<std::pair<std::uint64_t, std::uint64_t>> settled_pairs;
        settled_pairs.reserve(st.settled_settlement_digests.size());
        st.settled_settlement_digests.for_each(
            [&](std::uint64_t id, std::uint64_t digest)
            {
                settled_pairs.emplace_back(id, digest);
            });
        std::sort(settled_pairs.begin(), settled_pairs.end(),
                  [](const auto& a, const auto& b) noexcept { return a.first < b.first; });
        mix_u64(h, static_cast<std::uint64_t>(settled_pairs.size()));
        for (const auto& p : settled_pairs)
        {
            mix_u64(h, p.first);
            mix_u64(h, p.second);
        }

        // Movie lifetime aggregates
        auto m_lt = st.movie_lifetime;
        std::sort(m_lt.begin(), m_lt.end(),
                  [](const MovieLifetimeAggregate& a, const MovieLifetimeAggregate& b) noexcept
                  {
                      if (a.currency != b.currency)
                      {
                          return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                      }
                      return a.movie_id < b.movie_id;
                  });
        mix_u64(h, static_cast<std::uint64_t>(m_lt.size()));
        for (const auto& m : m_lt)
        {
            mix_u32(h, m.movie_id);
            mix_u16(h, static_cast<std::uint16_t>(m.currency));
            mix_byte(h, m.has_release_day ? 1U : 0U);
            mix_i64(h, m.release_day);
            mix_u64(h, m.settled_screenings);
            mix_u64(h, m.seat_capacity);
            mix_u64(h, m.tickets_sold);
            mix_i64(h, m.recognized_gross_minor);
            mix_i64(h, m.opening_day_gross_minor);
            mix_i64(h, m.opening_3_day_gross_minor);
            mix_i64(h, m.first_7_day_gross_minor);
        }

        // Movie daily aggregates
        auto m_dy = st.movie_daily;
        std::sort(m_dy.begin(), m_dy.end(),
                  [](const MovieDailyAggregate& a, const MovieDailyAggregate& b) noexcept
                  {
                      if (a.currency != b.currency)
                      {
                          return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                      }
                      if (a.movie_id != b.movie_id) return a.movie_id < b.movie_id;
                      return a.reporting_day < b.reporting_day;
                  });
        mix_u64(h, static_cast<std::uint64_t>(m_dy.size()));
        for (const auto& d : m_dy)
        {
            mix_u32(h, d.movie_id);
            mix_u16(h, static_cast<std::uint16_t>(d.currency));
            mix_i64(h, d.reporting_day);
            mix_u64(h, d.settled_screenings);
            mix_u64(h, d.seat_capacity);
            mix_u64(h, d.tickets_sold);
            mix_i64(h, d.recognized_gross_minor);
        }

        // Market daily aggregates
        auto k_dy = st.market_daily;
        std::sort(k_dy.begin(), k_dy.end(),
                  [](const MarketDailyAggregate& a, const MarketDailyAggregate& b) noexcept
                  {
                      if (a.currency != b.currency)
                      {
                          return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                      }
                      if (a.market_id != b.market_id) return a.market_id < b.market_id;
                      return a.reporting_day < b.reporting_day;
                  });
        mix_u64(h, static_cast<std::uint64_t>(k_dy.size()));
        for (const auto& d : k_dy)
        {
            mix_u32(h, d.market_id);
            mix_u16(h, static_cast<std::uint16_t>(d.currency));
            mix_i64(h, d.reporting_day);
            mix_u64(h, d.settled_screenings);
            mix_u64(h, d.seat_capacity);
            mix_u64(h, d.tickets_sold);
            mix_i64(h, d.recognized_gross_minor);
        }

        // Movie-market aggregates
        auto mm_lt = st.movie_market_lifetime;
        std::sort(mm_lt.begin(), mm_lt.end(),
                  [](const MovieMarketLifetimeAggregate& a, const MovieMarketLifetimeAggregate& b) noexcept
                  {
                      if (a.currency != b.currency)
                      {
                          return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                      }
                      if (a.market_id != b.market_id) return a.market_id < b.market_id;
                      return a.movie_id < b.movie_id;
                  });
        mix_u64(h, static_cast<std::uint64_t>(mm_lt.size()));
        for (const auto& mm : mm_lt)
        {
            mix_u32(h, mm.movie_id);
            mix_u32(h, mm.market_id);
            mix_u16(h, static_cast<std::uint16_t>(mm.currency));
            mix_u64(h, mm.settled_screenings);
            mix_u64(h, mm.seat_capacity);
            mix_u64(h, mm.tickets_sold);
            mix_i64(h, mm.recognized_gross_minor);
        }

        // Screen aggregates
        auto sc_lt = st.screen_lifetime;
        std::sort(sc_lt.begin(), sc_lt.end(),
                  [](const ScreenLifetimeAggregate& a, const ScreenLifetimeAggregate& b) noexcept
                  {
                      if (a.currency != b.currency)
                      {
                          return static_cast<std::uint16_t>(a.currency) < static_cast<std::uint16_t>(b.currency);
                      }
                      return a.screen_id < b.screen_id;
                  });
        mix_u64(h, static_cast<std::uint64_t>(sc_lt.size()));
        for (const auto& sa : sc_lt)
        {
            mix_u32(h, sa.screen_id);
            mix_u32(h, sa.market_id);
            mix_u16(h, static_cast<std::uint16_t>(sa.currency));
            mix_u64(h, sa.settled_screenings);
            mix_u64(h, sa.seat_capacity);
            mix_u64(h, sa.tickets_sold);
            mix_i64(h, sa.recognized_gross_minor);
        }

        return h;
    }
}
