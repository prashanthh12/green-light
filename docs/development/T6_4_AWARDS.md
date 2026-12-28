# T6.4 — Awards, festivals and the ceremony

## Overview

Films are now recognised outside the box office. Four kinds of edition run every year:

1. **National awards** in every market judge films released there in the year.
2. The **Meridian Screen Awards** judge films seen in two or more markets.
3. Three **festivals** (Lumen, Harbourlight, Silver Reel) give unreleased films their world premiere.
4. Every edition needs **entries**, which cost a fee. Awards also accept an optional **campaign**.

Nominees, festival lineups and winners are decided by the engine on calendar dates and **stored**. Winners receive **prize money**. The player watches a 2D ceremony that only replays the stored results.

Rules: ADR 0010, including its addendum, rule version `t6-awards-1` (id 19). The owner approved two points on 2026-12-17:
- juries read hidden quality;
- the entries, campaigns, festivals, prize money and international mechanism is built.

**Every weight, date, fee, campaign size, prize size and effect size is provisional.**

## 1. What was built

| Area | Delivered |
|---|---|
| **Schema** (migration 007, extended before its first commit) | **Award tables:**<br>• `award_body`: scope national, international or festival. Exactly one international body, with no market.<br>• `award_event`: reminder, entries close, nominations, festival opening and ceremony dates, checked in order.<br>• `award_category`: adds `grand_prize` and `jury_prize`.<br>• `award_entry`: one per edition and film. Holds the fee and campaign; immutable.<br>• `award_nomination`.<br>• `award_result`: adds `prize_minor` and `prize_currency_code`; immutable.<br><br>**Rebuilt tables:**<br>• `reputation_history`: adds the reasons `festival_selection` and `festival_prize`.<br>• `audience_snapshot`: adds source `festival`.<br><br>Upgrading a T5 save keeps reputation history and buzz (AW-001). |
| **Ledger** | New accounts `4400 Award prizes` (revenue) and `5500 Awards and festivals` (expense). |
| **Calendar** | Four events per edition:<br>• `awards.reminder`<br>• `awards.entries`: NPC entries are made here<br>• `awards.nominations`: nominees or festival lineup<br>• `awards.ceremony`<br><br>National awards run in January and February, the international awards in February and March, and the festivals in May, September and October. |
| **Entries and campaigns** | **Player:** enters films with the studio command `enter_award`, using the same path as every other studio action.<br>**NPC studios:** enter by the same rules.<br>**Fees:** priced in tickets.<br>**Campaign bonus:** saturates and never exceeds 3.0 jury points.<br>**Budget:** still counts for nothing. |
| **Festivals** | **Premiere rule:** no release before the festival, one festival per film.<br>**Lineup:** up to 8 films.<br>**Selection:** gives reputation, director popularity and buzz in every market, which release demand reads.<br>**Prizes:** Grand Prize and Jury Prize on closing night. |
| **International awards** | Films seen in two or more markets. Larger effects, applied in every market where the film played. |
| **Prize money** | **Paid to:** the producer, in its own currency.<br>**Journal:** posted as an entry and stored with the result.<br>**International:** prizes are doubled. |
| **Awards page** | Scope and market filters; dates, including entries close.<br>**Entry panel:** fee, rules, an optional campaign and **Enter**.<br>The player's entries; nominees, or the festival lineup.<br>After results are shown: prize and prize money. |
| **Ceremony** | National and international: five categories.<br>Festival closing night: Jury Prize, then Grand Prize. The lineup cards wrap on narrow screens. |
| **Home and mail** | "Entries for … close on …: N of your films qualify", with **Enter Films**.<br>Entry reminders and award mail carry **Open Awards**.<br>A festival that is not held mails only the studios that entered. |
| **Profiles** | Results read:<br>• awards: Winner or Nominee;<br>• festivals: Grand Prize, Jury Prize or Selected. |
| **Read models** | `award_editions`, `award_nominations`, `movie_awards`, `person_awards`, `award_entries`.<br>`award_entries` lists only the player's own entries.<br>No jury or final scores, quality or hidden attributes. |
| **Bridge** | `get_award_entry_options(award_event_id)`. `submit_studio_command` takes `award_event_id` and `movie_id`. |

## 2. Verification (Windows x86_64 MSVC, 2026-12-17)

| Suite | Result | Notes |
|---|---|---|
| AW (awards) | **10/10** | Rewritten for entries, festivals, the international awards and prizes. Details below. |
| CR (career) | **27/27** | New goldens: created `dfd0c8bd039e64c9`, one year `504e2bc0243680de`. CR-023 now counts each body's entry and nomination events. |
| RL (release) | **17/17** | RL-018 now counts only release-verdict reputation rows; festival selections add others. |
| ST (studio) | **17/17** | ST-017's fixture keeps the signed actor busy past pre-production, so the wait is really tested. |
| Godot smoke | **43/43** | Headless and windowed. Adds GD-T6-007 and GD-T6-008. |

### Awards suite

| Test | Checks |
|---|---|
| AW-001 | Bodies per scope; festivals in the largest markets; one open edition and one pending entries and nominations event each; reminders scheduled; dates; the campaign curve. Reopening adds nothing. A T5 save upgrades with its reputation history and buzz. Triggers reject unlinked award or festival rows and a second international body. |
| AW-002 | Full season, from creation to 20 March 2028 in about 27 s, covering eligibility, categories, effects and spoiler-free mail (details below). |
| AW-003 | Winners, prizes, nominations and entries cannot be changed or deleted. Replaying all four events of an award and of a festival changes nothing: no second prize, fee, entry, reputation change or buzz. |
| AW-004 | Month steps and one jump give identical worlds and identical first seasons, including entries, fees and campaigns. |
| AW-005 | Budget and campaigns (details below). |
| AW-006 | An edition with too few entered films is skipped. The "not held" mail goes only where it should. |
| AW-007 | Read models: no leaks; scope, status and market filters; the international row reads `ALL`. A festival lineup is one row per film, with its prize. A winner's profile shows the Grand Prize and prize money. `award_entries` shows the player's own entries only. |
| AW-008 | The player's entry path: the reminder mail, the options, and the rejections (rival's film, unknown film, festival campaign, duplicate, after the deadline). Fees and campaign are paid from cash, one journal entry each. Films not entered are not judged. |
| AW-009 | Festivals: NPC submissions, no campaigns, the submission window, the premiere rule, buzz and director popularity in the host market for winners. |
| AW-010 | International winners gain popularity in several markets. Prizes match category and scope and are paid in the producer's currency. Ledger: account 4400 equals the stored prizes and 5500 equals fees plus campaigns, per studio and currency. Every journal entry balances. |

**AW-002, the full season (MVP world):**
- Six award bodies held their 2027 awards, and four festival editions were held overall.
- 166 entries, 24 of them with campaigns; 210 award nominations and 24 lineup places.
- 49 distinct films were nominated, and 16 studios won.
- The first year was thin: 2 of 5 national awards and 1 of 3 festivals were held in 2026.
- Also checked:
  - only entered films are judged, under the studio that entered them;
  - every eligibility rule holds per scope;
  - both festival prizes go to different films from one lineup;
  - reputation changes by scope and category;
  - buzz is recorded in every market;
  - ceremony mail does not name the winners.

**AW-005, budget and campaigns:**
- Two careers hand the busiest market's 2026 films to the player.
- One career has 10× budgets and a campaign of exactly the half-saturation amount on one film.
- Every shared jury score is identical, except the campaigned film's, which is exactly +1.5 points.
- Award-day timing: the nominations minute took 25.5 ms and the ceremony minute 7.3 ms.

### Godot smoke (T6)

| Check | What it proves |
|---|---|
| GD-T6-001 | National awards in every market, the international awards and three festivals take entries. No jury scores. |
| GD-T6-007 | The player enters a film from the Awards page with a campaign. The entry is listed and fee plus campaign leave the cash exactly. Since T7.14 also: what the page says about the entered film is a readable line. |
| GD-T6-002 | A national ceremony on the calendar: five categories, one stored winner each. |
| GD-T6-003 | The page shows the nominees and hides results until watched. |
| GD-T6-004 | The ceremony reveals the stored winners. **Next**, **Skip** and **Watch again** never reroll them. |
| GD-T6-005 | Film and talent profiles list nominations and wins, public facts only. |
| GD-T6-006 | Award mail links to the edition without naming winners. The page and the show fit at 130%. |
| GD-T6-008 | A festival lineup (3 to 8 films) and its closing night: Jury Prize, then Grand Prize, revealing the stored winners. Prize money is shown for both. The international awards span all markets. |

Windowed screenshots were reviewed: the entry panel, festival closing night, festival results and the festival page.

### Android (Pixel 7, ARM64, 2026-12-17)

The library and the four test binaries build with NDK 28.1, and `run_native_tests.ps1` runs `greenlight_awards_tests`.

| Suite | Result | Notes |
|---|---|---|
| AW | **10/10** | **Same world as Windows:** every edition's entries and status are identical, as are 53 prizes (10 international) and 190 fee and campaign payments.<br>**Speed:** the two seasons took 11.9 s. The SLV award day took 4.48 ms for nominations and 2.43 ms for the ceremony. |
| CR | **27/27** | Goldens `dfd0c8bd039e64c9` / `504e2bc0243680de`, identical to Windows. |
| RL | **17/17** | Same worlds as Windows: seed 7 11/7, seed 99 72/46, seed 31337 62/42. |
| ST | **17/17** | |
| Smoke APK (`com.greenlight.game.t2smoke`) | **43/43** | 21.9 s. The first launch after installing took 77 s while the app warmed up. |

The phone screenshots were reviewed: the entry panel, the festival closing night and the festival page with prize money.

## 3. Open decisions (owner approval needed)

1. **Provisional numbers:** all award and festival weights, dates, thresholds, fees, campaign sizes, prize sizes and effect sizes.
2. **Box office:** a bump for award winners still in cinemas is not built. Festival buzz before a release is built.
3. **Withdrawing entries:** whether entries may be withdrawn before the deadline. They are currently final.
4. **Carried over:** the real theatrical settlement policy. The split remains TEST-ONLY, and the 70%/50% splits are not implemented.

## 4. Reproduction

```
cd engine/tests/awards && python -m SCons -Q -j8 && cd ../../..
builds/tests/greenlight_awards_tests.exe                  # "" AW-005 runs one test
<godot console> --headless --path game -- --career-smoke  # 43 checks; add --career-shots=<dir> windowed
cd engine/benchmarks && python -m SCons -Q platform=android -j8 && cd ../..
powershell -File tools/android/run_native_tests.ps1 -SkipExpensiveBenchmarks
```
