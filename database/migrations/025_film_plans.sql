-- T7.9 how a film is planned (ADR 0034): two genres, names for the characters, and a cost that comes from how the film is made.

ALTER TABLE project ADD COLUMN second_genre_code TEXT REFERENCES genre(code) CHECK(second_genre_code IS NULL OR second_genre_code<>genre_code);
ALTER TABLE movie ADD COLUMN second_genre_code TEXT REFERENCES genre(code) CHECK(second_genre_code IS NULL OR second_genre_code<>genre_code);
ALTER TABLE project_pitch ADD COLUMN second_genre_code TEXT REFERENCES genre(code) CHECK(second_genre_code IS NULL OR second_genre_code<>genre_code);
ALTER TABLE franchise_film ADD COLUMN second_genre_code TEXT REFERENCES genre(code) CHECK(second_genre_code IS NULL OR second_genre_code<>genre_code);

-- Who an actor plays. In the films of a franchise the character itself is known (project_character), and this stays empty.
ALTER TABLE project_role ADD COLUMN character_name TEXT CHECK(character_name IS NULL OR length(character_name) BETWEEN 1 AND 48);
ALTER TABLE movie_credit ADD COLUMN character_name TEXT CHECK(character_name IS NULL OR length(character_name) BETWEEN 1 AND 48);

-- How a film is made. Its cost and its size (project_plan) follow from it. A film without a row is made alike in everything, as large as its size says.
CREATE TABLE shoot_plan(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  crew_level INTEGER NOT NULL CHECK(crew_level BETWEEN 0 AND 5),
  sets_level INTEGER NOT NULL CHECK(sets_level BETWEEN 0 AND 5),
  places_level INTEGER NOT NULL CHECK(places_level BETWEEN 0 AND 5),
  shooting_days INTEGER NOT NULL CHECK(shooting_days BETWEEN 1 AND 400),
  planned_at INTEGER,                                        -- NULL while it is only the game's own suggestion
  least_tickets INTEGER NOT NULL DEFAULT 0 CHECK(least_tickets>=0) -- what people who work for a share were promised
);
