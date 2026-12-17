# ADR 0007 — Calendar transaction grouping and the prepared-statement cache

- **Status:** Accepted (T3). Amends ADR 0004 §2 (calendar commits).
- **Date:** 2026-12-16

## Context

T3 adds NPC studios that act every month and talent, script, production and campaign events in between. A simulated MVP year went from about 13 events to about 900. With one `BEGIN IMMEDIATE … COMMIT` per due minute (ADR 0004), each commit pays a WAL+FULL fsync, and every query prepared its statement again.

The first T3 build needed 2.1–2.8 s for an MVP year on Windows. Turning `synchronous` off did not help, so the cost was not fsync alone. Profiling showed handler time spread over hundreds of small queries. The TDD §20 budgets are 0.5 s (Windows) and 1 s (Android) for the p95 of a one-day advance, and 5 s and 15 s for a month.

## Decision

1. **Minute batches share a transaction.**
   - Each due-minute batch runs inside `SAVEPOINT minute_batch`: handlers, processed marks, clock move and revision bump.
   - Consecutive batches share one `BEGIN IMMEDIATE … COMMIT`. The group commits once it has held the transaction for 50 ms of wall time or 256 batches, whichever comes first (`kGroupWallMs`, `kGroupMaxBatches`).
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
- A crash can lose up to 50 ms of simulated work. The game always reopens at a committed event boundary.
- Long-running handlers must still be avoided. One very slow minute batch holds the write lock until it ends, because the group limit is checked only between batches.
- Any code that needs a statement while iterating the same SQL gets a private statement automatically. Callers never hold a cached statement across a transaction boundary.
