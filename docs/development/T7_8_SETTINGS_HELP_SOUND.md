# T7.8 — Settings, help, first steps and sound

## Overview

The game can now explain itself. This step adds what a new player needs and what makes the game comfortable: a help text for every page, a guide through the first film, one window for all settings, soft sounds with volumes, keys, and pages that stay clear of a phone's camera.

The reasons are in ADR 0033. The starting volumes, the sounds and the words are **provisional**. The engine and the saves did not change (schema 24).

## 1. What was built

| Part | What it does |
|---|---|
| **Settings** | Text size, full screen, reduce motion; sound with four volumes; pause on mail; first steps. Opens from the main menu and from every page. |
| **Help** | 29 topics: one for each of the 19 pages, and 10 about how things work. The question mark at the top right opens the one for the page. A search finds words. |
| **First steps** | A card on Home with eight steps, from "Start a film" to "Result". Its button opens the right page and the right film. |
| **Sound** | A click for buttons, a tone for mail, another for a decision, a low one for warnings. Award nights and showcases keep theirs. |
| **Keys** | F1 help, F10 settings, F11 full screen, Esc back, Ctrl+1 to Ctrl+5 for time, Ctrl+Page Up and Down for pages, Ctrl+F to search. |
| **Back gesture** | On a phone it closes a window, stops time or goes Home. On Home it asks before it leaves the career. Before, it ended the game. |
| **Camera hole** | Pages move in from the side where the hole is, and follow when the phone is turned round. |
| **Names for screen readers** | Every field, choice, table and picture button has one. |
| **Pause on mail** | Is remembered now. Before, it was on again after each start. |

## 2. Found on the way

- **The camera hole covered part of the menu on the Pixel 7.** It takes 136 of the 2,400 dots at one side. No picture showed it, because the phone leaves the hole out of its pictures.
- **42 controls had no name** for screen readers: most lists, choices and search fields.
- **The two shows made their sounds twice** each time a career was opened. All sounds are now made once, beside everything else, when the game starts. Made only when needed, the first one would have held up Windows for up to 0.08 seconds, and a phone for longer.

## 3. Checks

| Check | What it tries |
|---|---|
| GD-T7-033 | Settings opens from the main menu, fits at 100% and 130%, and every change works at once and is kept |
| GD-T7-034 | Buttons, warnings and shows have sounds with a volume each, which can be switched off |
| GD-T7-035 | Help has a topic for every page, opens the right one, finds words, and fits |
| GD-T7-036 | First steps follow the first film from the idea to the result, lead to the right page, and can be hidden |
| GD-T7-037 | Keys for time, pages, search, help and settings; back closes a window, leads home, and asks before it leaves |
| GD-T7-038 | Every control on every page has a name, and text reaches 4.5 to 1 |
| GD-T7-039 | Every page keeps clear of a camera hole on either side, at 100% and 130% |

## 4. Results

**Windows, 2026-12-26:** 144 of 144 page checks in each of the worlds 5, 7, 11, 3, 21 and 1. The seven checks above are new; the 137 from before still pass.

- The new parts cost no time that can be measured: one part of the checks took 8.0 seconds before and 7.7 after, twice each, in turns.
- The engine did not change, so its own 326 career tests were not run again.

**Pixel 7, 2026-12-26:** 143 of 144 page checks, twice, with the same one left. All seven new checks pass, and Help, the first steps and the award night keep clear of the camera hole.

- The one left was the old check GD-T6-006. It asked whether the award night is as large as the window. Since this phase the night's picture still fills the window, but its content stops beside the camera hole. The check now asks for exactly that.
- **The corrected check has run on Windows only.** On the phone it is due with the next phase.
- **The phone's own back gesture has not been tried.** The key it sends was checked on Windows.

## 5. Not done

- **Music.** It needs a composer or a licence.
- **A test with somebody who uses a screen reader.** The names are there, but nobody has tried them in daily use.
- **Sounds were checked by their figures** (which one plays, how loud, on which group). Whether they are pleasant is for the owner to hear.

