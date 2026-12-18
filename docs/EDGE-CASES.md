# Phase 5 Edge-Case Results (`docs/EDGE-CASES.md`)

Run via `tests/edge/run_edge.sh` on Galaxy S8 (`zerone@192.168.100.47`, isolated headless Mali-GLES2 `ztmetro`, `view=270x555`, `ZTMETRO_SCALE=2`).
Pass rules: PID unchanged (no crash), UI returns to idle (`state`), no frame `> 4×` budget (`> 66.67 ms`), `/proc/<pid>/fd` delta `<= 2`.

## Initial Run (before fixes) — `TOTAL=13 PASS=5 FAIL=8`

- **0 crashes**, **0 stuck states**, **0 FD leaks** (`fd_delta=+1` across all 13 scenarios).
- All 8 failures were `OVER4X` single-frame spikes (`68.54 ms`–`139.68 ms`).

| Trace / Scenario | Expected | Actual | Suspected `file:function` |
|---|---|---|---|
| `lock = off` startup *(observed across `off` runs)* | Start unlocked when `lock = off` | Always starts locked (`screen=lock`) until manually swiped | `ztmetro-src/ztmetro.c:308` (`server->locked = true;` ignores `server->lock_enabled`) |
| `rapid_taps` | PASS | PASS (`frames=55`, `max=7.45 ms`, `fd=+1`) | — |
| `double_tap` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=101.78ms)` at `seq=16`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `tap_during_anim` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=121.00ms)` at `seq=18`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `drag_second_finger` | PASS | PASS (`frames=46`, `max=7.76 ms`, `fd=+1`) | — |
| `edge_swipes_all` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=116.83ms)` at `seq=15`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `palm_large_contact` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=68.54ms)` at `seq=11`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `touch_during_rotation` | PASS | PASS (`frames=77`, `max=60.75 ms`, `fd=+1`) | — |
| `touch_during_sleep_resume` | PASS | PASS (`frames=63`, `max=50.26 ms`, `fd=+1`) | — |
| `lock_unlock_spam` | PASS | PASS (`frames=115`, `max=12.99 ms`, `fd=+1`) | — |
| `concurrent_app_open` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=90.53ms)` at `seq=19`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `back_during_launch` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=126.24ms)` at `seq=17`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `low_memory_pressure` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=122.79ms)` at `seq=15`, `screen=lock`) | `ztmetro-src/ztmetro.c:308` + `ztmetro-src/zt_applist.c:list_prepare()` |
| `screen_off_during_gesture` | No frame > 66.7 ms | FAIL (`OVER4X(1,max=139.68ms)` at `seq=59`, `screen=start`) | `ztmetro-src/zt_applist.c:list_prepare()` / post-splash settle frame |

## Fix Queue
1. **Fix 1 (`ztmetro.c:308`)**: Respect `server->lock_enabled` at startup (`if (server->lock_enabled) server->locked = true; else server->locked = false;`).
2. **Fix 2 (`zt_applist.c:list_prepare`)**: Re-measure after Fix 1; if post-unlock/startup `seq=11..19` / `seq=59` still exceed `66.7 ms`, verify whether `list_prepare()` or `boot` splash completion causes the spike.
