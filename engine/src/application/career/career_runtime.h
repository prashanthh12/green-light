#ifndef GREENLIGHT_APPLICATION_CAREER_CAREER_RUNTIME_H
#define GREENLIGHT_APPLICATION_CAREER_CAREER_RUNTIME_H

#include "businesses.h"
#include "career_service.h"
#include "awards.h"
#include "cinebook.h"
#include "premium_formats.h"
#include "ancillary_rights.h"
#include "crew.h"
#include "publicity.h"
#include "cast_size.h"
#include "casting_desk.h"
#include "franchise_phases.h"
#include "talent_wishes.h"
#include "talent_earnings.h"
#include "film_plan.h"
#include "film_shares.h"
#include "coproductions.h"
#include "dubbing.h"
#include "film_dates.h"
#include "studio_economy.h"
#include "finance_reports.h"
#include "franchises.h"
#include "rereleases.h"
#include "media.h"
#include "my_studio.h"
#include "streaming_rights.h"
#include "release_operations.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace greenlight::application::career
{
    enum class CareerJobKind : std::uint8_t
    {
        Create = 0,
        Open = 1,
        Close = 2,
        Command = 3,
        Export = 4,
        Import = 5,
        ReturnToCopy = 6, // T7.5: uuid, path (name of the copy)
        DeleteCopy = 7,   // the same
        DeleteCareer = 8  // uuid
    };

    const char* career_job_kind_name(CareerJobKind kind) noexcept;

    struct CareerJob
    {
        CareerJobKind kind = CareerJobKind::Command;
        domain::career::CareerSetup setup;   // Create
        std::string uuid;                    // Open, ReturnToCopy, DeleteCopy, DeleteCareer
        CareerCommand command;               // Command
        std::string path;                    // Export / Import, or the name of a copy
        bool replace_existing = false;       // Import
    };

    struct CareerJobResult
    {
        std::uint64_t job_id = 0ULL;
        CareerJobKind kind = CareerJobKind::Command;
        bool ok = false;
        std::string status;
        std::string error_code;
        std::string error;
        std::string technical; // what the database said, for the log
        std::string uuid;
        CommandResult command;
        double elapsed_ms = 0.0;
    };

    struct CareerRuntimeSnapshot
    {
        bool open = false;
        bool busy = false;
        std::string running_job;
        std::int64_t progress_minute = 0;
        std::int64_t progress_events = 0;
        persistence::career::CareerSummary summary;
        CopyReport copy;               // T7.5: the last automatic copy of this career
        std::int64_t free_bytes = -1;  // on the device; -1 when it does not say
    };

    /**
     * Single-writer asynchronous host for CareerService (TDD §18).
     *
     * One worker thread owns the service and therefore the only write
     * connection. Godot submits jobs, polls completed results and reads
     * immutable snapshots; paginated read models use a separate read-only
     * connection that never blocks the writer (WAL).
     */
    class CareerRuntime
    {
    public:
        static constexpr std::size_t kMaxPending = 16U;
        static constexpr std::size_t kMaxCompleted = 64U;

        /** With `copy_rules`, earlier versions of every career are kept while it is played (save_copies.h). */
        explicit CareerRuntime(std::filesystem::path careers_root, std::optional<CopyRules> copy_rules = std::nullopt);
        ~CareerRuntime();

        CareerRuntime(const CareerRuntime&) = delete;
        CareerRuntime& operator=(const CareerRuntime&) = delete;

        /** Returns a job id, or 0 when the queue is full or the runtime is stopping. */
        std::uint64_t submit(CareerJob job);
        std::vector<CareerJobResult> poll(std::size_t max_count = 16U);
        /** Cooperative: the running advance stops at its next committed event boundary. */
        void request_cancel() noexcept;
        void shutdown();

        CareerRuntimeSnapshot snapshot() const;
        persistence::career::QueryPage page(const persistence::career::PageRequest& request);
        /** Asking fee the player would be quoted for `person_id` in `role_kind` (read connection, never blocks the writer). */
        bool talent_quote_for_player(std::int64_t person_id, const std::string& role_kind, std::int64_t& out_fee_minor,
                                     std::string& error);
        /** T7.7: whether somebody asked for one of the player's parts can have a share of the film, and what is usual (read connection). */
        bool share_quote_for_player(std::int64_t role_id, std::int64_t person_id, ShareQuote& out, std::string& error);
        /** How much the names signed for one of the player's films pull at home, 0..10000 each (read connection). */
        bool team_fame_for_player(std::int64_t project_id, std::int64_t& out_main, std::int64_t& out_more, std::string& error);
        // T7.9 planning a film and casting it (film_plan.h, casting_desk.h; read connection)
        bool genre_outlook_for_player(const std::string& genre, const std::string& second, GenreOutlook& out, std::string& error);
        bool plan_view_for_player(std::int64_t project_id, PlanView& out, std::string& error);
        bool plan_quote_for_player(std::int64_t project_id, const ShootPlan& plan, PlanQuote& out, std::string& error);
        bool casting_desk_for_player(const CastingSearch& search, CastingDesk& out, std::string& error);
        // T7.10 the wishlist, the parts somebody could be asked for, and the films a phase can be announced with
        bool wishes_for_player(std::vector<Wish>& out, std::string& error);
        bool wish_parts_for_player(std::int64_t person_id, std::vector<WishPart>& out, std::string& error);
        bool phase_choices_for_player(std::int64_t phase_id, std::vector<PhaseFilm>& out, std::int64_t& now, std::string& error);
        bool character_ideas_for_player(std::uint32_t seed, Gender wanted, std::size_t count, std::vector<CharacterIdea>& out, std::string& error);
        /** What a film of each budget class costs the player to make (read connection). Classes this career does not have are left out. */
        bool budgets_for_player(std::vector<std::pair<std::string, std::int64_t>>& out, std::string& error);
        /** Three round amounts that part people by what they earned (T7.16). */
        bool earning_steps_for_player(std::array<std::int64_t, 3>& out, std::string& error);
        /** Whether a distributor would take the player's film in a market, from public forecasts (read connection). */
        bool distribution_quote_for_player(std::int64_t project_id, std::int64_t market_id, std::int64_t distributor_id,
                                           DistributionQuote& out, std::string& error);
        /** What the player may enter in an award or festival edition, priced for the player (read connection). */
        bool award_entry_options_for_player(std::int64_t award_event_id, AwardEntryOptions& out, std::string& error);
        /** Premium cameras and masters the player could order for its own project, priced and dated (read connection). */
        bool format_options_for_player(std::int64_t project_id, FormatOptions& out, std::string& error);
        /** T7.13: the languages one of the player's films can be dubbed in, with what each would bring. */
        /** T7.14: when a film that has not begun could begin (read connection). */
        bool film_outlook_for_player(std::int64_t project_id, FilmOutlook& out, std::string& error);
        bool dub_options_for_player(std::int64_t project_id, DubOptions& out, std::string& error);
        /** What the player may know about licensing one of its films on these terms (read connection). */
        bool license_quote_for_player(std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms, LicenseQuote& out, std::string& error);
        /** What the player may know before it offers, or bids for, one of a film's other rights (read connection). */
        bool rights_quote_for_player(RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms, RightsQuote& out, std::string& error);
        /** T6.3: how rested audiences are for a project, or for the next film of a franchise, on a day. */
        bool franchise_outlook_for_player(std::int64_t project_id, std::int64_t franchise_id, std::int64_t release_at, FranchiseOutlook& out, std::string& error);
        /** T6.3: what another studio would ask for its characters in a planned crossover. */
        bool crossover_quote_for_player(std::int64_t film_id, CrossoverQuote& out, std::string& error);
        /** T7.19: what a co-production on these terms would mean for the player's studio. */
        bool partner_terms_for_player(std::int64_t project_id, std::int64_t studio_id, const PartnerTerms& terms, PartnerQuote& out, std::string& error);
        /** T6.10: how much visual effects cost and take for one of the player's films. */
        bool effects_options_for_player(std::int64_t project_id, EffectsOptions& out, std::string& error);
        /** T6.11: posters, teasers, songs and trailers of one of the player's films, and the days rivals have chosen. */
        bool publicity_options_for_player(std::int64_t project_id, PublicityOptions& out, std::string& error);
        /** T7.2 costs, loans and what the bank would lend; with quotes when an amount is given. */
        bool studio_money_for_player(std::int64_t amount_minor, StudioMoney& out, std::string& error);
        /** T7.3 the Finances pages: what the studio earned and spent in a period (finance_reports.h), one film, and the forecast. */
        bool finance_report_for_player(const std::string& period, FinanceReport& out, std::string& error);
        bool film_finance_for_player(std::int64_t project_id, FilmFinanceDetail& out, std::string& error);
        bool finance_forecast_for_player(FinanceForecast& out, std::string& error);
        /** Income and expenses of every month since the beginning. */
        bool finance_months_for_player(std::vector<FinanceMonth>& out, std::string& error);
        /** T7.17 the player's films, goals and rights in one report, with what the books say about each film. */
        bool my_studio_for_player(MyStudio& out, std::string& error);
        /** T7.17 what any film can be proud of. */
        bool film_badges_for_player(std::int64_t movie_id, std::vector<FilmBadge>& out, std::string& error);
        /** T7.4 what a new company would cost: a kind, a country (0: at home) and a size (0: the smallest). */
        bool founding_for_player(BusinessKind kind, std::int64_t market_id, std::int64_t size, FoundingQuote& out, std::string& error);
        /** T7.4 the companies the studio owns or owned. */
        bool businesses_for_player(BusinessesView& out, std::string& error);
        /** T6.8: what the films of one week in one country's cinemas cost each other (`week_from` is a Friday). */
        bool clash_outlook_for_player(std::int64_t market_id, std::int64_t week_from, ClashOutlook& out, std::string& error);
        /** T6.5: what the player may expect of a film's return to cinemas, and which new editions can be made. */
        bool rerelease_outlook_for_player(const ReturnRequest& request, RereleaseOutlook& out, std::string& error);
        bool edition_options_for_player(std::int64_t movie_id, EditionOptions& out, std::string& error);
        /** What the player could show at a showcase, and what the stages cost. */
        bool showcase_options_for_player(ShowcaseOptions& out, std::string& error);
        const std::filesystem::path& careers_root() const noexcept { return root_; }

        /** Test seam: runs `fn` on the worker with exclusive access to the service. */
        bool run_on_worker(const std::function<void(CareerService&)>& fn);

    private:
        struct Pending
        {
            std::uint64_t id = 0ULL;
            CareerJob job;
        };

        void worker_loop();
        CareerJobResult run_job(std::uint64_t id, const CareerJob& job);
        void publish_snapshot(bool busy, const std::string& running);
        bool ensure_reader_locked(std::string& error);
        /** Brings the player's books up to date and runs `read` on them, all in one read transaction. The caller holds reader_mutex_. */
        bool with_books_locked(const std::function<bool(persistence::sqlite::SqliteConnection&, std::int64_t, std::string*)>& read, std::string& error);
        /** Reads everything in one transaction, so that the parts fit each other: connection, player, now. */
        bool read_for_player_locked(const std::function<bool(persistence::sqlite::SqliteConnection&, std::int64_t, std::int64_t, std::string*)>& read, std::string& error);

        const std::filesystem::path root_;
        std::unique_ptr<CareerService> service_;

        mutable std::mutex mutex_;
        std::condition_variable cv_;
        std::deque<Pending> pending_;
        std::deque<CareerJobResult> completed_;
        std::deque<std::function<void(CareerService&)>> worker_calls_;
        std::uint64_t next_id_ = 1ULL;
        bool stopping_ = false;
        std::atomic<bool> cancel_{false};

        mutable std::mutex snapshot_mutex_;
        CareerRuntimeSnapshot snapshot_;
        std::string published_uuid_;

        std::mutex reader_mutex_;
        persistence::sqlite::SqliteConnection reader_;
        std::string reader_uuid_;
        FinanceBooks books_; // T7.3: the player's books in memory, under reader_mutex_

        std::thread worker_;
    };
}

#endif
