-- The Greenlight career database, migration 023: how many people direct and
-- act in a film (ADR 0031). A studio adds parts while it plans a film and
-- drops those it does not need. A dropped part is kept, because offers and
-- auditions may belong to it, but it no longer counts.
ALTER TABLE project_role ADD COLUMN dropped_at INTEGER;
