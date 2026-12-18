# Phase 7: Full ztOS Boot on Galaxy S8 (`dreamlte`) Report

### Summary
- Flashed `ztos-gsi-0.2.3-aarch64.tar.zst` + `samsung-dreamlte` device layer + kernel modules to `USERDATA` (`/dev/block/sda28`) and resized ext4 to full 50.6 GiB.
- Enabled `zboot-usb-gadget.service` on `USERDATA`; ztOS booted to Linux TTY, brought up USB networking (`172.16.42.1`), and `sshd` answered.
- `zerone@172.16.42.1` SSH password (`toor`) returned `Permission denied` (likely because `zboot-firstboot` / `/etc/ztos/user.conf` was not initialized); can be fixed by adding an SSH key or setting password in TWRP.

---

## 1. What Works on Boot
- **Kernel & Initramfs:** Mainline 7.3+ (`exynos8895-dreamlte.dtb`), UFS (`sda28` mounted rw), `s2mm005` Type-C, `max77865` charger.
- **Display:** Boots to Linux TTY console on `DSI-1`.
- **USB Networking & SSH:** `enx025a42000002` (`172.16.42.2/24` <-> `172.16.42.1/24`), `ping 172.16.42.1` succeeds, `sshd` listening on port 22.

---

## 2. Next Steps (see `TODO.md`)
1. Add host SSH public key to `/root/.ssh/authorized_keys` (or `/home/zerone/.ssh/authorized_keys`) via TWRP to unlock passwordless SSH.
2. Inspect `systemctl --failed`, `/dev/dri/`, `/sys/class/backlight/`, and `/dev/input/` over SSH.
3. Extract Samsung firmware blobs from `VENDOR` (`/dev/block/sda19`) and install `exynos8895_acpm_dvfs.fw`.
4. Implement ztOSIAL backends per [`reports/08-backend-gaps.md`](file:///home/defey/work/ztos-s8/reports/08-backend-gaps.md).
