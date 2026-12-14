-- The Greenlight career database, migration 003: projects, movies, credits and
-- the generated pre-career history. Historical releases are retained summaries
-- (source='generated_history'), not screening-level receipts; T4 adds the live
-- release/screening/receipt tables for films released during play.

CREATE TABLE project(
  id INTEGER PRIMARY KEY,
  lead_company_id INTEGER NOT NULL REFERENCES company(id),
  working_title TEXT NOT NULL,
  genre_code TEXT NOT NULL REFERENCES genre(code),
  language_code TEXT NOT NULL REFERENCES language(code),
  created_at INTEGER NOT NULL,
  stage TEXT NOT NULL CHECK(stage IN('development','preproduction','shooting','postproduction','release_ready','released','catalogue','suspended','cancelled')),
  budget_minor INTEGER CHECK(budget_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  origin TEXT NOT NULL CHECK(origin IN('generated_history','career'))
);
CREATE INDEX project_studio_stage ON project(lead_company_id,stage,id);

CREATE TABLE movie(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL UNIQUE REFERENCES project(id),
  title TEXT NOT NULL,
  genre_code TEXT NOT NULL REFERENCES genre(code),
  language_code TEXT NOT NULL REFERENCES language(code),
  runtime_minutes INTEGER NOT NULL CHECK(runtime_minutes>0),
  created_at INTEGER NOT NULL
);
CREATE INDEX movie_title ON movie(title COLLATE NOCASE,id);

CREATE TABLE movie_credit(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  role_kind TEXT NOT NULL CHECK(role_kind IN('director','writer','lead_actor','supporting_actor')),
  billing_order INTEGER NOT NULL CHECK(billing_order>=1),
  UNIQUE(movie_id,role_kind,billing_order),
  UNIQUE(movie_id,person_id,role_kind)
);
CREATE INDEX credit_person ON movie_credit(person_id,movie_id);

-- Internal, versioned quality estimate; distinct from audience score and revenue.
CREATE TABLE quality_assessment(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  assessed_at INTEGER NOT NULL,
  overall_score INTEGER NOT NULL CHECK(overall_score BETWEEN 0 AND 10000),
  visibility TEXT NOT NULL CHECK(visibility IN('hidden','public')),
  UNIQUE(movie_id,rule_version_id,assessed_at)
);

CREATE TABLE historical_release(
  movie_id INTEGER PRIMARY KEY REFERENCES movie(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  released_at INTEGER NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  audience_score INTEGER NOT NULL CHECK(audience_score BETWEEN 0 AND 100),
  source TEXT NOT NULL CHECK(source IN('generated_history'))
);
CREATE INDEX historical_release_market ON historical_release(market_id,released_at);
CREATE INDEX historical_release_gross ON historical_release(currency_code,gross_minor,movie_id);
