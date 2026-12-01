#!/usr/bin/env bash
# LiteConnekt's shared code: the same files in LiteKern X and LiteKern Go, so
# that the two always speak alike (docs/LITECONNEKT-PLAN.md). LiteKern X's copy
# is the original; this brings Go's up to date, or checks that it is.
#
#   bash tools/sync-connekt.sh           copy them from LiteKern X
#   bash tools/sync-connekt.sh --check   say which differ (exit 1 if any)
#
# LiteKern X is looked for beside this folder (LiteKern-X), or in LKX_X.
# Never edit these files here: change LiteKern X's, and copy.
set -euo pipefail
cd "$(dirname "$0")/.."
x=${LKX_X:-}
if [ -z "$x" ]; then
    for d in ../LiteKern-X /mnt/c/Users/User/LiteKern-X; do
        [ -f "$d/connekt/proto.h" ] && x=$d && break
    done
fi
[ -f "$x/connekt/proto.h" ] || { echo "LiteKern X isn't beside this folder: set LKX_X" >&2; exit 2; }

files="connekt/tls.c connekt/tls.h connekt/pair.c connekt/pair.h connekt/proto.h connekt/local.h
       connekt/connektd.c platform/connekthost.c platform/connekthost.h
       tests/connekt/test-connekt.sh tests/connekt/test-tls.sh tests/connekt/tls_test.c
       tests/connekt/fakephone.c tests/connekt/fakedaemon.c tests/connekt/attacker.c"
differ=0
for f in $files; do
    if [ ! -f "$f" ] || ! cmp -s "$x/$f" "$f"; then
        differ=1
        if [ "${1:-}" = --check ]; then
            echo "differs: $f"
        else
            mkdir -p "$(dirname "$f")"
            cp "$x/$f" "$f"
            echo "copied: $f"
        fi
    fi
done
if [ "${1:-}" = --check ]; then
    [ $differ = 0 ] && echo "LiteConnekt's shared files match LiteKern X's"
    exit $differ
fi
[ $differ = 1 ] || echo "already up to date"
