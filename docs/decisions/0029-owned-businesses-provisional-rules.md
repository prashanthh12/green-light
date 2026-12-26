# ADR 0029 — Companies the player founds (provisional rules)

- **Status:** Accepted for development. All numbers are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-26
- **Where:** `engine/src/application/career/businesses.{h,cpp}`, the player's platform in `streaming_rights.{h,cpp}`, migration `022_owned_businesses.sql` (schema 22). Rule `t7-business-1` (id 34).

## Context

The Game Design Document lists cinemas, visual effects companies and streaming platforms as businesses a studio might own later. A first version let studios buy the companies that are in the world already. The owner decided otherwise on 2026-12-26:

- A studio **founds** its companies. It does not buy any.
- There are four kinds: a visual effects company, a music label, a cinema chain and a streaming platform.
- **Only the player can found companies.** Rivals cannot. The companies of the world that belong to nobody stay, and work for everybody.
- For every film the player gives the work to the own company **or to another one**, as before.
- Companies have a menu page of their own. Finances only shows what they earn.

The third point is an exception to the rule that rivals play by the same rules as the player. The owner asked for it in so many words, and confirmed it for all four kinds, cinema chains included.

## Decision

### What can be founded

| | Effects company | Music label | Cinema chain | Streaming platform |
|---|---|---|---|---|
| Size when founded | 2 to 4 teams | 2 to 8 artists | 10 screens to a tenth of the country's | 1 to 4 countries |
| Largest size | 12 teams | 20 artists | a quarter of the country's screens | every country |
| How many | 3 | 1 | 1 in each country | 1 |

- The player chooses the name, the country and the size. A new company has a name of 40 out of 100.
- Platforms can be founded once people pay to watch films at home, from 2007.

### What a company costs and is worth

A company is worth some years of its usual profit, and never less than what it costs to set up. Founding costs 125% of the worth, and the company's first money comes out of that. Whoever sells gets 90%, and whatever the company has in the bank goes with it.

| | Effects company | Music label | Cinema chain | Streaming platform |
|---|---|---|---|---|
| Worth, in years of usual profit | 6 | 6 | 8 | 6 |
| Income | contracts for films | songs of films, and records of its artists | its 45% of the tickets, and snacks (30% on top) | members, every month |
| Rent and staff, a year | 8,000 tickets a team¹ | 2,000 tickets an artist¹ | 35% of what as many seats usually bring there | 1% of what all platforms take in there |
| Other costs, of its income | 75% | 50%, and 30% of the songs for the studios | 50% | 75%, and 5% for films |
| Least worth | 40,000 tickets a team¹ | 15,000 tickets an artist¹ | two usual years of tickets | 3% of what all platforms will take in there |
| First money, in months of rent and staff | 3 | 12 | 3 | 36 |

¹ Times the size of money of the career: 15, or 1 in careers from before ADR 0019.

- A **usual year** is the average of its last full years, three at most, at today's size and in tickets, so that inflation changes nothing.
- A new company has no years yet. What it will do is a guess from its size and name:
  - *Effects:* 500,000 tickets a team for the best name, falling with the square of the name. With fewer than four teams it gets only small jobs.
  - *Label:* 40,000 tickets of songs and 14,000 of records for each artist at the best name.
  - *Cinemas:* 30% of all possible visits while the world is young.
- A young world makes fewer films than a grown one. The price counts part of that growth.
- What a company earned from films of its owner does not count. A studio cannot raise the price of its company by paying it.
- **Whatever makes a company larger or better costs at least what it adds to the price.** Nobody gets rich by building and selling.

### Every month

On the first of a month, before the studio pays its own offices:

1. The company pays its costs since the last statement.
2. It keeps its reserve (the months of the table above) and sends the rest to the studio.
3. When money is missing, the studio pays as much as it has free.
4. What is still missing stays open. After 360 days of open bills its creditors take the company. The studio loses what it spent, and owes nothing more.

A company nobody in the film business owns books no costs, as before.

### Making it larger

| | Once every | What it does |
|---|---|---|
| A new team, a new artist | 180 days | one more |
| New screens | 180 days | a quarter more, at least ten |
| A new country for the platform | 180 days | the most valuable one that is left |
| Training for an effects company | 365 days | better work, fewer delays, a better name |
| A campaign for the label or the platform | 365 days | 6 points of 100 for its name |

### What it does for the player's films

- **Effects company:** it always names a price. There is no bargaining with oneself.
- **Music label:** it signs at once, at the player's price, as far as it has the money. A quarter more people hear the songs.
- **Cinema chain:** 25% more screens than others would give, for longer. **No film ever gets more than half of a chain's screens**, whoever owns it.
- **Streaming platform:** it signs at once, at the player's price, as far as it has the money. A quarter more members learn of the film.

Nothing goes to the own company by itself. In every dialog it stands beside the others, marked "(yours)". The film pays it the same way as any other company.

### The streaming platform

- **Members** follow its films: how many of them people know, and how much they want to see them. Films only it has count in full, shared films and those of earlier years half.
- It starts with 3% of all members in its countries and can reach 20%. Every quarter it moves a third of the way to where its films take it. The other platforms share what is left.
- **Films of others:** its people ask for up to four a month. They spend 5% of its income, and in the beginning at least half a percent of what all platforms take in there, out of its first money. Never more than half of what it has.
- They never ask for the player's own films. Those the player offers, or licenses to others.
- After it is sold it is a platform like all others.

## Alternatives

- **Buying companies of the world.** Built first and taken out again: the owner wants to found, not to buy.
- **Rivals that found companies.** Built first and taken out again by the owner's decision.
- **The own company gets all work by itself.** The player would lose a choice, and good offers of others.
- **Free work for the player's films.** The films would look cheaper than they are, and the company poorer.
- **A fixed price for each kind.** Good and bad companies would cost the same, and one of them would always be the right choice.
- **Costs for every company in the world.** Nobody would ever see them, and the books of a hundred years would grow a lot.

## Consequences

- Money that a studio has too much of has somewhere to go. Only the player has this way to spend it.
- The price of a chain follows the films a country can see. Cinemas founded early are cheap, and grow with the industry.
- The owner has to approve every number above.
- Not decided: distributors, television channels, merchandise companies, studio lots, film libraries, whole studios, and shares of a company.
