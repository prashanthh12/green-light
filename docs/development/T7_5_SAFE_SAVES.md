# T7.5 — Safe saves

## Overview

A career must never be lost: not through a full disk, not through a power cut, and not through a broken file. The roadmap asked for these tests. The first step was to try what the game did, with a disk that fails on purpose.

- **Writing was already safe.** In 40 runs with a full disk and 60 power cuts nothing was lost.
- **Broken files were the real gap.** Of 60 saves with a few changed bytes, 35 could not be opened and there was no way back. The other 25 opened, and the game went on without noticing anything.

The rules and their reasons are in ADR 0030. The numbers in it are **provisional**.

## 1. What was built

| Part | What it does |
|---|---|
| **Earlier versions** | The game copies a career when it is opened, and every half hour of play. It keeps the last three, and one from before an update, an import or a way back. |
| **Checked copies** | Each copy goes through the same checks as an imported file. Damage is noticed while a good version is still there, and never pushes one out. |
| **Going back** | Load Career › Earlier Versions lists them with the date in the game, why and when they were kept, and their size. The version there was is kept too. |
| **Damaged careers** | They stay in the list with their name. A window leads to their earlier versions. A saved file can be imported over them, which was refused before. |
| **Deleting** | A career with all its versions, or one version. The game asks first and says how much room it frees. |
| **Plain words** | "There is no room left on this device, so this could not be saved. Everything that was saved before is safe." Before it was "database or disk is full". |
| **Little room** | Home warns below 200 MB, and says when no earlier version can be kept. |
| **After a crash** | The next start finishes what was interrupted, and clears away what was left half written. |

## 2. Found on the way

- **The short check of the database is not enough.** It missed three of the four damaged saves that could still be opened. The copies now get the full one.
- **A large copy stopped the game.** With a save of 1.2 GB one day of play waited 15 seconds for the disk. The copy now works in small steps and rests in between; the longest wait is 4 seconds, and 3 without any copy.
- **The clean-up went too far.** The first version also looked into folders that the game had not made. A test found it. Now only folders named like a career are touched.
- **Deleting and importing again.** If deleting was interrupted and the same career was then imported, the next start would have deleted the new one. This was found by reading, and has a test now.
- **An old log beside a new save.** After a crash the log of the old version could stay beside the new one, and the database would have mixed them. It is now removed first (SV-005).
- **A saved file that was write-protected** could be imported, but not played. Now it can (SV-006).
- **The phone made another world than Windows.** This was older than this step: it most likely came with the crew (T6.10), and was never seen because the phone had not run since T6.6. In a few places two random numbers were drawn inside one calculation, and there each compiler may choose its own order. So some crew members had other birth dates, and the worlds drifted apart. No save was harmed. All five such places now draw one number after the other, in the order Windows always had, so worlds on Windows are what they were. Four worlds over 420 days and a large one over 120 days are the same on both devices, compared every five or ten days.
- **A false "disk full" on the phone.** A large world that was a hundred years old could not go on there, with 7 GB of free storage. The game keeps up to 64 MB in memory for taking a step back, and SQLite moves more than that to a temporary file. On Android it cuts the size of one write to 17 bits, so of 64 MB nothing was written, and that was taken for a full disk. This was in the game since T6.9. The block is smaller now everywhere but on Windows, and temporary files have a folder of their own, because apps on older phones have none (SV-017).
- **Home was 8 pixels too wide** at the text size of 130%, for a studio without films and with ten-digit amounts in rupees. This was older than this step.

## 3. How failures are made

`engine/tests/support/fault_disk.h` is a disk for tests that fails on purpose:

- it has only so much room;
- the power fails at the n-th write, and everything that had not reached the disk may be lost, in part or as a whole;
- a chosen write fails.

SV-012 starts the test program a second time and kills it from inside while a world runs.

## 4. Verification (2026-12-26)

| Suite | Windows x86_64 | Pixel 7 (ARM64) |
|---|---|---|
| SV (safe saves), new | **17/17** | **17/17** |
| All other career suites | **289/289** | **289/289** |
| T1 foundation suites | **187/187** | **187/187** |
| Godot smoke, seeds 5, 7, 11, 3, 21 and 1 | **131/131** each | **131/131** (seed 5) |
| SV with the address sanitizer | **17/17**, nothing reported | - |

- **No migration**, and the same goldens (CR-025): the worlds are what they were.
- **Pages** were looked at on pictures at 100% and 130%.
- **Pixel 7:** 306 career tests in 23 minutes, five programs at a time; the page checks in 296 seconds with 519 pictures. The worlds are the same as on Windows.
- **Career suite with the address sanitizer:** 31 of 32 passed and nothing was reported. CR-027 only missed its time limit, because the checker makes the game many times slower.

What the tests met in one run:

| Failure | Times | Result |
|---|---|---|
| Disk full while time runs | 8 of 24 runs stopped | nothing lost, and the same world once there was room |
| Disk full while a career was made, saved to a file, copied, exchanged or updated | 47 of 63 tries stopped | the old file or the new one, never something in between, and nothing left behind |
| Power cut while time runs | 32 | nothing lost that the player was told is saved |
| Power cut while a save was updated, exchanged or made | 30 | every career in the list opens |
| Game killed | 6 | goes on where it was |
| Damaged saves | 40 | 25 did not open, 4 were found by the copy, 11 changed so little that no check can tell |

### New tests

| Test | Checks |
|---|---|
| SV-001 | A career is copied when it is opened and while it is played, and only when something has changed. |
| SV-002 | Copies made while the world runs are whole, and each is the world of one moment. |
| SV-003 | How many copies stay, how much room they take, and names that are refused. |
| SV-004 | Going back to an earlier version, and forward again. |
| SV-005 | A game that ends while a version is exchanged loses nothing. |
| SV-006 | A damaged or missing career comes back from a copy or a saved file. |
| SV-007 | Deleting a career takes everything of it and nothing else. |
| SV-008 | A full disk while time runs: plain words, nothing lost, the same world afterwards. |
| SV-009 | A full disk while a career is made, saved, copied, exchanged or updated. |
| SV-010 | A power cut at any write loses nothing the player was told is saved. |
| SV-011 | A power cut while a save is updated, exchanged or made. |
| SV-012 | A game that is killed goes on where it was. |
| SV-013 | Saves with damaged bytes: noticed, never a crash, and the good copy stays. |
| SV-014 | What an interrupted game left half written is cleared away, and nothing else. |
| SV-015 | The game's jobs: going back, deleting, codes for the pages, room on the device. |
| SV-016 | Closing does not wait for a copy, and the copy from before an update works. |
| SV-017 | A step larger than the memory for taking it back is done, or taken back, as a whole. |
| SV-018 | A clock that was set back does not make a new version the oldest (added in T7.10). |
| GD-T7-021 | The game keeps an earlier version by itself. |
| GD-T7-022 | Home warns when little room is left or the save is damaged. |
| GD-T7-023 | Load Career goes back to an earlier version and keeps the one there was. |
| GD-T7-024 | A damaged save is said to be damaged, and its earlier versions are one press away. |
| GD-T7-025 | A full device is explained in a window of its own, and an ordinary refusal is not. |
| GD-T7-026 | A version or a whole career can be deleted, after a question. |

Repeated commands are tested in SV-008 and SV-010 and in CR-016, and a cancelled one in CR-026.

`--career-part=saves` runs the page checks of this step alone.

## 5. For the owner to decide

- The numbers of ADR 0030: how often a version is kept, how many, and how much room they may take.
- Whether careers should be saved to a cloud some day.
