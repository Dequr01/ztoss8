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

## Phase 3 — Bluetooth (**FIXED**)
- **Cause**: Firmware `brcm/BCM4347B0.hcd` (`sha256: 343fb252...`, byte-identical to `BCM.hcd` / `bcm4361B0_semco.hcd`, matching `HwPartInform` `semco_sem_r02j_e32_b0`) already loaded (`BCM4361B0 Great E32 ANT1 [Version: 0305.0405]`). However, `hci0` used Broadcom's default address, so kernel marked `MGMT_OP_READ_CONFIG_INFO` `missing=0x2` (`PUBLIC_ADDRESS`) and `bluetoothd` never exposed `/org/bluez/hci0`.
- **Change**: Installed `/usr/local/sbin/ztos-bt-set-addr` and `/etc/systemd/system/ztos-bt-addr.service` (`Before=bluetooth.service`, `WantedBy=multi-user.target`; repo copies in `device-scripts/`). Reads `/mnt/vendor/efs/bluetooth/bt_addr` read-only at runtime via `AF_BLUETOOTH`/`HCI_CHANNEL_CONTROL` `MGMT_OP_SET_PUBLIC_ADDRESS (0x0039)` with random-static fallback in `/var/lib/ztos/bt_addr`. Never prints or stores the address.
- **Dead-man / Rollback**: Armed `ztos-deadman-bt.timer` (5 min) with `/var/backups/ztos-fix/restore-bt.20261220-204041.sh`.
- **Verification**: Fresh SSH succeeded; `ztos-bt-set-addr: hci0 configured (source=efs, status=ok)`; `/org/bluez/hci0` present; `READ_INFO status=0 bd_addr=set powered=True`; 4 s D-Bus `StartDiscovery` found `2` devices (`StopDiscovery` ok); `bluetooth.service` stayed `active`; dead-man timer stopped cleanly. Note: `bluetoothctl` / `btmgmt` / `hciconfig` (`bluez-utils`) are not installed, so `/usr/local/bin/ztos-bt-state` cannot query `bluetoothctl` yet.
