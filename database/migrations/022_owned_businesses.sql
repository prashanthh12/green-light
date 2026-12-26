-- The Greenlight career database, migration 022: owned businesses (T7.4,
-- ADR 0029). The player's studio may found companies that make visual effects,
-- run cinemas, sell music or stream films. They are companies with books of
-- their own; these tables keep who owns them, what each year brought, and a
-- statement for every month they were owned. Nothing is founded or charged by
-- this migration itself.

-- What a company of this kind took in one full calendar year, in tickets at the price of its country, so that rising prices do not matter.
-- Without what its owner's films brought it: nobody pays for work a studio gave its own company.
CREATE TABLE business_year(
  company_id INTEGER NOT NULL REFERENCES company(id),
  year INTEGER NOT NULL,
  size INTEGER NOT NULL CHECK(size>0),                            -- teams, screens or artists
  income_tickets INTEGER NOT NULL CHECK(income_tickets>=0),
  PRIMARY KEY(company_id,year)
) WITHOUT ROWID;

-- Labels a studio founded. The large labels of the world have no artists here: nobody owns them.
CREATE TABLE music_label(
  company_id INTEGER PRIMARY KEY REFERENCES company(id),
  artists INTEGER NOT NULL CHECK(artists BETWEEN 1 AND 100)
);

CREATE TABLE ownership(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  owner_id INTEGER NOT NULL REFERENCES company(id),
  kind TEXT NOT NULL CHECK(kind IN('effects','exhibitor','music','ott')),
  founded_at INTEGER NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code),          -- of the owner: what founding it cost, what was put in and what came out
  cost_minor INTEGER NOT NULL CHECK(cost_minor>0),
  invested_minor INTEGER NOT NULL DEFAULT 0 CHECK(invested_minor>=0), -- what made it larger or better since then
  covered_minor INTEGER NOT NULL DEFAULT 0 CHECK(covered_minor>=0),   -- losses the owner paid for
  received_minor INTEGER NOT NULL DEFAULT 0 CHECK(received_minor>=0), -- profit it sent
  settled_at INTEGER NOT NULL,                                    -- its last statement, and the newest entry of the books then
  settled_entry INTEGER NOT NULL CHECK(settled_entry>=0),
  unpaid_minor INTEGER NOT NULL DEFAULT 0 CHECK(unpaid_minor>=0), -- bills nobody could pay, in its own currency
  unpaid_since INTEGER,
  grown_at INTEGER,
  trained_at INTEGER,
  ended_at INTEGER,
  end_reason TEXT CHECK(end_reason IN('sold','lost')),
  sold_minor INTEGER NOT NULL DEFAULT 0 CHECK(sold_minor>=0),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(company_id<>owner_id),
  CHECK((unpaid_minor>0)=(unpaid_since IS NOT NULL)),
  CHECK((ended_at IS NULL)=(end_reason IS NULL)),
  CHECK(ended_at IS NULL OR unpaid_minor=0),
  CHECK((sold_minor>0)=(end_reason IS NOT NULL AND end_reason='sold'))
);
CREATE UNIQUE INDEX ownership_now ON ownership(company_id) WHERE ended_at IS NULL;
CREATE INDEX ownership_by_owner ON ownership(owner_id,founded_at);
CREATE INDEX ownership_by_company ON ownership(company_id,founded_at);
CREATE TRIGGER ownership_final BEFORE UPDATE ON ownership WHEN OLD.ended_at IS NOT NULL OR NEW.company_id<>OLD.company_id OR NEW.owner_id<>OLD.owner_id
  OR NEW.founded_at<>OLD.founded_at OR NEW.cost_minor<>OLD.cost_minor OR NEW.currency_code<>OLD.currency_code
BEGIN SELECT RAISE(ABORT,'who owned a company stays on record'); END;
CREATE TRIGGER ownership_kept BEFORE DELETE ON ownership
BEGIN SELECT RAISE(ABORT,'who owned a company stays on record'); END;

-- A statement for each month a company was owned, in its own currency; the last three amounts are in the owner's.
CREATE TABLE business_month(
  ownership_id INTEGER NOT NULL REFERENCES ownership(id),
  until_minute INTEGER NOT NULL,                                  -- the end of the month, or the day it was sold
  size INTEGER NOT NULL CHECK(size>0),
  work_minor INTEGER NOT NULL CHECK(work_minor>=0),               -- contracts, its share of tickets, or soundtracks; nothing for a platform
  own_minor INTEGER NOT NULL CHECK(own_minor BETWEEN 0 AND work_minor), -- of it, for films of its owner
  extra_minor INTEGER NOT NULL CHECK(extra_minor>=0),             -- snacks and drinks, the records of its artists, or what members pay
  fixed_minor INTEGER NOT NULL CHECK(fixed_minor>=0),             -- rent and the people it always has
  running_minor INTEGER NOT NULL CHECK(running_minor>=0),         -- what the work itself costs, and rights to music and films
  sent_minor INTEGER NOT NULL CHECK(sent_minor>=0),
  covered_minor INTEGER NOT NULL CHECK(covered_minor>=0),
  profit_home_minor INTEGER NOT NULL,
  sent_home_minor INTEGER NOT NULL CHECK(sent_home_minor>=0),
  covered_home_minor INTEGER NOT NULL CHECK(covered_home_minor>=0),
  PRIMARY KEY(ownership_id,until_minute)
) WITHOUT ROWID;
CREATE TRIGGER business_month_final BEFORE UPDATE ON business_month
BEGIN SELECT RAISE(ABORT,'a statement is final'); END;
CREATE TRIGGER business_month_kept BEFORE DELETE ON business_month
BEGIN SELECT RAISE(ABORT,'a statement is final'); END;
