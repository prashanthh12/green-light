# ADR 0026 — The archive: how long details stay

- **Status:** Accepted for development. How long details stay is **provisional** and waits for the owner's approval.
- **Date:** 2026-12-25
- **Where:** `engine/src/application/career/archive.{h,cpp}`, migration `020_archive.sql`: the schema is now 20.
- **Not decided here:** whether a player can choose how much is kept.

## Context

A career should run for decades. The game writes a row for every day, country and format a film plays, and an entry in the books for every payment. A normal world of nineteen countries writes about 45 MB of such details a year. After a hundred years a save would take about 4 GB, more than the 2 GB an import accepts, and every month would take longer than the one before.

The database design (§17) says that details may be condensed only when all sums stay correct and can be checked. It left the rule to T7.

## Decision

### What is condensed, and when

The market review on the first of every month condenses details of **rival** companies that are older than **one full calendar year**. In January 2030 that is everything that ended before 2029. One year is the least the game needs: on the first of January it closes the books of the year before.

| Details | What stays |
|---|---|
| The days of a film that is out of cinemas | One row for each week (Friday to Thursday), country and format: days, shows, seats, tickets, refunds, sold-out shows, visitors, money, tax |
| Its weekly settlements | One for each country, with the same sums and the exchange rate they had together |
| Who got how much of each settlement | Nothing; the payments are in the books |
| Its programme in every cinema chain | The opening week |
| Bookings by day, extra shows and who agreed to them | Nothing; the totals are kept with the film |
| Weekly figures of a streaming licence | One row for each country |
| Payments of a company | One closing entry a year with what is left on every account, and a second one that moves the year's result to the owner's equity |
| How famous everybody was, month by month | The last value of each year |
| Events that have happened | Nothing, except those of the awards, which later seasons look up |

### What never changes

- **The player's studio keeps everything**: its films' days, its settlements, its licences, every single payment.
- **Every sum is exactly what it was**: visitors, money, tax, balances, views. What a company earned and spent on what stays known for every year.
- **The world runs the same.** Nothing the simulation reads is condensed. In particular every payment stays that can still count for a film: all payments for a film until its first run is over, and what was spent on advertising, formats and new editions since its last run, because a return to cinemas counts that.
- **No page loses anything.** No page shows a single day of a rival's film once its run is over.

### How

- The work is spread over the year. Every run, licence and company has its month (its number modulo twelve).
- **Older saves** catch up three years at a time, beginning with the next January, so no month gets long.
- The database still refuses to delete or change a day, a settlement, a report or an entry. The only exception is a row that belongs to something marked as condensed, and only old things of rivals can be marked. The line between old and new only moves forward.
- The closing entry of a year and the entry with its result are normal, balanced entries of the group `archive`. A paid fee that named its own entry names the closing entry now.
- The archive draws no random numbers and adds no event.

### Money that fits for a hundred years

A save holds money as whole paise, cents or kobo, up to 9.2 million million million of them. A test world with nineteen countries showed that this is not enough for ever. A streaming company from Nigeria took in 2 billion dollars a month from the whole world and kept its books in naira. Its running total of costs was a hundredth of the limit after 19 years, grew by 11% a year, and would have passed it after about 60. From then on the career would have stopped.

- **Rivals close their books.** As in any company, the income and costs of a closed year become its result, which goes to the owner's equity. The accounts of income and costs begin the next year at zero, so none collects a hundred years of turnover.
- **Inflation calms down.** A country's usual inflation nears 3%: half of the way in ten years, three quarters in thirty. Before, Nigeria kept 12% for a century. This is a rule of the game, **provisional**, and part of the country rules of ADR 0021.
- After a hundred years a company with a trillion dollars still fits, in every currency (test LC-011).
- **Proof:** the same large world was played for a hundred years with these rules. Its largest total is an eighth of the limit. It grows by about 5% a year, so there is room until about year 140.

## Consequences

- Nobody can look up any more what a rival took in on a certain Tuesday three years ago. The week is still there.
- After a hundred years a save takes 163 MB in a small world, 399 MB in a medium one and 1.1 GB in a large one.
- The file does not shrink by itself; the room is used again. An older save therefore stops growing instead of getting smaller.
- New modules that write details of rivals should ask whether they belong here. New code must not rely on days of rivals' films that ended before last year.

## Alternatives

- **Keep everything.** Saves of several gigabytes, and every month slower than the last.
- **Condense runs as soon as they end.** Smaller still, but the books of the year, charts and records read days until the first of January.
- **Let the player choose** 1, 2, 5 or 10 years. Built and removed again: no page shows these details, so the choice would mean nothing to the player.

## Open items for the owner

1. One full calendar year of details for rivals. More makes saves larger: about 45 MB for each year.
2. How fast inflation calms down, and that it nears 3% everywhere.
3. Whether old news (about 0.4 MB a year) should go some day. It stays, because it is the history of the player's world.
