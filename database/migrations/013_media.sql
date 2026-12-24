-- The Greenlight career database, migration 013: T6.6 news, rumours, talk and
-- showcases (ADR 0016). The press writes about what the other tables already
-- record. A news item is official (somebody announced it), reported (figures,
-- results and reviews) or a rumour, and always names the record it comes from.
-- A rumour is only what people say: it changes no fact, and later it is
-- confirmed or proved wrong by facts that are public by then. What people think
-- of a film is kept apart from how many know it and how much they look forward
-- to it.

PRAGMA defer_foreign_keys=ON;

-- ------------------------------------------------------------ awareness and anticipation

CREATE TABLE audience_snapshot_v6(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign','festival','soundtrack','franchise','re_release','showcase','reviews','talk','rumour'))
);
INSERT INTO audience_snapshot_v6(id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source)
  SELECT id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source FROM audience_snapshot;
DROP TABLE audience_snapshot;
ALTER TABLE audience_snapshot_v6 RENAME TO audience_snapshot;
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);

-- ------------------------------------------------------------ the press

CREATE TABLE press_outlet(
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL UNIQUE,
  market_id INTEGER REFERENCES market(id),                                -- NULL: read in every market
  focus TEXT NOT NULL CHECK(focus IN('screenplay','direction','acting','technical')), -- what its critics care about most
  strictness INTEGER NOT NULL CHECK(strictness BETWEEN -2000 AND 2000),   -- private: how hard its critics are to please
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);

-- One review per outlet and film, written before the first run opens.
CREATE TABLE press_review(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  outlet_id INTEGER NOT NULL REFERENCES press_outlet(id),
  published_at INTEGER NOT NULL,
  score INTEGER NOT NULL CHECK(score BETWEEN 0 AND 100),
  line TEXT NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  UNIQUE(movie_id,outlet_id)
);
CREATE INDEX press_review_by_time ON press_review(published_at);
CREATE TRIGGER press_review_immutable BEFORE UPDATE ON press_review
BEGIN SELECT RAISE(ABORT,'published reviews never change'); END;
CREATE TRIGGER press_review_no_delete BEFORE DELETE ON press_review
BEGIN SELECT RAISE(ABORT,'published reviews never change'); END;

-- ------------------------------------------------------------ rumours

-- What people say about a studio's plans. The claim is checked against public
-- facts only. No column here names a project the public does not know.
CREATE TABLE rumour(
  id INTEGER PRIMARY KEY,
  claim TEXT NOT NULL CHECK(claim IN('project','casting','sequel','licence')),
  company_id INTEGER NOT NULL REFERENCES company(id),
  genre_code TEXT REFERENCES genre(code),        -- project: the studio makes a film of this genre
  person_id INTEGER REFERENCES person(id),       -- casting: this person works with the studio
  project_id INTEGER REFERENCES project(id),     -- casting: on this film, when the public knows of it
  movie_id INTEGER REFERENCES movie(id),         -- sequel: another film follows this one; licence: this film is streamed
  platform_id INTEGER REFERENCES company(id),    -- licence: by this platform
  text TEXT NOT NULL,
  basis TEXT NOT NULL CHECK(basis IN('leak','guess')), -- private: whether somebody talked or somebody guessed
  started_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL CHECK(expires_at>started_at),
  denied_at INTEGER CHECK(denied_at>=started_at),
  status TEXT NOT NULL CHECK(status IN('open','confirmed','wrong','faded')),
  closed_at INTEGER,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((status='open')=(closed_at IS NULL)),
  CHECK((claim='project')=(genre_code IS NOT NULL)),
  CHECK((claim='casting')=(person_id IS NOT NULL)),
  CHECK(claim='casting' OR project_id IS NULL),
  CHECK((claim IN('sequel','licence'))=(movie_id IS NOT NULL)),
  CHECK((claim='licence')=(platform_id IS NOT NULL))
);
CREATE INDEX rumour_open ON rumour(id) WHERE status='open';
CREATE INDEX rumour_by_company ON rumour(company_id,started_at);
CREATE TRIGGER rumour_fixed BEFORE UPDATE ON rumour
WHEN OLD.status<>'open' OR NEW.claim<>OLD.claim OR NEW.company_id<>OLD.company_id OR NEW.genre_code IS NOT OLD.genre_code OR NEW.person_id IS NOT OLD.person_id OR
  NEW.project_id IS NOT OLD.project_id OR NEW.movie_id IS NOT OLD.movie_id OR NEW.platform_id IS NOT OLD.platform_id OR NEW.text<>OLD.text OR NEW.basis<>OLD.basis OR
  NEW.started_at<>OLD.started_at OR NEW.expires_at<>OLD.expires_at OR (OLD.denied_at IS NOT NULL AND NEW.denied_at IS NOT OLD.denied_at)
BEGIN SELECT RAISE(ABORT,'what was said stays said'); END;
CREATE TRIGGER rumour_no_delete BEFORE DELETE ON rumour
BEGIN SELECT RAISE(ABORT,'what was said stays said'); END;

-- ------------------------------------------------------------ showcases

-- A studio shows several films to the public on one day. What happened is
-- decided and stored when it is held; a replay only reads it.
CREATE TABLE showcase(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  name TEXT NOT NULL,
  scale TEXT NOT NULL CHECK(scale IN('stream','theatre','arena')),
  booked_at INTEGER NOT NULL,
  held_at INTEGER NOT NULL CHECK(held_at>booked_at),  -- the day of the show
  cost_minor INTEGER NOT NULL CHECK(cost_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  status TEXT NOT NULL CHECK(status IN('planned','held','cancelled')),
  closed_at INTEGER,
  viewers INTEGER CHECK(viewers>=0),
  reception INTEGER CHECK(reception BETWEEN 0 AND 10000),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((status='planned')=(closed_at IS NULL)),
  CHECK((status='held')=(viewers IS NOT NULL)),
  CHECK(reception IS NULL OR status='held')           -- a show with nothing to show has viewers but no reception
);
CREATE UNIQUE INDEX showcase_one_planned ON showcase(company_id) WHERE status='planned';
CREATE INDEX showcase_by_company ON showcase(company_id,held_at);
CREATE INDEX showcase_by_day ON showcase(held_at);
CREATE TRIGGER showcase_final BEFORE UPDATE ON showcase
WHEN OLD.status<>'planned' OR NEW.company_id<>OLD.company_id OR NEW.name<>OLD.name OR NEW.scale<>OLD.scale OR NEW.held_at<>OLD.held_at OR NEW.cost_minor<>OLD.cost_minor
BEGIN SELECT RAISE(ABORT,'a showcase is held once and never rewritten'); END;
CREATE TRIGGER showcase_no_delete BEFORE DELETE ON showcase
BEGIN SELECT RAISE(ABORT,'a showcase is held once and never rewritten'); END;

CREATE TABLE showcase_item(
  id INTEGER PRIMARY KEY,
  showcase_id INTEGER NOT NULL REFERENCES showcase(id),
  position INTEGER NOT NULL CHECK(position>=1),
  kind TEXT NOT NULL CHECK(kind IN('reveal','first_look','trailer','film_plan')),
  project_id INTEGER REFERENCES project(id),
  film_id INTEGER REFERENCES franchise_film(id),      -- film_plan: a planned film of a series
  title TEXT NOT NULL,                                -- as it was known when the line-up was made
  outcome TEXT NOT NULL CHECK(outcome IN('pending','shown','dropped')),
  reaction INTEGER CHECK(reaction BETWEEN 0 AND 10000),
  note TEXT NOT NULL DEFAULT '',
  CHECK((kind='film_plan')=(film_id IS NOT NULL)),
  CHECK((kind='film_plan')=(project_id IS NULL)),
  CHECK((outcome='shown')=(reaction IS NOT NULL)),
  UNIQUE(showcase_id,position)
);
CREATE INDEX showcase_item_by_project ON showcase_item(project_id) WHERE project_id IS NOT NULL;
CREATE UNIQUE INDEX showcase_item_first_look ON showcase_item(project_id) WHERE kind='first_look' AND outcome='shown';
CREATE TRIGGER showcase_item_final BEFORE UPDATE ON showcase_item
WHEN OLD.outcome<>'pending'
BEGIN SELECT RAISE(ABORT,'a showcase is held once and never rewritten'); END;
CREATE TRIGGER showcase_item_no_delete BEFORE DELETE ON showcase_item
BEGIN SELECT RAISE(ABORT,'a showcase is held once and never rewritten'); END;

-- What an item did, market by market.
CREATE TABLE showcase_effect(
  item_id INTEGER NOT NULL REFERENCES showcase_item(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  awareness_gain INTEGER NOT NULL,
  anticipation_gain INTEGER NOT NULL,
  PRIMARY KEY(item_id,market_id)
) WITHOUT ROWID;
CREATE TRIGGER showcase_effect_immutable BEFORE UPDATE ON showcase_effect
BEGIN SELECT RAISE(ABORT,'a showcase is held once and never rewritten'); END;
CREATE TRIGGER showcase_effect_no_delete BEFORE DELETE ON showcase_effect
BEGIN SELECT RAISE(ABORT,'a showcase is held once and never rewritten'); END;

-- ------------------------------------------------------------ what people say

-- One row per film, market and week: how many people talk about it, and in what mood.
CREATE TABLE social_summary(
  market_id INTEGER NOT NULL REFERENCES market(id),
  week_start INTEGER NOT NULL,                        -- the Monday the week began
  project_id INTEGER NOT NULL REFERENCES project(id),
  phase TEXT NOT NULL CHECK(phase IN('waiting','playing')),
  mentions INTEGER NOT NULL CHECK(mentions>=0),
  sentiment INTEGER NOT NULL CHECK(sentiment BETWEEN 0 AND 10000),
  PRIMARY KEY(market_id,week_start,project_id)
) WITHOUT ROWID;
CREATE INDEX social_summary_by_project ON social_summary(project_id,week_start);
CREATE TRIGGER social_summary_immutable BEFORE UPDATE ON social_summary
BEGIN SELECT RAISE(ABORT,'last week''s talk is over'); END;

-- ------------------------------------------------------------ records and milestones

-- The most tickets sold, by market. A new record is a new row; the first to
-- reach a figure keeps the record until somebody sells more.
CREATE TABLE industry_record(
  id INTEGER PRIMARY KEY,
  kind TEXT NOT NULL CHECK(kind IN('opening_day','opening_weekend','first_run','cinema_day')),
  market_id INTEGER NOT NULL REFERENCES market(id),
  movie_id INTEGER REFERENCES movie(id),              -- NULL for a day of all films together
  run_id INTEGER REFERENCES release_run(id),          -- NULL for films from before the career
  admissions INTEGER NOT NULL CHECK(admissions>0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  set_at INTEGER NOT NULL,                            -- the day it was reached
  recorded_at INTEGER NOT NULL,
  previous_id INTEGER UNIQUE REFERENCES industry_record(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((kind='cinema_day')=(movie_id IS NULL))
);
CREATE INDEX industry_record_current ON industry_record(market_id,kind,id);
CREATE TRIGGER industry_record_immutable BEFORE UPDATE ON industry_record
BEGIN SELECT RAISE(ABORT,'records are only ever beaten'); END;
CREATE TRIGGER industry_record_no_delete BEFORE DELETE ON industry_record
BEGIN SELECT RAISE(ABORT,'records are only ever beaten'); END;

CREATE TABLE milestone(
  id INTEGER PRIMARY KEY,
  kind TEXT NOT NULL CHECK(kind IN('studio_films','studio_audience','film_audience','person_films','first_award')),
  company_id INTEGER REFERENCES company(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),     -- the film that did it
  person_id INTEGER REFERENCES person(id),
  value INTEGER NOT NULL CHECK(value>0),
  reached_at INTEGER NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((kind='person_films')=(person_id IS NOT NULL)),
  CHECK((kind IN('studio_films','studio_audience','first_award'))=(company_id IS NOT NULL))
);
CREATE UNIQUE INDEX milestone_once ON milestone(kind,COALESCE(company_id,person_id,movie_id),value);
CREATE INDEX milestone_by_company ON milestone(company_id,reached_at) WHERE company_id IS NOT NULL;
CREATE TRIGGER milestone_immutable BEFORE UPDATE ON milestone
BEGIN SELECT RAISE(ABORT,'milestones are permanent records'); END;
CREATE TRIGGER milestone_no_delete BEFORE DELETE ON milestone
BEGIN SELECT RAISE(ABORT,'milestones are permanent records'); END;

-- ------------------------------------------------------------ news

CREATE TABLE news_item(
  id INTEGER PRIMARY KEY,
  published_at INTEGER NOT NULL,
  topic TEXT NOT NULL CHECK(topic IN('project','casting','trailer','release','box_office','reviews','awards','deal','franchise','showcase','milestone','record','talk','rumour')),
  reliability TEXT NOT NULL CHECK(reliability IN('official','reported','rumour')),
  template_key TEXT NOT NULL,
  source_kind TEXT NOT NULL,                          -- the table of the record this is about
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
CREATE INDEX news_item_by_time ON news_item(published_at,id);
CREATE INDEX news_item_by_project ON news_item(project_id,published_at) WHERE project_id IS NOT NULL;
CREATE INDEX news_item_by_company ON news_item(company_id,published_at) WHERE company_id IS NOT NULL;
CREATE TRIGGER news_item_immutable BEFORE UPDATE ON news_item
BEGIN SELECT RAISE(ABORT,'published news never changes'); END;
CREATE TRIGGER news_item_no_delete BEFORE DELETE ON news_item
BEGIN SELECT RAISE(ABORT,'published news never changes'); END;

-- What the news desk looks up every day.
CREATE INDEX project_plan_greenlit ON project_plan(greenlit_at) WHERE greenlit_at IS NOT NULL;
CREATE INDEX project_plan_cancelled ON project_plan(cancelled_at) WHERE cancelled_at IS NOT NULL;
CREATE INDEX campaign_by_start ON campaign(started_at) WHERE kind<>'campaign';
CREATE INDEX talent_contract_by_day ON talent_contract(signed_at);
CREATE INDEX release_run_by_plan ON release_run(planned_at);
CREATE INDEX release_run_by_day ON release_run(release_at);
CREATE INDEX release_run_by_end ON release_run(ended_at) WHERE ended_at IS NOT NULL;
CREATE INDEX rights_grant_by_day ON rights_grant(signed_at);
CREATE INDEX ancillary_grant_by_day ON ancillary_grant(signed_at) WHERE kind='remake';
CREATE INDEX franchise_film_announced ON franchise_film(announced_at) WHERE announced_at IS NOT NULL;
CREATE INDEX franchise_film_dropped ON franchise_film(dropped_at) WHERE dropped_at IS NOT NULL;
CREATE INDEX viral_moment_by_day ON viral_moment(at_minute);
