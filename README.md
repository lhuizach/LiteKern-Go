<p align="center">
  <img src="assets/logo.svg" width="96" alt="LiteKern Go logo">
</p>

<h1 align="center">LiteKern Go</h1>

<p align="center">
  A custom Linux-based phone OS with its own touch GUI, for the Samsung Galaxy A5 (2015), SM-A500FU.
</p>

<p align="center">
  <img src="docs/screenshots/phone-home.png" width="170" alt="Home screen">
  <img src="docs/screenshots/phone-lock.png" width="170" alt="Lock screen">
  <img src="docs/screenshots/phone-controlcentre.png" width="170" alt="Control centre">
  <img src="docs/screenshots/phone-drawer.png" width="170" alt="Apps menu">
</p>
<p align="center"><sub>Home, lock screen, control centre and apps menu (screenshots of the shell running on the PC at 720x1280)</sub></p>

> Built for one person's younger brother. It is not meant for public release. Accepted trade-offs: some parts are buggy, and Android apps (APKs) will not run.

## What is it?

LiteKern Go boots the phone straight into Linux. There is no Android underneath and no launcher on top.

Boot order, bottom to top:

1. **Samsung bootloader**: untouched. Gives you download mode and loads lk2nd.
2. **lk2nd** (msm8916-mainline, 23.1): a small second-stage bootloader in the BOOT partition. Borrowed.
3. **Linux 6.12.1-msm8916**: built from the Nura v26.06 `samsung-a5` config and device tree, plus our own patches in [`phone/kernel/`](phone/kernel/) (rear and front camera, backlight, sound, camss fix).
4. **`lkx-start`**: our own init, built with Buildroot.
5. **`lkx-shell`** and the apps: our own touch GUI, in C, drawn in software straight to the DRM framebuffer with touch read from evdev.

It is the phone sibling of LiteKern X and keeps its look and feel, reworked for a 720x1280 portrait touchscreen: Adwaita-dark, flat and solid (no blur or glass, which is too slow on the Cortex-A53).

## Target device

| | |
|---|---|
| Model | Samsung Galaxy A5 (2015), SM-A500FU, BTU (UK) |
| Chip | Snapdragon 410 (MSM8916), 64-bit Cortex-A53, Adreno 306 (build for aarch64) |
| Memory | 2 GB RAM, 16 GB storage plus microSD |
| Screen | 5 inch, 720x1280 |

Memory is tight, so there are no heavy toolkits or long-running background services.

## What works

- **Hardware:** display, touch (with two-finger pinch), brightness, Wi-Fi, sound (loudspeaker, earpiece, headphones, mic), rear and front cameras, accelerometer, USB networking and file transfer (MTP).
- **Shell:** boot splash, first-run setup, lock screen with PIN, home screen with widgets, folders and edit mode, apps menu, control centre, on-screen keyboard, sound modes (Sound, Vibrate, Silent), airplane mode, auto-lock.
- **Apps:**
  - **Files**, **Gallery** (pinch zoom, video playback), **Camera** (photo and video, autofocus), **Music** (local plus an online tab), **Weather**, **Clock**, **Calculator**, **Task Manager**
  - **Browser** (real JavaScript, WPE WebKit in a sandbox on the phone's extras area) and **Class Charts** (the school's site as its own app)
  - **LiteSuite** (reads and edits text, Word and spreadsheet files; reads PDFs)
  - **R3lay** (text chat client), **LiteConnekt** (pair with a LiteKern X computer and send files)
  - **Family** (screen-time activity, limits and parental controls, with a server and an Android app for the parents)
  - **Settings**
  - **Games:** Snake, Brickfit, Stackfall, Melon Knife, Traffic Racer (3D on the GPU)
- **Not planned early or not built:** calls, mobile data, Bluetooth audio, USB-OTG, Android apps.

The detail on every feature is in [`CLAUDE.md`](CLAUDE.md) and [`docs/FEATURES-PLAN.md`](docs/FEATURES-PLAN.md).

## Status

- The phone boots our system from its own storage, takes touch input and joins Wi-Fi (proposed v1, working since 7 Nov 2026).
- Current work: polish, the UI overhaul, and the brother's extras.
- The way back to stock Android has never been tested. The stock BTU firmware is downloaded, and flashing it needs Odin or Heimdall from download mode.

## Safety

Flashing can brick a phone. In short:

- Only flash files built for `samsung-a5` / SM-A500FU, never the A5 2016 or 2017.
- Never touch the EFS, modem or baseband partitions.
- Change one thing per flash and keep the last known-good images.
- The Samsung bootloader is never modified. lk2nd lives in BOOT, and our whole system lives in USERDATA.

The full rules are in [`CLAUDE.md`](CLAUDE.md).

## Developing

The shell runs on a PC desktop first, at 720x1280 with the mouse as the touchscreen:

```
make -f platform/Makefile run        # run the shell on the PC
bash tools/check-app.sh NAME         # check one app
bash tests/linux/test-linux.sh       # the full test suite
```

On the phone:

```
bash tools/push-app.sh NAME                  # put one app on the running phone over ssh (lost at restart)
bash tools/build-system.sh                   # build the system image
phone/update-system.sh --write system        # make a change permanent (needs the owner's yes)
```

The build uses WSL2 Ubuntu (kernel, Buildroot, cross-compiling). Flash from native Windows tools, not from WSL.

A PC cannot test the real touch controller, Wi-Fi chip, display driver, speed or battery use.

## Docs

- [`CLAUDE.md`](CLAUDE.md): the project's full notes, safety rules and history
- [`docs/NEW-APP.md`](docs/NEW-APP.md) and [`docs/APPS.md`](docs/APPS.md): making an app (KERN86 `.lkx` format)
- [`docs/FEATURES-PLAN.md`](docs/FEATURES-PLAN.md): upcoming features and their status
- [`phone/README.md`](phone/README.md): the phone tools
- [`docs/FAMILY-PLAN.md`](docs/FAMILY-PLAN.md), [`docs/BROWSER-PLAN.md`](docs/BROWSER-PLAN.md), [`docs/LITESUITE-PLAN.md`](docs/LITESUITE-PLAN.md), [`docs/LITECONNEKT.md`](docs/LITECONNEKT.md): the bigger features
