-- The Greenlight career database, migration 004: T3 studio operations.
-- Development (plans, roles, pitches, scripts, auditions), talent contracts and
-- exclusive reservations, payment obligations and cash commitments, production
-- tasks and incidents, completed movie versions with hidden quality components,
-- and basic marketing history. All amounts are integer minor units of the
-- company's operating currency; all times are simulation minutes.
-- Rules are provisional (ADR 0006); weights live in rule_version, not here.

-- NPC studio personality used by the decision engine (player has none).
CREATE TABLE studio_profile(
  company_id INTEGER PRIMARY KEY REFERENCES company(id),
  risk_appetite INTEGER NOT NULL CHECK(risk_appetite BETWEEN 0 AND 10000),
  quality_focus INTEGER NOT NULL CHECK(quality_focus BETWEEN 0 AND 10000),
  genre_primary TEXT NOT NULL REFERENCES genre(code),
  genre_secondary TEXT NOT NULL REFERENCES genre(code),
  slate_target INTEGER NOT NULL CHECK(slate_target BETWEEN 1 AND 6),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);

-- Development/production plan for projects started during play (1:1 with project).
CREATE TABLE project_plan(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  origin_kind TEXT NOT NULL CHECK(origin_kind IN('studio_concept','director_pitch')),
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

CREATE TABLE project_role(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  role_kind TEXT NOT NULL CHECK(role_kind IN('director','writer','lead_actor','supporting_actor')),
  billing_order INTEGER NOT NULL CHECK(billing_order>=1),
  required INTEGER NOT NULL CHECK(required IN(0,1)),
  UNIQUE(project_id,role_kind,billing_order)
);

-- Pitches: a director (optionally with a writer) proposes a project to a studio.
CREATE TABLE project_pitch(
  id INTEGER PRIMARY KEY,
  director_person_id INTEGER NOT NULL REFERENCES person(id),
  writer_person_id INTEGER REFERENCES person(id),
  title TEXT NOT NULL,
  genre_code TEXT NOT NULL REFERENCES genre(code),
  logline TEXT NOT NULL,
  budget_tier TEXT NOT NULL CHECK(budget_tier IN('micro','low','mid','high','tentpole')),
  to_company_id INTEGER NOT NULL REFERENCES company(id),
  attempt INTEGER NOT NULL CHECK(attempt BETWEEN 1 AND 3),
  status TEXT NOT NULL CHECK(status IN('pending','accepted','declined','expired')),
  proposed_at INTEGER NOT NULL,
  responded_at INTEGER,
  project_id INTEGER REFERENCES project(id),
  previous_pitch_id INTEGER REFERENCES project_pitch(id),
  chain_closed INTEGER NOT NULL DEFAULT 0 CHECK(chain_closed IN(0,1))
);
CREATE INDEX pitch_company ON project_pitch(to_company_id,status,id);

-- Talent offers are immutable once answered; a new attempt is a new row.
CREATE TABLE talent_offer(
  id INTEGER PRIMARY KEY,
  project_role_id INTEGER NOT NULL REFERENCES project_role(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  window_start INTEGER NOT NULL,
  window_end INTEGER NOT NULL CHECK(window_end>window_start),
  status TEXT NOT NULL CHECK(status IN('pending','accepted','declined','withdrawn')),
  created_at INTEGER NOT NULL,
  responded_at INTEGER,
  response_reason TEXT
);
CREATE INDEX offer_person ON talent_offer(person_id,status);
CREATE INDEX offer_company ON talent_offer(company_id,status,id);
CREATE UNIQUE INDEX offer_one_pending_per_role ON talent_offer(project_role_id) WHERE status='pending';

CREATE TABLE talent_contract(
  id INTEGER PRIMARY KEY,
  offer_id INTEGER NOT NULL UNIQUE REFERENCES talent_offer(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  project_role_id INTEGER NOT NULL REFERENCES project_role(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  signed_at INTEGER NOT NULL,
  status TEXT NOT NULL CHECK(status IN('active','completed','terminated')),
  ended_at INTEGER,
  terms_version TEXT NOT NULL,
  CHECK((status='active') = (ended_at IS NULL))
);
CREATE UNIQUE INDEX contract_one_per_role ON talent_contract(project_role_id) WHERE status<>'terminated';
CREATE INDEX contract_person ON talent_contract(person_id,status);
CREATE INDEX contract_project ON talent_contract(project_id,status);

-- Exclusive time blocks; the engine rejects overlapping exclusive blocks per person.
CREATE TABLE resource_reservation(
  id INTEGER PRIMARY KEY,
  person_id INTEGER NOT NULL REFERENCES person(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  contract_id INTEGER NOT NULL UNIQUE REFERENCES talent_contract(id),
  starts_at INTEGER NOT NULL,
  ends_at INTEGER NOT NULL CHECK(ends_at>starts_at),
  exclusive INTEGER NOT NULL CHECK(exclusive IN(0,1)),
  state TEXT NOT NULL CHECK(state IN('active','released'))
);
CREATE INDEX reservation_person ON resource_reservation(person_id,state,starts_at);

-- Contract fee instalments; a paid obligation references its journal entry.
CREATE TABLE payment_obligation(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  project_id INTEGER NOT NULL REFERENCES project(id),
  contract_id INTEGER NOT NULL REFERENCES talent_contract(id),
  milestone TEXT NOT NULL CHECK(milestone IN('signing','shooting_start','completion')),
  amount_minor INTEGER NOT NULL CHECK(amount_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  status TEXT NOT NULL CHECK(status IN('due','paid','cancelled')),
  settled_at INTEGER,
  journal_entry_id INTEGER REFERENCES journal_entry(id),
  UNIQUE(contract_id,milestone),
  CHECK((status='paid') = (journal_entry_id IS NOT NULL))
);
CREATE INDEX obligation_project ON payment_obligation(project_id,status);

-- Reserved cash (not an expense). Available cash = cash - open remaining.
CREATE TABLE commitment(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  project_id INTEGER REFERENCES project(id),
  source_key TEXT NOT NULL UNIQUE,
  currency_code TEXT NOT NULL REFERENCES currency(code),
  amount_minor INTEGER NOT NULL CHECK(amount_minor>=0),
  remaining_minor INTEGER NOT NULL CHECK(remaining_minor>=0 AND remaining_minor<=amount_minor),
  status TEXT NOT NULL CHECK(status IN('open','settled','released')),
  created_at INTEGER NOT NULL,
  closed_at INTEGER,
  CHECK((status='open') = (closed_at IS NULL)),
  CHECK(status='open' OR remaining_minor=0)
);
CREATE INDEX commitment_open ON commitment(company_id,currency_code,status);

-- Script drafts. Hidden quality never leaves public read models; the owner sees the band.
CREATE TABLE script_revision(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  revision_no INTEGER NOT NULL CHECK(revision_no>=1),
  writer_person_id INTEGER NOT NULL REFERENCES person(id),
  delivered_at INTEGER NOT NULL,
  hidden_quality INTEGER NOT NULL CHECK(hidden_quality BETWEEN 0 AND 10000),
  estimate_low INTEGER NOT NULL CHECK(estimate_low BETWEEN 0 AND 10000),
  estimate_high INTEGER NOT NULL CHECK(estimate_high BETWEEN estimate_low AND 10000),
  UNIQUE(project_id,revision_no)
);

CREATE TABLE audition(
  id INTEGER PRIMARY KEY,
  project_role_id INTEGER NOT NULL REFERENCES project_role(id),
  person_id INTEGER NOT NULL REFERENCES person(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  held_at INTEGER NOT NULL,
  estimate_low INTEGER NOT NULL CHECK(estimate_low BETWEEN 0 AND 10000),
  estimate_high INTEGER NOT NULL CHECK(estimate_high BETWEEN estimate_low AND 10000),
  cost_minor INTEGER NOT NULL CHECK(cost_minor>=0),
  journal_entry_id INTEGER NOT NULL REFERENCES journal_entry(id)
);
CREATE INDEX audition_role ON audition(project_role_id,person_id);

CREATE TABLE production_task(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  kind TEXT NOT NULL CHECK(kind IN('preproduction','shooting','postproduction')),
  state TEXT NOT NULL CHECK(state IN('planned','active','done','cancelled')),
  planned_start INTEGER NOT NULL,
  planned_end INTEGER NOT NULL CHECK(planned_end>planned_start),
  actual_start INTEGER,
  actual_end INTEGER,
  budget_minor INTEGER NOT NULL CHECK(budget_minor>=0),
  spent_minor INTEGER NOT NULL DEFAULT 0 CHECK(spent_minor>=0),
  delay_days INTEGER NOT NULL DEFAULT 0 CHECK(delay_days>=0),
  UNIQUE(project_id,kind)
);

CREATE TABLE task_dependency(
  task_id INTEGER NOT NULL REFERENCES production_task(id),
  prerequisite_id INTEGER NOT NULL REFERENCES production_task(id),
  PRIMARY KEY(task_id,prerequisite_id),
  CHECK(task_id<>prerequisite_id)
) WITHOUT ROWID;

CREATE TABLE production_incident(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  task_id INTEGER NOT NULL REFERENCES production_task(id),
  occurred_at INTEGER NOT NULL,
  kind TEXT NOT NULL CHECK(kind IN('delay','overtime')),
  delay_days INTEGER NOT NULL CHECK(delay_days>=0),
  cost_minor INTEGER NOT NULL CHECK(cost_minor>=0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  description TEXT NOT NULL
);
CREATE INDEX incident_project ON production_incident(project_id,id);

CREATE TABLE movie_version(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  language_code TEXT NOT NULL REFERENCES language(code),
  runtime_minutes INTEGER NOT NULL CHECK(runtime_minutes>0),
  format TEXT NOT NULL CHECK(format IN('2d')),
  state TEXT NOT NULL CHECK(state IN('approved')),
  approved_at INTEGER NOT NULL,
  UNIQUE(movie_id,language_code,format)
);

-- Component scores of a (hidden) quality assessment, with the weights used.
CREATE TABLE quality_component(
  assessment_id INTEGER NOT NULL REFERENCES quality_assessment(id),
  component TEXT NOT NULL,
  score INTEGER NOT NULL CHECK(score BETWEEN 0 AND 10000),
  weight_pct INTEGER NOT NULL CHECK(weight_pct BETWEEN 0 AND 100),
  PRIMARY KEY(assessment_id,component)
) WITHOUT ROWID;

-- The owner's private internal-screening estimate (a band, not the hidden score).
CREATE TABLE screening_report(
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  reported_at INTEGER NOT NULL,
  estimate_low INTEGER NOT NULL CHECK(estimate_low BETWEEN 0 AND 10000),
  estimate_high INTEGER NOT NULL CHECK(estimate_high BETWEEN estimate_low AND 10000),
  PRIMARY KEY(movie_id,company_id)
) WITHOUT ROWID;

CREATE TABLE campaign(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  kind TEXT NOT NULL CHECK(kind IN('announcement','trailer','campaign')),
  budget_minor INTEGER NOT NULL CHECK(budget_minor>=0),
  spent_minor INTEGER NOT NULL DEFAULT 0 CHECK(spent_minor>=0 AND spent_minor<=budget_minor),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  weeks INTEGER NOT NULL CHECK(weeks BETWEEN 0 AND 12),
  weeks_run INTEGER NOT NULL DEFAULT 0 CHECK(weeks_run BETWEEN 0 AND weeks),
  started_at INTEGER NOT NULL,
  ends_at INTEGER NOT NULL CHECK(ends_at>=started_at),
  status TEXT NOT NULL CHECK(status IN('active','completed','cancelled'))
);
CREATE INDEX campaign_project ON campaign(project_id,id);

-- Awareness and anticipation are distinct metrics; each change is a new row (history).
CREATE TABLE audience_snapshot(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign'))
);
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);
