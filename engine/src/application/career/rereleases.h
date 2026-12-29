#ifndef GREENLIGHT_APPLICATION_CAREER_RERELEASES_H
#define GREENLIGHT_APPLICATION_CAREER_RERELEASES_H

#include "release_operations.h"
#include "studio_operations.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T6.5 re-releases and legacy (ADR 0015). Every value here is PROVISIONAL.
 *
 * A film whose first run is over can return to cinemas. Each return is a
 * separate release run with its own contracts, tickets, settlements and costs,
 * so the figures of the first run never change and the lifetime total of a
 * film is always the sum of its runs. How many people come again depends on
 * public facts only: how well the film is known and liked, and whether there
 * is a reason to see it now, such as an anniversary, a sequel, an award, a
 * restored print or a scene that suddenly everybody shares. A film without a
 * reason draws few people, and one that returns too often draws fewer each
 * time.
 *
 * A return is not judged again: it moves neither the studio's reputation nor
 * anyone's popularity, and it cannot enter awards.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleRereleases = 24;
    inline constexpr const char* kRereleasesVersion = "t6-rereleases-1";

    inline constexpr const char* kEventEditionDue = "legacy.edition_due";
    inline constexpr const char* kEventLegacyMonthly = "legacy.monthly";
    inline constexpr const char* kEventProposalLapse = "legacy.proposal_lapse";
    inline constexpr std::int32_t kPriorityEditionDue = 112;   // before the daily theatrical market
    inline constexpr std::int32_t kPriorityLegacyMonthly = 160; // after the studios' monthly review
    inline constexpr std::int32_t kPriorityProposalLapse = 205;

    // ------------------------------------------------------------ the run
    inline constexpr std::int64_t kReturnWeeks = 6;            // longest run of a returning film
    inline constexpr std::int64_t kMarathonWeeks = 2;
    inline constexpr std::int64_t kReturnDecayBp = 3'500;      // curiosity lost every week, whatever people say about the film
    inline constexpr std::int64_t kReturnWomWeight = 200'000;  // the opinion of a known film hardly moves
    /** Other films are expected to be as popular as in these days, but never to leave less than a tenth of the audience. */
    inline constexpr std::int64_t kLatelyDays = 182, kMostShareLately = 9'000;
    /** Distributors advertise a return half as much as a premiere. */
    inline constexpr std::int64_t return_push_awareness(std::int64_t reputation) noexcept { return release_push_awareness(reputation) / 2; }
    /** Distributors expect little of a return: a fifth of what they ask of a new film. */
    inline constexpr std::int64_t return_min_share_bp(std::int64_t reputation, bool realistic = false) noexcept { return distributor_min_share_bp(reputation, realistic) / 5; }
    inline constexpr std::int64_t kHistoryRunDays = 56;        // assumed length of runs from before the career

    // ------------------------------------------------------------ interest (bp of the interest in a new film)
    inline constexpr std::int64_t kInterestMin = 100, kInterestMax = 8'500;
    inline constexpr std::int64_t kInterestClassic = 300;      // people who would come any day
    inline constexpr std::int64_t kInterestNewHere = 2'500, kInterestNewHereFade = 150, kInterestNewHereMin = 900; // a market that never showed it
    inline constexpr std::int64_t kInterestNostalgiaYear = 40, kNostalgiaYears = 25;
    inline constexpr std::int64_t kInterestAnniversary = 1'200, kInterestJubilee = 1'800;
    inline constexpr std::int64_t kAnniversaryDays = 60;
    inline constexpr std::int64_t kInterestSequel = 1'500, kSequelBeforeDays = 84, kSequelAfterDays = 56;
    inline constexpr std::int64_t kInterestBestFilm = 1'500, kInterestAward = 700, kAwardDays = 365;
    inline constexpr std::int64_t kViralMin = 600, kViralMax = 2'000, kViralDays = 120; // career_queries.cpp knows the days too
    inline constexpr std::int64_t kInterestRestored = 400, kInterestDirectorsCut = 600, kInterestPremium = 300;
    inline constexpr std::int64_t kInterestMarathon = 500;
    inline constexpr std::int64_t kSeenAgainLoss = 900, kSeenAgainDays = 1'825;
    inline constexpr std::int64_t kRestDays = 180;             // after the last cinema run before a film can return to a market
    inline constexpr std::int64_t kRestedDays = 730;           // and before nobody finds it too soon
    /** How warmly people remember a film (bp), from its audience score. */
    inline constexpr std::int64_t liking_bp(std::int64_t audience) noexcept
    {
        const std::int64_t v = (audience - 4'500) * 10'000 / 4'000;
        return v < 0 ? 0 : (v > 10'000 ? 10'000 : v);
    }
    /** Even a film few people liked has some who will celebrate it. */
    inline constexpr std::int64_t kMinWarmthBp = 3'000;

    // ------------------------------------------------------------ costs (tickets of the paying studio's home market)
    inline constexpr std::int64_t kPrepareBaseTickets = 1'000;  // new prints, posters and trailers for one market
    inline constexpr std::int64_t kPreparePer100 = 40;         // and for every 100 people expected: more cinemas need more prints
    /** Never more than it takes to fill the market: the base and this for every million tickets sold there in a year. */
    inline constexpr std::int64_t kPreparePerMillion = 120;
    inline constexpr std::int64_t kPrepareMaxTickets = 80'000;
    inline constexpr std::int64_t kMarathonPreparePct = 60;    // films shown together share their posters

    // ------------------------------------------------------------ editions
    enum class EditionKind : std::uint8_t
    {
        Restoration = 0,
        DirectorsCut = 1,
        Dub = 2
    };
    inline constexpr EditionKind kAllEditions[] = {EditionKind::Restoration, EditionKind::DirectorsCut, EditionKind::Dub};
    const char* edition_code(EditionKind kind) noexcept;
    const char* edition_name(EditionKind kind) noexcept;
    bool parse_edition(const std::string& code, EditionKind& out) noexcept;

    inline constexpr std::int64_t kRestoreYears = 10;          // a younger print needs no restoring
    inline constexpr std::int64_t kPremiumRestoreYears = 20;   // an older film is mastered for premium screens from a restored print only
    inline constexpr std::int64_t kRestoreTickets = 6'000, kRestoreDays = 60;   // for two hours of film
    inline constexpr std::int64_t kRestoredRating = 8'600, kRestoredSpread = 600;
    inline constexpr std::int64_t kCutTickets = 5'000, kCutDays = 45, kCutFeePct = 20; // of what the director asks for a new film
    inline constexpr std::int64_t kCutLengthLo = 5, kCutLengthHi = 15;                 // percent of new scenes
    inline constexpr std::int64_t kCutChangeLo = -500, kCutChangeHi = 1'100;           // what they do to the film
    // Price, time and use of a dub as rule 24 wrote them down; since ADR 0038 dubbing.h decides.
    inline constexpr std::int64_t kDubTickets = 3'000, kDubDays = 30;
    inline constexpr std::int64_t kDubRating = 7'000, kDubSpread = 1'000;
    inline constexpr std::int64_t kDubbedLanguageBp = 8'000;   // instead of 45% with subtitles
    /** How a print from the opening year looks today: prints fade from their tenth year. */
    inline constexpr std::int64_t print_rating_after(std::int64_t years) noexcept
    {
        const std::int64_t v = 6'500 - (years > kRestoreYears ? (years - kRestoreYears) * 100 : 0);
        return v < 3'500 ? 3'500 : v;
    }

    // ------------------------------------------------------------ proposals, moments and rivals
    inline constexpr std::int64_t kProposalDays = 21;          // to answer
    inline constexpr std::int64_t kProposalLeadDays = 42;      // from the proposal to the opening, at least
    inline constexpr std::int64_t kProposalPct = 35;           // chance a month and market that a distributor asks for a film
    inline constexpr std::int64_t kProposalMinInterest = 1'200;
    inline constexpr std::int64_t kProposalRestDays = 730;     // before the same film is asked for again in the same market
    inline constexpr std::int64_t kViralChanceBp = 150;        // a month for every studio with an older, liked film
    inline constexpr std::int64_t kViralMinYears = 2, kViralMinScore = 60;
    inline constexpr std::int64_t kNpcReturnPct = 8, kNpcRestorePct = 4, kNpcMarathonPct = 25;
    inline constexpr std::int64_t kNpcReturnRestDays = 300;
    inline constexpr std::int64_t kNpcMinEarningsBp = 12'000;  // expected receipts against the cost of the return

    inline constexpr std::int64_t kMinMarathonFilms = 2, kMaxMarathonFilms = 4;
    inline constexpr std::size_t kMaxMarathonName = 60;

    // ------------------------------------------------------------ what a studio may know before it decides
    struct InterestReason
    {
        std::string code;      // rerelease_reason.reason
        std::int64_t interest_bp = 0;
        std::string detail;    // a sentence for the player
    };
    struct ReturnRequest
    {
        std::int64_t movie_id = 0;
        std::int64_t version_id = 0;             // 0: the best print there is
        std::int64_t release_at = 0;
        std::vector<std::int64_t> marathon;      // all films shown together, this one included; empty for a single film
    };
    struct RereleaseOutlook
    {
        struct Distributor
        {
            std::int64_t id = 0;
            std::string name;
            std::int64_t reputation = 0;
            bool accepts = false;
            std::int64_t admissions = 0;         // expected with this partner's advertising
            std::int64_t cost_minor = 0;         // prints and posters for as many cinemas as that takes
            std::int64_t earns_minor = 0;        // about what the producer receives from it (under the approved split of tickets)
            std::string reason;
        };
        struct Market
        {
            std::int64_t market_id = 0;
            std::string name;
            bool shown_before = false;
            std::int64_t interest_bp = 0;
            std::vector<InterestReason> reasons; // they add up to the interest
            std::string problem;                 // why the film cannot open here on that day
            bool dubbed = false;
            bool foreign = false;
            std::vector<Distributor> distributors;
        };
        std::int64_t movie_id = 0;
        std::string title;
        std::int64_t version_id = 0;
        std::string edition;                     // original, restored or directors_cut
        std::int64_t runtime = 0;
        std::int64_t print_rating = 0;
        std::int64_t weeks = kReturnWeeks;
        std::string currency;
        std::int64_t available_minor = 0;
        std::string problem;                     // why the film cannot return at all
        std::vector<Market> markets;
    };
    /** Prospects of one film in every market with cinemas; the same facts decide what happens. */
    bool rerelease_outlook(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, const ReturnRequest& request, std::int64_t now, RereleaseOutlook& out,
                           std::string* error_message);

    struct EditionOption
    {
        EditionKind kind = EditionKind::Restoration;
        std::string language_code;               // of a dub; otherwise the film's own
        std::string name;
        std::string state;                       // empty, active or done
        bool can_order = false;
        std::string reason;                      // why not
        std::int64_t cost_minor = 0;
        std::int64_t ready_at = 0;
        std::int64_t rating = 0;                 // once done
    };
    struct EditionOptions
    {
        std::int64_t movie_id = 0;
        std::string title;
        std::string currency;
        std::int64_t available_minor = 0;
        std::vector<EditionOption> editions;
    };
    bool edition_options(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t movie_id, std::int64_t now, EditionOptions& out,
                         std::string* error_message);

    // ------------------------------------------------------------ operations
    OpResult op_order_edition(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, const std::string& kind, const std::string& language);
    OpResult op_plan_rerelease(StudioContext& ctx, std::int64_t actor, std::int64_t movie_id, std::int64_t version_id, std::int64_t release_at,
                               const std::vector<DistributionAssignment>& assignments);
    OpResult op_plan_marathon(StudioContext& ctx, std::int64_t actor, const std::string& name, const std::vector<std::int64_t>& movies, std::int64_t release_at,
                              const std::vector<DistributionAssignment>& assignments);
    OpResult op_accept_rerelease(StudioContext& ctx, std::int64_t actor, std::int64_t proposal_id);
    OpResult op_decline_rerelease(StudioContext& ctx, std::int64_t actor, std::int64_t proposal_id);

    // ------------------------------------------------------------ used by the theatrical market
    /** Pays for prints and posters from the money set aside, when bookings open. */
    bool pay_rerelease(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, const std::string& title, std::int64_t now, std::string* error_message);
    /** Pays a partner's advance back from what a settlement just brought the producer. */
    bool repay_advance(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t receipts_minor, const std::string& key, std::int64_t now,
                       std::string* error_message);
    /** Frees the money set aside for a return that was withdrawn. */
    bool rerelease_withdrawn(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t now, std::string* error_message);
    /** What the producer spent on a return: its preparation, and work on the film and advertising since the run before. */
    bool rerelease_costs(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t& out, std::string* error_message);
    /** Admissions of this return and over the film's whole life, in words. */
    bool rerelease_report(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::string& out, std::string* error_message);

    /** The film's theatrical version; films from before the career get their record on first use. */
    bool theatrical_version(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t& out, std::string* error_message);

    /** NPC studios bring back, restore and show together what they own, through the same actions as the player. */
    bool npc_rereleases(StudioContext& ctx, std::int64_t company_id, std::string* error_message);

    void register_rerelease_handlers(CareerCalendar& calendar);
    /** Idempotent upgrade and new-career step: the rule version and the monthly event. */
    bool ensure_rereleases(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
