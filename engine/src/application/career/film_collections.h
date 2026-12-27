#ifndef GREENLIGHT_APPLICATION_CAREER_FILM_COLLECTIONS_H
#define GREENLIGHT_APPLICATION_CAREER_FILM_COLLECTIONS_H

#include <cstdint>
#include <string>

namespace greenlight::persistence::sqlite
{
    class SqliteConnection;
}

/**
 * T7.10 the total collection of a film: what it sold in all countries together (ADR 0035).
 *
 * Every country has its own money, so a sum needs exchange rates, and rates
 * move. A run that is over is added up once, at the rates of that day, and
 * never again: the total of an old film stays what it was. A run that is still
 * on counts at the rates of today. Totals are kept in the money of the
 * player's country and in dollars.
 */
namespace greenlight::application::career
{
    /** Adds up a run that has just ended. Does nothing when it was counted before. */
    bool record_collection(persistence::sqlite::SqliteConnection& conn, std::int64_t run_id, std::int64_t now, std::string* error_message);

    /**
     * Films from before the career, and in careers that predate T7.10 every run that is over, at the rates of the day it ended.
     * Call inside a transaction, or on its own.
     */
    bool ensure_collections(persistence::sqlite::SqliteConnection& conn, std::string* error_message);
}

#endif
