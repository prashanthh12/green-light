#ifndef GREENLIGHT_PERSISTENCE_CAREER_CAREER_QUERIES_H
#define GREENLIGHT_PERSISTENCE_CAREER_CAREER_QUERIES_H

#include "../sqlite/sqlite_connection.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace greenlight::persistence::career
{
    /**
     * Public read models for the presentation layer. Queries run on a separate
     * read-only connection and only ever select information the player is
     * allowed to see: hidden talent attributes, hidden quality scores and other
     * companies' finances are never part of a result.
     */

    struct QueryValue
    {
        enum class Kind : std::uint8_t { Null = 0, Int = 1, Text = 2 };
        Kind kind = Kind::Null;
        std::int64_t i = 0;
        std::string s;
    };

    using QueryRow = std::vector<std::pair<std::string, QueryValue>>;

    struct PageRequest
    {
        std::string kind;           // markets, companies, people, movies, inbox, events, market_history, filmography, accounts,
                                    // T3: projects, industry_projects, project_roles, offers, contracts, tasks, spend, pitches,
                                    // campaigns, scripts, auditions, incidents
                                    // T4: releases, release_markets, box_office_daily, box_office_chart, cinebook,
                                    // cinebook_hourly, settlements, circuits, programme, distributors, release_calendar
                                    // T5: reputation_history, movie_profile, movie_credits, movie_markets, person_profile,
                                    // person_popularity
                                    // T6.4: award_editions, award_nominations, movie_awards, person_awards, award_entries
                                    // T6.7: company_profile, studio_years, studio_ranking, industry_years, industry_changes, market_years
                                    // T6.8: cinebook_films, cinebook_countries, cinebook_days, cinebook_chains, cinebook_requests, cinebook_daily,
                                    // cinebook_records, cinebook_milestones
                                    // T6.10: effects_bids, effects_contracts, effects_films
                                    // T7.11: person_specialities (entity_id: person)
                                    // T7.16: movie_standing (entity_id: movie)
                                    // T7.17: studio_board, studio_films (entity_id: studio, none: the player's; role film: a film), studio_countries
                                    // T7.19: partnerships (role: running, ended, project), partner_talks (role: open, waiting, project), partner_offers (entity_id: talks),
                                    // partner_candidates (entity_id: project)
                                    // T7.4: businesses (application/career/businesses.h, from the runtime), business_months (entity_id: ownership)
                                    // T7.3: finance_films, finance_dues, finance_entries (application/career/finance_reports.h, from the runtime)
                                    // T6.1: formats, format_networks, box_office_formats, movie_versions, mastering_jobs
        std::int64_t offset = 0;
        std::int32_t limit = 50;    // 1..500
        std::string sort;           // whitelisted per kind; empty = default
        bool ascending = true;
        std::int64_t market_id = 0; // 0 = any
        std::string role;           // companies: studio/distributor/exhibitor/ott/effects; people: actor/director/writer/cinematographer/composer/editor;
                                    // box_office_daily, cinebook, cinebook_hourly: "all" for one row for all countries together
        std::string text;           // name/title contains (case-insensitive ASCII)
        std::string state;          // people: working/leaving/retired; companies: active/closed; empty = all
        std::int64_t entity_id = 0; // market_history: market; filmography: person; movies: studio
        std::string format;         // CineBook: a screen format code; empty = all
        std::string language;       // CineBook: a language code; empty = all
        std::string gender;         // people: female or male; empty = all (T7.11)
        std::string genre;          // people: at home in this genre; empty = all (T7.11)
        std::int64_t from_age = 0, to_age = 0;                       // people: both ends count; 0 = open (T7.16)
        std::int64_t least_earned_minor = 0, most_earned_minor = 0; // people: earned in their career, from one amount up to below another; 0 = open (T7.16)
    };

    struct QueryPage
    {
        bool ok = false;
        std::string error;
        std::int64_t total = 0;
        std::int64_t offset = 0;
        std::vector<QueryRow> rows;
    };

    /** T7.17 a studio gets a place by its audience score once so many of its films have one (provisional). */
    inline constexpr std::int64_t kScoredFilms = 3;

    /** T7.17 where a film stands by total collection: among all films, and among those that opened in the same year. */
    struct FilmPlace
    {
        std::int32_t year = 0;
        std::int64_t ever_place = 0, ever_films = 0, year_place = 0, year_films = 0;
    };
    /** Every film that was in cinemas, by its id. */
    bool read_film_places(sqlite::SqliteConnection& reader, std::map<std::int64_t, FilmPlace>& out, std::string* error_message);

    QueryPage query_page(sqlite::SqliteConnection& reader, const PageRequest& request);

    struct CareerSummary
    {
        std::string uuid;
        std::string studio_name;
        std::string founder_name;
        std::int64_t start_minute = 0;
        std::int64_t current_minute = 0;
        std::int64_t revision = 0;
        std::int64_t player_company_id = 0;
        std::int64_t home_market_id = 0;
        std::string home_market_name;
        std::string currency_code;
        std::string currency_symbol;
        std::int64_t minor_scale = 2;
        std::int64_t cash_minor = 0;
        std::int64_t unread_inbox = 0;
        std::int64_t pending_decisions = 0;
        std::int64_t blocking_decisions = 0;
        std::int64_t next_event_minute = -1;
        std::string next_event_kind;
        std::int64_t markets = 0;
        std::int64_t companies = 0;
        std::int64_t people = 0;
        std::int64_t movies = 0;
        std::string world_preset;
        std::int64_t seed = 0;
        // T5 studio standing
        std::int64_t reputation = 0;        // 0..10000, public
        std::int64_t committed_minor = 0;   // open commitments in the operating currency
        std::int64_t films_released = 0;    // the player's runs that reached cinemas
    };

    bool read_career_summary(sqlite::SqliteConnection& reader, CareerSummary& out, std::string* error_message);

    /** Balance of the player's cash account: posted debits minus credits. */
    bool read_company_cash(sqlite::SqliteConnection& reader, std::int64_t company_id, std::int64_t& out_minor, std::string* error_message);
}

#endif
