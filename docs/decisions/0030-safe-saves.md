# ADR 0030 — Safe saves: earlier versions, plain words, and what happens on a full disk (provisional)

- **Status:** Accepted for development. How many versions are kept, how often, and how much room they may take are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-26
- **Where:** `engine/src/application/career/save_copies.{h,cpp}`, `career_service.{h,cpp}`, `career_runtime.{h,cpp}`, `engine/src/persistence/sqlite/sqlite_trouble.h`, `engine/src/core/platform/file_sync.h`. No migration.
- **Asked for by:** the roadmap, "Test recovery from disk full/interruption, invalid imports, migrations, duplicate commands and cancellation".

## Context

A career can last for months of real time, and it is one file on one device. Before this step the game was tried with a disk that fails on purpose:

| What happened | Before T7.5 |
|---|---|
| The disk is full while time runs (40 tries) | Nothing was lost. The player read "database or disk is full". |
| The power fails at any write (60 tries) | Nothing was lost. |
| A few bytes of the save change (60 tries) | 35 careers could not be opened, with messages like "malformed database schema". The other 25 opened and **went on without anybody noticing**. |
| A good copy is imported over a damaged career | **Refused**, because the damaged one could not be copied first. |
| The player wants to go back, or to delete a career | Not possible. |

So writing was already safe. Missing were a second copy, noticing damage, and a way back.

## Decision

### The game keeps earlier versions by itself

| Rule | Provisional value |
|---|---|
| When | when a career is opened, and then every 30 minutes of play, if something has changed |
| How many | the last 3 made while playing; 2 of each other kind; 1 damaged file |
| Room | at most 1 GB for each kind, but the newest always stays |
| Not made | when less than 300 MB would be left on the device |

- **Other kinds:** before the game brings an older save up to date, before an import takes a career's place, and before going back.
- **Each copy is checked before it counts:** every page, every reference, the tables, the books and the events, exactly as for a file that is imported. A damaged career therefore never pushes out a good copy, and damage is found while there still is one.
- **The player does not wait.** A thread of its own does it, from one moment of the career. It works in small steps, sends each step to the disk and then rests as long as the step took. Closing gives up a copy at once and leaves nothing behind.
- **The newest is always the last one made**, also when the clock of the device was set back: a new version never gets an earlier time than the ones that are there (added 2026-12-27).
- They are kept beside the career, in `backups/`. **They do not help when the whole device is lost.** For that there is still Export Save.

### A career's file is never written over

Going back and importing work in two steps: the present file is moved aside, then the new one, complete and checked, takes its place. If the game ends in between, the next start finishes the work. That also works when the present file is damaged.

### Deleting

- A career can be deleted with all its versions, and a single version too. The game asks first, and says how much room it frees.
- The career's file is moved away first. If another program uses it, nothing is deleted. If the game ends on the way, the next start goes on.

### Plain words

- The database layer remembers the first trouble with the disk or the file. The game gets one of four codes: `disk_full`, `disk_error`, `save_damaged`, `write_protected`. What the database itself said goes to the log.
- These four have a window of their own, which says what is safe and what to do. Ordinary refusals stay short notices.
- Home warns when less than 200 MB is left.

### What a start of the game clears away

Half-written files older than an hour, in folders that are named like a career. Everything else in the folder of careers is left alone.

## What it cannot do

- **Some damage cannot be found.** If a few bytes change a plain value into another possible value, or lie in unused room, every check says the save is whole. In the last test this was so for 11 of 40 damaged saves. SQLite can keep a checksum for every page, but only with an extension the game does not have, and only in files laid out for it.
- **It cannot repair a save.** It goes back to an earlier one.
- What was played after the last kept version is lost when a save is damaged: usually up to half an hour of play, more when the device was full.

## Alternatives

| Idea | Why not |
|---|---|
| Copy the file with the system | A running career has a second file with the newest data. A plain copy can miss it. |
| Copy at every month or year of the game | A career may play a year in four seconds. Real time is what the player would lose. |
| Only the short check of SQLite | It missed three of the four damaged saves that were still open. |
| Ask before each copy | Nobody wants to be asked, and everybody wants to have one. |
| Cloud saves | The game needs no server. It stays a proposed later feature. |

## Consequences

- A career needs three or four times its size on the device as a rule. With every kind at its most there are ten versions, and never more than 1 GB of one kind unless a single version is larger than that.
- A save of 1.2 GB (a world of more than a hundred years) is copied and checked in 69 seconds. Meanwhile a day of play takes about as long as without a copy (in the middle 96 ms and 89), and the longest wait was 4.1 seconds, without a copy 3.2. Before the copy was made gentle it was 15.
- Going back takes 47 seconds for such a save, because it is checked again. Usual careers are far smaller.
