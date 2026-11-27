#!/usr/bin/env bash
# The phone's drive as a folder for a PC (platform/drive.c, phone/tools/lkx-drivefs.c),
# end to end on this PC. In WSL, after `make -s -f platform/Makefile`:
#
#   bash tests/drive/test.sh
#
# It mounts FUSE in a user namespace (unshare), so it needs no root. The lock test
# uses the main tests' users disk, and makes it if it isn't there.
cd "$(dirname "$0")/../.."
export ROOT=$PWD
mkdir -p build-linux/drive-test
gcc -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -I. -D_FILE_OFFSET_BITS=64 \
    -o build-linux/drive-test/lkx-drivefs phone/tools/lkx-drivefs.c || exit 1
exec > >(tee build-linux/drive-test/result.txt)
W=/tmp/lkx-drive-test
rm -rf $W && mkdir -p $W/mnt
cp build/litekernx.img $W/disk.img
FAT=$W/disk.img@@$((16384 * 512))
mmd -i $FAT ::/LiteKern
echo "secret-wifi-password" > $W/secret.txt
mcopy -i $FAT $W/secret.txt ::/LiteKern/wifi.txt
cat > $W/inside.sh <<'IN'
W=/tmp/lkx-drive-test; cd "$ROOT"
fails=0
ok() { if eval "$2" >/dev/null 2>&1; then echo "PASS  $1"; else echo "FAIL  $1"; fails=$((fails+1)); fi; }
no() { if eval "$2" >/dev/null 2>&1; then echo "FAIL  $1"; fails=$((fails+1)); else echo "PASS  $1"; fi; }
LKX_DRIVE_SOCKET=$W/sock build-linux/lkx-shell --backend headless --disk $W/disk.img --size 720x1280 \
    --keys "sleep:120 quit" > $W/shell.log 2>&1 < /dev/null &
SH=$!
for i in $(seq 1 50); do [ -S $W/sock ] && break; sleep 0.1; done
sleep 1
build-linux/drive-test/lkx-drivefs $W/sock $W/mnt > $W/fs.log 2>&1 &
FS=$!
for i in $(seq 1 50); do grep -q " $W/mnt " /proc/mounts && break; sleep 0.1; done
M=$W/mnt
ok "mounted, and the drive's folders are listed" "ls $M | grep -qx Documents && ls $M | grep -qx Pictures"
no "the system folder isn't listed" "ls -a $M | grep -qix LiteKern"
no "...nor reachable by name" "cat $M/LiteKern/wifi.txt"
no "...nor in other letters" "cat $M/litekern/WIFI.TXT"
no "...and can't be written into" "echo x > $M/LiteKern/x.txt"
no "...or removed" "rm -rf $M/LiteKern && false"
no "...or taken by renaming a folder over it" "mkdir $M/zz && mv -T $M/zz $M/LiteKern"
rmdir $M/zz 2>/dev/null
ok "a file on the drive reads right" "grep -q . $M/README.TXT"
ok "free space is reported" "[ \$(df -k --output=avail $M | tail -1) -gt 1000 ]"
ok "a small file is written and reads back" "echo bonjour > $M/Documents/a.txt && [ \"\$(cat $M/Documents/a.txt)\" = bonjour ]"
ok "appending" "echo encore >> $M/Documents/a.txt && [ \$(wc -l < $M/Documents/a.txt) = 2 ]"
ok "overwriting with something shorter" "echo hi > $M/Documents/a.txt && [ \"\$(cat $M/Documents/a.txt)\" = hi ]"
ok "truncate" "truncate -s 1 $M/Documents/a.txt && [ \$(stat -c %s $M/Documents/a.txt) = 1 ]"
head -c 20000000 /dev/urandom > $W/big.bin
t0=$(date +%s%N)
ok "20 MB copied in 8 KB pieces (as umtprd writes)" "dd if=$W/big.bin of=$M/Pictures/big.bin bs=8192 status=none"
echo "      (took $(( ($(date +%s%N) - t0) / 1000000 )) ms)"
t0=$(date +%s%N)
ok "...and comes back the same" "cmp $W/big.bin $M/Pictures/big.bin"
echo "      (took $(( ($(date +%s%N) - t0) / 1000000 )) ms)"
ok "a part from the middle reads right" "cmp <(dd if=$W/big.bin bs=4096 skip=1000 count=10 status=none) <(dd if=$M/Pictures/big.bin bs=4096 skip=1000 count=10 status=none)"
ok "new folder, with a file in it" "mkdir $M/Documents/School && cp $W/secret.txt $M/Documents/School/n.txt"
no "a folder with something in it isn't removed by rmdir" "rmdir $M/Documents/School"
ok "rename in a folder" "mv $M/Documents/School/n.txt $M/Documents/School/notes.txt && [ -f $M/Documents/School/notes.txt ] && [ ! -e $M/Documents/School/n.txt ]"
ok "renaming over another file" "echo new > $M/Documents/School/t.txt && mv $M/Documents/School/t.txt $M/Documents/School/notes.txt && [ \"\$(cat $M/Documents/School/notes.txt)\" = new ]"
ok "moving to another folder (a copy underneath)" "mv $M/Documents/School/notes.txt $M/Documents/moved.txt && [ -f $M/Documents/moved.txt ]"
ok "delete a file and the empty folder" "rm $M/Documents/moved.txt && rmdir $M/Documents/School && [ ! -e $M/Documents/School ]"
ok "a long name with spaces" "echo x > '$M/Documents/My holiday in France 2026.txt' && ls $M/Documents | grep -qx 'My holiday in France 2026.txt'"
no "a name the drive can't hold is refused" "echo x > '$M/Documents/été.txt'"
head -c 70000000 /dev/zero > $W/toobig.bin
no "a file over 64 MB is refused" "cp $W/toobig.bin $M/toobig.bin"
no "...and nothing half-made is left" "[ -e $M/toobig.bin ]"
head -c 40000000 /dev/urandom > $W/forty.bin
cp $W/forty.bin $M/forty.bin 2>/dev/null
ok "a full drive: the copy that doesn't fit isn't left behind" "cp $W/forty.bin $M/forty2.bin; [ ! -e $M/forty2.bin ]"
ok "...and what was there is whole" "cmp $W/big.bin $M/Pictures/big.bin && cmp $W/forty.bin $M/forty.bin"
rm -f $M/forty.bin
echo kept > $M/Documents/kept.txt
umount $M
wait $FS
kill $SH; wait $SH 2>/dev/null
echo "$fails" > $W/fails
IN
unshare -Urm bash $W/inside.sh
echo "== the disk afterwards"
dd if=$W/disk.img of=$W/fat.img bs=512 skip=16384 status=none
fsck.fat -n $W/fat.img && echo "PASS  fsck.fat finds nothing wrong" || echo "FAIL  fsck.fat"
mcopy -n -i $FAT ::/Pictures/big.bin $W/big.back && cmp $W/big.bin $W/big.back && echo "PASS  mtools reads the same 20 MB from the disk" || echo "FAIL  mtools big"
[ "$(mtype -i $FAT ::/Documents/kept.txt)" = kept ] && echo "PASS  mtools sees the last file" || echo "FAIL  kept"
[ "$(mtype -i $FAT ::/LiteKern/wifi.txt)" = secret-wifi-password ] && echo "PASS  the system folder is untouched" || echo "FAIL  system folder"
echo "failures inside: $(cat $W/fails)"
echo "== shell log (drive)"; grep -E "drive:|crash|Sanitizer|Segm" $W/shell.log | sort | uniq -c | head
echo "== drivefs log"; cat $W/fs.log

echo "== with a PIN"
if [ ! -f build-linux/test/users.img ]; then
    mkdir -p build-linux/test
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
    f"user admin 3584e4 {salt.hex()} {h(salt, b'1234')} User\n"
    f"user standard e45c84 {bytes(16).hex()} - Ann\n")
EOF
    mmd -i build-linux/test/users.img@@8388608 ::/LiteKern 2>/dev/null
    mcopy -o -i build-linux/test/users.img@@8388608 build-linux/test/users.txt ::/LiteKern/users.txt || exit 1
fi
W=/tmp/lkx-drive-lock
rm -rf $W && mkdir -p $W/mnt
cp build-linux/test/users.img $W/disk.img
cat > $W/inside.sh <<'IN'
W=/tmp/lkx-drive-lock; cd "$ROOT"; M=$W/mnt
LKX_DRIVE_SOCKET=$W/sock build-linux/lkx-shell --backend headless --disk $W/disk.img --size 720x1280 --keyboard qwerty \
    --keys "sleep:6 ret sleep:0.5 1 2 3 4 ret sleep:12 quit" > $W/shell.log 2>&1 < /dev/null &
SH=$!
for i in $(seq 1 50); do [ -S $W/sock ] && break; sleep 0.1; done
sleep 1
build-linux/drive-test/lkx-drivefs $W/sock $M > $W/fs.log 2>&1 & FS=$!
sleep 1
no() { if eval "$2" >/dev/null 2>&1; then echo "FAIL  $1"; else echo "PASS  $1"; fi; }
ok() { if eval "$2" >/dev/null 2>&1; then echo "PASS  $1"; else echo "FAIL  $1"; fi; }
echo "(locked)"
no "locked: the folders can't be listed" "ls $M | grep -q ."
no "locked: a file can't be read" "cat $M/README.TXT"
no "locked: nothing can be written" "echo x > $M/x.txt"
sleep 8
echo "(after the PIN)"
ok "unlocked: the folders are there" "ls $M | grep -qx Documents"
ok "unlocked: writing works" "echo x > $M/Documents/x.txt"
no "unlocked, admin: still no system folder" "ls $M/LiteKern"
umount $M; wait $FS; wait $SH
IN
unshare -Urm bash $W/inside.sh
grep -E "^lock: |logged in" $W/shell.log
sleep 0.5
if grep -q '^FAIL' build-linux/drive-test/result.txt; then echo "drive: SOME TESTS FAILED"; exit 1; fi
echo "drive: all tests passed"
