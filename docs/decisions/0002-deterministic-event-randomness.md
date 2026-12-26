# ADR 0002 — Deterministic randomness without persisted generator state

- **Status:** Accepted (T2.2/T2.3)
- **Date:** 2026-12-14

## Context

The same seed and rules must produce the same world on Windows (MSVC) and Android (Clang ARM64), and day-by-day play must produce the same results as large jumps (ROADMAP T2.3). A single mutable RNG stream would have to be persisted after every event. It would also make results depend on how time was advanced and on handler registration order.

## Decision

1. **Derived streams:** `derive_seed32(base_seed, domain, key)`, derivation version 1, takes FNV-1a 64 over (version, seed, domain, key) and finishes with splitmix64.
   - World generation uses one stream per phase: `world.markets`, `world.companies`, `world.people`, `world.history` and `world.popularity`.
   - Each event handler gets a fresh `RandomEngine` seeded with `derive_seed32(career seed, event kind, event sequence)`.
   - Event sequence numbers are persisted (`career.next_sequence`), so an event's randomness depends only on its identity.
2. **Recorded scheme, no stored state:** `rng_state` records the derivation scheme (`event_derivation`, version 1). No generator state is stored, so replay, reload and day/week/month stepping see identical draws (CR-013, CR-014).
3. **One draw per statement:** never combine two RNG draws in one expression (`a() + b()`, function arguments, initialiser lists). C++ leaves operand evaluation order unspecified, and MSVC and Clang differ. `world_data_pack.cpp` was rewritten to follow this rule.
4. **Integer-only maths:** money, demand, popularity and quality use integer arithmetic only, with checked multiplication for money. Floating point never reaches persisted state; the fingerprint rejects REAL columns.

## Consequences

- Adding, removing or reordering draws inside a handler changes results for that event kind only. Such changes must bump the rule version.
- **Never draw two random numbers inside one sum or one call.** C++ lets each compiler choose which part it works out first, so Windows and Android can take them in a different order. Draw into named values, one after the other. Five places broke this rule until T7.5; the run on the Pixel 7 found it.
- Cross-platform parity is guarded by golden fingerprints in CR-025. On Windows (MSVC), MVP / VRD / seed 2026 gives `c8c9a301983ec432` at creation and `f87be221e2b98deb` after one year. The Pixel 7 (Android 17, Clang ARM64) prints the same values; verified 2026-12-14.
