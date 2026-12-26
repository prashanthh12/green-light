#ifndef GREENLIGHT_APPLICATION_CAREER_ARCHIVE_H
#define GREENLIGHT_APPLICATION_CAREER_ARCHIVE_H

#include "../../persistence/sqlite/sqlite_connection.h"

#include <cstdint>
#include <string>

/**
 * T7.1 the archive (ADR 0026). How long details stay is PROVISIONAL.
 *
 * A world writes a row for every day, country and format a film plays, and an
 * entry for every payment. Kept for ever, a career of a hundred years would
 * take gigabytes and get slower every year. So the monthly review condenses
 * what is older than some full calendar years:
 *
 * - The days of a finished run become weeks, its weekly settlements one per
 *   country, and of its programme the opening week stays.
 * - The weekly figures of a streaming licence become one.
 * - A company's payments become one closing entry a year, except those that
 *   can still count for a film: of films that have not finished their first
 *   run, and what was spent on a film since its last one.
 * - Of everybody's fame the last value of each year stays.
 * - Events that have happened are dropped.
 *
 * Every sum stays exactly what it was, and nothing the simulation reads is
 * condensed: a career runs the same with and without the archive. What belongs
 * to the player's studio is never condensed. The work is spread over the year
 * (a run, licence or company has its month); an older save catches up a few
 * years at a time.
 */
namespace greenlight::application::career
{
    inline constexpr std::int64_t kKeepAlways = 0; // for tests and measurements
    inline constexpr std::int64_t kKeepYears = 1; // archive_rule.keep_years, as migration 020 sets it for every career; the least the books of a year need
    inline constexpr const char* kArchiveGroup = "archive"; // the business group of closing entries

    inline constexpr std::int64_t kCatchUpYears = 3;        // the most that is condensed in a year; the cut moves every first of January
    inline constexpr std::uint32_t kFameMonth = 2, kEventsMonth = 3; // once a year

    /** Condenses this month's share, in the caller's transaction. */
    bool archive_month(persistence::sqlite::SqliteConnection& conn, std::int64_t at, std::string* error_message);
}

#endif
