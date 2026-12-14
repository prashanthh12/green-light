# The Greenlight — Performance Benchmark Suite

## Overview

Standalone C++20 performance benchmark infrastructure for The Greenlight simulation engine, independent of Godot and SQLite.

## Build (Windows x64)

From the x64 Native Tools Command Prompt:

```cmd
cd /d E:\GreenLight\engine\benchmarks
python -m SCons -j4
```

This builds:
- `builds/benchmarks/greenlight_benchmarks.exe` (T1.1 baseline revenue workload)
- `builds/benchmarks/greenlight_world_benchmark.exe` (T1.2 procedural entity generation)
- `builds/benchmarks/greenlight_simulation_benchmark.exe` (T1.3 / T1.3.1 autonomous studio simulation)
- `builds/benchmarks/greenlight_rng_compatibility.exe` (T1.3.2 portable RNG export/verify utility)
- `builds/benchmarks/greenlight_memory_benchmark.exe` (T1.3.2 process memory & growth profiler)
- `builds/benchmarks/greenlight_sqlite_benchmark.exe` (T1.4 SQLite insertion, query, memory, and portability benchmark)
- `builds/benchmarks/greenlight_transaction_benchmark.exe` (T1.5 SQLite transactions, concurrency, checkpoints, crash recovery, and long-term growth benchmark)
- `builds/benchmarks/greenlight_booking_benchmark.exe` (T1.6 ticket booking simulation, saturation, 7-day advance booking, memory profile, and isolated SQLite WAL+FULL parity smoke)
- `builds/benchmarks/greenlight_box_office_benchmark.exe` (T1.7 box office settlement, advance reconciliation, 1M basis-point allocations, 365d rolling growth, SQLite parity, and memory profile)
- `builds/tests/greenlight_integration_tests.exe` (T1.8 bounded single-writer async `DashboardRuntime`, pagination/sorting/filtering, native-vs-SQLite parity, concurrent WAL readers, cancellation & lifecycle tests)

To build all Windows test executables under `builds/tests/`, run SCons inside `engine/tests/{world,random,simulation,sqlite,transaction,booking,box_office,integration}`.

## Build & Run (Android ARM64 & Godot GDExtension)

```powershell
cd E:\GreenLight\engine\benchmarks
python -m SCons platform=android android_api_level=24 ndk_version=28.1.13356709 -j8
powershell -ExecutionPolicy Bypass -File E:\GreenLight\tools\android\run_native_tests.ps1 -SkipExpensiveBenchmarks

# Build Godot 4.7.2 GDExtension shared libraries (game/native/)
cd E:\GreenLight\engine
python -m SCons platform=windows arch=x86_64 target=template_debug -j8
python -m SCons platform=windows arch=x86_64 target=template_release -j8
python -m SCons platform=android arch=arm64 target=template_debug -j8
python -m SCons platform=android arch=arm64 target=template_release -j8
```

This builds all standalone ARM64 PIE executables under `builds/benchmarks/android/arm64/` (10 benchmarks + 10 test suites, including the T2 career suite `greenlight_career_tests`) using Android NDK LLVM Clang (`-std=c++20 -O2 -static-libstdc++`) and runs tests, benchmarks, bidirectional RNG/SQLite/WAL-backup verification, and memory scenarios via ADB under `/data/local/tmp/greenlight/`. Use `-SkipExpensiveBenchmarks` with `run_native_tests.ps1` for rapid regression + T1.6/T1.7/T1.8 verification without re-running the multi-minute T1.4/T1.5 Stress batch matrices.

## Run

```powershell
cd E:\GreenLight\builds\benchmarks
.\greenlight_benchmarks.exe
.\greenlight_world_benchmark.exe
.\greenlight_simulation_benchmark.exe
```

## Available Benchmarks

### T1.1 — Baseline Revenue Calculation (`greenlight_benchmarks.exe`)

- Synthetic `O(n)` ticket revenue summation over `1,000`, `10,000`, `100,000`, and `1,000,000` records.
- 3 warm-up runs, 11 measured samples, batched for small datasets, checksum verified.

### T1.2 — Procedural Entity Generation (`greenlight_world_benchmark.exe`)

- Seed: `2026`, PRNG: `std::mt19937` via `RandomEngine` with unbiased rejection sampling.
- 3 warm-up runs, 11 measured samples, batch size `1`.
- Times `World Generation + Destruction` and `World Fingerprint` (64-bit FNV-1a) separately.
- Datasets:
  - **MVP** (`1,780` entities): `5` markets, `25` studios, `200` actors, `50` directors, `500` movies, `1,000` screens.
  - **Medium** (`26,325` entities): `25` markets, `100` studios, `1,000` actors, `200` directors, `5,000` movies, `20,000` screens.
  - **Stress** (`231,695` entities): `195` markets, `500` studios, `5,000` actors, `1,000` directors, `25,000` movies, `200,000` screens.

### T1.3 — Autonomous Studio Simulation (`greenlight_simulation_benchmark.exe`)

- Seed: `2026`, `max_concurrent_productions_per_studio = 2`, `initiation_probability_percent = 15`, `min_production_cost = 500,000`, `max_production_cost = 5,000,000`, stage durations `5 / 10 / 5` days, `max_retained_events = 1024`.
- Horizons: `1`, `30`, `365` days (3 warm-up, 11 samples) and `3,650` days (1 warm-up, 5 samples) across `MVP`, `Medium`, and `Stress` worlds.
- **T1.3.1 Sustained-Activity Stress Scenarios (benchmark-only)**: `Stress` world with `2,000,000,000` synthetic starting capital per studio across `365` and `3,650` days, reporting final 30-day activity and remaining studio capital.

### T1.3.2 — Cross-Platform RNG Compatibility & Memory Profiling

- `greenlight_rng_compatibility` tests `40` `(seed, draw_count)` state/sequence vectors (`10,000` raw `uint32_t` + `2,000` bounded draws each) bidirectionally between Windows MSVC and Android NDK Clang (`--mode=export` / `--mode=verify`).
- `greenlight_memory_benchmark` profiles fresh-process resident/peak/private memory across `mvp`, `medium`, `stress-365`, `stress-sustained-3650`, and `growth` cycles.

### T1.4 — SQLite Insertion & Query Performance (`greenlight_sqlite_benchmark`)

- SQLite amalgamation `3.54.1` compiled as C, with baseline durability and integrity (`PRAGMA foreign_keys = ON`, `journal_mode = DELETE`, `synchronous = FULL`, `page_size = 4096`, `cache_size = -2000`, `38` compile options reported).
- Tests MVP (`11,780` rows), Medium (`126,325` rows), and Stress (`1,231,695` rows) across 7 tables and 9 indexes (with trailing `amount_minor` covering `idx_fin_movie_day`), validated by `26` SQLite unit/integration tests (`DB-001`–`DB-026`): `3` fresh-DB lifecycle reps (`min / median / max`), pre-indexed insertion, `20` SQL workloads (`Q01`–`Q20`) measuring unindexed (`prepare + exec`; reduced to `warmup=1, n=3` when unindexed probe `> 500 ms`), indexed (`prepare + exec`), and prepared-reuse (`execute-only`) with `EXPLAIN QUERY PLAN`, reopened-connection cold vs. warm checks, world round-trip fingerprint + C++ fixture verification (`Q01`–`Q20` C++ verified, unidx/idx parity), Q20 candidate/planner comparison (`--mode=q20-study`), 9-stage process memory profiling (`--mode=memory`), and bidirectional MVP/Stress `.db` export/verify (`--mode=export-db` / `--mode=verify-db` with `--scenario=mvp|medium|stress`).

### T1.5 — SQLite Transaction Performance (`greenlight_transaction_benchmark`)

- Reuses SQLite `3.54.1` and `SqliteConnection`/`SqliteTransaction` (`BEGIN IMMEDIATE` ... `COMMIT`), adding `sqlite_configuration` (`DELETE+FULL`, `DELETE+EXTRA`, `WAL+FULL`, `WAL+NORMAL`, explicit `sqlite3_wal_checkpoint_v2`, and atomic staged `sqlite3_backup_init`/`step`/`finish` online backup with bounded `BUSY`/`LOCKED` retries) and isolated T1.5 benchmark-only runtime tables (`tx_meta`, `tx_operation_guard`, `tx_active_production`, `tx_event_log`), validated by `26` transaction tests (`TX-001`–`TX-026`).
- Covers screened transaction batching up to `1,000,000` rows (`Original-9` vs `C4-Covering-9`), `31` incremental simulation persistence scenarios (`1d`, `30d`, `365d`, `3,650d`), concurrent `0/1/2/4`-reader integrity and per-query latency (`--mode=concurrency`), WAL checkpoint management (automatic + `PASSIVE` + controlled `TRUNCATE` + blocked-reader handling), `13` killed-child process crash recovery scenarios, `365d`/`3,650d` growth, 3-session shortlist checks (`--mode=shortlist`), process memory (`--mode=memory`), and bidirectional WAL online backup (`--mode=export-wal-backup` / `--mode=verify-wal-backup`).

### T1.6 — Ticket Booking Simulation (`greenlight_booking_benchmark`)

- Models deterministic seat-inventory ticket booking in integer simulation minutes (`MinuteClock`) with `BookingEngine`, `booking_fixture` (integer-weighted demand from market demand, lead actor popularity, and seating capacity), `booking_aggregator` (capacity-weighted movie/screen/market occupancy and hourly/daily/advance aggregates), versioned `compute_booking_fingerprint`, and isolated SQLite `bk_screening` / `bk_booking_order` parity (`WAL + FULL`), validated by `28` correctness tests (`BK-001`–`BK-028`).
- Executes Workloads **A–E** across `MVP` (`10k` req), `Medium` (`100k` req), and `Stress` (`50k` participating of `200k` screens, `200k` shows, `1M` req), Workload **F** (`100k` req saturation / sold-out behaviour), Workload **G** (`MVP-7d` and `Stress-7d` with `280k` shows / `1M` req), Workload **H** (`500`-tx SQLite WAL+FULL parity smoke), `--mode=shortlist`, and `--mode=memory` (Compact operational mode `< 128 MiB` Peak RSS + Opt-In 1M audit record measurement).

### T1.7 — Box Office Calculation (`greenlight_box_office_benchmark`)

- Consumes finalized T1.6 screening state via `BoxOfficeEngine`, `box_office_aggregator`, `box_office_fingerprint`, `checked_arithmetic` (`UInt128` 128-bit integer basis-point allocation), and isolated SQLite `bo_screening_settlement` / `bo_movie_daily` / `bo_market_daily` / `bo_movie_lifetime` parity (`WAL + FULL`), validated by `30` correctness tests (`BO-001`–`BO-030`).
- Executes Workloads **A–E** (`MVP`, `Medium`, `Stress` up to `200,000` shows), Workload **F** (7-day advance reconciliation across staged cutoffs), Workload **G** (`100k` duplicate/conflict/invalid probes), Workload **H** (`500` single-tx vs `10×50` batched-tx SQLite WAL+FULL parity), Workload **I** (`1,000,000` basis-point allocations), Workload **J** (`7d`/`30d`/`365d` rolling growth comparing `WindowedRollup` vs `RetainedGuard` across `1,460,000` shows), `--mode=shortlist`, and `--mode=memory`.

### T1.8 — Godot Dashboard Performance & Native Integration (`greenlight_integration_tests` + `game/`)

- Integrates all T1.2–T1.7 C++20 engines via `DashboardRuntime` (single dedicated worker thread, bounded pending queue `cap=16`, completed ring `cap=32` with `dropped_completed_count` overflow tracking, `512`-entry bounded dedup rollover, `state_revision` invalidation & SQLite static-fixture guards, immutable `shared_ptr` snapshots, and short-lived WAL reader connections) exposed through `GreenlightEngine` GDExtension (`game/native/greenlight.gdextension`), validated by **`21/21` C++ integration tests (`IT-001`–`IT-021`)** and **`10/10` Godot GUI integration tests (`GD-001`–`GD-010`)** across Windows x86_64 and Pixel 7 ARM64.
- Benchmarks the 9-page Blue Eclipse dashboard (`game/scenes/dashboard_benchmark.tscn`): Table Architecture A (`CONVENTIONAL`) vs. B (`PAGINATED`) vs. C (`VIRTUALIZED` `VISIBLE_POOL_ROWS = 14`), 0-child `CanvasItem` downsampled charting (`benchmark_chart.gd`), search/sort parity across `500` studios..`1,000,000` financial records, concurrent WAL reads during writes, background Stress `365d` sim / `1M` booking / `200k` BO settlement, HUD throttling (`100`–`1000 ms`), Windows `--stability-mins=1` (`144` cycles), and Android `dumpsys meminfo -d` rendering memory breakdown.
- Automated CLI flags for `Greenlight.exe`: `--auto-tests`, `--auto-bench`, `--stability-mins=N`, `--idle-probe-ms=N`, `--low-power`, `--max-fps=N`, `--stage-pause-ms=N`, `--auto-quit`, and `--t0` (switches to preserved T0 `8/8` checks); Android Release APK keyboard shortcuts: `F7` (T0), `F8` (`--auto-bench` w/ `4.5s` stage holds), `F9` (`--auto-bench`), `F10` (`--auto-tests`).

### T1.9 — Cross-Platform Financial Sort Comparison & Extended Optimization (`greenlight_financial_sort_benchmark` + `T1_9_CROSS_PLATFORM_PERFORMANCE.md`)

- Evaluates `FinRec_1M_AmtDESC` (`1,000,000` `FinancialRecord` structs) across Strategies `A` (Full `24 B` sort), `B` (`partial_sort` `16 B`), `C1` (L1 Bounded K-Heap `<=512`), `C2` (`nth_element + partial_sort` deep slices), `D` (cached sorted index), `E` (`SQLite C4-Covering-9`), `F` (Candidate `idx_fin_amount_id` — rejected for `+15.98 MB` DB growth & `+41–92%` write cost), and `G` (`DashboardRuntime` `AsyncTableQuery`).
- Extends `greenlight_integration_tests` with `IT-022`–`IT-025` (`25/25`, `187/187` native tests per platform), automatic async query routing (`should_route_query_async`), zero-copy `shared_ptr` snapshots, Android full-stage `dumpsys meminfo -d` profiling, renderer (`gl_compatibility` vs `mobile`/`forward_plus` vs `viewport`) & idle-power (`low_processor_usage_mode`) comparisons, official template ELF analysis, and 30-minute Windows & Pixel 7 mixed-workload stability soaks (`--stability-mins=30`).

## Limitations

- Synthetic workloads, provisional booking/box-office parameters, synthetic denominations (`SYN_USD`..`SYN_GBP`), and benchmark basis-point allocations only; does not represent final CineBook/distribution contracts, ticket taxes, refunds, word-of-mouth propagation, full 500-studio 10-year scale, or complete career save/load persistence.
- Process-termination crash recovery (`TerminateProcess` / `SIGKILL`) verifies SQLite atomic transaction rollback/recovery on abnormal app exit, not OS kernel crash or physical power-loss storage-cache durability.
- Integrated Godot T1.9 comparisons verified on Windows 11 (`i5-11400F` / GTX 1650) and one physical flagship Android device (`Google Pixel 7`); low-end/mid-range Android 4 GB hardware remains unverified until T5 device testing, and bare Godot `4.7.2` + Mali-G710 keeps Android idle PSS (`269.29–295.36 MiB`) above the preliminary `200 MiB` budget.
- Total RSS / Working Set / Private memory / Android PSS are OS-measured process metrics and remain distinct from estimated raw entity / allocated vector capacity bytes and on-disk `.db` / `-wal` / `-journal` file sizes.
