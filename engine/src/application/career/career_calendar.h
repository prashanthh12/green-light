#ifndef GREENLIGHT_APPLICATION_CAREER_CAREER_CALENDAR_H
#define GREENLIGHT_APPLICATION_CAREER_CAREER_CALENDAR_H

#include "../../core/random/random_engine.h"
#include "../../persistence/career/career_repository.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace greenlight::application::career
{
    enum class AdvanceStatus : std::uint8_t
    {
        Completed = 0,
        PausedForDecision = 1,
        PausedForInbox = 2,
        Cancelled = 3,
        Failed = 4
    };

    const char* advance_status_name(AdvanceStatus status) noexcept;

    struct PausePolicy
    {
        /** Also stop after any event that delivered an inbox item to the player. */
        bool stop_on_inbox = false;
    };

    struct AdvanceOutcome
    {
        AdvanceStatus status = AdvanceStatus::Failed;
        std::int64_t from_minute = 0;
        std::int64_t target_minute = 0;
        std::int64_t reached_minute = 0;
        std::int64_t events_processed = 0;
        std::int64_t commits = 0;
        std::int64_t inbox_created = 0;
        std::string error;
    };

    /**
     * Mutable view handed to an event handler. Handlers run inside the batch
     * transaction; everything they write commits or rolls back with the batch.
     */
    class EventContext
    {
    public:
        EventContext(
            persistence::sqlite::SqliteConnection& conn,
            persistence::career::CareerState& state,
            const persistence::career::EventRow& event
        );

        persistence::sqlite::SqliteConnection& conn() noexcept { return conn_; }
        const persistence::career::CareerState& state() const noexcept { return state_; }
        const persistence::career::EventRow& event() const noexcept { return event_; }

        /** RNG for this event only: derive_seed32(career seed, kind, sequence). */
        core::random::RandomEngine& rng() noexcept { return rng_; }

        bool schedule(
            std::int64_t due_minute,
            std::int32_t priority,
            const std::string& kind,
            std::optional<std::int64_t> subject_id,
            const std::string& payload_json,
            std::string* error_message
        );

        /** Delivers an inbox item to a company; optional decision makes it actionable. */
        bool notify(
            std::int64_t company_id,
            const std::string& kind,
            const std::string& title,
            const std::string& body,
            const std::string& payload_json,
            const std::vector<std::string>& decision_options,
            bool blocking,
            std::string* error_message
        );

        std::int64_t inbox_created() const noexcept { return inbox_created_; }
        std::int64_t player_inbox_created() const noexcept { return player_inbox_created_; }
        bool blocking_decision_created() const noexcept { return blocking_created_; }

    private:
        persistence::sqlite::SqliteConnection& conn_;
        persistence::career::CareerState& state_;
        const persistence::career::EventRow& event_;
        core::random::RandomEngine rng_;
        std::int64_t inbox_created_ = 0;
        std::int64_t player_inbox_created_ = 0;
        bool blocking_created_ = false;
    };

    using EventHandler = std::function<bool(EventContext&, std::string*)>;
    using AdvanceProgress = std::function<void(std::int64_t reached_minute, std::int64_t events_processed)>;
    /** Writes what belongs to the end of an advance into its last transaction; `state` is where the career stands then. */
    using AdvanceEnd = std::function<bool(const AdvanceOutcome& outcome, const persistence::career::CareerState& state, std::string* error_message)>;

    /**
     * Deterministic event calendar (TDD §8).
     *
     * advance_until processes pending events with due_minute <= target in
     * (due_minute, priority, sequence) order. Each due-minute batch runs in its
     * own SAVEPOINT that applies handlers, marks events processed and moves
     * the clock; consecutive batches share one BEGIN IMMEDIATE ... COMMIT for
     * at most kGroupWallMs / kGroupMaxBatches (ADR 0007). A failing batch rolls
     * back alone and the ones before it commit, so a crash or cancellation
     * always leaves the career at a committed event boundary. A pending blocking decision stops time
     * before anything else is applied; an event that raises one stops the
     * batch right after itself.
     *
     * at_end joins the last transaction (T7.12): a day is one commit, and one
     * wait for the disk, instead of two. It runs for every end but a failure;
     * when it fails itself, that transaction is undone.
     */
    class CareerCalendar
    {
    public:
        static constexpr std::int64_t kMaxEventsPerMinute = 10000;
        /** A write transaction groups whole minute batches for at most this long (wall clock)... */
        static constexpr double kGroupWallMs = 1'000.0;
        /** ...or this many minute batches, whichever comes first. */
        static constexpr std::int64_t kGroupMaxBatches = 256;

        CareerCalendar();

        void register_handler(const std::string& kind, EventHandler handler);
        bool has_handler(const std::string& kind) const;

        AdvanceOutcome advance_until(
            persistence::sqlite::SqliteConnection& conn,
            std::int64_t target_minute,
            const PausePolicy& policy,
            const std::atomic<bool>* cancel_requested = nullptr,
            const AdvanceProgress& progress = AdvanceProgress(),
            const AdvanceEnd& at_end = AdvanceEnd()
        ) const;

    private:
        std::map<std::string, EventHandler> handlers_;
    };

    /** Built-in T2 world events (also used by tests to rebuild expectations). */
    bool handle_market_monthly_review(EventContext& ctx, std::string* error_message);
    bool handle_world_year_start(EventContext& ctx, std::string* error_message);
    /** Prices and demand of every country next to a year before: lines for a letter, and its data. */
    bool describe_market_year(persistence::sqlite::SqliteConnection& conn, std::int64_t at_minute, std::string& body, std::string& payload_json, std::string* error_message);

    inline constexpr std::int32_t kPriorityYearStart = 50;
    inline constexpr std::int32_t kPriorityMarketReview = 100;
    /** The books of the year that has ended are closed after last night's receipts (long_term.h). */
    inline constexpr const char* kEventYearBooks = "industry.year";
    inline constexpr std::int32_t kPriorityYearBooks = 140;
}

#endif
