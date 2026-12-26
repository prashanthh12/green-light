#ifndef GREENLIGHT_CORE_PLATFORM_FILE_SYNC_H
#define GREENLIGHT_CORE_PLATFORM_FILE_SYNC_H

#include <filesystem>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace greenlight::core::platform
{
    /** Waits until what has been written to a file is on the disk. Others may have the file open. */
    inline bool sync_file(const std::filesystem::path& file) noexcept
    {
#if defined(_WIN32)
        const HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const bool ok = FlushFileBuffers(h) != 0;
        CloseHandle(h);
        return ok;
#else
        const int fd = ::open(file.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) return false;
        const bool ok = ::fsync(fd) == 0;
        ::close(fd);
        return ok;
#endif
    }
}

#endif
