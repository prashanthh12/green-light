#ifndef GREENLIGHT_APPLICATION_CAREER_FILM_SHARES_H
#define GREENLIGHT_APPLICATION_CAREER_FILM_SHARES_H

#include "studio_operations.h"
#include "studio_rules.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

/**
 * T7.7 film shares (ADR 0032). Every value here is PROVISIONAL, except that all shares of one film
 * together are at most 5%: the owner decided that.
 *
 * - A famous director or lead can work for a lower fee and a share of what the film earns in cinemas.
 * - A share comes from the studio's part of the ticket money. It counts what is left after the film has
 *   earned back its costs; only the greatest stars get one from the first day.
 * - A studio never offers a share by itself (the owner's decision, 2026-12-26). A director or lead asks for it, with terms of their own.
 * - Nobody asks for a share of a first film. In a film that goes on from an earlier one, a sequel or another film of a series, big stars do
 *   (the owner's decision, 2026-12-27). For any film they can name another fee.
 * - The studio accepts, refuses or makes new terms, with no more of the film than they asked for.
 * - What a share is worth to somebody depends on the size of the film: what films of that size usually earn.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleFilmShares = 36;
    inline constexpr const char* kFilmSharesVersion = "t7-shares-3";

    inline constexpr std::int64_t kMostSharesBp = 500; // of one film, all people together (the owner's decision, 2026-12-26)
    inline constexpr std::int64_t kShareStepBp = 50;
    inline constexpr std::int64_t kShareFame = 7'000, kFirstDayFame = 8'500; // who can have one, and from the first day
    inline constexpr std::int64_t kNamesTermsFame = 6'000;                  // who names another fee instead of a plain no
    inline constexpr std::int64_t kLeastFeePct = 60;                        // of what somebody asks without a share

    enum class ShareFrom { Costs, FirstDay };
    inline constexpr const char* share_from_code(ShareFrom f) noexcept { return f == ShareFrom::FirstDay ? "first_day" : "costs"; }
    bool parse_share_from(const std::string& code, ShareFrom& out) noexcept;

    /** What somebody as famous as this usually gets, in hundredths of a percent; 0 when only a fee is usual. */
    inline constexpr std::int64_t usual_share_bp(std::int64_t fame, ShareFrom from) noexcept
    {
        if (from == ShareFrom::FirstDay) return fame >= kFirstDayFame ? 100 : 0;
        return fame >= 9'000 ? 300 : (fame >= 8'000 ? 200 : (fame >= kShareFame ? 150 : 0));
    }

    // What people expect of a film of this size, in percent of everything it costs. Measured in five worlds of six years (report T7.7).
    /** What it earns above its costs, counting films that lose money as nothing. */
    inline constexpr std::int64_t hoped_above_costs_pct(BudgetTier t) noexcept { return tier_index(t) <= tier_index(BudgetTier::Low) ? 30 : 55; }
    /** What it earns from the first day. */
    inline constexpr std::int64_t hoped_income_pct(BudgetTier t) noexcept { return tier_index(t) <= tier_index(BudgetTier::Low) ? 90 : 140; }
    inline constexpr std::int64_t kWholeCostPct = 160; // everything a film costs, of its production budget

    /** What a share of a film is worth to somebody who has to decide today. */
    std::int64_t share_worth(BudgetTier tier, std::int64_t production_budget, std::int64_t share_bp, ShareFrom from) noexcept;

    struct ShareTerms
    {
        std::int64_t fee_minor = 0;
        std::int64_t share_bp = 0;
        ShareFrom from = ShareFrom::Costs;
    };
    /** "₹12.5 crore and 2% of what the film earns above its costs" */
    std::string terms_text(persistence::sqlite::SqliteConnection& conn, const ShareTerms& terms, const std::string& currency);
    std::string share_text(std::int64_t share_bp, ShareFrom from);

    // ------------------------------------------------------------ who can have one
    /** Directors and leads; the fame that counts is the better of the studio's home and the person's own country. */
    bool shares_for_role(const std::string& role_kind) noexcept;
    /** A film that goes on from an earlier one: any film of a franchise but its first. */
    bool follows_a_film(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, bool& out, std::string* error_message);
    /** Whether this person was already in the franchise before: they know what they are worth to it. */
    bool was_in_series(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t person_id, bool& out, std::string* error_message);
    bool share_fame(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, std::int64_t company_id, std::int64_t& out, std::string* error_message);
    /** What a film can still give away: 5% less what is signed and what is offered; an offer that is being changed does not count. */
    bool share_room(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t but_offer_id, std::int64_t& out_bp, std::string* error_message);

    /** What the casting page shows about one person for one part. */
    struct ShareQuote
    {
        std::int64_t asking_minor = 0; // without a share
        std::int64_t fame = 0, room_bp = 0;
        std::int64_t usual_bp = 0;     // what they may ask for, after costs
        std::int64_t worth_of_percent_minor = 0, worth_of_first_day_percent_minor = 0; // of 1%
        std::int64_t least_fee_minor = 0;                         // beside a share
        bool possible = false;         // may ask for one
        std::string why_not;
    };
    bool share_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t role_id, std::int64_t person_id, ShareQuote& out, std::string* error_message);

    /** Refuses a share that nobody asked for, and more than this film can give away. */
    OpResult check_share(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t offer_id, const ShareTerms& asked, const ShareTerms& terms);

    // ------------------------------------------------------------ asking for other terms
    inline constexpr std::int64_t kCounterDays = 10;       // how long somebody waits for the studio
    inline constexpr std::int64_t kMostRounds = 3;         // of offers for one part before it is yes or no
    inline constexpr std::int64_t kAskShareBasePct = 30;   // how many ask for a share although the fee is fine, and 40 more for the most ambitious
    inline constexpr std::int64_t kAskShareAmbitionPct = 40;
    inline constexpr std::int64_t kAskShareReturningPct = 20; // more of those who were in the series before
    inline constexpr std::int64_t kInsultingPct = 50;      // of what somebody asks: below that there is nothing to talk about
    inline constexpr std::int64_t kAskAfterNoPct = 75;     // how many name their own terms when the offer is too low
    inline constexpr std::int64_t kNewTermsDaysLo = 1, kNewTermsDaysHi = 3;
    inline constexpr std::int64_t kPatienceBp = 800;       // how far under their own terms somebody says yes in later rounds, at most
    inline constexpr std::int64_t kRivalMostMorePct = 110; // of its offer: what a rival pays at most when somebody names other terms

    /** What the person who was asked thinks of an offer; everything in the money of the studio. */
    struct Thoughts
    {
        std::int64_t asking = 0, ambition = 5'000, fame = 0, room_bp = 0, round = 1;
        BudgetTier tier = BudgetTier::Micro;
        std::int64_t production_budget = 0;
        bool names_terms = false; // a director or a lead
        bool series = false;      // the film goes on from an earlier one: only then somebody asks for a share
        bool returning = false;   // and this person was in the series before
    };
    /** The terms somebody names instead, or nothing. `wants` is what they think of the offer (below 0: no); `roll` is 0..99. */
    std::optional<ShareTerms> counter_to(const Thoughts& t, const ShareTerms& offer, std::int64_t wants, std::int64_t roll);

    /** Writes the counter down, tells the player, and lets it lapse after some days. */
    bool make_counter(StudioContext& ctx, std::int64_t offer_id, std::int64_t company_id, std::int64_t project_id, const std::string& person_name, const std::string& title,
                      std::int64_t round, const ShareTerms& terms, const ShareTerms& offer, bool takes_offer, const std::string& currency, std::string* error_message);

    /** A studio's answer: "accept", "refuse", or "terms" with a new fee and share. */
    OpResult op_answer_counter(StudioContext& ctx, std::int64_t actor, std::int64_t offer_id, const std::string& answer, const ShareTerms& terms);
    /** Nobody answered in time. */
    bool handle_counter_lapses(EventContext& ectx, std::string* error_message);

    // ------------------------------------------------------------ paying
    /** Writes the share of a new contract down. */
    bool sign_share(persistence::sqlite::SqliteConnection& conn, std::int64_t contract_id, std::int64_t project_id, std::int64_t person_id, std::int64_t company_id,
                    const ShareTerms& terms, const std::string& currency, std::string* error_message);

    /**
     * What a film brought its studio in cinemas so far, and what it cost: everything paid for it until its first run ended (while it runs also what is
     * set aside for it), and the advertising and prints of every return. Shares are not costs here.
     */
    struct FilmMoney
    {
        std::int64_t income_minor = 0, costs_minor = 0;
    };
    bool film_money(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, FilmMoney& out, std::string* error_message);

    struct SharePaid
    {
        std::int64_t company_id = 0, project_id = 0, person_id = 0, amount_minor = 0;
        std::string person, title, currency;
        std::int64_t share_bp = 0;
        ShareFrom from = ShareFrom::Costs;
        bool first = false;
    };
    /** After the week's settlements: pays everybody who has a share in one of these runs, and whoever still waits for money. Nothing is ever taken back. */
    bool pay_shares(persistence::sqlite::SqliteConnection& conn, const std::set<std::int64_t>& runs, std::int64_t now, std::vector<SharePaid>& out, std::string* error_message);

    /** Registers the rules (new and updated careers). Call inside a transaction, or on its own. */
    bool ensure_film_shares(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
