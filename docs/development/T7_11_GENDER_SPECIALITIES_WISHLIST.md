# T7.11 — Women and men, specialities, and the wishlist as a page

## Overview

The owner asked for the gender of the cast, for what each of them specialises in, and for a menu entry for the wishlist.

The reasons and all rules are in ADR 0036. All numbers are **provisional**. Saves have schema 27.

## 1. What was built

| Part | What it does |
|---|---|
| **Women and men** | Everybody is a woman or a man, from the first name. It stands on the profile, in the Talent list, when casting and on the wishlist. It changes nothing about fame, fees or skill. |
| **Parts** | Beside the name of a character the player chooses whether the part is for a woman, a man or anyone. "Suggest Names" gives names of women and men and sets this to match. Casting asks only people who fit. |
| **Specialities** | Everybody is at home in one or two genres, and can learn a third with good films. In such a film they work a little better, in every job. The profile shows the genres with the films made there and what audiences thought of them. |
| **Talent page** | Shows gender and specialities, and can show only women or men, or only people who are at home in one genre. |
| **Casting page** | Each card says what somebody specialises in, and lights up when that is a genre of the film. "Specialists only" and "Women / Men" narrow the list. "Knows the Genre" puts specialists first. |
| **Wishlist** | A menu entry and a page of its own, under Talent. It can show one profession, women or men, one speciality, or who is free now, in five orders. |
| **Series** | A character stays a woman or a man, whoever plays it next. |
| **Rivals** | Write their parts for women and men, and write one anew for the person they want most. They prefer people who are at home in their film a little. |
| **Letters** | Say when somebody on the wishlist has learned a new genre. |
| **Older careers** | Everybody gets a gender and specialities when the career is opened. |

## 2. Found on the way

- **An answer could reach a page that was gone.** When a page was left while its order was still being carried out, the answer ran on a page that no longer existed. Nothing was lost, but a refusal was never told. The game now shows a refusal wherever the player is (GD-T7-053). This is older than T7.11.
- **An earlier form of the rules made more disasters.** In seven large worlds 30% of the films were disasters, against 26% before. Rivals found less famous stars: a part for a woman or a man halves their choice, and they looked too much for specialists. Now a rival writes a part anew for the person it wants most, prefers specialists only a little, and a speciality counts a little less. Section 4 has the figures.
- **A letter about two people had the wrong title.** When two people on the wishlist learned something on one day, the letter said "2 releases" and did not name each genre. It now speaks of the wishlist and names everybody and what they learned (PT-006).

## 3. Tests

| Test | Checks |
|---|---|
| PT-001 | Names of women, of men and of both, in every style |
| PT-002 | A new world: everybody has a gender and one or two specialities |
| PT-003 | Parts for a woman, a man or anyone, and who can be asked |
| PT-004 | People work a little better in films of their kind |
| PT-005 | Good films of a kind make somebody at home in it, up to three |
| PT-006 | Rivals write parts for women and men, find a cast, and prefer specialists |
| PT-007 | The characters of a series stay who they are |
| PT-008 | A career from before (schema 26) opens, and everybody has a gender and specialities |
| PT-009 | The same orders give the same world |
| GD-T7-050 | Gender and specialities in the Talent list and on a profile, 100% and 130% |
| GD-T7-051 | The filters and orders of the wishlist |
| GD-T7-052 | Characters who are women or men, from their name to casting, and "Specialists only", 100% and 130% |
| GD-T7-053 | A refused order is told when its page was left |

GD-T7-046 and GD-T7-047 now use the new page. Tests that cast a series, or make an offer for a part of a rival, choose somebody who can play it.

## 4. Results

**Windows, 2026-12-27:**

| Checks | Result |
|---|---|
| Career tests, with the nine new ones | **354/354** |
| Foundation tests | **187/187** |
| Page checks in each of the worlds 3, 21, 7, 5, 11 and 1 | **158/158** |

New worlds hold the new rules, so the two fingerprints of CR-025 changed: `099ca934eadb1dca` for a new world and `844e9f9a7b563b3e` after a year.

**The film industry before and after,** in seven large worlds (seeds 7, 11, 2036, 3, 5, 21, 1) of six years. The money is in dollars of 2026, for films that finished in cinemas before 2031. "Earlier try" is a form of the rules that was given up (section 2):

| | Before | Earlier try | Now |
|---|---|---|---|
| Films over $1 billion | 45 of 3,338 (1.3%) | 64 of 3,358 (1.9%) | 51 of 3,326 (1.5%) |
| Films over $500 million | 4.6% | 5.0% | 5.3% |
| Average / middle film | $100M / $25.7M | $111M / $23.4M | $108M / $25.6M |
| Disasters | 25.8% | 29.5% | 27.6% |
| Flops | 27.0% | 26.0% | 26.0% |
| Average films | 18.0% | 17.5% | 17.2% |
| Hits | 20.8% | 18.5% | 20.4% |
| Blockbusters | 8.5% | 8.5% | 8.7% |
| Studios closed | 5 | 7 | 4 |

From one world to another the share of disasters goes from about 24% to 30%, before and now. A small rise of one or two points may remain: people now fit a film more or less well, so films differ a little more from each other.

| People | |
|---|---|
| Women among all people / among actors | 48% / 47% |
| Parts written for women | 46% |
| People whom rivals hired who are at home in the film | 44% |

**Pixel 7:** not tested yet (nor was T7.10).

## 5. Not done

- **Faces.** People are shown with their initials, as before. Pictures of women and men would be new art.
- **A fee for specialists.** Fees follow fame alone.
- **The numbers wait for approval:** how much a speciality is worth, how many films it takes to learn one, and how much rivals look for it.
