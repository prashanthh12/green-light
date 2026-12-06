#ifndef GREENLIGHT_CORE_PROFILING_MEMORY_PROFILER_H
#define GREENLIGHT_CORE_PROFILING_MEMORY_PROFILER_H

#include <cstdint>
#include <string>

namespace greenlight::core::profiling
{
    /**
     * Normalized process memory snapshot in bytes.
     * Boolean availability flags distinguish unsupported/unavailable OS metrics
     * from genuine zero readings.
     */
    struct ProcessMemorySnapshot
    {
        bool available = false;

        // Current resident memory: Windows WorkingSetSize / Linux-Android VmRSS.
        std::uint64_t current_rss_bytes = 0ULL;
        bool has_current_rss = false;

        // Peak resident memory: Windows PeakWorkingSetSize / Linux-Android VmHWM.
        std::uint64_t peak_rss_bytes = 0ULL;
        bool has_peak_rss = false;

        // Private committed / anonymous memory:
        // Windows PROCESS_MEMORY_COUNTERS_EX::PrivateUsage / Linux-Android RssAnon.
        std::uint64_t private_bytes = 0ULL;
        bool has_private_bytes = false;

        // Peak RSS from getrusage(RUSAGE_SELF).ru_maxrss on POSIX/Android.
        std::uint64_t max_rss_rusage_bytes = 0ULL;
        bool has_max_rss_rusage = false;

        std::string platform_name;
        std::string error;
    };

    inline double bytes_to_mib(std::uint64_t bytes) noexcept
    {
        return static_cast<double>(bytes) / (1024.0 * 1024.0);
    }

    inline double bytes_to_decimal_mb(std::uint64_t bytes) noexcept
    {
        return static_cast<double>(bytes) / 1'000'000.0;
    }

    ProcessMemorySnapshot capture_process_memory() noexcept;
}

#endif
