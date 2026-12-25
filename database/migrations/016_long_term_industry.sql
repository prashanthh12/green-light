-- The Greenlight career database, migration 016: the industry over many years
-- (ADR 0021). People age, retire and are followed by newcomers, studios close
-- and are founded, and every country's cinemas follow its own course. Nobody
-- and nothing is ever deleted: a career that has ended stays on record.

-- ------------------------------------------------------------ people and companies

-- From this minute a person takes no new work. What is signed is finished first.
ALTER TABLE person ADD COLUMN stops_at INTEGER;
ALTER TABLE person ADD COLUMN retired_at INTEGER;
ALTER TABLE company ADD COLUMN closed_at INTEGER;
-- Since when a rival studio cannot pay for even the smallest film and has nothing in the works.
ALTER TABLE studio_profile ADD COLUMN trouble_since INTEGER;
CREATE INDEX person_stopping ON person(stops_at) WHERE stops_at IS NOT NULL AND retired_at IS NULL;

CREATE TRIGGER person_retires_for_good BEFORE UPDATE OF status,retired_at ON person WHEN OLD.status='retired'
BEGIN SELECT RAISE(ABORT,'a career that has ended stays ended'); END;
CREATE TRIGGER company_closes_for_good BEFORE UPDATE OF status,closed_at ON company WHEN OLD.status='failed'
BEGIN SELECT RAISE(ABORT,'a company that has closed stays closed'); END;

-- How many people of each profession and how many studios each country had when
-- counting began. Newcomers and new studios keep the industry near this size.
CREATE TABLE industry_base(
  kind TEXT NOT NULL CHECK(kind IN('actor','director','writer','studio')),
  market_id INTEGER NOT NULL REFERENCES market(id),
  number INTEGER NOT NULL CHECK(number>=0),
  PRIMARY KEY(kind,market_id)
) WITHOUT ROWID;

-- ------------------------------------------------------------ countries

-- Where cinema-going in a country is heading, for some years at a time.
CREATE TABLE market_course(
  market_id INTEGER NOT NULL REFERENCES market(id),
  from_minute INTEGER NOT NULL,
  until_minute INTEGER NOT NULL,
  course TEXT NOT NULL CHECK(course IN('growing','steady','shrinking')),
  yearly_bp INTEGER NOT NULL CHECK(yearly_bp BETWEEN -2000 AND 2000),
  from_admissions_milli INTEGER NOT NULL CHECK(from_admissions_milli>=0),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  PRIMARY KEY(market_id,from_minute),
  CHECK(until_minute>from_minute)
) WITHOUT ROWID;
CREATE TRIGGER market_course_immutable BEFORE UPDATE ON market_course
BEGIN SELECT RAISE(ABORT,'a course that was taken stays on record'); END;
CREATE TRIGGER market_course_no_delete BEFORE DELETE ON market_course
BEGIN SELECT RAISE(ABORT,'a course that was taken stays on record'); END;

-- ------------------------------------------------------------ what changed

CREATE TABLE industry_change(
  id INTEGER PRIMARY KEY,
  kind TEXT NOT NULL CHECK(kind IN('newcomer','retiring','retired','new_profession','studio_founded','studio_closed','studio_growing','studio_shrinking')),
  at_minute INTEGER NOT NULL,
  market_id INTEGER NOT NULL REFERENCES market(id),
  person_id INTEGER REFERENCES person(id),            -- with studio_founded: who founded it, when that is somebody known
  company_id INTEGER REFERENCES company(id),
  value INTEGER,                                      -- films made; the day a farewell ends; films planned at a time
  detail TEXT,                                        -- where a newcomer comes from, or the new profession
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(kind NOT IN('newcomer','retiring','retired','new_profession') OR (person_id IS NOT NULL AND company_id IS NULL)),
  CHECK((kind IN('studio_founded','studio_closed','studio_growing','studio_shrinking'))=(company_id IS NOT NULL))
);
CREATE INDEX industry_change_by_time ON industry_change(at_minute,id);
CREATE INDEX industry_change_by_person ON industry_change(person_id,at_minute) WHERE person_id IS NOT NULL;
CREATE INDEX industry_change_by_company ON industry_change(company_id,at_minute) WHERE company_id IS NOT NULL;
CREATE UNIQUE INDEX industry_change_person_once ON industry_change(kind,person_id) WHERE kind IN('newcomer','retiring','retired');
CREATE UNIQUE INDEX industry_change_company_once ON industry_change(kind,company_id) WHERE kind IN('studio_founded','studio_closed');
CREATE TRIGGER industry_change_immutable BEFORE UPDATE ON industry_change
BEGIN SELECT RAISE(ABORT,'the record of the industry never changes'); END;
CREATE TRIGGER industry_change_no_delete BEFORE DELETE ON industry_change
BEGIN SELECT RAISE(ABORT,'the record of the industry never changes'); END;

-- ------------------------------------------------------------ the books of a year

CREATE TABLE market_year(
  market_id INTEGER NOT NULL REFERENCES market(id),
  year INTEGER NOT NULL,
  population INTEGER NOT NULL,
  admissions_per_capita_milli INTEGER NOT NULL,
  avg_ticket_price_minor INTEGER NOT NULL,
  demand_index INTEGER NOT NULL,
  inflation_bp INTEGER NOT NULL,
  screens INTEGER NOT NULL CHECK(screens>=0),
  films INTEGER NOT NULL CHECK(films>=0),              -- of this world's studios that played there
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  best_movie_id INTEGER REFERENCES movie(id),
  best_admissions INTEGER NOT NULL DEFAULT 0 CHECK(best_admissions>=0),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  PRIMARY KEY(market_id,year)
) WITHOUT ROWID;
CREATE TRIGGER market_year_immutable BEFORE UPDATE ON market_year
BEGIN SELECT RAISE(ABORT,'the books of a year are closed'); END;
CREATE TRIGGER market_year_no_delete BEFORE DELETE ON market_year
BEGIN SELECT RAISE(ABORT,'the books of a year are closed'); END;

CREATE TABLE studio_year(
  company_id INTEGER NOT NULL REFERENCES company(id),
  year INTEGER NOT NULL,
  place INTEGER NOT NULL CHECK(place>0),               -- by what cinemas took for its films everywhere
  films INTEGER NOT NULL CHECK(films>=0),              -- opened in this year
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),  -- in the studio's own currency
  reputation INTEGER NOT NULL CHECK(reputation BETWEEN 0 AND 10000),
  best_movie_id INTEGER REFERENCES movie(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  PRIMARY KEY(company_id,year)
) WITHOUT ROWID;
CREATE INDEX studio_year_by_place ON studio_year(year,place);
CREATE TRIGGER studio_year_immutable BEFORE UPDATE ON studio_year
BEGIN SELECT RAISE(ABORT,'the books of a year are closed'); END;
CREATE TRIGGER studio_year_no_delete BEFORE DELETE ON studio_year
BEGIN SELECT RAISE(ABORT,'the books of a year are closed'); END;

-- ------------------------------------------------------------ balances

-- What every account holds, kept up to date as entries are posted, so that a
-- question about money costs the same in the thirtieth year as in the first.
-- The journal stays the truth: this always equals the sum of its posted lines.
CREATE TABLE account_total(
  account_id INTEGER PRIMARY KEY REFERENCES account(id),
  balance_minor INTEGER NOT NULL                       -- debits minus credits
);
INSERT INTO account_total(account_id,balance_minor)
  SELECT l.account_id,sum(l.debit_minor)-sum(l.credit_minor) FROM journal_line l JOIN journal_entry e ON e.id=l.entry_id WHERE e.state='posted' GROUP BY l.account_id;
CREATE TRIGGER journal_total AFTER UPDATE OF state ON journal_entry WHEN NEW.state='posted' AND OLD.state='draft'
BEGIN
  INSERT INTO account_total(account_id,balance_minor)
    SELECT account_id,sum(debit_minor)-sum(credit_minor) FROM journal_line WHERE entry_id=NEW.id GROUP BY account_id
    ON CONFLICT(account_id) DO UPDATE SET balance_minor=balance_minor+excluded.balance_minor;
END;

-- ------------------------------------------------------------ widened lists

-- What a studio did years ago counts less and less, and one that shows nothing for a year is forgotten sooner.
CREATE TABLE reputation_history_v3(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  at_minute INTEGER NOT NULL,
  before_rating INTEGER NOT NULL CHECK(before_rating BETWEEN 0 AND 10000),
  after_rating INTEGER NOT NULL CHECK(after_rating BETWEEN 0 AND 10000),
  reason TEXT NOT NULL CHECK(reason IN('release_verdict','award_nomination','award_win','festival_selection','festival_prize','passing_year','quiet_year')),
  run_id INTEGER REFERENCES release_run(id),
  award_nomination_id INTEGER REFERENCES award_nomination(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((reason='release_verdict')=(run_id IS NOT NULL)),
  CHECK((reason NOT IN('release_verdict','passing_year','quiet_year'))=(award_nomination_id IS NOT NULL)),
  UNIQUE(company_id,reason,run_id),
  UNIQUE(company_id,reason,award_nomination_id)
);
INSERT INTO reputation_history_v3(id,company_id,at_minute,before_rating,after_rating,reason,run_id,award_nomination_id,rule_version_id)
  SELECT id,company_id,at_minute,before_rating,after_rating,reason,run_id,award_nomination_id,rule_version_id FROM reputation_history;
DROP TABLE reputation_history;
ALTER TABLE reputation_history_v3 RENAME TO reputation_history;
CREATE INDEX reputation_history_by_company ON reputation_history(company_id,at_minute);
CREATE UNIQUE INDEX reputation_of_a_year ON reputation_history(company_id,at_minute) WHERE reason IN('passing_year','quiet_year');

-- News about the industry itself.
CREATE TABLE news_item_v2(
  id INTEGER PRIMARY KEY,
  published_at INTEGER NOT NULL,
  topic TEXT NOT NULL CHECK(topic IN('project','casting','trailer','release','box_office','reviews','awards','deal','franchise','showcase','milestone','record','talk','rumour','industry')),
  reliability TEXT NOT NULL CHECK(reliability IN('official','reported','rumour')),
  template_key TEXT NOT NULL,
  source_kind TEXT NOT NULL,
  source_id INTEGER NOT NULL,
  headline TEXT NOT NULL,
  body TEXT NOT NULL,
  weight INTEGER NOT NULL CHECK(weight BETWEEN 0 AND 100),
  company_id INTEGER REFERENCES company(id),
  project_id INTEGER REFERENCES project(id),
  movie_id INTEGER REFERENCES movie(id),
  person_id INTEGER REFERENCES person(id),
  market_id INTEGER REFERENCES market(id),
  rumour_id INTEGER REFERENCES rumour(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(reliability<>'rumour' OR (topic='rumour' AND rumour_id IS NOT NULL)),
  UNIQUE(template_key,source_kind,source_id)
);
INSERT INTO news_item_v2(id,published_at,topic,reliability,template_key,source_kind,source_id,headline,body,weight,company_id,project_id,movie_id,person_id,market_id,rumour_id,rule_version_id)
  SELECT id,published_at,topic,reliability,template_key,source_kind,source_id,headline,body,weight,company_id,project_id,movie_id,person_id,market_id,rumour_id,rule_version_id FROM news_item;
DROP TABLE news_item;
ALTER TABLE news_item_v2 RENAME TO news_item;
CREATE INDEX news_item_by_time ON news_item(published_at,id);
CREATE INDEX news_item_by_project ON news_item(project_id,published_at) WHERE project_id IS NOT NULL;
CREATE INDEX news_item_by_company ON news_item(company_id,published_at) WHERE company_id IS NOT NULL;
CREATE INDEX news_item_by_person ON news_item(person_id,published_at) WHERE person_id IS NOT NULL;
CREATE TRIGGER news_item_immutable BEFORE UPDATE ON news_item
BEGIN SELECT RAISE(ABORT,'published news never changes'); END;
CREATE TRIGGER news_item_no_delete BEFORE DELETE ON news_item
BEGIN SELECT RAISE(ABORT,'published news never changes'); END;
