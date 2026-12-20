# ztOS S8 (`dreamlte`) Release Inventory (`docs/RELEASE-INVENTORY.md`)

## Workspace Check
- `/home/defey/ztos-s8`: absent (not present on this host).
- `/home/defey/work/ztos-s8`: active repository (single copy, no divergence).

## Branches
| Branch | Tip | Summary | In `main`? | Verified? |
|---|---|---|---|---|
| `main` | `efcc547` | Baseline `ztmetro` component inventory, gallery index, split plan 2 | Yes | Baseline |
| `cleanup/split-2` | `46fd65e` | Second-pass module split (`zt_navbar`, `zt_lockscreen`, `zt_shade`, `zt_coverflow`), header prune, `zt_tokens.h` | No (merged into `release/verify`) | Yes (`22/22 PNGs AE=0` host + S8, `0` new warnings) |
| `feature/smooth-base` | `f8b8eea` | Opt-in `zt_perf`, `lock=off` fix (`93a0309`), `13/13` edge harness, `templates/ztapp`, `scripts/dev.sh`, `core/zrn_widgets.h` + 3 `AE=0` migrations | No (merged into `release/verify`) | Yes (`22/22 PNGs AE=0` host, `13/13` edge S8, `p95` `6.72 -> 4.71 ms`) |
| `fix/s8-system` | `76cf558` | Fixed `systemd-networkd-wait-online`, Bluetooth runtime BD addr, ALSA `Output=Speaker`; reports for `ztoscoru`, charging, display, modem, `ztfiles` launch | No (merged into `release/verify`) | Yes (`0` failed units, BT scan `2` devs, quiet speaker test, `launch-breakdown.md`) |

## S8 Health Snapshot (Phase 0, via `zerone@ztos`)
- Kernel: `7.3.0-exynos8895` (`aarch64`)
- Disk (`/`): `50G` total, `26G` used, **`22G` available** (54% used; well above 2 GB floor)
- Memory: `3516 MiB` total, `1823 MiB` available; Swap `3583 MiB` free
- Uptime: `36 min`, load `0.40, 0.36, 0.35`
- Failed units: `0 loaded units listed`
- Tailscale: connected as machine name `ztos` (note: harmless `iptables nf_tables` `filter` table unsupported health warning)

## S8 Deployed-State Snapshot (`file | live sha256 (16) & mtime | matches which branch`)

| File | Live SHA-256 (prefix) | Size | Mtime | Matches Branch / Source |
|---|---|---:|---|---|
| `/usr/local/bin/ztmetro` | `0d1813dd4e9aa007` | 2,962,136 | 2026-12-19 02:19 | `feature/smooth-base` (native S8 build) |
| `/usr/local/bin/ztmetro.pre-smooth` | `e1fade521e1c6caa` | 2,222,192 | 2026-12-18 16:35 | Pre-smooth rollback copy (**untouched**) |
| `/usr/local/bin/ztsettings` | `8cff3d1c34b94943` | 1,307,360 | 2026-12-18 16:35 | `cleanup/split-2` / pre-release native build |
| `/usr/local/bin/ztfiles` | `25883c39408b66f2` | 772,760 | 2026-11-29 14:59 | Pre-split GSI build |
| `/usr/local/bin/ztpower` | `fc8b7dba6b5bc804` | 786,648 | 2026-11-29 14:59 | Pre-split GSI build |
| `/usr/local/sbin/zrnperfd` | `aca4e0d8fce4a70f` | 327,232 | 2026-12-18 16:18 | S8 build (also copied to `/usr/local/bin/zrnperfd`) |
| `/usr/local/bin/ztos-hw-apply` | `af1c438fdad9aab3` | 6,101 | 2026-12-18 01:23 | Exact match to `device-scripts/ztos-hw-apply` |
| `/usr/local/bin/ztos-soundd` | `9bfa8dc8f2db4ef8` | 38,950 | 2026-12-18 01:21 | Exact match to `device-scripts/ztos-soundd` |
| `/usr/local/bin/ztos-music` | `42e882d9f69c433b` | 50,638 | 2026-12-18 15:09 | Exact match to `device-scripts/ztos-music` |
| `/usr/local/sbin/ztos-memory-policy` | `cdc74ee83b5d57b1` | 1,227 | 2017-01-01 17:10 | Exact match to `device-scripts/ztos-memory-policy` |
| `/usr/local/bin/ztos-usb-mode` | `7b3c4523b9e0dff0` | 3,738 | 2026-12-01 17:14 | Exact match to `device-scripts/ztos-usb-mode` |
| `/usr/local/bin/ztos-usb-prompt` | `ffffc1f7ad619d6c` | 2,068 | 2026-12-01 17:15 | Exact match to `device-scripts/ztos-usb-prompt` |
| `/usr/local/bin/ztos-usb-watch` | `9b7a552afbb86edb` | 1,279 | 2026-12-01 17:22 | Exact match to `device-scripts/ztos-usb-watch` |
| `/etc/systemd/system/systemd-networkd-wait-online.service.d/10-any.conf` | `f6aed90b8df265c0` | 96 | 2026-12-20 20:38 | `fix/s8-system` (added to `device-scripts/` in Phase 1) |
| `/usr/local/sbin/ztos-bt-set-addr` | `c43df6e3172f5f37` | 4,844 | 2026-12-20 20:40 | Exact match to `fix/s8-system` (`device-scripts/ztos-bt-set-addr`) |
| `/etc/systemd/system/ztos-bt-addr.service` | `ef2d2645ae83ef92` | 249 | 2026-12-20 20:40 | Exact match to `fix/s8-system` (`device-scripts/ztos-bt-addr.service`) |
| `/vendor/ztos/manifest.toml` | `2b32173cded55be3` | 2,465 | 2026-12-20 20:47 | Exact match to `fix/s8-system` (`device-layer/vendor/ztos/manifest.toml`) |
| `/usr/lib/firmware/brcm/BCM4347B0.hcd` | `343fb252959cf643` | 136,223 | 2026-12-02 00:23 | Matches `blobs/bcm4361B0_semco.hcd` (byte-identical to `BCM.hcd`) |
| `/usr/lib/firmware/brcm/BCM.hcd` | `343fb252959cf643` | 136,223 | 2026-11-30 22:12 | Matches `blobs/bcm4361B0_semco.hcd` |
| `/etc/systemd/system/ztos-sensorhub.service` | `67eb2c633e8bedb3` | — | live | Live S8 unit (checked in Phase 1) |
| `/etc/systemd/system/ztos-memory-policy.service` | `f2492bd89019942b` | — | live | Added to `device-scripts/` in Phase 1 |
| `/etc/systemd/system/ztos-memory-policy.timer` | `1349177d6a7f64a3` | — | live | Added to `device-scripts/` in Phase 1 |
| `/etc/systemd/user/ztos-zygote.service` | `4ea487adcae57014` | — | live | User unit (note: `restore-s8.sh` updated to install under `/etc/systemd/user/`) |
| `/etc/udev/rules.d/99-ztos-touch.rules` | `08393628a8aa1d46` | — | live | Generated by `ztos-hw-apply` from `manifest.toml` |
