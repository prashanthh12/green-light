# ADR 0010 — T6.4 awards and festivals: entries, stored winners and a replay-only ceremony (provisional)

- **Status:** Accepted as **provisional** (T6.4, awards part). Every weight, date and effect size below is a placeholder for balancing and playtesting. What this ADR fixes is the mechanism: eligibility from public releases, nominations and winners decided once on the calendar and stored, and a ceremony that only replays stored results.
- **Date:** 2026-12-17
- **Rule version:** `t6-awards-1` (id 19), in `engine/src/application/career/awards.h`. Migration `007_awards.sql`.
- **Scope:** national awards (first slice, below); entries and campaigns, festivals, prize money and the international awards (addendum, approved 2026-12-17 and built the same day). Where the addendum changes a first-slice rule, the addendum wins.
- **Amounts in new careers since ADR 0019 (2026-12-24):** campaigns cost 15 times the tickets named here, for the same effect. Entry fees and prize money stay.
- **Ratings in new careers since ADR 0020 (2026-12-24):** juries read the wider quality score. Their weights stay.

## Context

The roadmap's T6.4 gate asks for eligibility, nominations, stored winners, a 2D ceremony with animation and audio, and that a replay cannot reroll winners. Until T5 nothing recognised a film except its box office verdict.

## Decision

### Bodies and calendar

- One national body per market, `<Market> Screen Honours`, scope `national`. Every studio's films are judged by the same rules; the player gets no special treatment.
- Each body holds one **edition** per calendar year. Films are eligible when they were released in that market during the year (`eligible_from` to `eligible_until`, exclusive), the run is playing or ended, and it sold at least one admission.
- Nominations are announced on **20 January at 10:00**, the ceremony is held from **21 February at 20:00**. Bodies are staggered by market order (+2 days for nominations, +3 days for ceremonies, 6 slots) so they do not all land on one day.
- An edition with fewer than **3** eligible films is **skipped** (status `skipped`, a "no awards this year" mail in the home market). In a fresh MVP world most markets skip their first year: there are not yet enough simulated releases.
- Nominations open the next year's edition, so a body always has exactly one edition taking films.

### Categories

Best Film, Best Director, Best Lead Performance, Best Supporting Performance, Best Screenplay. Up to **5 nominees** each; one winner each.

### Jury score (hidden)

For each eligible film the jury reads:

- **craft** — the film's hidden quality components (overall, screenplay, direction, acting) and, for people, their hidden craft and screen presence;
- **audience** — word of mouth from the run (public; 5000 when missing);
- **taste** — the market's genre affinity: (affinity − 6500) / 10, so −350 … +350.

Category scores:

| Category | Craft term |
|---|---|
| Best Film | overall quality |
| Best Director | direction 60% + overall 25% + director's craft 15% |
| Best Screenplay | screenplay 60% + overall 25% + writer's craft 15% |
| Lead / Supporting | performance 50% + acting 30% + overall 20%, where performance = craft 60% + presence 40% |

Jury score = craft × (100 − w)% + audience × w% + taste + noise, clamped to 0 … 10000. **w** is 30% for Best Film and 15% for the craft categories. Noise is ±300 from the deterministic event stream ("jury disagreement"). The top five are nominated; ties break by movie and person id.

**Budget and studio size count for nothing.** A micro-budget film can win.

### Winners

At the ceremony event the final vote adds a second noise of ±250 to each nominee's jury score. The highest wins; a tie keeps the earlier nomination. The winner is written once to `award_result`:

- a trigger requires the winner to be a nominee of that category;
- nominations and results are immutable and cannot be deleted;
- a replayed calendar event finds the stored rows and changes nothing.

### Effects (provisional)

| Event | Studio reputation (producer) | Popularity (person, award's market) |
|---|---|---|
| Nomination | +0.10 each | +0.40 each |
| Win, Best Film | +1.50 | — |
| Win, other category | +0.50 | +1.50 |

Reputation changes are logged in `reputation_history` with reasons `award_nomination` and `award_win`, unique per company and nomination, so the Home dashboard can explain them.

### What the player sees

- **Awards page:** every edition with its status, dates and the player's nominations and wins; the nominee table per edition. Results stay hidden until the ceremony is watched or the player presses **Show results**.
- **Ceremony:** a full-screen 2D show read from stored rows only: category title, nominees revealed in turn, drumroll and "And the award goes to…", then the winner with a highlight, a scale tween, a particle burst and a chime. Tones are generated in code (no audio assets). **Next**, **Skip to results**, **Watch again**, a sound toggle, and the Settings options *Reduce motion* (no movement or particles) and *Ceremony sound*. Watching marks the edition seen on this device.
- **Mail:** nominations mail names the player's nominations; the ceremony mail never names winners (no spoilers) and links to the Awards page.
- **Profiles:** films and talent list their nominations and wins.
- **Read models** (`award_editions`, `award_nominations`, `movie_awards`, `person_awards`) never expose jury or final scores, quality or hidden attributes.

## Consequences

- The fingerprint goldens change because migration 007 adds tables and calendar events. First slice: `5f6ae899c25e73d0` / `3fddf0482cebdb9f` (matched on the Pixel 7). With the addendum: `dfd0c8bd039e64c9` / `504e2bc0243680de`.
- Awards move reputation, so NPC casting and slates diverge from T5 worlds over time (RL-018 counts changed; invariants still hold).
- Calendar cost is small: the busiest award minute (SLV ceremony) took about 34 ms on Windows.

## Owner decisions (2026-12-17)

1. **Juries may read hidden quality** — approved. Juries "see the craft"; this stays the one place a public outcome reads hidden quality directly.
2. **Festivals, award campaigns and entries, prize money and awards across markets** — approved for implementation. Their mechanism is described in the addendum below; their numbers are provisional like the rest of this ADR.

## Addendum — entries, campaigns, festivals, prize money and the international awards (2026-12-17)

Approved by the owner on 2026-12-17 (item 2 above); every number below is **provisional**. Migration 007 was extended in place because it had not been committed or shipped; there is no 008.

### Entries replace automatic eligibility

- A film is judged only if its producer **enters** it (`award_entry`, one row per edition and film, immutable). The entry must be made before **entries close**; the qualifying rules of the edition still apply at judging.
- Every entry costs a **fee** in the producer's currency, priced in tickets at the producer's home-market ticket price: national 400, international 800, festival 300 tickets. Fees are paid from available cash through the ledger (`5500 Awards and festivals`) and are not refunded, also when an edition is not held.
- The player enters films with the studio command `enter_award` (Awards page → **Enter**). Errors: not the producer (`not_owner`), not qualifying, entered twice, festival campaign, entries closed (`invalid_stage`), insufficient funds.
- NPC studios enter on the entries-close event with the same command and the same rules: a film whose word of mouth is at least 5500, or the studio's best qualifying film; festivals with a chance equal to the studio's quality focus.
- An edition is held when at least **3** entered films still qualify; otherwise it is skipped. The "not held" mail goes to the player for their home national awards, the international awards, and any edition they entered.
- A reminder (`awards.reminder`) mails the player when they have a film that could still be entered.

### Award campaigns

- An award (not a festival) entry may carry a **campaign** (`amount_minor`, paid like the fee). It adds `300 × c / (c + h)` jury points to that film's every jury score, where `h` is 15,000 tickets: half the maximum bonus at `h`, never more than 3.0 points. A campaign is capped at 200,000 tickets.
- NPCs campaign for films with word of mouth ≥ 6500: 2% of available cash, at most 12,000 tickets.
- The budget of the film still counts for nothing; AW-005 checks that budget changes no score and that a campaign of exactly `h` adds exactly half the maximum.

### Calendar (provisional)

| Body | Reminder | Entries close | Nominations / lineup | Opens | Ceremony / closing night |
|---|---|---|---|---|---|
| National (per market, staggered +2 / +3 days) | 2 Jan 09:00 | 12 Jan 18:00 | 20 Jan 10:00 | — | 21 Feb 20:00 |
| Meridian Screen Awards (international) | 2 Jan 09:00 | 12 Jan 18:00 | 6 Feb 10:00 | — | 18 Mar 20:00 |
| Festivals (Lumen, Harbourlight, Silver Reel) | entries − 21 days | opening − 35 days | opening − 21 days | 14 May, 3 Sep, 22 Oct, 10:00 | opening + 9 days |

### The international awards

- One body, the **Meridian Screen Awards**, with no market, created when a world has two or more markets. Films qualify when released in the year and seen in at least **2** markets. Audience is word of mouth weighted by admissions across markets; taste is neutral.
- Effects are larger and apply in every market where the film played: reputation +0.15 per nomination, +2.50 Best Film, +0.80 other wins; popularity +0.60 per nomination, +2.00 per win.

### Festivals

- Three festivals, hosted by the three largest markets (population × admissions per capita), each with one edition a year.
- A festival shows **world premieres**: a career film finished within the year before entries close, with no non-cancelled release opening before the festival opens, and not entered at another festival.
- At the lineup date the jury picks up to **8** films (overall quality, host taste and jury noise; campaigns are not allowed). Selection gives reputation +0.05, director popularity +0.30 in the host market and **buzz** (awareness +600 in the host market, +250 elsewhere; anticipation two thirds of that) recorded as `audience_snapshot` rows with source `festival`, so release demand picks it up.
- On closing night one vote decides the **Grand Prize** (reputation +1.20, director popularity +1.20, buzz host 1200 / abroad 500) and the **Jury Prize** for the runner-up (half of those). A film that opened in cinemas before the festival cannot win.

### Prize money

Winners are paid in the producer's currency, priced in tickets at the producer's home-market ticket price at the ceremony: Best Film 20,000, other categories 5,000, both doubled at the international awards; Grand Prize 15,000, Jury Prize 6,000. Each prize is a journal entry (`1000 Cash` / `4400 Award prizes`) and is stored on `award_result` (`prize_minor`, `prize_currency_code`). AW-010 reconciles account 4400 with the stored prizes and account 5500 with fees plus campaigns, per studio and currency.

### What the player sees (additions)

- **Awards page:** a scope filter (national, international, festivals), the entries-close date, an entry panel per open edition (fee, rules, an optional campaign for awards, **Enter**), the player's entries with fees and campaigns, festival lineups ("In Competition") and, after the results are shown, prize and prize money.
- **Ceremony:** a festival's closing night announces the Jury Prize, then the Grand Prize, from the stored lineup.
- **Home and mail:** "Entries close on …: N of your films qualify" as a next step; entry reminders carry **Open Awards**.
- **Profiles:** results read Winner / Nominee for awards, Grand Prize / Jury Prize / Selected for festivals.

## Open items

1. All weights, dates, thresholds, fees, campaign sizes, prize sizes and effect sizes (provisional).
2. A box-office bump for award winners still in cinemas — not built (festival buzz before release is built).
3. Whether the player should be able to withdraw an entry before entries close (currently entries are final).
