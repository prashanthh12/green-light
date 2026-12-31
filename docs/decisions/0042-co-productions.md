# ADR 0042 — Co-productions: two studios pay for a film and earn from it

- **Status:** Accepted for development. That studios can make films together is confirmed (GDD). Every number, the terms that are possible and how rivals decide are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-31
- **Where:** `engine/src/application/career/coproductions.{h,cpp}` (rule 43, `t7-partners-1`), `database/migrations/031_co_productions.sql`, `game/scripts/career/partnerships_page.gd`, `partner_dialog.gd`, `partner_section.gd`. Saves become schema 31.

## 1. What a co-production is

1. One studio begins the film and leads it. One other studio is its partner.
2. The partner pays a part of the costs and gets a part of the income. Both parts are agreed one by one: paying a third does not mean getting a third.
3. The film stays with the studio that leads it. It chooses the people, the budget, the day and what happens to the rights. The partner decides nothing. This is what "ownership stays with the producer" asks for.
4. A film has one partner at most.
5. The player and rivals use the same commands with the same limits.

## 2. What can be agreed (provisional)

| Term | Limit |
|---|---|
| Part of the costs | 10% to 50%, in steps of 5% |
| Part of the income | 5% to 50%, in steps of 5%, and at most 10 points away from the part of the costs |
| The most a partner ever pays | 2.5 times the budget of the shoot at signing, times its part |
| When | After the script is written, before the green light |
| Offers | Up to three from each side. The third is final, and so is one that repeats the same terms. An offer stands 14 days |
| After a no | The same studio can be asked about the same film again after 30 days |
| Until the green light | 12 months, then the deal ends without costs |
| Length | 10 years from the opening |

## 3. The money

1. A partner needs its part of what the film should cost in all (1.6 times the budget of the shoot) as free money when it signs. That amount is set aside.
2. At the green light and then every month the books of the film are read. The partner's part of all costs, those already agreed included, is compared with what it has paid. The difference is paid.
3. Income is what the film brought its studio: cinemas, streaming, television, music and merchandise, after the shares of its director and leads. Every month the partner gets its part of what has come in since. Prizes and fees for lent characters stay with the studio that leads.
4. Costs are what the film cost, not what the studio costs: offices and staff are not shared.
5. Nobody pays with money it does not have. What is missing is owed and paid later.
6. If less was needed than the partner has paid, it gets the rest back.
7. Both studios keep their books in their own money. Payments use the rate of the day.
8. If the film is given up, the partner loses its part of what was spent and gets back the rest.
9. If the partner closes, the whole film belongs to the lead again. If the lead closes, the deal ends.

## 4. What else changes

1. In the partner's country people care a little more for the film: one tenth of the way from a foreign film to one of their own.
2. What the film does to the reputation of its studio, it does to its partner by half.
3. The news tells of a partnership once the film is public. The terms are nobody else's business.

## 5. Rivals (provisional)

1. A rival thinks of a partner once for each film of middle size or larger: in a quarter of the cases, in half of them when the film would take more than 45% of its free money.
2. It asks the studio with the best reputation that can pay, and a little rather one from another country. In a quarter of the cases it asks the player, but at most every 180 days.
3. A rival takes part in at most two films of others at a time and puts at most 35% of its free money into one.
4. It judges a film by what a studio at the table can know: its budget, its script and its people. It wants to earn 20% more than it pays. It does not know the hidden quality.
5. How much it likes the other studio differs a little from one talk to the next.
6. A rival that has asked the player waits with its green light until the answer.

## Why not

- **No partner with a say in the film.** Two studios deciding about one film would need votes and disputes. The player would wait for others in their own film.
- **No more than one partner.** Three books that have to agree bring little to the game.
- **No shared ownership of rights.** Sequels, characters and rights stay with one studio, so that everything built on them keeps working.
- **No fixed sum.** A partner that pays a sum once is an investor. A part of the costs also shares the risk of an expensive film.
- **No yearly settlement.** Monthly payments follow the other books of the game.

## Open for the owner

- All numbers in parts 2, 3, 4 and 5.
- Whether a partner should be able to have a say, a share of the rights or its own country for the release.
- Whether a studio may have more than one partner.
