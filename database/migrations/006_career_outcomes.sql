-- T5 career outcomes (rule t5-outcome-1, provisional; ADR 0009).
-- A completed theatrical run leaves one public record, moves the producer's
-- reputation and the credited talent's popularity in the markets the film
-- played. Track records, the film library and casting read the same public
-- figures for generated history and simulated releases alike.

CREATE TABLE film_result(
  movie_id INTEGER PRIMARY KEY REFERENCES movie(id),
  run_id INTEGER NOT NULL UNIQUE REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),      -- headline market: the producer's home market if it played there
  released_at INTEGER NOT NULL,
  completed_at INTEGER NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  audience_score INTEGER NOT NULL CHECK(audience_score BETWEEN 0 AND 100),
  markets INTEGER NOT NULL CHECK(markets>=1),
  total_admissions INTEGER NOT NULL CHECK(total_admissions>=admissions),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(completed_at>=released_at)
);
CREATE INDEX film_result_market ON film_result(market_id,released_at);
CREATE TRIGGER film_result_immutable BEFORE UPDATE ON film_result
BEGIN
  SELECT RAISE(ABORT,'film results are immutable');
END;
CREATE TRIGGER film_result_no_delete BEFORE DELETE ON film_result
BEGIN
  SELECT RAISE(ABORT,'film results are immutable');
END;

CREATE TABLE reputation_history(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  at_minute INTEGER NOT NULL,
  before_rating INTEGER NOT NULL CHECK(before_rating BETWEEN 0 AND 10000),
  after_rating INTEGER NOT NULL CHECK(after_rating BETWEEN 0 AND 10000),
  reason TEXT NOT NULL CHECK(reason IN('release_verdict')),
  run_id INTEGER REFERENCES release_run(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  UNIQUE(company_id,reason,run_id)
);
CREATE INDEX reputation_history_by_company ON reputation_history(company_id,at_minute);

-- One public box-office record per film: generated history or a simulated release.
CREATE VIEW public_release AS
  SELECT movie_id,market_id,released_at,currency_code,gross_minor,admissions,audience_score,'history' AS origin
    FROM historical_release
  UNION ALL
  SELECT movie_id,market_id,released_at,currency_code,gross_minor,admissions,audience_score,'release' AS origin
    FROM film_result;
