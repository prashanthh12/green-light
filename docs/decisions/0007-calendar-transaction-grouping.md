# ADR 0007 — Calendar transaction grouping and the prepared-statement cache

- **Status:** Accepted (T3). Amends ADR 0004 §2 (calendar commits).
- **Date:** 2026-12-16. Amended 2026-12-25 (T6.9), see the end.

## Context

T3 adds NPC studios that act every month and talent, script, production and campaign events in between. A simulated MVP year went from about 13 events to about 900. With one `BEGIN IMMEDIATE … COMMIT` per due minute (ADR 0004), each commit pays a WAL+FULL fsync, and every query prepared its statement again.

The first T3 build needed 2.1–2.8 s for an MVP year on Windows. Turning `synchronous` off did not help, so the cost was not fsync alone. Profiling showed handler time spread over hundreds of small queries. The TDD §20 budgets are 0.5 s (Windows) and 1 s (Android) for the p95 of a one-day advance, and 5 s and 15 s for a month.

## Decision

1. **Minute batches share a transaction.**
   - Each due-minute batch runs inside `SAVEPOINT minute_batch`: handlers, processed marks, clock move and revision bump.
   - Consecutive batches share one `BEGIN IMMEDIATE … COMMIT`. The group commits once it has held the transaction for 50 ms (since T6.9: 1 s) of wall time or 256 batches, whichever comes first (`kGroupWallMs`, `kGroupMaxBatches`).
   - It also commits before returning for any reason: completed, paused for a decision or mail, cancelled, or failed.
   - The wall-time limit changes only where commits happen, never what the world contains, so fingerprints stay platform- and speed-independent.
2. **Failure semantics are unchanged.**
   - A failing handler rolls back its own minute: `ROLLBACK TO minute_batch`.
   - Batches before it in the same group still commit. The career therefore rests at the last good event boundary, exactly as when every minute committed alone (CR-021).
   - The runaway-minute guard (10,000 events) and cooperative cancellation are unchanged. Cancellation is checked between batches and commits what is done.
3. **Revision still counts minute batches.** Each batch bumps the revision, as before. It no longer equals the number of SQLite commits.
4. **Prepared-statement cache.**
   - `SqliteConnection` keeps a per-connection cache of prepared statements keyed by SQL text.
   - The `Sql` helper borrows a cached statement when it is free, and prepares a private one when the same SQL is already in use (re-entrant callers).
   - Statements are reset and their bindings cleared when returned, so no read snapshot is pinned in WAL mode.
   - `close()` finalizes the cache before closing the database.
5. **Read once per review.** The NPC review loads the public talent market once: professions, latest popularity per market, and track records from credits and audience scores. Casting no longer queries per candidate. Availability is checked only for the best candidates, until three are found.

## Consequences

- An MVP year with NPC studios now takes about 1.3–1.5 s on Windows, down from 2.2–2.8 s. The p95 of a one-day advance is 14–17 ms (budget 500 ms) and the worst month 140–310 ms (budget 5 s) (ST-016).
- A crash can lose up to 50 ms of simulated work (1 s since T6.9, see below). The game always reopens at a committed event boundary.
- Long-running handlers must still be avoided. One very slow minute batch holds the write lock until it ends, because the group limit is checked only between batches.
- Any code that needs a statement while iterating the same SQL gets a private statement automatically. Callers never hold a cached statement across a transaction boundary.

## Amendment, 2026-12-25 (T6.9): a world with nineteen countries

A normal world has nineteen countries now (ADR 0023). With twelve of them a month took 5.8 to 6.6 s, and in a world of five countries that was ten years old 6.9 to 7.8 s. The budget is 5 s. Profiles showed that most of it was not the game's own work:

| Cause | Share of the time | Change |
|---|---|---|
| SQLite prepared 40,000 statements a month a second time, because a new value *could* lead to a better plan | 23 to 27% | `SQLITE_DBCONFIG_ENABLE_QPSG` for the career connection: one plan per statement, whatever its values |
| Undo data of a minute batch went to a temporary file as soon as it passed 64 KB. From then on every statement of the transaction wrote its pages there | 16 to 30% | `SQLITE_CONFIG_STMTJRNL_SPILL`: up to 64 MB of it stays in memory. The busiest minute of a ten-year-old world needs 24 to 32 MB, and only what is needed takes real memory Since T7.5 on Windows only: elsewhere SQLite cannot move so large a block to the file and reports a full disk, so the limit there is just under 128 KB. |
| Saving after every simulated day | 20 to 30% | A group of minute batches holds its transaction for up to 1 s instead of 50 ms, and the log is copied into the save every 8,000 pages instead of 1,000 |
| The same questions, asked thousands of times: prices and exchange rates of all countries, seats of a chain on one day, halls of a chain in use | about 20% | One event reads prices and rates once (`PriceMemory`). The weekly settlement reads the programme of a contract once, the answers to requests for extra shows the halls of a day once. Three other queries read only the rows they need |
| Reading the same pages again, with 2 MB of page cache | 6 to 12% | 48 MB of page cache for the career connection |
| Locks and counters inside SQLite that nobody needs | about 7% | `SQLITE_OPEN_NOMUTEX`: a connection belongs to one thread at a time, as before. `SQLITE_CONFIG_MEMSTATUS` is off, cached statements are marked as persistent, and each connection keeps 200 small blocks ready |
| Looking up a cached statement by its whole text | 2 to 5% | The address of the text is tried first; the text is compared before the statement is used |

- **What a crash can cost:** up to 1 s of simulated work instead of 50 ms, when time is running. The game still always reopens at a committed event boundary, and every order of the player is saved at once. WAL, `synchronous=FULL` and foreign keys stay as approved in T1. Undo data is only needed to take back a minute while the game runs, never after a crash.
- **The checkpoint interval approved in T1 changes** for careers. The log file can grow to about 50 MB before it is copied into the save. That takes 0.35 to 0.42 s and happens once or twice in a month of game time. What is committed is as safe as before.
- **Less is written:** 90 to 150 MB a month instead of 200 to 530 MB.
- **The world is the same.** These settings change when and how something is stored or read, not what happens. Five worlds were played with an engine from the middle of this work and with the final one. All 21.9 million rows were equal, except the clock time at which two new worlds were created. A year in one step and a year month by month still end in the same fingerprint.
- `SqliteDatabaseConfig::career()` and `sqlite_connection.cpp` hold the settings. The benchmark profiles of T1 keep theirs.

### Measured on Windows

Seconds for one month of game time, one world at a time on a quiet computer:

| World | Engine of T6.8 | Halfway | Final |
|---|---:|---:|---:|
| Five countries, ten years old | 6.9 to 7.8 | 2.0 to 2.6 | |
| Twelve countries, two years old | 5.8 to 6.6 | 2.0 to 3.4 | |
| Nineteen countries, ten years old, five worlds | | 4.9 to 7.5 | **2.7 to 4.5** |
| Nineteen countries, new career, average of 14 months | | 0.75 | **0.58** |
| Five countries, new career, average of 30 months | | 0.57 | **0.38** |

- **Halfway** means one plan per statement, part of the undo data in memory, groups of 0.5 s, a log of 4,000 pages and a page cache of 16 MB. Empty fields were not measured.
- **A single day** in the nineteen-country worlds: 95 of 100 take less than 0.49 s, the longest took 0.73 s. That is only just inside the budget of 0.5 s for 95 of 100 days.
- **Why these settings,** measured in the world of an American studio, where a month takes 3.8 s: a page cache of 16 MB instead of 48 MB costs 0.5 s more. A log of 4,000 pages costs 0.2 s more than one of 8,000. One of 16,000 would save another 0.2 s, but copying it then takes longer than half a second at a time. Groups of 0.5 s cost 0.3 s more than groups of 1 s, and groups of 2 s save less than 0.1 s.
- **The Pixel 7** has not been measured with nineteen countries. Its budget is 15 s a month and 1 s a day.

## Amendment, 2026-12-25 (T7.1): a large world that is ten years old

Careers of a hundred years were played for T7.1. In a world of nineteen countries a month took 6.2 to 6.8 s again after ten years. A profile showed that almost half of the time the game was waiting for the disk while the log was copied into the save.

- **The log is copied on a thread of its own** (`WalCheckpointer`). The game goes on while the copy is made. A copy begins when the log holds 8,000 pages, as before. If the log reaches 32,000 pages, the game waits for the copy and starts the log again, so it stays near 130 MB (at most 150 MB were seen).
- **As safe as before.** A commit still reaches the log on the disk before the game goes on. The copy only makes room. A career that was stopped by force in the middle of a year reopened in 0.25 to 0.34 s, whole and with balanced books. Test CR-032 takes the files away in the middle of the work and finds every commit.
- **The page cache is 96 MB** instead of 48 MB. The busiest months read more pages than fitted.
- **One statement for many rows.** Inside a minute's undo point every statement keeps its own copy of the pages it changes. The archive (ADR 0026) therefore deletes thousands of entries with one statement and not one by one.
- **Leaving it to one thread** was measured too: a smaller limit of 12,000 or 16,000 pages costs 0.2 to 0.5 s a month, because the game waits more often. 24,000 pages cost 0.1 s.

## Amendment, 2026-12-26 (T7.2): a large world with more films

Rivals make about a quarter more films in a large world since T7.2, and every studio settles its costs and loans on the first of a month. Measured again, one world at a time on a quiet computer: 3.7 s a month after nine years, 4.5 s after twelve, 7.7 s after a hundred years (8.6 s in T7.1).

- **Six questions no longer read the whole history.** They have indexes of their own, or look only at the recent part.
- **Old streaming figures of rivals are condensed in one step,** not one licence at a time.
