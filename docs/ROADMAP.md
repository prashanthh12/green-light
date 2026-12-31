# THE GREENLIGHT
## Development Roadmap — v1.0 (working draft)

**Project:** Interactive 2D global cinema management simulation  
**Baseline:** GDD v1.0, TDD v1.0, Database Design Document v1.0  
**Candidate stack:** Godot 4, GDScript, C++20, GDExtension, SQLite, SCons  
**Platforms:** Windows and Android landscape first (proposed); macOS, Linux and iOS later  
**Delivery approach:** Offline-first, incremental vertical slices; Blue Eclipse visual direction.

## 1. Purpose and development policy

This roadmap translates the existing design documents into an ordered, testable implementation backlog. It is a dependency plan, not a calendar estimate or a claim that any feature is implemented. The player and autonomous companies must share the same simulation rules. Develop a small complete movie lifecycle before expanding the world or adding advanced features. Basic UI, tests, database migrations and documentation accompany every module; final visual polish is later.

Source references: `docs/GDD.md` §§1–25; `docs/TDD.md` §§2–26 (especially T0–T7 exit gates); `docs/DATABASE_DESIGN.md` §§5, 14–20. Where this roadmap introduces tasks, priorities or test fixtures, they are proposed implementation choices, not newly approved gameplay rules.

## 2. Current baseline

| Item | Status |
|---|---|
| GDD, TDD, DDD v1.0 | Working drafts available |
| Core reference SQLite schema | Prototype available; earlier smoke tests recorded in schema_validation.txt |
| Technology stack | Candidate selected; native integration and performance not yet proven |
| ROADMAP.md | This working draft |
| Design decision register | GDD/TDD contain initial registers; dedicated register proposed |
| Game code, native builds, device benchmarks | Not established by the supplied documents |

## 3. Master milestone map

| Gate | Deliverable | Depends on | Exit evidence |
|---|---|---|---|
| T0 | Toolchain and native integration | Documentation baseline | Windows + physical Android smoke builds |
| T1 | Benchmark harness | T0 | Reproducible baseline reports |
| T2 | Career, world, calendar, saves | T1 | Seeded world and replay tests |
| T3 | Autonomous studios and movie production | T2 | Player/NPC production scenario and reconciled expenses |
| T4 | Theatrical release vertical slice | T3 | Screening-to-settlement integration tests |
| T5 | First playable career | T4 | Complete movie loop on both initial platforms |
| T6 | Advanced gameplay modules | T5 | Individual feature acceptance suites |
| T7 | Optimization, alpha/beta and release | T6 (approved launch scope) | Device tests, balancing, signed release builds |

```mermaid
flowchart TD
    T0[Native integration] --> T1[Benchmark baseline]
    T1 --> T2[World, calendar, saves]
    T2 --> T3[Studios and production]
    T3 --> T4[Distribution, exhibition, box office]
    T4 --> T5[First playable career]
    T5 --> T6[Advanced systems]
    T6 --> T7[Optimization and release]
```

## 4. T0 — Development environment and native integration

**Goal:** Prove the candidate stack works on both initial platforms before investing in gameplay.

- [ ] Initialize repository, documentation, `.gitignore`, issue tracker and build instructions.
- [ ] Select and pin a stable Godot 4 release, matching export templates and godot-cpp revision.
- [ ] Install Git, Python, SCons, Windows C++ build tools and configure Android SDK/NDK/JDK versions required by the selected engine release.
- [ ] Create the minimal Godot project, C++20 standalone core and GDExtension bridge; configure debug and release builds.
- [ ] Integrate SQLite into the native build. Enable foreign keys for each connection; use parameterized statements and explicit transactions.
- [ ] Create a smoke scene calling a native calculation, creating a database in a writable application directory, inserting and reading a record and verifying rollback.
- [ ] Close and reopen the app; verify persistent data and export/import a tiny career fixture.
- [ ] Export Windows and Android ARM64 builds, run on a physical Android device in landscape, verify native library loading and UI scaling.
- [ ] Add CI for standalone C++ tests and schema smoke tests; document build commands, versions and known limitations.

**Exit gate:** both platforms execute the native calculation and SQLite round trip, survive restart, and pass a rollback test. Build logs and device details are committed or attached to the milestone. If native packaging fails, resolve it or revisit the stack before T2. No full game UI is needed.
## T0 — Technical Foundation

- [x] T0.1 — Repository and folder structure
- [x] T0.2 — Development tools
- [x] T0.3 — Godot project initialization
- [x] T0.4 — C++20 compiler verification
- [x] T0.5 — GDExtension integration
- [x] T0.6 — SQLite integration
- [x] T0.7 — Native integration testing
- [x] T0.8 — Windows standalone build
- [x] T0.9 — Android landscape build
- [x] T0.10 — Technical foundation validation

Status: Completed

## 5. T1 — Reproducible performance benchmark

- [ ] Implement seeded synthetic data generation and a standalone C++ benchmark runner (Google Benchmark is a proposed tool).
- [ ] Benchmark representative event processing, entity queries, batched writes, ledger posting and save loading. Label synthetic workloads clearly; they do not yet represent the final simulation.
- [ ] Create a Godot stress scene with paginated tables, updating counters and charts; measure frame times and memory while the native worker runs.
- [ ] Run optimized builds on the Windows reference PC and a low/mid-range physical Android device. Record versions, OS, CPU, RAM, renderer, thermal conditions, dataset, seed and run count.
- [ ] Report median and p95 where applicable, peak memory, database growth, and correctness checks. Repeat the benchmark after T2, T4, T5 and T7 using actual simulation workloads.
- [ ] Record bottlenecks and decisions in `docs/decisions/`; avoid optimizing based on a single fastest run.

**Exit gate:** reproducible baseline, documented hardware, verified results and an explicit stack go/no-go decision. Initial synthetic benchmarks cannot prove final game performance.

### T1 — Recorded Progress (`docs/development/T1_PERFORMANCE_BENCHMARKS.md`)

- [x] T1.1 — Baseline C++ revenue benchmark (Windows x86_64 & Pixel 7 Android ARM64)
- [x] T1.2 — Procedural entity generation & world validation (Windows x86_64 & Pixel 7 Android ARM64; exact world fingerprint parity)
- [x] T1.3 — Autonomous studio simulation prototype (Windows x86_64 & Pixel 7 Android ARM64)
- [x] T1.3.1 — Simulation hardening (RNG state format v1, fingerprint v2, sustained 3650d Stress benchmark)
- [x] T1.3.2 — Cross-platform validation & process memory profiling (completed for tested Windows x86_64 MSVC & Google Pixel 7 Android ARM64; bidirectional RNG portability verified 40/40; complete cross-platform career persistence not yet implemented; T1.8/T1.9 investigation opened for Android T0 APK idle PSS `260.85 MiB` vs `200 MiB` preliminary budget)
- [x] T1.4 — SQLite insertion and query benchmarks (Windows x86_64 MSVC & Google Pixel 7 Android ARM64 completed: `26/26` DB tests on both platforms, `78` total tests per platform, MVP/Medium/Stress up to `1,231,695` rows across `Q01`–`Q20`, `idx_fin_movie_day` extended covering index achieving `1.030 ms` / `0.745 ms` on `Q12` and `117.196 ms` / `88.240 ms` on `Q20`, bidirectional Windows ↔ Android `.db` portability verified for both MVP and Stress)
- [x] T1.5 — SQLite transactions (Windows x86_64 MSVC & Google Pixel 7 Android ARM64 approved checkpoint: `26/26` TX tests incl. `TX-026` backup retry/overwrite protection, `104/104` total tests per platform, `31/31` incremental persistence scenarios, `0–4` concurrent readers with `WAL+FULL` reader `p95 <= 1.002 ms` vs `< 100 ms` budget, `7/7` WAL checkpoints, `13/13` killed-child recovery cases per platform, bidirectional WAL online backup portability, `3650d` growth + `Original-9` vs `C4-Covering-9` comparison, full post-T1.5 Windows T1.4 regression `3/3`; **`WAL + FULL + C4-Covering-9` approved as candidate T2 running-career configuration**, preserving T1.4 `DELETE + FULL` baseline)
- [x] T1.6 — Ticket booking simulation (provisional synthetic baseline verified on Windows x86_64 MSVC & Google Pixel 7 Android ARM64: `28/28` BK tests, `132/132` total correctness tests per platform, Workloads `A`–`H` up to `280,000` shows / `1,000,000` requests in `136.270 ms` Win / `219.623 ms` And [1d Stress] and `140.161 ms` / `217.969 ms` [7d Stress] with exact `6/6` cross-platform fingerprints, exact SQLite `WAL+FULL` 500-tx parity, `3` independent shortlist runs, and compact Stress Peak RSS `100.906 MiB` Win / `101.133 MiB` And vs `< 128 MiB` budget; distinct from T1.7 realized box office)
- [x] T1.7 — Box office calculation (verified checkpoint on Windows x86_64 MSVC & Google Pixel 7 Android ARM64: `30/30` BO tests, `162/162` total correctness tests per platform, Workloads `A`–`J` settling up to `200,000` Stress shows in `92.613 ms` Win / `108.642 ms` And and `1M` integer bp revenue allocations in `10.358 ms` / `5.315 ms`, exact `booked == recognized + eligible_unsettled + future` 7-day advance reconciliation across `28k`/`280k` shows, per-market currency isolation + explicit release-day anchoring, `365d` rolling growth across `1,460,000` shows comparing `RetainedGuard` vs non-authoritative `WindowedRollup` cutoff experiment, exact `5/5` canonical `BoxOfficeFingerprint` v1 hashes & SQLite `WAL+FULL` parity, `3` shortlist runs, and Compact Peak RSS `91.293 MiB` Win / `91.477 MiB` And vs `< 128 MiB` budget)
- [x] T1.8 — Godot dashboard performance & native integration (verified on Windows x86_64 MSVC & Google Pixel 7 Android ARM64 across Godot `4.7.2` Debug & Release: `21/21` C++ `integration_tests` [`IT-001`–`IT-021`] + `10/10` Godot `GD-001`–`GD-010` + `8/8` preserved T0 checks; `183/183` cumulative C++ tests per platform; bounded single-writer `DashboardRuntime` worker with `state_revision` invalidation, explicit `dropped_completed_count` overflow tracking, `512`-entry FIFO rollover, immutable snapshots, explicit cancellation policies & static-fixture SQLite WAL reader guards; virtualized `Pool14` table holding `~60 FPS` [`0.098 ms` Win / `0.106 ms` And] across `200,000` screens vs `Conv_250` `~22–23 FPS`, `0`-child canvas chart [`1.329/3.085 ms` prep at `3,650` pts], background Stress `365d` Sim/`1M` Booking/`200k` BO preserving exact fingerprints at `~60 FPS`, concurrent WAL reader `p95 <= 24.464 ms`, `144`-cycle 1-min Windows stability run `177.371 MiB` flat Peak RSS, exported Win Release zip `37.28 MiB` & And Release APK `27.68 MiB`; documented T1.8 misses/gaps: synchronous cold `1M` FinRec sort `170.918 ms` Win / `111.817 ms` And vs `< 100 ms` [cached page `0.014–0.024 ms`; async query path available], Android Release Idle PSS `287.18 MiB` [`265.35 MiB` at 720p `viewport`] vs `< 200 MiB` driven by Godot `4.7.2` + Mali-G710 GLES `254.95 MiB` empty-scene baseline, idle/scroll frame `p95` `16.870 ms` Win / `18.785 ms` And vs `<= 16.67 ms`, Pixel 7 Peak `VmHWM` `487.246 MiB` [= `510.915` decimal MB `> 500 MB`] with full-stress Android Total PSS not established by RSS alone, and `>= 30`-minute stability deferred to T1.9)
- [x] T1.9 — Cross-platform comparative performance & optimization (`docs/development/T1_9_CROSS_PLATFORM_PERFORMANCE.md`: `187/187` native tests per platform incl. `IT-022`–`IT-025` + `10/10` Godot `GD-001`–`GD-010` + `8/8` T0 + bidirectional WAL backup; Bounded K-Heap + auto `AsyncTableQuery` cuts cold `1M` financial top-50 sort `170.92 -> 3.64 ms` Win & `111.82 -> 3.46 ms` Pixel 7 while rejecting Candidate `F idx_fin_amount_id` [`+15.98 MB`, `+41–92%` write penalty] and retaining `C4-Covering-9`; zero-copy `shared_ptr` snapshots & buffer trimming reduce Win Idle WS `165.00 -> 151.77 MiB` and Pixel 7 Peak `VmHWM` `487.25 -> 466.42 MiB` [`489.08 MB < 500 MB`]; full Pixel 7 `dumpsys meminfo -d` stages establish `241.69 MiB` bare Godot No-GDExt PSS, `269.29–295.36 MiB` Dashboard Idle PSS [still `> 200 MiB` miss], `412.47 MiB` Full-Stress PSS [`482.01 MiB` RSS], & `277.01 MiB` Post-Destroy PSS; retains `gl_compatibility` over `Mobile`/`Forward+` Vulkan [`+142–428 MiB`]; documents `-75.8%`/`-78.6%` idle CPU from `low_processor_usage_mode`; ELF inspection shows `libgodot_android.so` `71.11 MB` = `82.7%` of APK with `android_source.zip` lacking C++ engine source -> retain official template; **30-min mixed stability soaks passed** on Win Release [`3,478` cycles, `299.23 MiB` flat Peak] and Pixel 7 [`2,951` cycles, `5` pause/resumes, `412.28 MiB` flat `VmHWM`, `+0.9 °C` thermal, `0` drops/ANRs])

### Benchmark targets (TDD §20)

| Metric | Windows MVP | Android MVP |
|---|---:|---:|
| World generation | Measure baseline | ≤30 s |
| Advance one day (p95) | ≤0.5 s | ≤1 s |
| Advance one month, no blocking decisions | ≤5 s | ≤15 s |
| Paginated search (p95) | ≤100 ms | ≤200 ms |
| Career load | ≤3 s | ≤5 s |
| Typical UI | 60 FPS target | 60 FPS target |
| Peak process memory (aspirational) | ≤1 GB | ≤500 MB |
| Long-run stability | 10-year smoke, 100-year stress | 10-year smoke, 100-year stress |

These are proposed targets, not achieved benchmarks. Track p95 frame time near/below 16.7 ms as well as FPS. Large-world stress fixture: 500 studios, 5,000 actors, 1,000 directors, 25,000 historical movies, 1,000 active projects, 400 distributors, 60 platforms, 195 markets, up to 200,000 screen records and 1 million financial records. Scale gradually; this is not a release-size commitment.

## 6. T2 — Career creation, living world, calendar and persistence

**Status (2026-12-14):** implemented and verified on Windows x86_64 MSVC and on the Pixel 7 (Android 17, ARM64). Report: `docs/development/T2_CAREER_WORLD_PERSISTENCE.md`; decisions `docs/decisions/0001`–`0005`.

### T2.1 Persistence foundation
- [x] Review `database/reference/schema_core.sql` against DDD; treat it as reference, not a production migration. (Reviewed migrations `001_career_core`, `002_finance_ledger`, `003_film_library` in `database/migrations/` derive from it.)
- [x] Implement versioned migrations, repositories, transaction boundaries and parameterized queries for career/world groups. (Embedded FNV-1a-checksummed migrations, `BEGIN IMMEDIATE` per migration and per due minute, whitelisted paged read models; CR-001–CR-004, CR-023.)
- [x] Implement one database per career, stable entity IDs, seed/rule versions, persisted RNG state, event queue and processed-command identifiers. (`<uuid>/career.sqlite3`, `WAL+FULL`; RNG persisted as a derivation scheme + event sequence, ADR 0002.)
- [x] Define a durable operation identity lifecycle across T2 career persistence and T4 booking and settlement. Retire in-memory deduplication state only when durable state or a verified replay boundary still prevents duplicate financial effects. (T2: `processed_command` with request hash, replay and conflict rejection, expected revision — ADR 0004. T4: release commands use the same path; bookings live in durable `show_day`/`booking_day` rows inside the calendar transaction; recognised days are frozen by trigger and carry their settlement id; settlements and journal entries have unique source keys, so a replayed day or Thursday cannot post twice — ADR 0008 §4–§5. The career slice keeps no in-memory deduplication state.)
- [x] Provide safe save/load, backup/export/import and migration tests. Test interrupted writes and malformed imports. (CR-004, CR-010, CR-014, CR-019–CR-021: 12 malformed import cases.)

### T2.2 Career creation and procedural world
- [ ] Define initial career presets before implementation: country, currency, language/market, studio name/logo, budget and start date (remaining defaults provisional). (All defined as provisional except the studio logo, deferred to the UI art pass — ADR 0003.)
- [x] Generate fictional markets, currencies, companies/roles, people/professions, historical films and relationships; validate all references and starting finances. (CR-007–CR-009.)
- [x] Create the player's production company and an initial readable world dashboard. Establish market-specific talent attributes and historical profiles. (Studio HQ with Home, Inbox, Calendar, World, Companies, Talent, Film Library, Finances; hidden attributes never exposed, CR-022.)
- [x] Use a small seeded world fixture. Verify identical seed/rules produce equivalent starting state. (Tiny + MVP fixtures; golden MVP/VRD/seed 2026 fingerprint `c8c9a301983ec432`, one year `f87be221e2b98deb`.)

### T2.3 Calendar and commands
- [x] Implement deterministic event ordering, game clock, continue/advance controls, blocking decisions and command/query boundary. (CR-011, CR-012, CR-015, CR-018.)
- [x] Run simulation work away from the UI thread; send immutable snapshots/results back to Godot. Keep authoritative writes serialized and commit at explicit boundaries. (`CareerRuntime` single writer + `GreenlightCareer` bridge; CR-026, GD-T2-001–GD-T2-012.)
- [x] Test day vs week advancement equivalence when no blocking decision intervenes, save/reload parity and duplicate command rejection. (CR-013 daily/weekly/monthly/jump/inbox-paused over 400 days, CR-014, CR-016, CR-017.)

**Exit gate:** create, advance, save, close, reload and inspect a valid world. No time advancement may skip due events. Re-run seeded tests on Windows and Android. — **Met on Windows and Android.** Windows: `27/27` CR, `12/12` GD-T2, T1 regressions `187/187` + `10/10` GD. Pixel 7: `27/27` CR in 4 runs with golden fingerprints identical to Windows, `12/12` GD-T2 on the debug APK, T1 regressions `187/187`.

### Initial world fixture (GDD §23; proposed)

| Entity | Count |
|---|---:|
| Markets | 5 |
| Studios | 25 |
| Actors | 200 |
| Directors | 50 |
| Writers | 75 |
| Distributors | 15 |
| Exhibitors | 20 |
| OTT companies | 5 |
| Historical movies | 500 |

OTT companies may exist as generated background entities before OTT gameplay is implemented. Scale is subject to measured performance.

## 7. T3 — Autonomous studios, development and production

**Status (2026-12-16):** implemented and verified on Windows x86_64 MSVC and on the Pixel 7 (Android 17, ARM64). Report: `docs/development/T3_STUDIOS_DEVELOPMENT_PRODUCTION.md`; decisions `docs/decisions/0006` (provisional rules) and `0007` (calendar transaction grouping). All T3 values are provisional.

### T3.1 Shared company decision engine and finance foundation
- [x] Define actor/company attributes, goals, budget constraints and decision cadence; approve only the rules needed for this slice. (Seeded NPC studio profiles — risk appetite, quality focus, two genres, slate target — and a monthly industry review; ADR 0006 §8, provisional.)
- [x] Implement NPC proposals and project evaluation through the same validated commands used by the player. No permanent rival assignment. (One `apply_studio_action` path; NPCs read public information only; ST-004 parity, ST-014 pitches.)
- [x] Implement financial accounts, balanced journal entries, commitments, expenses and cash checks using integer minor units; currency conversion and rounding policy must be explicit. (Expense accounts 5100–5400, unique source keys, available = cash − commitments; no FX in T3 — same-currency campaigns, ticket-price parity for fees; ADR 0006 §2.)
- [x] Test NPC parity, insufficient funds, conflicting commitments and replay determinism. (ST-004, ST-006, ST-007, ST-008.)

### T3.2 Movie development and talent
- [x] Build proposal inbox, director narration, script revisions, roles and greenlight/reject actions. (Director pitches with loglines via inbox and the Pitches dialog; drafts and up to 3 rewrites with reader estimates; ST-003, ST-014.)
- [x] Implement auditions, casting, talent offers and contracts, fee obligations and schedule reservations. (Asking fees from public popularity and track record; 25/50/25 fee instalments; exclusive non-overlapping reservations; greenlight finds the earliest clash-free start within 120 days; ST-007, ST-017.)
- [x] Approve an initial movie quality model: screenplay, direction, acting and technical components; separate quality from popularity and revenue. Version weights; use bounded uncertainty, not budget-guaranteed outcomes. (`t3-quality-1` 30/30/25/15, integer-only, saturating budget effect; ST-009 low-budget/high-quality 8780 vs high-budget/low-quality 2030. Provisional, not final approval.)
- [x] Implement project budget and progress UI, searchable people and company profiles, notifications. (Productions and Industry pages, casting/new-project/pitch/campaign dialogs, T3 inbox notifications; GD-T3-001–GD-T3-008.)

### T3.3 Production and basic marketing
- [x] Implement pre-production, shooting and post-production task dependencies, staff scheduling, delays, expenses and completion. (Dependent tasks, stage budgets, incidents that stretch reservations or become overtime, suspension instead of overspending; ST-010–ST-012.)
- [x] Create movie/version/credit records and quality assessments after production; keep private assessments distinct from public information. (Movie, 2D version, credits, hidden quality components; owners see a screening estimate only; ST-015.)
- [x] Add basic announcements, trailer/campaign actions, awareness, anticipation and associated costs. Store campaign history. (ST-013.)
- [x] Test low-budget/high-quality and high-budget/low-quality fixtures, overlapping talent reservations and failed/cancelled production. (ST-009, ST-007, ST-010, ST-011, ST-017.)

**Exit gate:** both player and NPC can independently develop and finish a movie, with valid contracts, no incompatible reservations, traceable expenses and persisted movie records. The NPC path cannot bypass player constraints. — **Met on Windows and Android.** Windows: `17/17` ST (ST-003 player film, ST-005 NPC studios finished 86 films in 2 MVP years), `27/27` CR with new goldens `2ccda6a566a7dea3` / `8836354a6e983cac`, T1 regressions `187/187`, Godot smoke `20/20`. Day-advance p95 14–17 ms and worst month 140–311 ms against 0.5 s / 5 s budgets (ST-016). Pixel 7: `17/17` ST and `27/27` CR in 4 runs each with identical goldens and the same NPC outcome, T1 regressions `187/187`, Godot smoke `20/20` on the debug APK; day p95 11–16 ms and worst month 109–140 ms against 1 s / 15 s. Known limitation: no revenue until T4.

## 8. T4 — Distribution, exhibition, CineBook and box office

This is the main commercial simulation vertical slice. Resolve design details in dependency order rather than waiting to implement every possible contract type.

**Status (2026-12-17):** implemented and verified on Windows x86_64 MSVC; verified on the Pixel 7 with T5 (RL 17/17, smoke 35/35, identical goldens). Report: `docs/development/T4_DISTRIBUTION_EXHIBITION_BOX_OFFICE.md`; decision `docs/decisions/0008`. Demand, exhibition and release values are provisional; the settlement split was a TEST-ONLY fixture until the owner approved the same shares on 2026-12-28 (45 / 5 / 50, T7.16, ADR 0040).

### T4.1 Distribution and settlement policy
- [x] Discuss and approve contract scope, nonexclusive collaboration, assignment ownership, revenue basis, fees/tax/expense order, settlement timing, and sleeper-hit protection before final balancing. (**Approved by the owner on 2026-12-28:** after ticket tax 45% for the cinemas, 5% for the distributor and 50% for the studio, the same every week, for everybody; ADR 0040.)
- [x] Preserve confirmed rules: producer retains theatrical rights; no outright purchase, no state-wise rights sales, multiple distributors permitted, same rules for NPCs. (One distributor per market per release; different markets may use different distributors; player and NPCs plan through the same `plan_release` operation — ADR 0008 §1.)
- [x] Implement versioned signed terms and prospective amendments; assign each screening uniquely or use an explicitly validated allocation if approved. (Immutable `distribution_terms` revisions; amendments apply only after the latest settled day; each recognised show day is consumed by exactly one settlement.)
- [x] Implement a clearly labelled test-only settlement policy if final percentages remain unresolved. It must not silently become a release default. (`test_fixed_45_5_50`, stored `test_only = 1` on every revision and labelled TEST-ONLY in every UI surface; RL invariants and GD-T4-005 failed if a non-test policy appeared. Since T7.16 it is the approved rule `fixed_45_5_50`, and the same tests fail if any other one appears.)
- [x] Verify allocation sums, nonduplication, rounding, idempotent settlement and balanced journal postings. (Exact 128-bit multiply-divide, largest-remainder apportionment; invariant checker runs in every RL test.)

### T4.2 Exhibition and release planning
- [x] Generate cinemas/screens, standard 2D capabilities, capacities and schedules; support compatible movie versions. (Aggregated circuits per exhibitor and market, sized from annual admissions; five 180-minute or four 225-minute slots with 20-minute turnaround.)
- [x] Implement distributor/exhibitor negotiations, release runs and show allocation. Prevent overlapping shows, including turnaround time. (Distributor acceptance by forecast share; weekly Friday–Thursday programmes with a sold-ticket floor.)
- [x] Support multiple markets and competing films using shared capacity; start with a small standard-format network. (RL-005 three markets, RL-008 same-day clash, RL-010 sold-out capacity.)
- [x] Add release planner and theatre availability views; reserve advanced premium formats for T6. (Plan Release dialog with live distributor quotes; Box Office page: weekly chart, your releases, release calendar, cinemas.)

### T4.3 CineBook and audience demand
- [ ] Approve provisional demand model and inputs: awareness, talent appeal, genre fit, price, available seats, competition and word of mouth. (**Implemented provisionally** as `t4-demand-1`, ADR 0008 §4; approval pending.) New careers use `t6-demand-2` since ADR 0019, also provisional.
- [x] Implement aggregated inventory, booking/cancellation buckets and hourly booking statistics. Enforce capacity; derive seat-map presentation without simulating every customer worldwide. (The seat map itself came with T6.8.)
- [x] Implement live simulated clock, opening-day booking dashboard and daily reports. No real-world ticket integration required. (`+1 Hour` time control; CineBook reveals each hour once passed; opening-weekend report in the inbox.)
- [x] Ensure advance bookings are not recognized again as extra box office receipts. (Recognition once per show day, frozen by trigger; settlement reads recognised days only.)

### T4.4 Box office, word of mouth and finance
- [x] Calculate screening receipts, gross/net, audience response and demand updates; record currency and rate snapshots as required. (Ticket tax per market; FX numerator/denominator stored on each settlement.)
- [x] Implement adaptive scheduling, repeat viewing and growth/decline driven by actual simulated demand. (RL-007 sleeper grows week over week on word of mouth.)
- [x] Allocate revenue through agreed policy; separate gross, producer receipts, costs and profit. Generate settlement reports and corrections without mutating posted history. (Through the approved policy since T7.16, before through the TEST-ONLY one; immutable settlements; prospective amendments.)
- [x] Test opening blockbuster, flop, sleeper hit, same-day clash, multiple distributors, refunds and insufficient capacity. Use deterministic fixtures for rare outcomes, not scripted normal careers. (RL-001–RL-017.)

**Exit gate:** a released movie has valid screenings, bookings, receipts, audience feedback and a reconciled ledger. No duplicate revenue or oversold seats. Test-only contracts remain explicitly labelled; production balancing requires approval of the real policy. — **Met on Windows and the Pixel 7.** Both platforms: `17/17` RL, `17/17` ST, `27/27` CR with identical goldens `35cf046a6b8156aa` / `6a2f2d1cea04f580`, Godot smoke `35/35` (GD-T4-001–007: the player's own film from script to settled receipts). The owner approved the settlement policy on 2026-12-28 (T7.16).

## 9. T5 — First playable version (MVP)

**Status (2026-12-17): complete as a technical prototype, verified on Windows and the Pixel 7.** The settlement split was still a TEST-ONLY fixture then (approved on 2026-12-28, T7.16), so this build was labelled a technical prototype rather than a balanced public alpha. Report: `docs/development/T5_FIRST_PLAYABLE_CAREER.md`. Rules: ADR 0009 (`t5-outcome-1`).

- [x] Connect all previous slices into one uninterrupted career flow: career creation → proposal → development → production → marketing → distribution → release → financial results → next project. (Godot smoke drives one career through all of it and starts a second film; completed runs write a public `film_result`, move studio reputation and talent popularity, and feed track records, fees and NPC casting.)
- [x] Add functional landscape navigation, inbox, movie/talent profiles, studio finance view, live box office, CineBook and time controls. Use Blue Eclipse basics, scalable fonts and touch targets; defer final art polish. (Movie and talent profiles with back navigation; Settings → Interface size 90–130%, Large by default on phones; every HQ page verified to fit at 130% — GD-T5-006–008, on Windows and the Pixel 7.)
- [x] Ensure other studios continue acting throughout the career; player may decline opportunities, run out of money or succeed according to rules. (NPCs release and are judged by the same outcome rule — GD-T5-004, RL-017, RL-018; funds checks and suspension prevent overspending, Home warns when cash cannot cover a micro film. A hard game-over rule awaits approval — ADR 0009.)
- [x] Provide autosave/manual save, safe reload, clear error messages and versioned save metadata. (Every command commits to the career database — effectively continuous autosave; Export Save, versioned schema 6 with forward-only migrations; GD-T5-005 reopen.)
- [x] Run full loop on Windows and physical Android; test different seeds/choices and pause/resume. Re-run actual simulation benchmarks. (Windows and Pixel 7: smoke 35/35 on both; RL 17/17, ST 17/17, CR 27/27 on both with identical goldens; RL-018 runs three seeds, world sizes, capital tiers and home markets for two years each; pause/resume and reopen equality in CR and RL-012; ST-016 on the Pixel 7: day p95 12.2 ms, worst month 143 ms.)

**MVP definition of done:** player completes one movie and can begin another; NPCs complete projects independently; financial records reconcile; saves survive restart; release-day interface is usable and benchmark gaps are documented. If settlement remains provisional, label the build a technical prototype rather than a balanced public alpha.

**Out of scope for MVP:** full premium-format catalog, deep OTT negotiations, cinematic universes, animated award ceremonies, detailed re-releases, rich social media, owned theatres/OTT services, series, cloud sync, final graphics and maximum world size.

## 10. T6 — Advanced gameplay modules

Implement incrementally after T5; each row is a separate feature gate. Suggested order may be revised based on dependencies and playtesting.

| Module | Prerequisites | Deliverable and acceptance |
|---|---|---|
| T6.1 Premium formats | T4 exhibition + versions | Technical preparation, partnerships, format compatibility, separate bookings/prices; no duplicate gross across overlapping attributes. **Implemented (2026-12-22):**<br>• six premium formats with fictional partners, fixed licence fees and approved masters;<br>• native camera rental before the shoot;<br>• screens, prices, bookings, receipts and settlements per format.<br>ADR 0011, `t6-formats-1`, report `docs/development/T6_1_PREMIUM_FORMATS.md`. All numbers are provisional. Negotiated premium slots are not built.<br>**Verification:** Windows and Pixel 7 done (2026-12-23). Native suites PF 12/12, CR 28/28, RL 17/17, AW 10/10 and ST 17/17, with goldens identical across platforms; smoke 51/51 on both. |
| T6.2 OTT and ancillary rights | T3 contracts + T4 finance | Negotiable offers, territory/language/window/exclusivity, performance and expiry; reject overlapping exclusive rights. **Streaming implemented (2026-12-23):**<br>• negotiated licences by market, language, dates and exclusivity, with fixed fees and optional bonuses;<br>• theatrical windows, streaming premieres, weekly viewing, expiry and renewal;<br>• platforms and NPC studios trade under the same rules.<br>ADR 0012, `t6-streaming-1`, report `docs/development/T6_2_STREAMING_RIGHTS.md`.<br>**Television, music, merchandise and remake rights implemented (2026-12-23):**<br>• each right licensed separately and exclusively, for a fixed fee or an advance and a royalty;<br>• television showings, monthly sales statements, and remakes that the player can sell, buy and film;<br>• NPC studios, networks, record labels and goods companies trade under the same rules.<br>ADR 0013, `t6-ancillary-1`, report `docs/development/T6_2_ANCILLARY_RIGHTS.md`. All numbers are provisional.<br>**Verification:** Windows and Pixel 7 done (2026-12-23). Native suites AR 14/14, OT 15/15, CR 28/28, ST 17/17, RL 17/17, PF 12/12 and AW 10/10, with goldens identical across platforms; smoke 64/64 on both. |
| T6.3 Franchises/universes | T3 library | Characters distinct from actors, sequels/spin-offs/crossovers, phases and continuity; preserve historical credits. **Implemented (2026-12-23):**<br>• franchises with phases and characters; planned sequels, prequels, spin-offs, crossovers and reboots that cost nothing until started;<br>• standing, tired audiences, replaced leads, scenes after the credits, and permanent records of who played whom;<br>• crossovers by permission, and NPC studios that build series under the same rules.<br>ADR 0014, `t6-franchise-1`, report `docs/development/T6_3_FRANCHISES.md`. All numbers are provisional. Selling a whole franchise is not built.<br>**Verification:** Windows and Pixel 7 done (2026-12-23). Native suites FR 14/14, AR 14/14, OT 15/15, CR 28/28, ST 17/17, RL 17/17, PF 12/12 and AW 10/10, with goldens identical across platforms; smoke 72/72 on both. |
| T6.4 Awards/festivals | T3 quality + T4 release | Eligibility, nominations, stored winners, 2D ceremony animation/audio; replay cannot reroll winners. **Implemented (2026-12-17):**<br>• national awards, the international Meridian Screen Awards and three festivals;<br>• paid entries and award campaigns;<br>• prize money and the 2D ceremony and closing night.<br>ADR 0010 and its addendum, `t6-awards-1`, report `docs/development/T6_4_AWARDS.md`. All numbers are provisional. Juries reading hidden quality and the mechanism are owner-approved.<br>**Verification:** Windows and Pixel 7 done. Native suites AW 10/10, CR 27/27, RL 17/17 and ST 17/17, with goldens identical across platforms; smoke 43/43 on both. |
| T6.5 Re-releases/legacy | T4 release runs + T6.1 | Separate runs and versions; original gross unchanged, lifetime totals reconciled. **Implemented (2026-12-23):**<br>• returns to cinemas as runs of their own; finished runs cannot be changed, and lifetime totals are always the sum of the runs;<br>• reasons why people come again, restored prints, director's cuts, dubs, marathons, and premium masters for older films;<br>• proposals by distributors with an advance, and NPC studios that bring films back under the same rules.<br>ADR 0015, `t6-rereleases-1`, report `docs/development/T6_5_RERELEASES.md`. All numbers are provisional.<br>**Verification:** Windows and Pixel 7 done (2026-12-23). Native suites RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 28/28, ST 17/17, RL 17/17, PF 12/12 and AW 10/10, with goldens identical across platforms; smoke 77/77 on both. |
| T6.6 Rich media/showcases | T3 inbox/marketing + relevant modules | Announcements, rumours, social reactions, studio showcases and milestones tied to actual events; distinguish rumours from facts. **Implemented (2026-12-24):**<br>• a news desk that writes up what the other modules recorded, with every story marked as announced, reported or a rumour;<br>• critics' reviews, weekly talk about each film, and rumours that are settled only by public facts and that a studio can deny;<br>• showcases with up to eight films, played back on stage from the stored result; records of each market and milestones; NPC studios follow the same rules.<br>ADR 0016, `t6-media-1`, report `docs/development/T6_6_MEDIA_SHOWCASES.md`. All numbers are provisional. Fan polls and interviews are not built.<br>**Verification:** Done on Windows and the Pixel 7 (2026-12-24). Native suites MD 17/17, RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 28/28, ST 17/17, RL 17/17, PF 12/12 and AW 10/10; smoke 83/83, on both devices with matching goldens. |
| T6.7 Long-term industry | T2 world + T3 NPCs | Evolving markets, talent entry/ageing/retirement as approved, company progression; prevent runaway or stagnant economy. **Implemented (2026-12-24):**<br>• people learn, fade from memory, say goodbye and retire, and newcomers follow; rival studios plan by their money, close and open;<br>• countries whose cinema-going grows or shrinks for some years, and cinemas that build or close screens;<br>• the books of every year: a place for each studio, figures for each country, company profiles and a New Year letter.<br>ADR 0021, `t6-longterm-1`, report `docs/development/T6_7_LONG_TERM_INDUSTRY.md`. All numbers are provisional. The player's studio cannot close (ADR 0009).<br>**Verification:** Windows done (2026-12-24); Pixel 7 done with the code of T7.5 (2026-12-26). Native suites LT 16/16, MD 17/17, RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 30/30, ST 18/18, RL 20/20, PF 12/12 and AW 10/10; smoke 89/89. |
| T6.8 CineBook | T4 bookings + T6.1 formats | The ticket service of GDD 12 as a page of its own: rankings, shows and seats, extra shows, clashes. **Implemented (2026-12-25):**<br>• every film on sale or dated, with figures that follow the hour of the day;<br>• show times and a seat map drawn from the totals of a day; extra shows early and late, which each cinema chain grants or refuses, for rivals by the same rules;<br>• the films of one week side by side with a forecast from public figures, and records of advance sales.<br>ADR 0022, `t6-cinebook-1`, report `docs/development/T6_8_CINEBOOK.md`. All numbers are provisional. The game has no cities, so there is no filter by city.<br>**Verification:** Windows done (2026-12-25); Pixel 7 done with the code of T7.5 (2026-12-26). Native suites CB 11/11, LT 16/16, MD 17/17, RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 30/30, ST 18/18, RL 20/20, PF 12/12 and AW 10/10; smoke 93/93. |
| T6.9 Countries and screens | T2 world + T4 cinemas | Asked for by the owner: every country with its real number of cinema screens, and more countries. **Implemented (2026-12-25):**<br>• a normal world has nineteen countries with 198,168 of the world's 220,000 screens; any of them can be home; four of them share the euro;<br>• pay, taste for foreign films and ticket taxes for each country; screens follow the visitors; one film gets at most half of a chain's standard screens;<br>• pages, planners and lists hold nineteen countries, and a month in an old world stays inside the budget (ADR 0007).<br>ADR 0023, `t6-countries-1`, report `docs/development/T6_9_COUNTRIES_AND_SCREENS.md`. The screens are published numbers; pay, taste and taxes are provisional.<br>**Verification:** Windows done (2026-12-25); Pixel 7 done with the code of T7.5 (2026-12-26). Native suites CO 12/12, CB 11/11, LT 16/16, MD 17/17, RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 31/31, ST 18/18, RL 21/21, PF 12/12 and AW 10/10; smoke 97/97. |
| T6.10 Crew and visual effects | T3 casting + T4 release | Asked for by the owner: hire a DOP, a music director and an editor, and VFX companies by contract. **Implemented (2026-12-25):**<br>• the three jobs are people with fame, fees, careers and successors, hired like the cast, and each does a part of a film's quality;<br>• effects companies name prices, bargain, sign, work during the shoot and deliver on time or late; a film waits for its effects;<br>• four new awards; rival studios follow the same rules; older careers get the people and companies when they are opened.<br>ADR 0024, `t6-crew-1`, migration 018, report `docs/development/T6_10_CREW_AND_VFX.md`. All numbers are provisional. Owning an effects company is an option for later.<br>**Verification:** Windows done (2026-12-25); Pixel 7 done with the code of T7.5 (2026-12-26). Native suites CW 14/14, CO 12/12, CB 11/11, LT 16/16, MD 17/17, RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 31/31, ST 18/18, RL 21/21, PF 12/12 and AW 10/10; smoke 101/101. |
| T6.11 Posters, teasers, songs and trailers | T3 marketing + T6.10 crew | Asked for by the owner: release a film's poster, teaser, songs and trailers. **Implemented (2026-12-25):**<br>• a first look poster, a teaser, songs, a trailer and a final trailer, each at once or on a day the player chooses, which can be moved or called off;<br>• shown too early a film is forgotten again, and a rival's trailer around the same day takes attention;<br>• the music director writes the songs, the DOP helps the teaser, and the trailer waits for the visual effects;<br>• rival studios follow the same rules, and keep some films for a festival.<br>ADR 0025, `t6-publicity-1`, migration 019, report `docs/development/T6_11_POSTERS_SONGS_TRAILERS.md`. All numbers are provisional. Publicity made for other countries is not built.<br>**Verification:** Windows done (2026-12-25); Pixel 7 done with the code of T7.5 (2026-12-26). Native suites PB 15/15, CW 14/14, CO 12/12, CB 11/11, LT 16/16, MD 17/17, RR 14/14, FR 14/14, AR 14/14, OT 15/15, CR 31/31, ST 18/18, RL 21/21, PF 12/12 and AW 10/10; smoke 106/106. |

For each module, approve rules before implementation, update GDD/TDD/DDD as needed, add migrations and versioned parameters, build a functional UI, run scenario/invariant tests, profile, then obtain playtest acceptance. Keep optional series, owned businesses, cloud saves and database editor outside the required scope unless explicitly approved.

## 11. T7 — Optimization, balancing and release readiness

| Step | Asked by | Scope and state |
|---|---|---|
| T7.1 Long careers | "Archive policy", 100-year stress tests | A career runs for a hundred years. **Implemented (2026-12-25):**<br>• old details of rivals are condensed, every total stays, the player's studio keeps everything;<br>• a month in a large world that is ten years old takes 4.1 s instead of 6.2 to 6.8 s, but 8.6 s after a hundred years;<br>• rivals close their books and inflation calms down, so money fits into the save for a hundred years;<br>• Load Career shows how large each save is.<br>ADR 0026, migration 020, report `docs/development/T7_1_LONG_CAREERS.md`. How long details stay and how inflation calms down are provisional.<br>**Verification:** Windows done (2026-12-25); Pixel 7 done with the code of T7.5 (2026-12-26). |
| T7.2 Studio economy | The owner's list after T7.1: three studios rule the market, no studio closes, middle-size films are missing, rich studios save too much; loans; remakes taken out | A studio has an economy. **Implemented (2026-12-26):**<br>• offices and staff cost money every month, the player's too;<br>• a bank lends money, and owners take profit;<br>• rivals make films of every size, close when they fail, and new studios open;<br>• the Finances page shows all of it;<br>• remakes are gone.<br>ADR 0027, migration 021, report `docs/development/T7_2_STUDIO_ECONOMY.md`. All numbers are provisional.<br>**Verification:** Windows done (2026-12-26); Pixel 7 done with the code of T7.5 (2026-12-26). |
| T7.3 Finances | The owner's request: a Finance section with detailed income and expenses, charts and the performance of every film | The studio's money in ten sections. **Implemented (2026-12-26):**<br>• overview, income, expenses, film finances, cash flow, commitments, subsidiaries, transactions, forecast, bank;<br>• charts by month and year, and a page for each film with the day it earned its costs back;<br>• everything is read from the books, so older careers show their whole past.<br>ADR 0028, no migration, report `docs/development/T7_3_FINANCES.md`. The numbers of the forecast are provisional.<br>**Verification:** Windows done (2026-12-26); Pixel 7 done with the code of T7.5 (2026-12-26). |
| T7.4 Companies of the player | The owner's requests after T7.3: "Build owned businesses", then: found them, do not buy; a menu page of their own; a streaming platform too; rivals cannot | The player can found visual effects companies, a music label, cinema chains and a streaming platform. **Implemented (2026-12-26):**<br>• name, country and size are the player's choice;<br>• every month a company pays its costs and sends the rest, or the studio pays;<br>• for every film the player chooses between the own company and others;<br>• they are run on the page Owned Businesses, and Finances only shows their figures;<br>• rivals found nothing, and the independent companies of the world stay.<br>ADR 0029, migration `022`, report `docs/development/T7_4_OWNED_COMPANIES.md`. All numbers are provisional.<br>**Verification:** Windows done (2026-12-26); Pixel 7 done with the code of T7.5 (2026-12-26). |
| T7.5 Safe saves | "Test recovery from disk full/interruption, invalid imports, migrations, duplicate commands and cancellation" | A career cannot be lost through a full disk, a power cut or a broken file. **Implemented (2026-12-26):**<br>• the game keeps earlier versions of a career by itself, and checks each of them;<br>• Load Career goes back to one, and deletes versions and careers;<br>• damage is noticed and said in plain words, and so is a full device;<br>• a disk that fails on purpose tests all of it.<br>ADR 0030, no migration, report `docs/development/T7_5_SAFE_SAVES.md`. How many versions are kept is provisional.<br>**Verification:** Windows done (2026-12-26); Pixel 7 done with the code of T7.5 (2026-12-26). |
| T7.6 Cast size | The owner: "for a film not only 2 lead 2 support we can have multiple" | The player chooses how many people direct and act. **Implemented (2026-12-26):**<br>• one or two directors, one to four leads, up to eight supporting parts;<br>• more stars make more people hear about a film, each one less than the one before; quality follows how good people are;<br>• rivals use the same parts, larger films larger casts.<br>ADR 0031, schema 23, report `docs/development/T7_6_CAST_SIZE.md`. All numbers are provisional.<br>**Verification:** 316/316 career tests on Windows; five worlds of five years and three of six years, before and after. The phone was tested together with T7.7. |
| T7.7 Film shares | The owner: "directors and lead can ask some box office share", "upto 5 % not 10%", "production house never offers share cast have to ask" | Famous directors and leads can ask for a lower fee and a share. **Implemented (2026-12-26):**<br>• a share of what the film earns in cinemas above its costs; for the greatest stars from the first day;<br>• all shares of a film together are at most 5%;<br>• a studio never offers a share by itself: people ask for one, and the player accepts, refuses or answers with new terms;<br>• rivals hire by the same rules; the finances show what was promised and paid.<br>Report: `docs/development/T7_7_FILM_SHARES.md`. ADR 0032, schema 24. All other numbers are provisional.<br>**Verification:** 326/326 career tests on Windows and the Pixel 7, page checks in six worlds on Windows and in one on the phone; three large worlds of twelve years, before and after. The rule that only people ask for a share came later and passed the same tests: on Windows with page checks in six worlds, on the Pixel 7 with page checks in one. |
| T7.8 Settings, help and sound | "Finish responsive desktop and mobile landscape presentation, accessibility, audio controls, live counters, award reveals, help/tutorial and settings" | The game explains itself and fits every hand and eye. **Implemented (2026-12-26):**<br>• one window for all settings, also inside a career;<br>• a help text for every page, with a search, and a card on Home that leads through the first film;<br>• sounds the game makes itself, with a volume for each group; no music yet;<br>• keys for time, pages, search and help; names for screen readers; a back gesture that goes back;<br>• pages stay clear of a phone's camera hole.<br>Report: `docs/development/T7_8_SETTINGS_HELP_SOUND.md`. ADR 0033, no change to saves.<br>**Verification:** page checks in six worlds on Windows, and on the Pixel 7. |
| T7.9 New films and casting | Asked for by the owner (2026-12-26): "mix of genre", choose the cast at the start, names for characters, no budget at the start, "user friendly hiring casting page" | A film costs what its making costs, and the game shows how large it is. **Implemented (2026-12-26):**<br>• a page for a new film: one or two genres, how many people direct and act, names for the characters, no budget;<br>• a page for casting: who suits, what they ask, and how likely they say yes;<br>• crew, sets, places and days decide cost, size, look and risk; the green light says what it costs before it is given;<br>• rivals mix genres and name their characters;<br>• the check of a save now finds forbidden values.<br>Report: `docs/development/T7_9_FILM_PLANS_AND_CASTING.md`. ADR 0034, schema 25.<br>**Verification:** `335/335` career tests, `187/187` foundation tests and the page checks in six worlds on Windows; the same tests, the page checks and the back gesture on the Pixel 7; seven large worlds before and after. |
| T7.10 Wishlist, total collection and phases | Asked for by the owner (2026-12-27): "talents can be wishlisted and offer for our movies", "total collection" of all countries, "in franchise also genre mixing", "announcing the phase", "at first actor didn't ask shares, for the franchise movie or sequel only if they were that big stars" | A studio remembers whom it wants, sees what a film took everywhere, and promises the films of a series ahead. **Implemented (2026-12-27):**<br>• a wishlist of talent, with offers for the player's films from it;<br>• the total collection of every film in all countries together, in the player's money;<br>• films of a series mix two genres;<br>• a phase of a franchise is announced with its films and their quarters, and is kept or broken;<br>• nobody asks for a share of a first film; in a sequel big stars may.<br>Report: `docs/development/T7_10_WISHES_TOTALS_PHASES.md`. ADR 0035, schema 26.<br>**Verification:** `345/345` career tests, `187/187` foundation tests and the page checks in six worlds on Windows; seven large worlds before and after. The Pixel 7 has not run it yet. |
| T7.11 Women and men, specialities, wishlist page | Asked for by the owner (2026-12-27): "the casts gender is not added please add that with specialization of casts profiles with wishlist menu" | Everybody is somebody, and knows some kinds of film better than others. **Implemented (2026-12-27):**<br>• everybody is a woman or a man; a part is written for either or for anyone, and suggested names fit;<br>• everybody specialises in one to three genres, works a little better there, and can learn a new one;<br>• profiles, the Talent list and casting show and filter both;<br>• the wishlist is a page of its own with filters and orders;<br>• rivals follow the same rules.<br>Report: `docs/development/T7_11_GENDER_SPECIALITIES_WISHLIST.md`. ADR 0036, schema 27.<br>**Verification:** `354/354` career tests, `187/187` foundation tests and the page checks in six worlds on Windows; seven large worlds before and after. The Pixel 7 has not run it yet. |
| T7.12 Release performance | "Profile actual release builds and increasing world sizes; optimize … based on evidence" | Pages open at once, also in a career of a hundred years. **Implemented (2026-12-27):**<br>• the exported game measures itself: pages, tables, days and months, in new and very old worlds;<br>• Headquarters opened in 134 s in the largest world and takes 0.4 s now; a day in a large world of six years takes 0.17 s instead of 0.58 s;<br>• lists look only at the rows they show, four indexes, one commit for a day;<br>• no rule and no world changes.<br>Report: `docs/development/T7_12_RELEASE_PERFORMANCE.md`. ADR 0037, schema 28.<br>**Verification:** `358/358` career tests, `187/187` foundation tests and the page checks in six worlds on Windows; seven large worlds of six years are the same as before, row by row. The Pixel 7 has not run it yet. |
| T7.13 Dubbed versions | Asked for by the owner (2026-12-28): "at now we only dub after completion of movie, so i want dubbed version to their language it gives more tickets solds" | A film opens abroad in the language people speak there, and sells more tickets. **Implemented (2026-12-28):**<br>• a film can be dubbed from the day its editing begins until its run is over;<br>• the page of the film shows every language with its countries, how many more tickets, the price and what it should bring;<br>• the release plan and the box office say who sees the film dubbed and who reads subtitles;<br>• countries differ: some are used to dubs, some to subtitles;<br>• rivals order dubs by the same rules, and dubs of old films cost and help the same.<br>Report: `docs/development/T7_13_DUBBED_VERSIONS.md`. ADR 0038, schema 29.<br>**Verification:** `370/370` career tests, `187/187` foundation tests and the page checks in six worlds on Windows; seven large worlds before and after. The Pixel 7 has not run it yet. |
| T7.14 Busy people | Reported by the owner (2026-12-28): "some talents cant be hire because they always shows actors busy", "once i sign them im start the green light later after signing" | Busy people can be cast, and whoever has signed waits for the film. **Implemented (2026-12-28):**<br>• somebody who works on another film can be asked; the page says until when they work and when the film would start with them;<br>• the film moves to the first day when everybody who has signed is free;<br>• signed people keep their days free until the green light, however late it comes; before, other studios took them;<br>• the film's page and the green light say who the film waits for;<br>• films that were stuck in older careers get a new day;<br>• also reported: in Awards the text about an entered film stood one word below the other; it is a readable line now.<br>Report: `docs/development/T7_14_BUSY_PEOPLE.md`. ADR 0039, no change to saves.<br>**Verification:** `374/374` career tests, `187/187` foundation tests and the page checks in six worlds on Windows; seven large worlds before and after; a copy of the owner's career. The Pixel 7 has not run it yet. |
| T7.15 The pages of a film | Asked for by the owner (2026-12-28): "make the visuals better of this game specially Creating movie, Casting, and Releasing should be displayed and film profile" | A film looks like a film on every page about it. **Implemented (2026-12-28):**<br>• seven steps from the idea to the cinemas, and the picture of the film, at the head of its pages;<br>• a new film grows its poster while it is planned, with a wall of genres and a card for each character;<br>• everybody has a headshot, in casting, on the wishlist and in profiles;<br>• a release is planned on a page with a calendar of the films beside it and a map of the world;<br>• the profile of a film shows its scores, its people and where the money came from.<br>Report: `docs/development/T7_15_FILM_PAGES.md`. No rule and no save changes.<br>**Verification:** `168/168` page checks in each of three worlds on Windows, together with T7.14. The Pixel 7 has not run it yet. |
| T7.16 Filters, auditions and film profiles | Asked for by the owner (2026-12-28): "i want to filter with talents age fiter,and their earning from career", "if we hold audition we should get result from that audition that how well they fit for the role", "there is TEST-TERMS remove that", "if we see movie title card we have to go movie profile develop this with well rich visuals" | People are found by age and by what they earned, an audition gives a clear answer, and every film has a rich profile. **Implemented (2026-12-28):**<br>• casting, Talent and the wishlist can be narrowed to an age and to earnings in a career, with the top earners first;<br>• the result of an audition stays: a figure, a word for it and what was seen; everybody who auditioned stands side by side, the best first;<br>• the test terms are gone; the owner approved 45% for cinemas, 5% for the distributor and 50% for the studio;<br>• every poster of a finished film leads to its profile;<br>• the profile shows its place among all films, its life, its people, its weeks, the countries on a map, reviews, prizes, its series and, for one's own films, its money.<br>Report: `docs/development/T7_16_FILTERS_AUDITIONS_FILM_PROFILES.md`. Rules in ADR 0040, saves of schema 30.<br>**Verification on Windows:** engine `379/379`, foundation `187/187`, page checks `173/173` in each of six worlds. The Pixel 7 has not run it yet. |
| T7.17 My Studio | Asked for by the owner (2026-12-29): "want to build your studio and films,achivements of films,box office,rights and all things of my studios,rank of my studio" | One page for everything that belongs to the studio. **Implemented (2026-12-29):**<br>• an overview with its places, best films, life, companies and franchises;<br>• every film with its figures and badges; the badges stand in the profile of every film, too;<br>• the rank among all studios by eight measures, with what is missing to the next place;<br>• 25 goals with 117 levels, each with the day and the film; they bring no advantage;<br>• box office by year, country, film and kind of film;<br>• who holds which right of which film, and until when.<br>Report: `docs/development/T7_17_MY_STUDIO.md`. ADR 0041; no rule and no save changes.<br>**Verification on Windows:** engine 386/386, foundation 187/187, page checks 178/178 in six worlds and 179/179 with pictures. The Pixel 7 has not run it yet. |
| T7.18 Release calendar | Asked for by the owner (2026-12-31): "i want release Calender that which movies gona releasing and in my film profile if realeas planned that should also visible", "i want seperate lists in cinebook or box office that all movies upcoming movies schedule so i can release movie accordingly" | It is easy to see what opens when, and to choose a day. **Implemented (2026-12-31):**<br>• a page with the player's films and their days, every coming opening by day, and films that have no day yet;<br>• lists in Box Office: every coming film, every Friday of the year ahead, films without a day; a finished film can be planned for a Friday from there;<br>• the planned day stands in the film's profile, in Productions, on Home, in the calendar and in My Studio;<br>• "Plan Release" is no longer offered for a film that has a day.<br>Report: `docs/development/T7_18_RELEASE_CALENDAR.md`. No rule and no save changes.<br>**Verification on Windows:** engine 387/387, foundation 187/187, page checks 184/184 in each of six worlds and 185/185 with pictures. The Pixel 7 has not run this version yet. |
| T7.19 Co-productions | Confirmed in the GDD ("co-production and collaboration"); part of "ok develop the next phase" (owner, 2026-12-31) | Two studios can make one film. **Implemented (2026-12-31):**<br>• a partner pays 10% to 50% of the costs and gets a part of the income; the film stays with the studio that began it;<br>• both sides name terms, up to three times each; the green light waits for the answer;<br>• costs and income are settled every month from the books of the film, for ten years;<br>• rivals look for partners, ask the player and bargain by the same rules;<br>• people in the partner's country care a little more for the film;<br>• a page "Partnerships", a section on the page of a film, and the partner in profiles, letters, news and finances.<br>Report: `docs/development/T7_19_CO_PRODUCTIONS.md`. Rules in ADR 0042 (all numbers provisional), saves of schema 31.<br>**Verification on Windows:** engine 401/401, foundation 187/187, page checks 189/189 in each of six worlds and 190/190 with pictures; seven worlds compared before and after. The Pixel 7 has not run this version yet. |

### Engineering and balancing
- [x] Profile actual release builds and increasing world sizes; optimize event frequency, data layout, query indexes, batch writes, paginated UI and snapshot size based on evidence. *(Done in T7.12 on Windows. The Pixel 7 has not been measured with this version yet.)*
- [x] Run multiple seeds, 10-year smoke and 100-year stress tests; measure bankruptcy, studio concentration, success distribution, utilization, inflation/currency and database growth. Set archive policy after validation. *(Done on Windows in T7.1; what it means for the balance is listed in the report.)*
- [ ] Approve final distribution policies and tune quality/demand/economy parameters. Validate sleepers, flops and large global hits without guaranteeing outcomes.
- [x] Test recovery from disk full/interruption, invalid imports, migrations, duplicate commands and cancellation; use desktop sanitizers where supported. *(Done in T7.5 on Windows and on the Pixel 7; on Windows also with the address sanitizer.)*
- [x] Finish responsive desktop and mobile landscape presentation, accessibility, audio controls, live counters, award reveals, help/tutorial and settings. *(Done in T7.8, on Windows and on the Pixel 7. There is no music, and nobody who uses a screen reader has tried it.)*

### Release progression
| Stage | Gate |
|---|---|
| Internal alpha | T5 loop and approved essential economics; known issues documented |
| Feature alpha | Approved T6 scope integrated; all financial and save invariants passing |
| Beta | Feature freeze, device matrix, save migration tests, balance feedback and performance review |
| Release candidate | Signed optimized builds, regression suite, no known release-blocking data-loss/crash/accounting defects |
| Launch | Platform requirements, licensed assets, name/trademark review, store materials and support plan verified |

Windows and Android are proposed initial release platforms; macOS/Linux/iOS need separate native build, export and signing validation (iOS requires access to macOS/Xcode). Store choices and launch dates are not finalized. No paid AI service or backend is required for the planned offline core.

## 12. Deferred gameplay decision schedule

| Decision | Resolve before | Validation |
|---|---|---|
| Starting budget, year, career presets | T2 implementation | Valid seeded careers; economy tuning later |
| Talent attributes and decision rules | T3 | NPC parity and diverse outcomes |
| Movie quality model | T3 production | Quality separate from commercial demand; low/high-budget scenarios |
| Distribution share, fee/tax order, sleeper protection | T4 settlement implementation/balancing | Contract examples, reconciled allocations, prospective changes |
| Box office/demand and word of mouth | T4 | Capacity, refunds, sleeper/flop/clash cases |
| Premium technology fees and pricing (provisional in ADR 0011; owner approval pending) | T6.1 | Compatibility and net contribution tests |
| OTT valuation and rights rules (provisional in ADR 0012; owner approval pending) | T6.2 | Contract and exclusivity tests |
| Television, music and merchandise rules (provisional in ADR 0013; owner approval pending) | T6.2 | Contract and exclusivity tests |
| Franchise, fatigue and crossover rules (provisional in ADR 0014; owner approval pending) | T6.3 | Continuity, credit and permission tests |
| Re-release interest, edition and advance rules (provisional in ADR 0015; owner approval pending) | T6.5 | Run separation and lifetime reconciliation tests |
| News, rumour, talk and showcase rules (provisional in ADR 0016; owner approval pending) | T6.6 | Source, secrecy and replay tests |
| Real countries, continents and currencies with invented people and companies (decided 2026-12-24, ADR 0017). Pending: the numbers for each country, a name check before release | T2 data, all modules | World data, golden and name tests |
| Real exchange rates (decided 2026-12-24, ADR 0018). Pending: random movement, the balance between countries | T4 finance, T6 deals | CR-030, conversion checks in seven suites, GD-T6-048 |
| Realistic economy: budgets up to $300 million, realistic pay and marketing, hits that gross billions (decided 2026-12-24, ADR 0019). Decided 2026-12-25: the share of disasters and of films over a billion dollars stays. Pending: the other numbers | T3 studios, T4 release, T6 deals | RL-019, RL-020, RL-021, three measured worlds |
| Ratings use the whole scale: the best films get 90 or more from critics, audiences and juries; a return to cinemas draws at most as many people as the first run (decided 2026-12-24, ADR 0020). Pending: all numbers | T3 studios, T4 release, T6 awards, returns and media | ST-018, RR-004, RR-013, RR-014, three measured worlds |
| Rules for ageing, retirement, newcomers, closing and opening studios, fading reputation and the course of each country (provisional in ADR 0021; owner approval pending) | T6.7 | LT-001 to LT-016, ten-year worlds under old and new rules |
| Extra shows, advance-sale round numbers and the clash forecast (provisional in ADR 0022; owner approval pending) | T6.8 | CB-001 to CB-011, two worlds of eighteen months |
| Pay, taste for foreign films and ticket taxes of nineteen countries (provisional in ADR 0023; owner approval pending; the screens themselves are published numbers) | T6.9 | CO-001 to CO-012, five worlds of ten years |
| Pay and effect of DOP, music director and editor; prices, days and lateness of visual effects; quality shares (provisional in ADR 0024; owner approval pending) | T6.10 | CW-001 to CW-014, ST-018, worlds of four to ten years |
| Prices and reach of posters, teasers, songs and trailers; how rare a hit is; forgetting, shared attention, and how long rivals keep a film for a festival (provisional in ADR 0025; owner approval pending) | T6.11 | PB-001 to PB-015, four worlds of four years |
| Award eligibility/scoring | T6.4 | Persisted results and deterministic replay |
| How long details of rivals stay, and that inflation nears 3% (provisional in ADR 0026; owner approval pending) | T7.1 | LC-001 to LC-011, worlds of a hundred years |
| Offices and staff, loans, profit for the owners, the sizes of rivals' films, and when a rival closes (asked for by the owner 2026-12-25; numbers provisional in ADR 0027, owner approval pending) | T7.2 | EC-001 to EC-016, worlds of up to a hundred years |
| What the forecast expects from cinemas (provisional in ADR 0028; owner approval pending) | T7.3 | FN-001 to FN-010 |
| Prices, costs and limits of companies the player founds, and what they do for the player's films (asked for by the owner 2026-12-26; numbers provisional in ADR 0029, owner approval pending) | T7.4 | BZ-001 to BZ-017, six worlds of nine years |
| How often an earlier version of a career is kept, how many, and how much room they may take (provisional in ADR 0030; owner approval pending) | T7.5 | SV-001 to SV-018 |
| How many people direct and act in a film, what each further star adds, and the casts of rivals (asked for by the owner 2026-12-26; numbers provisional in ADR 0031, owner approval pending) | T7.6 | CT-001 to CT-010, eight worlds of five or six years |
| Who can ask for a share of a film, how large it is, how much it lowers the fee, and when people name other terms (asked for by the owner 2026-12-26; the limit of 5% is decided, other numbers provisional in ADR 0032, owner approval pending) | T7.7 | FS-001 to FS-009, five worlds of five years and three of twelve |
| How two genres mix, what crew, sets, places and days cost and do for a film, what haste does, and how the casting page sorts people (asked for by the owner 2026-12-26; that no budget is chosen is decided, numbers provisional in ADR 0034, owner approval pending) | T7.9 | FP-001 to FP-009, GD-T7-040 to GD-T7-043, three worlds of six years |
| How long a phase of a franchise is, what it adds to the interest in its films, what a late film costs, when rivals announce one, and how the wishlist sorts people (asked for by the owner 2026-12-27; that shares are only asked for in films that go on from another is decided, numbers provisional in ADR 0035, owner approval pending) | T7.10 | WP-001 to WP-009, GD-T7-045 to GD-T7-049, seven worlds of six years |
| What a speciality is worth, how many good films teach one, how many people begin with two, and how much rivals look for specialists (asked for by the owner 2026-12-27; numbers provisional in ADR 0036, owner approval pending) | T7.11 | PT-001 to PT-009, GD-T7-050 to GD-T7-053, seven worlds of six years |
| How many people follow a dubbed film in which country, what a dub costs, how long it takes, and when rivals order one (asked for by the owner 2026-12-28; numbers provisional in ADR 0038, owner approval pending) | T7.13 | DV-001 to DV-012, GD-T7-055 to GD-T7-058, seven worlds of six years |
| How long a film waits for somebody busy, how much later than asked a person still signs, how long signed people keep their days free, and how long rivals wait (asked for by the owner 2026-12-28; numbers provisional in ADR 0039, owner approval pending) | T7.14 | ST-007, ST-017, ST-019 to ST-022, FP-007, GD-T7-059, GD-T7-060, seven worlds of six years |
| Whether people who have signed may leave when a film never begins, and whether the player can let somebody go | T7.14 | Owner decision |
| How tickets are split between cinemas, distributor and studio | T7.16 | **Decided by the owner (2026-12-28): 45 / 5 / 50 after ticket tax, the same every week** (ADR 0040); RL-001 to RL-022, PT-013, GD-T4-001, GD-T4-005 |
| What people earned with films from before the career, the three amounts of the filter, and the words for the result of an audition (asked for by the owner 2026-12-28; numbers provisional in ADR 0040, owner approval pending) | T7.16 | PT-010 to PT-012, GD-T7-065 to GD-T7-067 |
| The goals of a studio, their targets and names, and from when a film gets a badge (asked for by the owner 2026-12-29; numbers provisional in ADR 0041, owner approval pending) | T7.17 | MS-003, MS-004, GD-T7-070 to GD-T7-074 |
| Whether goals should ever bring something | T7.17 | Owner decision; they bring nothing |
| Whether large rival studios should name their opening day months ahead instead of about four weeks | T7.18 | Owner decision; until then four weeks |
| The numbers of co-productions: possible parts, limits, periods, what rivals look for (provisional in ADR 0042; owner approval pending) | T7.19 | CP-001 to CP-014, GD-T7-081 to GD-T7-085 |
| Whether a partner should have a say in the film or a share of its rights | T7.19 | Owner decision; it has neither |
| The volumes the game starts with, its sounds, the words of the help and the first steps (provisional in ADR 0033; owner approval pending) | T7.8 | GD-T7-033 to GD-T7-039 |
| Music: a composer or a licence, or none | T7.8 | Owner decision |
| A lower limit for shares that count from the first day (2% was suggested; until decided the 5% hold) | T7.7 | Owner decision |
| Whether the player may also found distributors, television channels or merchandise companies, or buy film libraries and studios | A later task | Not started |
| Final world size | T7 | Real hardware and long-run reports |
| Final difficulty, economy weights and UI | T7 | Playtest and benchmark evidence |

No earlier illustrative 70%/50% percentages, fictional screen counts or example film budgets are approved constants. Store versions of signed terms and rule parameters. Use temporary test fixtures when necessary and mark them clearly. Resolve interface/data dependencies before their consumers, tune values during development.

## 13. Testing and definition of done for every task

A task is done only when its approved scope works, acceptance tests pass, database migrations (if any) are tested, UI/API failures are handled, documentation is updated, and a reproducible commit exists. For each gameplay module, test both player and NPC where relevant. Financial invariants, capacity constraints, event ordering and save/reload consistency are release blockers, not optional polish.

| Test category | Minimum coverage |
|---|---|
| Unit | Money/rounding/overflow, RNG, bounded demand, dependencies and contract rules |
| Invariant | Balanced ledger, no overselling, no duplicated receipts, valid rights and references |
| Determinism | Same seed/commands, day vs week, save/reload parity |
| Integration | Godot bridge, transactions, migrations, career export/import |
| Scenario | Production, flop, sleeper hit, blockbuster, clash, multi-distributor, OTT expiry, rerun |
| UI | Landscape scaling, search, event pause, live statistics, accessibility, replay |
| Recovery/stress | Malformed import, interruption, disk full, long careers, low-memory devices |

## 14. Repository and task tracking

```text
the-greenlight/
  docs/
    GDD.md
    TDD.md
    DATABASE_DESIGN.md
    ROADMAP.md
    decisions/
  game/
    project.godot
    scenes/
    scripts/
    components/
    themes/
    assets/
    native/
  engine/
    include/
    src/
      domain/
      application/
      persistence/
      bridge/
    tests/
    benchmarks/
    SConstruct
  database/
    reference/schema_core.sql
    migrations/
    seed_data/
  tools/
  .github/workflows/
  README.md
  .gitignore
```

Create directories when needed; no empty scaffolding requirement. Ignore generated builds, local career databases, signing keys and caches. Track milestones T0–T7 in GitHub issues with labels `design`, `engine`, `database`, `ui`, `test`, `performance`, `platform`, `blocked`. Proposed issue format:

```markdown
## T0-01 — Pin toolchain
Goal:
Dependencies:
Implementation:
Acceptance tests:
Evidence / benchmark:
Documentation changes:
Status:
```

Use small commits such as `build: configure native extension toolchain`, `test: verify sqlite rollback`, `feat(calendar): process scheduled events`. Record design decisions with ID, status, alternatives, rationale, affected modules and revision history. Update this roadmap at milestone review rather than treating it as immutable.

## 15. Key risks and mitigation

| Risk | Mitigation / decision gate |
|---|---|
| Android native ABI or packaging problems | T0 physical-device smoke test; revisit stack if blocked |
| Large-world CPU/memory and battery use | T1 baseline; aggregation, actual workload profiling and scaling |
| Database bloat or slow queries | Indexed summaries, batch writes, retention policy and stress tests |
| Non-deterministic threading | Single authoritative writer, stable event ordering, replay tests |
| Broken economy / unfair sleeper contracts | Versioned policies, scenario tests, multi-seed balancing |
| Feature creep | T5 vertical slice first; separate T6 gates, explicit scope approval |
| Save corruption / upgrades | Atomic transactions, backups, migration and recovery tests |
| Small-screen UI usability | Functional landscape prototypes throughout, physical device tests |
| Brand and asset rights | Fictional defaults, review licenses and name clearance before release |

## 16. Immediate next actions

1. Commit the four working documents and reference schema to the repository. Keep schema validation output as reference evidence if desired.
2. Create T0 milestone and first issues: pin toolchain, create minimal Godot project, compile native extension, SQLite round trip, Windows smoke build, Android landscape smoke build, CI/docs.
3. Set up the Windows development environment and verify access to a physical Android test device. Exact toolchain versions must be checked against the chosen Godot release when installing.
4. Complete T0 before expanding into world generation or final UI. Record results, then start T1.

Suggested commit: `docs: add phased development roadmap and milestone gates`

**Status:** working draft. No calendar duration, launch date, final budget, release size or unapproved gameplay formula is committed. The next implementation task is T0, not another full gameplay design pass.
