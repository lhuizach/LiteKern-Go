#!/usr/bin/env bash
# LiteKern Go: the parents' page (server/family/app) on this PC, talking to the real family server.
# Makes config.js from server/family/family.conf (neither is in git) and serves the page at
# http://127.0.0.1:8088/ until Ctrl+C. Run in WSL: bash tools/family-page.sh [PORT]
set -euo pipefail
cd "$(dirname "$0")/.."
conf=server/family/family.conf
[ -f "$conf" ] || { echo "no $conf (copy family.conf.example and fill it in)" >&2; exit 1; }
url=$(sed -n 's/^url=//p' "$conf" | tr -d '\r')
key=$(sed -n 's/^key=//p' "$conf" | tr -d '\r')
[ -n "$url" ] && [ -n "$key" ] || { echo "$conf lacks url= or key=" >&2; exit 1; }
printf 'window.FAMILY_CONFIG = { url: "%s", key: "%s" };\n' "$url" "$key" > server/family/app/config.js
mkdir -p server/family/app/appicons
cp assets/icons/*.png server/family/app/appicons/               # the phone's own app icons (not in git there)
echo "Go Family: http://127.0.0.1:${1:-8088}/"
exec python3 -m http.server --bind 127.0.0.1 --directory server/family/app "${1:-8088}"
