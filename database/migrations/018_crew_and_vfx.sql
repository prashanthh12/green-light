-- The Greenlight career database, migration 018: the people behind the camera
-- and the companies that make visual effects (ADR 0024). A film can hire a
-- director of photography, a composer (the music director) and an editor with
-- the same offers and contracts as its cast. Visual effects are bought from a
-- company: it names a price, signs a contract and delivers.

-- ------------------------------------------------------------ widened lists

-- Offers, contracts, auditions and characters refer to a role, so its table is
-- rebuilt under its own name, with foreign keys checked at commit.
PRAGMA defer_foreign_keys=ON;
CREATE TABLE project_role_old AS SELECT * FROM project_role;
DROP TABLE project_role;
CREATE TABLE project_role(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  role_kind TEXT NOT NULL CHECK(role_kind IN('director','writer','lead_actor','supporting_actor','cinematographer','composer','editor')),
  billing_order INTEGER NOT NULL CHECK(billing_order>=1),
  required INTEGER NOT NULL CHECK(required IN(0,1)),
  UNIQUE(project_id,role_kind,billing_order)
);
INSERT INTO project_role(id,project_id,role_kind,billing_order,required) SELECT id,project_id,role_kind,billing_order,required FROM project_role_old;
DROP TABLE project_role_old;

-- Nominations and results refer to a category.
CREATE TABLE award_category_old AS SELECT * FROM award_category;
DROP TABLE award_category;
CREATE TABLE award_category(
  id INTEGER PRIMARY KEY,
  award_event_id INTEGER NOT NULL REFERENCES award_event(id),
  code TEXT NOT NULL CHECK(code IN('best_film','best_director','best_lead','best_supporting','best_screenplay','grand_prize','jury_prize',
    'best_cinematography','best_music','best_editing','best_effects')),
  name TEXT NOT NULL,
  subject_kind TEXT NOT NULL CHECK(subject_kind IN('movie','person')),
  display_order INTEGER NOT NULL,
  UNIQUE(award_event_id,code)
);
INSERT INTO award_category(id,award_event_id,code,name,subject_kind,display_order) SELECT id,award_event_id,code,name,subject_kind,display_order FROM award_category_old;
DROP TABLE award_category_old;

CREATE TABLE movie_credit_v2(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  role_kind TEXT NOT NULL CHECK(role_kind IN('director','writer','lead_actor','supporting_actor','cinematographer','composer','editor')),
  billing_order INTEGER NOT NULL CHECK(billing_order>=1),
  UNIQUE(movie_id,role_kind,billing_order),
  UNIQUE(movie_id,person_id,role_kind)
);
INSERT INTO movie_credit_v2(id,movie_id,person_id,role_kind,billing_order) SELECT id,movie_id,person_id,role_kind,billing_order FROM movie_credit;
DROP TABLE movie_credit;
ALTER TABLE movie_credit_v2 RENAME TO movie_credit;
CREATE INDEX credit_person ON movie_credit(person_id,movie_id);

CREATE TABLE person_profession_v2(
  person_id INTEGER NOT NULL REFERENCES person(id),
  profession TEXT NOT NULL CHECK(profession IN('actor','director','writer','technician','producer','cinematographer','composer','editor')),
  is_primary INTEGER NOT NULL CHECK(is_primary IN(0,1)),
  PRIMARY KEY(person_id,profession)
) WITHOUT ROWID;
INSERT INTO person_profession_v2(person_id,profession,is_primary) SELECT person_id,profession,is_primary FROM person_profession;
DROP TABLE person_profession;
ALTER TABLE person_profession_v2 RENAME TO person_profession;
CREATE INDEX profession_lookup ON person_profession(profession,person_id);

CREATE TABLE company_role_v3(
  company_id INTEGER NOT NULL REFERENCES company(id),
  role TEXT NOT NULL CHECK(role IN('studio','distributor','exhibitor','ott','technology','television','music','merchandise','effects')),
  PRIMARY KEY(company_id,role)
) WITHOUT ROWID;
INSERT INTO company_role_v3(company_id,role) SELECT company_id,role FROM company_role;
DROP TABLE company_role;
ALTER TABLE company_role_v3 RENAME TO company_role;
CREATE INDEX company_role_by_role ON company_role(role,company_id);

CREATE TABLE industry_base_v2(
  kind TEXT NOT NULL CHECK(kind IN('actor','director','writer','studio','cinematographer','composer','editor')),
  market_id INTEGER NOT NULL REFERENCES market(id),
  number INTEGER NOT NULL CHECK(number>=0),
  PRIMARY KEY(kind,market_id)
) WITHOUT ROWID;
INSERT INTO industry_base_v2(kind,market_id,number) SELECT kind,market_id,number FROM industry_base;
DROP TABLE industry_base;
ALTER TABLE industry_base_v2 RENAME TO industry_base;

CREATE TABLE industry_change_v2(
  id INTEGER PRIMARY KEY,
  kind TEXT NOT NULL CHECK(kind IN('newcomer','retiring','retired','new_profession','studio_founded','studio_closed','studio_growing','studio_shrinking','effects_founded','effects_closed')),
  at_minute INTEGER NOT NULL,
  market_id INTEGER NOT NULL REFERENCES market(id),
  person_id INTEGER REFERENCES person(id),            -- with studio_founded: who founded it, when that is somebody known
  company_id INTEGER REFERENCES company(id),
  value INTEGER,                                      -- films made; the day a farewell ends; films planned at a time
  detail TEXT,                                        -- where a newcomer comes from, or the new profession
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(kind NOT IN('newcomer','retiring','retired','new_profession') OR (person_id IS NOT NULL AND company_id IS NULL)),
  CHECK((kind IN('studio_founded','studio_closed','studio_growing','studio_shrinking','effects_founded','effects_closed'))=(company_id IS NOT NULL))
);
INSERT INTO industry_change_v2(id,kind,at_minute,market_id,person_id,company_id,value,detail,rule_version_id)
  SELECT id,kind,at_minute,market_id,person_id,company_id,value,detail,rule_version_id FROM industry_change;
DROP TRIGGER industry_change_no_delete; -- the old copy goes, every row of it is in the new one
DROP TABLE industry_change;
ALTER TABLE industry_change_v2 RENAME TO industry_change;
CREATE INDEX industry_change_by_time ON industry_change(at_minute,id);
CREATE INDEX industry_change_by_person ON industry_change(person_id,at_minute) WHERE person_id IS NOT NULL;
CREATE INDEX industry_change_by_company ON industry_change(company_id,at_minute) WHERE company_id IS NOT NULL;
CREATE UNIQUE INDEX industry_change_person_once ON industry_change(kind,person_id) WHERE kind IN('newcomer','retiring','retired');
CREATE UNIQUE INDEX industry_change_company_once ON industry_change(kind,company_id) WHERE kind IN('studio_founded','studio_closed','effects_founded','effects_closed');
CREATE TRIGGER industry_change_immutable BEFORE UPDATE ON industry_change
BEGIN SELECT RAISE(ABORT,'the record of the industry never changes'); END;
CREATE TRIGGER industry_change_no_delete BEFORE DELETE ON industry_change
BEGIN SELECT RAISE(ABORT,'the record of the industry never changes'); END;

-- ------------------------------------------------------------ effects companies

-- What a company can do at the same time, and how well. Skill and reliability
-- are hidden; what anybody can see is its reputation and its past work.
CREATE TABLE effects_house(
  company_id INTEGER PRIMARY KEY REFERENCES company(id),
  teams INTEGER NOT NULL CHECK(teams BETWEEN 1 AND 20),
  skill INTEGER NOT NULL CHECK(skill BETWEEN 0 AND 10000),
  reliability INTEGER NOT NULL CHECK(reliability BETWEEN 0 AND 10000),
  joined_at INTEGER NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);

-- How much of a film is made on computers: 0 none, 1 some, 2 a lot, 3 huge.
ALTER TABLE project_plan ADD COLUMN effects_level INTEGER NOT NULL DEFAULT 0 CHECK(effects_level BETWEEN 0 AND 3);

-- A studio describes the work; a few companies answer with a price.
CREATE TABLE effects_request(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  level INTEGER NOT NULL CHECK(level BETWEEN 1 AND 3),
  asked_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('asked','answered','closed')),
  answered_at INTEGER,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(status<>'asked' OR answered_at IS NULL),
  CHECK(status<>'answered' OR answered_at IS NOT NULL)
);
CREATE UNIQUE INDEX effects_request_open ON effects_request(project_id) WHERE status='asked';
CREATE INDEX effects_request_by_project ON effects_request(project_id,id);

CREATE TABLE effects_bid(
  id INTEGER PRIMARY KEY,
  request_id INTEGER NOT NULL REFERENCES effects_request(id),
  house_id INTEGER NOT NULL REFERENCES effects_house(company_id),
  first_price_minor INTEGER NOT NULL CHECK(first_price_minor>0),
  price_minor INTEGER NOT NULL CHECK(price_minor>0 AND price_minor<=first_price_minor),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  work_days INTEGER NOT NULL CHECK(work_days>0),
  made_at INTEGER NOT NULL,
  valid_until INTEGER NOT NULL CHECK(valid_until>made_at),
  asked_minor INTEGER CHECK(asked_minor>0),            -- a lower price the studio asked for, once
  reply TEXT CHECK(reply IN('agreed','best_price','refused')),
  status TEXT NOT NULL CHECK(status IN('open','accepted','closed','withdrawn')),
  CHECK(reply IS NULL OR asked_minor IS NOT NULL),
  UNIQUE(request_id,house_id)
);
CREATE INDEX effects_bid_by_house ON effects_bid(house_id,status);

CREATE TABLE effects_contract(
  id INTEGER PRIMARY KEY,
  bid_id INTEGER NOT NULL UNIQUE REFERENCES effects_bid(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  house_id INTEGER NOT NULL REFERENCES effects_house(company_id),
  level INTEGER NOT NULL CHECK(level BETWEEN 1 AND 3),
  price_minor INTEGER NOT NULL CHECK(price_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  work_days INTEGER NOT NULL CHECK(work_days>0),
  signed_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('signed','working','delivered','cancelled')),
  started_at INTEGER,                                  -- with the first day of shooting
  due_at INTEGER,
  late_days INTEGER NOT NULL DEFAULT 0 CHECK(late_days>=0),
  ended_at INTEGER,
  penalty_minor INTEGER NOT NULL DEFAULT 0 CHECK(penalty_minor>=0),
  paid_minor INTEGER NOT NULL DEFAULT 0 CHECK(paid_minor>=0 AND paid_minor<=price_minor),
  work_score INTEGER CHECK(work_score BETWEEN 0 AND 10000), -- hidden
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((status IN('delivered','cancelled'))=(ended_at IS NOT NULL)),
  CHECK((status='delivered')=(work_score IS NOT NULL)),
  CHECK(status<>'working' OR (started_at IS NOT NULL AND due_at IS NOT NULL))
);
CREATE UNIQUE INDEX effects_contract_one_per_film ON effects_contract(project_id) WHERE status<>'cancelled';
CREATE INDEX effects_contract_by_house ON effects_contract(house_id,status);
CREATE TRIGGER effects_contract_final BEFORE UPDATE ON effects_contract WHEN OLD.status IN('delivered','cancelled')
BEGIN SELECT RAISE(ABORT,'finished effects work never changes'); END;
CREATE TRIGGER effects_contract_no_delete BEFORE DELETE ON effects_contract
BEGIN SELECT RAISE(ABORT,'effects contracts are kept'); END;
