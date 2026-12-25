# ADR 0023 — Nineteen countries with their real cinema screens

- **Status:** Accepted. The owner decided on 2026-12-25 that every country of the game has its real number of cinema screens, that a normal world has more than five countries, and that France, Italy, Spain, Russia, Indonesia, Turkey and Canada join the first twelve. The owner also confirmed that no single film gets all the screens. The rules that make this work (pay by country, taste for foreign films, how far a language travels, tax on tickets) are **provisional**.
- **Date:** 2026-12-25
- **Rule version:** `t6-countries-1` (id 30). Data pack `t6-datapack-3`, in `engine/src/application/career/world_data_pack.cpp`. No migration: the schema stays at 17.
- **Answers:** open item 3 of ADR 0017 (which countries a normal world has and where a player may live) and open item 2 of ADR 0019 (studios in small countries).

## Context

Until now a country had one screen for every 100,000 visits a year. That gave the United States about 7,500 screens and China about 7,700, and the normal world had only five countries. The owner named the real scale: about 220,000 screens in the world, about 93,000 of them in China and 34,000 to 40,000 in the United States.

## Decision

### Screens

| Country | Screens | Number for | Source |
|---|---:|---|---|
| China | 93,187 | 2025 | China Film Administration |
| United States | 38,000 | – | trade figures between 34,000 and 40,000 |
| India | 9,927 | 2024 | Ernst & Young |
| Mexico | 7,467 | 2024 | Canacine |
| France | 6,401 | 2025 | CNC |
| Russia | 5,868 | 1 January 2024 | Nevafilm |
| Germany | 4,842 | 2024 | FFA |
| United Kingdom | 4,610 | 2021 | UK Cinema Association |
| Japan | 3,675 | 2024 | Eiren |
| Italy | 3,579 | 2025 | Cinetel |
| Spain | 3,560 | 2024 | AIMC |
| Brazil | 3,510 | 2024 | Ancine |
| South Korea | 3,296 | 2024 | European Audiovisual Observatory |
| Canada | 2,740 | 2024 | Statistics Canada |
| Indonesia | 2,375 | reported in November 2025 | Indonesian Film Board |
| Australia | 2,200 | – | rounded, from Screen Australia's list of chains |
| Turkey | 2,161 | 2025 | Turkish Statistical Institute |
| Egypt | 437 | – | African Export-Import Bank |
| Nigeria | 333 | 2024 | FilmOne |
| **Together** | **198,168** | | of about 220,000 in the world |

- The remaining 22,000 screens belong to countries the game does not have.
- The invented cinema chains of a country share its screens by reputation.
- **Over the years** a chain opens or closes up to 6% of its screens on the first Friday of a year, as before. It now aims at the real number, times how many visits there are compared with the start.
- **Special halls** follow visitors, not screens: a chain has as many Giant Screens and the like as if each of its screens sold 100,000 tickets a year. Otherwise China would have ten times as many as its audience can use. All films together never get more of them than the chain has.

### What one film can get

Unchanged since T4, and confirmed by the owner. Every Thursday each chain divides its screens for the week:

- a film gets screens in step with its share of the audience, with 60% to spare;
- **one film gets at most half of a chain's standard screens**, and all films of this world together at most 70%, because cinemas also show other films;
- special halls and halls for tickets already sold can come on top.

### Worlds

| On the New Career page | Countries | Rival studios | Actors, directors, writers | Distributors | Cinema chains | Films from before |
|---|---:|---:|---:|---:|---:|---:|
| Tiny (testing) | 5 | 6 | 52 | 5 | 5 | 40 |
| Small | 5 | 25 | 325 | 15 | 20 | 500 |
| **Standard** (chosen at first) | 19 | 42 | 620 | 42 | 46 | 900 |
| Large | 19 | 100 | 1,500 | 60 | 80 | 5,000 |

- **Any of the nineteen countries can be home.** A world with five countries has India, the United States, Japan, Germany and Brazil. A player who lives elsewhere gets their home in place of Brazil.
- In the standard world every country has at least one studio, two distributors and two cinema chains.
- Russia counts as Europe and Turkey as Asia. Each country has one continent, one main language and one time zone.

### One euro for four countries

Germany, France, Italy and Spain share a currency. There is one euro, with one rate to the dollar. Tickets cost €10.00, €7.50, €7.30 and €7.00.

- Money that crosses a border inside the euro area is not exchanged.
- An audience is still compared by what its tickets cost: 3,000 tickets sold in Germany are worth 4,000 in France.
- Each month the rate follows the average inflation of the four, compared with the United States.

Rates of 2026-12-23 for the new currencies: 82.7624 roubles, 18,425.65 rupiah, 51.4632 lira and 1.4381 Canadian dollars for one US dollar (ADR 0018).

### Visits

How often people go to the cinema is now the published figure for fifteen of the nineteen countries:

| | Visits a head | Visits a year | Visits per screen |
|---|---:|---:|---:|
| China | 0.88 | 1,237 million | 13,000 |
| India | 0.78 | 1,141 million | 115,000 |
| United States | 2.21 | 751 million | 20,000 |
| Mexico | 1.57 | 208 million | 28,000 |
| France | 2.27 | 156 million | 24,000 |
| Japan | 1.18 | 145 million | 39,000 |
| Indonesia | 0.45 | 127 million | 53,000 |
| United Kingdom | 1.83 | 126 million | 27,000 |
| Brazil | 0.59 | 125 million | 36,000 |
| South Korea | 2.31 | 120 million | 36,000 |
| Russia | 0.81 | 118 million | 20,000 |
| Germany | 1.07 | 90 million | 19,000 |
| Italy | 1.16 | 68 million | 19,000 |
| Spain | 1.31 | 65 million | 18,000 |
| Canada | 1.54 | 64 million | 23,000 |
| Australia | 2.05 | 55 million | 25,000 |
| Egypt | 0.28 | 32 million | 74,000 |
| Nigeria | 0.13 | 30 million | 90,000 |
| Turkey | 0.32 | 28 million | 13,000 |

The other four are game values. India and the United States keep those of ADR 0017 and 0019. Nigerians and Egyptians go more often than in reality: as often as their few cinemas can seat, because a studio there could not live otherwise.

### Pay by country

People ask for what the cinemas of their country can pay. Pay is full in countries that sell 600 million tickets a year or more, and follows the square root below that.

| Country | Pay | Country | Pay |
|---|---:|---|---:|
| India, United States, China | 100% | Germany | 39% |
| Mexico | 59% | Italy | 34% |
| France | 51% | Spain, Canada | 33% |
| Japan | 49% | Australia | 30% |
| United Kingdom, Brazil, Indonesia | 46% | Egypt | 23% |
| South Korea | 45% | Nigeria, Turkey | 22% |
| Russia | 44% | | |

Somebody from abroad still asks for at least what they could earn at home. Before, a German actor cost as much as an American one with the same fame, and films made in small countries could hardly earn their costs.

### Taste for films from abroad

How open a country is to films in another language (ADR 0019), as a share of a usual country:

| Country | Open | Country | Open |
|---|---:|---|---:|
| Germany, Brazil, Mexico, Australia, Spain | 100% | Indonesia, Turkey | 45% |
| Italy | 90% | Japan (was 80%) | 45% |
| France | 80% | United Kingdom | 40% |
| India, China | 60% | United States, Russia | 35% |
| Canada | 50% | Egypt (was 70%) | 35% |
| South Korea, Nigeria (were 70%) | 50% | | |

- **The same language is not home.** Nigerians see an English film from abroad with 40% of the pull of one of their own. Mexicans and Spaniards see each other's films with 60%. The other English-speaking countries make no difference.
- **How far a language travels:** films in English 100%, in most other languages 50%, in Turkish 30%, Indonesian 25%, Russian 20% and Mandarin 15%. China's largest films earn nearly all their money at home.

### Tax on tickets

| Russia | United States, Germany | Nigeria | China | Japan, South Korea, Italy, Spain, Indonesia, Australia | Canada | Egypt | France, Brazil, Mexico | Turkey | India | United Kingdom |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0% | 7% | 7.5% | 8% | 10% | 13% | 14% | 16% | 17% | 18% | 20% |

One rate for each country. Russia does not tax cinema tickets. For France the tax that pays for new French films is in it, for Turkey the tax on entertainment. The rates of the new countries were not read from their tax authorities.

### In the game

- **World** has three tabs: all countries at a glance with their screens, visits and prices, the one with the most screens first and the home country marked; then one country year by year and month by month.
- **The release planner and the planner for returns** list the home country first and have two buttons: "Everywhere It Can Open" ticks every country with a distributor that takes the film, "Home Only" unticks the others.
- Where the player picks countries, the home country comes first.
- **Names** of French, Italian, Russian, Indonesian and Turkish people are put together from syllables that sound like their country, as before. Russian family names have their own ending for women. In a new world no two people have the same name.
- **Box Office** counts a film's days in all countries together, in the player's own money at the rates of the opening day. One country can be chosen for its own days, formats, programme and settlements.

## Consequences

- **New careers only.** A career without rule 30 keeps its screens, its pay and its taste. It opens and plays as before.
- The career goldens change, because every world is a different one.
- **Speed.** Nineteen countries are the normal case now, so ADR 0007 was amended. A month in a standard world that is ten years old takes about 3 to 4.5 seconds on the development computer, inside the budget of 5.
- **Saves grow.** Ten years take 440 to 590 MB, against 136 to 176 MB with five countries. The archive planned for T7 becomes more important.
- **Faults that came up.** Three came from earlier stages, and all are fixed:
  - Time could stop for good. If a day had sold out in advance and Thursday's programme then gave it fewer shows, the count of sold-out shows was larger than the count of shows, and the save refused it. It can happen in every version since T4 (RL-022).
  - Special halls could be given out more often than a chain owns them, in every version since T6.1.
  - Rival studios paid for returns to cinemas that nobody came to see, in every version since T6.5. In the ninth year only one return in ten earned its costs. Now studios look at how the latest returns did, and four in five pay off.
- Two people could have the same name since T2. That was allowed, but with more countries it became common, so new worlds avoid it.

## What ten years look like

Five standard worlds without a player's film (homes: United States, France, India, Indonesia, Russia), from 2026 to the end of 2035, 5,043 finished films. Amounts in US dollars at the game's rates.

| Budget | Films | Median gross | Best gross | Lost money in cinemas |
|---|---:|---:|---:|---:|
| Micro | 820 | $1.6 million | $101 million | 77% |
| Low | 1,460 | $13.1 million | $569 million | 74% |
| Mid | 1,636 | $42 million | $875 million | 65% |
| High | 277 | $205 million | $1.08 billion | 43% |
| Tentpole | 215 | $396 million | $2.75 billion | 37% |
| Mega | 635 | $813 million | $4.83 billion | 23% |
| All | 5,043 | $31 million | $4.83 billion | 62% |

- **Box office:** $15.5 billion a year for these films in 2027 and $38.8 billion in 2035.
- **Screens after ten years:** 197,000 to 217,000 altogether, 83,000 to 107,000 of them in China.
- **The widest films** opened on 48,000 to 72,000 screens and reached 83,000 to 105,000 in their widest week. The widest opening in one country took 33 to 58% of its screens. The middle film opened on 575 to 820 screens.

| Studios in | Cash after ten years, against the start | Received for 100 spent, cinemas only | Share of these films in all visits | Home films among them |
|---|---:|---:|---:|---:|
| India | 11.5 × | 116 | 36% | 64% |
| United States | 9.9 × | 168 | 63% | 91% |
| Japan | 1.8 × | 85 | 55% | 37% |
| Germany | 2.2 × | 55 | 63% | 22% |
| Brazil | 3.0 × | 46 | 62% | 13% |
| Nigeria | 15.1 × | 61 | 51% | 11% |
| Australia | 4.1 × | 63 | 66% | 13% |
| China | 6.9 × | 125 | 64% | 75% |
| South Korea | 3.3 × | 66 | 60% | 37% |
| United Kingdom | 4.2 × | 76 | 71% | 28% |
| Mexico | 3.3 × | 44 | 61% | 15% |
| Egypt | 7.2 × | 19 | 50% | 6% |
| France | 2.5 × | 67 | 61% | 24% |
| Italy | 2.2 × | 33 | 65% | 21% |
| Spain | 2.4 × | 27 | 69% | 18% |
| Russia | 4.7 × | 73 | 49% | 33% |
| Indonesia | 5.5 × | 56 | 51% | 26% |
| Turkey | 4.8 × | 29 | 53% | 11% |
| Canada | 3.4 × | 47 | 70% | 14% |

- The first two columns are medians. Television, streaming and other rights come on top of the cinema.
- **Studios in small countries live.** Three of 213 studios closed in ten years, two Turkish and one Egyptian. In ADR 0019 German studios had kept 0.45 of their cash after three years, Japanese ones 0.48.
- **Nigeria's 15.1 ×** looks large because its studios start with very little: the middle one has $86 million after ten years. They film in English, and platforms abroad buy that.
- **The rest of the visits** goes to films outside this world, most of them local. With them, home films can come near their real shares, for example 40% in France, a third in Italy and two thirds in Indonesia.

## Open items (owner decisions)

1. Approval of the provisional numbers: visits in India, the United States, Nigeria and Egypt, pay by country, taste, and how far each language travels.
2. Tax on tickets in the new countries, above all Turkey (17%) and Russia (0%).
3. A newer number of screens for the United Kingdom, and an exact one for the United States and Australia.
4. The remaining 22,000 screens in countries the game does not have.
5. Whether small studios should stay profitable mainly through television and streaming, as they do now.
6. The size of a save after many years, and what may move to an archive (T7).
