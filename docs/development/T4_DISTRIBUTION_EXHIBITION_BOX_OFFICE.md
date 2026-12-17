# T4 — Distribution, Exhibition, CineBook and Box Office

## Overview

T4 puts finished films into cinemas. A studio, whether the player or an NPC, plans a release:

- it picks an opening Friday and a distributor in each market;
- the distributor accepts or declines on a public forecast;
- cinema circuits programme the film week by week;
- CineBook sells advance tickets for a week before opening, hour by hour;
- audiences turn up, word of mouth spreads or kills the film;
- every Thursday the distributors settle recognised box office into the books of the producer, distributor and exhibitors;
- when the run ends, the film gets a verdict and joins the studio's catalogue.

**Status (2026-12-17):**

| Area | Result |
|---|---|
| Windows x86_64 (MSVC) | Implemented and verified: RL 16/16 (RL-015 is T5), ST 17/17, CR 27/27, Godot smoke 32/32 (GD-T2 ×12, GD-T3 ×8, GD-T4 ×7, GD-T5 ×5) |
| Android ARM64 | Verified on the Pixel 7 on 2026-12-17 together with T5: RL 17/17, ST 17/17, CR 27/27 with the same goldens as Windows, Godot smoke 35/35 (see the T5 report). |

Demand, exhibition and release values are **provisional**. The settlement split is a **TEST-ONLY fixture** (`test_fixed_45_5_50`: cinemas 45% and distributor 5% of net, producer the rest). It is stored `test_only = 1` and labelled TEST-ONLY on every surface. The real policy needs approval (ADR 0008). The 70% / 50% splits remain unapproved and are not implemented.

## 1. What was built

| Layer | Files | Responsibility |
|---|---|---|
| database | `database/migrations/005_release_box_office.sql` | Market exhibition parameters, genre affinities, cinema circuits, release runs, distribution contracts, immutable terms revisions, release markets, exhibition agreements, weekly programmes, show days (frozen after recognition), hourly and daily bookings, immutable settlements and settlement lines. |
| core | `core/math/wide_arithmetic.h` | Exact 128-bit `mul_div_floor` and `mul_mod` from 32-bit limbs. Portable and deterministic on MSVC and Clang. |
| persistence | `career/career_ledger.*` | New accounts: FX clearing `1900`, Theatrical receipts `4100`, Distribution commission `4200`, Exhibition revenue `4300`. |
| persistence | `career/career_queries.*` | Read models: `releases`, `release_markets`, `box_office_daily`, `cinebook`, `cinebook_hourly`, `box_office_chart`, `settlements`, `circuits`, `programme`, `distributors`, `release_calendar`. |
| application | `career/release_rules.h` | Every T4 constant and rule id (ADR 0008). |
| application | `career/release_operations.*` | `plan_release` / `cancel_release` operations, distribution quotes, terms amendments, the `release.daily` handler (recognise, audience, open, settle, programme, book, report), NPC release planning, and the bootstrap for new and upgraded saves. |
| application | `career/studio_operations.*`, `studio_ai.cpp` | Studio actions 13 and 14 on the shared command path. NPC studios plan a release once their trailer is out. |
| application | `career/career_runtime.*` | `distribution_quote_for_player`, served on the read connection and limited to the player's own films. |
| bridge | `bridge/greenlight_career.*` | `release_at` and `assignments` arguments for studio commands, `get_distribution_quote`, and release rules in `get_studio_catalogue`. |
| game | `scripts/career/box_office_page.gd`, `components/bar_strip.gd`, `productions_page.gd`, `hq_screen.gd`, `career_smoke.gd` | Box Office page (weekly chart, your releases with CineBook and settlements, release calendar, cinemas), Plan Release dialog, `+1 Hour` control, GD-T4 smoke. |
| tests | `engine/tests/release/` | `greenlight_release_tests` (RL-001…RL-014, RL-017). |

## 2. How a release works (all provisional; details in ADR 0008)

1. **Plan** (player or NPC, same operation):
   - Choose a Friday 14–365 days ahead and, for each market, one distributor.
   - A distributor accepts if the film's forecast opening share is at least its reputation-based minimum.
   - The forecast uses awareness, anticipation, star power and genre fit; never hidden quality.
   - The operation writes the run, contracts, TEST-ONLY terms revision 1, and the release markets.
2. **Programme:**
   - Each Thursday every circuit allocates screens for the next Friday–Thursday week.
   - Screens follow forecast demand with 1.6× headroom. Caps: 50% of a circuit per film, 70% tracked.
   - Seats already sold are always kept.
   - Show slots include turnaround, so shows never overlap.
3. **Book (CineBook):**
   - Bookings open 7 days before release and follow a cumulative advance curve.
   - 1.5% of advance bookings are refunded the day before. Sales are capped at capacity.
   - Hourly sales are recorded from booking open to the end of the opening weekend.
   - The UI reveals each hour only after it has passed.
4. **Recognise:** the morning after each show day:
   - admissions = sold − 2% no-shows; gross, ticket tax and net are computed;
   - word of mouth updates, and satisfied audiences spread awareness;
   - the day is frozen.
5. **Settle:**
   - Each Thursday, recognised, unsettled days are split exactly: tax, exhibitor share per circuit, distributor share, producer remainder.
   - The settlement is immutable and posts balanced journals.
   - Foreign receipts pass through FX clearing at ticket-price parity.
6. **Complete:**
   - A run ends after 16 weeks, or when no circuit will programme the film.
   - Verdict = producer receipts ÷ the producer's costs on the project: blockbuster ≥ 300%, hit ≥ 150%, average ≥ 100%, flop ≥ 50%, otherwise disaster.
   - The film moves to the catalogue.

## 3. Invariants checked after every release test

`check_release_invariants` (in `release_tests.cpp`) checks:

- **Ledger:** every journal entry balances; there are no negative or one-sided-violating lines.
- **No overselling:** for every show day, sold ≤ capacity, cancelled ≤ sold, and gross and refunds match price × tickets.
- **Settlements:**
  - their parts sum to gross;
  - settlement lines sum to the settlement;
  - each settles only recognised days, and every settled day belongs to exactly one settlement.
- **Producer money:** producer receipts on each run = the settled producer home shares = the producer's cash postings from settlements. Exhibitor (`4300`) and distributor (`4200`) shares are booked.
- **FX:** the stored rate matches the ticket-price-parity formula.
- **Terms:** every terms revision is `test_only` with a `test_` policy code.
- **Stages:** at most one active run per film, and project stages agree with run status.
- **Database:** foreign-key check is clean.

## 4. Verification (Windows, 2026-12-17)

| Suite | Result | Highlights |
|---|---|---|
| RL (release) | 15/15 | RL-001: 11,539 screens in the largest market, 20 circuits in a Tiny world.<br>RL-002: refusal at 39 bp forecast vs 175 bp required.<br>RL-003: a low-budget film ran 112 days (732k admissions, blockbuster).<br>RL-005: three markets, 34 foreign settlements.<br>RL-006: loved film outearns a poor one (wom 9592 vs 0).<br>RL-007: sleeper weeks 208k → 436k → 456k admissions.<br>RL-008: clash 826k vs 927k alone.<br>RL-010: 12 sold-out days with no overselling.<br>RL-012: daily steps = one jump = reopen.<br>RL-014: read models hide quality and rival finances.<br>RL-017: 2 years, 44 runs, outcomes below. |
| ST (studio) | 17/17 | ST-016 with release ticks: day p95 14.9 ms (max 40.8), worst month 190 ms, ~1 year 1.4 s. Budgets are 0.5 s per day and 5 s per month. |
| CR (career) | 27/27 | Migration 005 (goldens `b3d6a10098908ab5` / `05e0d6ac3b76c9ef`); after T5 migration 006: `35cf046a6b8156aa` / `6a2f2d1cea04f580`. |
| Godot smoke | 27/27 | GD-T4-001 rules labelled TEST-ONLY.<br>002 player film from script to finished.<br>003 release planned from the dialog; rival quotes refused.<br>004 CineBook live before release, no future hours shown.<br>005 weekly settlements post receipts to the home-currency books (`4100` + `1900`).<br>006 chart lists the film; no hidden fields or rival receipts.<br>007 box office resumes after close and reopen. |

**Calibration** (RL-017, NPC studios only, two MVP years, TEST-ONLY split):

- median producer receipts at 95% of costs;
- 5 blockbusters, 8 hits, 9 average, 14 flops, 8 disasters.

**Bugs found and fixed while building:**

- Two release events of the same kind on one day violated the inbox's unique key. Release mail is now buffered and merged per day.
- NPCs released films before marketing them. They now wait for their trailer.
- 64-bit overflow in apportionment produced a negative journal line on large markets. Fixed with exact 128-bit arithmetic.
- Invariant checks were slow. Fixed with an index on `show_day(settlement_id)`.
- Per-circuit payable journals were slow. Settlement journals are now one entry per party (5.5 s → 3.4 s over two years).
- Freed tables were refreshed after a page re-render (GDScript error). Detail tables are now tracked separately and pruned.

## 5. Godot UI (Blue Eclipse)

- **Plan Release dialog** (Productions, for a finished film):
  - the opening Friday;
  - one row per market with a distributor picker and a live quote ("Will distribute: forecast 0.3% of the market (needs 0.2%)" or the reason it declines);
  - TEST-ONLY terms shown in amber.
- **Box Office page:**
  - **Weekly Chart:** last seven final days per market, with week and total gross, admissions, shows per day and audience score.
  - **Your Releases:** run detail with admissions, receipts and verdict cards, per-market lines (distributor, screens, awareness, audience score, TEST-ONLY terms), CineBook (hourly bar chart and open show days) or an admissions-per-day chart after the live window, and Daily, Programme and Settlements tabs.
  - **Release Calendar:** every dated release, yours and rivals'.
  - **Cinemas:** circuits with venues, screens, seats and films showing.
- **Time controls:** `+1 Hour` added beside day, week, month and next event.
- **Other pages:** Home, Finances and Industry copy updated; Industry can filter films in cinemas.

## 6. Limitations and follow-ups

- **Needs approval:**
  - the real settlement policy (percentages, fees, expense order, timing, sleeper protection);
  - the demand weights and distributor acceptance.

  Until then the build is a technical prototype for revenue balance.
- **Simplifications:**
  - circuits aggregate cinemas;
  - one distributor per market per release;
  - no distribution fees or P&A recoupment;
  - ticket-price-parity FX;
  - simplified per-party journals.
- **Pending:** the Android on-device run (RL, ST and CR goldens must match Windows) and the Godot smoke on the debug APK.

## 7. Reproduction

```
# Native suites (Windows)
cd engine/tests/release && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_release_tests.exe            # optional: "" RL-014 to run one test
cd engine/tests/studio && python -m SCons -Q -j8 && cd ../../.. && builds/tests/greenlight_studio_tests.exe
cd engine/tests/career && python -m SCons -Q -j8 && cd ../../.. && builds/tests/greenlight_career_tests.exe

# GDExtension and Godot smoke (T2 + T3 + T4)
cd engine && python -m SCons platform=windows arch=x86_64 target=template_debug -j8 && cd ..
<godot console> --headless --path game -- --career-smoke

# Android native suites (Pixel 7 over USB), release suite included
cd engine/benchmarks && python -m SCons -Q platform=android -j8 && cd ../..
powershell -File tools/android/run_native_tests.ps1
```

## 8. T5 follow-on (same branch)

Completed runs now feed the world (ADR 0009, migration 006): an immutable public `film_result`, studio reputation (`reputation_history`) and talent popularity move by verdict, audience score and reach; track records, fees, NPC casting, the Film Library and filmographies read the combined `public_release` view. RL-015 covers the rule; the invariant checker requires a result and a reputation change for every completed run and forbids a poorly received flop from raising reputation. The Home page became a studio dashboard with reputation and actionable next steps (GD-T5-001–005).

T5 continues in `docs/development/T5_FIRST_PLAYABLE_CAREER.md` (profiles, interface size, RL-018 seeds, smoke 35/35).
