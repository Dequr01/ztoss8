# S8 (`dreamlte`) System Fix State

- **Branch**: `fix/s8-system` (from `feature/smooth-base` `f8b8eea`)
- **S8 Target**: `zerone@<tailscale-ip>` (Tailscale machine name: `ztos`, kernel `7.3.0-exynos8895`, `aarch64`)
- **Protected**: `tailscaled`, `sshd`, NetworkManager Wi-Fi config, kernel, bootloader, partitions, `/efs` & `/mnt/vendor/efs` (read-only), `10-default-charge.conf`, lockscreen PIN, user data, firmware/modem flashing
- **Reboot-Fallback Readiness**: `tailscaled=enabled`, `sshd=enabled`, `NetworkManager=enabled`, Wi-Fi `obsidian` `AUTOCONNECT=yes` (no reboot performed)

## Phase Checklist
- [x] Phase 0: Baseline captured (`docs/sysfix/baseline.txt`) & fallback readiness verified
- [x] Phase 1: `systemd-networkd-wait-online.service` (fixed via `--any --timeout=15` drop-in, dead-man canceled)
- [x] Phase 2: `ztoscoru` (report-only: correct to be off on S8; `ztoscorenetworking` + `cbd` active)
- [x] Phase 3: Bluetooth (fixed via `ztos-bt-addr.service` + `ztos-bt-set-addr`, powered on, discovery `count=2`, dead-man canceled)
- [x] Phase 4: Charging / CPU idle status (report-only; both unplugged and plugged readings captured)
- [x] Phase 5: Display self-refresh (report-only; not supported by driver)
- [x] Phase 6: Speaker diagnosis & quiet playback test (fixed `Output` `Headphones -> Speaker`, dead-man canceled)
- [x] Phase 7: Modem / calls diagnosis (diagnose-only, no test calls)
- [x] Phase 8: `ztfiles` launch-time breakdown (`docs/perf/launch-breakdown.md`; 5 cold + 5 warm, no fix)
