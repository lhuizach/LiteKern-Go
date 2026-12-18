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
card in one smooth movement and the wallpaper around it frosts. No wiggle
(owner, 18 Dec): once the card settles, each removable icon and widget gets a
small round minus badge that fades in. Pinching does not open edit mode.

**Top:** a **Done** pill at the top right (the accent colour, so it stands
out), and the page's name or dots at the top left. Back does the same as Done.

**Middle:** the card (the page, smaller). Drag icons and widgets as now. Swipe
the card sideways to change page; the next page's card peeks at the edges.

**Bottom: a category strip**, three round tiles with an icon and a short name:

| Category | Inside |
|---|---|
| **Widgets** | A row of real previews (Date, Battery, Clock, Music, Weather) at their real look. Tap one to add it to the page, or drag it straight onto the card. Apps that aren't on the home screen sit below. |
| **Style** | Two parts, Icons and Clock, as a small two-way switch at the top of the sheet. Icons: icon pack (a carousel, each pack showing four of its icons), shape (four small pictures of an icon in each shape, not words), size (a slider, the card updates live), app names (a switch). Clock: a row of previews of each font and style on the real wallpaper, the sliders (opacity, stretch, size), a date switch. |
| **Pages** | Thumbnails of every page side by side: drag to reorder, a minus to remove one (not the only page, nor one with apps on it without asking), a "+" thumbnail at the end to add one. |

Tapping a category raises a short sheet (about 40% of the screen) and the card
slides up and shrinks a little, so the page stays in sight above it and every
change shows on it at once. Tap the category again, swipe the sheet down or
tap the card to lower it. Switching categories with the sheet up slides the
content sideways (like the app kit's page turns); the sheet doesn't jump.

**Moving the clock: alignment lines** (owner, 18 Dec). While the clock is
dragged on the card, thin accent-coloured lines appear when it lines up, and it
snaps to them within about 12 px (in page pixels; a slow drag past the line
lets it go):
- the page's vertical centre line and horizontal centre line;
- the left, right, top and bottom edges of the grid's area (the usual margins);
- the edges and centre lines of each widget and app icon on the page (its
  left, right, top, bottom, and middle in each direction);
- equal spacing: when the gap to the thing above equals the gap to the thing
  below (or left and right), two short markers show the matching gaps.

Only the lines that match show, each drawn across the card while it matches;
a light tick (the key buzz, if Vibrate is on) when it snaps. The same lines
are planned for moving and resizing widgets later, not in this round.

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
- **Badges:** the minus badges fade and scale in once the card settles, and
  out when Done is pressed, before the zoom back in.
- **Alignment lines:** fade in over about 80 ms when they match, out when
  they stop matching; the snap is a short spring, not a jump.
- **Category switch:** content slides 140 px with a fade, under 250 ms.
- **Adding a widget:** it flies from the sheet into its spot on the card.
- **Removing a page:** its thumbnail shrinks away and the others close up.
- **Target:** every frame under 33 ms on the phone. The edit mode already logs
  its frame times at the end (`shell: home edit done: N frames, ... the
  slowest M ms`); read it on the phone after each step.

## Steps

1. The zoom: one spring, the kept picture, wiggle after, exact landing. Check
   frame recordings on the PC (headless `rec:`), then the log on the phone.
2. Minus badges instead of the wiggle.
3. The top bar (Done) and the category strip, with the sheet and the card
   moving together. Old sheets' contents moved in as they are.
4. Each category redone with pictures: Widgets (previews, drag in), Style
   (Icons with a stand-in pack until the packs exist, and Clock), Pages
   (thumbnails, reorder).
5. Alignment lines and snapping for the clock (a headless test drags it near
   the centre and checks where it lands).
6. Reset prompts, Back, the little animations (fly in, shrink away).
7. Tests: the tap positions in `tests/linux/test-linux.sh` for edit mode move;
   the two home-widget checks that fail today get fixed on the way.
8. Build the system and write it to the phone (owner's yes, backup first).

## Decided (owner, 18 Dec 2026)

- Categories: Widgets, Style, Pages (the clock folds into Style, so three).
- No wiggle: minus badges instead.
- No pinch to open edit mode.
- Alignment lines and snapping when moving the clock.

## Built (18 Dec 2026, PC only, not on the phone)

- The zoom: one spring straight away (about 250 ms on the PC), the page's picture made before the first frame
  and only scaled while it moves; the badges grow in after it settles and shrink away before it zooms back in.
- No wiggle: icons are in the card's picture; minus badges on top.
- Done (accent pill, top right), the three category tiles (Widgets, Style, Pages, glyphs drawn in code), the
  sheet with tabs (tap to switch, the content slides; drag or flick the tabs to lower it; a touch on the card
  lowers it; Back lowers it, then leaves edit mode). The card moves up and shrinks above the sheet.
- Widgets: real previews of each widget, tap to add; the apps not on the home screen below.
- Style: Icons (shape tiles showing an icon in each shape, size slider, app names switch) and Clock (a tile per
  font and per style showing the real clock on the wallpaper, a Date tile with a calendar, one slider with three
  icon buttons for opacity, stretch and size).
- Pages: thumbnails (the clock, a dot per app, widgets, the dock); tap shows a page, drag moves it, the minus
  removes an empty one, "+" adds one.
- Reset: quiet text, asks "Tap again to reset" first.
- Clock alignment lines: page middles, the icons' area edges, each icon's and widget's edges and middles, equal
  gaps above and below; snaps within 12 px, a light buzz in Vibrate.
- Not built yet: dragging a widget from the sheet onto the card, the fly-in and shrink-away touches, a spring on
  the snap, the icon pack row (waits for the packs). Frame times on the phone unmeasured.
