-- The Greenlight career database, migration 015: a realistic economy (ADR 0019).
-- How large amounts of money are is fixed when a career starts. Careers made
-- before this step have no row and keep the amounts they were played with.

CREATE TABLE economy(
  id INTEGER PRIMARY KEY CHECK(id=1),
  money_scale INTEGER NOT NULL CHECK(money_scale BETWEEN 1 AND 1000)
);

-- A sixth budget class, 'mega'. SQLite cannot widen a check in place, so the
-- plan table is written again with every row unchanged.

CREATE TABLE project_plan_v4(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  origin_kind TEXT NOT NULL CHECK(origin_kind IN('studio_concept','director_pitch','remake','franchise')),
  logline TEXT NOT NULL,
  budget_tier TEXT NOT NULL CHECK(budget_tier IN('micro','low','mid','high','tentpole','mega')),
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
INSERT INTO project_plan_v4(project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,preproduction_days,shooting_days,
    postproduction_days,greenlit_at,completed_at,cancelled_at,suspended_task_id,suspended_reason,pending_cost_minor,pending_delay_days,revisions_requested,draft_due,
    incidents,contingency_minor,announced_at,trailer_at)
  SELECT project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,preproduction_days,shooting_days,
    postproduction_days,greenlit_at,completed_at,cancelled_at,suspended_task_id,suspended_reason,pending_cost_minor,pending_delay_days,revisions_requested,draft_due,
    incidents,contingency_minor,announced_at,trailer_at FROM project_plan;
DROP TABLE project_plan;
ALTER TABLE project_plan_v4 RENAME TO project_plan;
CREATE INDEX project_plan_greenlit ON project_plan(greenlit_at) WHERE greenlit_at IS NOT NULL;
CREATE INDEX project_plan_cancelled ON project_plan(cancelled_at) WHERE cancelled_at IS NOT NULL;
