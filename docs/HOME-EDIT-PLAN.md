# Home screen edit mode redo: plan

Asked for by the owner on 18 Dec 2026: today's edit mode is too confusing and
clunky. Wanted: categories instead of buttons, a Done button at the top right,
smooth animations, above all the zoom out when it opens and back in when it
closes. Planning only; nothing is built. Goes with the icon packs
(`docs/ICON-PACKS-PLAN.md`), whose picker lives here.

## What's wrong today

- A bottom bar of five equal text buttons (Clock, Add, Icons, Pages, Done):
  Done looks like just another option, and the names don't say much.
- Each button opens a sheet full of same-looking text chips (shape names,
  font names, "App names: on", Reset, Close), with no pictures of what they do.
- Sheets cover the page, so a change can't be seen while it's made.
- Reset and Close sit on every sheet as two more chips.
- Motion: the icons wiggle for 380 ms before the zoom starts, so it feels like
  two steps. While zooming, every frame re-shrinks the whole page
  (`edit_scale_part`); on the phone that's the slow part.

## The new layout

**Opening:** hold an empty spot or an icon (as now). The page shrinks into a
card in one smooth movement, the wallpaper around it frosts, and the icons
start to wiggle once it settles.

**Top:** a **Done** pill at the top right (the accent colour, so it stands
out), and the page's name or dots at the top left. Back does the same as Done.

**Middle:** the card (the page, smaller). Drag icons and widgets as now. Swipe
the card sideways to change page; the next page's card peeks at the edges.

**Bottom: a category strip**, four round tiles with an icon and a short name:

| Category | Inside |
|---|---|
| **Widgets** | A row of real previews (Date, Battery, Clock, Music, Weather) at their real look. Tap one to add it to the page, or drag it straight onto the card. Apps that aren't on the home screen sit below. |
| **Style** | Icon pack (a carousel, each pack showing four of its icons), shape (four small pictures of an icon in each shape, not words), size (a slider, the card updates live), app names (a switch). |
| **Clock** | The home clock: a row of previews of each font and style on the real wallpaper, the sliders (opacity, stretch, size), a date switch. |
| **Pages** | Thumbnails of every page side by side: drag to reorder, a minus to remove one (not the only page, nor one with apps on it without asking), a "+" thumbnail at the end to add one. |

Tapping a category raises a short sheet (about 40% of the screen) and the card
slides up and shrinks a little, so the page stays in sight above it and every
change shows on it at once. Tap the category again, swipe the sheet down or
tap the card to lower it. Switching categories with the sheet up slides the
content sideways (like the app kit's page turns); the sheet doesn't jump.

**Reset** moves to a small quiet "Reset" text at the bottom of each sheet,
asking "Reset the clock?" before it acts. No Close chips: the sheet closes by
a swipe or a tap outside.

## Motion

- **Zoom out and in:** one spring from the home screen to the card, about
  300 ms, with the wiggle starting at the end (no 380 ms wait). Closing runs
  the same spring backwards and lands exactly on the home screen (the last
  frame is the real home screen, no jump).
- **Cheap per frame:** at the start, keep one full picture of the page; during
  the motion only scale that picture (one fast bilinear pass, NEON on the
  phone) over the frosted wallpaper, made once too. The sharp four-pixel shrink
  is done once, when the card settles. Same trick as the control centre.
- **Sheet:** follows the finger when dragged, a flick decides (`struct flick`),
  springs with a little give; the card moves with it on the same spring.
- **Category switch:** content slides 140 px with a fade, under 250 ms.
- **Adding a widget:** it flies from the sheet into its spot on the card.
- **Removing a page:** its thumbnail shrinks away and the others close up.
- **Target:** every frame under 33 ms on the phone. The edit mode already logs
  its frame times at the end (`shell: home edit done: N frames, ... the
  slowest M ms`); read it on the phone after each step.

## Steps

1. The zoom: one spring, the kept picture, wiggle after, exact landing. Check
   frame recordings on the PC (headless `rec:`), then the log on the phone.
2. The top bar (Done) and the category strip, with the sheet and the card
   moving together. Old sheets' contents moved in as they are.
3. Each category redone with pictures: Style (with a stand-in icon pack
   until the packs exist), Widgets (previews, drag in), Clock, Pages
   (thumbnails, reorder).
4. Reset prompts, Back, the little animations (fly in, shrink away).
5. Tests: the tap positions in `tests/linux/test-linux.sh` for edit mode move;
   the two home-widget checks that fail today get fixed on the way.
6. Build the system and write it to the phone (owner's yes, backup first).

## Open decisions

- The four category names and order (Widgets, Style, Clock, Pages)?
- Keep the wiggle, or a calmer look (icons with a small minus badge and no
  wiggle)?
- Also open edit mode by pinching in on the home screen?
- Should the clock settings move into Style instead of their own category?
