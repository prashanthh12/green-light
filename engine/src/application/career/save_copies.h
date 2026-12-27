#ifndef GREENLIGHT_APPLICATION_CAREER_SAVE_COPIES_H
#define GREENLIGHT_APPLICATION_CAREER_SAVE_COPIES_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

/**
 * T7.5 safe saves (ADR 0030): earlier versions of a career, kept beside it.
 *
 *   <careers>/<uuid>/career.sqlite3            the career
 *   <careers>/<uuid>/career.sqlite3.ready      a whole career on its way to that place
 *   <careers>/<uuid>/backups/<kind>_<UTC>.sqlite3
 *
 * - While a career is open, a thread of its own copies it: when it is opened, and
 *   later every half hour of play. The writer does not wait for it. A copy is
 *   checked before it counts, so a damaged career never pushes out a good copy.
 * - The career's own file is never written over. It is moved aside, then the new
 *   one takes its place. If the game ends between the two, the next start
 *   finishes the work (`finish_interrupted_saves`).
 * - All numbers in CopyRules are provisional.
 */
namespace greenlight::application::career
{
    enum class CopyKind : std::uint8_t
    {
        Automatic = 0,
        BeforeUpdate = 1, // of the game: the save was brought to a newer schema
        BeforeImport = 2, // of a file over it
        BeforeReturn = 3, // to an earlier version
        Damaged = 4       // moved aside: it could not be read
    };

    const char* copy_kind_name(CopyKind kind) noexcept;

    struct CopyRules
    {
        std::int64_t every_seconds = 30 * 60;
        int most_automatic = 3;
        int most_other = 2;                                   // of each other kind
        std::int64_t most_bytes = 1024LL * 1024LL * 1024LL;   // of each kind; the newest stays in any case
        std::int64_t spare_bytes = 300LL * 1024LL * 1024LL;   // what an automatic copy leaves free on the device
        int pages_per_step = 1'000;
    };

    struct SaveCopy
    {
        std::string file; // name inside `backups`
        CopyKind kind = CopyKind::Automatic;
        std::int64_t made_unix = 0;
        std::int64_t size_bytes = 0;
        // Only when the copies are looked into:
        bool readable = false;
        std::string studio_name;
        std::int64_t revision = -1;
        std::int64_t current_minute = 0;
        std::string current_date;
    };

    std::string utc_file_stamp(std::int64_t unix_seconds);

    /** The copies of one career, newest first. `look_inside` opens each of them for its date. */
    std::vector<SaveCopy> list_save_copies(const std::filesystem::path& career_dir, bool look_inside);

    /** The path of a copy that exists, or an empty one. Names that are not a copy's are refused. */
    std::filesystem::path save_copy_path(const std::filesystem::path& career_dir, const std::string& file);

    /** Where a new copy goes; makes the folder. */
    std::filesystem::path new_save_copy_path(const std::filesystem::path& career_dir, CopyKind kind);

    /** Removes the copies the rules do not keep. */
    void trim_save_copies(const std::filesystem::path& career_dir, const CopyRules& rules);

    bool remove_save_files(const std::filesystem::path& file) noexcept;

    /** `<career>.ready`: a complete, checked career that install_ready_save puts in place. */
    std::filesystem::path ready_save_path(const std::filesystem::path& career_dir);

    /**
     * Moves the career aside as a copy of this kind (or as a damaged one) and puts the ready file in its place.
     * `stop_between` leaves the files as a crash between the two steps would (test).
     */
    bool install_ready_save(const std::filesystem::path& career_dir, CopyKind kind_of_old, std::string* error_message, bool stop_between = false);

    /** Removes a career with all its copies. A crash on the way leaves a mark, and the next start goes on. */
    bool delete_save(const std::filesystem::path& career_dir, std::string* error_message, bool stop_between = false);

    /** Whether a career is being removed; it is not listed any more. */
    bool save_is_going(const std::filesystem::path& career_dir);

    /** Finishes what a crash interrupted and clears away what it left half written. Call it before anything is open. */
    void finish_interrupted_saves(const std::filesystem::path& careers_root);

    enum class CopyState : std::uint8_t
    {
        None = 0,    // nothing to do yet
        Made = 1,    // the last one was made
        NoRoom = 2,  // too little room on the device
        Damaged = 3, // the career itself is damaged
        Failed = 4
    };

    const char* copy_state_name(CopyState state) noexcept;

    struct CopyReport
    {
        CopyState state = CopyState::None;
        std::int64_t made = 0; // since the career was opened
        std::string error;
    };

    /** Copies an open career on a thread of its own. */
    class CopyKeeper
    {
    public:
        CopyKeeper() = default;
        ~CopyKeeper() { stop(); }
        CopyKeeper(const CopyKeeper&) = delete;
        CopyKeeper& operator=(const CopyKeeper&) = delete;

        /** Begins with a copy, unless the newest one is too young or the same. */
        void start(std::filesystem::path career_dir, const CopyRules& rules);
        /** Costs nothing until it is time for the next copy. Call it after the career has changed. */
        void ask() noexcept;
        /** Gives up a copy under way, and leaves nothing of it behind. */
        void stop() noexcept;
        bool running() const noexcept { return thread_.joinable(); }

        CopyReport report() const;
        /** Test: waits until no copy is under way. */
        void wait_until_idle();

    private:
        void run();
        void make_copy();
        void set_state(CopyState state, std::string error);

        std::filesystem::path dir_;
        CopyRules rules_;
        std::thread thread_;
        std::atomic<std::int64_t> next_ms_{0}; // steady clock
        std::atomic<bool> stopping_{false};
        mutable std::mutex mutex_; // guards everything below
        std::condition_variable changed_;
        bool wanted_ = false;
        bool copying_ = false;
        CopyReport report_;
    };
}

#endif
