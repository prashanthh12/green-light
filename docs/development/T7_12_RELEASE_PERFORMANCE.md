# T7.12 — How fast the finished game is, and what made it wait

## Overview

The exported release build was measured the way a player uses it: every page and tab, sorted and searched tables, single days and months. It ran in new worlds and in careers that are six and a hundred years old. What made it wait was then taken out, slowest first.

Nothing about the game itself changed: the same career gives the same films, people and money. The reasons are in ADR 0037. Saves have schema 28.

## 1. How it was measured

- **The game measures itself.** `Greenlight.exe -- --career-profile` opens all pages one after the other and writes every time to a file. "Open" is the time until a page is there. "Longest frame" is the longest time the picture stood still right after it.
- **The computer:** Intel Core i5-11400F, 16 GB of memory, one SATA SSD, Windows 11. One run at a time, with nothing else working.
- **Before** is the code of T7.11, exported the same way. **After** is this version.
- **The worlds:** a new medium one and a new large one; a large one of six years; a medium and a large one of a hundred years. In the old ones the busiest studio was made the player's, so its lists are as long as they can get.

## 2. Results

**Opening pages,** in seconds:

| Page | Large world, 6 years: before | after | Medium world, 100 years: before | after | Large world, 100 years: before | after |
|---|---:|---:|---:|---:|---:|---:|
| Headquarters, when the career is opened | 0.49 | **0.12** | 63.3 | **0.25** | 134.0 | **0.36** |
| Home | 0.32 | **0.07** | 60.5 | **0.20** | 131.3 | **0.30** |
| Other Rights | 0.41 | **0.07** | 57.3 | **0.07** | | |
| Streaming | 0.21 | **0.08** | 23.9 | **0.07** | | |
| Box Office | 0.36 | **0.20** | 1.4 | **0.59** | 2.5 | **0.87** |
| Back Catalogue | 0.24 | **0.17** | 0.9 | **0.24** | 1.8 | **0.32** |
| News | 0.25 | **0.09** | | | 1.0 | **0.13** |
| Industry | 0.25 | **0.10** | | | | |

Empty fields were not measured before, or do not stand out. The old version was stopped after five minutes in the worlds of a hundred years, so it did not get through all pages there.

**Time that passes:**

| World | A day before | after | A month before | after |
|---|---:|---:|---:|---:|
| Medium, new | 0.05 s | **0.03 s** | 0.10 s | 0.09 s |
| Large, new | 0.05 s | **0.04 s** | 0.26 s | 0.26 s |
| Large, 6 years | 0.58 s | **0.17 s** | 4.1 s | **3.6 s** |
| Medium, 100 years | | 0.28 s | | 2.4 s |
| Large, 100 years | | 0.49 s | | 7.1 s |

A day is the middle of ten days, a month the middle of two or three.

**While time passes,** the picture stood still for up to 0.34 s in the large world of six years. It is 0.10 s now. In the largest world it is up to 0.36 s.

**Against the budget** (TDD §20, which is meant for a medium world):

| | Budget on Windows | Medium world, new | Medium world, 100 years | Large world, 100 years |
|---|---:|---:|---:|---:|
| One day, the longest of ten | 0.5 s (95 of 100 days) | 0.04 s | 0.39 s | 0.84 s |
| One month | 5 s | 0.09 s | 2.4 s | 7.1 s |
| One picture | 16.7 ms | 1 to 2 ms | 1 to 3 ms | 1 to 3 ms |
| A sorted or searched table, the slowest | 0.1 s | 0.03 s | 0.06 s | 0.09 s |
| Memory | 1 GB | 0.24 GB | | 0.44 GB |

The menu is there 2.3 to 2.5 s after the start, and an up-to-date career of a hundred years opens in 0.3 s.

The medium world keeps all of these limits even after a hundred years. The large one does not for days and months. The budget was not made for it, but a player will notice.

## 3. What was changed

| What made the game wait | What it does now |
|---|---|
| A list computed every column of every row, sorted them all and returned 50 | It finds the 50 rows first and fills in their columns afterwards |
| Questions about one film put the results of all films together first, sometimes once for every row | They look at that film only |
| Home asked for the newest projects three times, and for the rights of each film one by one | It asks once |
| Four kinds of rows could only be found by reading a whole table | Four new indexes (migration `028_faster_lookups.sql`) |
| A day waited for the disk twice: for the day, and for the note that the order was carried out | Both are one commit, which is also safer |
| Finances kept a hidden box in memory every time it showed the transactions | It is not made any more |

## 4. Tests

| Test | Checks |
|---|---|
| RP-001 | A save of schema 27 gets the four indexes, stays the same world, and goes on like one that always had them |
| RP-002 | 18 kinds of lists, in every order and direction: three short pages hold the same rows as one long page |
| RP-003 | No list reads a table from end to end that grows with every year. The test looks at the plan of every question the pages ask |
| RP-004 | A day and its record are one commit. If the disk refuses it, neither is left, and the same order works later. A month day by day gives the same world as a month at once |
| GD-T7-054 | The pages that were open leave nothing in memory |

RP-003 found one more slow list while it was being written: Franchises read the results of all films for every franchise.

**The same answers.** In the six-year world, the old and the new code answered all 4,640 questions the lists can ask, in every order and direction. There was no difference. In the hundred-year world the old code was too slow to answer everything; 1,053 answers were compared there, also without a difference.

**Windows, 2026-12-27:**

| Checks | Result |
|---|---|
| Career tests, with the four new ones | **358/358** |
| Foundation tests | **187/187** |
| Page checks in each of the worlds 3, 21, 7, 5, 11 and 1 | **159/159** |
| The same checks in a real window with pictures, world 5 | **159/159** |

The two fingerprints of CR-025 are the ones of T7.11.

**The same worlds.** Seven large worlds (seeds 7, 11, 2036, 3, 5, 21 and 1) were played for six years with this version and compared with those of T7.11, table by table and row by row. All of it is equal: every film, person, contract and entry in the books. Only the number and creation time of the save and the list of migrations differ. So the share of disasters and of films over $1 billion is the same as before, too.

## 5. What is still slow

- **A month in a large world:** 3.6 s after six years and 7 s after a hundred. Most of it is the work itself: about 80,000 changes to screenings and 15,000 lines in the books, and then the disk. No single question stands out any more.
- **The first time an old career is opened in a new version,** it is copied, checked for damage and updated: 26 s for a medium world of a hundred years, 38 s for a large one, 4.5 s for a large one of six years. This happens once per update and is what keeps careers safe (ADR 0030).
- **Box Office** is the slowest page that is left: 0.87 s in the largest world. Most of it is the list of all films that were ever shown in premium halls of a country.

## 6. Not done

- **The Pixel 7 has not run this version yet.** All times here are from Windows. A phone is slower, so it should gain more, but that is not measured.
- **Signed release builds** are the next step on the roadmap. They need signing keys, which are the owner's.
