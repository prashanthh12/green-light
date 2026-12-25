#ifndef GREENLIGHT_APPLICATION_CAREER_AWARDS_H
#define GREENLIGHT_APPLICATION_CAREER_AWARDS_H

#include "career_calendar.h"
#include "studio_operations.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * T6.4 awards and festivals (rule t6-awards-1, ADR 0010). Every value is PROVISIONAL.
 *
 * Bodies, one edition a year each:
 *   - national: one per market, judging films released there in a calendar year;
 *   - international: one for the whole world (worlds with 2+ markets), judging
 *     films released in at least two markets during the year;
 *   - festivals: up to three, hosted in the largest markets, judging finished
 *     films that have not opened anywhere yet (a world premiere).
 *
 * Entries: only films their studio entered are judged. Entering costs a fee;
 * for awards a studio may also spend on a campaign, which buys a bounded,
 * saturating bonus with the jury. The player enters through the studio
 * command `enter_award`; NPC studios decide by the same public rule when
 * entries close. Budget and studio size otherwise count for nothing.
 *
 * Calendar per edition (all scopes):
 *   awards.reminder     mail to the player if a film could still be entered
 *   awards.entries      NPC entries; entries close
 *   awards.nominations  the jury scores every entered film (awards: and its
 *                       credited people); the top ones are stored as
 *                       nominations (festivals: the competition lineup) and the
 *                       next edition opens
 *   awards.ceremony     a final vote stores one winner per category, pays the
 *                       prize and applies reputation, popularity and (festivals)
 *                       buzz for the film's release
 *
 * Nothing that was stored is ever changed: watching, skipping or replaying a
 * ceremony only reads stored results.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleAwards = 19;
    inline constexpr const char* kAwardsVersion = "t6-awards-1";

    inline constexpr const char* kEventAwardReminder = "awards.reminder";
    inline constexpr const char* kEventAwardEntries = "awards.entries";
    inline constexpr const char* kEventAwardNominations = "awards.nominations";
    inline constexpr const char* kEventAwardCeremony = "awards.ceremony";
    inline constexpr std::int32_t kPriorityAwards = 400;

    // ---------------------------------------------------------------- calendar
    // National: reminder 2 Jan 09:00, entries close 12 Jan 18:00, nominations
    // from 20 Jan 10:00 (+2 days per body), ceremony from 21 Feb 20:00 (+3 days).
    inline constexpr std::uint32_t kReminderDayOfJanuary = 2U;
    inline constexpr std::uint32_t kEntriesCloseDayOfJanuary = 12U;
    inline constexpr std::uint32_t kNominationsDayOfJanuary = 20U;
    inline constexpr std::uint32_t kCeremonyDayOfFebruary = 21U;
    inline constexpr std::int64_t kReminderHour = 9;
    inline constexpr std::int64_t kEntriesHour = 18;
    inline constexpr std::int64_t kNominationsHour = 10;
    inline constexpr std::int64_t kCeremonyHour = 20;
    inline constexpr std::int64_t kStaggerSlots = 6;
    // International: nominations 6 Feb, ceremony 18 Mar (after every national ceremony).
    inline constexpr std::uint32_t kIntlNominationsDayOfFebruary = 6U;
    inline constexpr std::uint32_t kIntlCeremonyDayOfMarch = 18U;
    // Festivals: opening day per slot; entries close 35 days before, the lineup
    // 21 days before, the reminder 21 days before entries close, prizes after 9 days.
    inline constexpr std::int64_t kFestivalSlots = 3;
    inline constexpr std::int64_t kFestivalEntriesDaysBefore = 35;
    inline constexpr std::int64_t kFestivalLineupDaysBefore = 21;
    inline constexpr std::int64_t kFestivalReminderDaysBefore = 21;
    inline constexpr std::int64_t kFestivalDays = 9;
    inline constexpr std::int64_t kFestivalEligibleDays = 365; // finished within the year before entries close
    inline constexpr std::int64_t kNpcFestivalWaitDays = 91;   // T6.11: a rival holds a finished film this long for a festival's opening

    // ---------------------------------------------------------------- judging
    inline constexpr std::int64_t kMaxNominees = 5;
    inline constexpr std::int64_t kFestivalLineup = 8;
    inline constexpr std::int64_t kMinEligibleFilms = 3;     // fewer entered films: not held that year
    inline constexpr std::int64_t kFilmAudienceWeightPct = 30;
    inline constexpr std::int64_t kCraftAudienceWeightPct = 15;
    inline constexpr std::int64_t kTasteNeutralAffinity = 6500;
    inline constexpr std::int64_t kTasteDivisor = 10;          // (affinity - 6500) / 10: -350 .. +350
    inline constexpr std::int64_t kNominationNoise = 300;      // jury disagreement at nominations
    inline constexpr std::int64_t kFinalVoteNoise = 250;       // and again in the final vote
    inline constexpr std::int64_t kMinInternationalMarkets = 2;

    // ---------------------------------------------------------------- entries and campaigns
    // Fees and campaign scale in tickets of the entering studio's home market.
    inline constexpr std::int64_t kNationalEntryTickets = 400;
    inline constexpr std::int64_t kInternationalEntryTickets = 800;
    inline constexpr std::int64_t kFestivalEntryTickets = 300;
    inline constexpr std::int64_t kCampaignMaxBonus = 300;            // jury points, never more
    inline constexpr std::int64_t kAwardCampaignHalfTickets = 15000;
    inline constexpr std::int64_t kMaxCampaignTickets = 200000;
    // NPC rule (public inputs only): enter a film whose word of mouth in the
    // market is at least 55.00, or the studio's best film of the edition; spend
    // on a campaign when it is at least 65.00, up to 2% of available cash.
    inline constexpr std::int64_t kNpcEntryMinAudience = 5500;
    inline constexpr std::int64_t kNpcCampaignMinAudience = 6500;
    inline constexpr std::int64_t kNpcCampaignCashPct = 2;
    inline constexpr std::int64_t kNpcCampaignMaxTickets = 12000;

    // ---------------------------------------------------------------- effects
    // National (in the award's market).
    inline constexpr std::int64_t kReputationPerNomination = 10;
    inline constexpr std::int64_t kReputationBestFilmWin = 150;
    inline constexpr std::int64_t kReputationCraftWin = 50;
    inline constexpr std::int64_t kPopularityPerNomination = 40;
    inline constexpr std::int64_t kPopularityPerWin = 150;
    // International (popularity in every market where the film played).
    inline constexpr std::int64_t kIntlReputationPerNomination = 15;
    inline constexpr std::int64_t kIntlReputationBestFilmWin = 250;
    inline constexpr std::int64_t kIntlReputationCraftWin = 80;
    inline constexpr std::int64_t kIntlPopularityPerNomination = 60;
    inline constexpr std::int64_t kIntlPopularityPerWin = 200;
    // Festivals (popularity of the director in the host market; buzz everywhere).
    inline constexpr std::int64_t kFestivalReputationSelection = 5;
    inline constexpr std::int64_t kFestivalReputationGrandPrize = 120;
    inline constexpr std::int64_t kFestivalReputationJuryPrize = 60;
    inline constexpr std::int64_t kFestivalPopularitySelection = 30;
    inline constexpr std::int64_t kFestivalPopularityPrize = 120;
    inline constexpr std::int64_t kBuzzSelectionHost = 600;   // awareness; anticipation is two thirds
    inline constexpr std::int64_t kBuzzSelectionAbroad = 250;
    inline constexpr std::int64_t kBuzzGrandPrizeHost = 1200;
    inline constexpr std::int64_t kBuzzGrandPrizeAbroad = 500;
    // Prize money in tickets of the producer's home market.
    inline constexpr std::int64_t kPrizeBestFilmTickets = 20000;
    inline constexpr std::int64_t kPrizeCategoryTickets = 5000;
    inline constexpr std::int64_t kIntlPrizeMultiplier = 2;
    inline constexpr std::int64_t kPrizeGrandPrizeTickets = 15000;
    inline constexpr std::int64_t kPrizeJuryPrizeTickets = 6000;

    struct AwardSchedule
    {
        std::int64_t eligible_from = 0;
        std::int64_t eligible_until = 0;
        std::int64_t reminder_at = 0;
        std::int64_t entries_close_at = 0;
        std::int64_t nominations_at = 0;
        std::int64_t opens_at = 0;  // festivals only
        std::int64_t ceremony_at = 0;
    };

    /** National edition for `year` for the body at position `body_index` (market order). */
    AwardSchedule award_schedule(std::int32_t year, std::int64_t body_index) noexcept;
    /** The international edition for `year`. */
    AwardSchedule international_schedule(std::int32_t year) noexcept;
    /** The festival in season slot `slot` (0..2) held in `year`. */
    AwardSchedule festival_schedule(std::int32_t year, std::int64_t slot) noexcept;

    bool handle_award_reminder(EventContext& ctx, std::string* error_message);
    bool handle_award_entries(EventContext& ctx, std::string* error_message);
    bool handle_award_nominations(EventContext& ctx, std::string* error_message);
    bool handle_award_ceremony(EventContext& ctx, std::string* error_message);
    void register_award_handlers(CareerCalendar& calendar);

    /**
     * Enters `movie_id` (the actor's film) in an open edition before entries
     * close: pays the entry fee and, for awards, `campaign_minor` (0 for none;
     * festivals take no campaign). Same validation for the player and NPCs.
     */
    OpResult op_enter_award(StudioContext& ctx, std::int64_t actor, std::int64_t award_event_id, std::int64_t movie_id,
                            std::int64_t campaign_minor);

    /**
     * T6.11: before a rival plans the opening of a finished film. A film entered at a
     * festival, or one its studio enters now (the more it cares about quality, the more
     * often), opens in cinemas only after closing night: `not_before` is that evening,
     * 0 when no festival is in the way.
     */
    bool npc_premiere(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, std::int64_t& not_before, std::string* error_message);

    struct AwardEntryOption
    {
        std::int64_t movie_id = 0;
        std::string title;
        bool entered = false;
        std::int64_t campaign_minor = 0;
        std::string blocked;  // why it cannot be entered (empty: it can)
    };

    /** What the player may enter in an edition, priced in the player's currency (read-only). */
    struct AwardEntryOptions
    {
        std::int64_t award_event_id = 0;
        bool open = false;
        std::int64_t entries_close_at = 0;
        bool campaigns_allowed = false;
        std::string currency;
        std::int64_t fee_minor = 0;
        std::int64_t campaign_half_minor = 0;
        std::int64_t campaign_max_minor = 0;
        std::int64_t campaign_max_bonus = 0;
        std::vector<AwardEntryOption> films;
    };

    bool award_entry_options(persistence::sqlite::SqliteConnection& conn, std::int64_t player, std::int64_t now, std::int64_t award_event_id,
                             AwardEntryOptions& out, std::string* error_message);

    /** Jury bonus bought by a campaign of `campaign_minor` against a half-saturation amount. */
    std::int64_t campaign_bonus(std::int64_t campaign_minor, std::int64_t half_saturation_minor) noexcept;

    /**
     * Idempotent upgrade and last step of career creation: the awards rule
     * version, the bodies, an open edition per body and its pending calendar
     * events. Runs its own transaction.
     */
    bool ensure_awards(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
