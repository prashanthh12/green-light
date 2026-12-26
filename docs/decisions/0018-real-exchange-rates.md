# ADR 0018 — Real exchange rates

- **Status:** Accepted. The owner decided on 2026-12-24 to use real exchange rates. How the rates move after the start, and what that does to the balance, is **provisional**.
- **Date:** 2026-12-24
- **Rule version:** `t6-fx-1`, in `engine/src/application/career/exchange_rates.{h,cpp}`. Migration `014_exchange_rates.sql`.
- **Replaces:** the ticket-price rule of ADR 0006 (foreign talent), ADR 0008 (settlements) and ADR 0011 (licence partners), and open item 1 of ADR 0017.

## Decision

### The rates

A career that starts in 2026 begins with the published rates of 2026-12-23. One US dollar buys:

| Currency | Per US dollar | Average ticket in the game | Ticket in US dollars |
|---|---|---|---|
| INR | 92.849785 | ₹180 | 1.94 |
| USD | 1 | $12.50 | 12.50 |
| JPY | 161.762502 | ¥1,900 | 11.75 |
| EUR | 0.936505 | €10 | 10.68 |
| BRL | 5.651995 | R$20 | 3.54 |
| NGN | 1,398.09 | ₦5,000 | 3.58 |
| AUD | 1.539333 | A$17 | 11.04 |
| CNY | 6.703034 | CN¥42 | 6.27 |
| KRW | 1,338.696385 | ₩10,000 | 7.47 |
| GBP | 0.783574 | £8.50 | 10.85 |
| MXN | 20.045327 | MX$68 | 3.39 |
| EGP | 53.93 | E£120 | 2.23 |
| RUB (ADR 0023) | 82.7624 | ₽450 | 5.44 |
| IDR (ADR 0023) | 18,425.650871 | Rp46,000 | 2.50 |
| TRY (ADR 0023) | 51.463196 | ₺220 | 4.27 |
| CAD (ADR 0023) | 1.438097 | C$13 | 9.04 |

Since ADR 0023 four countries pay in euros. They share one rate, and a ticket costs €10.00 in Germany, €7.50 in France, €7.30 in Italy and €7.00 in Spain.

- **Sources:** the euro reference rates of the European Central Bank for 2026-12-23, divided by its dollar rate (1.0678). The ECB does not publish the naira and the Egyptian pound. Those two are the central banks' rates of 2026-12-22 as news pages reported them; they were not read from the banks' own sites. The same goes for the rouble, whose rate of 2026-12-23 is the one of the Bank of Russia. The ECB stopped publishing it in 2022.
- **Other start years:** the rate is moved by the usual difference in inflation between the country and the United States. These are not historical rates.
- **During a career:** every month a rate follows the difference between the country's inflation and that of the United States. It does not move at random. A ticket therefore keeps its real price. For the euro the average inflation of its countries counts (ADR 0023).
- Past rates are stored and never change (`exchange_rate`).

### Where they apply

Every amount that crosses a border goes through the one module:

- box office receipts from abroad, with the exact fraction stored on the settlement and the rate named in the books;
- offers of streaming platforms, broadcasters, labels and toy makers (and, until T7.2, remake buyers). A buyer values a film in its own country's money, and an audience abroad counts for what its tickets are worth there;
- prints, posters and expected income of a return to cinemas abroad;
- fees, campaigns and prizes of another country's awards;
- fees of premium format partners and of crossovers.

**People from abroad** ask for the higher of two amounts: what somebody as popular as they are costs in the studio's country, and what they would earn at home.

**Rival studios** choose countries for a release by what the tickets bring in, not by how many are sold.

The international awards, showcases, editions and private screenings are priced in tickets of the studio's own country, like before. No money changes currency there.

## Consequences

- **Older careers keep their rule.** A career without stored rates goes on comparing ticket prices, because its contracts were made that way. It upgrades to schema 14 with an empty table.
- The career goldens change.
- **The balance changes.** Three normal worlds were played for three years, once with each rule, without a player:

| Studios in | Receipts from abroad, as a share of the opening cash | | What a film brought in, compared with its budget (median) | | People hired from abroad | |
|---|---|---|---|---|---|---|
| | before | now | before | now | before | now |
| India (22) | 0.25 | **0.91** | 4.75 | 5.10 | 28% | **4%** |
| United States (26) | 0.53 | **0.12** | 3.73 | 3.35 | 30% | 30% |
| Japan (6) | 0.29 | 0.14 | 1.68 | 1.59 | 21% | 29% |
| Germany (7) | 1.00 | **0.23** | 1.53 | **0.76** | 54% | 60% |
| Brazil (14) | 0.28 | 0.52 | 1.94 | 1.99 | 42% | 39% |

  - A studio in India earns more abroad and can rarely afford foreign talent.
  - **Studios in Germany are worst off.** Their home market is small, and more than half of their films no longer earn back the budget. No studio closed in the three years, but there are only seven German studios in these worlds, so the figures are rough.

### How much a film can earn

There is no fixed cap. These figures come from the same three worlds, and from the demand formula of T4 with the new rates. Gross is what cinemas take worldwide, before tax and shares.

| Film | Gross worldwide | Tickets |
|---|---|---|
| Median film of a rival studio (some were still in cinemas) | $4.2 million | |
| Biggest hit of a rival studio in three years (366 films) | $87 million | 5.9 million |
| Calculated: a very good, well known film from the United States | $172 million | 19 million |
| Calculated: a perfect film from India, known to everybody, with no rival film open | $343 million | 57 million |
| Calculated: the same from the United States | $458 million | 53 million |

- The calculated films play for 16 weeks in all five countries of the normal world. Premium formats and returns to cinemas come on top. In the medium world with twelve countries, the perfect film takes about $500 million (India) or $630 million (United States).
- **Real films earn far more.** The most successful ones took about $2.9 billion worldwide, and the most successful Indian ones about ₹17 to 21 billion. In rupees the game can reach that, in dollars it cannot. The reason is the demand formula: even a perfect film gets at most about 15% of a day's cinema visits in India or the United States, because the rest goes to unsimulated films and other outings.
- Films from before the career took up to $285 million in one country. A player can hardly beat those, because the two are generated by different rules. That should be looked at when the game is balanced.

## Found on the way

- **Awards:** the campaign field on the Awards page rounded a typed amount to its arrow step. It now takes any whole amount.
- **World page:** the table has the exchange rate instead of the country code. At large text sizes it leaves out demand and inflation, so it still fits.
- **Tests that leaned on the old rule:** AR-006 now sells its small film to a toy maker at home, because the smallest deal of an American one ($1,875) is too large for it. AR-008 allows for album sales abroad being worth more. MD-009 counted the dropped item of a rival's showcase as its own.
- **Tests:** CR-030 checks the published rates, their monthly movement, prices abroad, the pay of foreign talent and a career without rates. Seven suites check that every deal and settlement that crossed a border used the rate of its day. GD-T6-048 checks the World page.

## Verification (2026-12-24)

- **Windows:** native suites 160/160, T1 foundation suites 187/187, game test 84/84.
- **Pixel 7:** game test 84/84 in 116 seconds. The native run was stopped after 93 tests, all passed; the career and studio suites had not run.
- Both were run before ADR 0019. The build with both decisions is listed there.

## Open items (owner decisions)

1. Whether rates should also move at random, like real ones do.
2. The balance above, above all for studios in Germany.
3. Answered: the biggest films can gross billions of dollars since ADR 0019. The figures in "Consequences" were measured before that.
4. The naira, the Egyptian pound and the rouble should be read from the central banks before a release.
