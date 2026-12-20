# S8 (`dreamlte`) System Fix Log

## Phase 0 — Baseline (`docs/sysfix/baseline.txt`)
- Connected over Tailscale (`zerone@100.68.216.16`, machine name `ztos`), `SUDO_NOPASSWD=yes`.
- Kernel: `7.3.0-exynos8895 #10 SMP PREEMPT_DYNAMIC aarch64`.
- Failed units: `1` (`systemd-networkd-wait-online.service`, `2min 315ms` in `systemd-analyze blame`).
- Reboot-fallback readiness: `tailscaled=enabled`, `sshd=enabled`, `NetworkManager=enabled`, active Wi-Fi profile `AUTOCONNECT=yes`. (Note: Tailscale logs an `iptables nf_tables` table `filter` unsupported warning; `tailscaled` left untouched.)
