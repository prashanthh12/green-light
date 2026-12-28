# T7.13 — Films are dubbed before they open

## Overview

The owner asked for dubs before a film comes to cinemas: "at now we only dub after completion of movie, so i want dubbed version to their language it gives more tickets solds".

The reasons and all rules are in ADR 0038. All numbers are **provisional**. Saves have schema 29.

## 1. What was built

| Part | What it does |
|---|---|
| **Ordering** | A film can be dubbed from the day its editing begins until its run is over. A dub takes 21 days, or as long as the editing if that takes longer. |
| **Tickets** | In a country with another language 45 of 100 people who like foreign films follow subtitles. With a dub it is 75 in Germany, France, Italy, Spain, Russia, Brazil and Mexico, 65 in India, Japan, China and Turkey, and 55 elsewhere. |
| **The film's page** | A section "Dubbed versions": what is recorded, what is ready, and "Order Dubs…". |
| **The choice** | One line for each language: countries, how many more tickets, the price and what it should bring. The best comes first, and what pays off is ticked. |
| **The release plan** | Each country says whether it sees the film dubbed or with subtitles, and what a dub would make of its forecast. Dubs can be ordered from here. A dub that is ready only after the opening is named. |
| **Box office** | Each country says how it saw the film. |
| **Home, Calendar, Inbox** | Home says when a dub should pay off. The calendar shows the day dubs are finished, and a letter comes. |
| **Rivals** | Order dubs by the same rules when they plan a release, where that pays off. |
| **Back Catalogue** | Dubs for old films cost and take the same as dubs before a release, and help as much. |
| **Older careers** | Open as before. Their films that are being edited, finished or in cinemas can be dubbed too. |

## 2. What a dub brings

One film of a studio in India, in the same world with and without dubs (DV-004):

| Country | With subtitles | Dubbed |
|---|---|---|
| Germany | 249,816 tickets | 433,600 tickets |
| Brazil | 734,513 tickets | 1,196,538 tickets |
| United States (no dub) | 377,482 tickets | 378,934 tickets |

The two dubs cost about $210,000 together and brought about four times as much. The game had expected 470,000 more tickets, and it became 646,000: an estimate cannot know how much people will like a film.

For a film of two hours a German dub costs about $160,000 in 2026, a Portuguese one $54,000. A dub pays off for films that people abroad have heard of. For a small film that hardly anybody knows, most dubs do not, and the game says so.

## 3. Found on the way

- **The first price was too high.** A dub cost three times as much, as in the Back Catalogue before. Only the largest films could afford one, and those are dubbed by their distributors anyway. The price is now a third.
- **The release plan grew too tall.** At 130% its buttons were below the edge of the window. It now fits, and shows more countries at once where there is room (GD-T7-056).
- **A letter was wrong for late dubs.** When a dub was ready after a country had stopped showing the film, the letter said that cinemas there show it "from today on". It now says that the dub counts when the film returns (DV-005).
- **The word about dubs had no room in the table of countries.** At the usual size of the window its column was left out. It now comes before "Know it" (GD-T7-058).
- **Two tests depended on luck.** FS-007 waited 200 days for a rival to give somebody a share, and WP-007 looked for three announced phases in one world of six years. In the seven large worlds rivals announce as many phases as before (96 now, 82 then). Both tests now wait longer where a world is slow: two and nine years at most.

## 4. Tests

| Test | Checks |
|---|---|
| DV-001 | How many people follow a film in each country, and what a dub costs |
| DV-002 | The list of languages, and what the player may order when |
| DV-003 | An order: what is paid and written down, and orders that are refused |
| DV-004 | More tickets in countries with a dub, and none elsewhere |
| DV-005 | A dub that is ready after the opening, or after the run |
| DV-006 | Dubs of a film that is still being edited |
| DV-007 | Dubs of a film that is cancelled |
| DV-008 | Events, which distributors dub themselves |
| DV-009 | Dubs in the Back Catalogue |
| DV-010 | Rivals order dubs, by the same rules |
| DV-011 | The same orders give the same world |
| DV-012 | A career from before (schema 28) opens and can order dubs |
| GD-T7-055 | The film's page and the choice of languages, 100% and 130% |
| GD-T7-056 | The release plan with dubs, and one that comes too late |
| GD-T7-057 | The box office says how each country saw the film |
| GD-T7-058 | Nineteen countries and thirteen languages: the list fits at 100% and 130%, and the answer takes 4 ms |

## 5. Results

**Windows, 2026-12-28:**

| Checks | Result |
|---|---|
| Career tests, with the twelve new ones | **370/370** |
| Foundation tests | **187/187** |
| Page checks in each of the worlds 3, 21, 7, 5, 11 and 1 | **163/163** |
| The same checks in a real window with pictures, world 5 | **163/163** |

New worlds hold the new rules, so the two fingerprints of CR-025 changed: `b2e339ae05e351ac` for a new world and `49aa024a900b39ab` after a year.

**The film industry before and after,** in seven large worlds (seeds 7, 11, 2036, 3, 5, 21, 1) of six years. The money is in dollars of 2026, for films that finished in cinemas before 2031. "Earlier try" is a form of the rules that was given up: 80 and 68 of 100 people instead of 75 and 65.

| | Before | Earlier try | Now |
|---|---|---|---|
| Films over $1 billion | 51 of 3,326 (1.5%) | 65 of 3,328 (2.0%) | 62 of 3,400 (1.8%) |
| Films over $500 million | 5.3% | 5.3% | 5.2% |
| Average / middle film | $108M / $25.6M | $113M / $25.8M | $112M / $24.7M |
| Disasters | 27.6% | 29.7% | 29.5% |
| Flops | 26.0% | 23.6% | 25.1% |
| Average films | 17.2% | 16.7% | 16.5% |
| Hits | 20.4% | 19.8% | 19.6% |
| Blockbusters | 8.7% | 10.2% | 9.3% |
| Studios closed | 4 | 9 | 4 |

**Disasters rose by about two points.** From one world to another their share went from 25% to 31% before, and goes from 27% to 34% now, so a part of this is chance. The rest has a reason: large films from abroad now win more people in countries like Mexico (21% more tickets sold in all), Italy, Spain and France (11 to 14%), and small local films lose some of theirs. The share of disasters and of films over $1 billion was confirmed by the owner. Dubs were made a little weaker because of this ("Earlier try"), which changed little. The small shift that is left comes with what dubs are for, and was kept.

| Rivals and dubs, seven worlds of six years | |
|---|---|
| Films that were dubbed | 651, nearly all films with a large budget, few small ones |
| Countries with another language that saw a film dubbed / with subtitles | 4,379 / 2,202 |
| Languages asked for most | Chinese, English, French, German, Spanish |

## 6. Not done

- **A choice of voice actors.** It would be a second casting for every language.
- **An effect of how good a dub is.** Every dub has a rating, and it changes nothing yet.
- **The numbers wait for approval:** how many people follow a dub in which country, the price, the days, and when rivals order one. Published surveys support the first group of countries. Where the others stand is our choice (ADR 0038).
