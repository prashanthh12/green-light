# ADR 0004 — Command idempotency, calendar commits and the world-state fingerprint

- **Status:** Accepted (T2.3). T4 booking and settlement must adopt the same operation identity before retiring in-memory deduplication.
- **Date:** 2026-12-14

## Context

Players and (later) NPCs change the world only through validated commands. Commands may be retried after a crash, a lost UI response or a double tap. Time must never skip a due event. Tests need one value that says whether two careers are in the same world state.

## Decision

1. **Commands:**
   - Every command carries a client-generated id matching `[A-Za-z0-9._:-]{1,64}`.
   - The canonical request (`kind|target|stop_on_inbox|entity|option`) is hashed, and the result is stored in `processed_command`.
   - The same id with the same hash returns the stored result, marked `duplicate`, and changes nothing. The same id with a different hash is rejected as `command_conflict` (CR-016).
   - An optional `expected_revision` rejects stale intents as `stale_revision` without recording them, so the same intent can be retried with a fresh revision (CR-017).
   - Resolving a decision or marking mail read commits the effect, the revision bump and the command record in one transaction.
2. **Calendar:**
   - Events run in `(due_minute, priority, sequence)` order.
   - Each due minute is one `BEGIN IMMEDIATE … COMMIT` that applies handlers, marks events processed, moves the clock and bumps the revision.
   - A failing handler rolls back the whole minute (CR-021), and the advance is not recorded so it can be retried.
   - A minute with more than 10,000 events is treated as a runaway handler and rolled back (CR-018).
   - Cancellation is cooperative and stops at the next minute boundary.
   - The clock never moves backwards.
   - A pending blocking decision stops time until it is resolved (CR-015). `stop_on_inbox` optionally stops time when new mail arrives.
3. **World-state fingerprint:**
   - FNV-1a 64 over every table in name order and every row in primary-key order, with type tags. Integer, text, blob and NULL are distinct; REAL is rejected.
   - It excludes bookkeeping that legitimately differs between equivalent worlds: `migration_history`, `processed_command`, `career.uuid`, `career.revision`, `career.created_at_utc` and `decision.command_id`.
   - Two careers with the same seed and rules have equal fingerprints whatever their identity or how time was stepped.

## Consequences

- Revision counts commits, not game state. Stepping daily makes more commits than one jump but reaches an identical fingerprint (CR-013).
- Cancelled and paused advances are recorded with their real outcome. Continuing needs a new command id, which the UI generates per intent.
- Any new table must decide whether it is world state; the default is yes. Bookkeeping tables must be added to the exclusion list deliberately.
