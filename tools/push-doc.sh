#!/usr/bin/env bash
# LiteKern Go: sends documents to the phone for LiteSuite, over ssh. Run in WSL, with the phone
# running. Wi-Fi works: set LKX_PHONE=root@<its address>.
#
#   bash tools/push-doc.sh essay.txt "notes de cours.md" ...
#
# They wait in /extras/inbox; the next time LiteSuite opens (or goes to its first page) it moves
# them into the Documents folder and lists them under Recent. Nothing on the phone is written over:
# a second "essay.txt" becomes "essay (new).txt". Text files and Excel spreadsheets (.xlsx) go up to
# 10 MB each, Word documents (.docx) and PDFs up to 30 MB.
set -euo pipefail
[ $# -ge 1 ] || { echo "usage: bash tools/push-doc.sh FILE..." >&2; exit 2; }
KEY=${LKX_PHONE_KEY:-$HOME/.ssh/litekern-phone}
PHONE=${LKX_PHONE:-root@172.16.42.1}
SSH=(ssh -i "$KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10 "$PHONE")
"${SSH[@]}" 'mkdir -p /extras/inbox' || { echo "the phone doesn't answer over ssh" >&2; exit 1; }
sent=0
for f in "$@"; do
    [ -f "$f" ] || { echo "skip (not a file): $f" >&2; continue; }
    case "${f,,}" in *.docx|*.pdf) limit=30 ;; *) limit=10 ;; esac
    [ "$(stat -c %s "$f")" -le $((limit * 1024 * 1024)) ] || { echo "skip (over $limit MB): $f" >&2; continue; }
    base=$(basename "$f")
    printf 'copy: %s\n' "$base"
    # under a hidden name until it's all there: LiteSuite leaves those alone
    "${SSH[@]}" "cat > /extras/inbox/.part && mv /extras/inbox/.part $(printf '%q' "/extras/inbox/$base")" < "$f"
    sent=$((sent + 1))
done
echo "done: $sent sent. Open LiteSuite on the phone (or go back to its first page) to see them."
