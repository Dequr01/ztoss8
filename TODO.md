# ztOS on Galaxy S8 (`dreamlte`) — Remaining Tasks

## 1. Verify First Full ztOS Boot (Phase 7)
- [ ] Check what is on the phone's screen (ztMETRO UI, console, or TWRP).
- [ ] If USB networking is not up, boot into TWRP (`Vol Up + Bixby + Power`) and inspect logs:
  ```sh
  adb shell 'cat /sys/fs/pstore/pmsg-ramoops-0'
  adb shell 'mkdir -p /mnt/ztos && mount /dev/block/sda28 /mnt/ztos && ls -la /mnt/ztos/var/log/'
  ```
- [ ] Verify `usb_gadget_udc` in [`manifest.toml`](file:///home/defey/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/vendor/ztos/manifest.toml) matches `/sys/class/udc/` on the booted kernel.
- [ ] Write `reports/07-ztos-boot.md`.

---

## 2. Install Samsung Firmware Blobs (Never Commit to Git)
Store extracted blobs in `~/work/ztos-s8/blobs/` (gitignored) and copy to `/usr/lib/firmware/` on `USERDATA` (`/dev/block/sda28`).

- [ ] **CPU/GPU DVFS (`exynos8895_acpm_dvfs.fw`)** — required for full 1690 MHz (A53) / 2314 MHz (Mongoose) / 546 MHz (Mali-G71) clocks:
  ```sh
  # From Samsung S8 kernel source (opensource.samsung.com):
  ~/work/ztos-s8/repos/dream2lte-mainline/tools/get-firmware.sh /path/to/samsung/kernel/source
  # Copy out/firmware/exynos8895_acpm_dvfs.fw -> /usr/lib/firmware/exynos8895_acpm_dvfs.fw
  ```
- [ ] **Video Decoder (`s5p-mfc-v11.fw`)** — from `VENDOR` (`/dev/block/sda19`):
  - Copy `/vendor/firmware/mfc_fw.bin` -> `/usr/lib/firmware/s5p-mfc-v11.fw`
- [ ] **Wi-Fi (`BCM4361`)** — from `VENDOR` (`/vendor/etc/wifi/`):
  - Check exact NVRAM filename on S8 `/vendor/etc/wifi/` and copy to `/usr/lib/firmware/brcm/brcmfmac4361-pcie.{bin,txt,clm_blob}`
- [ ] **Bluetooth (`BCM4361`)** — from `VENDOR`:
  - Copy `.hcd` firmware to `/usr/lib/firmware/brcm/`
- [ ] **Audio (`Calliope`)** — from `VENDOR` (`/vendor/firmware/calliope_*.bin`):
  - Copy to `/usr/lib/firmware/`

---

## 3. Implement ztOSIAL Backends (Phase 8)
See [`reports/08-backend-gaps.md`](file:///home/defey/work/ztos-s8/reports/08-backend-gaps.md) for full details.

- [ ] **Quick (S):** Verify `Display1`, `Power1`, `Perf1`, and `Android1` sysfs paths in [`manifest.toml`](file:///home/defey/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/vendor/ztos/manifest.toml).
- [ ] **Medium (M):** Implement `Sleep1` (`s2idle`), `AudioDevice1` (CS47L93 + MAX98506), `Haptics1`, and `Lights1` in [`dreamlte.py`](file:///home/defey/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/vendor/ztos/ial/dreamlte.py).
- [ ] **Large / Later (L):** `Sensors1`, `CallAudio1`, and `Modem1` (Shannon IPC, last).

---

## 4. Optional (Phase 9)
- [ ] Test ztOS in QEMU (`./installer/ztos emulator`) if needed.
