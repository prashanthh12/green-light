-- T7.13 (ADR 0038): a film can be dubbed before it opens, so that countries with another language hear it in their own from the first day.

-- Ordered while the film is edited or later, as long as it is in cinemas. The finished work is a movie_version like any other.
CREATE TABLE project_dub(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  company_id INTEGER NOT NULL REFERENCES company(id),
  language_code TEXT NOT NULL REFERENCES language(code),
  cost_minor INTEGER NOT NULL CHECK(cost_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  ordered_at INTEGER NOT NULL,
  due_at INTEGER NOT NULL CHECK(due_at>ordered_at),
  state TEXT NOT NULL CHECK(state IN('active','done','cancelled')), -- cancelled together with the film
  closed_at INTEGER,
  output_version_id INTEGER UNIQUE REFERENCES movie_version(id),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((state='active')=(closed_at IS NULL)),
  CHECK((state='done')=(output_version_id IS NOT NULL)),
  UNIQUE(project_id,language_code)
);
CREATE INDEX project_dub_by_company ON project_dub(company_id,state,due_at);
CREATE TRIGGER project_dub_final BEFORE UPDATE ON project_dub WHEN OLD.state<>'active'
BEGIN SELECT RAISE(ABORT,'a finished dub never changes'); END;
CREATE TRIGGER project_dub_no_delete BEFORE DELETE ON project_dub
BEGIN SELECT RAISE(ABORT,'dubs are a permanent record'); END;

-- How a country gets to see a film: in its own language as it was made, with subtitles, or dubbed. NULL for releases that were planned before this was written down.
ALTER TABLE release_market ADD COLUMN shown_in TEXT CHECK(shown_in IS NULL OR shown_in IN('original','subtitles','dub'));
