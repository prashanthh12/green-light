-- The Greenlight career database, migration 021: the economy of a studio
-- (T7.2, ADR 0027). Offices and staff cost money every month, a bank lends,
-- and the owners of a studio may take profit out of it. The amounts themselves
-- are entries in the books as everything else; these tables only keep what a
-- studio still owes. Nothing is charged by this migration itself.

-- What the money of a studio has come to: bills it could not pay yet, and owners who have had enough of it.
CREATE TABLE studio_finance(
  company_id INTEGER PRIMARY KEY REFERENCES company(id),
  unpaid_minor INTEGER NOT NULL DEFAULT 0 CHECK(unpaid_minor>=0), -- offices and staff of past months, in the studio's own currency
  unpaid_since INTEGER,
  closing_since INTEGER,                                          -- it begins nothing new and closes once its last film is done
  CHECK((unpaid_minor>0)=(unpaid_since IS NOT NULL))
);

-- A loan of the studio's bank. In the first year only interest is paid, then equal monthly parts.
CREATE TABLE loan(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  amount_minor INTEGER NOT NULL CHECK(amount_minor>0),
  balance_minor INTEGER NOT NULL CHECK(balance_minor>=0),         -- still owed, with interest that could not be paid
  rate_bp INTEGER NOT NULL CHECK(rate_bp BETWEEN 1 AND 20000),    -- a year, fixed when it was taken
  taken_at INTEGER NOT NULL,
  first_part_at INTEGER NOT NULL,
  ends_at INTEGER NOT NULL,                                       -- the day of the last part
  parts INTEGER NOT NULL CHECK(parts BETWEEN 1 AND 120),
  interest_until INTEGER NOT NULL,                                -- interest is charged up to this minute
  interest_minor INTEGER NOT NULL DEFAULT 0 CHECK(interest_minor>=0), -- charged so far
  overdue_minor INTEGER NOT NULL DEFAULT 0 CHECK(overdue_minor BETWEEN 0 AND balance_minor),
  overdue_since INTEGER,
  payments INTEGER NOT NULL DEFAULT 0 CHECK(payments>=0),
  status TEXT NOT NULL CHECK(status IN('open','repaid','written_off')),
  closed_at INTEGER,
  written_off_minor INTEGER NOT NULL DEFAULT 0 CHECK(written_off_minor>=0),
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK((status='open')=(closed_at IS NULL)),
  CHECK(status='open' OR balance_minor=0),
  CHECK((status='written_off')=(written_off_minor>0)),
  CHECK((overdue_minor>0)=(overdue_since IS NOT NULL)),
  CHECK(taken_at<first_part_at AND first_part_at<=ends_at)
);
CREATE INDEX loan_open ON loan(company_id) WHERE status='open';
CREATE INDEX loan_by_company ON loan(company_id,taken_at);
CREATE TRIGGER loan_final BEFORE UPDATE ON loan WHEN OLD.status<>'open'
  OR NEW.company_id<>OLD.company_id OR NEW.currency_code<>OLD.currency_code OR NEW.amount_minor<>OLD.amount_minor OR NEW.rate_bp<>OLD.rate_bp
  OR NEW.taken_at<>OLD.taken_at OR NEW.first_part_at<>OLD.first_part_at OR NEW.ends_at<>OLD.ends_at OR NEW.parts<>OLD.parts
BEGIN SELECT RAISE(ABORT,'the terms of a loan never change'); END;
CREATE TRIGGER loan_kept BEFORE DELETE ON loan
BEGIN SELECT RAISE(ABORT,'loans stay on record'); END;

-- Profit the owners took out of a studio.
CREATE TABLE owner_payment(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  amount_minor INTEGER NOT NULL CHECK(amount_minor>0),
  at_minute INTEGER NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);
CREATE INDEX owner_payment_by_company ON owner_payment(company_id,at_minute);
CREATE TRIGGER owner_payment_final BEFORE UPDATE ON owner_payment
BEGIN SELECT RAISE(ABORT,'what the owners took is final'); END;
CREATE TRIGGER owner_payment_kept BEFORE DELETE ON owner_payment
BEGIN SELECT RAISE(ABORT,'what the owners took is final'); END;

-- Questions that read every pitch, offer or award of a long career.
CREATE INDEX pitch_by_previous ON project_pitch(previous_pitch_id) WHERE previous_pitch_id IS NOT NULL;
CREATE INDEX offer_by_role ON talent_offer(project_role_id,status);
CREATE INDEX award_result_by_day ON award_result(finalized_at);
