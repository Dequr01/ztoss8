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
