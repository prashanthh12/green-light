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

## Upcoming Benchmarks

- [x] T1.2 — Procedural entity generation
- [x] T1.3 — Autonomous studio simulation
- [ ] T1.4 — SQLite insertion and queries
- [ ] T1.5 — SQLite transactions
- [ ] T1.6 — Ticket booking simulation
- [ ] T1.7 — Box office calculation
- [ ] T1.8 — Godot dashboard performance
- [ ] T1.9 — Windows vs Android performance
- [ ] T1.10 — Optimization and final report