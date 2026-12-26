# ADR 0027 — The economy of a studio: running costs, loans, owners, and studios that close (provisional)

- **Status:** Accepted for development. Every number here is **provisional** and waits for the owner's approval.
- **Date:** 2026-12-25
- **Where:** `engine/src/application/career/studio_economy.{h,cpp}`, `studio_ai.cpp`, `long_term.cpp`, migration `021_studio_economy.sql`: the schema is now 21. Rule 33, `t7-economy-1`.
- **Decided by the owner:** the four problems to solve (below), loans for the player, and that the share of disasters (about 4 in 10) and of films over $1 billion stays as it is, because this is a game.
- **Not decided here:** whether the player's career can end (ADR 0009). The player's studio never closes, whatever it owes.

## Context

Worlds that ran for a hundred years (T7.1) showed four problems:

1. **Three studios ruled the market.** They sold 57 to 65% of all tickets in the large world, and after 2056 no other studio ever came near them. Inside one size of film they were no better than others. They ruled because only they could pay for the largest films, and they made nothing else.
2. **No studio ever closed.** Some showed twelve disasters in a row and lived on what streaming paid.
3. **Films of a middle size were missing.** Whoever could pay for a mega film made mega films: 37% of all films, against 1 to 3% for the two sizes below.
4. **The richest studios had nothing to spend money on.** One of them had $111 billion in the end, 45 years of its spending.

## Decision

### Offices and staff

- On the first of every month every studio pays its offices (what 600 tickets cost at the career's size of money, less in small countries) and its staff (1% of the film budgets of a usual year, the average of the last three).
- What cannot be paid waits as an open bill. It is paid on the first of a month as soon as there is free money. Money set aside for a film's budget is not touched.
- The player pays by the same rule. A letter tells when bills begin to wait, not every month.

### The bank

- It lends to every studio for 2, 3 or 5 years. In the first year only interest is paid, then the loan is paid back in equal monthly parts.
- **How much:** an amount for the studio's name, and 30% of what cinemas took for its films in a usual year of the last three.
- **The rate** is fixed when the loan is taken: the country's inflation plus 2 points, up to 4 more for a weak name and up to 4 more for much debt.
- A loan can be paid back early, in part or as a whole, without a fee.
- A payment that is late grows by the same interest, and the bank lends nothing more until it is paid. No debt grows beyond twice the amount borrowed.

### The owners

- The player may take profit out of the studio at any time, but not while a loan or a bill is open. Nothing in the game asks for it, and the money does not come back.
- **Rivals** pay back loans they no longer need in January. Then their owners take 60% of what is left above a reserve: two years of usual spending, enough for a film one size larger than its last ones, and enough to plan one more film a year. So a studio can grow, and a giant does not collect money for ever.

### What rivals do

- **Sizes:** a rival no longer makes every film as large as it can. A studio that can pay for a mega film makes a mega film 35 times in 100, the sizes below 30, 20 and 15 times. Films of its own series are rather large.
- **Large films at the same time:** a rival has at most three films of the two largest sizes in the works, and at most two mega films. That leaves room for others.
- **Courage:** even a careful rival puts up to 40% of its free money into one film. Before, the most careful ones spent so little on each film that they never grew.
- **Loans:** it borrows when it has no longer enough money for a film of its usual size, and a bold one also for a film one size larger after a success.
- **More films:** a studio that could pay for twelve of its usual films plans one more a year, up to six, unless all of last year's failed. One that makes one or two films a year needs money for four of them to plan one more, not for six.
- **Closing:** a studio that only makes films closes
  - after a year in which it could not pay for even the smallest film (as before),
  - after half a year with open debts and nothing in the works,
  - or when its owners give up: five of its last six films failed, four of them disasters. The chance is 15% every January. It begins nothing new, finishes what is in production and then closes.
- The bank gets what is left, then the owners. What is missing the bank loses. The films stay in the studio's name, and signed deals run to their end.
- **New studios:** three in ten begin with six times the usual money.

### In the books

New accounts: bank loans, unpaid bills, profit to the owners, interest, offices and staff. Every loan, payment and bill is a balanced entry of the group `money:<company>`, so it never counts as the cost of a film.

### What nobody sees

A rival's loans and bills are private. The press writes when a studio closes, and why.

## Consequences

- Older careers pay from the next first of a month on. Nothing is charged for the past.
- A studio without films in cinemas now loses money every month, the player's too.
- **Fewer films over $1 billion than before, once a career is older than about ten years.** The old rules made far more mega films (37% of all films), and most films over a billion come from that size. Films of a middle size take their place. The owner asked for both: middle sizes, and the same number of billion-dollar films. Both at once is not possible with these rules; the measured numbers are in the report.
- **Tried and left out:** three mega films and five large ones at a time instead of two and three. The three biggest studios then had 52 to 54% of all tickets again after ten years, and hardly more films passed a billion. Making the largest size 55 times in 100 instead of 35 made no clear difference in eight medium worlds.
- Remakes were removed in the same phase at the owner's request (ADR 0013).
