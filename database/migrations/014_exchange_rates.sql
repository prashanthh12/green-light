-- The Greenlight career database, migration 014: exchange rates (ADR 0018).
-- How much of a currency one US dollar buys, kept month by month like the other
-- figures of a country. A career that has no rows here was made before the game
-- had real rates; it goes on comparing ticket prices, as its contracts were
-- written.

CREATE TABLE exchange_rate(
  currency_code TEXT NOT NULL REFERENCES currency(code),
  at_minute INTEGER NOT NULL,
  per_dollar_micro INTEGER NOT NULL CHECK(per_dollar_micro>0), -- millionths: 92848848 is 92.848848 to the dollar
  PRIMARY KEY(currency_code,at_minute)
) WITHOUT ROWID;

CREATE TRIGGER exchange_rate_fixed BEFORE UPDATE ON exchange_rate
BEGIN SELECT RAISE(ABORT,'a past exchange rate cannot change'); END;
CREATE TRIGGER exchange_rate_kept BEFORE DELETE ON exchange_rate
BEGIN SELECT RAISE(ABORT,'a past exchange rate cannot change'); END;
