#!/usr/bin/env bash
# LiteKern Go: the PDF trial (docs/LITESUITE-PLAN.md, phase 5). Times MuPDF and Poppler drawing pages of one PDF
# at the screen's width inside the phone's Alpine sandbox, with each run's peak memory. Run in WSL with the phone
# running and /extras mounted:
#   bash phone/sandbox/pdf-trial.sh FILE.pdf             only runs what is already installed
#   bash phone/sandbox/pdf-trial.sh --install FILE.pdf   first adds mupdf-tools and poppler-utils to the sandbox
# --install changes the extras area and downloads from Alpine's mirror (about 32 MB for MuPDF's library, plus the
# smaller packages), so it needs the owner's yes. The PDF is copied to the phone and removed afterwards.
# Over Wi-Fi: LKX_PHONE=root@<address>.
set -euo pipefail

install=0
if [ "${1:-}" = "--install" ]; then install=1; shift; fi
[ $# -eq 1 ] && [ -f "$1" ] || { echo "use: $0 [--install] FILE.pdf" >&2; exit 2; }

KEY=${LKX_PHONE_KEY:-$HOME/.ssh/litekern-phone}
SSH=(ssh -i "$KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10 "${LKX_PHONE:-root@172.16.42.1}")

cleanup() { "${SSH[@]}" 'rm -f /extras/alpine/root/pdf-trial.pdf /extras/alpine/root/pdf-trial.sh' < /dev/null || true; }
trap cleanup EXIT
"${SSH[@]}" 'cat > /extras/alpine/root/pdf-trial.pdf' < "$1"

if [ "$install" = 1 ]; then
    "${SSH[@]}" '/extras/enter.sh apk add mupdf-tools poppler-utils' < /dev/null
fi

"${SSH[@]}" 'cat > /extras/alpine/root/pdf-trial.sh' <<'EOF'
f=/root/pdf-trial.pdf
out=/tmp/pdf-trial
mkdir -p $out
grep -E 'MemTotal|MemAvailable|SwapFree' /proc/meminfo

pages=
command -v pdfinfo > /dev/null && pages=$(pdfinfo $f | awk '/^Pages:/ { print $2 }')
echo "pages in the file: ${pages:-unknown}"
list="1 2"
[ -n "$pages" ] && list="1 2 $(( (pages + 1) / 2 )) $pages"
list=$(for p in $list; do [ -z "$pages" ] || [ $p -le $pages ] && echo $p; done | sort -n -u)

run() {     # NAME PAGE CMD...: one page's time and peak memory
    name=$1; page=$2; shift 2
    if busybox time -v -o $out/time "$@" > $out/log 2>&1; then
        secs=$(sed -n 's/.*Elapsed (wall clock).*): //p' $out/time)
        kb=$(sed -n 's/.*Maximum resident set size (kbytes): //p' $out/time)
        echo "$name page $page: time $secs, peak $kb kB"
    else
        echo "$name page $page: FAILED"; tail -n 3 $out/log
    fi
}

for p in $list; do
    if command -v mutool > /dev/null; then
        run mupdf $p mutool draw -q -w 720 -o $out/m.ppm $f $p
    fi
    if command -v pdftoppm > /dev/null; then
        run poppler $p pdftoppm -f $p -l $p -scale-to-x 720 -scale-to-y -1 -singlefile $f $out/p
    fi
done
command -v mutool > /dev/null || echo "mutool isn't installed"
command -v pdftoppm > /dev/null || echo "pdftoppm isn't installed"
rm -rf $out
EOF
"${SSH[@]}" '/extras/enter.sh sh /root/pdf-trial.sh' < /dev/null
