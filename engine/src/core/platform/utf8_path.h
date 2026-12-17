#ifndef GREENLIGHT_CORE_PLATFORM_UTF8_PATH_H
#define GREENLIGHT_CORE_PLATFORM_UTF8_PATH_H

#include <filesystem>
#include <string>

namespace greenlight::core::platform
{
    /**
     * UTF-8 is the only string encoding used for file paths in the engine:
     * Godot hands us UTF-8 and SQLite opens UTF-8. On Windows,
     * std::filesystem::path(std::string) and path::string() use the ANSI code
     * page instead, which corrupts non-ASCII user folders (e.g. C:\Users\José).
     * Always cross between std::string and std::filesystem::path through these.
     */
    inline std::filesystem::path path_from_utf8(const std::string& utf8)
    {
        return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
    }

    inline std::string utf8_from_path(const std::filesystem::path& path)
    {
        const std::u8string u = path.u8string();
        return std::string(reinterpret_cast<const char*>(u.data()), u.size());
    }

    /** Appends a suffix (e.g. "-wal") without an encoding round trip. */
    inline std::filesystem::path with_suffix(std::filesystem::path path, const char* suffix)
    {
        path += suffix;
        return path;
    }
}

#endif
