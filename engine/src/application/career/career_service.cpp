#include "career_service.h"

#include "awards.h"
#include "businesses.h"
#include "cinebook.h"
#include "crew.h"
#include "coproductions.h"
#include "dubbing.h"
#include "publicity.h"
#include "cast_size.h"
#include "film_collections.h"
#include "film_plan.h"
#include "franchise_phases.h"
#include "film_shares.h"
#include "studio_economy.h"
#include "premium_formats.h"
#include "ancillary_rights.h"
#include "franchises.h"
#include "long_term.h"
#include "people_traits.h"
#include "media.h"
#include "rereleases.h"
#include "streaming_rights.h"
#include "release_operations.h"
#include "talent_earnings.h"

#include "../../core/calendar/civil_calendar.h"
#include "../../core/hash/fnv1a.h"
#include "../../core/platform/file_time.h"
#include "../../core/platform/utf8_path.h"
#include "../../persistence/career/career_schema.h"
#include "../../persistence/sqlite/sqlite_configuration.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <random>

namespace greenlight::application::career
{
    namespace
    {
        namespace fs = std::filesystem;
        namespace pc = persistence::career;
        namespace plat = core::platform;
        namespace sq = persistence::sqlite;
        using persistence::sqlite::SqliteConnection;
        using persistence::sqlite::SqliteDatabaseConfig;

        constexpr const char* kCareerFile = "career.sqlite3";

        bool fail(std::string* error_message, std::string msg)
        {
            if (error_message != nullptr) *error_message = std::move(msg);
            return false;
        }

        void remove_db_files(const fs::path& p) noexcept
        {
            std::error_code ec;
            fs::remove(p, ec);
            fs::remove(plat::with_suffix(p, "-wal"), ec);
            fs::remove(plat::with_suffix(p, "-shm"), ec);
            fs::remove(plat::with_suffix(p, "-journal"), ec);
        }

        bool valid_command_id(const std::string& id)
        {
            if (id.empty() || id.size() > 64U) return false;
            for (char c : id)
            {
                const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                c == '-' || c == '_' || c == '.' || c == ':';
                if (!ok) return false;
            }
            return true;
        }

        std::string json_status_field(const std::string& json)
        {
            const std::string key = "\"status\":\"";
            const auto at = json.find(key);
            if (at == std::string::npos) return {};
            const auto start = at + key.size();
            const auto end = json.find('"', start);
            return end == std::string::npos ? std::string() : json.substr(start, end - start);
        }

        CommandResult rejected(const char* code, std::string why)
        {
            CommandResult r;
            r.ok = false;
            r.status = "rejected";
            r.error_code = code;
            r.error = std::move(why);
            return r;
        }

        bool not_a_career(std::string* error_message) { return fail(error_message, "This file is not a career of this game."); }

        bool pre_check_file(const fs::path& p, std::string* error_message)
        {
            std::error_code ec;
            if (!fs::is_regular_file(p, ec)) return fail(error_message, "There is no such file.");
            const auto size = fs::file_size(p, ec);
            if (ec || size < 512U) return not_a_career(error_message);
            if (static_cast<std::uint64_t>(size) > pc::kMaxCareerFileBytes) return fail(error_message, "The file is larger than any career can be.");
            std::ifstream in(p, std::ios::binary);
            char header[16] = {};
            in.read(header, 16);
            if (!in || std::string(header, 16) != std::string("SQLite format 3\0", 16))
            {
                return not_a_career(error_message);
            }
            return true;
        }
    }

    const char* trouble_code(sq::Trouble trouble) noexcept
    {
        switch (trouble)
        {
        case sq::Trouble::DiskFull: return "disk_full";
        case sq::Trouble::DiskError: return "disk_error";
        case sq::Trouble::Damaged: return "save_damaged";
        case sq::Trouble::WriteProtected: return "write_protected";
        case sq::Trouble::None:
        default: return "";
        }
    }

    const char* trouble_text(sq::Trouble trouble) noexcept
    {
        switch (trouble)
        {
        case sq::Trouble::DiskFull: return "There is no room left on this device.";
        case sq::Trouble::DiskError: return "This device could not read or write the save.";
        case sq::Trouble::Damaged: return "The save is damaged.";
        case sq::Trouble::WriteProtected: return "The save is write-protected.";
        case sq::Trouble::None:
        default: return "";
        }
    }

    const char* command_kind_name(CommandKind kind) noexcept
    {
        switch (kind)
        {
        case CommandKind::ResolveDecision: return "resolve_decision";
        case CommandKind::MarkInboxRead: return "mark_inbox_read";
        case CommandKind::Studio: return "studio";
        case CommandKind::AdvanceTo:
        default: return "advance_to";
        }
    }

    CareerService::CareerService(fs::path careers_root) : root_(std::move(careers_root))
    {
        register_studio_handlers(calendar_);
        register_release_handlers(calendar_);
        register_award_handlers(calendar_);
        register_format_handlers(calendar_);
        register_streaming_handlers(calendar_);
        register_ancillary_handlers(calendar_);
        register_franchise_handlers(calendar_);
        register_rerelease_handlers(calendar_);
        register_media_handlers(calendar_);
        register_long_term_handlers(calendar_);
        register_crew_handlers(calendar_);
        register_publicity_handlers(calendar_);
        register_dubbing_handlers(calendar_);
        register_coproduction_handlers(calendar_);
        sq::keep_temporary_files_in(plat::utf8_from_path(root_));
        finish_interrupted_saves(root_);
    }

    CareerService::~CareerService() { close_career(); }

    void CareerService::read_trouble()
    {
        trouble_ = sq::trouble();
        if (trouble_ != sq::Trouble::DiskError) return;
        // Some systems call a full disk a failed write.
        std::error_code ec;
        const fs::space_info space = fs::space(root_, ec);
        if (!ec && space.available < 1024U * 1024U) trouble_ = sq::Trouble::DiskFull;
    }

    bool CareerService::guarded(std::string* error_message, const std::function<bool(std::string*)>& work)
    {
        sq::forget_trouble();
        trouble_ = sq::Trouble::None;
        technical_.clear();
        std::string e;
        if (work(&e)) return true;
        read_trouble();
        if (trouble_ != sq::Trouble::None) technical_ = std::exchange(e, trouble_text(trouble_));
        return fail(error_message, std::move(e));
    }

    bool CareerService::create_career(const domain::career::CareerSetup& setup, std::string& out_uuid, std::string* error_message, const CreateOptions& options)
    {
        return guarded(error_message, [&](std::string* e) { return create_unguarded(setup, out_uuid, e, options); });
    }

    bool CareerService::open_career(const std::string& uuid, std::string* error_message)
    {
        return guarded(error_message, [&](std::string* e) { return open_unguarded(uuid, e); });
    }

    bool CareerService::export_career(const std::string& destination_path, std::string* error_message)
    {
        return guarded(error_message, [&](std::string* e) { return export_unguarded(destination_path, e); });
    }

    ImportResult CareerService::import_career(const std::string& source_path, bool replace_existing)
    {
        ImportResult r;
        r.ok = guarded(&r.error, [&](std::string* e) { return import_unguarded(source_path, replace_existing, r.uuid, e); });
        if (trouble_ == sq::Trouble::Damaged)
        {
            r.error = "This file is damaged."; // it is not one of the player's careers
            trouble_ = sq::Trouble::None;
        }
        return r;
    }

    CommandResult CareerService::execute(const CareerCommand& command, const std::atomic<bool>* cancel_requested, const AdvanceProgress& progress)
    {
        CommandResult r;
        guarded(nullptr, [&](std::string* e) {
            r = execute_unguarded(command, cancel_requested, progress);
            *e = r.error;
            return r.ok;
        });
        if (!r.ok && trouble_ != sq::Trouble::None) // not the player's request was wrong, but the disk or the save
        {
            r.status = "failed";
            r.error_code = trouble_code(trouble_);
            r.error = trouble_text(trouble_);
            r.technical = technical_;
        }
        keeper_.ask();
        return r;
    }

    std::vector<SaveCopy> CareerService::list_copies(const fs::path& root, const std::string& uuid)
    {
        return is_safe_uuid(uuid) ? list_save_copies(root / uuid, true) : std::vector<SaveCopy>();
    }

    bool CareerService::return_to_copy(const std::string& uuid, const std::string& file, std::string* error_message, bool stop_between)
    {
        return guarded(error_message, [&](std::string* e) {
            if (!is_safe_uuid(uuid)) return fail(e, "Invalid career identifier.");
            if (uuid == open_uuid_) return fail(e, "Close the career first.");
            const fs::path dir = root_ / uuid, copy = save_copy_path(dir, file);
            if (copy.empty()) return fail(e, "This version is not there any more.");
            const fs::path ready = ready_save_path(dir);
            {
                SqliteConnection source;
                if (!source.open(plat::utf8_from_path(copy), false)) return fail(e, source.last_error());
                sq::SqliteBackupOptions options;
                options.check = [&uuid](SqliteConnection& c, std::string* why)
                {
                    const pc::CareerFileCheck check = pc::validate_career_content(c);
                    return check.ok ? check.career_uuid == uuid || fail(why, "This version belongs to another career.") : fail(why, check.error);
                };
                if (!sq::backup_sqlite_database(source, plat::utf8_from_path(ready), options, nullptr, e)) return false;
            }
            if (!install_ready_save(dir, CopyKind::BeforeReturn, e, stop_between))
            {
                if (!stop_between) remove_save_files(ready);
                return false;
            }
            trim_save_copies(dir, copy_rules_.value_or(CopyRules()));
            return true;
        });
    }

    bool CareerService::delete_copy(const std::string& uuid, const std::string& file, std::string* error_message)
    {
        return guarded(error_message, [&](std::string* e) {
            const fs::path copy = is_safe_uuid(uuid) ? save_copy_path(root_ / uuid, file) : fs::path();
            if (copy.empty()) return fail(e, "This version is not there any more.");
            return remove_save_files(copy) || fail(e, "The file is in use.");
        });
    }

    bool CareerService::delete_career(const std::string& uuid, std::string* error_message)
    {
        return guarded(error_message, [&](std::string* e) {
            std::error_code ec;
            if (!is_safe_uuid(uuid) || !fs::is_directory(root_ / uuid, ec)) return fail(e, "Career not found.");
            if (uuid == open_uuid_) return fail(e, "Close the career first.");
            return delete_save(root_ / uuid, e);
        });
    }

    bool CareerService::is_safe_uuid(const std::string& s)
    {
        if (s.size() != 36U) return false;
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            const char c = s[i];
            if (i == 8U || i == 13U || i == 18U || i == 23U)
            {
                if (c != '-') return false;
            }
            else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            {
                return false;
            }
        }
        return true;
    }

    std::string CareerService::generate_uuid()
    {
        std::random_device rd;
        const auto now = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        std::uint64_t hi = (static_cast<std::uint64_t>(rd()) << 32U) ^ rd();
        std::uint64_t lo = (static_cast<std::uint64_t>(rd()) << 32U) ^ rd();
        hi = core::hash::splitmix64(hi ^ now);
        lo = core::hash::splitmix64(lo ^ (now << 1U));
        hi = (hi & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL; // version 4
        lo = (lo & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL; // RFC 4122 variant
        char buf[40] = {};
        std::snprintf(buf, sizeof(buf), "%08llx-%04llx-%04llx-%04llx-%012llx",
                      static_cast<unsigned long long>(hi >> 32U),
                      static_cast<unsigned long long>((hi >> 16U) & 0xFFFFULL),
                      static_cast<unsigned long long>(hi & 0xFFFFULL),
                      static_cast<unsigned long long>(lo >> 48U),
                      static_cast<unsigned long long>(lo & 0xFFFFFFFFFFFFULL));
        return std::string(buf);
    }

    fs::path CareerService::career_path(const std::string& uuid) const
    {
        return root_ / uuid / kCareerFile;
    }

    std::vector<CareerListing> CareerService::list_careers(const fs::path& root)
    {
        std::vector<CareerListing> out;
        std::error_code ec;
        if (!fs::is_directory(root, ec)) return out;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            const std::string name = plat::utf8_from_path(it->path().filename());
            if (!it->is_directory(ec) || !is_safe_uuid(name)) continue;
            const fs::path db = it->path() / kCareerFile;
            std::error_code there;
            const bool found = fs::is_regular_file(db, there);
            const std::vector<SaveCopy> copies = list_save_copies(it->path(), false);
            if ((!found && copies.empty()) || save_is_going(it->path())) continue;

            CareerListing l;
            l.uuid = name;
            l.copies = static_cast<std::int64_t>(copies.size());
            for (const SaveCopy& c : copies) l.copies_bytes += c.size_bytes;
            const auto from_copy = [&](std::string why) // a career that cannot be read has its name from its newest copy
            {
                l.error = std::move(why);
                for (const SaveCopy& c : list_save_copies(it->path(), true))
                {
                    if (!c.readable) continue;
                    l.studio_name = c.studio_name;
                    break;
                }
            };
            if (!found)
            {
                l.modified_unix = copies.front().made_unix;
                from_copy("The save is missing.");
                out.push_back(std::move(l));
                continue;
            }
            std::error_code tec;
            auto t = fs::last_write_time(db, tec);
            const fs::path wal = plat::with_suffix(db, "-wal");
            if (fs::exists(wal, tec))
            {
                const auto tw = fs::last_write_time(wal, tec);
                if (!tec && tw > t) t = tw;
            }
            l.modified_unix = plat::unix_seconds_from_file_time(t);
            for (const fs::path& file : {db, wal}) // what the career takes on the disk
            {
                std::error_code sec;
                const auto size = fs::file_size(file, sec);
                if (!sec) l.size_bytes += static_cast<std::int64_t>(size);
            }

            SqliteConnection conn;
            if (conn.open(plat::utf8_from_path(db)) && conn.execute("PRAGMA query_only=1;"))
            {
                auto st = conn.prepare("SELECT display_name,founder_name,world_preset,current_minute,uuid FROM career WHERE id=1;");
                bool has_row = false;
                bool done = false;
                if (st.is_valid() && st.step(has_row, done) && has_row && st.column_text(4) == name)
                {
                    l.studio_name = st.column_text(0);
                    l.founder_name = st.column_text(1);
                    l.world_preset = st.column_text(2);
                    l.current_minute = st.column_int64(3);
                    l.current_date = core::calendar::format_date(core::calendar::date_from_minute(l.current_minute));
                    l.readable = true;
                }
                else
                {
                    from_copy(trouble_text(sq::Trouble::Damaged));
                }
            }
            else
            {
                from_copy(conn.last_error());
            }
            out.push_back(std::move(l));
        }
        std::sort(out.begin(), out.end(), [](const CareerListing& a, const CareerListing& b)
        {
            if (a.modified_unix != b.modified_unix) return a.modified_unix > b.modified_unix;
            return a.uuid < b.uuid;
        });
        return out;
    }

    bool CareerService::create_unguarded(const domain::career::CareerSetup& setup, std::string& out_uuid,
                                         std::string* error_message, const CreateOptions& options)
    {
        WorldBuildResult built = build_career_world(setup);
        if (!built.ok) return fail(error_message, built.error);

        std::string uuid;
        std::error_code ec;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            uuid = generate_uuid();
            if (!fs::exists(root_ / uuid, ec)) break;
        }
        const fs::path dir = root_ / uuid;
        if (!fs::create_directories(dir, ec) || ec) return fail(error_message, "Unable to create career directory: " + ec.message());

        const fs::path staging = dir / "career.sqlite3.creating";
        auto discard = [&](std::string why)
        {
            remove_db_files(staging);
            std::error_code rec;
            fs::remove_all(dir, rec);
            return fail(error_message, std::move(why));
        };

        // The connection must be closed before any cleanup: Windows cannot delete an open file.
        const std::string failure = [&]() -> std::string
        {
            SqliteConnection conn;
            std::string e;
            if (!conn.open(plat::utf8_from_path(staging))) return "Unable to create career database: " + conn.last_error();
            if (!persistence::sqlite::apply_sqlite_configuration(conn, SqliteDatabaseConfig::delete_full(), nullptr, &e)) return e;
            if (!pc::migrate_career_database(conn, pc::career_migrations(), std::string(), nullptr, &e)) return e;
            if (!pc::write_new_world(conn, built.world, uuid, pc::utc_timestamp_now(), &e)) return e;
            if (!ensure_studio_operations(conn, &e)) return e;
            if (!ensure_release_operations(conn, &e)) return e;
            if (!ensure_awards(conn, &e)) return e;
            if (!ensure_premium_formats(conn, &e)) return e;
            if (!ensure_streaming(conn, &e)) return e;
            if (!ensure_ancillary_rights(conn, &e)) return e;
            if (!ensure_franchises(conn, true, &e)) return e;
            if (!ensure_rereleases(conn, &e)) return e;
            if (!ensure_media(conn, &e)) return e;
            if (!ensure_long_term(conn, &e)) return e;
            if (!ensure_cinebook(conn, &e)) return e;
            if (!ensure_crew(conn, &e)) return e;
            if (!ensure_publicity(conn, &e)) return e;
            if (!ensure_studio_economy(conn, &e)) return e;
            if (!ensure_businesses(conn, &e)) return e;
            if (!ensure_cast_size(conn, &e)) return e;
            if (!ensure_film_shares(conn, &e)) return e;
            if (!ensure_film_plan(conn, &e)) return e;
            if (!ensure_collections(conn, &e)) return e;
            if (!ensure_franchise_phases(conn, &e)) return e;
            if (!ensure_people_traits(conn, &e)) return e;
            if (!ensure_dubbing(conn, &e)) return e;
            if (!ensure_talent_earnings(conn, &e)) return e;
            if (!ensure_coproductions(conn, &e)) return e;
            std::int64_t violations = 0;
            if (!conn.query_int64("SELECT count(*) FROM pragma_foreign_key_check;", violations) || violations != 0)
            {
                return "Generated career failed foreign key validation.";
            }
            if (options.fail_before_publish) return "Injected failure before publish (test).";
            return std::string();
        }();
        if (!failure.empty()) return discard(failure);

        fs::rename(staging, dir / kCareerFile, ec);
        if (ec) return discard("Unable to publish career database: " + ec.message());

        out_uuid = uuid;
        return open_unguarded(uuid, error_message);
    }

    bool CareerService::open_reader(std::string* error_message)
    {
        reader_.close();
        if (!reader_.open(plat::utf8_from_path(career_path(open_uuid_)), false) ||
            !reader_.execute("PRAGMA query_only=1;") ||
            !reader_.execute("PRAGMA busy_timeout=2000;"))
        {
            return fail(error_message, "Unable to open read connection: " + reader_.last_error());
        }
        return true;
    }

    bool CareerService::open_unguarded(const std::string& uuid, std::string* error_message)
    {
        close_career();
        if (!is_safe_uuid(uuid)) return fail(error_message, "Invalid career identifier.");
        const fs::path db = career_path(uuid);
        std::error_code ec;
        if (!fs::is_regular_file(db, ec)) return fail(error_message, "Career not found.");

        std::string e;
        if (!writer_.open(plat::utf8_from_path(db)))
        {
            return fail(error_message, "Unable to open career: " + writer_.last_error());
        }
        if (!persistence::sqlite::apply_sqlite_configuration(writer_, SqliteDatabaseConfig::career(), nullptr, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        const fs::path backup = new_save_copy_path(root_ / uuid, CopyKind::BeforeUpdate);
        pc::MigrationReport report;
        if (!pc::migrate_career_database(writer_, pc::career_migrations(), plat::utf8_from_path(backup), &report, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T3 gain rule versions, NPC studio profiles and the industry review once.
        if (!ensure_studio_operations(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T4 gain exhibition parameters and cinema circuits once.
        if (!ensure_release_operations(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.4 gain award bodies and an open edition once.
        if (!ensure_awards(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.1 gain technology partners, premium prices and screens once.
        if (!ensure_premium_formats(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.2 gain platform tastes, subscribers and their monthly review once.
        if (!ensure_streaming(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Then networks, record labels and goods companies, with their monthly review.
        if (!ensure_ancillary_rights(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.3 find the series among the films made before they began, once.
        if (!ensure_franchises(writer_, false, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.5 gain the monthly look at old films once.
        if (!ensure_rereleases(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.6 gain the press once; it writes about what happens from then on.
        if (!ensure_media(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.7 begin to age from the day they are opened; nobody is made older or younger.
        if (!ensure_long_term(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_cinebook(writer_, &e)) // careers that predate T6.8
        {
            close_career();
            return fail(error_message, e);
        }
        // Careers that predate T6.10 gain people behind the camera and effects companies once.
        if (!ensure_crew(writer_, &e))
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_publicity(writer_, &e)) // careers that predate T6.11
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_studio_economy(writer_, &e)) // careers that predate T7.2
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_businesses(writer_, &e)) // careers that predate T7.4
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_cast_size(writer_, &e)) // careers that predate T7.6
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_film_shares(writer_, &e)) // careers that predate T7.7
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_film_plan(writer_, &e)) // careers that predate T7.9
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_collections(writer_, &e) || !ensure_franchise_phases(writer_, &e)) // careers that predate T7.10
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_people_traits(writer_, &e)) // careers that predate T7.11
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_dubbing(writer_, &e)) // careers that predate T7.13
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_talent_earnings(writer_, &e)) // careers that predate T7.16
        {
            close_career();
            return fail(error_message, e);
        }
        if (!ensure_coproductions(writer_, &e)) // careers that predate T7.19
        {
            close_career();
            return fail(error_message, e);
        }
        pc::CareerState state;
        if (!pc::read_career_state(writer_, state, &e) || state.uuid != uuid)
        {
            close_career();
            return fail(error_message, e.empty() ? "Career identity does not match its directory." : e);
        }
        open_uuid_ = uuid;
        if (!open_reader(error_message))
        {
            close_career();
            return false;
        }
        // Without the thread the writer copies its log itself, as SQLite does by default: slower, and just as safe.
        checkpointer_.start(writer_, plat::utf8_from_path(db), nullptr);
        if (!report.backup_path.empty()) trim_save_copies(root_ / uuid, copy_rules_.value_or(CopyRules()));
        if (copy_rules_.has_value()) keeper_.start(root_ / uuid, *copy_rules_);
        return true;
    }

    void CareerService::close_career() noexcept
    {
        keeper_.stop();
        checkpointer_.stop();
        reader_.close();
        if (writer_.is_open())
        {
            // Fold the WAL back so the file on disk is self-contained after close.
            writer_.execute("PRAGMA wal_checkpoint(TRUNCATE);");
            writer_.close();
        }
        open_uuid_.clear();
    }

    bool CareerService::read_state(pc::CareerState& out, std::string* error_message)
    {
        if (!is_open()) return fail(error_message, "No career is open.");
        return pc::read_career_state(writer_, out, error_message);
    }

    bool CareerService::summary(pc::CareerSummary& out, std::string* error_message)
    {
        if (!is_open()) return fail(error_message, "No career is open.");
        return pc::read_career_summary(reader_, out, error_message);
    }

    pc::QueryPage CareerService::page(const pc::PageRequest& request)
    {
        if (!is_open())
        {
            pc::QueryPage p;
            p.error = "No career is open.";
            return p;
        }
        return pc::query_page(reader_, request);
    }

    bool CareerService::fingerprint(std::uint64_t& out, std::string* error_message)
    {
        if (!is_open()) return fail(error_message, "No career is open.");
        pc::FingerprintReport report;
        if (!pc::compute_career_fingerprint(writer_, pc::FingerprintOptions::world_state(), report, error_message)) return false;
        out = report.fingerprint;
        return true;
    }

    CommandResult CareerService::execute_unguarded(const CareerCommand& cmd, const std::atomic<bool>* cancel_requested,
                                                   const AdvanceProgress& progress)
    {
        if (!is_open()) return rejected("no_career", "No career is open.");
        if (!valid_command_id(cmd.command_id)) return rejected("invalid_command", "Command id must be 1-64 characters [A-Za-z0-9._:-].");

        std::string canonical =
            std::string(command_kind_name(cmd.kind)) + "|" + std::to_string(cmd.target_minute) + "|" +
            (cmd.stop_on_inbox ? "1" : "0") + "|" + std::to_string(cmd.entity_id) + "|" + cmd.option_key;
        if (cmd.kind == CommandKind::Studio) canonical += "|" + studio_action_canonical(cmd.studio_action, cmd.studio);
        const std::string request_hash = core::hash::to_hex64(core::hash::fnv1a64(canonical));

        std::string e;
        std::optional<pc::ProcessedCommand> previous;
        if (!pc::find_processed_command(writer_, cmd.command_id, previous, &e))
        {
            CommandResult r;
            r.status = "failed";
            r.error = e;
            return r;
        }
        pc::CareerState state;
        if (!pc::read_career_state(writer_, state, &e))
        {
            CommandResult r;
            r.status = "failed";
            r.error = e;
            return r;
        }
        if (previous.has_value())
        {
            if (previous->request_hash != request_hash)
            {
                return rejected("command_conflict", "Command id was already used for a different request.");
            }
            CommandResult r;
            r.ok = true;
            r.duplicate = true;
            r.result_json = previous->result_json;
            r.status = json_status_field(previous->result_json);
            r.revision = state.revision;
            r.current_minute = state.current_minute;
            return r;
        }
        if (cmd.expected_revision >= 0 && cmd.expected_revision != state.revision)
        {
            CommandResult r = rejected("stale_revision", "The career changed since this command was prepared.");
            r.revision = state.revision;
            r.current_minute = state.current_minute;
            return r;
        }

        CommandResult r;
        auto write_record = [&](std::string* why) -> bool
        {
            r.result_json = "{\"status\":\"" + r.status + "\",\"revision\":" + std::to_string(r.revision) +
                            ",\"minute\":" + std::to_string(r.current_minute) +
                            ",\"events\":" + std::to_string(r.events_processed);
            if (cmd.kind == CommandKind::Studio)
            {
                r.result_json += ",\"entity_id\":" + std::to_string(r.entity_id) + ",\"detail\":" + r.detail_json;
            }
            r.result_json += "}";
            pc::ProcessedCommand pcmd;
            pcmd.command_id = cmd.command_id;
            pcmd.kind = command_kind_name(cmd.kind);
            pcmd.request_hash = request_hash;
            pcmd.result_json = r.result_json;
            pcmd.revision = r.revision;
            pcmd.at_minute = r.current_minute;
            return pc::insert_processed_command(writer_, pcmd, why);
        };
        auto record = [&](bool in_transaction) -> bool
        {
            if (!in_transaction && !writer_.execute("BEGIN IMMEDIATE;")) return fail(&e, writer_.last_error());
            if (!write_record(&e))
            {
                writer_.execute("ROLLBACK;");
                return false;
            }
            if (!writer_.execute("COMMIT;"))
            {
                e = writer_.last_error();
                writer_.execute("ROLLBACK;");
                return false;
            }
            return true;
        };

        switch (cmd.kind)
        {
        case CommandKind::AdvanceTo:
        {
            if (cmd.target_minute < state.current_minute)
            {
                return rejected("invalid_command", "Advance target is before the current time.");
            }
            PausePolicy policy;
            policy.stop_on_inbox = cmd.stop_on_inbox;
            // The record goes into the last commit of the time itself (T7.12), so the two can never part.
            bool recorded = false;
            const auto at_end = [&](const AdvanceOutcome& reached, const pc::CareerState& at, std::string* why)
            {
                r.revision = at.revision;
                r.current_minute = at.current_minute;
                r.events_processed = reached.events_processed;
                r.status = advance_status_name(reached.status);
                return recorded = write_record(why);
            };
            const AdvanceOutcome outcome = calendar_.advance_until(writer_, cmd.target_minute, policy, cancel_requested, progress, at_end);
            pc::CareerState after;
            pc::read_career_state(writer_, after, nullptr);
            r.revision = after.revision;
            r.current_minute = after.current_minute;
            r.events_processed = outcome.events_processed;
            r.status = advance_status_name(outcome.status);
            if (outcome.status == AdvanceStatus::Failed)
            {
                r.ok = false;
                r.error_code = "advance_failed";
                r.error = outcome.error;
                return r; // not recorded: the same command may be retried
            }
            r.ok = true;
            if (!recorded && !record(false)) // a decision was waiting before time could move at all
            {
                r.ok = false;
                r.status = "failed";
                r.error = "Advance applied but its command record failed: " + e;
            }
            return r;
        }
        case CommandKind::Studio:
        {
            if (!writer_.execute("BEGIN IMMEDIATE;"))
            {
                r.status = "failed";
                r.error = writer_.last_error();
                return r;
            }
            const OpResult op = run_studio(state.player_company_id, state, cmd.studio_action, cmd.studio);
            if (!op.ok)
            {
                writer_.execute("ROLLBACK;");
                CommandResult rej = rejected(op.code.c_str(), op.message);
                rej.revision = state.revision;
                rej.current_minute = state.current_minute;
                return rej;
            }
            ++state.revision;
            if (!pc::write_career_progress(writer_, state, &e))
            {
                writer_.execute("ROLLBACK;");
                r.status = "failed";
                r.error = e;
                return r;
            }
            r.ok = true;
            r.status = "completed";
            r.revision = state.revision;
            r.current_minute = state.current_minute;
            r.entity_id = op.entity_id;
            r.detail_json = op.detail_json;
            if (!record(true))
            {
                r.ok = false;
                r.status = "failed";
                r.error = e;
            }
            return r;
        }
        case CommandKind::ResolveDecision:
        case CommandKind::MarkInboxRead:
        {
            if (!writer_.execute("BEGIN IMMEDIATE;"))
            {
                r.status = "failed";
                r.error = writer_.last_error();
                return r;
            }
            const bool applied = cmd.kind == CommandKind::ResolveDecision
                ? pc::resolve_decision(writer_, cmd.entity_id, cmd.option_key, state.current_minute, cmd.command_id, &e)
                : pc::mark_inbox_read(writer_, cmd.entity_id, state.player_company_id, state.current_minute, &e);
            if (!applied)
            {
                writer_.execute("ROLLBACK;");
                return rejected("invalid_command", e);
            }
            ++state.revision;
            if (!pc::write_career_progress(writer_, state, &e))
            {
                writer_.execute("ROLLBACK;");
                r.status = "failed";
                r.error = e;
                return r;
            }
            r.ok = true;
            r.status = "completed";
            r.revision = state.revision;
            r.current_minute = state.current_minute;
            if (!record(true))
            {
                r.ok = false;
                r.status = "failed";
                r.error = e;
            }
            return r;
        }
        }
        return rejected("invalid_command", "Unknown command kind.");
    }

    OpResult CareerService::run_in_context(pc::CareerState& state, const std::string& rng_domain,
                                           const std::function<OpResult(StudioContext&)>& fn)
    {
        // Command randomness is a pure function of the career seed, the action and the revision it applies to.
        core::random::RandomEngine rng(core::hash::derive_seed32(state.seed, rng_domain, static_cast<std::uint64_t>(state.revision + 1)));
        StudioContext ctx(
            writer_, state, rng, state.current_minute,
            [this, &state](std::int64_t due, std::int32_t priority, const std::string& kind, std::optional<std::int64_t> subject,
                           const std::string& payload, std::string* error)
            { return pc::schedule_event(writer_, state, state.current_minute, due, priority, kind, subject, payload, nullptr, error); },
            [this, &state](std::int64_t company, const std::string& kind, const std::string& title, const std::string& body,
                           const std::string& payload, std::string* error)
            {
                pc::InboxInsert item;
                item.company_id = company;
                item.kind = kind;
                item.created_at = state.current_minute;
                item.title = title;
                item.body = body;
                item.payload_json = payload;
                std::int64_t id = 0;
                return pc::insert_inbox_item(writer_, item, id, error);
            });
        return fn(ctx);
    }

    OpResult CareerService::run_studio(std::int64_t actor, pc::CareerState& state, StudioAction action, const StudioArgs& args)
    {
        return run_in_context(state, std::string("command.") + studio_action_name(action),
                              [&](StudioContext& ctx) { return apply_studio_action(ctx, actor, action, args); });
    }

    OpResult CareerService::with_studio_context(const std::string& rng_domain, const std::function<OpResult(StudioContext&)>& fn)
    {
        if (!is_open()) return OpResult::error("no_career", "No career is open.");
        std::string e;
        if (!writer_.execute("BEGIN IMMEDIATE;")) return OpResult::error("failed", writer_.last_error());
        pc::CareerState state;
        if (!pc::read_career_state(writer_, state, &e))
        {
            writer_.execute("ROLLBACK;");
            return OpResult::error("failed", e);
        }
        OpResult op = run_in_context(state, rng_domain, fn);
        if (!op.ok)
        {
            writer_.execute("ROLLBACK;");
            return op;
        }
        ++state.revision;
        if (!pc::write_career_progress(writer_, state, &e) || !writer_.execute("COMMIT;"))
        {
            if (e.empty()) e = writer_.last_error();
            writer_.execute("ROLLBACK;");
            return OpResult::error("failed", e);
        }
        return op;
    }

    OpResult CareerService::apply_studio_as(std::int64_t company_id, StudioAction action, const StudioArgs& args)
    {
        return with_studio_context(std::string("command.") + studio_action_name(action),
                                   [&](StudioContext& ctx) { return apply_studio_action(ctx, company_id, action, args); });
    }

    bool CareerService::export_unguarded(const std::string& destination_path, std::string* error_message)
    {
        if (!is_open()) return fail(error_message, "No career is open.");
        if (destination_path.empty()) return fail(error_message, "Export path is empty.");
        std::string e;
        if (!persistence::sqlite::backup_sqlite_database(writer_, destination_path, &e)) return fail(error_message, "Export failed: " + e);
        std::string finalise_error;
        {
            SqliteConnection out;
            if (!out.open(destination_path) || !out.execute("PRAGMA journal_mode=DELETE;"))
            {
                finalise_error = out.last_error();
            }
        }
        if (!finalise_error.empty())
        {
            remove_db_files(plat::path_from_utf8(destination_path));
            return fail(error_message, "Export finalisation failed: " + finalise_error);
        }
        const pc::CareerFileCheck check = pc::validate_career_file(destination_path);
        if (!check.ok)
        {
            remove_db_files(plat::path_from_utf8(destination_path));
            return fail(error_message, "Exported file failed validation: " + check.error);
        }
        return true;
    }

    bool CareerService::import_unguarded(const std::string& source_path, bool replace_existing, std::string& out_uuid, std::string* error_message)
    {
        if (!pre_check_file(plat::path_from_utf8(source_path), error_message)) return false;

        std::error_code ec;
        fs::create_directories(root_, ec);
        const fs::path staging = root_ / (".import-" + generate_uuid() + ".sqlite3");
        const auto reject = [&](std::string why)
        {
            remove_save_files(staging);
            return fail(error_message, std::move(why));
        };

        // Work on a private copy: the source file is never written to.
        fs::copy_file(plat::path_from_utf8(source_path), staging, fs::copy_options::overwrite_existing, ec);
        if (ec)
        {
            if (ec == std::errc::no_space_on_device) sq::note_trouble(sq::Trouble::DiskFull);
            return reject("The file could not be read: " + ec.message());
        }
        fs::permissions(staging, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::add, ec); // the source may be write-protected
        bool opened = false;
        {
            // Scoped so the handle is released before any cleanup (Windows cannot delete open files).
            SqliteConnection c;
            opened = c.open(plat::utf8_from_path(staging)) && c.execute("PRAGMA trusted_schema=OFF;") &&
                     c.execute("PRAGMA journal_mode=DELETE;");
        }
        if (!opened) return reject("This file could not be opened as a career.");
        const pc::CareerFileCheck check = pc::validate_career_file(plat::utf8_from_path(staging));
        if (!check.ok) return reject(check.error);
        if (check.career_uuid == open_uuid_) return reject("Close this career before importing a copy over it.");

        const fs::path dir = root_ / check.career_uuid;
        // A career that was being deleted has to go first, or its mark would take the new one along at the next start.
        std::string going;
        if (save_is_going(dir) && !delete_save(dir, &going)) return reject(std::move(going));
        const bool there = fs::exists(dir / kCareerFile, ec) || !list_save_copies(dir, false).empty();
        if (there && !replace_existing) return reject("A career with this identity already exists.");
        fs::create_directories(dir, ec);
        const fs::path ready = ready_save_path(dir);
        remove_save_files(ready);
        fs::rename(staging, ready, ec);
        if (ec) return reject("Unable to install imported career: " + ec.message());
        // The career that is there is moved aside, not copied: that also works when it is damaged (T7.5).
        if (!install_ready_save(dir, CopyKind::BeforeImport, error_message))
        {
            remove_save_files(ready);
            return false;
        }
        trim_save_copies(dir, copy_rules_.value_or(CopyRules()));
        out_uuid = check.career_uuid;
        return true;
    }
}
