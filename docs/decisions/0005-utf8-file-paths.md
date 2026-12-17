# ADR 0005 — UTF-8 is the only string encoding for file paths

- **Status:** Accepted (T2)
- **Date:** 2026-12-14

## Context

Godot passes paths as UTF-8 and SQLite opens UTF-8 paths. On Windows, `std::filesystem::path(std::string)` and `path::string()` use the ANSI code page instead. A user folder such as `C:\Users\José\AppData\…` would then be corrupted, and saves would fail to open or be written somewhere else.

## Decision

Every crossing between `std::string` and `std::filesystem::path` goes through `core/platform/utf8_path.h`:

- `path_from_utf8` converts a UTF-8 string to a path.
- `utf8_from_path` converts a path to a UTF-8 string.
- `with_suffix` appends `-wal`, `-shm` and similar suffixes without an encoding round trip.

This applies to the career service, runtime, schema validation and the shared SQLite backup routine.

## Consequences

- The career test suite runs inside a `greenlight_career_tests_Ünïcødé` directory, so every CR case exercises non-ASCII paths.
- Older T1 benchmark code that still uses `path::string()` is ASCII-only. That is acceptable for benchmark folders and should migrate when touched.
