#!/usr/bin/env bash
# LiteConnekt on the phone: lkx-shell at LiteKern Go's 720x1280, hidden and
# driven by scripted touches (platform/headless.c), with a real lkx-connektd,
# paired with another whose shell is tests/connekt/fakephone playing a
# computer. All on this computer's own network. Needs what platform/Makefile
# needs, and OpenSSL's development files for this computer's own kind of
# program.
#
#   bash tests/connekt/test-phone.sh
#
# It uses ports 47951-47962 and build-linux/connekt-test/.
set -uo pipefail
cd "$(dirname "$0")/../.."
repo=$PWD
B=build-linux
T=build-linux/connekt-test
W=720 H=1280
work=$(mktemp -d)
pids=()
cleanup() {
    for p in "${pids[@]:-}"; do kill "$p" 2>/dev/null; done
    wait 2>/dev/null
    rm -rf "$work"
}
trap cleanup EXIT

TEST_APPS=""
make -s -f platform/Makefile >/dev/null || exit 1
make -s BUILD=build/test-connekt FAT_MB=64 build/test-connekt/litekernx.img >/dev/null || exit 1

c=connekt
${CC:-gcc} -std=gnu11 -O2 -Wall -Wextra -Werror -I. $c/connektd.c $c/tls.c $c/pair.c \
    -o "$work/lkx-connektd" -lssl -lcrypto || exit 1
${CC:-gcc} -std=gnu11 -O2 -Wall -Wextra -Werror -I. tests/connekt/fakephone.c -o "$work/fakephone" || exit 1

mkdir -p $T "$work/pc" "$work/phone"
cp build/test-connekt/litekernx.img $T/disk.img

failures=0 total=0 out=
check() {   # NAME REGEX...: each must match a line of $out; one starting with ! none
    local name=$1 re ok=1
    shift
    total=$((total + 1))
    for re in "$@"; do
        if [ "${re:0:1}" = "!" ]; then
            grep -Eq -- "${re:1}" <<<"$out" && ok=0
        else
            grep -Eq -- "$re" <<<"$out" || ok=0
        fi
    done
    if [ $ok -eq 1 ]; then
        echo "PASS  $name"
    else
        echo "FAIL  $name"
        failures=$((failures + 1))
        sed '/^$/d; s/^/      /' <<<"$out" | grep -E 'connekt|lkx|users|lock|files|gallery|desktop|notif' | tail -n 40
    fi
}

# The other device: a computer, paired by itself when asked, and its lkx-connektd.
mkfifo "$work/pc/in"
exec 4<>"$work/pc/in"
mkdir -p "$work/pc-inbox"
"$work/fakephone" "$work/pc/sock" --computer --name "Test PC" --auto-yes \
    --take --inbox "$work/pc-inbox" \
    < "$work/pc/in" > "$work/pc.log" 2>&1 &
pids+=($!)
LKX_CONNEKT_SOCKET=$work/pc/sock LKX_CONNEKT_STATE=$work/pc LKX_CONNEKT_PORT=47952 \
    LKX_CONNEKT_BEACON=47962,127.0.0.1,47961 "$work/lkx-connektd" 2> "$work/pc-daemon.log" &
pids+=($!)
# This phone's lkx-connektd.
phone_daemon() {
    LKX_CONNEKT_SOCKET=$work/phone/sock LKX_CONNEKT_STATE=$work/phone LKX_CONNEKT_PORT=47951 \
        LKX_CONNEKT_BEACON=47961,127.0.0.1,47962 "$work/lkx-connektd" >> "$work/phone-daemon.log" 2>&1 &
    pids+=($!)
    echo $! > "$work/phone-daemon.pid"
}
phone_daemon
printf 'on\npair\n' >&4

# shell DISK "STEPS": $out is its log.
shell() {
    out=$(LKX_APPS=$B LKX_CONNEKT_SOCKET=$work/phone/sock LKX_CONNEKT_NAME="Test phone" \
          timeout 120 $B/lkx-shell --backend headless --disk "$1" --size ${W}x$H --for 100 \
          --keys "$2 sleep:0.3 quit" 2>&1 < /dev/null)
}

# Touches: absolute places turned into moves from the screen's centre, as
# tests/linux/test-linux.sh does.
path() { PX=$((W / 2)) PY=$((H / 2)) P=""; }
go() { P+=" move:$(( $1 - PX )),$(( $2 - PY ))"; PX=$1 PY=$2; }
tap() { go "$1" "$2"; P+=" sleep:0.2 press:1 release sleep:0.7"; }
add() { P+=" $*"; }
open_app() {
    local xy
    xy=$(python3 tests/linux/appslot.py "$1" ${APPSET:+--tests "$TEST_APPS"}) || { echo "no app $1" >&2; exit 1; }
    tap "${xy% *}" "${xy#* }"; add sleep:1.5
}

# The screen is 720x1280: the status bar's 56 px, then the app's own window.
# Its buttons stack up from the bottom: the last at y 1204 (on the screen), the one above it at 1100.
BOTTOM=1204 ABOVE=1100 FIRST_CARD=338
ONE="sleep:1.5"

path; add sleep:1.5; open_app "LiteConnekt"; add shot:$T/off.png
tap 360 $BOTTOM; add shot:$T/home.png
tap 360 $BOTTOM; add sleep:3.5 shot:$T/pair.png
tap 360 $FIRST_CARD; add sleep:3 shot:$T/code.png
tap 360 $ABOVE; add sleep:3 shot:$T/result.png
tap 360 $BOTTOM; add sleep:1 shot:$T/paired.png
shell $T/disk.img "$P"
check "turned on, paired by touch: the computer's card at the top"     '^connekt: ready, off, 0 paired$' '^user: connekt: screen off, 0 paired, may change 1$'     '^connekt: turned on$' '^user: connekt: screen home, 0 paired' '^connekt: pairing open$'     '^user: connekt: screen pair,' '^connekt: pairing code with Test PC$' '^user: connekt: screen code'     '^connekt: the user said the codes match$' '^user: connekt: paired$'     '^connekt: Test PC connected$' '^user: connekt: cards: Test PC$'

shell $T/disk.img "sleep:8"
check "after a restart it reconnects by itself, with the app closed"     '^connekt: ready, on, 1 paired$' '^connekt: Test PC connected$' '!^connekt: pairing open'

# --- files
PART=8388608                    # where the disk's files start
on_disk() { mcopy -o -i "$1@@$PART" "::$2" "$3" 2>/dev/null; }
offer_in() { (sleep "$1"; echo "send $2" >&4) & pids+=($!); }
printf 'from the computer: %s
' "$(date +%s%N)" > "$work/from-pc.txt"

# A file offered while the app is closed comes as a notification: nothing opens by itself.
# Opening the app (as the notification does) shows the offer; Save counts after a moment.
offer_in 7 "$work/from-pc.txt"
path; add sleep:11; open_app "LiteConnekt"; add shot:$T/offer.png; tap 360 $ABOVE; add sleep:4 shot:$T/saved.png
shell $T/disk.img "$P"
check "an offer comes as a notification; opening the app shows it; Save takes it"     '^connekt: Test PC offers "from-pc.txt"' '^notify: LiteConnekt: File from Test PC$'     '^user: connekt: offer from-pc.txt from Test PC' '^connekt: the user took "from-pc.txt"$'     '^user: connekt: file from-pc.txt: Saved in Documents/Received.$'
rm -f "$work/got"
on_disk $T/disk.img /Documents/Received/from-pc.txt "$work/got"
out=$(cmp "$work/from-pc.txt" "$work/got" 2>&1 && echo same)
check "it's in Documents/Received, byte for byte" '^same$'

# Decline says no, and nothing is saved.
cp "$work/from-pc.txt" "$work/unwanted.txt"
offer_in 7 "$work/unwanted.txt"
mark=$(wc -l < "$work/pc.log")
path; add sleep:11; open_app "LiteConnekt"; tap 360 $BOTTOM; add sleep:3
shell $T/disk.img "$P"
out+=$'
'$(tail -n +$((mark + 1)) "$work/pc.log" | sed 's/^/pc: /')
out+=$'
'$(on_disk $T/disk.img /Documents/Received/unwanted.txt "$work/no" && echo it-was-saved)
check "Decline says no, and nothing is saved" '^connekt: Test PC offers "unwanted.txt"'     '!the user took' '^pc: file failed in=0 name=unwanted.txt .*why=1' '!it-was-saved'

# Files: Documents, a long press on notes.txt (the second row: Received is first), the sheet's Send to PC.
rm -f "$work/pc-inbox/notes.txt"
path; add sleep:3; open_app "Files"; tap 300 261; go 300 337; add press:1 sleep:1.4 release sleep:1 shot:$T/files-sheet.png
tap 100 1035; add sleep:4 shot:$T/files-sent.png
shell $T/disk.img "$P"
out+=$'
'$(cmp assets/disk/Documents/notes.txt "$work/pc-inbox/notes.txt" 2>&1 && echo same)
check "Files' sheet sends the file to the computer, byte for byte"     '^user: files: sheet notes.txt$' '^user: files: send notes.txt \(0\)$' '^connekt: sending "notes.txt"'     '^user: files: sent notes.txt$' '^same$'
# A folder can't be sent: its Send to PC does nothing.
path; add sleep:3; open_app "Files"; tap 300 261; go 300 249; add press:1 sleep:1.4 release sleep:1
tap 100 1035; add sleep:1.5
shell $T/disk.img "$P"
check "a folder has no Send to PC" '^user: files: sheet Received$' '!^user: files: send '

# Gallery: a screenshot (Power + Volume Down), its first picture, Send to PC under the picture.
rm -f "$work/pc-inbox/"Screenshot*
path; add sleep:1 keydown:phone_power keydown:vol_down keyup:vol_down keyup:phone_power sleep:1.5
open_app "Gallery"; tap 118 266; add sleep:2; tap 360 1140; add sleep:4 shot:$T/gallery-sent.png
shell $T/disk.img "$P"
out+=$'
'$(ls "$work/pc-inbox" | sed 's/^/inbox: /')
check "Gallery sends the open picture to the computer" '^user: gallery: send Screenshot_[0-9_]+\.png \(0\)$'     '^user: gallery: sent Screenshot_[0-9_]+\.png$' '^inbox: Screenshot_[0-9_]+\.png$' '!refused'

# A tap on the computer's card chooses it; Turn Files Off is then the first button (a copy of the disk,
# so the rest isn't affected). Files then can't send to it: Send to PC does nothing.
cp $T/disk.img $T/off.img
rm -f "$work/pc-inbox/notes.txt"
path; add sleep:3; open_app "LiteConnekt"; tap 360 234; add shot:$T/card-chosen.png; tap 360 996; add sleep:2 shot:$T/files-off.png
open_app "Files"; tap 300 261; go 300 337; add press:1 sleep:1.4 release sleep:1; tap 100 1035; add sleep:2
shell $T/off.img "$P"
out+=$'
'$(ls "$work/pc-inbox" | sed 's/^/inbox: /')
check "a card can be chosen; Files can be turned off for it, and then nothing goes"     '^user: connekt: cards: Test PC$' '^user: connekt: files off for Test PC$' '^user: files: sheet notes.txt$' '!^user: files: send ' '!^inbox: notes'

# Forget: choose the card, Forget, then Forget again on the question.
path; add sleep:3; open_app "LiteConnekt"; tap 360 234; tap 360 1100; add sleep:1 shot:$T/forget.png; tap 360 1100; add sleep:2
shell $T/disk.img "$P"
check "a device can be forgotten" '^user: connekt: forget Test PC\?$' '^connekt: forgot Test PC$'     '^user: connekt: screen home, 0 paired'
shell $T/disk.img "sleep:6"
check "and stays forgotten after a restart" '^connekt: ready, on, 0 paired$' '!^connekt: Test PC connected'

echo "$total checks, $failures failed"
[ $failures = 0 ]
