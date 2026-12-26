#ifndef GREENLIGHT_APPLICATION_CAREER_BUSINESSES_H
#define GREENLIGHT_APPLICATION_CAREER_BUSINESSES_H

#include "studio_operations.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 * T7.4 businesses a studio owns (ADR 0029). Every value here is PROVISIONAL.
 *
 * - The player's studio founds companies of its own: a visual effects company, a
 *   chain of cinemas, a music label or a streaming platform. It chooses name,
 *   country and size. Nobody can buy a company that exists already.
 * - Only the player does this (owner's decision, 2026-12-26). Rival studios own
 *   nothing; the companies the world began with belong to nobody in the film
 *   business and go on working for everybody.
 * - Founding costs a little more than the new company is worth. A company is
 *   worth some years of its usual profit; whoever takes it over pays a little less.
 * - Every company keeps books of its own and works for everybody. On the first
 *   of every month it pays its costs and sends what it does not need to its
 *   owner. When money is missing the owner pays, if there is free money. After a
 *   year of open bills its creditors take it.
 * - The owner's films have it easier there: its effects company always answers,
 *   its label takes their music at the owner's price and makes their songs
 *   known, its cinemas give them more screens, its platform takes them at the
 *   owner's price and shows them first. No film ever gets more than half the
 *   screens of a chain, whoever owns it. The owner is never bound to its own
 *   companies: every other one can still have the work, the music and the films.
 *
 * Companies nobody owns book no costs: only an owner would see them.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleBusinesses = 34;
    inline constexpr const char* kBusinessesVersion = "t7-business-1";

    enum class BusinessKind : std::uint8_t
    {
        Effects = 0,
        Cinemas = 1,
        Music = 2,
        Streaming = 3
    };

    struct BusinessRules
    {
        const char* role;            // company_role
        std::int64_t years;          // of usual profit it is worth
        std::int64_t running_pct;    // of what it takes in: what the work itself costs
        std::int64_t most_owned;     // by one studio; cinemas in one country, the others in the world
        std::int64_t reserve_months; // of its fixed costs stay in the company; labels and platforms need money for rights
    };
    inline constexpr std::array<BusinessRules, 4> kBusinessRules = {{{"effects", 6, 75, 3, 3}, {"exhibitor", 8, 50, 1, 3}, {"music", 6, 50, 1, 12}, {"ott", 6, 75, 1, 36}}};
    inline constexpr const BusinessRules& business_rules(BusinessKind k) noexcept { return kBusinessRules[static_cast<std::size_t>(k)]; }
    bool parse_business_kind(const std::string& role, BusinessKind& out) noexcept;

    inline constexpr std::int64_t kUsualYears = 3;            // a usual year is the average of the last ones, at most so many; the first year of a career, with hardly a film, never counts
    inline constexpr std::int64_t kFoundPct = 125, kSellPct = 90; // of what a company is worth: what founding or enlarging it costs, and what somebody pays who takes it over

    // Cinemas
    inline constexpr std::int64_t kSnacksPct = 30;            // snacks and drinks, on top of their share of the tickets
    inline constexpr std::int64_t kCinemaFixedPct = 35;       // rent and staff: of what as many seats usually bring in this country
    inline constexpr std::int64_t kCinemaFloorPct = 200;      // what building it costs, and the least it is worth: of a usual year's tickets for as many seats
    inline constexpr std::int64_t kYoungFilmsPct = 30;        // of all possible visits, before a full year is known (measured: 5 in the first year, 30 to 40 in the next three, 60 to 80 after fifteen)
    // A young world still grows: the price counts what is missing to a grown one, and less of it every year (measured: 53 to 62 in year 8, 60 to 80 from year 16)
    inline constexpr std::int64_t kGrownFilmsPct = 70, kGrowingYears = 15, kMostGrowthPct = 150;
    inline constexpr std::int64_t kNewScreensPct = 25, kNewScreensLeast = 10, kMostScreensPct = 25; // new screens at a time; no chain may build beyond a quarter of a country's screens
    inline constexpr std::int64_t kFirstScreensLeast = 10, kFirstScreensMostPct = 10; // a new chain: at most a tenth of a country's screens

    // Effects companies, in tickets at the career's size of money
    inline constexpr std::int64_t kTeamYearTickets = 8'000;   // desks and people of one team, a year
    // The work of one team in a usual year for the best name; it falls with the square of the name, and a company with fewer than kAllJobsTeams gets only
    // the small jobs (measured for companies founded in year 2, over eight years: 110 to 240 thousand a team with four teams, 0 to 33 with one).
    inline constexpr std::int64_t kTeamWorkTickets = 500'000, kAllJobsTeams = 4;
    inline constexpr std::int64_t kTeamFloorTickets = 40'000; // computers, programs and offices of one team: what it costs to set up, and the least it is worth
    inline constexpr std::int64_t kTrainTickets = 10'000;     // training, for each team
    inline constexpr std::int64_t kTrainSkill = 600, kTrainReliability = 300, kTrainName = 300;
    inline constexpr std::int64_t kFirstTeamsLeast = 2, kFirstTeamsMost = 4, kFirstSkill = 6'000, kFirstReliability = 6'000; // a new one starts with people who know their work

    // Music labels, in tickets at the career's size of money
    inline constexpr std::int64_t kArtistYearTickets = 2'000;   // what one artist costs a year
    inline constexpr std::int64_t kArtistRecordTickets = 14'000; // what one artist's own records bring in a usual year at the best name; soundtracks come on top
    // Soundtracks a year for each artist at the best name (measured: 26 to 79 thousand with eight artists), and what of them goes to studios as advances and royalties.
    inline constexpr std::int64_t kArtistSongsTickets = 40'000, kSongsPaidPct = 30;
    inline constexpr std::int64_t kArtistFloorTickets = 15'000; // the least one artist is worth
    inline constexpr std::int64_t kPromoteTickets = 4'000, kPromoteName = 600; // a campaign for the label itself, for each artist
    inline constexpr std::int64_t kFirstArtistsLeast = 2, kFirstArtistsMost = 8, kMostArtists = 20;
    inline constexpr std::int64_t kRecordLuckLo = 40, kRecordLuckHi = 160; // records of one month, of the usual
    /** How well a label sells (ancillary_buyer.strength_bp); the large ones of the world have 7500 to 13000. */
    inline constexpr std::int64_t label_strength_bp(std::int64_t artists) noexcept { return 3'000 + 500 * artists; }

    // Streaming platforms. Their size is the number of countries where they can be watched. What one costs follows what all platforms of this
    // world together take in there (`year`), and would take in once everybody has streaming who ever will (`grown_year`; streaming_rights.h).
    inline constexpr std::int64_t kPlatformFixedBp = 100;       // servers and staff, of `year`
    inline constexpr std::int64_t kPlatformFloorBp = 300;       // the least it is worth, of `grown_year`
    inline constexpr std::int64_t kPlatformPromoteBp = 25;      // a campaign, of `grown_year`; the name gains kPromoteName
    inline constexpr std::int64_t kPlatformFilmsPct = 5;        // of its income, for films of others; running_pct is everything else on it
    inline constexpr std::int64_t kPlatformFilmsLeastBp = 50;  // and at least so much of `year`, from its first money, until members pay for them
    inline constexpr std::int64_t kPlatformOffersPerMonth = 4;  // films its people ask for at most
    inline constexpr std::int64_t kFirstCountriesMost = 4;
    inline constexpr std::int64_t kPlatformFirstShareBp = 300;  // of all members in a country: people who are curious
    inline constexpr std::int64_t kPlatformLeastShareBp = 50, kPlatformMostShareBp = 2'000, kPlatformHalfWanted = 300'000; // measured: 160 to 2,000 thousand for platforms with 20 to 48 films
    /** The share of a country's members a platform with the best name can win; `wanted`: of its films, how many (in millionths) one member wants to see. */
    inline constexpr std::int64_t platform_share_bp(std::int64_t wanted) noexcept { return kPlatformMostShareBp * wanted / (wanted + kPlatformHalfWanted); }

    inline constexpr std::int64_t kFirstName = 4'000;         // the reputation of a new company
    inline constexpr std::int64_t kGrowEveryDays = 180, kTrainEveryDays = 365;
    inline constexpr std::int64_t kLostAfterDays = 360;       // of open bills

    // What being the owner is good for
    inline constexpr std::int64_t kOwnScreensPct = 125;       // screens for the owner's films, of what others would get
    inline constexpr std::int64_t kOwnMinOccupancyPct = 50;   // and they stay until halls are this much emptier than for others
    inline constexpr std::int64_t kOwnSongsPct = 125;         // people who hear the songs of its films, of what others would reach
    inline constexpr std::int64_t kOwnTitlesPct = 125;        // members who learn that its films are on its platform

    /** A company, and what a year of it looks like in tickets at the price of its country. */
    struct Business
    {
        std::int64_t id = 0, home = 0, reputation = 0;
        BusinessKind kind = BusinessKind::Effects;
        std::string name, currency, market_code, market_name;
        std::int64_t size = 1;                                // teams, screens, artists or countries
        std::int64_t seats = 0;                               // of one hall
        std::int64_t skill = 0, reliability = 0, busy = 0;    // effects companies
        std::int64_t country_size = 0;                        // screens of all chains there
        std::int64_t ticket_minor = 0;
        std::int64_t work = 0, extra = 0, fixed = 0, running = 0; // a usual year
        std::int64_t worth = 0;
        std::int64_t members = 0, titles = 0, own_titles = 0; // streaming platforms: its films now, and those of its owner
        std::vector<std::int64_t> markets;                    // where a platform can be watched
        std::string countries, next_country;                  // their names; and the next one it could open in
        std::int64_t next_market = 0;
        std::int64_t step = 0, step_cost = 0, train_cost = 0; // teams, screens, artists or countries that can be added at once
        std::int64_t founded_at = 0;
        std::int64_t growth_pct = 100;                        // of a usual year: what the price expects of the years to come
        std::int64_t known_years = 0;                         // the usual year is their average; 0: a guess
        std::int64_t ownership_id = 0, owner_id = 0;          // 0: nobody
        std::string owner_name;

        std::int64_t profit() const noexcept { return work + extra - fixed - running; }
        std::int64_t founding() const noexcept { return worth * kFoundPct / 100; }
        std::int64_t sale() const noexcept { return worth * kSellPct / 100; }
    };
    /**
     * Every active company that does nothing but make effects or run cinemas, every label a studio founded and the platform it owns, by id. With `plan` (kind, home and
     * size) also the company somebody thinks of founding: the last one, with the id 0 in `plan` replaced by the largest number there is.
     */
    bool load_businesses(persistence::sqlite::SqliteConnection& conn, std::int64_t now, std::vector<Business>& out, std::string* error_message, const Business* plan = nullptr);

    /** What a studio is told before it founds a company; amounts in its own currency. */
    struct FoundingQuote
    {
        std::string role, currency, market_name, name;        // name: one that is still free
        std::string countries;                                // where a platform of this size could be watched
        std::int64_t market_id = 0, size = 0, size_least = 0, size_most = 0, size_step = 1, country_size = 0;
        std::int64_t available_minor = 0, cost_minor = 0;     // the cost holds its first money
        std::int64_t till_minor = 0;                          // that first money
        std::int64_t month_minor = 0;                         // rent and staff
        std::int64_t income_minor = 0, profit_minor = 0;      // a usual year; without soundtracks for a label
        std::int64_t growth_pct = 100;
        std::string problem;                                  // why it cannot be founded now; empty when it can
        bool short_of_money = false;                          // that is the only reason
    };
    /** market_id 0: at home; size 0: the smallest one. */
    bool founding_quote(persistence::sqlite::SqliteConnection& conn, std::int64_t studio_id, std::int64_t now, BusinessKind kind, std::int64_t market_id, std::int64_t size, FoundingQuote& out, std::string* error_message);

    OpResult op_found_business(StudioContext& ctx, std::int64_t actor, const std::string& role, const std::string& name, std::int64_t market_id, std::int64_t size);
    /** Somebody outside the film business takes the company over. */
    OpResult op_sell_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id);
    /** One more team, artist or country, or more screens. */
    OpResult op_grow_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id);
    /** Effects companies: better work, fewer delays and a better name. Labels and platforms: a better name. */
    OpResult op_train_business(StudioContext& ctx, std::int64_t actor, std::int64_t company_id);

    /** Who owns a company now; 0 for nobody. */
    bool owner_of(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t& out, std::string* error_message);

    // ------------------------------------------------------------ called by the calendar (long_term.cpp)
    /** The first of January: what every such company took in the year before. */
    bool businesses_close_year(StudioContext& ctx, std::int32_t year, std::string* error_message);
    /** The first of a month, before studios pay theirs: costs, profit to the owner, and what creditors take. */
    bool businesses_settle_month(StudioContext& ctx, std::string* error_message);

    // ------------------------------------------------------------ for the finance pages; amounts in the player's currency unless they say otherwise
    struct OwnedBusiness
    {
        Business company;
        std::int64_t founded_at = 0, cost_minor = 0, invested_minor = 0, covered_minor = 0, received_minor = 0;
        std::int64_t usual_profit_minor = 0, sale_minor = 0;
        std::int64_t cash_local_minor = 0, unpaid_local_minor = 0;
        std::optional<std::int64_t> unpaid_since, lost_at;
        std::int64_t twelve_work_minor = 0, twelve_own_minor = 0, twelve_extra_minor = 0, twelve_fixed_minor = 0, twelve_running_minor = 0; // the last twelve statements, in its own currency
        std::int64_t twelve_profit_minor = 0, twelve_sent_minor = 0, twelve_covered_minor = 0;
        std::int64_t grow_minor = 0, train_minor = 0;
        std::string grow_problem, train_problem;              // why not now; empty when it is possible
    };
    struct PastBusiness
    {
        std::int64_t company_id = 0, founded_at = 0, ended_at = 0, cost_minor = 0, invested_minor = 0, covered_minor = 0, received_minor = 0, sold_minor = 0;
        std::string name, role, reason;
    };
    struct BusinessMonth
    {
        std::int64_t from_at = 0, to_at = 0;                  // the end is exclusive
        std::int64_t profit_minor = 0, sent_minor = 0, covered_minor = 0;
    };
    struct BusinessesView
    {
        std::string currency;
        std::int64_t available_minor = 0;
        std::vector<OwnedBusiness> owned;
        std::vector<PastBusiness> past;                       // the last one first
        std::vector<BusinessMonth> months;                    // the last 24, all companies together; empty when there never was one
    };
    bool businesses_view(persistence::sqlite::SqliteConnection& conn, std::int64_t studio_id, std::int64_t now, BusinessesView& out, std::string* error_message);

    /** What owned companies send a month: an average of the last statements, or the usual profit of those that have none yet. */
    bool businesses_monthly(persistence::sqlite::SqliteConnection& conn, std::int64_t studio_id, std::int64_t now, std::int64_t& out_minor, std::string* error_message);

    /** One-time and idempotent: the rule itself and, for older careers, what companies took in the last full year. */
    bool ensure_businesses(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
