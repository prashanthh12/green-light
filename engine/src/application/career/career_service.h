#ifndef GREENLIGHT_APPLICATION_CAREER_CAREER_SERVICE_H
#define GREENLIGHT_APPLICATION_CAREER_CAREER_SERVICE_H

#include "../../persistence/career/career_queries.h"
#include "../../persistence/career/career_repository.h"
#include "../../persistence/sqlite/sqlite_connection.h"
#include "career_calendar.h"
#include "career_world_builder.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace greenlight::application::career
{
    struct CareerListing
    {
        std::string uuid;
        std::string studio_name;
        std::string founder_name;
        std::string world_preset;
        std::int64_t current_minute = 0;
        std::string current_date;
        std::int64_t modified_unix = 0;
        bool readable = false;
        std::string error;
    };

    enum class CommandKind : std::uint8_t
    {
        AdvanceTo = 0,
        ResolveDecision = 1,
        MarkInboxRead = 2
    };

    const char* command_kind_name(CommandKind kind) noexcept;

    /** A player (or NPC) intent. The same validated path serves every caller. */
    struct CareerCommand
    {
        std::string command_id;              // client-generated, unique per intent
        std::int64_t expected_revision = -1; // -1 = do not check
        CommandKind kind = CommandKind::AdvanceTo;
        std::int64_t target_minute = 0;      // AdvanceTo
        bool stop_on_inbox = false;          // AdvanceTo
        std::int64_t entity_id = 0;          // decision id / inbox id
        std::string option_key;              // ResolveDecision
    };

    struct CommandResult
    {
        bool ok = false;
        bool duplicate = false;
        std::string status;      // completed, paused_decision, paused_inbox, cancelled, rejected, failed
        std::string error_code;  // e.g. stale_revision, command_conflict, invalid_command, no_career
        std::string error;
        std::int64_t revision = 0;
        std::int64_t current_minute = 0;
        std::int64_t events_processed = 0;
        std::string result_json;
    };

    struct CreateOptions
    {
        /** Test hook: fail after the world is written but before it is published. */
        bool fail_before_publish = false;
    };

    struct ImportResult
    {
        bool ok = false;
        std::string uuid;
        std::string error;
    };

    /**
     * Career lifecycle and command boundary (TDD §7, §17).
     *
     * One authoritative SQLite database per career at
     * <root>/<uuid>/career.sqlite3 (WAL + FULL, approved in T1.5). The service
     * owns the single writer connection; read models use a separate read-only
     * connection. Not thread-safe by itself: CareerRuntime serialises access.
     */
    class CareerService
    {
    public:
        explicit CareerService(std::filesystem::path careers_root);
        ~CareerService();

        CareerService(const CareerService&) = delete;
        CareerService& operator=(const CareerService&) = delete;

        const std::filesystem::path& careers_root() const noexcept { return root_; }

        static std::vector<CareerListing> list_careers(const std::filesystem::path& root);

        /** Builds, validates, writes and publishes a new career, then opens it. */
        bool create_career(const domain::career::CareerSetup& setup, std::string& out_uuid, std::string* error_message,
                           const CreateOptions& options = CreateOptions());

        bool open_career(const std::string& uuid, std::string* error_message);
        void close_career() noexcept;
        bool is_open() const noexcept { return writer_.is_open(); }
        const std::string& open_uuid() const noexcept { return open_uuid_; }
        std::filesystem::path career_path(const std::string& uuid) const;

        /** Validated, idempotent command execution. */
        CommandResult execute(const CareerCommand& command, const std::atomic<bool>* cancel_requested = nullptr,
                              const AdvanceProgress& progress = AdvanceProgress());

        bool export_career(const std::string& destination_path, std::string* error_message);
        ImportResult import_career(const std::string& source_path, bool replace_existing);

        bool read_state(persistence::career::CareerState& out, std::string* error_message);
        bool summary(persistence::career::CareerSummary& out, std::string* error_message);
        persistence::career::QueryPage page(const persistence::career::PageRequest& request);
        bool fingerprint(std::uint64_t& out, std::string* error_message);

        /** Extension point: tests and later modules register event handlers here. */
        CareerCalendar& calendar() noexcept { return calendar_; }
        persistence::sqlite::SqliteConnection& writer() noexcept { return writer_; }

        static bool is_safe_uuid(const std::string& uuid);
        static std::string generate_uuid();

    private:
        bool open_reader(std::string* error_message);

        std::filesystem::path root_;
        std::string open_uuid_;
        persistence::sqlite::SqliteConnection writer_;
        persistence::sqlite::SqliteConnection reader_;
        CareerCalendar calendar_;
    };
}

#endif
