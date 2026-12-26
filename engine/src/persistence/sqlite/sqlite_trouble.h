#ifndef GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_TROUBLE_H
#define GREENLIGHT_PERSISTENCE_SQLITE_SQLITE_TROUBLE_H

#include "sqlite3.h"

#include <cstdint>

namespace greenlight::persistence::sqlite
{
    /** What is wrong with the disk or the file, not with a request (T7.5). */
    enum class Trouble : std::uint8_t
    {
        None = 0,
        DiskFull = 1,
        DiskError = 2,
        Damaged = 3,
        WriteProtected = 4
    };

    /**
     * The first trouble SQLite reported on this thread since forget_trouble().
     * Errors travel through the engine as text, and undoing a transaction clears
     * what the connection says, so the kind of trouble is kept here on its way.
     * It means something only if the work it belongs to has failed.
     */
    inline thread_local Trouble t_trouble = Trouble::None;

    inline Trouble trouble() noexcept { return t_trouble; }
    inline void forget_trouble() noexcept { t_trouble = Trouble::None; }
    inline void note_trouble(Trouble t) noexcept
    {
        if (t_trouble == Trouble::None) t_trouble = t;
    }

    inline void note_trouble(int rc) noexcept
    {
        switch (rc & 0xFF)
        {
        case SQLITE_FULL: note_trouble(Trouble::DiskFull); break;
        case SQLITE_IOERR:
        case SQLITE_CANTOPEN: note_trouble(Trouble::DiskError); break;
        case SQLITE_CORRUPT:
        case SQLITE_NOTADB: note_trouble(Trouble::Damaged); break;
        case SQLITE_READONLY:
        case SQLITE_PERM: note_trouble(Trouble::WriteProtected); break;
        default: break;
        }
    }
}

#endif
