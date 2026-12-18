# Phase 1: ztOS Device Layers and Architecture Report

### Summary
- Studied ztOS device layer architecture, GSI model, ztOSIAL interfaces, and `ztconflo`/`ztos-devices` structure.
- Documented the exact directory and file requirements for phone device layers (`layer.sh`, `packages.txt`, `vendor/ztos/manifest.toml`, overlays, backends).
- Analyzed all 13 ztOSIAL interfaces, their backend implementations on `starlte`, and separated Exynos 9810 specifics from general Exynos/ARM64 logic.

---

## 1. Exact Files a Device Layer Must Contain

In `devices/<codename>/` (or as packaged in a standalone device repository such as `ztos-device-<codename>`):

| File / Directory | Mandatory / Optional | Purpose |
|---|---|---|
| `layer.sh` | Mandatory | Shell script executed inside the build chroot namespace after GSI installation ($R is root). Copies files, installs kernels/modules/firmware, configures services, runs `depmod`. |
| `packages.txt` | Mandatory (can be empty) | List of extra Arch Linux ARM pacman packages required by the phone (e.g. `bluez`, `i2c-tools`). |
| `vendor/ztos/manifest.toml` | Mandatory | The ztOSIAL manifest describing phone metadata (`codename`, `name`, `scale`), kernel/android requirements, and per-interface backend bindings. |
| `vendor/ztos/ial/<codename>.py` | Optional | Custom Python backend module implementing ztOSIAL interfaces where generic backends or simple sysfs mappings are insufficient. |
| `overlay/` | Optional | File tree overlayed onto rootfs (`$R/`) containing udev rules, systemd units, scripts, and device-specific configs. |

---

## 2. ztOSIAL Interfaces & Samsung Starlte Implementations

ztOSIAL (`org.ztos.ial.*`) defines 13 D-Bus hardware abstraction interfaces. Here is how `starlte` maps to them:

| Interface | Type | Starlte Backend | Implementation Details / Driver |
|---|---|---|---|
| `Device1` | Mandatory | Generic (`ztos-iald`) | Provides device metadata (`Codename`, `Model`, `Capabilities`) from `manifest.toml`. |
| `Power1` | Mandatory | Generic | Configured with `max170xx_battery` and `max77705-charger` sysfs paths and current direction (`current_sign = 1`). |
| `Perf1` | Mandatory | Generic | Configured with GPU devfreq node (`17500000.gpu`), Exynos thermal sysfs paths (`s9p_cpufreq`), cluster frequency caps (`caps.policy4`), and CPU hotplug rules. |
| `Display1` | Mandatory | Vendor (`starlte.py`) | Subclasses `generic.Display`. Inspects `/run/ztos-panel-bl` to choose between calibrated brightness curve (`table`) or raw AOR register (`aor`). |
| `Sleep1` | Optional | Vendor (`starlte.py`) | Manages sleep inhibitors (`/run/zrn-sleepd/inhibit/timed-ial-*`) and controls `zrn-sleepd` for Exynos SoC low-power sleep states. |
| `Sensors1` | Optional | Vendor (`starlte.py`) | Interfaces with Samsung SSP sensor hub via `/run/zrn-sensors/light` and control pipe `/run/ztoscsf-sensord.ctl`. |
| `Haptics1` | Optional | Generic | Directs to vibrator device `zrn-haptic` (`/sys/class/timed_output/vibrator` or input force feedback). |
| `Lights1` | Optional | Generic | Directs to sysfs RGB LEDs (`red:status`, `green:status`, `blue:status`) and torch (`white:torch`). |
| `Modem1` | Optional | Vendor (`starlte.py`) | Connects to `ztoscorenetworkingd` status and FIFO control socket (`/run/ztoscorenetworking.ctl`) for Shannon modem (`/dev/umts_ipc0`). |
| `CallAudio1` | Optional | Vendor (`starlte.py`) | Switches voice routing (`earpiece` vs `speaker`) via Shannon modem/ABOX daemon control. |
| `AudioDevice1` | Optional | Vendor (`starlte.py`) | Monitors Samsung ABOX audio DSP and MAX98512 amps via `/sys/module/snd_zrn_abox/parameters`. |
| `Accel1` | Optional | Vendor (`starlte.py`) | Checks for Samsung SCORE vision DSP character device (`/dev/score`). |
| `Android1` | Optional | Generic | Checks `binderfs` and gralloc settings for Waydroid compatibility. |

---

## 3. How ztConflo Adds a New Phone

1. **Registry Entry (`ztos-devices/devices/<codename>/`)**:
   - `device.toml`: Defines metadata, `origin` (`native` or `pmos`), kernel parameters, mkbootimg offsets, boot partition names (`rootfs_target = "userdata"`), and ztMETRO display scaling/rotation.
   - `overlay/`: Custom udev rules, service configurations, audio configs.
   - `packages.txt`: Additional pacman packages.
2. **Build Flow (`python -m ztconflo build <codename> --gsi <version>`):**
   - Fetches / caches the GSI tarball.
   - For `native`: pulls `ztos-kernel-<codename>` and `ztos-vendor-<codename>` or takes `--device-layer <path>`.
   - For `pmos`: builds kernel/initramfs via `pmbootstrap`, generates `/vendor` with generic ztOSIAL backends tuned by `[ial]` in `device.toml`.
   - Assembles `boot.img` and `rootfs.img` ready for flashing.
   - Validates the resulting image against `ztos-ial check`.

---

## 4. What is Exynos 9810 Specific (Must NOT be copied as-is to S8)

| Component | Exynos 9810 (`starlte` / S9) | Exynos 8895 (`dreamlte` / S8) | Impact for Porting |
|---|---|---|---|
| **CPU Cluster & ACPM** | Mongoose M3 + Cortex-A55; ACPM TMU firmware `exynos9810_acpm_tmu.fw` | Mongoose M2 + Cortex-A53; DVFS ACPM firmware `exynos8895_acpm_dvfs.fw` | `s9p_cpufreq` driver, sysfs thermal paths, and M3 frequency caps do not apply. S8 needs 8895 DVFS plugin and DTS. |
| **Audio Subsystem** | Samsung ABOX DSP (`snd-zrn-abox`) + Cirrus Logic MAX98512 stereo speaker amps | Standard Exynos ALSA / Cirrus Logic CS47L93 codec + Maxim MAX98506 mono speaker amp | `snd-zrn-abox` and `AudioDevice1` cannot be used on S8. Audio routes will use standard ALSA/UCM or specific mixer configs. |
| **PMIC & Charger** | Maxim MAX77705 PMIC & charger | Maxim MAX77865 / MAX77833 PMIC & charger | Sysfs nodes for battery/charger differ; `Power1` paths must match S8 kernel power supply nodes (`/sys/class/power_supply/*`). |
| **Touch Controller** | Samsung S6SY761 (`s6sy761`) | STMicroelectronics FTS8 (`stm,fts`) | Input event driver differs; power rail cycling differs. |
| **Modem IPC** | Shannon 335 (`/dev/umts_ipc0`) | Shannon 335 (similar Shannon IPC protocol, but modem firmware and baseband partition differ) | Keep Modem1 stubbed/disabled initially. |
| **Score DSP** | Score v3 (`/dev/score`) | Older / absent score revision | Stub `Accel1`. |
| **Boot Header & Shim** | DTBH format, S9 sboot load offsets | S-Boot accepts DTBH at `0x80080000`, 2 MiB boundary shim needed | Must use `dream2lte-mainline` shim and DTBH structure. |
