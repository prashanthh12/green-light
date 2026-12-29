#ifndef GREENLIGHT_APPLICATION_CAREER_RELEASE_RULES_H
#define GREENLIGHT_APPLICATION_CAREER_RELEASE_RULES_H

#include <cstdint>

/**
 * T4 distribution, exhibition, CineBook and box office rules (ADR 0008).
 *
 * Every value here is PROVISIONAL: a first guess, tuned only far enough to
 * produce flops, hits and sleepers from the same rules. The exception is the
 * split of the ticket money: the owner approved it on 2026-12-28 (ADR 0040).
 * After ticket tax the cinemas keep 45%, the distributor 5% and the studio
 * 50%, in every week of a run. No 70%/50% or other illustrative percentage
 * from the design discussions is implemented.
 */
namespace greenlight::application::career
{
    // ------------------------------------------------------------ rule versions
    inline constexpr std::int64_t kRuleExhibition = 14;
    inline constexpr std::int64_t kRuleDemand = 15;
    inline constexpr std::int64_t kRuleSettlement = 42; // the same shares as rule 16, which was only a test and still stands in older careers
    inline constexpr std::int64_t kRuleRelease = 17;
    inline constexpr std::int64_t kRuleEvents = 26; // replaces the way kRuleDemand shares out an audience

    inline constexpr const char* kExhibitionVersion = "t4-exh-1";
    inline constexpr const char* kDemandVersion = "t4-demand-1";
    inline constexpr const char* kEventsVersion = "t6-demand-2";
    inline constexpr const char* kSettlementPolicyCode = "fixed_45_5_50";
    inline constexpr const char* kReleaseVersion = "t4-release-1";

    // ------------------------------------------------------------ events
    inline constexpr const char* kEventReleaseDaily = "release.daily";
    inline constexpr std::int32_t kPriorityReleaseDaily = 120; // before the monthly review on the 1st

    // ------------------------------------------------------------ calendar
    inline constexpr std::uint32_t kWeekdayMonday = 0U;
    inline constexpr std::uint32_t kWeekdayThursday = 3U;
    inline constexpr std::uint32_t kWeekdayFriday = 4U;
    /** Weekday weights (Mon..Sun), averaging 10000. */
    inline constexpr std::int64_t kWeekdayBp[7] = {6500, 7000, 6500, 7000, 11500, 15500, 16000};

    // ------------------------------------------------------------ release planning
    inline constexpr std::int64_t kMinReleaseLeadDays = 14;   // plan at least two weeks ahead
    inline constexpr std::int64_t kMaxReleaseLeadDays = 365;
    inline constexpr std::int64_t kBookingWindowDays = 7;     // CineBook opens a week before release
    inline constexpr std::int64_t kLiveWindowDaysAfter = 3;   // hourly tracking until the end of the opening weekend
    inline constexpr std::int64_t kHourlyRetentionDays = 14;  // older hourly rows roll up into booking_day
    inline constexpr std::int64_t kMaxRunWeeks = 16;
    inline constexpr std::int64_t kNpcReleaseLeadDays = 28;
    inline constexpr std::int64_t kNpcMaxReleasesPerDay = 2;  // NPCs avoid crowded opening days at home

    // ------------------------------------------------------------ exhibition network
    inline constexpr std::int64_t kAdmissionsPerScreenYear = 100'000; // sized each market's screens before they were real (ADR 0023)
    inline constexpr std::int64_t kScreensPerVenueLo = 3, kScreensPerVenueHi = 10;
    inline constexpr std::int64_t kSeatsPerScreenLo = 110, kSeatsPerScreenHi = 280;
    inline constexpr std::int64_t kSlotMinutes = 180;          // five daily slots, 09:00-24:00
    inline constexpr std::int64_t kSlotsPerScreen = 5;
    inline constexpr std::int64_t kLongSlotMinutes = 225;      // four slots for long films
    inline constexpr std::int64_t kLongSlotsPerScreen = 4;
    inline constexpr std::int64_t kTurnaroundMinutes = 20;
    inline constexpr std::int64_t kMaxRuntimeMinutes = kLongSlotMinutes - kTurnaroundMinutes;

    // Programme: screens follow forecast demand with headroom, within caps.
    inline constexpr std::int64_t kScreenHeadroomBp = 16'000;  // 1.6x the forecast share of screen-time
    inline constexpr std::int64_t kMaxScreensPerFilmBp = 5'000; // one film takes at most half a circuit
    inline constexpr std::int64_t kMaxTrackedScreensBp = 7'000; // the rest of the programme is unsimulated
    inline constexpr std::int64_t kMinOccupancyToBookBp = 500;  // below 5% forecast occupancy a circuit drops the film

    // ------------------------------------------------------------ distributors
    inline constexpr std::int64_t kRealisticMinShare = 4; // times as much since ADR 0019, where every film has a larger share
    /** A distributor declines films whose forecast opening share (bp of the market pool) is below this. */
    inline constexpr std::int64_t distributor_min_share_bp(std::int64_t reputation, bool realistic = false) noexcept
    {
        return reputation <= 3000 ? 0 : (reputation - 3000) / 40 * (realistic ? kRealisticMinShare : 1);
    }
    /** Release push: in-cinema trailers and posters raise awareness to at least this at booking open. */
    inline constexpr std::int64_t release_push_awareness(std::int64_t reputation) noexcept
    {
        return 2500 + reputation / 4;
    }

    // ------------------------------------------------------------ demand (integer, 0..10000 scales)
    inline constexpr std::int64_t kBackgroundAttractionBase = 500'000'000; // unsimulated films and outings
    inline constexpr std::int64_t kBackgroundReferenceAdmissions = 1'470'000'000; // scales B by sqrt(market size)
    inline constexpr std::int64_t kTrackedCompetitionX = 3;     // tracked films compete harder with each other
    // Since ADR 0019 (t6-demand-2) the films of this world are a realistic part of what people go to see, so everything else
    // pulls less, and films next to each other share an audience by what they pull. Event films pull in people who would have
    // stayed at home: the better known and liked they are, the more.
    inline constexpr std::int64_t kBackgroundShare = 20;       // the pull of everything else is divided by this
    inline constexpr std::int64_t kRivalWeight = 1;            // how much of another film's pull counts against this one
    inline constexpr std::int64_t kEventDraw = 4;              // times its own attraction, for a perfect film of full scale
    inline constexpr std::int64_t kEventCrowdingPct = 50;      // how much of that extra pull is felt by the other films
    inline constexpr std::int64_t kMostPeoplePct = 40;         // of a country can be won for one film, and never more than
    inline constexpr std::int64_t kMostPeopleOfYear = 5;       // a fifth of the tickets sold there in a year
    inline constexpr std::int64_t kEventMinScaleBp = 5'000;     // from here on a film opens worldwide as an event
    inline constexpr std::int64_t kForeignSizeBp = 12'500;      // abroad a film counts as the class its budget comes near to there
    inline constexpr std::int64_t kSmallCountryTickets = 300'000'000; // a year; at home in smaller countries a film counts as one class larger, up to High
    inline constexpr std::int64_t kForeignEventBp = 7'500;      // dubbed everywhere from the first day
    inline constexpr const char* kWorldLanguage = "eng";        // people everywhere are used to films in it
    inline constexpr std::int64_t kNotEnglishBp = 5'000;     // films in any other language win this much of a foreign audience
    inline constexpr std::int64_t kEventPushAwareness = 2'500;  // what a distributor adds to its usual push
    inline constexpr std::int64_t kDefaultAnticipation = 2500;  // unannounced films
    inline constexpr std::int64_t kForeignLanguageBp = 4500;    // subtitled audiences
    inline constexpr std::int64_t kWeightAnticipationPct = 40, kWeightStarPct = 35, kWeightGenrePct = 25;
    inline constexpr std::int64_t kPostWeightWomPct = 45, kPostWeightStarPct = 30, kPostWeightGenrePct = 25;
    inline constexpr std::int64_t kWomPriorWeight = 50'000;     // admissions before word of mouth dominates
    inline constexpr std::int64_t kWomWeightCap = 500'000;
    inline constexpr std::int64_t kSatisfactionNoise = 600;
    /** People told per admission: delighted audiences talk, disappointed ones mostly do not. */
    inline constexpr std::int64_t awareness_reach_per_admission(std::int64_t wom) noexcept
    {
        return 5 + (wom > 5000 ? (wom - 5000) / 100 : 0);
    }
    inline constexpr std::int64_t kAwarenessDecayBpPerDay = 50;    // after the second week
    inline constexpr std::int64_t kNoShowBp = 200;                 // paid tickets not attended
    inline constexpr std::int64_t kCancelBp = 150;                 // advance bookings refunded the day before
    /** Cumulative share of a show day's demand booked by the end of a day `days_ahead` before it. */
    inline constexpr std::int64_t kCumulativeAdvanceBp[8] = {10000, 5000, 3500, 2500, 1800, 1200, 600, 300};
    /** Intraday booking curve (00:00..23:00), summing to 10000. */
    inline constexpr std::int64_t kHourBp[24] = {60,  30,  20,  20,  20,  40,  120, 250, 400, 500, 560, 600,
                                                 650, 600, 560, 560, 600, 700, 820, 860, 760, 600, 400, 270};

    /** Weekly novelty decay (bp), slowed by strong word of mouth and sped up by poor. */
    inline constexpr std::int64_t novelty_decay_bp(std::int64_t wom) noexcept
    {
        const std::int64_t d = 2800 - (wom - 5000) * 2 / 5;
        return d < 800 ? 800 : (d > 4500 ? 4500 : d);
    }
    /** Repeat viewing for films people love. */
    inline constexpr std::int64_t repeat_viewing_bp(std::int64_t wom) noexcept
    {
        return 10000 + (wom > 7000 ? (wom - 7000) * 2 / 3 : 0);
    }

    // ------------------------------------------------------------ settlement (approved by the owner, ADR 0040)
    inline constexpr std::int64_t kExhibitorBp = 4500;  // of net receipts
    inline constexpr std::int64_t kDistributorBp = 500; // of net receipts; producer receives the remainder

    // ------------------------------------------------------------ verdicts (producer receipts / costs)
    inline constexpr std::int64_t kVerdictBlockbusterBp = 30'000;
    inline constexpr std::int64_t kVerdictHitBp = 15'000;
    inline constexpr std::int64_t kVerdictAverageBp = 10'000;
    inline constexpr std::int64_t kVerdictFlopBp = 5'000;
}

#endif
