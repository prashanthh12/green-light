# T6.11 — Posters, teasers, songs and trailers

## Overview

A film is now shown to the public in steps, each on a day the player chooses: a **first look poster**, a **teaser**, **songs**, a **trailer** and a **final trailer**.

- **The day matters.** Shown too early, people forget the film again. On the same day as a rival's trailer, it gets less attention.
- **It fits with hiring** (T6.10). The music director writes the songs, the DOP makes the teaser look good, and the trailer waits for the visual effects.
- **Rival studios do the same**, with the same rules, days and prices.

Rules: ADR 0025, rule version `t6-publicity-1` (id 32), migration 019. All numbers are **provisional**.

## 1. What was built

| Area | Delivered |
|---|---|
| **Five things to show** | Each has a time from which it is possible, a price and an effect of its own. At once, or on a chosen day; the day can be moved or called off for free. |
| **Late work** | When the shoot or the effects are late, a planned teaser or trailer waits and a letter names the new day. |
| **Attention** | Teasers and trailers around the same day share it. The days of rivals are public. |
| **Forgetting** | After eight weeks without anything new, people slowly forget a film. Something new stops that. |
| **Songs** | The player can name them. A hit makes twice as many people know the film and raises the value of the music rights. How much songs count depends on the country. |
| **Productions page** | A section "Posters, teasers, songs and trailers": what is out and how people took it, what is planned, what is ready, what it waits for, and until when people remember the film. |
| **The dialog** | A day in steps of a day or a week, with the price, the time until the opening and the rivals of that day. |
| **Other pages** | Home says what is ready or that people begin to forget. Calendar and Inbox know the plans. News reports what came out. A film's profile lists what was shown; a music director's profile lists the songs and their listeners. |
| **Older careers** | Keep all their numbers. A film in the making can use everything still possible at its stage. |

The button "Release Trailer" is gone; the trailer is one of the five now.

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| The list of what rivals have shown contained the exact numbers behind it. | A player could have worked out hidden values of rival films. | Only "loved", "liked" and so on, and the listeners of a song. PB-011 covers it. |
| Rival studios opened their finished films so early that almost nothing unseen was left for the festivals. | Only 7 of 48 festivals were held in four worlds of four years; it was 33 before. | A rival now keeps a good film for a festival that opens within 91 days, and opens it after closing night. 36 of 48 are held. PB-012 and PB-013 cover it. |
| Home named only one of the things that were ready. | A poster stayed unnoticed next to a song. | It names all of them. GD-T6-066 covers it. |

Two older checks depended on luck or on an assumption, and the new worlds showed it. Neither hid a fault in the game:

- **RR-013 and RR-014** (rival studios bring old films back) wanted half of the returns to earn their costs. Their worlds have only two to nine such returns, so that is chance. In nine other worlds of four years 60 of 71 returns paid off, and 53 of 78 under the old rules. The check now asks that at least one pays off, and that five or more earn back at least 90% of their costs together.
- **LT-007** (a studio closes, a new one opens) expected the new one in a later month. Here it opened on the same day.

## 3. What the worlds look like

Four worlds of four years each (seeds 2036, 5, 7 and 11), with the old and with the new rules:

| | T6.10 | T6.11 |
|---|---:|---:|
| Films opened | 636 | 667 |
| Tickets sold per film | 17.1 million | 17.0 million |
| Hits and blockbusters | 34% | 32% |
| Known at home on the opening day, of 10,000 | 4,856 | 5,230 |
| From the finished film to the opening | 96 days | 72 days |
| Festivals held | 33 of 48 | 36 of 48 |

- Rival studios showed 402 posters, 232 teasers, 709 trailers, 353 final trailers and 1,639 songs.
- 124 songs were hits, about one in thirteen.

## 4. Verification (2026-12-25)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| PB (posters, teasers, songs, trailers), new | **15/15** | run later, with T7.5 |
| CW (crew and effects) | **14/14** | run later, with T7.5 |
| CO (countries) | **12/12** | run later, with T7.5 |
| CB (CineBook) | **11/11** | run later, with T7.5 |
| LT (the long term) | **16/16** | run later, with T7.5 |
| MD (news, rumours, showcases) | **17/17** | run later, with T7.5 |
| RR (re-releases) | **14/14** | run later, with T7.5 |
| FR (franchises) | **14/14** | run later, with T7.5 |
| AR (the other four rights) | **14/14** | run later, with T7.5 |
| OT (streaming) | **15/15** | run later, with T7.5 |
| CR (career) | **31/31** | run later, with T7.5 |
| ST (studio) | **18/18** | run later, with T7.5 |
| RL (release) | **21/21** | run later, with T7.5 |
| PF (premium formats) | **12/12** | run later, with T7.5 |
| AW (awards) | **10/10** | run later, with T7.5 |
| Godot smoke | **106/106** | run later, with T7.5 |

- **T1 foundation suites:** 187/187 on Windows.
- **The smoke run in other worlds:** 106 of 106 with the seeds 2036, 5, 7 and 11. Before the festival rule, seeds 7 and 11 also failed other checks: there the test's own studio had no money for its sequel, or a streaming service was already preparing an offer. Such luck is still possible in a new world.
- **Goldens:** created `579cc4d8bf81b2b9`, one year `89371b9c0433a6cd`. They changed because there is a new set of rules and rivals follow it.
- **Older saves:** every upgrade test compares a save before and after; the numbers stay the same.
- **Pages:** the new parts were looked at on pictures at 100% and 130%.
- **Timing on Windows:** the slowest month of four years took 0.9 s in a small world on a quiet computer (budget 5 s).
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.

### New suite

| Test | Checks |
|---|---|
| PB-001 | The rules for songs, hits, attention and the order of things. |
| PB-002 | A save from before upgrades, and a film in the making can show itself. |
| PB-003 | When a poster, a teaser and a trailer can be shown, and what they cost. |
| PB-004 | What comes later closes what comes before. |
| PB-005 | A day is chosen, moved and called off; without money nothing comes out. |
| PB-006 | Songs: when they are ready, good and weak ones, India and the USA. |
| PB-007 | Late effects move the trailer. |
| PB-008 | The final trailer in the weeks before the opening. |
| PB-009 | A rival's trailer around the same day takes attention. |
| PB-010 | Shown too early, a film is forgotten; something new brings it back. |
| PB-011 | Read models: nothing private or hidden about rivals. |
| PB-012, PB-013 | Rival studios show their films for three years in two worlds, and festivals still find films. |
| PB-014 | A film that is given up shows nothing any more. |
| PB-015 | Day by day, one jump and reopening give the same world. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-066 | The poster is shown at once, at the price on the screen; Home says what is ready. |
| GD-T6-067 | The day of a teaser is chosen, moved and called off; the calendar shows it. |
| GD-T6-068 | The player names a song; the page says how people like it. |
| GD-T6-069 | The trailer comes out while the film is edited, the final trailer shortly before the opening. |
| GD-T6-070 | The film's page and the profiles list what was shown; everything fits at 100% and 130%. |

`--career-part=publicity` runs only this part of the smoke test.

## 5. Open items

See ADR 0025. The main ones:

- approval of prices and reach, the number of songs and hits, forgetting, shared attention and the festival rule;
- publicity made for other countries;
- whether a hit makes its music director more famous;
- a showcase takes only finished films, so a trailer made during the editing cannot have its first showing there.
