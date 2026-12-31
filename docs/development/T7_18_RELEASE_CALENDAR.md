# T7.18 — Release calendar and upcoming films

## Overview

The owner asked on 2026-12-31:

- "i want release Calender that which movies gona releasing and in my film profile if realeas planned that should also visible because once i planned release and anywhere i cant see when its gonna be release its hard to find"
- "i want seperate lists in cinebook or box office that all movies upcoming movies schedule so i can release movie accordingly"

Until now the only calendar of films was a table in the fourth tab of Box Office, for one country. A planned film showed its day nowhere else. No rule of the simulation changes, and saves do not change (schema 30).

## 1. What was built

**The page "Release Calendar"**, in the menu after Calendar:

| Part | What it shows |
|---|---|
| Your films | Each film with a day: the date in large letters, how long it is until then, in how many countries, and when tickets go on sale. A finished film without a day says so and leads to the release plan. Films in the making show the day they should be finished, delays included |
| What opens when | Every day on which a film opens, as a leaf of a calendar with its posters beside it, month by month. The player's own films stand first and in a bright frame. New films, films that come back to cinemas, and films that open on a streaming platform |
| Soon finished, without a day yet | Films of other studios that are ready or being edited |

It can be narrowed to one country, to the player's films or to those of others. A poster opens the film's profile.

**Lists for choosing a day**, in Box Office under "Upcoming Films":

| List | What it shows |
|---|---|
| Every Film | Every film that has a day: when, how soon, genre, studio, lead, director, countries. Sorted by day, film, studio or countries, with a search |
| By Friday | The 52 Fridays ahead with the number and the kinds of films that open on each. Sorted by Films, the quiet ones come first. Beside it stands what opens on the chosen Friday, and a button that plans a finished film for that day |
| No Day Yet | Films of other studios that are finished or being edited, which will soon take a day |

The first two show all countries or only the one chosen in Box Office. CineBook and the Release Calendar lead there.

**The planned day on every page of the film:**

| Where | What it says |
|---|---|
| Film profile | "Opens in cinemas on Friday 24 July 2026", with the days until then, countries and the start of ticket sales; the countries with their distributors; the ways to the calendar and, without a day, to the release plan |
| Productions | The same line at the top; the list says "Opens 24 Jul" instead of "Ready for release" |
| Home | The day under the poster and in the next steps |
| Calendar | The next three openings above the list of events |
| My Studio | The day under the posters in the making |
| After planning | The notice names the film, the day and the number of countries |

A film that comes back says "Returns to cinemas on …", and its profile lists the countries it returns to. A film for a platform says "Opens on … on …".

## 2. How it works

- New read models: `coming_films` (one row for every planned cinema run or streaming premiere) and `coming_fridays` (one row for each of the next 52 Fridays). `projects`, `industry_projects` and `movie_profile` carry the day as well, and `industry_projects` knows the role `undated`.
- They show public facts only. Budgets, quality and interest of rivals stay private.
- `opening_day.gd` has the words for a day in one place, so that every page says the same.
- `release_calendar` stays: the release plan uses it for the films of each Friday.

## 3. Found on the way

- **"Plan Release" was still offered after a release had been planned,** and nothing on the page said that it was. The stage of a film does not change until it opens, and the page looked at the stage alone.
- **A planned film left the list of Productions.** The list showed films in the making and left out finished ones that had not opened. It begins with "Not opened yet" now.
- **The table in Box Office** showed one country at a time, so a film that opened somewhere else was missing. The new lists begin with all countries.
- **The profile of a film from before the career** lost its table of countries while this was built, because a missing value was read as text. The run with pictures found it.

## 4. Tests

| Test | Checks |
|---|---|
| RL-023 | One film from the shoot to its opening: the day it should be finished and a delay, no day, planned, withdrawn, planned anew, in cinemas; the same day in every list; the filters; the Fridays of a year counted again; every rival's day; films without one; nothing private |
| RR-011, OT-009 | A film that returns, and a film that opens on a platform |
| RP-001 to RP-004 | The new lists in every order without reading tables that grow |
| GD-T7-075 | A finished film without a day says so on three pages, and each leads to the release plan |
| GD-T7-076 | A planned film shows its day in the notice, Productions, Home, Calendar, My Studio and its profile |
| GD-T7-077 | The Release Calendar against the engine's list, its filters, changes and ways; fits at 100% and 130% |
| GD-T7-078 | A film that returns to cinemas says so with its day |
| GD-T7-079 | A film in the making shows the day it should be finished |
| GD-T7-080 | The three lists, for all countries and for one; a film planned for a Friday from there; fits at 100% and 130% |

**Results on Windows (2026-12-31)**

| Tests | Passed |
|---|---|
| Engine | 387 of 387 |
| Foundation | 187 of 187 |
| Page checks, six worlds (seeds 1, 3, 5, 7, 11, 21) | 184 of 184 in each |
| Page checks with pictures, seed 5 | 185 of 185; the pictures of the new page, the lists and the profile were looked at, also in a career with 49 films |

After the run with pictures one line of the film profile was corrected (see part 3). The page checks in six worlds and all engine tests ran after it, without a script fault.

The Release Calendar opens in 0.04 seconds in a career with 49 films (test build, Core i5-11400F).

## 5. Open

- Rivals name their day about four weeks before, so Fridays further away look free. Whether large studios should name a day months ahead, as in reality, is the owner's decision: it would change how rivals plan.
- The look of the page and the lists awaits the owner's approval.
- The Pixel 7 has not run this version yet.
