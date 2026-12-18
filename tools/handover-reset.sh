#!/usr/bin/env bash
# LiteKern Go: resets the phone for someone new (platform/handover.c does the work at the next start), then
# restarts it into the first-run setup. Run in WSL with the phone on Wi-Fi or USB:
#   LKX_PHONE=root@<address> bash tools/handover-reset.sh --yes
# Deleted: settings, the account and PIN, saved Wi-Fi, family controls (rules, linked parents, screen time),
# photos, documents, game scores, R3lay's login, the browser's logins and cookies, the songs, the weather city.
# Kept: the system, the browser engine and the 3D helper, the welcome film, LiteConnekt's pairing with the
# owner's PC, and ssh with the owner's key. There's no undo. Needs a system with platform/handover.c in it.
set -euo pipefail
[ "${1:-}" = --yes ] || { sed -n 2,9p "$0" | sed 's/^# \{0,1\}//'; echo; echo "Add --yes to do it." >&2; exit 2; }
KEY=${LKX_PHONE_KEY:-$HOME/.ssh/litekern-phone}
PHONE=${LKX_PHONE:-root@172.16.42.1}
SSH=(ssh -i "$KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10 "$PHONE")
"${SSH[@]}" 'grep -q " /extras " /proc/mounts' || { echo "the phone has no extras area mounted: not resetting" >&2; exit 1; }
"${SSH[@]}" 'grep -q "handover: resetting" /usr/bin/lkx-shell' || { echo "this phone's system has no handover reset yet (write the system first)" >&2; exit 1; }
"${SSH[@]}" 'touch /extras/lkx-reset && sync && (sleep 1; reboot) > /dev/null 2>&1 &'
echo "the phone is restarting; it resets itself as it starts and shows the first-run setup"
echo "afterwards its log says what went: ssh in and grep handover: /tmp/lkx.log"
