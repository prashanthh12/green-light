#ifndef GREENLIGHT_APPLICATION_CAREER_CINEBOOK_H
#define GREENLIGHT_APPLICATION_CAREER_CINEBOOK_H

#include "cinebook_rules.h"
#include "studio_operations.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

/**
 * T6.8 CineBook (ADR 0022).
 *
 * Extra shows: a studio asks the cinemas of a country, through its
 * distributor, for more shows of a film on sale. Every chain answers for
 * itself the next morning, from the bookings everybody can see: it opens halls
 * that already play the film before nine in the morning, after midnight, or
 * both, on the days that are on course to sell out. No other film loses a
 * screen, and the two extra slots lie outside the ordinary day, so shows never
 * overlap. Rival studios ask the same question in the same way.
 *
 * Clashes: what the films of one opening week in one country cost each other,
 * from the same public forecast the box office uses. Hidden quality is never
 * part of it.
 */
namespace greenlight::application::career
{
    // ------------------------------------------------------------ extra shows
    /** Asks the cinemas of one country (0: every country where the film is on sale) for extra shows. */
    OpResult op_ask_extra_shows(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, std::int64_t market_id);

    struct ExtraSeats
    {
        std::int64_t shows = 0;
        std::int64_t seats = 0;
    };
    using ExtraByDay = std::map<std::pair<std::int64_t, std::string>, ExtraSeats>; // (day, format)
    /** Early and late shows of a run in one country, as many as this week's screens can hold. */
    bool extra_shows_between(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t contract_id, std::int64_t from,
                             std::int64_t to, ExtraByDay& out, std::string* error_message);

    struct ExtraShowsAnswer
    {
        std::int64_t request_id = 0;
        std::int64_t run_id = 0;
        std::int64_t project_id = 0;
        std::int64_t company_id = 0;
        std::string title;
        std::string market_name;
        std::int64_t chains = 0;  // that were asked
        std::int64_t agreed = 0;
        std::int64_t shows = 0;
        std::int64_t seats = 0;
        std::int64_t days = 0;
        std::int64_t no_halls = 0; // chains that would, but have no hall left to open early or late
        std::int64_t already = 0;  // chains that already open early and late
        bool lapsed = false;       // the film is no longer on sale there
    };
    using RunMarketKey = std::pair<std::int64_t, std::int64_t>; // (run, market)
    /** Chains answer every open request; called by the daily market before it books the day. */
    bool answer_extra_show_requests(persistence::sqlite::SqliteConnection& conn, std::int64_t today, const std::set<RunMarketKey>& on_sale,
                                    std::vector<ExtraShowsAnswer>& out, std::string* error_message);
    /** A rival studio asks when seats run out, unless it asked in the last days. */
    bool npc_ask_extra_shows(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t market_id, std::int64_t company_id,
                             std::int64_t today, std::string* error_message);

    // ------------------------------------------------------------ advance sales
    /** Writes down the round numbers a run passed up to the end of yesterday; `best` is the highest new one (0: none). */
    bool record_booking_milestones(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t today, std::int64_t& best,
                                   std::string* error_message);

    // ------------------------------------------------------------ clashes
    struct ClashFilm
    {
        std::int64_t run_id = 0;
        std::int64_t project_id = 0;
        std::int64_t movie_id = 0;
        std::string title;
        std::string genre;
        std::string studio;
        bool is_mine = false;
        bool returning = false;
        bool opens_here = false;    // opens in this week; otherwise it is still playing
        std::string status;
        std::int64_t release_at = 0;
        std::int64_t tickets_low = 0, tickets_high = 0;   // expected in this week, before any house is full
        std::int64_t alone_low = 0, alone_high = 0;       // the same with nothing else on
        std::int64_t lost_pct = 0;                        // of its tickets to all the others
        std::int64_t costs_mine_pct = 0;                  // how many more tickets the player's film would sell without this one, in % (0: none, or its own)
        std::int64_t screens = 0;                         // given by cinemas for the week (0: not decided yet)
        std::int64_t seats = 0;                           // in the week
        std::vector<std::pair<std::string, std::int64_t>> premium; // format name, screens; a master without screens yet has 0
        std::vector<std::int64_t> advance;                // tickets sold on each day of the booking week so far
    };
    struct ClashOutlook
    {
        std::int64_t market_id = 0;
        std::int64_t week_from = 0;
        std::int64_t visits = 0;    // to cinemas in this week, for everything that is on
        std::int64_t screens = 0;   // in the country
        std::vector<std::pair<std::string, std::int64_t>> premium_screens; // of the country, per format
        std::vector<ClashFilm> films;
        std::string problem;
    };
    /** What films in one country's week cost each other. `week_from` is a Friday. Public facts only. */
    bool clash_outlook(persistence::sqlite::SqliteConnection& conn, std::int64_t player, std::int64_t market_id, std::int64_t week_from,
                       std::int64_t now, ClashOutlook& out, std::string* error_message);

    /** Idempotent: the rule version. Runs its own transaction. */
    bool ensure_cinebook(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
