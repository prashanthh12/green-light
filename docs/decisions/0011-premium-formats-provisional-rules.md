# ADR 0011 — T6.1 premium formats: split demand, fixed licences and approved masters (provisional)

- **Status:** Accepted as **provisional** (T6.1). Every price, share, date and effect size below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: every screening has exactly one format, demand is split between formats and not multiplied by them, and a premium show needs a licence, an approved master and a premium screen.
- **Date:** 2026-12-22
- **Rule version:** `t6-formats-1` (id 20), in `engine/src/application/career/premium_formats.h`. Migration `008_premium_formats.sql`.
- **Names:** all format and company names are fictional. No trademark check has been done.
- **Amounts in new careers since ADR 0019 (2026-12-24):** licences and masters cost 15 times the tickets named here. Cameras are still a share of the budget, which has grown itself. Mega films get three masters from rival studios, like tentpoles.

## Context

The roadmap's T6.1 gate asks for technical preparation, partnerships, format compatibility, separate bookings and prices, and no duplicate gross. The GDD adds three limits: ticket prices depend on the market, there is no automatic revenue multiplier or guaranteed benefit, and technology and screen networks evolve over time.

## Decision

### One format per screening

- `show_day`, `programme_week`, `booking_hour` and `booking_day` have the format in their key. A film's total is always the sum of its format rows, so a premium ticket cannot be counted twice.
- Older rows become `2d` when a save is upgraded.
- `settlement_format` stores what each format brought in. Its rows add up exactly to the settlement's gross, tax and net.

### Catalogue

| Format | Fictional partner | Launch | Share of a circuit's screens (mature) | Audience preference | Price above standard | Longest film |
|---|---|---|---|---|---|---|
| 3D | Duoptic Labs | 2005 | 25% | 22% | 30% | 200 min |
| Giant Screen | Colossa Screen Systems | 1975 | 3% | 15% | 60% | 180 min |
| Premium Hall | Halovane Cinema Technology | 1995 | 8% | 18% | 25% | 205 min |
| Motion Seats | Kinetra Effects | 2010 | 2% | 5% | 80% | 130 min |
| Panoramic | Tripano Vision | 2015 | 2% | 5% | 35% | 180 min |
| 70mm Film | Grandgauge Film Works | 1960 | 1% | 5% | 40% | 145 min |

- Prices vary by market: the premium is multiplied by 75% to 125%. Appetite for each format varies by market from 70% to 130%.
- How well a genre suits a format:

| Genre group | 3D | Giant Screen | Premium Hall | Motion Seats | Panoramic | 70mm Film |
|---|---|---|---|---|---|---|
| Spectacle (action, adventure, science fiction, fantasy, animation) | 100% | 100% | 90% | 100% | 80% | 60% |
| Tension (horror, thriller, crime, musical) | 50% | 50% | 90% | 50% | 50% | 50% |
| Prestige (drama, historical, documentary) | 20% | 50% | 50% | 10% | 40% | 100% |
| General (comedy, romance, family) | 40% | 30% | 50% | 20% | 25% | 40% |

### Demand is split, not added

- A film's demand is computed as before, without looking at formats. Then part of it chooses a premium format first: preference × genre fit × market appetite × presentation. All premium formats together take at most **60%**.
- Anyone who cannot get a premium seat falls back to a standard one.
- Formats therefore change what people pay and where they sit. They do not create audience on opening day.
- **Presentation** has one later effect. Premium viewers' satisfaction moves by 20% of (rating − 65), weighted by their admissions, and that feeds word of mouth. A poor conversion hurts a film.

### Screens

- Premium screens are part of a circuit's screens, never extra ones, and at most **50%** of them. A premium screen can show its format or a standard 2D film.
- Not every circuit carries every format, and circuits with fewer than 8 screens carry none.
- **Added by ADR 0023 (2026-12-25):** with real screen numbers, a circuit's premium screens are counted as if each of its screens sold 100,000 tickets a year, so they follow the visitors. Films together never get more premium screens of a format than the circuit has. Before, every film was rounded up, and a chain could give out more than it owned.
- Networks grow after launch and are reviewed every 1 January (`format.network_review`). Changes are new rows, so past weeks stay on record.

### Preparing a film

| Step | When | Rule |
|---|---|---|
| Native cameras (3D, Giant Screen, Panoramic, 70mm Film) | Before the shoot | Rental of 7%, 8%, 5% or 5% of the production budget |
| Licence | With the master order | Fixed fee of 1,000 to 10,000 tickets, times 120% at reputation 0 down to 80% at reputation 100 |
| Master | When the film is finished, or already in cinemas | Cost scales with the film's length. Films over the format's limit are refused |

| Method | Rating (0–100) | Chance of being sent back |
|---|---|---|
| Native: shot with the format's cameras | 82 ± 9 | 8% |
| Conversion: camera formats without native cameras | 60 ± 17 | 25% |
| Mastering: Premium Hall and Motion Seats need no cameras | 74 ± 12 | 12% |

- A partner sends a master back at most once. That adds 10 days, costs nothing and raises the expected rating by 5.
- Each partner works on 2 or 4 films at a time. Later orders wait for a free team, and the quoted date includes the wait.
- A master finished during a run joins the next programme week.
- Fees and tickets are priced at the producer's home-market ticket price.

### Money

- Everything a studio pays goes to account `5600 Premium formats` under the project, so it counts in the film's profit.
- The partner books `4500 Technology licensing` in its own currency, converted at the exchange rate like theatrical settlements (ADR 0018).
- The licence is a **fixed fee** (`fee_policy='fixed_licence'`). The partner takes no share of ticket receipts, because the theatrical settlement policy was not approved then. The split approved on 2026-12-28 (ADR 0040) has no part for format partners, so this stays.

### NPC studios

NPC studios use the same two actions, prices and rules as the player.
- **Cameras:** for high and tentpole budgets, when the genre fits at least 80%.
- **Masters:** one for mid, two for high and three for tentpole budgets. Without rented cameras the genre must fit at least 60%, and a master may cost at most 12% of the production budget.

### What the player sees

- **Productions:** a Premium formats section with the expected audience, home screens, ticket premium and price of each format, and an order dialog with the full cost and date.
- **Plan Release:** which formats are ready and which are still being made.
- **Box Office:** a Premium Formats tab, and a Formats tab for each run.
- Another studio's options, quotes and jobs stay private.

## Consequences

- The fingerprint goldens change: `8587834b1a2167be` (created) and `ed70aa5f45388c1a` (one year). They are identical on Windows and the Pixel 7.
- NPC slates, cash and box office differ from T6.4 worlds with the same seed.
- In a matched comparison the action film opened to exactly the same demand with and without formats. It earned more because people paid more, and because its good presentation helped word of mouth. The small romance lost money on formats.

## Open items (owner approval needed)

1. All numbers above.
2. Guaranteed premium slots negotiated with circuits. The GDD mentions them; they are not built.
3. Licence fees as a share of box office. They wait for the settlement policy.
4. What circuits pay to install premium screens. Networks currently grow at no cost.
5. Premium masters for older library films. **Answered in T6.5 (ADR 0015):** finished films can be mastered; one older than 20 years needs a restored print first.
