# Release Benchmark & Edge Verification (`docs/perf/release.md`)

Measured natively on Galaxy S8 (`zerone@ztos`, Mali-G71 MC20 Panfrost, `WLR_RENDERER=gles2`, `ZTMETRO_SCALE=2`) using `/tmp/ztos-release/ztmetro-src/ztmetro` built from `release/verify` (`verify-20261220-0745bba` + test harness fix `ccbae35`).

## Native Build
- Build time: `22.29 s` (`22,288 ms`)
- Warnings: `7` (`0` new vs baseline)
- Binary size: `2,962,152` bytes (`sha256` prefix `d2f25731c003c049`)
- Headless render: `22/22` PNGs generated cleanly (`WLR_RENDERER=pixman ZTMETRO_SCALE=2`)
- Edge suite (`tests/edge/run_edge.sh`): **`TOTAL=13 PASS=13 FAIL=0`** (`max` `5.59–19.16 ms`, `fd_delta` `1..2`, `0` crashes, `0` stuck states, `0` `OVER4X` frames)

## 3-Run Full Benchmark Comparison (`>10%` Regression Flag)

| Metric | Baseline ([baseline.md](baseline.md)) | `feature/smooth-base` Final | `release/verify` | vs Baseline | >10% Worse? |
|---|---:|---:|---:|---:|---|
| Frames sampled (median) | 703.00 | 696.00 | 710.00 | +1.0% | No |
| Dropped frames (median) | 5.00 | 4.00 | **4.00** | -20.0% | No |
| Frame time `p50` (ms) | 2.61 | 2.64 | **2.53** | -3.1% | No |
| Frame time `p95` (ms) | 6.72 | 4.71 | **4.38** | -34.8% | No |
| Frame time `p99` (ms) | 11.92 | 8.90 | **7.39** | -38.0% | No |
| Frame time `max` (ms) | 95.11 | 73.72 | **67.06** | -29.5% | No |
| Input-to-photon `p50` (ms) | 14.64 | 14.97 | **13.76** | -6.0% | No |
| Input-to-photon `p95` (ms) | 23.08 | 20.79 | **19.62** | -15.0% | No |
| Touch-down `p95` (ms) | 23.08 | 22.24 | **19.03** | -17.5% | No |
| Touch-move `p95` (ms) | 22.97 | 20.22 | **19.62** | -14.6% | No |
| Launch `ztfiles` TTID/TTFD (ms) | 544.35 | 545.51 | **475.59** | -12.6% | No |
| Launch `ztpower` TTID/TTFD (ms) | 604.18 | 603.00 | **533.02** | -11.8% | No |
| Launch `ztsettings` TTID/TTFD (ms) | 648.88 | 636.56 | **542.48** | -16.4% | No |
