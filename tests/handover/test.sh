#!/usr/bin/env bash
# The handover reset (platform/handover.c) on the PC: a disk and a stand-in extras folder with someone's things
# on them, the shell started with the reset asked for, then what's gone and what's kept. Needs mtools and a built
# shell (make -s -f platform/Makefile). Run from the checkout: bash tests/handover/test.sh
set -u
cd "$(dirname "$0")/../.."
T=build-linux/handover-test
rm -rf "$T"; mkdir -p "$T"
DISK=$T/disk.img; EX=$T/extras; OFF=@@8388608
cp build/litekernx.img "$DISK"
pass=0; fail=0
check() { if eval "$2"; then pass=$((pass + 1)); echo "PASS  $1"; else fail=$((fail + 1)); echo "FAIL  $1"; fi; }
shell() { timeout 60 build-linux/lkx-shell --backend headless --disk "$DISK" --size 720x1280 --keys "$1" --for 40 > "$2" 2>&1; }

# someone's phone: a first start makes the settings, then their things
shell "sleep:12 quit" $T/first.log
echo "wifi 486f6d65 7365637265 74" > $T/wifi.txt; echo "x" > $T/f
mmd -D s -i $DISK$OFF ::/LiteKern ::/LiteKern/family ::/Pictures/Camera ::/Games ::/Games/deep ::/Games/deep/er 2>/dev/null
mcopy -o -i $DISK$OFF $T/wifi.txt ::/LiteKern/wifi.txt
for p in LiteKern/family/rules.a LiteKern/family/link.a LiteKern/family/usage.a Pictures/Camera/IMG-1.png \
         Documents/secret.txt snake.dat Games/deep/er/save.dat; do mcopy -o -i $DISK$OFF $T/f ::/$p; done
mkdir -p $EX/music $EX/inbox $EX/lkx-connekt $EX/alpine/root/t $EX/alpine/root/.config/wpe \
         $EX/alpine/root/.cache/wpe $EX/alpine/root/.cache/mesa_shader_cache $EX/alpine/root/.local/share/wpe \
         $EX/alpine/usr/local/bin
for p in music/song.wav inbox/doc.txt weather.cfg lkx-film.avi lkx-film.avi.prev lkx-connekt/identity.pem \
         alpine/root/lkx-cookies.sqlite alpine/root/ct.ppm alpine/root/t/x alpine/root/.config/wpe/a \
         alpine/root/.cache/wpe/page alpine/root/.cache/mesa_shader_cache/s alpine/root/.local/share/wpe/ls \
         alpine/usr/local/bin/lkx-webd enter.sh web-scale; do echo x > $EX/$p; done

# without the flag nothing happens
LKX_EXTRAS_ROOT=$EX shell "sleep:12 quit" $T/noflag.log
check "without lkx-reset nothing is touched" \
    'mdir -b -i $DISK$OFF ::/Documents | grep -q secret.txt && [ -f $EX/music/song.wav ] && ! grep -q handover: $T/noflag.log'

before=$(mdir -/ -b -i $DISK$OFF ::/ 2>/dev/null)
check "the listing finds the things before the reset (so the checks below mean something)" \
    'grep -qi "/LiteKern/family/rules.a$" <<< "$before" && grep -qi "/Games/deep/er/save.dat$" <<< "$before" && grep -qi "/LiteKern/wifi.txt$" <<< "$before"'

# the reset
touch $EX/lkx-reset
LKX_EXTRAS_ROOT=$EX LKX_SETUP=1 shell "sleep:12 nopointer shot:$T/after.png quit" $T/reset.log
grep "handover:" $T/reset.log
listing=$(mdir -/ -b -i $DISK$OFF ::/ 2>/dev/null)
check "the log says it reset" 'grep -q "handover: done" $T/reset.log'
for p in LiteKern/wifi.txt LiteKern/family/rules.a LiteKern/family/link.a LiteKern/family/usage.a \
         Pictures/Camera/IMG-1.png Documents/secret.txt snake.dat Games/deep/er/save.dat; do
    check "data disk: $p is gone" '! grep -qi "/$p\$" <<< "$listing"'
done
check "data disk: no users (no PIN) after it" '! grep -qi "users.txt" <<< "$listing"'
for p in music/song.wav inbox/doc.txt weather.cfg lkx-film.avi.prev alpine/root/lkx-cookies.sqlite \
         alpine/root/ct.ppm alpine/root/t alpine/root/.local alpine/root/.cache/wpe/page lkx-reset; do
    check "extras: $p is gone" '[ ! -e $EX/$p ]'
done
for p in music inbox lkx-film.avi lkx-connekt/identity.pem alpine/root/.config/wpe/a \
         alpine/root/.cache/mesa_shader_cache/s alpine/usr/local/bin/lkx-webd enter.sh web-scale lkx-setup; do
    check "extras: $p is kept" '[ -e $EX/$p ]'
done
check "the first-run setup shows" 'grep -q "setup: started" $T/reset.log'
echo "handover: $pass passed, $fail failed"
[ $fail -eq 0 ]
