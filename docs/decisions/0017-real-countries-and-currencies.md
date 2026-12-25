# ADR 0017 — Real countries, continents and currencies; invented people and companies

- **Status:** Accepted. The owner decided on 2026-12-24 that places and currencies are real and that only actors and companies have invented names. The numbers for each country are **provisional**.
- **Date:** 2026-12-24
- **Data pack:** `t6-datapack-2`, in `engine/src/application/career/world_data_pack.cpp`.
- **Replaces:** points 1 and 2 of ADR 0003 (invented markets and currency codes).

## Decision

### Places and currencies

Codes follow the standards: ISO 3166-1 alpha-3 for countries, ISO 4217 for currencies and ISO 639-3 for languages.

| Country | Continent | Currency | Language | In worlds |
|---|---|---|---|---|
| India (IND) | Asia | Indian Rupee, INR, ₹ | Hindi | all |
| United States (USA) | North America | US Dollar, USD, $ | English | all |
| Japan (JPN) | Asia | Japanese Yen, JPY, ¥, no decimals | Japanese | all |
| Germany (DEU) | Europe | Euro, EUR, € | German | all |
| Brazil (BRA) | South America | Brazilian Real, BRL, R$ | Portuguese | all |
| Nigeria (NGA) | Africa | Nigerian Naira, NGN, ₦ | English | medium |
| Australia (AUS) | Oceania | Australian Dollar, AUD, A$ | English | medium |
| China (CHN) | Asia | Chinese Yuan, CNY, CN¥ | Mandarin | medium |
| South Korea (KOR) | Asia | South Korean Won, KRW, ₩, no decimals | Korean | medium |
| United Kingdom (GBR) | Europe | Pound Sterling, GBP, £ | English | medium |
| Mexico (MEX) | North America | Mexican Peso, MXN, MX$ | Spanish | medium |
| Egypt (EGY) | Africa | Egyptian Pound, EGP, E£ | Arabic | medium |

- The first five are in every world, and players choose their home country from them. The medium world adds the other seven. It no longer invents countries.
- **Changed by ADR 0023 (2026-12-25):** France, Italy, Spain, Russia, Indonesia, Turkey and Canada join the list, the normal world has all nineteen countries, and any of them can be home.
- Each country has one main language and one time zone. India, for example, is more than Hindi cinema; regional industries are not modelled.
- Populations are rounded and vary by up to 3% between worlds, like before. Ticket prices, visits per person, demand and inflation are game values, not statistics. (Since ADR 0023 the visits of fifteen countries are the published ones.)
- Changed with the names: India has 1,463 million people who go to the cinema less often, so about as many tickets are sold as before. Germany takes 7% tax on tickets instead of 20%. A ticket in Brazil costs R$20, and inflation there is 5%.
- The continent is not stored in a save, because it never changes. The `markets` read model adds it from the data pack.
- A sentence says "in the United States", a table says "United States".

### People and companies

- All people, studios, distributors, cinema chains, platforms, broadcasters, labels, toy makers, awards, festivals and newspapers stay invented.
- Names of people are put together from syllables that sound like their country. There are pools for ten groups of countries, and since ADR 0023 for fifteen. Russian family names have their own ending for women.
- The word lists for companies could spell a few companies that exist, such as Pinewood, Goldcrest or StarPlus. These are drawn again. The list holds only names we know of. **No trademark or name check has been done**, and one is needed before a release.

## Consequences

- **New careers only.** A career made earlier keeps its invented countries and currencies, because its accounts and contracts are written in them. It still opens and plays.
- The schema stays at 13 (ADR 0018 then added 14). The career goldens change, because the world is a different one.
- **Word of mouth is slower in India.** People who saw a film are counted against the whole population. That was 920 million and is now 1,463 million, so the same crowd makes about a third fewer people aware of the film.
- **Exchange rates** were not real when this was decided: money from abroad was converted by comparing ticket prices (T4). ADR 0018 replaced that on the same day.
- A career can start in 1970, but the currencies are those of today. The euro and the real did not exist then.

## Found while changing the world

- **Streaming:** after talks with a platform failed, the offer window still accepted a new offer, and only the engine refused it. The quote now names the date from which the platform talks again (OT-005 checks this).
- **Box Office:** the lists of your releases, cinemas and premium formats scrolled sideways, some at every size and some at 130%. Their least important columns now give way where there is no room. GD-T6-041 covers all five tabs of the page.
- **Tests that leaned on the old world:** MD-005, MD-012, MD-013, FR-009 and RR-004 expected things that happened by chance in the invented countries. They now check the rule itself. RL-007 expects less word of mouth, for the reason above. In the smoke test, the first film no longer opens in November or December, because its award entries would close too soon.
- **CR-029** checks the table above, that company names on the list never come up, and that a career with the invented countries reopens and plays for fourteen months.

## Verification (2026-12-24)

These results are from before the exchange rates of ADR 0018, which has its own.

| Suite | Windows | Pixel 7 |
|---|---|---|
| Ten career suites (CR 29, ST 17, RL 17, PF 12, AW 10, OT 15, AR 14, FR 14, RR 14, MD 17) | **159/159** | **159/159** |
| Core engine suites (T1) | **187/187** | not repeated, their code did not change |
| Godot smoke | **83/83** | **83/83** |

- **Goldens:** created `6f4917030589026e`, one year `8e4d6d70ce474f99` on both devices. The two 42-month worlds are also the same on both.
- **FR-009** failed in both full runs, because a rival's own request added a letter the test did not expect. The corrected test was run by itself afterwards and passes on both devices.
- **Timing:** a year took 7.6 s on Windows and 9.8 s on the Pixel 7 in CR-027, close to its limit of 10 s. The slowest month took 0.80 s and 0.88 s, against a budget of 5 s. A day took 19 ms on Windows and 33 ms on the Pixel 7 (95th percentile), more than the 14 ms and 21 ms of T6.6. A whole year took as long as before on Windows.

## Open items (owner decisions)

1. ~~Real exchange rates.~~ Decided and built, see ADR 0018.
2. Approval of the numbers for each country.
3. ~~Whether the normal world should also have Africa and Oceania, and whether players may choose any of the twelve countries as their home.~~ Decided: both, see ADR 0023.
