# T6.7 — The industry over many years

## Overview

A career can now be played for decades without the world standing still or running away:

- **People** learn, pass their best, fade from memory and retire. Stars say goodbye a year ahead, and newcomers follow.
- **Rival studios** plan more or fewer films as their money and their last films allow. One that has had no money for a year closes, and new ones open.
- **Countries** grow or shrink in people and in how often those go to the cinema, and cinemas build or close screens.
- **Every New Year** the books of the past year are closed: a place for every studio, figures for every country, and a letter to the player.

Rules: ADR 0021, rule version `t6-longterm-1` (id 28). **Every number is provisional.** The player's studio never closes: whether a career can end is still an owner decision.

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 016) | `industry_base`, `industry_change`, `market_course`, `market_year`, `studio_year`, `account_total`; new columns for the day somebody stops, retires or closes.<br>Triggers keep the retired retired, the closed closed, and the books of a year unchanged. |
| **Events** | The books of the year on 1 January, people and studios on the first of each month, cinemas on the first Friday of a year. |
| **Existing rules changed** | The monthly market review is drawn back to each country's own level. Offers, auditions, pitches and rival studios leave out people who have stopped. |
| **Industry page** | Films, Studios by Year, and Comings and Goings. |
| **World page** | Where each country's cinema-going is heading, its screens, and its figures year by year (with a chart) and month by month. |
| **Company profile** (new) | Place, reputation, films and years of a studio, and who founded it. Opened from lists, news and film profiles. |
| **Person profile** | Where somebody came from, when they stop or stopped, and the studio they founded. |
| **Companies and Talent** | Filters for those in business and closed, working, saying goodbye and retired. |
| **News and mail** | Farewells, retirements, newcomers, studios that open or close, and countries that turned. A letter when somebody the studio worked with stops. |
| **Read models** | `company_profile`, `studio_years`, `studio_ranking`, `industry_years`, `industry_changes`, `market_years`; `people` and `companies` can be filtered by state. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| Every question about a balance added up all entries the account ever had. | Each year of a career took longer than the one before. | Accounts keep a running total, written by the trigger that posts an entry. The import of a save checks it. |
| Reputation only ever grew for successful studios. | After ten years several studios stood at 100 for good. | It fades a little every New Year, for the player too. |
| The first version of the fading took too much from the famous. | After five years hardly any stars were left. | The loss follows the square of the rating. |
| A studio founded on 1 January was left out of its first full year, and the player's always is. | The player's reputation did not fade in the first year. | That day counts. Found by LT-008. |
| Home could not describe a reputation that fell at New Year. | The page stopped building halfway. Found by the smoke test. | It says "over the past year". |
| A buyer that had spent most of its yearly budget for rights said the price was too high. | A producer would lower the price for nothing. | It says that the budget is spent. |
| At an interface size of 130% the World page and the company profile were too tall, and the chart printed its scale on top of itself. | Buttons below the edge, unreadable figures. | Both are shorter, and a low chart shows one figure. |

## 3. Verification (2026-12-24)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| LT (the long term), new | **16/16** | run later, with T7.5 |
| MD (news, rumours, showcases) | **17/17** | run later, with T7.5 |
| RR (re-releases) | **14/14** | run later, with T7.5 |
| FR (franchises) | **14/14** | run later, with T7.5 |
| AR (the other four rights) | **14/14** | run later, with T7.5 |
| OT (streaming) | **15/15** | run later, with T7.5 |
| CR (career) | **30/30** | run later, with T7.5 |
| ST (studio) | **18/18** | run later, with T7.5 |
| RL (release) | **20/20** | run later, with T7.5 |
| PF (premium formats) | **12/12** | run later, with T7.5 |
| AW (awards) | **10/10** | run later, with T7.5 |
| Godot smoke | **89/89** | run later, with T7.5 |

- **Goldens:** created `4782b337b8bbd2ba`, one year `1005be56ef94b24a`. They changed because every world now has yearly books, generations and a course for each country.
- **Timing on Windows:** the first year of a career took 7.9 s in CR-027, against a limit of 10 s. In a ten-year-old MVP world a month took 4.5 to 5.6 s. T6.6 needed 20 and 28 s for the same, because every balance added up the whole ledger. **The budget of 5 s a month is only just met in old careers**; no single query stands out any more, and what is left follows the 60 or so films in cinemas. This is work for T7.
- **Ten years, old and new rules side by side:** the table is in ADR 0021.
- **Twenty years:** two of those worlds were played on to the end of 2045. Ticket sales level off, and fame creeps up slowly; see ADR 0021.
- **T1 foundation suites:** 187/187 on Windows.
- **Changed test inputs:**
  - Upgrade tests of older schemas start from a world in which nobody asks for old films in cinemas (AR-003 already did). The new events had shifted the random sequence so that one return opened too early.
  - AR-005, AR-006 and AR-011 need networks and labels with budget left. The networks of that world now have twice the audience, and AR-006 asks the label that has bought least.
  - OT-011 compared the weekly chart with totals of four weeks, which older titles report. It now compares weekly figures only. The chart was right.
  - The smoke test plays seed 2031, a world in which a rival owns a series from the start. The check of ticket premiums tests the rounding rule itself.
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.
- **Not run:** the timing benchmarks.

### Long-term suite

| Test | Checks |
|---|---|
| LT-001 | Everybody is counted, every country has a course, and reopening adds nothing. |
| LT-002 | Rules for learning, fame, stopping, quiet years, courses and screens. |
| LT-003 | A schema 15 save upgrades with everything kept. |
| LT-004 | Who stops takes no new work and finishes what is signed. |
| LT-005 | A star says goodbye a year ahead. |
| LT-006 | Newcomers take the places of those who left. |
| LT-007 | A studio without money closes, a new one opens, and the player goes on. |
| LT-008 | Every year takes a little reputation, a quiet one more, the player's too. |
| LT-009 | A studio's plans follow its money. |
| LT-010 | Sixty years of countries, cinemas and generations stay within bounds, for three seeds. |
| LT-011 | A course moves cinema-going step by step and is told afterwards. |
| LT-012 | The books of a year agree with every day of it. |
| LT-013 | Read models, and what stays hidden. |
| LT-014 | Daily steps, one long jump and a reopened save give the same world. |
| LT-015, LT-016 | Two worlds play ten years with everything at work. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-050 | The ranking of studios by year, and the company profile it leads to. |
| GD-T6-051 | The World page: closed years as a chart and a table, months, and where cinema-going is heading. |
| GD-T6-052 | Who came and who went, their profiles, the filters for the retired, private plans, and the New Year letter. |
| GD-T6-053 | All of these pages and profiles fit at 100% and 130%. |

## 4. Open items

See ADR 0021. The main ones are approval of the numbers and whether a career can end.
