#ifndef GREENLIGHT_APPLICATION_CAREER_STUDIO_OPERATIONS_H
#define GREENLIGHT_APPLICATION_CAREER_STUDIO_OPERATIONS_H

#include "../../core/random/random_engine.h"
#include "../../persistence/career/career_repository.h"
#include "career_calendar.h"
#include "studio_rules.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace greenlight::application::career
{
    /**
     * T3 studio operations (ADR 0006). Every function validates and applies one
     * studio action inside the caller's write transaction. The player's
     * commands (CareerService::execute) and the NPC decision engine
     * (industry.monthly_review) call exactly these functions, so ownership,
     * stage, funds, schedule and contract checks cannot be bypassed by either.
     */

    struct OpResult
    {
        bool ok = false;
        std::string code;     // empty on success; invalid_command, not_found, not_owner, invalid_stage,
                              // insufficient_funds, schedule_conflict, failed
        std::string message;
        std::int64_t entity_id = 0;
        std::string detail_json = "{}";

        static OpResult success(std::int64_t id, std::string detail = "{}")
        {
            OpResult r;
            r.ok = true;
            r.entity_id = id;
            r.detail_json = std::move(detail);
            return r;
        }

        static OpResult error(std::string code, std::string message)
        {
            OpResult r;
            r.code = std::move(code);
            r.message = std::move(message);
            return r;
        }
    };

    /** What an operation may touch: the write connection, time, randomness and the event queue. */
    class StudioContext
    {
    public:
        using ScheduleFn = std::function<bool(std::int64_t due_minute, std::int32_t priority, const std::string& kind,
                                              std::optional<std::int64_t> subject_id, const std::string& payload_json,
                                              std::string* error_message)>;
        using NotifyFn = std::function<bool(std::int64_t company_id, const std::string& kind, const std::string& title,
                                            const std::string& body, const std::string& payload_json, std::string* error_message)>;

        StudioContext(persistence::sqlite::SqliteConnection& conn, const persistence::career::CareerState& state,
                      core::random::RandomEngine& rng, std::int64_t now, ScheduleFn schedule, NotifyFn notify)
            : conn_(conn), state_(state), rng_(rng), now_(now), schedule_(std::move(schedule)), notify_(std::move(notify))
        {
        }

        /** Context for code running inside an event handler. */
        static StudioContext for_event(EventContext& ctx);

        persistence::sqlite::SqliteConnection& conn() noexcept { return conn_; }
        const persistence::career::CareerState& state() const noexcept { return state_; }
        core::random::RandomEngine& rng() noexcept { return rng_; }
        std::int64_t now() const noexcept { return now_; }

        bool schedule(std::int64_t due_minute, std::int32_t priority, const std::string& kind,
                      std::optional<std::int64_t> subject_id, const std::string& payload_json, std::string* error_message)
        {
            return schedule_(due_minute, priority, kind, subject_id, payload_json, error_message);
        }

        /** Delivers an inbox item; NPC studios read state directly, so only the player is notified. */
        bool notify_player(std::int64_t company_id, const std::string& kind, const std::string& title,
                           const std::string& body, const std::string& payload_json, std::string* error_message)
        {
            if (company_id != state_.player_company_id) return true;
            return notify_(company_id, kind, title, body, payload_json, error_message);
        }

    private:
        persistence::sqlite::SqliteConnection& conn_;
        const persistence::career::CareerState& state_;
        core::random::RandomEngine& rng_;
        std::int64_t now_ = 0;
        ScheduleFn schedule_;
        NotifyFn notify_;
    };

    // ------------------------------------------------------------ actions (one command path)
    enum class StudioAction : std::uint8_t
    {
        CreateProject = 0,
        AcceptPitch = 1,
        DeclinePitch = 2,
        MakeOffer = 3,
        WithdrawOffer = 4,
        Audition = 5,
        RequestRevision = 6,
        Greenlight = 7,
        CancelProject = 8,
        ResumeProject = 9,
        Announce = 10,
        ReleaseTrailer = 11,
        StartCampaign = 12,
        PlanRelease = 13,   // T4 (release_operations.h)
        CancelRelease = 14,
        EnterAward = 15,    // T6.4 (awards.h)
        OrderCapture = 16,  // T6.1 (premium_formats.h)
        OrderMastering = 17,
        OfferLicense = 18,  // T6.2 (streaming_rights.h)
        AcceptLicense = 19,
        DeclineLicense = 20,
        LicenseScreening = 21,
        OfferRights = 22,   // T6.2 television, music and merchandise rights (ancillary_rights.h)
        AcceptRights = 23,
        DeclineRights = 24, // 25 was the start of a remake, until T7.2
        CreateFranchise = 26, // T6.3 franchises (franchises.h)
        AddPhase = 27,
        AddCharacter = 28,
        PlanFilm = 29,
        AnnounceFilm = 30,
        DropFilm = 31,
        StartFilm = 32,
        CastCharacter = 33,
        TeaseFilm = 34,
        OfferCrossover = 35,
        AcceptCrossover = 36,
        DeclineCrossover = 37,
        OrderEdition = 38,  // T6.5 re-releases and legacy (rereleases.h)
        PlanRerelease = 39,
        PlanMarathon = 40,
        AcceptRerelease = 41,
        DeclineRerelease = 42,
        PlanShowcase = 43,  // T6.6 news, rumours and showcases (media.h)
        CancelShowcase = 44,
        DenyRumour = 45,
        AskExtraShows = 46, // T6.8 CineBook (cinebook.h)
        AskEffects = 47,    // T6.10 crew and visual effects (crew.h)
        AcceptEffects = 48,
        BargainEffects = 49,
        PlanPublicity = 50, // T6.11 posters, teasers, songs and trailers (publicity.h)
        CancelPublicity = 51,
        TakeLoan = 52, // T7.2 the economy of a studio (studio_economy.h)
        RepayLoan = 53,
        PayOwners = 54,
        // T7.4 owned businesses (ADR 0029)
        FoundBusiness = 55,
        SellBusiness = 56,
        GrowBusiness = 57,
        TrainBusiness = 58,
        AddPart = 59, // T7.6 how many people direct and act in a film (cast_size.h)
        DropPart = 60,
        // T7.7 what somebody asks for instead of an offer
        AnswerCounter = 61,
        // T7.9 how a film is made, and who its characters are (film_plan.h)
        PlanShoot = 62,
        NameCharacter = 63,
        // T7.10 a wishlist (talent_wishes.h), changes to a planned film (franchises.h) and phases that are announced (franchise_phases.h)
        AddWish = 64,
        RemoveWish = 65,
        ChangePlan = 66,
        AnnouncePhase = 67,
        // T7.11 whom a part is written for (ADR 0036)
        SetPartGender = 68,
        // T7.13 dubbed versions before a film opens (project_id, the languages in languages; dubbing.h)
        OrderDubs = 69,
        // T7.19 films of two studios (project_id and studio_id, or negotiation_id; cost_bp, and the part of the income in share_bp; coproductions.h)
        OfferPartnership = 70,
        AcceptPartnership = 71,
        DeclinePartnership = 72
    };

    const char* studio_action_name(StudioAction action) noexcept;
    bool parse_studio_action(const std::string& name, StudioAction& out) noexcept;

    /** Typed arguments; each action reads only the fields it needs. */
    struct StudioArgs
    {
        std::int64_t project_id = 0;
        std::int64_t role_id = 0;
        std::int64_t person_id = 0;
        std::int64_t pitch_id = 0;
        std::int64_t offer_id = 0;
        std::int64_t market_id = 0;
        std::int64_t amount_minor = 0;
        std::int64_t weeks = 0;
        std::string title;
        std::string genre;
        std::string budget_tier;
        std::string logline;
        // T4 release planning
        std::int64_t release_at = 0;
        std::vector<std::pair<std::int64_t, std::int64_t>> assignments; // (market_id, distributor_id)
        // T6.4 award and festival entries (campaign in amount_minor)
        std::int64_t award_event_id = 0;
        std::int64_t movie_id = 0;
        // T6.1 premium formats (screen_format.code)
        std::string format;
        // T6.2 streaming licences (movie_id above, fee in amount_minor)
        std::int64_t platform_id = 0;
        std::int64_t negotiation_id = 0;
        std::int64_t starts_at = 0;
        std::int64_t months = 0;
        std::vector<std::int64_t> markets;
        std::vector<std::string> languages;
        bool exclusive = true;
        std::string payment_plan;
        std::int64_t bonus_bp = 0;
        // T6.2 other rights (movie_id, negotiation_id, starts_at, months, markets and languages above, fee in amount_minor)
        std::string rights_kind;
        std::int64_t buyer_id = 0;
        std::int64_t royalty_bp = 0;
        // T6.3 franchises (names in title, a theme in logline, movie_id, person_id, project_id, role_id, negotiation_id and amount_minor above)
        std::int64_t franchise_id = 0;
        std::int64_t film_id = 0;     // franchise_film
        std::int64_t follows_id = 0;  // franchise_film
        std::int64_t partner_id = 0;  // franchise
        std::int64_t phase_id = 0;
        std::int64_t character_id = 0;
        std::string relation;
        std::string hero;             // the leading character of the first film
        // T6.5 re-releases (movie_id, release_at and assignments above; a marathon's name in title, a dub's language in languages)
        std::int64_t version_id = 0;
        std::int64_t proposal_id = 0;
        std::string edition;
        std::vector<std::int64_t> movies;
        // T6.6 showcases (name in title, day in release_at) and rumours
        std::string scale;
        std::vector<std::pair<std::string, std::int64_t>> items; // (kind, project or planned film)
        std::int64_t showcase_id = 0;
        std::int64_t rumour_id = 0;
        // T6.10 visual effects (project_id, and a lower price in amount_minor)
        std::int64_t level = 0; // 0 none .. 3 huge
        std::int64_t bid_id = 0;
        // T6.11 publicity (project_id, a day in release_at or 0 for now, a song's name in title)
        std::string material;     // poster, teaser, song, trailer, final_trailer
        std::int64_t item_id = 0; // something already planned
        // T7.2 loans (amount_minor and months above; 0 pays everything back)
        std::int64_t loan_id = 0;
        // T7.4: the company to sell, enlarge or train; or the one to found (its name in title, its country in market_id)
        std::int64_t business_id = 0;
        std::string business_role; // effects, exhibitor, music
        std::int64_t business_size = 0; // teams, screens, artists
        // T7.6: director, lead_actor or supporting_actor (project_id above; the part to drop in role_id)
        std::string role_kind;
        // T7.7 a share beside the fee in amount_minor; the answer to somebody's own terms (offer_id): accept, refuse or terms
        std::int64_t share_bp = 0;
        std::string share_from; // costs or first_day
        std::string answer;
        // T7.9 a new film (title, genre, logline; budget_tier may stay empty): a second genre, how many people direct and act (-1: as usual),
        // and who the actors play, the leads first. A plan: how large the crew, the sets and the places are (0..5), and the days of shooting.
        // A character's name (role_id) is in title.
        std::string second_genre;
        std::int64_t directors = -1;
        std::int64_t leads = -1;
        std::int64_t supporting = -1;
        std::vector<std::string> characters;
        std::vector<std::string> genders; // T7.11, beside the characters: "female", "male" or empty for anybody. For one part (role_id): the first.
        std::int64_t crew_level = 0;
        std::int64_t sets_level = 0;
        std::int64_t places_level = 0;
        std::int64_t days = 0;
        // T7.19 the studio that is asked to be a partner, and its part of the costs
        std::int64_t studio_id = 0;
        std::int64_t cost_bp = 0;
        // T7.10 a phase to announce: phase_id, and (planned film, first day of the quarter it is promised for) in assignments. A film to change:
        // film_id, title, genre, second_genre and phase_id. Somebody for the wishlist: person_id.
    };

    /** Canonical form of an action and its arguments (for command idempotency hashes). */
    std::string studio_action_canonical(StudioAction action, const StudioArgs& args);

    /**
     * Validates and applies one action for `actor` atomically (SAVEPOINT): on
     * failure nothing it wrote remains. The caller owns the outer transaction.
     */
    OpResult apply_studio_action(StudioContext& ctx, std::int64_t actor, StudioAction action, const StudioArgs& args);

    // ------------------------------------------------------------ operations
    OpResult op_accept_pitch(StudioContext& ctx, std::int64_t actor, std::int64_t pitch_id);
    OpResult op_decline_pitch(StudioContext& ctx, std::int64_t actor, std::int64_t pitch_id);
    struct ShareTerms; // film_shares.h
    OpResult op_make_offer(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, std::int64_t person_id, const ShareTerms& terms);
    OpResult op_withdraw_offer(StudioContext& ctx, std::int64_t actor, std::int64_t offer_id);
    OpResult op_audition(StudioContext& ctx, std::int64_t actor, std::int64_t role_id, std::int64_t person_id);
    OpResult op_request_revision(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);
    OpResult op_greenlight(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);
    OpResult op_cancel_project(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);
    OpResult op_resume_project(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);
    OpResult op_announce(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);
    OpResult op_release_trailer(StudioContext& ctx, std::int64_t actor, std::int64_t project_id);
    OpResult op_start_campaign(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t market_id,
                               std::int64_t budget_minor, std::int64_t weeks);

    // ------------------------------------------------------------ production incidents
    enum class IncidentOutcome : std::uint8_t
    {
        Continue = 0,  // paid as overtime; the stage ends now
        Delayed = 1,   // paid; the stage end moved later
        Suspended = 2  // unaffordable; production is on hold until resumed or cancelled
    };

    /**
     * Applies an incident to an active stage: records it, stretches the cast's
     * reservations by the delay when that clashes with nothing (otherwise the
     * delay becomes paid overtime), pays the cost from contingency then free
     * cash, or suspends the project when it cannot be paid. The stage-end
     * event rolls whether an incident happens; tests call this directly.
     */
    bool apply_production_incident(StudioContext& ctx, std::int64_t task_id, std::int64_t delay_days, std::int64_t cost_minor,
                                   IncidentOutcome& outcome, std::string* error_message);

    // ------------------------------------------------------------ events
    bool handle_offer_response(EventContext& ctx, std::string* error_message);
    bool handle_script_draft(EventContext& ctx, std::string* error_message);
    bool handle_stage_end(EventContext& ctx, std::string* error_message);
    bool handle_campaign_week(EventContext& ctx, std::string* error_message);
    /** Monthly: talent pitches, NPC studio decisions (studio_ai.cpp), then reschedules itself. */
    bool handle_industry_review(EventContext& ctx, std::string* error_message);

    /** Registers the T3 handlers on a calendar. */
    void register_studio_handlers(CareerCalendar& calendar);

    /**
     * One-time, idempotent upgrade for careers that predate T3 and the last
     * step of new-career creation: T3 rule versions, NPC studio profiles and
     * the first industry review. Runs its own transaction.
     */
    bool ensure_studio_operations(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
    /** The character of a rival studio: its taste, its courage and how many films it makes at a time. */
    bool create_studio_profile(persistence::sqlite::SqliteConnection& conn, std::uint32_t career_seed, std::int64_t company_id, std::string* error_message);

    // ------------------------------------------------------------ public quotes
    /** The person's asking fee for a role, in the company's currency (public information only). */
    bool talent_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t company_id,
                      const std::string& role_kind, std::int64_t& out_fee_minor, std::string* error_message);

    /** Price of `tickets` cinema tickets in the company's home market, at its latest snapshot. */
    /** How large amounts of money are in this career (ADR 0019): 1 in careers from before schema 15. */
    bool money_scale(persistence::sqlite::SqliteConnection& conn, std::int64_t& out, std::string* error_message);
    /** The pool that people and founders from a market are named from. */
    std::uint32_t name_style_of_market(persistence::sqlite::SqliteConnection& conn, std::int64_t market_id);
    /** True for careers whose cinemas have the real number of screens (ADR 0023). */
    bool real_countries(persistence::sqlite::SqliteConnection& conn, bool& out, std::string* error_message);
    /** What people ask in a country, next to the largest film industries: 10,000 there, and in careers made before ADR 0023. */
    bool pay_level(persistence::sqlite::SqliteConnection& conn, std::int64_t market_id, std::int64_t& out_bp, std::string* error_message);
    /** A price from the rules in the company's currency, at the career's size of money. */
    bool cost_worth(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t tickets, std::int64_t& out_minor, std::string* error_message);
    /** A number of tickets in the company's currency, at the price of its home. */
    bool tickets_worth(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t tickets,
                       std::int64_t& out_minor, std::string* error_message);

    /** Public track-record proxy (0..10000) from credits and past audience scores. */
    bool public_track_record(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t& out,
                             std::string* error_message);

    // ------------------------------------------------------------ NPC engine (studio_ai.cpp)
    /** Runs one NPC studio's monthly decisions through the operations above. */
    bool run_studio_ai(StudioContext& ctx, std::int64_t company_id, std::string* error_message);

    // ------------------------------------------------------------ internals shared with studio_ai.cpp
    namespace studio_detail
    {
        struct CompanyInfo
        {
            std::int64_t id = 0;
            std::string name;
            std::string currency;
            std::int64_t home_market_id = 0;
            std::int64_t reputation = 0;
            bool is_player = false;
            bool active = false;
            bool is_studio = false;
        };

        struct ProjectInfo
        {
            std::int64_t id = 0;
            std::int64_t company_id = 0;
            std::string title;
            std::string genre;
            std::string second_genre; // empty: only one
            std::string language;
            std::string stage;
            std::string currency;
            std::int64_t created_at = 0;
            std::string budget_tier;
            std::int64_t production_budget = 0;
            std::int64_t planned_pre = 0;
            std::int64_t pre_days = 0;
            std::int64_t shoot_days = 0;
            std::int64_t post_days = 0;
            std::optional<std::int64_t> greenlit_at;
            std::optional<std::int64_t> suspended_task;
            std::int64_t revisions = 0;
            bool draft_due = false;
            std::int64_t incidents = 0;
            std::int64_t contingency = 0;
            std::optional<std::int64_t> announced_at;
            std::optional<std::int64_t> trailer_at;
            // The real dates of a film in production, filled by load_production_dates (crew.h); 0 while it is only planned.
            std::int64_t shoot_from = 0;
            std::int64_t shoot_until = 0;
            std::int64_t post_until = 0;
        };

        bool load_company(persistence::sqlite::SqliteConnection& conn, std::int64_t id, CompanyInfo& out, std::string* error_message);
        bool load_project(persistence::sqlite::SqliteConnection& conn, std::int64_t id, ProjectInfo& out, std::string* error_message);
        /** The same, or what is known of a film from before the career: it has no plan and is only ever finished. */
        bool load_film_project(persistence::sqlite::SqliteConnection& conn, std::int64_t id, ProjectInfo& out, std::string* error_message);
        bool person_popularity(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t market_id, std::int64_t& out);
        bool exclusive_conflict(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t start,
                                std::int64_t end, std::optional<std::int64_t> ignore_project, bool& out_conflict,
                                std::string* error_message);
        /** Planned start of pre-production: fixed once greenlit, otherwise no earlier than a week from now. */
        std::int64_t plan_anchor(const ProjectInfo& p, std::int64_t now);
        struct NewProject
        {
            std::string title, genre, second_genre;
            std::string budget_tier; // empty: a size that suits the kind of film and the studio
            std::string logline;
            const char* origin_kind = "studio_concept"; // one of project_plan.origin_kind
        };
        /** Opens a project with the usual parts. */
        OpResult create_project(StudioContext& ctx, std::int64_t actor, const NewProject& film);
        void role_window(const ProjectInfo& p, const std::string& role_kind, std::int64_t anchor, std::int64_t now,
                         std::int64_t& start, std::int64_t& end);
        bool role_is_exclusive(const std::string& role_kind);
        /** Public track record (0..10000) from released credits and the sum of their audience scores (0..100). */
        std::int64_t track_from(std::int64_t credits, std::int64_t audience_score_sum);
        /** Asking fee in tickets for a role from public popularity and track record (ADR 0006 section 4). */
        std::int64_t asking_tickets(const std::string& role_kind, std::int64_t popularity, std::int64_t track_record, std::int64_t money_scale);
        std::string role_profession(const std::string& role_kind);
        std::string make_logline(core::random::RandomEngine& rng, const std::string& genre_name);
        bool count_active_projects(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t& out,
                                   std::string* error_message);
        bool latest_script_estimate(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id,
                                    std::optional<std::pair<std::int64_t, std::int64_t>>& out, std::string* error_message);
        bool role_is_filled(persistence::sqlite::SqliteConnection& conn, std::int64_t role_id, bool& out, std::string* error_message);
        bool role_has_pending_offer(persistence::sqlite::SqliteConnection& conn, std::int64_t role_id, bool& out,
                                    std::string* error_message);
        /** How good a film is as it stands (0..10000, hidden): judged like the finished film, without the luck of the last cut; the finished film itself once there is one. */
        bool film_so_far(persistence::sqlite::SqliteConnection& conn, const ProjectInfo& project, std::int64_t& out, std::string* error_message);
        /** Why the person asked cannot sign now: "" when they can, else project_unavailable, schedule_conflict or insufficient_funds. */
        bool offer_obstacle(StudioContext& ctx, std::int64_t offer_id, std::int64_t fee_minor, std::string& out_reason, std::string* error_message);
        /** Ends a waiting offer: a contract on these terms when `reason` is empty, else a no. The player gets a letter. */
        bool close_offer(StudioContext& ctx, std::int64_t offer_id, const ShareTerms& terms, const std::string& reason, std::string* error_message);
        bool person_on_project(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t project_id,
                               bool& out, std::string* error_message);

        inline constexpr std::int64_t kMaxActiveProjects = 8;
        inline constexpr std::int64_t kMinFeeMinor = 100;
    }
}

#endif
