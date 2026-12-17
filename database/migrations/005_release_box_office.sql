-- The Greenlight career database, migration 005: T4 distribution, exhibition,
-- CineBook and box office (ADR 0008). Exhibitor circuits and screens,
-- release runs, share-based distribution contracts with versioned signed
-- terms, exhibition agreements and weekly programmes, aggregated ticket
-- inventory per show day with once-only recognition, hourly/daily booking
-- buckets, and weekly settlements with allocation lines.
--
-- All amounts are integer minor units of the stated currency; all times are
-- simulation minutes. Rules are provisional; the settlement split is a
-- clearly labelled TEST-ONLY policy (rule_version.status='test_only') until
-- the real policy is approved. Producers keep ownership: a distribution
-- contract is an operational, share-based agreement for one market of one
-- release run, never a sale of rights.

-- Provisional per-market exhibition parameters (generated, then fixed).
CREATE TABLE market_exhibition(
  market_id INTEGER PRIMARY KEY REFERENCES market(id),
  ticket_tax_bp INTEGER NOT NULL CHECK(ticket_tax_bp BETWEEN 0 AND 5000),
  background_attraction INTEGER NOT NULL CHECK(background_attraction>0),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);

-- Public audience taste: how well each genre plays in each market.
CREATE TABLE market_genre_affinity(
  market_id INTEGER NOT NULL REFERENCES market(id),
  genre_code TEXT NOT NULL REFERENCES genre(code),
  affinity INTEGER NOT NULL CHECK(affinity BETWEEN 0 AND 10000),
  PRIMARY KEY(market_id,genre_code)
) WITHOUT ROWID;

-- One exhibitor's cinemas in one market, aggregated: venues, standard 2D
-- screens and average seats per screen. Screens are physical capacity;
-- programmes may never give out more screen-time than exists.
CREATE TABLE cinema_circuit(
  id INTEGER PRIMARY KEY,
  exhibitor_id INTEGER NOT NULL REFERENCES company(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  name TEXT NOT NULL,
  venues INTEGER NOT NULL CHECK(venues>0),
  screens INTEGER NOT NULL CHECK(screens>=venues),
  avg_seats INTEGER NOT NULL CHECK(avg_seats BETWEEN 40 AND 600),
  format TEXT NOT NULL DEFAULT '2d' CHECK(format IN('2d')),
  opened_at INTEGER NOT NULL,
  UNIQUE(exhibitor_id,market_id)
);
CREATE INDEX cinema_circuit_by_market ON cinema_circuit(market_id,id);

-- A theatrical release of one movie version. Original runs only in T4;
-- re-releases (T6.5) will be separate runs.
CREATE TABLE release_run(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  version_id INTEGER NOT NULL REFERENCES movie_version(id),
  producer_id INTEGER NOT NULL REFERENCES company(id),
  kind TEXT NOT NULL CHECK(kind IN('original')),
  release_at INTEGER NOT NULL,
  booking_opens_at INTEGER NOT NULL,
  planned_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('planned','booking','playing','completed','cancelled')),
  ended_at INTEGER,
  producer_receipts_minor INTEGER NOT NULL DEFAULT 0 CHECK(producer_receipts_minor>=0),
  costs_minor INTEGER,
  verdict TEXT CHECK(verdict IN('blockbuster','hit','average','flop','disaster')),
  CHECK(booking_opens_at<release_at),
  CHECK(planned_at<=booking_opens_at)
);
CREATE UNIQUE INDEX release_run_one_active ON release_run(project_id) WHERE status IN('planned','booking','playing');
CREATE INDEX release_run_by_status ON release_run(status,release_at);
CREATE INDEX release_run_by_producer ON release_run(producer_id,release_at);

-- Share-based distribution partner for one market of one run.
CREATE TABLE distribution_contract(
  id INTEGER PRIMARY KEY,
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  distributor_id INTEGER NOT NULL REFERENCES company(id),
  producer_id INTEGER NOT NULL REFERENCES company(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  status TEXT NOT NULL CHECK(status IN('signed','active','completed','cancelled')),
  signed_at INTEGER NOT NULL,
  ended_at INTEGER,
  CHECK(distributor_id<>producer_id),
  UNIQUE(run_id,market_id)
);
CREATE INDEX distribution_contract_by_distributor ON distribution_contract(distributor_id,status);

-- Versioned signed terms. A revision applies to show days on or after
-- effective_from; history is never rewritten (amendments are prospective).
CREATE TABLE distribution_terms(
  id INTEGER PRIMARY KEY,
  contract_id INTEGER NOT NULL REFERENCES distribution_contract(id),
  revision INTEGER NOT NULL CHECK(revision>=1),
  effective_from INTEGER NOT NULL,
  policy_code TEXT NOT NULL,
  test_only INTEGER NOT NULL CHECK(test_only IN(0,1)),
  exhibitor_bp INTEGER NOT NULL CHECK(exhibitor_bp BETWEEN 0 AND 10000),
  distributor_bp INTEGER NOT NULL CHECK(distributor_bp BETWEEN 0 AND 10000),
  params_json TEXT NOT NULL,
  signed_at INTEGER NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(exhibitor_bp+distributor_bp<=10000),
  UNIQUE(contract_id,revision),
  UNIQUE(contract_id,effective_from)
);
CREATE TRIGGER distribution_terms_immutable BEFORE UPDATE ON distribution_terms
BEGIN SELECT RAISE(ABORT,'signed distribution terms are immutable'); END;
CREATE TRIGGER distribution_terms_no_delete BEFORE DELETE ON distribution_terms
BEGIN SELECT RAISE(ABORT,'signed distribution terms are immutable'); END;

-- Simulation state of a run in one market (awareness, word of mouth, totals).
CREATE TABLE release_market(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  contract_id INTEGER NOT NULL UNIQUE REFERENCES distribution_contract(id),
  status TEXT NOT NULL CHECK(status IN('planned','booking','playing','ended','cancelled')),
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  star_power INTEGER NOT NULL CHECK(star_power BETWEEN 0 AND 10000),
  genre_fit INTEGER NOT NULL CHECK(genre_fit BETWEEN 0 AND 10000),
  language_bp INTEGER NOT NULL CHECK(language_bp BETWEEN 0 AND 10000),
  wom INTEGER CHECK(wom BETWEEN 0 AND 10000),
  wom_weight INTEGER NOT NULL DEFAULT 0 CHECK(wom_weight>=0),
  admissions_total INTEGER NOT NULL DEFAULT 0 CHECK(admissions_total>=0),
  gross_total_minor INTEGER NOT NULL DEFAULT 0 CHECK(gross_total_minor>=0),
  last_week_demand INTEGER NOT NULL DEFAULT 0 CHECK(last_week_demand>=0),
  ended_at INTEGER,
  PRIMARY KEY(run_id,market_id)
) WITHOUT ROWID;

-- An exhibitor circuit's agreement to show a run (one per circuit and run).
CREATE TABLE exhibition_agreement(
  id INTEGER PRIMARY KEY,
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  circuit_id INTEGER NOT NULL REFERENCES cinema_circuit(id),
  contract_id INTEGER NOT NULL REFERENCES distribution_contract(id),
  signed_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('active','ended')),
  UNIQUE(run_id,circuit_id)
);

-- Screens a circuit gives a run for one programme week. Shows per day follow
-- from fixed daily slots (runtime plus turnaround), so shows on one screen
-- can never overlap.
CREATE TABLE programme_week(
  agreement_id INTEGER NOT NULL REFERENCES exhibition_agreement(id),
  week_start INTEGER NOT NULL,
  screens INTEGER NOT NULL CHECK(screens>=0),
  shows_per_day INTEGER NOT NULL CHECK(shows_per_day>=0),
  seats_per_day INTEGER NOT NULL CHECK(seats_per_day>=0),
  set_at INTEGER NOT NULL,
  PRIMARY KEY(agreement_id,week_start)
) WITHOUT ROWID;

-- Ticket inventory, bookings and recognition for one run in one market on
-- one show day (the sum of that day's screenings). Bookings can never exceed
-- capacity; receipts are recognised once and then frozen.
CREATE TABLE show_day(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  day INTEGER NOT NULL,
  contract_id INTEGER NOT NULL REFERENCES distribution_contract(id),
  shows INTEGER NOT NULL CHECK(shows>=0),
  capacity INTEGER NOT NULL CHECK(capacity>=0),
  price_minor INTEGER NOT NULL CHECK(price_minor>0),
  sold INTEGER NOT NULL DEFAULT 0 CHECK(sold>=0),
  cancelled INTEGER NOT NULL DEFAULT 0 CHECK(cancelled>=0),
  gross_minor INTEGER NOT NULL DEFAULT 0 CHECK(gross_minor>=0),
  refunded_minor INTEGER NOT NULL DEFAULT 0 CHECK(refunded_minor>=0),
  demand INTEGER NOT NULL DEFAULT 0 CHECK(demand>=0),
  sold_out_shows INTEGER NOT NULL DEFAULT 0 CHECK(sold_out_shows>=0),
  recognized_at INTEGER,
  admissions INTEGER CHECK(admissions>=0),
  tax_minor INTEGER CHECK(tax_minor>=0),
  net_minor INTEGER CHECK(net_minor>=0),
  settlement_id INTEGER REFERENCES settlement(id),
  CHECK(sold<=capacity),
  CHECK(sold_out_shows<=shows),
  CHECK(gross_minor=sold*price_minor),
  CHECK(refunded_minor=cancelled*price_minor),
  CHECK(recognized_at IS NULL OR (admissions IS NOT NULL AND tax_minor IS NOT NULL AND net_minor IS NOT NULL
                                  AND admissions<=sold AND tax_minor+net_minor=gross_minor)),
  CHECK(settlement_id IS NULL OR recognized_at IS NOT NULL),
  PRIMARY KEY(run_id,market_id,day)
) WITHOUT ROWID;
CREATE INDEX show_day_unsettled ON show_day(contract_id,day) WHERE settlement_id IS NULL;
CREATE INDEX show_day_by_day ON show_day(market_id,day);
CREATE INDEX show_day_by_settlement ON show_day(settlement_id) WHERE settlement_id IS NOT NULL;
CREATE TRIGGER show_day_recognized_frozen BEFORE UPDATE ON show_day
WHEN OLD.recognized_at IS NOT NULL AND (
  NEW.sold<>OLD.sold OR NEW.cancelled<>OLD.cancelled OR NEW.gross_minor<>OLD.gross_minor OR
  NEW.refunded_minor<>OLD.refunded_minor OR NEW.capacity<>OLD.capacity OR NEW.shows<>OLD.shows OR
  NEW.price_minor<>OLD.price_minor OR NEW.recognized_at IS NOT OLD.recognized_at OR
  NEW.admissions IS NOT OLD.admissions OR NEW.tax_minor IS NOT OLD.tax_minor OR NEW.net_minor IS NOT OLD.net_minor OR
  (OLD.settlement_id IS NOT NULL AND NEW.settlement_id IS NOT OLD.settlement_id))
BEGIN SELECT RAISE(ABORT,'recognised show days are immutable'); END;
CREATE TRIGGER show_day_recognized_kept BEFORE DELETE ON show_day
WHEN OLD.recognized_at IS NOT NULL OR OLD.sold>0
BEGIN SELECT RAISE(ABORT,'show days with bookings or receipts cannot be deleted'); END;

-- CineBook activity: tickets booked (any show day) per hour during the live
-- window (booking opening to the end of the opening weekend) ...
CREATE TABLE booking_hour(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  hour_at INTEGER NOT NULL,
  sold INTEGER NOT NULL CHECK(sold>=0),
  cancelled INTEGER NOT NULL CHECK(cancelled>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  refunded_minor INTEGER NOT NULL CHECK(refunded_minor>=0),
  PRIMARY KEY(run_id,market_id,hour_at)
) WITHOUT ROWID;

-- ... and per day for the whole run (hourly rows older than the retention
-- window are rolled up into these and removed).
CREATE TABLE booking_day(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  day INTEGER NOT NULL,
  sold INTEGER NOT NULL CHECK(sold>=0),
  cancelled INTEGER NOT NULL CHECK(cancelled>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  refunded_minor INTEGER NOT NULL CHECK(refunded_minor>=0),
  PRIMARY KEY(run_id,market_id,day)
) WITHOUT ROWID;

-- Weekly settlement of recognised receipts under one terms revision.
CREATE TABLE settlement(
  id INTEGER PRIMARY KEY,
  contract_id INTEGER NOT NULL REFERENCES distribution_contract(id),
  terms_id INTEGER NOT NULL REFERENCES distribution_terms(id),
  period_from INTEGER NOT NULL,
  period_to INTEGER NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code),
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  tax_minor INTEGER NOT NULL CHECK(tax_minor>=0),
  net_minor INTEGER NOT NULL CHECK(net_minor>=0),
  exhibitor_minor INTEGER NOT NULL CHECK(exhibitor_minor>=0),
  distributor_minor INTEGER NOT NULL CHECK(distributor_minor>=0),
  producer_minor INTEGER NOT NULL CHECK(producer_minor>=0),
  producer_currency TEXT NOT NULL REFERENCES currency(code),
  fx_numerator INTEGER NOT NULL CHECK(fx_numerator>0),
  fx_denominator INTEGER NOT NULL CHECK(fx_denominator>0),
  producer_home_minor INTEGER NOT NULL CHECK(producer_home_minor>=0),
  settled_at INTEGER NOT NULL,
  source_key TEXT NOT NULL UNIQUE,
  CHECK(period_from<=period_to),
  CHECK(gross_minor=tax_minor+net_minor),
  CHECK(net_minor=exhibitor_minor+distributor_minor+producer_minor)
);
CREATE INDEX settlement_by_contract ON settlement(contract_id,period_from);
CREATE TRIGGER settlement_immutable BEFORE UPDATE ON settlement
BEGIN SELECT RAISE(ABORT,'settlements are immutable'); END;
CREATE TRIGGER settlement_no_delete BEFORE DELETE ON settlement
BEGIN SELECT RAISE(ABORT,'settlements are immutable'); END;

-- Allocation lines: tax authority (company NULL), each exhibitor circuit,
-- the distributor and the producer. Exhibitor lines also carry the gross and
-- tax that circuit collected.
CREATE TABLE settlement_line(
  settlement_id INTEGER NOT NULL REFERENCES settlement(id),
  line_no INTEGER NOT NULL,
  kind TEXT NOT NULL CHECK(kind IN('tax','exhibitor','distributor','producer')),
  company_id INTEGER REFERENCES company(id),
  circuit_id INTEGER REFERENCES cinema_circuit(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  amount_minor INTEGER NOT NULL CHECK(amount_minor>=0),
  admissions INTEGER NOT NULL DEFAULT 0 CHECK(admissions>=0),
  gross_minor INTEGER NOT NULL DEFAULT 0 CHECK(gross_minor>=0),
  tax_minor INTEGER NOT NULL DEFAULT 0 CHECK(tax_minor>=0),
  CHECK((kind='tax' AND company_id IS NULL) OR (kind<>'tax' AND company_id IS NOT NULL)),
  CHECK(kind<>'exhibitor' OR circuit_id IS NOT NULL),
  PRIMARY KEY(settlement_id,line_no)
) WITHOUT ROWID;
CREATE TRIGGER settlement_line_immutable BEFORE UPDATE ON settlement_line
BEGIN SELECT RAISE(ABORT,'settlement lines are immutable'); END;
CREATE TRIGGER settlement_line_no_delete BEFORE DELETE ON settlement_line
BEGIN SELECT RAISE(ABORT,'settlement lines are immutable'); END;

-- Release and project P&L read models sum journals by business group.
CREATE INDEX journal_entry_by_group ON journal_entry(business_group,company_id);
