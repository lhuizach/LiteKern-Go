# The product film: the prompt

For a fresh Claude Code session in this folder (Claude Opus 5.5, effort xhigh). Paste everything
under the line.

---

Make Go's product film: the video my younger brother sees on the phone when he first gets it. Go is
LiteKern Go, the phone OS in this repo. I built it for him, and this is version 12. Read `CLAUDE.md`
first. This isn't "any OS": the film should feel like a real phone launch (Apple, Nothing, ColorOS),
made for one person, and it should make him want to pick the phone up. Take your time and lock in.

**What I want**

- Portrait 720x1280, about 15 seconds, with music and sound.
- Real Go screens, never invented features. Show what he'll use: the games (Traffic Racer, Snake,
  Brickfit, Stackfall, Melon Knife), Camera and video, Music, the lock and home screens, R3lay.
  Calls and Android apps don't exist, so don't hint at them.
- Big kinetic type, confident pacing, cuts on the beat. Figtree (`assets/fonts/Figtree.ttf`), Go's dark
  style and blue accent. It ends on "LiteKern Go 12" like the About page, then "Made for you" or better.
- Motion and 3D, as much as fits in 15 seconds without looking busy:
  - The screens never sit still: 2.5D camera moves (push in, drift, parallax between layers), screens
    tilting and floating in 3D space with soft shadows and depth of field, light sweeps, springy
    settle on every cut. Type flies in and out with the same springs (Go's own feel: the control centre
    follows the finger and settles).
  - A 3D hero moment: the phone itself as a simple rendered object (rounded slab, 720x1280 screen showing
    real Go screens) turning or rising into place, e.g. for the opening and the closing "12". A promo
    mockup is fine; it's not a Go feature. Don't copy any real phone's design or logo.
  - Show motion that is really in Go: the control centre pulled down, the app-open zoom, home screen
    paging, folder pop-up, and Traffic Racer's real 3D road (the game draws it with the GPU helper
    `lkx-gld`; on the PC use its flat fallback or render a matching scene, and say which).
  - Don't invent screens or effects Go doesn't have; stylised motion around real screens is the point.
- Original music and sound only (synthesize it, or a track whose licence you can show me). No
  copyrighted songs, logos or footage. No personal details: no real messages, photos, IP or serials.

**How to work**

1. Show me a storyboard first (a few frames and the beat timing), then build.
2. Render on the PC. Pick the tool: Remotion (the `video-shotcraft` skill; ask before downloading
   anything) or your own frame renderer. Real screens: `tools/film/shoot.py` takes them from the PC
   build. Its stills need work before they go in the film: the mouse pointer shows, apps are empty, Files says
   "LiteKern X" and About shows the PC's cores and memory. Extend it for in-game shots, with a disk that has demo
   scores, songs and pictures.
3. Send me a preview I can watch on the PC, and check frames yourself before saying it's done.
4. It plays in the first-run setup, after "Get started": the page fades to black, your film plays full screen, and
   setup fades back in. That player is built (`kernel/setup.c`, `platform/film.c`), so make about **15 seconds**, ending
   on black. Pack it with `tools/film/pack_avi.py` (JPEG pictures, 16 bit mono
   sound at 16000 Hz, under 48 MB) and put it on the phone as `/extras/lkx-film.avi`. On the PC, try it with
   `LKX_SETUP=1 LKX_FILM=path`. Any size fills the screen: how many pictures a second the phone manages at
   540x960 or 720x1280 is unmeasured, so read the `film: showed N of M pictures` line in its log first.
5. Test on the PC, then push to the phone over Wi-Fi (`tools/push-app.sh`, `LKX_PHONE` as I give it).
   Writing the system needs my yes, after a backup of the current image.

Deadline: the phone goes to him within a day or two. A finished 15 seconds beats an unfinished 60.
Commit as you go; push nothing to GitHub unless I ask (the repo is public).
