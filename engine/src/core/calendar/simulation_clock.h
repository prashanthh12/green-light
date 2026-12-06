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
}

#endif
