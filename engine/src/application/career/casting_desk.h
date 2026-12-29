#ifndef GREENLIGHT_APPLICATION_CAREER_CASTING_DESK_H
#define GREENLIGHT_APPLICATION_CAREER_CASTING_DESK_H

#include "studio_operations.h"
#include "world_data_pack.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T7.9 who could play a part (ADR 0034). For the casting page: it reads, and changes nothing.
 *
 * Everything shown is public: fame, films, audience scores, what somebody
 * asks for and whether they are free. Craft and ambition stay hidden, so the
 * chance of a yes is what a studio can expect of somebody it knows nothing
 * else about.
 */
namespace greenlight::application::career
{
    enum class CastingOrder : std::uint8_t
    {
        BestFit = 0, // fame, films of this kind, audience scores, and a fee that suits the film
        MostFamous = 1,
        LowestFee = 2,
        KnowsTheKind = 3, // at home in these genres, then most films of them
        TopEarner = 4     // who earned the most in their career (T7.16)
    };
    const char* casting_order_code(CastingOrder order) noexcept;
    bool parse_casting_order(const std::string& code, CastingOrder& out) noexcept;

    inline constexpr std::int64_t kCastingLooksAt = 140; // people weighed against each other for the best fit
    inline constexpr std::int64_t kCastingMost = 120;    // people in one answer
    /** T7.14: what waiting for somebody takes from their fit (0..10000), a day and at most. For the order of the list only; provisional. */
    inline constexpr std::int64_t kWaitMeritPerDay = 10, kWaitMostMerit = 2'000;

    struct CastingSearch
    {
        std::int64_t role_id = 0;
        CastingOrder order = CastingOrder::BestFit;
        std::string name;                // part of a name; then nobody is left out
        std::int64_t market_id = 0;      // only people from this country; 0: from everywhere
        std::int64_t most_fee_minor = 0; // 0: any fee
        bool only_wished = false;        // people from the studio's wishlist, also those who cannot come (T7.10)
        bool only_free = false;          // T7.14: nobody the film would have to wait for
        Gender gender = Gender::Any;     // T7.11: only women or only men, for a job or a part that anybody can do
        bool only_at_home = false;       // T7.11: people who are at home in a genre of this film
        std::int64_t from_age = 0, to_age = 0;                     // T7.16: both ends count; 0: open
        std::int64_t least_earned_minor = 0, most_earned_minor = 0; // T7.16: in their career, from one amount up to below another; 0: open
        std::int64_t count = 24;
    };

    struct Candidate
    {
        std::int64_t person_id = 0;
        std::string name, market_code, market_name;
        Gender gender = Gender::Any;
        std::string specialities;    // the genres they are at home in, as people read them (T7.11)
        std::int64_t home_bp = 0;    // how much of this film they know from home
        std::int64_t age = 0;
        std::int64_t fame = 0;       // 0..10000 at home
        std::int64_t asks_minor = 0; // without a share
        std::int64_t earned_minor = 0; // in their whole career, in the player's money (T7.16)
        std::int64_t films = 0;      // the public has seen, in any job
        std::int64_t score = -1;     // audiences' average for them, 0..100
        std::int64_t kind_films = 0; // of the genres of this film
        std::int64_t kind_score = -1;
        std::int64_t with_you = 0;   // films made for the player's studio
        bool share_likely = false;   // a big star, in a film that goes on from an earlier one: may ask for a share
        bool returning = false;      // played this character last time
        bool wished = false;         // on the studio's wishlist (T7.10)
        std::int64_t busy_until = 0; // T7.14: works on another film until then, and the film would wait; 0: free when they are needed
        std::int64_t starts_at = 0;  // when the film would begin with them
        std::int64_t later_days = 0; // than it would without them
        std::int64_t fit = 0;        // 0..10000: how the list is ordered
        std::string problem;         // why they cannot be asked now
    };

    // Offers in percent of what somebody asks, for which the page names the chance of a yes.
    inline constexpr std::int64_t kOfferFromPct = 50, kOfferToPct = 160, kOfferStepPct = 5;

    struct CastingDesk
    {
        std::int64_t role_id = 0, project_id = 0;
        std::string role_kind, character;
        Gender part = Gender::Any;        // whom it is written for (T7.11)
        std::int64_t from = 0, until = 0; // when they are needed
        std::int64_t starts_at = 0;       // T7.14: when the film is planned to begin; 0: it has begun, and its days are settled
        std::int64_t available_minor = 0;
        std::int64_t making_minor = 0;    // what the film costs without its people
        std::int64_t audition_minor = 0;  // what an audition for this part costs; 0: nobody auditions for it (T7.16)
        std::string problem;              // why nobody can be asked for this part now
        bool more = false;                // there are more people than were asked for
        /** Chances of a yes (bp) for offers from kOfferFromPct on, one for every kOfferStepPct. */
        std::array<std::int64_t, (kOfferToPct - kOfferFromPct) / kOfferStepPct + 1> chances{};
        std::vector<Candidate> people;
    };

    /** The chance (bp) that somebody accepts this part of what they ask, for a studio of this reputation. Everybody's ambition is unknown. */
    std::int64_t chance_of_yes_bp(std::int64_t offered_bp, std::int64_t reputation) noexcept;

    bool casting_desk(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, const CastingSearch& search, CastingDesk& out, std::string* error_message);
}

#endif
