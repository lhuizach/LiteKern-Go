#!/usr/bin/env bash
# LiteKern Go: puts the product film on the phone as /extras/lkx-film.avi, where the first-run setup plays it
# after "Get started" (kernel/setup.c, platform/film.c). Run in WSL. Only that one file in the extras area is
# written; the system and the data disk aren't touched. The one before (if any) is kept as lkx-film.avi.prev.
#   LKX_PHONE=root@<phone's address> bash tools/film/push-film.sh build/film/lkx-film.avi
# To see it on the phone: touch /extras/lkx-setup and restart the shell (Settings > About Phone > Run Setup
# Again also works); the shell's log then says "film: showed N of M pictures in T ms".
set -euo pipefail
file=${1:?usage: push-film.sh FILE.avi}
KEY=${LKX_PHONE_KEY:-$HOME/.ssh/litekern-phone}
PHONE=${LKX_PHONE:-root@172.16.42.1}
OPTS=(-i "$KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10)
size=$(stat -c %s "$file")
[ "$size" -le $((48 << 20)) ] || { echo "$file is over the player's 48 MB" >&2; exit 1; }
ssh "${OPTS[@]}" "$PHONE" 'test -d /extras && { [ ! -f /extras/lkx-film.avi ] || cp /extras/lkx-film.avi /extras/lkx-film.avi.prev; }'
# over plain ssh: the phone has no sftp-server, which newer scp needs
ssh "${OPTS[@]}" "$PHONE" 'cat > /extras/lkx-film.avi.new' < "$file"
got=$(ssh "${OPTS[@]}" "$PHONE" 'wc -c < /extras/lkx-film.avi.new')
[ "$got" -eq "$size" ] || { echo "only $got of $size bytes arrived; the old film is untouched" >&2; exit 1; }
ssh "${OPTS[@]}" "$PHONE" 'mv /extras/lkx-film.avi.new /extras/lkx-film.avi && sync && ls -l /extras/lkx-film.avi'
echo "the film is on the phone ($size bytes)"
