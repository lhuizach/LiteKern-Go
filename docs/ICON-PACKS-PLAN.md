# Icon packs: plan

Asked for by the owner on 18 Dec 2026. Planning only; nothing is built.

## What

Five icon packs the user picks from on the phone. Each pack redraws all 23 app
icons (`assets/icons.json`: Files, Log, Settings, Calculator, Blocksmith, Clock,
Browser/WebKit, Gallery, Task Manager, R3lay, Camera, Music, Brickfit, Snake,
Melon Knife, Stackfall, Traffic Racer, Weather, LiteSuite, LiteConnekt, Family,
Class Charts).

| Pack | Look |
|---|---|
| **Default** | Today's icons, unchanged. Always there, and the fallback for any icon a pack lacks. |
| **Aero** | Frutiger Aero: glossy glass tiles, a white shine across the top half, aqua and lime green, sky blue, bubbles, water drops, leaves, soft reflections under each tile. Goes well with the frosted panels. |
| **Garage** | Cars. Each app becomes a car part: Clock a rev counter, Settings an alloy wheel, Camera a round headlight, Music a car radio, Weather a windscreen with a wiper, Files a glovebox, Gallery a rear-view mirror, Browser a sat-nav, Calculator a trip computer, Snake a winding road, Traffic Racer a chequered flag, and so on. Paint colours of classic German sports cars (deep red, racing yellow, silver, British racing green as an accent), round gauges, chrome rims, racing number roundels. |
| **Minimal** | A white line drawing on a flat tile in one colour (or no tile at all), one stroke width throughout, no shading. Looks tidy with any wallpaper. |
| **Arcade** (Claude's pick) | Chunky pixel art on a 28x28 grid, scaled up 4x so it stays crisp: CRT-style dark tiles, bright neon colours, a pixel heart, a pixel joystick, a cartridge for Files. Chosen because he mostly uses the phone for games, it looks different from the other four, and pixel art draws exactly at 112 px. |

**Porsche:** the Garage pack can have the feel (round gauges, that kind of
paint, a rear-engine coupé shape in general terms) but not Porsche's name,
crest, script or an exact copy of a real model's outline. Those are Porsche's
trademarks, and the repo is public.

## How it works

- **Art:** drawn in code like today's icons (`tools/make-icon-*.py`, Pillow,
  drawn at 1024 and scaled down to 112). One script for each pack,
  `tools/icon-pack-NAME.py`, drawing all 23 icons with shared helpers (tile,
  shine, stroke style), so a pack looks consistent and a new app is one
  function.
- **Files:** `assets/icon-packs/NAME/*.png` (112x112), put into the system
  image at `/usr/share/lkx/icon-packs/NAME/`. Default stays built into the
  shell as now.
- **Loading:** the shell already decodes PNGs at run time (the wallpapers,
  `kernel/inflate.c`). Choosing a pack loads its PNGs once into one buffer
  (23 x 112 x 112 x 4, about 1.2 MB); only the chosen pack is in memory.
  `icon_find` returns the pack's icon if it has one, else the default. The
  icon shapes (Original, Rounded, Circle, Square) still apply on top. Notification
  and Recent apps icons follow along, since they use `icon_find` too.
- **Choosing:** home edit mode > Icons gets a row of pack chips above the
  shapes, each with a small preview. Also in Settings > Wallpaper (or a new
  Settings > Icons page). Saved as a `home-pack NAME` line in `settings.txt`;
  the handover reset clears it back to Default.
- **Matching wallpapers (optional):** each pack could bring one wallpaper
  (an Aero sky with grass, a garage at night, a plain gradient, a pixel
  sunset), offered when the pack is picked, never forced.

## Steps

1. Pack support in the shell: loading, fallback, the chips, the saved line,
   a test that switches packs headless and checks the screenshots. Try it
   with a stand-in pack (the default icons tinted).
2. Minimal (quickest, settles the shared helpers).
3. Aero.
4. Garage.
5. Arcade.
6. Optional wallpapers.
7. Build the system, write it to the phone (owner's yes, backup first),
   check memory and how long switching takes.

Each pack is checked on PC screenshots of the home screen, the apps sheet
and a folder, in the dark and light styles, before the next one.

## Open decisions

- Is Arcade the right fifth pack? Other ideas: Neon (glowing outlines on
  black), Paper (cut-out layered paper), Space.
- Matching wallpapers: yes or no?
- Where to pick a pack: edit mode only, or Settings too?
- Should the dock and the folder icons follow the pack? (Planned: yes.)
