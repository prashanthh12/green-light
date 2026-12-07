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

## Upcoming Benchmarks

- [x] T1.2 — Procedural entity generation
- [x] T1.3 — Autonomous studio simulation
- [x] T1.4 — SQLite insertion and queries
- [ ] T1.5 — SQLite transactions
- [ ] T1.6 — Ticket booking simulation
- [ ] T1.7 — Box office calculation
- [ ] T1.8 — Godot dashboard performance
- [ ] T1.9 — Windows vs Android performance
- [ ] T1.10 — Optimization and final report