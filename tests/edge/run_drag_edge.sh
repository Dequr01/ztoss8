#!/usr/bin/env bash
# Phase 4: Drag-based control edge suite on S8 (isolated headless Mali-GLES2).
# Checks valid idle end state, no stuck animation, max frame <= 4x budget, fd_delta <= 2.
set -euo pipefail

BIN="${BIN:-/tmp/ztos-fix2/ztmetro-src/ztmetro}"
SETTINGS_BIN="${SETTINGS_BIN:-/tmp/ztos-fix2/ztmetro-src/settings/ztsettings}"
WORK="${WORK:-$(cd "$(dirname "$0")/../.." && pwd)}"
OUT_DIR="${OUT_DIR:-/tmp/fix2-drag-edge-out}"
ONLY="${ONLY:-}"

RT=/tmp/fix2-drag-rt
BH=/tmp/fix2-drag-home
RP="$WORK/tools/touch_replay.py"

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR" "$RT" "$BH/.config/ztmetro"
chmod 700 "$RT"

write_cfg() {
  cat > "$BH/.config/ztmetro/config" << CFG
lock = off
nav_bar = on
frost = 1
brightness = 50
media_volume = 50
CFG
  if [ -f /tmp/s8-render-home/.config/ztmetro/tiles ]; then
    cp /tmp/s8-render-home/.config/ztmetro/tiles "$BH/.config/ztmetro/tiles"
  elif [ -f /tmp/ztos-rel-render-home/.config/ztmetro/tiles ]; then
    cp /tmp/ztos-rel-render-home/.config/ztmetro/tiles "$BH/.config/ztmetro/tiles"
  fi
}

start_comp() {
  local tag="$1"
  write_cfg
  rm -rf "$RT/ztmetro.ctl" "$RT/wayland-0" "$RT/wayland-0.lock" "$RT/ztmetro-perf"
  HOME="$BH" XDG_RUNTIME_DIR="$RT" WLR_BACKENDS=headless WLR_RENDERER=gles2 \
    ZTMETRO_SCALE=2 ZTMETRO_PERF=1 "$BIN" > "$OUT_DIR/${tag}.log" 2>&1 &
  COMP_PID=$!
  for _ in $(seq 1 50); do
    if [ -p "$RT/ztmetro.ctl" ] && kill -0 "$COMP_PID" 2>/dev/null; then break; fi
    sleep 0.1
  done
  CTL="$RT/ztmetro.ctl"
  export WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR="$RT"
  sleep 4.8
  printf "home\nstate\n" > "$CTL"
  sleep 0.2
  local dims
  dims=$(grep -oE 'view=[0-9]+x[0-9]+' "$OUT_DIR/${tag}.log" | tail -n 1 || echo "view=270x555")
  W=$(echo "$dims" | cut -d= -f2 | cut -dx -f1)
  H=$(echo "$dims" | cut -d= -f2 | cut -dx -f2)
  if [ -z "$W" ] || [ "$W" -le 0 ]; then W=270; H=555; fi
}

stop_comp() {
  pkill -x ztsettings 2>/dev/null || true
  kill "$COMP_PID" 2>/dev/null || true
  wait "$COMP_PID" 2>/dev/null || true
}

run_case() {
  local name="$1"
  local body_fn="$2"
  if [ -n "$ONLY" ] && [ "$ONLY" != "$name" ]; then return 0; fi
  start_comp "$name"
  local pid="$COMP_PID"
  local fd_before
  fd_before=$(ls -1 "/proc/$pid/fd" 2>/dev/null | wc -l)
  printf "perf reset\nperf on\n" > "$CTL"
  sleep 0.08

  "$body_fn"

  sleep 0.4
  printf "perf dump\nperf off\n" > "$CTL"
  sleep 0.15
  pkill -x ztsettings 2>/dev/null || true
  printf "home\n" > "$CTL"
  sleep 0.7
  printf "state\n" > "$CTL"
  sleep 0.2

  local alive=1
  kill -0 "$pid" 2>/dev/null || alive=0
  local fd_after=0
  if [ "$alive" = "1" ]; then fd_after=$(ls -1 "/proc/$pid/fd" 2>/dev/null | wc -l); fi
  local fd_delta=$((fd_after - fd_before))
  mkdir -p "$OUT_DIR/$name"
  cp -f "$RT/ztmetro-perf"/*.csv "$OUT_DIR/$name/" 2>/dev/null || true

  local result
  result=$(python3 - "$OUT_DIR/$name/frames.csv" "$OUT_DIR/${name}.log" "$alive" "$fd_delta" << 'PY'
import csv, os, sys
fp, lp, alive, fdd = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
max_ms = 0.0
over4x = 0
frames = 0
if os.path.exists(fp):
    with open(fp) as f:
        for row in csv.DictReader(f):
            frames += 1
            d = float(row["dur_ms"])
            b = float(row["budget_ms"]) if float(row.get("budget_ms", 16.67)) > 0 else 16.67
            if d > max_ms: max_ms = d
            if d > 4.0 * b: over4x += 1
state_lines = [l.strip() for l in open(lp, errors="replace") if "state: " in l] if os.path.exists(lp) else []
s1 = next((l for l in reversed(state_lines) if "front=" in l), "")
s2 = next((l for l in reversed(state_lines) if "phase=" in l), "")
reasons = []
if not alive: reasons.append("CRASH")
if "front=start" not in s1: reasons.append("front!=start")
if "editing=0" not in s1: reasons.append("editing!=0")
if "menu=0" not in s1: reasons.append("menu!=0")
if "phase=0" not in s2: reasons.append("phase!=0")
if over4x > 0: reasons.append(f"OVER4X({over4x},max={max_ms:.2f}ms)")
if fdd > 2: reasons.append(f"FD_LEAK(+{fdd})")
status = "PASS" if not reasons else "FAIL"
print(f"{status}|{frames}|{max_ms:.2f}|{fdd}|{';'.join(reasons) if reasons else 'ok'}")
PY
)
  stop_comp
  local status frames max_ms fdd detail
  IFS='|' read -r status frames max_ms fdd detail <<< "$result"
  printf "%-26s %-5s frames=%-4s max=%-7sms fd_delta=%-3s %s\n" "$name" "$status" "$frames" "$max_ms" "$fdd" "$detail"
  echo "$name|$status|$frames|$max_ms|$fdd|$detail" >> "$OUT_DIR/summary.txt"
}

sc_drag_start_scroll() {
  python3 "$RP" "$WORK/tests/traces/start_scroll.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_drag_applist_scroll() {
  printf "applist\n" > "$CTL"
  sleep 0.35
  python3 "$RP" "$WORK/tests/traces/applist_scroll.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_drag_swivel_board() {
  printf "applist\n" > "$CTL"
  sleep 0.35
  printf "boardtest open\n" > "$CTL"
  sleep 0.25
  printf "down 0 135 280\n" > "$CTL"
  sleep 0.04
  printf "move 0 135 380\n" > "$CTL"
  sleep 0.04
  printf "up 0\n" > "$CTL"
  sleep 0.2
  printf "boardtest close\n" > "$CTL"
}

sc_drag_settings_slider() {
  HOME="$BH" XDG_RUNTIME_DIR="$RT" WAYLAND_DISPLAY=wayland-0 "$SETTINGS_BIN" audio > "$OUT_DIR/settings.log" 2>&1 &
  sleep 1.0
  local tmp_t="$OUT_DIR/s_drag.trace"
  sed "s/,0\.5000/,0.3423/g" "$WORK/tests/traces/sliders/slow_drag.trace" > "$tmp_t"
  python3 "$RP" "$tmp_t" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
  sleep 0.2
}

sc_drag_switch_cancel() {
  HOME="$BH" XDG_RUNTIME_DIR="$RT" WAYLAND_DISPLAY=wayland-0 "$SETTINGS_BIN" display > "$OUT_DIR/switch.log" 2>&1 &
  sleep 1.0
  # Press near middle and drag away to cancel
  printf "down 0 180 280\n" > "$CTL"
  sleep 0.04
  printf "move 0 60 360\n" > "$CTL"
  sleep 0.04
  printf "up 0\n" > "$CTL"
  sleep 0.2
}

sc_drag_tile_rearrange() {
  # Long-press a tile, drag slightly, then release/cancel with home
  printf "down 0 70 150\n" > "$CTL"
  sleep 0.65
  printf "move 0 140 220\n" > "$CTL"
  sleep 0.08
  printf "up 0\n" > "$CTL"
  sleep 0.2
  printf "home\n" > "$CTL"
}

sc_drag_switcher_card() {
  HOME="$BH" XDG_RUNTIME_DIR="$RT" WAYLAND_DISPLAY=wayland-0 "$SETTINGS_BIN" display > "$OUT_DIR/sw.log" 2>&1 &
  sleep 1.0
  # Swipe up from nav bar / simulate switcher drag
  printf "down 0 135 535\n" > "$CTL"
  sleep 0.04
  printf "move 0 135 320\n" > "$CTL"
  sleep 0.04
  printf "move 0 135 200\n" > "$CTL"
  sleep 0.04
  printf "up 0\n" > "$CTL"
  sleep 0.25
  printf "home\n" > "$CTL"
}

rm -f "$OUT_DIR/summary.txt"
run_case "drag_start_scroll"    sc_drag_start_scroll
run_case "drag_applist_scroll"  sc_drag_applist_scroll
run_case "drag_swivel_board"    sc_drag_swivel_board
run_case "drag_settings_slider" sc_drag_settings_slider
run_case "drag_switch_cancel"   sc_drag_switch_cancel
run_case "drag_tile_rearrange"  sc_drag_tile_rearrange
run_case "drag_switcher_card"   sc_drag_switcher_card

echo "--- SUMMARY ---"
python3 - "$OUT_DIR/summary.txt" << 'PY'
import sys
rows = [l.strip().split("|") for l in open(sys.argv[1]) if l.strip()]
passed = sum(1 for r in rows if r[1] == "PASS")
failed = sum(1 for r in rows if r[1] == "FAIL")
print(f"TOTAL={len(rows)} PASS={passed} FAIL={failed}")
PY
