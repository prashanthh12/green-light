-- The Greenlight career database, migration 019: posters, teasers, songs and
-- trailers (ADR 0025). A studio shows a film to the public in steps, each on a
-- day it chooses. What was shown stays on record with what people made of it.

PRAGMA defer_foreign_keys=ON;

-- Interest can now also come from a poster, a teaser or a song.
CREATE TABLE audience_snapshot_v7(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign','festival','soundtrack','franchise','re_release','showcase','reviews','talk','rumour',
    'poster','teaser','song'))
);
INSERT INTO audience_snapshot_v7(id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source)
  SELECT id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source FROM audience_snapshot;
DROP TABLE audience_snapshot;
ALTER TABLE audience_snapshot_v7 RENAME TO audience_snapshot;
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);

-- One row for each thing a studio shows: planned for a day, then released or
-- called off. A film has one poster, one teaser, a first and a final trailer,
-- and as many songs as its music director writes for it.
CREATE TABLE publicity_item(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  market_id INTEGER NOT NULL REFERENCES market(id),    -- where it is shown: the studio's home
  kind TEXT NOT NULL CHECK(kind IN('poster','teaser','song','trailer','final_trailer')),
  number INTEGER NOT NULL CHECK(number BETWEEN 1 AND 8 AND (kind='song' OR number=1)),
  title TEXT NOT NULL DEFAULT '',                      -- of a song
  person_id INTEGER REFERENCES person(id),             -- the music director of a song, the director of photography of a teaser
  status TEXT NOT NULL CHECK(status IN('planned','released','cancelled')),
  planned_at INTEGER NOT NULL,                         -- when the studio decided on it
  release_at INTEGER NOT NULL,                         -- the day it chose; then the day it came out
  moved_days INTEGER NOT NULL DEFAULT 0 CHECK(moved_days>=0), -- how much later than planned, when something was not ready
  cost_minor INTEGER NOT NULL DEFAULT 0 CHECK(cost_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  reaction INTEGER CHECK(reaction BETWEEN 0 AND 10000),
  attention_bp INTEGER CHECK(attention_bp BETWEEN 0 AND 10000), -- how much of the day's attention it got
  rival_item_id INTEGER REFERENCES publicity_item(id), -- the largest one that came out around the same day
  awareness_gain INTEGER,
  anticipation_gain INTEGER,
  listeners INTEGER CHECK(listeners>=0),               -- of a song, in its first weeks
  campaign_id INTEGER REFERENCES campaign(id),         -- trailers
  note TEXT NOT NULL DEFAULT '',                       -- why it was called off
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((status='released')=(reaction IS NOT NULL AND attention_bp IS NOT NULL AND awareness_gain IS NOT NULL AND anticipation_gain IS NOT NULL)),
  CHECK(kind='song' OR listeners IS NULL),
  CHECK(kind<>'song' OR title<>'')
);
CREATE UNIQUE INDEX publicity_item_once ON publicity_item(project_id,kind,number) WHERE status<>'cancelled';
CREATE INDEX publicity_item_by_day ON publicity_item(market_id,release_at) WHERE status<>'cancelled' AND kind IN('teaser','trailer','final_trailer');
CREATE INDEX publicity_item_released ON publicity_item(release_at) WHERE status='released';
CREATE INDEX publicity_item_by_person ON publicity_item(person_id,release_at) WHERE person_id IS NOT NULL;
CREATE TRIGGER publicity_item_final BEFORE UPDATE ON publicity_item WHEN OLD.status<>'planned'
BEGIN SELECT RAISE(ABORT,'what was shown to the public never changes'); END;
CREATE TRIGGER publicity_item_no_delete BEFORE DELETE ON publicity_item
BEGIN SELECT RAISE(ABORT,'what was shown to the public is kept'); END;
