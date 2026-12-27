#ifndef GREENLIGHT_APPLICATION_CAREER_FRANCHISE_PHASES_H
#define GREENLIGHT_APPLICATION_CAREER_FRANCHISE_PHASES_H

#include "studio_operations.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * T7.10 phases of a franchise (ADR 0035). Every value here is PROVISIONAL.
 *
 * - A studio can announce several films of a franchise at once, as one phase:
 *   its name, its films, and the quarter of a year each is promised for.
 * - People then look forward to every one of them, a little more than to a
 *   film that was announced alone.
 * - A promise binds. The quarters cannot be changed any more. A film that
 *   opens much later than promised disappoints people, and dropping one costs
 *   the franchise some of its standing, as for every announced film.
 * - A phase is over when all of its films have been shown. If they came as
 *   promised, the franchise is thought of a little better.
 * - Rival studios with a series that people like announce phases too, by the
 *   same rules, and start each film in time.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kRuleFranchisePhases = 38;
    inline constexpr const char* kFranchisePhasesVersion = "t7-phases-1";

    inline constexpr std::int64_t kPhaseFewestFilms = 2, kPhaseMostFilms = 8;
    inline constexpr std::int64_t kPhaseSoonestDays = 270; // a film that has not been started cannot be promised for an earlier day
    inline constexpr std::int64_t kPhaseYears = 10;        // nor for a later year
    inline constexpr std::int64_t kPhaseHopes = 150;       // anticipation, beside that of every film announced in advance (kPlannedHopes)
    inline constexpr std::int64_t kPhaseLateDays = 180;    // after the end of the promised quarter
    inline constexpr std::int64_t kPhaseLateHopes = 400;   // anticipation lost to a film that opens later than that
    inline constexpr std::int64_t kPhaseKeptStanding = 200;

    // Rivals
    inline constexpr std::int64_t kNpcPhaseStanding = 6'500, kNpcPhaseSeries = 2; // how well liked, and how long, a series has to be
    inline constexpr std::int64_t kNpcPhasePct = 35;                             // how often its next film becomes a whole phase
    inline constexpr std::int64_t kNpcPhaseFirstDays = 800, kNpcPhaseGapDays = 540; // to the first film, and from one film to the next
    inline constexpr std::int64_t kNpcPhaseStartDays = 540;                      // work on a film begins so long before its quarter; 9 of 10 are ready in time
    inline constexpr std::int64_t kNpcPhasePlanDays = 90;                        // a film that is ready early waits, and its release is planned so long before the quarter

    // ------------------------------------------------------------ quarters
    /** The first day of the quarter that a day belongs to. */
    std::int64_t quarter_of(std::int64_t minute) noexcept;
    std::int64_t next_quarter(std::int64_t minute) noexcept;
    /** "April to June 2029" */
    std::string quarter_text(std::int64_t minute);

    // ------------------------------------------------------------ operations
    /** Tells the public about a phase: `films` holds (franchise_film, first day of the promised quarter) of every film in it. */
    OpResult op_announce_phase(StudioContext& ctx, std::int64_t actor, std::int64_t phase_id, const std::vector<std::pair<std::int64_t, std::int64_t>>& films);

    // ------------------------------------------------------------ inside the rules of a franchise
    /** What a promise does to a film that opens on `release_at`: anticipation lost, 0 when it comes in time. */
    struct Promise
    {
        std::int64_t planned_for = 0; // 0: nothing was promised
        std::int64_t late_days = 0;   // after the end of the quarter
        std::int64_t loss = 0;
    };
    bool promise_of(persistence::sqlite::SqliteConnection& conn, std::int64_t film_id, std::int64_t release_at, Promise& out, std::string* error_message);
    /** Extra anticipation for a film that belongs to an announced phase. */
    bool phase_hopes(persistence::sqlite::SqliteConnection& conn, std::int64_t film_id, std::int64_t& out, std::string* error_message);
    /** The same for a project that was announced: everybody who knows of it hopes for a little more. */
    bool add_phase_hopes(persistence::sqlite::SqliteConnection& conn, std::int64_t project_id, std::int64_t now, std::string* error_message);
    /** Looks whether a phase is over, once one of its films was judged or dropped. */
    bool settle_phase(persistence::sqlite::SqliteConnection& conn, std::int64_t film_id, std::int64_t now, std::string* error_message);
    /** A studio that closes gives up what it has promised and not begun. */
    bool give_up_phases(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::string* error_message);

    // ------------------------------------------------------------ for the pages
    struct PhaseFilm
    {
        std::int64_t film_id = 0;
        std::string title, relation, state; // state: planned, announced or in_production
        bool in_phase = false;              // belongs to it already
        std::int64_t follows_id = 0;
        std::int64_t planned_for = 0;       // what the page suggests, a quarter
        std::int64_t soonest = 0;           // the first quarter that can be promised
        std::string problem;                // why it cannot be announced now
    };
    /** The films a phase could be announced with, and a quarter for each. */
    bool phase_choices(persistence::sqlite::SqliteConnection& conn, std::int64_t company_id, std::int64_t now, std::int64_t phase_id, std::vector<PhaseFilm>& out, std::string* error_message);

    /** Registers the rules (new and updated careers). Call inside a transaction, or on its own. */
    bool ensure_franchise_phases(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
