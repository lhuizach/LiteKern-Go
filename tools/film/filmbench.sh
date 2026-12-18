#!/usr/bin/env bash
# Builds tools/film/filmbench (how fast a machine shows the welcome film) for the phone, or the PC with "pc".
#   bash tools/film/filmbench.sh [pc]       -> build-linux/filmbench or build-linux/filmbench-phone
# Then on the phone (nothing installed: it runs from /tmp):
#   cat build-linux/filmbench-phone | ssh root@PHONE 'cat > /tmp/fb && chmod +x /tmp/fb && /tmp/fb /extras/lkx-film.avi'
set -euo pipefail
cd "$(dirname "$0")/../.."
src=(tools/film/filmbench.c apps/files/image.c kernel/inflate.c kernel/gfx.c)
if [ "${1:-}" = pc ]; then
    gcc -O2 -I. -Iplatform/include -o build-linux/filmbench "${src[@]}" -lm
else
    CC=${LKX_CC:-$HOME/lkx-buildroot/output-go-phone/host/bin/aarch64-linux-gcc}
    "$CC" -O2 -static -I. -Iplatform/include -o build-linux/filmbench-phone "${src[@]}" -lm
fi
