# Phase 6: First On-Device Boot (Kernel-Only) Report

### Summary
- Pre-flight checks passed: TWRP `adb` active, `EFS` (`/dev/block/sda3`) and `BOOT` (`/dev/block/sda7`) backed up and SHA-256 verified.
- Flashed `out/boot-dreamlte.img` to `BOOT` (`/dev/block/sda7`) and verified SHA-256 readback.
- First boot succeeded all the way through kernel init, UFS, `s2mm005`, `max77865`, and `d2l-initramfs`, mounting `/dev/sda28` (`USERDATA`) and cleanly falling back to TWRP when `/sbin/init` was not found.

---

## 1. Boot Attempt 1

- **Image**: `~/work/ztos-s8/out/boot-dreamlte.img` (31,660,032 bytes, `DEV_RECOVERY=1`)
- **Result**: **SUCCESS** (kernel booted to initramfs, mounted `sda28`, fell back to TWRP as expected without a Linux rootfs).
- **Observed in `pmsg-ramoops-0`** (`reports/first-boot-pmsg.log`):
  - `scsi 0:0:0:0: Direct-Access SAMSUNG KLUCG4J1ED-B0C1` (`sda1`..`sda28`)
  - `s2mm005 2-0033: device mode`
  - `max77865-charger 3-0069: source: Type-C, 5000 mV, 3000 mA`
  - `max77865-charger 3-0069: battery at 26.0 C: normal`
  - `d2l-initramfs: root: /dev/sda28`
  - `EXT4-fs (sda28): mounted filesystem ... r/w`
  - `d2l-initramfs: /sbin/init not found on /dev/sda28`
  - `reboot: Restarting system with command 'recovery'`

---

## 2. Rollback Steps (if ever needed)

```sh
adb push ~/work/ztos-s8/backup/BOOT.img /tmp/BOOT.img
adb shell "dd if=/tmp/BOOT.img of=/dev/block/sda7 bs=4096 && sync"
```
