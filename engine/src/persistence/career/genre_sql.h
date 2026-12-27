#ifndef GREENLIGHT_PERSISTENCE_CAREER_GENRE_SQL_H
#define GREENLIGHT_PERSISTENCE_CAREER_GENRE_SQL_H

/**
 * What kind of film a row is, in words: "Action" or "Action, Comedy" (T7.9).
 * `row` is the alias of the table with second_genre_code; `g` is the genre
 * joined on its genre_code. A macro, because the statements around it are literals.
 */
#define GREENLIGHT_GENRE_NAMES_OF(second_code, between) "g.name||COALESCE('" between "'||(SELECT g9.name FROM genre g9 WHERE g9.code=" second_code "),'')"
#define GREENLIGHT_GENRE_NAMES(row, between) GREENLIGHT_GENRE_NAMES_OF(row ".second_genre_code", between)

#endif
