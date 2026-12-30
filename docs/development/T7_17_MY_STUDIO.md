# T7.17 — My Studio

## Overview

The owner asked on 2026-12-29: "want to build your studio and films,achivements of films,box office,rights and all things of my studios,rank of my studio things i want build lke that".

Until now all of this stood on many pages, and some of it nowhere. "My Studio" is one page for everything that belongs to the player's studio. The rules are in ADR 0041. All targets and limits are **provisional**. Saves do not change (schema 30), and no rule of the simulation changes.

## 1. What was built

| Tab | What it shows |
|---|---|
| **Overview** | The studio's crest and name, who founded it, when and where; rings for reputation and achievements; collection, tickets, films, prizes and income from rights; its place among all studios; its best films as posters; films in the making; the newest achievements; its life as a line; its own companies and franchises |
| **Films** | Every film with its poster, collection, tickets, scores, verdict, profit or loss, and **badges** for what it can be proud of. To be chosen (in cinemas, hits, with prizes) and sorted five ways. Buttons lead to its profile, its money and its rights |
| **Rank** | Eight measures as cards: total collection, this year, tickets, biggest film, films, audience score, prizes, reputation. A press shows the table of all studios by this measure, with the own row lit, what is missing to the next place, and the place of every year as a line |
| **Achievements** | 25 goals with 117 levels in five groups (up to three fewer in a world with few countries). Each has a medal with one piece for every level, the day and the film with which a level was reached, and how far it is to the next |
| **Box Office** | Ticket sales year by year, the countries on a map and in a list, the films and the kinds of film that brought the most |
| **Rights** | Every finished film with its four rights (streaming, television, music, merchandise): free, in talks, an offer that waits, sold to whom and until when. A press leads to the page where it can be sold. Above it what was paid, what is still to come, what runs and what ends soon |

More:

- The page stands right after Home. The studio's picture at the top left and its company profile lead there too.
- **Badges stand in the profile of every film**, of rivals as well.
- When a goal is reached, one sentence says so after time has moved on, and a number stands beside "My Studio" until the page is opened.
- Help has a topic for the page.
- Before the first film every tab says what will stand there and leads to Productions.

## 2. How it works

- `studio_board`, `studio_films` and `studio_countries` are new lists of the engine. They use public facts only.
- `my_studio` works out films, badges, goals and rights in one go. Nothing is stored, so older careers have their whole history at once.
- The measuring run (`--career-profile`) can take pictures: `--profile-shots=<folder>`, and `--profile-only=<page>` looks at one page.

## 3. Found on the way

- **Streaming licences that had run out** were shown as sold. They have a state of their own (`expired`), and the report only knew the one of the other rights. The test did not see it, because it made the same mistake. It lets the licences of a film run out now.
- **A new studio was "No. 1" by prizes** on its first day, because nobody had one. Whoever has nothing yet has no place now, and the page says what brings one.
- **The last of seven studios reached the goal "among the ten best".** In a small world a place of a year counts only in the better half of the table.
- **The line of places** put two years beside each other when there was no film between them. Years keep their distance now, and the line is dashed over a gap.
- **The places of all films** took a second in a world of a hundred years when the database ranked them. The engine counts them itself now, in 0.05 seconds.
- **Pages were opened by number** in three places. They are opened by name now, so that a new page moves nothing.

## 4. Tests

| Test | Checks |
|---|---|
| MS-001 | The table of all studios: the same figures as on other pages, places counted again, no place for nothing, every order |
| MS-002 | What the studio's films sold in each country, counted again |
| MS-003 | Every goal: how far, on which day, with which film |
| MS-004 | Badges of films of every studio, and of one film alone |
| MS-005 | Every right of every film: free, sold to whom, until when, for how much; a licence that ran out is free again |
| MS-006 | A new studio has reached nothing, and looking changes nothing in the career |
| MS-007 | Large numbers in words |
| GD-T7-070 | A new studio: the ways to the page, what an empty tab says and where it leads; fits at 100% and 130% |
| GD-T7-071 | A studio with films: all of it is there, with the engine's figures; fits at 100% and 130% |
| GD-T7-072 | The rank by all eight measures, the own row, the next place, all studios |
| GD-T7-073 | Films chosen and sorted, their badges here and in the profile, the ways to money and rights |
| GD-T7-074 | Goals, years and rights are complete; a goal is announced once |

**Results on Windows (2026-12-29)**

| Tests | Passed |
|---|---|
| Engine | 386 of 386 |
| Foundation | 187 of 187 |
| Page checks, six worlds (seeds 1, 3, 5, 7, 11, 21) | 178 of 178 in each |
| Page checks with pictures, seed 5 | 179 of 179; the pictures of My Studio were looked at for a new studio, for one with two films, and for one with 49 films in another career |

After the full engine run and the run with pictures one detail was changed: a year without a ticket sold is not named as the last finished year any more. The seven tests of My Studio and the page checks in six worlds were run again after it.

In a large world with six years of play, and a studio with 49 films, the tabs of My Studio open in 0.02 to 0.07 seconds (test build, Core i5-11400F).

## 5. Open

- The goals, their targets and names, the limits for badges and the look of the page await the owner's approval.
- Goals bring nothing. Whether they ever should is the owner's decision.
- The Pixel 7 has not run this version yet.
