#!/usr/bin/env bash
set -euo pipefail

DIR="${1:-/run/ztmetro}"
FRAMES="$DIR/frames.csv"
INPUT="$DIR/input.csv"
LAUNCH="$DIR/launch.csv"

python3 - "$FRAMES" "$INPUT" "$LAUNCH" << 'PY'
import csv, os, sys

frames_p, input_p, launch_p = sys.argv[1], sys.argv[2], sys.argv[3]

def pct(vals, p):
    if not vals:
        return None
    s = sorted(vals)
    idx = min(len(s) - 1, max(0, int(round((len(s) - 1) * p))))
    return s[idx]

def fmt(v):
    return "unknown" if v is None else f"{v:.2f}"

durs, dropped, by_screen = [], 0, {}
if os.path.exists(frames_p):
    with open(frames_p, newline="") as f:
        for r in csv.DictReader(f):
            d = float(r["dur_ms"])
            over = int(r["over_budget"])
            scr = r["screen"]
            durs.append(d)
            dropped += over
            by_screen.setdefault(scr, []).append((d, over))

in_all, in_down, in_move = [], [], []
if os.path.exists(input_p):
    with open(input_p, newline="") as f:
        for r in csv.DictReader(f):
            lat = float(r["latency_ms"])
            in_all.append(lat)
            (in_down if r["kind"] == "down" else in_move).append(lat)

launches = []
if os.path.exists(launch_p):
    with open(launch_p, newline="") as f:
        for r in csv.DictReader(f):
            launches.append((r["app"], float(r["first_frame_ms"]), float(r["ready_ms"])))

print("| Metric | Value |")
print("|---|---:|")
print(f"| Frames sampled | {len(durs)} |")
print(f"| Dropped frames (> budget) | {dropped} ({(100.0*dropped/len(durs)) if durs else 0.0:.1f}%) |")
print(f"| Frame time p50 (ms) | {fmt(pct(durs, 0.50))} |")
print(f"| Frame time p95 (ms) | {fmt(pct(durs, 0.95))} |")
print(f"| Frame time p99 (ms) | {fmt(pct(durs, 0.99))} |")
print(f"| Frame time max (ms) | {fmt(max(durs) if durs else None)} |")
print(f"| Input-to-photon p50 / p95 (ms) | {fmt(pct(in_all, 0.50))} / {fmt(pct(in_all, 0.95))} |")
print(f"| Touch-down latency p50 / p95 (ms) | {fmt(pct(in_down, 0.50))} / {fmt(pct(in_down, 0.95))} |")
print(f"| Touch-move latency p50 / p95 (ms) | {fmt(pct(in_move, 0.50))} / {fmt(pct(in_move, 0.95))} |")

if by_screen:
    print("\n| Screen | Frames | Over budget | p50 (ms) | p95 (ms) | p99 (ms) |")
    print("|---|---:|---:|---:|---:|---:|")
    for scr, rows in sorted(by_screen.items()):
        sd = [x[0] for x in rows]
        ov = sum(x[1] for x in rows)
        print(f"| `{scr}` | {len(sd)} | {ov} | {fmt(pct(sd, 0.50))} | {fmt(pct(sd, 0.95))} | {fmt(pct(sd, 0.99))} |")

if launches:
    print("\n| App | TTID first frame (ms) | TTFD ready (ms) |")
    print("|---|---:|---:|")
    for app, ff, rd in launches:
        ff_s = "unknown" if ff < 0 else f"{ff:.1f}"
        rd_s = "unknown" if rd < 0 else f"{rd:.1f}"
        print(f"| `{app}` | {ff_s} | {rd_s} |")
PY
