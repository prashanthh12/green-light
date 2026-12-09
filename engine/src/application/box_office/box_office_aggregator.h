#ifndef GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_AGGREGATOR_H
#define GREENLIGHT_APPLICATION_BOX_OFFICE_BOX_OFFICE_AGGREGATOR_H

#include "../../domain/box_office/box_office_types.h"
#include "box_office_state.h"

#include <cstdint>
#include <vector>

namespace greenlight::application::box_office
{
    struct BoxOfficeLeaderboardEntry
    {
        std::uint32_t movie_id = 0U;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::uint64_t settled_screenings = 0ULL;
        std::uint64_t total_capacity = 0ULL;
        std::uint64_t tickets_sold = 0ULL;
        double occupancy_ratio = 0.0;
        std::int64_t recognized_gross_minor = 0LL;
    };

    enum class RankingMetric : std::uint8_t
    {
        DailyGross = 0,
        OpeningDayGross = 1,
        OpeningThreeDayGross = 2,
        FirstSevenDayGross = 3,
        WeeklyGross = 4,
        LifetimeGross = 5,
        MarketLifetimeGross = 6
    };

    struct LeaderboardQuery
    {
        RankingMetric metric = RankingMetric::LifetimeGross;
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::int64_t target_day_or_week = 0LL; // reporting_day for DailyGross; release_week for WeeklyGross
        std::uint32_t target_market_id = 0U;   // required for MarketLifetimeGross
        std::size_t top_n = 10U;               // 0 = return all matching entries
    };

    struct PendingUnsettledSummary
    {
        domain::box_office::CurrencyCode currency = domain::box_office::CurrencyCode::SYN_USD;
        std::uint64_t pending_screenings = 0ULL;
        std::int64_t unrecognized_booked_gross_minor = 0LL;
    };

    double compute_capacity_weighted_occupancy(
        std::uint64_t tickets_sold,
        std::uint64_t total_capacity
    ) noexcept;

    std::vector<MovieDailyAggregate> retrieve_movie_daily_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    );

    std::vector<MovieWeeklyAggregate> compute_movie_weekly_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency,
        std::uint32_t movie_id = 0U
    );

    std::vector<MovieLifetimeAggregate> retrieve_movie_lifetime_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    );

    std::vector<MarketDailyAggregate> retrieve_market_daily_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    );

    std::vector<MarketLifetimeAggregate> retrieve_market_lifetime_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    );

    std::vector<ScreenLifetimeAggregate> retrieve_screen_collections(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    );

    /**
     * Checks whether querying/aggregating across `state` without currency filtering
     * would illegally mix distinct currencies.
     */
    bool has_single_currency(
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode* out_currency = nullptr
    ) noexcept;

    bool try_compute_leaderboard(
        const BoxOfficeState& state,
        const LeaderboardQuery& query,
        std::vector<BoxOfficeLeaderboardEntry>& out_entries
    );

    PendingUnsettledSummary compute_unrecognized_booked_gross(
        const std::vector<domain::box_office::FinalizedScreeningInput>& population,
        const BoxOfficeState& state,
        domain::box_office::CurrencyCode currency
    );
}

#endif
