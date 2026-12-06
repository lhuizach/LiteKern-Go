#!/usr/bin/env bash
# Shell screens as they are today. In WSL: bash docs/mockups/ui-overhaul/shell-shots.sh [OUTDIR]
cd "$(dirname "$0")/../../.."
out=${1:-docs/mockups/ui-overhaul/today-raw}
mkdir -p "$out" build-linux/check
cp build/litekernx.img build-linux/check/disk.img
TEST_APPS="tests/apps/notify"
make -s -f platform/Makefile EXTRA_APPS="$TEST_APPS" >/dev/null 2>&1
rm -f build/test-apps/litekernx.img build/test-apps/mbr.bin
make -s BUILD=build/test-apps FAT_MB=64 "EXTRA_APPS=$TEST_APPS" build/test-apps/litekernx.img >/dev/null 2>&1
cp build/test-apps/litekernx.img build-linux/check/notes.img
W=720 H=1280
shot() { # NAME IMG STEPS [env]
    timeout 90 build-linux/lkx-shell --backend headless --disk "$2" --size 720x1280 --keys "$3" --for 30 >/dev/null 2>&1
    echo "$1 $([ -f $out/$1.png ] && echo ok || echo MISSING)"
}
m() { echo -n "move:$(( $1 - 360 )),$(( $2 - 640 )) "; }   # absolute move from centre only at start
# 'go' steps are relative to the previous point; track it
PX=360 PY=640; P=""
go() { P+=" move:$(( $1 - PX )),$(( $2 - PY ))"; PX=$1 PY=$2; }
rst() { PX=360 PY=640; P=""; }
rst; P="sleep:1.5 shot:$out/shell-home.png"; shot shell-home build-linux/check/disk.img "$P"
rst; go 360 900; P+=" press:1"; go 360 700; go 360 400; go 360 200; P+=" release sleep:1.2 shot:$out/shell-drawer.png"; shot shell-drawer build-linux/check/disk.img "$P"
rst; go 360 200; P+=" press:1 sleep:2.6 release sleep:1 shot:$out/shell-edit.png"; shot shell-edit build-linux/check/disk.img "$P"
rst; P="sleep:0.5 phone_power sleep:1.5 shot:$out/shell-lock.png"; shot shell-lock build-linux/check/disk.img "$P"
rst; P="sleep:0.5 phone_power sleep:1.2 press:1 release sleep:0.3 press:1"; go 360 500; go 360 400; go 360 340; P+=" release sleep:1.5 shot:$out/shell-pin.png"; shot shell-pin build-linux/check/disk.img "$P"
rst; P="keydown:phone_power sleep:0.8 keyup:phone_power sleep:0.6 shot:$out/shell-powermenu.png"; shot shell-powermenu build-linux/check/disk.img "$P"
rst; go 360 20; P+=" press:1"; go 360 300; go 360 600; go 360 920; P+=" release sleep:1.2 shot:$out/shell-controlcentre.png"; shot shell-controlcentre build-linux/check/disk.img "$P"
# notifications: Notify is the 11th-ish icon; use appslot on the tests' image
read -r nx ny npg < <(APPSET=tests python3 tests/linux/appslot.py Notify --tests "tests/apps/notify" 2>/dev/null || echo "0 0")
rst; P="sleep:1 move:$((nx-360)),$((ny-640)) sleep:0.2 press:1 release sleep:1 phone_home sleep:0.8"; PX=$nx; PY=$ny; go 360 20; P+=" press:1"; go 360 300; go 360 600; go 360 920; P+=" release sleep:1.2 shot:$out/shell-notifications.png"; shot shell-notifications build-linux/check/notes.img "$P"
rst; P="sleep:1 move:$((nx-360)),$((ny-640)) sleep:0.2 press:1 release sleep:1 phone_home sleep:0.8 phone_power sleep:1.5 shot:$out/shell-lock-notes.png"; shot shell-lock-notes build-linux/check/notes.img "$P"
# switcher: Calculator, Files then recents
rst; P="sleep:1"; 
read -r cx cy cpg < <(python3 tests/linux/appslot.py Calculator)
P+=" move:$((cx-360)),$((cy-640)) sleep:0.2 press:1 release sleep:1.5 phone_home sleep:0.8 move:$((0)),0 phone_recents sleep:1.2 shot:$out/shell-switcher.png"
shot shell-switcher build-linux/check/disk.img "$P"
