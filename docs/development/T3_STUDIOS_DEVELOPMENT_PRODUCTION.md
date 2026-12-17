# T3 — Autonomous Studios, Development, Talent, Production and Marketing

## Overview

T3 lets studios make films. The player and every NPC studio take a film from the first concept or director pitch through development, casting and production to a finished film:

- develop the script, through rewrites;
- cast talent with offers and contracts;
- greenlight;
- shoot through pre-production, shooting and post-production;
- announce the film and market it with trailers and campaigns.

Every step goes through one validated command path, and every payment posts to a balanced ledger.

**Status (2026-12-16):**

| Area | Result |
|---|---|
| Windows x86_64 (MSVC) | Implemented and verified: ST-001…ST-017, CR-001…CR-027, all T1 native suites, and the Godot smoke GD-T2-001…012 plus GD-T3-001…008 |
| Android ARM64 (Pixel 7, Android 17) | Verified 2026-12-16: ST 17/17 and CR 27/27 in 4 runs each with golden fingerprints identical to Windows; all T1 suites and benchmarks pass in the runner; Godot smoke 20/20 on the debug APK |

Every gameplay value is **provisional** (ADR 0006): fees, budgets, durations, probabilities and quality weights. There is still no revenue, because releases, distribution and box office are T4. The 70% / 50% distribution splits remain unapproved and are not implemented.

## 1. What was built

| Layer | Files | Responsibility |
|---|---|---|
| database | `database/migrations/004_studio_operations.sql` | Studio profiles, project plans, roles, pitches, offers, contracts, reservations, payment obligations, commitments, script revisions, auditions, production tasks with dependencies, incidents, movie versions, quality components, screening reports, campaigns, audience snapshots. |
| persistence | `career/sql_query.h` | Small statement helper (sequential binds, typed columns); borrows cached prepared statements. |
| persistence | `career/career_ledger.*` | Accounts created on first use, balanced posting with unique source keys, cash and open-commitment balances, available cash, commitments, `pay_expense` drawing on a commitment. |
| persistence | `sqlite/sqlite_connection.*` | Per-connection prepared-statement cache (ADR 0007). |
| persistence | `career/career_queries.*` | Read models: `projects`, `industry_projects`, `project_roles`, `offers`, `contracts`, `tasks`, `spend`, `pitches`, `campaigns`, `scripts`, `auditions`, `incidents`. Display dates are added for schedule columns. |
| application | `career/studio_rules.h` | Every T3 tuning constant, rule ids and event kinds, and the integer-only quality model. |
| application | `career/studio_operations.*` | The single studio command path (`apply_studio_action`, inside a SAVEPOINT) and the event handlers: offer response, script draft, stage end, campaign week. Also the bootstrap for new and upgraded saves. |
| application | `career/studio_ai.cpp` | NPC monthly review: pitches, casting from a once-per-review talent market, rewrites, greenlight, stale cancellation, new projects. |
| application | `career/career_calendar.*` | Minute batches grouped into shared transactions with per-batch savepoints (ADR 0007). |
| application | `career/career_service.*`, `career_runtime.*` | `CommandKind::Studio` (idempotent, revision-checked). Results carry `entity_id` and `detail_json`. Player quotes are read on the UI-side read connection. |
| bridge | `bridge/greenlight_career.*` | `submit_studio_command`, `get_talent_quote`, `get_studio_catalogue`; poll results carry `entity_id` and `detail_json`. |
| game | `scripts/career/productions_page.gd`, `hq_screen.gd`, `career_client.gd`, `career_smoke.gd` | Productions and Industry pages, new-project, casting, pitch and campaign dialogs, T3 smoke checks. |
| tests | `engine/tests/studio/` | `greenlight_studio_tests` (ST-001…ST-017). |

## 2. Rules in one page (all provisional; details in ADR 0006)

- **Money:**
  - Each studio spends in its own currency. Fees are quoted in tickets' worth at the home market's ticket price.
  - Commitments reserve cash: available = cash − open commitments.
  - Every payment is a balanced entry, keyed per project (`business_group = project:<id>`) and unique per source.
- **Development:**
  - Five budget tiers: 20k–900k tickets.
  - Six roles, of which director, writer and first lead are required.
  - First draft in 30–60 days; up to 3 rewrites of 20–40 days each. Each rewrite costs 20% of the writer's fee and can make the script worse.
  - Auditions give a private estimate.
- **Pitches:** directors pitch to studios each month. A declined or lapsed pitch moves on, up to 3 studios.
- **Talent:**
  - Asking fees come from public popularity and track record.
  - Offers are answered in 2–7 days. They are made in development only and withdrawn at greenlight.
  - Exclusive reservations never overlap.
  - Fees are paid 25% at signing, 50% when shooting starts and 25% at completion.
  - Pay-or-play applies once cameras roll.
- **Greenlight:**
  - Commits the production budget and pays the pre-production share.
  - Starts production when the signed team is free: today, or the earliest date within 120 days.
- **Production:**
  - Three dependent stages.
  - Incidents (5–25%, depending on director reliability) delay the stage, stretching reservations, or turn into overtime. If the overrun can't be paid, the project is suspended rather than overspending.
- **Quality:**
  - Screenplay 30%, direction 30%, acting 25%, technical 15%.
  - Budget only affects the technical part, with diminishing returns.
  - Stored separately from popularity and awareness. The owner sees only a screening estimate.
- **Marketing:**
  - Announce: free.
  - Trailer: on finished films only; can lower anticipation.
  - Weekly campaigns: same-currency markets, diminishing returns.
  - Every tick is stored as audience history.

## 3. NPC studios

The industry review runs every month and processes studios in id order. Each studio:

1. Answers its pitches.
2. Casts open roles.
3. Requests rewrites, but only while one can still finish before the 240-day limit.
4. Greenlights ready projects.
5. Cancels projects stale for 240 days, and resumes or cancels suspended ones.
6. Starts a new project if its slate and cash allow. It holds off while one of its projects still has no director.

Decisions read only public information and the studio's own estimates and books.

**Tuning found during implementation:**

- **Greenlight could stall forever.** It re-planned reservations to start "today". Once a plan slipped, a team signed at different times always clashed somewhere. In a 2-year MVP run, 53 NPC projects stalled this way and were cancelled.
  - Fix: greenlight now searches for the earliest clash-free start within 120 days. The player gets the same rule.
  - Result: cancellations fell to 19, and finished NPC films rose from 76 to 86 (ST-005).
- **Rewrites crowded out greenlight.** Studios with a high quality focus kept asking for rewrites until the project went stale.
  - Fix: rewrites are only requested while there is still time to greenlight afterwards.

**ST-005** (MVP world, 2 years, seed 2026): 86 films finished by all 25 NPC studios, 13 in production, 19 cancelled in development and none after greenlight. There were 60 pitches and 45 production incidents.

## 4. Performance (ADR 0007)

The first T3 build took 2.2–2.8 s for an MVP year. T2 had needed about 30 ms, because T3 processes about 900 events a year instead of 13. Three changes brought it down:

- minute batches share a transaction;
- prepared statements are cached;
- the NPC review reads the talent market once.

| Measure (Windows, MVP world with NPC studios) | Result | Budget (TDD §20) |
|---|---:|---:|
| Advance one day, p95 of 62 consecutive days (ST-016) | 14–17 ms (max 41–51 ms) | ≤ 500 ms |
| Worst single month of the following 10 (ST-016) | 140–311 ms | ≤ 5 s |
| About 1 year of simulated time (ST-016) | 1.3–2.2 s | — |
| CR-027 one-year advance | 1.7–2.0 s | — |

The Android budgets are double: 1 s for a day and 15 s for a month. ST-016 selects them with `__ANDROID__`.

## 5. Godot UI (Blue Eclipse)

- **Productions:**
  - Slate table: active, finished, cancelled or all.
  - Detail panel:
    - budget, spent and reserved;
    - script estimate, drafts and rewrites;
    - team;
    - stage end and incidents;
    - audience, or the screening estimate once finished.
  - Context actions: Request Rewrite, Greenlight, Announce, Release Trailer, Run Campaign…, Resume, Cancel.
  - Cast & crew list with Cast… and Withdraw.
  - Tabs for Schedule, Spending, Script drafts, Incidents and Marketing.
- **Dialogs:**
  - New Project: title, genre, tier shown in tickets' worth, logline.
  - Casting: people filtered by profession, live asking fee, offer as a percentage of asking, auditions for actors.
  - Director Pitches: Develop It or Pass.
  - Campaign: weeks and budget.
- **Industry:** rival studios' announced or greenlit films with studio, stage, director, lead and greenlight date. Budgets and quality stay private.
- **Home:** gains a slate summary.
- **Calendar:** names T3 events.
- **Finances:** explains the new expense accounts.

Screenshots from the windowed smoke run (1280×720) were checked by eye for the Productions page (top and team), Industry and Home.

## 6. Verification

| Suite | Windows x86_64 (MSVC) | Pixel 7 |
|---|---|---|
| `greenlight_studio_tests` ST-001…ST-017 | **17/17** (repeated runs) | **17/17** in 4 of 4 runs (3 standalone, 1 in the runner). NPC outcome identical to Windows: 86 films, 25 studios, 19 cancelled, 60 pitches, 45 incidents |
| `greenlight_career_tests` CR-001…CR-027, updated for schema 4 and T3 events | **27/27** | **27/27** in 4 of 4 runs, golden fingerprints identical to Windows |
| T1 native suites: sqlite 26, transaction 26, booking 28, box office 30, integration 25, world 16, simulation 18, rng 10, sustained 8 | **187/187**, after the statement cache and grouped commits | **187/187** in `run_native_tests.ps1 -SkipExpensiveBenchmarks`, together with the T1 benchmarks, bidirectional RNG checks and WAL backup portability (all exit 0) |
| Godot `--career-smoke` GD-T2-001…012 + GD-T3-001…008 | **20/20** headless (1.2 s) and windowed (2.9 s) | **20/20** on the debug APK (5.3 s), with the Productions screenshots checked by eye |
| GDExtension debug and release | Builds | Builds |
| `embed_migrations.py --check` | Up to date | — |

**Studio test coverage (ST):**

| Group | Cases |
|---|---|
| Bootstrap and upgrade | ST-001: rules, profiles, first industry review. ST-002: a T2 save upgrades in place. |
| Player and NPC | ST-003: the player finishes a film with traceable spend. ST-004: parity — the same rejections for player and NPC. ST-005: NPC studios finish films on their own. |
| Money | ST-006: insufficient funds and commitments. ST-007: conflicting commitments and overlapping reservations. |
| Determinism | ST-008: replay determinism with T3 events, stepped daily versus in one jump. |
| Quality | ST-009: a low-budget/high-quality team scores 8780 and a high-budget/low-quality team 2030 (identical on both platforms). |
| Production | ST-010: cancellation and pay-or-play. ST-011: failed production suspends instead of overspending. ST-012: delays stretch reservations or become overtime. ST-017: greenlight waits for a busy signed team member, and rejects a wait beyond 120 days. |
| Marketing and pitches | ST-013: announcement, campaign and audience history. ST-014: pitches accepted, declined, re-pitched and expired. |
| Privacy and timing | ST-015: read models never expose hidden quality. ST-016: TDD day and month budgets. |

**Golden world-state fingerprints** (MVP, VRD, seed 2026). These change because T3 tables and NPC activity are now world state:

| Moment | T2 | T3 |
|---|---|---|
| At creation | `c8c9a301983ec432` | `2ccda6a566a7dea3` |
| After advancing to 2027-01-02 | `f87be221e2b98deb` | `8836354a6e983cac` |

The Pixel 7 reproduces both T3 values in every run. A traced ST-009 run (56 fingerprints, one per production week) matched Windows step for step.

**Timing on the Pixel 7** (4 runs): advance one day p95 11.3–15.6 ms (max 34–45 ms), worst month 109–140 ms, about 1 year 0.92–1.1 s (ST-016). CR-027 one-year advance 1.0–1.2 s. Android budgets are 1 s and 15 s.

## 7. Limitations and follow-ups

- **No revenue yet.** Studios only spend until T4 adds releases and box office, so NPC studios slow down as cash runs out over several years. Finished films wait in `release_ready`.
- **No foreign exchange.** Campaigns are limited to markets that share the studio's currency, and foreign talent is priced by ticket-price parity.
- **Balance is provisional.** The ADR 0006 values are first guesses tuned only far enough to keep the slate moving. In MVP worlds directors are the scarce resource.
- **The greenlight wait is up to 120 days.** Projects whose team is booked for longer still stall, and NPC studios cancel them at 240 days.
- **Talent never ages, retires or debuts.** That is T6.7.

## 8. Reproduction

```
python tools/database/embed_migrations.py --check

# Native suites (Windows)
cd engine/tests/studio && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_studio_tests.exe
cd engine/tests/career && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_career_tests.exe

# GDExtension libraries
cd engine
python -m SCons platform=windows arch=x86_64 target=template_debug -j8
python -m SCons platform=windows arch=x86_64 target=template_release -j8
python -m SCons platform=android arch=arm64 target=template_debug -j8
python -m SCons platform=android arch=arm64 target=template_release -j8

# Godot smoke (T2 + T3), optional screenshots in a windowed run
Godot_v4.7.2-stable_win64_console.exe --headless --path game -- --career-smoke
Godot_v4.7.2-stable_win64_console.exe --path game -- --career-smoke --career-shots=<dir>

# Android native suites, studio and career included (Pixel 7 over USB)
cd engine/benchmarks
python -m SCons platform=android android_api_level=24 ndk_version=28.1.13356709 -j8
powershell -ExecutionPolicy Bypass -File tools/android/run_native_tests.ps1 -SkipExpensiveBenchmarks
```

The on-device Godot smoke uses the T2 procedure (T2 report §8): the separate `com.greenlight.game.t2smoke` package, with the flags built into the APK. Finish any `adb` test runs before exporting.
