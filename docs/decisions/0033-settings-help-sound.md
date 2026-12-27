# ADR 0033 — Settings, help, first steps, sound, and a game for every hand and eye (provisional)

- **Status:** Accepted for development. The volumes the game starts with, the sounds themselves, the words of the help and the eight first steps are **provisional** and wait for the owner's approval.
- **Date:** 2026-12-26
- **Where:** `game/scripts/career/settings_dialog.gd`, `help_dialog.gd`, `help_topics.gd`, `first_steps.gd`, `ui_settings.gd`; `game/components/sounds.gd`, `spoken_names.gd`; `game/scripts/app_root.gd`. No change to the engine, no migration.
- **Asked for by:** the roadmap, "Finish responsive desktop and mobile landscape presentation, accessibility, audio controls, live counters, award reveals, help/tutorial and settings".

## Context

After T7.7 the game had nineteen pages and hundreds of rules, and explained them only in small notes. Settings had three switches and could only be opened from the main menu. Only award nights had a sound. On the Pixel 7 the camera hole covered part of the menu, and the back gesture ended the game.

## Decision

### Settings belong to the device

- One window, the same from the main menu and inside a career: Display, Sound, Playing.
- Everything works at once and is kept in `user://settings.cfg`. Nothing of it is in a career, so a save that moves to another device does not bring them along.
- The switch for award nights that existed before became a volume. Who had switched it off keeps the silence.

### Help is a text for each page

- Every page of the headquarters has a topic, and its question mark opens it. Ten more topics explain how the game works, the words it uses, and the keys.
- **No provisional numbers in the help.** They would be wrong after the next balancing. The pages show the real ones. The limit of 5% for film shares is there, because the owner decided it.
- The help says when something is a guess, and never tells hidden quality.

### First steps are read from the career

- A card on Home leads through the first film in eight steps, each with a sentence or two and a button to the right page.
- It is worked out from the films of the studio, not stored. So it is right after loading an older save, and after somebody has gone ahead without looking at it.
- It forces nothing, gives no reward, and can be hidden. It ends when the first film has finished its run.

### Sounds are made by the game

- Five short sounds and a drum roll are calculated once, in the background, when the game starts. There are no audio files and no licences.
- Three groups with a volume each: buttons, mail and warnings, award nights and showcases. And one for everything.
- **There is no music.** It needs a composer or a licence, which is the owner's decision.

### For every hand and eye

| For | Rule |
|---|---|
| Keyboard | Every page can be used without a mouse. Ctrl+1 to Ctrl+5 move time. They need Ctrl on purpose: a step of time cannot be undone. |
| Screen readers | Every field, choice, table and picture button has a name. Fields take it from the label beside them, so new pages have it too. |
| Contrast | Text on pages, cards and windows reaches 4.5 to 1 (WCAG 2.2). A check measures it. |
| Phones | Pages stay clear of the camera hole on either side; pictures go under it. A page never opens the phone's keyboard by itself: it would cover the page. |
| Back gesture, Esc | One step back: close the window, stop time, go Home. On Home the gesture asks before it leaves the career. |

## What it cannot do

- **Screen readers were not tried with a person who uses one.** The names are there; whether the order makes sense in daily use is open. Godot's support for screen readers is young, and on phones it may be missing.
- **Charts are read by name only.** Their figures are in the tables beside them.
- The help is in English only, as is the game.

## Options that were not chosen

- **A tutorial that locks the game** until each step is done. It has to be sat through by everybody, and breaks when a rule changes.
- **Help from a file on the internet.** The game works without a connection and sends nothing.
- **Single letters as keys for time.** One slip would cost a month.
- **A theme with stronger contrast.** The palette is decided, and it passes.
