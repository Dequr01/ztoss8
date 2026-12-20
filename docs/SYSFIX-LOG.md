# S8 (`dreamlte`) System Fix Log

## Phase 0 — Baseline (`docs/sysfix/baseline.txt`)
- Connected over Tailscale (`zerone@100.68.216.16`, machine name `ztos`), `SUDO_NOPASSWD=yes`.
- Kernel: `7.3.0-exynos8895 #10 SMP PREEMPT_DYNAMIC aarch64`.
- Failed units: `1` (`systemd-networkd-wait-online.service`, `2min 315ms` in `systemd-analyze blame`).
- Reboot-fallback readiness: `tailscaled=enabled`, `sshd=enabled`, `NetworkManager=enabled`, active Wi-Fi profile `AUTOCONNECT=yes`. (Note: Tailscale logs an `iptables nf_tables` table `filter` unsupported warning; `tailscaled` left untouched.)

## Phase 1 — `systemd-networkd-wait-online.service` (**FIXED**)
- **Cause**: `systemd-networkd` manages `usb0` (`10-zboot-usb.network`: `172.16.42.1/24`, `DHCPServer=yes`, `ConfigureWithoutCarrier=yes`) and `wlp1s0` (`20-wlan.network`). Under charge-only default (`10-default-charge.conf`), `usb0` stays `no-carrier`, causing `wait-online` to time out after `2min 315ms`.
- **Change**: Added `/etc/systemd/system/systemd-networkd-wait-online.service.d/10-any.conf` (`ExecStart=/usr/lib/systemd/systemd-networkd-wait-online --any --timeout=15`), kept `systemd-networkd` enabled, left `NetworkManager` Wi-Fi config and `10-default-charge.conf` untouched.
- **Dead-man / Rollback**: Armed `ztos-deadman-netwait.timer` (5 min) with `/var/backups/ztos-fix/restore-netwait.20261220-203856.sh` (removes drop-in, reloads systemd, restarts unit).
- **Verification**: Fresh SSH succeeded; `systemctl --failed` shows `0 loaded units listed`; `wait-online` is `active (exited)` (`43ms`); `networkctl list` still shows `usb0` `configured`; dead-man timer stopped cleanly.

## Phase 2 — `ztoscoru` (Report-Only)
- **Finding**: **(a) Correct to be off on S8.** `restore-s8.sh:118,152` intentionally disables `ztoscoru.service` as S9-only.
- **Modem stack**: `ztoscorenetworking.service` is `enabled` and `active (running)` (`/usr/local/sbin/ztoscorenetworkingd`); its `Wants=ztoscorenetworking-modem.service` keeps `cbd` `active (running)`. No changes made.
