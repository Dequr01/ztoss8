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
