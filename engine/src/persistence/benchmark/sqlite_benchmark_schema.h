#ifndef GREENLIGHT_PERSISTENCE_BENCHMARK_SQLITE_BENCHMARK_SCHEMA_H
#define GREENLIGHT_PERSISTENCE_BENCHMARK_SQLITE_BENCHMARK_SCHEMA_H

namespace greenlight::persistence::benchmark
{
    /**
     * Seven-table synthetic benchmark schema for T1.4 SQLite evaluation.
     * Mirrors T1.2 world entity relationships plus synthetic financial_record rows.
     */
    inline constexpr const char* kBenchmarkSchemaSql = R"SQL(
        CREATE TABLE market (
            id INTEGER PRIMARY KEY,
            demand INTEGER NOT NULL CHECK(demand BETWEEN 1 AND 100)
        );

        CREATE TABLE studio (
            id INTEGER PRIMARY KEY,
            market_id INTEGER NOT NULL REFERENCES market(id),
            cash INTEGER NOT NULL CHECK(cash >= 0)
        );

        CREATE TABLE actor (
            id INTEGER PRIMARY KEY,
            market_id INTEGER NOT NULL REFERENCES market(id),
            skill INTEGER NOT NULL CHECK(skill BETWEEN 1 AND 100),
            popularity INTEGER NOT NULL CHECK(popularity BETWEEN 1 AND 100)
        );

        CREATE TABLE director (
            id INTEGER PRIMARY KEY,
            market_id INTEGER NOT NULL REFERENCES market(id),
            skill INTEGER NOT NULL CHECK(skill BETWEEN 1 AND 100),
            popularity INTEGER NOT NULL CHECK(popularity BETWEEN 1 AND 100)
        );

        CREATE TABLE movie (
            id INTEGER PRIMARY KEY,
            studio_id INTEGER NOT NULL REFERENCES studio(id),
            director_id INTEGER NOT NULL REFERENCES director(id),
            lead_actor_id INTEGER NOT NULL REFERENCES actor(id),
            release_year INTEGER NOT NULL CHECK(release_year BETWEEN 2000 AND 2025)
        );

        CREATE TABLE cinema_screen (
            id INTEGER PRIMARY KEY,
            market_id INTEGER NOT NULL REFERENCES market(id),
            seating_capacity INTEGER NOT NULL CHECK(seating_capacity BETWEEN 50 AND 500)
        );

        CREATE TABLE financial_record (
            id INTEGER PRIMARY KEY,
            studio_id INTEGER NOT NULL REFERENCES studio(id),
            movie_id INTEGER NOT NULL REFERENCES movie(id),
            record_day INTEGER NOT NULL CHECK(record_day >= 1),
            amount_minor INTEGER NOT NULL CHECK(amount_minor >= 0),
            kind INTEGER NOT NULL CHECK(kind BETWEEN 1 AND 4)
        );
    )SQL";

    inline constexpr const char* kBenchmarkIndexesSql = R"SQL(
        CREATE INDEX idx_studio_market ON studio(market_id);
        CREATE INDEX idx_actor_market_pop ON actor(market_id, popularity DESC, id);
        CREATE INDEX idx_director_market_skill ON director(market_id, skill DESC, id);
        CREATE INDEX idx_movie_studio_year ON movie(studio_id, release_year DESC, id);
        CREATE INDEX idx_movie_actor_year ON movie(lead_actor_id, release_year DESC, id);
        CREATE INDEX idx_movie_director_year ON movie(director_id, release_year DESC, id);
        CREATE INDEX idx_screen_market_cap ON cinema_screen(market_id, seating_capacity);
        CREATE INDEX idx_fin_studio_day ON financial_record(studio_id, record_day, id);
        -- Trailing amount_minor makes idx_fin_movie_day covering for Q11/Q12/Q19/Q20
        -- without adding a redundant financial_record index or altering Q09 sort order.
        CREATE INDEX idx_fin_movie_day ON financial_record(movie_id, record_day, id, amount_minor);
    )SQL";
}

#endif
