# T7.9 — New films, casting, and a cost that comes from the making

## Overview

The owner asked for four things: mix genres, choose the cast when a film begins, name the characters, and **no budget to choose at the start**. What a film costs should follow from how it is made, the game should show how large the film is, and hiring should be easy.

The reasons and all rules are in ADR 0034. All numbers are **provisional**. Saves have schema 25.

## 1. What was built

| Part | What it does |
|---|---|
| **New Film** | A page instead of a window: title, one or two genres, how many people direct and act, and the names of the characters. It shows a poster, how large such films usually are, how much people at home like them, and what they live from. No budget. |
| **Casting** | A page of its own. On the left all parts of the film, on the right the people who could take one: fee, fame, films, what audiences thought of them, and whether they made such films before. Four orders, a search, countries, a highest fee. |
| **Offers** | Four usual amounts with the chance of a yes in words ("probably no" to "almost surely yes"), or any other percentage. After an offer the page goes on to the next open part. |
| **How It Is Made** | Crew, sets, places and days with a plus and a minus each. The cost, the size (tiny, small, medium, big, huge, giant), the look and the risk change at once, and the page says how much is missing to the next size. |
| **Green light** | Asks before it is given: what is set aside, what stays free, which parts nobody has signed for. |
| **Rivals** | Mix genres too, unless audiences like the main genre alone better, and name their characters. They make their films alike in everything, so their costs are what they were. |

The window for a new project, the casting window and the budget choice for a franchise film are gone. Help and the first steps explain the new way.

## 2. Found on the way

- **The check of a save missed forbidden values.** SQLite leaves out its rules for values when a file is opened for reading only, so the check called a career sound that was not. This gap was there since T7.5. The check now opens the file so that the rules count, and forbids itself to write. SV-013 tests it.
- **The window for a director's cut could be pressed without enough money.** It now says how much is free and waits.
- **The chosen button was hard to see** on a card of nearly the same colour. It now has an outline, on every page.
- **A planned film kept the prices of the day it was planned,** while the green light asked for those of today. The cost now follows the prices every month.
- **Rivals mixed genres by chance alone at first.** A genre people love, mixed with one they like less, is liked less than alone. In seven large worlds 41 films earned over $1 billion instead of 61. Part of that can be chance, but the owner wants that share left alone, so a rival now leaves the second genre out when audiences like the main genre alone better (section 4).
- **The phone build list of the project** did not know the new source files. It does now, and it builds the planning tests.
- **The phone's keyboard opened by itself** on New Career and on the new film page, and covered nearly the whole page. The page checks cannot see that keyboard; it showed when the back gesture was tried on the Pixel 7. Without a real keyboard the cursor now waits for a tap.

## 3. Tests

| Test | Checks |
|---|---|
| FP-001 | What a film costs, how large it is, what it looks like, and how two genres mix |
| FP-002 | A new film: two genres, its cast and its characters, and no budget |
| FP-003 | A plan sets cost, size and dates, follows the prices, and keeps what was promised |
| FP-004 | The money shows where the film needs it |
| FP-005 | Characters: names, credits, series, and the films of rivals |
| FP-006 | Mixes in the whole industry: audiences, juries, rights, pages and press |
| FP-007 | Casting: who suits, who is free, what they ask and how likely they say yes |
| FP-008 | A career from before (schema 24) opens, and its films can be planned |
| FP-009 | The same orders give the same world |
| GD-T7-040 | The new film page: two genres, the wanted cast, names, no budget, 100% and 130% |
| GD-T7-041 | The casting page: orders, search, chances, the next part, names, 100% and 130% |
| GD-T7-042 | Crew, sets, places and days decide cost and size; a plan waits on the page until it is used |
| GD-T7-043 | The green light says what it costs and settles how the film is made |
| GD-T7-044 | A page that opens puts the cursor into its first field only when there is a real keyboard |

The older checks for casting, shares, crew and franchises use the new pages.

## 4. Results

**Windows, 2026-12-26 and 2026-12-27:**

| Checks | Result |
|---|---|
| Career tests, with the nine new ones | **335/335** |
| Foundation tests | **187/187** |
| Page checks in each of the worlds 5, 11, 3, 21 and 1 | **149/149** |
| Page checks in world 7 | **147/147** |

In world 7 the studio has too little money for a showcase by then, so the two checks of that evening are left out there. They run in the other five.

Two older checks took one world for all worlds and were corrected. GD-T6-029 now waits until another studio has a series and asks that every series shows a film. GD-T6-022 now looks at both ends of the likely fee.

New worlds hold the new rules, so the two fingerprints of CR-025 changed: `ca8cf99d9d44bdf5` for a new world and `fb19aeb14a472032` after a year. The phone prints the same.

**The film industry before and after,** in seven large worlds (seeds 7, 11, 2036, 3, 5, 21, 1) of six years. The money is in dollars of 2026, for films that finished in cinemas before 2031:

| | Before | After |
|---|---|---|
| Films over $1 billion | 61 of 3,346 (1.8%) | 51 of 3,352 (1.5%) |
| Films over $500 million | 4.7% | 5.0% |
| Average / middle film | $107M / $26.1M | $109M / $27.1M |
| Disasters | 26.8% | 25.4% |
| Flops | 25.3% | 26.1% |
| Average films | 19.4% | 18.3% |
| Hits | 19.9% | 20.1% |
| Blockbusters | 8.7% | 10.2% |
| From the idea to the green light | 138 days | 137 days |
| Studios closed | 4 | 7 |

- **The rule for rivals was changed once after measuring.** With mixes by chance alone, 41 films earned over $1 billion. With the rule as it is now there were 51, in the same seven worlds. Worlds differ by about ten such films by chance, so neither the rest of the fall nor the whole of the gain is proven.
- **One film in four mixes two genres** (858 of 3,352). For their size they earn about what the others do (3% more, give or take 4%).
- Blockbusters are a little more common than before. That is probably more than chance.
- The three studios more that closed can be chance.

**Pixel 7, 2026-12-27:**

| Checks | Result |
|---|---|
| Career tests | **335/335** |
| Foundation tests | **187/187** |
| Page checks, with the corrected check GD-T6-006 of T7.8 | **149/149** |

The engine tests took 24 minutes, with a warm phone (39 °C) and its battery near 30%.

**The phone's own back gesture** was tried by swiping in a build that starts normally (Android 17, gesture navigation). Each time the game got one "back" and did what it should:

| Where | What it does |
|---|---|
| Settings open | Closes the window |
| Keyboard open (back key, not a swipe) | Closes the keyboard, the page stays |
| New Career | Main menu |
| New Film | The list of productions |
| Productions | Home |
| Home | Asks before it leaves the career |
| That question | Stays in the career |
| Main menu | Ends the game |

In full screen Android often uses the first swipe to show its own bars. Then the second one goes back.

**Not settled:** with the keyboard open, swipes sent from the computer landed on the keyboard and typed letters. Whether a finger does the same is not known. The back key closes it.

## 5. Not done

- **Rivals do not plan their shoots.** They would need to choose well, and the industry would change with it.
- **The day of a shoot has no weather.** Accidents know how much haste there is, but not where the film is shot.
- **Characters have names, but no age, sex or story.** Anybody can play anybody.
