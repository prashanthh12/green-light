# T6.9 — Nineteen countries and their real cinema screens

## Overview

A normal world now has nineteen countries, each with its real number of cinema screens: 198,168 altogether, of about 220,000 in the world. China has 93,187 of them, the United States 38,000 and India 9,927.

- **Any of the nineteen can be home.** The old world with five countries stays as "Small".
- **No film gets all screens.** One film gets at most half of a chain's standard screens.
- **People ask for what their country's cinemas can pay,** so studios in small countries can live.

Rules: ADR 0023, rule version `t6-countries-1` (id 30). The screen numbers are published ones. Pay, taste and taxes are **provisional**.

## 1. What was built

| Area | Delivered |
|---|---|
| **World data** (`t6-datapack-3`) | Real screens for every country, published visits for fifteen of them. France, Italy, Spain, Russia, Indonesia, Turkey and Canada are new, with currency, language, prices, taxes, taste and names. No migration. |
| **One euro** | Germany, France, Italy and Spain share a currency with one rate. Each has its own ticket price. |
| **World sizes** | "Standard" with 19 countries, 42 rival studios and 900 films from before is the normal choice. "Small" is the old world, "Large" has 100 studios. |
| **Economy** | Pay by country, how far a language travels, special halls by visitors, screens that follow the real number over the years. |
| **World page** | Three tabs: all countries at a glance, one country year by year, and month by month. The sum of all screens. |
| **Release planner and planner for returns** | Home first, "Everywhere It Can Open" and "Home Only", and how many countries are chosen. |
| **Box Office page** | A film's days in all countries together in the player's money, or those of one chosen country. The countries of a wide release are a table. |
| **Offers to platforms and merchandise companies** | Home first. The dialog is as tall as its list of countries, so that the fee stays in sight. |
| **All lists** | A table never scrolls sideways. It leaves out the columns missed least, then shortens names, and never cuts a figure. |
| **Read models** | `box_office_daily` and `cinebook` with the role `all`: one row a day for all countries of a release. |
| **Speed** | A month with nineteen countries stays inside the budget, see ADR 0007. |

## 2. Faults found while building, and fixed

| Fault | Since | Effect | Fix |
|---|---|---|---|
| A day that had sold out in advance could get fewer shows in Thursday's programme. Then more shows were sold out than took place, and the save refused it. | T4 | **Time could not go on; the career was stuck.** | The count of sold-out shows never exceeds the shows. RL-022 covers it. |
| Every film's share of the special halls was rounded up. | T6.1 | A chain could give out more Giant Screens than it owned. In a ten-year-old world this happened in 2% of the weeks. | The halls of a chain are shared out so that they add up. Found by PF-006 and PF-012. |
| The forecast for a return to cinemas reckoned with empty cinemas. | T6.5 | In year 9 of a world only 10% of the returns of rival studios paid off, against all of them in year 0. | The forecast expects other films to draw as many people as in the last half year. Found by RR-014. |
| Two people of a new world could have the same name. | T2 | Credits and news could be misunderstood. | Names of the first generation are checked, like those of newcomers. Found by LT-010. |
| Lists on some pages stopped after a fixed number of rows. | T4 to T6.4 | With nineteen countries the chart of daily admissions lost its last weeks, days on sale showed 14 countries, and Home forgot to remind of some national awards. | The Box Office page asks for one row a day for all countries. The other limits fit nineteen countries. GD-T6-061 and CO-012 cover the days. |

The smoke run also got more patient: it waits for a rival's first project and first finished run instead of expecting them in a fixed week, because each world is different now.

## 3. How large the world is

| | Before | Now |
|---|---:|---:|
| Countries in a normal world | 5 | 19 |
| Cinema screens | about 22,500 | 198,168 |
| in the United States | about 7,500 | 38,000 |
| Rival studios | 25 | 42 |
| People | 325 | 620 |
| Films from before | 500 | 900 |

- **What one film can get:** at most half of a chain's standard screens, and all films of this world together at most 70%. In ten years the widest films opened on 48,000 to 72,000 screens; the middle film on 575 to 820.
- **What a film can earn:** 5,043 films of five ten-year worlds had a median gross of $31 million. The best one earned $4.83 billion, and 62% did not earn their costs in cinemas alone.
- **Studios live:** 3 of 213 closed in ten years.

ADR 0023 has the numbers for every country and their sources.

## 4. Verification (2026-12-25)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| CO (countries), new | **12/12** | run later, with T7.5 |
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
| Godot smoke | **97/97** | run later, with T7.5 |

- **T1 foundation suites:** 187/187 on Windows, built again because the SQLite settings changed.
- **Goldens:** created `6ac72bcdbc2a1487`, one year `f284661236b88b92`. They changed because every world is a different one now.
- **Older careers** keep their screens, pay, taste and amounts (CO-004, CO-009, RL-020, CR-030).
- **The smoke run in eight test worlds:** five passed 97 of 97 (seeds 2036, 5, 11, 41 and 99). In the others something did not happen that a check waits for. The rules allow each of these, because the test world has only six rival studios:
  - seed 3 passed 96: no festival ever got the three films it needs;
  - seed 7 passed 94: no festival either, and the studio could not pay for a crossover;
  - seed 512 passed 89 of 93: no distributor took the sequel, so four checks had nothing to look at.
- **Pages:** all 18 pages, the offer dialogs and the planners were looked at with nineteen countries at 100% and 130%.
- **Timing on Windows:** a month takes 2.7 to 4.5 s in five ten-year-old worlds with nineteen countries (budget 5 s). In a new small career the slowest month took 0.22 s, and 95 of 100 days less than 0.02 s (ST-016). Details are in ADR 0007.
- **Save size:** 438 to 592 MB after ten years.
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.

### Country suite

| Test | Checks |
|---|---|
| CO-001 | The standard world: nineteen countries, their real screens, companies and people in each. |
| CO-002 | A home in any of the nineteen countries, in a world of any size. |
| CO-003 | The rules: which countries a world has, how busy screens are, screens that follow visits, names. |
| CO-004 | Careers made before keep the cinemas they have. |
| CO-005 | Cinemas follow the visitors, starting at the real number. |
| CO-006 | A film at home in China: thousands of screens, never more than half of a chain. |
| CO-007 | A year in the standard world: the books balance, and one long step gives the same world as twelve months. |
| CO-008 | Names, places and pages of nineteen countries. |
| CO-009 | Pay and the taste for films from elsewhere go with the country; older careers keep theirs. |
| CO-010 | One euro for several countries: one rate, a price in each, and nothing to exchange between them. |
| CO-011 | At home in Indonesia, Turkey and Russia: money without decimals, high inflation, names. |
| CO-012 | A film in nineteen countries: one row a day for all of them, in the player's money. |

Also new: RL-022 (a sold-out day may lose shows) and CR-031 (the connection stays durable, statements are prepared once).

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-058 | Nineteen countries with their real screens on the World page; a home in any of them; home first in every list. |
| GD-T6-059 | The release planner: home first, "Everywhere It Can Open" and "Home Only". |
| GD-T6-060 | Every page holds nineteen countries at 100% and 130%, and no figure is cut. |
| GD-T6-061 | A film's days in all countries together or in one, in the player's money. |

## 5. Open items

See ADR 0023. The main ones:

- approval of pay, taste and taxes for each country, and of the visits in India, the United States, Nigeria and Egypt;
- the 22,000 screens in countries the game does not have;
- the size of a save after many years (T7).
