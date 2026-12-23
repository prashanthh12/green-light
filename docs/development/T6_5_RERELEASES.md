# T6.5 — Re-releases and the back catalogue

## Overview

A film no longer ends with its first run. A studio can now:

- **Bring a film back to cinemas:** for an anniversary, before a sequel, after an award, or in a market that has never seen it.
- **Order a new edition:** a restored print, a director's cut or a dubbed version. Finished films can also get premium masters.
- **Plan a marathon** of two to four films of one series.
- **Answer distributors** who ask for an old film and advance the money for prints and posters.
- **Look up records:** every run of a film, its lifetime total, and the all-time list of each market.

Every return is a run of its own. The first run keeps its figures and its verdict, and the lifetime total is always the sum of the runs. Rival studios bring films back by the same rules.

Rules: ADR 0015, rule version `t6-rereleases-1` (id 24). **Every number is provisional.** Settlement still uses the test-only policy.

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 012) | **Runs:** kind, marathon and print rating on `release_run`; interest on `release_market`; `rerelease_reason`; the view `movie_market_run`.<br>**Editions:** `edition_job` and new editions of `movie_version`.<br>**Others:** `marathon`, `rerelease_proposal`, `viral_moment`.<br>Triggers keep finished runs, answered proposals and versions from being changed. |
| **Shared engine** | Returns use the booking, cinema, daily market and settlement code of first runs. Verdict, reputation, awards and franchise standing look at first runs only. |
| **Ledger** | Account `5650` for editions. Prints and posters are booked as marketing of the run. |
| **Calendar** | A monthly look at old films, finished editions, and proposals that run out. |
| **Studio actions** | Plan a return or a marathon, order an edition, accept or decline a proposal. Withdrawing a release and advertising now also work for returns. NPC studios use the same actions. |
| **Other rights** | Interest falls while a film can be watched at home. A sold streaming premiere still keeps the film out of cinemas. |
| **Premium formats** | Masters for finished films. This closes open item 5 of ADR 0011. |
| **Back Catalogue page** | Your Films, Proposals, Back in Cinemas, All-Time Records; dialogs to bring a film back, plan a marathon and order an edition. |
| **Other screens** | New or return in the weekly chart and the release calendar; every run and the lifetime total on a film's profile; mail, calendar names and next steps on Home. |
| **Lists** | A list that is too narrow for all its columns now leaves out the least important ones. |
| **Read models** | `library`, `movie_runs`, `movie_lifetime`, `all_time`, `rereleases`, `rerelease_reasons`, `rerelease_proposals`, `edition_jobs`, `viral_moments`. |
| **Bridge** | `get_rerelease_outlook({movie_id, version_id, release_at, movies})` and `get_edition_options(movie_id)`; the catalogue lists the limits. |

## 2. Faults found while building, and fixed

| Fault | Effect | Fix |
|---|---|---|
| Two proposals for one studio in the same month broke a rule of the inbox. | Time could not go on. | One letter a month, with all proposals in it. |
| Films from before the career had no production plan. | A return of such a film could not be withdrawn or advertised. | Both now read the film's own record. |
| Prints cost the same however few people were expected. | A small studio would have paid N$ 1.14 million to show a film to 16,000 people. | The cost follows the expected audience, up to the old amount. The dialog says when a loss is likely. |
| Premium masters needed a restored print only for films older than 25 years, but worlds begin with only 25 years of history. | Hardly any film needed one. | The limit is 20 years. |
| A film's profile did not open a second time after it had been closed in an unusual way. | Nothing happened on a click. | A closed profile always starts afresh. |
| The page showed how audiences would rate a director's cut before anyone had seen it. | It gave the answer away. | The engine no longer reports that figure. |
| Ten older lists on nine pages were wider than their panel, two of them at normal size. | They had to be scrolled sideways. | Spare columns are left out. A check now covers every page at 100% and 130%, for lists that are too wide and for figures that are cut. |
| A list asked the database again at every step of a page's layout, up to twenty times. | Pages opened more slowly than they had to. | It asks once and only redraws. |

## 3. Verification (2026-12-23)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| RR (re-releases), new | **14/14** | **14/14** |
| FR (franchises) | **14/14** | **14/14** |
| AR (the other four rights) | **14/14** | **14/14** |
| OT (streaming) | **15/15** | **15/15** |
| CR (career) | **28/28** | **28/28** |
| ST (studio) | **17/17** | **17/17** |
| RL (release) | **17/17** | **17/17** |
| PF (premium formats) | **12/12** | **12/12** |
| AW (awards) | **10/10** | **10/10** |
| Godot smoke | **77/77** | **77/77** |

- **Goldens:** created `7da5d59b6e86d81e`, one year `30c0aaee0b72a5f6`. Identical on both.
- **Timing:** with the studio suite running alone, a day took 15.6 ms (95th percentile) on Windows and 16.2 ms on the Pixel 7. The slowest month took 0.75 s and 0.62 s, against a budget of 5 s.
- **Phone app:** run under `com.greenlight.game.t2smoke`, 92 s, screenshots at 2400 × 1080, then uninstalled.
- **Phone, second run:** AW-005 and AW-008 failed in the full run on the phone, as on Windows, because of their test setup (next point). They passed there after the correction. RR-007 and RR-011 were repeated with them, because the engine had stopped reporting the opinion of a director's cut. The other phone results are from the build before that change, which touches one read model only.
- **Changed test inputs:**
  - AW-005 and AW-008 used the very first season, which often has too few films. They now use 2027, the first full season.
  - AW-005 also accepts that a campaign pushes another nominee out, but only if the campaigned film took the place.
  - Tests that counted releases now count first runs only.
  - A finished film can now get premium masters, so PF-008 checks that instead of a refusal.
- **Not run:** the T1 foundation suites and the timing benchmarks. This work does not change that code.

### Re-release suite

| Test | Checks |
|---|---|
| RR-001 | Nothing returns on the first day. Reopening adds nothing. |
| RR-002 | Rules for memories, prints, curiosity, partners and opening days. |
| RR-003 | A schema 11 save upgrades with every run and version kept. |
| RR-004 | Why people come again: reasons that add up. |
| RR-005 | Planning a return: checks, money set aside, withdrawal, refusals. |
| RR-006 | A return is its own run. The first one never changes, and the lifetime total is the sum. |
| RR-007 | Restored prints, dubs, director's cuts and premium masters of old films. |
| RR-008 | A marathon: one plan, separate runs, withdrawn together. |
| RR-009 | Distributors propose returns and get their advance back out of the receipts. |
| RR-010 | Returning while a platform streams the film. |
| RR-011 | Read models, and what rivals keep to themselves. |
| RR-012 | Daily steps, one long jump and a reopened save give the same world. |
| RR-013, RR-014 | Two worlds of NPC studios bring old films back for 42 months. |

### New smoke checks

| Check | Covers |
|---|---|
| GD-T6-037 | The page lists the studio's films. One that just left cinemas has to rest; another shows who would come again, with reasons that add up. |
| GD-T6-038 | A director's cut costs what the dialog shows and arrives as a longer version beside the first. |
| GD-T6-039 | A return is planned in the dialog. Exactly the cost it names is set aside, and the film can be advertised again. |
| GD-T6-040 | The first run is untouched, the lifetime total is the sum, and page and profile show both. |
| GD-T6-041 | Mail opens the page, the calendar names every event, and no list on any page scrolls sideways at either size. |

## 4. Open items

See ADR 0015. The main ones are approval of the numbers and the repayment order of an advance.
