# GPU plan

Started 6 Dec 2026. Question: would more GPU work (beyond the browser's compositing and Traffic Racer's 3D) help LiteKern Go? The owner chose "measure first".
Rule for this file, as in `BATTERY-PLAN.md`: **M** = measured, **E** = estimated from measurements (scaling), **G** = guess.

## Short answer

- **Do not GPU-composite the whole shell.** It would not make frames faster (the shell's frames are bound by memory copies, which the GPU path also needs), it needs Mesa in the system image (too big as it comes from Alpine) and it costs battery for no gain. See "Whole-shell GPU compositing".
- **The shell's frame time is a problem in a few places, but they are CPU-side and cheaper to fix on the CPU** (a cached sheet for the apps menu, the control centre, pacing). The first step is a proper measurement on the phone with a small timing build, which needs the owner's yes.
- **Traffic Racer's readback** is the one place where GPU work has a real payoff, but only for one app. Try the already-written `GLD_PBO` switch first (a 5-minute test), then decide on zero-copy.

## What was measured, and how

Sources: (1) the shell's own log on the phone, `/tmp/lkx.log` (read-only ssh, 6 Dec 2026; it holds the `anim:` lines the shell prints for opens, minimises, lock and unlock); (2) a CPU sample of the phone over ssh while the owner used it for about a minute (per-second `/proc/<pid>/stat` ticks of `lkx-shell` and `lkx-webd`, nothing pushed, nothing written); (3) the PC, headless desktop at 720x1280 driven by scripted touches, with a temporary timer around `shell_flush` (the shell's one compose-and-present step). The timer was in a private copy of the source (`git archive HEAD` in WSL); **the repo has no timing code added**. The PC is a Core i5-11400F: not representative, so the phone is estimated from the ratio below.

### PC to phone ratio (M)

Same code, same animation, the shell's own `anim:` line:

| Case | PC | Phone | Ratio |
|---|---|---|---|
| lock (frames drawn as fast as possible) | 517 frames in 323 ms, about 0.6 ms each, slowest 3 | 82 frames in 332 ms, about 4.0 ms each, slowest 14 | about 6.5x |
| unlock | 509 in 320 ms, about 0.6 ms, slowest 3 | 110 in 390 ms, about 3.5 ms, slowest 8 | about 5.6x |
| app open, slowest frame | 3 to 5 ms | 10 to 27 ms (27 was Class Charts' first frame) | 2x to 6x |

So I use **about 6x** from the PC to the phone for the shell's own drawing. One full-screen frame is a 3.7 MB copy plus a panel; on the phone that is about 4 ms, i.e. about 1 GB/s. That is memory bandwidth, not arithmetic.

Note (M, from the code): the shell does not wait for vsync. `d_present` copies into the scanout buffer and sends `DIRTYFB`, which the msm driver ignores for direct scanout (`platform/drm.c`), so frames go out as soon as they are drawn: tearing is possible, and a burst of frames (lock, unlock) runs flat out. Animations are timed by the clock (open 220 ms, minimise 240 ms, 12 frames, about 55 fps), not by the frame count.

### Frame cost per case

PC = measured `shell_flush` time per frame (ms resolution, so rough). Phone = PC x 6 (E). Budget at 60 Hz is 16.7 ms.

| Case | PC avg / max (M) | Phone, estimated (E) | Verdict |
|---|---|---|---|
| Home screen idle | no frames drawn (only the clock at the minute) | the shell used 5 to 10 ticks a second (5 to 10% of a core) while the screen was on and nothing moved (M, see below) | something besides drawing; look into it |
| Home page swipe | 2.4 to 3.0 / 4 | 14 to 18 ms | borderline |
| Apps menu (swipe up, scroll) | 1.6 to 5.1 / up to 6 | 10 to 30 ms | over budget on the heavier frames: about 30 to 60 fps |
| Control centre sliding | 4.1 to 5.0 / up to 8 | 25 to 30 ms, up to 48 | over budget: about 20 to 40 fps |
| Settings page scroll (the shell's compose only) | 2.0 to 2.5 / 3 | 12 to 15 ms plus the app's own redraw, which is not in this number | borderline |
| Files list scroll | 1 / 1 to 4 | 6 ms plus the app | fine |
| Open / minimise app animation | slowest 3 to 5 | slowest 10 to 27 (M, from the phone's log) | one or two dropped frames at the start |
| Lock / unlock | 0.6 | 3.5 to 4 (M) | fine |
| Switcher / Recent apps (blurs once, then moves) | 6 to 7 slowest | about 40 ms for the first frame (E) | one slow frame, then fine |
| LiteSuite page scroll | **not measured** (the page is drawn by the app; the PC test image has no document) | unknown | needs the on-phone timing build |
| Browser | **not measured here**. Known from `BROWSER-PLAN.md`: GPU compositing about +45% (49 fps vs 34 at 85% on the PC bench); on the phone the page's JavaScript and Cairo painting dominate, not the shell | | not a shell problem |

Phone CPU sample while the owner used it (M, 58 s, one second per row; I do not know which second was which action): `lkx-shell` used about 100% of one core (92 to 100 ticks a second) for 6 of 58 seconds, and 60 to 76% for several more; the machine as a whole was never above 30% busy (four cores). So during a long scroll the shell is the limit and it is **one thread on one core**; the other three cores are idle. `lkx-webd` (the Class Charts engine, still running in the background) used a steady 4 to 9 ticks a second (about 5% of a core) all the time, even when nothing was shown. That matches the battery work: it is a standing cost with the screen on.

What I could not get: per-frame times on the phone for the apps menu, Settings, LiteSuite and the control centre. The phone's log has no lines for them (the shell only logs window drags, animations and the switcher). The 6x scaling is a good guide to size but not a number to quote.

## Where the time goes (shell)

- **M**: a shell frame is a copy of the kept screen plus the panel that moves (`compose`), then `screen_present` copies the changed box into the scanout buffer. On the phone that is about 1 GB/s. That is already close to what the Cortex-A53 and its memory manage for plain copies.
- **M** (code): the shell is single-threaded and the apps draw in their own processes into shared pixel buffers; the shell copies those into place. So one scroll frame is the app's draw (in the app's process, on another core) plus the shell's copy (one core).
- **G**: during a fast scroll the shell redraws once per touch event rather than once per 16 ms. Touch reports come at 60 to 100 Hz, so this could be doing more frames than the screen can use. Check `desktop_input_mouse` and the main loop in `platform/main.c`. If true, pacing to one frame per 16 ms would cut shell CPU without any GPU.
- **G**: the sheets (apps menu, control centre) are redrawn from their parts every frame (icons, text, rounded cards). A pre-drawn surface moved by blitting, as Melon Knife does (`make_pictures`), would turn a 25 ms frame into one copy of about 4 ms.

## Traffic Racer and the readback

What limits it to about 27 to 36 fps: `glReadPixels` in `lkx-gld` (`read_back`, `phone/sandbox/gld.c`), which the notes already say. Facts and guesses:

- **M** (code): the helper renders at 75% of 1280x720 (960x540, about 2.1 MB a frame), calls `glReadPixels` into a shared-memory slot, then the app upscales it on the CPU into its own window.
- **Not measured**: the split between GPU draw, readback and the app's upscale. The app logs `trafficracer: draw avg N ms` to the Log app every 150 frames (that is the app's side); the helper logs nothing. The numbers need one run.
- **G**: the readback costs most of the frame. Freedreno resolves the tile memory to a buffer and the CPU then reads it from uncached memory, which on this kind of SoC is slow (order of 100 to 300 MB/s, so 7 to 20 ms for 2.1 MB).
- **Already in the code, never recorded**: `GLD_PBO=1` double-buffers the read through a pixel buffer object so the copy overlaps the next frame's draw (one frame later on screen). A single run with the variable set would show whether it helps. Needs `lkx-gld` started with the variable (in the sandbox, so over ssh on the phone; it changes nothing on disk) and the owner playing for a minute.
- **Zero-copy** would be: `lkx-gld` renders into a GBM buffer created for scanout (`gbm_bo_create` with `GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING`), exports it as a dmabuf, passes the fd to the shell over the existing socket (`SCM_RIGHTS`), and the shell shows it on a display plane or imports it (`drmPrimeFDToHandle`, `drmModeAddFB2`) instead of copying it. The game is full screen and bare, so one plane suffices.
  - **Gain (G)**: the readback and the app's upscale go away; the cost left is the GPU draw. Plausibly 60 fps if the Adreno 306 renders a frame in under 16 ms at 75%. Not known: the GPU's own draw time has never been measured (it needs `GALLIUM_HUD` or a GL timer query in the helper).
  - **Risks**: the game is landscape on a portrait panel, and the mdp5 planes may not rotate (E: the old msm mdp5 driver supports rotation only on some planes; not checked). The shell's own picture still has to be shown (overlays, the status bar, volume pop-up, notifications): a plane under or over it, which means the shell stops owning the whole scanout while the game runs. The shell would need KMS atomic or legacy plane calls, which it does not use now (a single dumb buffer). That is a big change for one game.
  - **Effort (G)**: GBM and dmabuf export in the helper: 1 to 2 days. Shell plane support, rotation, overlays: 3 to 5 days, and the highest risk of the lot.

## Whole-shell GPU compositing

What it would need:

- **Mesa (freedreno) and EGL/GBM in the system image, or loaded from `/extras`.** M (from the phone): in the sandbox, `libgallium-24.2.8.so` is 30.2 MB, `libLLVM-19.so` 144.4 MB (Alpine links Mesa's software renderer against LLVM), `libEGL` 0.33 MB, `libgbm` 0.07 MB, `libglapi` 0.33 MB, `libdrm_freedreno` 0.07 MB. The boot partition has about 31 MB free and the initramfs is about 17.5 MB (it is in RAM). So Alpine's Mesa does not fit, and LLVM alone is five times the free space. **G**: a Mesa built with only the freedreno driver and no LLVM would be about 8 to 15 MB. Building Mesa inside Buildroot is possible but it is a new, large piece of the build and I have not tried it.
- **Boot order.** the splash and the shell start from the initramfs, and `/extras` is mounted later by `lkx-start`. Mesa kept in `/extras` would mean a GPU shell cannot start until that disk is mounted, so it would need the CPU renderer as a fallback anyway.
- **Memory (G).** A GL context and Mesa add 30 to 60 MB resident to the shell. Free memory today is about 1.1 GB, so this is affordable.
- **The apps are CPU pixel buffers.** Each app's window would have to be uploaded as a texture every time it changes: a 3.7 MB upload for a full screen, the same memory traffic as the copy done now. So the GPU would not remove the copying; it would add an extra hop. Only the shell's own animations (sliding sheets, blurs) could move to the GPU, and those are the parts the design deliberately keeps flat.
- **Presenting.** The result has to reach the screen: a readback (the same slow copy as Traffic Racer) or scanout from the GPU buffer, which is the same plane and buffer-ownership change as above.
- **Battery (G).** The GPU is idle and powered down today (M: `devfreq` shows no transitions with 3D idle). Keeping a GL context and drawing every shell frame on it wakes the GPU for every animation and touch; the Adreno at 200 to 400 MHz plus the IOMMU and bus is likely to draw more than the CPU doing a 4 ms copy once. I cannot measure it (the gauge gives only percent and voltage), and nothing here argues the GPU would be cheaper for this work.
- **Is the shell's frame time a problem?** Mostly no: the phone's lock, unlock and open/close animations are fast (M). The apps menu and control centre probably miss 60 fps on their heavier frames (E), and a long scroll drives one core to 100% (M). Those are worth fixing, but the fix is less work per frame, not a different processor.

## Recommendation

1. **Measure on the phone** (needs the owner's yes: the shell is in the system image, so it is a `--write system` with the previous system kept, as always). Keep the timer I used, behind an environment variable (for example `LKX_FRAME_STATS=1`, a once-a-second `frame: N frames, avg, max, over16` line in `/tmp/lkx.log`), plus a line in LiteSuite and the control centre's redraw. Effort: 1 hour. Risk: low, off by default. This replaces every "E" above with a number.
2. **If the frame lines confirm the apps menu and control centre are over 16 ms**, in this order (each is CPU-only, changes one thing, easy to flash back):
   - Pace redraws to the screen (one frame per 16 ms, newest touch position only) and add a vsync-ish wait before present to stop tearing. Effort: 0.5 to 1 day. Gain (G): large on CPU use during scrolling, none on a single frame. Risk: low.
   - Cache the apps sheet and the control centre as pre-drawn surfaces; scroll and slide them by blitting. Effort: 1 to 2 days. Gain (G): frames of about 4 ms instead of 25 to 30 ms. Risk: medium (memory for the cached surfaces: a full-screen surface is 3.7 MB; and icons that change, like the clock, must invalidate it).
   - Check the compiler flags (`-mcpu=cortex-a53`, `-O2`, `-ftree-vectorize`) and whether the blit loops use wide copies. Effort: 0.5 day. Gain (G): up to 1.3x on copies, not more.
3. **Traffic Racer**: run once with `GLD_PBO=1` and note the fps (needs the owner to play for a minute; nothing is installed). If it helps (G: maybe 35 to 45 fps), keep it as the default, 5-minute change. Only if it does not, and the owner cares about 60 fps in that one game, consider the zero-copy design above. I would not start it before the shell work: it changes how the shell owns the screen.
4. **Do not build** GPU compositing for the shell, a general GL path for apps, or Mesa in the system image. Revisit only if a second app needs real 3D, as the features plan already says, or if the measurement in step 1 shows the CPU cannot get under budget after step 2.
5. **Separately, for the battery work** (it showed up in the sample): `lkx-webd` for Class Charts runs at about 5% of a core while it is in the background and the screen is on, and the shell uses 5 to 10 ticks a second on an idle home screen with the screen on. Both are worth a look in the battery plan; the owner said it is paused, so only noted.

## Not verified

- Every "E" and "G" above. No per-frame phone times exist for the apps menu, Settings, LiteSuite, the control centre, or the Browser's shell side.
- The ratio of 6x comes from three animations (lock, unlock, app open); the apps menu and control centre may be more or less memory-bound than those.
- Whether the shell redraws per touch event (G).
- The size of a freedreno-only Mesa, the Adreno's own draw time, and whether mdp5 planes can rotate.
