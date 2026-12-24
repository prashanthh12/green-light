# T6.6 — News, rumours, talk and showcases

## Overview

The world now talks about its films. A studio can:

- **Read the news:** a front page about the whole industry, made from what really happened. Every story says whether it was announced, reported, or is only a rumour.
- **Read its critics:** reviews appear two days before the opening, on the film's profile and in the mail.
- **Answer rumours:** people whisper about secret projects, casts, sequels and deals. The studio can deny what is said about it, at a risk.
- **Follow the talk:** how many people talk about a film each week, and in what mood.
- **Hold a showcase:** present up to eight films on one evening, and watch it as a show.
- **Look up records and milestones** of every market, studio and film.

Rival studios are covered by the same news desk, deny rumours and hold showcases by the same rules. Their secrets stay secret.

Rules: ADR 0016, rule version `t6-media-1` (id 25). **Every number is provisional.**

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 013) | **Press:** `news_item`, `press_outlet`, `press_review`, `rumour`.<br>**Showcases:** `showcase`, `showcase_item`, `showcase_effect`.<br>**Others:** `social_summary`, `industry_record`, `milestone`, and new sources in `audience_snapshot`.<br>Triggers keep news, reviews, settled rumours, held showcases, records and milestones from being changed. |
| **News desk** | One event at the end of each day reads what the other modules recorded and writes it up. |
| **Studio actions** | Plan a showcase, call it off, deny a rumour. NPC studios use the same actions. |
| **Audience** | Reviews, talk, rumours and showcases move awareness and anticipation, each with a source of its own. |
| **News page** | Headlines, Rumours, What People Say, Records and Showcases, with dialogs to plan a showcase and to deny a rumour. |
| **Showcase on stage** | The evening plays film by film with the reaction of the audience, can be skipped and watched again. It shares its stage with the award ceremony. |
| **Other screens** | The latest story on Home; reviews and news on film profiles; the next showcase in the calendar and among the next steps; buttons in the mail. |
| **Read models** | `news`, `rumours`, `talk`, `talk_history`, `movie_reviews`, `records`, `milestones`, `showcases`, `showcase_items`. |
| **Bridge** | `get_showcase_options()`; the catalogue lists the limits. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| The daily look for the busiest day in cinemas read every show day ever played. | Each day became slower as the world grew older. | It reads one day through the index. |
| Handing back a prepared database statement searched the whole cache, which has grown to 578 statements. | Every database call became a little slower with each phase. | It is found without a search. |
| The weekly talk raised awareness too much. | Films sold far more tickets than in T6.5. | Reduced until the difference was about 7%. |
| The profile of a finished film that had not been released yet stopped with a script error. | Only part of the profile was shown. | The missing release is handled. |
| Lists on the News page and the runs of a film were wider than their panel at 130%, and the showcase dialog was taller than the window. | Sideways scrolling; buttons out of reach. | Less important columns are left out, and the dialog is shorter. |

## 3. Verification (2026-12-24)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| MD (news, rumours, showcases), new | **17/17** | **17/17** |
| RR (re-releases) | **14/14** | **14/14** |
| FR (franchises) | **14/14** | **14/14** |
| AR (the other four rights) | **14/14** | **14/14** |
| OT (streaming) | **15/15** | **15/15** |
| CR (career) | **28/28** | **28/28** |
| ST (studio) | **17/17** | **17/17** |
| RL (release) | **17/17** | **17/17** |
| PF (premium formats) | **12/12** | **12/12** |
| AW (awards) | **10/10** | **10/10** |
| Godot smoke | **83/83** | **83/83** |

- **Goldens:** created `f6056f1e76dff727`, one year `f0eb17ab5c6d66d1` on both devices. The two 42-month worlds are also the same on both. These values belong to the invented countries; ADR 0017 changed the world data and with it the goldens.
- **Timing:** with the studio suite running alone, a day took 14.4 ms (95th percentile) on Windows and 21.3 ms on the Pixel 7. The slowest month took 0.84 s and 0.90 s, against a budget of 5 s. A year took 7.8 s and 8.6 s in CR-027. Measured in turns on the PC, a year takes 7.6 s in T6.5 and 8.2 s in T6.6, with 4 to 8% more processor time.
- **Rival studios in two test worlds, 42 months each:** 2,213 and 2,064 stories, 140 and 150 rumours, 39 and 32 showcases. Of the rumours that ended, 70% and 73% came true. Critics gave films 48 and 47 out of 100 on average, between 29 and 67.
- **Changed test inputs:**
  - AR-008 and FR-011 expected one certain outcome of a random sequence, which this phase shifted. They now check the rule itself: no payment above the advance unless the royalties earned it, and one more awaited film after an announcement.
  - CR-012 expected the first pause for mail at New Year. It now checks every pause: mail arrived at that minute, and one of them is the New Year outlook.
  - CR-027 (a year in under 10 s) may try a second time, because a busy PC can slow one run down.
  - In the smoke test the studio asks somebody else, or waits, when an artist declines, and it advertises a film that no distributor wants. After a sale or a purchase it waits until the studio's cash is updated.
- **CR-027** failed on Windows while eight test programs shared the PC. It passed at the first attempt when the career suite ran alone, and that run counts.
- **GD-T6-025** failed in the first smoke run on the Pixel 7. The sale of the music rights had worked, but the test read the cash before the summary was updated. It now waits, in GD-T6-018 and GD-T6-022 too, and the second run passed everything.
- **T1 foundation suites:** 187/187 on Windows, and on the Pixel 7 the five that use the database, 135/135. They were run again because this phase changes the shared database connection class, and those five were rebuilt: transactions 26, booking 28, box office 30, integration 25, SQLite 26. The others: world 16, simulation 18, random numbers 10, long runs 8.
- **Not run:** the timing benchmarks.

### Media suite

| Test | Checks |
|---|---|
| MD-001 | No news on the first day, the same critics for the same seed, and reopening adds nothing. |
| MD-002 | Rules for reviews, stages, attention and rest. |
| MD-003 | A schema 12 save upgrades with everything kept. |
| MD-004 | Every story comes from a record, once, and secrets stay out. |
| MD-005 | Critics write before the opening and move the hopes for a film. |
| MD-006 | Rumours are settled by public facts, and denials have a price. |
| MD-007 | A year of rumours gives no secret away. |
| MD-008 | Fresh news travels and silence cools. |
| MD-009 | Planning a showcase: checks, payment, calling it off, refusals. |
| MD-010 | A showcase is held once, through the ordinary rules, and only read again. |
| MD-011 | Surprise, spoiled secrets and tired audiences. |
| MD-012 | Records fall and are kept. |
| MD-013 | The first film of a new studio. |
| MD-014 | Read models, and what rivals keep to themselves. |
| MD-015 | Daily steps, one long jump and a reopened save give the same world. |
| MD-016, MD-017 | Two worlds of NPC studios make news for 42 months. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-042 | The News page and Home carry the press. Every story has a record behind it, says how certain it is, and leads to its film. |
| GD-T6-043 | Rumours are marked as such, and only the studio they are about can deny them. |
| GD-T6-044 | Talk, reviews and records on the pages are the stored ones. |
| GD-T6-045 | A showcase is planned in the dialog, costs exactly the price shown, and stands in the calendar and among the next steps. |
| GD-T6-046 | The showcase announces its films by the usual rules. Watching, skipping and watching again tell the same outcome. |
| GD-T6-047 | Mail leads to the right place, and the page, its dialogs and the show fit at 100% and 130%. |

## 4. Open items

See ADR 0016. The main ones are approval of the numbers, critics reading hidden quality, and the 7% more tickets.
