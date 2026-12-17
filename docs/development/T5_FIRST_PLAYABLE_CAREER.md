# T5 — First playable career (MVP technical prototype)

## Overview

T5 joins T2 to T4 into one career. The player can:

1. develop a film;
2. cast and shoot it;
3. market it;
4. release it through distributors and cinemas;
5. collect weekly receipts;
6. see how the result changes the studio and its talent;
7. start the next film.

NPC studios do all of this on their own, through the same command path and rules.

**Build label: technical prototype.** The theatrical settlement split is still a TEST-ONLY fixture (`test_fixed_45_5_50`, ADR 0008), and several gameplay values are provisional (ADR 0008, ADR 0009). The roadmap's MVP definition says such a build is a technical prototype, not a balanced public alpha. The main menu says so.

## 1. What was built

| Area | Delivered |
|---|---|
| **Career outcomes** (ADR 0009, migration 006, `t5-outcome-1`) | When a run completes, it writes an immutable public `film_result`. Studio reputation then moves by verdict and audience score (logged in `reputation_history`), and talent popularity moves by reception and reach in each market where the film played. Track records, talent fees, NPC casting, the Film Library and filmographies all read the combined `public_release` view. |
| **Home dashboard** | Shows today, treasury and available cash, reputation and its last change, films released or in the works, inbox, and the industry. A **Next steps** list is read from the player's own read models: pitches, casting, drafts, greenlight, production stages, suspensions, releases to plan, CineBook and runs, an idle studio, and a cash warning. Each step has a button that jumps to the right page. |
| **Movie profile** | Title, genre, language, runtime and studio. Cards show the release date and headline market, admissions (worldwide when the film played several markets), gross, and audience score. Below that are the credits and the box office by market. For the player's own films there is an "Open in Box Office" button. Generated history appears with its historical record. |
| **Talent profile** | Professions, home market, age and debut. Cards show popularity with its last change, released films, audience scores, and the public asking fee for the person's primary role. Below that are the filmography and popularity by market. Double-clicking a credit or a film moves between profiles, and **Back** returns. |
| **Where profiles open** | Talent, Film Library, the Box Office weekly chart and the release calendar (double-click a row), and film credits and filmographies inside the profile itself. |
| **Interface size** | Main menu → Settings → Interface size. Options are Compact 90%, Standard 100%, Large 115% (the default on phones) and Extra large 130%. The setting is saved per device in `user://settings.cfg` and applied through the root content scale, so text and touch targets grow together. Navigation and Home scroll; header labels shorten with "…" instead of pushing controls off-screen; the time-control buttons are 44 px tall. |
| **Palette** | Tabs (Box Office) now use Blue Eclipse styles instead of Godot's default grey. |

### New read models (public facts only)

| Kind | Contents |
|---|---|
| `movie_profile` | Film facts, headline result, worldwide admissions and markets, and the latest non-cancelled run with its status. |
| `movie_credits` | Credits with popularity in the player's home market. Directors are listed first. |
| `movie_markets` | Box office by market for a simulated release: distributor, status, admissions, gross and audience score. |
| `person_profile` | Professions, popularity, credits, released films, average and best audience score, last release, and active contracts. |
| `person_popularity` | Latest rating in each market, with the change from the snapshot before it. |

None of these expose hidden attributes or quality. Other studios' receipts, costs, verdicts and terms are also excluded. RL-015 and GD-T5-006/007 check that.

## 2. Verification (Windows x86_64 MSVC, 2026-12-17)

| Suite | Result | Notes |
|---|---|---|
| RL (release) | **17/17** | RL-015 now also covers the profile read models. **RL-018** (new) covers different seeds, world sizes, capital tiers and home markets over two years each. |
| ST (studio) | **17/17** | ST-016 timing is described below. |
| CR (career) | **27/27** | Goldens are unchanged (`35cf046a6b8156aa` / `6a2f2d1cea04f580`): profiles are read-only. |
| Godot smoke | **35/35** | Adds GD-T5-006 (movie profile), GD-T5-007 (talent profile and Back) and GD-T5-008 (interface size; every HQ page fits at 130% in a 1280×720 window). |

### RL-018: seeds and worlds

Each world ran for 24 months:

| Seed | Home market | World | Runs | Completed |
|---|---|---|---|---|
| 7 | NVT | tiny, indie capital | 11 | 6 |
| 99 | TNK | MVP, major capital | 78 | 41 |
| 31337 | VRD | MVP, established capital | 59 | 33 |

In every world:

- each completed run is judged exactly once (one `film_result` and one reputation change);
- reputation and popularity stay within range;
- the release invariants hold (balanced journals, no overselling, exact settlements, cash reconciliation);
- no two seeds produce the same world.

### Pause, resume and reload

These are covered at the engine level:

- **CR:** a paused-and-resumed run equals a straight run, and close/reopen gives an identical world.
- **RL-012:** daily steps, one jump, and close/reopen in the middle of an opening weekend all give the same world.
- **Godot smoke:** reopens the career after T4 and T5, and the box office and next project continue.

### Simulation benchmark (actual workload, ST-016)

| Measurement | 2026-12-17 (busy machine) | Earlier same-day run |
|---|---|---|
| Day advance p95 | 18.5–20.7 ms | 14.9 ms |
| Worst month | 239–425 ms | 190 ms |
| One year (894 events) | 1.9–2.6 s | 1.4 s |

All runs are within the ST-016 budgets. The busy-machine runs had other heavy processes (a video encoder among them) on the same CPU. The simulation code is unchanged between the two sets of runs (the goldens match). Treat the earlier figures as representative and the later ones as a loaded-machine bound.

RL-017 (MVP world, two years, NPC releases) advances 24 months in about 20 s, including invariant checks every six months.

### Android

The ARM64 binaries, including the release suite with RL-018 and the profile checks, build with NDK 28.1. On-device runs on the Pixel 7 are **pending**: the phone was not connected. The next device session should:

1. run `tools/android/run_native_tests.ps1` and confirm the CR goldens match Windows;
2. install a debug APK under `com.greenlight.game.t2smoke` and run the career smoke;
3. check the default Large interface size by hand for legibility and touch targets.

## 3. Roadmap status (T5)

| Roadmap item | Status |
|---|---|
| One uninterrupted career flow | ✔ |
| Landscape navigation, inbox, profiles, finance, box office, CineBook, time controls; scalable fonts and touch targets | ✔ on Windows. The phone review is pending. |
| NPCs keep acting; decline, run out of money, succeed | ✔ There is no hard game-over rule yet; that needs approval (ADR 0009). |
| Autosave and manual save, safe reload, clear errors, versioned saves | ✔ Every command commits. Saves can be exported, the schema is at version 6, and migrations only go forward. |
| Full loop on Windows and Android; seeds, choices, pause/resume; benchmarks | ✔ on Windows. Android on-device is pending. |

## 4. Open decisions (owner approval needed)

1. **Real theatrical settlement policy.** This replaces the TEST-ONLY split. The 70%/50% splits remain unimplemented.
2. **Demand model and distributor acceptance thresholds** (ADR 0008).
3. **Outcome weights** (ADR 0009): reputation per verdict and per score point, popularity reach and reception.
4. **Ending a career:** bankruptcy, insolvency or takeover rules.

## 5. Reproduction

```
# Native suites (Windows)
cd engine/tests/release && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_release_tests.exe                 # "" RL-018 runs one test
builds/tests/greenlight_studio_tests.exe
builds/tests/greenlight_career_tests.exe

# GDExtension and Godot smoke (T2-T5); add --career-shots=<dir> in a windowed run for screenshots
cd engine && python -m SCons platform=windows arch=x86_64 target=template_debug -j8 && cd ..
<godot console> --headless --path game -- --career-smoke

# Android native suites (Pixel 7 over USB)
cd engine/benchmarks && python -m SCons -Q platform=android -j8 && cd ../..
powershell -File tools/android/run_native_tests.ps1
```
