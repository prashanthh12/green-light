# ADR 0019 — A realistic economy

- **Status:** Accepted. The owner decided on 2026-12-24 that the biggest hits can gross billions of dollars ("Yes, change the rules") and that rules and budgets are realistic ("make it realistic game rules and budgeting"). Every number below is **provisional**.
- **Date:** 2026-12-24
- **Rule versions:** `t6-economy-1` (amounts, `studio_rules.h`) and `t6-demand-2` (audience, rule 26, `release_rules.h`). Migration `015_economy.sql`.
- **Replaces:** the amounts of ADR 0003 (starting capital) and ADR 0006 (budgets, pay, marketing), and the way ADR 0008 §4 shares out an audience. Answers open item 3 of ADR 0018.

## Context

Budgets ended at about $11 million, no star asked for more than about $800,000, and the biggest hit in three years took $87 million. Real films of the largest kind cost $300 million and take $1 to 3 billion.

## Decision

### The size of money

Prices in the rules are counted in cinema tickets. A new career multiplies them by **15** (`economy.money_scale`). That keeps the proportions the game was tuned with, and makes them real:

| Budget | Tickets | United States | India |
|---|---|---|---|
| Micro | 300,000 | $3.75 million | ₹5.4 crore |
| Low | 900,000 | $11.3 million | ₹16 crore |
| Mid | 2.25 million | $28 million | ₹40.5 crore |
| High | 6 million | $75 million | ₹108 crore |
| Tentpole | 13.5 million | $169 million | ₹243 crore |
| **Mega** (new) | 24 million | $300 million | ₹432 crore |

| Starting capital | Tickets | United States | India |
|---|---|---|---|
| Indie | 2.25 million | $28 million | ₹40.5 crore |
| Established | 9 million | $113 million | ₹162 crore |
| Major | 37.5 million | $469 million | ₹675 crore |
| Custom | 300,000 to 750 million | | |

- **What grows with it:** auditions, trailers, the reach of an advertising budget, premium masters and licences, showcases, prints for returns to cinemas, restorations and dubs, award campaigns, and the income and spending of streaming platforms, networks, labels and goods companies.
- **What stays:** entry fees, prize money and private screenings. They were already close to real ones.
- **Companies:** cash also grows by 15, less in small countries (by the square root of the tickets sold there in a year, full size from 800 million). In countries that sell 300 million tickets a year the oldest studio is a giant with 120 million tickets' worth, about $1.5 billion or ₹2,160 crore. Only such studios can pay for mega films from the start.

### What people ask

Pay rises with the cube of fame, so a star costs many times as much as a newcomer:

| Fame at home | Lead, United States | Lead, India |
|---|---|---|
| 20 | $0.5 million | ₹0.7 crore |
| 50 | $3.7 million | ₹5.3 crore |
| 80 | $14 million | ₹21 crore |
| 100 | $28 million | ₹40 crore |

- These are for an average record; a good or poor one changes the lead's pay by up to 15%. Directors ask up to $18 million, writers up to $5 million, supporting parts a fifth of a lead.
- Somebody from abroad asks for at least what their fame at home earns there.
- **Added by ADR 0023 (2026-12-25):** in countries that sell fewer than 600 million tickets a year pay is lower, by the square root.

### The audience

A film's pull is still what T4 made it: how many know it, how much they want to see it, how fresh it is and which language it speaks. New is what follows from it:

- **Share of a day:** `pull / (pull + other films + everything else)`. Everything else pulls 20 times less than before, because the films of this world are now a real part of what people see. They sold 8 to 39% of all tickets in the test worlds.
- **Size:** small films reach fewer people. Micro 35%, low 55%, mid 75%, high 100%, tentpole 130%, mega 160%.
- **Events:** mega films, and tentpoles a little, pull in people who would have stayed at home. This grows with the square of the pull, so only a film that people know and like becomes an event. Half of it is felt by the other films.
- **An audience runs out:** at most 40% of a country, and at most a fifth of the tickets sold there in a year, goes to the same film. The closer it comes, the less is left. The biggest real hits sold about 100 million tickets in the United States; the game's loved mega film sells 104 million.
- **Size abroad:** a film counts abroad as the class its budget comes near to there. An Indian mega film costs $47 million, which is a mid film next to American ones.
- **Small countries:** at home, in a country that sells fewer than 300 million tickets a year, a film counts as one class larger, up to high. The films next to it are smaller there too.
- **Language:** mega films open dubbed (75% of the audience instead of 45%). People in some countries hardly watch films in other languages: the United States 35% of a usual country, the United Kingdom 40%, India and China 60%, South Korea, Nigeria and Egypt 70%, Japan 80%. Everywhere people are used to films in English. Films in any other language win half of that audience.
- **Changed by ADR 0023 (2026-12-25):** Japan 45%, South Korea and Nigeria 50%, Egypt 35%, and films in Mandarin, Russian, Indonesian and Turkish travel less far than others.
- **Distributors** ask for four times the share they asked for before, because every film has a larger one now. Otherwise they would never refuse anything.
- **Returns to cinemas** keep the size of the film and its audience abroad, so a return stays smaller than the first run. A dub still helps, but it does not make a country curious about foreign films.
- **India:** the films outside this world pull two and a half times as much as elsewhere, because India makes far more films, in more than twenty languages.

### Rival studios

- They spend 30% of the budget on advertising at home (before: 10%), at most a quarter of it on the director or a lead, and at most 8% on anybody else.
- Outside the largest countries they make no film that costs more than 2.5% of a year's tickets at home. German and Japanese studios make low budgets, Brazilian ones up to mid.

### Existing careers

They have no row in `economy` and keep everything: amounts, pay, audience rule (`t4-demand-1`) and five budget classes. A mega film is refused there.

### On screen

Budgets show their price ("Mid (₹40.5 crore)") instead of a number of tickets. Tables write large amounts short: $312M, $1.24bn, ₹432 crore, ₹45.2 lakh.

## Measured

These are the numbers of `t6-economy-1` alone. ADR 0020 widened the ratings later the same day, which makes good films earn more and bad ones less. Its table replaces this one for new careers.

Three normal worlds, 36 months, no player, 350 films, of which 303 had finished. Gross is what cinemas take worldwide, in US dollars at the rates of ADR 0018:

| Budget | Films | Median gross | Best gross | Lost money in cinemas |
|---|---|---|---|---|
| Micro | 45 | $7 million | $112 million | 44% |
| Low | 113 | $15 million | $198 million | 67% |
| Mid | 83 | $33 million | $348 million | 54% |
| High | 44 | $193 million | $642 million | 43% |
| Tentpole | 10 | $300 million | $712 million | 40% |
| Mega | 8 | $598 million | $1.33 billion | 12% |
| All | 303 | $24 million | $1.33 billion | |

- **American mega films** took $0.94 to 1.33 billion, **Indian ones** ₹956 to 1,813 crore at home and ₹1,060 to 2,560 crore worldwide. The most successful real Indian film took about ₹2,070 crore.
- **Studios:** none of 75 closed. Television, streaming and other rights come on top of the cinema. Median cash after three years, compared with the start: India 1.61, United States 1.20, Brazil 0.94, Japan 0.93, Germany 0.92.
- **What films brought in compared with their budget** (median): India 1.57, United States 2.15, Japan 1.33, Germany 1.21, Brazil 1.06.
- **A player's loved mega film** (test RL-019: an American studio, known to 90%, quality 95 of 100): **$1.87 billion**.
- **Calculated** from the formula, for 16 weeks in the five countries of the normal world, with ordinary rivals:

  | Mega film from | Perfect in everything | Very good | Good | Weak |
  |---|---|---|---|---|
  | United States | $2.35 billion | $1.64 billion | $1.15 billion | $0.58 billion |
  | India | $0.84 billion | $0.43 billion | $0.26 billion | $0.11 billion |

  With twelve countries, the perfect American film takes about $3.6 billion and the Indian one $1.3 billion.
- **The large world** with twelve countries was played once, for 36 months: median $16 million, best $1.36 billion (371 films).
  - No studio closed. Studios in India and the United States kept 0.94 and 1.12 of their cash.
  - **Studios in small countries have a hard time there.** The big films of the United States and China take much of their audience. German films earned back 0.3 to 0.4 of their costs in cinemas, and German studios kept 0.45 of their cash, Japanese ones 0.48, Brazilian ones 0.73.
- **Leads of sequels** in the three normal worlds: of 50, 16 came back, 13 were recast because the film is a reboot, 12 were booked on another film, 8 asked for more than the studio pays (37.5% of the budget) and one was free. In the two test worlds of FR-013 and FR-014 (42 months), 7 of 29 came back and 12 were booked.

## Verification

**Windows (2026-12-24):**

- All ten native suites: 163/163. T1 foundation suites: 187/187. Game test (smoke): 85/85 in 87 seconds.
- **New tests:** RL-019 (a loved mega film grosses more than $1 billion), RL-020 (older careers keep their amounts and audience rule), RL-021 (size of a film in each country, small countries, distributors) and GD-T6-049 (budgets are shown as prices, large amounts are short).
- **Goldens:** created `d035b1cfbbf2f1dd`, one year `c9e28c5b475e9b34`.
- **Speed:** a year takes 7.8 seconds in CR-027, as in T6.6.

**Tests that leaned on the old amounts** and were changed:

- FR-013 and FR-014 still ask for two returning leads, but count them when they sign. Only one sequel with its old lead was finished in each of these worlds within 42 months.
- RL-005 uses small distributors abroad, because large ones now refuse its film. AR-003 asks a label that has not approached the studio itself. FR-007 waits until the star is free.
- MD-016 and MD-017 check that every signing worth a story has one, instead of at least one.
- GD-T6-026 follows one television deal. The film can now be sold to networks in two countries, and the test had compared one deal with the other.
- Upgrade tests build their old saves without the mega class and the `economy` table.

**Pixel 7 (2026-12-24):** the same build passed all ten native suites, 163/163, with the same goldens, and the game test 85/85 in 116 seconds. A year with rival studios takes about 10 seconds.

## Open items (owner decisions)

1. All numbers above, especially the share of films that lose money and how rich a player gets. *(2026-12-25: the owner keeps the share of disasters and the number of films over a billion dollars as they are. How rich studios get is still open.)*
2. ~~Whether studios in small countries need more help, above all in the world with twelve countries.~~ Answered by ADR 0023: people there ask for less, and their own films are liked better at home.
3. ~~Exhibitor and distributor shares are still the test-only policy of ADR 0008.~~ Approved by the owner on 2026-12-28 with the same shares (ADR 0040). Real studios keep about half of the gross; the game's producers keep about the same.
4. Whether mega films should cost more than ₹432 crore in India. The most expensive real project there costs far more.
