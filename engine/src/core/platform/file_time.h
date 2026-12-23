#ifndef GREENLIGHT_CORE_PLATFORM_FILE_TIME_H
#define GREENLIGHT_CORE_PLATFORM_FILE_TIME_H

#include <chrono>
#include <cstdint>
#include <filesystem>

namespace greenlight::core::platform
{
    /**
     * Whole Unix seconds for a file time.
     *
     * The epoch of file_time_type belongs to the standard library (1601 on
     * MSVC, 1970 on libc++), so its time_since_epoch() is not a Unix time.
     * std::chrono::clock_cast is missing from the NDK's libc++ (r28), so the
     * gap between the epochs is measured instead. Both clocks read the same
     * system time and the epochs are whole seconds apart, so rounding the gap
     * makes the result exact and keeps the order of the file times.
     */
    inline std::int64_t unix_seconds_from_file_time(std::filesystem::file_time_type time)
    {
        namespace ch = std::chrono;
        const auto file_now = std::filesystem::file_time_type::clock::now().time_since_epoch();
        const auto unix_now = ch::system_clock::now().time_since_epoch();
        const ch::seconds epoch_gap = ch::round<ch::seconds>(file_now - unix_now);
        return static_cast<std::int64_t>((ch::floor<ch::seconds>(time.time_since_epoch()) - epoch_gap).count());
    }
}

#endif
