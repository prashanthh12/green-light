# T2 — Career Creation, Living World, Calendar and Persistence

## Overview

T2 turns the T1 performance spikes into the first playable foundation: a player founds a studio in a generated fictional world, moves time forward, and saves, closes, reloads, exports and imports the career.

Everything runs through one native career runtime, behind a GDExtension bridge, with a Blue Eclipse Godot UI on top.

**Status (2026-12-14):**

| Area | Result |
|---|---|
| Windows x86_64 (MSVC) | Implemented and verified |
| Android ARM64 (Pixel 7, Android 17, NDK Clang) | Verified on the device: CR-001…CR-027 pass with golden fingerprints identical to Windows, the Godot smoke GD-T2-001…012 passes on the debug APK, and the T1 native regressions still pass |

The T2 exit gate is met on both platforms.

Gameplay values are **provisional** (ADR 0003). No distribution or revenue split is implemented; the 70% / 50% splits remain unapproved.

## 1. What was built

| Layer | Files | Responsibility |
|---|---|---|
| core | `core/calendar/civil_calendar.h` | Integer proleptic-Gregorian calendar. Minute 0 = 1900-01-01 00:00; weekday 0 = Monday; `add_months` clamps to month end; formatting. |
| core | `core/hash/fnv1a.h` | FNV-1a 64, splitmix64, `derive_seed32` (derivation v1). |
| core | `core/platform/utf8_path.h` | UTF-8 ↔ `std::filesystem::path` conversions (ADR 0005). |
| domain | `domain/career/career_types.h` | Setup, capital tiers, world sizes and fixture counts, professions, company roles, rule ids. |
| application | `career/world_data_pack.*` | Curated fictional markets and currencies, 15 genres, name and title generators (one RNG draw per statement). |
| application | `career/career_world_builder.*` | Setup validation, home-market choices with capital presets, seeded world generation, full world validation. |
| application | `career/career_calendar.*` | Deterministic event calendar, per-minute transactions, pause policies, cancellation, built-in market review and yearly outlook events. |
| application | `career/career_service.*` | Career lifecycle (create, open, close, list, export, import) and the idempotent command boundary. |
| application | `career/career_runtime.*` | Single-writer worker thread, bounded job queue, cooperative cancel, immutable snapshots, UI-side read-only connection. |
| persistence | `career/career_schema.*` | Embedded migrations runner, history verification, world-state fingerprint, untrusted save-file validation. |
| persistence | `career/career_repository.*` | World write, career state, event queue, inbox, decisions, processed commands, market snapshots. |
| persistence | `career/career_queries.*` | Whitelisted paginated read models and the career summary. |
| bridge | `bridge/greenlight_career.*` | GDExtension class `GreenlightCareer` (jobs, poll, snapshot, `query_page`, calendar and money helpers). |
| database | `database/migrations/001–003*.sql` | Reviewed schema (career core, finance ledger, film library). |
| tools | `tools/database/embed_migrations.py` | Embeds migrations with checksums; `--check` detects drift. |
| game | `scenes/app_root.tscn`, `scripts/app_root.gd`, `scripts/career/*`, `components/paged_table.gd`, `themes/career_theme.gd` | Main menu, New Career, Load, Import, Studio HQ (8 pages), headless smoke. |

Decisions are recorded in `docs/decisions/0001`–`0005`.

## 2. Persistence (T2.1)

- **Storage layout:** one database per career at `user://careers/<uuid>/career.sqlite3`.
  - Running careers use `WAL + FULL` (T1.5 approval) with one writer and a separate read-only connection.
  - Creation is staged in `DELETE + FULL` and only published after validation.
  - Close runs `wal_checkpoint(TRUNCATE)`, so a closed career is a single file again.
- **Migrations** `001_career_core` (`1cd2a77f85c9df9f`), `002_finance_ledger` (`18a71b9d8e692a15`) and `003_film_library` (`df822a5669353411`):
  - Each applies in its own `BEGIN IMMEDIATE` transaction, together with its history row and `user_version`.
  - A backup is taken before upgrading an existing career.
  - The runner rejects newer, tampered, non-contiguous or foreign databases.
- **Ledger:**
  - Integer minor units, draft-then-post journal entries, balance enforced on posting, posted entries immutable (triggers from the reference schema).
  - Each company gets Cash (`1000`) and Owner equity (`3000`) accounts, plus one posted opening entry.
- **Imports** are validated on a private copy (`trusted_schema=OFF`):
  - size, header, integrity and foreign keys;
  - migration history, plus the schema signature compared against a fresh migration;
  - strict UUID and the player studio;
  - a balanced, posted ledger;
  - no overdue events.
- **Replacing** an existing career needs consent and keeps a `backups/replaced_<stamp>` copy.
- **Operation identity:** `processed_command(command_id, request_hash, result_json, revision)` gives durable deduplication across restarts. T4 booking and settlement must adopt the same lifecycle before retiring in-memory deduplication (ROADMAP T2.1 item 4 stays open for that reason).

## 3. Career creation and procedural world (T2.2)

**Setup inputs:**
- studio and founder names (1–48 printable characters);
- one of 5 fictional home markets;
- start year 1970–2060 (default 2026; careers start on 1 January);
- capital preset: Indie 150k, Established 600k or Major 2.5M tickets' worth, or Custom 20k–50M;
- world size: Tiny, MVP or Medium;
- seed (default 2026).

**World size counts:**

| World size | Markets | NPC studios | Actors | Directors | Writers | Distributors | Exhibitors | OTT | Historical films | History years |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Tiny (test) | 5 | 6 | 30 | 10 | 12 | 3 | 4 | 2 | 40 | 10 |
| **MVP** (ROADMAP fixture) | 5 | 25 | 200 | 50 | 75 | 15 | 20 | 5 | 500 | 25 |
| Medium | 12 | 100 | 1,000 | 200 | 300 | 60 | 80 | 15 | 5,000 | 40 |

**Generation:** each phase uses its own derived stream (ADR 0002).

- **Markets:** curated templates with seeded jitter. Currency codes come from the fictional `Q*` range.
- **Companies:** the player is company 1 (reputation 10.00, opening cash posted). Every market gets an established studio, and the remaining companies are weighted by audience size.
- **People:** age-skewed by profession. Some people hold a second profession. Hidden attributes are craft, potential, professionalism, ambition, reliability and screen presence; they never reach the UI (CR-022).
- **History:**
  - Release dates are sorted. Studios are weighted by reputation and must exist before the release.
  - Talent is mostly local and must be old enough. Quality, appeal, share, admissions and gross use integer formulas; the gross is deflated to the release year.
- **Debuts** are taken from each person's first credit.
- **Popularity** per market comes from recency- and success-weighted credits, with spill-over to other markets.
- **Initial events:** a monthly market review on the 1st of every month, and a yearly industry outlook on 1 January.

`validate_career_world` checks:
- fixture counts and contiguous ids;
- every reference, and chronology (founded before release, credits only after the person is old enough);
- professions;
- that debut equals the first credit;
- full popularity coverage.

A failed validation never writes a career (CR-008, CR-010).

## 4. Calendar and commands (T2.3)

- **Event order:** `(due_minute, priority, sequence)`. Each due minute is one transaction: handlers run, events are marked processed, then the clock and revision update.
- **Blocking decisions** stop time until resolved. `Pause on new mail` (on by default in the UI) also stops time when mail arrives.
- **Failures:** handler errors roll back the whole minute. More than 10,000 events in one minute is treated as a runaway and rolled back. Cancellation stops at the next minute boundary.
- **Command boundary:**
  - `AdvanceTo`, `ResolveDecision` and `MarkInboxRead` carry client-generated ids and an optional expected revision.
  - A duplicate id replays the stored result; a conflicting reuse or a stale revision is rejected (ADR 0004).
- **Built-in T2 events:**
  - `market.monthly_review`: drifts inflation, ticket price, population and demand per market and records a market snapshot.
  - `world.year_start`: sends an "Industry outlook" inbox item with year-on-year changes.
- **Threading:** `CareerRuntime` runs every mutation on one worker thread. Godot polls results each frame and reads immutable snapshots. Paginated queries use their own read-only connection, so browsing never blocks the writer (CR-026).

## 5. Godot UI (Blue Eclipse)

- **Main scene `app_root.tscn`:**
  - Any T1 automation flag routes straight to `dashboard_benchmark.tscn`: `--auto-bench`, `--auto-tests`, `--auto-quit`, `--t0`, `--low-power`, `--stability-mins=`, `--idle-probe-ms=`, `--idle-sleep-usec=`, `--max-fps=`, `--stage-pause-ms=` and `--vsync=`.
  - `--career-smoke` runs the T2 integration smoke.
  - Career screens use `low_processor_usage_mode` (T1.9 recommendation).
- **Main menu:** Continue (most recent), New Career, Load Career, Import Save, Engine Benchmarks (T1), Exit.
- **New Career:** live currency and ticket price per market, capital shown as tickets' worth and money, world size, seed, and a provisional-values note.
- **Studio HQ:**
  - Top bar: date, treasury, inbox badge.
  - Navigation: Home, Inbox (decisions and read state), Calendar, World (markets plus monthly history), Companies, Talent (filmography on double-click), Film Library, Finances.
  - Time controls: +1 Day, +1 Week, +1 Month, Next Event, Pause on new mail, Stop, Export Save.
- **Tables** are server-paged and sortable on whitelisted keys, with filters and search.

## 6. Verification (Windows x86_64 and Pixel 7, Godot 4.7.2)

| Suite | Windows x86_64 (MSVC) | Pixel 7 (Android 17, ARM64 Clang) |
|---|---|---|
| `greenlight_career_tests` CR-001…CR-027, run inside a non-ASCII (`…_Ünïcødé`) directory | **27/27** on every run since the last fix (final binaries: 3/3 consecutive runs) | **27/27** in 4 of 4 runs (3 standalone, 1 in the regression script) |
| Godot `--career-smoke` GD-T2-001…012 | **12/12** headless and windowed | **12/12** on the debug APK (3.2 s); all 11 screens captured at 2400×1080 |
| T1.8 Godot automation `--auto-tests` via the new main scene | **10/10** (GD-001…GD-010) | Not re-run (T2 does not change it) |
| T1 native regressions after the shared SQLite changes (sqlite 26, transaction 26, booking 28, box office 30, integration 25, world 16, rng 10, simulation 18, sustained 8) | **187/187** | **187/187**, plus the Windows ↔ Android WAL-backup portability checks in both directions |
| `embed_migrations.py --check` | Up to date | — |
| `libgreenlight` GDExtension, debug and release | Builds | Builds |

On the Pixel 7, the transaction suite's first run in the regression script came back empty. A Godot APK export running at the same time shut the `adb` server down mid-run, because Godot's Android exporter stops `adb` when it exits. Run alone, the suite passes 26/26. Don't export from Godot while device tests are running.

**Career test coverage (CR):**

| Group | Cases |
|---|---|
| Migrations | CR-001: apply and checksums. CR-002: reopen and tamper. CR-003: newer or foreign schema rejected. CR-004: failed migration rolls back, backup kept. |
| Calendar and setup | CR-005: calendar round trip 1900–2400, leap years and weekdays. CR-006: setup validation and presets. |
| World | CR-007: seed determinism. CR-008: world validation and corruption detection. CR-009: ledger balanced, posted and immutable. CR-010: failed creation leaves nothing. |
| Events and commands | CR-011: event ordering, including a wrapped built-in handler. CR-012: no skipped events over a year, plus the inbox pause. CR-013: equivalence of daily, weekly, monthly, single-jump and inbox-paused runs over 400 days. CR-014: save, close, reload and continue parity. CR-015: blocking decision. CR-016: duplicate and conflicting commands. CR-017: stale revision. CR-018: past target and same-minute loop guard. |
| Persistence and read models | CR-019: export, import and consented replace. CR-020: twelve malformed imports. CR-021: failed handler rollback and cancellation. CR-022: hidden attributes never exposed. CR-023: pagination, filters, injection-safe search. CR-024: listing beside a live writer. CR-025: golden fingerprints. CR-028: listing reports Unix modified times, newest first (added after the T2 runs above). |
| Runtime and timing | CR-026: async runtime create, advance, cancel, resume, close and reopen. CR-027: timing smoke. |

**Golden world-state fingerprints** (MVP, home market VRD, seed 2026, start 2026). The Pixel 7 reproduces both exactly in every run:

| Moment | Fingerprint |
|---|---|
| At creation | `c8c9a301983ec432` |
| After advancing to 2027-01-02 | `f87be221e2b98deb` |

**Timing smoke** (CR-027, MVP world, `-O2`/`/O2` test builds). These are ranges over 6 Windows runs and 4 Pixel 7 runs, not p95 benchmarks:

| Operation | Windows | Pixel 7 | ROADMAP target (Windows / Android) |
|---|---:|---:|---:|
| World generation (in memory) | 2.6–7.6 ms | 10.6–39.3 ms | baseline / ≤30 s |
| Create and write career (incl. migrations, FULL sync) | 141–190 ms | 284–441 ms | — |
| Advance one day | 5.7–37 ms | 3.9–7.9 ms | ≤0.5 s / ≤1 s |
| Advance one month | 5.3–15 ms | 0.8–2.1 ms | ≤5 s / ≤15 s |
| Advance one year | 29–37 ms | 5.2–23 ms | — |
| People page (100 rows, popularity sort) | 40–68 ms | 1.7–5.7 ms | ≤100 ms / ≤200 ms p95 |
| Career file size | 792 KiB | 792 KiB | — |

Every sample is far inside its target on both platforms. The Pixel 7 is faster than this Windows machine at advancing and paging; that hasn't been profiled yet. The proper p95 benchmark (N ≥ 30 runs on both platforms) is still to be done and should explain it.

## 7. Limitations and follow-ups

- **Smoke-test APK package:** the Pixel 7 holds the locally signed T1.9 release build as `com.greenlight.game`. A debug build can't replace it without uninstalling, which deletes its data, so the on-device smoke uses a separate package, `com.greenlight.game.t2smoke`.
- **Studio logo** is not implemented (ADR 0003).
- **People read model** sorts by popularity through correlated subqueries. For an MVP world it takes 1.7–5.7 ms on the Pixel 7 and 40–68 ms on Windows. Expect growth with Medium worlds; if p95 approaches the 100 ms Windows or 200 ms Android budget, add a materialised current-popularity column or index.
- **Durable operation identity** exists for career commands. T4 booking and settlement must adopt it.
- **The only T2 events** are the monthly market review and the yearly outlook. Talent ageing, retirement and new entrants belong to T6.7, and NPC production to T3.
- **Fingerprint maintenance:** new world-state tables are fingerprinted by default; bookkeeping tables must be excluded deliberately (ADR 0004).

## 8. Reproduction

```
# Embedded migrations (CI drift check)
python tools/database/embed_migrations.py --check

# Native career suite (Windows)
cd engine/tests/career && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_career_tests.exe

# GDExtension libraries
cd engine
python -m SCons platform=windows arch=x86_64 target=template_debug -j8
python -m SCons platform=windows arch=x86_64 target=template_release -j8
python -m SCons platform=android arch=arm64 target=template_debug -j8
python -m SCons platform=android arch=arm64 target=template_release -j8

# Godot T2 smoke (headless), optional screenshots in a windowed run
Godot_v4.7.2-stable_win64_console.exe --headless --path game -- --career-smoke
Godot_v4.7.2-stable_win64_console.exe --path game -- --career-smoke --career-shots=<dir>

# T1.8 automation still routed to the benchmark dashboard
Godot_v4.7.2-stable_win64_console.exe --path game -- --auto-tests --auto-quit

# Android native suites, career included (Pixel 7 over USB)
cd engine/benchmarks
python -m SCons platform=android android_api_level=24 ndk_version=28.1.13356709 -j8
powershell -ExecutionPolicy Bypass -File tools/android/run_native_tests.ps1 -SkipExpensiveBenchmarks
```

**Godot smoke on the Pixel 7.** Finish any `adb` test runs first, because a Godot export shuts `adb` down.

1. Temporarily set two options in the Android preset of `game/export_presets.cfg`, then restore the file after exporting:
   - `package/unique_name="com.greenlight.game.t2smoke"`
   - `command_line/extra_args="--career-smoke -- --career-shots=user://career_shots"`
2. Export with `--export-debug "Android"`.
3. Run `adb install -r` on the APK.
4. Start it with `adb shell am start -W -n com.greenlight.game.t2smoke/com.godot.game.GodotAppLauncher`. Flags passed through the launch intent are not forwarded to the game, which is why they are built into the APK.
5. Read the result from `adb logcat godot:V *:S`.
6. Copy the screenshots out with `adb exec-out run-as com.greenlight.game.t2smoke cat files/career_shots/<name>.png`.
