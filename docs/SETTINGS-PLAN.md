# Settings remake: plan

Status: **phases 1 to 3 are in the phone's system (written 1 Dec 2026), and the owner says it all works after a restart. Phase 4 (Wi-Fi) is in the phone's system too, and the owner says it's all good (1 Dec 2026). A loading ring added after that, on the network being joined, is in the system and works too (owner, 1 Dec). Phase 5 (Battery, Date and Time, About Phone) works on the phone (owner, 1 Dec), and phases 1 to 5 were written to the system on 1 Dec 2026 (not yet seen after a restart).** Phase 6 (a light-style and accent check) is not started.

A new look and layout for `apps/settings`. Every setting and feature that exists today stays; the full list is under [What must survive](#what-must-survive).

## What's wrong today

Screenshots are from the PC desktop, headless, at 720x1280, with a made-up battery and backlight. The PC has no Wi-Fi, so the network list and its password dialog weren't seen.

![Today: list, Wi-Fi, Display, Lock Screen](mockups/settings/today-1.png)
![Today: clock editor, Battery, Date and Time, About, light style](mockups/settings/today-2.png)

1. **No titles and no back button on any page.** Since 27 Nov the app has had no header bar (`"bare": 1`). It still sets a title and a back arrow with `k86_header`, but they aren't shown, and it draws no bar of its own. Only the page's contents say where you are, and only the phone's Back key leaves.
2. **Three kinds of card.** The lists (radius 40, 32 px margins), About (radius 28, another colour, 24 px margins), and Display and Lock Screen (no cards: things float on the background).
3. **Too many big pill buttons.** Lock Screen stacks full-width pills. The rarely needed Reset Screen is the loudest thing on Display, and Run Setup Again sits near the top of Lock Screen.
4. **Wallpapers take over.** The grid fills most of Display and Lock Screen and pushes Auto-Lock to the very bottom. Its previews are wide, on a tall screen.
5. **Wi-Fi reads like debug output** ("Wi-Fi: none on this machine / Ethernet: no port"), with an empty box and three buttons along the bottom.
6. **Weak pages.** The main list is plain text with the bottom half empty. Battery is one line and a bar. Date and Time marks the zone with the word "Chosen".
7. **Clock editor:** a small preview, then 11 pills, with "Slim" alone on its own row.

About Phone is the closest to good.

## The new design

Flat Adwaita dark (and light), solid surfaces, no blur. Drawn with the phone's own gfx, font and theme code, with sample data.

![New: list, Wi-Fi, a saved network's panel, Display, Auto-Lock, Wallpaper](mockups/settings/sheet-1.png)
![New: Lock Screen, Clock Style, Battery, Date and Time, About, Display in light](mockups/settings/sheet-2.png)

Single screens at full size are in [`mockups/settings/`](mockups/settings/). The lower part of About is [`11b-about-bottom.png`](mockups/settings/11b-about-bottom.png). To redraw them, in WSL after `make -f platform/Makefile`:

```
python3 docs/mockups/settings/render.py
```

The mockups' icons and slider are drawn by [`mock.c`](mockups/settings/mock.c) itself. The status bar is whatever PC screenshot is passed to `render.py` (without one, a black strip). The mockups themselves were drawn on the PC.

### Layout and organisation

```
Settings
├─ Wi-Fi ............... switch, connected network, other networks
│    └─ panel: a saved or connected network (Connect / Forget)
├─ Display ............. brightness, style, accent
│    ├─ Auto-Lock ...... six choices
│    └─ Reset Screen
├─ Wallpaper ........... tabs: Home screen | Lock screen
├─ Lock Screen ......... live preview
│    ├─ Clock Style .... preview + tabs: Font | Style | Adjust
│    ├─ 24-Hour Clock
│    ├─ Wallpaper ...... opens Wallpaper on the Lock screen tab
│    ├─ PIN ............ Set, or Change and Remove
│    └─ Lock Now
├─ Battery
├─ Date and Time ....... the time now, then the zones
└─ About Phone ......... ... Run Setup Again, Credits
```

The main list is four groups: Wi-Fi; Display, Wallpaper and Lock Screen; Battery and Date and Time; About Phone. Back goes up one level (Clock Style to Lock Screen, Auto-Lock to Display), not straight to the list.

### The look

Sizes are in pixels on the 720x1280 screen.

| Part | Design |
|---|---|
| Top bar | 112 tall, fixed while the page scrolls. 40 px bold title. A 72 px round back button, as in Files; none on the main list. |
| Group | A solid card, 24 px side margins, radius 28, 28 px between cards. Dark `#323237` on the window colour. Light: white on `#f0f0f3` (today's white on near-white is faint). |
| Caption and footnote | 26 px dim text above or below a card. They replace the bold section headings. |
| Row | 96 tall, or 112 with a second line. Thin dividers that start at the text. The whole row is the touch target and lights up while pressed. |
| Row kinds | Opens a page (value and chevron); switch; choice (tick); action (accent text); destructive (red text); information (label and value). |
| Switch | 96 x 52, accent when on. |
| Slider | 14 px track, 48 px white knob with a grey rim in light, touch area the full row. Saved when the finger lifts, as now. |
| Tabs | A pill-shaped segmented control, 72 tall (Wallpaper, Clock Style). |
| Panel | Slides up from the bottom over the dimmed page, for a network. Dimmed once, then each frame is that copy plus the panel. |
| Main list icons | 60 px rounded colour squares with white symbols, drawn in code. |
| Dialogs | PIN and Wi-Fi password dialogs and the keyboard stay as they are. |

### Page notes

- **Wi-Fi.** Tap an open network to join it, or a new secured one for the password dialog. Tapping a saved or connected network opens the panel: Connect (if not connected), IP address (if connected), Forget. A refused password shows red under the network, and tapping it asks again. "Look for networks again" replaces Rescan. Today's status messages ("Connecting...", "Connected.", "Forgotten.", errors) show as the footnote or under the network. Signal is bars, and its words stay in the connected row and the panel. An Ethernet row, with its state and address, appears only when there is a wired port, so the phone no longer shows "Ethernet: no port".
- **Wi-Fi switch (new).** The control centre's Wi-Fi tile already turns the radio on and off (`net_wifi_set`), so Settings only needs a system call for it (`SYS_NET_WIFI`). Proposed: in airplane mode the switch shows off, and turning it on ends airplane mode.
- **Wallpaper.** Tall previews, three across, the chosen one ringed. Home tab: None and the presets. Lock tab: also "Home screen's", and "Picture" when one is set. A tap applies it at once, as now. **Needs a shell change:** `SYS_WALLPAPER_THUMB` stops at 256 x 160 and the build packs 160 x 94 previews, so both need a tall size (about 208 x 370). Of the files in `assets/wallpapers/`, four are 720x1280 and the other eight are 1024x600, so check what their tall crops look like on the real lock and home screens. Previews are loaded once and blitted unscaled, so scrolling should be cheaper than today's (not measured).
- **Lock Screen.** The live preview uses the existing `SYS_LOCK_PREVIEW`; tapping it also opens Clock Style. With no PIN, the PIN card is one "Set PIN" row with the footnote "A swipe up unlocks the phone". PIN results ("PIN saved." and so on) show as that footnote.
- **Clock Style.** A bigger preview (360 x 640), still draggable with the snap to the middle. Font: 7 chips. Style: 4 chips. Adjust: Opacity, Stretch, Height sliders. Reset moves to the top bar.
- **Battery.** A large percentage, the state, a thick bar (green, red at 10% or less when not charging; the mockup's footnote about this is only a note and won't be in the app), then "Full in" or "Empty in" when known. "No battery found." stays.
- **Date and Time.** The time and date large, then the zones with a tick, scrolled to the chosen one. On a PC it still says the clock is the computer's own.
- **About Phone.** The phone drawing shrinks to sit beside the name, version and build. "Rename" or a tap on the name edits it. Then This phone (with the memory bar), Software, Right now, Run Setup Again, and Credits. Seven taps on the first Software row still shows the egg.

## What must survive

| Page | Features |
|---|---|
| Main list | Each page's current value on its row. |
| Wi-Fi | Wi-Fi and wired state, IP address, networks strongest first with signal and saved/secured/open, connect, forget, rescan, password dialog (8 to 63 characters, asks again after a refusal), refresh every 2 s, status and error messages. |
| Display | Brightness with percentage (follows changes from the control centre), Reset Screen, Dark/Light, six accents, home wallpaper including None, Auto-Lock (Off, 1, 2, 5, 10, 30 min). PC keys: Left/Right for accent, L and D for style. |
| Lock Screen | Lock Now, Run Setup Again (moves to About), set/change/remove PIN with messages, clock editor, 24-hour clock, lock wallpaper (Home screen's, None, presets, Picture). |
| Clock editor | Live preview, drag to move with snap, 7 fonts, 4 styles, opacity, stretch, height, reset. |
| Battery | Percentage, charging/full/on battery, time left, bar, low warning, no-battery message, refresh every 2 s. |
| Date and Time | Current zone, zone list, error message, PC message. |
| About Phone | Phone drawing with wallpaper and time, rename, version and build, hardware (with memory bar), software, current state, credits, egg. |
| Everywhere | Theme changes apply at once; drag scrolling with glide; the phone's Back key; the `user: settings: ...` log lines the tests read. |

The Users page (`users.c`) stays hidden, as now.

## Building it

One small row kit replaces today's four ways of drawing a page (the `spots` array, `wg_list` pages, About's cards, the Network page's buttons): a page describes its groups and rows, and the kit lays them out, draws, hit-tests and scrolls them. It lives in `apps/settings/` (`ui.c`, `ui.h`, `icons.c`). `kernel/widget.c` and `kernel/theme.c` are shared with other apps, so they only change if something clearly belongs there. The mockups use a few colours the theme doesn't have (card, divider, switch off); those go in the kit.

Each phase ends with a working app, `bash tools/check-app.sh settings`, new headless screenshots, and updated tap positions in `tests/linux/test-linux.sh` (and `test-image.sh` for Wi-Fi), which tap today's rows by coordinate. Every phase moves some of them.

Phase 1 is `ui.c` (the bar and the rows) and `icons.c`. The kit has only the row kinds phase 1 uses (opens a page, choice) and the footnote; switch, action, destructive and information rows, captions and second lines come with the pages that need them. Display's Auto-Lock row is one kit row placed on the old page, so it sits 24 px from the edges while the rest of Display is still at 32 px until phase 2. The other pages have the new bar and, in light, the greyer background, but are otherwise unchanged. The tap positions in `test-image.sh` were moved but that test was not run.

Phase 2 added the other row kinds, captions, second lines, and "targets" for what a page draws itself (slider, style previews, accent dots, wallpaper tiles, lock preview), so Display and Lock Screen now use the kit. Their wallpaper grid is on a card at the bottom until phase 3, and Lock Screen has no Wallpaper row yet. About Phone only gained Run Setup Again; its restyle is phase 5. The main list now says just "Dark" or "Light" and the battery percentage (with the charger state when plugged in). All 65 desktop tests pass. Not measured on the phone: how long Lock Screen takes to open (it makes the preview first) and how smooth the bigger Clock Style preview is while dragging.

Phase 3 added the Wallpaper page. The build now packs 208 x 370 previews made the way the phone's screen shows each file (12 of them, about 170 KB), and the shell's preview limit is 256 x 384. In the light style the previews use the light files. Aurora, Crossing, Drift and Dusk were 1024 x 600 and showed on the phone as a middle band with flat colour above and below; tall versions replaced them the same day (`tools/make-wallpapers-tall.py`, approved by the owner). It also fixed a fault from phase 2: the Lock Screen preview didn't change after the home wallpaper or style did. All 67 desktop tests pass. Not measured on the phone: how long the Wallpaper page takes to open and how it scrolls. Pushing only the app is not enough for this phase.

Phase 4 rebuilt the Wi-Fi page with the panel and the switch (`SYS_NET_WIFI` 52). It took the defaults of open decisions 1 (turning Wi-Fi on ends airplane mode) and 3 (an Ethernet row only with a wired port; not seen, as nothing here has one). Switching Wi-Fi off isn't kept across a restart, like the control centre's tile (airplane mode is). On the PC, `LKX_FAKE_WIFI=1` gives made-up networks (`platform/netfake.c`; a new secured one takes `password123`), which the tests use. All 71 desktop tests pass. The QEMU image test (`test-image.sh`) had its taps moved but was not run.

Then, at the owner's wish, the system's loading ring turns on a network's row while it's being joined (until it connects, the password is refused, or 30 s go by). `LKX_FAKE_WIFI=2000` makes a pretend join take 2 s. All 72 desktop tests pass.

Phase 5 moved Battery, Date and Time and About Phone onto the kit, so every page now uses it (the kit gained a meter under a row, for About's memory, and rows that don't light). The mockup's footnote about the red bar isn't in the app. Date and Time refreshes its clock while it's open. All 73 desktop tests pass; the QEMU image test's taps were moved but it wasn't run. Only the app changed, so pushing it is enough to try it. Not seen on the phone: whether its battery reports time left, and how About and the time zones scroll.

Battery's "Empty in" / "Full in" was missing on the phone: its fuel gauge (`rt5033-battery`) gives only percent, status and voltage, no current or power. `platform/machine.c` (`estimate_minutes`) now works the time out from how fast the percentage steps (needs two whole steps in one direction; starts again when charging changes or the percentage turns round), and Battery says "Working it out" until then. Written to the system on 1 Dec 2026 (owner's yes; the one before is `~/lkx-phone/backup/initramfs-2026-12-01-before-battery-estimate`); not yet seen after a restart. 75 desktop tests pass.

Phase 6 (1 Dec 2026): checked on the PC in light style, all six accents on Display, and every page. Accent and light colours are right everywhere (switches, sliders, tick, action text, selection rings), so no change and no new write.

| Phase | What | Shell changes |
|---|---|---|
| 1 | Row kit, top bar with back button on every page, main list with icons (its Wallpaper row comes in phase 3), Back going up one level. Auto-Lock page. | None |
| 2 | Display, Lock Screen, Clock Style. Wallpapers stay as today's grid inside them for now. Run Setup Again moves to About. | None |
| 3 | Wallpaper page with tall previews; the grids leave Display and Lock Screen. | Bigger thumbnails (API limit and build) |
| 4 | Wi-Fi: tap to join, the panel, the switch. | `SYS_NET_WIFI` |
| 5 | Battery, Date and Time, About Phone. | None |
| 6 | Light style and all six accents checked, full test suite, then the phone. Done 1 Dec 2026: nothing needed changing. | None |

For trying on the phone: `bash tools/push-app.sh settings` is enough for phases that change only the app (lost at a restart). Phases 3 and 4 need a new system. Pushing and writing the system need the owner's yes. To check there: scrolling smoothness, readability, touch targets, the Wi-Fi list with real networks, and the switch.

## Decisions

Made by the owner, 30 Nov 2026:

| Question | Choice |
|---|---|
| Main list | Coloured icon squares (not [plain text](mockups/settings/01b-home-plain.png)) |
| Wallpapers | Their own page, tall previews, Home and Lock tabs |
| Wi-Fi | Tap to join, a panel for saved networks, and a new on/off switch |
| Run Setup Again | Moves to About Phone |

## Open decisions

Each has a default that applies unless the owner says otherwise.

1. **Airplane mode and the new switch.** Default: turning Wi-Fi on in Settings ends airplane mode. Alternative: the switch is greyed out while airplane mode is on.
2. **Auto-Lock's home.** Default: it stays under Display, where it was put on 30 Nov. Alternative: Lock Screen.
3. **"Ethernet: no port".** Default: the Ethernet row shows only when there is a wired port, so the phone loses that line. Alternative: always show it.
4. **PIN entry.** The keyboard that comes up for a PIN shows digits plus symbols. A plain number pad would be a separate shell change. Default: not part of this remake.
