# T0 — Technical Foundation

## Overview

Project: The Greenlight

Milestone: T0 — Development Environment and Native Integration

Status: Pending final validation

Version: 0.1.0

## Objective

Establish a working cross-platform technical foundation using Godot, GDScript, C++20, GDExtension and SQLite.

## Technology Stack

| Component          | Technology     |
| ------------------ | -------------- |
| Game Engine        | Godot 4        |
| UI Scripting       | GDScript       |
| Simulation Engine  | C++20          |
| Native Integration | GDExtension    |
| Database           | SQLite         |
| Build System       | SCons          |
| Version Control    | Git            |
| Desktop Platform   | Windows x86_64 |
| Mobile Platform    | Android ARM64  |
| Mobile Orientation | Landscape      |
| Renderer           | Compatibility  |

## Development Environment

| Tool             | Installed Version |
| ---------------- | ----------------- |
| Godot            |   4.7.1           |
| godot-cpp        |  godot-4.5-stable |
| godot-cpp commit | e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77              |
| MSVC             | 19.52.37029       |
| Python           | 3.15.2.           |
| SCons            |    v4.11.1.b97f32b9adab83a96af767ec1d7dc8d7a41c7c74           |
| SQLite           |     "3.54.1"      |
| Git              | 2.56.0.windows.2  |
| Java JDK         |      25.0.4.1     |
| Android SDK      | 35.0.0            |
| Android NDK      | 28.1.13356709     |

## Completed Milestones

- [x] T0.1 — Repository and folder structure
- [x] T0.2 — Development tools installation
- [x] T0.3 — Godot project initialization
- [x] T0.4 — C++20 compiler verification
- [x] T0.5 — GDExtension integration
- [x] T0.6 — SQLite integration
- [x] T0.7 — Native integration testing
- [x] T0.8 — Windows standalone build
- [x] T0.9 — Android landscape build
- [ ] T0.10 — Final technical validation

## Integration Test Results

| Test                       | Windows | Android |
| -------------------------- | ------- | ------- |
| Normal revenue calculation | Passed  | Passed  |
| Zero tickets               | Passed  | Passed  |
| Zero ticket price          | Passed  | Passed  |
| Negative ticket count      | Passed  | Passed  |
| Negative ticket price      | Passed  | Passed  |
| Integer overflow           | Passed  | Passed  |
| SQLite transactions        | Passed  | Passed  |
| Invalid database path      | Passed  | Passed  |

## Additional Verification

- [ ] Windows debug executable verified
- [ ] Windows release executable verified
- [ ] Android landscape APK verified
- [ ] SQLite persistence verified
- [ ] Offline execution verified
- [ ] Generated binaries excluded from Git
- [ ] Development tool versions recorded

## Problems Encountered and Resolved

### 1. C++ source path error

Resolved incorrect compilation directory.

### 2. SCons command not recognized

Used Python module invocation:

`python -m SCons`

### 3. C++17 and C++20 compiler flag conflict

Updated SConstruct compiler configuration.

### 4. SQLite source files missing

Corrected SQLite amalgamation source file locations.

### 5. PowerShell executable invocation

Used `.\Greenlight.exe` to launch the executable.

### 6. GitHub large file rejection

Excluded generated build artifacts from Git tracking and cleaned unpushed commit history.

## Architecture

Godot UI → GDExtension → C++20 Engine → SQLite

## Known Limitations

- No actual cinema world simulation implemented yet.
- Current database contains integration test records only.
- Production database migrations are not yet implemented.
- Final UI design is pending.
- Performance benchmarks are pending.
- iOS, macOS and Linux builds are not yet validated.

## Acceptance Criteria

- [ ] All native integration tests pass on Windows and Android.
- [ ] Database persistence works across application restarts.
- [ ] Windows standalone builds run successfully.
- [ ] Android APK runs in landscape orientation.
- [ ] Repository contains source code and configuration without generated binaries.
- [ ] Development environment is documented.

## Next Milestone

T1 — Performance Benchmark Prototype

Benchmark C++ simulation workloads, SQLite operations, Godot rendering and cross-platform resource consumption before implementing the living cinema world.
