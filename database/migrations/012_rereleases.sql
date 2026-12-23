-- The Greenlight career database, migration 012: T6.5 re-releases and legacy
-- (ADR 0015). A finished film can come back to cinemas. Every return is its own
-- release run with its own contracts, tickets and settlements, so the figures of
-- the first run never change; what a film took over its whole life is always the
-- sum of its runs. Old prints can be restored, recut or dubbed as new editions,
-- films of one franchise can return together, distributors propose returns, and
-- now and then an old film is suddenly on everybody's lips.

PRAGMA defer_foreign_keys=ON;

-- ------------------------------------------------------------ editions

-- release_run and the jobs refer to this table, so it keeps its name and ids.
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
  method TEXT NOT NULL DEFAULT 'original' CHECK(method IN('original','native','conversion','mastering','restoration','recut','dub')),
  source_version_id INTEGER REFERENCES movie_version(id),
  presentation INTEGER CHECK(presentation BETWEEN 0 AND 10000),
  edition TEXT NOT NULL DEFAULT 'original' CHECK(edition IN('original','restored','directors_cut')),
  CHECK((format='2d')=(method IN('original','restoration','recut','dub'))),
  CHECK((method='original')=(source_version_id IS NULL)),
  CHECK((method='original')=(presentation IS NULL)),
  CHECK((edition='restored')=(method='restoration')),
  CHECK((edition='directors_cut')=(method='recut')),
  UNIQUE(movie_id,language_code,format,edition)
);
INSERT INTO movie_version(id,movie_id,language_code,runtime_minutes,format,state,approved_at,method,source_version_id,presentation)
  SELECT id,movie_id,language_code,runtime_minutes,format,state,approved_at,method,source_version_id,presentation FROM movie_version_old;
DROP TABLE movie_version_old;

-- Work on an old film: restoring the print, a director's cut, or a dub.
CREATE TABLE edition_job(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  kind TEXT NOT NULL CHECK(kind IN('restoration','directors_cut','dub')),
  language_code TEXT NOT NULL REFERENCES language(code),
  source_version_id INTEGER NOT NULL REFERENCES movie_version(id),
  cost_minor INTEGER NOT NULL CHECK(cost_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  ordered_at INTEGER NOT NULL,
  due_at INTEGER NOT NULL CHECK(due_at>ordered_at),
  state TEXT NOT NULL CHECK(state IN('active','done')),
  output_version_id INTEGER UNIQUE REFERENCES movie_version(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((state='done')=(output_version_id IS NOT NULL)),
  UNIQUE(movie_id,kind,language_code)
);
CREATE INDEX edition_job_by_company ON edition_job(company_id,state,due_at);
CREATE TRIGGER edition_job_no_delete BEFORE DELETE ON edition_job
BEGIN SELECT RAISE(ABORT,'edition work is a permanent record'); END;

-- A return starts from what people remember, not from the first campaign.
CREATE TABLE audience_snapshot_v5(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign','festival','soundtrack','franchise','re_release'))
);
INSERT INTO audience_snapshot_v5(id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source)
  SELECT id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source FROM audience_snapshot;
DROP TABLE audience_snapshot;
ALTER TABLE audience_snapshot_v5 RENAME TO audience_snapshot;
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);

-- ------------------------------------------------------------ separate runs

-- Films of one franchise that return on the same day. Each still has its own run.
CREATE TABLE marathon(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  name TEXT NOT NULL,
  release_at INTEGER NOT NULL,
  planned_at INTEGER NOT NULL
);

CREATE TABLE release_run_old AS SELECT * FROM release_run;
DROP TABLE release_run;
CREATE TABLE release_run(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  version_id INTEGER NOT NULL REFERENCES movie_version(id),
  producer_id INTEGER NOT NULL REFERENCES company(id),
  kind TEXT NOT NULL CHECK(kind IN('original','re_release')),
  release_at INTEGER NOT NULL,
  booking_opens_at INTEGER NOT NULL,
  planned_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('planned','booking','playing','completed','cancelled')),
  ended_at INTEGER,
  producer_receipts_minor INTEGER NOT NULL DEFAULT 0 CHECK(producer_receipts_minor>=0),
  costs_minor INTEGER,
  verdict TEXT CHECK(verdict IN('blockbuster','hit','average','flop','disaster')),
  marathon_id INTEGER REFERENCES marathon(id),
  print_rating INTEGER CHECK(print_rating BETWEEN 0 AND 10000), -- how good the print of a returning film looks
  CHECK(booking_opens_at<release_at),
  CHECK(planned_at<=booking_opens_at),
  CHECK(kind='re_release' OR (marathon_id IS NULL AND print_rating IS NULL)),
  CHECK(kind='original' OR verdict IS NULL)                     -- a return is not judged again
);
INSERT INTO release_run(id,project_id,movie_id,version_id,producer_id,kind,release_at,booking_opens_at,planned_at,status,ended_at,producer_receipts_minor,
    costs_minor,verdict)
  SELECT id,project_id,movie_id,version_id,producer_id,kind,release_at,booking_opens_at,planned_at,status,ended_at,producer_receipts_minor,
    costs_minor,verdict FROM release_run_old;
DROP TABLE release_run_old;
CREATE UNIQUE INDEX release_run_one_active ON release_run(project_id) WHERE status IN('planned','booking','playing');
CREATE INDEX release_run_by_status ON release_run(status,release_at);
CREATE INDEX release_run_by_producer ON release_run(producer_id,release_at);
CREATE INDEX release_run_by_movie ON release_run(movie_id,release_at);
CREATE INDEX release_run_by_marathon ON release_run(marathon_id) WHERE marathon_id IS NOT NULL;
-- A film has one first run, whatever comes later.
CREATE UNIQUE INDEX release_run_one_original ON release_run(movie_id) WHERE kind='original' AND status<>'cancelled';

CREATE TRIGGER release_run_final BEFORE UPDATE ON release_run
WHEN OLD.status IN('completed','cancelled')
BEGIN SELECT RAISE(ABORT,'a finished release run never changes'); END;
CREATE TRIGGER release_run_no_delete BEFORE DELETE ON release_run
BEGIN SELECT RAISE(ABORT,'release runs are permanent records'); END;
CREATE TRIGGER release_run_keeps_kind BEFORE UPDATE ON release_run
WHEN NEW.kind<>OLD.kind OR NEW.movie_id<>OLD.movie_id OR NEW.project_id<>OLD.project_id OR NEW.version_id<>OLD.version_id OR
  NEW.producer_id<>OLD.producer_id OR NEW.marathon_id IS NOT OLD.marathon_id
BEGIN SELECT RAISE(ABORT,'a release run keeps its film, version and kind'); END;

-- How curious a market is about a returning film (10000 for a first run).
ALTER TABLE release_market ADD COLUMN interest_bp INTEGER NOT NULL DEFAULT 10000 CHECK(interest_bp BETWEEN 0 AND 10000);
CREATE TRIGGER release_market_final BEFORE UPDATE ON release_market
WHEN OLD.status IN('ended','cancelled') AND EXISTS(SELECT 1 FROM release_run r WHERE r.id=OLD.run_id AND r.status IN('completed','cancelled'))
BEGIN SELECT RAISE(ABORT,'a finished release run never changes'); END;

-- Why people wanted to see the film again; the parts add up to the interest.
CREATE TABLE rerelease_reason(
  run_id INTEGER NOT NULL REFERENCES release_run(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  position INTEGER NOT NULL,
  reason TEXT NOT NULL CHECK(reason IN('classic','new_here','nostalgia','anniversary','sequel','award','viral','restored','directors_cut','premium',
    'marathon','seen_again','too_soon','limit')),
  interest_bp INTEGER NOT NULL,
  detail TEXT NOT NULL,
  PRIMARY KEY(run_id,market_id,reason)
) WITHOUT ROWID;
CREATE TRIGGER rerelease_reason_immutable BEFORE UPDATE ON rerelease_reason
BEGIN SELECT RAISE(ABORT,'the reasons for a return are recorded once'); END;
CREATE TRIGGER rerelease_reason_no_delete BEFORE DELETE ON rerelease_reason
BEGIN SELECT RAISE(ABORT,'the reasons for a return are recorded once'); END;

-- ------------------------------------------------------------ who asks for a return

-- A distributor asks to show an old film again in its market and advances the
-- preparation. The producer keeps the film and decides. The advance is paid back
-- out of the producer's receipts from this return only, as far as they reach.
CREATE TABLE rerelease_proposal(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  owner_id INTEGER NOT NULL REFERENCES company(id),
  distributor_id INTEGER NOT NULL REFERENCES company(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  release_at INTEGER NOT NULL,
  reason TEXT NOT NULL CHECK(reason IN('anniversary','sequel','award','viral','nostalgia')),
  detail TEXT NOT NULL,
  support_minor INTEGER NOT NULL CHECK(support_minor>0),  -- the preparation, in the distributor's currency
  advance_minor INTEGER NOT NULL CHECK(advance_minor>0),  -- the same tickets in the producer's currency
  repaid_minor INTEGER NOT NULL DEFAULT 0,                -- of the advance, so far
  currency_code TEXT NOT NULL REFERENCES currency(code),
  created_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL CHECK(expires_at>created_at),
  status TEXT NOT NULL CHECK(status IN('open','accepted','declined','expired')),
  closed_at INTEGER,
  run_id INTEGER UNIQUE REFERENCES release_run(id),
  CHECK(owner_id<>distributor_id),
  CHECK((status='open')=(closed_at IS NULL)),
  CHECK((status='accepted')=(run_id IS NOT NULL)),
  CHECK(repaid_minor BETWEEN 0 AND advance_minor AND (repaid_minor=0 OR status='accepted'))
);
CREATE UNIQUE INDEX rerelease_proposal_one_open ON rerelease_proposal(movie_id,market_id) WHERE status='open';
CREATE INDEX rerelease_proposal_by_owner ON rerelease_proposal(owner_id,created_at);
CREATE INDEX rerelease_proposal_by_movie ON rerelease_proposal(movie_id,created_at);
CREATE TRIGGER rerelease_proposal_fixed BEFORE UPDATE ON rerelease_proposal
WHEN (OLD.status<>'open' AND (NEW.status<>OLD.status OR NEW.closed_at<>OLD.closed_at OR NEW.run_id IS NOT OLD.run_id)) OR NEW.repaid_minor<OLD.repaid_minor OR
  NEW.advance_minor<>OLD.advance_minor OR NEW.movie_id<>OLD.movie_id OR NEW.owner_id<>OLD.owner_id OR NEW.distributor_id<>OLD.distributor_id OR
  NEW.market_id<>OLD.market_id OR NEW.release_at<>OLD.release_at OR NEW.support_minor<>OLD.support_minor OR NEW.currency_code<>OLD.currency_code OR
  NEW.created_at<>OLD.created_at OR NEW.expires_at<>OLD.expires_at
BEGIN SELECT RAISE(ABORT,'a proposal is answered once and never rewritten'); END;
CREATE TRIGGER rerelease_proposal_no_delete BEFORE DELETE ON rerelease_proposal
BEGIN SELECT RAISE(ABORT,'a proposal is answered once and never rewritten'); END;

-- A scene, a song or a meme makes people talk about an old film for a while.
CREATE TABLE viral_moment(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  at_minute INTEGER NOT NULL,
  strength INTEGER NOT NULL CHECK(strength BETWEEN 0 AND 10000),
  cause TEXT NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);
CREATE INDEX viral_moment_by_movie ON viral_moment(movie_id,at_minute);
CREATE TRIGGER viral_moment_immutable BEFORE UPDATE ON viral_moment
BEGIN SELECT RAISE(ABORT,'viral moments are permanent records'); END;
CREATE TRIGGER viral_moment_no_delete BEFORE DELETE ON viral_moment
BEGIN SELECT RAISE(ABORT,'viral moments are permanent records'); END;

-- ------------------------------------------------------------ lifetime box office

-- One row per film, run and market, from before the career or since. Lifetime
-- totals are always summed from here and never stored.
CREATE VIEW movie_market_run AS
  SELECT h.movie_id,h.market_id,NULL AS run_id,'original' AS kind,h.released_at AS opened_at,h.currency_code,h.admissions,h.gross_minor,'completed' AS status
    FROM historical_release h
  UNION ALL
  SELECT r.movie_id,rm.market_id,r.id,r.kind,r.release_at,m.currency_code,rm.admissions_total,rm.gross_total_minor,r.status
    FROM release_run r JOIN release_market rm ON rm.run_id=r.id JOIN market m ON m.id=rm.market_id
    WHERE r.status IN('playing','completed') AND rm.status IN('playing','ended');
