# T1.8 — Godot Native Integration & Dashboard Architecture

## Overview

Milestone T1.8 integrates The Greenlight's pure C++20 modules (`World`, `SimulationEngine`, `BookingEngine`, `BoxOfficeEngine`, SQLite `WAL + FULL` benchmark repositories, and `memory_profiler`) into Godot `4.7.2` via the `GreenlightEngine` GDExtension class (`game/native/greenlight.gdextension`) and benchmarks a multi-page **Blue Eclipse** diagnostic dashboard on Windows x86_64 and Google Pixel 7 Android ARM64.

All simulation, booking, box-office, and financial calculations remain in pure C++20 inside `DashboardRuntime`, decoupled from Godot scene trees and nodes.

## 1. GDExtension Bridge & Single-Writer Architecture

```mermaid
flowchart LR
    UI["GDScript UI (279 Scene Nodes)"] -->|"Typed Packed* / Dictionary"| BR["GreenlightEngine (GDExtension)"]
    BR -->|"CommandRequest"| Q["Bounded Pending Queue (cap=16)"]
    Q --> W["Single Authoritative Native Worker Thread"]
    W -->|"Mutates"| STATE["World / Sim / Booking / BoxOffice / SQLite Writer"]
    W -->|"Publishes shared_ptr"| SNAP["ImmutableDatasetSnapshot"]
    BR -->|"Lock-free snapshot / O(page_size) / WAL Reader"| SNAP
    BR -->|"drain completed (cap=32)"| UI
```

### Key Ownership & Threading Guarantees (`engine/src/application/dashboard/`)

- **Single Mutable State Owner (`DashboardRuntime`)**: Only the dedicated worker thread owns and mutates `worker_world_`, `worker_sim_`, `worker_booking_`, `worker_box_office_`, `worker_fin_records_`, and write SQLite connections.
- **No Mutable Pointers in GDScript**: `GreenlightEngine` (`engine/src/bridge/greenlight_engine.{h,cpp}`) exposes only value-copied dictionaries, `PackedInt64Array` / `PackedFloat64Array` / `PackedStringArray` columns, job IDs, and hex fingerprints.
- **Bounded Queue, Overflow Policy & Backpressure**: Pending queue capped at `kDefaultMaxPendingCommands = 16`, completed result queue capped at `kDefaultMaxCompletedResults = 32`. Overflow on submission returns `RejectReason::QueueFull` immediately without blocking the Godot main thread. Whenever `completed_queue_` reaches capacity before polling, oldest results are evicted under an explicit observable loss counter (`dropped_completed_count` and `last_dropped_job_id` in `RuntimeQueueStats`).
- **Idempotency Window, Dataset Generation & State Revision**: Every world creation/destruction increments `authoritative_generation_`, and every state-mutating snapshot publish increments `authoritative_revision_` (`state_revision`). Non-zero `client_command_id` values are deduplicated across a bounded `512`-entry active/recent FIFO (`RejectReason::DuplicateCommand`, `command_dedup_is_bounded_window = true`), which rolls over after 512 newer IDs and is explicitly not durable career idempotency. Outdated `expected_generation` or `expected_revision` requests return `is_stale = true` / `JobStatus::RejectedStale`. SQLite reads populate `sqlite_is_static_benchmark_fixture = true`, `sqlite_snapshot_generation`, `sqlite_snapshot_revision`, and `sqlite_snapshot_sim_day`, and `verify_native_sqlite_parity()` refuses false live-persistence parity if in-memory simulation mutates past the SQLite fixture revision.
- **Cooperative Cancellation & Lifecycle Safety**: Long simulation/booking/settlement loops check `is_job_cancelled()` at compact chunk intervals (`30` simulation days or `4,096` operations). Each `JobResult` reports explicit cancellation semantics: `AdvanceSimulation` (`committed_completed_chunks_only`) and `RunConcurrentWriteBurst` (`committed_completed_batches_only`) leave already-committed chunks/batches intact (`state_partially_committed`), whereas `CreateWorld`, `RunBookingWorkload`, and `RunBoxOfficeSettlement` execute atomically (`no_partial_mutation_atomic_swap`) and leave prior committed state untouched on cancellation. `on_app_paused()` sets pause state and cancels pending queued jobs, `on_app_resumed()` resumes processing, and `shutdown()` sets stop flags, wakes the worker, joins `worker_thread_`, and clears state cleanly during `_exit_tree()` / `NOTIFICATION_WM_CLOSE_REQUEST`.
- **Concurrent SQLite Read Isolation**: Main-thread/read queries never share SQLite handles with the worker. SQLite table reads open short-lived `PRAGMA query_only = ON; PRAGMA busy_timeout = 5000;` WAL reader connections on immutable snapshot paths.

## 2. Dashboard UI Architecture & Virtualization (`game/`)

- **Theme**: `game/themes/blue_eclipse_theme.gd` implementing Blue Eclipse (`#0F0E47`, `#272757`, `#505081`, `#8686AC`) with zero green theme styling.
- **9 Dashboard Pages (`game/scripts/dashboard_benchmark.gd`)**: `Overview`, `Studios`, `Movies`, `Actors & Directors`, `Cinema Screens`, `CineBook`, `Box Office`, `Financials`, and `Diagnostics`, plus preserved `[T0 Mode]` switching to `game/scenes/main.tscn` (`8/8` T0 checks intact).
- **Shared Table Host (`game/components/benchmark_table_panel.gd`)**:
  - Hosts a single recycled table instance across entity pages, keeping total scene tree size fixed at **`279` nodes**.
  - Compares `TableArchitectureMode::CONVENTIONAL` (bounded to `250` rows), `PAGINATED` (`25`/`50`/`100`/`250`), and `VIRTUALIZED` (fixed `VISIBLE_POOL_ROWS = 14` rows = `112` child controls driven by `VScrollBar`, preserving selection by entity ID).
  - Supports deterministic multi-column sorting (`id ASC` tie-breaker), substring/ID/parent/minimum filtering, and live toggle between native snapshot paging (`query_native_snapshot`) and SQLite WAL reader paging (`query_sqlite_database`).
- **Zero-Child Charts (`game/components/benchmark_chart.gd`)**: Custom `_draw()` `CanvasItem` line and bar charts (`0` child nodes) with bucket min/max downsampling up to `max_render_points = 180` for `3,650+` point series.
- **Throttled Live Updates**: HUD refresh interval selectable across `100`, `250` (default), `500`, and `1000` ms, avoiding per-frame full-table or unchanged chart rebuilds.

## 3. Native & Godot Correctness Suites

- **C++20 Integration Suite (`engine/tests/integration/integration_tests.cpp`)**: `IT-001`–`IT-021` (`21/21` Passed on both Windows x86_64 and Pixel 7 ARM64), verifying fingerprints, bounded pagination, invalid range handling, sorting/filtering, native vs. SQLite parity, stale generation/revision rejection, `QueueFull`, `dropped_completed_count` overflow tracking, `512`-entry `client_command_id` FIFO wrap-around, explicit chunk vs. atomic cancellation semantics, SQLite static-fixture revision guards, WAL concurrent readers, pause/resume, and shutdown.
- **Godot Scripted GUI Integration Suite (`game/scripts/t18_automation.gd`)**: `GD-001`–`GD-010` (`10/10` Passed in Windows Debug, Windows Release, Android Debug, and Android Release).
- **Cumulative C++ Baseline**: **`183/183`** passing native tests per platform (`WG 16`, `RNG 10`, `SIM 18`, `SUST 8`, `DB 26`, `TX 26`, `BK 28`, `BO 30`, `IT 21`).

## 4. Android Compatibility Rendering & Idle Memory Investigation

Measured on Google Pixel 7 (`panther`, ARM Mali-G710, OpenGL ES 3.2 Compatibility, `2400×1080` physical landscape display) using `adb shell dumpsys meminfo -d`:

| Configuration | Scene / GDExtension | Mode | Total PSS (MiB) | Total RSS (MiB) | Graphics (`EGL + GL`) (MiB) | Native Heap (MiB) |
|---|---|---|---:|---:|---:|---:|
| Minimal Blank APK | `minimal_blank.tscn`, no GDExt | Debug | `294.23` | `389.80` | `120.90` | `68.94` |
| Minimal Blank APK | `minimal_blank.tscn`, no GDExt | Release | `254.95` | `345.34` | `130.68` | `61.75` |
| Minimal Blank (`viewport` 720p) | `minimal_blank.tscn`, no GDExt | Release | `231.28` | `324.32` | `93.46` (`EGL 60.73 + GL 32.73`) | `61.85` |
| T1.8 Dashboard (`viewport` 720p) | `dashboard_benchmark.tscn` + GDExt | Release | `265.35` | `358.28` | `114.48` (`EGL 80.97 + GL 33.51`) | `71.14` |
| T1.8 Dashboard (`canvas_items`) | `dashboard_benchmark.tscn` + GDExt | Release | `287.18` | `377.98` | `132.68` (`EGL 80.97 + GL 51.71`) | `71.64` |
| T1.8 Dashboard (`canvas_items`) | `dashboard_benchmark.tscn` + GDExt | Debug | `300.81` | `391.62` | `132.50` (`EGL 80.97 + GL 51.53`) | `73.25` |

- **Root Cause of `> 200 MiB` Android Idle PSS**: Even a blank single-Control Godot `4.7.2` Release APK with **no GDExtension** consumes **`254.95 MiB` Total PSS** (`231.28 MiB` at 720p `viewport` stretch), driven by base Godot engine code/data (`~40.5 MiB` Code, `~61.8 MiB` Native Heap) plus Android GLES swapchain/driver allocations (`~130.7 MiB` Graphics = `80.97 MiB` `EGL mtrack` + `49.71 MiB` `GL mtrack`). Pressing Home drops `EGL mtrack` to `0 KB`.
- **Incremental GDExtension + UI Overhead**: Adding the entire native simulation/SQLite library (`2.30 MiB` `.so`) and 9-page UI adds only **`+32.23 MiB` Total PSS** in Release (`254.95 -> 287.18 MiB`).
- **T1.9/T1.10 Investigation Scope**: Custom stripped Android export templates (disabling unused 3D/XR/physics modules), Mobile Vulkan renderer testing, and `viewport` resolution scaling remain cleanly deferred to T1.9/T1.10 without modifying the Compatibility renderer in T1.8.

## 5. Reproduction & Export Commands

```powershell
# 1. Build standalone C++20 integration tests (Windows & Android)
cd E:\GreenLight\engine\benchmarks
python -m SCons platform=windows -j8
python -m SCons platform=android -j8

# 2. Build GDExtension shared libraries (Windows MSVC cmd environment + Android NDK)
cd E:\GreenLight\engine
python -m SCons platform=windows arch=x86_64 target=template_debug -j8
python -m SCons platform=windows arch=x86_64 target=template_release -j8
python -m SCons platform=android arch=arm64 target=template_debug -j8
python -m SCons platform=android arch=arm64 target=template_release -j8

# 3. Export Windows & Android builds cleanly
godot --headless --path E:\GreenLight\game --export-debug "Windows Desktop" E:\GreenLight\builds\windows\debug\Greenlight.exe
godot --headless --path E:\GreenLight\game --export-release "Windows Desktop" E:\GreenLight\builds\windows\release\Greenlight.exe
godot --headless --path E:\GreenLight\game --export-debug "Android" E:\GreenLight\builds\android\debug\Greenlight.apk
godot --headless --path E:\GreenLight\game --export-release "Android" E:\GreenLight\builds\android\release\Greenlight.apk

# 4. Run automated Windows GUI benchmarks & 1-minute stability test
E:\GreenLight\builds\windows\release\Greenlight.exe -- --auto-bench --auto-quit
E:\GreenLight\builds\windows\release\Greenlight.exe -- --stability-mins=1 --auto-quit
E:\GreenLight\builds\windows\release\Greenlight.exe -- --t0
```

## 6. T1.9 Follow-On Updates

T1.9 ([T1_9_CROSS_PLATFORM_PERFORMANCE.md](file:///E:/GreenLight/docs/development/T1_9_CROSS_PLATFORM_PERFORMANCE.md)) extended the native runtime and Godot table host while preserving all T1.8 safety contracts:

- Added **`IT-022`–`IT-025`** (`25/25` `integration_tests`, **`187/187` native tests per platform**).
- Added L1 Bounded K-Heap (`offset + page_size <= 512`), `nth_element` deep-slice path, `should_route_query_async` + UI `BenchmarkTablePanel.handle_async_query_result()` auto-routing (`3.64 ms` Win / `3.46 ms` Pixel 7 cold top-50 `FinRec_1M`), zero-copy `shared_ptr<const vector>` snapshot fields for `booking_screenings` & `box_office_movies`, and `on_app_paused()` sort-cache eviction.
- Completed Android `Full Stress Active` `dumpsys meminfo -d` (`412.47 MiB` Total PSS), renderer/idle-power comparisons, custom export-template ELF feasibility analysis, and 30-minute soak tests (`3,478` Win / `2,951` Pixel 7 cycles).
