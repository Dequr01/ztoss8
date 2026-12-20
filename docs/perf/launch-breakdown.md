# `ztfiles` Launch-Time Breakdown (`docs/perf/launch-breakdown.md`)

Measured on Galaxy S8 (`zerone@<tailscale-ip>`, `aarch64`, Mali-G71 MC20 Panfrost) with isolated headless `ztmetro` (`/usr/local/bin/ztmetro`, `ZTMETRO_SCALE=2`, `WLR_RENDERER=gles2`, `ZTMETRO_PERF=1`, `ZMC_TRACE=1`, `ZTMETRO_PERFLOG=1`). No production code was modified.

- **Cold runs (`n=5`)**: `pkill -x ztfiles` + `sync && echo 3 > /proc/sys/vm/drop_caches` before each launch.
- **Warm runs (`n=5`)**: `pkill -x ztfiles` + immediate relaunch without dropping caches.
- **Prior `s8-bench.sh` end-to-end `launch.csv` (`zt_perf`)**: cold `540.13 ms`, warm `550.51 ms` (`ready_ms == first_frame_ms` because non-Waydroid apps mark ready at `show_toplevel`, `zt_perf.c:235`).

## Stage Durations (Inside `ztfiles`, `ZMC_TRACE=1` + `ZTMETRO_PERFLOG=1`)

| Stage | Cold median (ms) | Cold p95 (ms) | Warm median (ms) | Warm p95 (ms) | Delta (stage cost, cold / warm) | Source (`file:line`) |
|---|---:|---:|---:|---:|---|---|
| `start` (`main` -> `zmc_run`) | 0.00 | 0.00 | 0.00 | 0.00 | — | `ztmetro-src/core/zrnmetrocore.c:5529` |
| `globals` (`wl_display_roundtrip`) | 0.80 | 0.90 | 0.90 | 0.90 | +0.80 / +0.90 ms | `ztmetro-src/core/zrnmetrocore.c:5554` |
| `toplevel` (`xdg_toplevel` setup) | 0.90 | 1.00 | 0.90 | 0.90 | +0.10 / +0.00 ms | `ztmetro-src/core/zrnmetrocore.c:5566` |
| **`gpu ready` (`zmg_init` EGL/GLES2)** | **273.80** | **280.60** | **226.60** | **231.40** | **+272.90 / +225.70 ms (53%)** | `ztmetro-src/core/zrnmetrocore.c:5567` → `ztmetro-src/core/zrnmetrogpu.c:89-101` |
| `configured` (`xdg_surface.configure`) | 281.60 | 287.80 | 236.30 | 239.80 | +7.80 / +9.70 ms | `ztmetro-src/core/zrnmetrocore.c:3923` |
| **`page0_draw` (Cairo/Pango first page)** | **224.00** | **227.00** | **175.00** | **176.00** | **+224.00 / +175.00 ms (42%)** | `ztmetro-src/core/zrnmetrocore.c:2152` |
| **`first frame` (`zmc_trace`)** | **517.40** | **524.90** | **423.30** | **427.30** | total inside process | `ztmetro-src/core/zrnmetrocore.c:2826` |
| `tap` → `spawn` → `start` + compositor map | ~23 ms* | unknown | ~127 ms* | unknown | inferred vs `s8-bench.sh` (`540 / 550 ms`) | `ztmetro-src/zt_windows.c:639-664, 694` |

*\*Note*: In this probe wrapper run (`launch /tmp/ztfiles-probe.sh`), `/run/ztmetro/launch.csv` did not record a row for the wrapper path (`ff=None`), so `tap→start` is estimated by subtracting `ZMC_TRACE` `first frame` from the prior `s8-bench.sh` `launch.csv` medians (`540.13 - 517.40 ≈ 22.7 ms`). Raw per-run `ZMC_TRACE` `first frame` was tightly clustered (`516.1–524.9 ms` cold, `419.1–427.3 ms` warm).

## Fixed-Cost Finding (Do Not Fix Yet)
Two unconditional per-process startup costs dominate **~95%** of every launch:
1. **Fresh Panfrost EGL/GLES2 context initialization (`~226–274 ms`, 53%)**: `ztmetro-src/core/zrnmetrocore.c:5567` calls `zmg_init()` (`ztmetro-src/core/zrnmetrogpu.c:89-101`: `eglInitialize` + `eglCreateContext`).
2. **Fresh Cairo/Pango first-page render (`~175–224 ms`, 42%)**: `ztmetro-src/core/zrnmetrocore.c:2152` draws `page 0` (`540×974 px`) with cold Pango/fontconfig state.

Why warm ≈ cold: `zt_windows.c:639-650` spawns a brand-new process via `vfork` + `execle("/bin/sh", "-c", "exec ...")` whenever the app is not already mapped (`zt_windows.c:572-591`), and `ztfiles` does not use a pre-warmed `ztos-zygote` or cached starting snapshot window. Even with page cache warm, `zmg_init()` + `page 0` draw still cost **~401 ms**.

## Candidate Fix Directions (for a future task)
- **Biggest win**: Keep recently closed core apps alive (hide/unmap instead of exiting on `close_front`) or pre-initialize EGL/Pango in `ztos-zygote` (~400 ms saved on warm reopen).
- **Perceived latency**: Draw a cached starting snapshot window immediately in `launch()` (`zt_windows.c:686`) while the app initializes.
- **Smaller win**: Move `execle("/bin/sh", "-c", ...)` to direct `execve` when no shell metacharacters exist (`zt_windows.c:650`).
