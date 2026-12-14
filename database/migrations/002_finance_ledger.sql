-- The Greenlight career database, migration 002: double-entry ledger.
-- One journal entry belongs to one company and one currency; lines must balance
-- before posting; posted entries and lines are immutable (reversals are new entries).

CREATE TABLE account(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  code TEXT NOT NULL,
  name TEXT NOT NULL,
  kind TEXT NOT NULL CHECK(kind IN('asset','liability','equity','revenue','expense')),
  UNIQUE(company_id,currency_code,code),
  UNIQUE(id,company_id,currency_code)
);

CREATE TABLE journal_entry(
  id INTEGER PRIMARY KEY,
  company_id INTEGER NOT NULL REFERENCES company(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  source_key TEXT NOT NULL UNIQUE,
  business_group TEXT NOT NULL,
  memo TEXT NOT NULL,
  at_minute INTEGER NOT NULL,
  reversal_of INTEGER REFERENCES journal_entry(id),
  state TEXT NOT NULL DEFAULT 'draft' CHECK(state IN('draft','posted')),
  UNIQUE(id,company_id,currency_code)
);
CREATE INDEX journal_company_time ON journal_entry(company_id,at_minute,id);

CREATE TABLE journal_line(
  entry_id INTEGER NOT NULL,
  line_no INTEGER NOT NULL CHECK(line_no>=1),
  account_id INTEGER NOT NULL,
  company_id INTEGER NOT NULL,
  currency_code TEXT NOT NULL,
  debit_minor INTEGER NOT NULL CHECK(debit_minor>=0),
  credit_minor INTEGER NOT NULL CHECK(credit_minor>=0),
  CHECK((debit_minor>0 AND credit_minor=0) OR (credit_minor>0 AND debit_minor=0)),
  PRIMARY KEY(entry_id,line_no),
  FOREIGN KEY(entry_id,company_id,currency_code) REFERENCES journal_entry(id,company_id,currency_code),
  FOREIGN KEY(account_id,company_id,currency_code) REFERENCES account(id,company_id,currency_code)
) WITHOUT ROWID;
CREATE INDEX journal_account ON journal_line(account_id,entry_id);

CREATE TRIGGER journal_insert_draft BEFORE INSERT ON journal_entry WHEN NEW.state<>'draft'
BEGIN SELECT RAISE(ABORT,'insert draft first'); END;

CREATE TRIGGER journal_balance BEFORE UPDATE OF state ON journal_entry
WHEN NEW.state='posted' AND OLD.state='draft' AND (
  (SELECT count(*) FROM journal_line WHERE entry_id=OLD.id)<2 OR
  (SELECT COALESCE(sum(debit_minor),0) FROM journal_line WHERE entry_id=OLD.id)<>
  (SELECT COALESCE(sum(credit_minor),0) FROM journal_line WHERE entry_id=OLD.id))
BEGIN SELECT RAISE(ABORT,'unbalanced journal'); END;

CREATE TRIGGER journal_immutable_update BEFORE UPDATE ON journal_entry WHEN OLD.state='posted'
BEGIN SELECT RAISE(ABORT,'posted journal immutable'); END;

CREATE TRIGGER journal_immutable_delete BEFORE DELETE ON journal_entry WHEN OLD.state='posted'
BEGIN SELECT RAISE(ABORT,'posted journal immutable'); END;

CREATE TRIGGER line_immutable_insert BEFORE INSERT ON journal_line
WHEN (SELECT state FROM journal_entry WHERE id=NEW.entry_id)='posted'
BEGIN SELECT RAISE(ABORT,'posted lines immutable'); END;

CREATE TRIGGER line_immutable_update BEFORE UPDATE ON journal_line
WHEN EXISTS(SELECT 1 FROM journal_entry WHERE id IN(OLD.entry_id,NEW.entry_id) AND state='posted')
BEGIN SELECT RAISE(ABORT,'posted lines immutable'); END;

CREATE TRIGGER line_immutable_delete BEFORE DELETE ON journal_line
WHEN (SELECT state FROM journal_entry WHERE id=OLD.entry_id)='posted'
BEGIN SELECT RAISE(ABORT,'posted lines immutable'); END;
