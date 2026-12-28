#ifndef GREENLIGHT_APPLICATION_CAREER_FILM_DATES_H
#define GREENLIGHT_APPLICATION_CAREER_FILM_DATES_H

#include "studio_operations.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * T7.14 when a film that has not begun can begin (ADR 0039).
 *
 * Somebody who works on another film can be asked all the same: the film then
 * starts as soon as they and everybody who has signed are free. Until it
 * begins, its people keep the planned dates free for it. If the planned day
 * passes, all their dates move on together, so nobody else can take them.
 */
namespace greenlight::application::career
{
    // Provisional.
    inline constexpr std::int64_t kFilmWaitsDays = 365;    // the longest a film waits for its people, from today
    inline constexpr std::int64_t kLaterThanAskedDays = 30; // an answer may come with dates this much later than the offer named
    inline constexpr std::int64_t kHeldDays = 28;          // how far the start moves when the planned day has passed
    inline constexpr std::int64_t kRivalWaitsDays = 120;   // a rival gives the green light only when it has to wait no longer than this

    struct FilmStart
    {
        std::int64_t at = 0;        // when pre-production can begin; 0: not within a year
        std::int64_t waits_for = 0; // the person whose other work decides that; 0: nobody's
        std::int64_t until = 0;     // when that work ends
    };

    /** The other work of everybody who has signed for a film that has not begun. */
    class FilmDates
    {
    public:
        bool load(persistence::sqlite::SqliteConnection& conn, const studio_detail::ProjectInfo& film, std::int64_t now, std::string* error_message);

        /** The first day from `earliest` on when everybody who has signed is free. */
        FilmStart from(std::int64_t earliest) const;

        /** The same with one more person. `busy_until` is when their own other work ends, or 0 when the film need not wait for it. */
        bool with(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, const std::string& role_kind, std::int64_t earliest, FilmStart& out,
                  std::int64_t& busy_until, std::string* error_message) const;

    private:
        struct Block // no start between these two (both excluded)
        {
            std::int64_t after = 0, before = 0, person = 0, until = 0;
        };
        bool add(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id, const std::string& role_kind, std::vector<Block>& out, std::string* error_message) const;
        FilmStart search(std::vector<Block> blocks, std::int64_t earliest, std::int64_t person, std::int64_t* busy_until) const;

        studio_detail::ProjectInfo film_;
        std::int64_t now_ = 0;
        std::vector<Block> team_;
    };

    /** Plans the film for the first day from `earliest` on when its people are free, and keeps everybody's dates for it. Nothing changes when there is no such day. */
    bool keep_film_dates(persistence::sqlite::SqliteConnection& conn, const studio_detail::ProjectInfo& film, std::int64_t now, std::int64_t earliest, FilmStart& out,
                         std::string* error_message);

    /** Once a day, for every studio: films that have not begun on the planned day keep their people. */
    bool move_waiting_films(StudioContext& ctx, std::string* error_message);

    /** For the film's page: when one of the studio's films could begin. */
    struct FilmOutlook
    {
        bool waiting = false; // it has not begun, so the rest is known
        FilmStart today;      // with a green light today
        std::string waits_for;
        std::int64_t shoot_at = 0, finished_at = 0; // with that start
    };
    bool film_outlook(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t project_id, std::int64_t now, FilmOutlook& out, std::string* error_message);

    std::string name_of_person(persistence::sqlite::SqliteConnection& conn, std::int64_t person_id);
}

#endif
