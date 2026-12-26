# T7.7 — Film shares

## Overview

Famous directors and leads can ask for a lower fee and a share of what a film earns in cinemas. The player accepts, refuses or offers something else. A studio never offers a share by itself. All shares of one film together are at most 5%. The rules and their reasons are in ADR 0032. **All other numbers are provisional.**

## 1. What was built

| Part | What it does |
|---|---|
| **Casting window** | Offers a fee. It says when somebody is famous enough to ask for a share, and how much is usual. |
| **New Terms** | When somebody asked for a share: the same share or less, the fee that goes with it, and what the share is worth today. |
| **Other terms** | "Ana would do it for $8M and 2% after costs." Accept, Refuse or New Terms… on the page of the film. A letter and the Home page say that somebody waits for an answer. |
| **Paying** | Every week after the cinemas have paid. A letter comes with the first payment of a film. |
| **Finances** | "Shares you promised" under Commitments, the shares of a film on the page of that film, a line of their own among the costs, and a part of the forecast. |
| **Rival studios** | Hire by the same rules, with the same limit. They offer a fee as well, and say yes or no when somebody asks for a share. |
| **Save format** | Schema 24. Older careers open as before. Whoever signed for a fee only keeps it. |

## 2. Decided on the way

- **A share is a part of what the studio receives,** not of all tickets. The page says so in words: "what the film earns in cinemas above its costs".
- **"Above its costs" means everything the film has cost so far,** also its advertising. Shares are not part of these costs.
- **Whoever would have signed anyway does so when the studio refuses.** Otherwise a studio would lose people it had already convinced.
- **The film is judged without its shares.** Whether it is a hit or a flop is the same with or without them.

## 3. Found and repaired

- **A career could stop for good (since T7.2).** Two loans that were late, or paid back, on the same day wrote two letters of the same kind in one event. The save refused the second letter, and the calendar could not go on. A second letter is now added to the first. A career that had stopped goes on after the update. Test EC-017.
- **A share could have been paid twice in one week.** That needs a studio that owes a share and brings the film back to cinemas. The save would have refused the second payment, and the career would have stopped. Found by reading the new code again, before anybody could play it. Test FS-005 plays exactly this.
- **Page checks that depended on luck.** Three of them needed a world in which a cinema sells out, a festival is held, or the studio is rich enough. In the usual world (seed 5) everything still has to happen, except that the warning about seats is drawn even if no cinema sells out.

## 4. Verification (2026-12-26)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| FS (film shares), new | 9/9 | 9/9 |
| All other career suites | 317/317 | 317/317 |
| Godot smoke, seeds 5, 7, 11, 3, 21 and 1 | all passed: 137, in seed 7 135 (see below) | 137/137 (seed 5) |

- **Goldens** (CR-025) are new: created `e788da290352e2c0`, one year `48bab3dd4a0c00e9`.
- **Pixel 7:** 326 career tests and the 187 foundation tests in 26 minutes, five programs at a time; the page checks in 280 seconds. The worlds are the same as on Windows.
- **Pages** were looked at on pictures at 100% and 130%, on Windows and on the phone.
- **Seed 7** makes three checks fewer than the others: its studio has no money left for a showcase, and one check makes sure that nothing is booked then.

### The industry before and after

Three large worlds with the same seeds, twelve years each. "Before" is T7.5, so the table shows cast sizes and film shares together. Films with a greenlight and releases before 2037 count.

| | Before | After |
|---|---|---|
| Films with a greenlight | 4,086 | 4,114 |
| Disasters | 29.4% | 28.9% |
| Flops | 27.6% | 27.1% |
| Average films | 17.9% | 18.7% |
| Hits | 18.2% | 19.1% |
| Blockbusters | 6.8% | 6.3% |
| Films over $1 billion (prices of 2026) | 2.3% | 2.6% |
| Average box office | $136M | $135M |
| Studios that closed | 21 | 22 |
| Days from the idea to the greenlight | 135 | 135 |

The differences are within chance. The owner wanted disasters and films over $1 billion to stay as they are, and they do. The higher number of closed studios in the shorter comparison of T7.6 was chance as well.

### What the shares did

In the same three worlds rivals gave 1,958 shares in 4,555 films. One film in three (1,514) has at least one.

| Share of one person | People |
|---|---|
| 0.5% | 2 |
| 1% | 1,126, and 12 from the first day |
| 1.5% | 607 |
| 2% | 161 |
| 2.5% | 1 |
| 3% | 37 |

- **All shares of a film together:** 1% in half of these films, 5% in 19 of them, never more.
- **59% of the shares paid something.** The others belong to films that did not earn their costs back.
- **A typical share pays about a third of what it was said to be worth, the best tenth more than four times as much.** On average a studio pays 1.4 times what it saved on fees. So a share protects a studio from a failure, and a hit costs it more.
- **Shares from the first day are rare:** 12 in 4,555 films, always 1%. A lower limit for them, such as the suggested 2%, would change nothing for rivals. It would only limit what the player can offer.

### Only people ask for a share (changed afterwards)

At first a studio could put a share into its first offer, the player and rivals alike. The owner decided against it: "production house never offers share cast have to ask". Since then:

- **The first offer is a fee.** The game refuses a share in it, whichever way the order comes.
- **New terms hold as much of the film as that person asked for, or less.** A share after costs cannot become one from the first day.
- **Rivals offer a fee as well.** Before, 10 to 40 of 100 offered a share to somebody famous.

The tables above are from before this change. The same three worlds were played again for six years. Films with a greenlight before 2031 count:

| | Studios could offer | Only people ask |
|---|---|---|
| Films with a greenlight | 1,756 | 1,677 |
| Films with a share | 32% | 21% |
| Famous directors and leads with a share | 44% | 28% |
| Disasters | 28.4% | 29.3% |
| Hits | 20.3% | 19.7% |
| Films over $1 billion (prices of 2026) | 1.7% | 2.0% |
| Studios that closed | 4 | 4 |

Shares are rarer, but one film in five still has one. Six of the 434 shares count from the first day. The number of films is 4% to 5% lower in each of the three worlds. It is close to the 1,707 films these worlds made before there were shares at all.

**Tested on Windows:** 326/326 career tests and 137/137 page checks in each of the six worlds. In seed 7 the studio of the checks did not have enough money for its sequel, so it now keeps some for it. The goldens of CR-025 are new: created `bdbf8e2e21af2efb`, one year `de32cb17254a7869`.

**Tested on the Pixel 7 (2026-12-26):** 326/326 career tests with the same goldens, 187/187 foundation tests and 137/137 page checks in seed 5. The connection to the phone broke while the last two programs (career and studio) ran, so these two ran again from the start, side by side; all their tests passed, the timing test ST-016 too.

### New tests

| Test | Checks |
|---|---|
| FS-001 | What a share is worth, the fee that goes with it, and which terms somebody names, for all sizes of films. |
| FS-002 | A first offer never holds a share. New terms never hold more than was asked for. Who may ask, the steps, and the 5% with what was signed and asked for. The save refuses more as well. |
| FS-003 | Other terms: accepted, refused, answered with new ones, forgotten, and taken back by the studio. |
| FS-004 | A film pays its shares week by week, one after its costs and one from the first day, to the last cent. |
| FS-005 | Nothing is paid twice or taken back. A studio without money owes the rest and pays it later. |
| FS-006 | Rivals over some years: no share in any first offer, only famous people, never above 5%, films judged without the shares. |
| FS-007 | A save of schema 23 opens, keeps its contracts and can use shares. |
| FS-008 | The same orders give the same world. An answer that arrives twice counts once. |
| FS-009 | The pages: offers, other terms, contracts, shares, and nothing hidden. |
| EC-017 | Two loans late, and paid back, on one day: one letter about both. |
| GD-T7-030 to GD-T7-032 | The casting window, the answers to other terms, and the finances, at 100% and 130%. |
