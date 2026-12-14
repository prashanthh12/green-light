# T1 — Performance Benchmark Report

## Overview

Project: The Greenlight

Phase: T1 — Performance Benchmark Prototype

Status: In Progress

## Hardware Configuration

| Component | Specification |
|---|---|
| CPU | Intel Core i5-11400F |
| GPU | NVIDIA GTX 1650 |
| RAM | 16 GiB (17,038,884,864 bytes; 11th Gen Intel Core i5-11400F, 6C/12T) |
| Storage | SSD |
| Operating System | Microsoft Windows 11 Pro (10.0.26300) |
| Architecture | x86_64 |

## Software Configuration

| Tool | Version |
|---|---|
| MSVC | 19.52.37029 (x64) |
| SCons | v4.11.1.b97f32b9adab83a96af767ec1d7dc8d7a41c7c74 |
| C++ Standard | C++20 |
| Optimization | /O2 |

## T1.1 — Baseline C++ Benchmark

### Objective

Establish a reusable native benchmark runner and measure a synthetic revenue calculation workload.

### Benchmark Configuration

| Parameter | Value |
|---|---|
| Benchmark version | 0.1.0 |
| Benchmark date | December 2, 2026 |
| Workload | Synthetic revenue calculation |
| Timer | std::chrono::steady_clock |
| Warm-up executions | 3 |
| Measured samples | 11 per dataset |
| Input generation | Excluded from timing |
| Input type | uint32_t |
| Revenue accumulator | uint64_t |
| Time complexity | O(n) |
| Auxiliary space complexity | O(1) |

### Results

| Records | Min (µs) | Median (µs) | Max (µs) | Records/sec | Correctness |
|---:|---:|---:|---:|---:|---|
| 1,000 | 0.397 | 0.397 | 0.514 | 2520161290.323 | PASS |
| 10,000 | 3.912 | 4.610 | 6.560 | 2169197396.963 | PASS |
| 100,000 | 38.570 | 38.580 | 38.820 | 2592016588.906 | PASS |
| 1,000,000 | 385.600 | 385.700 | 610.400 | 2592688618.097 | PASS |

### Median Execution Time in Milliseconds

| Records | Median (ms) |
|---:|---:|
| 1,000 | 0.000397 |
| 10,000 | 0.004610 |
| 100,000 | 0.038580 |
| 1,000,000 | 0.385700 |

### Correctness Verification

| Records | Expected checksum | Result |
|---:|---:|---|
| 1,000 | 125125000 | PASS |
| 10,000 | 1251250000 | PASS |
| 100,000 | 12512500000 | PASS |
| 1,000,000 | 125125000000 | PASS |

Total workloads passed: 4/4

Correctness success rate: 100%

### Observations

#### Execution Time

The benchmark processed one million synthetic ticket sales records in a median execution time of 0.3857 milliseconds.

All four workloads completed successfully and returned their expected revenue checksums.

#### Scalability

The measured execution time increases approximately linearly with the number of records.

Increasing the dataset from 100,000 to 1,000,000 records increased median execution time by approximately 9.997 times.

The observed behaviour is consistent with O(n) time complexity.

#### Throughput

The benchmark achieved median throughputs ranging from approximately 2.16 billion to 2.60 billion records per second.

The highest measured median throughput was approximately 2.593 billion records per second for the one-million-record dataset.

#### Performance Stability

The 100,000-record workload demonstrated the lowest observed timing variation.

The one-million-record workload recorded a minimum execution time of 385.600 microseconds and a maximum execution time of 610.400 microseconds.

Further repeated executions and profiling are required to determine the causes of timing variation.

#### Performance Bottlenecks

No specific performance bottleneck has been established in the current synthetic workload.

Potential factors affecting future performance include:

- CPU cache capacity
- Memory bandwidth
- Dynamic memory allocation
- Complex entity relationships
- Database I/O
- NPC decision-making
- Godot and GDExtension communication overhead

#### Memory

The one-million-record dataset requires approximately 4 MB of raw input storage.

Actual process memory usage has not been measured.

### Limitations

- This benchmark measures synthetic arithmetic operations only.
- Full cinema simulation performance has not been established.
- SQLite operations are excluded.
- Godot rendering and UI overhead are excluded.
- Android performance has not been measured.
- Peak memory consumption has not been measured.
- Independent benchmark runs are required to verify reproducibility.

### Conclusion

The initial C++ benchmark infrastructure successfully executed all four workloads with correct results.

The measured performance establishes a preliminary Windows baseline for simple revenue calculation workloads.

The results support proceeding with more complex procedural entity generation benchmarks, but do not yet validate the performance of the complete simulation architecture.

### Acceptance Criteria

- [x] Benchmark executable compiles independently.
- [x] All four workloads execute successfully.
- [x] All correctness checks pass.
- [x] Minimum, median and maximum times are recorded.
- [x] Throughput is recorded.
- [ ] Hardware and compiler information is fully documented.
- [ ] Results are reproducible within reasonable variation across independent runs.

### T1.1 Status

Implementation: Completed

Correctness verification: Passed

Performance baseline: Recorded

Final reproducibility verification: Pending

## T1.2 — Procedural Entity Generation

### Objective

Implement reusable C++20 deterministic PRNG (`RandomEngine` wrapping `std::mt19937` with unbiased rejection sampling), domain world entity models, configuration validation, procedural generation, referential integrity validation, and deterministic 64-bit FNV-1a world fingerprinting, and benchmark generation across MVP, Medium, and Stress datasets.

### Benchmark Configuration

| Parameter | Value |
|---|---|
| Benchmark executable | `builds/benchmarks/greenlight_world_benchmark.exe` |
| Benchmark date | December 5, 2026 |
| Seed | 2026 |
| PRNG | `std::mt19937` via `RandomEngine` (unbiased rejection sampling) |
| Timer | `std::chrono::steady_clock` |
| Warm-up executions | 3 |
| Measured samples | 11 per dataset (3 independent runs) |
| Batch size | 1 |
| Timed workloads | World generation + destruction; World fingerprint (timed separately) |

### Results (3 Independent Runs, Windows x86_64)

| Dataset | Total Entities | Run 1 Gen Median (ms) | Run 2 Gen Median (ms) | Run 3 Gen Median (ms) | Run 3 Min / Max (ms) | Run 3 Throughput (entities/s) | Target | Status |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| MVP | 1,780 | 0.0671 | 0.0465 | 0.0466 | 0.0464 / 0.0497 | 38,197,424.893 | < 5 ms | PASS |
| Medium | 26,325 | 0.7141 | 0.7222 | 0.7244 | 0.7162 / 0.8305 | 36,340,419.658 | < 50 ms | PASS |
| Stress | 231,695 | 5.3576 | 5.3595 | 5.3819 | 5.3379 / 5.5975 | 43,050,781.323 | < 250 ms | PASS |

### Fingerprint Overhead & Estimated Entity Storage

| Dataset | Fingerprint Median (ms, Run 1–3) | Raw Entity Storage | Allocated Vector Capacity | World Fingerprint (Seed 2026) |
|---|---:|---:|---:|---|
| MVP | 0.0409 / 0.0409 / 0.0409 | 26,440 B (0.0264 MB) | 26,440 B (0.0264 MB) | `0x2772ee9e8f64428c` |
| Medium | 0.5568 / 0.5573 / 0.5596 | 361,000 B (0.3610 MB) | 361,000 B (0.3610 MB) | `0x49cc92420a475b31` |
| Stress | 4.6395 / 4.6423 / 4.6542 | 3,005,560 B (3.0056 MB) | 3,005,560 B (3.0056 MB) | `0xb58d88a35fd11af4` |

Note: Estimated entity storage reflects `size * sizeof(Entity)` and `capacity * sizeof(Entity)` only; it does not include allocator metadata or total process RAM usage.

### Correctness Verification

Automated suite `builds/tests/greenlight_world_tests.exe` (`WG-001` through `WG-016`): **16/16 Passed**.
T1.1 regression (`builds/benchmarks/greenlight_benchmarks.exe`): **4/4 Passed**.

### T1.2 Status

Implementation: Completed
Correctness verification: Passed (16/16)
Windows performance baseline: Recorded across 3 independent runs
Android benchmark: Pending (T1.9)

## T1.3 — Autonomous Studio Simulation

### Objective

Implement a deterministic, single-threaded autonomous cinema studio simulation prototype (`SimulationClock`, `StudioRuntime`, `ProductionProject`, talent reservations, checked integer expenses, bounded `SimulationEvent` retention, and `compute_simulation_fingerprint`) and benchmark it across 1, 30, 365, and 3,650 in-game days on MVP, Medium, and Stress worlds.

### Temporary Benchmark Parameters

| Parameter | Value |
|---|---|
| Benchmark executable | `builds/benchmarks/greenlight_simulation_benchmark.exe` |
| Seed | 2026 |
| Max concurrent productions / studio | 2 |
| Daily initiation probability | 15% |
| Synthetic production cost range | 500,000 – 5,000,000 |
| Stage durations (Pre / Shoot / Post) | 5 / 10 / 5 days |
| Max retained events | 1,024 (circular buffer) |
| Sampling (1 / 30 / 365 days) | 3 warm-up, 11 measured |
| Sampling (3,650 days) | 1 warm-up, 5 measured |

### Results (Windows x86_64)

| Dataset | Days | Min (ms) | Median (ms) | Max (ms) | Avg/day (ms) | Initiated | Completed | Target (Stress) | Status |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| MVP | 1 | 0.0015 | 0.0015 | 0.0017 | 0.0015 | 3 | 0 | — | PASS |
| MVP | 30 | 0.0189 | 0.0198 | 0.0271 | 0.0007 | 55 | 26 | — | PASS |
| MVP | 365 | 0.2296 | 0.2332 | 0.2548 | 0.0006 | 376 | 363 | — | PASS |
| MVP | 3650 | 0.5784 | 0.5891 | 0.6266 | 0.0002 | 411 | 411 | — | PASS |
| Medium | 1 | 0.0029 | 0.0030 | 0.0031 | 0.0030 | 11 | 0 | — | PASS |
| Medium | 30 | 0.0763 | 0.0966 | 0.1088 | 0.0032 | 249 | 112 | — | PASS |
| Medium | 365 | 1.0330 | 1.0881 | 1.1464 | 0.0030 | 1,682 | 1,641 | — | PASS |
| Medium | 3650 | 2.2398 | 2.2864 | 2.3391 | 0.0006 | 1,819 | 1,819 | — | PASS |
| Stress | 1 | 0.0160 | 0.0191 | 0.0209 | 0.0191 | 63 | 0 | < 10 ms | PASS |
| Stress | 30 | 0.4963 | 0.5167 | 0.5593 | 0.0172 | 1,245 | 616 | < 250 ms | PASS |
| Stress | 365 | 5.5459 | 5.8912 | 6.3443 | 0.0161 | 8,882 | 8,645 | < 3,000 ms | PASS |
| Stress | 3650 | 11.8758 | 11.9288 | 11.9463 | 0.0033 | 9,808 | 9,808 | Exploratory | PASS |

### Correctness Verification

- `builds/tests/greenlight_simulation_tests.exe` (`SIM-001`–`SIM-018`): **18/18 Passed**
- `builds/tests/greenlight_world_tests.exe` (`WG-001`–`WG-016`): **16/16 Passed**
- `builds/benchmarks/greenlight_world_benchmark.exe`: **3/3 Passed**
- `builds/benchmarks/greenlight_benchmarks.exe`: **4/4 Passed**

### T1.3 Status

Implementation: Completed
Correctness verification: Passed (18/18)
Windows performance baseline: Recorded (12/12 scenarios)
Android benchmark: Pending (T1.9)

## T1.3.1 — Simulation Engine Hardening & Validation

### RNG State Management & Serialization Design

- Preserved `std::mt19937` inside `greenlight::core::random::RandomEngine`.
- Added versioned, checksummed little-endian binary state serialization (`kStateFormatVersion = 1`, `kAlgorithmMt19937 = 1`, `2,520` bytes total):
  - `4`-byte magic (`GLRN`) + `4`-byte format version + `4`-byte algorithm ID + `4`-byte initial seed (`16`-byte header)
  - `624` × `uint32_t` little-endian canonical ISO C++ `[rand.eng.mers]` state words (`2,496` bytes)
  - `8`-byte FNV-1a 64-bit integrity checksum footer
- `restore_state()` validates exact byte length, magic header, format version, algorithm ID, FNV-1a checksum, non-all-zero state, and full stream parse before atomically committing, leaving existing state untouched on failure.
- Added `SimulationEngine::try_restore_snapshot()` with self-aliasing protection for deterministic mid-run continuation.
- Cross-platform binary state portability with Android Clang/libc++ has **not** yet been tested (verified on Windows MSVC x64 only).

### Simulation Fingerprint v2 Changes

- Bumped `kSimulationFingerprintVersion` from `1` to `2` in `simulation_fingerprint.h`.
- v2 adds: `SimulationConfig`, complete current PRNG state (`RandomEngine::state_fingerprint()`), `free_actor_count`, `free_director_count`, `event_write_cursor`, and `retained_events` (while preserving T1.2 world fingerprints unchanged).
- Note: Historical T1.3 v1 fingerprint numbers above remain preserved; v2 fingerprints reflect the complete runtime + PRNG state.

### RNG & Sustained Correctness Verification

- `builds/tests/greenlight_rng_tests.exe` (`RNG-001`–`RNG-010`): **10/10 Passed**
- `builds/tests/greenlight_sustained_tests.exe` (`SUST-001`–`SUST-008`): **8/8 Passed**
- `builds/tests/greenlight_world_tests.exe` (`WG-001`–`WG-016`): **16/16 Passed**
- `builds/tests/greenlight_simulation_tests.exe` (`SIM-001`–`SIM-018`): **18/18 Passed**

### Sustained-Activity Stress Benchmark (Benchmark-Only)

- World: Standard T1.2 Stress world (`195` markets, `500` studios, `5,000` actors, `1,000` directors, `25,000` movies, `200,000` screens), seed `2026`.
- Benchmark-only starting capital override: `2,000,000,000` per studio (`1,000,000,000,000` total across 500 studios; validated against worst-case 3,650-day requirement of `1,830,000,000`/studio and `int64_t` overflow).

| Scenario | Days | Min (ms) | Median (ms) | Max (ms) | Avg/day (ms) | Initiated | Completed | Active | Capable Studios | Remaining Capital |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Stress (Original) | 365 | 5.5700 | 5.7922 | 5.8714 | 0.0159 | 8,882 | 8,645 | 237 | — | — |
| Stress (Original) | 3650 | 11.5735 | 11.9495 | 13.3642 | 0.0033 | 9,808 | 9,808 | 0 | — | — |
| Stress-Sustained | 365 | 7.5258 | 7.9267 | 10.1371 | 0.0217 | 13,527 | 12,779 | 748 | 500/500 | 962,900,750,194 |
| Stress-Sustained | 3650 | 73.8287 | 74.0628 | 75.6419 | 0.0203 | 134,199 | 133,479 | 720 | 500/500 | 631,142,179,228 |

#### Final 30-Day Activity & Storage (Stress-Sustained)

| Scenario | Final 30d Initiated | Final 30d Completed | Final 30d Expenses | World + Runtime Storage | Fingerprint (v2) |
|---|---:|---:|---:|---:|---|
| Stress-Sustained 365d | 1,091 | 1,086 | 2,956,209,066 | 4,214,112 B (4.2141 MB) | `0x2c3b7fdba3676cb4` |
| Stress-Sustained 3650d | 1,092 | 1,110 | 2,957,282,833 | 10,936,800 B (10.9368 MB) | `0xa59225eef26e1a30` |

### Git Submodule Permission Diagnostics

- `E:\GreenLight\.git\modules\engine\third_party\godot-cpp` has normal NTFS ACLs, no read-only/hidden locks, no `.lock` files, and owner `PRASHANTH\prash`.
- Inside the agent's terminal sandbox, MSYS2/git child `chdir` into `.git/modules/...` and named object creation (`0xC0000022`) are blocked by sandbox policy.
- Outside the sandbox, `git status` and `git submodule status` succeed cleanly with `e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77 engine/third_party/godot-cpp` unchanged.

### T1.3.1 Status

Implementation: Completed
Correctness verification: Passed (52/52 across all 4 suites)
Benchmark regression: Passed (T1.1 4/4, T1.2 3/3, T1.3 + Sustained 14/14)
Android cross-platform RNG/benchmark parity: Pending (T1.9)

## T1.3.2 — Cross-Platform Validation & Memory Profiling

### Environment & Device Specifications

| Platform | Hardware / OS | Compiler / Toolchain |
|---|---|---|
| Windows x86_64 | Intel Core i5-11400F (6C/12T), 16 GiB RAM, Windows 11 Pro 10.0.26300 | MSVC `19.52.37029` (`/std:c++20 /O2`) |
| Android ARM64 | Google Pixel 7 (`panther`), Android 17 (SDK 37), `arm64-v8a`, ~7.29 GiB RAM (`MemTotal: 7,647,536 kB`) | Android NDK `28.1.13356709` LLVM Clang `19.0.0` (`--target=aarch64-linux-android24 -march=armv8-a -std=c++20 -O2 -fPIE -pie -static-libstdc++`) |

### Cross-Platform Correctness & Determinism

- **World & Simulation Correctness Suites**: `16/16` (`WG`), `10/10` (`RNG`), `18/18` (`SIM`), `8/8` (`SUST`) = **52/52 Passed** on both Windows x86_64 and Pixel 7 Android ARM64.
- **T1.2 World Fingerprints (Seed `2026`, identical on Windows & Android)**:
  - MVP (`1,780` entities): `0x2772ee9e8f64428c`
  - Medium (`26,325` entities): `0x49cc92420a475b31`
  - Stress (`231,695` entities): `0xb58d88a35fd11af4`
- **T1.3 / T1.3.1 Simulation Fingerprints (v2, all 14 scenarios identical on Windows & Android)**:
  - MVP 1d/30d/365d/3650d: `0x36ae1591f3a44310`, `0x99c007b7d117a2c8`, `0x086c6e8f7670dbe6`, `0xda0734474cf8ad04`
  - Medium 1d/30d/365d/3650d: `0xa520db278d56286c`, `0x4ec1b3395b10e763`, `0xf0a70ad8dc38720b`, `0x59b4a61021e512f7`
  - Stress 1d/30d/365d/3650d: `0xdd5d128d26d2cfb1`, `0x79a4ee639c42e54d`, `0x1c29ffbfe3d965d1`, `0xa839d96c56b36867`
  - Stress-Sustained 365d/3650d: `0x2c3b7fdba3676cb4`, `0xa59225eef26e1a30`

### Bidirectional RNG State Portability (`RandomEngine` Format v1)

- Tested seeds `{0, 1, 2026, 2027, 4294967295}` × draw counts `{0, 1, 623, 624, 625, 1000, 10000, 100000}` (`40` vectors × `10,000` raw `uint32_t` + `1,000` `int64_t` bounded + `1,000` `uint32_t` bounded draws) plus malformed/version rejection and day-30→day-90 simulation continuation:
  - **Windows → Android**: **40/40 vectors + continuation PASSED** (exit code `0`)
  - **Android → Windows**: **40/40 vectors + continuation PASSED** (exit code `0`)

### Native Benchmark Comparison (Windows vs. Pixel 7 Android ARM64)

| Benchmark | Workload | Windows Median | Android Median | Status |
|---|---|---:|---:|---|
| T1.1 Revenue | 1,000,000 records | 0.3857 ms | 0.2374 ms | PASS |
| T1.2 World Gen | MVP (1,780) | 0.0468 ms | 0.0611 ms | PASS |
| T1.2 World Gen | Medium (26,325) | 0.7090 ms | 0.8353 ms | PASS |
| T1.2 World Gen | Stress (231,695) | 5.5694 ms | 5.4926 ms | PASS |
| T1.3 Simulation | Stress 365d | 5.9239 ms | 4.2407 ms | PASS |
| T1.3 Simulation | Stress 3650d | 12.0731 ms | 8.2882 ms | PASS |
| T1.3.1 Sustained | Stress-Sustained 365d | 7.7633 ms | 5.3868 ms | PASS |
| T1.3.1 Sustained | Stress-Sustained 3650d | 77.1908 ms | 63.0011 ms | PASS |

### Process Memory Measurements (Fresh Processes, Live State vs. Storage Estimates)

- Windows uses `GetProcessMemoryInfo` (`WorkingSetSize`, `PeakWorkingSetSize`, `PrivateUsage`); Android uses `/proc/self/status` (`VmRSS`, `VmHWM`, `RssAnon`) and `getrusage(RUSAGE_SELF).ru_maxrss`.
- Note: `std::vector` capacity estimates differ between MSVC (1.5× growth) and LLVM libc++ (2× growth), e.g., `7.931 MB` vs `14.869 MB` runtime capacity on 3650d sustained Stress, while actual process RSS remains ~14.5–15.4 MB on both platforms.
- **Sampling Stages for Windows `PrivateUsage` & Android `RssAnon`**:
  Every fresh-process lifecycle run samples all 6 stages synchronously: `(1) Startup baseline`, `(2) World generated (live)`, `(3) Simulation initialized (live)`, `(4) 365-day simulation completed (live)`, `(5) 3650-day simulation completed (live, where applicable)`, and `(6) After simulation & world destruction`.
  - **MVP (3650d)**: Windows `PrivateUsage` `0.523 → 0.547 → 0.602 → 0.672 → 0.672 → 0.527 MiB`; Android `RssAnon` `0.555 → 0.555 → 0.555 → 0.766 → 0.766 → 0.766 MiB`.
  - **Medium (3650d)**: Windows `PrivateUsage` `0.465 → 0.816 → 0.891 → 1.215 → 1.215 → 1.215 MiB`; Android `RssAnon` `0.559 → 0.887 → 0.887 → 1.230 → 1.230 → 0.898 MiB`.
  - **Stress (365d)**: Windows `PrivateUsage` `0.477 → 3.355 → 3.559 → 4.754 → (n/a) → 1.145 MiB`; Android `RssAnon` `0.555 → 3.477 → 3.734 → 4.367 → (n/a) → 1.012 MiB`.
  - **Stress-Sustained (3650d)**: Windows `PrivateUsage` `0.480 → 3.949 → 3.953 → 6.207 → 11.992 → 1.352 MiB`; Android `RssAnon` `0.555 → 3.527 → 3.746 → 4.379 → 10.941 → 1.023 MiB`.
  *(Note: On Windows, `PrivateUsage` reflects committed virtual pages and can remain retained by the CRT heap after `free`/destruction; on Android, `RssAnon` reflects resident anonymous pages.)*

| Scenario (Peak Live / Post-Destroy) | Est. World + Runtime Capacity | Windows RSS → Post-Destroy (Peak) | Android VmRSS → Post-Destroy (Peak) |
|---|---:|---:|---:|
| MVP (3650d) | 0.101–0.103 MB | 4.198 MB → 4.051 MB (Peak 4.198 MB) | 3.875 MB → 3.875 MB (Peak 3.875 MB) |
| Medium (3650d) | 0.546–0.566 MB | 4.329 MB → 3.637 MB (Peak 4.329 MB) | 4.375 MB → 4.026 MB (Peak 4.375 MB) |
| Stress (365d) | 3.874–4.112 MB | 8.053 MB → 3.674 MB (Peak 8.053 MB) | 7.709 MB → 4.190 MB (Peak 7.971 MB) |
| Stress-Sustained (3650d) | 10.937 (Win) / 17.875 MB (And) | 15.368 MB → 3.678 MB (Peak 18.178 MB) | 14.537 MB → 4.137 MB (Peak 21.828 MB) |

- **Repeated-Cycle Growth Test (`--scenario=growth`)**: Zero unbounded memory growth observed across 20 Medium world cycles, 20 Medium 30-day simulation cycles, and 5 Stress world cycles on both Windows (`3.863` / `4.014` / `4.530 MB` steady) and Android (`3.744` / `4.280` / `4.284 MB` steady).

### Godot Application Memory Smoke Test (T0 Foundation Apps Only)

*Note: These measure the existing T0 technical foundation Godot apps (`com.greenlight.game` / `Greenlight.exe`), which do not yet link or execute the new T1.2/T1.3 simulation modules. Standalone native benchmark memory (`<= 21.83 MB` peak RSS) is strictly distinct from complete Godot application memory. Complete cross-platform career persistence is not implemented yet.*
- **Windows Release (`builds/windows/release/Greenlight.exe`)**: Working Set `149,786,624 B` (`142.85 MiB`), Peak Working Set `149,786,624 B`, Private `165,441,536 B` (`157.78 MiB`).
- **Android APK (`com.greenlight.game`, `dumpsys meminfo -d`)**: Native Heap `57,960 KB` PSS (`59,296 KB` RSS), Graphics `123,368 KB` PSS/RSS (`~120.48 MiB`), Total PSS `267,115 KB` (`260.85 MiB`), Total RSS `372,148 KB` (`363.43 MiB`).

### Technical Investigation Item for T1.8 / T1.9 — Android Godot Idle Memory Budget

The existing Android T0 foundation APK reported `260.85 MiB` Total PSS (`363.43 MiB` Total RSS, `~120.48 MiB` Graphics PSS), which exceeds the preliminary `200 MiB` idle memory budget. Renderer and Godot configuration are preserved unchanged during T1.3.2; investigate during **T1.8 / T1.9**:
- Debug versus release application memory (`builds/android/debug` vs release export).
- Rendering configuration (`gl_compatibility` / ANGLE / driver allocations).
- Graphics allocations (`EGL mtrack` `72,548 KB` + `GL mtrack` `50,820 KB`).
- Framebuffer resolution and stretch/scaling settings.
- Idle application memory vs integrated simulation memory.
- Long-running application memory stability.

### T1.3.2 Status

Implementation: Completed (Windows x86_64 MSVC & Google Pixel 7 Android ARM64)
Cross-platform RNG compatibility: Verified (`40/40` bidirectional)
Cross-platform career persistence: Not yet implemented (scoped to T1.4 / T2.1)

### Reproduction Commands

```powershell
# Build & run Windows
cmd /c 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cd /d E:\GreenLight\engine\benchmarks && python -m SCons -j4'
# Build & run Android ARM64
cd E:\GreenLight\engine\benchmarks
python -m SCons platform=android -j4
powershell -ExecutionPolicy Bypass -File E:\GreenLight\tools\android\run_native_tests.ps1
```

## T1.4 — SQLite Insertion and Query Performance

### Database Configuration & Version

| Parameter | Windows x86_64 (`msvc-1952`) | Android ARM64 (`clang-19.0.0`) |
|---|---|---|
| SQLite Version | `3.54.1` (amalgamation `sqlite3.c`) | `3.54.1` (amalgamation `sqlite3.c`) |
| Storage | Isolated on-disk temporary `.db` files | Isolated on-disk temporary `.db` files |
| `PRAGMA foreign_keys` | `1` (`ON`) | `1` (`ON`) |
| `PRAGMA journal_mode` | `delete` (`DELETE`) | `delete` (`DELETE`) |
| `PRAGMA synchronous` | `2` (`FULL`) | `2` (`FULL`) |
| `PRAGMA page_size` / `cache_size` | `4096` / `-2000` | `4096` / `-2000` |
| Effective `page_count` (MVP / Med / Stress) | `63` / `622` / `6301` | `63` / `622` / `6301` |
| Notable Compile Options (`38` active) | `ATOMIC_INTRINSICS=0`, `MUTEX_W32`, `TEMP_STORE=1`, `THREADSAFE=1` | `ATOMIC_INTRINSICS=1`, `MUTEX_PTHREADS`, `TEMP_STORE=1`, `THREADSAFE=1` |
| Transactions | Explicit `BEGIN IMMEDIATE` ... `COMMIT` per bulk batch | Explicit `BEGIN IMMEDIATE` ... `COMMIT` per bulk batch |
| Statements | Parameterized `sqlite3_prepare_v2` with checked integer extraction | Parameterized `sqlite3_prepare_v2` with checked integer extraction |

### Schema Notes & Benchmark Methodology

- **Schema Deviation Documented**: `financial_record` includes `movie_id INTEGER NOT NULL REFERENCES movie(id)` (alongside `studio_id REFERENCES studio(id)`) to model movie-level financial attribution required by `Q09`, `Q11`, `Q12`, and `Q20` with strict foreign-key integrity.
- **Lifecycle Timings**: Each dataset executes `3` fresh-DB repetitions capturing `min / median / max` timings for schema creation, full DB init, world bulk insertion, financial bulk insertion, post-load secondary index creation (`9` indexes), and full world retrieval, plus a separate **pre-indexed bulk insertion** run (secondary indexes created prior to inserting rows).
- **Sampling & Reduced Sampling Methodology**: All `20` SQL workloads (`Q01`–`Q20`) measure:
  - Unindexed `prepare + execute` median (`warmup=3, n=11`; reduced automatically to `warmup=1, n=3` when a single unindexed probe exceeds `500 ms` — applied on Stress `Q12` and Stress `Q20` to keep full benchmark execution bounded without sacrificing precision on multi-hundred-millisecond scans).
  - Indexed `prepare + execute` median (`warmup=3`, `n=11`).
  - Indexed **prepared-statement reuse (`execute-only`)** (`sqlite3_reset` + rebind + `step`, `warmup=3`, `n=11`).
  - **Reopened-connection** cold first call vs. warm median (`warmup=1`, `n=5`) on `Q08`, `Q12`, `Q13`, `Q15`, `Q19`, `Q20`.
  - In `--mode=q20-study`, Q20 candidate plans used `warmup=1, n=5` (`n=3` when `probe > 1000 ms`) and `Q01`–`Q19` regression sweeps used `warmup=1, n=5`.
- **Correctness Scope**: `verify_queries_against_cpp_fixture` verifies all `20` queries (`Q01`–`Q20`) against independent C++ computations; unindexed vs. indexed row count, FNV-1a result hash, and aggregate sum parity are enforced on all `20` queries (`DB-018`, `DB-022`), while `DB-019` and `DB-026` also verify logical C++ oracle correctness independently of `EXPLAIN QUERY PLAN` wording (treating covering-index `EXPLAIN` checks as SQLite 3.54.1 planner regression checks).

### Q20 Stress Investigation (Pre-Mitigation Historical Diagnosis & Candidate Evaluation)

In the initial 9-index baseline (`CREATE INDEX idx_fin_movie_day ON financial_record(movie_id, record_day, id)`), Stress `Q20` (`SELECT movie_id, COUNT(*), COALESCE(SUM(amount_minor), 0) AS total FROM financial_record GROUP BY movie_id ORDER BY total DESC, movie_id ASC LIMIT 100;`) regressed severely on indexed databases (`5593.139 ms` in initial Windows S2 and `1666.325 ms` on Android vs. `550.976 ms` / `457.646 ms` unindexed) because SQLite selected `SCAN financial_record USING INDEX idx_fin_movie_day | USE TEMP B-TREE FOR ORDER BY` to elide the `GROUP BY` temp B-tree, triggering ~`1,000,000` random non-covering table-heap rowid lookups across `25,000` distinct movies (`sqlite_stat1: financial_record | idx_fin_movie_day | 1000000 40 1 1`).

Controlled candidate comparison on identical Stress (`1,231,695` rows) fixture databases (historical pre-mitigation comparison run):

| Candidate Configuration | Post-Idx Size | Pre-Idx Fin Insert (Win / And) | Win Q20 (ms) | And Q20 (ms) | `EXPLAIN QUERY PLAN` / Trade-off |
|---|---|---|---:|---:|---|
| **C0: Unindexed baseline** | 25.8089 MB | — | 1028.208 | 421.363 | `SCAN financial_record \| USE TEMP B-TREE FOR GROUP BY \| USE TEMP B-TREE FOR ORDER BY` |
| **C1: Original 9 indexes** | 65.4746 MB | 42.61 s / 10.21 s | 8833.578 | 1620.129 | `SCAN USING INDEX idx_fin_movie_day` (~1M random heap lookups) |
| **C2: Original + `ANALYZE`** | 65.4746 MB | 42.61 s / 10.21 s | 7733.697 | 1674.631 | `sqlite_stat1` (`1000000 40 1 1`) still keeps `SCAN USING INDEX idx_fin_movie_day` |
| **C3: Original + `NOT INDEXED`** | 65.4746 MB | 42.61 s / 10.21 s | 879.305 | 455.898 | `SCAN financial_record` fallback (`0 B` storage, `0 ms` insert overhead, `> 250 ms`) |
| **C4: Extended `idx_fin_movie_day(..., amount_minor)`** | 69.4764 MB | 46.65 s / 11.06 s | 142.863 (`138.768` ANALYZE) | 89.000 (`88.931` ANALYZE) | **`COVERING INDEX idx_fin_movie_day`**: `+6.1%` size (`+4.00 MB`), `+8.3%–9.5%` fin insert; also accelerates `Q11`, `Q12` (`15.7→1.55 ms` Win, `4.75→0.76 ms` And), `Q19` |
| **C5: Extra `idx_fin_movie_amount(movie_id, amount_minor)`** | 80.4864 MB | 71.44 s / 15.67 s | 98.505 | 87.387 | `COVERING INDEX idx_fin_movie_amount`: excessive `+15.01 MB` size & `+53%–68%` insert overhead |

- **Adopted Mitigation (`C4`)**: Extended existing `idx_fin_movie_day` with trailing `amount_minor` -> `(movie_id, record_day, id, amount_minor)`. This preserves `Q09` sort order, keeps total secondary index count unchanged (`9` indexes), accelerates four workloads (`Q11`, `Q12`, `Q19`, `Q20`) below `250 ms` on both platforms with exact hash parity (`0x448b60c0b9b90a94`), and avoids adding a redundant `10th` index. (`NOT INDEXED` remains documented as a zero-storage query-specific fallback if write amplification becomes dominant later.)

### Final Insertion, Index Creation & File Size Results (3 Fresh-DB Reps Median, Post-Mitigation)

| Platform & Dataset | Rows (World + Fin) | Schema Init (ms) | World Insert (ms) | Fin Insert (ms) | Pre-Idx World (ms) | Pre-Idx Fin (ms) | Index Creation (ms) | Retrieval (ms) | Size Pre / Post Idx |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **Windows MVP** | 11,780 | 29.647 (28.863–37.308) | 5.967 (5.425–6.537) | 16.511 (16.192–19.227) | 8.622 | 42.839 | 55.791 (50.938–57.712) | 2.297 (2.236–2.929) | 0.2580 / 0.6799 MB |
| **Windows Medium** | 126,325 | 41.093 (32.612–52.581) | 27.022 (26.456–68.426) | 131.793 (131.659–154.605) | 89.962 | 1355.947 | 243.398 (222.589–315.709) | 12.234 (9.983–15.144) | 2.5477 / 6.8567 MB |
| **Windows Stress** | 1,231,695 | 47.508 (36.640–66.307) | 306.899 (296.452–566.398) | 5012.394 (4855.361–5051.787) | 695.279 | 33252.472 | 3279.679 (2561.011–3661.955) | 114.652 (99.785–115.060) | 25.8089 / 69.4764 MB |
| **Android MVP** | 11,780 | 58.893 (27.352–74.797) | 10.452 (9.355–27.884) | 43.753 (41.904–54.409) | 9.921 | 46.103 | 77.197 (52.416–109.574) | 2.064 (0.590–2.746) | 0.2580 / 0.6799 MB |
| **Android Medium** | 126,325 | 18.283 (17.987–37.880) | 24.309 (22.338–40.911) | 126.284 (119.387–145.091) | 52.342 | 398.647 | 153.439 (147.615–156.805) | 7.570 (7.462–7.625) | 2.5477 / 6.8567 MB |
| **Android Stress** | 1,231,695 | 24.073 (21.803–26.455) | 171.726 (166.731–172.302) | 1565.132 (1563.122–1572.184) | 430.014 | 10976.450 | 1516.392 (1508.947–1675.937) | 63.894 (63.401–66.470) | 25.8089 / 69.4764 MB |

> Creating secondary indexes **before** inserting `1,000,000` Stress financial rows increased insertion cost by `~6.6×` on Windows (`33.25 s` vs. `5.01 s` unindexed) and `~7.0×` on Android (`10.98 s` vs. `1.57 s`), confirming post-load index creation for bulk world setup. *(Historical pre-mitigation `65.4746 MB` sessions Windows S1 `3.20 s` / S2 `4.26 s` unindexed fin insert and Android `1.59 s` matched all world fingerprints `0x2772ee9e8f64428c`, `0x49cc92420a475b31`, `0xb58d88a35fd11af4`.)*

### Final Query Workloads `Q01`–`Q20` (Stress, 1,231,695 Rows, Post-Mitigation)

| Query | Description | Rows | Win Unidx (ms) | Win Idx (ms) | Win Reuse (ms) | Win Speedup | Android Unidx (ms) | Android Idx (ms) | Android Reuse (ms) | Android Speedup |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Q01 | Studios by market | 2 | 0.837 | 0.260 | 0.232 | 3.23× | 0.032 | 0.014 | 0.007 | 2.24× |
| Q02 | Top popular actors in market | 19 | 1.548 | 0.323 | 0.315 | 4.79× | 0.247 | 0.023 | 0.013 | 10.68× |
| Q03 | Top skilled directors in market | 4 | 1.016 | 0.299 | 0.234 | 3.40× | 0.083 | 0.018 | 0.008 | 4.62× |
| Q04 | Studio movies (`year >= 2010`) | 26 | 2.057 | 0.287 | 0.240 | 7.18× | 0.990 | 0.028 | 0.017 | 35.73× |
| Q05 | Actor filmography | 4 | 2.930 | 0.255 | 0.232 | 11.50× | 0.945 | 0.017 | 0.008 | 56.62× |
| Q06 | Director filmography | 27 | 1.317 | 0.314 | 0.247 | 4.20× | 0.955 | 0.025 | 0.016 | 38.47× |
| Q07 | Screens in market (`cap >= 200`) | 699 | 11.973 | 0.477 | 0.468 | 25.08× | 8.693 | 0.229 | 0.209 | 37.93× |
| Q08 | Studio financials (day window) | 100 | 107.242 | 0.321 | 0.285 | 334.19× | 46.651 | 0.065 | 0.051 | 722.89× |
| Q09 | Movie financials by day | 37 | 85.797 | 0.307 | 0.254 | 279.01× | 44.401 | 0.033 | 0.023 | 1364.01× |
| Q10 | Studio financial aggregate | 1 | 77.424 | 12.082 | 11.975 | 6.41× | 46.316 | 3.514 | 3.573 | 13.18× |
| Q11 | Movie financial aggregate | 1 | 68.468 | 0.251 | 0.226 | 272.67× | 44.559 | 0.013 | 0.009 | 3390.34× |
| Q12 | 5-table market movie + fin join | 50 | 9167.042 | 1.030 | 0.943 | 8900.91× | 2752.529 | 0.745 | 0.687 | 3692.88× |
| Q13 | Studio primary-key lookup | 1 | 0.322 | 0.239 | 0.233 | 1.35× | 0.009 | 0.009 | 0.006 | 1.00× |
| Q14 | Complete studio filmography | 38 | 1.333 | 0.277 | 0.243 | 4.82× | 0.996 | 0.030 | 0.020 | 33.34× |
| Q15 | Global top 100 actors | 100 | 0.788 | 0.812 | 0.785 | 0.97× | 0.510 | 0.513 | 0.518 | 0.99× |
| Q16 | Top 100 studios by cash | 100 | 0.373 | 0.370 | 0.349 | 1.01× | 0.143 | 0.149 | 0.137 | 0.96× |
| Q17 | Cinema capacity by market | 195 | 101.147 | 18.996 | 23.691 | 5.32× | 72.846 | 15.113 | 15.190 | 4.82× |
| Q18 | Paginated movie retrieval (`LIMIT/OFFSET`) | 50 | 2.255 | 3.569 | 2.476 | 0.63× | 1.889 | 1.867 | 1.837 | 1.01× |
| Q19 | Global financial count & total | 1 | 76.566 | 76.097 | 73.920 | 1.01× | 55.939 | 54.319 | 53.763 | 1.03× |
| Q20 | Per-movie aggregate (`GROUP BY movie_id`) | 100 | 618.260 | 117.196 | 150.881 | 5.28× | 446.790 | 88.240 | 88.377 | 5.06× |

> **Reopened-Connection Cold vs. Warm (Stress, Windows / Android):** `Q08` (`1.886→0.326 ms` / `0.534→0.067 ms`), `Q12` (`2.228→1.089 ms` / `1.278→0.806 ms`), `Q13` (`0.277→0.365 ms` / `0.026→0.009 ms`), `Q15` (`0.933→0.801 ms` / `0.560→0.541 ms`), `Q19` (`75.461→93.910 ms` / `55.325→54.751 ms`), `Q20` (`134.863→115.835 ms` / `88.777→89.034 ms`).

### Actual Process Memory During SQLite Operations (Fresh Processes)

| Platform & Dataset | Startup RSS | Post-Fixture RSS | Post-Fin Insert RSS | Post-Index RSS | Post-Retrieval RSS | Post-Close RSS | Peak RSS | Peak Private (at Peak) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Windows MVP** | 3.547 MiB | 3.934 MiB | 5.145 MiB | 6.145 MiB | 5.770 MiB | 4.707 MiB | 6.156 MiB | 2.414 MiB |
| **Windows Medium** | 3.543 MiB | 6.996 MiB | 10.121 MiB | 10.758 MiB | 10.980 MiB | 4.895 MiB | 12.793 MiB | 7.297 MiB |
| **Windows Stress** | 3.547 MiB | 36.988 MiB | 40.113 MiB | 41.055 MiB | 43.469 MiB | 5.094 MiB | 44.301 MiB | 39.738 MiB |
| **Android MVP** | 3.082 MiB | 4.211 MiB | 5.418 MiB | 6.070 MiB | 6.070 MiB | 5.727 MiB | 6.273 MiB | 2.004 MiB |
| **Android Medium** | 3.094 MiB | 7.305 MiB | 10.379 MiB | 10.574 MiB | 11.020 MiB | 5.281 MiB | 12.523 MiB | 6.941 MiB |
| **Android Stress** | 3.070 MiB | 37.160 MiB | 40.348 MiB | 40.641 MiB | 43.695 MiB | 5.484 MiB | 44.207 MiB | 39.578 MiB |

*(OS Peak RSS / Working Set / Private metrics remain clearly separated from C++ `World` vector capacity `0.0264 / 0.3610 / 3.0056 MB` and on-disk SQLite file sizes `0.6799 / 6.8567 / 69.4764 MB`.)*

### Correctness, Portability & Regression Verification

- **Database Correctness Tests (`DB-001`–`DB-026`)**: **26/26 Passed** on Windows x86_64 and **26/26 Passed** on Google Pixel 7 Android ARM64 (`78` correctness tests per platform).
- **Bidirectional Cross-Platform `.db` Portability (`DELETE` mode, closed, no orphan `-journal`)**:
  - **Windows → Android & Android → Windows MVP** (`679,936 B`): `entities=1780`, `fin_rows=10000`, `fin_sum=5041876052`, `fp=0x2772ee9e8f64428c`, `qhash=0xb5b0faa0d8599a7` — **EXACT MATCH**.
  - **Windows → Android & Android → Windows Stress** (`69,476,352 B`): `entities=231695`, `fin_rows=1000000`, `fin_sum=500510814952`, `fp=0xb58d88a35fd11af4`, `qhash=0x7dafaed7e4ee1261` — **EXACT MATCH**.
- **Full Regressions (Windows & Android)**: `WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`, `T1.1 4/4`, `T1.2 3/3`, `T1.3+SUST 14/14`, bidirectional `RNG compat 40/40`, `Memory growth PASS`.

### T1.4 Status

Implementation: Completed (`Windows x86_64 MSVC & Google Pixel 7 Android ARM64`)
Database & Query Verification: Passed (`26/26` tests, `3/3` datasets, `Q01`–`Q20` verified on both platforms)
Q20 Investigation & Mitigation: Completed (`idx_fin_movie_day` extended to `(movie_id, record_day, id, amount_minor)`)
Bidirectional `.db` Portability (MVP & Stress): Passed (`fp`, `fin_sum`, and `qhash` identical Windows ↔ Android)
Process Memory Profiling: Passed (`3/3` Windows + `3/3` Android SQLite scenarios)

## T1.5 — SQLite Transaction Performance

### Objective & Architecture Preservation

Evaluate commit strategies, batching trade-offs, durability modes (`DELETE+FULL`, `DELETE+EXTRA`, `WAL+FULL`, `WAL+NORMAL`), multi-reader concurrency, WAL checkpointing, interrupted-process crash recovery, WAL online backup portability, long-term database growth (`365d` and `3,650d`), and `Original-9` vs. `C4-Covering-9` write amplification on **Windows x86_64 MSVC (`19.52`)** and **Google Pixel 7 Android ARM64 (`Clang 19.0.0`)** while preserving C++20, SQLite amalgamation `3.54.1` (`38` compile options), `SqliteConnection`/`SqliteTransaction` (`BEGIN IMMEDIATE`), and the T1.4 baseline schema.

### Benchmark-Only Isolated Schema & Configuration Module

- **Reusable Production Utility**: [`engine/src/persistence/sqlite/sqlite_configuration.{h,cpp}`](file:///E:/GreenLight/engine/src/persistence/sqlite/sqlite_configuration.h) implements `SqliteDatabaseConfig`, `EffectiveSqliteConfig`, `WalCheckpointResult`, `apply_sqlite_configuration()`, `read_effective_sqlite_configuration()`, `run_wal_checkpoint()`, and `backup_sqlite_database()` (`sqlite3_backup_init/step/finish`).
- **T1.5 Isolated Runtime Fixture Tables (Benchmark-Only)**: Added alongside T1.4's 7 schema tables in [`transaction_fixture.{h,cpp}`](file:///E:/GreenLight/engine/src/persistence/benchmark/transaction/transaction_fixture.h): `tx_meta` (singleton counter/day state), `tx_operation_guard` (idempotency guard), `tx_active_production` (upserted active production rows), and `tx_event_log` (append-only event rows), plus `idx_tx_active_studio` and `idx_tx_event_day`. Financial rules use benchmark-only synthetic bounds (`min_studio_cash = 2,000,000,000` where sustained balances are tested, and positive net revenue deltas in `execute_sustained_daily_persistence()` to avoid cash exhaustion over `3,650` days).

### Effective Configuration Matrix (Verified via PRAGMA Queries)

| Mode | `journal_mode` | `synchronous` | `foreign_keys` | `page_size` | `cache_size` | `busy_timeout` | `wal_autocheckpoint` |
|---|---|---|---|---:|---:|---:|---:|
| `DELETE+FULL` | `delete` | `2` (`FULL`) | `1` | `4096` | `-2000` | `5000 ms` | `1000` |
| `DELETE+EXTRA` | `delete` | `3` (`EXTRA`) | `1` | `4096` | `-2000` | `5000 ms` | `1000` |
| `WAL+FULL` | `wal` | `2` (`FULL`) | `1` | `4096` | `-2000` | `5000 ms` | `1000` |
| `WAL+NORMAL` | `wal` | `1` (`NORMAL`) | `1` | `4096` | `-2000` | `5000 ms` | `1000` |

### Transaction Batching Screening & `Original-9` vs. `C4-Covering-9` Write Overhead

> **Intentional Screening Skips**: `DELETE+FULL` / `DELETE+EXTRA` at `10,000 × batch=1` were skipped (prohibitive ~`10,000` synchronous directory fsyncs per repetition) and screened at `1,000 × batch=1` instead; `Medium (100,000) × batch in {1, 10}`, `DELETE+EXTRA` at `100,000 × batch=100`, and `Stress (1,000,000) × batch <= 1,000` (plus `DELETE+FULL` at `batch <= 10,000`) were skipped to avoid multi-hour rollback-journal write amplification while still bounding full `1,000,000`-row behavior cleanly.

| Dataset / Batch / Index Profile | Config | Win Median (ms) | Win Commit Med/p95 (ms) | Win Rate (rows/s) | Android Median (ms) | Android Commit Med/p95 (ms) | And Rate (rows/s) | DB / Sidecar Peak |
|---|---|---:|---:|---:|---:|---:|---:|---|
| `1k × batch=1` (`C4-Covering-9`) | `DELETE+FULL` | 6,374.578 | 3.768 / 6.236 | 157 | 15,728.522 | 13.970 / 16.517 | 64 | 0.188 / 0.000 MB |
| `1k × batch=1` (`C4-Covering-9`) | `DELETE+EXTRA` | 4,970.816 | 3.289 / 4.150 | 201 | 23,033.854 | 9.385 / 22.733 | 43 | 0.188 / 0.000 MB |
| `10k × batch=1` (`C4-Covering-9`) | `WAL+FULL` | 8,490.117 | 0.712 / 0.930 | 1,178 | 3,524.473 | 0.180 / 0.584 | 2,837 | 0.709 / 4.137 MB |
| `10k × batch=1` (`C4-Covering-9`) | `WAL+NORMAL` | 1,112.620 | 0.073 / 0.180 | 8,988 | 1,076.798 | 0.029 / 0.067 | 9,287 | 0.709 / 4.137 MB |
| `100k × batch=1,000` (`C4-Covering-9`) | `DELETE+FULL` | 7,668.163 | 32.293 / 105.528 | 13,041 | 3,771.144 | 14.673 / 20.907 | 26,517 | 6.414 / 0.000 MB |
| `100k × batch=1,000` (`C4-Covering-9`) | `WAL+FULL` | 3,207.070 | 14.262 / 77.404 | 31,181 | 2,285.291 | 12.795 / 34.721 | 43,758 | 6.414 / 7.375 MB |
| `100k × batch=1,000` (`C4-Covering-9`) | `WAL+NORMAL` | 3,658.187 | 8.131 / 100.312 | 27,336 | 2,220.861 | 4.840 / 48.259 | 45,028 | 6.414 / 7.375 MB |
| `1M × batch=100,000` (`C4-Covering-9`) | `DELETE+FULL` | 31,834.531 | 240.400 / 484.252 | 31,412 | 12,014.820 | 87.842 / 145.109 | 83,231 | 64.279 / 0.000 MB |
| `1M × batch=100,000` (`C4-Covering-9`) | `WAL+FULL` | 48,204.078 | 608.890 / 1,136.450 | 20,745 | 15,006.283 | 239.721 / 371.054 | 66,639 | 64.279 / 45.077 MB |
| `1M × batch=100,000` (`C4-Covering-9`) | `WAL+NORMAL` | 45,848.521 | 607.578 / 1,057.727 | 21,811 | 17,917.707 | 276.853 / 362.100 | 55,811 | 64.279 / 45.077 MB |
| `1M × batch=100,000` (`Original-9`) | `DELETE+FULL` | 30,636.975 | 246.620 / 346.525 | 32,640 | 15,754.610 | 99.014 / 121.971 | 63,473 | 59.654 / 0.000 MB |
| `1M × batch=100,000` (`Original-9`) | `WAL+FULL` | 31,703.257 | 439.812 / 720.239 | 31,543 | 18,779.256 | 218.721 / 348.124 | 53,250 | 59.654 / 40.425 MB |

- **`C4-Covering-9` Write/Size Overhead**: On `1,000,000` Stress rows, extending `idx_fin_movie_day` adds `+4.625 MB` (`64.279` vs `59.654 MB`, `+7.75%`); on `WAL+FULL batch=10,000`, total median insertion is `81.83 s` vs. `69.43 s` on Windows (`+17.9%`) and `37.69 s` vs. `37.57 s` on Android (`+0.3%`).

### Incremental Simulation Persistence (Complete 31-Scenario Matrix & Shortlist Sessions)

> **Count & Omission Disclosure**: Section 8 executes **31 measured scenarios** per platform (recounted cleanly from `31` output scenarios; no scenarios were lost). Intentionally omitted combinations include `Medium-1d` (bracketed between `MVP-1d` and `Stress-1d`), `Med-30d-batch`, `DELETE+EXTRA` at horizons `>= 30d`, `Stress-365d` under `DELETE+FULL`/`WAL+NORMAL`/`batch30`, and `Stress-3650d` incremental batching (`365d` and `3,650d` sustained growth are evaluated directly in Section 14). Multi-day batching (`commit/30d`) reduces commit overhead substantially while preserving SQLite ACID transaction atomicity per 30-day batch; uncommitted in-batch days are **not** individually durable until the batch commits.

| # | Scenario | Config | Index | Ops/d × Days (Commits, Freq) | Win Med (ms) | Android Med (ms) | Fin / Evt Rows | Balance & Slot Invariants |
|---:|---|---|---|---|---:|---:|---|---|
| 1 | `MVP-1d` | `DELETE+FULL` | `C4-9` | `5 × 1d` (`1 tx`, `commit/1d`) | 8.164 | 13.066 | `5` / `5` | `ok`, `fk=0`, `5` slot upserts |
| 2 | `MVP-1d` | `DELETE+EXTRA` | `C4-9` | `5 × 1d` (`1 tx`, `commit/1d`) | 8.908 | 18.169 | `5` / `5` | `ok`, `fk=0`, `5` slot upserts |
| 3 | `MVP-1d` | `WAL+FULL` | `C4-9` | `5 × 1d` (`1 tx`, `commit/1d`) | 2.090 | 1.507 | `5` / `5` | `ok`, `fk=0`, `5` slot upserts |
| 4 | `MVP-1d` | `WAL+NORMAL` | `C4-9` | `5 × 1d` (`1 tx`, `commit/1d`) | 0.835 | 0.775 | `5` / `5` | `ok`, `fk=0`, `5` slot upserts |
| 5 | `Stress-1d` | `DELETE+FULL` | `C4-9` | `50 × 1d` (`1 tx`, `commit/1d`) | 9.543 | 7.345 | `50` / `50` | `ok`, `fk=0`, `50` slot upserts |
| 6 | `Stress-1d` | `DELETE+EXTRA` | `C4-9` | `50 × 1d` (`1 tx`, `commit/1d`) | 5.900 | 12.800 | `50` / `50` | `ok`, `fk=0`, `50` slot upserts |
| 7 | `Stress-1d` | `WAL+FULL` | `C4-9` | `50 × 1d` (`1 tx`, `commit/1d`) | 1.724 | 1.420 | `50` / `50` | `ok`, `fk=0`, `50` slot upserts |
| 8 | `Stress-1d` | `WAL+NORMAL` | `C4-9` | `50 × 1d` (`1 tx`, `commit/1d`) | 0.818 | 0.856 | `50` / `50` | `ok`, `fk=0`, `50` slot upserts |
| 9 | `MVP-30d-daily` | `DELETE+FULL` | `C4-9` | `5 × 30d` (`30 tx`, `commit/1d`) | 183.558 | 359.831 | `150` / `150` | `ok`, `fk=0`, `150` upserts |
| 10 | `MVP-30d-batch` | `DELETE+FULL` | `C4-9` | `5 × 30d` (`1 tx`, `commit/30d`) | 7.159 | 32.765 | `150` / `150` | `ok`, `fk=0`, `150` upserts |
| 11 | `Med-30d-daily` | `DELETE+FULL` | `C4-9` | `20 × 30d` (`30 tx`, `commit/1d`) | 163.880 | 328.759 | `600` / `600` | `ok`, `fk=0`, `600` upserts |
| 12 | `Stress-30d-daily` | `DELETE+FULL` | `C4-9` | `50 × 30d` (`30 tx`, `commit/1d`) | 162.848 | 340.454 | `1,500` / `1,500` | `ok`, `fk=0`, `1,500` upserts |
| 13 | `Stress-30d-batch` | `DELETE+FULL` | `C4-9` | `50 × 30d` (`1 tx`, `commit/30d`) | 17.441 | 38.746 | `1,500` / `1,500` | `ok`, `fk=0`, `1,500` upserts |
| 14 | `MVP-30d-daily` | `WAL+FULL` | `C4-9` | `5 × 30d` (`30 tx`, `commit/1d`) | 38.179 | 20.513 | `150` / `150` | `ok`, `fk=0`, `150` upserts |
| 15 | `MVP-30d-batch` | `WAL+FULL` | `C4-9` | `5 × 30d` (`1 tx`, `commit/30d`) | 2.985 | 12.348 | `150` / `150` | `ok`, `fk=0`, `150` upserts |
| 16 | `Med-30d-daily` | `WAL+FULL` | `C4-9` | `20 × 30d` (`30 tx`, `commit/1d`) | 42.102 | 31.297 | `600` / `600` | `ok`, `fk=0`, `600` upserts |
| 17 | `Stress-30d-daily` | `WAL+FULL` | `C4-9` | `50 × 30d` (`30 tx`, `commit/1d`) | 71.170 | 61.070 | `1,500` / `1,500` | `ok`, `fk=0`, `1,500` upserts |
| 18 | `Stress-30d-batch` | `WAL+FULL` | `C4-9` | `50 × 30d` (`1 tx`, `commit/30d`) | 13.439 | 24.132 | `1,500` / `1,500` | `ok`, `fk=0`, `1,500` upserts |
| 19 | `MVP-30d-daily` | `WAL+NORMAL` | `C4-9` | `5 × 30d` (`30 tx`, `commit/1d`) | 12.563 | 8.940 | `150` / `150` | `ok`, `fk=0`, `150` upserts |
| 20 | `MVP-30d-batch` | `WAL+NORMAL` | `C4-9` | `5 × 30d` (`1 tx`, `commit/30d`) | 2.242 | 7.760 | `150` / `150` | `ok`, `fk=0`, `150` upserts |
| 21 | `Med-30d-daily` | `WAL+NORMAL` | `C4-9` | `20 × 30d` (`30 tx`, `commit/1d`) | 16.824 | 12.000 | `600` / `600` | `ok`, `fk=0`, `600` upserts |
| 22 | `Stress-30d-daily` | `WAL+NORMAL` | `C4-9` | `50 × 30d` (`30 tx`, `commit/1d`) | 111.294 | 55.438 | `1,500` / `1,500` | `ok`, `fk=0`, `1,500` upserts |
| 23 | `Stress-30d-batch` | `WAL+NORMAL` | `C4-9` | `50 × 30d` (`1 tx`, `commit/30d`) | 12.070 | 20.797 | `1,500` / `1,500` | `ok`, `fk=0`, `1,500` upserts |
| 24 | `MVP-365d-daily` | `DELETE+FULL` | `C4-9` | `5 × 365d` (`365 tx`, `commit/1d`) | 2,188.548 | 4,102.349 | `1,825` / `1,825` | `ok`, `fk=0`, `1,825` upserts |
| 25 | `MVP-365d-daily` | `WAL+FULL` | `C4-9` | `5 × 365d` (`365 tx`, `commit/1d`) | 549.827 | 333.960 | `1,825` / `1,825` | `ok`, `fk=0`, `1,825` upserts |
| 26 | `MVP-365d-daily` | `WAL+FULL` | `Orig-9` | `5 × 365d` (`365 tx`, `commit/1d`) | 524.646 | 335.148 | `1,825` / `1,825` | `ok`, `fk=0`, `1,825` upserts |
| 27 | `MVP-365d-batch30` | `WAL+FULL` | `C4-9` | `5 × 365d` (`13 tx`, `commit/30d`) | 47.229 | 101.072 | `1,825` / `1,825` | `ok`, `fk=0`, `1,825` upserts |
| 28 | `MVP-365d-daily` | `WAL+NORMAL` | `C4-9` | `5 × 365d` (`365 tx`, `commit/1d`) | 193.768 | 201.534 | `1,825` / `1,825` | `ok`, `fk=0`, `1,825` upserts |
| 29 | `Stress-365d-daily` | `WAL+FULL` | `C4-9` | `50 × 365d` (`365 tx`, `commit/1d`) | 1,056.328 | 739.333 | `18,250` / `18,250` | `ok`, `fk=0`, `18,250` upserts |
| 30 | `MVP-3650d-daily` | `WAL+FULL` | `C4-9` | `5 × 3650d` (`3,650 tx`, `commit/1d`) | 5,714.267 | 3,375.131 | `18,250` / `18,250` | `ok`, `fk=0`, `18,250` upserts |
| 31 | `MVP-3650d-batch30` | `WAL+FULL` | `C4-9` | `5 × 3650d` (`122 tx`, `commit/30d`) | 741.057 | 856.383 | `18,250` / `18,250` | `ok`, `fk=0`, `18,250` upserts |

- **Daily Commit Budgets (MVP `< 10 ms`, Stress `< 50 ms`)**: `MVP-1d WAL+FULL` (`2.090 / 1.419 / 1.562 ms` Win, `1.507 / 1.436 / 1.467 ms` And) satisfies `< 10 ms` across all three sessions (`DELETE+FULL` exceeded `10 ms` on Android at `13.066 / 11.670 / 10.498 ms`, and `DELETE+EXTRA` measured `18.169 ms`). `Stress-1d WAL+FULL` (`1.724 / 2.019 / 41.233 ms` Win, `1.420 / 1.277 / 1.264 ms` And) satisfies `< 50 ms` across all sessions including `S3` (`41.233 ms`).
- **3 Independent Shortlisted Sessions (`--mode=shortlist` S2/S3 vs. Full-Run S1)**:
  - **Windows**: `WAL+FULL`: `100k×1000` `3207.07 / 3173.49 / 3223.14 ms`, `MVP-1d` `2.090 / 1.419 / 1.562 ms`, `Stress-1d` `1.724` (`S1`), `2.019` (`S2`), **`41.233 ms` (`S3` — preserved anomaly; OS flush jitter hypothesis remains unconfirmed without trace diagnostics)**, `4-reader w_tx/s` `793.0 / 754.6 / 786.2`. (`DELETE+FULL`: `7668.16 / 5294.63 / 5293.21 ms` | `MVP-1d 8.164 / 5.158 / 4.741 ms`; `WAL+NORMAL`: `3658.19 / 3094.85 / 3111.80 ms` | `MVP-1d 0.835 / 0.493 / 0.484 ms`).
  - **Android Pixel 7**: `WAL+FULL`: `2285.29 / 2796.21 / 2895.67 ms` | `MVP-1d 1.507 / 1.436 / 1.467 ms` | `Stress-1d 1.420 / 1.277 / 1.264 ms` | `4-reader w_tx/s` `1849.7 / 2273.2 / 1533.4`. (`DELETE+FULL`: `3771.14 / 4650.88 / 4601.34 ms` | `MVP-1d 13.066 / 11.670 / 10.498 ms`; `WAL+NORMAL`: `2220.86 / 2872.53 / 2718.52 ms` | `MVP-1d 0.775 / 0.751 / 0.757 ms`).
- **T2 / T1.8 Integration Requirement (From S3 Latency Variance)**: Potentially blocking database operations (including durable sync commits and explicit checkpoints) must not execute on the Godot rendering thread, while keeping **one authoritative database writer** and **deterministic single-threaded gameplay simulation ordering**.

### Concurrency & Reader Latency Acceptance (`--mode=concurrency`, Medium `100k+`)

All `12` configurations (`{DELETE+FULL, WAL+FULL, WAL+NORMAL} × {0, 1, 2, 4}` readers, `200` writer commits, `busy_timeout=5000 ms`) passed with **`0` `SQLITE_BUSY`**, **`0` `SQLITE_LOCKED`**, **`0` retries**, **`0.000 ms` lock wait**, and **`0` snapshot consistency failures** on both platforms:

| Platform / Config | Readers | Writer (tx/s) | Writer Med / p95 (ms) | Reader Samples (`n`) | Reader Med (ms) | Reader p95 (ms) | Reader p99 (ms) | Reader Max (ms) | `< 100 ms` p95 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| **Win `DELETE+FULL`** | 1 / 2 / 4 | 118.4 / 140.4 / 120.5 | 5.480 / 22.598 (1r) | 261 / 402 / 684 | 0.084 / 0.102 / 0.095 | 0.632 / 0.833 / 0.982 | 0.879 / 1.219 / 1.619 | 0.979 / 1.359 / 1.903 | PASS |
| **Win `WAL+FULL`** | 1 / 2 / 4 | 771.8 / 773.4 / 740.6 | 1.224 / 1.643 (4r) | 1,350 / 2,405 / 4,411 | 0.058 / 0.065 / 0.074 | **0.559 / 0.599 / 0.742** | 0.662 / 0.752 / 0.943 | 0.973 / 1.436 / 2.038 | PASS |
| **Win `WAL+NORMAL`** | 1 / 2 / 4 | 1108.6 / 1454.6 / 1235.4 | 0.390 / 1.537 (4r) | 1,110 / 1,260 / 2,517 | 0.043 / 0.063 / 0.070 | 0.549 / 0.647 / 0.802 | 0.582 / 0.818 / 1.079 | 0.782 / 1.055 / 1.798 | PASS |
| **And `DELETE+FULL`** | 1 / 2 / 4 | 65.0 / 55.8 / 51.4 | 13.172 / 61.476 (4r) | 145 / 172 / 374 | 0.783 / 1.265 / 0.867 | 15.784 / 16.265 / 14.824 | 16.797 / 19.306 / 22.028 | 231.873 / 55.893 / **334.567** | Tail spike (`Q13`) |
| **And `WAL+FULL`** | 1 / 2 / 4 | 2934.5 / 3202.2 / 3018.9 | 0.269 / 0.531 (4r) | 293 / 478 / 861 | 0.066 / 0.091 / 0.067 | **0.846 / 0.842 / 1.002** | 1.230 / 1.051 / 2.556 | 2.079 / 1.832 / 4.215 | PASS |
| **And `WAL+NORMAL`** | 1 / 2 / 4 | 3272.8 / 4178.6 / 3356.9 | 0.107 / 0.490 (4r) | 353 / 472 / 657 | 0.054 / 0.059 / 0.063 | 0.646 / 0.752 / 0.949 | 0.822 / 0.845 / 3.245 | 0.998 / 1.267 / 4.802 | PASS |

- **Per-Query Reader Breakdown (`WAL+FULL`, `4` Concurrent Readers)**:
  - **Windows** (`n=881–883` per query type): `Q13` (`0.007 / 0.014 / 0.018 / 0.046 ms`), `Q14` (`0.076 / 0.263 / 0.342 / 0.460 ms`), `Q08` (`0.131 / 0.914 / 1.141 / 2.038 ms`), `Q11` (`0.021 / 0.073 / 0.091 / 0.116 ms`), `Q18` (`0.557 / 0.697 / 0.939 / 0.982 ms`) [`med / p95 / p99 / max`].
  - **Android** (`n=172–173` per query type): `Q13` (`0.012 / 0.030 / 0.043 / 0.056 ms`), `Q14` (`0.072 / 0.271 / 0.682 / 1.359 ms`), `Q08` (`0.176 / 1.498 / 2.647 / 4.215 ms`), `Q11` (`0.024 / 0.086 / 0.218 / 0.293 ms`), `Q18` (`0.689 / 1.357 / 2.694 / 2.814 ms`) [`med / p95 / p99 / max`]. *(Where smaller reader counts on 1-reader/2-reader sub-queries have `n < 100`, `p99` equals the nearest tail sample; at 4 readers under `WAL+FULL`, all per-query samples exceed `170`.)*

### WAL Checkpoints, Crash Recovery, Backup Safety & Long-Term Growth

- **WAL Checkpoint Management (`50 × 100`-row tx)**:
  - `AutoCheckpoint=100` bounded `-wal` at `593,312 B` vs. `4,255,992 B` at default `AutoCheckpoint=1000`.
  - With `AutoCheckpoint=0`, explicit `PASSIVE` (`3.635 ms` Win / `2.539 ms` And) and `FULL` (`3.325 ms` / `2.476 ms`) moved `1,494/1,494` frames; `TRUNCATE` (`4.928 ms` / `4.001 ms`) shrank `-wal` from `6,155,312 B` to `0 B`.
  - Holding an open reader snapshot blocked `FULL` and `TRUNCATE` after `75/1,494` frames (`blocked=YES`, `busy_timeout=2000ms`), keeping `-wal` intact (`6,155,312 B`) without corruption.
- **Corrected Operational Checkpoint Policy**: Retain `wal_autocheckpoint = 1000` as initial candidate (recognizing that autocheckpoint thresholds are **not hard WAL size caps**). Do **not** run `TRUNCATE` after every autosave: use automatic checkpoints normally, `PASSIVE` for routine non-blocking maintenance, monitor WAL growth and checkpoint progress, keep reader transactions short, reserve controlled `TRUNCATE` checkpoints for clean save/close boundaries when readers release, and never delete `-wal`/`-shm` files when a checkpoint is blocked.
- **Interrupted Process Crash Recovery (`13/13` Cases Per Platform)**:
  - Isolated child processes terminated via `TerminateProcess` (Windows) and `SIGKILL` (Android) across all `7` lifecycle stages (`before_begin`, `after_begin`, `after_first_mutation`, `after_all_writes_before_commit`, `after_confirmed_commit`, `during_sustained_writes`, plus `around_checkpoint` in `WAL+FULL`) reopened cleanly on both platforms (`integrity=ok`, `fk=ok`, exact financial counts & cash balances).
  - *(Explicit scope limitation: verifies application process crash recovery under SQLite locking/WAL recovery, not OS kernel crash or physical power-loss storage-cache durability.)*
- **Online Backup Safety & Bidirectional WAL Portability**:
  - A source `TRUNCATE` checkpoint is **not** a prerequisite for taking a consistent online backup. `backup_sqlite_database()` uses `SqliteBackupOptions` / `SqliteBackupStats` to reject source/destination path or sidecar aliasing (`SQLITE_MISUSE`), allocate a unique per-attempt sibling temporary file (`.backup_tmp.<seq>`), retry `SQLITE_BUSY`/`SQLITE_LOCKED` with bounded retries (`max_busy_retries`), unconditionally finalize `sqlite3_backup_finish()`, enforce `DELETE`/`FULL`/`foreign_keys`/`integrity_check`/`foreign_key_check`, clean up staging files on any failure, preserve the source DB untouched, and atomically rename over `destination_path` so any pre-existing valid backup stays protected against incomplete replacement (`TX-026` verified on Windows & Pixel 7).
  - Bidirectional `WAL+FULL` (`autocheckpoint=0`, `25` committed live WAL ops, `724,992 B`, `10,025` rows, `fin_sum=5042126052`, `world_fp=0x6433f6224efc8cd3`, no sidecars) passed **Windows → Android** and **Android → Windows**.
- **Long-Term Database Growth Clarification (`365d` & `3,650d` Sustained)**:
  - Starts from **MVP (`25` participating studios, `500` movies, `10,000` initial financial rows, `min_studio_cash = 2,000,000,000`)**, executes `1` tx/day (`25` ops/day across `25` studios = `3,650` tx total), adding **`91,250` financial rows**, **`91,250` event rows**, and `91,250` studio-cash/`tx_active_production` slot updates with synthetic net-positive revenue (`revenue = expense + 5000`), zero auto-deletion and zero auto-VACUUM:
    - `3650d C4-Covering-9`: DB grew `0.713 → 9.687 MB` (`2,365` pages, `freelist_count=0`, `wal_hw=4.421 MB`), `Q08=0.139→0.223 ms`, `Q12=0.474→3.287 ms`, `Q20=1.182→11.514 ms` (Win) / `8.950 ms` (And).
    - `3650d Original-9`: DB grew `0.676 → 9.253 MB` (`2,259` pages, `free=0`), `Q20` degraded to `93.681 ms` (Win) / `49.521 ms` (And).
  - **Fixture vs. Full Game Clarification**: This `25`-studio MVP-seeded fixture does **not** represent a full `500`-studio 10-year gameplay database, and does **not** claim the final game database will stay below `10 MB`.

### Process Memory, Correctness, Limitations & Candidate T2 Architecture

- **Process Memory**: Full T1.5 suite Peak RSS = `39.355 MiB` (Win) / `38.461 MiB` (And); isolated `--mode=memory` Peak RSS = `38.492 MiB` (`2.199 MiB` Private) Win / `38.086 MiB` (`2.645 MiB` Private) And (`< 128 MiB PASS`), strictly distinct from `.db` and `-wal` sizes.
- **Correctness & Post-T1.5 Regressions**: **`104/104` tests passed on both Windows and Pixel 7 Android** (`TX 26/26` incl. `TX-026`, `DB 26/26`, `WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`). Post-T1.5 Windows T1.4 SQLite benchmark (`3/3` datasets, `Peak RSS = 44.324 MiB`, `Q12 = 1.045 ms`, `Q20 = 110.891 ms`) and preserved Android T1.4 (`3/3`) + T1.1–T1.3 regressions all passed.
- **Approved Candidate T2 Architecture**: **`WAL` + `synchronous = FULL` + `foreign_keys = ON` + `busy_timeout = 5000 ms` + `wal_autocheckpoint = 1000` + `page_size = 4096` + `cache_size = -2000`** with single authoritative writer, independent readers, `C4-Covering-9`, and staged online backup — designated as the **candidate running-career configuration for T2** without modifying the T1.4 `DELETE + FULL` baseline.
- **Remaining T1.5 Limitations**: Synthetic financial rules only; app-kill recovery is not physical power-loss testing; full career save/load remains unimplemented; integrated Godot rendering/idle memory remains unverified (`T0` Android `260.85 MiB` PSS open for T1.8/T1.9).

### T1.5 Status

Implementation & Review Validation: Approved (`Windows x86_64 MSVC & Google Pixel 7 Android ARM64`)
Correctness & Regressions: Passed (`104/104` per platform incl. `TX-026`; post-T1.5 Windows T1.4 `3/3` + preserved Android T1.4 `3/3`)
Reader Latency Acceptance: Verified (`WAL+FULL` 4-reader `p95 = 0.742 ms` Win / `1.002 ms` And vs. `< 100 ms` budget)
Candidate T2 Configuration: `WAL + FULL + C4-Covering-9` approved (T1.4 `DELETE + FULL` baseline preserved)

## T1.6 — Ticket Booking Simulation

### Architecture, Scheduling, Demand & Benchmark Harness

- **Domain & Core Modules**:
  - `engine/src/core/calendar/simulation_clock.h`: Added non-breaking `MinuteClock` alongside `kMinutesPerHour = 60`, `kMinutesPerDay = 1440`, `hour_bucket_from_minute`, and `day_bucket_from_minute`.
  - `engine/src/domain/exhibition/screening_types.h`: Defines `ScreeningStatus` (`Scheduled`, `Open`, `SoldOut`, `Closed`), `Screening` (`[start_minute, end_minute)` with `[booking_open_minute, start_minute)` booking window), `BookingStatusCode` (`Accepted`, `InvalidScreening`, `InvalidQuantity`, `BookingNotOpen`, `BookingClosed`, `InsufficientCapacity`, `DuplicateOperation`, `ArithmeticOverflow`, `InvalidState`), `BookingRequest`, and `BookingResult`.
  - `engine/src/application/booking/`: `BookingConfig` (provisional `1–6` tickets/request, `4` shows/day × `150m` + `30m` turnaround starting `09:00` / minute `540`, `7`-day release offset = minute `10,080`, `7`-day advance booking window, prices `1000..5000` minor units), `BookingEngine` (world/entity validation, contiguous 1-based world ID fast path with fallback `FlatIdIndexMap`, linked per-screen non-overlap check, checked `int64`/`uint32` arithmetic, zero-eviction `FlatOperationIdSet`, sorted hourly/daily `BucketAccumulator`s), `booking_fixture` (`generate_screening_schedule`, integer-weighted `generate_booking_requests` using `market.demand`, lead `actor.popularity`, `screen.seating_capacity`, `DemandIntensity`, and `RandomEngine` — zero floats or wall-clock), `booking_aggregator` (`compute_capacity_weighted_occupancy`, screening/movie/screen/market/hourly/daily/advance summaries), and `booking_fingerprint` (`kBookingFingerprintVersion = 1`, 64-bit FNV-1a).
  - `engine/src/persistence/benchmark/booking/booking_repository.{h,cpp}`: Benchmark-only isolated SQLite (`WAL + FULL`) tables `bk_screening` and `bk_booking_order` (with `idx_bk_order_screening`), atomic `BEGIN IMMEDIATE` inventory decrement + idempotent order insert, fault-injection hooks (`AfterCapacityUpdateBeforeOrderInsert`, `BeforeCommit`, explicit rollback), and C++ reference parity checks.
- **Synthetic Fixtures vs. Gameplay Distinction**:
  - T1.6 fixtures, scheduling slots, demand weights, and minor-unit price bands are synthetic benchmarks and **provisional** — they are not final CineBook, distribution, dynamic pricing, or full career gameplay rules.
  - `gross_booked_minor` represents **gross ticket bookings recorded at booking time** and is explicitly distinct from **T1.7 realized box office calculation**, settlements, and theatre splits.

### Cross-Platform Correctness & Benchmark Results (Windows x86_64 MSVC vs. Google Pixel 7 Android ARM64)

- **Provisional Scope**: Validated across tested **Windows x86_64 MSVC** and **Google Pixel 7 (Android ARM64 `arm64-v8a`)** binaries (`EM_AARCH64`, dependencies limited to `libc.so`, `libdl.so`, `libm.so`).
- **Correctness Tests**: **`28/28` T1.6 booking tests (`BK-001`–`BK-028`)** passed on both Windows and Pixel 7, alongside **`104/104` existing tests (`WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`, `DB 26/26`, `TX 26/26`) = `132/132` tests passed per platform**. Post-T1.6 regressions (`T1.1`, `T1.2`, `T1.3/T1.3.1`, `T1.3.2` self-test & growth, bidirectional WAL online backup portability `0x6433f6224efc8cd3`) all passed.

| Workload | Scope (`avail_scr` / `part_scr` / `shows` / `reqs`) | Windows Median (`ms` & rate) | Pixel 7 Median (`ms` & rate) | Accepted / Rejected (`tickets`) | Peak RSS (Win / And) | Exact Fingerprint |
|---|---|---:|---:|---|---|---|
| **MVP [A..E]** | `1,000` / `1,000` / `4,000` / `10,000` | **C: `0.532 ms`** (`18.78M req/s`) / D: `2.966 ms` | **C: `0.389 ms`** (`25.71M req/s`) / D: `1.751 ms` | `10,000 / 0` (`35,213 / 1,108,784`) | `4.883` / `5.281 MiB` | `0x5b7b88b4ea003640` |
| **Medium [A..E]** | `20,000` / `10,000` / `40,000` / `100,000` | **C: `6.519 ms`** (`15.34M req/s`) / D: `37.780 ms` | **C: `10.856 ms`** (`9.21M req/s`) / D: `32.871 ms` | `100,000 / 0` (`350,068 / 11,038,696`) | `16.832` / `17.328 MiB` | `0xed0dc90a9ff47b8a` |
| **Stress [A..E]** | `200,000` / `50,000` / `200,000` / `1,000,000` | **C: `136.270 ms`** (`7.34M req/s`) / D: `530.312 ms` | **C: `219.623 ms`** (`4.55M req/s`) / D: `625.415 ms` | `999,992 / 8` (`3,501,325` acc, `38` rej) | **`98.895`** / **`99.176 MiB`** | `0x4a20b3f9bd6996b1` |
| **F. Saturation** | `1,000` / `250` / `1,000` / `100,000` | `13.659 ms` (`7.32M req/s`) | `8.288 ms` (`12.07M req/s`) | `14,727 / 85,273` (`81` sold out; `426,408` tkt rej) | Same process HWM | `0xf2a0df8ff7a80001` |
| **G. MVP-7d** | `1,000` / `1,000` / `28,000` / `50,000` | `3.935 ms` (`12.71M req/s`) | `3.242 ms` (`15.42M req/s`) | `50,000 / 0` (`hourly=321`, `daily=14`) | Same process HWM | `0x13662e725fec2cfa` |
| **G. Stress-7d** | `200,000` / `10,000` / `280,000` / `1,000,000` | **`140.161 ms`** (`7.13M req/s`) | **`217.969 ms`** (`4.59M req/s`) | `1,000,000 / 0` (`3,499,096` tkt; `gross=10,469,501,312`) | **`110.750`** / **`111.113 MiB`** | `0xf8c38c5a9717ea59` |
| **H. SQLite Smoke** | `400` shows / `500` tx (`WAL+FULL`) | `441.075 ms` (`1,134 tx/s`; tx med `0.856 ms`, p95 `1.181 ms`) | `264.294 ms` (`1,892 tx/s`; tx med `0.433 ms`, p95 `1.093 ms`) | `500 / 0` (`1,805` tkt; `0.057 MB` DB) | `EXACT` C++ parity | `EXACT` |

- **Sub-Workloads A, B & E Summary (Windows / Pixel 7 Medians)**:
  - **Schedule Gen (`A`)**: MVP `0.076` / `0.121 ms`; Medium `1.252` / `1.152 ms`; Stress `5.831` / `7.312 ms`.
  - **Demand Gen (`B`)**: MVP `2.270` / `1.713 ms`; Medium `30.460` / `20.774 ms`; Stress `384.837` / `411.316 ms`.
  - **Aggregation (`E`)**: Hourly median `0.000–0.002 ms` on both platforms (budget `< 20 ms`), Daily `0.000–0.001 ms`, Movie+Market `0.073` / `0.038 ms` (MVP), `1.020` / `0.721 ms` (Medium), `6.662` / `5.715 ms` (Stress).
- **Three Independent Shortlist Sessions (`S1` / `S2` / `S3`)**:
  - **Windows (`--mode=shortlist`)**: MVP `0.532 / 0.519 / 0.534 ms`, Medium `6.519 / 6.549 / 7.211 ms`, Stress `136.270 / 136.155 / 134.649 ms`, Stress-7d `140.161 / 137.194 / 139.158 ms` (Overall Peak RSS `110.750 / 110.746 / 110.734 MiB`).
  - **Pixel 7 (`--mode=shortlist`)**: MVP `0.389 / 0.623 / 0.390 ms`, Medium `10.856 / 12.802 / 9.207 ms`, Stress `219.623 / 215.153 / 217.848 ms`, Stress-7d `217.969 / 218.060 / 218.207 ms` (Overall Peak RSS `111.113 / 111.094 / 111.125 MiB`).
  - All provisional latency budgets passed cleanly (`10k < 20 ms`, `100k < 150 ms`, `1M < 2,000 ms`, hourly aggregation `< 20 ms`).
- **Process Memory Profiling (`greenlight_booking_benchmark --mode=memory`)**:
  - **Windows**: Startup `3.539 MiB` (`0.508 MiB` Private) -> Stress 1d Compact `89.586 MiB` (`87.004 MiB` Private) -> Stress 7d Advance Compact **`100.906 MiB` PeakRSS (`98.039 MiB` Private, `< 128 MiB PASS`)** -> After Compact Destruction `3.652 MiB` -> Opt-In Audit Retained (`1,000,000 × 72 B AcceptedBookingRecord` structs + 1M request vector) `158.273 MiB` -> After Audit Destruction `3.660 MiB`.
  - **Pixel 7**: Startup `3.035 MiB` (`0.578 MiB` Private) -> Stress 1d Compact `89.926 MiB` (`86.609 MiB` Private) -> Stress 7d Advance Compact **`101.133 MiB` PeakRSS (`97.816 MiB` Private, `< 128 MiB PASS`)** -> After Compact Destruction `4.098 MiB` -> Opt-In Audit Retained `158.523 MiB` -> After Audit Destruction `4.098 MiB`.
  - **Memory Budget Interpretation**: Compact operational mode (default `retain_booking_records = false`, keeping 100% of active screenings, `1,000,000` accepted operation IDs in zero-eviction `FlatOperationIdSet`, and hourly/daily/entity totals) stays safely under the `< 128 MiB` budget on both platforms. Enabling `retain_booking_records = true` alongside a simultaneous 1M pre-materialized `BookingRequest` vector adds ~`57–69 MiB` (~`158.5 MiB` total Peak RSS); high-volume audit persistence belongs in SQLite or chunked ingestion rather than unbounded in-RAM record retention.

### Known T1.6 Limitations & Provisional Status

- Compact mode is the default. The zero-eviction `FlatOperationIdSet` uses storage proportional to the number of retained accepted operation identities. Career-long use requires the durable identity lifecycle tracked in T2 and T4. The measured audit-retained mode exceeds the original 128 MiB target on both platforms.
- Workload F schedules 1,000 screenings (`298,016` seats) across 250 cinema screens (`hot_screening_pool_limit = 250`). All 100,000 requests target the first 250 screenings (`73,944` hot-pool seats), with request quantities drawn uniformly from four through six tickets. The fixture sold `73,600` tickets (`99.53%` of hot-pool capacity; `81` sold-out shows), rejected `85,273` requests all due to `InsufficientCapacity` (`closed=0, not_open=0, dup=0, qty=0`), and achieved `24.70%` (`73,600 / 298,016`) aggregate occupancy across all 1,000 shows. The 750 un-targeted screenings still contribute `224,072` seats to that denominator, and whole-party requests reject when fewer than `4–6` contiguous request seats remain on a partially filled hot screening.
- Booking eligibility uses each request's timestamp in the half-open interval `[booking_open_minute, screening_start_minute)`. Screening end must follow screening start. Requests consume capacity in submission order even when booking timestamps arrive out of order. The latest accepted minute is a high-water mark. Workload G schedules seven exhibition days and draws purchase timestamps up to seven days before each show, spanning 14 calendar-day booking buckets in the reported MVP run.
- Compact state retains screening-level financial values and supports movie summaries through the existing booking aggregator. Booking fingerprint v1 covers screening state, accepted operation IDs, counters and time buckets. Compare it with the same external world, booking configuration and input fixture. Those external inputs and the optional audit records are outside the v1 hash.
- Synthetic fixtures, synthetic audience weights, fixed daily show slots, and gross-booked accounting only; not yet integrated with T1.7 realized box office / exhibitor split math, final career persistence, multi-threaded booking workers, or Godot UI dashboard rendering (`T1.8`/`T1.9`).
- Workload H validates isolated per-transaction SQLite `WAL + FULL` correctness and small-scale commit cadence (`500` tx), not 1M unbatched single-row SQLite disk transactions.

## T1.7 — Box Office Calculation

### Architecture, Recognition, Currency & Reconciliation Model

- **Shared Checked Arithmetic & Domain Model**:
  - `engine/src/core/math/checked_arithmetic.h`: Overflow-checked `int64_t`/`uint32_t`/`uint64_t` operations plus portable pure-C++20 `UInt128` (`mul_u64_u64`, `try_div_u128_u32`) avoiding intermediate multiplication overflow in basis-point allocation even near `INT64_MAX`.
  - `engine/src/domain/box_office/box_office_types.h`: Defines `CurrencyCode` (`SYN_USD` default synthetic benchmark denomination, `SYN_INR`, `SYN_EUR`, `SYN_GBP` since `WorldConfig`/`Market` has no currency column yet), `SettlementStatusCode`, immutable `FinalizedScreeningInput`, `ScreeningSettlementRecord`, `SettlementResult`, and `try_allocate_revenue` (integer basis points `0..10,000` with explicit `HalfUpPrimaryResidualToSecondary` / `FloorPrimaryResidualToSecondary` policy guaranteeing exact conservation `distributor + exhibitor == gross`).
- **Box Office Engine, Aggregator, Fingerprinting & SQLite Persistence**:
  - `engine/src/application/box_office/`: `BoxOfficeConfig`, `BoxOfficeState` (contiguous dual `FlatSettlementDigestMap` identity+digest guards preventing identical repeats and conflicting edits without silent eviction, plus compact currency/movie/market/screen/daily/lifetime accumulators with `reserve_capacity` bounding `movie_market_lifetime` by `movies * markets` instead of total settlement count), `BoxOfficeEngine` (`validate_world` + 1-based fast-path lookup, `set_market_currency` + first-seen per-market currency binding rejecting mixed-currency inputs per market via `MixedCurrencyConflict`, explicit `set_movie_release_day` anchoring `has_explicit_release_day` against earlier preview screenings while falling back to inferred earliest settled reporting day only when no explicit release date is supplied, `end_minute <= current_simulation_minute` & `booking_finalized` checks, pre-mutation `check_add_i64` overflow rejection, out-of-order release-day window reconciliation), `reconcile_booked_vs_box_office` (`finalized_booked_gross == recognized + eligible_unsettled + future_booked`), `box_office_aggregator` (opening-day, 3-day = release day + 2 days, first-7-day, release-relative weekly, capacity-weighted occupancy, mixed-currency rejection, and `gross desc, movie_id asc` leaderboards), and versioned FNV-1a `kBoxOfficeFingerprintVersion = 1U`.
  - **WindowedRollup Cutoff Semantics (`clear_retained_guards_for_window_rollover`)**: Benchmark-only memory experiment strictly non-authoritative relative to T2/T4 durable persistence; accepts `finalized_end_minute_inclusive` sealing historical intervals so re-submitting identical, conflicting, or alternative-`settlement_id` shows at/below the sealed cutoff is rejected as `DuplicateConflict` (assuming finalized window cutoffs accept no late settlements once sealed).
  - `engine/src/persistence/benchmark/box_office/box_office_repository.{h,cpp}`: Benchmark-only SQLite `WAL + FULL` tables (`bo_screening_settlement`, `bo_movie_daily`, `bo_market_daily`, `bo_movie_lifetime`, index `idx_bo_settlement_movie_day`), atomic `BEGIN IMMEDIATE` single and batched transactions, injectable rollback probes, and C++ parity checks.
- **Reporting Date & Gameplay Boundary Distinctions**:
  - Theatrical reporting day follows the screening's synthetic `start_minute / 1440` integer calendar bucket regardless of midnight crossings (`end_minute` in next day) or late settlement recognition minutes.
  - All financial percentages (basis-point splits), ticket price bands, zero-refund/zero-tax/full-admission recognition, and synthetic currencies are benchmark fixtures, explicitly excluding final distributor agreements, word-of-mouth propagation, taxes, profitability verdicts, and career save persistence.

### Cross-Platform Correctness & Benchmark Results (Windows x86_64 MSVC vs. Google Pixel 7 Android ARM64)

- **Android ELF Verification**: Built with NDK `28.1.13356709` (`aarch64-linux-android24`, `-std=c++20 -O2 -fPIE -static-libstdc++`); `llvm-readobj` verified `greenlight_box_office_tests` and `greenlight_box_office_benchmark` as `elf64-littleaarch64`, `EM_AARCH64`, dependencies limited to `libc.so`, `libdl.so`, and `libm.so`.
- **Correctness Tests**: **`30/30` T1.7 box office tests (`BO-001`–`BO-030`)** passed on both Windows and Pixel 7, raising cumulative regression coverage to **`162/162` tests per platform** (`WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`, `DB 26/26`, `TX 26/26`, `BK 28/28`, `BO 30/30`). Post-fix Windows + Pixel 7 runs verified all `30/30` BO tests, `5` canonical `BoxOfficeFingerprint` v1 hashes, cross-platform scalar parity sums (`1M Allocation`, `Rolling 365d` gross, `SQLite WAL+FULL` parity), `T1.1`–`T1.3.1`/`T1.6` regressions, and bidirectional `WAL+FULL` online backup.

| Workload | Scope (`scr` / `shows` [zero-tkt] / `tkt`) | Windows Median (`ms` & rate) | Pixel 7 Median (`ms` & rate) | Retrieval & Top-10 LB (`ms` Win / And) | Peak RSS (Win / And) | Canonical Fingerprint / Parity |
|---|---|---:|---:|---|---:|---|
| **MVP [A..E]** | `1,000` / `4,000` [`479`] / `35,213` | `1.142 ms` (`3.50M/s`; min `1.108`, max `1.169`) | `0.768 ms` (`5.21M/s`; min `0.719`, max `0.843`) | Life `0.017 / 0.013` · Top10 `0.006 / 0.003` | `5.148 / 5.543 MiB` | `0xdf3016d4f09b4808` |
| **Medium [A..E]** | `10,000` / `40,000` [`4,428`] / `350,068` | `13.490 ms` (`2.97M/s`; min `13.160`, max `13.668`) | `11.387 ms` (`3.51M/s`; min `10.989`, max `11.508`) | Life `0.443 / 0.295` · Top10 `0.057 / 0.030` | `19.242 / 20.293 MiB` | `0x33f54c7558999698` |
| **Stress [A..E]** | `50,000` / `200,000` [`4,072`] / `3,501,325` | **`92.613 ms`** (`2.16M/s`; min `87.637`, max `134.987`) | **`108.642 ms`** (`1.84M/s`; min `108.181`, max `109.426`) | Life `3.199 / 1.901` · Top10 `0.362 / 0.173` (Mkt1 `0.513 / 0.622`) | **`106.664 / 107.820 MiB`** | `0xf5de5e8040d90f6d` |
| **F. 7d Reconcile** | `MVP-7d` `28,000` shows / `Stress-7d` `280,000` | `9.812 ms` / `186.330 ms` (d7/d10/d14+repeat) | `7.191 ms` / `241.867 ms` | Exact balance `booked == rec + un + fut` (`0` double count) | `EXACT` parity | `0x47c4faccb6fbd68a` / `0xee42d3ccc9fb68f0` |
| **G. Dup/Invalid** | `100,000` probes (`50k` dup / `25k` con / `25k` fut) | `13.565 ms` (gross unchanged) | `6.613 ms` (gross unchanged) | — | — | `PASS` |
| **H. SQLite Smoke** | `500` shows (`WAL+FULL`: `500×1` vs `10×50` batch) | Single `792.281 ms` (tx med `1.404`, p95 `2.843`) · Batch50 `24.207 ms` | Single `206.662 ms` (tx med `0.263`, p95 `0.336`) · Batch50 `11.342 ms` | `0.127 MB` DB | — | `EXACT` C++ parity |
| **I. 1M Allocation** | `1,000,000` integer bp splits (`0/50/70/100/33.33%`) | **`10.358 ms`** (`6.619..21.439`) | **`5.315 ms`** (`4.944..6.985`) | `dist=12,647,935,078,500` · `exhib=12,315,150,421,500` | Conserved exact | Scalar parity (`PASS`) |

- **Workload J — Rolling Long-Term Growth (`MVP` `1,000` screens × `4` shows/day)**:
  - `7d RetainedGuard` (`28,000` shows, `gross=735,388,709`): settle `10.621 ms` Win / `4.375 ms` And; `agg=0.231 / 0.230 MB`, `state_alloc=2.328 / 2.327 MB`.
  - `30d RetainedGuard` (`120,000` shows, `gross=3,142,114,817`): settle `33.986 ms` Win / `25.160 ms` And; `agg=0.293 / 0.308 MB`, `state_alloc=8.682 / 8.697 MB`, RSS `13.715 / 14.375 MiB`.
  - `365d WindowedRollup` (non-authoritative memory experiment; `1,460,000` shows, `gross=38,328,945,438`, `1,456,000` retired window IDs): settle `703.121 ms` Win / `341.490 ms` And; `agg=1.215 / 1.095 MB`, `state_alloc=1.477 / 1.357 MB`, end RSS **`7.750 MiB` Win / `8.449 MiB` And**.
  - `365d RetainedGuard` (`1,460,000` shows keeping 100% identity+screening guards): settle `576.681 ms` Win / `547.564 ms` And; `agg=1.215 / 1.095 MB`, `state_alloc=68.324 / 68.204 MB`, end RSS **`72.617 MiB` Win / `72.043 MiB` And** (`-12.46 MB` improvement after bounding `movie_market_lifetime` reserve capacity to `movies * markets`).
- **Three Independent Shortlist Sessions (`S1` / `S2` / `S3`)**:
  - **Windows (`--mode=shortlist`)**: `MVP` `1.142 / 1.117 / 1.266 ms`, `Medium` `13.490 / 13.531 / 13.679 ms`, `Stress` `92.613 / 92.147 / 102.294 ms` (`top10 = 0.362 / 0.281 / 0.317 ms`), `1M Alloc` `10.358 / 6.684 / 12.128 ms` (Peak RSS `106.664 / 106.672 / 106.672 MiB`).
  - **Pixel 7 (`--mode=shortlist`)**: `MVP` `0.768 / 0.806 / 1.062 ms`, `Medium` `11.387 / 11.360 / 11.381 ms`, `Stress` `108.642 / 110.853 / 110.327 ms` (`top10 = 0.173 / 0.174 / 0.173 ms`), `1M Alloc` `5.315 / 4.935 / 4.965 ms` (Peak RSS `107.820 / 107.773 / 107.664 MiB`).
  - All provisional budgets passed (`4k < 10 ms`, `40k < 100 ms`, `200k < 500 ms`, `1M alloc < 2 s`, `top10 < 20 ms`, `lifetime ret < 10 ms`, Compact Peak RSS `< 128 MiB`, `0` dup/reconciliation/platform diffs).
- **Process Memory Profiling (`greenlight_box_office_benchmark --mode=memory`)**:
  - **Windows**: Startup `3.617 MiB` -> Stress 200k Settle Compact `RSS 72.395 MiB` (`PeakRSS 91.293 MiB`, `Private 76.652 MiB`; `raw/alloc = 21.226/38.994 MB`) -> Rolling 365d WindowedRollup `RSS 6.586 MiB` (`agg/alloc = 1.215/1.477 MB`) -> After Compact Destruction `3.797 MiB` (`< 128 MiB PASS`) -> Opt-In 200k RetainedHistory `RSS 89.191 MiB` (`PeakRSS 95.297 MiB`) -> `3.801 MiB` post-destruction.
  - **Pixel 7**: Startup `3.113 MiB` -> Stress 200k Settle Compact `RSS 72.680 MiB` (`PeakRSS 91.477 MiB`, `Private 69.305 MiB`) -> Rolling 365d WindowedRollup `RSS 7.180 MiB` (`agg/alloc = 1.095/1.357 MB`) -> After Compact Destruction `5.086 MiB` (`< 128 MiB PASS`) -> Opt-In 200k RetainedHistory `RSS 90.402 MiB` (`PeakRSS 96.367 MiB`) -> `5.086 MiB` post-destruction.

### Known T1.7 Limitations & Provisional Status

- Benchmark-only provisional exhibition settlement, basis-point splits, calendar attribution (`start_minute / 1440`), and synthetic `SYN_USD`..`SYN_GBP` denominations; not final distribution agreements, ticket tax, exhibitor contracts, refunds/cancellations, word-of-mouth updates, or full career persistence.
- Retaining all settled IDs in `FlatSettlementDigestMap` grows linearly with lifetime completed screenings (`~68.3 MB` at `1.46M` shows); `WindowedRollup` is strictly a non-authoritative memory benchmark experiment assuming sealed cutoffs (`<= sealed_end_minute_inclusive`) accept no late settlements, whereas production persistence requires durable identity lifecycle archival (`T2`/`T4`).

## T1.8 — Godot Dashboard Performance & Native Integration

Architectural and integration design details are documented in [T1_8_GODOT_NATIVE_INTEGRATION.md](file:///E:/GreenLight/docs/development/T1_8_GODOT_NATIVE_INTEGRATION.md).

### Integration Correctness & Export Verification

- **C++20 Integration Suite (`greenlight_integration_tests`, `IT-001`–`IT-021`)**: **`21/21` Passed** on both Windows x86_64 MSVC and Google Pixel 7 Android ARM64 (`EXIT_CODE=0`), elevating cumulative native correctness coverage to **`183/183` tests per platform** (`WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`, `DB 26/26`, `TX 26/26`, `BK 28/28`, `BO 30/30`, `IT 21/21`). Includes explicit completed-queue overflow tracking (`dropped_completed_count`, `last_dropped_job_id`), `512`-entry bounded FIFO dedup rollover verification, `state_revision` invalidation & SQLite static-fixture revision guards, explicit cancellation policies (`committed_completed_chunks_only` in Sim / `committed_completed_batches_only` in WAL bursts / `no_partial_mutation_atomic_swap` in World, Booking, Box Office), and non-touchscreen overlapping command staleness checks.
- **Godot GUI Integration Suite (`GD-001`–`GD-010`)**: **`10/10` Passed** across Windows Debug, Windows Release (`Greenlight.exe`), Android Debug APK, and Android Release APK (`Greenlight-local-signed.apk`), plus **`8/8` Passed** preserved T0 foundation checks via `-- --t0`.
- **Exported Packages (Godot `4.7.2.stable.official.ed1daf0bf`)**:
  - Windows Debug DLL: `2,008,576` B (`Greenlight.exe` `103,076,864` B, `.pck` `75,516` B); Windows Release DLL: `1,924,608` B (`Greenlight.exe` `109,168,640` B, `Greenlight-windows-release.zip` `39,095,488` B / `37.28 MiB`).
  - Android Debug `.so`: `2,206,912` B (`Greenlight.apk` `30,652,737` B / `29.23 MiB`, uncompressed `86,325,510` B, `77.65 MiB` installed); Android Release `.so`: `2,416,672` B (`Greenlight.apk` `29,024,555` B / `27.68 MiB` aligned unsigned, uncompressed `80,404,102` B, `73.84 MiB` installed). `llvm-readobj` verified `EM_AARCH64` with `libc++_shared.so`, `libc.so`, `libdl.so`, `libm.so`; `0` benchmark DBs or native source files in exported packages.

### UI Table Virtualization, Charts, Search/Sort & Live Workload Frame Impact (Stress Dataset `231,695` World Entities + `1,000,000` SQLite Rows)

| Benchmark Workload | Windows Release (`Greenlight.exe`) | Pixel 7 Release APK | Budget Check & Notes |
|---|---|---|---|
| **Table A: `Conv_250`** (`250` rows, `2,000` ctrls) | `ui=1.755ms`, scroll `p50=44.727ms`, `22.36 FPS` | `ui=2.311ms`, scroll `p50=42.962ms`, `23.28 FPS` | Misses `<16.7ms` scroll budget (expected anti-pattern) |
| **Table B: `Paginated_50` / `100` / `250`** | `50: 59.99 FPS` · `100: 52.62 FPS` · `250: 22.25 FPS` | `50: 59.89 FPS` · `100: 59.79 FPS` · `250: 22.89 FPS` | Page size `<=50` holds `~60 FPS` |
| **Table C: `Virtualized_Pool14`** (`14` rows, `112` ctrls) | `back=0.003ms`, `bridge=0.008ms`, `ui=0.082ms`, `tot=0.098ms`, scroll `p50=16.668ms`, `p95=16.840ms`, **`60.00 FPS`** | `back=0.002ms`, `bridge=0.010ms`, `ui=0.088ms`, `tot=0.106ms`, scroll `p50=16.751ms`, `p95=18.285ms`, **`59.70 FPS`** | **Recommended architecture** (`O(14)` constant UI pool) |
| **Search/Sort: `Studios_500_CashDESC`** | Native `0.065ms` · SQLite `1.953ms` · Parity `true` | Native `0.149ms` · SQLite `3.630ms` · Parity `true` | `< 100 ms` PASS |
| **Search/Sort: `Actors_5k_PopDESC`** | Native `0.674ms` · SQLite `1.649ms` · Parity `true` | Native `1.651ms` · SQLite `5.382ms` · Parity `true` | `< 100 ms` PASS |
| **Search/Sort: `Movies_25k_YearDESC`** | Native `3.333ms` · SQLite `4.137ms` · Parity `true` | Native `8.057ms` · SQLite `14.166ms` · Parity `true` | `< 100 ms` PASS |
| **Search/Sort: `Screens_200k_CapDESC`** | Native `32.254ms` · SQLite `23.062ms` · Parity `true` | Native `49.990ms` · SQLite `26.840ms` · Parity `true` | `< 100 ms` PASS |
| **Search/Sort: `FinRec_1M_AmtDESC`** | Uncached `170.918ms` · **Cached page `0.014ms`** · SQLite `115.864ms` · Parity `true` | Uncached `111.817ms` · **Cached page `0.024ms`** · SQLite `74.526ms` · Parity `true` | Uncached full-million-row sort misses `<100ms` (SQLite `74.526ms` passes on And, `115.864ms` near-miss Win); **cached scroll `0.014/0.024ms` PASS**; dispatch heavy 1M sorts async via `submit_async_table_query` |
| **SQLite 1M Populate + WAL Parity** | `6,378.617 ms` I/O (`69.476 MB`), `snap=0.895ms` | `3,912.549 ms` I/O (`69.476 MB`), `snap=0.570ms` | UI thread remains unblocked |
| **Concurrent WAL Readers during 25×200 Writes** | Writer `769.320ms`, `0` busy, reader `p50=21.105` / `p95=24.464ms`, `0` fails, **`60.03 FPS`** | Writer `694.248ms`, `0` busy, reader `p50=9.194` / `p95=18.299ms`, `0` fails, **`59.38 FPS`** | Reader `p95 < 100 ms` & `60 FPS` UI PASS |
| **Background Stress Sustained `365d`** | `native=11.063ms`, `snap=2.015ms`, `tot=13.083ms`, `fp=0x2c3b7fdba3676cb4` (`exact`) | `native=8.176ms`, `snap=1.294ms`, `tot=9.496ms`, `fp=0x2c3b7fdba3676cb4` (`exact`) | Preserves T1.3.1 v2 fingerprint |
| **Background Stress Booking `1M` + BO `200k`** | Bk `734.939ms` (`60.02 FPS`); BO `207.867ms` (`60.04 FPS`, `fp=0xf5de5e8040d90f6d`) | Bk `777.702ms` (`59.66 FPS`); BO `214.202ms` (`59.93 FPS`, `fp=0xf5de5e8040d90f6d`) | UI remains `~60 FPS` during heavy async jobs |
| **Canvas Chart (`3,650` pts -> `180` rendered)** | `prep=1.329ms`, `draw=0.553ms`, `0` children, `p95=16.739ms` | `prep=3.085ms`, `draw=1.934ms`, `0` children, `p95=18.339ms` | Single-`CanvasItem` `0`-child draw PASS |
| **9-Page Nav (27 switches) & HUD Throttle** | Nav `p50=2.060ms` / `p95=3.726ms` (`60.07 FPS`); `100..1000ms` `59.99..60.08 FPS` | Nav `p50=5.121ms` / `p95=7.499ms` (`60.97 FPS`); `100..1000ms` `59.50..60.03 FPS` | Scene node count locked at **`279` nodes** |

### Process Memory & Section 14 Android Rendering Breakdown

- **Windows Standalone Memory (Debug vs. Release, `Greenlight.exe`)**:
  - Release MinimalBlank (`dev`): `148.953 MiB` WS (`161.449 MiB` Priv); Release T0 `-- --t0`: `166.555 MiB` WS (`8/8` Passed); Release T1.8 Idle: `165.004 MiB` WS (`161.742 MiB` / `181.461 MiB` Priv in bench start) -> **Stress Active**: `334.234 MiB` RSS (`Peak 363.625 MiB`, `Private 367.191 MiB`) -> **Post-Destroy**: `190.367 MiB` RSS (`215.172 MiB` Priv).
  - **1-Minute Continuous Stability Run (`--stability-mins=1`)**: Completed **`144` full create-sim-navigate-destroy cycles** in Windows Release; RSS held flat from Cycle 5 (`176.258 MiB`) to Cycle 144 (`171.969 MiB`), **`Peak 177.371 MiB` unchanging across cycles `15..144`**, scene nodes fixed at **`279`**, objects `2,086 -> 2,090` (`0` unbounded growth).
- **Android Physical Pixel 7 Memory & Rendering Breakdown (`dumpsys meminfo -d` + `/proc/self/status`)**:
  - **Minimal Blank Scene (NO GDExtension)**: Debug **`294.23 MiB` Total PSS** (`389.80 MiB` RSS); Release **`254.95 MiB` Total PSS** (`345.34 MiB` RSS: `Graphics 130.68 MiB` [`EGL 80.97 + GL 49.71`], `Native Heap 61.75 MiB`, `Code 40.46 MiB`, `Java Heap 7.52 MiB`); Release with `viewport` `1280×720` (`keep`): **`231.28 MiB` Total PSS** (`Graphics 93.46 MiB`).
  - **Full T1.8 Dashboard + GDExtension**: Release (`canvas_items` expand): Idle **`287.18 MiB` Total PSS** (`377.98 MiB` RSS), Active Stress (`PopulateSQLite_1M` live `dumpsys meminfo -d`) **`339.30 MiB` Total PSS** (`432.10 MiB` RSS), Peak `/proc/self/status` `VmHWM = 487.246 MiB` (`510.915` decimal MB, `< 512 MiB` large-world budget but exceeding `500.0` decimal MB; full combined Booking+BO stress Total PSS via `dumpsys meminfo -d` is **not established** by native peak `VmHWM` alone and remains open for T1.9), Post-Destroy **`310.56 MiB` Total PSS**; `6/6` stability cycles flat (`320.97..321.28 MiB` RSS, `279` nodes). Release with `viewport` `1280×720`: Idle **`265.35 MiB` Total PSS** (`GL mtrack` drops `51.71 -> 33.51 MiB`).
  - **Idle Budget Finding**: Android Release Idle (`287.18 MiB` PSS) exceeds the preliminary `200 MiB` target primarily because bare Godot `4.7.2` + Android ARM Mali-G710 GLES swapchain/driver already starts at **`254.95 MiB` PSS** without any project C++ code (`+32.23 MiB` incremental footprint from GDExtension + T1.8 UI).

### Known T1.8 Misses, Limitations & Open Items for T1.9 / T1.10

- **Documented Screening Budget Misses & Unestablished Metrics**:
  1. **Cold `1M` financial sort > `100 ms`**: Synchronous cold native `FinRec_1M_AmtDESC` sort takes `170.918 ms` (Win Release) / `111.817 ms` (Pixel 7 Release) and SQLite `115.864 ms` (Win) (`74.526 ms` And), though cached subsequent pages take `0.014–0.024 ms` and async queries remain available (`submit_async_table_query`).
  2. **Android idle Total PSS > `200 MiB`**: `287.18 MiB` Release default (`265.35 MiB` at `720p` `viewport`).
  3. **Frame-time `p95` > `16.67 ms`**: Measured `16.870 ms` Win Release Idle (`16.840 ms` `Pool14` scroll) and `18.785 ms` Pixel 7 Release Idle (`18.285 ms` `Pool14` scroll), with `Conv_250`/`Paginated_250` dropping to `20–23 FPS`.
  4. **Android Full-Stress Total PSS Not Established**: Peak `/proc/self/status VmHWM` (`487.246 MiB` = `510.915 MB`) reflects process RSS at `Stress_Full_Active`, whereas `dumpsys meminfo -d` (`339.30 MiB PSS`) was sampled earlier during `PopulateSQLite_1M` (`432.10 MiB` RSS); full-stress Total PSS and peak `> 500 decimal MB` check carry into T1.9.
  5. **Extended `>= 30`-Minute Stability Outstanding**: T1.8 completed `1`-minute Windows stability (`144` cycles) and `6`-cycle Android stability; multi-hour / 30+ minute soak runs remain T1.9 scope.
- **Worker & Fixture Semantics**: Bounded `512`-entry `client_command_id` FIFO wraps cleanly in memory and is not durable career idempotency; `DashboardRuntime` tracks `state_revision`, labels SQLite `financial_record`/`movie`/`actor`/`screen`/`studio` tables as static benchmark fixtures (`sqlite_is_static_benchmark_fixture`), refuses false parity across simulation mutations, and logs `dropped_completed_count` on completed-queue eviction. Android Release `Greenlight.apk` is aligned unsigned pending a project owner release keystore (`Greenlight-local-signed.apk` used locally; never committed).

## T1.9 — Cross-Platform Comparative Performance & Optimization

Full comparative experiments, stage-by-stage Android `dumpsys meminfo -d` tables, ELF template analysis, renderer/idle-power trade-offs, and 30-minute soak records are documented in [T1_9_CROSS_PLATFORM_PERFORMANCE.md](file:///E:/GreenLight/docs/development/T1_9_CROSS_PLATFORM_PERFORMANCE.md).

### Summary of Measured Improvements & Preserved Open Items (`3` Sessions per Platform)

- **Native & Godot Correctness Regression**: **`187/187` C++ tests** passing on both Windows x86_64 MSVC and Google Pixel 7 ARM64 (`WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`, `DB 26/26`, `TX 26/26`, `BK 28/28`, `BO 30/30`, **`IT 25/25`** incl. `IT-022`–`IT-025`), plus **`GD-001`–`GD-010` (`10/10`)**, preserved **T0 `8/8`**, and bidirectional WAL online backup (`PASS`).
- **Financial Sorting (`FinRec_1M_AmtDESC` Cold `1,000,000` Rows)**:
  - Standalone `greenlight_financial_sort_benchmark` A–G comparison rejected Candidate `F idx_fin_amount_id` (`+15.9826 MB` / `+23%` DB size, `+39%/+51%` index build, `+91.7%/+41.1%` 100k pre-indexed INSERT penalty) and **retained `C4-Covering-9`**.
  - Sync prefix `offset + page_size <= 512` routed to L1-resident Bounded K-Heap (`~4–12 KB`): standalone `3.13–7.23 ms` Win / `1.78–1.91 ms` And; integrated Godot `FinRec_1M_AmtDESC` top-50 median fell from `170.918 ms -> 3.637 ms` Win (**`47×` faster**) and `111.817 ms -> 3.463 ms` Pixel 7 (**`32×` faster**, top `25..250` all `<= 5.05 ms`).
  - Uncached deep slices (`offset=500,000`) and SQLite `>50k` queries automatically route async via `should_route_query_async` + `submit_async_table_query`, keeping UI smooth (`59.96 FPS` Win / `59.65 FPS` And during `167.4/121.4 ms` worker sort) and warming `sort_cache_` (`0.021 ms` Win / `0.045 ms` And subsequent hits), with `BenchmarkTablePanel` stale-token supersession verified (`total_dispatches=2`, `stale_drops=2`, `final_matching=1,000,000` across `3/3` runs per platform).
- **Snapshot Deduplication & Full Android `dumpsys meminfo -d` Stages (`Pixel 7 Release`)**:
  - `ImmutableDatasetSnapshot` (`shared_ptr<const vector>` for `200k` screenings / `25k` BO movies + `partial_sort` top-16 + eager release of `24 MB`/`18 MB` staging buffers + `on_app_paused()` cache clear): Windows Idle WS dropped `165.004 -> 151.77 MiB` (`-13.23 MiB`); Pixel 7 unpaused Stress `VmHWM` dropped `487.246 -> 466.42 MiB` (`489.08 decimal MB < 500 MB`).
  - Complete Pixel 7 `dumpsys meminfo -d`: Bare Godot Minimal Blank (No GDExtension) `241.69 MiB` PSS (`Graphics 110.16 MiB` [`EGL 60.73 + GL 49.44`]) -> T0 Scene `275.01 MiB` -> Dashboard Idle `269.29 MiB` (`295.36 MiB` pre-run; Debug `317.43 MiB`) -> MVP `276.03 MiB` -> Medium `274.41 MiB` -> Stress World `246.22 MiB` -> **Full Stress Active `412.47 MiB` Total PSS (`482.01 MiB` RSS, `Native Heap 213.27 MiB`, `Graphics 140.36 MiB`)** -> Post-Destroy `277.01 MiB` PSS.
- **Renderer, Resolution, Idle Power & Custom Templates**:
  - **Retain `gl_compatibility` (`OpenGL 3.3` / `GLES 3.2` `canvas_items`)**: `Mobile` (`D3D12`/`Vulkan`) and `Forward+ Vulkan` add `+142..+428 MiB` Win idle / `+137..+156 MiB` Android idle (`568.57 MiB` Stress PSS on Pixel 7); `viewport 540p` lowers idle PSS to `248.23 MiB` but blurs dense financial UI text.
  - **`OS.low_processor_usage_mode = true`**: `-75.8%` Win (`1.484 -> 0.359 s` / 8s) and `-78.6%` Android (`234 -> 50` ticks / 7s) idle CPU with `-13.57 MiB` Android PSS (`264.58 MiB`) and instant `7.29 ms` mobile wake frame (`Investigate / Adopt` in T2).
  - **Custom Template ELF Inspection**: `libgodot_android.so` (`71.11 MB` raw / `24.02 MB` compressed = `82.7%` of APK vs our `2.43 MB` `.so`) compiles unused `OpenXR` (`650` matches), `JoltPhysics`, `GodotPhysics2D/3D`, `Vulkan`, `NavigationServer3D`; `android_source.zip` contains precompiled `.aar` (`0` C++ source files). Official template retained through T1–T4.
- **Extended `>= 30`-Minute Mixed Stability Soaks**:
  - **Windows Release (`30.00 min`, `3,478` cycles)**: `Peak RSS 299.227 MiB` flat from min `7.00` to `30.00` (end `122.973 MiB`), `nodes = 279`, `objs = 2,084 -> 2,106`, `drop = 0`, `wal_b = 0`.
  - **Pixel 7 Release (`30.01 min`, `2,951` cycles + `5` Pause/Resume `KEYCODE_HOME` interrupts)**: `same_pid = True` across all 5 resumes, `VmHWM = 412.277 MiB` frozen flat min `1.07..29.26`, `TOTAL PSS 295,637 KiB -> 262,982 KiB` (`0` upward drift), `nodes = 279`, `objs = 2,113`, `drop = 0`, battery temp `35.7 °C -> 36.6 °C` (`+0.9 °C`), `0` crashes/ANRs.
- **Unresolved Open Items**: Android idle PSS (`269.29–295.36 MiB`) still exceeds the preliminary `200 MiB` budget due to Godot `4.7.2` + Mali-G710's `241.69 MiB` empty-scene baseline; 60 Hz compositor VSync jitter remains `16.92 ms` Win / `19.26 ms` And `p95` (`> 16.67 ms`); low/mid-range Android 4 GB phones remain untested.

## Upcoming Benchmarks

- [x] T1.2 — Procedural entity generation
- [x] T1.3 — Autonomous studio simulation
- [x] T1.4 — SQLite insertion and queries
- [x] T1.5 — SQLite transactions
- [x] T1.6 — Ticket booking simulation
- [x] T1.7 — Box office calculation
- [x] T1.8 — Godot dashboard performance & native integration
- [x] T1.9 — Windows vs Android performance
- [ ] T1.10 — Optimization and final report
