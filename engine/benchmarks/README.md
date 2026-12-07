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

To build all Windows test executables under `builds/tests/`, run SCons inside `engine/tests/{world,random,simulation,sqlite}`.

## Build & Run (Android ARM64)

```powershell
cd E:\GreenLight\engine\benchmarks
python -m SCons platform=android android_api_level=24 ndk_version=28.1.13356709 -j4
powershell -ExecutionPolicy Bypass -File E:\GreenLight\tools\android\run_native_tests.ps1
```

This builds all 11 standalone ARM64 PIE executables under `builds/benchmarks/android/arm64/` using Android NDK LLVM Clang (`-std=c++20 -O2 -static-libstdc++`) and runs tests, benchmarks, bidirectional RNG/SQLite verification, and memory scenarios via ADB under `/data/local/tmp/greenlight/`.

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

## Limitations

- Synthetic workloads only; does not represent full career simulation, SQLite I/O, or Godot UI overhead.
- Total RSS / Working Set / Private memory are OS-measured process metrics and remain distinct from estimated raw entity / allocated vector capacity bytes.
