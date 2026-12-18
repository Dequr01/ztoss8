# ztOS on Galaxy S8 (`dreamlte`, SM-G950F) — Status Table

| Subsystem / Phase | Status | Details |
|---|---|---|
| **Boot & Storage** | WORKING | Mainline 7.3+ (`exynos8895-dreamlte.dtb`), `BOOT` (`/dev/sda7`, `DEV_RECOVERY=1` TWRP fallback), `USERDATA` (`/dev/sda28`, 50.6 GiB ext4) |
| **CPU & Thermal** | WORKING | `exynos8895_acpm_dvfs.fw` installed; `policy0` + `policy4` cpufreq active |
| **GPU** | WORKING | Mali-G71 (`panfrost` 1.6.0, `13900000.gpu` devfreq) |
| **Display & UI** | WORKING | `exynosdrm` (`DSI-1`, 1440×2960 @ 60 Hz), `/sys/class/backlight/panel`, `seatd`, `greetd`, **ztMETRO** |
| **Touch** | WORKING | `s6sy761` at `0x48` (`i2c-1`), `99-dreamlte-touch.rules` calibration (needs TWRP -> ztOS boot) |
| **USB & SSH** | WORKING | `10c00000.usb` gadget (`172.16.42.1`), root SSH |
| **ztOSIAL (`Device1`, `Power1`, `Perf1`, `Display1`, `Android1`, `Sleep1`)** | WORKING | `ztos-ial test`: all 17 checks pass (`Sleep1` = `s2idle`) |
| **Haptics1, Lights1** | STUBBED | No vibrator/LED nodes in `dream2lte-mainline` |
| **Sound, Wi-Fi, BT, Video (MFC)** | BLOCKED ON FW | Needs stock SM-G950F `VENDOR` blobs (`calliope_*.bin`, `brcmfmac4361-pcie.*`, `s5p-mfc-v11.fw`) |
| **Sensors1, CallAudio1, Modem1** | SCOPED (L) | Future work after firmware blobs |
