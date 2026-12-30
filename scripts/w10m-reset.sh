#!/usr/bin/env bash
# Reset W10M drive on S8 back to pristine unpacked state (/var/lib/ztos-w10m/drive.pristine)
# or post-OOBE snapshot (/var/lib/ztos-w10m/drive.after-oobe with --after-oobe).
set -euo pipefail

BASE="${ZTOW10M_DIR:-/var/lib/ztos-w10m}"
SRC="$BASE/drive.pristine"

if [ "${1:-}" = "--after-oobe" ]; then
    SRC="$BASE/drive.after-oobe"
elif [ -n "${1:-}" ]; then
    echo "Usage: $0 [--after-oobe]" >&2
    exit 2
fi

if [ ! -d "$SRC" ]; then
    echo "ERROR: $SRC not found" >&2
    exit 1
fi

sudo systemctl stop ztos-w10m.service || true
sudo rm -rf "$BASE/drive" "$BASE/pocketnt.log" "$BASE/host-stats.txt" "$BASE/screenshot.ppm" "$BASE/panelshot.ppm"
sudo cp -a --reflink=auto "$SRC" "$BASE/drive"
sudo chown -R w10m:w10m "$BASE/drive"
echo "[w10m-reset] restored $BASE/drive from $SRC"
