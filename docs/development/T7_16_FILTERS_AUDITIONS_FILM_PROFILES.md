# T7.16 — Talents by age and earnings, clear auditions, the approved split of tickets, and the profile of a film

## Overview

The owner asked for four things on 2026-12-28: "i want to filter with talents age fiter,and their earning from career,and if we hold audition we should get result from that audition that how well they fit for the role,and there is TEST-TERMS remove that and fix that,and if we see movie title card we have to go movie profile develop this with well rich visuals".

The rules are in ADR 0040. Saves get schema 30. The split of ticket money is **approved by the owner**; all other numbers are **provisional**.

## 1. What was built

| Part | What it does now |
|---|---|
| **Age and earnings** | Casting, Talent and the wishlist can be narrowed to an age (under 25, 25 to 34, 35 to 44, 45 to 54, 55 and over) and to what somebody earned in their career, in three round amounts of the player's money. All three can put the top earners first. |
| **What somebody earned** | Stands in the list of talents, on the casting page, on the wishlist and in the profile. Every fee and share counts on the day it is paid. Films from before the career are estimated. |
| **Audition** | The page says what it costs before it is held. The result stays: how well they fit out of 100, a word for it, and what was seen of acting, presence and genre. Everybody who auditioned for the part is listed, the best first, and one press leads to their offer. The message after an audition gives the result as well. |
| **Test terms** | Gone from every page, letter and contract. Tickets are split 45% cinemas, 5% distributor, 50% studio after ticket tax. These are the shares the game already used, so no film earns more or less. |
| **Posters lead to films** | Every poster and title of a finished film opens its profile, also the small posters in lists. A film that is still being made opens its production page. |
| **The profile of a film** | Poster and story, rings for audiences and critics, four cards for its place among all films, of its year, its kind and its studio, a line of its life, its people with faces, the weeks as bars, the countries on a map and in a list, reviews, prizes, publicity, rights, its series, and the other films of its director and studio. One's own films also show where the money came from and what it was spent on. Buttons at the top lead to each part. |

An audition for a supporting part also judged presence on the screen before, which the finished film never counts for them. It judges only the acting now.

## 2. Older careers

- Everything that was paid so far is counted once when the career is opened.
- Contracts that were signed under the test keep their shares, which are the same.
- Messages that spoke of test terms lose that sentence.
- Auditions from before keep their range. The page says that no more was written down.

## 3. Found on the way

- **A film in its first weeks had no year** in the lists on profiles, and the line under its poster failed. It says "In cinemas" now.
- **The list of talents was too wide at 130%** with the new column. "Specialises in" is called "Genres" there.
- **Opening the offer of somebody who auditioned** failed when a filter hid them. The filters are cleared then.
- **The profile stood too high**: its title was partly outside a small window. It stands in the middle together with its title now.
- **A film that came back to cinemas** showed only the weeks of its return, and only the countries of that return. It shows its first run and every country now.
- **What the money was spent on** left out advertising and other costs after the shoot. The list adds up to the whole cost now.

## 4. Tests

| Test | Checks |
|---|---|
| PT-010 | Earlier films by the table, every fee and every share counts once, on profiles and in lists alike; counted again, it is the same |
| PT-011 | Every span of ages and of earnings together holds everybody exactly once; casting, talents and wishlist agree |
| PT-012 | The parts of an audition agree with its result, a lead and a supporting part are judged on what counts, the same order gives the same result |
| PT-013 | A save of schema 29: nothing signed changes, messages are cleaned, later films sign the approved split |
| PT-014 | The four places of films, counted again one by one; only one's own films lead to finances |
| All suites that release films | Every contract has the approved shares |
| GD-T4-001, GD-T4-005 | The pages name the split in plain words and speak of no test |
| GD-T7-065 | Casting by age and earnings, top earners first, one press clears it |
| GD-T7-066 | The result of an audition in a figure and in words; it stays, and leads to the offer |
| GD-T7-067 | The same filters for talents and the wishlist; nobody is left out or counted twice |
| GD-T7-068 | The profile of an own, a rival's, an old and an unseen film: place, life, weeks, money only for one's own, costs that add up; fits at 100% and 130% |
| GD-T7-069 | Every poster leads to its film, a press beside it does not, and nothing in the game speaks of test terms |

**Results on Windows (2026-12-28)**

| Tests | Passed |
|---|---|
| Engine | 379 of 379 |
| Foundation | 187 of 187 |
| Page checks, six worlds (seeds 1, 3, 5, 7, 11, 21) | 173 of 173 in each |
| Page checks with pictures, seed 5 | 174 of 174; the pictures of casting, auditions, talents, the wishlist and four film profiles were looked at |

In a large world with six years of play and 1,640 films, the profile of a film opens in 0.14 seconds, and its pictures are drawn 0.18 seconds later (test build, Core i5-11400F).

## 5. Open

- The estimates for earlier films, the amounts of the filter, the words for an audition and the look of the profile await the owner's approval.
- A rival's film has no profile until it is finished; its poster does not react before. One's own opens its production page.
- The Pixel 7 has not run this version yet.
