# The product film

The 15 second film the first-run setup plays after "Get started" (`kernel/setup.c`, `platform/film.c`). The brief
is `docs/PRODUCT-VIDEO-PROMPT.md`. Made 18 Dec 2026.

## What's in it

100 BPM, 11.5 bars of 2.4 s (27.6 s), every cut on a beat, every line of text up for 1.2 s or more. Figtree, Go's
dark style and blue accent. (The first cut, 15 s at 128 BPM, was too fast to read and choppy on the phone, 18 Dec.)

| Bars | Time | Picture | Words |
|---|---|---|---|
| 0-1 | 0:00 | A phone rises and turns, lock screen on, a light sweep | Say hello to / Go. |
| 2 | 0:04.8 | Push into the screen: the real unlock flick; pull back to real home paging (to page 2 and back) | Your phone. |
| 3 | 0:07.2 | The real control centre pull, then a real folder pop-up, on tilted screens | Your way. |
| 4-6 | 0:09.6 | The drop. Traffic Racer (menu, then its 3D road), Melon Knife (the real app-open zoom, then play), Stackfall, Brickfit, Snake | PLAY. |
| 7-8 | 0:16.8 | Camera photo, Camera video (recording), Gallery, Music, two beats each | Snap. Film. Look back. Listen. |
| 9 | 0:21.6 | The About page's "12" with a light sweep, the phone rising behind | LiteKern Go 12 |
| 10-11 | 0:24.0 | Fade to black by 27.4 s | Made for you. / by your brother |

Real: every screen and every Go motion in it comes from the PC build (`tools/film/shoot.py`), at one pinned time
(10:08). Stylised, around the real screens: the phone (a plain rounded slab, a promo mockup, no real phone's design),
its tilts, springs, shadows, light sweeps and the out-of-focus backgrounds. Demo content, all made here: the Gallery's
landscapes and the songs and their covers (`tools/film/make_demo.py`). The camera's viewfinder shows one of those
landscapes through the PC's fake camera. Traffic Racer's road is a frame from `lkx-gld`, the game's real GPU renderer
(rendered 23 Nov 2026, `tools/film/gld-road.png`), not the PC's flat fallback. R3lay isn't in it: the PC build has no
R3lay set up, and the phone's chats are real messages.

The music (`tools/film/music.py`) is synthesized: kick, claps, hats, a pumping bass, a pad, plucked arpeggios, a hook
over the drop, risers, impacts, whooshes and a bell phrase at the end. No samples.

## Making it

In WSL, in a built checkout (`make -f platform/Makefile`; needs mtools):

```
python tools/film/make_demo.py                       # Windows or WSL, Pillow: tools/film/demo/ (not in git)
PYTHONPATH=~/pil/root/usr/lib/python3/dist-packages LD_LIBRARY_PATH=~/pil/root/usr/lib/x86_64-linux-gnu \
  python3 tools/film/shoot.py build/film/shots -j 6  # WSL: stills, bursts and recordings of real Go motion
```

Recordings are frames named by the shell's clock in `build/film/shots/<scene>-<name>/` (raw `.bgra` if Pillow
isn't found; they need to be PNGs). They take about 1.5 GB while they're raw: shoot on WSL's own disk and copy
`build/film/shots` over if the checkout is on C:. Then, anywhere with Pillow (Windows' Python is fine):

```
python tools/film/music.py build/film                                   # film-32k.wav, film-16k.wav
python tools/film/render.py build/film/frames30 --fps 30                # the preview, about 20 s on 12 cores
python tools/film/render.py build/film/frames20 --fps 20 --size 432x768 # the phone's
python tools/film/pack_avi.py build/film/frames30 build/film/go-film-preview.avi --fps 30 --wav build/film/film-32k.wav --quality 88
python tools/film/pack_avi.py build/film/frames20 build/film/lkx-film.avi --fps 20 --wav build/film/film-16k.wav --quality 85
```

Try it in the PC setup: `LKX_SETUP=1 LKX_FILM=build/film/lkx-film.avi` (`film: showed 552 of 552 pictures in
27605 ms`). On the phone: `LKX_PHONE=root@<address> bash tools/film/push-film.sh build/film/lkx-film.avi` (writes only
`/extras/lkx-film.avi`), then Settings > About Phone > Run Setup Again. Back skips the film, and then the log has no
`film: showed` line.

How fast the phone shows it: `tools/film/filmbench.sh` builds a benchmark (Go's decoder and the player's scaling)
that runs from the phone's `/tmp`. Measured 18 Dec, a picture decoded and scaled to 720x1280: 540x960 46.7 ms (21 a
second: the first cut asked for 24, hence choppy), 432x768 32.8 ms (30 a second), so the film is 432x768 at 20.

## The PC hooks it uses (the phone ignores them)

- Headless steps (`platform/headless.c`): `nopointer` (no mouse pointer in shots), `timescale:X` (the shell's clock
  runs at X of real time, `plat_time_scale` in `platform/system.c`), `rec:DIR` / `recstop` (every presented frame to
  `DIR`, through `screen_on_present` in `kernel/screen.c`).
- `LKX_FAKE_CLOCK="YYYY-MM-DD HH:MM"`: the clock stands still (`platform/devices.c`).
- `LKX_FAKE_CAMERA=FILE.ppm`: the fake camera shows that picture (1280x720, sensor order) instead of its test pattern
  (`apps/camera/cam.c`).
