# Galaxy S8 Baseline Performance (`docs/perf/baseline.md`)

Measured on Galaxy S8 (`zerone@192.168.100.47`, `aarch64`, kernel `7.3.0-exynos8895`, `wlroots 0.20.2`, `ztos-ial 0.2.3`) with `zt_perf` enabled (`ZTMETRO_PERF=1`), before any Phase 4 optimizations.

## 1. Live Display Session (DRM/KMS, locked — PIN untouched)
- Scenarios run via `/run/user/1001/ztmetro.ctl` (`task-1172`): `181` frames sampled (`screen=lock`).

| Metric | Value |
|---|---:|
| Frames sampled | 181 |
| Dropped frames (> budget) | 6 (3.3%) |
| Frame time p50 (ms) | 7.18 |
| Frame time p95 (ms) | 16.30 |
| Frame time p99 (ms) | 17.00 |
| Frame time max (ms) | 26.00 |
| Input-to-photon p50 / p95 (ms) | 14.80 / 156.37 |
| Touch-down latency p50 / p95 (ms) | 25.88 / 330.36 |
| Touch-move latency p50 / p95 (ms) | 12.32 / 17.19 |

## 2. Isolated Mali-GLES2 Headless Benchmark (3 runs median, `scripts/s8-bench.sh`)
- Runs all 8 unlocked scenarios (`start_scroll`, `applist_scroll`, `open_shade`, `osk`, cold launches `ztsettings`/`ztfiles`/`ztpower`, `switch_app`, `orient 90/0/auto`) without touching the live user session or PIN (`view=270x555`, `WLR_RENDERER=gles2`, `ZTMETRO_SCALE=2`).

| Metric | Median (3 runs) | Run-1 Detail |
|---|---:|---:|
| Frames sampled | 703.00 | 752 |
| Dropped frames (> budget) | 5.00 | 3 (0.4%) |
| Frame time p50 (ms) | 2.61 | 2.61 |
| Frame time p95 (ms) | 6.72 | 6.72 |
| Frame time p99 (ms) | 11.92 | 8.07 |
| Frame time max (ms) | 95.11 | 137.44 |
| Input-to-photon p50 / p95 (ms) | 14.64 / 23.08 | 14.64 / 22.97 |
| Touch-down latency p95 (ms) | 23.08 | 20.99 |
| Touch-move latency p95 (ms) | 22.97 | 22.97 |

### Per-Screen Breakdown (Run 1)

| Screen | Frames | Over budget | p50 (ms) | p95 (ms) | p99 (ms) |
|---|---:|---:|---:|---:|---:|
| `app:ztfiles` | 65 | 0 | 2.35 | 2.91 | 3.28 |
| `app:ztpower` | 27 | 0 | 2.12 | 2.79 | 2.80 |
| `app:ztsettings` | 28 | 0 | 2.50 | 2.80 | 2.84 |
| `lock` *(startup lock before unlock)* | 224 | 2 | 2.73 | 7.16 | 8.07 |
| `start` | 408 | 1 | 2.59 | 3.56 | 8.92 |

### App Launch Latency (TTID / TTFD, 3 runs median)

| App | Samples | TTID first frame (ms) | TTFD ready (ms) |
|---|---:|---:|---:|
| `ztfiles` | 6 | 544.35 | 544.35 |
| `ztpower` | 3 | 604.18 | 604.18 |
| `ztsettings` | 6 | 648.88 | 648.88 |

### Top Slowest Frames (Run 1)
- `seq=176`: `137.443 ms` (`screen=lock`)
- `seq=177`: `61.339 ms` (`screen=lock`)
- `seq=726`: `23.231 ms` (`screen=start`, rotation)
- `seq=297`: `15.765 ms` (`screen=start`)

## 3. Isolated Lockscreen Unlock Scenario (`lock=on`, 1 run)

| Metric | Value |
|---|---:|
| Frames sampled | 61 |
| Dropped frames (> budget) | 0 (0.0%) |
| Frame time p50 / p95 / p99 / max (ms) | 2.64 / 2.89 / 3.23 / 5.32 |
| Input-to-photon p50 / p95 (ms) | 13.83 / 18.27 |
| Touch-down p95 / Touch-move p95 (ms) | 14.34 / 18.27 |
