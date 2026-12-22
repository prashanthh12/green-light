-- The Greenlight career database, migration 008: T6.1 premium formats
-- (ADR 0011). A catalogue of screen formats, the fictional technology
-- companies behind them, each market's prices and appetite, each circuit's
-- premium screens over time, native camera rentals, technology licences,
-- mastering jobs and the approved versions they deliver.
--
-- Every screening has exactly one format. Show days, programme weeks and
-- CineBook buckets therefore gain a format in their key: a film's total is
-- always the sum of its format rows, so a premium ticket can never be counted
-- once as premium and again as standard. Existing rows become '2d'.

CREATE TABLE screen_format(
  code TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  kind TEXT NOT NULL CHECK(kind IN('standard','premium')),
  position INTEGER NOT NULL UNIQUE,
  description TEXT NOT NULL
) WITHOUT ROWID;
INSERT INTO screen_format(code,name,kind,position,description) VALUES
  ('2d','Standard 2D','standard',0,'Every screen can show it.'),
  ('3d','3D','premium',1,'Stereoscopic picture seen through glasses. Suits spectacle; shows need extra turnaround.'),
  ('large','Giant Screen','premium',2,'Very tall screens in large auditoriums. Few screens, so opening weeks are contested.'),
  ('premium_av','Premium Hall','premium',3,'Brighter projection and immersive sound. Suits most films and needs no special cameras.'),
  ('motion','Motion Seats','premium',4,'Moving seats and environmental effects in small halls. The highest ticket price, for spectacle only.'),
  ('panoramic','Panoramic','premium',5,'Picture extended onto the side walls. Works best when shot for it.'),
  ('film70','70mm Film','premium',6,'Large-gauge film prints in a handful of specialist halls. Suits dramas and historical films.');

-- Fictional technology companies; a format cannot be ordered before it launches.
CREATE TABLE format_partner(
  format_code TEXT NOT NULL REFERENCES screen_format(code),
  company_id INTEGER NOT NULL REFERENCES company(id),
  available_from INTEGER NOT NULL,
  available_until INTEGER CHECK(available_until>available_from),
  PRIMARY KEY(format_code,company_id)
) WITHOUT ROWID;

-- Premium ticket prices and taste differ by market (generated, then fixed).
CREATE TABLE market_format(
  market_id INTEGER NOT NULL REFERENCES market(id),
  format_code TEXT NOT NULL REFERENCES screen_format(code),
  price_bp INTEGER NOT NULL CHECK(price_bp BETWEEN 10000 AND 30000),
  appetite_bp INTEGER NOT NULL CHECK(appetite_bp BETWEEN 0 AND 20000),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  PRIMARY KEY(market_id,format_code)
) WITHOUT ROWID;

-- Premium screens are part of a circuit's screens, not extra ones: each can
-- show its format or a standard 2D film. A change is a new row, so what a
-- circuit offered in any past week stays on record.
CREATE TABLE circuit_format(
  circuit_id INTEGER NOT NULL REFERENCES cinema_circuit(id),
  format_code TEXT NOT NULL REFERENCES screen_format(code),
  effective_from INTEGER NOT NULL,
  screens INTEGER NOT NULL CHECK(screens>=0),
  avg_seats INTEGER NOT NULL CHECK(avg_seats BETWEEN 20 AND 900),
  PRIMARY KEY(circuit_id,format_code,effective_from),
  CHECK(format_code<>'2d')
) WITHOUT ROWID;
CREATE TRIGGER circuit_format_immutable BEFORE UPDATE ON circuit_format
BEGIN SELECT RAISE(ABORT,'premium screen history is immutable; add a new row'); END;

-- Shooting with a format's own cameras, decided before the shoot starts.
CREATE TABLE capture_plan(
  project_id INTEGER NOT NULL REFERENCES project(id),
  format_code TEXT NOT NULL REFERENCES screen_format(code),
  partner_id INTEGER NOT NULL REFERENCES company(id),
  rental_minor INTEGER NOT NULL CHECK(rental_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  ordered_at INTEGER NOT NULL,
  PRIMARY KEY(project_id,format_code),
  CHECK(format_code<>'2d')
) WITHOUT ROWID;

-- A licence to release one film in one format for a fixed fee. It is separate
-- from distribution terms and takes no share of ticket receipts.
CREATE TABLE technology_agreement(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  format_code TEXT NOT NULL REFERENCES screen_format(code),
  partner_id INTEGER NOT NULL REFERENCES company(id),
  licensee_id INTEGER NOT NULL REFERENCES company(id),
  terms_version TEXT NOT NULL,
  fee_policy TEXT NOT NULL CHECK(fee_policy IN('fixed_licence')),
  licence_minor INTEGER NOT NULL CHECK(licence_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  signed_at INTEGER NOT NULL,
  CHECK(format_code<>'2d'),
  CHECK(partner_id<>licensee_id),
  UNIQUE(project_id,format_code)
);
CREATE TRIGGER technology_agreement_immutable BEFORE UPDATE ON technology_agreement
BEGIN SELECT RAISE(ABORT,'signed technology agreements are immutable'); END;
CREATE TRIGGER technology_agreement_no_delete BEFORE DELETE ON technology_agreement
BEGIN SELECT RAISE(ABORT,'signed technology agreements are immutable'); END;

-- Movie versions may now be premium masters. release_run refers to this table,
-- so it is rebuilt under its own name with foreign keys checked at commit.
PRAGMA defer_foreign_keys=ON;
CREATE TABLE movie_version_old AS SELECT * FROM movie_version;
DROP TABLE movie_version;
CREATE TABLE movie_version(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  language_code TEXT NOT NULL REFERENCES language(code),
  runtime_minutes INTEGER NOT NULL CHECK(runtime_minutes>0),
  format TEXT NOT NULL REFERENCES screen_format(code),
  state TEXT NOT NULL CHECK(state IN('approved')),
  approved_at INTEGER NOT NULL,
  method TEXT NOT NULL DEFAULT 'original' CHECK(method IN('original','native','conversion','mastering')),
  source_version_id INTEGER REFERENCES movie_version(id),
  presentation INTEGER CHECK(presentation BETWEEN 0 AND 10000),
  CHECK((format='2d')=(method='original')),
  CHECK((method='original')=(source_version_id IS NULL)),
  CHECK((method='original')=(presentation IS NULL)),
  UNIQUE(movie_id,language_code,format)
);
INSERT INTO movie_version(id,movie_id,language_code,runtime_minutes,format,state,approved_at)
  SELECT id,movie_id,language_code,runtime_minutes,format,state,approved_at FROM movie_version_old;
DROP TABLE movie_version_old;

-- Making a premium master: ordered, worked on when the partner has a free
-- team, reviewed by the partner, then delivered as an approved version.
CREATE TABLE mastering_job(
  id INTEGER PRIMARY KEY,
  agreement_id INTEGER NOT NULL UNIQUE REFERENCES technology_agreement(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  partner_id INTEGER NOT NULL REFERENCES company(id),
  format_code TEXT NOT NULL REFERENCES screen_format(code),
  method TEXT NOT NULL CHECK(method IN('native','conversion','mastering')),
  source_version_id INTEGER NOT NULL REFERENCES movie_version(id),
  cost_minor INTEGER NOT NULL CHECK(cost_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  ordered_at INTEGER NOT NULL,
  starts_at INTEGER NOT NULL CHECK(starts_at>=ordered_at),
  due_at INTEGER NOT NULL CHECK(due_at>starts_at),
  reworks INTEGER NOT NULL DEFAULT 0 CHECK(reworks>=0),
  state TEXT NOT NULL CHECK(state IN('active','approved')),
  output_version_id INTEGER UNIQUE REFERENCES movie_version(id),
  CHECK((state='approved')=(output_version_id IS NOT NULL)),
  UNIQUE(project_id,format_code)
);
CREATE INDEX mastering_job_by_partner ON mastering_job(partner_id,state,due_at);

-- Programme weeks per format.
CREATE TABLE programme_week_v2(
  agreement_id INTEGER NOT NULL REFERENCES exhibition_agreement(id),
  week_start INTEGER NOT NULL,
  format TEXT NOT NULL REFERENCES screen_format(code),
  screens INTEGER NOT NULL CHECK(screens>=0),
  shows_per_day INTEGER NOT NULL CHECK(shows_per_day>=0),
  seats_per_day INTEGER NOT NULL CHECK(seats_per_day>=0),
  set_at INTEGER NOT NULL,
  PRIMARY KEY(agreement_id,week_start,format)
) WITHOUT ROWID;
INSERT INTO programme_week_v2(agreement_id,week_start,format,screens,shows_per_day,seats_per_day,set_at)
  SELECT agreement_id,week_start,'2d',screens,shows_per_day,seats_per_day,set_at FROM programme_week;
DROP TABLE programme_week;
ALTER TABLE programme_week_v2 RENAME TO programme_week;

-- Show days per format, each with its own price, seats and receipts.
CREATE TABLE show_day_v2(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  day INTEGER NOT NULL,
  format TEXT NOT NULL REFERENCES screen_format(code),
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
  PRIMARY KEY(run_id,market_id,day,format)
) WITHOUT ROWID;
INSERT INTO show_day_v2(run_id,market_id,day,format,contract_id,shows,capacity,price_minor,sold,cancelled,gross_minor,refunded_minor,
                        demand,sold_out_shows,recognized_at,admissions,tax_minor,net_minor,settlement_id)
  SELECT run_id,market_id,day,'2d',contract_id,shows,capacity,price_minor,sold,cancelled,gross_minor,refunded_minor,
         demand,sold_out_shows,recognized_at,admissions,tax_minor,net_minor,settlement_id FROM show_day;
DROP TABLE show_day;
ALTER TABLE show_day_v2 RENAME TO show_day;
CREATE INDEX show_day_unsettled ON show_day(contract_id,day) WHERE settlement_id IS NULL;
CREATE INDEX show_day_by_day ON show_day(market_id,day);
CREATE INDEX show_day_by_settlement ON show_day(settlement_id) WHERE settlement_id IS NOT NULL;
CREATE TRIGGER show_day_recognized_frozen BEFORE UPDATE ON show_day
WHEN OLD.recognized_at IS NOT NULL AND (
  NEW.sold<>OLD.sold OR NEW.cancelled<>OLD.cancelled OR NEW.gross_minor<>OLD.gross_minor OR
  NEW.refunded_minor<>OLD.refunded_minor OR NEW.capacity<>OLD.capacity OR NEW.shows<>OLD.shows OR
  NEW.price_minor<>OLD.price_minor OR NEW.format<>OLD.format OR NEW.recognized_at IS NOT OLD.recognized_at OR
  NEW.admissions IS NOT OLD.admissions OR NEW.tax_minor IS NOT OLD.tax_minor OR NEW.net_minor IS NOT OLD.net_minor OR
  (OLD.settlement_id IS NOT NULL AND NEW.settlement_id IS NOT OLD.settlement_id))
BEGIN SELECT RAISE(ABORT,'recognised show days are immutable'); END;
CREATE TRIGGER show_day_recognized_kept BEFORE DELETE ON show_day
WHEN OLD.recognized_at IS NOT NULL OR OLD.sold>0
BEGIN SELECT RAISE(ABORT,'show days with bookings or receipts cannot be deleted'); END;

-- CineBook buckets per format.
CREATE TABLE booking_hour_v2(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  hour_at INTEGER NOT NULL,
  format TEXT NOT NULL REFERENCES screen_format(code),
  sold INTEGER NOT NULL CHECK(sold>=0),
  cancelled INTEGER NOT NULL CHECK(cancelled>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  refunded_minor INTEGER NOT NULL CHECK(refunded_minor>=0),
  PRIMARY KEY(run_id,market_id,hour_at,format)
) WITHOUT ROWID;
INSERT INTO booking_hour_v2(run_id,market_id,hour_at,format,sold,cancelled,gross_minor,refunded_minor)
  SELECT run_id,market_id,hour_at,'2d',sold,cancelled,gross_minor,refunded_minor FROM booking_hour;
DROP TABLE booking_hour;
ALTER TABLE booking_hour_v2 RENAME TO booking_hour;

CREATE TABLE booking_day_v2(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  day INTEGER NOT NULL,
  format TEXT NOT NULL REFERENCES screen_format(code),
  sold INTEGER NOT NULL CHECK(sold>=0),
  cancelled INTEGER NOT NULL CHECK(cancelled>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  refunded_minor INTEGER NOT NULL CHECK(refunded_minor>=0),
  PRIMARY KEY(run_id,market_id,day,format)
) WITHOUT ROWID;
INSERT INTO booking_day_v2(run_id,market_id,day,format,sold,cancelled,gross_minor,refunded_minor)
  SELECT run_id,market_id,day,'2d',sold,cancelled,gross_minor,refunded_minor FROM booking_day;
DROP TABLE booking_day;
ALTER TABLE booking_day_v2 RENAME TO booking_day;

-- What each format brought in within a settlement; the rows of one settlement
-- add up exactly to its gross, tax and net.
CREATE TABLE settlement_format(
  settlement_id INTEGER NOT NULL REFERENCES settlement(id),
  format TEXT NOT NULL REFERENCES screen_format(code),
  admissions INTEGER NOT NULL CHECK(admissions>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  tax_minor INTEGER NOT NULL CHECK(tax_minor>=0),
  net_minor INTEGER NOT NULL CHECK(net_minor>=0),
  CHECK(gross_minor=tax_minor+net_minor),
  PRIMARY KEY(settlement_id,format)
) WITHOUT ROWID;
INSERT INTO settlement_format(settlement_id,format,admissions,gross_minor,tax_minor,net_minor)
  SELECT id,'2d',admissions,gross_minor,tax_minor,net_minor FROM settlement;
CREATE TRIGGER settlement_format_immutable BEFORE UPDATE ON settlement_format
BEGIN SELECT RAISE(ABORT,'settlements are immutable'); END;
CREATE TRIGGER settlement_format_no_delete BEFORE DELETE ON settlement_format
BEGIN SELECT RAISE(ABORT,'settlements are immutable'); END;
