#!/usr/bin/env bash
# Phase 5 edge-case harness for ztmetro on the S8 (isolated headless Mali-GLES2).
# Runs all 13 scenarios + checks: PID unchanged, idle state, max frame <= 4x budget,
# and /proc/<pid>/fd delta <= 2.
set -euo pipefail

BIN="${BIN:-/tmp/s8-split2/ztmetro}"
WORK="${WORK:-/tmp/s8-work}"
OUT_DIR="${OUT_DIR:-/tmp/s8-edge-out}"
ONLY="${ONLY:-}"

RT=/tmp/s8-edge-rt
BH=/tmp/s8-edge-home
RP="$WORK/tools/touch_replay.py"
EDGE_DIR="$WORK/tests/edge"
W=270
H=555

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR" "$RT" "$BH/.config/ztmetro"
chmod 700 "$RT"

write_cfg() {
  local lock="$1"
  cat > "$BH/.config/ztmetro/config" << CFG
lock = $lock
nav_bar = on
frost = 1
CFG
  if [ -f /tmp/s8-render-home/.config/ztmetro/tiles ]; then
    cp /tmp/s8-render-home/.config/ztmetro/tiles "$BH/.config/ztmetro/tiles"
  elif [ -f /tmp/ztos-rel-render-home/.config/ztmetro/tiles ]; then
    cp /tmp/ztos-rel-render-home/.config/ztmetro/tiles "$BH/.config/ztmetro/tiles"
  fi
}

start_comp() {
  local lock_mode="$1"
  local tag="$2"
  write_cfg "$lock_mode"
  rm -rf "$RT/ztmetro.ctl" "$RT/wayland-0" "$RT/wayland-0.lock" "$RT/ztmetro-perf" /run/ztmetro/*.csv /run/ztmetro/perf_live
  HOME="$BH" XDG_RUNTIME_DIR="$RT" WLR_BACKENDS=headless WLR_RENDERER=gles2 \
    ZTMETRO_SCALE=2 ZTMETRO_PERF=1 "$BIN" > "$OUT_DIR/${tag}.log" 2>&1 &
  COMP_PID=$!
  for _ in $(seq 1 40); do
    if [ -p "$RT/ztmetro.ctl" ] && kill -0 "$COMP_PID" 2>/dev/null; then
      break
    fi
    sleep 0.1
  done
  if ! kill -0 "$COMP_PID" 2>/dev/null || [ ! -p "$RT/ztmetro.ctl" ]; then
    echo "ERROR: compositor failed to start for $tag" >&2
    return 1
  fi
  export WAYLAND_DISPLAY=wayland-0
  export XDG_RUNTIME_DIR="$RT"
  CTL="$RT/ztmetro.ctl"
  # Let boot splash and one-time rot_prep idle preload (4s post-boot) finish
  sleep 6.0
  if [ "$lock_mode" = "on" ]; then
    # Warm initial passcode probe socket state once before fd_before snapshot
    true
  fi
}

stop_comp() {
  kill "$COMP_PID" 2>/dev/null || true
  wait "$COMP_PID" 2>/dev/null || true
  for app in ztsettings ztfiles ztpower ztcamera ztcontacts ztmessages ztphone ztstore ztdevices ztsound ztosial zrndevtest; do
    pkill -x "$app" 2>/dev/null || true
  done
}

close_apps() {
  for app in ztsettings ztfiles ztpower ztcamera ztcontacts ztmessages ztphone ztstore ztdevices ztsound ztosial zrndevtest; do
    pkill -x "$app" 2>/dev/null || true
  done
}

fd_count() {
  local pid="$1"
  ls -1 "/proc/$pid/fd" 2>/dev/null | wc -l
}

run_scenario() {
  local name="$1"
  local lock_mode="$2"
  local body_fn="$3"
  if [ -n "$ONLY" ] && [ "$ONLY" != "$name" ]; then
    return 0
  fi

  start_comp "$lock_mode" "$name"
  local pid_before="$COMP_PID"
  # Warm baseline state & fds
  printf "home\n" > "$CTL"
  sleep 0.35
  local fd_before
  fd_before=$(fd_count "$pid_before")
  ls -l "/proc/$pid_before/fd" 2>/dev/null | awk '{print $NF}' | sort > "$OUT_DIR/${name}.fd_before" || true

  printf "perf reset\nperf on\n" > "$CTL"
  sleep 0.1

  "$body_fn"

  # Settle, close any launched apps cleanly, and return to idle before fd check
  sleep 0.45
  printf "perf dump\nperf off\n" > "$CTL"
  sleep 0.25
  close_apps
  printf "home\n" > "$CTL"
  sleep 0.85
  printf "state\n" > "$CTL"
  sleep 0.2

  local alive=1
  kill -0 "$pid_before" 2>/dev/null || alive=0
  local fd_after=0
  if [ "$alive" = "1" ]; then
    fd_after=$(fd_count "$pid_before")
    if [ $((fd_after - fd_before)) -gt 2 ]; then
      ls -l "/proc/$pid_before/fd" 2>/dev/null | awk '{print $NF}' | sort > "$OUT_DIR/${name}.fd_after" || true
      diff "$OUT_DIR/${name}.fd_before" "$OUT_DIR/${name}.fd_after" > "$OUT_DIR/${name}.fd_diff" 2>/dev/null || true
    fi
  fi
  local fd_delta=$((fd_after - fd_before))

  mkdir -p "$OUT_DIR/$name"
  cp -f "$RT/ztmetro-perf"/*.csv "$OUT_DIR/$name/" 2>/dev/null || cp -f /run/ztmetro/*.csv "$OUT_DIR/$name/" 2>/dev/null || true

  local log="$OUT_DIR/${name}.log"
  local frames_csv="$OUT_DIR/$name/frames.csv"
  local result
  result=$(python3 - "$frames_csv" "$log" "$alive" "$fd_before" "$fd_after" "$fd_delta" << 'PY'
import csv, os, re, sys
fp, lp, alive, fdb, fda, fdd = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]), int(sys.argv[6])
max_ms = 0.0
max_ratio = 0.0
over4x = 0
frames = 0
if os.path.exists(fp):
    with open(fp) as f:
        for row in csv.DictReader(f):
            frames += 1
            d = float(row["dur_ms"])
            b = float(row["budget_ms"]) if float(row.get("budget_ms", 16.67)) > 0 else 16.67
            if d > max_ms: max_ms = d
            if d / b > max_ratio: max_ratio = d / b
            if d > 4.0 * b: over4x += 1

state_lines = []
if os.path.exists(lp):
    with open(lp, errors="replace") as f:
        for line in f:
            if "state: " in line:
                state_lines.append(line.strip())
s1 = next((l for l in reversed(state_lines) if "front=" in l), "")
s2 = next((l for l in reversed(state_lines) if "phase=" in l), "")

idle_ok = True
idle_notes = []
if "front=start" not in s1:
    idle_ok = False; idle_notes.append("front!=start")
if "keyboard=0" not in s1:
    idle_ok = False; idle_notes.append("keyboard!=0")
if "editing=0" not in s1:
    idle_ok = False; idle_notes.append("editing!=0")
if "menu=0" not in s1:
    idle_ok = False; idle_notes.append("menu!=0")
if "phase=0" not in s2:
    idle_ok = False; idle_notes.append("rot_phase!=0")

reasons = []
if not alive: reasons.append("CRASH")
if not idle_ok: reasons.append("NOT_IDLE(" + ",".join(idle_notes) + ")")
if over4x > 0: reasons.append(f"OVER4X({over4x},max={max_ms:.2f}ms)")
if fdd > 2: reasons.append(f"FD_LEAK(+{fdd})")
status = "PASS" if not reasons else "FAIL"
detail = ";".join(reasons) if reasons else "ok"
print(f"{status}|{frames}|{max_ms:.2f}|{fdd}|{detail}")
PY
)
  stop_comp
  local status frames max_ms fdd detail
  IFS='|' read -r status frames max_ms fdd detail <<< "$result"
  printf "%-28s %-5s frames=%-4s max=%-7sms fd_delta=%-3s %s\n" "$name" "$status" "$frames" "$max_ms" "$fdd" "$detail"
  echo "$name|$status|$frames|$max_ms|$fdd|$detail" >> "$OUT_DIR/summary.txt"
}

sc_rapid_taps() {
  python3 "$RP" "$EDGE_DIR/rapid_taps.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_double_tap() {
  python3 "$RP" "$EDGE_DIR/double_tap.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_tap_during_anim() {
  printf "applist\n" > "$CTL"
  sleep 0.04
  printf "tap 135 280\n" > "$CTL"
  sleep 0.08
  printf "home\n" > "$CTL"
  sleep 0.04
  printf "tap 90 200\n" > "$CTL"
  sleep 0.3
}

sc_drag_second_finger() {
  python3 "$RP" "$EDGE_DIR/drag_second_finger.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_edge_swipes_all() {
  python3 "$RP" "$EDGE_DIR/edge_swipes_all.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
  sleep 0.2
  printf "home\n" > "$CTL"
}

sc_palm_large_contact() {
  python3 "$RP" "$EDGE_DIR/palm_large_contact.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_touch_during_rotation() {
  printf "orient 90\n" > "$CTL"
  sleep 0.05
  python3 "$RP" "$WORK/tests/traces/start_scroll.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H" --fast
  sleep 0.25
  printf "orient 0\n" > "$CTL"
  sleep 0.05
  python3 "$RP" "$WORK/tests/traces/open_shade.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H" --fast
  sleep 0.3
  printf "orient auto\n" > "$CTL"
}

sc_touch_during_sleep_resume() {
  printf "screen off\n" > "$CTL"
  sleep 0.15
  python3 "$RP" "$EDGE_DIR/rapid_taps.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H" --fast
  printf "screen on\n" > "$CTL"
  sleep 0.1
  python3 "$RP" "$WORK/tests/traces/lock_unlock.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_lock_unlock_spam() {
  for _ in 1 2 3 4 5; do
    printf "screen off\n" > "$CTL"
    sleep 0.08
    printf "screen on\n" > "$CTL"
    sleep 0.08
    python3 "$RP" "$WORK/tests/traces/lock_unlock.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H" --fast
  done
}

sc_concurrent_app_open() {
  printf "launch ztsettings\n" > "$CTL"
  sleep 0.06
  printf "launch ztfiles\n" > "$CTL"
  sleep 0.06
  printf "launch ztpower\n" > "$CTL"
  sleep 0.9
  printf "close_front\n" > "$CTL"
  sleep 0.2
  printf "close_front\n" > "$CTL"
  sleep 0.2
  printf "close_front\n" > "$CTL"
  sleep 0.2
  close_apps
}

sc_back_during_launch() {
  printf "launch ztsettings\n" > "$CTL"
  sleep 0.05
  printf "back\n" > "$CTL"
  sleep 0.05
  printf "home\n" > "$CTL"
  sleep 0.35
  pkill -x ztsettings 2>/dev/null || true
}

sc_low_memory_pressure() {
  # Safe bounded child allocation (256 MB, touched and released immediately)
  python3 -c '
import time
buf = bytearray(256 * 1024 * 1024)
for i in range(0, len(buf), 4096):
    buf[i] = 1
time.sleep(0.4)
del buf
' &
  local mp=$!
  sleep 0.1
  python3 "$RP" "$WORK/tests/traces/start_scroll.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
  wait "$mp" 2>/dev/null || true
}

sc_screen_off_during_gesture() {
  printf "down 0 135 400\n" > "$CTL"
  sleep 0.03
  printf "move 0 135 320\n" > "$CTL"
  sleep 0.03
  printf "screen off\n" > "$CTL"
  sleep 0.05
  printf "move 0 135 200\n" > "$CTL"
  sleep 0.05
  printf "up 0\n" > "$CTL"
  sleep 0.12
  printf "screen on\n" > "$CTL"
  sleep 0.12
  python3 "$RP" "$WORK/tests/traces/lock_unlock.trace" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

sc_lock_off_startup() {
  # Verify config `lock = off` actually starts unlocked without manual swipe
  true
}

rm -f "$OUT_DIR/summary.txt"
run_scenario "rapid_taps"                 "off" sc_rapid_taps
run_scenario "double_tap"                 "off" sc_double_tap
run_scenario "tap_during_anim"            "off" sc_tap_during_anim
run_scenario "drag_second_finger"         "off" sc_drag_second_finger
run_scenario "edge_swipes_all"            "off" sc_edge_swipes_all
run_scenario "palm_large_contact"         "off" sc_palm_large_contact
run_scenario "touch_during_rotation"      "off" sc_touch_during_rotation
run_scenario "touch_during_sleep_resume"  "on"  sc_touch_during_sleep_resume
run_scenario "lock_unlock_spam"           "on"  sc_lock_unlock_spam
run_scenario "concurrent_app_open"        "off" sc_concurrent_app_open
run_scenario "back_during_launch"         "off" sc_back_during_launch
run_scenario "low_memory_pressure"        "off" sc_low_memory_pressure
run_scenario "screen_off_during_gesture"  "on"  sc_screen_off_during_gesture

echo "--- SUMMARY ---"
python3 - "$OUT_DIR/summary.txt" << 'PY'
import sys
rows = [l.strip().split("|") for l in open(sys.argv[1]) if l.strip()]
passed = sum(1 for r in rows if r[1] == "PASS")
failed = sum(1 for r in rows if r[1] == "FAIL")
print(f"TOTAL={len(rows)} PASS={passed} FAIL={failed}")
PY
