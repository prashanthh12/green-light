#ifndef GREENLIGHT_APPLICATION_CAREER_PREMIUM_FORMATS_H
#define GREENLIGHT_APPLICATION_CAREER_PREMIUM_FORMATS_H

#include "studio_operations.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

/**
 * T6.1 premium formats (ADR 0011). Every value here is PROVISIONAL.
 *
 * A premium format is a way of showing a film that needs three things: a
 * fictional technology partner's licence, an approved master of the film, and
 * premium screens. Native cameras can be rented before the shoot, which makes
 * the master cheaper, faster and better than a later conversion.
 *
 * Premium formats change what people pay and where they sit. They do not
 * create audience by themselves: a film's demand is split between formats,
 * and whoever cannot get a premium seat falls back to a standard one. The
 * licence is a fixed fee; no share of ticket receipts goes to the partner,
 * because the theatrical settlement policy is not approved.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleFormats = 20;
    inline constexpr const char* kFormatsVersion = "t6-formats-1";

    inline constexpr const char* kEventMasteringDue = "format.mastering_due";
    inline constexpr const char* kEventFormatNetwork = "format.network_review";
    inline constexpr std::int32_t kPriorityFormatNetwork = 60;  // Jan 1, right after the year start
    inline constexpr std::int32_t kPriorityMasteringDue = 110;  // before the daily theatrical market

    // ------------------------------------------------------------ catalogue
    /** Index 0 is standard 2D; the rest follow screen_format.position. */
    inline constexpr std::size_t kFormatCount = 7;
    inline constexpr std::size_t kStandardFormat = 0;

    enum class GenreGroup : std::uint8_t
    {
        Spectacle = 0, // action, adventure, science fiction, fantasy, animation
        Tension = 1,   // horror, thriller, crime, musical
        Prestige = 2,  // drama, historical, documentary
        General = 3    // comedy, romance, family
    };
    GenreGroup genre_group(const std::string& genre_code) noexcept;

    struct FormatRule
    {
        const char* code;
        const char* name;
        const char* partner_name;       // fictional technology company
        std::int64_t launch_year;
        std::int64_t ramp_years;        // from launch to a mature screen network
        std::int64_t screen_share_bp;   // of a circuit's screens, at maturity
        std::int64_t presence_bp;       // chance that a circuit carries the format at all
        std::int64_t seats_bp;          // auditorium size against the circuit's average
        std::int64_t preference_bp;     // share of the audience that would choose it, all else ideal
        std::int64_t uplift_bp;         // ticket price above standard, before market variation
        std::int64_t fit_bp[4];         // suitability per GenreGroup
        std::int64_t capture_bp;        // native camera rental, share of the production budget (0: not offered)
        std::int64_t licence_tickets;
        std::int64_t native_tickets;    // mastering cost for two hours of film
        std::int64_t convert_tickets;
        std::int64_t native_days;
        std::int64_t convert_days;
        std::int64_t extra_turnaround;  // minutes added to every show
        std::int64_t max_runtime;
        std::int64_t partner_teams;     // films a partner can master at once
    };
    const FormatRule& format_rule(std::size_t index) noexcept;
    /** kFormatCount when the code is unknown. */
    std::size_t format_index(const std::string& code) noexcept;

    // ------------------------------------------------------------ rules
    inline constexpr std::int64_t kReferenceRuntime = 120;
    inline constexpr std::int64_t kMaxPremiumShareBp = 6'000;    // of a film's audience, over all its premium formats
    inline constexpr std::int64_t kMaxPremiumScreensPct = 50;    // of a circuit's screens
    inline constexpr std::int64_t kMinScreensForPremium = 8;
    inline constexpr std::int64_t kUpliftVariationLo = 7'500, kUpliftVariationHi = 12'500;
    inline constexpr std::int64_t kAppetiteLo = 7'000, kAppetiteHi = 13'000;
    inline constexpr std::int64_t kSpreadLo = 6'000, kSpreadHi = 14'000;
    // Partner's presentation rating of a finished master, 0..10000.
    inline constexpr std::int64_t kNativeRating = 8'200, kNativeSpread = 900;
    inline constexpr std::int64_t kConversionRating = 6'000, kConversionSpread = 1'700;
    inline constexpr std::int64_t kMasteringRating = 7'400, kMasteringSpread = 1'200;
    inline constexpr std::int64_t kReworkGain = 500;
    // Chance that the partner sends the first master back.
    inline constexpr std::int64_t kNativeReworkBp = 800, kConversionReworkBp = 2'500, kMasteringReworkBp = 1'200;
    inline constexpr std::int64_t kReworkDays = 10;
    /** Premium viewers talk about the presentation: satisfaction moves by this share of (rating - neutral). */
    inline constexpr std::int64_t kNeutralRating = 6'500;
    inline constexpr std::int64_t kPresentationEffectPct = 20;
    /** Licences cost less for respected studios: 120% at reputation 0, 80% at 100. */
    inline constexpr std::int64_t licence_terms_bp(std::int64_t reputation) noexcept { return 12'000 - reputation * 4 / 10; }
    inline constexpr std::int64_t kPartnerCashTickets = 400'000;
    // NPC studios.
    inline constexpr std::int64_t kNpcMinFitBp = 6'000;
    inline constexpr std::int64_t kNpcMaxCostPct = 12;           // of the production budget
    inline constexpr std::int64_t kNpcCaptureMinRisk = 4'500;

    // ------------------------------------------------------------ data used by the theatrical market
    struct MarketFormat
    {
        std::int64_t price_bp = 10'000;
        std::int64_t appetite_bp = 0;
    };
    struct CircuitFormat
    {
        std::int64_t screens = 0;
        std::int64_t avg_seats = 0;
    };
    using FormatAmounts = std::array<std::int64_t, kFormatCount>;
    using MarketFormats = std::array<MarketFormat, kFormatCount>;
    using CircuitFormats = std::array<CircuitFormat, kFormatCount>;

    bool load_market_formats(persistence::sqlite::SqliteConnection& conn, std::map<std::int64_t, MarketFormats>& out, std::string* error_message);
    /** Premium screens per circuit in force on a day. */
    bool load_circuit_formats(persistence::sqlite::SqliteConnection& conn, std::int64_t day, std::map<std::int64_t, CircuitFormats>& out,
                              std::string* error_message);
    /** Presentation rating per format of each active run's approved masters (0 = no master). */
    bool load_run_masters(persistence::sqlite::SqliteConnection& conn, std::map<std::int64_t, FormatAmounts>& out, std::string* error_message);

    /** Share (bp) of a film's audience in a market whose first choice is each premium format. Index 0 stays 0. */
    FormatAmounts premium_preferences(const std::string& genre_code, const FormatAmounts& masters, const MarketFormats& market, const std::string& second_genre = {}) noexcept;
    /** How well a film of one or two genres suits a format (bp). */
    std::int64_t format_fit_bp(const FormatRule& rule, const std::string& genre_code, const std::string& second_genre) noexcept;

    // ------------------------------------------------------------ what a studio can order
    struct FormatOption
    {
        std::size_t index = 0;
        std::int64_t partner_id = 0;
        std::string partner_name;
        bool launched = false;
        std::int64_t launches_at = 0;
        std::int64_t fit_bp = 0;            // how well the genre suits the format
        std::int64_t audience_bp = 0;       // home-market audience expected to choose it
        std::int64_t home_screens = 0;
        std::int64_t home_price_bp = 10'000;
        // Native cameras (before the shoot).
        bool capture_offered = false;
        bool capture_ordered = false;
        bool can_capture = false;
        std::int64_t capture_minor = 0;
        std::string capture_reason;
        // Master (once the film is finished).
        std::string method;                 // native, conversion, mastering
        std::int64_t licence_minor = 0;
        std::int64_t mastering_minor = 0;
        std::int64_t starts_at = 0;
        std::int64_t ready_at = 0;
        bool can_order = false;
        std::string order_reason;
        std::string job_state;              // empty, active or approved
        std::int64_t job_due_at = 0;
        std::int64_t reworks = 0;
        std::int64_t rating = 0;            // approved masters only
    };
    struct FormatOptions
    {
        std::int64_t project_id = 0;
        std::string title;
        std::string stage;
        std::string genre;
        std::string currency;
        std::int64_t runtime = 0;           // 0 until the film is finished
        std::int64_t available_minor = 0;
        std::vector<FormatOption> formats;  // premium formats in catalogue order
    };
    /** Everything a studio may know about its project's premium options; used by the UI, the NPCs and the orders themselves. */
    bool format_options(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now,
                        FormatOptions& out, std::string* error_message);

    // ------------------------------------------------------------ operations
    /** Rents a format's cameras before the shoot starts. */
    OpResult op_order_capture(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::string& format_code);
    /** Signs the licence and orders the premium master of a finished film. */
    OpResult op_order_mastering(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::string& format_code);

    /** NPC choices, through the same actions as the player's. */
    bool npc_order_capture(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite, std::string* error_message);
    bool npc_order_masters(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t risk_appetite, std::string* error_message);

    bool handle_mastering_due(EventContext& ctx, std::string* error_message);
    bool handle_format_network(EventContext& ctx, std::string* error_message);
    void register_format_handlers(CareerCalendar& calendar);

    /** Premium screens a circuit of `circuit_screens` runs in a format in a year (0 before launch or when it does not carry it). */
    std::int64_t network_screens(std::uint32_t seed, std::int64_t circuit_id, std::int64_t circuit_screens, std::size_t format, std::int64_t year) noexcept;

    /** Idempotent upgrade and new-career step: rule version, partners, market prices, premium screens and the yearly review. */
    bool ensure_premium_formats(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
