-- The Greenlight career database, migration 011: T6.3 franchises and cinematic
-- universes (ADR 0014). A franchise belongs to one studio and has phases,
-- characters and films. A film in a franchise is a plan until a project makes
-- it: plans never spend money. Story order and release order are separate.
-- Characters are separate from the people who play them, and who played whom in
-- a finished film never changes. Another studio's characters need a permission.

-- ------------------------------------------------------------ widened lists

CREATE TABLE audience_snapshot_v4(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign','festival','soundtrack','franchise'))
);
INSERT INTO audience_snapshot_v4(id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source)
  SELECT id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source FROM audience_snapshot;
DROP TABLE audience_snapshot;
ALTER TABLE audience_snapshot_v4 RENAME TO audience_snapshot;
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);

CREATE TABLE project_plan_v3(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  origin_kind TEXT NOT NULL CHECK(origin_kind IN('studio_concept','director_pitch','remake','franchise')),
  logline TEXT NOT NULL,
  budget_tier TEXT NOT NULL CHECK(budget_tier IN('micro','low','mid','high','tentpole')),
  production_budget_minor INTEGER NOT NULL CHECK(production_budget_minor>0),
  planned_preproduction_at INTEGER NOT NULL,
  preproduction_days INTEGER NOT NULL CHECK(preproduction_days>0),
  shooting_days INTEGER NOT NULL CHECK(shooting_days>0),
  postproduction_days INTEGER NOT NULL CHECK(postproduction_days>0),
  greenlit_at INTEGER,
  completed_at INTEGER,
  cancelled_at INTEGER,
  suspended_task_id INTEGER REFERENCES production_task(id),
  suspended_reason TEXT,
  pending_cost_minor INTEGER NOT NULL DEFAULT 0 CHECK(pending_cost_minor>=0),
  pending_delay_days INTEGER NOT NULL DEFAULT 0 CHECK(pending_delay_days>=0),
  revisions_requested INTEGER NOT NULL DEFAULT 0 CHECK(revisions_requested BETWEEN 0 AND 3),
  draft_due INTEGER NOT NULL DEFAULT 0 CHECK(draft_due IN(0,1)),
  incidents INTEGER NOT NULL DEFAULT 0 CHECK(incidents>=0),
  contingency_minor INTEGER NOT NULL DEFAULT 0 CHECK(contingency_minor>=0),
  announced_at INTEGER,
  trailer_at INTEGER,
  CHECK((suspended_task_id IS NULL) = (suspended_reason IS NULL))
);
INSERT INTO project_plan_v3(project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,preproduction_days,shooting_days,
    postproduction_days,greenlit_at,completed_at,cancelled_at,suspended_task_id,suspended_reason,pending_cost_minor,pending_delay_days,revisions_requested,draft_due,
    incidents,contingency_minor,announced_at,trailer_at)
  SELECT project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,preproduction_days,shooting_days,
    postproduction_days,greenlit_at,completed_at,cancelled_at,suspended_task_id,suspended_reason,pending_cost_minor,pending_delay_days,revisions_requested,draft_due,
    incidents,contingency_minor,announced_at,trailer_at FROM project_plan;
DROP TABLE project_plan;
ALTER TABLE project_plan_v3 RENAME TO project_plan;

-- ------------------------------------------------------------ franchises

CREATE TABLE franchise(
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  theme TEXT NOT NULL DEFAULT '',
  owner_id INTEGER NOT NULL REFERENCES company(id),
  origin TEXT NOT NULL CHECK(origin IN('generated_history','career')),
  created_at INTEGER NOT NULL,
  standing INTEGER CHECK(standing BETWEEN 0 AND 10000), -- public: what audiences made of its films; NULL before the first verdict
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);
CREATE UNIQUE INDEX franchise_name ON franchise(name COLLATE NOCASE);
CREATE INDEX franchise_by_owner ON franchise(owner_id,id);
CREATE TRIGGER franchise_no_delete BEFORE DELETE ON franchise
BEGIN SELECT RAISE(ABORT,'franchises are permanent records'); END;

CREATE TABLE franchise_phase(
  id INTEGER PRIMARY KEY,
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  ordinal INTEGER NOT NULL CHECK(ordinal>=1),
  name TEXT NOT NULL,
  UNIQUE(franchise_id,ordinal)
);

-- One film of a franchise. Without a project it is only a plan.
CREATE TABLE franchise_film(
  id INTEGER PRIMARY KEY,
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  phase_id INTEGER REFERENCES franchise_phase(id),
  relation TEXT NOT NULL CHECK(relation IN('original','sequel','prequel','spin_off','crossover','reboot')),
  follows_id INTEGER REFERENCES franchise_film(id), -- the film it grows out of
  partner_id INTEGER REFERENCES franchise(id),      -- the other franchise of a crossover
  continuity INTEGER NOT NULL CHECK(continuity>=1), -- a reboot starts a new telling of the story
  story_order INTEGER NOT NULL CHECK(story_order>=1), -- place in the story of its continuity, whatever the release order
  title TEXT NOT NULL,                              -- while planned; afterwards the project and the film carry the title
  genre_code TEXT NOT NULL REFERENCES genre(code),
  created_at INTEGER NOT NULL,
  announced_at INTEGER,                             -- told to the public, apart from the studio's own plans
  dropped_at INTEGER,
  project_id INTEGER UNIQUE REFERENCES project(id),
  cast_counted_at INTEGER,                          -- when audiences reacted to who plays whom
  buzz INTEGER NOT NULL DEFAULT 0 CHECK(buzz BETWEEN 0 AND 10000), -- from a scene after an earlier film's credits
  CHECK((relation='original') = (follows_id IS NULL)),
  CHECK((relation='crossover') = (partner_id IS NOT NULL)),
  CHECK(partner_id IS NULL OR partner_id<>franchise_id),
  CHECK(dropped_at IS NULL OR project_id IS NULL)
);
CREATE INDEX franchise_film_by_franchise ON franchise_film(franchise_id,continuity,story_order);
CREATE INDEX franchise_film_by_partner ON franchise_film(partner_id) WHERE partner_id IS NOT NULL;
CREATE TRIGGER franchise_film_made_is_fixed BEFORE UPDATE ON franchise_film
WHEN OLD.project_id IS NOT NULL AND EXISTS(SELECT 1 FROM movie WHERE project_id=OLD.project_id) AND (
  NEW.franchise_id<>OLD.franchise_id OR NEW.relation<>OLD.relation OR NEW.follows_id IS NOT OLD.follows_id OR NEW.partner_id IS NOT OLD.partner_id OR
  NEW.continuity<>OLD.continuity OR NEW.project_id IS NOT OLD.project_id OR NEW.dropped_at IS NOT OLD.dropped_at)
BEGIN SELECT RAISE(ABORT,'a finished film keeps its place in the franchise'); END;
CREATE TRIGGER franchise_film_no_delete BEFORE DELETE ON franchise_film
BEGIN SELECT RAISE(ABORT,'drop a planned film; do not delete it'); END;
CREATE TRIGGER franchise_film_phase_matches_insert BEFORE INSERT ON franchise_film
WHEN NEW.phase_id IS NOT NULL AND (SELECT franchise_id FROM franchise_phase WHERE id=NEW.phase_id) IS NOT NEW.franchise_id
BEGIN SELECT RAISE(ABORT,'the phase belongs to another franchise'); END;
CREATE TRIGGER franchise_film_phase_matches_update BEFORE UPDATE OF phase_id ON franchise_film
WHEN NEW.phase_id IS NOT NULL AND (SELECT franchise_id FROM franchise_phase WHERE id=NEW.phase_id) IS NOT NEW.franchise_id
BEGIN SELECT RAISE(ABORT,'the phase belongs to another franchise'); END;

-- How the public's opinion of a franchise moved, and why.
CREATE TABLE franchise_standing(
  id INTEGER PRIMARY KEY,
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  film_id INTEGER NOT NULL REFERENCES franchise_film(id),
  reason TEXT NOT NULL CHECK(reason IN('film','dropped_plan')),
  at_minute INTEGER NOT NULL,
  before_standing INTEGER CHECK(before_standing BETWEEN 0 AND 10000),
  after_standing INTEGER NOT NULL CHECK(after_standing BETWEEN 0 AND 10000),
  UNIQUE(franchise_id,film_id,reason)
);
CREATE INDEX franchise_standing_by_time ON franchise_standing(franchise_id,at_minute);
CREATE TRIGGER franchise_standing_immutable BEFORE UPDATE ON franchise_standing
BEGIN SELECT RAISE(ABORT,'franchise standing records are immutable'); END;
CREATE TRIGGER franchise_standing_no_delete BEFORE DELETE ON franchise_standing
BEGIN SELECT RAISE(ABORT,'franchise standing records are immutable'); END;

-- ------------------------------------------------------------ characters

CREATE TABLE story_character(
  id INTEGER PRIMARY KEY,
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  name TEXT NOT NULL,
  created_at INTEGER NOT NULL
);
CREATE UNIQUE INDEX story_character_name ON story_character(franchise_id,name COLLATE NOCASE);

-- Which character a part of a project is. Free to change until the greenlight.
CREATE TABLE project_character(
  project_role_id INTEGER PRIMARY KEY REFERENCES project_role(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  character_id INTEGER NOT NULL REFERENCES story_character(id),
  UNIQUE(project_id,character_id)
);
CREATE INDEX project_character_by_character ON project_character(character_id);

-- Who played whom in a finished film. A later recast never touches it.
CREATE TABLE character_appearance(
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  character_id INTEGER NOT NULL REFERENCES story_character(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  role_kind TEXT NOT NULL CHECK(role_kind IN('lead_actor','supporting_actor','cameo')),
  billing_order INTEGER NOT NULL CHECK(billing_order>=1),
  PRIMARY KEY(movie_id,character_id)
) WITHOUT ROWID;
CREATE INDEX character_appearance_by_character ON character_appearance(character_id,movie_id);
CREATE INDEX character_appearance_by_person ON character_appearance(person_id,movie_id);
CREATE TRIGGER character_appearance_immutable BEFORE UPDATE ON character_appearance
BEGIN SELECT RAISE(ABORT,'who played a character in a finished film is permanent'); END;
CREATE TRIGGER character_appearance_no_delete BEFORE DELETE ON character_appearance
BEGIN SELECT RAISE(ABORT,'who played a character in a finished film is permanent'); END;

-- A scene after the credits points at a film that is still planned.
CREATE TABLE franchise_teaser(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  film_id INTEGER NOT NULL REFERENCES franchise_film(id),
  character_id INTEGER REFERENCES story_character(id), -- a cameo, by the last person who played the character
  person_id INTEGER REFERENCES person(id),
  cost_minor INTEGER NOT NULL CHECK(cost_minor>0),
  added_at INTEGER NOT NULL,
  CHECK((character_id IS NULL) = (person_id IS NULL))
);
CREATE INDEX franchise_teaser_by_film ON franchise_teaser(film_id);
CREATE TRIGGER franchise_teaser_fixed BEFORE UPDATE ON franchise_teaser
BEGIN SELECT RAISE(ABORT,'the scene after the credits is shot'); END;

-- ------------------------------------------------------------ crossovers with other studios

CREATE TABLE crossover_talk(
  id INTEGER PRIMARY KEY,
  franchise_id INTEGER NOT NULL REFERENCES franchise(id), -- whose characters are wanted
  film_id INTEGER NOT NULL REFERENCES franchise_film(id), -- the planned crossover
  owner_id INTEGER NOT NULL REFERENCES company(id),
  asker_id INTEGER NOT NULL REFERENCES company(id),
  opened_at INTEGER NOT NULL,
  mood_bp INTEGER NOT NULL CHECK(mood_bp BETWEEN 5000 AND 15000), -- private: how keen the other studio is
  status TEXT NOT NULL CHECK(status IN('open','signed','declined','withdrawn','expired')),
  awaiting TEXT CHECK(awaiting IN('owner','asker')),
  closed_at INTEGER,
  reason TEXT NOT NULL DEFAULT '',
  CHECK(owner_id<>asker_id),
  CHECK((status='open') = (closed_at IS NULL)),
  CHECK((status='open') = (awaiting IS NOT NULL))
);
CREATE UNIQUE INDEX crossover_talk_one_open ON crossover_talk(film_id) WHERE status='open';
CREATE INDEX crossover_talk_by_owner ON crossover_talk(owner_id,opened_at);
CREATE INDEX crossover_talk_by_asker ON crossover_talk(asker_id,opened_at);

CREATE TABLE crossover_offer(
  id INTEGER PRIMARY KEY,
  talk_id INTEGER NOT NULL REFERENCES crossover_talk(id),
  revision INTEGER NOT NULL CHECK(revision>=1),
  from_side TEXT NOT NULL CHECK(from_side IN('owner','asker')),
  is_final INTEGER NOT NULL DEFAULT 0 CHECK(is_final IN(0,1)),
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),         -- in the owner's currency
  currency_code TEXT NOT NULL REFERENCES currency(code),
  created_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL CHECK(expires_at>=created_at),
  UNIQUE(talk_id,revision)
);
CREATE TRIGGER crossover_offer_immutable BEFORE UPDATE ON crossover_offer
BEGIN SELECT RAISE(ABORT,'crossover offers are immutable; send a new revision'); END;
CREATE TRIGGER crossover_offer_no_delete BEFORE DELETE ON crossover_offer
BEGIN SELECT RAISE(ABORT,'crossover offers are immutable; send a new revision'); END;

-- Permission to use the characters in one film. The owner keeps the franchise.
CREATE TABLE crossover_permit(
  id INTEGER PRIMARY KEY,
  talk_id INTEGER NOT NULL UNIQUE REFERENCES crossover_talk(id),
  franchise_id INTEGER NOT NULL REFERENCES franchise(id),
  film_id INTEGER NOT NULL REFERENCES franchise_film(id),
  owner_id INTEGER NOT NULL REFERENCES company(id),
  holder_id INTEGER NOT NULL REFERENCES company(id),
  signed_at INTEGER NOT NULL,
  ends_at INTEGER NOT NULL,                              -- last day to greenlight the film
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  holder_fee_minor INTEGER NOT NULL CHECK(holder_fee_minor>0), -- the same fee, converted once at signing
  holder_currency TEXT NOT NULL REFERENCES currency(code),
  state TEXT NOT NULL CHECK(state IN('active','used','ended')),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(signed_at<ends_at),
  CHECK(owner_id<>holder_id)
);
CREATE UNIQUE INDEX crossover_permit_one_active ON crossover_permit(film_id) WHERE state='active';
CREATE INDEX crossover_permit_by_franchise ON crossover_permit(franchise_id,state);
CREATE TRIGGER crossover_permit_fixed BEFORE UPDATE ON crossover_permit
WHEN NEW.talk_id<>OLD.talk_id OR NEW.franchise_id<>OLD.franchise_id OR NEW.film_id<>OLD.film_id OR NEW.owner_id<>OLD.owner_id OR NEW.holder_id<>OLD.holder_id OR
  NEW.signed_at<>OLD.signed_at OR NEW.ends_at<>OLD.ends_at OR NEW.fee_minor<>OLD.fee_minor OR NEW.currency_code<>OLD.currency_code OR
  NEW.holder_fee_minor<>OLD.holder_fee_minor OR NEW.holder_currency<>OLD.holder_currency OR (NEW.state<>OLD.state AND OLD.state<>'active')
BEGIN SELECT RAISE(ABORT,'signed crossover permissions are immutable'); END;
CREATE TRIGGER crossover_permit_no_delete BEFORE DELETE ON crossover_permit
BEGIN SELECT RAISE(ABORT,'signed crossover permissions are immutable'); END;
