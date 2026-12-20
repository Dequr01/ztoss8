# ztOS S8 (`dreamlte`) Release Log

## Phase 0 & Phase 2 — Inventory & `release/verify` Assembly
- Single workspace: `/home/defey/work/ztos-s8` (`/home/defey/ztos-s8` absent).
- S8 (`zerone@ztos`) health: `7.3.0-exynos8895`, `22G` free on `/`, `1823 MiB` available RAM, `0` failed units.
- Merged cleanly into `release/verify` (from `main` `efcc547`):
  - `cleanup/split-2` (`46fd65e`): `GATE PASS (rel-split2): warnings=7 (0 new), symbols ok, 22/22 PNGs AE=0`.
  - `feature/smooth-base` (`f8b8eea`): `GATE PASS (rel-smooth): warnings=7 (0 new), symbols ok, 22/22 PNGs AE=0`; `test_widgets` PASS + replay PASS.
  - `fix/s8-system` (`76cf558`): `GATE PASS (rel-sysfix): warnings=7 (0 new), symbols ok, 22/22 PNGs AE=0`.
- Scrubbed Tailscale IP from 4 merged `fix/s8-system` docs (`SYSFIX-STATE.md`, `SYSFIX-LOG.md`, `sysfix/baseline.txt`, `perf/launch-breakdown.md`).
- Documented deployed SHA-256 table in `docs/RELEASE-INVENTORY.md` and all flags (default OFF) in `docs/RELEASE-FLAGS.md`.

## Phase 1 — Repo Parity & `restore-s8.sh`
- Added missing live units/drop-ins to `device-scripts/`: `systemd-networkd-wait-online-10-any.conf`, `ztos-memory-policy.service`, `ztos-memory-policy.timer`.
- Updated `restore-s8.sh` (`7.3.0-exynos8895`, `ztos-hw-apply` rules, `BCM4347B0.hcd` + `BCM.hcd`, `ztos-bt-addr.service`, `10-any.conf`, `ztos-memory-policy.{service,timer}`, user units `ztos-zygote.service` + `ztos-usb-watch.service`, `ztoscoru.service` disabled, `10-default-charge.conf` intact, stripped hardcoded passwords). Verified `bash -n`.
- `scripts/parity-check.sh` caught `ztos-usb-watch.service` under `/etc/systemd/user/`; fixed both `restore-s8.sh` and `parity-check.sh` → **`mismatches=0 total=18`**.

## Phase 3 — Native S8 Build & Verification (`docs/perf/release.md`)
- Built `/tmp/ztos-release/ztmetro-src/ztmetro` natively (`22.29 s`, `7` warnings, `2,962,152` bytes, `sha256` `d2f25731c003c049`).
- Headless render: `22/22` PNGs generated cleanly.
- Edge suite (`ccbae35` fixed `$XDG_RUNTIME_DIR/ztmetro-perf` CSV copy): **`13/13 PASS`** (`max` `5.59–19.16 ms`, `fd_delta` `1..2`, `0` crashes, `0` stuck states).
- 3-run full bench: `p50=2.53`, `p95=4.38` (`-34.8%` vs baseline), `p99=7.39` (`-38.0%`), `max=67.06`, `in_p95=19.62`, `dropped=4.00`; launches `ztfiles=475.59`, `ztpower=533.02`, `ztsettings=542.48` ms. **0 metrics worse by >10%.**

## Phase 4 — Atomic Deploy & Optional `bluez-utils`
- Backed up live `/usr/local/bin/ztmetro` (`0d1813dd4e9aa007`) to `/var/backups/ztos-release/20261220-210801/` with `restore.sh` (preserved `/usr/local/bin/ztmetro.pre-smooth` and `/var/backups/ztos-fix/`).
- Installed release `/usr/local/bin/ztmetro` (`d2f25731c003c049`) atomically (`fsync` + `mv`); wrote `/etc/ztos-release.txt` (`tag=verify-20261220-0745bba`, `commit=6423421`, `date=2026-12-20T21:08:02+05:00`).
- Armed `ztos-rollback.timer` (6 min), restarted `greetd`, verified in fresh SSH: SSH ok, `ztmetro` PID `31231` + `ztmetro.ctl` `CTL_OK`, `22/22` headless PNG render, `0` failed units, `zrnperfd` running (`/run/zrnperfd.status` updating), `greetd` active, `ztos-bt-addr` active, `zygote.py` responsive, ALSA `Output='Speaker'`. Canceled `ztos-rollback.timer`.
- Installed optional `bluez-utils 5.88-1` under `ztos-rollback-btu.timer` (6 min, rollback `/var/backups/ztos-release/restore-bluez-utils.20261220-210841.sh`): verified `bluetoothctl 5.88`, controller powered on (`<MAC:set>`), `bluetooth.service` active, `/run/user/1001/ztos-bt` reports `on=1`, `0` failed units. Canceled `ztos-rollback-btu.timer`.
- Idle window started at `2026-12-20T21:08:57+05:00` (`IDLE_START_EPOCH=1797782937`).

## Phase 5 — Human Verification Kit (`3f41864`)
- Created `docs/HUMAN-VERIFY.md`, `scripts/verify-run.sh`, `scripts/rollback.sh`, and `scripts/verify-report.sh` (`bash -n` verified).

## Phase 6 — Post-Deploy 10-Minute Idle Snapshot (Blocked)
- After the 600s idle wait (`IDLE_START_EPOCH=1797782937`), `ssh zerone@ztos` timed out on port 22 across 3 retries (`ConnectTimeout=10/15/15`).
- `tailscale status` showed `ztos linux active; relay`, and `tailscale ping --c=2 --timeout=5s ztos` returned `timed out` × 2 (`no reply`).
- Stop rule triggered (no further retries). Both `ztos-rollback.timer` and `ztos-rollback-btu.timer` were already canceled in Phase 4 after fresh-SSH verification passed.
- Documented comparison and missing fields as `unknown` in `docs/perf/post-deploy.md`.
