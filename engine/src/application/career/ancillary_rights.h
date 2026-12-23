#ifndef GREENLIGHT_APPLICATION_CAREER_ANCILLARY_RIGHTS_H
#define GREENLIGHT_APPLICATION_CAREER_ANCILLARY_RIGHTS_H

#include "studio_operations.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T6.2 television, music, remake and merchandise rights (ADR 0013). Every
 * value here is PROVISIONAL.
 *
 * Four separate rights in a finished film, each licensed for a limited time and
 * always exclusively; the producer keeps the film:
 *
 *  - television: one network, its market, a fixed fee for repeated airings;
 *  - music: one record label, worldwide, an advance against a royalty;
 *  - merchandise: one goods company, chosen markets, a guarantee against a royalty;
 *  - remake: one studio of another language, a fixed fee, and a last date to
 *    greenlight the new film. The player can sell these rights and buy them.
 *
 * Talks work as they do for streaming: immutable offers in turn, at most three
 * from either side, then a final one. Every side, the player, NPC studios and
 * the buyers, uses the same operations. Buyers judge a film from public facts
 * only; what audiences then do follows the film itself, so a royalty is a bet
 * on the film and an advance is not.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleAncillary = 22;
    inline constexpr const char* kAncillaryVersion = "t6-ancillary-1";

    enum class RightsKind : std::uint8_t
    {
        Satellite = 0,
        Music = 1,
        Remake = 2,
        Merchandise = 3
    };
    inline constexpr RightsKind kAllRights[] = {RightsKind::Satellite, RightsKind::Music, RightsKind::Remake, RightsKind::Merchandise};
    const char* rights_kind_code(RightsKind kind) noexcept; // satellite, music, remake, merchandise
    const char* rights_kind_name(RightsKind kind) noexcept; // "television rights", ...
    bool parse_rights_kind(const std::string& code, RightsKind& out) noexcept;
    inline constexpr bool pays_royalty(RightsKind kind) noexcept { return kind == RightsKind::Music || kind == RightsKind::Merchandise; }

    // ------------------------------------------------------------ events
    inline constexpr const char* kEventRightsTurn = "ancillary.turn";       // subject: talk
    inline constexpr const char* kEventRightsLapse = "ancillary.lapse";     // subject: talk
    inline constexpr const char* kEventRightsStart = "ancillary.starts";    // subject: grant
    inline constexpr const char* kEventRightsEnd = "ancillary.ends";        // subject: grant
    inline constexpr const char* kEventRightsPayment = "ancillary.payment"; // subject: payment
    inline constexpr const char* kEventTvAiring = "ancillary.airing";       // subject: grant
    inline constexpr const char* kEventRemakeNews = "ancillary.remake";     // subject: grant; the player's film is being remade
    inline constexpr const char* kEventRightsMonth = "ancillary.monthly";   // statements, buyers' income and new talks, on the 1st
    // A new grant may start the minute an old one ends, so endings run before starts.
    inline constexpr std::int32_t kPriorityRightsEnd = 117;
    inline constexpr std::int32_t kPriorityRightsStart = 118;
    inline constexpr std::int32_t kPriorityRightsPayment = 119;
    inline constexpr std::int32_t kPriorityRightsLapse = 120;
    inline constexpr std::int32_t kPriorityTvAiring = 141;
    inline constexpr std::int32_t kPriorityRightsMonth = 161; // after the platforms' review
    inline constexpr std::int32_t kPriorityRightsTurn = 221;

    // ------------------------------------------------------------ the buyers
    inline constexpr std::int64_t kNetworksPerMarket = 2;
    inline constexpr std::int64_t kRecordLabels = 3;
    inline constexpr std::int64_t kGoodsCompanies = 3;
    inline constexpr std::int64_t kNetworkReachLo = 1'200, kNetworkReachHi = 3'200; // people reached (bp)
    inline constexpr std::int64_t kSellingPowerLo = 7'500, kSellingPowerHi = 13'000; // labels and goods companies
    inline constexpr std::int64_t kNetworkIncomePpm = 200;  // cinema tickets a month per million people reached
    inline constexpr std::int64_t kCompanyIncomePpm = 30;   // the same for a worldwide company, per million people anywhere
    inline constexpr std::int64_t kRightsBudgetPct = 30;    // of a buyer's own income, for films in this world

    // ------------------------------------------------------------ terms
    inline constexpr std::int64_t kMinRightsLeadDays = 14;
    inline constexpr std::int64_t kMaxRightsLeadDays = 540;
    inline constexpr std::int64_t kTvWindowDays = 56;       // no airing sooner after a cinema opening there or the film's first showing
    inline constexpr std::int64_t kRightsOfferValidDays = 21;
    inline constexpr std::int64_t kRightsReplyDaysLo = 2, kRightsReplyDaysHi = 6;
    inline constexpr std::int64_t kMaxOffersPerSide = 3;
    inline constexpr std::int64_t kRightsReopenDays = 30;
    inline constexpr std::int64_t kMinRightsTickets = 150;  // buyers do not sign anything smaller

    struct TermLimits
    {
        std::int64_t months_lo, months_hi, months_default;
        std::int64_t royalty_lo, royalty_hi, royalty_default; // 0 where no royalty is paid
    };
    inline constexpr TermLimits kTermLimits[] = {
        {12, 60, 24, 0, 0, 0},              // satellite
        {60, 120, 84, 1'000, 3'000, 2'000}, // music
        {24, 48, 36, 0, 0, 0},              // remake
        {12, 36, 24, 500, 1'500, 800},      // merchandise
    };
    inline constexpr const TermLimits& term_limits(RightsKind kind) noexcept { return kTermLimits[static_cast<std::size_t>(kind)]; }

    /** Older films are worth less: falls 2.5% a month after the first public showing, to a quarter. */
    inline constexpr std::int64_t rights_freshness_bp(std::int64_t days_since_release) noexcept
    {
        const std::int64_t f = 10'250 - days_since_release * 250 / 30;
        return f < 2'500 ? 2'500 : (f > 10'000 ? 10'000 : f);
    }
    inline constexpr std::int64_t kUnseenRightsBp = 7'000; // nobody outside the studio has judged the film

    // ------------------------------------------------------------ television
    inline constexpr std::int64_t kAiringGapDays = 120;
    inline constexpr std::int64_t kMaxAirings = 8;
    inline constexpr std::int64_t kRepeatAudienceBp = 6'500;  // each airing keeps 65% of the one before
    inline constexpr std::int64_t kTvReachBp = 3'000;         // best case share of people who know the film and watch it
    inline constexpr std::int64_t kTvAfterStreamingBp = 8'000; // it already streams there
    inline constexpr std::int64_t kTvViewValuePpm = 1'000;    // a viewer is worth 0.1% of a cinema ticket
    inline constexpr std::int64_t kTvForeignBp = 5'500;       // dubbed from another language
    inline constexpr std::int64_t airings_in(std::int64_t months) noexcept
    {
        const std::int64_t n = 1 + (months * 30 - 1) / kAiringGapDays;
        return n > kMaxAirings ? kMaxAirings : n;
    }

    // ------------------------------------------------------------ music and merchandise
    inline constexpr std::int64_t kAlbumBuyersPpm = 900;      // best case, of people who know the film, in the first year
    inline constexpr std::int64_t kAlbumTicketsBp = 3'000;    // the label receives 30% of a ticket for each
    inline constexpr std::int64_t kProductBuyersPpm = 700;
    inline constexpr std::int64_t kProductTicketsBp = 5'000;
    inline constexpr std::int64_t kForeignSongsBp = 3'500;    // songs in another language
    inline constexpr std::int64_t kMusicMarginBp = 3'000;     // of receipts, what a label can give away for a film
    inline constexpr std::int64_t kGoodsMarginBp = 1'400;
    /** How much a genre sells beyond the film itself; 10000 is typical. */
    std::int64_t music_genre_bp(const std::string& genre) noexcept;
    std::int64_t goods_genre_bp(const std::string& genre) noexcept;
    /** Share (bp) of a year's sales that falls in month `k` (0 is the first) after the start or the film's opening. */
    std::int64_t album_month_bp(std::int64_t k) noexcept;
    std::int64_t goods_month_bp(std::int64_t k) noexcept;
    /** The same added up over a whole term. */
    std::int64_t sales_term_bp(RightsKind kind, std::int64_t months) noexcept;
    /**
     * The largest advance (in the unit of `value`) a buyer pays when it can give
     * away `value` of `receipts` in all and also owes `royalty_bp` of them. An
     * advance is safe money for the studio, so it costs the buyer a quarter
     * more than a royalty it would owe anyway. 0 when the royalty alone is too much.
     */
    std::int64_t advance_limit(std::int64_t value, std::int64_t receipts, std::int64_t royalty_bp) noexcept;

    // ------------------------------------------------------------ remakes
    inline constexpr std::int64_t kRemakeBaseTickets = 1'000;
    inline constexpr std::int64_t kRemakeAdmissionsBp = 150;   // 1.5% of the original's admissions, more for a loved film
    inline constexpr std::int64_t kRemakeMaxTickets = 30'000;
    inline constexpr std::int64_t kRemakeStoryPct = 30;        // the first draft leans on the original screenplay
    inline constexpr std::int64_t kRemakeKnownPct = 50;        // of the people who know the original also notice the remake
    std::int64_t remake_term_bp(std::int64_t months) noexcept;

    // ------------------------------------------------------------ negotiation
    struct RightsTerms
    {
        std::int64_t fee_minor = 0;         // in the seller's currency; the guaranteed advance where a royalty is paid
        std::int64_t royalty_bp = 0;
        std::int64_t starts_at = 0;         // remakes start when they are signed
        std::int64_t months = 0;
        std::vector<std::int64_t> markets;  // television: the network's market; music: everywhere; remake: none
        std::string language;               // remakes: the language of the new film
    };
    RightsTerms rights_terms_from(const StudioArgs& args);

    /** What the rights are worth on these terms, from public facts. */
    struct RightsAppraisal
    {
        std::int64_t fair_tickets = 0;           // the fee or advance that would be fair
        std::int64_t fair_minor = 0;             // the same in the seller's currency
        std::int64_t value_tickets = 0;          // what the buyer can give away in all, fee and royalty together
        std::int64_t receipts_tickets = 0;       // expected receipts of a label or a goods company
        std::int64_t expected_units = 0;         // viewers, albums or products over the whole term
        std::int64_t expected_receipts_minor = 0;
        std::int64_t expected_royalty_minor = 0; // earned over the term, before the advance is deducted
        bool unseen = false;
    };
    bool appraise_rights(persistence::sqlite::SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms,
                         std::int64_t now, RightsAppraisal& out, std::string* error_message);

    /**
     * Everything that can stop these terms from being signed today; `reason`
     * stays empty when nothing does. The single check behind the player's
     * dialog, every offer and the signature itself.
     */
    bool check_rights_terms(persistence::sqlite::SqliteConnection& conn, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms,
                            std::int64_t now, std::string& reason, std::string* error_message);

    /** Why a cinema opening on `release_at` would come too close to a signed television licence; empty when it would not. */
    bool television_blocks_release(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::int64_t market_id, std::int64_t release_at, bool returning,
                                   std::string& reason, std::string* error_message);

    /** What a studio may know before it makes an offer, as the seller or (remakes) the buyer. */
    struct RightsQuote
    {
        std::string kind;
        std::int64_t movie_id = 0;
        std::string title;
        std::string language_code;
        std::string language_name;
        bool selling = true;               // the asking company owns the film
        std::int64_t other_id = 0;
        std::string other_name;
        std::string executive;
        std::string currency;              // the seller's; every amount here is in it
        std::int64_t earliest_start = 0;
        std::string problem;               // why these terms cannot be offered; empty when they can
        std::int64_t low_minor = 0;        // likely range of the other side's answer
        std::int64_t high_minor = 0;
        std::int64_t expected_units = 0;
        std::int64_t expected_receipts_minor = 0;
        std::int64_t expected_royalty_minor = 0;
        std::int64_t known_bp = 0;         // remakes: people in the buyer's market who know the original
        std::int64_t own_cost_minor = 0;   // remakes: the high end in the asking buyer's own currency
        std::string own_currency;
        bool unseen = false;
        std::int64_t open_talk_id = 0;
    };
    bool rights_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id,
                      const RightsTerms& terms, std::int64_t now, RightsQuote& out, std::string* error_message);

    // ------------------------------------------------------------ operations (one command path for everybody)
    /** Opens talks or answers the other side's offer. The film's owner sells; any other actor bids to buy. */
    OpResult op_offer_rights(StudioContext& ctx, std::int64_t actor, RightsKind kind, std::int64_t movie_id, std::int64_t buyer_id, const RightsTerms& terms);
    /** Signs the other side's offer on the table. */
    OpResult op_accept_rights(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id);
    /** Declines the other side's offer or withdraws one's own. */
    OpResult op_decline_rights(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id);
    /** Starts developing a remake under remake rights the studio holds; the genre is the original's. */
    OpResult op_start_remake(StudioContext& ctx, std::int64_t actor, std::int64_t grant_id, const std::string& title, const std::string& budget_tier,
                             const std::string& logline);

    /** Once a month an NPC studio offers one right it still holds, or looks for a film to remake. */
    bool npc_trade_rights(StudioContext& ctx, std::int64_t company_id, std::string* error_message);
    /** Remake rights the studio holds and has no project for; 0 when there are none. */
    bool idle_remake_grant(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t& out, std::string* error_message);

    // ------------------------------------------------------------ remakes inside the studio's own rules
    /** Why a project that is a remake cannot be greenlit any more; empty for other projects. */
    bool remake_blocks_greenlight(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string& reason,
                                  std::string* error_message);
    /** Uses up the remake rights once the project is greenlit. */
    bool remake_greenlit(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    /** First draft: a remake's script starts from the original screenplay. Leaves other projects alone. */
    bool remake_first_draft(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t& quality, std::string* error_message);
    /** Announcement: awareness and anticipation that the original brings along (0 for other projects). */
    bool remake_familiarity(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t market_id, std::int64_t now, std::int64_t& awareness,
                            std::int64_t& anticipation, std::string* error_message);

    bool handle_rights_turn(EventContext& ctx, std::string* error_message);
    bool handle_rights_lapse(EventContext& ctx, std::string* error_message);
    bool handle_rights_start(EventContext& ctx, std::string* error_message);
    bool handle_rights_end(EventContext& ctx, std::string* error_message);
    bool handle_rights_payment(EventContext& ctx, std::string* error_message);
    bool handle_tv_airing(EventContext& ctx, std::string* error_message);
    bool handle_remake_news(EventContext& ctx, std::string* error_message);
    bool handle_rights_month(EventContext& ctx, std::string* error_message);
    void register_ancillary_handlers(CareerCalendar& calendar);

    /** Idempotent upgrade and new-career step: rule version, networks, labels and goods companies, and the calendar. */
    bool ensure_ancillary_rights(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
