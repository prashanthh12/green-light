#include "box_office_aggregator.h"
#include "box_office_engine.h"

#include <algorithm>

namespace greenlight::application::box_office
{
    namespace
    {
        void sort_leaderboard(std::vector<BoxOfficeLeaderboardEntry>& entries, std::size_t top_n)
        {
            auto cmp = [](const BoxOfficeLeaderboardEntry& a, const BoxOfficeLeaderboardEntry& b) noexcept
            {
                if (a.recognized_gross_minor != b.recognized_gross_minor)
                {
                    return a.recognized_gross_minor > b.recognized_gross_minor;
                }
                return a.movie_id < b.movie_id;
            };

            if (top_n > 0U && top_n < entries.size())
            {
                std::partial_sort(entries.begin(), entries.begin() + static_cast<std::ptrdiff_t>(top_n), entries.end(), cmp);
                entries.resize(top_n);
            }
            else
            {
                std::sort(entries.begin(), entries.end(), cmp);
            }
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

    std::vector<MovieDailyAggregate> retrieve_movie_daily_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    )
    {
        std::vector<MovieDailyAggregate> out;
        out.reserve(state.movie_daily.size());
        for (const auto& d : state.movie_daily)
        {
            if (d.currency == currency) out.push_back(d);
        }
        std::sort(out.begin(), out.end(),
                  [](const MovieDailyAggregate& a, const MovieDailyAggregate& b) noexcept
                  {
                      if (a.movie_id != b.movie_id) return a.movie_id < b.movie_id;
                      return a.reporting_day < b.reporting_day;
                  });
        return out;
    }

    std::vector<MovieWeeklyAggregate> compute_movie_weekly_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency,
        std::uint32_t movie_id
    )
    {
        std::vector<MovieLifetimeAggregate> movies;
        if (movie_id != 0U)
        {
            for (const auto& m : state.movie_lifetime)
            {
                if (m.movie_id == movie_id && m.currency == currency)
                {
                    movies.push_back(m);
                    break;
                }
            }
        }
        else
        {
            for (const auto& m : state.movie_lifetime)
            {
                if (m.currency == currency) movies.push_back(m);
            }
        }
        std::sort(movies.begin(), movies.end(),
                  [](const MovieLifetimeAggregate& a, const MovieLifetimeAggregate& b) noexcept
                  {
                      return a.movie_id < b.movie_id;
                  });

        std::vector<MovieDailyAggregate> daily;
        daily.reserve(state.movie_daily.size());
        for (const auto& d : state.movie_daily)
        {
            if (d.currency == currency && (movie_id == 0U || d.movie_id == movie_id))
            {
                daily.push_back(d);
            }
        }
        std::sort(daily.begin(), daily.end(),
                  [](const MovieDailyAggregate& a, const MovieDailyAggregate& b) noexcept
                  {
                      if (a.movie_id != b.movie_id) return a.movie_id < b.movie_id;
                      return a.reporting_day < b.reporting_day;
                  });

        std::vector<MovieWeeklyAggregate> out;
        std::size_t m_idx = 0U;
        for (const auto& d : daily)
        {
            while (m_idx < movies.size() && movies[m_idx].movie_id < d.movie_id) ++m_idx;
            if (m_idx >= movies.size() || movies[m_idx].movie_id != d.movie_id) continue;

            const std::int64_t rel = d.reporting_day - movies[m_idx].release_day;
            const std::int64_t week_idx = (rel >= 0LL)
                ? (rel / 7LL)
                : ((rel - 6LL) / 7LL);

            if (!out.empty() && out.back().movie_id == d.movie_id && out.back().week_index == week_idx)
            {
                out.back().settled_screenings += d.settled_screenings;
                out.back().seat_capacity += d.seat_capacity;
                out.back().tickets_sold += d.tickets_sold;
                out.back().recognized_gross_minor += d.recognized_gross_minor;
            }
            else
            {
                // Keep grouped if out of week order due to arbitrary negative offsets
                bool found = false;
                for (std::size_t j = out.size(); j > 0U; --j)
                {
                    if (out[j - 1U].movie_id != d.movie_id) break;
                    if (out[j - 1U].week_index == week_idx)
                    {
                        out[j - 1U].settled_screenings += d.settled_screenings;
                        out[j - 1U].seat_capacity += d.seat_capacity;
                        out[j - 1U].tickets_sold += d.tickets_sold;
                        out[j - 1U].recognized_gross_minor += d.recognized_gross_minor;
                        found = true;
                        break;
                    }
                }
                if (!found)
                {
                    out.push_back(MovieWeeklyAggregate{
                        d.movie_id,
                        currency,
                        week_idx,
                        d.settled_screenings,
                        d.seat_capacity,
                        d.tickets_sold,
                        d.recognized_gross_minor
                    });
                }
            }
        }
        std::sort(out.begin(), out.end(),
                  [](const MovieWeeklyAggregate& a, const MovieWeeklyAggregate& b) noexcept
                  {
                      if (a.movie_id != b.movie_id) return a.movie_id < b.movie_id;
                      return a.week_index < b.week_index;
                  });
        return out;
    }

    std::vector<MovieLifetimeAggregate> retrieve_movie_lifetime_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    )
    {
        std::vector<MovieLifetimeAggregate> out;
        out.reserve(state.movie_lifetime.size());
        for (const auto& ml : state.movie_lifetime)
        {
            if (ml.currency == currency) out.push_back(ml);
        }
        std::sort(out.begin(), out.end(),
                  [](const MovieLifetimeAggregate& a, const MovieLifetimeAggregate& b) noexcept
                  {
                      return a.movie_id < b.movie_id;
                  });
        return out;
    }

    std::vector<MarketDailyAggregate> retrieve_market_daily_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    )
    {
        std::vector<MarketDailyAggregate> out;
        out.reserve(state.market_daily.size());
        for (const auto& kd : state.market_daily)
        {
            if (kd.currency == currency) out.push_back(kd);
        }
        std::sort(out.begin(), out.end(),
                  [](const MarketDailyAggregate& a, const MarketDailyAggregate& b) noexcept
                  {
                      if (a.market_id != b.market_id) return a.market_id < b.market_id;
                      return a.reporting_day < b.reporting_day;
                  });
        return out;
    }

    std::vector<MarketLifetimeAggregate> retrieve_market_lifetime_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    )
    {
        std::vector<MarketLifetimeAggregate> out;
        out.reserve(state.market_lifetime.size());
        for (const auto& kl : state.market_lifetime)
        {
            if (kl.currency == currency) out.push_back(kl);
        }
        std::sort(out.begin(), out.end(),
                  [](const MarketLifetimeAggregate& a, const MarketLifetimeAggregate& b) noexcept
                  {
                      return a.market_id < b.market_id;
                  });
        return out;
    }

    std::vector<ScreenLifetimeAggregate> retrieve_screen_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    )
    {
        std::vector<ScreenLifetimeAggregate> out;
        out.reserve(state.screen_lifetime.size());
        for (const auto& sa : state.screen_lifetime)
        {
            if (sa.currency == currency) out.push_back(sa);
        }
        std::sort(out.begin(), out.end(),
                  [](const ScreenLifetimeAggregate& a, const ScreenLifetimeAggregate& b) noexcept
                  {
                      return a.screen_id < b.screen_id;
                  });
        return out;
    }

    bool has_single_currency(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode* out_currency
    ) noexcept
    {
        if (state.currency_totals.size() > 1U) return false;
        if (state.currency_totals.size() == 1U && out_currency != nullptr)
        {
            *out_currency = state.currency_totals[0].currency;
        }
        return true;
    }

    bool try_compute_leaderboard(
        const BoxOfficeState& state,
        const LeaderboardQuery& query,
        std::vector<BoxOfficeLeaderboardEntry>& out_entries
    )
    {
        out_entries.clear();
        if (!domain::box_office::is_valid_currency(query.currency))
        {
            return false;
        }

        switch (query.metric)
        {
            case RankingMetric::DailyGross:
            {
                for (const auto& d : state.movie_daily)
                {
                    if (d.currency == query.currency && d.reporting_day == query.target_day_or_week)
                    {
                        out_entries.push_back(BoxOfficeLeaderboardEntry{
                            d.movie_id,
                            query.currency,
                            d.settled_screenings,
                            d.seat_capacity,
                            d.tickets_sold,
                            compute_capacity_weighted_occupancy(d.tickets_sold, d.seat_capacity),
                            d.recognized_gross_minor
                        });
                    }
                }
                break;
            }
            case RankingMetric::OpeningDayGross:
            case RankingMetric::OpeningThreeDayGross:
            case RankingMetric::FirstSevenDayGross:
            case RankingMetric::LifetimeGross:
            {
                out_entries.reserve(state.movie_lifetime.size());
                for (const auto& m : state.movie_lifetime)
                {
                    if (m.currency != query.currency || m.settled_screenings == 0ULL) continue;
                    std::int64_t val = m.recognized_gross_minor;
                    if (query.metric == RankingMetric::OpeningDayGross) val = m.opening_day_gross_minor;
                    else if (query.metric == RankingMetric::OpeningThreeDayGross) val = m.opening_3_day_gross_minor;
                    else if (query.metric == RankingMetric::FirstSevenDayGross) val = m.first_7_day_gross_minor;

                    out_entries.push_back(BoxOfficeLeaderboardEntry{
                        m.movie_id,
                        query.currency,
                        m.settled_screenings,
                        m.seat_capacity,
                        m.tickets_sold,
                        compute_capacity_weighted_occupancy(m.tickets_sold, m.seat_capacity),
                        val
                    });
                }
                break;
            }
            case RankingMetric::WeeklyGross:
            {
                const auto weekly = compute_movie_weekly_collections(state, query.currency, 0U);
                for (const auto& w : weekly)
                {
                    if (w.week_index == query.target_day_or_week)
                    {
                        out_entries.push_back(BoxOfficeLeaderboardEntry{
                            w.movie_id,
                            query.currency,
                            w.settled_screenings,
                            w.seat_capacity,
                            w.tickets_sold,
                            compute_capacity_weighted_occupancy(w.tickets_sold, w.seat_capacity),
                            w.recognized_gross_minor
                        });
                    }
                }
                break;
            }
            case RankingMetric::MarketLifetimeGross:
            {
                if (query.target_market_id == 0U) return false;
                for (const auto& mm : state.movie_market_lifetime)
                {
                    if (mm.currency == query.currency && mm.market_id == query.target_market_id)
                    {
                        out_entries.push_back(BoxOfficeLeaderboardEntry{
                            mm.movie_id,
                            query.currency,
                            mm.settled_screenings,
                            mm.seat_capacity,
                            mm.tickets_sold,
                            compute_capacity_weighted_occupancy(mm.tickets_sold, mm.seat_capacity),
                            mm.recognized_gross_minor
                        });
                    }
                }
                break;
            }
            default:
                return false;
        }

        sort_leaderboard(out_entries, query.top_n);
        return true;
    }

    PendingUnsettledSummary compute_unrecognized_booked_gross(
        const std::vector<domain::box_office::FinalizedScreeningInput>& population,
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    )
    {
        PendingUnsettledSummary out;
        out.currency = currency;
        for (const auto& item : population)
        {
            if (item.currency != currency) continue;
            const std::uint64_t digest = BoxOfficeEngine::compute_input_digest(item);
            if (state.settled_screening_digests.inspect(item.screening_id, digest) !=
                FlatSettlementDigestMap::LookupStatus::IdenticalMatch)
            {
                ++out.pending_screenings;
                out.unrecognized_booked_gross_minor += item.gross_booked_minor;
            }
        }
        return out;
    }
}
