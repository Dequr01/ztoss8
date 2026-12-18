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
