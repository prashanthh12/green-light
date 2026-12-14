# T1.9 — Cross-Platform Comparative Performance & Optimization

## Overview

Milestone **T1.9** executes controlled comparative experiments, targeted native optimizations, Android Total PSS profiling, renderer/idle-power comparisons, export-template ELF feasibility analysis, and **30-minute extended mixed-workload stability soaks** across the integrated Godot `4.7.2.stable` application on **Windows x86_64** and **Google Pixel 7 Android ARM64**.

All historical T0–T1.8 baseline results are preserved in [T1_PERFORMANCE_BENCHMARKS.md](file:///E:/GreenLight/docs/development/T1_PERFORMANCE_BENCHMARKS.md) and under the local unchanged baseline archive `builds/t18_baseline/`.

---

## 1. Hardware & Software Test Environments

| Component | Windows Reference Desktop | Physical Android Device |
|---|---|---|
| **Device / Platform** | Custom Desktop (`x86_64`) | Google Pixel 7 (`panther`, `arm64-v8a`) |
| **OS / Kernel** | Microsoft Windows 11 Pro (`10.0.26300`) | Android 17 (`SDK 37`, Kernel `6.1.162 aarch64`) |
| **CPU / SoC** | Intel Core i5-11400F @ 2.60 GHz (`6 cores / 12 threads`) | Google Tensor G2 (`gs201`) |
| **GPU / Driver** | NVIDIA GeForce GTX 1650 (`32.0.16.1088` / OpenGL `3.3.0` / Vulkan `1.4.341`) | ARM Mali-G710 (`OpenGL ES 3.2 v1.r54p3` / Vulkan) |
| **System RAM** | `16,639,536 KiB` (`15.87 GiB` / ~16 GB) | `7,647,536 KiB` (`7.29 GiB` / ~8 GB) |
| **Display** | `1280×720` windowed (`60 Hz` VSync / `144 Hz` Vulkan uncapped) | `2400×1080` landscape (`60 Hz` / `45 Hz` adaptive LTPO) |
| **C++ Toolchain / SQLite** | MSVC C++20 (`/O2`) · Godot `4.7.2.stable` · SQLite `3.54.1` | Android NDK `28.1.13356709` Clang `-O2` (API 24+) · SQLite `3.54.1` |

---

## 2. Preserved T1.8 Reference Baseline vs. Optimized T1.9 (3-Session Medians)

Clean release exports (`Greenlight.exe` with `gl_compatibility` OpenGL 3.3 and `Greenlight-local-signed.apk` with `gl_compatibility` `canvas_items` GLES 3.2) were executed across **three independent sessions (`S1` / `S2` / `S3`)** on each platform:

| Metric | T1.8 Win Baseline | T1.9 Win (`S1 / S2 / S3`, Med) | T1.8 Pixel 7 Baseline | T1.9 Pixel 7 (`S1 / S2 / S3`, Med) | Target / Status |
|---|---|---|---|---|---|
| **Dashboard Idle Memory** | `165.004 MiB` WS | `151.13 / 151.77 / 151.89` (**`151.77 MiB` WS**) | `287.18 MiB` Total PSS | `275,749 KiB` (**`269.29 MiB`** PSS; `295.36 MiB` pre-run idle; `282.93 MiB` RSS med) | Win PASS · **And > 200 MiB MISS** (Godot bare base = `241.69 MiB` PSS) |
| **Stress World Live** | — | `171.26 / 171.12 / 171.07` (**`171.12 MiB` WS**) | — | `252,129 KiB` (**`246.22 MiB` PSS**, `289.05 MiB` RSS med) | Distinct from full stress |
| **Full Stress Active** | `334.234 MiB` RSS | `344.73 / 325.89 / 343.34` (**`343.34 MiB` WS**) | `459.715 MiB` RSS (PSS unverified) | `422,369 KiB` (**`412.47 MiB` PSS**, `482.01 MiB` RSS) | Measured with live `dumpsys meminfo -d` |
| **Full Stress Peak Memory** | `363.625 MiB` Peak WS | `358.84 / 340.02 / 357.46` (**`357.46 MiB` Peak WS**) | `487.246 MiB` `VmHWM` (`510.92 MB`) | `413.38 / 467.88 / 466.42` (**`466.42 MiB` `VmHWM`** / `489.08 decimal MB`) | Win PASS (`<=1 GB`) · **Pixel 7 PASS `< 500 decimal MB` (`489.08 MB`)** in unpaused runs (`413.38 MiB` w/ zRAM trim in stage-hold run) |
| **Post-Destroy Memory** | `190.367 MiB` WS | `199.34 / 181.25 / 199.83` (**`199.34 MiB` WS**) | `310.56 MiB` PSS | `283,659 KiB` (**`277.01 MiB` PSS**) | Clean `-135.46 MiB` PSS release on destroy |
| **Idle Frame `p95` (`60Hz`)** | `16.870 ms` | `16.946 / 16.918 / 16.894` (**`16.918 ms`**) | `18.785 ms` | `19.263 / 22.967 / 19.184` (**`19.263 ms`**) | VSync compositor jitter exceeds `16.67 ms` (`cpu_p95` mobile `24.97–59.0 ms`) |
| **Virtualized `Pool14` Table** | `0.098 ms`, `60.00 FPS` | `0.100–0.103 ms`, `59.97–60.02 FPS`, scroll `p95=16.87–17.12 ms` | `0.106 ms`, `59.70 FPS` | `0.103–0.120 ms`, `59.21–59.89 FPS`, scroll `p95=18.25–18.70 ms` | Constant `14` row nodes (`112` ctrls) |
| **Cold `FinRec_1M_AmtDESC` (`top 50`)** | `170.918 ms` (Full sort) | `5.074 / 3.637 / 2.979` (**`3.637 ms`**) | `111.817 ms` (Full sort) | `2.674 / 3.995 / 3.463` (**`3.463 ms`**) | **`47×` Win / `32×` And faster (`< 16.67 ms` & `< 100 ms` PASS)** |
| **Warm Nav `p95` (27 switches)** | `3.726 ms` | `3.941 / 2.347 / 2.746` (**`2.746 ms`**) | `7.499 ms` | `7.159 / 10.159 / 9.504` (**`9.504 ms`**) | `279` fixed scene nodes |

---

## 3. Financial Sorting Optimization (`FinRec_1M_AmtDESC`)

Measured standalone via `greenlight_financial_sort_benchmark` (`engine/benchmarks/financial_sort_main.cpp`) on Seed `2026` Stress (`1,000,000` `FinancialRecord` structs, `32 B` each = `32 MB` raw):

### Strategy Comparison Matrix (`Windows MSVC` / `Pixel 7 ARM64`)

| Strategy | Description | Top 25 (ms) | Top 50 (ms) | Top 100 (ms) | Top 250 (ms) | ASC Top 50 (ms) | Deep `Mid 500k` (ms) | Deep `Tail 999,750` (ms) | Extra Memory / Notes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| **A. Full `SortPair24`** | Previous T1.8 baseline (`std::sort` all `1M`) | `218.70 / 89.22` | `186.63 / 89.22` | `172.97 / 88.50` | `209.58 / 88.27` | `188.05 / 87.54` | `188.54 / 88.52` | `182.30 / 88.59` | `+26.76 / +26.60 MiB` RSS spike; **REJECT default** |
| **B. `partial_sort` `16B`** | Compact `16B` pair partial sort | `10.68 / 10.32` | `10.39 / 10.19` | `10.38 / 9.74` | `9.05 / 9.65` | `9.99 / 9.57` | N/A | N/A | Requires copying `16 MB` (`1M × 16 B`) scratch vector |
| **C1. Bounded K-Heap (`<=512`)** | L1-resident max-heap (`<=12 KB`), `0` large buffer | **`7.23 / 1.79`** | **`3.75 / 1.82`** | **`6.16 / 1.83`** | **`3.13 / 1.91`** | **`3.81 / 1.78`** | N/A | N/A | **`~4–12 KB` scratch**, `0` RSS spike, exact parity (**ADOPT sync L1 path**) |
| **C2. Deep `nth_element` `16B`** | `O(N)` selection + `partial_sort` (`offset+page > 512`) | `11.83 / 10.14` | `10.24 / 10.12` | `12.27 / 9.65` | `8.38 / 9.71` | `10.13 / 9.48` | **`28.79 / 18.34`** | **`24.89 / 16.09`** | `16 MB` transient pair vector (`ADOPT sync fallback / parity`) |
| **D. Cached Sorted Index** | Warm `CachedSortOrder` slice lookup | `0.0020 / 0.0005` | `0.0014 / 0.0007` | `0.0017 / 0.0008` | `0.0027 / 0.0009` | — | `0.0019 / 0.0011` | `0.0022 / 0.0015` | `4 MB` (`1M × uint32_t`), evicted on `state_revision` or pause |
| **E. SQLite `C4-Covering-9`** | Existing `PRAGMA query_only` WAL reader query | `135.46 / 79.97` | `99.99 / 79.13` | `123.48 / 79.16` | `137.38 / 79.60` | `112.78 / 78.85` | `10,819.2 / 2,206.11` | `11,274.2 / 3,140.89` | Deep `OFFSET` scans B-tree; **always route async** (`>50k`) |
| **F. Candidate `idx_fin_amount_id`** | Extra covering index `(amount_minor, id, ...)` | `0.104 / 0.013` | `0.045 / 0.016` | `0.037 / 0.023` | `0.058 / 0.043` | `0.061 / 0.051` | `33.56 / 8.52` | `42.26 / 16.12` | **`+15.9826 MB`** DB (`+23%`), `+39%/+51%` build, `+91.7%/+41.1%` 100k INSERT cost -> **REJECT** |
| **G. Worker `AsyncTableQuery`** | Non-blocking worker build + cache warm | `—` | `—` | `—` | `—` | `—` | Wait `0.052 / 0.015 ms`, Tot `214.3 / 105.3 ms` | `—` | Keeps Godot main thread at `~60 FPS` (**ADOPT auto-async policy**) |

### Integrated Godot Top-N & Async Deep Slice Validation (`FinRec_1M`, 3 Sessions)

| Scenario | Windows Release Medians | Pixel 7 Release Medians | Outcome |
|---|---|---|---|
| **Sync Top `25 / 50 / 100 / 250`** | `2.985 / 2.970 / 3.044 / 3.373 ms` (`route_async=false`) | `1.791 / 1.722 / 1.762 / 1.881 ms` (`route_async=false`) | Instant main-thread Bounded K-Heap (`< 5 ms` visible!) |
| **Deep `offset=500,000` (`AsyncTableQuery`)** | `route_async=true`, queue `0.038 ms`, native `167.42 ms`, visible `181.92 ms`, UI **`59.96 FPS` (`p95=16.84 ms`)** | `route_async=true`, queue `0.170 ms`, native `121.44 ms`, visible `132.29 ms`, UI **`59.65 FPS` (`p95=17.54 ms`)** | Zero UI frame hitch during `1M`-row background cache build |
| **Post-Warm Deep Page (`offset=500,050`)** | `warm_route_async=false`, **`0.021 ms`** (`< 0.04 ms`) | `warm_route_async=false`, **`0.045 ms`** (`< 0.08 ms`) | Instant scroll/jump once async sort warms `sort_cache_` |
| **`BenchmarkTablePanel` Stale Supersession** | `total_dispatches=2`, `stale_drops=2`, `final_matching=1,000,000` (`3/3` runs) | `total_dispatches=2`, `stale_drops=2`, `final_matching=1,000,000` (`3/3` runs) | Deterministic token supersession across rapid UI edits |

**Routing & Index Decision**: **Retain `C4-Covering-9`** (`REJECT` Candidate `F idx_fin_amount_id` due to `+15.98 MB` DB growth and `+41–92%` write penalty). Automatically route uncached SQLite (`>50,000` rows) or uncached deep native queries (`>50,000` rows and `offset + page_size > 512`) through `AsyncTableQuery`, while synchronous `offset + page_size <= 512` executes inline via Bounded K-Heap (`~1.7–5.0 ms`).

---

## 4. Stage-by-Stage Android & Windows Application Memory Investigation

Measured on **Google Pixel 7 Release APK** via `adb shell dumpsys meminfo -d` + `/proc/<pid>/status` (`KEYCODE_F8` deterministic stage holds) and on **Windows 11 Release** via `MEMORY_PROFILER` + `Process`:

### Pixel 7 Full Application Breakdown (`dumpsys meminfo -d` + `/proc/<pid>/status`)

| Stage / Configuration | Total PSS (KiB / MiB) | Total RSS (MiB) | Swap PSS (MiB) | Native Heap PSS (MiB) | Graphics (`EGL + GL`) (MiB) | Code PSS (MiB) | Java Heap PSS (MiB) | `/proc VmHWM` (MiB) | `RssAnon` (MiB) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| **Minimal Blank (No GDExt, Release)** | `247,495` (`241.69`) | `339.73` | `0.13` | `52.38` | `110.16` (`60.73 + 49.44`) | `56.30` | `7.45` | `286.02` | `85.23` |
| **T0 Scene (`main.tscn`, Release)** | `281,614` (`275.01`) | `361.58` | `0.14` | `54.09` | `132.27` (`80.97 + 51.30`) | `72.96` | `7.68` | `283.18` | `84.10` |
| **Dashboard Idle (`T18_Dashboard_Idle`)** | `275,749` (`269.29`)* | `360.10` | `0.09` | — | — | — | — | — | — |
| *(Pre-Run Settled Idle Baseline)* | `302,450` (`295.36`) | `384.65` | `0.16` | `71.75` | `132.90` (`80.97 + 51.93`) | `74.77` | `7.51` | `302.12` | `101.76` |
| **Dashboard Idle (Debug APK)** | `325,045` (`317.43`) | `410.48` | `0.10` | `78.77` | `132.68` (`80.97 + 51.71`) | `72.76` | `15.76` | `327.28` | `120.24` |
| **MVP World Live (`1,780` entities)** | `282,652` (`276.03`) | `364.76` | `0.86` | `67.88` | `136.13` (`80.97 + 55.16`) | `58.00` | `2.80` | `302.12` | `97.10` |
| **Medium World Live (`26,325` entities)** | `280,994` (`274.41`) | `356.17` | `7.47` | `61.38` | `136.13` (`80.97 + 55.16`) | `57.46` | `2.80` | `302.12` | `90.44` |
| **Stress World Live (`231,695` entities)** | `252,129` (`246.22`) | `316.67` | `18.45` | `51.32` | `134.30` (`80.97 + 53.33`) | `30.40` | `2.80` | `302.12` | `80.29` |
| **Full Stress Active (`Sim+1M Bk+200k BO+1M Fin`)** | **`422,369` (`412.47`)** | **`482.01`** | `18.38` | **`213.27`** | **`140.36` (`80.97 + 59.39`)** | `28.82` | `2.82` | **`413.38`** (`466.42` unpaused med) | `242.02` |
| **Post-Stress Destroy** | `283,659` (`277.01`) | `346.57` | `18.38` | `77.52` | `140.61` (`80.97 + 59.64`) | `28.86` | `2.79` | `413.38` (peak) | `106.54` |

*\*Windows counterparts: Minimal Blank No-GDE `138.08 MiB` WS (`161.61 MiB` Priv); T0 Scene `158.40 MiB` WS (`177.39 MiB` Priv); Release Idle `151.77 MiB` WS; Full Stress `343.34 MiB` WS (`357.46 MiB` Peak WS); Post-Destroy `199.34 MiB` WS.*

### Key Memory Diagnostics & Optimizations Implemented in `DashboardRuntime`

1. **Snapshot Memory Deduplication**: Converted `ImmutableDatasetSnapshot::booking_screenings` (`200k` shows, `~14.4 MB`) and `ImmutableDatasetSnapshot::box_office_movies` (`25k` records) to zero-copy `std::shared_ptr<const std::vector<...>>`; computed `top_movies_` (`16` entries) via `std::partial_sort` without full vector duplication; swapped empty transient booking request (`24 MB`) and settlement input (`14–18 MB`) buffers before publishing snapshots; freed `sort_cache_.indices` on `on_app_paused()` and stripped chart vectors on `!publish_snapshot` jobs.
   - Effect: Windows Idle Working Set fell from `165.004 MiB` (T1.8) to **`151.77 MiB` (`-13.23 MiB`)**, Windows Stress Peak fell `363.625 -> 357.46 MiB`, and Pixel 7 unpaused `VmHWM` dropped **`487.246 -> 466.422 MiB` (`-20.82 MiB`, bringing Pixel 7 peak RSS below `500.0 decimal MB`: `489.08 MB`)**.
2. **Root Cause of `> 200 MiB` Android Idle PSS**: Even a blank single-`Control` Godot `4.7.2` APK with **zero GDExtension** requires **`241.69 MiB` Total PSS** (`110.16 MiB` Graphics [`EGL 60.73 + GL 49.44`], `52.38 MiB` Native Heap, `56.30 MiB` Code) on Android 17 / Mali-G710. The engine architectural `< 200 MiB` idle target cannot be met under stock Godot `4.7.2` templates without engine/graphics restructuring; full `GreenlightEngine` adds only `+27.6–53.7 MiB` over blank Godot.

---

## 5. Worker Stress & Lifecycle Tests (`IT-022`–`IT-025`)

Added in `engine/tests/integration/integration_tests.cpp` and verified **25/25 Passed** on both Windows x86_64 MSVC and Pixel 7 ARM64:

- **`IT-022`**: Verifies `should_route_query_async`, Bounded K-Heap (`25/50/100/250`, ASC/DESC, ties, tail `200..450 <= 512`, filters, empty filters), deep `nth_element` (`offset=50,000`), `AsyncTableQuery` warm cache parity vs SQLite `C4-Covering-9`, and `AdvanceSimulation` `state_revision` cache invalidation.
- **`IT-023`**: Verifies `on_app_paused()` evicts `sort_cache_`, `on_app_resumed()` recovers cleanly, and queued deep `AsyncTableQuery` jobs across world replacement return `RejectedStale`.
- **`IT-024`**: Floods pending queue with concurrent WAL write bursts + `cancel_all_jobs()` (zero hangs/orphans) and invokes `shutdown()` mid-`PopulateSqliteBenchmark(100,000)` (`RejectReason::ShuttingDown` enforced on follow-up submissions, clean worker join).
- **`IT-025`**: Executes `20` rapid cycles (`100` async create/sim/book/settle/destroy commands + `query_table_page`) verifying stable destruction (`has_world=false`) and bounded memory.

---

## 6. Renderer & Resolution Comparison Experiments (Windows & Pixel 7)

| Platform & Variant | Idle Mem | Stress Active Mem | Idle / Nav FPS (`p95`) | Startup | APK Size | Outcome & Decision |
|---|---|---|---|---|---|---|
| **Win `GL Compatibility` (OpenGL 3.3)** | **`169.56 MiB` WS** (`151.77` Release) | `366.60` / **`380.72 MiB` Peak** | `59.98 FPS` (`18.24ms`) · Nav `2.23ms` | `~0.9s` | `37.30 MiB` ZIP | **RETAIN (Default Desktop)** |
| **Win `Mobile` (D3D12 `12_0`)** | `311.62 MiB` WS (`+142 MiB`) | `564.61` / `578.73 MiB` Peak | `144.18 FPS` (`17.33ms`) · Nav `2.68ms` | `~1.4s` | Same PCK | **REJECT** (`+84%` Idle RAM) |
| **Win `Mobile` (Vulkan `1.4`)** | `498.29 MiB` WS (`+329 MiB`) | `746.70` / `760.83 MiB` Peak | `60.66 FPS` (`17.60ms`) · Nav `2.56ms` | `~2.0s` | Same PCK | **REJECT** (`+194%` Idle RAM) |
| **Win `Forward+` (Vulkan `1.4`)** | `597.49 MiB` WS (`+428 MiB`) | `838.45` / `852.58 MiB` Peak | `144.45 FPS` (`17.01ms`) · Nav `2.45ms` | `~2.5s` | Same PCK | **REJECT** (`+252%` Idle RAM) |
| **And `Compatibility` (`canvas_items` 1600×720)** | `269.29 MiB` PSS (`295.36` pre) | **`412.47 MiB` PSS** (`482.01 RSS`) | `57.47–60.25 FPS` (`19.26ms` p95) | **`685–908 ms`** | **`29.04 MB`** | **RETAIN (Default Android)** |
| **And `Compatibility` (`viewport` 1280×720)** | `264.62 MiB` PSS (`Gfx 96.12 MiB`) | `448.53 MiB` PSS (`Gfx 118.35`) | `45.15 FPS` (`45Hz` adapt, `24.8ms` p95) | `1,428 ms` | `29.04 MB` | Minor Graphics saving (`-36.8 MiB` idle Gfx), softer text upscaling; candidate if HUD shrinks |
| **And `Compatibility` (`viewport` 960×540)** | **`248.23 MiB` PSS (`Gfx 92.53 MiB`)** | `417.46 MiB` PSS (`Gfx 103.52`) | `45.02 FPS` (`45Hz` adapt, `24.6ms` p95) | `1,499 ms` | `29.04 MB` | **REJECT** as default (`540p` text blurriness on dense financial tables despite `-47 MiB` Gfx) |
| **And `Mobile` (Vulkan)** | `406.86 MiB` PSS (`Gfx 202.39 MiB`) | **`568.57 MiB` PSS (`670.03 RSS`)** | `44.92 FPS`, Nav `65.5 FPS`, Pause/Resume `OK` | `2,366 ms` (`2.6×`) | `29.04 MB` | **REJECT** (`+137–156 MiB` PSS, slower startup, zero benefit for 2D UI) |

---

## 7. Idle Rendering Power & Responsiveness Comparison

10-second dashboard idle probes (`--idle-probe-ms=10000`, `user/kernel` CPU time via Windows `TotalProcessorTime` and Pixel 7 `/proc/<pid>/stat` 100 Hz jiffies):

| Mode | Win CPU (`8s` idle) | Win `cpu_p50` | Win WS | Pixel 7 CPU (`7s` ticks) | Pixel 7 `cpu_p50 / p95` | Pixel 7 Idle PSS / Battery Temp |
|---|---:|---:|---:|---:|---:|---|
| **Continuous (`low_proc=false`)** | `1.484 s` | `16.720 ms` | `159.01 MiB` | `234 ticks` | `19.79 / 33.93 ms` | `278.16 MiB` · `33.7 °C -> 33.7 °C` |
| **`OS.low_processor_usage_mode=true`** | **`0.359 s` (`-75.8%`)** | **`1.302 ms`** | `151.43 MiB` | **`50 ticks` (`-78.6%`)** | **`7.29 / 16.16 ms`** | **`264.58 MiB` (`-13.57 MiB`)** · `35.1 °C -> 35.1 °C` |
| **`Engine.max_fps = 30`** | `0.797 s` | `2.524 ms` | `152.53 MiB` | `110 ticks` | `9.61 / 140.75 ms` | `284.01 MiB` · `35.1 °C -> 35.1 °C` |
| **`low_proc=true` + `max_fps=30` (Win)** | **`0.172 s` (`-88.4%`)** | **`0.467 ms`** | `152.81 MiB` | — | — | Maximum battery preservation |

**Recommendation (`Investigate` / Candidate Runtime Policy for T2+)**: Enabling `OS.low_processor_usage_mode = true` (`--low-power`) cuts CPU usage by **`75.8%` (Windows) / `78.6%` (Pixel 7)** and drops Android idle PSS by **`-13.57 MiB`** while preserving immediate input-driven wake (`7.29 ms` mobile frame work). We leave `project.godot` at clean Compatibility defaults for T1 parity and recommend adopting `low_processor_usage_mode = true` on idle dashboard screens in T2.

---

## 8. Package Size & Custom Android Export Template Feasibility

| Artifact | T1.8 Baseline | T1.9 Optimized | Installed Footprint / Composition |
|---|---:|---:|---|
| **Windows Release ZIP** | `39,097,939 B` | **`39,114,184 B` (`37.30 MiB`)** | `Greenlight.exe` `109,168,640 B`, `.pck` `85,404 B`, `.dll` `1,943,040 B` (`111.20 MB` core) |
| **Android Release APK (aligned unsigned)** | `29,025,019 B` | **`29,043,135 B` (`27.70 MiB`)** | `Greenlight-local-signed.apk` `29,063,012 B`; Pixel 7 `du -sk`: **`75,635 KiB`** (`lib 47,215 KiB` + `base.apk 28,416 KiB`, excl. `oat/`) |
| **Android Debug APK** | `30,652,737 B` | **`30,673,217 B` (`29.25 MiB`)** | — |

### Custom Template Inspection (`android_release.apk` & `libgodot_android.so`)

Inspected `C:\Users\prash\AppData\Roaming\Godot\export_templates\4.7.2.stable\`:
- **`lib/arm64-v8a/libgodot_android.so`**: **`71,114,944 B`** raw (`24,023,949 B` compressed = **`82.7%` of entire APK!**), whereas our entire GDExtension `libgreenlight.android.template_release.arm64.so` is only **`2,427,232 B`** (`8.4%`, `.text = 1,977,456 B` = `3.9%` of Godot's `.text`), `classes.dex` is `1,785,557 B` (`6.1%`), and `libc++_shared.so` is `454,850 B` (`1.6%`).
- **`llvm-readobj` ELF Sections (`libgodot_android.so`)**: `.text = 50,689,040 B`, `.rodata = 7,983,840 B`, `.eh_frame + hdr = 6,701,136 B`, `.rela.dyn = 4,029,936 B`, `.data.rel.ro = 1,497,552 B`, `.bss = 2,175,384 B`. Binary strings verify unused subsystems compiled into official template: **`OpenXR` (`650` matches), `Vulkan` (`131`), `NavigationServer3D` (`13`), `JoltPhysics` (`6`), `GodotPhysics3D`, `GodotPhysics2D`**.
- **`android_source.zip`** (`214,418,211 B`): Contains **`161` entries, `0` C/C++ files (`cpp_count=0`), `0` `.so` files** — strictly prebuilt `godot-lib.template_release.aar` (`103,251,267 B`) and Gradle wrapper.
- **Decision**: **Retain official Godot `4.7.2` export templates through T1–T4 (`Investigate` for T5/Release)**. Building stripped custom templates (`disable_3d=yes`, `module_openxr_enabled=no`, `module_jolt_physics_enabled=no`, `vulkan=no`) could save an estimated ~35–45% of APK/`.text` size (`~8–11 MB` APK), but requires cloning and maintaining a full external Godot `4.7.2` C++ source fork for every engine upgrade with minimal PSS impact on swapchain-dominated Mali-G710 buffers.

---

## 9. Extended 30-Minute Mixed-Workload Stability Soaks

Both platforms executed continuous mixed cycles (`CreateWorld` MVP/Medium/Stress + `AdvanceSimulation(30d)` + `Booking(5k–50k)` + `BoxOfficeSettle` + periodic `PopulateSqlite(10k/100k)` + `AsyncTableQuery` + `RunConcurrentWriteBurst` + mid-burst `cancel_job` + table sort/scroll + `sample_frames` + `DestroyWorld`):

| Metric | Windows Release (`Greenlight.exe --stability-mins=30`) | Pixel 7 Release APK (`--stability-mins=30`) |
|---|---|---|
| **Measured Wall / Runtime Duration** | **`30.00 min`** exact (`exit=0`) | **`30.01 min`** (`30m37s` script wrap, `exit=0`) |
| **Total Full Cycles Completed** | **`3,478` cycles** | **`2,951` cycles** |
| **Periodic Lifecycle Interrupts** | N/A | **`5` `KEYCODE_HOME` -> relaunch pauses** (`min 5.23, 10.45, 15.68, 20.90, 26.10`, `same_pid=True` every time!) |
| **Scene Nodes / Object Counts** | Nodes **`279 -> 279`** · Objs `2,084 -> 2,106` | Nodes **`279 -> 279`** · Objs `2,113 -> 2,114 -> 2,113` |
| **Queue Overflows (`drop`) / WAL Size** | `drop = 0` · `wal_b = 0` | `drop = 0` · `wal_b = 0` |
| **Peak Resident Memory Over Time** | **`299.227 MiB` flat** from min `7.00` to min `30.00` (end `122.973 MiB` RSS) | **`422,172 kB` (`412.277 MiB`) `VmHWM` frozen flat** from min `1.07` to min `29.26` |
| **Pixel 7 `dumpsys meminfo -d` Trend** | — | Min `1.07`: `295,637 KiB` PSS · Min `7.37`: `351,741 KiB` PSS · Min `22.00`: `246,502 KiB` PSS · Min `29.26`: **`262,982 KiB` PSS** (`SwapPss` stabilized `39,086 KiB`; **0 upward drift**) |
| **Thermal / Battery / Stability** | Smooth `60 -> 145 FPS`, 0 errors | Battery **`74% -> 75%`**, temp **`35.7 °C -> 36.6 °C` (`+0.9 °C`)**, **`55–60 FPS`**, `0` crashes, `0` ANRs |

---

## 10. Candidate Optimization Summary (`Retain` / `Reject` / `Investigate`)

| Candidate | Decision | Evidence Summary |
|---|---|---|
| **Bounded K-Heap (`offset+page <= 512`) + `AsyncTableQuery` auto-routing** | **RETAIN (Adopted)** | Cold `1M` top-N drops `170.9 -> 3.64 ms` Win / `111.8 -> 3.46 ms` And (`< 16.7 ms`); deep pages sort async at `~60 FPS` UI then hit `0.02–0.04 ms` cache |
| **Zero-Copy `shared_ptr` Snapshots + Buffer Trimming + Pause Eviction** | **RETAIN (Adopted)** | `-13.23 MiB` Win Idle WS; Pixel 7 Peak `VmHWM` `487.25 -> 466.42 MiB` (`489.08 MB < 500 MB`) |
| **`C4-Covering-9` SQLite Index Configuration** | **RETAIN** | Rejects Candidate `F` (`idx_fin_amount_id`) which added `+15.98 MB` (`+23%`) DB storage and `+41–92%` pre-indexed write cost |
| **`gl_compatibility` (OpenGL 3.3 Desktop / GLES 3.2 Android `canvas_items`)** | **RETAIN** | Half to one-third the RAM of `Mobile` / `Forward+` Vulkan with fastest startup and crisp HD text |
| **Official Godot `4.7.2` Export Templates (T1–T4)** | **RETAIN / Investigate T5** | `android_source.zip` lacks C++ source; external fork justified only if T5 store packaging needs `< 20 MB` APK |
| **`OS.low_processor_usage_mode = true` on Idle Dashboards** | **INVESTIGATE / Adopt T2** | `-75.8%` Win / `-78.6%` Android idle CPU and `-13.57 MiB` Android PSS (`7.29 ms` mobile wake frame) |
| **`viewport` `540p` Downscaling & `Mobile`/`Forward+` Vulkan** | **REJECT** | `540p` degrades dense table text legibility; `Mobile`/`Forward+` Vulkan adds `+137–428 MiB` idle memory |

---

## 11. Hardware Floor Assessment & Honest Limitations

- **Verified Minimum Tested Floor**:
  - **Windows**: Windows 10/11 `x86_64`, `OpenGL 3.3` capable GPU, `4 GB` system RAM comfortably accommodates `152–358 MiB` Stress peak WS (`~160 MiB` typical).
  - **Android**: `arm64-v8a`, Android 7.0+ (API 24+ verified on Tensor G2 / Mali-G710 / Android 17), `GLES 3.2`, **`>= 4 GB` RAM recommended (`6–8 GB` comfortable)** for large-world stress (`412.47 MiB` Total PSS / `482.01 MiB` RSS); `2 GB` devices are tight once Android OS + launcher (`~1.2 GB`) coexist alongside Godot's `242–412 MiB` Total PSS.
- **Preserved / Unresolved Misses vs Preliminary T1.8 Budgets**:
  1. **Android Idle PSS `> 200 MiB`**: Measured `269.29–295.36 MiB` PSS (`264.58 MiB` with `--low-power`) because bare Godot `4.7.2` (`minimal_blank.tscn`, no GDExtension) already starts at `241.69 MiB` PSS (`110.16 MiB` Mali-G710 Graphics PSS). Requires formal architectural acceptance (`250–300 MiB` Android idle baseline) or engine-level Vulkan/GLES framebuffer rework.
  2. **Frame-time `p95 <= 16.67 ms`**: Compositor VSync jitter still produces `16.89–16.95 ms` Win and `19.18–22.97 ms` Android `p95` (`fps_med = 59.2–60.2`), despite sub-`5 ms` backend/UI updates (`2.0–2.7 ms` Win nav `p95`, `~0.1 ms` `Pool14` apply).
  3. **Hardware Generalization**: Physical Android results are measured exclusively on one flagship-class 2022 device (`Google Pixel 7`); budget/mid-range 4 GB phones (Adreno / PowerVR / Unisoc) remain unverified until T5 device-matrix QA.
  4. **Scope Boundaries**: Benchmark-only synthetic simulation, booking, box office, and SQLite fixtures remain separate from final T2 career save/load migrations.

---

## 12. Post-Optimization Regression & Reproduction Commands

Verified **187/187** native C++ tests passing per platform (`WG 16/16`, `RNG 10/10`, `SIM 18/18`, `SUST 8/8`, `DB 26/26`, `TX 26/26`, `BK 28/28`, `BO 30/30`, `IT 25/25`), **`GD-001`–`GD-010` `10/10`** (Windows Debug/Release + Pixel 7 Release), **T0 `8/8`** (Windows + Pixel 7 Release), and bidirectional WAL online backup (`PASS`):

```powershell
# Standalone C++ financial sort & integration test builds + runs
cd E:\GreenLight\engine\benchmarks
python -m SCons platform=windows -j8
python -m SCons platform=android -j8
E:\GreenLight\builds\benchmarks\greenlight_financial_sort_benchmark.exe
E:\GreenLight\builds\tests\greenlight_integration_tests.exe

# Windows Release 30-min soak & idle power probe
E:\GreenLight\builds\windows\release\Greenlight.exe --auto-bench --auto-quit
E:\GreenLight\builds\windows\release\Greenlight.exe --stability-mins=30 --auto-quit
E:\GreenLight\builds\windows\release\Greenlight.exe --low-power --idle-probe-ms=10000 --auto-quit

# Android regression sweep
powershell -ExecutionPolicy Bypass -File E:\GreenLight\tools\android\run_native_tests.ps1 -DeviceSerial <SERIAL> -SkipExpensiveBenchmarks
```
