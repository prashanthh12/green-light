# T7.10 — A wishlist, the total collection, phases of a franchise, and shares only in sequels

## Overview

The owner asked for five things: a wishlist of people with offers from it, one total for all countries together, mixed genres in franchises, phases that are announced, and shares that only big stars ask for, and only in sequels.

The reasons and all rules are in ADR 0035. All numbers are **provisional**. Saves have schema 26.

## 1. What was built

| Part | What it does |
|---|---|
| **Wishlist** | A tab on the Talent page for up to 100 people. It shows who is free, what they ask today, how their fame has changed, and which open parts of your films suit them. People get on it from the Talent page, their profile, or the star when casting. |
| **Offers from the list** | "Offer…" opens the casting page with that person ready. Casting can show only people from the list, also those who are busy. Letters say when somebody is free again or about to stop, and Home says when somebody could have a part. |
| **Total collection** | What a film sold in all countries together, in your own money and in dollars. Box Office has a list for it ("All Countries"). It is also on the film's page, in Your Releases, Film Library, Back Catalogue, Franchises, filmographies and companies. The page of a run shows which countries the money came from. |
| **Genres in a franchise** | A planned film has one genre or two. "Change…" changes title, genres and phase until the film is started. |
| **Phases** | Choose the films of a phase and a quarter of a year for each, then announce them together. The announcement is an evening on a stage that can be watched again. The page shows what is promised and what was kept. |
| **Shares** | Nobody asks for a share of a first film. In sequels, prequels, spin-offs, crossovers and reboots, stars with a fame of 70 or more may ask for one; those who were in the series before ask more often. The limit of 5% stays. |
| **Rivals** | Announce phases by the same rules, and give shares by the new ones. |

## 2. Found on the way

- **Totals of an older save used the exchange rates of the wrong month** when two films ended in the same four weeks and the rates moved between them. WP-008 found it: it compares an updated save with one that had the new version from the start. Each film now uses the rates of its own last day.
- **The same person had an audience score of 39 on one page and 40 on another.** One page rounded, the other cut off. Both round now.
- **People unknown in the player's country** had "In your home market" under a popularity of 0. It now says that they are unknown there.
- **The new column made the list under Your Releases too wide** at an interface size of 130%. The list leaves it out when there is no room; the total stands beside it anyway.
- **Rivals kept their promises far too early.** In the first measurement almost every film of a rival's phase opened about a year before its quarter, because work on it began 850 days ahead. It begins 540 days ahead now, and a film that is ready waits for its quarter.
- **CineBook's page "Clashes" was a little too wide** at 130% in a real window. The checks without a window did not see it. Its columns are narrower now, and long figures wrap. This is older than T7.10.
- **Earlier versions of a career followed the clock of the device.** Windows set its clock back by four seconds during a run of the checks, and Load Career listed the versions in the wrong order. With a larger change a new version would have counted as the oldest and been deleted at once. A new version now never gets an earlier time than the ones that are there (SV-018). This is older than T7.10.

## 3. Tests

| Test | Checks |
|---|---|
| WP-001 | Quarters of a year, and the form of the new orders |
| WP-002 | The wishlist: who is on it, which parts suit them, the letters, and that nothing else in the world changes |
| WP-003 | The total of a film: every country, every page, later runs, and rates that move |
| WP-004 | Two genres in a series, changing a plan, announcing a phase, and giving it up |
| WP-005 | A phase whose films come as promised |
| WP-006 | A phase whose last film comes much too late |
| WP-007 | Rivals announce phases and keep most of their promises |
| WP-008 | A career from before (schema 25) opens, and every film gets the total it would have had |
| WP-009 | The same orders give the same world |
| SV-018 | A clock that was set back does not make a new version the oldest |
| GD-T7-045 | The total of a film is one figure: its countries add up to it, and every page shows the same |
| GD-T7-046 | People go on the wishlist from the Talent page and from their profile, 100% and 130% |
| GD-T7-047 | An offer that begins on the wishlist; the star and "Wishlist only" when casting |
| GD-T7-048 | Films of a series with two genres, and a plan that changes |
| GD-T7-049 | A phase is announced on its stage, and the page and a letter keep the promise, 100% and 130% |

The older checks for shares (FS-001 to FS-009, GD-T7-030 to GD-T7-032) now use a sequel, and also check that nobody asks for a share of a first film.

## 4. Results

**Windows, 2026-12-27:**

| Checks | Result |
|---|---|
| Career tests, with the ten new ones | **345/345** |
| Foundation tests | **187/187** |
| Page checks in each of the worlds 3, 21, 7, 5, 11 and 1 | **154/154** |

New worlds hold the new rules, so the two fingerprints of CR-025 changed: `e650955a9433fabd` for a new world and `d82fd7648030b335` after a year.

**The film industry before and after,** in seven large worlds (seeds 7, 11, 2036, 3, 5, 21, 1) of six years. The money is in dollars of 2026, for films that finished in cinemas before 2031:

| | Before | After |
|---|---|---|
| Films over $1 billion | 51 of 3,352 (1.5%) | 45 of 3,338 (1.3%) |
| Films over $500 million | 5.0% | 4.6% |
| Average / middle film | $109M / $27.1M | $100M / $25.7M |
| Disasters | 25.4% | 25.8% |
| Flops | 26.1% | 27.0% |
| Average films | 18.3% | 18.0% |
| Hits | 20.1% | 20.8% |
| Blockbusters | 10.2% | 8.5% |
| From the idea to the green light | 137 days | 138 days |
| Studios closed | 7 | 5 |
| Shares given by rivals | 1,564 | 253, all in sequels and other follow-ups |

- **Blockbusters are a little rarer, and that is not chance:** there are fewer in every one of the seven worlds. Rivals used to win the best directors and leads for a first film with a share. Now they cannot, and their larger first films score one to two points less. The number is about what it was before T7.9 (8.7%).
- **Disasters and films over $1 billion did not change** beyond what chance does. Worlds differ by about ten such films.

**Phases of rivals** in the same worlds, up to 2031:

| | Number |
|---|---|
| Phases announced | 77, with 194 films |
| Films begun | 87 |
| Films shown | 30: 23 in their quarter, 7 later (1 of them more than 180 days), none before |
| Not shown although the quarter is over | 6 |
| Phases that are over | 4: 3 kept, 1 broken |

Most phases run longer than the six years that were measured.

**Pixel 7:** not tested yet.

## 5. Not done

- **An offer needs a part.** Nobody can be held for a film that does not exist yet. An option on somebody's time would be a deal of its own.
- **The quarters of a phase cannot be moved**, and a phase cannot get more films after it was announced.
- **Total collection is tickets only.** Streaming, television, music and merchandise are in Finances.
- **The numbers wait for approval:** from which fame on stars ask for a share, how many do, what a phase brings and costs, and how often rivals announce one.
