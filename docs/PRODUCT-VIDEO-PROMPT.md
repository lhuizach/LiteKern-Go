# The product film: the prompt

For a fresh Claude Code session in this folder (Claude Opus 5.5, effort xhigh). Paste everything
under the line.

---

Make Go's product film: the video my younger brother sees on the phone when he first gets it. Go is
LiteKern Go, the phone OS in this repo. I built it for him, and this is version 12. Read `CLAUDE.md`
first. This isn't "any OS": the film should feel like a real phone launch (Apple, Nothing, ColorOS),
made for one person, and it should make him want to pick the phone up. Take your time and lock in.

**What I want**

- Portrait 720x1280, about 45 to 60 seconds, with music and sound.
- Real Go screens, never invented features. Show what he'll use: the games (Traffic Racer, Snake,
  Brickfit, Stackfall, Melon Knife), Camera and video, Music, the lock and home screens, R3lay.
  Calls and Android apps don't exist, so don't hint at them.
- Big kinetic type, confident pacing, cuts on the beat. Ubuntu Sans, Go's dark style and blue accent.
  It ends on "LiteKern Go 12" like the About page, then "Made for you" or better.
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
4. Make it play on the phone, smoothly. This is the real constraint:
   - Gallery plays only MJPEG AVI with 16 bit mono sound (`apps/gallery/video.c`), whole file in
     memory, under 64 MB, pictures decoded on one Cortex-A53, with Gallery's bar over the top.
     `tools/film/pack_avi.py` makes that format. 720x1280 will probably manage only about 10 to 15
     pictures a second (unmeasured: time it on the phone first).
   - So consider a small full-screen player of its own (bare window) with a cheaper format for
     motion graphics (only the changed tiles, lightly compressed), aiming at 30 a second, that plays
     once after first-run setup and can be replayed from About Phone. Measure before choosing.
5. Test on the PC, then push to the phone over Wi-Fi (`tools/push-app.sh`, `LKX_PHONE` as I give it).
   Writing the system needs my yes, after a backup of the current image.

Deadline: the phone goes to him within a day or two. A finished 40 seconds beats an unfinished 90.
Commit as you go; push nothing to GitHub unless I ask (the repo is public).
