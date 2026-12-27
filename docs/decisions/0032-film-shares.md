# ADR 0032 — Film shares for directors and leads (provisional)

- **Status:** Accepted for development. Every number is **provisional** and waits for the owner's approval. Two rules are decided by the owner (2026-12-26): **all shares of one film together are at most 5%**, and **a studio never offers a share by itself**.
- **Changed by ADR 0035 (2026-12-27, decided by the owner):** shares are only asked for in films of a franchise that go on from another, and only by people with a fame of 70 or more. Point 1 and the first line of the table (fame of 60 to 69) are out of date.
- **Date:** 2026-12-26
- **Where:** `engine/src/application/career/film_shares.{h,cpp}`, `studio_operations.cpp`, `studio_ai.cpp`, `release_operations.cpp`, `finance_reports.cpp`, migration `024_film_shares.sql`, `game/scripts/career/offer_terms.gd`, `productions_page.gd`, `finances_page.gd`.
- **Asked for by the owner:** "directors and lead can ask some box office share", "upto 5 % not 10%", "production house never offers share cast have to ask".

## Context

Everybody worked for a fixed fee. A star cost the same whether the film failed or broke records, and nobody ever talked about an offer: it was yes or no.

## Decision

1. **Who:** directors and lead actors with a fame of 60 of 100 or more, at the studio's home or in their own country. Everybody else works for a fee.
2. **Of what:** the studio's part of the ticket money. That is what is left after taxes, cinemas and distributors. Income from streaming, TV, music and merchandise does not count.
3. **Two kinds of share:**
   - **After costs:** a part of what the film earns above everything it cost. A film that does not earn its costs back pays the fee and nothing more.
   - **From the first day:** a part of everything the film earns. Only for a fame of 85 or more, which very few people reach.
4. **The limit is 5% of a film for everybody together.** What somebody has asked for counts from that moment. When the limit is used up, the next person cannot ask for a share. Shares go in steps of half a percent. The save file itself refuses more than 5%.
5. **A share lowers the fee,** down to 60% of what somebody asks. How much depends on what films of that size usually earn:

| Fame | Usual share after costs | From the first day |
|---|---|---|
| 60 to 69 | 1% | - |
| 70 to 79 | 1.5% | - |
| 80 to 84 | 2% | - |
| 85 to 89 | 2% | 1% |
| 90 and more | 3% | 1% |

   People count on what they can hope for. Above its costs, a film of a micro or low budget usually earns another 30% of them, a larger film 55%. Everything a film earns is 90% of its costs for micro and low budgets and 140% for larger films. These are averages of ten measured worlds, with films that lose money counted as nothing. Everything a film costs is taken as 160% of its production budget.
6. **Only the director or lead brings up a share.** The first offer of a studio is a fee. Whoever was asked can answer with other terms. Whoever thinks an offer is too low often says what would be enough (75 of 100; nobody does when the offer is worth less than half of what they ask). Some who would sign anyway rather have less money and a share: 10 of 100, and up to 50 of 100 of the most ambitious.
   - The studio has ten days to accept, refuse or offer new terms.
   - New terms can hold as much of the film as that person asked for, or less, but never more. A share after costs cannot become one from the first day.
   - Whoever would have signed anyway takes the first offer when the studio refuses.
   - New terms get an answer in one to three days. After the third offer it is yes or no.
7. **Rivals follow the same rules.** They offer a fee, and when somebody asks for a share, they say yes or no at once.
8. **Paying:** every week after cinemas have paid. Nothing is paid twice and nothing is taken back. Money set aside for the film counts as a cost while its first run lasts. A studio without money owes the rest and pays it as soon as there is some.
9. **Films that come back to cinemas** go on paying. The advertising and prints of the return count as costs first.
10. **Whether a film is a hit or a flop does not depend on shares.** They are paid out of its income and are not part of its costs there. The finances do show them as a cost, so the profit of a film is what the studio really keeps.

## An example

A star asks for $20M for a film with a budget of $100M. Everything will cost about $160M, and 55% of that above the costs can be hoped for: $88M. 2% of it is worth $1.8M to the star today, so the fee falls to $18.2M.

| The film brings the studio | Fee only | Fee and 2% after costs |
|---|---|---|
| Less than its costs | $20M | $18.2M |
| $88M above its costs | $20M | $20M |
| $300M above its costs | $20M | $24.2M |

The first plan showed a larger step ($12M and 5% for one person). With 5% for everybody together the shares are smaller, and so is what they save.

## Why not

- **No share in the first offer of a studio.** The first version allowed it, for the player and for rivals. The owner decided against it: a share is something people ask for.
- **Not a part of the whole box office.** Cinemas, distributors and taxes take more than half of it. A few percent of all tickets could be more than the studio keeps.
- **No limit of its own for shares from the first day.** It was suggested (2%), but the owner has not decided. Until then the 5% hold for both kinds.
- **No share for writers, crew and supporting actors.** The owner asked for directors and leads.

## What stays the same

- Fees, dates and instalments of everybody who works for a fee only.
- Contracts and offers of careers begun before: they have no share.
- The share of films that lose a lot of money and of films over $1 billion is the owner's decision. It was measured before and after (report T7.7).
