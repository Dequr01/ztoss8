#!/usr/bin/env bash
# Runs the 8 ztOS UI benchmark scenarios on an isolated headless Mali-GLES2
# ztmetro instance on the S8 without disturbing the live user session or PIN.
set -euo pipefail

BIN="${BIN:-/tmp/s8-split2/ztmetro}"
WORK="${WORK:-/tmp/s8-work}"
FLAG="${1:-}"
FLAG_VAL="${2:-off}"
MODE="${3:-full}"          # full | gesture | lock
RUNS="${RUNS:-1}"
OUT_DIR="${OUT_DIR:-/tmp/s8-bench-out}"

RT=/tmp/s8-bench-rt
BH=/tmp/s8-bench-home
TR="$WORK/tests/traces"
RP="$WORK/tools/touch_replay.py"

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
  if [ -n "$FLAG" ] && [ "$FLAG" != "none" ]; then
    echo "$FLAG = $FLAG_VAL" >> "$BH/.config/ztmetro/config"
  fi
  if [ -f /tmp/s8-render-home/.config/ztmetro/tiles ]; then
    cp /tmp/s8-render-home/.config/ztmetro/tiles "$BH/.config/ztmetro/tiles"
  elif [ -f /tmp/ztos-rel-render-home/.config/ztmetro/tiles ]; then
    cp /tmp/ztos-rel-render-home/.config/ztmetro/tiles "$BH/.config/ztmetro/tiles"
  fi
}

run_once() {
  local run_id="$1"
  local lock_mode="off"
  [ "$MODE" = "lock" ] && lock_mode="on"
  write_cfg "$lock_mode"
  rm -rf "$RT/ztmetro.ctl" "$RT/wayland-0" "$RT/wayland-0.lock" "$RT/ztmetro-perf" /run/ztmetro/*.csv /run/ztmetro/perf_live

  HOME="$BH" XDG_RUNTIME_DIR="$RT" WLR_BACKENDS=headless WLR_RENDERER=gles2 \
    ZTMETRO_SCALE=2 ZTMETRO_PERF=1 "$BIN" > "$OUT_DIR/run-${run_id}.log" 2>&1 &
  local pid=$!

  local ok=0
  for _ in $(seq 1 40); do
    if [ -p "$RT/ztmetro.ctl" ] && kill -0 "$pid" 2>/dev/null; then
      ok=1
      break
    fi
    sleep 0.1
  done
  if [ "$ok" != "1" ]; then
    echo "ERROR: headless ztmetro failed to start on run $run_id" >&2
    kill "$pid" 2>/dev/null || true
    return 1
  fi

  local ctl="$RT/ztmetro.ctl"
  export WAYLAND_DISPLAY=wayland-0
  export XDG_RUNTIME_DIR="$RT"

  sleep 0.6
  printf "perf reset\nperf on\n" > "$ctl"
  if [ -n "$FLAG" ] && [ "$FLAG" != "none" ]; then
    printf "flag %s %s\n" "$FLAG" "$FLAG_VAL" > "$ctl" 2>/dev/null || true
  fi
  sleep 0.15

  if [ "$MODE" = "lock" ]; then
    python3 "$RP" "$TR/lock_unlock.trace" --mode ctl --ctl "$ctl" --width 270 --height 555
    sleep 0.5
  else
    # 1. Start scroll
    printf "home\n" > "$ctl"; sleep 0.25
    python3 "$RP" "$TR/start_scroll.trace" --mode ctl --ctl "$ctl" --width 270 --height 555
    sleep 0.35

    # 2. App List scroll
    printf "applist\n" > "$ctl"; sleep 0.4
    python3 "$RP" "$TR/applist_scroll.trace" --mode ctl --ctl "$ctl" --width 270 --height 555
    sleep 0.35

    # 3. Open & close Action Center
    printf "home\n" > "$ctl"; sleep 0.25
    python3 "$RP" "$TR/open_shade.trace" --mode ctl --ctl "$ctl" --width 270 --height 555
    sleep 0.35

    # 4. OSK open & hide
    printf "osk show\n" > "$ctl"; sleep 0.35
    printf "osk hide\n" > "$ctl"; sleep 0.25

    if [ "$MODE" = "full" ]; then
      # 5. Cold launches (ztsettings, ztfiles, ztpower) + switch
      for a in ztsettings ztfiles ztpower; do pkill -x "$a" 2>/dev/null || true; done
      sleep 0.25
      for app in ztsettings ztfiles ztpower; do
        printf "home\n" > "$ctl"; sleep 0.2
        printf "launch %s\n" "$app" > "$ctl"
        sleep 1.1
        printf "close_front\n" > "$ctl"
        sleep 0.35
      done
      # 6. Switch app (warm relaunch + horizontal switch)
      printf "launch ztsettings\n" > "$ctl"; sleep 0.7
      printf "home\n" > "$ctl"; sleep 0.25
      printf "launch ztfiles\n" > "$ctl"; sleep 0.7
      python3 "$RP" "$TR/switch_app.trace" --mode ctl --ctl "$ctl" --width 270 --height 555
      sleep 0.35
      printf "home\n" > "$ctl"; sleep 0.25
    fi

    # 7. Rotation 0 -> 90 -> 0 -> auto
    printf "orient 90\n" > "$ctl"; sleep 0.55
    printf "orient 0\n" > "$ctl"; sleep 0.55
    printf "orient auto\n" > "$ctl"; sleep 0.2
  fi

  printf "perf dump\nperf off\n" > "$ctl"
  sleep 0.25
  mkdir -p "$OUT_DIR/run-${run_id}"
  cp -f "$RT/ztmetro-perf"/*.csv "$OUT_DIR/run-${run_id}/" 2>/dev/null || cp -f /run/ztmetro/*.csv "$OUT_DIR/run-${run_id}/" 2>/dev/null || true

  kill "$pid" 2>/dev/null || true
  wait "$pid" 2>/dev/null || true
  for a in ztsettings ztfiles ztpower; do pkill -x "$a" 2>/dev/null || true; done
}

for r in $(seq 1 "$RUNS"); do
  run_once "$r"
done

python3 - "$OUT_DIR" "$RUNS" << 'PY'
import csv, os, statistics, sys
out_dir, runs = sys.argv[1], int(sys.argv[2])
def pct(vals, p):
    if not vals: return None
    s = sorted(vals)
    return s[min(len(s)-1, max(0, int(round((len(s)-1)*p))))]
def med(xs):
    xs = [x for x in xs if x is not None]
    return statistics.median(xs) if xs else None
def fmt(v): return "unknown" if v is None else f"{v:.2f}"

p50s, p95s, p99s, maxs, drops, in_p50s, in_p95s, td_p95s, tm_p95s, totals = [], [], [], [], [], [], [], [], [], []
launches = {}
for r in range(1, runs + 1):
    fp = os.path.join(out_dir, f"run-{r}", "frames.csv")
    ip = os.path.join(out_dir, f"run-{r}", "input.csv")
    lp = os.path.join(out_dir, f"run-{r}", "launch.csv")
    durs, ov = [], 0
    if os.path.exists(fp):
        with open(fp) as f:
            for row in csv.DictReader(f):
                durs.append(float(row["dur_ms"]))
                ov += int(row["over_budget"])
    totals.append(len(durs)); drops.append(ov)
    p50s.append(pct(durs, 0.50)); p95s.append(pct(durs, 0.95)); p99s.append(pct(durs, 0.99))
    maxs.append(max(durs) if durs else None)
    ia, td, tm = [], [], []
    if os.path.exists(ip):
        with open(ip) as f:
            for row in csv.DictReader(f):
                l = float(row["latency_ms"]); ia.append(l)
                (td if row["kind"] == "down" else tm).append(l)
    in_p50s.append(pct(ia, 0.50)); in_p95s.append(pct(ia, 0.95))
    td_p95s.append(pct(td, 0.95)); tm_p95s.append(pct(tm, 0.95))
    if os.path.exists(lp):
        with open(lp) as f:
            for row in csv.DictReader(f):
                ff, rd = float(row["first_frame_ms"]), float(row["ready_ms"])
                launches.setdefault(row["app"], []).append((ff, rd))

print(f"SUMMARY runs={runs} frames_med={fmt(med(totals))} dropped_med={fmt(med(drops))} "
      f"p50={fmt(med(p50s))} p95={fmt(med(p95s))} p99={fmt(med(p99s))} max={fmt(med(maxs))} "
      f"in_p50={fmt(med(in_p50s))} in_p95={fmt(med(in_p95s))} td_p95={fmt(med(td_p95s))} tm_p95={fmt(med(tm_p95s))}")
for app, pairs in sorted(launches.items()):
    ffs = [p[0] for p in pairs if p[0] >= 0]
    rds = [p[1] for p in pairs if p[1] >= 0]
    print(f"LAUNCH app={app} n={len(pairs)} ttid_med={fmt(med(ffs))} ttfd_med={fmt(med(rds))}")
PY
