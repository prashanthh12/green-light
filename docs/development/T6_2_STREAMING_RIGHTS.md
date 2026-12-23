# T6.2 — Streaming rights

## Overview

Studios can now license finished films to streaming platforms. A licence covers named markets and languages for 6 to 60 months, exclusively or shared, for a fee fixed on signing. The studio keeps the film.

Platforms write to studios with offers, and studios can approach platforms. Either side can ask for other terms. A licence brings weekly viewing figures, sometimes a bonus, and ends on its date; the rights are then free to be renewed or sold elsewhere.

Rules: ADR 0012, rule version `t6-streaming-1` (id 21). **Every number is provisional.**

This covers streaming only. Satellite, music, remake and merchandising rights are not built.

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 009) | **Platforms:** `market_streaming`, `platform_profile`, `platform_market`, `platform_subscribers`.<br>**Talks:** `license_screening`, `license_negotiation`, `license_offer`, `license_offer_market`, `license_offer_language`.<br>**Rights:** `rights_grant`, `rights_market`, `rights_language`, `license_payment`.<br>**Viewing:** `streaming_title`, `streaming_report`.<br>Triggers keep offers, signed grants, payments and reports from being changed, and refuse overlapping exclusive rights. |
| **Ledger** | Accounts `4600`, `4700`, `5700` and `5800`. |
| **Calendar** | `license.turn`, `license.lapse`, `license.premiere`, `license.ends`, `license.review`, `license.payment`, `streaming.weekly`, `streaming.monthly_review`. |
| **Studio actions** | `offer_license`, `accept_license`, `decline_license`, `license_screening`. NPC studios use the same actions. |
| **Cinemas and festivals** | A release plan that breaks a signed premiere is refused. A short window costs cinema audience. A film that already streams cannot compete at a festival. |
| **Streaming page** | Your Films, Weekly Chart, Platforms, Who Streams What; the offer and signing dialogs. |
| **Other screens** | Next steps on Home, mail with **See Offer** and **Open Streaming**, calendar names, a Streaming table on film profiles, the festival rule on the Awards page. |
| **Read models** | `platforms`, `platform_markets`, `platform_titles`, `movie_streaming`, `streaming_chart`, `rights_grants`; the player's own only: `license_films`, `license_negotiations`, `license_offers`, `license_payments`, `streaming_reports`. |
| **Bridge** | `get_license_quote(args)`; `submit_studio_command` takes the licence terms. |

## 2. Faults found while testing, and fixed

| Fault | Effect | Fix |
|---|---|---|
| With split payments, the first payment released the platform's whole reserve. | A platform could spend money it still owed. | The payment schedule is written in full before anything is paid. A check after every test compares the reserve with what is owed. |
| A festival's closing night did not notice a nominee that had started streaming before the festival opened. | A film could win against the rules. | The closing night applies the same rule as the entry. |
| The header named rivals' licence dates as the next event. | It gave away private dates, and confused players without a licence. | The header and the calendar share one rule for what the player may see. |
| The smoke's rounding check expected a ticket price for every format. | It failed on a film too long for Motion Seats. | Formats the film cannot use are skipped; the page shows the reason there. |

## 3. Verification (2026-12-23)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| OT (streaming), new | **15/15** | **15/15** |
| CR (career) | **28/28** | **28/28** |
| ST (studio) | **17/17** | **17/17** |
| RL (release) | **17/17** | **17/17** |
| PF (premium formats) | **12/12** | **12/12** |
| AW (awards) | **10/10** | **10/10** |
| Godot smoke | **58/58** | **58/58** |

- **Goldens:** created `56e83f872da24afd`, one year `625e9af4ba74a1a9`, identical on both.
- **Timing checks:** CR-027 and ST-016 measure speed. CR-027 failed once and ST-016 once while many other tests shared the processor. Both pass when their suite runs alone: a day took 22 ms (95th percentile) and the slowest month 0.45 s, against a budget of 5 s.
- **Phone app:** run under `com.greenlight.game.t2smoke`, 43.9 s, screenshots at 2400 × 1080, then uninstalled.
- **Not run:** the T1 foundation suites and the timing benchmarks. T6.2 does not change that code.

### Streaming suite

| Test | Checks |
|---|---|
| OT-001 | Platforms, markets and subscribers. Reopening adds nothing. |
| OT-002 | Length, age, window and adoption rules. |
| OT-003 | A schema 8 save upgrades in the middle of a release, finishes its run and licenses the film. |
| OT-004 | Offers are refused for the wrong owner, film, market, language, date or payment plan. Private screenings. |
| OT-005 | Three rounds, a final offer, refusal, lapse, withdrawal and the wait before asking again. |
| OT-006 | Exclusive rights never overlap by market, language or date, in the engine or by direct SQL. |
| OT-007 | Payment plans. The fee stays fixed whatever the film does. |
| OT-008 | Weekly and monthly reports. Viewers follow the film. Bonuses are earned or missed. |
| OT-009 | The theatrical window, its price, premieres and the festival rule. |
| OT-010 | Licences end, are renewed and can go to another platform. |
| OT-011 | Read models: totals, chart, privacy, calendar and header. No hidden figures. |
| OT-012 | Daily steps, one long jump and a reopened save give the same world. |
| OT-013 | Platforms open in 2007 and grow. |
| OT-014, OT-015 | Two worlds of NPC studios and platforms trade for 26 months. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-016 | Platforms, the weekly chart and who streams what. Rivals' fees stay private. |
| GD-T6-017 | The offer dialog fits at 100% and 130%, quotes a range, and refuses an offer without markets. |
| GD-T6-018 | A high offer brings a counter-offer. Signing it fixes that fee and pays the first half at once. |
| GD-T6-019 | Rights sold exclusively cannot be offered to anyone else. |
| GD-T6-020 | The film streams on its date. Weekly viewing adds up on its page, in a chart and on its profile. |
| GD-T6-021 | Mail opens the page, the calendar and header agree, and everything fits at both sizes. |
| GD-T6-022 | An unseen film can open on a platform, with a warning. A private screening costs what it says and changes the likely fee once. |

## 4. Open items

See ADR 0012. The main ones are approval of the numbers and of the theatrical window, and the other ancillary rights.
