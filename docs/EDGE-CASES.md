# Phase 5 Edge-Case Results (`docs/EDGE-CASES.md`)

Run via `tests/edge/run_edge.sh` on Galaxy S8 (`zerone@192.168.100.47`, isolated headless Mali-GLES2 `ztmetro`, `view=270x555`, `ZTMETRO_SCALE=2`).
Pass rules: PID unchanged (no crash), UI returns to idle (`state`), no frame `> 4×` budget (`> 66.67 ms`), `/proc/<pid>/fd` delta `<= 2`.

## Initial Run (before fixes) — `TOTAL=13 PASS=5 FAIL=8`
- **0 crashes**, **0 stuck states**, **0 FD leaks** (`fd_delta=+1` across all 13).
- All 8 failures were single-frame `OVER4X` spikes (`68.54 ms`–`139.68 ms`) caused by `ztmetro.c:308` unconditionally setting `server->locked = true;` even when config had `lock = off`, plus `list_prepare()` running during the transition.

| Trace / Scenario | Initial Result | Final Result (after Fix 1 + harness teardown fixes) |
|---|---|---|
| `lock = off` startup bug | FAIL (`locked = true` ignored config) | **FIXED** (`93a0309`: `ztmetro.c:308`, `zt_splash.c:493`, `zt_render_frame.c:1098`) |
| `rapid_taps` | PASS (`max=7.45 ms`, `fd=+1`) | **PASS** (`frames=34`, `max=10.80 ms`, `fd=+2`) |
| `double_tap` | FAIL (`OVER4X max=101.78 ms`, `lock`) | **PASS** (`frames=29`, `max=10.56 ms`, `fd=+2`) |
| `tap_during_anim` | FAIL (`OVER4X max=121.00 ms`, `lock`) | **PASS** (`frames=46`, `max=18.50 ms`, `fd=0`) |
| `drag_second_finger` | PASS (`max=7.76 ms`, `fd=+1`) | **PASS** (`frames=31`, `max=10.26 ms`, `fd=+2`) |
| `edge_swipes_all` | FAIL (`OVER4X max=116.83 ms`, `lock`) | **PASS** (`frames=40`, `max=5.56 ms`, `fd=+2`) |
| `palm_large_contact` | FAIL (`OVER4X max=68.54 ms`, `lock`) | **PASS** (`frames=2`, `max=14.72 ms`, `fd=+2`) |
| `touch_during_rotation` | PASS (`max=60.75 ms`, `fd=+1`) | **PASS** (`frames=61`, `max=17.80 ms`, `fd=+2`) |
| `touch_during_sleep_resume` | PASS (`max=50.26 ms`, `fd=+1`) | **PASS** (`frames=44`, `max=7.31 ms`, `fd=+2`) |
| `lock_unlock_spam` | PASS (`max=12.99 ms`, `fd=+1`) | **PASS** (`frames=84`, `max=7.92 ms`, `fd=+2`) |
| `concurrent_app_open` | FAIL (`OVER4X max=90.53 ms`, `lock`) | **PASS** (`frames=130`, `max=12.19 ms`, `fd=+2`) |
| `back_during_launch` | FAIL (`OVER4X max=126.24 ms`, `lock`) | **PASS** (`frames=49`, `max=10.48 ms`, `fd=+2`) |
| `low_memory_pressure` | FAIL (`OVER4X max=122.79 ms`, `lock`) | **PASS** (`frames=73`, `max=9.61 ms`, `fd=+2`) |
| `screen_off_during_gesture` | FAIL (`OVER4X max=139.68 ms`, `start`) | **PASS** (`frames=44`, `max=7.68 ms`, `fd=+2`) |

## Final Run Summary — **`TOTAL=13 PASS=13 FAIL=0`**
- Harness bugs also found and fixed during verification:
  - Multi-argument `pkill -x a b c` failed silently in `tests/edge/run_edge.sh` and `scripts/s8-bench.sh` (fixed to loop one app name at a time).
  - `rot_prep_arm(server, 4000)` opened the landscape wallpaper + 2× `eventfd` 4 s post-boot during early scenarios; settling 6.0 s before snapshotting `fd_before` confirmed 0 real compositor FD leaks.
