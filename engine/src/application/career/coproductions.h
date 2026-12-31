#ifndef GREENLIGHT_APPLICATION_CAREER_COPRODUCTIONS_H
#define GREENLIGHT_APPLICATION_CAREER_COPRODUCTIONS_H

#include "studio_operations.h"

#include <cstdint>
#include <string>

/**
 * T7.19 co-productions (ADR 0042, provisional).
 *
 * Two studios make one film. The lead decides everything and owns the film, its
 * series and its rights. The partner pays a part of all costs and gets a part
 * of all income for ten years. They agree on both parts before the green light:
 * offers go to and fro, at most three from each side. The third one is final,
 * and so is one that names the same terms again.
 *
 * - At the green light the partner pays its part of what was spent so far and
 *   of the whole budget. After that both settle once a month, from the books
 *   of the film. Neither ever pays with money it does not have: the rest waits.
 * - The partner never pays more than the limit in the contract.
 * - Shares of directors and leads are taken off the income before it is parted.
 * - Prize money, characters lent to others and the franchise stay with the lead.
 * - In the partner's country people care a little more for the film, and the
 *   partner's name gains or loses half as much as the lead's.
 * - Rivals ask, answer and pay by the same rules, among themselves as well.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleCoproductions = 43;
    inline constexpr const char* kCoproductionVersion = "t7-partners-1";
    inline constexpr const char* kEventPartnerTurn = "partners.turn";   // subject: the talks, payload: the revision to answer
    inline constexpr const char* kEventPartnerLapse = "partners.lapse"; // the same
    inline constexpr std::int32_t kPriorityPartnerLapse = 124;
    inline constexpr std::int32_t kPriorityPartnerTurn = 223;

    // ------------------------------------------------------------ what can be agreed
    inline constexpr std::int64_t kPartnerStepBp = 500;
    inline constexpr std::int64_t kPartnerCostLoBp = 1'000, kPartnerCostHiBp = 5'000;    // the lead always pays at least half
    inline constexpr std::int64_t kPartnerIncomeLoBp = 500, kPartnerIncomeHiBp = 5'000;  // and keeps at least half
    inline constexpr std::int64_t kPartnerApartBp = 1'000;  // how far both parts may be from each other
    inline constexpr std::int64_t kPartnerMostPct = 250;    // of its part of the budget at signing: the partner never pays more
    inline constexpr std::int64_t kPartnerRounds = 3;       // offers from each side
    inline constexpr std::int64_t kPartnerOfferDays = 14;
    inline constexpr std::int64_t kPartnerReplyLo = 1, kPartnerReplyHi = 3; // days until a rival answers
    inline constexpr std::int64_t kPartnerRetryDays = 30;   // before the same studio is asked again about the same film
    inline constexpr std::int32_t kPartnerMonthsToBegin = 12; // without a green light the partner leaves
    inline constexpr std::int32_t kPartnerYears = 10;       // after the opening

    // ------------------------------------------------------------ what it does to the film
    inline constexpr std::int64_t kPartnerHomeBp = 1'000;   // of the way from a foreign film to one of their own, in the partner's country
    inline constexpr std::int64_t kPartnerNamePct = 50;     // of what the film does to the lead's reputation

    // ------------------------------------------------------------ how rivals think
    inline constexpr std::int64_t kPartnerMarginPct = 120;  // what a film should bring a partner of its money
    inline constexpr std::int64_t kPartnerCashPct = 35;     // of its free money in one film of another studio, at most
    inline constexpr std::int64_t kPartnerFilmsMost = 2;    // films of others at the same time
    inline constexpr std::int64_t kSeeksPartnerPct = 25, kSeeksPartnerPoorPct = 50; // of films of middle size and larger; when the film takes much of its money
    inline constexpr std::int64_t kSeeksPoorPct = 45;       // how much of its free money that is
    inline constexpr std::int64_t kAsksPlayerPct = 25;      // of those who look for a partner
    inline constexpr std::int64_t kAsksPlayerDays = 180;    // since a rival last asked

    struct PartnerTerms
    {
        std::int64_t cost_bp = 0, income_bp = 0;
        bool operator==(const PartnerTerms&) const = default;
    };

    /** Taste for foreign films in the country of a partner. */
    inline constexpr std::int64_t partner_taste(std::int64_t taste_bp) noexcept { return taste_bp >= 10'000 ? taste_bp : taste_bp + (10'000 - taste_bp) * kPartnerHomeBp / 10'000; }

    // ------------------------------------------------------------ operations
    /**
     * A first offer of the lead (`project_id` and `studio_id`), or a new one in open talks (`talk_id`) from whoever has to answer.
     */
    OpResult op_offer_partnership(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t studio_id, std::int64_t talk_id, const PartnerTerms& terms);
    OpResult op_accept_partnership(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id);
    /** No to an offer, or the end of the talks by the lead while the other studio thinks. */
    OpResult op_decline_partnership(StudioContext& ctx, std::int64_t actor, std::int64_t talk_id);

    // ------------------------------------------------------------ the life of a deal
    /** Why this film cannot get its green light yet; empty when it can. */
    bool partners_block_greenlight(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::string& reason, std::string* error_message);
    /** The partner pays its part of everything so far and of the budget, before the lead has to have the money. */
    bool partners_greenlit(StudioContext& ctx, const studio_detail::ProjectInfo& project, std::string* error_message);
    /** After everything of a cancelled film is paid: both settle, and the deal is over. */
    bool partners_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    /** Once a month: every running deal is settled, and those that are over end. */
    bool partners_settle_month(StudioContext& ctx, std::string* error_message);
    /** A studio closes: its talks end, and so do its deals after a last settlement. */
    bool partners_studio_closes(StudioContext& ctx, std::int64_t company_id, std::string* error_message);
    /** What a film that has left cinemas does to the name of its partner; company_id 0 for a film without one. */
    struct PartnerVerdict
    {
        std::int64_t company_id = 0, before = 0, after = 0;
    };
    bool partner_judged(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t run_id, std::int64_t lead_delta, std::int64_t today, PartnerVerdict& out, std::string* error_message);
    /** The home of a film's partner, 0 for a film without one. */
    bool partner_home(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t& out_market, std::string* error_message);

    // ------------------------------------------------------------ rivals
    /** Once for each film: a rival may look for a partner. `waits` while it is still talking to somebody. */
    bool npc_find_partner(StudioContext& ctx, const studio_detail::CompanyInfo& lead, const studio_detail::ProjectInfo& project, bool& waits, std::string* error_message);

    // ------------------------------------------------------------ for the pages
    /** What terms would mean for the player, on either side of the table. Amounts in the money of the player's studio. */
    struct PartnerQuote
    {
        std::int64_t project_id = 0;
        std::string title;
        std::string side;                    // lead or partner
        std::string currency;
        std::string problem;                 // why these studios cannot agree on it now
        std::int64_t budget_minor = 0;       // the plan of the shoot
        std::int64_t expected_costs_minor = 0; // everything a film of this kind usually costs
        std::int64_t partner_pays_minor = 0; // of that
        std::int64_t most_minor = 0;         // the limit
        std::int64_t set_aside_minor = 0;    // what the partner has to have free at signing
        std::int64_t available_minor = 0;    // what the player's studio has free
        std::int64_t earns_back_minor = 0;   // the income of the film at which the partner has its money back
        std::string feeling;                 // likely, unsure or unlikely: what a rival partner may think of the terms
    };
    bool partner_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t player, std::int64_t project_id, std::int64_t studio_id, const PartnerTerms& terms, std::int64_t now,
                       PartnerQuote& out, std::string* error_message);

    void register_coproduction_handlers(CareerCalendar& calendar);
    /** Registers the rules (new and updated careers). */
    bool ensure_coproductions(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
