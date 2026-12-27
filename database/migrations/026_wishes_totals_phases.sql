-- T7.10 (ADR 0035): a wishlist of people, what a film collected in all countries together, and phases of a franchise that are announced as a whole.

-- People the player's studio wants to work with. Nobody else sees it.
CREATE TABLE talent_wish(
  company_id INTEGER NOT NULL REFERENCES company(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  added_at INTEGER NOT NULL,
  fame_then INTEGER NOT NULL CHECK(fame_then BETWEEN 0 AND 10000), -- at home, on the day they were added
  busy INTEGER NOT NULL DEFAULT 0 CHECK(busy IN(0,1)),             -- when the studio last looked; a letter tells when they are free again
  told_leaving INTEGER NOT NULL DEFAULT 0 CHECK(told_leaving IN(0,1)),
  PRIMARY KEY(company_id,person_id)
) WITHOUT ROWID;

-- What a run sold in all countries together, in dollars and in the money of the player's country, at the rates of the day it ended.
-- A film from before the career has no run: it is counted once with run_id NULL.
CREATE TABLE run_collection(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  run_id INTEGER UNIQUE REFERENCES release_run(id),
  kind TEXT NOT NULL CHECK(kind IN('original','re_release')),
  counted_at INTEGER NOT NULL,
  countries INTEGER NOT NULL CHECK(countries>=0),
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  dollar_cents INTEGER NOT NULL CHECK(dollar_cents>=0),
  total_minor INTEGER NOT NULL CHECK(total_minor>=0),
  home_minor INTEGER NOT NULL CHECK(home_minor BETWEEN 0 AND total_minor), -- of it in the country of the film's own studio
  currency_code TEXT NOT NULL REFERENCES currency(code)
);
CREATE INDEX run_collection_by_movie ON run_collection(movie_id);
CREATE UNIQUE INDEX run_collection_history ON run_collection(movie_id) WHERE run_id IS NULL;
CREATE TRIGGER run_collection_immutable BEFORE UPDATE ON run_collection
BEGIN SELECT RAISE(ABORT,'what a finished run collected never changes'); END;
CREATE TRIGGER run_collection_no_delete BEFORE DELETE ON run_collection
BEGIN SELECT RAISE(ABORT,'what a finished run collected never changes'); END;

-- A phase is announced with all of its films and the quarter each is promised for (planned_for: its first day).
ALTER TABLE franchise_phase ADD COLUMN announced_at INTEGER;
ALTER TABLE franchise_phase ADD COLUMN ended_at INTEGER CHECK(ended_at IS NULL OR announced_at IS NOT NULL);
ALTER TABLE franchise_phase ADD COLUMN outcome TEXT CHECK(outcome IS NULL OR outcome IN('kept','broken','given_up'));
ALTER TABLE franchise_film ADD COLUMN planned_for INTEGER;
CREATE INDEX franchise_phase_announced ON franchise_phase(announced_at) WHERE announced_at IS NOT NULL;
CREATE INDEX franchise_phase_ended ON franchise_phase(ended_at) WHERE ended_at IS NOT NULL;
CREATE INDEX franchise_film_by_phase ON franchise_film(phase_id) WHERE phase_id IS NOT NULL;

-- The public also remembers a phase that came as it was promised.
CREATE TABLE franchise_standing_v2(
  id INTEGER PRIMARY KEY,
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  film_id INTEGER NOT NULL REFERENCES franchise_film(id),
  reason TEXT NOT NULL CHECK(reason IN('film','dropped_plan','phase_kept')),
  at_minute INTEGER NOT NULL,
  before_standing INTEGER CHECK(before_standing BETWEEN 0 AND 10000),
  after_standing INTEGER NOT NULL CHECK(after_standing BETWEEN 0 AND 10000),
  UNIQUE(franchise_id,film_id,reason)
);
INSERT INTO franchise_standing_v2(id,franchise_id,film_id,reason,at_minute,before_standing,after_standing)
  SELECT id,franchise_id,film_id,reason,at_minute,before_standing,after_standing FROM franchise_standing;
DROP TABLE franchise_standing;
ALTER TABLE franchise_standing_v2 RENAME TO franchise_standing;
CREATE INDEX franchise_standing_by_time ON franchise_standing(franchise_id,at_minute);
CREATE TRIGGER franchise_standing_immutable BEFORE UPDATE ON franchise_standing
BEGIN SELECT RAISE(ABORT,'franchise standing records are immutable'); END;
CREATE TRIGGER franchise_standing_no_delete BEFORE DELETE ON franchise_standing
BEGIN SELECT RAISE(ABORT,'franchise standing records are immutable'); END;
