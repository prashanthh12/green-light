# T6.8 — CineBook

## Overview

CineBook, the ticket service of the game's world, is now a page of its own:

- **On Sale** ranks every film on sale or dated, whoever made it, and follows the hour of the day.
- **Shows and Seats** shows each day a film is on sale, its show times and a seat map. Here the player asks the cinemas for extra shows, and every chain answers for itself the next morning.
- **Clashes** puts the films of one week side by side, with a forecast and what each of them costs the player's film.
- **Records** keeps the best advance sales and the round numbers films passed before they opened.

Rules: ADR 0022, rule version `t6-cinebook-1` (id 29). **Every number is provisional.**

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 017) | `extra_show_request`, `extra_show_answer`, `extra_show`, `booking_milestone`; counters for tickets held and sold in advance on `release_market`; what the last booking added on `show_day`. |
| **Extra shows** | The command `ask_extra_shows` for one country or all. Chains answer in the daily box office step, before the day is booked. Rival studios ask by the same rules. |
| **The hour of the day** | Every CineBook figure takes off what belongs to hours that have not passed. |
| **Clash forecast** | `get_clash_outlook` runs the demand model of the box office on public inputs. It only reads. |
| **CineBook page** (new) | Four tabs, filters by country, format and language, six rankings, a seat map and small charts of advance sales. |
| **Mail and Home** | Letters when seats are running out, when the cinemas have answered, and when a film passes a round number. Each opens CineBook. Home warns when seats are short. |
| **Box Office page** | A button to CineBook. The chart of tickets per hour now adds up all countries. |
| **Read models** | `cinebook_films`, `cinebook_countries`, `cinebook_days`, `cinebook_chains`, `cinebook_requests`, `cinebook_daily`, `cinebook_records`, `cinebook_milestones`; `cinebook_hourly` for all countries together. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| The first version of migration 017 could not fill in the new counters of finished runs, because a finished run cannot be changed. | An older career with finished films would not have opened. Found by CB-001. | The migration lifts that protection while it counts, and puts it back. |
| Figures for the coming days already held all of today's tickets at midnight, while the hourly list showed them one by one. | The page would have disagreed with itself until the evening. | All figures follow the hour. |
| The forecast of how full a day will be jumped at midnight. | The same day looked fuller or emptier depending on the hour. | The usual pace follows the hour too. Found by CB-007. |
| The chart of tickets per hour on the Box Office page drew one bar for each country and hour. | With three countries it covered 16 hours, not 48, and hours were repeated. | One bar an hour, for all countries. |
| At an interface size of 130% three tabs were too tall or too wide. | Buttons below the edge. | The lists scroll, and tables leave out the columns missed least. Found by GD-T6-057. |

The roadmap had ticked a seat map since T4, but there was none. There is one now.

## 3. What is different from the concept

- **No filter by city:** the game has countries and cinema chains, but no cities. The page lists chains instead.
- **Show times and seats are an impression.** The simulation counts tickets per day and format. The times and the seat map are drawn from those totals and always add up to them. The page says so.
- **Moving one country's release date** belongs to staggered releases, which are not built yet.

## 4. Verification (2026-12-25)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| CB (CineBook), new | **11/11** | run later, with T7.5 |
| LT (the long term) | **16/16** | run later, with T7.5 |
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
| Godot smoke | **93/93** | run later, with T7.5 |

- **T1 foundation suites:** 187/187 on Windows.
- **Goldens:** created `001a827ed876efd3`, one year `2d0c56aa0b5500db`. They changed because every world has the new rule, and rival studios ask for extra shows.
- **What extra shows do:** in two worlds of eighteen months rivals asked 144 and 261 times, and 0.21% and 0.52% of all seats were in extra shows. For one sold-out film of the player, two weeks brought 4.05 million visits with extra shows and 3.23 million without (CB-004).
- **How good the forecast is:** in CB-009 it said 1.2 to 1.9 million tickets, and 1.72 million were sold.
- **Timing on Windows:** a year of a new career took 7.1 s in CR-027. In a ten-year-old MVP world a month took 5.3 to 5.4 s once it was open, against 4.5 to 5.6 s in T6.7. **The budget of 5 s a month is still only just met in old careers**; this is work for T7. (Much of it came with T6.9: ADR 0007.) Every CineBook query took 14 ms or less there, and a clash forecast 6 ms. Opening that save for the first time took 7 s, because its counters are filled in.
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.
- **Not run:** the timing benchmarks.

### CineBook suite

| Test | Checks |
|---|---|
| CB-001 | A new career is set up, and a schema 16 save gains its counters from its own bookings. |
| CB-002 | The rules for extra shows and round numbers. |
| CB-003 | Who may ask, where and how often; a request ends with the run. |
| CB-004 | Full houses: cinemas open early and late, no other film loses a screen, and more people come. |
| CB-005 | No extra shows for a film nobody books. |
| CB-006 | The advance sale, its round numbers with the hour, and the records. |
| CB-007 | Every figure follows the hour of the day and adds up. |
| CB-008 | Rankings and filters; nothing private or hidden appears. |
| CB-009 | The clash forecast, and how close it comes. |
| CB-010 | Two worlds play eighteen months in which rival studios ask by the same rules. |
| CB-011 | Daily steps, one long jump and a reopened save give the same world. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-054 | The rankings, and a film's figures against its hourly bookings. |
| GD-T6-055 | Show times and seats that add up; asking for extra shows, the answer and the letter. |
| GD-T6-056 | The clash comparison and the records. |
| GD-T6-057 | All four tabs fit at 100% and 130%. |

## 5. Open items

See ADR 0022. The main ones are approval of the numbers, and whether cinemas should ask for something in return for extra shows.
