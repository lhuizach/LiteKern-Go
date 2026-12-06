#!/usr/bin/env bash
# Screenshots of every app and shell screen as they are today (PC, headless, 720x1280).
# In WSL after `make -s -f platform/Makefile` and `make -s`:  bash docs/mockups/ui-overhaul/shots.sh [OUTDIR]
cd "$(dirname "$0")/../../.."
out=${1:-docs/mockups/ui-overhaul/today-raw}
mkdir -p "$out" build-linux/check
cp build/litekernx.img build-linux/check/disk.img
for t in "$(python3 - <<'PY'
import glob,json
for f in sorted(glob.glob('apps/*/kerns.json')):
    print(json.load(open(f,encoding='utf-8'))['name'])
PY
)"; do :; done
python3 - > build-linux/check/names.txt <<'PY'
import glob,json
for f in sorted(glob.glob('apps/*/kerns.json')):
    print(json.load(open(f,encoding='utf-8'))['name'])
PY
while IFS= read -r title; do
    read -r x y pg < <(python3 tests/linux/appslot.py "$title")
    swipes=""
    for _ in $(seq "${pg:-0}"); do
        swipes+="move:240,0 sleep:0.2 press:1 sleep:0.1 move:-150,0 sleep:0.05 move:-150,0 sleep:0.05 move:-150,0 sleep:0.1 release sleep:1.0 move:210,0 "
    done
    slug=$(echo "$title" | tr 'A-Z ' 'a-z-')
    steps="${swipes}move:$((x - 360)),$((y - 640)) sleep:0.2 press:1 release sleep:3 shot:$out/$slug.png"
    timeout 60 build-linux/lkx-shell --backend headless --disk build-linux/check/disk.img --size 720x1280 --keys "$steps" --for 12 >/dev/null 2>&1
    echo "$title -> $slug $([ -f $out/$slug.png ] && echo ok || echo MISSING)"
done < build-linux/check/names.txt
