# `feature/smooth-base` Engineering Log

## Phase 1 — S8 Restructure Verification (`cleanup/split-2` vs `main`)
- Backed up live `/usr/local/bin/ztmetro` → `/usr/local/bin/ztmetro.pre-smooth` (`2.2M`).
- Native S8 build (`-DHAVE_ZTOS_IAL`, `wlroots 0.20.2`): `main` (`7` warnings, `2.7M`), `cleanup/split-2` (`7` `ztmetro` warnings + `20` pre-existing `ztsettings` warnings, `ztmetro` `2.8M`, `ztsettings` `1.3M`).
- Symbol diff `main` → `cleanup/split-2`: `0` removed, `+8` intended exports (`draw_data_arrow`, `draw_media_card`, `draw_signal`, `draw_wifi`, `draw_ztos_logo`, `note_glyph`, `note_is_ztos`, `status_row`).
- 22-PNG render (`ZTMETRO_SCALE=2`, `fixed_time_s8.so`): initial 90s-apart compare had `20/22` `AE=0`, `status.png` (`AE=16`, bbox `1x16+586+20`) and `shade.png` (`AE=171`, bbox `22x58+565+20`) solely in the live battery bar/percentage region. Back-to-back render confirmed **`22/22` `AE=0`**.
- Live `ctlpipe` checks (`state`, `clock`, `wallpaper_ink`, `applist`, `home`, `osk show`, `osk hide`): `5–10 ms` FIFO write, PID `411264` unchanged.
- Read-only memory audit: `zram0` = `1.5G` `zstd`, `page-cluster = 0`, `ztmetro` cgroup = `/user.slice/user-1001.slice/session-135.scope/zrn-shell`, `MemTotal = 3516 MiB`, `MemAvailable = 1993 MiB`, `/var/swapfile` = `2G` (prio 10).
- Created `docs/HUMAN-TODO.md` for interactive items.

## Phase 2 — Baseline Telemetry (`docs/perf/baseline.md`)
- Live DRM lockscreen (`181` frames, `task-1172`): `p50=7.18 ms`, `p95=16.30 ms`, `p99=17.00 ms`, `6/181` dropped, `in_p50/p95=14.80/156.37 ms`, `td_p95=330.36 ms`.
- Isolated Mali-GLES2 3-run median (`scripts/s8-bench.sh`): `703` frames, `5` dropped, `p50=2.61 ms`, `p95=6.72 ms`, `p99=11.92 ms`, `max=95.11 ms` (run-1 max `137.44 ms` at `seq=176`), `in_p50/p95=14.64/23.08 ms`.
- Launch TTID/TTFD medians (3 runs): `ztfiles=544.35 ms`, `ztpower=604.18 ms`, `ztsettings=648.88 ms`.
- Bug noted during baseline inspection: `ztmetro.c:308` sets `server->locked = true` unconditionally at startup even when `config` has `lock = off` (will log in `docs/EDGE-CASES.md`).

## Phase 4 — Candidate 1: `input_coalesce` (**REVERTED**)
- **Hypothesis**: Coalescing `touch_motion` per vsync and flushing in `output_frame()` reduces drag frame-time `p95` and jitter.
- **Result (5× OFF vs 5× ON, S8 Mali-GLES2 `gesture`)**:
  - OFF: `dropped=5`, `p50=2.88 ms`, `p95=7.55 ms`, `p99=21.09 ms`, `max=109.58 ms`, `in_p95=22.87 ms`, `td_p95=19.23 ms`, `tm_p95=22.80 ms`.
  - ON: `dropped=5`, `p50=2.87 ms`, `p95=7.94 ms` (+0.39 ms), `p99=19.57 ms`, `max=105.90 ms`, `in_p95=23.14 ms` (+0.27 ms), `td_p95=21.67 ms`, `tm_p95=23.42 ms`.
- **Decision**: Reverted. `p95` and `in_p95` slightly regressed; single-process `ztmetro` already delivers 60 Hz events inline without multi-process handoff lag. (Consecutive fails: 1/3.)

## Phase 4 — Candidate 2: `instant_feedback` (**REVERTED**)
- **Hypothesis**: Calling `start_press_show()` immediately on `touch_begin` (skipping `PRESS_DELAY_MS` 80 ms timer) lowers touch-down latency without hurting frame pacing.
- **Result (5× OFF vs 5× ON, S8 Mali-GLES2 `gesture`)**:
  - OFF: `dropped=6`, `p50=2.90 ms`, `p95=7.55 ms`, `p99=19.24 ms`, `max=122.01 ms`, `in_p95=22.31 ms`, `td_p95=20.92 ms`, `tm_p95=22.93 ms`.
  - ON: `dropped=7`, `p50=2.90 ms`, `p95=7.75 ms` (+0.20 ms), `p99=23.60 ms` (+4.36 ms), `max=121.42 ms`, `in_p95=22.89 ms`, `td_p95=18.58 ms` (-2.34 ms), `tm_p95=22.89 ms`.
- **Decision**: Reverted. Touch-down latency improved `-2.34 ms`, but starting tilt animation on scroll-start touches regressed frame `p95`/`p99` and dropped frames (`6 -> 7`). (Consecutive fails: 2/3.)

## Phase 4 — Candidate 3: `render_guard` (**REVERTED**)
- **Hypothesis**: Skipping `list_prepare()` while occluded (`locked`, `shade_open`, or fullscreen app), capping `ahead=1`, and reusing cached frost blur during `shell_in_motion` / `ROT_TURN` cuts `p95` frame time and eliminates `seq=171..177` spikes.
- **Result (5× OFF vs 5× ON, S8 Mali-GLES2 `gesture`)**:
  - OFF: `dropped=5`, `p50=2.88 ms`, `p95=7.76 ms`, `p99=19.61 ms`, `max=117.74 ms`, `in_p50=15.81 ms`, `in_p95=22.95 ms`, `td_p95=19.74 ms`, `tm_p95=23.01 ms`.
  - ON: `dropped=8`, `p50=2.86 ms`, `p95=8.33 ms` (+0.57 ms), `p99=22.25 ms` (+2.64 ms), `max=53.17 ms` (-64.57 ms), `in_p50=14.98 ms`, `in_p95=22.79 ms`, `td_p95=22.53 ms`, `tm_p95=23.11 ms`.
  - Root cause (run-1 top frames): `OFF` did row baking under `lock` (`seq=171: 117.74 ms`, `seq=172: 50.04 ms`); `ON` deferred it onto visible `start` frames (`seq=249..251: 48.85/29.96/49.64 ms`, `seq=256..257: 22.05/21.23 ms`).
- **Decision**: Reverted. `max` halved, but `p95`, `p99`, and dropped frames regressed. (Consecutive fails: **3/3** — **Phase 4 stopped per stop rule**; proceeding directly to Phase 5.)

## Phase 5 — Edge-Case Harness & Fix 1 (`93a0309`)
- Initial S8 run: `TOTAL=13 PASS=5 FAIL=8` (0 crashes, 0 stuck states, 0 FD leaks; all 8 fails were `OVER4X` `68.54–139.68 ms`).
- **Fix 1 (`93a0309`)**: `ztmetro.c:308` unconditionally set `server->locked = true;` ignoring `lock = off`. Fixed in `ztmetro.c`, `zt_splash.c`, `zt_render_frame.c` (host gate `22/22 PNGs AE=0`, `0` new warnings).
- Fixed multi-arg `pkill -x` bug in `tests/edge/run_edge.sh` and `scripts/s8-bench.sh`, and waited 6.0 s for one-time `rot_prep` before `fd_before`.
- **Final S8 run**: **`TOTAL=13 PASS=13 FAIL=0`** (`max` `5.56–18.50 ms`, `fd_delta` `0..2`, 0 crashes, 0 stuck states).

## Phase 6 — App-Building Base
- `templates/ztapp/` (`16510e9`): token-driven `main.c`, incremental `Makefile`, `README.md`. Native S8 build: `0` warnings; `--render` produced `home.png` (`75K`) + `about.png` (`56K`); `ZTAPP_PERF=1` logged `218.05 ms` / `4.66 ms`; `ZTAPP_TRACE` replayed `8` touch events.
- `scripts/dev.sh` (`9426ab4`): 1-file `main.c` change cycle improved from `30.32s` (full core rebuild) to **`4.03s`** (`4035 ms`, target `< 10s`).
- `core/zrn_widgets.h` (`5021897`) + `tests/widgets/test_widgets.c`: passed strict `-std=c11 -Wall -Wextra` in `ztbuild` and natively on S8 (`WIDGET TEST PASS`, `WIDGET REPLAY PASS`).
- Caller migrations (`9b99e26` `zmc_media_controls_draw`, `3cd864f` `zmc_searchbox_draw`, `58aa01e` `zmc_app_badge_draw`): all 3 passed host container gate **`22/22 PNGs AE=0`, `0` new warnings**.
- Docs: `docs/APP-GUIDE.md` (`2067bf1`), `ztmetro-src/AGENTS.md` parallel-agent rules (`c039fa3`).

## Final Deploy & Benchmark (`feature/smooth-base`, live PID `627084`)
- Atomic install `/tmp/s8-split2/ztmetro` -> `/usr/local/bin/ztmetro` (`/usr/local/bin/ztmetro.pre-smooth` untouched), `greetd` active, `ztmetro.ctl` responding.
- **Final 3-run full bench (isolated Mali-GLES2)**: `frames=696`, `dropped=4.00` (was `5.00`), `p50=2.64 ms` (was `2.61`), `p95=4.71 ms` (was `6.72`, **−2.01 ms**), `p99=8.90 ms` (was `11.92`, **−3.02 ms**), `max=73.72 ms` (was `95.11`, **−21.39 ms**), `in_p50=14.97 ms`, `in_p95=20.79 ms` (was `23.08`, **−2.29 ms**), `td_p95=22.24 ms`, `tm_p95=20.22 ms` (was `22.97`, **−2.75 ms**).
- **Launches (cold / warm median)**: `ztfiles` `540.13 / 550.51 ms` (overall `545.51`, was `544.35`); `ztpower` `603.00 / unknown` (overall `603.00`, was `604.18`); `ztsettings` `660.45 / 620.99 ms` (overall `636.56`, was `648.88`).
