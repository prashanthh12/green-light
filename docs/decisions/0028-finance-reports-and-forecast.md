# ADR 0028 — Finance reports, and a forecast that is only shown (provisional)

- **Status:** Accepted for development. The numbers of the forecast are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-26
- **Where:** `engine/src/application/career/finance_reports.{h,cpp}`, `studio_economy.cpp` (`loan_payments`). No migration of its own. Forecast `t7-forecast-1`.
- **Asked for by the owner:** a Finance section with overview, income, expenses, film finances, cash flow, commitments, subsidiaries, transactions and forecast, with charts.

## Context

The books have recorded every payment since T2, but the player saw only the balance of each account. "Where does my money come from?", "Did this film pay?" and "What will I have next summer?" had no answer.

## Decision

### Reports come from the books, and nothing is stored twice

- Every booking of the player's studio belongs to exactly one of 57 lines, and every line to one section: 9 of income, 13 of costs, and those for the bank, the owners and money put into companies. There is no second record of money that could disagree with the books.
- A booking counts in two ways:
  - **its result:** what it adds to or takes from the profit;
  - **its cash:** the money that moved.
- Loans, the opening money, profit for the owners, and what a company cost to found or enlarge move cash, but are neither income nor a cost. An open bill is a cost, although no money has moved.
- A cost counts on the day it is paid. The budget of a film is not spread over the years in which the film earns.
- Cinemas abroad count in the studio's own money, at the rate of the day they paid.
- The books stay in memory while a career is open. Only new entries are read. This is safe because entries never change and the player's are never condensed (ADR 0026).

### Planned and actual costs of a film

- **Planned** is what was agreed or set aside before the film was made: fees of its cast and crew, the budget of each stage, the reserve for problems on set, the effects contract and the campaign.
- **Actual** is what was paid. What has no plan stands apart: trailers and songs, premium formats, awards, and new drafts.
- A film that is still being made shows what is paid so far beside its whole plan.

### Commitments

- Listed are fees, budgets, effects, advertising, prints, open bills and loans, and on the other side everything others have signed to pay.
- What is listed as set aside is always exactly the money the studio cannot spend.
- What may never be paid stands apart and has no day: money for problems on set, and bonuses that depend on viewers.

### The forecast: twelve months, shown and never used

The forecast has two lines.

1. **Only what is agreed:** today's money, all commitments, offices and staff at today's price, the payments of loans, and an average month of the player's own companies (T7.4).
2. **If films do as well as usual:** the same, with what cinemas may pay, and royalties at the average of the last year.

| Rule for cinemas | Provisional value |
|---|---|
| Part of its costs a usual film gets back from cinemas | 80% (measured: the median of 2,332 films is 79%) |
| How the studio's own films count | its last five films, each with at most 200%, beside two usual films |
| Weeks in which cinemas pay | sixteen: about 13, 15, 13, 11, 9, 7, 6, 6, 5, 4, 3, 3, 2, 2, 1 and 1% (measured over 150 runs) |
| A film that is playing | goes on from what its last week brought |

- Not counted, and the page says so: films without a green light or without a day in cinemas, new contracts, trailers and songs to come, prizes, returns to cinemas, bonuses, and money for problems.
- The forecast uses only what the player may know. It never reads the hidden quality of a film.
- No rule of the game reads the forecast, and no rival gets one.

### Only one's own books

The engine answers for the player's studio alone. No request can name another company.

## Alternatives

- **Tables with monthly sums in the save.** They would have to be kept right through upgrades and copies, and reading the books is fast enough: 130,000 entries, a busy studio's hundred years, take 0.3 s once.
- **Spreading a film's costs over its income**, as real studios do. The profit of a year would then depend on a guess about future income, and a player could not find the figures in the payments.
- **Rolling dice for the forecast.** It would look exact without being so.

## Consequences

- Any new kind of payment needs a line in `kFinanceLineTable`. Without one it appears as "Other", and test FN-001, FN-002 or FN-003 fails.
- The owner has to approve the values in the table above.
- **Subsidiaries** shows the figures of the companies the player founded (T7.4, ADR 0029). They are run on a page of their own.
