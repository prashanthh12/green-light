-- The Greenlight career database, migration 020: the archive (T7.1, ADR 0026).
-- A film of a rival studio writes a row for every day, country and format it
-- plays, and every payment is an entry in the books. After some years nobody
-- asks for a single day any more, so the monthly review condenses it: days
-- become weeks, the payments of a year become one closing entry, and every
-- total stays exactly what it was. What belongs to the player is never touched,
-- and no page shows a rival film's single days once its run is over.
-- Nothing is condensed by this migration itself.

CREATE TABLE archive_rule(
  id INTEGER PRIMARY KEY CHECK(id=1),
  keep_years INTEGER NOT NULL CHECK(keep_years BETWEEN 0 AND 100), -- full calendar years rivals' details stay; 0: always
  detail_from INTEGER NOT NULL DEFAULT 0,                          -- only what ended before this minute may be condensed; it never goes back
  fame_until INTEGER NOT NULL DEFAULT 0                            -- before this minute one value a year is left of everybody's fame
);
INSERT INTO archive_rule(id,keep_years) VALUES(1,1);
CREATE TRIGGER archive_rule_forward BEFORE UPDATE ON archive_rule
WHEN NEW.detail_from<OLD.detail_from OR NEW.fame_until<OLD.fame_until OR NEW.fame_until>NEW.detail_from
BEGIN SELECT RAISE(ABORT,'the archive only moves forward'); END;
CREATE TRIGGER archive_rule_kept BEFORE DELETE ON archive_rule
BEGIN SELECT RAISE(ABORT,'the archive needs its rule'); END;

-- ------------------------------------------------------------ what was condensed

-- A run in cinemas whose days became weeks.
CREATE TABLE archived_run(
  run_id INTEGER PRIMARY KEY REFERENCES release_run(id),
  at_minute INTEGER NOT NULL
);
CREATE TRIGGER archived_run_allowed BEFORE INSERT ON archived_run
WHEN NOT EXISTS(SELECT 1 FROM release_run r,archive_rule a WHERE r.id=NEW.run_id AND r.status='completed' AND r.ended_at<a.detail_from)
  OR EXISTS(SELECT 1 FROM release_run r,career c WHERE r.id=NEW.run_id AND r.producer_id=c.player_company_id)
BEGIN SELECT RAISE(ABORT,'this run keeps its days'); END;
CREATE TRIGGER archived_run_final BEFORE UPDATE ON archived_run
BEGIN SELECT RAISE(ABORT,'what was condensed stays condensed'); END;
CREATE TRIGGER archived_run_kept BEFORE DELETE ON archived_run
BEGIN SELECT RAISE(ABORT,'what was condensed stays condensed'); END;

-- Until when the weekly figures of a streaming licence became one.
CREATE TABLE archived_licence(
  grant_id INTEGER PRIMARY KEY REFERENCES rights_grant(id),
  until_minute INTEGER NOT NULL
);
CREATE TRIGGER archived_licence_allowed BEFORE INSERT ON archived_licence
WHEN NEW.until_minute>(SELECT detail_from FROM archive_rule WHERE id=1)
  OR EXISTS(SELECT 1 FROM rights_grant g,career c WHERE g.id=NEW.grant_id AND c.player_company_id IN(g.grantor_id,g.grantee_id))
BEGIN SELECT RAISE(ABORT,'this licence keeps its weeks'); END;
CREATE TRIGGER archived_licence_forward BEFORE UPDATE ON archived_licence
WHEN NEW.until_minute<=OLD.until_minute OR NEW.until_minute>(SELECT detail_from FROM archive_rule WHERE id=1) OR NEW.grant_id<>OLD.grant_id
BEGIN SELECT RAISE(ABORT,'this licence keeps its weeks'); END;
CREATE TRIGGER archived_licence_kept BEFORE DELETE ON archived_licence
BEGIN SELECT RAISE(ABORT,'what was condensed stays condensed'); END;

-- Until when a company's books are closed: its entries before that became one entry a year.
CREATE TABLE closed_books(
  company_id INTEGER NOT NULL REFERENCES company(id),
  currency_code TEXT NOT NULL REFERENCES currency(code),
  until_minute INTEGER NOT NULL,
  PRIMARY KEY(company_id,currency_code)
) WITHOUT ROWID;
CREATE TRIGGER closed_books_allowed BEFORE INSERT ON closed_books
WHEN NEW.until_minute>(SELECT detail_from FROM archive_rule WHERE id=1) OR NEW.company_id=(SELECT player_company_id FROM career WHERE id=1)
BEGIN SELECT RAISE(ABORT,'these books stay open'); END;
CREATE TRIGGER closed_books_forward BEFORE UPDATE ON closed_books
WHEN NEW.until_minute<=OLD.until_minute OR NEW.until_minute>(SELECT detail_from FROM archive_rule WHERE id=1)
  OR NEW.company_id<>OLD.company_id OR NEW.currency_code<>OLD.currency_code
BEGIN SELECT RAISE(ABORT,'these books stay open'); END;
CREATE TRIGGER closed_books_kept BEFORE DELETE ON closed_books
BEGIN SELECT RAISE(ABORT,'closed books stay closed'); END;

-- ------------------------------------------------------------ the weeks of a run

-- One row for each week (Friday to Thursday), country and format of a condensed run: the exact sum of its show days.
CREATE TABLE release_week(
  run_id INTEGER NOT NULL REFERENCES archived_run(run_id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  week_start INTEGER NOT NULL,
  format TEXT NOT NULL REFERENCES screen_format(code),
  days INTEGER NOT NULL CHECK(days BETWEEN 1 AND 7),
  shows INTEGER NOT NULL CHECK(shows>=0),
  capacity INTEGER NOT NULL CHECK(capacity>=0),
  sold INTEGER NOT NULL CHECK(sold BETWEEN 0 AND capacity),
  cancelled INTEGER NOT NULL CHECK(cancelled>=0),
  gross_minor INTEGER NOT NULL CHECK(gross_minor>=0),
  refunded_minor INTEGER NOT NULL CHECK(refunded_minor>=0),
  sold_out_shows INTEGER NOT NULL CHECK(sold_out_shows BETWEEN 0 AND shows),
  admissions INTEGER NOT NULL CHECK(admissions BETWEEN 0 AND sold),
  tax_minor INTEGER NOT NULL CHECK(tax_minor>=0),
  net_minor INTEGER NOT NULL CHECK(net_minor>=0),
  CHECK(tax_minor+net_minor=gross_minor),
  PRIMARY KEY(run_id,market_id,week_start,format)
) WITHOUT ROWID;
CREATE TRIGGER release_week_final BEFORE UPDATE ON release_week
BEGIN SELECT RAISE(ABORT,'the weeks of a run never change'); END;
CREATE TRIGGER release_week_kept BEFORE DELETE ON release_week
BEGIN SELECT RAISE(ABORT,'the weeks of a run never change'); END;

-- ------------------------------------------------------------ protections that make room for it

-- Still nobody can delete a day, a settlement, a report or an entry, unless it belongs to something that was condensed.
DROP TRIGGER show_day_recognized_kept;
CREATE TRIGGER show_day_recognized_kept BEFORE DELETE ON show_day
WHEN (OLD.recognized_at IS NOT NULL OR OLD.sold>0) AND NOT EXISTS(SELECT 1 FROM archived_run a WHERE a.run_id=OLD.run_id)
BEGIN SELECT RAISE(ABORT,'show days with bookings or receipts cannot be deleted'); END;

DROP TRIGGER settlement_no_delete;
CREATE TRIGGER settlement_no_delete BEFORE DELETE ON settlement
WHEN NOT EXISTS(SELECT 1 FROM distribution_contract k JOIN archived_run a ON a.run_id=k.run_id WHERE k.id=OLD.contract_id)
BEGIN SELECT RAISE(ABORT,'settlements are immutable'); END;
DROP TRIGGER settlement_line_no_delete;
CREATE TRIGGER settlement_line_no_delete BEFORE DELETE ON settlement_line
WHEN NOT EXISTS(SELECT 1 FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id JOIN archived_run a ON a.run_id=k.run_id WHERE s.id=OLD.settlement_id)
BEGIN SELECT RAISE(ABORT,'settlement lines are immutable'); END;
DROP TRIGGER settlement_format_no_delete;
CREATE TRIGGER settlement_format_no_delete BEFORE DELETE ON settlement_format
WHEN NOT EXISTS(SELECT 1 FROM settlement s JOIN distribution_contract k ON k.id=s.contract_id JOIN archived_run a ON a.run_id=k.run_id WHERE s.id=OLD.settlement_id)
BEGIN SELECT RAISE(ABORT,'settlements are immutable'); END;

DROP TRIGGER streaming_report_no_delete;
CREATE TRIGGER streaming_report_no_delete BEFORE DELETE ON streaming_report
WHEN NOT EXISTS(SELECT 1 FROM archived_licence a WHERE a.grant_id=OLD.grant_id AND a.until_minute>=OLD.period_end)
BEGIN SELECT RAISE(ABORT,'streaming reports are immutable'); END;

DROP TRIGGER journal_immutable_delete;
CREATE TRIGGER journal_immutable_delete BEFORE DELETE ON journal_entry
WHEN OLD.state='posted' AND NOT EXISTS(SELECT 1 FROM closed_books b WHERE b.company_id=OLD.company_id AND b.currency_code=OLD.currency_code AND b.until_minute>OLD.at_minute)
BEGIN SELECT RAISE(ABORT,'posted journal immutable'); END;
DROP TRIGGER line_immutable_delete;
CREATE TRIGGER line_immutable_delete BEFORE DELETE ON journal_line
WHEN EXISTS(SELECT 1 FROM journal_entry e WHERE e.id=OLD.entry_id AND e.state='posted' AND NOT EXISTS(
  SELECT 1 FROM closed_books b WHERE b.company_id=e.company_id AND b.currency_code=e.currency_code AND b.until_minute>e.at_minute))
BEGIN SELECT RAISE(ABORT,'posted lines immutable'); END;
-- A balance is the sum of the posted lines at every moment, also while a year is being closed.
CREATE TRIGGER line_condensed AFTER DELETE ON journal_line WHEN EXISTS(SELECT 1 FROM journal_entry e WHERE e.id=OLD.entry_id AND e.state='posted')
BEGIN
  UPDATE account_total SET balance_minor=balance_minor-(OLD.debit_minor-OLD.credit_minor) WHERE account_id=OLD.account_id;
END;

-- Deleting a row asks who still points to it; these answer without reading a whole table.
CREATE INDEX journal_reversal ON journal_entry(reversal_of) WHERE reversal_of IS NOT NULL;
CREATE INDEX obligation_entry ON payment_obligation(journal_entry_id) WHERE journal_entry_id IS NOT NULL;
CREATE INDEX audition_entry ON audition(journal_entry_id);
CREATE INDEX inbox_event ON inbox_item(source_event_id) WHERE source_event_id IS NOT NULL;
CREATE INDEX extra_show_request_shows ON extra_show(request_id);

-- Questions about one film or one buyer must not read everything a hundred years have left.
CREATE INDEX release_run_by_project ON release_run(project_id,status);
CREATE INDEX rights_grant_by_spending ON rights_grant(grantee_id,signed_at);
CREATE INDEX ancillary_grant_by_spending ON ancillary_grant(grantee_id,signed_at);
