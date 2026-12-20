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

*(After-fix measurements will be appended in Section 3 once Commits 2a–2d land.)*
