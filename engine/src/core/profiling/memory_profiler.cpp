#include "memory_profiler.h"

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <psapi.h>
#elif defined(__ANDROID__) || defined(__linux__)
    #include <cctype>
    #include <fstream>
    #include <sstream>
    #include <sys/resource.h>
#endif

namespace greenlight::core::profiling
{
#if defined(__ANDROID__) || defined(__linux__)
    namespace
    {
        bool parse_proc_status_kb(
            const std::string& line,
            const char* key,
            std::uint64_t& out_bytes
        ) noexcept
        {
            const std::size_t key_len = std::char_traits<char>::length(key);
            if (line.compare(0U, key_len, key) != 0)
            {
                return false;
            }

            std::size_t pos = key_len;
            while (pos < line.size() &&
                   std::isspace(static_cast<unsigned char>(line[pos])))
            {
                ++pos;
            }

            std::uint64_t kb_value = 0ULL;
            bool any_digit = false;
            while (pos < line.size() &&
                   std::isdigit(static_cast<unsigned char>(line[pos])))
            {
                any_digit = true;
                kb_value = (kb_value * 10ULL) + static_cast<std::uint64_t>(line[pos] - '0');
                ++pos;
            }

            if (!any_digit)
            {
                return false;
            }

            out_bytes = kb_value * 1024ULL;
            return true;
        }
    }
#endif

    ProcessMemorySnapshot capture_process_memory() noexcept
    {
        ProcessMemorySnapshot snap;

#if defined(_WIN32)
        snap.platform_name = "Windows";
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        pmc.cb = sizeof(pmc);
        if (GetProcessMemoryInfo(
                GetCurrentProcess(),
                reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                sizeof(pmc)) != 0)
        {
            snap.available = true;
            snap.current_rss_bytes = static_cast<std::uint64_t>(pmc.WorkingSetSize);
            snap.has_current_rss = true;
            snap.peak_rss_bytes = static_cast<std::uint64_t>(pmc.PeakWorkingSetSize);
            snap.has_peak_rss = true;
            snap.private_bytes = static_cast<std::uint64_t>(pmc.PrivateUsage);
            snap.has_private_bytes = true;
        }
        else
        {
            snap.error = "GetProcessMemoryInfo failed.";
        }
#elif defined(__ANDROID__) || defined(__linux__)
    #if defined(__ANDROID__)
        snap.platform_name = "Android";
    #else
        snap.platform_name = "Linux";
    #endif

        std::ifstream status_file("/proc/self/status");
        if (status_file.is_open())
        {
            std::string line;
            while (std::getline(status_file, line))
            {
                std::uint64_t bytes = 0ULL;
                if (parse_proc_status_kb(line, "VmRSS:", bytes))
                {
                    snap.current_rss_bytes = bytes;
                    snap.has_current_rss = true;
                }
                else if (parse_proc_status_kb(line, "VmHWM:", bytes))
                {
                    snap.peak_rss_bytes = bytes;
                    snap.has_peak_rss = true;
                }
                else if (parse_proc_status_kb(line, "RssAnon:", bytes))
                {
                    snap.private_bytes = bytes;
                    snap.has_private_bytes = true;
                }
            }
        }
        else
        {
            snap.error = "Unable to open /proc/self/status.";
        }

        rusage usage{};
        if (getrusage(RUSAGE_SELF, &usage) == 0 && usage.ru_maxrss >= 0)
        {
            snap.max_rss_rusage_bytes = static_cast<std::uint64_t>(usage.ru_maxrss) * 1024ULL;
            snap.has_max_rss_rusage = true;
            if (!snap.has_peak_rss)
            {
                snap.peak_rss_bytes = snap.max_rss_rusage_bytes;
                snap.has_peak_rss = true;
            }
        }

        snap.available = snap.has_current_rss || snap.has_peak_rss || snap.has_max_rss_rusage;
#else
        snap.platform_name = "Unsupported";
        snap.available = false;
        snap.error = "Process memory profiling is not implemented on this platform.";
#endif

        return snap;
    }
}
