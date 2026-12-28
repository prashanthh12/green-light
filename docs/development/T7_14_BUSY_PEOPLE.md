# T7.14 — A film waits for busy people, and signed people wait for the film

## Overview

The owner reported two things: "in movie casting some talents cant be hire because they always shows actors busy", and "once i sign them im start the green light later after signing only ididnt start film that why".

Both were faults of the rules, not of how the game was played. The reasons and the new rules are in ADR 0039. All numbers are **provisional**. Saves keep schema 29.

## 1. What was wrong

**1. Busy meant no.** An offer was refused if somebody had other work on the days the film was planned for. Popular people are booked again before their film is over, so they were hardly ever free:

| Share of all months of three years in which somebody was out of reach | The owner's career (medium world) | A large world |
|---|---|---|
| Directors, from little known to famous | 45% to 81% | 61% to 92% |
| The most famous actors | 53% | 77% |

They would not have kept anybody waiting for long. Half of the busy people were free after 36 to 114 days, nine of ten after 220 days, and nobody was booked for more than a year.

**2. Signing kept the wrong days free.** The days of a contract were fixed when somebody signed. If the green light came later, they passed. Other studios then booked the people, although they had signed. In the owner's career one film had all its people since 2029. By January 2030 six of the eleven worked on other films. One of them, a director, was booked for longer than the 120 days a green light could wait, so the film could not begin at all.

## 2. What was built

| Part | What it does now |
|---|---|
| **Casting** | Busy people are in the list. Each says until when they work and on which day the film would start with them. "Free now" leaves them out. |
| **An offer to somebody busy** | Is for the first days when they and everybody who has signed are free, a year from today at most. |
| **When they sign** | The film is planned for that day, and everybody who has signed keeps the new days free. The letter names the day. |
| **A late green light** | Whoever has signed waits. Nobody else can book them, however late the green light comes. |
| **The film's page** | "Can begin": any day, or a date, with the name of the person the film waits for. |
| **The green light** | Can wait up to a year (before: 120 days). The question before it names who the film waits for, and when the cameras roll. |
| **Wishlist and profiles** | Say the same about each part somebody could play. |
| **Rivals** | Their signed people wait for them too. They ask only people who are free, and begin only when the wait is 120 days or shorter, as before. |
| **Older careers** | A stuck film gets the first day when all its people are free, and a letter says so. |

## 3. The owner's film

Tested with a copy of the career; the career itself was not touched. After one day the film had a new plan: it can begin on 2030-06-08, when Evel Harer is free. It got the green light on 2030-02-02, the cameras rolled in July, and in November 2030 the film was being edited.

## 4. Also fixed: vertical text in Awards

The owner reported: "in awards section when we enters participation the text will be in vertical evry word".

What the page says about a film that was entered ("Entered, campaign $470,000") stood beside the title. The title took all the room, so the note had one word on each line. It now stands under the title. The line "The winners are revealed on …" had the same fault and has a line of its own now.

The page checks measured only figures that are cut. They now also find any text squeezed to one word a line, on every page they measure (GD-T6-007 looks at the entered film itself, at 100% and 130%). With the old page the check reports the fault: at both sizes the note stood on 28 lines, one for almost every letter.

The new check found two more places, both only at 130%, and the run with pictures found a third:

| Page | What was wrong | Now |
|---|---|---|
| Productions, facts about a film | Three columns were too narrow for "Test screenings" | Two columns where the window is narrow |
| Finances, Forecast, "Month by month" | "Your companies, expected" broke inside a word | Headings break only between words, and this one is shorter |
| CineBook, "Country by country" | The list was 7 pixels wider than its place | "Sold so far" goes where there is no room for it |

## 5. Tests

| Test | Checks |
|---|---|
| ST-007 | People who cannot be asked: booked for more than a year, or for a film that is already being made |
| ST-017 | The green light waits for somebody who has signed, up to a year |
| ST-019 | Somebody busy signs, and the film waits for them |
| ST-020 | People who have signed keep their days free for 18 months without a green light |
| ST-021 | A stuck film of an older career gets a day when all are free, and one letter |
| ST-022 | Rivals in two years: nobody works on two films at once, no team is lost, nobody waits longer than 120 days |
| FP-007 | The casting list with busy people, and "Free now" |
| GD-T7-059 | The casting page: the card of somebody busy, the offer, 100% and 130% |
| CW-005 | An editor and a director of photography sign for two films, and their days never overlap |
| GD-T7-060 | They sign: the film's page, the green light and a letter say until when the film waits |

The program for the studio tests can now run single tests, as the newer ones do.

Four older tests were adapted:

- **CW-005** said that an editor signs for one film at a time. Now an editor can sign for two, and the test checks that their days never overlap.
- **LC-009** compares how much a save holds after nine years with six years before. Its small world makes more films now, so the limit for cinema days is a quarter higher. The bookings still shrink.
- **AR-008** took the first music label, which had asked for the same film by itself shortly before. It now takes one that has not.
- **AR-003** meant to wait a month when all labels had asked already, but never did, because an empty answer is −1 and not 0.

## 6. Results

**Windows, 2026-12-28:**

| Checks | Result |
|---|---|
| Career tests, with the four new ones | **374/374** |
| Foundation tests | **187/187** |
| Page checks in each of the worlds 3, 21, 7, 5, 11 and 1 | **165/165** |
| The same checks in a real window with pictures, world 5 | **165/165** |

A new world is the same as before. After a year it differs, because rivals keep their teams: the second fingerprint of CR-025 is now `5d54296b0c2446d7`.

**The film industry before and after,** in seven large worlds (seeds 7, 11, 2036, 3, 5, 21, 1) of six years. The money is in dollars of 2026, for films that finished in cinemas before 2031:

| | Before | Now |
|---|---|---|
| Films that got the green light | 4,034 | 4,278 |
| Films over $1 billion | 62 of 3,400 (1.8%) | 68 of 3,643 (1.9%) |
| Films over $500 million | 5.2% | 5.2% |
| Average / middle film | $112M / $24.7M | $111M / $24.0M |
| Disasters | 29.5% | 29.1% |
| Flops | 25.1% | 26.9% |
| Average films | 16.5% | 16.8% |
| Hits | 19.6% | 17.8% |
| Blockbusters | 9.3% | 9.3% |
| Studios closed | 4 | 9 |

Rivals finish about 6% more films, because fewer of them lose their people. The share of disasters and of films over $1 billion, which the owner confirmed, stays the same. Hits went down by two points and flops up by two. More films share the same audience, but this is also within what differs from one world to another. Nine studios closed instead of four, among about 280 that make films regularly.

**Very small worlds gain most.** Few people live there, so a lost team stopped many films. In four tiny worlds of nine years rivals released 564 films instead of 475 and gave up 65 instead of 123. Disasters stayed at about 17 to 18%.

**People are as busy as before**: in the world of seed 7 famous directors are out of reach in 93% of all months (92% before), famous actors in 73% (77%). That was not the fault. What changed is that the player can ask them all the same.

## 7. Limits

- Somebody busy with a famous co-star can move a film by months. The page says so before the offer is made.
- People who have signed wait without an end. Whether they should lose patience, and whether the player can let somebody go, is for the owner to decide.
- After the green light the days of a film are settled. A camera operator or an editor who is busy then cannot be asked, as before.
- The Pixel 7 has not run this step yet.
