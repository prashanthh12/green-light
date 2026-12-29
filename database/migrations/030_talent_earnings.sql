-- T7.16 (ADR 0040): what people earned in their career, and what an audition showed.

-- In the money of the player's country. Fees and shares count at the rate of the day they are paid.
CREATE TABLE person_earning(
  person_id INTEGER PRIMARY KEY REFERENCES person(id),
  before_minor INTEGER NOT NULL DEFAULT 0 CHECK(before_minor>=0), -- an estimate, for films from before the career
  earned_minor INTEGER NOT NULL DEFAULT 0 CHECK(earned_minor>=0), -- paid to them since
  currency_code TEXT NOT NULL REFERENCES currency(code),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);

-- What the studio saw in each part of an audition, 0..10000. NULL for auditions that were held before this was written down.
ALTER TABLE audition ADD COLUMN saw_acting INTEGER CHECK(saw_acting IS NULL OR saw_acting BETWEEN 0 AND 10000);
ALTER TABLE audition ADD COLUMN saw_presence INTEGER CHECK(saw_presence IS NULL OR saw_presence BETWEEN 0 AND 10000);
ALTER TABLE audition ADD COLUMN saw_kind INTEGER CHECK(saw_kind IS NULL OR saw_kind BETWEEN 0 AND 10000);
