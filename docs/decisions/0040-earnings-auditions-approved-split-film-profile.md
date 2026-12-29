# ADR 0040 — What people earned, what an audition shows, the approved split of tickets, and the profile of a film

- **Status:** Accepted for development. The **split of ticket money is approved by the owner (2026-12-28)**. All other numbers are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-28
- **Where:** `engine/src/application/career/talent_earnings.{h,cpp}`, `casting_desk.{h,cpp}`, `talent_wishes.{h,cpp}`, `studio_operations.cpp`, `film_shares.cpp`, `release_rules.h`, `release_operations.cpp`, `engine/src/persistence/career/career_queries.cpp`, `game/scripts/career/film_profile.gd`, `casting_page.gd`, `game/components/`. Migration 030 (schema 30). Rule versions 41 `t7-earnings-1` and 42 `fixed_45_5_50`.
- **Asked for by the owner:** "i want to filter with talents age fiter,and their earning from career,and if we hold audition we should get result from that audition that how well they fit for the role,and there is TEST-TERMS remove that and fix that,and if we see movie title card we have to go movie profile develop this with well rich visuals".
- **Replaces:** the TEST-ONLY settlement of ADR 0008 (section 2).

## 1. The split of ticket money

The owner was asked how tickets are split and answered: **"Keep 45 / 5 / 50"**.

| Party | Share of the tickets after ticket tax |
|---|---|
| Cinemas | 45% |
| Distributor | 5% |
| Studio | 50% (the rest, so that nothing is lost to rounding) |

1. It is the same in every week and every country, for the player and for rivals.
2. It is a rule of its own (id 42, status `approved`). New contracts carry `policy_code = 'fixed_45_5_50'` and `test_only = 0`.
3. The shares are those of the test, so no film earns more or less than before, and running careers do not change.
4. Contracts that were signed under the test stay as they were signed: they are immutable, and rule 16 stays in those careers. Messages that spoke of test terms lose that sentence once, when the career is opened.
5. The game no longer shows the words "test terms" anywhere. Where the split matters (release plan, box office, finances) one plain sentence says it.
6. The 70% / 50% examples from early talks are **not** approved and are not in the game.

## 2. What people earned in their career

1. Every fee and every share that is paid to somebody is added to what they have earned, on the day it is paid, in the money of the player's country at the rate of that day.
2. Films from before the career have no contracts. What they paid is an **estimate**: a part of what the film collected.

   | Job | Part of the collection |
   |---|---|
   | Director | 2.5% |
   | First lead | 2% |
   | Other leads | 1.2% |
   | Writer | 0.75% |
   | Supporting actor, music director | 0.4% |
   | Camera | 0.3% |
   | Editor | 0.2% |

3. An older career counts all payments once, when it is opened. A share that was paid over several weeks is counted at the rate of its first payment then; only shares in foreign money can differ by a little.
4. The earnings are public, like fees. Nothing in the simulation reads them.
5. The filters part people at three round amounts near 1, 5 and 20 million dollars, in the player's money. In a world of six years a middle career has earned about 2.6 million, a quarter more than 7.9 million, and one in ten more than 20 million.

## 3. What an audition shows

1. An audition gave a range (for instance 48 to 64) that was easy to miss. Now it gives a **result that stays**: how well they fit the part out of 100, a word for it, and what was seen: acting, presence on the screen, and whether they are at home in this kind of film.
2. It is measured on what counts in the finished film. Of a lead that is 60% acting and 40% presence. Of a supporting actor **only the acting** counts; before, the audition also counted presence for them, which the film never did.
3. A reading is not exact: up to 8 points off, as before. The parts agree with the whole.

   | Out of 100 | Says |
   |---|---|
   | 75 and more | made for this part |
   | 62 to 74 | a strong fit |
   | 50 to 61 | a good fit |
   | 38 to 49 | a weak fit |
   | below 38 | not right for this part |

   In a new world half of all actors are above 51, one in ten above 66, and one in a hundred above 81.
4. Everybody who auditioned for a part is listed, the best first. One press leads to their offer.
5. The page says what an audition costs before it is held.
6. Auditions from before this version keep their range and say that no more was written down.

## 4. The profile of a film

1. Every poster and every title of a finished film leads to its profile: on the pages, and in the lists by a press on the small poster. The rest of the row does what it did before.
2. A film that is still being made has no profile yet and leads to its production page.
3. The profile shows, as far as it is known: the scores, the place among all films, of its year, its kind and its studio, its life from the green light to the last re-release, its people, its weeks and countries, reviews, awards, publicity, rights, its series, and other films of its director and studio.
4. What a film cost and brought is shown for one's own films only. Of films from before the career nobody knows when they were finished.
5. The place of a film is worked out when the page is opened (query `movie_standing`), from the same totals as the All Countries page.

## Why not

- **No split that changes by week.** The owner chose one that stays the same. Weekly steps would need the cinemas to plan with them.
- **No earnings from outside films** (advertising, television). The game has no such work for people.
- **No exact result of an audition.** Then nobody would need to judge anything, and the best actor would always be known.
- **No second try for the same part.** The player could otherwise pay until the reading is exact.

## Open for the owner

- The estimates for earlier films, the three amounts of the filter and the words for an audition are provisional.
- A split that depends on the week, the size of a film or the distributor is not planned. It would be a new decision.
