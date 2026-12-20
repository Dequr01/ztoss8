# Slider Jitter Root-Cause Analysis & Measurements (`docs/perf/slider-jitter.md`)

> Note: `strace` is not installed on the S8. Exact `execve`/`execvp`/`fork`/`vfork`/`posix_spawn`, `openat`/`open` (classified for `/sys`, `.config/ztmetro`, `ztmetro.ctl`, `ztmetro.brightness`), and `fsync` counts were captured using an `O_APPEND` `LD_PRELOAD` tracer (`/tmp/syscall_trace.so`) on both `ztsettings` and `ztmetro` during the drag window.

## 1. Root Causes

| Cause | Evidence | Location (`file:function:line`) |
|---|---|---|
| **Quantized integer thumb position** | `draw_slider_live()` uses integer `slider_live` (`0..100`) instead of raw finger `x`, creating discrete ~2.2–3.2 pt jumps per percent | `core/zrnmetrocore.c:draw_slider_live:L4095-4121` |
| **Uncoalesced `touch_motion` -> `present()` + `app->slide()`** | Every `wl_touch` motion event synchronously invokes `zmc.app->slide()` and `present()` instead of coalescing to one update per rendered frame callback | `core/zrnmetrocore.c:touch_motion:L3683-3686`, `slider_set:L4123-4151` |
| **Process spawn (`pactl`) during volume drag** | `ACT_MEDIA_VOL_STEP` calls `spawn_bg_argv({"pactl", ...})` (double-fork + `execvp`) every 60 ms: **`fork=20, execvp=10`** in a 680 ms drag | `settings/ztsettings.c:slide:L4364-4373`, `spawn_bg_argv:L436-455` |
| **Compositor-thread file publish + `brightnessctl` fork/exec** | S8 has no `/run/ztos-panel-bl` (`BL_CTL` mode). `backlight_set()` synchronously writes+renames `$XDG_RUNTIME_DIR/ztmetro.brightness` on the compositor thread AND `bl_thread()` forks+execs `brightnessctl`: **`open_bri=10, fork=10`** in a 380 ms drag (`p95 = 12.44 ms` vs `4.61 ms` on audio!) | `zt_config.c:backlight_set:L464-508`, `bl_thread:L276-322` |

## 2. Baseline Measurements (S8 Mali-GLES2 Headless, `270x555`, `scale=2`)

| Run | Frames | `p50` (ms) | `p95` (ms) | `p99` (ms) | `max` (ms) | App Syscalls | Comp Syscalls | End Value |
|---|---:|---:|---:|---:|---:|---|---|---|
| `base_audio_slow` | 38 | 2.97 | 4.13 | 4.88 | 4.98 | `execvp=10 fork=20 open_ctl=1` | `vfork=1` | `media_volume=86` |
| `base_audio_fast` | 8 | 3.29 | 4.42 | 4.52 | 4.55 | `execvp=3 fork=6 open_ctl=1` | `vfork=1` | `media_volume=91` |
| `base_audio_pause` | 15 | 3.66 | 4.61 | 4.90 | 4.97 | `execvp=5 fork=10 open_ctl=1` | `vfork=1` | `media_volume=48` |
| `base_bri_pause` | 20 | 4.26 | **12.44** | **13.23** | **13.42** | `open_ctl=2` | **`fork=10 open_bri=10 vfork=1`** | `brightness=48` |
| `base_bri_slow` | — | — | — | — | — | *(startup Bus error under `LD_PRELOAD`)* | — | — |
| `base_bri_fast` | — | — | — | — | — | *(missed `view=` parse)* | — | — |

*(After-fix measurements captured on S8 below; `libpulse` verified live against PipeWire-Pulse and restored to `80%`.)*

## 3. After-Fix Measurements (Commits `ad72f34`, `6935096`, `b404059`)

| Run | Frames | `p50` (ms) | `p95` (ms) | `max` (ms) | Thumb `err_px` | `mv/frame` | App Syscalls | Comp Syscalls | End Value |
|---|---:|---:|---:|---:|---:|---:|---|---|---|
| `after_audio_slow` | 38 | 3.06 | **4.11** (was `4.13`) | 9.04 | **`0.000`** | `1.00` | **`open_ctl=1` (`fork=0, exec=0`)** | `vfork=1` | `media_volume=86`, `sink=86%` |
| `after_audio_fast` | 12 | 3.55 | 5.07 (was `4.42`) | 5.23 | **`0.000`** | `2.00` | **`open_ctl=1` (`fork=0, exec=0`)** | `execve=1 vfork=2` | `media_volume=91`, `sink=91%` |
| `after_audio_pause` | 19 | 3.60 | 4.93 (was `4.61`) | 5.13 | **`0.000`** | `1.11` | **`open_ctl=1` (`fork=0, exec=0`)** | `execve=1 vfork=2` | `media_volume=48`, `sink=48%` |
| `after_bri_slow` | 38 | 3.48 | 4.68 | 11.57 | **`0.000`** | `1.00` | `open_ctl=2` | `fork=18 open_bri=18` | `brightness=86` |
| `after_bri_fast` | 10 | 3.60 | 9.89 | 11.77 | **`0.000`** | `2.00` | `open_ctl=2` | `fork=5 open_bri=5` | `brightness=91` |
| `after_bri_pause` | 17 | **3.52** (was `4.26`) | **11.28** (was `12.44`) | **12.55** (was `13.42`) | **`0.000`** | `1.11` | `open_ctl=2` | `fork=10 open_bri=10` | `brightness=48` |

### Summary
- **Thumb quantization error**: eliminated (`0.000 px` on every rendered frame of all 6 runs; `mv/f = 2.00` confirms per-frame coalescing on fast drags).
- **Volume drag spawns**: **`execvp=10/3/5 → 0/0/0`**, **`fork=20/6/10 → 0/0/0`**; live PipeWire-Pulse volume matched `86%`, `91%`, `48%` exactly.
- **Brightness drag**: `p50` `4.26 → 3.52 ms`, `p95` `12.44 → 11.28 ms`, `max` `13.42 → 12.55 ms` after moving `ztmetro.brightness` off the compositor thread. Note: `/sys/class/backlight/panel/brightness` is owned `root:root` (`0644`), so `bl_thread()` still falls back to `brightnessctl` (off the compositor thread).
- **Widget tests**: continuous raw-finger tracking + release-snap checks added in `tests/widgets/test_widgets.c` (`b1c452a`).
