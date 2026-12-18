# ztoss8

Public device layer, audio tuning, USB mode switcher (MTP / SSH / Charge Only), and `ztmetro` enhancements for **ztOS** on the **Samsung Galaxy S8 (`dreamlte` / Exynos 8895)** running mainline Linux (`7.3.0-dream2lte`).

## Repository Contents

- `device-layer/` — ztOSIAL device manifest (`vendor/ztos/manifest.toml`), `dreamlte` vendor backends (`vendor/ztos/ial/dreamlte.py`), and `kernel/exynos8895-dreamlte.dts`.
- `device-scripts/` — USB mode switcher (`ztos-usb-*`, `umtprd.conf`), hardware configurator (`ztos-hw-apply`, `ztos-hw-apply.service`), audio/music (`ztos-soundd`, `ztos-music`), memory/sensorhub/zygote services, and udev rules.
- `ztmetro-src/` — Modularized `ztmetro` compositor, `modemd`, settings, browser, camera, WhatsApp/comm apps, and architecture docs (`AGENTS.md`, `MAP.md`, `HUMAN-TEST.md`).
- `modem-8895/` — Out-of-tree Shannon 355 modem kernel module (`zrn-modem/`), Exynos 8895 PMU/DT sources, and modem bringup scripts.
- `patches/` — `ztmetro-s8-enhancements.patch`, `ztcamera-s8-v4l2.patch`, and `dream2lte-kernel-config.patch`.
- `10-dream2lte-clock.conf`, `51-dream2lte-softvol.conf`, `alsa-restore-override.conf`, `asound.state` — Tuned Madera ALSA / PipeWire / WirePlumber audio configuration.
- `browser-flags/`, `memory/`, `apk-installer/`, `*.desktop` — Mobile browser wrappers/flags, 2 GB swapfile + zswap config, and Waydroid APK auto-installer.
- `reports/`, `TODO.md`, `ZTS8_COMPLETE_PORT_GUIDE.md` — S8 port progress reports, notes, and complete bringup guide.
- `restore-s8.sh` — Clean rootfs image builder for Galaxy S8 (`dreamlte`).

> **Note**: Proprietary Samsung firmware blobs (`blobs/`) and compiled GSI/kernel images (`out/`, `repos/`) are excluded from this repository.
