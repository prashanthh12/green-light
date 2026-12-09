#ifndef GREENLIGHT_CORE_CALENDAR_SIMULATION_CLOCK_H
#define GREENLIGHT_CORE_CALENDAR_SIMULATION_CLOCK_H

#include <cstdint>
#include <limits>
#include <string>

namespace greenlight::core::calendar
{
    /**
     * Deterministic integer game-day counter with overflow protection.
     */
    class SimulationClock
    {
    public:
        explicit SimulationClock(std::uint64_t start_day = 0ULL) noexcept
            : current_day_(start_day)
        {
        }

        std::uint64_t current_day() const noexcept
        {
            return current_day_;
        }

        bool try_advance_days(
            std::uint64_t days,
            std::string* error_message = nullptr
        )
        {
            if (days == 0ULL)
            {
                if (error_message != nullptr)
                {
                    *error_message = "Day increment must be greater than zero.";
                }
                return false;
            }

            if (current_day_ > std::numeric_limits<std::uint64_t>::max() - days)
            {
                if (error_message != nullptr)
                {
                    *error_message = "Simulation clock day counter overflow.";
                }
                return false;
            }

            current_day_ += days;
            return true;
        }

    private:
        std::uint64_t current_day_ = 0ULL;
    };

    inline constexpr std::int64_t kMinutesPerHour = 60LL;
    inline constexpr std::int64_t kMinutesPerDay = 1440LL;

    inline std::int64_t hour_bucket_from_minute(std::int64_t minute) noexcept
    {
        return (minute >= 0) ? (minute / kMinutesPerHour) : -1LL;
    }

    inline std::int64_t day_bucket_from_minute(std::int64_t minute) noexcept
    {
        return (minute >= 0) ? (minute / kMinutesPerDay) : -1LL;
    }

    /**
     * Checked integer simulation clock tracking elapsed minutes from a benchmark epoch.
     */
    class MinuteClock
    {
    public:
        explicit MinuteClock(std::int64_t start_minute = 0LL) noexcept
            : current_minute_(start_minute >= 0 ? start_minute : 0LL)
        {
        }

        std::int64_t current_minute() const noexcept { return current_minute_; }
        std::int64_t current_hour() const noexcept { return current_minute_ / kMinutesPerHour; }
        std::int64_t current_day() const noexcept { return current_minute_ / kMinutesPerDay; }

        bool try_advance_minutes(
            std::int64_t minutes,
            std::string* error_message = nullptr
        )
        {
            if (minutes <= 0LL)
            {
                if (error_message != nullptr)
                {
                    *error_message = "Minute increment must be greater than zero.";
                }
                return false;
            }
            if (current_minute_ > std::numeric_limits<std::int64_t>::max() - minutes)
            {
                if (error_message != nullptr)
                {
                    *error_message = "MinuteClock overflow.";
                }
                return false;
            }
            current_minute_ += minutes;
            return true;
        }

        bool try_advance_hours(std::int64_t hours, std::string* error_message = nullptr)
        {
            if (hours <= 0LL || hours > std::numeric_limits<std::int64_t>::max() / kMinutesPerHour)
            {
                if (error_message != nullptr) *error_message = "Invalid hour increment.";
                return false;
            }
            return try_advance_minutes(hours * kMinutesPerHour, error_message);
        }

        bool try_advance_days(std::int64_t days, std::string* error_message = nullptr)
        {
            if (days <= 0LL || days > std::numeric_limits<std::int64_t>::max() / kMinutesPerDay)
            {
                if (error_message != nullptr) *error_message = "Invalid day increment.";
                return false;
            }
            return try_advance_minutes(days * kMinutesPerDay, error_message);
        }

    private:
        std::int64_t current_minute_ = 0LL;
    };
}

#endif
