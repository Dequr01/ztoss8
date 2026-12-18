#!/usr/bin/env bash
# Phase 6.2 dev loop: incremental sync + build + restart/render + screenshot + frame stats.
# Usage: scripts/dev.sh <app_dir_or_name>   (e.g. templates/ztapp or ztpower)
set -euo pipefail

APP_ARG="${1:?usage: scripts/dev.sh <templates/ztapp|ztpower|ztfiles|ztsettings>}"
HOST="${S8_HOST:-zerone@192.168.100.47}"
T0=$(date +%s%3N)

if [ "$APP_ARG" = "templates/ztapp" ] || [ "$APP_ARG" = "ztapp" ]; then
  APP="ztapp"
  rsync -az templates/ztapp/ "$HOST:/tmp/s8-work/templates/ztapp/"
  ssh "$HOST" "set -euo pipefail
    cd /tmp/s8-work/templates/ztapp
    make CORE_ROOT=/tmp/s8-split2 -j\$(nproc) ztapp
    rm -rf /tmp/ztapp-dev && mkdir -p /tmp/ztapp-dev
    ZTAPP_PERF=1 ./ztapp --render /tmp/ztapp-dev
    ls -lh /tmp/ztapp-dev/*.png
    if [ -f /tmp/ztapp-frames.csv ]; then
      echo '--- frame stats ---'
      cat /tmp/ztapp-frames.csv
    fi"
else
  APP="$APP_ARG"
  rsync -az --exclude 'obj' --exclude 'ztmetro' --exclude '*.o' ztmetro-src/ "$HOST:/tmp/s8-split2/"
  ssh "$HOST" "set -euo pipefail
    cd /tmp/s8-split2
    target=\$(find . -maxdepth 2 -name '$APP.c' | head -n1 | sed 's|^\./||;s|\.c$||')
    [ -n \"\$target\" ] || { echo 'unknown app: $APP' >&2; exit 1; }
    make -j\$(nproc) \"\$target\"
    rm -rf /tmp/ztdev-out && mkdir -p /tmp/ztdev-out
    \"./\$target\" --render 0 /tmp/ztdev-out/page0.png
    ls -lh /tmp/ztdev-out/page0.png"
fi

T1=$(date +%s%3N)
ELAPSED_MS=$((T1 - T0))
printf "dev.sh(%s): %.2fs (%d ms)\n" "$APP" "$(awk "BEGIN{print $ELAPSED_MS/1000}")" "$ELAPSED_MS"
