#!/usr/bin/env bash
# Reset W10M drive on S8 back to pristine unpacked state (/var/lib/ztos-w10m/drive.pristine).
set -euo pipefail

BASE="${ZTOW10M_DIR:-/var/lib/ztos-w10m}"
if [ ! -d "$BASE/drive.pristine" ]; then
    echo "ERROR: $BASE/drive.pristine not found" >&2
    exit 1
fi

sudo systemctl stop ztos-w10m.service || true
sudo rm -rf "$BASE/drive" "$BASE/pocketnt.log" "$BASE/host-stats.txt" "$BASE/screenshot.ppm" "$BASE/panelshot.ppm"
sudo cp -a --reflink=auto "$BASE/drive.pristine" "$BASE/drive"
sudo chown -R w10m:w10m "$BASE/drive"
echo "[w10m-reset] restored $BASE/drive from $BASE/drive.pristine"
