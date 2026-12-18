# Features plan

Status as of 2 Dec 2026. Each feature shows where it stands and what we're doing next. Details live in the linked docs. Update this file when a feature changes state.

Status key: **Done** (on the phone, owner confirmed), **On phone** (in the image, not fully confirmed), **Built** (on PC, not on the phone yet), **Planned**, **Parked** (deliberately later).

## Brother's extras

| Feature | Status | What we're doing next |
|---|---|---|
| Traffic Racer (3D view via `lkx-gld`) | Done (owner, 23 Nov) | None. |
| Adreno GPU for apps | Works for Traffic Racer through the `lkx-gld` helper; no general GL path for apps. Measured 6 Dec: GPU-compositing the shell would not help (`docs/GPU-PLAN.md`) | Owner's yes for an on-phone frame-time build; fix the apps menu and control centre on the CPU if they are over 16 ms; try `GLD_PBO=1` for Traffic Racer. |
| Snake | Done | None. |
| Brickfit (block puzzle) | Done | None. |
| Stackfall (falling blocks) | Done (owner says it works) | None. |
| Melon Knife | Done (owner, 28 Nov) | None. |
| R3lay (messaging) | Text chat done in `apps/r3lay/` | Calls unlikely. Keep it text-only for now. |
| Class Charts | Works in the Browser (owner, 5 Dec: pretty smooth); no own client. Now an app of its own showing just the site, with no top bar: tested on the PC with a stand-in engine and written to the phone; the owner says it works (5 Dec) | The sign-in stays after closing the app (owner, 5 Dec). See "Class Charts" below. |
| Weather | Done | None. |
| Music (Audius online tab, MP3, full-screen player, album art) | Done (owner, 28 Nov, MP3 playback); the player and art tried on the phone 13 Dec (owner: all good) and written to the system | Confirm after a restart. |

### Class Charts (checked 5 Dec 2026, reading only; nothing sent to their service)

- **Data:** the community's unofficial docs (classchartsapi.github.io/api-docs) list homework, behaviour points, timetable, detentions, attendance, announcements and rewards for a student. Their JavaScript library (last commit May 2026) says detentions and attendance are untested.
- **Login:** the student's school code and date of birth, posted to `classcharts.com/apiv2student/login` with a required `recaptcha-token` field. The docs and the library send the placeholder `no-token-available`.
- **Why not our own client:** it would mean sending a made-up token to a field that is there for a bot check. We don't do that. It is also undocumented, so it can change without notice.
- **Terms:** not found for students. The login page's terms link now leads to Tes's terms for schools (no clause on third-party apps found there); `classcharts.com/terms` sits behind a verification page, not read.
- **Instead:** the official student site, `https://www.classcharts.com/student/login`, in the Browser app, with an icon of its own (below). The owner tried it on the phone (5 Dec): pretty smooth, as the site is very minimal. Not reported: logging in and staying logged in after a restart.
- **The app** (`apps/classcharts`, 5 Dec): the Browser's code built for one site (`#define LKX_SITE`, then it includes `apps/browser/browser.c`). The whole window under the status bar is the page: no header bar, address, buttons or tabs. The phone's Back key goes back as far as the page it arrived on; a tap retries if the engine fails. (A first version, an icon that opened the Browser, was written to the phone the same day; the owner wanted it without the Browser's bar. The system before that is `~/lkx-phone/backup/initramfs-2026-12-05-before-classcharts`.)
- **On the phone:** written to the system 5 Dec with the owner's yes (the one before is `~/lkx-phone/backup/initramfs-2026-12-05-before-classcharts-app`).
- **One engine at a time:** whichever of Browser and Class Charts is in front stops the other's engine and starts its own; the other starts again, on the page it was on, when it is next in front. So switching between them means a wait.
- **Limits:** links that leave the site open in the app, with no address shown, so blocking only Browser in the family controls doesn't stop that. Cookies are saved by `lkx-webd` in `/root/lkx-cookies.sqlite` in the sandbox, for the Browser too: compiled on the phone 5 Dec with the owner's yes (the engine before is beside it, `lkx-webd.prev`). Tested there with a server on the phone itself: after an engine restart the old engine sent no cookie back, the new one sent the lasting one. Cookies a site gives only until the browser closes are still forgotten. The owner says he stays signed in to Class Charts after closing and reopening it (5 Dec); how long Class Charts keeps that sign-in isn't known.
- A client of our own would be worth a new look only if the school or Tes gave permission and a proper way to log in.

## Email and accounts

| Feature | Status | What we're doing next |
|---|---|---|
| Email (Gmail IMAP/SMTP, Mail app, OS sender) | Planned | See [EMAIL-PLAN.md](EMAIL-PLAN.md). Next: PC test of Gmail with curl. |
| LiteAccount (Supabase Auth) | Planned | See [ACCOUNT-PLAN.md](ACCOUNT-PLAN.md). Owner to create the Supabase project. |
| Google sign-in (OAuth) | Planned | See [ACCOUNT-PLAN.md](ACCOUNT-PLAN.md). Owner to create the Google Cloud project. Check the device-flow question first. |

## Browser

| Feature | Status | What we're doing next |
|---|---|---|
| Browser on WPE WebKit with GPU compositing | Done (about 45% faster than software) | The GPU change is in the source and the system has been written several times since; not looked at on the phone. |
| Pinch zoom | Planned | Not started. |
| Tabs | Planned | Not started. |
| Desktop-site button | Planned | Not started. |
| Dock Web icon | Done (14 Nov) | The phone's dock has Browser; the PC build keeps NetSurf's Web. |

## Office (LiteSuite)

| Feature | Status | What we're doing next |
|---|---|---|
| Text files (open, edit, save) | Done (owner, 27 Nov) | None. |
| Word reading and editing (`.docx`) | Done (owner, 27 Nov) | None. |
| Spreadsheets (`.xlsx`) | Done (owner, 30 Nov; small files are smooth) | Large files not tried. |
| PDF reading | Works on the phone (owner, 30 Nov, test PDF); in the system (owner, 30 Nov) | No real PDF reported tried. See [LITESUITE-PLAN.md](LITESUITE-PLAN.md). |
| Slides | Planned, later phase | Not started. |

## Camera

| Feature | Status | What we're doing next |
|---|---|---|
| Rear and front cameras, photos | Done | None. |
| Video recording and playback | Built 10 Dec 2026 (PC only: a made-up camera, `LKX_FAKE_CAMERA=1`); not on the phone | Camera's Photo / Video switch records Motion JPEG in an AVI (360x640, about 15 pictures a second, mono sound from the mic) to Pictures/Camera; Gallery plays it. Not tried on the real sensor, mic or speaker. See "Work of 10 Dec 2026" in `CLAUDE.md`. |
| Front camera autofocus | Planned | No autofocus yet. |
| Lens shading and white balance | Planned | Tuning not started. |
| Digital zoom | Parked | Later. |
| JPEG for the big photo mode | Parked | Later. |
| Faster photo saving | Parked | Later. |

## Sound and media

| Feature | Status | What we're doing next |
|---|---|---|
| Speaker, earpiece, mic, headphones | Done | None. |
| System sounds, keyboard sounds | Done (owner, 28 Nov, keyboard sounds work) | Watch for lag when typing fast; no report yet. |
| Bluetooth audio | Planned, not built | Not started. |

## Home screen and system

| Feature | Status | What we're doing next |
|---|---|---|
| Home edit mode redo (categories, Done at the top right, smooth zoom) | Planned (18 Dec) | Plan in `docs/HOME-EDIT-PLAN.md`; decisions made 18 Dec (three categories, no wiggle, clock alignment lines). |
| Icon packs (Default, Aero, Garage, Minimal, Arcade) | Planned (18 Dec) | Plan in `docs/ICON-PACKS-PLAN.md`; decisions made 18 Dec (Arcade, matching wallpapers, edit mode and Settings, everywhere). |
| Folders, apps menu | Done (owner, 19 Nov) | Folder rename is not built. Full suite rerun 30 Nov: all 62 pass. |
| Drive over USB (MTP "Phone" folder) | Done (owner, 27 Nov) | Unverified: speed and how long the screen pauses during large copies. |
| Files over USB (MTP) | Done (27 Nov) | Replug into the PC to confirm it still works. |
| First-run setup | Done in code | Never tried on a fresh flash. Test on a fresh flash when the owner agrees. |
| Cover screen | Done (owner, 26 Nov) | None. |
| UI overhaul (apps in the old look into the Settings look, then home dock, lock screen, control centre, notifications, app switcher) | Phases 1 to 3 written to the system 13 Dec; phase 3 (Clock, Music) not yet seen after a restart | See [UI-OVERHAUL-PLAN.md](UI-OVERHAUL-PLAN.md). Next: phase 4 (Gallery, Camera, LiteConnekt, LiteSuite's start page). |
| Settings app remake (new look, titles and back button, Wallpaper page, Wi-Fi switch) | All six phases done. Phases 1 to 5 and the Wi-Fi loading ring work on the phone (owner, 1 Dec); the battery time-left estimate works on the phone (owner, 1 Dec) | See [SETTINGS-PLAN.md](SETTINGS-PLAN.md). Light style and the six accents checked on the PC (1 Dec), nothing to change. Nothing left. |
| Space between the grid and the dock | Done (owner, 30 Nov) | None. |
| Battery percentage on the lock screen | Done (owner, 30 Nov) | None. |
| Auto-lock in place of the screen saver | Done (owner, 30 Nov) | None. |
| Home button and double tap wake the screen | Done (owner, 30 Nov) | Watch for pocket wakes; none reported. |
| Key lights (Settings > Display > Key Lights: off, on, or lit when touched) | Done (owner, 2 Dec) | None. |
| Brightness slider in Settings sometimes blacks the screen | Known bug (owner chose to leave it, 1 Dec) | The control centre's slider never does it. The mdp5 driver logs an underflow each time. |
| LiteConnekt (pair with a LiteKern X computer, send files both ways) | On phone (written 1 Dec; the pairing survives restarts, owner's phone, 2 Dec) | See [LITECONNEKT.md](LITECONNEKT.md). What else the owner has tried isn't recorded. |
| Battery optimisation | Survey done 2 Dec (read-only); no drain measured yet | See [BATTERY-PLAN.md](BATTERY-PLAN.md). Userland is already near idle with the screen off; the kernel has no suspend (`CONFIG_SUSPEND` off), the likely big win. Next: timed drain runs with the phone unplugged. |
| Airplane mode, sound modes | Done (owner, 26 Nov) | None. |
| USB-OTG | Planned | Not started. |

## Family controls

| Feature | Status | What we're doing next |
|---|---|---|
| Family controls phase 1: Activity (screen time per app, last 7 days; blocks nothing) | Done (owner, 2 Dec: it all works after a restart) | See `docs/FAMILY-PLAN.md`. |
| Family controls phase 2: parent PIN, daily limit, bedtime, app and games limits, block, lock now, bonus time, "2 more minutes" once a day for each limit | Done (owner, 3 Dec: all works) | None. See `docs/FAMILY-PLAN.md`. |
| Family controls phase 3: the parents' Android app, working from anywhere | In progress (decisions 4 Dec: sign-in plus a code; pop-up for requests) | Step 1, the server, is done and tested (4 Dec). Step 2, the phone's linking screen and sync, is built, tested on the PC and written to the phone (4 Dec). The phone got a linking code from the real server (owner, 4 Dec). Step 3, the parents' page, is built and tried on the PC against a made-up server (4 Dec). The owner used it with the real server and phone (4 Dec): it works, but looked horrible (a beta). Redesigned the same day (PC only) and the owner accepted the look. Step 4, the Android app, is planned ("The Android app: plan"); The build tools are installed and the app is written (4 Dec). The test app ran on an Android phone over USB against the made-up server. Version 1.1 was signed and installed (5 Dec) and reaches the real server (owner). Clock and Family time was missing from Today: fixed, written to the phone and seen working (owner, 5 Dec). Next: after both parents have sign-ins, turn new sign-ups off in Supabase; Step 5, the pop-ups: works: a real pop-up arrived on a test phone (owner, 5 Dec). App 1.4 (with the phone's app icons, Class Charts' too) is signed for the parents (5 Dec); the icons aren't seen on a phone yet. See `docs/FAMILY-PLAN.md`. |
| Family controls phase 4: website rules | In progress (5 Dec): rules, Family app pages and the adult-site DNS switch built and tested on the PC; not on the phone | Next: the engine trial, then filtering in `lkx-webd`, then the server and parents' app. See "Phase 4" in `docs/FAMILY-PLAN.md`. |

## Stock restore

| Feature | Status | What we're doing next |
|---|---|---|
| Restore to Android | Untested | The owner chose to skip testing it (7 Nov). Revisit when there's a reason. See CLAUDE.md. |

## Not planned

- Calls and mobile data: hard on mainline Linux, not planned early.
- Android APK games and Waydroid: heavy on 2 GB RAM and unverified on this kernel.

## Cheap blur (17 Dec 2026)

Built: the blur-once version below, for the control centre, power menu, Recent apps and About Phone. Still for later:
blur over moving content, the apps menu, and the GPU. Times are estimates.

- **On the CPU first:** shrink what's behind to a quarter or an eighth, box-blur it with running sums, scale it back
  up, tint it. The blur itself is nearly free at that size; shrinking and scaling up are the cost (guessed 10 to 20 ms
  for a full screen with NEON). Over a still picture, make it once when the panel opens. Over moving content, redo
  only the panel's area, 20 to 30 times a second.
- **GPU later:** the Adreno 306 blurs cheaply, but the shell draws on the CPU, so each frame would be uploaded and
  read back, and the readback is what limits Traffic Racer (`docs/GPU-PLAN.md`). It pays off only if the GPU puts the
  picture on screen itself (a compositor rewrite, with Mesa moved into the system image).
- Measure on the phone before choosing.
