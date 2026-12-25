-- The Greenlight career database, migration 017: CineBook as a place of its
-- own (ADR 0022). Studios ask cinemas for extra shows, chains answer, and the
-- advance sale of every film is counted. Nothing here is a second source of
-- money: a ticket still belongs to exactly one show day.

-- ------------------------------------------------------------ show days

-- What the last daily booking added, so that figures can follow the hour of
-- the day, and how many of a day's shows and seats are early or late extras.
ALTER TABLE show_day ADD COLUMN latest_sold INTEGER NOT NULL DEFAULT 0 CHECK(latest_sold>=0);
ALTER TABLE show_day ADD COLUMN latest_cancelled INTEGER NOT NULL DEFAULT 0 CHECK(latest_cancelled>=0);
ALTER TABLE show_day ADD COLUMN extra_shows INTEGER NOT NULL DEFAULT 0 CHECK(extra_shows>=0);
ALTER TABLE show_day ADD COLUMN extra_seats INTEGER NOT NULL DEFAULT 0 CHECK(extra_seats>=0);
CREATE INDEX show_day_on_sale ON show_day(run_id,market_id,day) WHERE recognized_at IS NULL;

-- ------------------------------------------------------------ what a run has sold

-- Tickets held since bookings opened, and those bought before the opening day.
ALTER TABLE release_market ADD COLUMN booked_total INTEGER NOT NULL DEFAULT 0 CHECK(booked_total>=0);
ALTER TABLE release_market ADD COLUMN booked_gross_minor INTEGER NOT NULL DEFAULT 0 CHECK(booked_gross_minor>=0);
ALTER TABLE release_market ADD COLUMN advance_sold INTEGER NOT NULL DEFAULT 0 CHECK(advance_sold>=0);
ALTER TABLE release_market ADD COLUMN advance_gross_minor INTEGER NOT NULL DEFAULT 0 CHECK(advance_gross_minor>=0);
-- Finished runs are frozen; they are opened once, to count what their own bookings already say.
DROP TRIGGER release_market_final;
UPDATE release_market SET
  booked_total=max(0,COALESCE((SELECT sum(b.sold-b.cancelled) FROM booking_day b WHERE b.run_id=release_market.run_id AND b.market_id=release_market.market_id),0)),
  booked_gross_minor=max(0,COALESCE((SELECT sum(b.gross_minor-b.refunded_minor) FROM booking_day b WHERE b.run_id=release_market.run_id AND b.market_id=release_market.market_id),0)),
  advance_sold=max(0,COALESCE((SELECT sum(b.sold-b.cancelled) FROM booking_day b WHERE b.run_id=release_market.run_id AND b.market_id=release_market.market_id
    AND b.day<(SELECT r.release_at FROM release_run r WHERE r.id=release_market.run_id)),0)),
  advance_gross_minor=max(0,COALESCE((SELECT sum(b.gross_minor-b.refunded_minor) FROM booking_day b WHERE b.run_id=release_market.run_id AND b.market_id=release_market.market_id
    AND b.day<(SELECT r.release_at FROM release_run r WHERE r.id=release_market.run_id)),0));
CREATE TRIGGER release_market_final BEFORE UPDATE ON release_market
WHEN OLD.status IN('ended','cancelled') AND EXISTS(SELECT 1 FROM release_run r WHERE r.id=OLD.run_id AND r.status IN('completed','cancelled'))
BEGIN SELECT RAISE(ABORT,'a finished release run never changes'); END;
-- When the studio was told that seats are running out (once for each run).
ALTER TABLE release_run ADD COLUMN seats_short_at INTEGER;

-- ------------------------------------------------------------ extra shows

-- A studio asks the cinemas of one country; every chain answers for itself the next morning.
CREATE TABLE extra_show_request(
  id INTEGER PRIMARY KEY,
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  asked_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('asked','granted','partly','declined','lapsed')),
  answered_at INTEGER,
  shows_added INTEGER NOT NULL DEFAULT 0 CHECK(shows_added>=0),
  seats_added INTEGER NOT NULL DEFAULT 0 CHECK(seats_added>=0),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((status='asked')=(answered_at IS NULL)),
  CHECK((status IN('granted','partly'))=(shows_added>0))
);
CREATE UNIQUE INDEX extra_show_request_open ON extra_show_request(run_id,market_id) WHERE status='asked';
CREATE INDEX extra_show_request_by_run ON extra_show_request(run_id,market_id,asked_at);
CREATE TRIGGER extra_show_request_final BEFORE UPDATE ON extra_show_request WHEN OLD.status<>'asked'
BEGIN SELECT RAISE(ABORT,'an answered request stays as it was answered'); END;

CREATE TABLE extra_show_answer(
  request_id INTEGER NOT NULL REFERENCES extra_show_request(id),
  circuit_id INTEGER NOT NULL REFERENCES cinema_circuit(id),
  answer TEXT NOT NULL CHECK(answer IN('agreed','not_full','no_halls','already_added')),
  shows INTEGER NOT NULL CHECK(shows>=0),
  seats INTEGER NOT NULL CHECK(seats>=0),
  CHECK((answer='agreed')=(shows>0)),
  PRIMARY KEY(request_id,circuit_id)
) WITHOUT ROWID;

-- Halls a chain opens before nine in the morning or after midnight for a film
-- on one day. They already play the film, so nobody else loses a screen; the
-- two extra slots lie outside the ordinary day, so shows never overlap.
CREATE TABLE extra_show(
  agreement_id INTEGER NOT NULL REFERENCES exhibition_agreement(id),
  day INTEGER NOT NULL,
  format TEXT NOT NULL REFERENCES screen_format(code),
  halls INTEGER NOT NULL CHECK(halls>0),
  per_hall INTEGER NOT NULL CHECK(per_hall BETWEEN 1 AND 2),
  request_id INTEGER NOT NULL REFERENCES extra_show_request(id),
  PRIMARY KEY(agreement_id,day,format)
) WITHOUT ROWID;
CREATE INDEX extra_show_by_day ON extra_show(day);

-- ------------------------------------------------------------ advance sales

-- Round numbers a film passed before it opened, all countries together, and the hour it did.
CREATE TABLE booking_milestone(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  tickets INTEGER NOT NULL CHECK(tickets>0),
  reached_at INTEGER NOT NULL,
  PRIMARY KEY(run_id,tickets)
) WITHOUT ROWID;
CREATE INDEX booking_milestone_by_time ON booking_milestone(reached_at);
