# T7.3 — The Finances section

## Overview

The owner asked for a Finance section with nine parts, detailed income and expenses, charts, and the performance of every film. All of it is on the **Finances** page now. The bank and the owners (T7.2) are its tenth part.

All figures come from the studio's books. Nothing new is stored, so older careers show their whole past at once. The rules are in ADR 0028; only the forecast has provisional numbers.

## 1. What was built

| Section | What it shows |
|---|---|
| **Overview** | Income, expenses, profit and bank balance, compared with the time before. Charts of income against expenses and of the balance, the five largest sources and costs, and the figures of every month. |
| **Income** | Every source with its share: cinemas at home, abroad and for films that came back, streaming, television, music, merchandise, prizes, characters lent out. Also by film and by country. |
| **Expenses** | Every department with its share: cast and crew by job, production by stage, effects, marketing, scripts and auditions, awards, premium formats, new editions, rights, offices and staff, interest. Also by film. |
| **Movie Finances** | The best and weakest films, and a table of all films with tickets, income, costs, profit, return and result. A click opens one film. |
| **One film** | What tickets were sold for and what reached the studio, all income and costs line by line, viewers, critics, countries, and a chart that shows the day it earned its costs back. |
| **Cash Flow** | Money really received and paid, with loans and the owners' money, and the balance after every month. |
| **Commitments** | All payments to come, with day, person or company, film and amount; what is set aside; what others will pay; a chart of twelve months. |
| **Subsidiaries** | Only figures: what the companies the player founded sent and cost, company by company and month by month (T7.4). They are founded and run on the page Owned Businesses. |
| **Transactions** | Every payment since the first day with the balance after it. It can be searched, and filtered by time, by part, and by received or paid. The double-entry accounts are behind a button. |
| **Forecast** | Twelve months in two lines: only what is agreed, and if films do as well as usual. It warns when the money may run out, and says what it does not count. |
| **Bank** | Offices and staff, loans and profit for the owners, as built in T7.2. Letters and Home lead straight to it. |

**Charts the owner asked for on 2026-12-26**

| Chart | Purpose | Where |
|---|---|---|
| Dual bars | Income against expenses, month by month | Overview |
| Donut | Share of every source of income | Income |
| Horizontal bars | Spending of every department | Expenses |
| Line | Bank balance over time | Overview, Cash Flow |
| Waterfall | From what tickets were sold for to what the studio keeps | Movie Finances, one film |
| Budget comparison | Planned and actual costs | Movie Finances, one film |
| Heatmap | The best and worst months, twelve years at a time | Overview |
| Forecast | Payments and expected income to come | Forecast |

- **Time:** this month, this year, last year, the last twelve months, or everything since the beginning.
- **Charts:** point at a month to read its figures, or move with the arrow keys. A click on a part of the income or the costs shows that part in the chart.
- **Colours:** money that comes is ice blue and money that goes is lavender on every page; coral only marks a loss, amber only costs over the plan. Names and amounts stand beside every colour. The two colours were checked for colour-blind readers.

## 2. Decided on the way

- **Costs count when they are paid.** A studio that makes a film shows a loss until the film opens. The page of the film shows whether it pays.
- **Loans are not income.** They appear in Cash Flow, not in the profit.
- **The forecast does not know more than the player.** It uses the results of the studio's own films, never a film's hidden quality.
- **"Film" stays the word on the pages.** Only the section has the name the owner gave it, Movie Finances.

## 3. Speed

| | Time |
|---|---:|
| Reading 130,000 bookings (a busy studio's hundred years), once after a career is opened | 0.3 s |
| Two reports from them | 4 ms |
| Forecast | 3 ms |
| Searching all payments | 29 ms |

## 4. Verification (2026-12-26)

The results at the end of this step. The numbers after T7.4 are in `T7_4_OWNED_COMPANIES.md`.

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| FN (finance), new | **10/10** | run later, with T7.5 |
| All other career suites | **261/261** | run later, with T7.5 |
| T1 foundation suites | **187/187** | run later, with T7.5 |
| Godot smoke, seeds 5, 7, 11, 3, 21 and 1 | **118/118** each | run later, with T7.5 |

- **Goldens** were unchanged, because nothing is written: created `e6a886a1e7aa74c1`, one year `38f53a328b102488`.
- **Every studio was checked, not only the player's.** In two worlds of 26 studios the reports were compared with the books account by account, twice in two years: 15,556 bookings, no difference.
- **Pages** were looked at on pictures at 100% and 130%, with a new studio, a film in production, a finished film, and several films in the past.
- **Pixel 7:** not run at this step. All suites and page checks passed there on 2026-12-26 with the code of T7.5, and the worlds are the same as on Windows. See `T7_5_SAFE_SAVES.md`.

### New tests

| Test | Checks |
|---|---|
| FN-001 | Every account has a line of its own, and reading reports changes nothing. |
| FN-002, FN-003 | Two years of every studio in two worlds: income, costs, cash, films, countries, commitments and forecast add up to the books. |
| FN-004 | Reading bit by bit gives the same as reading at once, and nothing of another studio stays. |
| FN-005 | All five periods, and what each is compared with. |
| FN-006 | The bank takes to the last coin what the plan of a loan says, for three years. |
| FN-007 | One film from its green light to the last ticket: the costs announced are the costs paid, and the forecast is of the right size. |
| FN-008 | Tables: pages, order, search, choice and refusals. |
| FN-009 | Only the open career and only the player's studio. |
| FN-010 | A hundred years of bookings open quickly. |
| GD-T7-008 | Finances adds up in every period, and a click shows a part in the chart. |
| GD-T7-009 | Every film's own finances and payments; together they are the studio's. |
| GD-T7-010 | Transactions, commitments and forecast. |
| GD-T7-011 | Every section fits at 100% and 130% with no figure cut. |
| GD-T7-019 | The charts show the figures of the reports: shares, waterfall, heatmap, planned and paid, and the next twelve months. |
| GD-T7-012 | A film with a signed effects contract: every payment to come is listed. |
| GD-T7-013 | A finished film counts in the forecast from its day in cinemas. |

`--career-keep` leaves the careers of a smoke run on the disk, and `--career-part=finances` then looks at the first of them.

## 5. Open items

- Approval of the forecast's numbers (ADR 0028).
