# ADR 0001 — One SQLite database per career, with embedded checksummed migrations

- **Status:** Accepted (T2.1). Revisit if a career ever needs cross-file transactions.
- **Date:** 2026-12-14

## Context

T1.5 approved `WAL + FULL` with the `C4-Covering-9` index set as the candidate running-career configuration, and kept `DELETE + FULL` as the portable baseline. T2 needs durable careers that can be saved, closed, reloaded, exported, imported and upgraded safely on Windows and Android. Players must never lose a career to a half-applied upgrade, a tampered file or an interrupted write.

## Decision

1. **One authoritative file per career:** `<careers>/<uuid>/career.sqlite3`. The directory name is the career UUID, and opening a career checks that it matches the `career.uuid` row. UUIDs are strict lowercase v4 strings, so they can never be used as a path.
2. **Journal modes:**
   - A running career uses `WAL + FULL` with one writer connection. Read models use a separate read-only connection with `query_only`.
   - Creation writes a `career.sqlite3.creating` staging file in `DELETE + FULL` mode. It is renamed into place only after migration, world write and FK check all succeed. A failed creation removes the directory.
   - Exports use the online backup API, then `journal_mode=DELETE`, then full validation. Each export is a single self-contained file.
3. **Migrations:**
   - Reviewed SQL lives in `database/migrations/NNN_name.sql`, which is the source of truth.
   - `tools/database/embed_migrations.py` normalises CRLF to LF, hashes each file with FNV-1a 64 and embeds both into `career_migrations_embedded.inc`. `--check` fails CI on drift.
   - Each migration runs in its own `BEGIN IMMEDIATE` transaction. That transaction also inserts the `migration_history` row (version, name, checksum, UTC time) and sets `PRAGMA user_version`. A failure rolls all three back; CR-004 verifies `user_version` rolls back too.
   - Before upgrading an existing career, the runner writes a backup to `backups/pre_migration_<stamp>.sqlite3`.
   - The runner refuses:
     - a schema newer than the build;
     - non-contiguous history;
     - a name or checksum mismatch;
     - a non-empty database with no version.
4. **Imports are untrusted:**
   - The source file is copied to a private staging file and never written to.
   - It is opened with `trusted_schema=OFF` and validated before installation:
     - size cap (2 GiB) and SQLite header;
     - `integrity_check` and `foreign_key_check`;
     - migration history, plus a schema signature compared against a fresh in-memory migration;
     - strict UUID and the player studio;
     - a balanced, posted ledger;
     - no overdue pending events.
   - An import never overwrites the open career. It replaces an existing career only with explicit consent, after backing it up to `backups/replaced_<stamp>.sqlite3`.

## Consequences

- Each career is one file to copy, so saves are portable and Windows ↔ Android copies need no conversion.
- Every schema change needs a new numbered migration. Editing an applied migration is detected as tampering, which is intended.
- WAL mode leaves `-wal` and `-shm` sidecars while a career is open. Close runs `wal_checkpoint(TRUNCATE)`, so a closed career is one file again (CR-014).
- On Windows a file cannot be deleted or renamed while open. Every cleanup path closes its connection first (found by CR-010 and CR-020).
