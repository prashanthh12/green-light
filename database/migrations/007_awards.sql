-- T6.4 awards and festivals (rule t6-awards-1, provisional; ADR 0010).
-- Each market has one national award body; worlds with two or more markets
-- also have one international body, and up to three film festivals are hosted
-- in the largest markets. Every body holds one edition a year. Studios enter
-- their films (paying an entry fee and, for awards, an optional campaign);
-- only entered films are judged. Nominations (a festival's competition
-- lineup) and winners are stored when they are decided and never change
-- afterwards, so watching, skipping or replaying a ceremony only reads stored
-- results and can never reroll a winner. Winners receive prize money.

CREATE TABLE award_body(
  id INTEGER PRIMARY KEY,
  market_id INTEGER REFERENCES market(id),      -- host market; NULL for the international body
  name TEXT NOT NULL,
  short_name TEXT NOT NULL,
  scope TEXT NOT NULL CHECK(scope IN('national','international','festival')),
  slot INTEGER NOT NULL DEFAULT 0 CHECK(slot>=0),  -- festival season slot / calendar stagger
  founded_at INTEGER NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((scope='international')=(market_id IS NULL)),
  UNIQUE(scope,market_id)
);
CREATE UNIQUE INDEX award_body_one_international ON award_body(scope) WHERE scope='international';

CREATE TABLE award_event(
  id INTEGER PRIMARY KEY,
  body_id INTEGER NOT NULL REFERENCES award_body(id),
  edition INTEGER NOT NULL,                      -- awards: the eligibility year; festivals: the festival year
  eligible_from INTEGER NOT NULL,
  eligible_until INTEGER NOT NULL,               -- exclusive; festivals: films finished by entries close
  reminder_at INTEGER NOT NULL,                  -- entry reminder mail
  entries_close_at INTEGER NOT NULL,
  nominations_at INTEGER NOT NULL,               -- festivals: competition lineup announced
  opens_at INTEGER,                              -- festivals only: the festival opens (premiere rule)
  ceremony_at INTEGER NOT NULL,                  -- festivals: closing night prizes
  status TEXT NOT NULL CHECK(status IN('open','nominated','complete','skipped')),
  eligible_films INTEGER CHECK(eligible_films>=0),   -- entered films that qualified when judged
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  UNIQUE(body_id,edition),
  CHECK(eligible_from<eligible_until AND eligible_until<=entries_close_at AND reminder_at<entries_close_at
        AND entries_close_at<=nominations_at AND nominations_at<ceremony_at),
  CHECK(opens_at IS NULL OR (nominations_at<opens_at AND opens_at<ceremony_at))
);
CREATE INDEX award_event_by_status ON award_event(status,ceremony_at);

CREATE TABLE award_category(
  id INTEGER PRIMARY KEY,
  award_event_id INTEGER NOT NULL REFERENCES award_event(id),
  code TEXT NOT NULL CHECK(code IN('best_film','best_director','best_lead','best_supporting','best_screenplay','grand_prize','jury_prize')),
  name TEXT NOT NULL,
  subject_kind TEXT NOT NULL CHECK(subject_kind IN('movie','person')),
  display_order INTEGER NOT NULL,
  UNIQUE(award_event_id,code)
);

-- A studio's entry of one of its films. Entries close before judging and are
-- final; the fee and any campaign are paid when the film is entered. A film
-- premieres at one festival at most.
CREATE TABLE award_entry(
  id INTEGER PRIMARY KEY,
  award_event_id INTEGER NOT NULL REFERENCES award_event(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  entered_at INTEGER NOT NULL,
  fee_minor INTEGER NOT NULL CHECK(fee_minor>=0),
  campaign_minor INTEGER NOT NULL DEFAULT 0 CHECK(campaign_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  UNIQUE(award_event_id,movie_id)
);
CREATE INDEX award_entry_movie ON award_entry(movie_id);
CREATE TRIGGER award_entry_immutable BEFORE UPDATE ON award_entry
BEGIN SELECT RAISE(ABORT,'award entries are final'); END;
CREATE TRIGGER award_entry_no_delete BEFORE DELETE ON award_entry
BEGIN SELECT RAISE(ABORT,'award entries are final'); END;

-- A nominee is a film (best_film) or one credited person on a film. jury_score is
-- the jury's private assessment and never leaves the engine's read models.
CREATE TABLE award_nomination(
  id INTEGER PRIMARY KEY,
  category_id INTEGER NOT NULL REFERENCES award_category(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  person_id INTEGER REFERENCES person(id),
  company_id INTEGER NOT NULL REFERENCES company(id),   -- the film's producer
  jury_score INTEGER NOT NULL CHECK(jury_score BETWEEN 0 AND 10000),
  nominated_at INTEGER NOT NULL
);
CREATE UNIQUE INDEX award_nomination_unique ON award_nomination(category_id,movie_id,COALESCE(person_id,0));
CREATE INDEX award_nomination_movie ON award_nomination(movie_id);
CREATE INDEX award_nomination_person ON award_nomination(person_id) WHERE person_id IS NOT NULL;
CREATE TRIGGER award_nomination_immutable BEFORE UPDATE ON award_nomination
BEGIN SELECT RAISE(ABORT,'award nominations are immutable'); END;
CREATE TRIGGER award_nomination_no_delete BEFORE DELETE ON award_nomination
BEGIN SELECT RAISE(ABORT,'award nominations are immutable'); END;

-- One winner per category, decided once at the ceremony, with the prize paid to
-- the film's producer (in the producer's currency).
CREATE TABLE award_result(
  category_id INTEGER PRIMARY KEY REFERENCES award_category(id),
  nomination_id INTEGER NOT NULL UNIQUE REFERENCES award_nomination(id),
  final_score INTEGER NOT NULL,
  finalized_at INTEGER NOT NULL,
  prize_minor INTEGER NOT NULL DEFAULT 0 CHECK(prize_minor>=0),
  prize_currency_code TEXT REFERENCES currency(code),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);
CREATE TRIGGER award_result_matches_category BEFORE INSERT ON award_result
WHEN (SELECT category_id FROM award_nomination WHERE id=NEW.nomination_id) IS NOT NEW.category_id
BEGIN SELECT RAISE(ABORT,'the winner must be a nominee of the category'); END;
CREATE TRIGGER award_result_immutable BEFORE UPDATE ON award_result
BEGIN SELECT RAISE(ABORT,'award results are immutable; a ceremony cannot reroll winners'); END;
CREATE TRIGGER award_result_no_delete BEFORE DELETE ON award_result
BEGIN SELECT RAISE(ABORT,'award results are immutable; a ceremony cannot reroll winners'); END;

-- Reputation changes may now come from awards and festivals as well as release verdicts.
CREATE TABLE reputation_history_v2(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  at_minute INTEGER NOT NULL,
  before_rating INTEGER NOT NULL CHECK(before_rating BETWEEN 0 AND 10000),
  after_rating INTEGER NOT NULL CHECK(after_rating BETWEEN 0 AND 10000),
  reason TEXT NOT NULL CHECK(reason IN('release_verdict','award_nomination','award_win','festival_selection','festival_prize')),
  run_id INTEGER REFERENCES release_run(id),
  award_nomination_id INTEGER REFERENCES award_nomination(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((reason='release_verdict')=(run_id IS NOT NULL)),
  CHECK((reason<>'release_verdict')=(award_nomination_id IS NOT NULL)),
  UNIQUE(company_id,reason,run_id),
  UNIQUE(company_id,reason,award_nomination_id)
);
INSERT INTO reputation_history_v2(id,company_id,at_minute,before_rating,after_rating,reason,run_id,award_nomination_id,rule_version_id)
  SELECT id,company_id,at_minute,before_rating,after_rating,reason,run_id,NULL,rule_version_id FROM reputation_history;
DROP TABLE reputation_history;
ALTER TABLE reputation_history_v2 RENAME TO reputation_history;
CREATE INDEX reputation_history_by_company ON reputation_history(company_id,at_minute);

-- Festival selections and prizes build buzz for a film before its release.
CREATE TABLE audience_snapshot_v2(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign','festival'))
);
INSERT INTO audience_snapshot_v2(id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source)
  SELECT id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source FROM audience_snapshot;
DROP TABLE audience_snapshot;
ALTER TABLE audience_snapshot_v2 RENAME TO audience_snapshot;
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);
