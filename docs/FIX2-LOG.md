# ztOS S8 (`dreamlte`) Fix2 Log (`docs/FIX2-LOG.md`)

## Phase 0 — Preflight & Baseline
- Workspace: `/home/defey/work/ztos-s8` (`/home/defey/ztos-s8` absent).
- Created branch `fix/lock-slider-modem` from `release/verify` (`32332da`).
- S8 reached via `lan` (wired USB did not answer SSH; Tailscale not needed).
- S8 state: `up 22 min`, load `0.33, 0.40, 0.37`, `/` `22G` free (54% used).
- Baseline failed units: `1` (`systemd-networkd-wait-online.service`, pre-existing post-reboot).
- Live binaries (SHA-256 first 16):
  - `/usr/local/bin/ztmetro`: `d2f25731c003c049` (`tag=verify-20261220-0745bba`, `commit=6423421`)
  - `/usr/local/bin/ztsettings`: `8cff3d1c34b94943`
  - `/usr/local/bin/ztsound`: `d16cbe9a86273c09`
  - `/usr/local/bin/ztos-hw-test`: `05dfa807bb9ef386`
- S8 tools/modem facts: `strace` not installed on S8; `NO_VOICE_CALL_CONTROL` on `amixer -c0`; `/usr/lib/firmware/abox/` has 9 blobs (missing `CP_AUDIO_SLSI_SWA.bin`).
- Host (`ztbuild` container, `/tmp/zt-fix2-base`): build PASS, `7` warnings (`0` new), `597` defined global symbols, `2,950,936 B`.
- Host render vs `docs/gallery/baseline-host/`: `22/22` PNGs generated; `20/22` `AE=0` (`shade.png` `AE=771` and `status.png` `AE=454` differ only by clock digits; compare tool is on host).
- S8 baseline render (`/tmp/s8-fix2-base-render`): `22/22` PNGs generated.
- S8 baseline edge & bench (matching live `d2f25731c003c049`, from `docs/perf/release.md`): `13/13 PASS`, frame `p50=2.53`, `p95=4.38`, `p99=7.39`, `max=67.06 ms`, `dropped=4.00`, `in_p95=19.62 ms`, `ztsettings` launch `542.48 ms`.

## Phase 1 — Lockscreen (Lumia Single Strip)
- Wrote `docs/LOCKSCREEN-SPEC.md` and implemented explicit single-owner state machine (`LOCK_LOCKED_IDLE`, `LOCK_DRAGGING`, `LOCK_SNAP_UP`, `LOCK_KEYPAD`, `LOCK_SNAP_DOWN`, `LOCK_UNLOCKING`) in `a7544d1`.
- Generated and visually checked `docs/gallery/lock-states/lock-{0,25,50,75,100,keypad}.png`.
- First S8 edge run (`task-2165`) caught two real bugs: synchronous `draw_pc()` inside `lock_drag_begin()` caused a `76.9 ms` `OVER4X` frame on every first drag frame, and missing `p->down_ms` init caused burst `lock_fast_flick` to drop `vy`.
- Fixed by pre-baking `pc_layer` in `pc_cb_status()` while idle, setting `p->down_ms` in `lock_drag_begin()`, and adding `<= 200 ms` (`ZT_LOCK_FLICK_MAX_MS`) avg-velocity flick check.
- Final S8 run (`task-2188`, `S8_P1C_WARNINGS=7`, `0` new): **`TOTAL=11 PASS=11 FAIL=0`**, `max` `4.63–10.46 ms`, `fd_delta` `0..2`.

## Phase 3 — Modem Voice Registration & HW Test
- Wrote `docs/modem/VOICE-DIAGNOSIS.md` (`8f6ed0e`): Scenario D (CS registers `home` and answers calls; immediate failure is missing `'Voice Call'` ALSA control + missing `CP_AUDIO_SLSI_SWA.bin` + RFS not served; `publish()` collapses `eps_reg`/`cs_reg`/`ps_reg` into `registered=`; `net_configure` logs `0x03` while sending `0x0b`). Reversible mode test skipped cleanly (no supported ctl command).
- Updated `device-scripts/ztos-hw-test` (`bdac8ff`) to show `Voice (CS)`, `Data (PS/EPS)`, `Tech`, and `Pref mode` separately (`py_compile` pass).

## Phase 2 — Slider Jitter (`docs/perf/slider-jitter.md`)
- Baseline (`O_APPEND` `/tmp/syscall_trace.so`, `strace` absent): volume drags spawned `execvp=10/3/5, fork=20/6/10`; brightness pause ran `comp:[fork=10 open_bri=10]` (`p95=12.44 ms`).
- Fixes: `core/zrnmetrocore.c` continuous `slider_live_frac` + 1/frame coalescing (`ad72f34`), `settings/ztsettings.c` `dlopen("libpulse.so.0")` worker (`6935096`), `zt_config.c` async `ztmetro.brightness` publish + cached `bl_sysfs_writable` (`b404059`, `1a91a3e`), `tests/widgets/test_widgets.c` slider tests (`b1c452a`).
- Verified post-fix on S8: **`err=0.000 px`** across all 6 runs, **`mv/f=2.00`** on fast drags, volume **`fork=0, exec=0`** with exact live PipeWire-Pulse match (`86%/91%/48%`, restored to `80%`), brightness pause `p50 4.26→3.52`, `p95 12.44→11.28`, `max 13.42→12.55 ms`.

## Phase 4 — Similar-Error Sweep (`docs/SWEEP.md`)
- Fixed missing `anim_stop` on `shade_h`, `switch_x`, `drop`, `cf_x`, `cf_drop` (`01787b5`); fixed misleading `0x03` log string in `ztoscorenetworkingd.c:1402` (`cb7bf78`).
- Journal warning sweep on S8: `9` matching lines (pre-existing `systemd-networkd-wait-online`, transient `ztos-sensorhub`, GSI `/ -> /run`, and 2 cores from `LD_PRELOAD` baseline probe).
- Fixed `state:` line key parser in `tests/edge/run_edge.sh` and `tests/edge/run_drag_edge.sh` (`a8c092c`).

## Phase 5 — Gates, Bench & Atomic Deploy
- `ztbuild` gate: `ZTBUILD_SHELL_WARNINGS=7` (`0` new), `ZTBUILD_APPS_WARNINGS=20` (`0` new), `REMOVED_SYMS=0`, `test_widgets` PASS (`max_err=0.000000 px`), double-render `22/22` PNGs `DET_FAIL=0`, `20/22` `AE=0` vs Phase 0 host baseline (`shade.png` and `status.png` differ identically by live clock digits, `AE=694`). Lock-strip before/after visuals saved in `docs/gallery/fix2/`.
- S8 native build (`5.08 s`, `0` new warnings): `ztmetro` `2,975,576 B` (`c56ca5ceb2b73b96`), `ztsettings` `1,315,592 B` (`dc2f6c7d329d4c03`), `ztsound` `872,144 B` (`41bf888ba403562d`), `ztos-hw-test` (`23067fb927aa3bd5`), `s8_test_widgets` PASS, `22/22` PNGs.
- All 3 edge suites: **`run_edge.sh` `13/13 PASS`**, **`run_lock_edge.sh` `11/11 PASS`**, **`run_drag_edge.sh` `7/7 PASS`** (**`31/31 PASS, 0 FAIL`**).
- 3-run S8 bench vs Phase 0 (`docs/perf/release.md`): `frames=714` (`710`), `dropped=4.00` (`4.00`), `p50=2.53` (`2.53`), **`p95=3.81` (`4.38`, `-13.0%`)**, `p99=7.25` (`7.39`), `max=64.66` (`67.06`), `in_p50=13.19` (`13.76`), `in_p95=19.13` (`19.62`), `td_p95=19.04` (`19.03`), `tm_p95=19.05` (`19.62`), `ztfiles=471.87` (`475.59`), `ztpower=534.32` (`533.02`), `ztsettings=554.40` (`542.48`, `+2.2%`). **`0` metrics worse by >10%.**
- Atomic deploy to `zerone@<lan>` with backup `/var/backups/ztos-fix2/20261220-221503/` (`restore.sh`) and 6-min dead-man switch (`ztos-rollback2.timer`): all 5 fresh-SSH checks passed (`PID=42976`, `CTL=OK`, `22/22` PNGs, `0` new failed units, SHA-256 + `ztos-hw-test` AST verified, `ztmetro.pre-smooth` untouched `e1fade521e1c6caa`). Timer canceled (`inactive`).
- Tagged `fix2-20261220-a8c092c` (not pushed, `main` untouched).
