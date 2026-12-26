#ifndef GREENLIGHT_TESTS_SUPPORT_FAULT_DISK_H
#define GREENLIGHT_TESTS_SUPPORT_FAULT_DISK_H

// A disk that fails on purpose (T7.5). It stands between SQLite and the real
// files of the system and can
// - run out of room: files may only grow by so many bytes,
// - fail one write, or every write from there on, with an error,
// - lose its power: from one write on nothing works any more, and what was
//   written but not yet synced is on the disk only in part, sector by sector.
//
// Everything SQLite does goes through it while it is installed, on every
// thread. Files the game copies itself (std::filesystem) do not.

#include "../../src/core/hash/fnv1a.h"
#include "../../src/core/platform/utf8_path.h"
#include "sqlite3.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace greenlight::tests
{
    class FaultDisk
    {
    public:
        static FaultDisk& get()
        {
            static FaultDisk disk;
            return disk;
        }

        /** From now on every connection that is opened uses this disk. It works as usual until it is told to fail. */
        bool install()
        {
            reset();
            return sqlite3_vfs_register(&vfs_, 1) == SQLITE_OK;
        }

        /** Connections opened from now on use the real disk again. */
        void remove()
        {
            reset();
            sqlite3_vfs_register(real_, 1);
            sqlite3_vfs_unregister(&vfs_);
        }

        void reset()
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            room_ = -1;
            fail_at_ = -1;
            fail_code_ = SQLITE_FULL;
            fail_on_ = false;
            cut_at_ = -1;
            dead_ = false;
            writes_ = 0;
            failures_ = 0;
            unsynced_.clear();
        }

        /** Files may grow by `bytes` more. A negative number: as much as they like. */
        void set_room(std::int64_t bytes)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            room_ = bytes;
        }

        /** The n-th write from now fails with `code`, and with `stay` every one after it as well. */
        void fail_write(std::int64_t n, int code, bool stay)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            fail_at_ = writes_ + n;
            fail_code_ = code;
            fail_on_ = stay;
        }

        /** The power fails at the n-th write from now. */
        void cut_power(std::int64_t n)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            cut_at_ = writes_ + n;
        }

        bool dead()
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return dead_;
        }

        std::int64_t writes()
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return writes_;
        }

        /** How many calls were refused. */
        std::int64_t failures()
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return failures_;
        }

        /**
         * After a power cut, once every connection is closed: takes back what had not been synced, all of it, half of
         * its sectors or none, as `seed` says. Then the disk works again.
         */
        void power_back(std::uint64_t seed)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (auto& [path, writes] : unsynced_)
            {
                if (writes.empty()) continue;
                seed = core::hash::splitmix64(seed);
                const int lost = static_cast<int>(seed % 3U); // 0: everything arrived, 1: some sectors, 2: nothing
                if (lost == 0) continue;
                const std::filesystem::path p = core::platform::path_from_utf8(path);
                std::error_code ec;
                if (!std::filesystem::exists(p, ec)) continue;
                {
                    std::fstream f(p, std::ios::binary | std::ios::in | std::ios::out);
                    for (auto w = writes.rbegin(); w != writes.rend(); ++w)
                    {
                        for (std::size_t at = 0; at < w->before.size(); at += kSector)
                        {
                            seed = core::hash::splitmix64(seed);
                            if (lost == 1 && (seed & 1U) == 0U) continue;
                            f.seekp(static_cast<std::streamoff>(w->offset + static_cast<std::int64_t>(at)));
                            f.write(w->before.data() + at, static_cast<std::streamsize>(std::min(kSector, w->before.size() - at)));
                        }
                    }
                }
                if (lost == 2) std::filesystem::resize_file(p, static_cast<std::uintmax_t>(writes.front().size_before), ec);
            }
            unsynced_.clear();
            dead_ = false;
            cut_at_ = -1;
        }

    private:
        static constexpr std::size_t kSector = 512U;

        struct Unsynced
        {
            std::int64_t offset = 0;
            std::int64_t size_before = 0;
            std::string before; // what stood there; zeros where the file had not been that long
        };

        struct File
        {
            sqlite3_file base;
            sqlite3_file* real;
            bool lasting; // a file that must outlive the process: a database or its log
            char path[1024];
        };

        FaultDisk()
        {
            real_ = sqlite3_vfs_find(nullptr);
            vfs_ = *real_;
            vfs_.pNext = nullptr;
            vfs_.zName = "greenlight-fault-disk";
            vfs_.szOsFile = static_cast<int>(sizeof(File)) + real_->szOsFile;
            vfs_.xOpen = &FaultDisk::open;
            vfs_.xDelete = &FaultDisk::unlink;
            vfs_.xAccess = [](sqlite3_vfs*, const char* n, int f, int* r) { return get().real_->xAccess(get().real_, n, f, r); };
            vfs_.xFullPathname = [](sqlite3_vfs*, const char* n, int s, char* o) { return get().real_->xFullPathname(get().real_, n, s, o); };
        }

        static File* self(sqlite3_file* f) { return reinterpret_cast<File*>(f); }

        /** Whether a call that changes the disk is refused. The caller holds the mutex. */
        int refuse(bool counts)
        {
            if (dead_) return ++failures_, SQLITE_IOERR;
            if (!counts) return SQLITE_OK;
            ++writes_;
            if (cut_at_ >= 0 && writes_ >= cut_at_)
            {
                dead_ = true;
                return ++failures_, SQLITE_IOERR;
            }
            if (fail_at_ >= 0 && (writes_ == fail_at_ || (fail_on_ && writes_ > fail_at_))) return ++failures_, fail_code_;
            return SQLITE_OK;
        }

        static int open(sqlite3_vfs*, const char* name, sqlite3_file* file, int flags, int* out_flags)
        {
            FaultDisk& d = get();
            File* f = self(file);
            std::memset(f, 0, sizeof(File));
            f->real = reinterpret_cast<sqlite3_file*>(reinterpret_cast<char*>(file) + sizeof(File));
            {
                const std::lock_guard<std::mutex> lock(d.mutex_);
                if (d.dead_) return ++d.failures_, SQLITE_CANTOPEN;
            }
            const int rc = d.real_->xOpen(d.real_, name, f->real, flags, out_flags);
            if (f->real->pMethods == nullptr) return rc;
            f->lasting = name != nullptr && (flags & (SQLITE_OPEN_MAIN_DB | SQLITE_OPEN_WAL | SQLITE_OPEN_MAIN_JOURNAL)) != 0;
            if (name != nullptr) std::snprintf(f->path, sizeof(f->path), "%s", name);
            f->base.pMethods = methods();
            return rc;
        }

        static int unlink(sqlite3_vfs*, const char* name, int sync_dir)
        {
            FaultDisk& d = get();
            {
                const std::lock_guard<std::mutex> lock(d.mutex_);
                if (const int rc = d.refuse(true); rc != SQLITE_OK) return rc == SQLITE_IOERR ? SQLITE_IOERR_DELETE : rc;
                if (d.room_ >= 0)
                {
                    std::error_code ec;
                    const auto size = std::filesystem::file_size(core::platform::path_from_utf8(name), ec);
                    if (!ec) d.room_ += static_cast<std::int64_t>(size);
                }
                d.unsynced_.erase(name);
            }
            return d.real_->xDelete(d.real_, name, sync_dir);
        }

        static int write(sqlite3_file* file, const void* data, int amount, sqlite3_int64 offset)
        {
            FaultDisk& d = get();
            File* f = self(file);
            const std::lock_guard<std::mutex> lock(d.mutex_);
            if (const int rc = d.refuse(true); rc != SQLITE_OK) return rc;
            sqlite3_int64 size = 0;
            f->real->pMethods->xFileSize(f->real, &size);
            const std::int64_t more = offset + amount - size;
            if (d.room_ >= 0 && more > 0)
            {
                if (more > d.room_) return ++d.failures_, SQLITE_FULL;
                d.room_ -= more;
            }
            if (d.cut_at_ >= 0 && f->lasting)
            {
                Unsynced u;
                u.offset = offset;
                u.size_before = size;
                u.before.assign(static_cast<std::size_t>(amount), '\0');
                f->real->pMethods->xRead(f->real, u.before.data(), amount, offset); // past the end it fills up with zeros
                d.unsynced_[f->path].push_back(std::move(u));
            }
            return f->real->pMethods->xWrite(f->real, data, amount, offset);
        }

        static int truncate(sqlite3_file* file, sqlite3_int64 size)
        {
            FaultDisk& d = get();
            File* f = self(file);
            const std::lock_guard<std::mutex> lock(d.mutex_);
            if (const int rc = d.refuse(true); rc != SQLITE_OK) return rc;
            sqlite3_int64 now = 0;
            f->real->pMethods->xFileSize(f->real, &now);
            if (d.room_ >= 0 && now > size) d.room_ += now - size;
            return f->real->pMethods->xTruncate(f->real, size);
        }

        static int sync(sqlite3_file* file, int flags)
        {
            FaultDisk& d = get();
            File* f = self(file);
            const std::lock_guard<std::mutex> lock(d.mutex_);
            if (const int rc = d.refuse(false); rc != SQLITE_OK) return rc;
            const int rc = f->real->pMethods->xSync(f->real, flags);
            if (rc == SQLITE_OK) d.unsynced_.erase(f->path);
            return rc;
        }

        static int close(sqlite3_file* file)
        {
            File* f = self(file);
            return f->real->pMethods != nullptr ? f->real->pMethods->xClose(f->real) : SQLITE_OK;
        }

#define GREENLIGHT_PASS_ON(call) { return self(f)->real->pMethods->call; }
        static const sqlite3_io_methods* methods()
        {
            static const sqlite3_io_methods m = {
                3,
                &FaultDisk::close,
                [](sqlite3_file* f, void* p, int n, sqlite3_int64 o) GREENLIGHT_PASS_ON(xRead(self(f)->real, p, n, o)),
                &FaultDisk::write,
                &FaultDisk::truncate,
                &FaultDisk::sync,
                [](sqlite3_file* f, sqlite3_int64* s) GREENLIGHT_PASS_ON(xFileSize(self(f)->real, s)),
                [](sqlite3_file* f, int l) GREENLIGHT_PASS_ON(xLock(self(f)->real, l)),
                [](sqlite3_file* f, int l) GREENLIGHT_PASS_ON(xUnlock(self(f)->real, l)),
                [](sqlite3_file* f, int* r) GREENLIGHT_PASS_ON(xCheckReservedLock(self(f)->real, r)),
                [](sqlite3_file* f, int op, void* a) GREENLIGHT_PASS_ON(xFileControl(self(f)->real, op, a)),
                [](sqlite3_file* f) GREENLIGHT_PASS_ON(xSectorSize(self(f)->real)),
                [](sqlite3_file* f) GREENLIGHT_PASS_ON(xDeviceCharacteristics(self(f)->real)),
                [](sqlite3_file* f, int r, int s, int e, void volatile** p) GREENLIGHT_PASS_ON(xShmMap(self(f)->real, r, s, e, p)),
                [](sqlite3_file* f, int o, int n, int l) GREENLIGHT_PASS_ON(xShmLock(self(f)->real, o, n, l)),
                [](sqlite3_file* f) { self(f)->real->pMethods->xShmBarrier(self(f)->real); },
                [](sqlite3_file* f, int del) GREENLIGHT_PASS_ON(xShmUnmap(self(f)->real, del)),
                [](sqlite3_file* f, sqlite3_int64 o, int n, void** p) GREENLIGHT_PASS_ON(xFetch(self(f)->real, o, n, p)),
                [](sqlite3_file* f, sqlite3_int64 o, void* p) GREENLIGHT_PASS_ON(xUnfetch(self(f)->real, o, p)),
            };
            return &m;
        }
#undef GREENLIGHT_PASS_ON

        sqlite3_vfs vfs_{};
        sqlite3_vfs* real_ = nullptr;
        std::mutex mutex_; // guards everything below
        std::int64_t room_ = -1;
        std::int64_t fail_at_ = -1;
        int fail_code_ = SQLITE_FULL;
        bool fail_on_ = false;
        std::int64_t cut_at_ = -1;
        bool dead_ = false;
        std::int64_t writes_ = 0;
        std::int64_t failures_ = 0;
        std::map<std::string, std::vector<Unsynced>> unsynced_;
    };
}

#endif
