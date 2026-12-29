#ifndef GREENLIGHT_APPLICATION_CAREER_MY_STUDIO_H
#define GREENLIGHT_APPLICATION_CAREER_MY_STUDIO_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace greenlight::persistence::sqlite
{
    class SqliteConnection;
}

/**
 * T7.17 everything about the player's own studio in one report (ADR 0041).
 *
 * Nothing here is stored: goals, the days they were reached and the badges of
 * films are worked out from what the save keeps for good anyway - runs, total
 * collections, prizes, records, agreements. So they are there in careers of
 * any age, they can never disagree with the pages they come from, and they
 * change nothing in the world: no reward, no die, no effect on anybody.
 *
 * Badges use public facts only and exist for every studio's films. Goals and
 * rights are the player's own. Every target is provisional.
 */
namespace greenlight::application::career
{
    inline constexpr const char* kMyStudioVersion = "t7-studio-1";

    inline constexpr std::int64_t kLovedScore = 80;             // an audience score that earns a badge
    inline constexpr std::int64_t kPraisedScore = 75;           // the same for the critics' average
    inline constexpr std::int64_t kClubCents = 100'000'000'00;  // the $100 million club, in cents
    inline constexpr std::int64_t kBadgeAdvance = 1'000'000;    // tickets sold before the first day
    inline constexpr std::int64_t kBadgePlace = 10;             // the last place of a year, or ever, that is one
    inline constexpr std::int64_t kBadgeAmong = 20;             // and among how many films at least

    /** Something a film can be proud of. The higher the weight, the further to the front. */
    struct FilmBadge
    {
        std::string code;   // verdict, club, year, ever, prizes, best, records, loved, praised, advance, returned
        std::string text;   // "$1 billion club"
        std::string detail; // a sentence about it
        std::int64_t at = 0;
        std::int64_t weight = 0;
    };

    struct StudioFilm
    {
        std::int64_t movie_id = 0, project_id = 0, run_id = 0;
        std::string title, genre, second_genre, genre_name, franchise;
        std::int64_t opened_at = 0, year = 0, year_place = 0, year_films = 0;
        bool playing = false;                   // in cinemas now, for the first time or again
        std::int64_t total_minor = 0, total_cents = 0, admissions = 0, countries = 0;
        std::optional<std::int64_t> audience_score, critics;
        std::string verdict;
        std::int64_t nominations = 0, prizes = 0, returns = 0;
        std::optional<std::int64_t> income_minor, cost_minor; // the studio's books, filled by the runtime
        std::vector<FilmBadge> badges;
    };

    struct GoalLevel
    {
        std::int64_t target = 0;
        std::string text;                       // "10 films in cinemas"
        bool reached = false;
        std::optional<std::int64_t> reached_at; // none: with a film that is still in cinemas
        std::int64_t movie_id = 0;              // the film that did it, if it was one
        std::string title;
    };

    struct StudioGoal
    {
        std::string code, group, name;
        std::string unit;                       // count, cents, place (the smaller the better) or points
        std::int64_t value = 0;                 // how far the studio is; 0 for a place it never had
        std::vector<GoalLevel> levels;          // the easiest first

        std::int64_t reached() const noexcept
        {
            std::int64_t n = 0;
            for (const GoalLevel& l : levels) n += l.reached ? 1 : 0;
            return n;
        }
    };

    inline constexpr std::size_t kRightKinds = 4;
    extern const std::array<const char*, kRightKinds> kRightKindCodes; // streaming, satellite, music, merchandise

    /** One right of one film. */
    struct FilmRight
    {
        std::string state = "free";             // free, talks, offer, signed (begins later), active, ended
        std::string holders;                    // who holds it, or held it last
        std::int64_t deals = 0;                 // running and signed agreements
        std::int64_t countries = 0;             // they cover together
        std::int64_t offers = 0;                // wait for the player's answer
        std::optional<std::int64_t> starts_at, until_at; // of the agreement that ends next
        std::int64_t earned_minor = 0;          // paid until now
    };

    struct RightsFilm
    {
        std::int64_t movie_id = 0, project_id = 0;
        std::string title, genre;
        std::int64_t finished_at = 0;
        std::array<FilmRight, kRightKinds> rights;
        std::int64_t earned_minor() const noexcept
        {
            std::int64_t sum = 0;
            for (const FilmRight& r : rights) sum += r.earned_minor;
            return sum;
        }
    };

    struct RightsSum
    {
        std::array<std::int64_t, kRightKinds> earned_minor{}; // paid until now, by kind
        std::int64_t year_minor = 0;            // of it since the new year
        std::int64_t coming_minor = 0;          // agreed, not due yet
        std::int64_t running = 0;               // agreements that run or begin later
        std::int64_t signed_ever = 0;
        std::int64_t offers = 0;                // wait for an answer
        std::int64_t ending = 0;                // end within 90 days
        std::vector<std::pair<std::int64_t, std::int64_t>> years; // a year and what it brought
    };

    struct MyStudio
    {
        std::string currency;
        std::vector<StudioFilm> films;          // that were in cinemas; the largest total collection first
        std::vector<StudioGoal> goals;
        std::vector<RightsFilm> rights;         // every finished film, the newest first
        RightsSum sum;
    };

    bool my_studio(persistence::sqlite::SqliteConnection& conn, std::int64_t player, std::int64_t now, MyStudio& out, std::string* error_message);

    /** The badges of any film; none before it opened. */
    bool film_badges(persistence::sqlite::SqliteConnection& conn, std::int64_t movie_id, std::vector<FilmBadge>& out, std::string* error_message);

    /** 1500000 as "1.5 million", 2000000000 as "2 billion"; smaller numbers with commas. */
    std::string amount_words(std::int64_t amount);
}

#endif
