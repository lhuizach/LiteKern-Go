<p align="center">
  <img src="assets/logo.svg" width="96" alt="LiteKern Go logo">
</p>

<h1 align="center">LiteKern X</h1>

<p align="center">
  A small operating system, written from scratch, for the ASUS Eee PC 1000HE netbook.
</p>

<p align="center">
  <img src="docs/screenshots/tour.gif" width="640" alt="LiteKern X in action: opening apps, minimising and restoring a window">
</p>

> **This is the Linux port** (started 2026-10-19): LiteKern X's desktop and apps moving onto the Linux kernel, for Wi-Fi, a browser and Linux apps. The plan and its phases: [`LiteKernX-Roadmap/06-LiteKernX-Linux-Port.md`](LiteKernX-Roadmap/06-LiteKernX-Linux-Port.md). The own-kernel version lives on in `C:\Users\lhuir\LiteKern X`.

## What is it?

LiteKern X is a complete operating system for one 2009 netbook, the ASUS Eee PC 1000HE. There's no Linux or Windows underneath: everything, from the code that starts the machine to the windows on the screen, is written for this project.

It boots in about a second to a clean, modern desktop with a dock, an app menu, and windows you can move around, like on Windows or GNOME.

## Screenshots

<table>
  <tr>
    <td><img src="docs/screenshots/desktop.png" alt="The desktop"></td>
    <td><img src="docs/screenshots/windows.png" alt="Files and Calculator open side by side"></td>
  </tr>
  <tr>
    <td align="center">The desktop</td>
    <td align="center">Two apps at once</td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/appmenu.png" alt="The app menu"></td>
    <td><img src="docs/screenshots/settings-light.png" alt="Settings in the light style"></td>
  </tr>
  <tr>
    <td align="center">The app menu</td>
    <td align="center">Light style, in Settings</td>
  </tr>
</table>

## What it can do

- **Starts fast:** about a second from the boot menu to the desktop.
- **Real windows:** move them, resize them, minimise, maximise or snap them to half the screen, with several apps open at once.
- **A dock and an app menu:** favourites stay in the dock; open apps show a dot underneath.
- **Apps:**
  - **Files** browses the USB stick, makes folders and files, renames and deletes them, and opens text files and pictures (PNG, JPEG, BMP). Any picture can be your wallpaper.
  - **Calculator** does exact decimal sums.
  - **Blocksmith** lets you build programs by snapping blocks together, then runs them: drawings, animations, and games you play with the keys.
  - **Settings** switches between dark and light, six accent colours and five backgrounds. Your choices, and a picture you made the wallpaper, are kept for the next time you switch on.
  - **Log** shows what the system is doing.
- **A lock screen:** a big clock and the date over its own wallpaper, sliding down like a curtain. Lock it with Power, from the power menu or with Super+L; left idle, it locks by itself and the screen goes off.
- **Users:** up to eight people, each with an optional password, added in Settings → Users. With more than one, or a password, LiteKern X starts at a login screen. Then everyone has their own look and their own home folder (`/Users/<name>`); only admins can see other people's files, and Log Out in the power menu hands the EeePC to the next person.
- **Stays up:** if an app crashes or freezes, only that app closes.
- **Shut down and restart** from the power menu.

## Try it

There's no download yet; the first release is coming (see Status). For now you build it yourself on Windows, using WSL:

1. Install [WSL](https://learn.microsoft.com/windows/wsl/install) with Ubuntu.
2. In this folder, open PowerShell and run `wsl sudo bash tools/setup-wsl.sh` once.
3. Run `wsl make run`. LiteKern X starts in a window.

To run it on a real Eee PC 1000HE, see [Testing on the Eee PC](docs/HARDWARE-TEST.md).

## Status

LiteKern X is a work in progress.

- **Done:**
  - Booting on the real Eee PC.
  - The desktop, windows and apps.
  - Themes and wallpapers.
- **Next:**
  - A full test on the real Eee PC.
  - The first release: a download, a website and documentation.
- **Later:**
  - Battery status, sound and USB.

The full plan is in [`LiteKernX-Roadmap/`](LiteKernX-Roadmap/).

## For developers

- [Developing LiteKern X](docs/DEVELOPING.md): building, testing, the VMs and where everything is
- [Making an app](docs/APPS.md): write your own app for LiteKern X
- [The roadmap](LiteKernX-Roadmap/): what's done and what's next

LiteKern X is a clean-slate rewrite of LiteKern v1, keeping its app model (KERN86).
