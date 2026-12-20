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
