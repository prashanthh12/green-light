#ifndef GREENLIGHT_CORE_CALENDAR_CIVIL_CALENDAR_H
#define GREENLIGHT_CORE_CALENDAR_CIVIL_CALENDAR_H

#include <cstdint>
#include <cstdio>
#include <string>

namespace greenlight::core::calendar
{
    /**
     * Career simulation time is an integer count of minutes from a fixed epoch:
     * 1900-01-01 00:00 in the proleptic Gregorian calendar, simulation UTC.
     *
     * All conversions are integer-only (Howard Hinnant's days_from_civil /
     * civil_from_days) so results are bit-identical on MSVC x86_64 and
     * Android ARM64 Clang. Market-local time applies a fixed UTC offset; no
     * host timezone or DST rules are consulted.
     */
    inline constexpr std::int32_t kEpochYear = 1900;
    inline constexpr std::int32_t kMinSupportedYear = 1900;
    inline constexpr std::int32_t kMaxSupportedYear = 2400;
    inline constexpr std::int64_t kCalMinutesPerHour = 60LL;
    inline constexpr std::int64_t kCalMinutesPerDay = 1440LL;
    inline constexpr std::int64_t kCalMinutesPerWeek = 7LL * 1440LL;

    struct CivilDate
    {
        std::int32_t year = kEpochYear;
        std::uint32_t month = 1U; // 1..12
        std::uint32_t day = 1U;   // 1..31

        friend constexpr bool operator==(const CivilDate& a, const CivilDate& b) noexcept
        {
            return a.year == b.year && a.month == b.month && a.day == b.day;
        }
    };

    struct CivilDateTime
    {
        CivilDate date;
        std::uint32_t hour = 0U;
        std::uint32_t minute = 0U;
    };

    constexpr bool is_leap_year(std::int32_t y) noexcept
    {
        return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
    }

    constexpr std::uint32_t days_in_month(std::int32_t y, std::uint32_t m) noexcept
    {
        constexpr std::uint32_t kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (m < 1U || m > 12U) return 0U;
        return (m == 2U && is_leap_year(y)) ? 29U : kDays[m - 1U];
    }

    constexpr bool is_valid_date(const CivilDate& d) noexcept
    {
        return d.year >= kMinSupportedYear && d.year <= kMaxSupportedYear &&
               d.month >= 1U && d.month <= 12U &&
               d.day >= 1U && d.day <= days_in_month(d.year, d.month);
    }

    /** Days since 1970-01-01 for a proleptic Gregorian date. */
    constexpr std::int64_t days_from_civil_unix(std::int32_t y, std::uint32_t m, std::uint32_t d) noexcept
    {
        const std::int64_t yy = static_cast<std::int64_t>(y) - (m <= 2U ? 1 : 0);
        const std::int64_t era = (yy >= 0 ? yy : yy - 399) / 400;
        const std::int64_t yoe = yy - era * 400;
        const std::int64_t mp = (static_cast<std::int64_t>(m) + 9) % 12;
        const std::int64_t doy = (153 * mp + 2) / 5 + static_cast<std::int64_t>(d) - 1;
        const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    constexpr CivilDate civil_from_days_unix(std::int64_t z) noexcept
    {
        z += 719468;
        const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
        const std::int64_t doe = z - era * 146097;
        const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        const std::int64_t y = yoe + era * 400;
        const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        const std::int64_t mp = (5 * doy + 2) / 153;
        const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
        const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
        return CivilDate{
            static_cast<std::int32_t>(y + (m <= 2 ? 1 : 0)),
            static_cast<std::uint32_t>(m),
            static_cast<std::uint32_t>(d)
        };
    }

    inline constexpr std::int64_t kEpochUnixDays = days_from_civil_unix(kEpochYear, 1U, 1U);

    /** Day index relative to the career epoch (1900-01-01 = day 0). */
    constexpr std::int64_t epoch_day_from_date(const CivilDate& d) noexcept
    {
        return days_from_civil_unix(d.year, d.month, d.day) - kEpochUnixDays;
    }

    constexpr CivilDate date_from_epoch_day(std::int64_t day) noexcept
    {
        return civil_from_days_unix(day + kEpochUnixDays);
    }

    constexpr std::int64_t minute_from_date(const CivilDate& d, std::uint32_t hour = 0U, std::uint32_t minute = 0U) noexcept
    {
        return epoch_day_from_date(d) * kCalMinutesPerDay +
               static_cast<std::int64_t>(hour) * kCalMinutesPerHour +
               static_cast<std::int64_t>(minute);
    }

    constexpr std::int64_t floor_div(std::int64_t a, std::int64_t b) noexcept
    {
        const std::int64_t q = a / b;
        return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
    }

    constexpr CivilDateTime datetime_from_minute(std::int64_t minute) noexcept
    {
        const std::int64_t day = floor_div(minute, kCalMinutesPerDay);
        const std::int64_t rem = minute - day * kCalMinutesPerDay;
        return CivilDateTime{
            date_from_epoch_day(day),
            static_cast<std::uint32_t>(rem / kCalMinutesPerHour),
            static_cast<std::uint32_t>(rem % kCalMinutesPerHour)
        };
    }

    constexpr CivilDate date_from_minute(std::int64_t minute) noexcept
    {
        return datetime_from_minute(minute).date;
    }

    /** 0 = Monday ... 6 = Sunday (ISO-8601 order). 1900-01-01 was a Monday. */
    constexpr std::uint32_t weekday_from_minute(std::int64_t minute) noexcept
    {
        const std::int64_t day = floor_div(minute, kCalMinutesPerDay);
        const std::int64_t w = day % 7;
        return static_cast<std::uint32_t>(w < 0 ? w + 7 : w);
    }

    /** First minute of the day containing `minute`. */
    constexpr std::int64_t start_of_day(std::int64_t minute) noexcept
    {
        return floor_div(minute, kCalMinutesPerDay) * kCalMinutesPerDay;
    }

    /** First minute of the calendar month after the one containing `minute`. */
    constexpr std::int64_t start_of_next_month(std::int64_t minute) noexcept
    {
        const CivilDate d = date_from_minute(minute);
        const CivilDate next = (d.month == 12U)
            ? CivilDate{d.year + 1, 1U, 1U}
            : CivilDate{d.year, d.month + 1U, 1U};
        return minute_from_date(next);
    }

    /** First minute of the calendar year after the one containing `minute`. */
    constexpr std::int64_t start_of_next_year(std::int64_t minute) noexcept
    {
        return minute_from_date(CivilDate{date_from_minute(minute).year + 1, 1U, 1U});
    }

    /**
     * Adds whole calendar months, clamping the day to the target month's
     * length (Jan 31 + 1 month = Feb 28/29) and keeping the time of day.
     */
    constexpr std::int64_t add_months(std::int64_t minute, std::int32_t months) noexcept
    {
        const CivilDateTime dt = datetime_from_minute(minute);
        const std::int64_t month_index = static_cast<std::int64_t>(dt.date.year) * 12 +
                                         static_cast<std::int64_t>(dt.date.month - 1U) + months;
        const std::int32_t y = static_cast<std::int32_t>(floor_div(month_index, 12));
        const std::uint32_t m = static_cast<std::uint32_t>(month_index - static_cast<std::int64_t>(y) * 12) + 1U;
        const std::uint32_t dim = days_in_month(y, m);
        const std::uint32_t d = dt.date.day > dim ? dim : dt.date.day;
        return minute_from_date(CivilDate{y, m, d}, dt.hour, dt.minute);
    }

    /** Whole years between two minutes (age in completed years). */
    constexpr std::int32_t completed_years_between(std::int64_t from_minute, std::int64_t to_minute) noexcept
    {
        const CivilDate a = date_from_minute(from_minute);
        const CivilDate b = date_from_minute(to_minute);
        std::int32_t years = b.year - a.year;
        if (b.month < a.month || (b.month == a.month && b.day < a.day)) --years;
        return years;
    }

    inline std::string format_date(const CivilDate& d)
    {
        char buf[24] = {};
        std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u", static_cast<int>(d.year), d.month, d.day);
        return std::string(buf);
    }

    inline std::string format_minute(std::int64_t minute)
    {
        const CivilDateTime dt = datetime_from_minute(minute);
        char buf[32] = {};
        std::snprintf(
            buf, sizeof(buf), "%04d-%02u-%02u %02u:%02u",
            static_cast<int>(dt.date.year), dt.date.month, dt.date.day, dt.hour, dt.minute
        );
        return std::string(buf);
    }
}

#endif
