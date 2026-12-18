#!/usr/bin/env bash
# LiteKern X on Linux (LiteKernX-Roadmap/06, phases L1 and L2): lkx-shell, the
# desktop as a Linux program, and the apps as Linux processes, run headless with scripted input (platform/headless.c,
# the same key language as tests/kernel) at LiteKern Go's 720x1280 (the phone's
# screen; the mouse is the finger). Checks its log, like tests/kernel/test-kernel.sh,
# and its screenshots.
#
# Usage (in WSL): bash tests/linux/test-linux.sh
set -uo pipefail
cd "$(dirname "$0")/../.."

failures=0
W=720 H=1280
# The shell and the apps, the tests' misbehaving ones too; their disk image
# (the kernel build's, with them in the ramdisk).
TEST_APPS="tests/apps/crash tests/apps/badcalls tests/apps/hang tests/apps/notify tests/apps/familyspy"
make -s -f platform/Makefile EXTRA_APPS="$TEST_APPS" >/dev/null || exit 1
rm -f build/test-apps/litekernx.img build/test-apps/mbr.bin     # FAT_MB isn't a make dependency
make -s BUILD=build/test-apps FAT_MB=64 "EXTRA_APPS=$TEST_APPS" build/test-apps/litekernx.img >/dev/null || exit 1
for t in wm gfx widgets; do
    make -s -f platform/Makefile SELFTEST=$t LBUILD=build-linux/selftest-$t >/dev/null || exit 1
done
make -s -f platform/Makefile KBUILD=build/test-saver LBUILD=build-linux/saver SCREENSAVER=2 >/dev/null || exit 1

mkdir -p build-linux/test
cp build/litekernx.img build-linux/test/disk.img

# Two users on a copy: User (an admin, PIN 1234) and Ann (no
# password), written as kernel/users.c writes them (salted SHA-256, 20000 rounds).
cp build/litekernx.img build-linux/test/users.img
python3 - build-linux/test/users.txt <<'EOF'
import hashlib, sys
def h(salt, pw):
    d = hashlib.sha256(salt + pw).digest()
    for _ in range(20000 - 1):
        d = hashlib.sha256(d + salt + pw).digest()
    return d.hex()
salt = bytes(range(16))
open(sys.argv[1], "w").write(
    "# test users\n"
    f"user admin 3584e4 {salt.hex()} {h(salt, b'1234')} User\n"
    f"user standard e45c84 {bytes(16).hex()} - Ann\n")
EOF
mmd -i build-linux/test/users.img@@8388608 ::/LiteKern 2>/dev/null
mcopy -o -i build-linux/test/users.img@@8388608 build-linux/test/users.txt ::/LiteKern/users.txt || exit 1

# run BINARY DISK "STEPS" [more lkx-shell args] -> $out: the log, plus the
# screenshot's "screen: ..." lines when SCREEN="checks" (tests/lib/qemu_monitor.py)
run() {
    local bin=$1 disk=$2 steps=$3 shot=build-linux/test/shot.png
    shift 3
    rm -f "$shot"
    out=$(timeout 60 "$bin" --backend headless --disk "$disk" --size ${W}x$H --for 50 \
          --keys "$steps" --shot "$shot" "$@" 2>&1 < /dev/null)
    if [ -n "${SCREEN:-}" ]; then
        out+=$'\n'$(python3 tests/lib/qemu_monitor.py check "$shot" $SCREEN 2>&1 || echo "screen: no screenshot")
    fi
}

# check NAME REGEX...: each must match a line; one starting with ! must match none.
check() {
    local name=$1 re ok=1
    shift
    for re in "$@"; do
        if [ "${re:0:1}" = "!" ]; then
            grep -Eq "${re:1}" <<<"$out" && ok=0
        else
            grep -Eq "$re" <<<"$out" || ok=0
        fi
    done
    if [ $ok -eq 1 ]; then
        echo "PASS  $name"
    else
        echo "FAIL  $name"
        failures=$((failures + 1))
        sed '/^$/d; s/^/      /' <<<"$out"
    fi
}

# Pointer paths, as in tests/kernel: absolute positions turned into moves.
path() { PX=$((W / 2)) PY=$((H / 2)) P=""; }
go() { P+=" move:$(( $1 - PX )),$(( $2 - PY ))"; PX=$1 PY=$2; }
click() { P+=" sleep:0.2 press:1 release"; }
add() { P+=" $*"; }
# The home screen (kernel/desktop.c): tap_app NAME taps that app's icon, wherever it is: the position
# comes from tests/linux/appslot.py, which lays the apps out as the shell does, so adding an app
# can't move the others out from under the tests. (Files, Gallery and Settings are in the dock, y 1188;
# the others in 4 columns of 168 x 184 px tiles from y 352.) APPSET=tests adds the tests' misbehaving
# apps (their image): `APPSET=tests tap_app Crash`.
tap_app() {
    local xy
    xy=$(python3 tests/linux/appslot.py "$1" ${APPSET:+--tests "$TEST_APPS"}) || { echo "tap_app: no app $1" >&2; exit 1; }
    local x y pg
    read -r x y pg <<<"$xy"
    if [ -n "$pg" ]; then            # on a later home page: swipe to it first
        for _ in $(seq "$pg"); do go 600 640; add sleep:0.2 press:1 sleep:0.1; go 450 640; add sleep:0.05; go 300 640; add sleep:0.05; go 150 640; add sleep:0.1 release sleep:1.0; done
    fi
    go "$x" "$y"; click; add sleep:1.5
}
PLAIN=202634

SHELL_BIN=build-linux/lkx-shell

SCREEN="corner=" run $SHELL_BIN build-linux/test/disk.img "sleep:1"
check "starts like the kernel: the disk image's ramdisk and FAT32, the apps, the wallpaper" \
    '^LiteKern X \(on Linux\)$' \
    '^dev boot0 driver=linux-disk bound$' \
    '^storage: boot0 partition at 16384 \(FAT32\): FAT32, read/write$' \
    '^ramdisk: [0-9]+ files' \
    '^lkx: Files \(apps/files/files.lkx' \
    '^lkx: Blocksmith \(apps/blocksmith/blocksmith.lkx' \
    '^wallpaper: veil, ' \
    '^desktop: ready$' \
    '^screen: 720x1280$' \
    '!^screen: corner '$PLAIN \
    '!PANIC|Segmentation'

# The home screen: swiped up, all the apps; a short swipe springs back. Down
# sends them away; from them, a tap on Calculator (the drawer is alphabetical: tests/linux/appslot.py) opens it.
path; go 360 900; add press:1; go 360 860; add release sleep:0.8
go 360 900; add press:1; go 360 700; go 360 400; go 360 200; add release sleep:1
go 360 700; add press:1; go 360 800; go 360 1000; go 360 1200; add release sleep:1
go 360 900; add press:1; go 360 700; go 360 400; go 360 200; add release sleep:1
go $(python3 tests/linux/appslot.py Calculator --drawer); click; add sleep:1.5 phone_home sleep:1
SCREEN="has=ffffff@0,56,720,276" run $SHELL_BIN build-linux/test/disk.img "$P"
check "the home screen: its clock, a swipe up to all the apps and back, one opened from there" \
    '^drawer: open$' \
    '^drawer: closed$' \
    '^desktop: open Calculator$' \
    '^user: calculator: open$' \
    '^screen: has ffffff in 0,56,720,276: yes$'

# Log from its home screen icon: full-screen under the status bar; Home hides it.
path; tap_app "Log"; add phone_home sleep:1
SCREEN="corner=" run $SHELL_BIN build-linux/test/disk.img "$P"
check "an app opens full-screen from its home screen icon; Home goes back home" \
    '^desktop: open Log$' \
    '^wm: open Log at 0,56 720x1224$' \
    '^anim: open Log' \
    '^desktop: minimise Log$' \
    '!^screen: corner '$PLAIN

# Power held opens the power menu (a sheet in the middle); its Lock (the third button, 360,760), then a key unlocks.
path; add keydown:phone_power sleep:0.8 keyup:phone_power sleep:0.3; go 360 760; click; add sleep:1.5 spc sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "the power menu locks; a key unlocks" \
    '^shell: lock$' \
    '^anim: lock, ' \
    '^lock: locked \(wallpaper desktop\)$' \
    '^lock: unlocked$'

run $SHELL_BIN build-linux/test/disk.img "sleep:0.5 meta_l-l sleep:1.5 shot:build-linux/test/lock.png"
SCREEN="has=ffffff@150,320,580,460" run $SHELL_BIN build-linux/test/disk.img "sleep:0.5 meta_l-l sleep:1.5"
check "Super+L locks: the big clock" \
    '^shell: lock \(Super\+L\)$' \
    '^screen: has ffffff in 150,320,580,460: yes$'

# LiteKern Go's phone keys (UI-PLAN.md): Home, Recent apps, volume; Power
# locks, held it opens the power menu instead.
run $SHELL_BIN build-linux/test/disk.img "sleep:0.5 vol_up vol_down phone_home phone_recents sleep:0.3 phone_power sleep:1"
check "the phone keys: Home, Recent apps, volume; Power locks" \
    '^shell: volume up, 70%$' \
    '^shell: volume down, 60%$' \
    '^shell: Home$' \
    '^desktop: show desktop$' \
    '^shell: Recent apps$' \
    '^desktop: no recent apps$' \
    '^shell: lock \(Power\)$' \
    '^lock: locked'
run $SHELL_BIN build-linux/test/disk.img "sleep:0.5 keydown:phone_power sleep:0.8 keyup:phone_power sleep:0.5"
check "holding Power opens the power menu, and doesn't lock" \
    '^shell: power menu \(Power held\)$' \
    '!shell: lock \(Power\)'

# The power menu's sheet: Power off, Restart, Lock; a tap outside closes it.
path; add keydown:phone_power sleep:0.8 keyup:phone_power sleep:0.3; go 360 200; click; add sleep:0.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "the power menu: a tap outside closes it" \
    '^shell: power menu open$' \
    '^shell: power menu closed$' \
    '!shell: lock'

# Volume Up held: it keeps going up (60 -> 100 and stays); the pop-up on the
# left edge (its accent fill, 24..88 x 216..656), gone 2 s after the last press.
SCREEN="has=3584e4@24,216,88,656" \
    run $SHELL_BIN build-linux/test/disk.img "sleep:0.5 keydown:vol_up sleep:1.2 keyup:vol_up sleep:0.3"
check "Volume Up held: the level climbs to 100, the pop-up shows it (the blue accent)" \
    '^shell: volume up, 70%$' \
    '^shell: volume up, 100%$' \
    '^screen: has 3584e4 in 24,216,88,656: yes$' \
    '!shell: volume up, 110%'

# Screenshots: Power, then Volume Down (and the other way round): a PNG in
# /Pictures/Screenshots, no lock, no power menu; a toast says so.
cp build/litekernx.img build-linux/test/shots.img
run $SHELL_BIN build-linux/test/shots.img "gap:0.03 sleep:1.5 keydown:phone_power sleep:0.1 keydown:vol_down sleep:0.1 keyup:vol_down keyup:phone_power sleep:1.2 keydown:vol_down sleep:0.1 keydown:phone_power sleep:0.1 keyup:phone_power keyup:vol_down sleep:0.5"
nshots=$(mdir -b -i build-linux/test/shots.img@@8388608 ::/Pictures/Screenshots 2>/dev/null | grep -c '\.png$')
first=$(mdir -b -i build-linux/test/shots.img@@8388608 ::/Pictures/Screenshots 2>/dev/null | grep '\.png$' | head -1)
sig=$( [ -n "$first" ] && mtype -i build-linux/test/shots.img@@8388608 "$first" | head -c 8 | od -An -tx1 | tr -d ' \n')
out+=$'\n'"shots: $nshots, signature $sig"
check "Power + Volume Down saves screenshots as PNG files" \
    '^shell: screenshot Screenshot_[0-9]{8}_[0-9]{6}\.png, [0-9]+ KB$' \
    '^shell: toast "Screenshot saved"$' \
    '^shots: [12], signature 89504e470d0a1a0a$' \
    '!shell: lock \(Power\)' \
    '!shell: power menu'

# The lock screen (kernel/lockscreen.c): a tap only hints, a short swipe
# springs back, a long one (300 px up) unlocks.
path; add sleep:0.5 phone_power sleep:1.2; click; add press:1; go 360 580; add release sleep:0.3 press:1
go 360 500; go 360 400; go 360 340; add release sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "the lock screen: swipe up to unlock" \
    '^lock: locked' \
    '^lock: swipe up to unlock$' \
    '^lock: swiped up$' \
    '^lock: unlocked$'

# Logging in (two users, so a login: the first one's, as the phone has no
# picker): a swipe up, the PIN pad; 5555 OK is wrong, 1234 OK is right.
# The pad's keys: columns 150, 360, 570; rows 582, 758, 934, 1110 (Del 0 OK).
path; add sleep:0.6 press:1; go 360 500; go 360 400; go 360 340; add release sleep:0.5
go 360 758; click; click; click; click; go 570 1110; click; add sleep:1.5
go 150 582; click; go 360 582; click; go 570 582; click; go 150 758; click; go 570 1110; click; add sleep:2
run $SHELL_BIN build-linux/test/users.img "$P"
check "the login screen: a swipe up, the PIN pad, a wrong PIN, then the right one" \
    '^users: 2 \(User admin password, Ann\)$' \
    '^lock: login screen \(2 users\)$' \
    '^lock: PIN for User$' \
    '^lock: wrong PIN for User \(1\)$' \
    '^users: User logged in$' \
    '^lock: logged in as User$' \
    '!lock: logged in as Ann'

# The VM's keyboard types the PIN too; Back (Esc) leaves the pad for the clock.
run $SHELL_BIN build-linux/test/users.img "sleep:0.6 ret sleep:0.5 esc sleep:0.3 ret sleep:0.3 1 2 3 4 ret sleep:2" \
    --keyboard qwerty
check "the PIN from the keyboard; Esc back to the clock" \
    '^lock: PIN for User$' \
    '^lock: logged in as User$'

# Holding Power on the lock screen: its power menu; Back closes it.
run $SHELL_BIN build-linux/test/users.img "sleep:0.6 keydown:phone_power sleep:0.8 keyup:phone_power sleep:0.3 phone_back sleep:0.3"
check "the lock screen's power menu: Power held, Back closes it" \
    '^lock: power menu open$' \
    '^lock: power menu closed$'

# The QWERTY layout (the build's, LiteKern Go): the keys q, 1 and m type q, 1 and m.
run $SHELL_BIN build-linux/test/disk.img "sleep:0.3 q 1 m"
check "the build's QWERTY layout" \
    '^kbd: layout qwerty$' \
    "^kbd: key 0x010 'q'$" \
    "^kbd: key 0x002 '1'$" \
    "^kbd: key 0x032 'm'$"

# The auto-lock (SCREENSAVER=2, the old name): idle 2 s, it does what Power does. Once the screen is
# dark it stops counting (one "autolock" line however long it's left).
run build-linux/saver/lkx-shell build/test-saver/litekernx.img "sleep:7"
out+=$'\n'"autolocks: $(grep -c '^autolock: ' <<<"$out")"
check "the auto-lock: after the idle time it locks and turns the screen off, once" \
    '^autolock: idle 2 s$' \
    '^shell: lock \(idle\)$' \
    '^lock: locked' \
    '^screen: off$' \
    '^autolocks: 1$'

# The dark screen as on the phone (LKX_BLOCK_INPUT: only waking gets through). Home wakes it, still
# locked; so does a double tap, and not a single one. After the wake, a swipe unlocks as usual.
export LKX_BLOCK_INPUT=1
run $SHELL_BIN build-linux/test/disk.img "sleep:0.5 phone_power sleep:1.2 vol_up phone_back sleep:0.3 phone_home sleep:0.8"
check "Home turns the dark screen on, still locked; other keys don't" \
    '^shell: lock \(Power\)$' \
    '^screen: off$' \
    '^lock: screen on \(Home\), still locked$' \
    '!^shell: volume|^lock: unlocked'
path; add sleep:0.5 phone_power sleep:1.2 gap:0.08 press:1 release sleep:1.0 press:1 release sleep:1.0
go 360 900; add press:1; go 360 700; go 360 500; add release sleep:0.5
run $SHELL_BIN build-linux/test/disk.img "$P"
out+=$'\n'"wakes: $(grep -c '^lock: screen on' <<<"$out")"
check "single taps, a second apart, and a swipe don't wake the dark screen" \
    '^screen: off$' \
    '^wakes: 0$'
path; add sleep:0.5 phone_power sleep:1.2 gap:0.08 press:1 release press:1 release sleep:0.8
go 360 900; add press:1; go 360 700; go 360 500; add release sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "a double tap turns it on, still locked; then a swipe unlocks" \
    '^lock: screen on \(double tap\), still locked$' \
    '^screen: on$' \
    '^lock: swiped up$' \
    '^lock: unlocked$'
unset LKX_BLOCK_INPUT

# --- the apps, each its own Linux process (phase L2) ------------------------------------------
open_app() { tap_app "$1"; }

path; open_app "Calculator"; add 5 shift-equal 3 ret sleep:0.5
SCREEN="has=ffffff@330,60,700,480" run $SHELL_BIN build-linux/test/disk.img "$P" --keyboard qwerty
check "Calculator runs as a Linux process: keys in, its window drawn" \
    '^desktop: open Calculator$' \
    '^user: calculator: open$' \
    '^user: calculator: 5 \+ 3 = 8$' \
    '^screen: has ffffff in 330,60,700,480: yes$' \
    '!crashed|stopped|PANIC'

# Clock (the 4th icon): its tabs under the bar (y 208: Alarm 140, Timer
# 360, Stopwatch 580). The timer: 5 typed (5 s), Enter starts it; it goes off.
path; open_app "Clock"; go 360 208; click; add sleep:0.5 5 ret sleep:6.5
run $SHELL_BIN build-linux/test/disk.img "$P" --keyboard qwerty
check "Clock: the timer counts down and goes off, with a notification" \
    '^user: clock: tab Timer$' \
    '^user: clock: timer start 00:00:05$' \
    '^user: clock: timer done$' \
    '^notify: Clock: Timer$' \
    '!crashed|stopped|PANIC'

# The stopwatch: Start (534,568), a lap (186,568), Stop, Reset.
path; open_app "Clock"; go 580 208; click; add sleep:0.5; go 534 568; click; add sleep:1.2; go 186 568; click
add sleep:0.3; go 534 568; click; add sleep:0.3; go 186 568; click; add sleep:0.3
run $SHELL_BIN build-linux/test/disk.img "$P"
check "Clock: the stopwatch's Start, Lap, Stop and Reset" \
    '^user: clock: stopwatch start$' \
    '^user: clock: stopwatch lap 1 00:01\.[0-9]{2}$' \
    '^user: clock: stopwatch stop$' \
    '^user: clock: stopwatch reset$'

# An alarm: Add in the bar (644,111), the hour's + (198,297: an hour from now, so it can't ring during the test), Save (360,728):
# saved in Clock/alarms.txt. After a restart it's still there; its switch
# (624,345) turns it off.
cp build/litekernx.img build-linux/test/clock.img
path; open_app "Clock"; go 644 111; click; add sleep:0.5; go 198 297; click; go 360 728; click; add sleep:0.5
run $SHELL_BIN build-linux/test/clock.img "$P"
check "Clock: an alarm made and saved" \
    '^user: clock: new alarm$' \
    '^user: clock: alarm set [0-9]{2}:[0-9]{2}$' \
    '^user: clock: alarms saved \(1\): done$'
path; open_app "Clock"; go 624 345; click; add sleep:0.5
run $SHELL_BIN build-linux/test/clock.img "$P"
check "Clock: the alarm kept across a restart; its switch turns it off" \
    '^user: clock: 1 alarm$' \
    '^user: clock: alarm [0-9]{2}:[0-9]{2} off$'

# Gallery (the 6th icon): two screenshots first (Power + Volume Down), so
# there are pictures; its grid, newest first; a tap on the first (118,266)
# opens it, a swipe left goes to the next; the three dots (660,112) then Delete (486,412) asks, Enter
# deletes; Back goes back to the grid.
cp build/litekernx.img build-linux/test/gallery.img
path; add sleep:1 keydown:phone_power keydown:vol_down keyup:vol_down keyup:phone_power sleep:1.2
add keydown:phone_power keydown:vol_down keyup:vol_down keyup:phone_power sleep:1; tap_app "Gallery"; add sleep:1
go 118 266; click; add sleep:1.5 press:1; go 300 700; go 200 700; go 50 700; add release sleep:1.5
go 660 112; click; add sleep:0.8; go 486 412; click; add sleep:0.8 ret sleep:1 phone_back sleep:0.8
run $SHELL_BIN build-linux/test/gallery.img "$P"
check "Gallery: the pictures' grid, one opened, a swipe to the next, Delete" \
    '^user: gallery: 2 pictures$' \
    '^user: gallery: open Screenshot_[0-9_]+\.png$' \
    '^user: gallery: picture Screenshot_[0-9_]+\.png 720x1280 PNG' \
    '^user: gallery: delete Screenshot_[0-9_]+\.png: done$' \
    '!crashed|stopped|PANIC'

# Video: Camera (with LKX_FAKE_CAMERA, a made-up moving picture: the PC has no sensor) switched to Video (435,1018),
# the shutter (360,1130) records about 3 s and stops; the clip is a VID-*.avi in Pictures/Camera. Then Gallery
# lists it, opens it (a tap on the tile, 118,266), a tap on the picture plays, another pauses.
cp build/litekernx.img build-linux/test/video.img
path; tap_app "Camera"; add sleep:2; go 435 1018; click; add sleep:0.5; go 360 1130; click; add sleep:3; go 360 1130; click; add sleep:2
LKX_FAKE_CAMERA=1 run $SHELL_BIN build-linux/test/video.img "$P"
check "Camera: Video mode records a clip and saves it as a VID file" \
    '^user: camera: video mode$' \
    '^user: camera: recording 432x[0-9]+' \
    '^user: camera: recorded [0-9]+ pictures in [0-9]+ ms, [0-9]+ bytes$' \
    '^user: camera: saved VID-[0-9]{8}-[0-9]{6}\.avi in [0-9]+ ms$' \
    '!crashed|stopped|PANIC|couldn.t'
out=$(mdir -i build-linux/test/video.img@@8388608 ::/Pictures/Camera 2>&1)
check "Camera: the clip is in Pictures/Camera, with the thumbnail" \
    'VID-[0-9]{8}-[0-9]{6}\.avi' \
    'LAST-P~1 +THU'
path; tap_app "Gallery"; add sleep:1.5; go 118 266; click; add sleep:2; go 360 500; click; add sleep:2; go 360 500; click; add sleep:1
run $SHELL_BIN build-linux/test/video.img "$P"
check "Gallery: a video's tile, opened, played and paused" \
    '^user: gallery: 1 picture$' \
    '^user: gallery: video VID-[0-9]{8}-[0-9]{6}\.avi 432x[0-9]+, [0-9]+ pictures, sound no$' \
    '^user: gallery: open VID-[0-9]{8}-[0-9]{6}\.avi$' \
    '!crashed|stopped|PANIC'


# The Task Manager (the 7th icon): Calculator opened first, then Home; it
# lists both (itself marked), with their memory; Calculator's row
# (360,560) asks to end it, Enter ends it.
path; open_app "Calculator"; add phone_home sleep:0.8; tap_app "Task Manager"; add sleep:1.5; go 360 560; click; add sleep:0.8 ret sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "Task Manager: the running apps, and a tap on one ends it" \
    '^user: taskmgr: open, 2 apps running$' \
    '^user: taskmgr: stop Calculator: done$' \
    '^lkx: Calculator was stopped from the Task Manager$' \
    '!crashed|PANIC'

# Calculator's keys by touch: 7 (101,770), x (617,770), 1 (101,1052), Del
# (274,629), 6 (446,911), = (617,1193): 7 x 6 = 42.
path; open_app "Calculator"; go 101 770; click; go 617 770; click; go 101 1052; click; go 274 629; click
go 446 911; click; go 617 1193; click; add sleep:0.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "Calculator by touch: its keypad, Del" \
    '^user: calculator: 7 x 6 = 42$' \
    '!crashed|stopped|PANIC'

# Files lists the disk; a single tap on Documents (its first row, 300,261) opens it.
# The phone's Back goes up to the disk first (Files asked for it), then home,
# Files kept open behind.
path; open_app "Files"; go 300 261; click; add sleep:1 phone_back sleep:1 phone_back sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "Files lists the disk; Back goes up a folder, then home (Files kept open)" \
    '^user: files: open Boot disk \(LITEKERNX\)$' \
    '^user: files: open folder Documents$' \
    '^shell: Back \(to Files\)$' \
    '^shell: Back leaves Files open, goes home$' \
    '^desktop: minimise Files$' \
    '!lkx: Files exited' \
    '!crashed|stopped|PANIC'

# A long press on README.TXT (its third row, 300,437): the sheet; Rename
# (its second choice, 300,1123) to README.md (three Backspaces, md, Enter). Again on
# it: Delete (300,1211), confirmed. A press held only briefly opens nothing.
cp build/litekernx.img build-linux/test/files.img
path; open_app "Files"; go 300 437; add press:1 sleep:0.8 release sleep:0.5; go 300 1123; click
add sleep:0.8 backspace backspace backspace m d ret sleep:1; go 300 437; add press:1 sleep:0.8 release sleep:0.5; go 300 1211; click
add sleep:0.8 ret sleep:1
run $SHELL_BIN build-linux/test/files.img "$P" --keyboard qwerty
check "Files: a long press brings up Open, Rename, Delete" \
    '^user: files: sheet README.TXT$' \
    '^user: files: rename README.TXT -> README.md$' \
    '^user: files: sheet README.md$' \
    '^user: files: delete README.md$' \
    '!crashed|stopped|PANIC'

# Pictures: a screenshot (Power + Volume Down), then Files: Pictures (300,349),
# Screenshots (300,261), the picture (300,261) shown; Set on Lock Screen (192,1222).
cp build/litekernx.img build-linux/test/pics.img
path; add sleep:1 keydown:phone_power keydown:vol_down keyup:vol_down keyup:phone_power sleep:1; open_app "Files"
go 300 349; click; add sleep:1; go 300 261; click; add sleep:1; click; add sleep:2.5; go 192 1222; click; add sleep:1.5
run $SHELL_BIN build-linux/test/pics.img "$P"
check "Files shows a screenshot; its button puts it on the lock screen" \
    '^user: files: open folder Screenshots$' \
    '^user: files: picture Screenshot_[0-9_]+\.png 720x1280 PNG' \
    '^user: files: lock screen set$' \
    '!crashed|stopped|PANIC'

# The on-screen keyboard: Files' New Folder (146,1229) opens a dialog with a
# text field, so it comes up and Files shrinks above it; h (435,1010), i
# (540,904), Shift then i: "hiI"; Enter (645,1222) creates it, and it goes.
cp build/litekernx.img build-linux/test/osk.img
path; open_app "Files"; go 146 1229; click; add sleep:1; go 435 1010; click; go 540 904; click; go 67 1116; click
go 540 904; click; add sleep:0.3; go 645 1222; click; add sleep:1
run $SHELL_BIN build-linux/test/osk.img "$P"
check "the on-screen keyboard: up for a text field, Files above it, taps type, Shift, Enter" \
    '^osk: shown$' \
    '^wm: open Files at 0,56 720x1224$' \
    '^osk: key h$' \
    '^osk: shift on$' \
    '^osk: key i \(shift\)$' \
    '^user: files: create folder hiI$' \
    '^osk: hidden$' \
    '!crashed|PANIC'

# Holding a letter offers its accents: e (180,904), held, gives the first, e acute.
path; open_app "Files"; go 146 1229; click; add sleep:1; go 180 904; add sleep:0.2 press:1 sleep:0.8 release sleep:0.5
run $SHELL_BIN build-linux/test/osk.img "$P"
check "the on-screen keyboard: a held letter offers its accents" \
    '^osk: shown$' \
    '^osk: accent e9$' \
    '!crashed|PANIC'

# Each finger on a touchscreen, by itself (platform/touch.c).
out=$(bash tests/linux/test-touch.sh 2>&1)
check "fast typing: a new finger ends the last key" '^PASS  a second finger' '!^FAIL'

# The app switcher: Calculator, then Files; Recent apps shows both, Files
# in the middle, Calculator's card to its left (50,620): a tap goes to it.
# Again: Calculator's card (now in the middle, 360,620) swiped up closes it;
# the switcher stays, and its Close all (360,1196) closes Files.
path; open_app "Calculator"; add phone_home sleep:0.8; open_app "Files"; add phone_recents sleep:0.8; go 50 620; click; add sleep:1.5
add phone_recents sleep:0.8; go 360 620; add press:1; go 360 520; go 360 320; go 360 120; add release sleep:1.5
go 360 1196; click; add sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "the app switcher: a tap goes to an app, a swipe up closes one, Close all the rest" \
    '^switcher: open, 2 apps$' \
    '^switcher: to Calculator$' \
    '^switcher: close Calculator$' \
    '^lkx: Calculator exited \(0\)$' \
    '^switcher: close all$' \
    '^lkx: Files exited \(0\)$' \
    '!crashed|PANIC'

# The switcher settles on a card when let go (One UI's way): a short drag
# springs back to Files, a long one goes on to Calculator. What's behind it,
# and behind the power menu, is kept once as they open.
path; open_app "Calculator"; add phone_home sleep:0.8; open_app "Files"; add phone_recents sleep:1
go 300 620; add press:1; go 340 620; go 380 620; go 400 620; add sleep:0.2 release sleep:1
go 100 620; add press:1; go 200 620; go 300 620; go 400 620; add sleep:0.2 release sleep:1
add phone_recents sleep:1 keydown:phone_power sleep:1 keyup:phone_power sleep:0.6 phone_back sleep:1
run $SHELL_BIN build-linux/test/disk.img "$P"
check "the switcher settles on the nearest card; it and the power menu blur what's behind" \
    '^switcher: settles on Files$' \
    '^switcher: settles on Calculator$' \
    '^desktop: backdrop taken in [0-9]+ ms$' \
    '^shell: power menu open$' \
    '^fx: [0-9]+ frames in [0-9]+ ms' \
    '!crashed|PANIC'

# Notify's two notifications (the tests' image), then Power: their cards
# under the lock screen's clock (white titles, 80..640 x 580..800).
path; APPSET=tests tap_app Notify; add phone_home sleep:0.8 phone_power sleep:1.5
cp build/test-apps/litekernx.img build-linux/test/locknote.img
SCREEN="has=ffffff@80,580,640,800" run $SHELL_BIN build-linux/test/locknote.img "$P"
check "the lock screen shows notifications under the clock" \
    '^notify: Notify: Again$' \
    '^lock: locked' \
    '^screen: has ffffff in 80,580,640,800: yes$'

# Back, in an app with nothing to go back to, goes home: the app is kept
# open behind (Android 12's way). Its icon brings it back as it was: the 7
# typed before Back is still there (7 + 6 = 13). Home keeps it open too.
path; open_app "Calculator"; add 7 phone_back sleep:1; tap_app "Calculator"; add shift-equal 6 ret sleep:0.5 phone_home sleep:1; tap_app "Calculator"
run $SHELL_BIN build-linux/test/disk.img "$P"
check "Back and Home go home, the app kept open: Calculator comes back as it was" \
    '^shell: Back leaves Calculator open, goes home$' \
    '^desktop: minimise Calculator$' \
    '^desktop: restore Calculator$' \
    '^user: calculator: 7 \+ 6 = 13$' \
    '^shell: Home$' \
    '!lkx: Calculator exited|crashed|PANIC' \
    '!shell: Back \(to'

# Settings (apps/settings): its own bar (112 px, the back button at 60,112), then the
# list of pages in cards of 96 px rows (Wi-Fi 220, Display 344, Wallpaper 440, Lock
# Screen 536, Battery 660, Date and Time 756, About 880); Back goes up a level. Display: the
# Light card (530,324), saved; after a restart it's still light.
cp build/litekernx.img build-linux/test/settings.img
path; open_app "Settings"; go 360 344; click; add sleep:1; go 530 324; click; add sleep:1 phone_back sleep:0.8
go 360 880; click; add sleep:0.8 phone_back sleep:0.5 phone_back sleep:1
run $SHELL_BIN build-linux/test/settings.img "$P"
check "Settings: the list of pages, Display's style saved, About, Back to the list, then Back goes home" \
    '^user: settings: page display$' \
    '^user: settings: style light$' \
    '^settings: saved$' \
    '^user: settings: page about$' \
    '^user: settings: page home$' \
    '^shell: Back leaves Settings open, goes home$' \
    '!refused|crashed|PANIC'
run $SHELL_BIN build-linux/test/settings.img "sleep:0.5"
check "Settings' choices are kept across a restart" \
    '^settings: loaded( for User)?: light, '

# The PIN: Lock Screen (360,536), Set PIN (360,1008: under the preview and the clock's card),
# 1234 twice (the keyboard comes up for it). Then Power locks; Power wakes it and a swipe up asks
# for the PIN.
cp build/litekernx.img build-linux/test/pin.img
path; open_app "Settings"; go 360 536; click; add sleep:1; go 360 1008; click; add sleep:0.8 1 2 3 4 ret sleep:0.5 1 2 3 4 ret sleep:2
add phone_power sleep:1.5 phone_power sleep:0.5 press:1; go 360 300; go 360 200; go 360 100; add release sleep:1 1 2 3 4 ret sleep:2
add phone_home sleep:0.8; tap_app "Gallery"; add sleep:1.5
run $SHELL_BIN build-linux/test/pin.img "$P" --keyboard qwerty
check "after a PIN is set, the home folder exists for the apps (Gallery, Camera)" \
    '^settings: made User.s home folder$' \
    '^user: gallery: 0 pictures$' \
    '!crashed|PANIC'
check "Settings sets a PIN; the lock screen then asks for it" \
    '^user: settings: page lock$' \
    '^user: settings: lock PIN set$' \
    '^osk: shown$' \
    '^user: settings: lock PIN saved: done$' \
    '^lock: PIN for User$' \
    '^lock: unlocked$' \
    '!refused|crashed|PANIC'
# After a restart, it's needed to log in; then Remove PIN (360,1104) takes
# the PIN once, and the next start needs none.
path; add sleep:0.6 ret sleep:0.3 1 2 3 4 ret sleep:2; open_app "Settings"; go 360 536; click; add sleep:1; go 360 1104; click
add sleep:0.8 1 2 3 4 ret sleep:2
run $SHELL_BIN build-linux/test/pin.img "$P" --keyboard qwerty
check "the PIN at the next start; Remove PIN" \
    '^lock: login screen \(1 user\)$' \
    '^lock: logged in as User$' \
    '^user: settings: lock PIN remove$' \
    '^user: settings: lock PIN removed: done$'
run $SHELL_BIN build-linux/test/pin.img "sleep:0.8"
check "no PIN: the next start goes straight in" \
    '^desktop: ready$' \
    '!lock: login screen'

# The machine (phase L4), with a battery and backlight of our own (folders
# shaped like Linux's /sys): the battery in the status bar and on the Battery
# page (360,660); Display's brightness slider (136..556 at y 274) dragged to
# 60% writes the backlight (9 of 15); Date and Time (360,756): Paris (778).
# Both are kept on the disk for the next start.
F=build-linux/test/fake
rm -rf $F; mkdir -p $F/ps/BAT0 $F/bl/acpi_video0
printf 'Battery\n' >$F/ps/BAT0/type; printf '72\n' >$F/ps/BAT0/capacity; printf 'Discharging\n' >$F/ps/BAT0/status
printf 'firmware\n' >$F/bl/acpi_video0/type; printf '15\n' >$F/bl/acpi_video0/max_brightness
printf '3\n' >$F/bl/acpi_video0/brightness
export LKX_POWER_SUPPLY=$PWD/$F/ps LKX_BACKLIGHT=$PWD/$F/bl
cp build/litekernx.img build-linux/test/machine.img
path; open_app "Settings"; go 360 660; click; add sleep:1 phone_back sleep:0.5; go 360 344; click; add sleep:1
go 176 274; add sleep:0.2 press:1; go 300 274; go 388 274; add release sleep:1 phone_back sleep:0.5
go 360 756; click; add sleep:1; go 360 778; click; add sleep:1
SCREEN="has=ffffff@560,5,700,50" run $SHELL_BIN build-linux/test/machine.img "$P"
out+=$'\n'"backlight: $(cat $F/bl/acpi_video0/brightness)"
check "the battery in the status bar and Settings; the brightness; a time zone" \
    '^machine: backlight acpi_video0$' \
    '^screen: has ffffff in 560,5,700,50: yes$' \
    '^user: settings: page battery$' \
    '^user: settings: brightness 60: set$' \
    '^backlight: 9$' \
    '^user: settings: page time$' \
    '^machine: time zone Paris, Brussels$' \
    '!refused|crashed|PANIC'
run $SHELL_BIN build-linux/test/machine.img "sleep:0.5"
check "the time zone and brightness are kept across a restart" \
    '^machine: time zone Paris, Brussels; the clock says '
# A battery that only says how full it is (the A5's): the time left is worked out from how fast
# the percentage steps (machine.c). Draining 1% every 3 s, then charging.
for dir in drain charge; do
    rm -rf $F/$dir; mkdir -p $F/$dir/BAT0
    printf 'Battery
' >$F/$dir/BAT0/type
done
printf '70
' >$F/drain/BAT0/capacity; printf 'Discharging
' >$F/drain/BAT0/status
printf '40
' >$F/charge/BAT0/capacity; printf 'Charging
' >$F/charge/BAT0/status
( for c in 69 68 67 66 65 64 63 62; do sleep 2.5; printf "$c
" >$F/drain/BAT0/capacity; done ) &
LKX_POWER_SUPPLY=$PWD/$F/drain run $SHELL_BIN build-linux/test/machine.img "sleep:24"
wait
check "the time left is worked out from a draining battery's steps" '^machine: battery: about [0-9]+ min left \(worked out from [0-9]+ % in [0-9]+ s\)$'
( for c in 41 42 43 44 45 46 47 48; do sleep 2.5; printf "$c
" >$F/charge/BAT0/capacity; done ) &
LKX_POWER_SUPPLY=$PWD/$F/charge run $SHELL_BIN build-linux/test/machine.img "sleep:24"
wait
check "and the time to full from a charging one's" '^machine: battery: about [0-9]+ min to full \(worked out from [0-9]+ % in [0-9]+ s\)$'
unset LKX_POWER_SUPPLY LKX_BACKLIGHT

# Auto-Lock: Display's row (360,674, with no brightness) opens its page; "2 minutes" (360,408);
# the bar's back button goes to Display (the same tap opens the page again), then to the list;
# there Back goes home.
cp build/litekernx.img build-linux/test/autolock.img
path; open_app "Settings"; go 360 344; click; add sleep:1; go 360 674; click; add sleep:0.8
go 360 408; click; add sleep:0.8; go 60 112; click; add sleep:0.8; go 360 674; click; add sleep:0.8
go 60 112; click; add sleep:0.8; go 60 112; click; add sleep:0.8 phone_back sleep:1
run $SHELL_BIN build-linux/test/autolock.img "$P"
check "Settings' bar: Auto-Lock's page, back up a level at a time, then Back goes home" \
    '^user: settings: page autolock$' \
    '^user: settings: auto-lock 2 min$' \
    '^user: settings: page home$' \
    '^shell: Back leaves Settings open, goes home$' \
    '!refused|crashed|PANIC'
out=$(grep -c '^user: settings: page autolock$' <<<"$out")
check "Settings' bar: Auto-Lock goes back to Display" '^2$'

# Key Lights: Display's row under Auto-Lock (360,770, with no brightness) opens its page; its rows
# are 96 apart from 220: "Always on" (360,316), then (after Back) "Always off" (360,220), then
# "On when touched" (360,412). Each is kept (machine.txt) and said by the machine.
cp build/litekernx.img build-linux/test/keylight.img
path; open_app "Settings"; go 360 344; click; add sleep:1; go 360 770; click; add sleep:0.8
go 360 316; click; add sleep:0.5; go 360 220; click; add sleep:0.5; go 360 412; click; add sleep:0.5
run $SHELL_BIN build-linux/test/keylight.img "$P"
check "Settings' Key Lights: always on, always off, and on when touched" \
    '^user: settings: page keylights$' \
    '^machine: key lights always on$' \
    '^machine: key lights off$' \
    '^machine: key lights on with a touch$' \
    '!refused|crashed|PANIC'

# Clock Style: Lock Screen (360,536), Clock Style (360,692), the 24-hour switch after; there,
# the Style tab (360,920), Stacked (520,1034), then the bar's Reset (640,112) and back.
cp build/litekernx.img build-linux/test/clock.img
path; open_app "Settings"; go 360 536; click; add sleep:1; go 360 692; click; add sleep:1.5
go 360 920; click; add sleep:0.6; go 520 1034; click; add sleep:0.8; go 640 112; click; add sleep:0.8
go 60 112; click; add sleep:1; go 360 788; click; add sleep:1
run $SHELL_BIN build-linux/test/clock.img "$P"
check "Settings: Clock Style's tabs and Reset; back to Lock Screen, the 24-hour switch" \
    '^user: settings: clock editor$' \
    '^user: settings: clock font 0 style 1 ' \
    '^user: settings: clock font 0 style 0 opacity 100 stretch 100 at 50,-1$' \
    '^user: settings: lock screen 24-hour clock off$' \
    '!refused|crashed|PANIC'

# Wallpaper: from the list (360,440), three tall previews a row (middles x 128, 360, 592; the
# first row's y 461). Home tab: Aurora (360,461). The Lock screen tab (528,208): Aurora is third
# there (592,461). Back to the list. From Lock Screen (360,536), its Wallpaper row (360,884)
# opens the lock tab, where None is second (360,461); Back goes to Lock Screen, then the list.
cp build/litekernx.img build-linux/test/wallpaper.img
path; open_app "Settings"; go 360 440; click; add sleep:2; go 360 461; click; add sleep:1.5
go 528 208; click; add sleep:0.8; go 592 461; click; add sleep:1.2; go 60 112; click; add sleep:0.8
go 360 536; click; add sleep:1.2; go 360 884; click; add sleep:1.2; go 360 461; click; add sleep:1.2
go 60 112; click; add sleep:1.2; go 60 112; click; add sleep:0.8 phone_back sleep:1
run $SHELL_BIN build-linux/test/wallpaper.img "$P"
check "Settings: the Wallpaper page, both tabs, and from Lock Screen back to it" \
    '^user: settings: page wallpaper$' \
    '^user: settings: background aurora$' \
    '^user: settings: lock screen background aurora$' \
    '^user: settings: lock screen background none$' \
    '^user: settings: page lock$' \
    '^shell: Back leaves Settings open, goes home$' \
    '!refused|crashed|PANIC'
out=$(grep -E '^user: settings: page ' <<<"$out" | sed 's/.* //' | tr '\n' ' ')
check "Settings: Back from Wallpaper goes where it was opened from" \
    '^wallpaper home lock wallpaper lock home $'

# Wi-Fi, with the PC's pretend networks (platform/netfake.c; a new secured one takes
# "password123"). The switch is at 360,220. HomeNet is joined (360,392); under "Other networks"
# the rows are at y 576, 688, 800, 912 in the list's order. A saved one opens a panel: Connect
# 984 and Forget 1080 when it isn't joined; its IP address and Forget (1080) when it is. Joining
# Kitchen Speaker from its panel; BT-7XK2 with a wrong password (then it heads no group, and the
# rows start at 392: BT is at 616) and the right one; Cafe Guest (open, 912); forgetting it from
# its panel (it's at the top then, 392); Wi-Fi off and on.
export LKX_FAKE_WIFI=1
cp build/litekernx.img build-linux/test/wifi.img
path; open_app "Settings"; go 360 220; click; add sleep:0.8; go 360 576; click; add sleep:0.8; go 360 984; click; add sleep:1
go 360 688; click; add sleep:0.8 w r o n g p a s s 1 ret sleep:0.8; go 360 616; click
add sleep:0.8 p a s s w o r d 1 2 3 ret sleep:1; go 360 912; click; add sleep:1; go 360 392; click; add sleep:0.8
go 360 1080; click; add sleep:1; go 360 220; click; add sleep:0.8; go 360 220; click; add sleep:1
run $SHELL_BIN build-linux/test/wifi.img "$P" --keyboard qwerty
check "Settings' Wi-Fi: the panel connects; a wrong password, then the right one; an open network; forget; the switch" \
    '^user: settings: network panel Kitchen Speaker$' \
    '^net: Wi-Fi connected to Kitchen Speaker$' \
    '^net: Wi-Fi: the password for BT-7XK2 was refused$' \
    '^net: Wi-Fi connected to BT-7XK2$' \
    '^net: Wi-Fi connected to Cafe Guest$' \
    '^user: settings: network panel Cafe Guest$' \
    '^user: settings: network forget Cafe Guest: done$' \
    '^user: settings: network Wi-Fi off: done$' \
    '^user: settings: network Wi-Fi on: done$' \
    '!crashed|PANIC|airplane'
# The panel closes with a tap outside it and with the bar's back button, which stays on Wi-Fi;
# the next one goes to the list.
path; open_app "Settings"; go 360 220; click; add sleep:0.8; go 360 392; click; add sleep:0.8; go 360 250; click; add sleep:0.8
go 360 392; click; add sleep:0.8; go 60 112; click; add sleep:0.8; go 60 112; click; add sleep:0.8
run $SHELL_BIN build-linux/test/wifi.img "$P"
check "Settings' Wi-Fi: the panel closes, then Back goes to the list" \
    '^user: settings: network panel HomeNet$' \
    '^user: settings: page home$' \
    '!forget|join|crashed|PANIC'
out=$(grep -c '^user: settings: network panel HomeNet$' <<<"$out")
check "Settings' Wi-Fi: a tap outside the panel closed it, so it opened again" '^2$'
# Airplane mode (kept in machine.txt) has Wi-Fi off; switching it on in Settings ends it.
cp build/litekernx.img build-linux/test/airplane.img
printf 'airplane 1\n' >build-linux/test/machine.txt
mmd -i build-linux/test/airplane.img@@8388608 ::/LiteKern 2>/dev/null
mcopy -o -i build-linux/test/airplane.img@@8388608 build-linux/test/machine.txt ::/LiteKern/machine.txt || exit 1
path; add sleep:2.5; open_app "Settings"; go 360 220; click; add sleep:1; go 360 220; click; add sleep:2
run $SHELL_BIN build-linux/test/airplane.img "$P"
check "Settings' Wi-Fi switch ends airplane mode" \
    '^net: Wi-Fi off$' \
    '^shell: airplane mode off \(Wi-Fi switched on\)$' \
    '^user: settings: network Wi-Fi on: done$' \
    '!crashed|PANIC'
# A join that takes 2 s, as a real one does: the page waits with the loading ring on the
# network's row, and says it connected only once it has.
export LKX_FAKE_WIFI=2000
cp build/litekernx.img build-linux/test/slowjoin.img
path; open_app "Settings"; go 360 220; click; add sleep:0.8; go 360 576; click; add sleep:0.8; go 360 984; click; add sleep:4
run $SHELL_BIN build-linux/test/slowjoin.img "$P"
out=$(grep -E 'joining|join Kitchen|connected' <<<"$out" | sed 's/ to Kitchen.*//; s/Kitchen Speaker//' | tr -s ' ' | tr '
' '|')
check "Settings' Wi-Fi waits for a slow join before saying it connected"     'join : asked\|net: Wi-Fi connected\|user: settings: network : connected\|'
unset LKX_FAKE_WIFI

# About Phone (360,880): the name's tile (188,664) and a new name; then seven taps on the big
# version number (360,390) find the egg. The name is kept: the next start's list has it.
cp build/litekernx.img build-linux/test/about.img
path; open_app "Settings"; go 360 880; click; add sleep:1; go 188 664; click; add sleep:1 z a c h ret sleep:1
go 360 390; for i in 1 2 3 4 5 6 7; do click; add sleep:0.4; done
run $SHELL_BIN build-linux/test/about.img "$P" --keyboard qwerty
check "Settings' About Phone: renaming the phone, and the egg" \
    '^user: settings: page about$' \
    '^user: settings: phone named zach$' \
    '^user: settings: easter egg$' \
    '!refused|crashed|PANIC'

# Blocksmith: F5 runs the starter project, a click on the stage, Esc, Ctrl+S
# saves it as "Test" (SYS_FS_WRITE).
cp build/litekernx.img build-linux/test/blocksmith.img
path; open_app "Blocksmith"; add sleep:0.5 f5 sleep:1; go 850 250; click; add sleep:0.5 esc sleep:0.3 ctrl-s sleep:0.5 shift-t e s t ret sleep:1
run $SHELL_BIN build-linux/test/blocksmith.img "$P" --keyboard qwerty
check "Blocksmith: runs scripts, handles stage clicks, saves projects" \
    '^user: blocksmith: run$' \
    '^user: blocksmith: print Hello from Blocksmith!$' \
    '^user: blocksmith: print You clicked at x = [0-9]+$' \
    '^user: blocksmith: saved Test\.blocks \(23 blocks\)$' \
    '!blocksmith: error|crashed'

# Stability: Files opened, sent home with Back, brought back, then closed
# from Recent apps' Close all (360,1196), 8 times (about 5 s each: run's limit
# is 50 s); each must end cleanly.
path; add gap:0.1
files() { go $(python3 tests/linux/appslot.py Files); click; add sleep:0.6; }
for i in $(seq 8); do files; add phone_back sleep:0.5; files; add phone_recents sleep:0.5; go 360 1196; click; add sleep:0.6; done
run $SHELL_BIN build-linux/test/disk.img "$P"
n=$(grep -c '^lkx: Files exited (0)$' <<<"$out")
out+=$'\n'"stress: $n of 8 ended"
check "Files opened, sent home, back and closed 8 times, ending cleanly each time" \
    '^stress: 8 of 8 ended$' \
    '!crashed|stopped|PANIC'

# Misbehaving apps (tests/apps) must only end themselves: Crash writes to
# address 0, Badcalls passes kernel pointers and nonsense (the same answers
# as the kernel's), Hang spins until the watchdog. Then Files still works.
path
for app in Crash Badcalls Hang; do add phone_home sleep:0.5; APPSET=tests tap_app "$app"; done
add sleep:11 phone_home sleep:0.5; APPSET=tests tap_app Files
cp build/test-apps/litekernx.img build-linux/test/apps.img
run $SHELL_BIN build-linux/test/apps.img "$P"
check "apps: a crash, bad calls and a hang each end only the app" \
    '^lkx: Crash crashed \(page fault\) and was stopped; the system carries on$' \
    '^user: badcalls: present before open -22$' \
    '^user: badcalls: unknown call -38$' \
    '^user: badcalls: list into kernel memory -14$' \
    '^user: badcalls: path in kernel memory -14$' \
    '^user: badcalls: bad volume -19$' \
    '^user: badcalls: dot-dot path -22$' \
    '^user: badcalls: missing folder -2$' \
    '^user: badcalls: bad name -22$' \
    '^user: badcalls: window into kernel memory -14$' \
    '^user: badcalls: header with 99 buttons -22$' \
    '^user: badcalls: font into kernel memory -14$' \
    '^user: badcalls: write from kernel memory -14$' \
    '^user: badcalls: write too big -14$' \
    '^user: badcalls: too much memory -22$' \
    '^user: badcalls: wallpaper from kernel memory -14$' \
    '^user: badcalls: wallpaper too big -22$' \
    '^lkx: Badcalls exited \(7\)$' \
    '^user: no response for 10 s' \
    '^lkx: Hang stopped responding and was stopped$' \
    '^user: files: open Boot disk' \
    '!still running|PANIC|Segmentation'

# Notifications and quick settings (the tests' image): Notify (the 11th icon)
# posts two; the status bar is pulled down (from 360,20 to 920): the panel,
# with them newest first. A tap on the first ("Again", 360,912) opens its app
# and dismisses it. Pulled again: Dark Mode (530,589) and the sound mode
# (190,589), then Back closes it. Home held opens it too.
path; APPSET=tests tap_app Notify; add phone_home sleep:0.8; go 360 20; add press:1; go 360 300; go 360 600; go 360 920; add release sleep:1
go 360 912; click; add sleep:1 phone_home sleep:0.8; go 360 20; click; add sleep:1; go 530 589; click; add sleep:0.5
go 190 589; click; add sleep:0.5 phone_back sleep:1 keydown:phone_home sleep:0.8 keyup:phone_home sleep:1
cp build/test-apps/litekernx.img build-linux/test/qs.img
run $SHELL_BIN build-linux/test/qs.img "$P"
check "notifications: posted, in the pulled-down panel, a tap opens the app; the panel's tiles; Back, Home held" \
    '^notify: Notify: Hello$' \
    '^notify: Notify: Again$' \
    '^qs: open$' \
    '^notify: dismissed Again$' \
    '^qs: closed$' \
    '^qs: light style$' \
    '^qs: sound mode Vibrate$' \
    '^shell: quick settings \(Home held\)$' \
    '!crashed|PANIC'

# Home edit mode (the plan: docs/HOME-EDIT-PLAN.md): hold the home screen (it zooms out to a card), Style, its
# Clock half, a style (Glass), a touch on the card lowers the sheet, drag the clock, Done (top right). The home
# clock's choices are kept in settings.txt. The card is 69% from y 140; the categories' tiles sit at y 1122
# (Widgets x 160, Style 360, Pages 560); a sheet's tabs at y 783 (x 140, 360, 578).
path; go 360 200; add press:1 sleep:2.6 release sleep:0.3; go 360 1122; click; add sleep:1.2
go 250 851; click; add sleep:0.8; go 605 1142; click; add sleep:0.5
go 360 400; click; add sleep:1.0
go 360 298; add sleep:0.1 press:1 sleep:0.2; go 300 358; add sleep:0.2 release sleep:0.4
go 621 96; click; add sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "home edit: hold, the Clock popup, a style, a drag, Done" \
    '^shell: home edit$' \
    '^shell: home clock font 0 style 3 .* at [0-9]+,[0-9]+$' \
    '^shell: home edit done' \
    '!crashed|PANIC'

# Home edit mode: an app taken off the home screen with its minus, kept across a restart.
path; go 360 200; add press:1 sleep:2.6 release sleep:0.3; go 153 399; click; add sleep:0.8; go 621 96; click; add sleep:1.2
run $SHELL_BIN build-linux/test/disk.img "$P"
check "home edit: an app's minus takes it off the home screen"     '^shell: home layout: removed '     '^shell: home edit done'     '!crashed|PANIC'
run $SHELL_BIN build-linux/test/disk.img "sleep:1"
check "the home screen's layout is kept across a restart"     '^home: [0-9]+ on the grid, [0-9]+ in the dock, [1-9][0-9]* off the home screen$'     '!crashed|PANIC'

# Home edit: Style > Icons (the Aero icon pack, a shape, no app names), a page added; kept across a restart.
path; go 360 200; add press:1 sleep:2.6 release sleep:0.3; go 360 1122; click; add sleep:1.2
go 228 944; click; add sleep:0.8; go 442 1074; click; add sleep:0.6; go 638 1235; click; add sleep:0.6; go 578 783; click; add sleep:1
go 303 958; click; add sleep:0.8; go 621 96; click; add sleep:1.2
run $SHELL_BIN build-linux/test/disk.img "$P"
check "home edit: an icon pack (Aero), icon shape and app names, a page added"     '^iconpack: aero, 23 icons$'     '^shell: home icons: pack aero$'     '^shell: home icons: shape 2, size 112, names off$'     '^shell: home pages: 3$'     '!crashed|PANIC'
run $SHELL_BIN build-linux/test/disk.img "sleep:1"
check "the icon pack, the icons' shape, the app names and the pages are kept across a restart"     '^home: style shape 2, size 112, names 0, pages 3, icons aero$'     '!crashed|PANIC'

# Home edit: a widget (Date) added from the Widgets sheet, kept across a restart. Pages first, to show the empty
# third page (added by the test before): the widget goes to the shown page's first free cell, so it is at cell 0
# there, with room to grow (the test after this one).
path; go 360 200; add press:1 sleep:2.6 release sleep:0.3; go 560 1122; click; add sleep:1.2
go 303 958; click; add sleep:0.8; go 140 783; click; add sleep:0.8
go 96 928; click; add sleep:0.8; go 621 96; click; add sleep:1.2
run $SHELL_BIN build-linux/test/disk.img "$P"
check "home edit: a widget is added from the Widgets sheet" \
    '^shell: home widget: added Date$' \
    '^shell: home edit done' \
    '!crashed|PANIC'
run $SHELL_BIN build-linux/test/disk.img "sleep:1"
check "the widget is kept across a restart" \
    '^home: 1 widgets$' \
    '!crashed|PANIC'

# Home edit: the widget (Date, kept from the test before, at cell 0 of the third page) selected and made wider by
# the dot on its right side: swipe to that page twice, hold, tap the widget, drag the dot one cell to the right.
path
for _ in 1 2; do go 600 560; add sleep:0.2 press:1 sleep:0.1; go 450 560; add sleep:0.05; go 300 560; add sleep:0.05; go 150 560; add sleep:0.1 release sleep:1.2; done
go 360 200; add press:1 sleep:2.6 release sleep:0.3
go 244 445; click; add sleep:0.5
go 354 445; add sleep:0.2 press:1 sleep:0.2; go 400 445; add sleep:0.1; go 469 445; add sleep:0.3 release sleep:0.8
run $SHELL_BIN build-linux/test/disk.img "$P"
check "home edit: a widget is selected and a dot on its frame makes it wider" \
    '^shell: home widget: Date is 3x1$' \
    '^shell: home widget: resized Date$' \
    '!crashed|PANIC'
run $SHELL_BIN build-linux/test/disk.img "sleep:1"
check "the widget's size is kept across a restart" \
    '^home: widget Date 3x1 at cell [0-9]+$' \
    '!crashed|PANIC'

# Settings > Display > App Icons: Arcade chosen, then its matching wallpaper (kernel/iconpack.c, SYS_ICONPACK).
path; tap_app Settings; go 360 345; click; add sleep:1.2; go 360 867; click; add sleep:1.2
go 360 676; click; add sleep:1.2; go 360 816; click; add sleep:1.5
run $SHELL_BIN build-linux/test/disk.img "$P"
check "Settings' App Icons: a pack, then its wallpaper" \
    '^user: settings: icons Arcade$' \
    '^shell: home icons: pack arcade$' \
    '^shell: home icons: arcade.s wallpaper$' \
    '!crashed|PANIC'

# The cover screen (a fake failing boot): a long hold on the control centre's flashlight tile starts it; Power,
# Home and the volume keys then do nothing (no lock, no screen off); a held Power ends it like a restart.
path; add keydown:phone_home sleep:0.8 keyup:phone_home sleep:1.0; go 105 760; add sleep:0.2 press:1 sleep:1.6 release sleep:1.0
add keydown:phone_power sleep:0.2 keyup:phone_power keydown:phone_home sleep:0.2 keyup:phone_home keydown:vol_up sleep:0.2 keyup:vol_up sleep:0.6
add keydown:phone_power sleep:1.6 keyup:phone_power sleep:3.0
run $SHELL_BIN build-linux/test/disk.img "$P"
check "the cover screen: held flashlight tile starts it, keys do nothing, held Power ends it" \
    '^shell: cover screen on$' \
    '^shell: cover screen: restarting$' \
    '^shell: cover screen off$' \
    '!^shell: lock' \
    '!^shell: Home$' \
    '!crashed|PANIC'

# Family controls, phase 1 (kernel/family.c): the screen time count. The shell runs with a quick clock
# (LKX_FAMILY_SPEED: a second of real time counts as N) and a scripted date (LKX_FAMILY_WALL, see
# platform/familyhost.c); tests/linux/family-check.py judges the sizes. Disk copies of their own.
FAM="build-linux/test"
FAMDAY=$(python3 -c "import datetime; print((datetime.date(2026,12,2)-datetime.date(1970,1,1)).days)")
famfile() { mtype -i "$1@@8388608" "::/LiteKern/family/$2" 2>/dev/null; }
cp build/litekernx.img $FAM/fam-gating.img
path; add sleep:1.0; tap_app Calculator; add sleep:1.0 phone_home sleep:3.0 phone_power sleep:5.0 phone_home sleep:0.6 spc sleep:1.0
LKX_FAMILY_SPEED=200 LKX_FAMILY_WALL="0=2026-12-02 12:00:00" run $SHELL_BIN $FAM/fam-gating.img "$P"
out+=$'\n'$(python3 tests/linux/family-check.py gating <<<"$out")
check "family: counts only with the screen on and unlocked, the front app only, saves when use stops" \
    "^family: counting under day $FAMDAY\$" \
    '^family: saved day [0-9]+: [0-9]+ s \[Calculator [0-9]+\]' \
    '^famcheck: calculator counted ok$' \
    '^famcheck: background not counted ok$' \
    '^famcheck: home counted in the total only ok$' \
    '^famcheck: locked time not counted ok$' \
    '^famcheck: saved when it stopped ok$' \
    '!famcheck: .* FAIL' '!crashed|PANIC'
FAMLAST=$(grep '^famcheck: last' <<<"$out" | awk '{print $4}')

# A restart: the count comes back from the disk and carries on.
LKX_FAMILY_SPEED=200 LKX_FAMILY_WALL="0=2026-12-02 12:00:00" run $SHELL_BIN $FAM/fam-gating.img "sleep:2.5"
out+=$'\n'$(python3 tests/linux/family-check.py reload "$FAMLAST" <<<"$out")
check "family: the count is saved and read again after a restart" \
    "^family: loaded, day $FAMDAY so far [0-9]+ s\$" \
    '^famcheck: reload keeps the count ok$' \
    '^famcheck: reload counts on ok$' \
    '!famcheck: .* FAIL' '!crashed|PANIC'

# Midnight: the date passes 24:00 at 0.3 s; the new day starts from nothing and the old one stays.
cp build/litekernx.img $FAM/fam-midnight.img
LKX_FAMILY_SPEED=100 LKX_FAMILY_WALL="0=2026-12-02 23:59:30" run $SHELL_BIN $FAM/fam-midnight.img "sleep:4"
check "family: at midnight a new day starts and the old one is kept" \
    "^family: counting under day $FAMDAY\$" \
    "^family: new day $((FAMDAY + 1))\$" \
    "^family: saved day $((FAMDAY + 1)): [0-9]+ s" \
    '!crashed|PANIC'
files="$(famfile $FAM/fam-midnight.img usage.a)$(famfile $FAM/fam-midnight.img usage.b)"
out="$files"
check "family: both days are in the files, the old one with its time" \
    "^day $FAMDAY [1-9][0-9]*\$" \
    "^day $((FAMDAY + 1)) [0-9]+\$"
# Days with nobody using it in between stay empty; a week or more later nothing old is left.
LKX_FAMILY_SPEED=10 LKX_FAMILY_WALL="0=2026-12-05 10:00:00" run $SHELL_BIN $FAM/fam-midnight.img "sleep:3"
check "family: after a gap the days in between are empty and the older ones are kept" \
    "^family: loaded, day $((FAMDAY + 1)) so far [0-9]+ s\$" \
    "^family: new day $((FAMDAY + 3))\$" \
    "^family: saved day $((FAMDAY + 3)): [0-9]+ s"
out="$(famfile $FAM/fam-midnight.img usage.a)$(famfile $FAM/fam-midnight.img usage.b)"
check "family: the gap's files keep the 7-day window" \
    "^day $FAMDAY [1-9][0-9]*\$" \
    "^day $((FAMDAY + 3)) [0-9]+\$"
LKX_FAMILY_SPEED=10 LKX_FAMILY_WALL="0=2026-12-20 10:00:00" run $SHELL_BIN $FAM/fam-midnight.img "sleep:3"
check "family: after more than a week nothing old is left" \
    "^family: new day $((FAMDAY + 18))\$"
out="$(famfile $FAM/fam-midnight.img usage.a)$(famfile $FAM/fam-midnight.img usage.b)"
check "family: ... and the old days are gone from the files" \
    "^day $((FAMDAY + 18)) [0-9]+\$" \
    "!^day $FAMDAY "

# The clock going back (at 3 s and 6 s of the quick clock it is yesterday, then later today): never a new day.
cp build/litekernx.img $FAM/fam-back.img
LKX_FAMILY_SPEED=100 LKX_FAMILY_WALL="0=2026-12-02 12:00:00;300=2026-12-01 12:00:00;600=2026-12-02 13:00:00" \
    run $SHELL_BIN $FAM/fam-back.img "sleep:8"
check "family: the clock going back doesn't start a day, and counting goes on" \
    "^family: the clock went back \(day $((FAMDAY - 1)), today is $FAMDAY\): staying on today\$" \
    "^family: saved day $FAMDAY: [0-9]{3,} s" \
    '!^family: new day' \
    "!^family: saved day $((FAMDAY - 1))" \
    '!crashed|PANIC'
# ... and a restart with the clock earlier than the saved day stays on the saved day.
LKX_FAMILY_SPEED=40 LKX_FAMILY_WALL="0=2026-11-20 09:00:00" run $SHELL_BIN $FAM/fam-midnight.img "sleep:3"
check "family: a restart with the clock back stays on the newest saved day" \
    "^family: loaded, day $((FAMDAY + 18)) so far " \
    "^family: the clock went back \(day $((FAMDAY - 12)), today is $((FAMDAY + 18))\): staying on today\$" \
    "^family: saved day $((FAMDAY + 18)): "

# A clock nobody has set (the phone's reads January 1970 after a start, until it is online): with a saved day
# it counts on under that day; with none it counts under a provisional day, which the real date then takes over.
LKX_FAMILY_SPEED=40 LKX_FAMILY_WALL="0=1970-01-31 20:34:00" run $SHELL_BIN $FAM/fam-gating.img "sleep:3"
check "family: no date yet, the count goes on under the saved day" \
    "^family: loaded, day $FAMDAY so far " \
    "^family: saved day $FAMDAY: " \
    '!^family: new day' '!^family: the clock went back' '!crashed|PANIC'
cp build/litekernx.img $FAM/fam-nodate.img
LKX_FAMILY_SPEED=100 LKX_FAMILY_WALL="0=1970-01-31 20:34:00;300=2026-12-02 12:00:00" run $SHELL_BIN $FAM/fam-nodate.img "sleep:6"
check "family: with no saved day, seconds counted before the date is known go to the day it turns out to be" \
    '^family: no date yet: counting under a provisional day$' \
    "^family: the date is known: day $FAMDAY, [1-9][0-9]* s counted before it kept\$" \
    "^family: saved day $FAMDAY: [0-9]{3,} s" \
    '!crashed|PANIC'

# Closed to every app: FamilySpy tries every way into /LiteKern/family; nothing gets through and the files don't change.
cp build/test-apps/litekernx.img $FAM/fam-spy.img
LKX_FAMILY_SPEED=200 LKX_FAMILY_WALL="0=2026-12-02 12:00:00" run $SHELL_BIN $FAM/fam-spy.img "sleep:2.5"
before=$(famfile $FAM/fam-spy.img usage.a | md5sum; famfile $FAM/fam-spy.img usage.b | md5sum)
path; APPSET=tests tap_app FamilySpy; add sleep:1.5
LKX_FAMILY_WALL="0=2026-12-02 12:00:00" run $SHELL_BIN $FAM/fam-spy.img "$P"
after=$(famfile $FAM/fam-spy.img usage.a | md5sum; famfile $FAM/fam-spy.img usage.b | md5sum)
check "family: no app can list, read, write, delete or rename the family files, nor the folders above" \
    '^user: familyspy: /LiteKern lists [0-9]+ entries' \
    '^user: familyspy: all refused$' \
    '!LEAK' '!crashed|PANIC'
if [ "$before" = "$after" ] && [ -n "$(famfile $FAM/fam-spy.img usage.a)" ]; then
    echo "PASS  family: the files are the same after the spy"
else
    echo "FAIL  family: the files changed or are missing"; failures=$((failures + 1))
fi

# Family controls, phase 2 (kernel/famrules.c): the limits. tests/linux/family-rules.py puts rules on a disk
# copy (parent PIN 123456). The "time's up" screen's targets: its Parent button (360,1048), OK (360,912), the
# apps it offers (108 + 168 k, 652). Family's PIN pad: rows at y 463, 591, 719, 847; columns 151, 359, 567.
famdigit() {
    case $1 in
        1) go 151 463 ;; 2) go 359 463 ;; 3) go 567 463 ;; 4) go 151 591 ;; 5) go 359 591 ;; 6) go 567 591 ;;
    esac
    click; add sleep:0.2
}
fampin() { local s=$1 i; for ((i = 0; i < ${#s}; i++)); do famdigit "${s:i:1}"; done; go 567 847; click; add sleep:1.2; }
famtap() { go "$1" "$2"; click; add "sleep:${3:-1}"; }
famrules() {    # famrules NAME RULES...: a fresh disk with those rules
    local img=$FAM/fam-$1.img
    shift
    cp build/litekernx.img $img && python3 tests/linux/family-rules.py $img "$@"
}
famrun() {      # famrun NAME SPEED "YYYY-MM-DD HH:MM:SS" STEPS
    LKX_FAMILY_SPEED=$2 LKX_FAMILY_WALL="0=$3" run $SHELL_BIN $FAM/fam-$1.img "$4"
}
FAMNOON="2026-12-02 12:00:00"

famrules locknow locknow=1
path; add sleep:1.5; tap_app Calculator; add phone_recents sleep:0.6 phone_home sleep:0.6 phone_back sleep:0.6
go 360 20; add sleep:0.2 press:1; go 360 320; add sleep:0.2; go 360 620; add sleep:0.2 release sleep:1; famtap 360 1188
add keydown:phone_power sleep:0.8 keyup:phone_power sleep:0.8
famrun locknow 1 "$FAMNOON" "$P"
check "family rules: lock now puts up the screen, and neither icons, keys, a swipe down nor the dock get past it" \
    '^family: rules on$' '^family: locked \(lock now\)$' '^family: screen: Locked$' '^shell: power menu \(Power held\)$' \
    '!^desktop: open' '!^family: screen gone' '!^shell: (Home|Recent apps)$' '!crashed|PANIC'

famrules unlock locknow=1
path; add sleep:1.5; famtap 360 1048 2.5; fampin 123456; famtap 600 316; add phone_home sleep:1; tap_app Calculator
famrun unlock 1 "$FAMNOON" "$P"
check "family rules: the Parent button, the PIN and the Lock now switch unlock the phone; the PIN is then forgotten" \
    '^family: screen: Parent$' '^user: family: page Parent controls$' '^family: unlocked$' \
    '^user: family: parent pages closed$' '^desktop: open Calculator$' '!crashed|PANIC'

famrules daily day=17
path; add sleep:1; tap_app Calculator; add sleep:12
famrun daily 100 "$FAMNOON" "$P"
check "family rules: the daily limit warns, then closes the app and locks" \
    '^family: warning: 15 minutes of screen time left$' '^family: warning: 1 minute of screen time left$' \
    '^notify: Family: Screen time$' '^family: locked \(daily limit\)$' '^family: holding Calculator$' \
    '^family: closing Calculator$' '!^family: 2 more' \
    "^family: screen: Time's up\$" '^desktop: close Calculator$' '!crashed|PANIC'

famrules bed bed=21:00-7:00
path; add sleep:1; tap_app Calculator; add sleep:6
famrun bed 10 "2026-12-02 20:59:20" "$P"
check "family rules: bedtime warns, closes the app and locks" \
    '^family: warning: 1 minute of screen time left$' '^desktop: open Calculator$' '^family: locked \(bedtime\)$' \
    '^family: closing Calculator$' '^family: screen: Bedtime$' '!crashed|PANIC'
famrun bed 10 "2026-12-03 06:59:30" "sleep:6"
check "family rules: ... and in the morning it ends by itself" \
    '^family: locked \(bedtime\)$' '^family: unlocked$' '^family: screen gone$'

famrules block app=Calculator,1,-1
path; add sleep:1.5; tap_app Calculator; famtap 360 912 1.5; tap_app Clock
famrun block 1 "$FAMNOON" "$P"
check "family rules: a blocked app doesn't open; OK goes home, and other apps open" \
    '^family: Calculator refused$' '^family: screen: Calculator is blocked$' '^family: screen gone$' \
    '^desktop: open Clock$' '!^desktop: open Calculator$' '!crashed|PANIC'

famrules applimit app=Calculator,0,1
path; add sleep:1; tap_app Calculator; add sleep:5 phone_home sleep:1; tap_app Calculator
famrun applimit 20 "$FAMNOON" "$P"
check "family rules: one app's own limit warns, closes it and keeps it closed, the phone open" \
    '^family: warning: 1 minute left for Calculator$' '^family: closing Calculator$' \
    "^family: screen: Time's up for Calculator\$" '^desktop: close Calculator$' '^family: Calculator refused$' \
    '!^family: locked' '!crashed|PANIC'

famrules games games=1
path; add sleep:1; tap_app Snake; add sleep:9
famrun games 20 "$FAMNOON" "$P"
check "family rules: the games' limit together closes a game" \
    '^family: warning: 1 minute left for games$' '^family: closing Snake$' "^family: screen: Time's up for games\$" \
    '!crashed|PANIC'

famrules always locknow=1 app=Calculator,2,-1
path; add sleep:2; famtap 108 652 2; add phone_home sleep:1.5
famrun always 1 "$FAMNOON" "$P"
check "family rules: an app marked always open runs while the phone is locked, and Home leads back to the screen" \
    '^family: screen: Locked$' '^desktop: open Calculator$' '!^family: closing Calculator$' \
    '^shell: Home$' '!crashed|PANIC'

famrules bonus day=0 bonus=30
famrun bonus 10 "$FAMNOON" "sleep:7"
check "family rules: bonus time opens a used-up day, runs out, and it locks again" \
    '^family: warning: 1 minute of screen time left$' '^family: locked \(daily limit\)$' "^family: screen: Time's up\$" \
    '!crashed|PANIC'

# Website rules (phase 4), the shell's side: the rules it hands the browser engine (LKX_WEB_RULES), the apps
# it keeps closed while no engine can carry them out (LKX_WEB_ENGINE: the engine's marker), and the DNS
# switch (LKX_RESOLV).
webrun() {      # webrun NAME STEPS
    rm -f $FAM/web-rules
    LKX_WEB_RULES=$FAM/web-rules LKX_WEB_ENGINE=$FAM/web-engine LKX_RESOLV=$FAM/resolv famrun $1 1 "$FAMNOON" "$2"
    out+=$'\n'$(sed 's/^/engine: /' $FAM/web-rules 2>/dev/null)$'\n'$(sed 's/^/resolv: /' $FAM/resolv 2>/dev/null)
}
rm -f $FAM/web-engine $FAM/resolv.lkx-network
echo "nameserver 192.0.2.1" > $FAM/resolv
famrules webshut web=1,0 site=0,example.com
path; add sleep:1.5; tap_app "Class Charts"; famtap 360 912 1.5; add phone_home sleep:1; tap_app Calculator
webrun webshut "$P"
check "family web: with website rules and no engine that can filter, Class Charts stays closed, other apps open" \
    '^family: Class Charts refused$' '^family: screen: Class Charts is closed$' '^desktop: open Calculator$' \
    '!^desktop: open Class Charts$' '^engine: mode block$' '^engine: safe 1$' '^engine: block example\.com$' \
    '^resolv: nameserver 192\.0\.2\.1$' '!crashed|PANIC'
touch $FAM/web-engine
path; add sleep:1.5; tap_app "Class Charts"
webrun webshut "$P"
check "family web: ... with one, it opens" '^desktop: open Class Charts$' '!^family: .* refused' '!crashed|PANIC'

famrules webdns web=0,1
webrun webdns "sleep:3"
check "family web: adult-site blocking points the phone at the family DNS" \
    '^engine: mode off$' '^engine: safe 1$' '^resolv: nameserver 1\.1\.1\.3$' '^resolv: nameserver 1\.0\.0\.3$' \
    '!^resolv: nameserver 192' '!crashed|PANIC'
famrules webdns on=0 web=2,1
webrun webdns "sleep:3"
check "family web: ... and with the controls off the network's own is back, nothing filtered" \
    '^engine: mode off$' '^engine: safe 0$' '^resolv: nameserver 192\.0\.2\.1$' '!^resolv: nameserver 1\.' \
    '!crashed|PANIC'

# A parent sets it up in the app: only listed sites, one typed as an address; a number address is refused.
webdrag() { go 360 1100; add sleep:0.2 press:1 sleep:0.1; go 360 900; add sleep:0.05; go 360 700; add sleep:0.05; go 360 500; add sleep:0.3 release sleep:1.2; }
webpages() { path; add sleep:1.5; tap_app Family; add sleep:1; famtap 360 660; fampin 123456; add sleep:1; webdrag; famtap 360 944; }
famrules webui
webpages; famtap 360 412; famtap 360 536; famtap 360 306
add h t t p s shift-semicolon slash slash w w w dot shift-e x a m p l e dot c o m slash x ret sleep:1.5
famtap 360 386; add 1 0 dot 0 dot 0 dot 1 ret sleep:1.5
webrun webui "$P"
check "family web: a parent picks only listed sites and adds one in the app; a number address isn't a site" \
    '^family: rules changed \(12: 2 0 0 0 \)$' '^family: rules changed \(14: 1 1 0 0 example\.com\)$' \
    '^user: family: change 14: -22$' '^engine: mode only$' '^engine: allow classcharts\.com$' \
    '^engine: allow example\.com$' '!^engine: allow 10' '!crashed|PANIC'
out="$(famfile $FAM/fam-webui.img rules.a)$(famfile $FAM/fam-webui.img rules.b)"
check "family web: ... saved in the rules file" '^web 2 0$' '^site 1 example\.com$'
webpages; famtap 360 536; famtap 360 262; famtap 360 262
webrun webui "$P"
check "family web: ... kept through a restart, and removed again" \
    '^family: rules changed \(14: 1 0 0 0 example\.com\)$' '^engine: mode only$' '!^engine: allow example' \
    '!crashed|PANIC'

# 2 more minutes: no PIN, once a day for each limit; the app waits and comes back as it was. The button:
# (360,776) on one app's screen, (360,912) on the whole phone's. At speed 10 a minute is 6 s.
famrules more app=Calculator,0,1
path; add sleep:1; tap_app Calculator; add sleep:8; famtap 360 776 3; add sleep:13; famtap 360 776 1; famtap 360 912 1.5; add phone_home sleep:1; tap_app Calculator
famrun more 10 "$FAMNOON" "$P"
out+=$'\n'"taken: $(grep -ac '^family: 2 more minutes' <<<"$out")"
check "family rules: 2 more minutes brings an app's waiting window back, once; then it closes" \
    '^family: holding Calculator$' '^family: 2 more minutes \(Calculator\)$' '^desktop: restore Calculator$' \
    '^family: closing Calculator$' '^family: Calculator refused$' '^taken: 1$' '!crashed|PANIC'

famrules moreday day=1
path; add sleep:1; tap_app Calculator; add sleep:8; famtap 360 912 3; add sleep:13; famtap 360 912 1
famrun moreday 10 "$FAMNOON" "$P"
out+=$'\n'"taken: $(grep -ac '^family: 2 more minutes' <<<"$out")"
check "family rules: 2 more minutes of screen time, once; then the phone locks for good" \
    '^family: locked \(daily limit\)$' '^family: holding Calculator$' '^family: 2 more minutes \(screen time\)$' \
    '^family: unlocked$' '^desktop: restore Calculator$' '^desktop: close Calculator$' '^taken: 1$' '!crashed|PANIC'
path; add sleep:2; famtap 360 912 1.5
famrun moreday 1 "$FAMNOON" "$P"
check "family rules: ... and a restart doesn't give it again" \
    '^family: screen: Time' '!^family: 2 more' '!crashed|PANIC'

famrules nomore bed=21:00-7:00 app=Calculator,1,-1
path; add sleep:2; famtap 360 912 1; famtap 360 776 1
famrun nomore 1 "2026-12-02 22:00:00" "$P"
check "family rules: no 2 more minutes at bedtime" '^family: screen: Bedtime$' '!^family: 2 more' '!crashed|PANIC'

famrules offrules on=0 locknow=1 app=Calculator,1,-1
path; add sleep:1.5; tap_app Calculator
famrun offrules 1 "$FAMNOON" "$P"
check "family rules: switched off, nothing is blocked" \
    '^family: rules off$' '^desktop: open Calculator$' '!^family: screen' '!^family: .* refused' '!crashed|PANIC'

famrules wrong locknow=1
path; add sleep:1.5; famtap 360 1048 2.5; fampin 111111; fampin 111111; fampin 111111; fampin 123456
famrun wrong 1 "$FAMNOON" "$P"
check "family rules: three wrong PINs make it wait, the right one too" \
    '^family: wrong parent PIN \(3 in a row\)$' '^user: family: change 1: -16$' '!^family: unlocked' \
    '!^user: family: page Parent controls' '!crashed|PANIC'
path; add sleep:1.5; famtap 360 1048 2.5; fampin 123456
famrun wrong 1 "$FAMNOON" "$P"
check "family rules: ... and a restart doesn't cut the wait short" \
    '^user: family: change 1: -16$' '!^user: family: page Parent controls'

# The first PIN, set in the app, and an app blocked from its pages: both still there after a restart.
cp build/litekernx.img $FAM/fam-first.img
path; add sleep:1; tap_app Family; add sleep:1; famtap 360 468; fampin 123456; fampin 123456
famtap 360 1224; famtap 360 316; famtap 360 594 1.5; add phone_home sleep:1; tap_app Calculator
famrun first 1 "$FAMNOON" "$P"
check "family rules: the first PIN is set in the app, and an app blocked there doesn't open" \
    '^family: parent PIN set, controls on$' '^family: rules changed \(7: 1 -1 0 0 Calculator\)$' \
    '^family: Calculator refused$' '!crashed|PANIC'
famrun first 1 "$FAMNOON" "sleep:2"
check "family rules: ... and they are kept" '^family: rules on$'
out="$(famfile $FAM/fam-first.img rules.a)$(famfile $FAM/fam-first.img rules.b)"
check "family rules: the file holds the app's rule and a hash, not the PIN" \
    '^app 1 -1 Calculator$' '^pin [0-9a-f]{32} [0-9a-f]{64}$' '!123456'

# No date after a start (the phone's clock): worked out from the saved date and the clock's counter.
famrules date bed=21:00-7:00
LKX_FAMILY_COUNTER=1000000 famrun date 40 "$FAMNOON" "sleep:3"
out="$(famfile $FAM/fam-date.img usage.a)$(famfile $FAM/fam-date.img usage.b)"
check "family date: the date is saved with the clock's counter" '^clock [0-9]{9,} 10000[0-9]{2}$'
cp $FAM/fam-date.img $FAM/fam-datelost.img
cp $FAM/fam-date.img $FAM/fam-datenext.img
LKX_FAMILY_COUNTER=1036000 famrun date 1 "1970-01-31 20:34:00" "sleep:3"
check "family date: with no date, the counter gives it: bedtime applies ten hours on" \
    '^family: locked \(bedtime\)$' "!^family: .*isn't trusted" '!^family: new day' '!crashed|PANIC'
LKX_FAMILY_COUNTER=1086400 famrun datenext 1 "1970-01-31 20:34:00" "sleep:3"
check "family date: ... and a day later it is the next day" "^family: new day $((FAMDAY + 1))\$" '!^family: locked'
LKX_FAMILY_COUNTER=500 famrun datelost 1 "1970-01-31 20:34:00" "sleep:3"
check "family date: a counter that started again (the battery out) isn't trusted" \
    "^family: the clock's counter started again: the saved date isn't trusted\$" \
    '!^family: new day' '!^family: locked' '!crashed|PANIC'

# The owner's way out (over ssh on the phone): a file that wipes the controls.
famrules reset locknow=1
touch $FAM/fam-reset-asked
LKX_FAMILY_RESET=$FAM/fam-reset-asked famrun reset 1 "$FAMNOON" "sleep:2.5"
out+=$'\n'$([ -e $FAM/fam-reset-asked ] && echo "reset file: still there" || echo "reset file: taken")
check "family rules: the reset file wipes the controls and is taken away" \
    '^family: the controls were reset from outside$' '^reset file: taken$' '!^family: locked' '!crashed|PANIC'
famrun reset 1 "$FAMNOON" "sleep:2"
check "family rules: ... and they stay wiped" '^family: rules off$'

# The calls an app might try: without the PIN nothing changes, and the time zone stays shut. The setup may run.
cp build/test-apps/litekernx.img $FAM/fam-spy2.img
python3 tests/linux/family-rules.py $FAM/fam-spy2.img app=Snake,1,-1
path; add sleep:1; APPSET=tests tap_app FamilySpy; add sleep:3
famrun spy2 1 "$FAMNOON" "$P"
check "family rules: without the PIN an app can't change them or the time zone" \
    '^user: familyspy: change 1 without the PIN: -1, controls on$' \
    '^user: familyspy: change 2 without the PIN: -1, controls on$' \
    '^user: familyspy: change 3 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: change 9 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: change 10 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: change 11 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: change 12 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: change 13 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: change 14 without the PIN: -(1|16), controls on$' \
    '^user: familyspy: time zone: -1$' '^user: familyspy: setup: 0$' \
    '^user: familyspy: all refused$' '!^family: rules changed' '!crashed|PANIC'

# Family controls, phase 3 (platform/famlink.c): the link to the parents' phones, against a made-up
# server (tests/linux/family-server.py).
famserver() {
    rm -f $FAM/srv.port $FAM/srv.log
    python3 tests/linux/family-server.py $FAM/srv.port $FAM/srv.log "$@" &
    FAMSRV=$!
    for _ in $(seq 50); do [ -s $FAM/srv.port ] && break; sleep 0.1; done
    printf 'url=http://127.0.0.1:%s\nkey=test-public-key\n' "$(cat $FAM/srv.port)" > $FAM/family.conf
}
famstop() { kill $FAMSRV; wait $FAMSRV 2>/dev/null || true; out+=$'\n'$(cat $FAM/srv.log 2>/dev/null); }

famrules linkapp
famserver --link
path; add sleep:1; famtap 612 608 1.5; famtap 360 660 1.5; fampin 123456
add press:1 sleep:0.1; go 567 547; add sleep:0.2; go 567 247; add sleep:0.3 release sleep:1.5
famtap 360 1068 2; famtap 360 306 7
LKX_FAMILY_CONF=$FAM/family.conf famrun linkapp 10 "$FAMNOON" "$P"
famstop
check "family link: a code from the phone links a parent's phone" \
    '^family: link: not registered$' '^user: family: page Phones$' '^family: link: registered$' \
    '^family: link: a code is showing$' '^family: link: 1 parent linked$' '^server: register secret=64$' \
    '!crashed|PANIC'

famrules unlink link=1
famserver --linked
path; add sleep:1; famtap 612 608 1.5; famtap 360 660 1.5; fampin 123456
add press:1 sleep:0.1; go 567 547; add sleep:0.2; go 567 247; add sleep:0.3 release sleep:1.5
famtap 360 1068 2; famtap 360 510 4
LKX_FAMILY_CONF=$FAM/family.conf famrun unlink 10 "$FAMNOON" "$P"
famstop
check "family link: Unlink all in the app, behind the PIN, unlinks the phone and tells the server"     '^user: family: page Phones$' '^user: family: change 11: 0$' '^family: link: every parent unlinked$'     '^server: unlink$' '!crashed|PANIC'

famrules llate link=2
famserver --linked
LKX_FAMILY_CONF=$FAM/family.conf famrun llate 10 "$FAMNOON" "sleep:3"
famstop
check "family link: a parent who used the code just before a restart is still found" \
    '^family: link: no parent linked$' '^family: link: 1 parent linked$' '!crashed|PANIC'

famrules lremote link=1
famserver --command 8,1,0,0,0, --lose-first-done
LKX_FAMILY_CONF=$FAM/family.conf famrun lremote 10 "$FAMNOON" "sleep:5"
famstop
out+=$'\n'"applied: $(grep -ac '^family: link: command 8 from a parent' <<<"$out")"
check "family link: a parent's lock now arrives, is carried out once and is reported, even sent twice" \
    '^family: link: linked$' '^family: link: command 8 from a parent: 0$' '^family: screen: Locked$' \
    '^server: lost a done$' '^server: done id=1 result=0$' '^server: sync on=1 locked=1 ' '^applied: 1$' \
    '!abababab' '!crashed|PANIC'

famrules lask day=0 link=1
famserver --answer 15
path; add sleep:2; famtap 200 1048 3
LKX_FAMILY_CONF=$FAM/family.conf famrun lask 10 "$FAMNOON" "$P"
famstop
check "family link: ask for more time on the screen, and a parent's yes opens the phone" \
    '^family: link: asked for more time$' '^family: link: answer: 15 minutes$' '^family: unlocked$' \
    '^server: ask reason=3 app=$' '^server: seen 7$' '!crashed|PANIC'

famrules lgone link=1
famserver --unknown-phone
LKX_FAMILY_CONF=$FAM/family.conf famrun lgone 10 "$FAMNOON" "sleep:3"
famstop
check "family link: a server that doesn't know the phone any more makes it forget the link" \
    "^family: link: the server doesn't know this phone" '!crashed|PANIC'

famrules ltime link=1
famserver --linked
path; add sleep:1; tap_app Clock; add sleep:6
LKX_FAMILY_CONF=$FAM/family.conf famrun ltime 20 "$FAMNOON" "$P"
famstop
check "family link: the parents are told the time in Clock too, though it takes no rules"     '^server: used Clock \(takes no rules\)$' '!crashed|PANIC'

# Class Charts is the school's site as an app of its own, built from the Browser's code. (The PC has no
# browser engine, so it says so: this checks the app, not the page.)
cp build/litekernx.img $FAM/cc.img
path; add sleep:1; tap_app "Class Charts"; add sleep:2 phone_home sleep:1
run $SHELL_BIN $FAM/cc.img "$P"
check "Class Charts: opens as its own app, not in the Browser" \
    '^desktop: open Class Charts$' '^user: classcharts: open$' '!^desktop: open Browser$' '!crashed|PANIC'

# The kernel's own UI self-tests, unchanged, on Linux.
for t in wm gfx widgets; do
    run build-linux/selftest-$t/lkx-shell build-linux/test/disk.img "sleep:0.5"
    check "the kernel's $t self-test passes on Linux" \
        "^selftest: $t ([0-9]+)/\\1 passed$" \
        '!selftest: FAIL|PANIC|Segmentation'
done

echo
[ $failures -eq 0 ] && echo "linux: all tests passed" || { echo "linux: $failures FAILED"; exit 1; }
