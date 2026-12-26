#ifndef GREENLIGHT_APPLICATION_CAREER_STREAMING_RIGHTS_H
#define GREENLIGHT_APPLICATION_CAREER_STREAMING_RIGHTS_H

#include "studio_operations.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * T6.2 streaming licences (ADR 0012). Every value here is PROVISIONAL.
 *
 * Streaming platforms license films for a limited time in named markets and
 * languages. A negotiation is a list of immutable offers; signing turns the
 * last one into a rights grant whose fee, dates and scope never change again,
 * however the film performs. The producer keeps ownership throughout, and two
 * grants that overlap in time, market and language are refused when either is
 * exclusive.
 *
 * A platform values a film from public facts only: its audience score, how many
 * people saw it, its cast, its genre and, before release, how well known it is.
 * A private screening adds the studio's own test-screening result. What the
 * streaming audience then does follows the film itself, so a theatrical flop
 * can still become a streaming hit.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleStreaming = 21;
    inline constexpr const char* kStreamingVersion = "t6-streaming-1";

    // ------------------------------------------------------------ events
    inline constexpr const char* kEventLicenseTurn = "license.turn";         // subject: negotiation
    inline constexpr const char* kEventLicenseLapse = "license.lapse";       // subject: negotiation
    inline constexpr const char* kEventLicensePremiere = "license.premiere"; // subject: grant
    inline constexpr const char* kEventLicenseEnds = "license.ends";         // subject: grant
    inline constexpr const char* kEventLicenseReview = "license.review";     // subject: grant, after 12 weeks
    inline constexpr const char* kEventLicensePayment = "license.payment";   // subject: payment
    inline constexpr const char* kEventPlatformReview = "streaming.monthly_review"; // every platform, on the 1st
    inline constexpr const char* kEventStreamingWeek = "streaming.weekly";   // Mondays, while anything streams
    // A renewal starts the minute the old licence ends, so endings run before premieres.
    inline constexpr std::int32_t kPriorityLicenseEnds = 112;
    inline constexpr std::int32_t kPriorityLicensePremiere = 113;
    inline constexpr std::int32_t kPriorityLicenseReview = 114;
    inline constexpr std::int32_t kPriorityLicensePayment = 115;
    inline constexpr std::int32_t kPriorityLicenseLapse = 116;
    inline constexpr std::int32_t kPriorityStreamingWeek = 140;
    inline constexpr std::int32_t kPriorityPlatformReview = 160; // after the studios' own monthly review
    inline constexpr std::int32_t kPriorityLicenseTurn = 220;

    // ------------------------------------------------------------ the streaming era
    inline constexpr std::int32_t kStreamingLaunchYear = 2007;
    inline constexpr std::int64_t kAdoptionRampYears = 18;       // from launch to mature adoption
    inline constexpr std::int64_t kAdoptionLo = 2'500, kAdoptionHi = 5'500;
    inline constexpr std::int64_t kUnsimulatedServicesPct = 40;  // other services share the market
    inline constexpr std::int64_t kSubscriptionTicketsBp = 6'000; // a month costs 60% of a cinema ticket
    inline constexpr std::int64_t kFilmBudgetBp = 25;            // of subscription income, for the films in this world

    // ------------------------------------------------------------ terms
    inline constexpr std::int64_t kMinLicenseLeadDays = 14;
    inline constexpr std::int64_t kMaxLicenseLeadDays = 540;
    inline constexpr std::int64_t kMinLicenseMonths = 6, kMaxLicenseMonths = 60;
    inline constexpr std::int64_t kMinTheatricalWindowDays = 28;      // no streaming in a market sooner after its cinema opening
    inline constexpr std::int64_t kStandardTheatricalWindowDays = 56; // a shorter announced window costs cinema audience
    inline constexpr std::int64_t kMaxBonusBp = 3'000;
    inline constexpr std::int64_t kReviewDays = 84;                   // 12 weeks: when the bonus is decided
    inline constexpr std::int64_t kBonusTargetBp = 12'000;            // of the platform's own forecast
    inline constexpr std::int64_t kOfferValidDays = 21;
    inline constexpr std::int64_t kReplyDaysLo = 2, kReplyDaysHi = 6;
    inline constexpr std::int64_t kMaxProducerRounds = 3;
    inline constexpr std::int64_t kReopenDays = 30;                   // after talks fail, before the studio may ask again
    inline constexpr std::int64_t kScreeningTickets = 200;
    /** What a license is worth by length, relative to a year. */
    inline constexpr std::int64_t license_term_bp(std::int64_t months) noexcept
    {
        if (months <= 6) return 7'000;
        if (months <= 12) return 7'000 + (months - 6) * 500;
        if (months <= 24) return 10'000 + (months - 12) * 250;
        if (months <= 36) return 13'000 + (months - 24) * 150;
        return 14'800 + (months - 36) * 110;
    }
    /** Older films are worth less: falls 3.5% a month after the first public release, to a quarter. */
    inline constexpr std::int64_t license_freshness_bp(std::int64_t days_since_release) noexcept
    {
        const std::int64_t f = 10'500 - days_since_release * 350 / 30;
        return f < 2'500 ? 2'500 : f;
    }
    inline constexpr std::int64_t kNonExclusiveBp = 5'500;
    inline constexpr std::int64_t kSharedTitleBp = 7'500;       // for each other platform that already has it
    /** An exclusive first showing: the film opens on the platform and no cinema may show it before. */
    inline constexpr std::int64_t kPremiereBp = 15'000;
    inline constexpr std::int64_t kUnseenBp = 7'000;            // nobody outside the studio has judged the film
    inline constexpr std::int64_t kViewValueBp = 150;           // a view is worth 1.5% of a cinema ticket
    inline constexpr std::int64_t kMinDealTickets = 400;

    // ------------------------------------------------------------ audience
    inline constexpr std::int64_t kMaxReachBp = 3'500;          // best case share of aware subscribers who watch
    inline constexpr std::int64_t kWeeklyPickupBp = 1'200;
    inline constexpr std::int64_t kDubbedBp = 8'000, kSubtitledBp = 4'500, kOtherLanguageBp = 2'500;
    inline constexpr std::int64_t kWeeklyReportDays = 182;      // then monthly
    /** Share of a film's viewers who finish it. */
    inline constexpr std::int64_t completion_for(std::int64_t satisfaction) noexcept { return 3'500 + satisfaction * 55 / 100; }

    /**
     * What an announced or running streaming release leaves of a film's cinema
     * audience in the same market (bp). Nothing is lost with the standard
     * window or longer.
     */
    inline constexpr std::int64_t cinema_after_streaming_bp(std::int64_t release_at, std::int64_t streams_at, std::int64_t day) noexcept
    {
        if (streams_at <= 0) return 10'000;
        if (day >= streams_at) return 4'000;
        const std::int64_t window = (streams_at - release_at) / 1440;
        return window >= kStandardTheatricalWindowDays ? 10'000 : 10'000 - (kStandardTheatricalWindowDays - window) * 50;
    }

    // ------------------------------------------------------------ negotiation
    struct LicenseTerms
    {
        std::vector<std::int64_t> markets;
        std::vector<std::string> languages;
        std::int64_t starts_at = 0;
        std::int64_t months = 24;
        bool exclusive = true;
        std::string payment_plan = "split"; // signing, split, instalments
        std::int64_t bonus_bp = 0;          // of the fee, if the 12-week target is reached
        std::int64_t fee_minor = 0;         // in the producer's currency
    };
    LicenseTerms license_terms_from(const StudioArgs& args);

    /** What a platform would pay for these terms, from public facts (and its own screening). */
    struct LicenseAppraisal
    {
        std::int64_t fair_tickets = 0;
        std::int64_t fair_minor = 0;     // in the producer's currency
        std::int64_t views_year = 0;     // expected in the first year
        std::int64_t views_12_weeks = 0;
        bool unseen = false;             // the public has not seen the film yet
        bool premiere = false;           // these terms give the platform the film's first showing
    };
    bool appraise_license(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms,
                          std::int64_t now, LicenseAppraisal& out, std::string* error_message);

    /**
     * Everything that can stop these terms from being signed today; `reason`
     * stays empty when nothing does. The single check behind the player's
     * dialog, every offer and the signature itself.
     */
    bool check_license_terms(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms,
                             std::int64_t now, std::string& reason, std::string* error_message);

    /** Why a cinema opening on `release_at` would break a signed streaming licence; empty when it would not. */
    bool streaming_blocks_release(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t release_at, bool returning,
                                  std::string& reason, std::string* error_message);

    struct LicenseMarketOption
    {
        std::int64_t market_id = 0;
        std::string name;
        std::string language_code;
        std::string language_name;
        std::int64_t subscribers = 0;
        std::int64_t earliest_start = 0;  // after the theatrical window
        std::string blocked;              // an exclusive licence in force, for the dates and languages asked about
    };
    /** What the studio may know about licensing one of its films to one platform. */
    struct LicenseQuote
    {
        std::int64_t movie_id = 0;
        std::string title;
        std::string language_code;
        std::string language_name;
        std::int64_t platform_id = 0;
        std::string platform_name;
        std::string executive;
        std::string currency;
        std::vector<LicenseMarketOption> markets;
        std::int64_t earliest_start = 0;  // for the markets asked about
        std::string problem;              // why these terms cannot be offered; empty when they can
        std::int64_t low_minor = 0;       // likely range of the platform's offers
        std::int64_t high_minor = 0;
        std::int64_t views_12_weeks = 0;
        std::int64_t bonus_target = 0;
        bool premiere = false;
        bool screening_useful = false;    // the public has not judged the film yet
        bool screened = false;
        std::int64_t screening_minor = 0;
        std::int64_t open_negotiation_id = 0;
        bool own = false;                 // the studio's own platform: it signs at once
        std::int64_t can_pay_minor = 0;   // and this is all the money it has
    };
    bool license_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t movie_id, std::int64_t platform_id,
                       const LicenseTerms& terms, std::int64_t now, LicenseQuote& out, std::string* error_message);

    // ------------------------------------------------------------ operations (one command path for player and NPC studios)
    /** Opens a negotiation with a platform, or answers its offer with new terms. */
    OpResult op_offer_license(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, std::int64_t platform_id, const LicenseTerms& terms);
    /** Signs the platform's offer on the table. */
    OpResult op_accept_license(StudioContext& ctx, std::int64_t actor, std::int64_t negotiation_id);
    /** Declines the platform's offer or withdraws the studio's own. */
    OpResult op_decline_license(StudioContext& ctx, std::int64_t actor, std::int64_t negotiation_id);
    /** Shows an unseen film to a platform, which then judges it by its test-screening result. */
    OpResult op_license_screening(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, std::int64_t platform_id);

    /** An NPC studio offers one of its films, at most once a month. */
    bool npc_license_films(StudioContext& ctx, std::int64_t company_id, std::string* error_message);

    bool handle_license_turn(EventContext& ctx, std::string* error_message);
    bool handle_license_lapse(EventContext& ctx, std::string* error_message);
    bool handle_license_premiere(EventContext& ctx, std::string* error_message);
    bool handle_license_ends(EventContext& ctx, std::string* error_message);
    bool handle_license_review(EventContext& ctx, std::string* error_message);
    bool handle_license_payment(EventContext& ctx, std::string* error_message);
    bool handle_platform_review(EventContext& ctx, std::string* error_message);
    bool handle_streaming_week(EventContext& ctx, std::string* error_message);
    void register_streaming_handlers(CareerCalendar& calendar);

    // ------------------------------------------------------------ a platform of the player's own (T7.4, ADR 0029; its rules are in businesses.h)
    struct StreamingCountry
    {
        std::int64_t market_id = 0;
        std::string name;
        std::int64_t members = 0;    // of all platforms in this world together, today
        std::int64_t grown = 0;      // and once everybody has streaming who ever will
        std::int64_t year = 0, grown_year = 0; // what they pay in a year, in tickets of `base` at the career's size of money
    };
    /** Every country, the one with the largest `grown_year` first. */
    bool streaming_countries(persistence::sqlite::SqliteConnection& conn, std::int64_t now, std::int64_t base, std::vector<StreamingCountry>& out, std::string* error_message);

    struct PlatformAudience
    {
        std::int64_t members = 0;
        std::int64_t year = 0;       // what they pay in a year, in tickets of its home
        std::int64_t titles = 0, own_titles = 0; // films it shows now; of them, films of its owner
        std::vector<std::int64_t> markets;
    };
    bool platform_audience(persistence::sqlite::SqliteConnection& conn, std::int64_t platform_id, PlatformAudience& out, std::string* error_message);

    /** Makes a company of the role "ott" a platform that can be watched in these countries from today, with its first members. */
    bool open_platform(StudioContext& ctx, std::int64_t company_id, std::int64_t home_market_id, const std::vector<std::int64_t>& markets, std::string* error_message);
    bool open_platform_in(StudioContext& ctx, std::int64_t platform_id, std::int64_t market_id, std::string* error_message);

    /** Share (bp) of a market's people who subscribe to streaming in a year. */
    std::int64_t streaming_adoption_bp(std::int64_t mature_bp, std::int32_t year) noexcept;

    /** Idempotent upgrade and new-career step: rule version, platform tastes and markets, subscribers and the calendar. */
    bool ensure_streaming(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
