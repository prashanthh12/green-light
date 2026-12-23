# T6.2 — Television, music, merchandise and remake rights

## Overview

A finished film now has four more rights to sell besides streaming:

- **Television (satellite):** one network shows the film in its market for a fixed fee.
- **Music:** one record label sells the soundtrack worldwide, for an advance and a royalty.
- **Merchandise:** one company sells products in the markets chosen, for an advance and a royalty.
- **Remake:** a studio of another language may film the story once, for a fixed fee.

The player can also buy the right to remake a foreign film and start that remake as a project. In every case the studio keeps its film, and the right returns when its term ends.

Rules: ADR 0013, rule version `t6-ancillary-1` (id 22). **Every number is provisional.** This completes the rights the GDD lists for T6.2.

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 010) | **Buyers and talks:** `ancillary_buyer`, `ancillary_talk`, `ancillary_offer`, `ancillary_offer_market`.<br>**Agreements:** `ancillary_grant`, `ancillary_market`, `ancillary_payment`.<br>**Results:** `ancillary_performance`, `ancillary_statement`, `tv_airing`.<br>**Remakes:** `remake_project`.<br>Triggers keep offers, signed agreements, payments, statements and showings from being changed, and refuse to sell the same right twice. |
| **World** | Two television networks per market, three record labels and three goods companies. Older saves receive them when they are opened. |
| **Ledger** | Accounts `4810`, `4820`, `4830`, `4840`, `4900`, `5900` and `5950`. |
| **Calendar** | `ancillary.turn`, `ancillary.lapse`, `ancillary.starts`, `ancillary.ends`, `ancillary.payment`, `ancillary.airing`, `ancillary.remake`, `ancillary.monthly`. |
| **Studio actions** | `offer_rights`, `accept_rights`, `decline_rights`, `start_remake`. NPC studios use the same actions. |
| **Productions** | A remake is a project that names its original. Its first draft and its audience benefit from the original, and it must be greenlit before the agreement ends. |
| **Cinemas** | A release plan that would open too close to a signed television showing is refused. A soundtrack released early makes a film better known. |
| **Other Rights page** | Your Films, Remakes to Buy, On Television, Buyers, Who Holds What; the offer, signing and remake dialogs. |
| **Other screens** | Next steps on Home, mail with **See Offer** and **Open Other Rights**, calendar names, an Other rights table on film profiles, three new kinds of business on the Companies page. |
| **Read models** | Public: `rights_buyers`, `rights_deals`, `movie_rights`, `rights_airings`, `remake_market`, `remake_studios`. The player's own only: `rights_films`, `rights_talks`, `rights_offers`, `rights_statements`, `rights_payments`. |
| **Bridge** | `get_rights_quote(args)`; the catalogue lists the terms of each right. |
| **Shared code** | `film_facts.h` holds what the streaming and the other rights both need to know about a film. `deals_page.gd` does the same for the two pages. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| Talks could outlast the start date on the table. | An agreed deal failed when it was signed. | A buyer's answer moves the start date forward when it has come too close. |
| Buyers judged a film that had not opened as if almost nobody would see it. | An early soundtrack sold for far too little. | They expect the audience that a film of its budget usually finds. |
| Remake fees followed admissions too steeply. | Most fees ended at the upper limit. | A lower rate and a lower limit. |
| A refusal gave no reason. | The player could not tell whether to wait or to change the offer. | Four different answers, from "does not fit our plans" to "this year's budget is spent". |
| The dialog did not say that a company needs a month after failed talks. | An offer was refused only after it was sent. | The warning appears in the dialog. |
| The next showing and the sales chart had no dates. | Incomplete text on the page. | Fixed, with a smoke check. |

## 3. Verification (2026-12-23)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| AR (the four rights), new | **14/14** | **14/14** |
| OT (streaming) | **15/15** | **15/15** |
| CR (career) | **28/28** | **28/28** |
| ST (studio) | **17/17** | **17/17** |
| RL (release) | **17/17** | **17/17** |
| PF (premium formats) | **12/12** | **12/12** |
| AW (awards) | **10/10** | **10/10** |
| Godot smoke | **64/64** | **64/64** |

- **Goldens:** created `13957e8ead199a7f`, one year `fc73a05315544f78`, identical on both.
- **Timing:** with the studio suite running alone, a day took 13 ms (95th percentile) on Windows and 21 ms on the Pixel 7. The slowest month took 0.61 s and 0.63 s, against a budget of 5 s.
- **Phone app:** run under `com.greenlight.game.t2smoke`, 56 s, screenshots at 2400 × 1080, then uninstalled.
- **Rival studios:** 40 new worlds were played to the first award season with and without this change. Films in cinemas averaged 5.4 in both.
- **Changed test inputs:** the award tests AW-005 and AW-008 need a world whose busiest market releases three films in its first season. They now start from seed 53 instead of 42.
- **Not run:** the T1 foundation suites and the timing benchmarks. This work does not change that code.

### Rights suite

| Test | Checks |
|---|---|
| AR-001 | Networks, labels and goods companies. Reopening adds nothing. |
| AR-002 | Length, age, sales and advance rules. |
| AR-003 | A schema 9 save upgrades in the middle of a release and sells its soundtrack. |
| AR-004 | Offers are refused for the wrong owner, film, buyer, market, language, date or royalty. |
| AR-005 | Three rounds, a final offer, refusal, lapse, withdrawal, the wait before asking again, and bids for a remake. |
| AR-006 | The same right is never sold twice, in the engine or by direct SQL. |
| AR-007 | Television waits for cinemas, repeats the film and pays a fixed fee. |
| AR-008 | A soundtrack announces its film. Royalties start above the advance. |
| AR-009 | Merchandise by market, a final statement, and the rights come back. |
| AR-010 | Remake rights are sold, bought, used by a greenlight, and end. |
| AR-011 | Read models: films, talks, sales, calendar, privacy. No hidden figures. |
| AR-012 | Daily steps, one long jump and a reopened save give the same world. |
| AR-013, AR-014 | Two worlds of NPC studios and buyers trade for 26 months. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-023 | Buyers, films on television and who holds what. What rivals paid stays private. |
| GD-T6-024 | The offer dialog fits for all four rights at 100% and 130% and quotes a range. A higher royalty lowers the advance. An offer without markets is refused. |
| GD-T6-025 | Asking for more brings a counter-offer. Signing it pays half of the advance. The music cannot be sold twice. |
| GD-T6-026 | A network shows the film and counts viewers. The label reports monthly sales. Both appear on the film's profile, with their dates. |
| GD-T6-027 | The player buys a remake and starts it. The project names its original. |
| GD-T6-028 | Mail and Home open the page, the calendar names every event, and everything fits at both sizes. |

## 4. Open items

See ADR 0013. The main one is approval of the numbers. Merchandise within a franchise was added in T6.3 (ADR 0014).
