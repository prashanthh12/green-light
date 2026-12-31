# T7.19 — Co-productions

## Overview

The GDD confirms that studios can make films together. It was the last confirmed part of the concept that was missing. Now one studio can pay a part of another studio's film and get a part of its income.

It helps in three ways: a film too large for one studio becomes possible, a failure costs less, and a partner abroad brings an audience of its own.

The rules are in ADR 0042. All numbers are provisional.

## 1. What was built

**The page "Partnerships"**, in the menu after Productions:

| Part | What it shows |
|---|---|
| Waiting for your answer | Offers of other studios: for a part of the player's film, or a part of theirs. Genre, story, director, lead and what the readers think of the script; both parts as bars; what it would cost, the most it can cost, and when the money is back. Accept, name other terms, or decline |
| Waiting for their answer | The player's offers. They can be withdrawn |
| Films you make together | What was paid, what was received, what is still set aside or owed, and where the film stands |
| Look for a partner | The player's films in development |
| Over | Deals that ended, with what they came to and why they ended |

**The window "Find a Partner"** lists all studios with country, standing and number of films, by country or by name. Beside the list stand two rows of buttons for both parts, and below them what the film should cost, what the partner pays, the most it pays and when it has its money back. One sentence says how the other studio may feel about it.

**Elsewhere:**

| Where | What |
|---|---|
| Productions | A section "Partner" on the page of a film: find one, see the answer, or who it is and on what terms |
| Film profile | "Produced by … and …", and a way to the partner |
| Home, Inbox, Calendar | Offers that wait, letters with a button, and the days of answers |
| Finances | Two new sources of income and two new kinds of costs, the money that is set aside, and a forecast without the partner's part |
| News | Who makes a film together, once the film is public |
| Help | A page about partnerships |

**Rivals** look for partners, answer, bargain and share by the same rules, with each other and with the player.

## 2. How it works

- `coproductions.cpp` has the talks, the deal, the monthly payments and the decisions of rivals. Three commands: `offer_partnership`, `accept_partnership`, `decline_partnership`.
- The payments are worked out from the books of the film, not from its budget. An entry counts once: the deal remembers up to which entry it has read.
- The studio that leads books what it gets for costs as income (4870) and what it gives away as a cost (5160). The partner books what it pays as a cost (5170) and what it gets as income (4880).
- Talks between two rivals are settled at once. Talks with the player take one to three days for an answer.

## 3. Found on the way

- **A rival could still book somebody who had signed for the player's film.** T7.14 promised that nobody else can book people who wait for a film without a green light. A rival whose own film had to wait could book them for the time right behind it. When the player's film then began later, it had to wait for that film: 219 days in the test. Rivals now leave such people alone. ST-020 found it, because the world became a little different.
- **Three older tests held only in one exact world:** PF-007 (whether a certain film had enough visitors for premium formats), LT-012 (a year's sums were counted after the archive had condensed its first films) and FN-002 (a film that has its costs back, now that a partner can pay before anything is earned). They now check the rule itself.

## 4. Tests

| Test | Checks |
|---|---|
| CP-001 | What can be agreed, with whom and for which film |
| CP-002 | Rivals take good terms, bargain about others or say no |
| CP-003 | At the green light the partner pays its part; a film too large for one studio can begin |
| CP-004 | Ten years of months: costs and income are shared as the books say |
| CP-005 | A rival offers the player a part of its film |
| CP-006 | Waiting films, offers that lapse, final offers, the end after a year |
| CP-007 | A film that is given up |
| CP-008 | Nobody pays with money it does not have |
| CP-009 | One of the two studios closes |
| CP-010 | Rivals for thirty months: the books of every deal |
| CP-011 | Daily steps, one jump and reopening give the same world |
| CP-012 | Careers from before go on and can look for partners |
| CP-013 | The finance pages |
| CP-014 | The partner's country cares more for the film |
| GD-T7-081 | The page before the first partner; no search before there is a script |
| GD-T7-082 | The window: studios, terms, figures, both parts stay close |
| GD-T7-083 | Answers, other terms, signing; the green light waits |
| GD-T7-084 | The monthly money on all pages; both studios in the profile |
| GD-T7-085 | A rival's offer from the letter to the signature |

All pages and windows were checked at 100% and 130%.

**Results on Windows (2026-12-31)**

| Tests | Passed |
|---|---|
| Engine | 401 of 401 |
| Foundation | 187 of 187 |
| Page checks, six worlds (seeds 1, 3, 5, 7, 11, 21) | 189 of 189 in each |
| Page checks with pictures, seed 5 | 190 of 190; the pictures of the new page and its windows were looked at |

**The film industry before and after.** Rivals make films together now, so seven worlds (seeds 1, 3, 5, 7, 11, 21, 2036) were played for six years with the version before and with this one. Films that opened in the first five years:

| | Before | After |
|---|---|---|
| Films | 3,643 | 3,823 |
| Disasters | 29.1% | 30.7% |
| Films over $1 billion (prices of 2026) | 1.87% (68) | 1.65% (63) |
| Average total collection | $111 million | $107 million |
| Studios closed in six years, all worlds together | 36 | 48 |
| Films given up in development, all worlds together | 489 | 300 |

- World by world the share of disasters changed by 1.4 points on average, with a standard error of 1.2: from 2.9 fewer to 6.5 more. Seven worlds cannot tell this from chance, and they cannot rule out a small rise either. Nothing was tuned.
- The same holds for closed studios: more in four worlds, fewer in three.
- 361 of the films were shared by two studios; 12.5% of these were disasters. Rivals share only films of middle size or larger, which fail less often anyway.

## 5. Open

- All numbers (ADR 0042) and the look of the page await the owner's approval.
- A partner has no say in the film and no share of its rights. Whether it should is the owner's decision.
- The Pixel 7 has not run this version yet.
