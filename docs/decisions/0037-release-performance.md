# ADR 0037 — Pages and single days in long careers

- **Status:** Accepted for development. No rule of the game and no gameplay number changes.
- **Date:** 2026-12-27
- **Where:** `engine/src/persistence/career/career_queries.cpp`, `engine/src/application/career/{career_calendar,career_service,rereleases}.cpp`, migration `028_faster_lookups.sql`, `game/scripts/career/{hq_screen,finances_page,career_profile}.gd`
- **Asked for by:** ROADMAP §11, "Profile actual release builds and increasing world sizes; optimize … based on evidence".
- **Builds on:** ADR 0007 (time steps, transactions and the settings of the database). Its settings stay.

## Context

Until now the engine was measured on its own. This time the exported release build was measured the way a player uses it: every page, every tab, tables, single days and months, in new worlds and in careers that are six and a hundred years old. Three things stood out:

1. **Pages waited for the database.** The longer a career, the longer it took. After a hundred years in a large world the game stood still for more than a minute when Home opened.
2. **A single day** took more than the 0.5 s of the budget (TDD §20) in a large world, although the engine needs only about 0.1 s for it.
3. **Something was left in memory** each time Finances showed its transactions.

## Decision

### 1. A page finds its rows first and fills them in afterwards

`query_page` used to compute every column of every row, sort them all, and then return 50. It now asks for the ids of the 50 rows first, in the right order, and computes the other columns only for them. This holds for the 22 kinds of lists whose rows have an id of their own.

- A list still says how many rows there are in all. It is counted without the tables that only add names.
- A list ordered by a figure that has to be added up first (total collection, money from streaming) still adds it up for all its rows.

### 2. Questions about one film look only at that film

Some views put all films of the world together before the first one is found: `public_release` (what a film did in its first cinemas) and `movie_market_run` (every time a film was in cinemas). Joined to other tables they were read whole for every question, sometimes for every row.

- The lists now ask the tables behind the views for one film at a time: `GREENLIGHT_RESULT_OF` and `showings_of` in `career_queries.cpp`.
- The views stay. They are right where all films are wanted.

### 3. Four new indexes (schema 28)

| Index | For |
|---|---|
| `commitment_open_by_project` | What a film has still to pay. Few commitments are open; the settled ones grow with every year |
| `scheduled_event_by_subject` | The event of one festival edition or one television deal |
| `exhibition_agreement_showing` | The cinema chains that show something now |
| `news_item_front` | A page of the news and its number of articles, without reading the articles |

They hold no information of their own. In the largest save at hand (1.16 GB after a hundred years) they need 9 MB and are made in 0.7 s.

### 4. A step of time and its record are one commit

Every order of the player leaves a record, so that an order given twice is carried out once. For time that passes, the record was a second transaction after the last day. It is now written in the same transaction as the last minutes.

- One wait for the disk instead of two: 60 to 90 ms on the computer it was measured on.
- It is also safer. The day and its record are now either both there after a crash, or neither.
- A long advance still commits every second in between (ADR 0007).

### 5. Home asks once

Home asked for the newest projects three times and then for the rights of each film one by one. It now asks for both once and uses the answer everywhere.

### 6. The game can measure itself

`--career-profile` starts the exported game in a mode that opens every page, sorts and searches tables, plays days and months, and writes all times to a file. It uses a career that is given to it, or creates one. A player never sees it.

## What was measured and left alone

- **A larger page cache for the pages** (32 MB instead of 2 MB) made no difference that could be measured. The time went into reading rows that nobody needed, not into reading them from the disk.
- **Months.** Most of a month in a large world is real work: about 80,000 changes to screenings, 15,000 lines in the books, and waiting for the disk. No statement stands out any more.
- **Updating a very old save** (17 s for a medium world and 48 s for a large one after a hundred years, from schema 21). Almost all of it is the check for damage from ADR 0030. It happens once per update, and it stays.

## What stays the same

- **The world.** The same career gives the same films, people and money. The fingerprints of CR-025 did not change.
- **Every answer.** All lists were asked in every order and direction, with the old code and the new, and the answers compared (report T7.12).
- How saves are written, and what a crash can cost.

## Consequences

- Whoever adds a list whose rows have an id adds it to `row_keys()` in `career_queries.cpp`.
- A list must not read a table from end to end that grows with every year. Test RP-003 looks at the plan of every question and names the ones that do.
- Migration 028 is small, but it changes the schema number. A career opened with this version cannot be opened by an older one, as always.
