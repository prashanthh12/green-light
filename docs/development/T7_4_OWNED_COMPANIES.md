# T7.4 — Companies of the player's own

## Overview

The player can found four kinds of company: a visual effects company, a music label, a cinema chain and a streaming platform. They earn on their own, cost money when they earn too little, and help the player's films. They have a menu page of their own, **Owned Businesses**. Finances only shows their figures.

The first version of this step let studios buy companies that were already there, and rivals did the same. The owner wanted something else, so it was rebuilt on the same day:

| The owner said | What the game does now |
|---|---|
| "we have to create our own not to buy kind things" | Companies are founded. Nothing can be bought. |
| "inside the finance it should only shows but it should have seperate menu" | The page Owned Businesses. Finances › Subsidiaries has figures and nothing to do. |
| "we can do our works by our companies or give to others as usual" | Every dialog lists the own company beside the others, marked "(yours)". |
| "add streaming platform only we can build rivals cant" | A streaming platform of the player's own. Rivals found nothing, and the independent companies stay. |

The rules and their reasons are in ADR 0029. **All numbers are provisional.**

## 1. What was built

| Part | What it does |
|---|---|
| **Founding** | A dialog with name, country and size. It says what the company costs, its first money, its monthly costs, a usual year, and whether that is worth it. |
| **Visual effects company** | Works for films of every studio. For the player's films it always names a price. |
| **Music label** | Sells records of its artists and the songs of films. It signs the player's music at once, and a quarter more people hear the songs. |
| **Cinema chain** | Shows films of every studio. The player's films get a quarter more screens and stay longer, but never more than half of its screens. |
| **Streaming platform** | People pay every month. Its staff ask other studios for films. It signs the player's films at once, and more members learn of them. |
| **Every month** | A company pays rent, staff and other costs, keeps a reserve, and sends the rest. When it earns too little, the studio pays the difference. |
| **Growing** | A new team, a new artist, new screens, a new country; training and advertising. |
| **Selling** | Somebody outside the film business pays 90% of its worth. The company goes on without the player. |
| **Bills nobody pays** | A letter and the Home page warn. After a year its creditors take the company. The studio loses what it spent, and owes nothing more. |
| **Finances** | Subsidiaries: what the companies sent and cost, a chart, a table of all companies, and every month of one of them. Income, Expenses, Cash Flow and Forecast count them too. |

## 2. Decided on the way

- **The first prices were far too low.** New companies were played for eight years in six worlds. Small ones brought back 50% to 300% of their cost every year, because the first estimate forgot most of their income. The prices now follow what new companies were measured to earn.
- **A platform needs money for films before it has members.** Three of six platforms ran out of money after about 600 days and never got a film. A new platform now starts with money for three years.
- **Building and selling is no business.** On a picture of the page, one more team and one training had cost $28 million and had raised the price of a company from $32 million to $101 million. A new team, an artist, training or advertising now always costs at least what it adds to the price.
- **Nobody gains by paying oneself.** Money from the player's own films does not raise the price of a company.
- **The own company gets no work by itself.** The player chooses it, or does not.

## 3. Do they pay?

Six medium worlds with the final prices. The player's studio got enough money after two years, founded nine companies in each world, kept them for seven years and made no films of its own. In three worlds they stayed as they were founded. In the other three they were enlarged, trained and advertised as often as the game allows.

| Yearly return, with the price at the end | Left as founded | Enlarged all the time |
|---|---|---|
| Visual effects company | -12% to +28% | -20% to +9% |
| Music label | +9% to +38% | +4% to +11% |
| Cinema chain | +6% to +34% | -5% to +22% |
| Streaming platform | +19% to +30% | +13% to +27% |

- **No company was lost**, and every platform found films: 86 to 120 of other studios.
- **Visual effects companies are the risk.** Five of twelve lost money: two of the six left as founded, and three of the six enlarged. A player who gives them work of the own films has it easier; that was not measured.
- **Growing for its own sake does not pay.** It is good for a player who has the films to fill the company.
- **A large part of the gain is in the price.** The young world grows, and companies with it: after seven years cinemas were sold for 120% to 174% of all that was spent on them, platforms for 193% to 312%. In an old world that does not grow they should bring less. That was not measured.
- **Speed:** the page with nine companies and all four offers takes 3 to 5 ms.

## 4. Verification (2026-12-26)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| BZ (companies of the player), new | **17/17** | run later, with T7.5 |
| All other career suites | **272/272** | run later, with T7.5 |
| T1 foundation suites | **187/187** | run later, with T7.5 |
| Godot smoke, seeds 5, 7, 11, 3, 21 and 1 | **125/125** each | run later, with T7.5 |

- **Goldens** (CR-025) are new: created `0761636e4cc870fe`, one year `35636aa41b6d65a3`. The created world has new tables and their rule.
- **Older saves:** a career of schema 21 opens and knows its last full year (BZ-014).
- **Pages** were looked at on pictures at 100% and 130%, with and without companies.
- **A year in the standard world** takes 4.1 seconds without a stop (CO-007).
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.

### New tests

| Test | Checks |
|---|---|
| BZ-001 | Every company has a price on the first day, and opening a career changes nothing. |
| BZ-002 | What a company is worth, and how real years take the place of the first guess. |
| BZ-003 | Founding all four kinds: the exact money, names, sizes, limits, and nothing to buy. |
| BZ-004 | A company without work: first its savings, then the owner pays, to the last coin. |
| BZ-005 | A chain abroad and a label for more than a year: the statements are what the books say. |
| BZ-006 | Open bills, paid later, and after a year the creditors. |
| BZ-007 | Selling on the same day and in the middle of a month. |
| BZ-008 | Teams, screens, artists, names and training; how often; and that nobody gets rich by it. |
| BZ-009 | The player's films in the own cinemas: more screens, never more than half; the price of the chain counts only other films. |
| BZ-010 | The own effects company always names a price, and others can do the work as well. |
| BZ-011 | Only the player founds companies. Independent ones of all four kinds go on working for everybody. |
| BZ-012 | The own platform: members, films of others, the player's films at once, and other platforms as before. |
| BZ-013 | Reports, forecast, tables, and who may see what. |
| BZ-014 | A career of schema 21 opens and knows its last full year. |
| BZ-015 | One jump, many small steps and a reopened career give the same. |
| BZ-016 | A label keeps the money it has promised for the music of a film. |
| BZ-017 | The own label signs at once, others can have the music as well, and songs reach a quarter more people. |
| GD-T7-014 | The page offers four kinds to found and nothing to buy. |
| GD-T7-015 | Founding in the dialog: name, size, price, and what is refused; page and profile say whose company it is. |
| GD-T7-016 | Statements after two months agree with Income, Expenses and the forecast, and Finances has nothing to do. |
| GD-T7-017 | Both pages fit at 100% and 130%, with and without companies. |
| GD-T7-018 | A new team, training, and the sale for the price that was named. |
| GD-T7-020 | For a finished film the player chooses between the own label or platform and all others. |

`--career-part=businesses` runs the page checks of this step alone.

## 5. For the owner to decide

- All numbers of ADR 0029: prices, costs, limits, and what a company does for films.
- Whether distributors, television channels, merchandise companies, studio lots, film libraries or whole studios should come later.
