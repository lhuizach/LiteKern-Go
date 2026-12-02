# Battery plan

Started 2 Dec 2026. Goal: the A5 lasts longer per charge without weakening Auto-Lock, double-tap wake or key lights.
Rule for this file: **M** = measured on the phone, **G** = guess. A fix stays only if it can be shown to help.

## What the hardware lets us measure

The A5's gauge (`rt5033-battery`) gives percent, status and voltage only (`voltage_now`, `voltage_avg`, `voltage_ocv`). No current, no charge counter. So drain is percent (or voltage) over a timed run on battery. That is rough: 1% is about 25 mAh of a 2300 mAh pack, the percent steps are irregular, and voltage sags under load. Runs shorter than about an hour only say "same or different", not how much. Nothing can be measured while the phone is on the charger.

## Survey of 2 Dec 2026 (read-only ssh over Wi-Fi, phone on the charger at 40%, screen off, 32 min up)

CPU and idle
- M: governor `schedutil`, 200 to 998.4 MHz, four cores. Over 60 s with the screen off the CPUs were about 98.5% idle (jiffies from `/proc/stat`), and the time in `time_in_state` was almost all at 200 MHz. Frequency scaling is not a problem.
- M: cpuidle works: WFI plus `cpu-sleep-0` (the deep state); cores sat in the deep state nearly all the time (state1 time grew by about 60 s of each 60 s).
- M: `NO_HZ_IDLE`, `HZ=300`, menu governor, `WQ_POWER_EFFICIENT_DEFAULT=y`. All fine.
- M: **`# CONFIG_SUSPEND is not set`** and `/sys/power/state` is empty. The phone cannot suspend to RAM at all, so with the screen off it only ever idles. That is the biggest structural cost (see proposal K1).

Background (60 s, screen off)
- M: CPU ticks used (100 = 1 s of one core): `lkx-shell` 59, `wpa_supplicant` 17, a `sh` 13 (the ssh session itself), `lkx-connektd` 11, everything else under 5. So the userland total is about 1% of one core. Little to win here.
- M: `lkx-shell` wakes at least once a second when idle (`sleep_ms` in `platform/main.c`), and `charger_tick` reads the charger every 500 ms, `net_poll`, `kmsg_poll`, `connekthost_poll` and `autolock_poll` run on every wake. G: each wake is tiny; saving them is worth well under 1% of the battery per hour.
- M: `lkx-connektd`, `umtprd`, `lkx-drivefs`, `wpa_supplicant` and the shell are all blocked in poll/select (no busy loops). `lkx-sfx`, weather and music helpers were not running.
- M: two I2C buses interrupt about 4 times a second with the screen off: i2c-7 (`mms345l`, the touch chip) and i2c-5 (`bmc150_accel` / `bmc150_magn`). The accelerometer's IIO buffer is off and the shell holds no IIO file open, so what is reading i2c-5 is unknown (G: the driver's own polling, or runtime-PM autosuspend). The touch ones are the chip kept on for double-tap wake (expected). G: both are cheap (microamps to a few mA).

Radios and others
- M: Wi-Fi power save is already `on` (`iw dev wlan0 get power_save`). TX power 20 dBm.
- M: the USB gadget (network plus MTP, `umtprd`, `lkx-drivefs`) is bound to the controller (`ci_hdrc.0`). `CONFIG_USB_AUTOSUSPEND_DELAY=2`. G: with no cable the controller is idle and costs nearly nothing.
- M: GPU (`1c00000.gpu`) devfreq shows 80 ms at 400 MHz and no transitions, so it is idle and powered down while nothing draws 3D.
- M: zram 768 MB, 0 used. 1.66 GB free. No swap traffic.
- M: backlight `panel` level 30 of 61 (screen currently off, `bl_power=4`).
- M: temperatures 26 to 35 C. Nothing hot.

## Not yet measured (needs the phone on battery)

I could not measure drain: the phone was charging. Needed, each as its own timed run, 60 min or more, same Wi-Fi, nothing pushed, ssh logged in only at the start and the end (ssh over Wi-Fi keeps the radio busy, so sample, disconnect, wait, sample):
1. Screen off, Wi-Fi on, locked (the common standby case).
2. Screen off, airplane mode (Wi-Fi off). The difference is the Wi-Fi cost.
3. Screen on at 50% brightness on the home screen, nothing moving.
4. Screen on, Browser or a game (to see how much software rendering costs).
Record percent and `voltage_avg` at the start and the end, plus `/proc/stat` jiffies and cpuidle time to know how busy the CPU was.

## Ranked list of ideas

| # | Idea | Expected gain | Change | Risk | Status |
|---|------|---------------|--------|------|--------|
| 1 | **K1: kernel suspend.** Enable `CONFIG_SUSPEND` and `PM_SLEEP`, make Wi-Fi (wcn36xx), the touch chip (wake IRQ for double tap), Power and Home keys, and the RTC wake the phone, and have the shell suspend after the screen has been off for a few seconds | G: the big one. Standby could go from tens of mA to a few mA; the single largest win | Kernel config plus maybe a patch, a kernel build, and a flash of the boot partition files | High: every driver on the A5 must suspend and resume (display, touch, Wi-Fi, USB, sound, camera); a bad resume means a hang that needs a long power-hold. Double-tap wake needs the touch IRQ marked wake-capable. | Proposal only. Not to be done in this task. |
| 2 | **K2: check the idle states.** `cpu-sleep-0` is used, but whether it is a real power collapse (PSCI) or just clock gating is unknown. Read the device tree and the kernel's PSCI/`cpuidle-psci` settings | G: small to medium | Device tree | Medium: wrong idle states hang the CPU | Proposal only. |
| 3 | Shell wake rate with the screen off: stop the 500 ms charger read and the 1 s wake when nothing is due (sleep until the next real deadline, such as the clock minute, an app timer, or an alarm) | G: small (the shell used about 1% of one core) | `platform/main.c` (`sleep_ms`, `charger_tick`) | Low if the charger wake and clock tick stay | Candidate; only worth keeping if run 1 shows a difference, which it probably will not. |
| 4 | Screen-on cost: lower default brightness, shorter default Auto-Lock, no redraw while the screen is unchanged | G: screen-on time is the real consumer; the backlight is probably more than the whole SoC at standby | Defaults only | Low, but it changes how the phone feels, so it is the owner's call; do not weaken Auto-Lock | Needs run 3. |
| 5 | Wi-Fi power save is already on. Could the radio be switched off when the screen has been off for a long time (like airplane mode)? | G: medium, if run 2 shows Wi-Fi is a big part | Shell policy | Medium: LiteConnekt, ssh and notifications would stop while it is off | Needs run 2, and the owner's decision. |
| 6 | The unexplained 4/s interrupts on i2c-5 (accelerometer) with the screen off | G: very small | Find the reader; if the driver polls, set its runtime PM or drop the module while no app needs it | Low | Find out who reads it first. |
| 7 | Stop the USB gadget (`lkx-usb-files`) when no cable is plugged in | G: very small | `lkx-start` / shell | Low-medium: replugging must bring it back | Skip unless run 1 says otherwise. |

Not worth doing (measured): CPU governor and frequency limits (CPU is already at 200 MHz and 98% idle when the screen is off), zram (idle), GPU (idle), Wi-Fi power save (already on).

## What happens next

1. Owner unplugs the phone and says when; the four timed runs above are done (read-only, ssh at the ends only).
2. With those numbers, only the userland fixes that show up as a difference are made, one at a time, each pushed with the owner's yes and measured again.
3. K1 and K2 are written up for a separate kernel session; the owner decides.

## Log

- 2 Dec 2026: survey above; no change made to the phone or the code.
