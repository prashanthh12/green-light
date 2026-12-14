-- The Greenlight career database, migration 001: career metadata, reference data,
-- world identity (markets, companies, people) and the deterministic calendar.
-- Applied by engine/src/persistence/career/career_schema.cpp inside one transaction.
-- Embedded into the engine by tools/database/embed_migrations.py; never edit an
-- applied migration: add a new numbered file instead (checksums are verified).

CREATE TABLE rule_version(
  id INTEGER PRIMARY KEY,
  module TEXT NOT NULL,
  version TEXT NOT NULL,
  status TEXT NOT NULL CHECK(status IN('approved','provisional','test_only')),
  config_hash TEXT NOT NULL,
  config_json TEXT NOT NULL,
  UNIQUE(module,version)
);

CREATE TABLE currency(
  code TEXT PRIMARY KEY NOT NULL CHECK(length(code)=3),
  name TEXT NOT NULL,
  symbol TEXT NOT NULL,
  minor_scale INTEGER NOT NULL CHECK(minor_scale BETWEEN 0 AND 6)
);

CREATE TABLE language(
  code TEXT PRIMARY KEY NOT NULL,
  name TEXT NOT NULL
);

CREATE TABLE genre(
  code TEXT PRIMARY KEY NOT NULL,
  name TEXT NOT NULL
);

CREATE TABLE market(
  id INTEGER PRIMARY KEY,
  code TEXT NOT NULL UNIQUE,
  name TEXT NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code),
  language_code TEXT NOT NULL REFERENCES language(code),
  timezone_key TEXT NOT NULL,
  utc_offset_minutes INTEGER NOT NULL CHECK(utc_offset_minutes BETWEEN -720 AND 840)
);

-- Historical economic indicators; a new row per review, never overwritten.
CREATE TABLE market_snapshot(
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  population INTEGER NOT NULL CHECK(population>0),
  admissions_per_capita_milli INTEGER NOT NULL CHECK(admissions_per_capita_milli>=0),
  avg_ticket_price_minor INTEGER NOT NULL CHECK(avg_ticket_price_minor>0),
  inflation_bp INTEGER NOT NULL CHECK(inflation_bp BETWEEN -5000 AND 50000),
  demand_index INTEGER NOT NULL CHECK(demand_index BETWEEN 0 AND 10000),
  PRIMARY KEY(market_id,at_minute)
) WITHOUT ROWID;

-- Shared business identity for the player and every autonomous company.
CREATE TABLE company(
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  home_market_id INTEGER NOT NULL REFERENCES market(id),
  operating_currency TEXT NOT NULL REFERENCES currency(code),
  founded_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('active','inactive','failed')),
  is_player INTEGER NOT NULL DEFAULT 0 CHECK(is_player IN(0,1)),
  reputation INTEGER NOT NULL CHECK(reputation BETWEEN 0 AND 10000)
);
CREATE UNIQUE INDEX company_single_player ON company(is_player) WHERE is_player=1;
CREATE INDEX company_market ON company(home_market_id,id);

CREATE TABLE company_role(
  company_id INTEGER NOT NULL REFERENCES company(id),
  role TEXT NOT NULL CHECK(role IN('studio','distributor','exhibitor','ott','technology')),
  PRIMARY KEY(company_id,role)
) WITHOUT ROWID;
CREATE INDEX company_role_by_role ON company_role(role,company_id);

CREATE TABLE person(
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  home_market_id INTEGER NOT NULL REFERENCES market(id),
  born_at INTEGER NOT NULL,
  debut_at INTEGER CHECK(debut_at>=born_at),
  status TEXT NOT NULL CHECK(status IN('active','retired','deceased'))
);
CREATE INDEX person_market ON person(home_market_id,id);

CREATE TABLE person_profession(
  person_id INTEGER NOT NULL REFERENCES person(id),
  profession TEXT NOT NULL CHECK(profession IN('actor','director','writer','technician','producer')),
  is_primary INTEGER NOT NULL CHECK(is_primary IN(0,1)),
  PRIMARY KEY(person_id,profession)
) WITHOUT ROWID;
CREATE INDEX profession_lookup ON person_profession(profession,person_id);

-- Craft and personality attributes; hidden values never leave public read models.
CREATE TABLE person_attribute(
  person_id INTEGER NOT NULL REFERENCES person(id),
  attribute_key TEXT NOT NULL,
  at_minute INTEGER NOT NULL,
  value INTEGER NOT NULL CHECK(value BETWEEN 0 AND 10000),
  visibility TEXT NOT NULL CHECK(visibility IN('hidden','public')),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  PRIMARY KEY(person_id,attribute_key,at_minute)
) WITHOUT ROWID;

-- Market-specific fame, snapshotted over time.
CREATE TABLE person_popularity(
  person_id INTEGER NOT NULL REFERENCES person(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  rating INTEGER NOT NULL CHECK(rating BETWEEN 0 AND 10000),
  PRIMARY KEY(person_id,market_id,at_minute)
) WITHOUT ROWID;
CREATE INDEX popularity_by_market ON person_popularity(market_id,rating,person_id);

CREATE TABLE career(
  id INTEGER PRIMARY KEY CHECK(id=1),
  uuid TEXT NOT NULL UNIQUE,
  display_name TEXT NOT NULL,
  seed INTEGER NOT NULL CHECK(seed BETWEEN 0 AND 4294967295),
  epoch TEXT NOT NULL,
  start_minute INTEGER NOT NULL,
  current_minute INTEGER NOT NULL CHECK(current_minute>=start_minute),
  revision INTEGER NOT NULL CHECK(revision>=0),
  next_sequence INTEGER NOT NULL CHECK(next_sequence>=1),
  rules_id INTEGER NOT NULL REFERENCES rule_version(id),
  player_company_id INTEGER NOT NULL REFERENCES company(id),
  reporting_currency TEXT NOT NULL REFERENCES currency(code),
  founder_name TEXT NOT NULL,
  difficulty TEXT NOT NULL,
  world_preset TEXT NOT NULL,
  generator_version TEXT NOT NULL,
  created_at_utc TEXT NOT NULL
);

CREATE TABLE rng_state(
  stream_key TEXT PRIMARY KEY NOT NULL,
  algorithm TEXT NOT NULL,
  version INTEGER NOT NULL,
  state BLOB NOT NULL
);

-- Deterministic event queue, processed in (due_minute, priority, sequence) order.
CREATE TABLE scheduled_event(
  id INTEGER PRIMARY KEY,
  due_minute INTEGER NOT NULL,
  priority INTEGER NOT NULL,
  sequence INTEGER NOT NULL UNIQUE CHECK(sequence>=1),
  kind TEXT NOT NULL,
  subject_id INTEGER,
  payload_version INTEGER NOT NULL,
  payload_json TEXT NOT NULL,
  state TEXT NOT NULL CHECK(state IN('pending','processed','cancelled')),
  processed_at INTEGER,
  CHECK((state='processed') = (processed_at IS NOT NULL))
);
CREATE INDEX event_due ON scheduled_event(due_minute,priority,sequence) WHERE state='pending';

-- Command idempotency: a retry with the same id returns the stored result.
CREATE TABLE processed_command(
  command_id TEXT PRIMARY KEY NOT NULL,
  kind TEXT NOT NULL,
  request_hash TEXT NOT NULL,
  result_json TEXT NOT NULL,
  revision INTEGER NOT NULL,
  at_minute INTEGER NOT NULL
);

CREATE TABLE inbox_item(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  source_event_id INTEGER REFERENCES scheduled_event(id),
  kind TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  title TEXT NOT NULL,
  body TEXT NOT NULL,
  read_at INTEGER,
  payload_version INTEGER NOT NULL,
  payload_json TEXT NOT NULL,
  UNIQUE(source_event_id,company_id,kind)
);
CREATE INDEX inbox_company_time ON inbox_item(company_id,created_at,id);

-- Decisions attached to inbox items; a pending blocking decision stops time.
CREATE TABLE decision(
  id INTEGER PRIMARY KEY,
  inbox_item_id INTEGER NOT NULL UNIQUE REFERENCES inbox_item(id),
  blocking INTEGER NOT NULL CHECK(blocking IN(0,1)),
  status TEXT NOT NULL CHECK(status IN('pending','resolved','expired')),
  options_json TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  resolved_at INTEGER,
  resolution TEXT,
  command_id TEXT,
  CHECK((status='pending') = (resolved_at IS NULL))
);
CREATE INDEX decision_pending ON decision(blocking,id) WHERE status='pending';
