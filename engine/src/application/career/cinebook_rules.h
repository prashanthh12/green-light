#ifndef GREENLIGHT_APPLICATION_CAREER_CINEBOOK_RULES_H
#define GREENLIGHT_APPLICATION_CAREER_CINEBOOK_RULES_H

#include "release_rules.h"

#include <cstddef>
#include <cstdint>

/**
 * CineBook (ADR 0022): extra shows, advance sales and clashes. Constants and
 * small rules only; the read models of the presentation layer use them too.
 * Every value here is PROVISIONAL.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleCineBook = 29;
    inline constexpr const char* kCineBookVersion = "t6-cinebook-1";

    // ------------------------------------------------------------ people who are interested
    /** Of the visits to cinemas in a year, one in so many is by somebody who marks a film everybody knows and wants. */
    inline constexpr std::int64_t kInterestedOneIn = 1'000;

    // ------------------------------------------------------------ extra shows
    inline constexpr std::int64_t kMostExtraPerHall = 2;       // one early in the morning, one after midnight
    inline constexpr std::int64_t kExtraOneBp = 9'000;         // a chain opens early or late for a film on course to fill nine seats in ten,
    inline constexpr std::int64_t kExtraTwoBp = 12'500;        // and does both when a quarter more people want to come than fit
    inline constexpr std::int64_t kChainMoodBp = 800;          // some chains are bolder than others
    inline constexpr std::int64_t kDistributorSaysPct = 10;    // of its reputation above or below the middle, in bp
    inline constexpr std::int64_t kExtraHallsPct = 50;         // of its halls a chain opens early or late on one day, for all films together
    inline constexpr std::int64_t kAskAgainDays = 2;
    inline constexpr std::int64_t kNpcAsksBp = 10'000;         // rival studios ask when a day is on course to sell out

    /** What a chain wants to see before it adds shows: how full a day will be, in bp of its seats. */
    inline constexpr std::int64_t extra_shows_wanted_bp(std::int64_t mood_bp, std::int64_t distributor_reputation) noexcept
    {
        return kExtraOneBp + mood_bp - (distributor_reputation - 5'000) * kDistributorSaysPct / 100;
    }
    /** Extra shows a hall gets on a day that is on course to fill `course_bp` of its seats (10000: all of them). */
    inline constexpr std::int64_t extra_per_hall(std::int64_t course_bp, std::int64_t wanted_bp) noexcept
    {
        return course_bp >= wanted_bp + kExtraTwoBp - kExtraOneBp ? 2 : (course_bp >= wanted_bp ? 1 : 0);
    }
    /** How full a day will be when `sold` tickets are held `days_ahead` days before it (bp of `seats`). */
    inline constexpr std::int64_t on_course_bp(std::int64_t sold, std::int64_t seats, std::int64_t days_ahead) noexcept
    {
        if (seats <= 0 || days_ahead < 0 || days_ahead > 7) return 0;
        return sold * 10'000 / kCumulativeAdvanceBp[days_ahead] * 10'000 / seats;
    }

    // ------------------------------------------------------------ advance sales
    /** Round numbers worth a mention, for tickets bought before the opening day. */
    inline constexpr std::int64_t kBookingMilestones[] = {10'000,    50'000,    100'000,   250'000,    500'000,   1'000'000,
                                                          2'500'000, 5'000'000, 10'000'000, 25'000'000, 50'000'000};

    // ------------------------------------------------------------ clashes
    inline constexpr std::int64_t kClashSpreadPct = 20;        // a forecast says "between a fifth less and a fifth more"
    inline constexpr std::int64_t kClashStillPlayingBp = 200;  // films already in cinemas count when they still draw this much of a week's visits
    inline constexpr std::size_t kClashFilms = 12;
}

#endif
