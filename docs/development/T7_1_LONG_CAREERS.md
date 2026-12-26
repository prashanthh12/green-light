# T7.1 — Long careers

## Overview

A career can now run for a hundred years: the save stays small, the film world stays alive, and a month stays quick in a small or medium world. A large world gets slower after some twenty years (section 3).

- **Old details of rival studios are condensed.** Days become weeks, a year of payments becomes one entry. Every total stays exactly what it was, and the world runs the same.
- **The player's studio keeps everything**, for ever.
- **Load Career shows how large each save is.**
- **Three faults that only long careers show** were found and fixed: months that got slower every year, saves of several gigabytes, and money too large to be stored.

Rules: ADR 0026, migration 020 (the schema is now 20). Speed: ADR 0007, amendment for T7.1. How long details stay, and how inflation calms down, are **provisional**.

## 1. What was built

| Area | Delivered |
|---|---|
| **Archive** | On the first of every month, old details of rivals are condensed: a film's days, bookings and settlements, weekly streaming figures, payments, monthly fame, events that are over. One full calendar year always stays. |
| **Older saves** | Catch up three years at a time, beginning with the next January. |
| **Protection** | The database refuses to delete anything else, as before. An import still checks that the books balance. |
| **Closed years** | The result of a rival's closed year goes to the owner's equity, as in any company, so its accounts begin the next year at zero. |
| **Inflation** | A country's usual inflation nears 3%, half of the way in ten years. Before, Nigeria kept 12% for a century. |
| **Speed** | The save's log is copied on a thread of its own, the archive works in bulk, more pages stay in memory, and six questions no longer read the whole history. |
| **Pages** | Load Career and the message after an export say how large a save is. |

## 2. Faults found, and fixed

| Fault | Effect | Fix |
|---|---|---|
| Every detail was kept for ever. | A normal world grew by about 45 MB a year, to about 4 GB after a hundred years. An import accepts 2 GB. | The archive. |
| Several questions read all years to find the latest value. | Every month took longer than the one before. | They ask for the latest value only, or have an index. |
| The game waited while the log was copied into the save. | Almost half of the time in a large world that is ten years old. | A thread of its own. Commits are as safe as before (CR-032). |
| A worldwide company in a currency with many zeros and fast inflation collected a turnover that would not fit into the save. | In a world of nineteen countries the career would have stopped after about 60 years. | Closed years, and calmer inflation (LC-011). |
| A migration that failed did not say why. | An empty message. | The reason is kept. CR-004 covers it. |

## 3. Speed and size (Windows)

Seconds for one month of game time, one world at a time on a quiet computer:

| World | Before | Now |
|---|---:|---:|
| Medium (5 countries), 20 years old | 2.1 to 2.5 | 1.5 to 1.8 |
| Medium, 33 years old | | 1.1 to 1.2 |
| Medium, 73 and 100 years old | | 2.2 and 2.3 |
| Large (19 countries), 10 years old | 6.2 to 6.8 | **4.1** |
| Large, 11 years old | | 4.5 |
| Large, 22 years old | | 4.5 to 5.9 |
| Large, 100 years old | | **8.6** |

- **On the Pixel 7** (measured on 2026-12-26 with the code of T7.5) a month in a large world of a hundred years takes 8.2 to 9.9 s, and the same months take 6.2 to 7.7 s on Windows.
- The budget is 5 s for the medium world. The large world is not covered by it. It keeps to about 5 s for some twenty years and gets slower after that.
- **Opening a save:** 0.06 s in the medium world, 0.2 s in the large one. After a forced stop in the middle of a month it takes 0.25 to 0.34 s.
- **Memory** of the simulation: about 190 MB after opening an old save, and 425 MB at most when the large world ran for a hundred years without a break.

Size of a save:

| World | After | Size | Growth |
|---|---:|---:|---:|
| Small | 100 years | 163 MB | about 1.6 MB a year |
| Medium | 100 years | 399 MB | about 4 MB a year |
| Large | 100 years | 1,141 MB | about 9 MB a year |

Without the archive a normal world would write about 45 MB of details a year. What still grows is history: weeks of films, news, agreements.

## 4. How the film world does over the decades

Three worlds were played for a hundred years with the final rules:

| | Small | Medium | Large |
|---|---:|---:|---:|
| Films a year, second and last decade | 19, 17 | 51, 61 | 110, 96 |
| Tickets for an average film, second and last decade | 87, 150 million | 42, 39 million | 42, 53 million |
| Average quality of 100, first and last decade | 62, 76 | 57, 69 | 57, 68 |
| Studios at the start and at the end | 7, 7 | 26, 30 | 43, 49 |
| Largest amount in the books, as a part of what a save can hold | 1/1,083 | 1/2,150 | 1/8 |
| Entries that do not balance, wrong totals | 0 | 0 | 0 |

- **People:** every job has enough people in every decade, and newcomers replace those who stop.

Nothing was changed for the balance here, except inflation. What stood out:

- **Disasters: decided, they stay.** After the first years about 35% to 45% of the films are called a disaster in the medium and the large world. Cinemas bring back less than half of what such a film cost. In reality it is probably fewer. The owner keeps it: it is a game (2026-12-25).
- **Films over a billion dollars: decided, they stay.** About 9% of the films earn more than a billion in the prices of 2026, in the large world about nine a year. In reality 2019 was the record year, with nine. The owner keeps it for the same reason (2026-12-25).
- **Rich studios save too much: open.** They have nothing to spend it on. The richest had 10 billion dollars in the medium world after a hundred years, 47 billion in the small one, both in the prices of 2026. In the large world the richest had 111 billion, enough to pay all its costs for decades. No studio closed in a hundred years in any of the three worlds. Proposed: owners take a part of the profit, and studios have running costs.

Three more findings are open and probably have the same cause as the last one. A rich studio has no costs of its own, always makes the most expensive film and never gets weaker:

- **Three studios rule the market.** In the last twenty years they sold 54% of all tickets in the medium world, about 60% in the large one and 99% in the small one.
- **No studio closes.** Only effects companies do.
- **Middle-size budgets are missing.** In the large world films are cheap, medium or "mega" (up to 38%). The two sizes in between are 1% to 3% each.

Films also get better over the decades: from 57 to 69 of 100 in the medium world, from 62 to 76 in the small one and from 57 to 68 in the large one.

## 5. Verification (2026-12-25)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| LC (long careers), new | **11/11** | run later, with T7.5 |
| CR (career) | **32/32** | run later, with T7.5 |
| PB (publicity) | **15/15** | run later, with T7.5 |
| CW (crew and effects) | **14/14** | run later, with T7.5 |
| CO (countries) | **12/12** | run later, with T7.5 |
| CB (CineBook) | **11/11** | run later, with T7.5 |
| LT (the long term) | **16/16** | run later, with T7.5 |
| MD (news, rumours, showcases) | **17/17** | run later, with T7.5 |
| RR (re-releases) | **14/14** | run later, with T7.5 |
| FR (franchises) | **14/14** | run later, with T7.5 |
| AR (the other four rights) | **14/14** | run later, with T7.5 |
| OT (streaming) | **15/15** | run later, with T7.5 |
| ST (studio) | **18/18** | run later, with T7.5 |
| RL (release) | **21/21** | run later, with T7.5 |
| PF (premium formats) | **12/12** | run later, with T7.5 |
| AW (awards) | **10/10** | run later, with T7.5 |
| Godot smoke, seeds 2036, 5, 7 and 11 | **107/107** each | run later, with T7.5 |

- **T1 foundation suites:** 187/187 on Windows.
- **The archive changes nothing but details:** LC-002 plays the same career with and without it. Every speed change was checked by comparing whole worlds before and after, table by table.
- **Goldens:** created `baaa792fdbb470eb`, one year `081b2109580f6ae5`. The archive's own tables and the text of one rule changed the first. The second also has the calmer inflation, which begins on 1 January 2027. Up to that day every payment and price is the same as before.
- **Older saves:** a save of schema 19 upgrades and catches up in steps (LC-009).
- **Tests that looked at old payments one by one** in the suites above now look at the recent ones, and check old ones by their totals (`archive_checks.h`). Four worlds switch the archive off to keep checking every single payment: PF-011, PF-012, and those of CW and PB.
- **Pages:** Load Career was looked at on a picture.
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.

### New tests

| Test | Checks |
|---|---|
| LC-001 | One full calendar year stays; the line moves on 1 January and never back. |
| LC-002 | A career runs the same with and without the archive. |
| LC-003 | Weeks, settlements, streaming and fame: every sum is what it was. |
| LC-004 | Closed books: balances, films in the making, fees, export and import. |
| LC-005 | What is not condensed is as protected as ever. |
| LC-006 | The player's studio keeps every detail. |
| LC-007 | Pages show weeks where there are no days any more. |
| LC-008 | Day by day, one jump and reopening give the same save. |
| LC-009 | A schema 19 save upgrades and catches up three years at a time. |
| LC-010 | A save grows far less, and the list of careers knows its size. |
| LC-011 | After a hundred years the money of the richest still fits, in every currency. |
| CR-032 | The log is copied on a thread of its own, and no commit is ever missing. |
| GD-T7-001 | Load Career says how much room a save takes. |

## 6. Open items

- Approval of how long details of rivals stay (one full year) and of how inflation calms down.
- What rich studios do with their money (section 4), and with it whether a studio of the player can fail (ADR 0009).
- **Speed of an old large world:** 8.6 s a month after a hundred years. A profile shows where most of the extra time goes: old streaming figures of rivals are still condensed one licence at a time (payments are done in bulk already), saving to the disk, and a few questions about news and film ideas that read all years. All three can be improved.
- One update a day instead of one an hour for films that sell few tickets would save more.
- The log can take up to 150 MB of storage on a phone while a career is open.
