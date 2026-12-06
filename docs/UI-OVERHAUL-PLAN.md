# UI overhaul: plan

Status: **stage 1 (this plan) written 6 Dec 2026, waiting for the owner's approval. No app code has been changed.**

Goal: every app and shell screen looks like it belongs to one system, the Settings look the owner already likes (cards, rows, flat Adwaita dark, solid surfaces), in the order the owner chose: **first the apps still in the old look, then the home screen, dock, lock screen, control centre, notifications and app switcher.** Every feature and setting that exists today stays.

## What's wrong today

Screenshots are from the PC desktop, headless, 720x1280, made by `docs/mockups/ui-overhaul/shots.sh` and `shell-shots.sh` into [`mockups/ui-overhaul/today/`](mockups/ui-overhaul/today/) (contact sheets `sheet-a.png` to `sheet-g.png`; the full-size shots go to `today-raw/`, which is not in git because each is 3 MB; `sheets-today.sh` rebuilds the sheets). The PC has no camera, no browser engine, no R3lay account and no pictures, so Camera, Browser, R3lay and Gallery were only seen in their empty states. How their real screens look has to be checked on the phone.

Three generations of look sit side by side:

| Look | Apps |
|---|---|
| **New** (own top bar, cards, rows) | Settings, Files, Family |
| **Old** (no title, loose buttons and plain text, each app its own colours and radii) | Calculator, Clock, Gallery, Camera, Music, Weather, R3lay (not set up), Task Manager, LiteConnekt, LiteSuite, Blocksmith, Browser |
| **Own art** (games) | Snake, Brickfit, Stackfall, Melon Knife, Traffic Racer |

What an eye sees on the old ones:

1. **No titles.** Since 27 Nov most apps have no header bar, so Clock, Gallery, Music and Weather open on a bare screen. Only the content says where you are.
2. **Loose controls.** Music's top row is four plain words (Library, Online, Mic test, Refresh) and its Previous/Play/Next are wide pills. Weather has "London / Change / Refresh" as plain text. Clock has a big blue pill at the bottom and tabs under it.
3. **Cards that don't match.** Weather's and Task Manager's cards are a different grey and radius from Settings' (`#323237`, radius 28).
4. **Blocksmith is a landscape layout squeezed into portrait.** The toolbar is cut off ("Bl..."), the stage and the palette fight for width.
5. **Browser's bar** is the shell's 92 px header with small icons and a cramped address field.
6. **Empty states** are one line of small grey text, in different places on each screen.
7. **Shell:** the dock's icons sit straight on the wallpaper; the pulled-down panel is only lightly dimmed, so the home screen's icon names read through behind the tiles (and the brightness slider's label is clipped); the app switcher shows a single card.

What is already fine and stays: the home screen, the lock screen, the apps menu, the games' own art, the first-run setup.

## Choices the owner made (6 Dec 2026)

| Question | Choice |
|---|---|
| Top of every app | **A centred title** (back button left when there's somewhere to go up to, one accent action word right). This changes Settings, Files and Family too, which have the title on the left today. |
| Games | **Left alone.** No game menu is touched; only the non-game apps are overhauled. |
| Dock | **Floating rounded card** with the page dots above it. |
| Pull-down panel | **Stays see-through** (same layout as now, tidier tiles), not a solid sheet. |

Defaults taken without asking (say if you disagree): Blocksmith is re-laid for portrait; the apps menu gets a search field (a new small feature); everything keeps working in the light style and the six accents.

## The design

Mockups are drawn on the PC with the phone's own font, gfx and theme code, with sample data, by [`mockups/ui-overhaul/render.py`](mockups/ui-overhaul/render.py) (`mock.c`). App icons are cut from a real home screen screenshot and the switcher's cards are real screenshots. The "centred title" is in every app mockup.

![Apps: Calculator, Clock, Gallery, Camera](mockups/ui-overhaul/new/sheet-apps-1.png)
![Apps: Music, Weather, Task Manager, Browser](mockups/ui-overhaul/new/sheet-apps-2.png)
![Apps: Blocksmith, LiteSuite, LiteConnekt, Clock in light](mockups/ui-overhaul/new/sheet-apps-3.png)
![Shell: home, apps menu, lock screen, control centre](mockups/ui-overhaul/new/sheet-shell-1.png)
![Shell: app switcher, control centre in light](mockups/ui-overhaul/new/sheet-shell-2.png)

Single screens at full size, and the sheets, are in [`mockups/ui-overhaul/new/`](mockups/ui-overhaul/new/). To redraw them: `python3 docs/mockups/ui-overhaul/render.py` then `bash docs/mockups/ui-overhaul/sheets-new.sh` (WSL, after the build and the two `shots` scripts).

### The shared look

The kit is Settings' (`apps/settings/ui.c`): top bar 112 px, cards radius 28 on `#323237` (white on `#f0f0f3` in light), 96 px rows with dividers, switches, accent action text, a 72 px pill segmented control (tabs), 26 px captions and footnotes. New for this overhaul, all in the same kit:

| New part | Used by |
|---|---|
| Centred title in the bar (replaces the left-aligned one) | every app, Settings, Files, Family included |
| Full-width pill button (primary: accent, secondary: card) | LiteConnekt, Blocksmith's Run |
| Round button (back, play, previous, next) | Music, Camera |
| Big-number card | Weather, Task Manager (memory) |
| Row with the app's icon | Task Manager |
| Square tile card (icon above its name) | LiteSuite's New document, spreadsheet, text file |
| Empty state (a 96 px round icon, a title, one line) | Gallery, Music, Clock, R3lay, Files |

**Where the kit lives.** Today it is `apps/settings/ui.c`, `ui.h`, `icons.c`, and Family already links it by hand (`APP_EXTRA_family` in `platform/Makefile`). It only depends on `kernel/` headers every app already uses (`gfx`, `text`, `theme`, `widget`, `loader`). Proposal: **move it to `sdk/ui.c`, `sdk/ui.h` and `sdk/uiicons.c`** and put it in `APP_SDK` like `sdk/audio.c`, so any app uses it with `#include "sdk/ui.h"`. The `APP_EXTRA_family` line and Settings' includes change; nothing else does. Cost: every app's `.lkx` grows by the part of the kit it uses (the kit is about 530 lines and an app stays under 1 MiB), and Settings, Family and the tests need a rebuild.

### The apps

| App | Today | New | What must survive |
|---|---|---|---|
| **Calculator** | Display in a card, keys in grey and blue pills | No card around the display: the sum above the answer, answer big, right-aligned. Keys on cards, operators tinted with the accent, `=` solid accent, `C` tinted red. No bar (it's a tool, like a real calculator). | All keys, `+/-`, `%`, keyboard keys on the PC. |
| **Clock** | No title; a big "+ Add alarm" pill at the bottom; tabs at the bottom | Bar "Clock" with **Add** at the right; tabs (Alarm, Timer, Stopwatch) under the bar; each alarm a card with a big time, its label and a switch. Timer and stopwatch get the same bar and big-number cards. | Alarms (their days and labels as they are now), timer, stopwatch, notifications when they go off. The mockup's alarm names are made up. |
| **Gallery** | No title; empty state in small grey text | Bar "Gallery"; a 3-across grid of rounded squares; the viewer (pinch zoom, loading ring, Send to PC) keeps working as it does; its buttons get the round style. | Pinch zoom, send to PC, everything the viewer does today, opening from Files. |
| **Camera** | Viewfinder with its own buttons | Viewfinder full width. Back and a **Fast / Full size** pill at the top; a black strip at the bottom: last picture, the shutter (a ring), front/back. | Front/back, the two photo modes, tap to focus, the lens restore, saving to Pictures. Can't be tried on the PC (no camera). |
| **Music** | Plain-word toolbar; wide pill buttons | Bar "Music"; tabs Library and Online; songs as rows; **Mic test** and **Look for songs again** as action rows under a "Tools" caption; a fixed player card at the bottom (title, slider, round previous, play, next). | WAV and MP3, folder `/extras/music`, the online (Audius) tab, mic test, the home widget's buttons (`/dev/shm/lkx-music-cmd`). |
| **Weather** | Plain-text header; cards in another grey | Bar with the city as the title and **Change**; a big card (icon, temperature, High/Low); the next days in a card; **Refresh** as an action row; the source in the footnote. | City change, refresh, the `--fetch` helper the home widget starts. |
| **Task Manager** | Cards in another grey, no title | Bar; the memory card; Running as rows with the app's icon, its state and **End** as an action. | Memory numbers, per-app CPU and memory, ending an app. |
| **R3lay** | Draws its own bar | The kit's bar, back button and **Me / + / Save** as its action; chat bubbles stay. Not seen configured on the PC. | All of text chat. |
| **Browser** | The shell's 92 px header bar, small buttons | Same header bar, restyled in `kernel/wm.c`: round back, forward and reload buttons, one big address pill, tabs count, a ⋮ menu for the rest. | Everything it does today. This one touches shell code (`wm.c`, `headerbar_h`). |
| **Blocksmith** | Landscape layout in portrait | Portrait: the stage on top (4:3), Script and Stage log as tabs, the script workspace under it, and the **palette as a bottom sheet** (category chips and blocks) so the script gets the room. **Run** is a pill in the bar; New, Open, Save, Stop move into the bar's back menu. | Every block, saving and opening programs, run and stop. The biggest rewrite of the apps. |
| **LiteSuite** | Four big pills, empty text | Bar; three tiles (Document, Spreadsheet, Text file); **Open from Files** as a row; a Recent list. Its editors keep their own toolbars. | Everything. |
| **LiteConnekt** | Two lines of text | Bar; a status card; a primary **Pair with a computer** pill. What it shows once paired is kept and gets the kit's cards (not seen on the PC, which has no paired computer). | Pairing, send both ways. |
| **Settings, Files, Family** | Title on the left | Title centred (one line in the kit). | Everything. |
| **Class Charts** | The site, no bar | No change (it is the web page). | |
| **Games** | Own art | **No change** (owner's choice). | |

### The shell, after the apps

| Screen | Change |
|---|---|
| **Home** | The dock becomes a floating rounded card, inset 24 px, with the page dots above it and a 32 px gap; the grid doesn't move. Icons, labels, widgets, edit mode and folders unchanged. |
| **Apps menu** | A search field under the title (typing filters the A to Z cards; uses the on-screen keyboard). Recent and A to Z stay. |
| **Lock screen** | Notifications become solid cards under the clock (icon, title, text, time), as in the control centre. The clock, battery and "Swipe up to unlock" stay. |
| **Control centre and notifications** | Stays see-through. Tidier tiles: even gaps, the same 36 px radius everywhere, the brightness and volume sliders full height with their icons at the foot, the home screen's names no longer reading through (the dim is stronger), **Clear all** for notifications. All tiles stay: airplane, Wi-Fi, Bluetooth, rotation lock, Sound, Dark Mode, flashlight, timer, calculator, screenshot. |
| **App switcher** | A carousel: the front app's card in the middle with its icon and name above, the neighbours peeking in on both sides, swipe a card up to close it, Close all at the bottom. |
| **Power menu, PIN pad, boot screen, first-run setup, cover screen** | Unchanged. |

![Control centre, see-through](mockups/ui-overhaul/new/s04-controlcentre.png)

## Phases

Each phase ends with: a strict build, `bash tools/check-app.sh NAME` for each app touched, headless screenshots checked by eye (dark and light, and two accents), tap positions in `tests/linux/` moved, and the full `bash tests/linux/test-linux.sh`. The phone only gets anything with the owner's yes, after backing the system up. The owner confirms each phase on the phone before the next starts.

| Phase | What | Shell changes |
|---|---|---|
| 1 | Move the kit to `sdk/` (no change to how anything looks), then give it the centred title, pill and round buttons, empty state, big-number card, app-icon row and tiles. Settings, Files and Family take the centred title. | None |
| 2 | Calculator, Task Manager, Weather (the simple ones) | None |
| 3 | Clock, Music | None |
| 4 | Gallery, Camera, LiteConnekt, LiteSuite's start page | None |
| 5 | R3lay's bar, Browser's header (restyle) | `kernel/wm.c` |
| 6 | Blocksmith portrait rebuild | None |
| 7 | Shell: dock card, lock screen notification cards, control centre tidy, apps menu search, app switcher carousel | `kernel/desktop.c`, `kernel/lockscreen.c` |

The order puts the cheap, visible apps first and the risky pieces (Browser's shell header, the Blocksmith rewrite, the shell) last, so the owner sees progress early and a problem in phase 6 doesn't block phases 1 to 5.

## Risks

- **The family-controls session also edits `kernel/desktop.c` and `apps/family`.** Phase 7 touches `desktop.c`: check `git status` and recent commits before editing, keep edits small and commit as I go. Phase 1 touches `apps/family` only to change its include and its Makefile line.
- **Tests tap by position.** Every layout that moves moves tests (Settings did in all its phases). The home screen tests (`appslot.py` positions) are the most fragile: the dock moves to y 1188 inside a card, but its tap centres stay put on purpose.
- **Memory and speed.** The kit in each app costs a little code. Cards, rounded rects and the carousel's rounded thumbnails are CPU work on a Cortex-A53: the switcher keeps one kept copy of the home screen and only moves the cards. Not measured on the phone; the Settings remake had the same worry and it was fine.
- **Only the PC was seen.** Camera, Browser, R3lay and the real Gallery are not seen on the PC. Their phases need a look on the phone before they count as done.
- **Centred title in Settings** changes screens the owner already approved on the phone (Settings, Files, Family): it's one line in the kit, and easy to revert.
- **The Browser's bar lives in the shell** (`kernel/wm.c`): a mistake there shows in every window using the header bar (Browser and Blocksmith). Both get checked.
- **Light style and accents.** Mockups show dark, plus light for Clock and the control centre. Each phase checks both and two accents, as Settings' phase 6 did.
- **The repo is public.** The mockups use made-up data only (song names, an alarm, a message). No real details are in them.

## What must survive

Everything in the table above. Nothing is dropped. Things that move: Music's Mic test and Refresh into a Tools card, Weather's Refresh into a row, Blocksmith's New/Open/Save/Stop into a menu, the Clock's Add button to the top bar. The `user: ...` log lines the tests read stay.

## Open decisions

Each has a default that applies unless the owner says otherwise.

1. **Calculator's bar.** Default: none (it's a calculator). Alternative: a bar with a "Calculator" title.
2. **Apps menu search.** Default: add it (new feature, a few dozen lines). Alternative: leave the apps menu as it is.
3. **Camera's mode names.** The mockup says "Fast" and "Full size"; today's labels are for the 2080x1170 and 4160x2340 modes. Default: "Fast" and "Full size".
4. **Blocksmith.** Default: the portrait rebuild, last of the apps. Alternative: drop it from the overhaul and leave it as it is.
