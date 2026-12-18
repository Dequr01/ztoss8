# Galaxy S8 (dreamlte) Port & Hardware Persistence Guide

This document preserves the exact hardware status, patch requirements, and root causes across agent sessions.

## 1. System Boot Status
- **Rootfs:** Fully working! Boots into `ztos`, systemd starts, `greetd`, `ztos-iald` (serving Accel1, Android1, AudioDevice1, CallAudio1, Device1, Display1, Haptics1, Lights1, Modem1, Perf1, Power1, Sensors1, Sleep1), D-Bus, and NetworkManager all initialize.
- **Power Off:** Poweroff via `systemd-logind` currently issues `reboot: Power down`, but without proper PSCI/syscon-poweroff cold shutdown handler it causes kernel panic `Attempted to kill init!` and triggers the fallback to TWRP.
- **Rootfs Ext4 Incompatibility Note:** When flashing `rootfs.img`, `mke2fs` MUST be run with `-O ^metadata_csum_seed,^orphan_file`. Furthermore, before running `dd`, `/dev/block/sda28` MUST be unmounted in TWRP (`umount /data /sdcard /tmp/ztos`) to prevent filesystem corruption.

## 2. Touch Screen
- **Hardware:** Samsung Galaxy S8 (`dreamlte`) uses `s6sy761` at `0x48` on `i2c-1` (`hsi2c_23`).
  - Note: S8+ (`dream2lte`) uses STMicroelectronics `stmfts8` at `0x49`.
- **Driver:** `CONFIG_TOUCHSCREEN_S6SY761=y` is compiled into the mainline kernel.
- **DTS Node (`exynos8895-dreamlte.dts`):** Must bind `samsung,s6sy761` at address `0x48` on `hsi2c_23`.
- **Calibration Rule:** `/etc/udev/rules.d/99-dreamlte-touch.rules` with matrix:
  `ACTION=="add|change", KERNEL=="event*", ATTRS{name}=="*s6sy761*", ENV{LIBINPUT_CALIBRATION_MATRIX}="0.35156 0 0 0 0.72265 0"`

## 3. Audio & Sound Subsystem
- **Hardware:** Exynos 8895 ABOX + Cirrus Logic CS47L93 codec (Madera) + Maxim MAX98506 speaker amplifier.
- **Kernel Drivers:** `snd_soc_cs47l92`, `snd_soc_madera`, `snd_soc_dream2lte`, `snd_soc_max98506`, `snd_soc_exynos8895_abox`.
- **Required Blob Files (in `/usr/lib/firmware/`):**
  - `calliope_dram.bin`, `calliope_sram.bin`, `calliope_iva.bin`
  - ABOX parameter blobs: `abox/SoundBoosterParam.bin`, `abox/dsm.bin`, `abox/dsm_tune.bin`, `abox/APBargeIn_AUDIO_SLSI.bin`, `abox/APBiBF_AUDIO_SLSI.bin`, `abox/AP_AUDIO_SLSI.bin`
- **ALSA Configuration:**
  - State file: `/home/defey/work/ztos-s8/asound.state` -> `/var/lib/alsa/asound.state`
  - WirePlumber: `/home/defey/work/ztos-s8/51-dream2lte-softvol.conf` -> `/etc/wireplumber/wireplumber.conf.d/51-dream2lte-softvol.conf`

## 4. Haptics / Vibrator
- **Hardware:** Linear Resonant Actuator (LRA) driven by `pwm-vibrator` via Samsung PWM or `drv2624`.
- **DTS Fix:** `pwm-names = "enable";` required under the vibrator node for `pwm-vibra` driver to bind `devm_pwm_get(&pdev->dev, "enable")`.

## 5. UI Live Theme Reload (`ztmetro`)
- `ztsettings.c`: Send SIGHUP to `ztmetro` via `pkill -HUP ztmetro` (do not use `-x`).
- `ztmetro.c`: In `reload()`, redraw all tiles unconditionally (`if (1)` instead of checking only `server->tiles[i].live`).
