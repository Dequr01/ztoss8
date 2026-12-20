#!/usr/bin/env bash
# Phase 1: 11 lockscreen single-strip state-machine edge scenarios.
# Uses an isolated mock passcoded socket via ZRN_PASSCODE_SOCKET (never touches real PIN).
set -euo pipefail

BIN="${BIN:-/tmp/ztos-fix2/ztmetro-src/ztmetro}"
WORK="${WORK:-$(cd "$(dirname "$0")/../.." && pwd)}"
OUT_DIR="${OUT_DIR:-/tmp/fix2-lock-edge-out}"
ONLY="${ONLY:-}"
RENDERER="${RENDERER:-gles2}"

RT=/tmp/fix2-lock-rt
BH=/tmp/fix2-lock-home
RP="$WORK/tools/touch_replay.py"
MOCK="$WORK/tests/edge/mock_passcoded.py"
MOCK_SOCK="$RT/mock-passcoded.sock"

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR" "$RT" "$BH/.config/ztmetro"
chmod 700 "$RT"

write_cfg() {
  cat > "$BH/.config/ztmetro/config" << CFG
lock = on
nav_bar = on
frost = 1
rotation = on
CFG
}

start_env() {
  local tag="$1"
  write_cfg
  rm -rf "$RT/ztmetro.ctl" "$RT/wayland-0" "$RT/wayland-0.lock" "$RT/ztmetro-perf" "$MOCK_SOCK"
  python3 "$MOCK" "$MOCK_SOCK" > "$OUT_DIR/${tag}.mock.log" 2>&1 &
  MOCK_PID=$!
  for _ in $(seq 1 30); do
    [ -S "$MOCK_SOCK" ] && break
    sleep 0.05
  done
  HOME="$BH" XDG_RUNTIME_DIR="$RT" WLR_BACKENDS=headless WLR_RENDERER="$RENDERER" \
    ZTMETRO_SCALE=2 ZTMETRO_PERF=1 ZRN_PASSCODE_SOCKET="$MOCK_SOCK" \
    "$BIN" > "$OUT_DIR/${tag}.log" 2>&1 &
  COMP_PID=$!
  for _ in $(seq 1 50); do
    if [ -p "$RT/ztmetro.ctl" ] && kill -0 "$COMP_PID" 2>/dev/null; then
      break
    fi
    sleep 0.1
  done
  if ! kill -0 "$COMP_PID" 2>/dev/null || [ ! -p "$RT/ztmetro.ctl" ]; then
    echo "ERROR: compositor failed to start for $tag" >&2
    return 1
  fi
  CTL="$RT/ztmetro.ctl"
  # Let boot drop animation finish cleanly (~3.6s total)
  sleep 4.2
  # Query actual view dimensions
  printf "state\n" > "$CTL"
  sleep 0.15
  local dims
  dims=$(grep -oE 'view=[0-9]+x[0-9]+' "$OUT_DIR/${tag}.log" | tail -n 1 || echo "view=360x740")
  W=$(echo "$dims" | cut -d= -f2 | cut -dx -f1)
  H=$(echo "$dims" | cut -d= -f2 | cut -dx -f2)
  if [ -z "$W" ] || [ "$W" -le 0 ]; then W=360; H=740; fi
  # Ensure locked idle with fresh passcode status
  printf "screen on\n" > "$CTL"
  sleep 0.25
}

stop_env() {
  kill "$COMP_PID" 2>/dev/null || true
  wait "$COMP_PID" 2>/dev/null || true
  kill "$MOCK_PID" 2>/dev/null || true
  wait "$MOCK_PID" 2>/dev/null || true
}

write_trace() {
  local path="$1"
  shift
  printf "# t_ms,ev,slot,x,y\n" > "$path"
  for line in "$@"; do
    printf "%s\n" "$line" >> "$path"
  done
}

# Compute exact center of a keypad digit (0..9, 10=0) in normalized coords
key_tap() {
  local digit="$1"
  python3 - "$W" "$H" "$digit" << 'PY'
import sys
W, H, d = float(sys.argv[1]), float(sys.argv[2]), int(sys.argv[3])
NAV_H = 48.0
gap = 3.0
kh = 60.0
kw = (W - 2 * gap) / 3.0
em_y = H - NAV_H - 44.0 - 10.0
keys_y = em_y - 4 * kh - 3 * gap - 12.0
idx = 10 if d == 0 else (d - 1)
row, col = idx // 3, idx % 3
cx = col * (kw + gap) + kw / 2.0
cy = keys_y + row * (kh + gap) + kh / 2.0
print(f"{cx:.1f} {cy:.1f}")
PY
}

tap_pin() {
  local pin="$1"
  for ((i=0; i<${#pin}; i++)); do
    local d="${pin:$i:1}"
    local xy
    xy=$(key_tap "$d")
    printf "tap %s\n" "$xy" > "$CTL"
    sleep 0.08
  done
}

replay_trace() {
  local tf="$1"
  python3 "$RP" "$tf" --mode ctl --ctl "$CTL" --width "$W" --height "$H"
}

open_keypad() {
  local tf="$OUT_DIR/open_keypad.trace"
  write_trace "$tf" \
    "0,down,0,0.50,0.85" "40,move,0,0.50,0.70" "80,move,0,0.50,0.50" \
    "120,move,0,0.50,0.30" "160,up,0,0.50,0.20"
  replay_trace "$tf"
  sleep 0.45
}

run_case() {
  local name="$1"
  local body_fn="$2"
  local expect_expr="$3"
  if [ -n "$ONLY" ] && [ "$ONLY" != "$name" ]; then
    return 0
  fi
  start_env "$name"
  local pid="$COMP_PID"
  local fd_before
  fd_before=$(ls -1 "/proc/$pid/fd" 2>/dev/null | wc -l)
  printf "perf reset\nperf on\n" > "$CTL"
  sleep 0.08

  "$body_fn"

  sleep 0.45
  printf "perf dump\nperf off\n" > "$CTL"
  sleep 0.15
  printf "state\n" > "$CTL"
  sleep 0.2

  local alive=1
  kill -0 "$pid" 2>/dev/null || alive=0
  local fd_after=0
  if [ "$alive" = "1" ]; then
    fd_after=$(ls -1 "/proc/$pid/fd" 2>/dev/null | wc -l)
  fi
  local fd_delta=$((fd_after - fd_before))
  mkdir -p "$OUT_DIR/$name"
  cp -f "$RT/ztmetro-perf"/*.csv "$OUT_DIR/$name/" 2>/dev/null || true

  local result
  result=$(python3 - "$OUT_DIR/$name/frames.csv" "$OUT_DIR/${name}.log" "$alive" "$fd_delta" "$expect_expr" << 'PY'
import csv, os, re, sys
fp, lp, alive, fdd, expr = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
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

lock_lines = []
if os.path.exists(lp):
    for line in open(lp, errors="replace"):
        if "state: lock_state=" in line:
            lock_lines.append(line.strip())
last = lock_lines[-1] if lock_lines else ""
kv = dict(re.findall(r'(\w+)=([^\s]+)', last))
reasons = []
if not alive:
    reasons.append("CRASH")
if not last:
    reasons.append("NO_STATE")
else:
    for part in expr.split(","):
        k, v = part.split("=", 1)
        if kv.get(k) != v:
            reasons.append(f"{k}={kv.get(k)}!={v}")
if over4x > 0:
    reasons.append(f"OVER4X({over4x},max={max_ms:.2f}ms)")
if fdd > 2:
    reasons.append(f"FD_LEAK(+{fdd})")
status = "PASS" if not reasons else "FAIL"
detail = ";".join(reasons) if reasons else f"ok({last.split('state: ')[-1]})"
print(f"{status}|{frames}|{max_ms:.2f}|{fdd}|{detail}")
PY
)
  stop_env
  local status frames max_ms fdd detail
  IFS='|' read -r status frames max_ms fdd detail <<< "$result"
  printf "%-26s %-5s frames=%-4s max=%-7sms fd_delta=%-3s %s\n" "$name" "$status" "$frames" "$max_ms" "$fdd" "$detail"
  echo "$name|$status|$frames|$max_ms|$fdd|$detail" >> "$OUT_DIR/summary.txt"
}

sc_lock_slow_past() {
  local tf="$OUT_DIR/t_slow_past.trace"
  write_trace "$tf" \
    "0,down,0,0.50,0.85" "100,move,0,0.50,0.75" "200,move,0,0.50,0.65" \
    "300,move,0,0.50,0.55" "400,move,0,0.50,0.45" "500,up,0,0.50,0.40"
  replay_trace "$tf"
}

sc_lock_slow_below() {
  local tf="$OUT_DIR/t_slow_below.trace"
  write_trace "$tf" \
    "0,down,0,0.50,0.85" "100,move,0,0.50,0.80" "200,move,0,0.50,0.75" \
    "300,up,0,0.50,0.73"
  replay_trace "$tf"
}

sc_lock_fast_flick() {
  local tf="$OUT_DIR/t_flick.trace"
  write_trace "$tf" \
    "0,down,0,0.50,0.85" "16,move,0,0.50,0.80" "32,move,0,0.50,0.74" \
    "48,up,0,0.50,0.68"
  replay_trace "$tf"
}

sc_lock_drag_reverse() {
  local tf="$OUT_DIR/t_reverse.trace"
  write_trace "$tf" \
    "0,down,0,0.50,0.85" "80,move,0,0.50,0.55" "160,move,0,0.50,0.45" \
    "240,move,0,0.50,0.70" "320,move,0,0.50,0.82" "400,up,0,0.50,0.84"
  replay_trace "$tf"
}

sc_lock_keypad_cancel() {
  open_keypad
  printf "back\n" > "$CTL"
}

sc_lock_wrong_pin() {
  open_keypad
  tap_pin "9999"
  sleep 0.35
}

sc_lock_correct_pin() {
  open_keypad
  tap_pin "1234"
  sleep 0.35
}

sc_lock_screen_off_drag() {
  printf "down 0 180 620\n" > "$CTL"
  sleep 0.04
  printf "move 0 180 420\n" > "$CTL"
  sleep 0.04
  printf "screen off\n" > "$CTL"
  sleep 0.1
  printf "move 0 180 200\n" > "$CTL"
  printf "up 0\n" > "$CTL"
  sleep 0.1
  printf "screen on\n" > "$CTL"
}

sc_lock_screen_off_keypad() {
  open_keypad
  # Partial PIN entered -> screen off/on must keep KEYPAD
  local xy
  xy=$(key_tap 1)
  printf "tap %s\n" "$xy" > "$CTL"
  sleep 0.1
  printf "screen off\n" > "$CTL"
  sleep 0.15
  printf "screen on\n" > "$CTL"
}

sc_lock_spam_during_snap() {
  local tf="$OUT_DIR/t_snap.trace"
  write_trace "$tf" "0,down,0,0.50,0.85" "30,move,0,0.50,0.50" "60,up,0,0.50,0.45"
  replay_trace "$tf"
  for y in 400 350 450 500 300; do
    printf "down 0 180 %d\n" "$y" > "$CTL"
    sleep 0.02
    printf "up 0\n" > "$CTL"
    sleep 0.02
  done
  sleep 0.4
}

sc_lock_rotate_keypad() {
  open_keypad
  printf "orient 90\n" > "$CTL"
  sleep 0.25
  printf "orient 0\n" > "$CTL"
  sleep 0.2
  printf "orient auto\n" > "$CTL"
}

rm -f "$OUT_DIR/summary.txt"
run_case "lock_slow_past"        sc_lock_slow_past        "lock_state=KEYPAD,pc_pad=1,locked=1"
run_case "lock_slow_below"       sc_lock_slow_below       "lock_state=LOCKED_IDLE,pc_pad=0,locked=1"
run_case "lock_fast_flick"       sc_lock_fast_flick       "lock_state=KEYPAD,pc_pad=1,locked=1"
run_case "lock_drag_reverse"     sc_lock_drag_reverse     "lock_state=LOCKED_IDLE,pc_pad=0,locked=1"
run_case "lock_keypad_cancel"    sc_lock_keypad_cancel    "lock_state=LOCKED_IDLE,pc_pad=0,locked=1"
run_case "lock_wrong_pin"        sc_lock_wrong_pin        "lock_state=KEYPAD,pc_pad=1,locked=1,pc_failures=1"
run_case "lock_correct_pin"      sc_lock_correct_pin      "lock_state=UNLOCKING,pc_pad=0,locked=0"
run_case "lock_screen_off_drag"  sc_lock_screen_off_drag  "lock_state=LOCKED_IDLE,pc_pad=0,locked=1"
run_case "lock_screen_off_keypad" sc_lock_screen_off_keypad "lock_state=KEYPAD,pc_pad=1,locked=1,pc_typed_len=1"
run_case "lock_spam_during_snap" sc_lock_spam_during_snap "locked=1"
run_case "lock_rotate_keypad"    sc_lock_rotate_keypad    "lock_state=KEYPAD,pc_pad=1,locked=1"

echo "--- SUMMARY ---"
python3 - "$OUT_DIR/summary.txt" << 'PY'
import sys
rows = [l.strip().split("|") for l in open(sys.argv[1]) if l.strip()]
passed = sum(1 for r in rows if r[1] == "PASS")
failed = sum(1 for r in rows if r[1] == "FAIL")
print(f"TOTAL={len(rows)} PASS={passed} FAIL={failed}")
PY
