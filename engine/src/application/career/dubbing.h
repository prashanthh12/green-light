#ifndef GREENLIGHT_APPLICATION_CAREER_DUBBING_H
#define GREENLIGHT_APPLICATION_CAREER_DUBBING_H

#include "release_operations.h"
#include "studio_operations.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

/**
 * T7.13 dubbed versions (ADR 0038, provisional).
 *
 * Abroad people read subtitles, and fewer than half of them care for that. A
 * studio can have a film dubbed while it is edited, before it opens or while
 * it runs. Where people speak the language, more of them come: many more in
 * countries that are used to dubbed films, a few more where they like to hear
 * the real voices. A dub that is ready on the opening day counts from the
 * first ticket on, a later one from the day it is ready. Rival studios order
 * theirs through the same action. The largest films need none: distributors
 * dub an event at their own cost, as before.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleDubbing = 40;
    inline constexpr const char* kDubbingVersion = "t7-dubs-1";
    inline constexpr const char* kEventDubsDue = "film.dubs_due"; // subject: the project
    inline constexpr std::int32_t kPriorityDubsDue = 111;         // before the daily theatrical market

    // ------------------------------------------------------------ what people like
    /** How a country likes to see films in another language. */
    enum class DubHabit : std::uint8_t
    {
        Dubbed = 0,   // nearly everybody hears them in their own language
        Both = 1,     // cinemas show both
        Subtitles = 2 // most want to hear the real voices
    };
    DubHabit dub_habit(const std::string& market_code) noexcept;
    const char* dub_habit_code(DubHabit habit) noexcept;
    /** Of those who care for foreign films, how many can and want to follow a dubbed one there; 45% follow one with subtitles. */
    inline constexpr std::int64_t dubbed_audience_bp(DubHabit habit) noexcept
    {
        return habit == DubHabit::Dubbed ? 7'500 : (habit == DubHabit::Both ? 6'500 : 5'500);
    }
    inline std::int64_t dubbed_audience_bp(const std::string& market_code) noexcept { return dubbed_audience_bp(dub_habit(market_code)); }

    // ------------------------------------------------------------ the work
    /** Voices, studio and mix for two hours of film, in tickets of the largest country that speaks the language. */
    inline constexpr std::int64_t kDubPriceTickets = 1'000;
    inline constexpr std::int64_t kDubWorkDays = 21;
    inline constexpr std::int64_t kDubUsualMinutes = 120;   // the price of a film that is still being edited
    inline constexpr std::int64_t kDubWorthBp = 12'000;     // what a dub should bring against its cost before anybody recommends it
    inline constexpr std::int64_t kNpcDubCashPart = 20;     // a rival never spends more than this part of its cash on one dub

    // ------------------------------------------------------------ what is there
    /** Languages a film is dubbed in, and when each version was or will be ready. */
    bool film_dubs(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::map<std::string, std::int64_t>& out, std::string* error_message);
    /** What one dub costs a studio, whenever it is made. */
    bool dub_price(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, const std::string& language, std::int64_t minutes, std::int64_t& out_minor,
                   std::string* error_message);

    struct DubPlace
    {
        std::int64_t market_id = 0;
        std::string name;
        DubHabit habit = DubHabit::Both;
        bool event = false;              // distributors there dub a film this large themselves
        bool opens = false;              // it opens there, or a distributor would take it
        std::int64_t subtitled_bp = 0;   // of those who care for foreign films, how many follow it now
        std::int64_t dubbed_bp = 0;      // and how many with this dub
        std::int64_t extra_tickets = 0;  // expected over the run
    };
    struct DubOption
    {
        std::string language_code;
        std::string name;
        std::string state;               // empty, active or done
        bool can_order = false;
        std::string reason;              // why not
        std::int64_t cost_minor = 0;
        std::int64_t ready_at = 0;
        std::int64_t rating = 0;         // once done
        std::int64_t extra_tickets = 0;  // expected over the run, in all its countries
        std::int64_t earns_minor = 0;    // what they leave the studio, in its own money
        bool worth_it = false;
        std::vector<DubPlace> places;
    };
    struct DubOptions
    {
        std::int64_t project_id = 0;
        std::int64_t movie_id = 0;       // 0 while it is edited
        std::string title;
        std::string stage;
        std::string currency;
        std::int64_t available_minor = 0;
        std::int64_t opens_at = 0;       // planned opening day, 0 for none
        std::string reason;              // why nothing can be ordered at all
        std::vector<DubOption> languages;
    };
    /** Everything about dubbing one film of a studio. `only` limits the countries that are counted (empty: all). */
    bool dub_options(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, const std::set<std::int64_t>& only,
                     DubOptions& out, std::string* error_message);

    // ------------------------------------------------------------ operations and events
    OpResult op_order_dubs(StudioContext& ctx, std::int64_t actor, std::int64_t project_id, const std::vector<std::string>& languages);
    /** The last cut is locked: dubs that were recorded beside it are finished with the film. */
    bool dubs_film_finished(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    /** A film that is never finished needs no dubs. What they cost is gone. */
    bool dubs_cancelled(StudioContext& ctx, std::int64_t project_id, std::string* error_message);
    /** A rival orders every dub that should pay for itself in the countries where its film will open. */
    bool npc_order_dubs(StudioContext& ctx, std::int64_t company_id, std::int64_t project_id, const std::set<std::int64_t>& markets, std::string* error_message);

    void register_dubbing_handlers(CareerCalendar& calendar);
    /** Registers the rules (new and updated careers). Runs its own transaction. */
    bool ensure_dubbing(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
