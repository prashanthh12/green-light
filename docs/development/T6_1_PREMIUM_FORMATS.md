# T6.1 — Premium formats

## Overview

Films can now be shown in six premium formats besides standard 2D: 3D, Giant Screen, Premium Hall, Motion Seats, Panoramic and 70mm Film.

A premium release needs three things:
1. a **licence** from a fictional technology partner;
2. an approved **master** of the film;
3. **premium screens** in the circuits that book it.

Studios can also rent a format's cameras before the shoot, which makes the master cheaper, faster and better. Premium tickets cost more, but formats do not bring in more people on opening day: the same audience is spread over the formats.

Rules: ADR 0011, rule version `t6-formats-1` (id 20). **Every number is provisional.**

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 008) | **New tables:** `screen_format`, `format_partner`, `market_format`, `circuit_format`, `capture_plan`, `technology_agreement`, `mastering_job`, `settlement_format`.<br>**Rebuilt with a format:** `movie_version`, `programme_week`, `show_day`, `booking_hour`, `booking_day`. Existing rows become `2d`. |
| **Ledger** | New accounts `5600 Premium formats` (expense) and `4500 Technology licensing` (revenue). |
| **Calendar** | `format.mastering_due` delivers or sends back a master. `format.network_review` grows the premium networks every 1 January. |
| **Studio actions** | `order_capture` rents cameras; `order_mastering` signs the licence and orders the master. NPC studios use the same actions. |
| **Theatrical market** | Demand, screens, prices, bookings, receipts and settlements are worked out per format. |
| **Productions page** | A Premium formats section with audience, screens, ticket premium and price. An order dialog shows the exact cost and date. Plan Release lists the formats that are ready. |
| **Box Office page** | A Premium Formats tab (screens, prices and films per market), a Formats tab per run, and premium columns in Cinemas and Programme. |
| **Other screens** | Formats on film profiles, technology companies in the company list, mail with **Open Project** and **See Screens**. |
| **Read models** | `formats`, `format_networks`, `box_office_formats`, `movie_versions`, `mastering_jobs` (the player's own only). |
| **Bridge** | `get_format_options(project_id)`; `submit_studio_command` takes `format`. |

## 2. Faults found in earlier work and fixed

Both were in committed code and had passed the earlier smoke checks.

| Fault | Effect on the player | Fix |
|---|---|---|
| Opening mail that needs no decision stopped partway (`hq_screen.gd`, `_show_mail`). | Its button never appeared, including T6.4's **Open Awards**, and the mail stayed unread. | An empty decision is handled. The smoke now opens real mail and presses the button. |
| The Plan Release dialog opened about 7,000 pixels tall, and Casting about 2,000. | Their buttons were below the edge of the window. | `CareerTheme.settle_dialog` gives wrapping text a width before a dialog opens. GD-T6-013 opens all six Productions dialogs at 100% and 130% and checks that they fit. |

## 3. Verification (Windows x86_64, 2026-12-22)

| Suite | Result | Notes |
|---|---|---|
| PF (premium formats) | **12/12** | New suite, below. |
| CR (career) | **27/27** | New goldens: created `8587834b1a2167be`, one year `ed70aa5f45388c1a`. |
| RL (release) | **17/17** | |
| AW (awards) | **10/10** | |
| ST (studio) | **17/17** | |
| Godot smoke | **48/48** | Headless and windowed. Adds GD-T6-009 to GD-T6-013. |

### Premium formats suite

| Test | Checks |
|---|---|
| PF-001 | Partners, prices, premium screens and the yearly review. Reopening adds nothing. |
| PF-002 | Preference, licence and network rules. |
| PF-003 | A schema 7 save upgrades in the middle of a release and finishes its run. |
| PF-004 | Orders are refused for the wrong owner, stage, film length, funds or a duplicate. Prices match the quote. |
| PF-005 | Masters are delivered, sent back at most once, and queued behind busy teams. |
| PF-006 | A release in five formats: screens, prices, receipts and settlements add up. Premium was 61% of gross and 52% of admissions. |
| PF-007 | Matched comparison with and without formats (below). |
| PF-008 | A master finished during the run joins a later programme week. |
| PF-009 | Daily steps, one jump and a reopen give the same world. |
| PF-010 | Read models: sums are right, rivals' jobs stay private, no hidden figures. |
| PF-011 | Technologies launch in their year and networks grow. |
| PF-012 | NPC studios over 30 months: 59 licences, 7 native shoots, 9 masters sent back. Premium was 17% of the licensed films' gross. |

**PF-007, the same world with and without formats** (receipts and costs in minor units):

| Film | Opening demand | Admissions, with / without | Producer receipts, with / without | Cost of formats | Result |
|---|---|---|---|---|---|
| Action film | 12,523 in both | 724,893 / 690,410 | 6,366,129,070 / 5,479,790,462 | 302,080,616 | Pays off |
| Small romance | 10,896 in both | 347,730 / 349,890 | 2,859,082,791 / 2,774,467,385 | 757,316,272 | Loses money |

### Godot smoke (T6.1)

| Check | What it proves |
|---|---|
| GD-T6-009 | Cameras are rented before the shoot at the quoted price. Masters wait for the finished film. Rivals' options stay private. |
| GD-T6-010 | The order costs what the dialog shows. Approved masters arrive by mail with a link to the film. |
| GD-T6-011 | Premium and standard receipts add up to the film's box office. |
| GD-T6-012 | The Premium Formats tab lists six networks and the films in them, and fits at 130%. |
| GD-T6-013 | Every Productions dialog opens inside the window at 100% and 130%. |

Windowed screenshots were reviewed: Productions, the order dialog, approved masters, Plan Release, the run's Formats tab, and the Premium Formats tab at both sizes.

### Android (Pixel 7, Android 17, ARM64, 2026-12-23)

Run on the merged `main` (`4e065a8`), which also holds the screen redesign and the save-date fix.

| Suite | Result | Notes |
|---|---|---|
| PF | **12/12** | Every figure matches Windows: PF-006 shares, both PF-007 films, and the PF-012 counts (59 licences, 7 native shoots, 9 sent back, 17%). |
| CR | **28/28** | Goldens `8587834b1a2167be` / `ed70aa5f45388c1a`, identical to Windows. CR-028 came with the save-date fix. |
| RL / AW / ST | **17/17, 10/10, 17/17** | Same figures as Windows. |
| T1 foundation suites | **187/187** | Nine suites. |
| Smoke APK (`com.greenlight.game.t2smoke`) | **48/48** | Two launches, 37.9 s and 37.8 s, with screenshots at 2400 × 1080. No crash. Windows on the same code: 48/48. |

The timing benchmarks completed, and a live save backup was verified from Windows to Android and back.

**Display slips found in the screenshots and fixed the same day.** The stored values were always correct.

| Slip | Where | Cause and fix |
|---|---|---|
| Market code reads "VR" instead of "VRD". On Windows, "Full" also loses its % sign. | Tables under a film's run in Box Office, on both platforms | The redesigned text no longer fitted its columns. Tables now widen a column to show its figures, dates and codes whole; only names are cut. This also fixed Calendar times and the gross columns in Box Office and Film Library. |
| Giant Screen tickets read "+68%" on the phone and "+69%" on Windows. | Productions, Premium formats | The value is 68.5%, and the two platforms round an exact half differently. Rounded labels now go through `CareerTheme.rounded`. |
| "Last played" is 5½ hours early in India. | Load Career, on both platforms | The time was shown in UTC. It now uses the device's clock. |

New checks cover each one: GD-T2-013 (last played), GD-T6-014 (rounding) and GD-T6-015 (cut figures in Box Office). GD-T5-008 now also looks for cut figures on every page at 130%. The smoke passes **51/51** on Windows (headless and windowed) and on the Pixel 7 (37.3 s).

## 4. Open decisions (owner approval needed)

1. All provisional numbers in ADR 0011.
2. Guaranteed premium slots negotiated with circuits (not built).
3. Licence fees as a share of box office (not built; waits for the settlement policy).
4. What circuits pay to install premium screens (currently nothing).
5. Carried over: the real theatrical settlement policy. The split remains TEST-ONLY, and the 70%/50% splits are not implemented.

Premium masters for library films were added in T6.5 (ADR 0015).

## 5. Reproduction

```
cd engine/tests/formats && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_formats_tests.exe                 # "" PF-007 runs one test
<godot console> --headless --path game -- --career-smoke  # 51 checks; add --career-shots=<dir> windowed
```
