# LiteKern Go (instructions for any coding agent)

**Read `CLAUDE.md` first.** It is the one maintained description of this project (what it is, the phone, how it boots, how to build and test, the status of every feature, working style). This file used to be a copy of it and went stale, so it is now only a pointer. Before starting a feature, also read `docs/FEATURES-PLAN.md`.

LiteKern Go is a custom Linux-based phone OS for a Samsung Galaxy A5 (2015), model SM-A500FU, for the owner's younger brother. It is not meant for public release, but its GitHub repo is public: never put keys or tokens, IMEI, serial or MAC details in code, docs or git.

## Safety rules (the same as in `CLAUDE.md`; follow them strictly)

- Never run a flashing command (`heimdall flash`, `fastboot flash`, `fastboot boot`, Odin) without the owner's explicit confirmation in chat, every time. Writing to the phone with `phone/update-system.sh --write` needs the owner's yes too.
- Only flash files built for `samsung-a5` / SM-A500FU. Files for the A5 2016 (`a5xelte`) or A5 2017 (`a5y17lte`) are different phones and must never be flashed.
- Do not touch EFS, modem or baseband partitions. The IMEI and modem calibration data are not recoverable from a firmware package.
- Change one thing per flash, so a failure points at one cause.
- Keep the last known-good boot and root filesystem images so the phone can be reflashed fast.
- Download tools only from official sources and scan unsigned tools on VirusTotal before running them.
- Never open, search or list `private/`, or any folder of the owner's holding IMEI, serial or MAC details. Never ask for those values or put them in chat, code or git.
- Say what is unverified instead of guessing, especially for hardware and flashing steps. A PC cannot test the real touch controller, Wi-Fi chip, display driver, brightness, speed on the Snapdragon 410, battery use, or the boot process on this phone.
