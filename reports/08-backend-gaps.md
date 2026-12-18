# Phase 8: ztOSIAL Backend Gap List (`samsung-dreamlte`)

### Summary
- Mapped all 13 ztOSIAL interfaces from `starlte` to `dreamlte` (Exynos 8895) kernel support.
- Ranked implementation effort (S/M/L) and recommended a bring-up order with Modem last.

---

## 1. ztOSIAL Interface Gap Table

| Interface | S9 (`starlte`) Backend | S8 (`dreamlte`) Kernel Support | Work Needed | Size |
|---|---|---|---|---|
| `Device1` | Generic (`manifest.toml`) | N/A (metadata) | Already configured in `manifest.toml`. | S |
| `Android1` | Generic (`binderfs`, `gbm`) | Mainline `binderfs` + `memfd` ashmem ioctl patch (`0051`) | Verify `binderfs` config in kernel; generic backend works. | S |
| `Display1` | `starlte.py` (`s9p-panel` + table) | `exynosdrm` DECON-F + `/sys/class/backlight/panel` (0–2916) | Generic `Display` backend with `node = "/sys/class/backlight/panel"`. | S |
| `Power1` | Generic (`max170xx_battery`, `max77705-charger`) | `max17042` FG + `max77865-charger` + `s2mm005-source` | Update sysfs paths in `manifest.toml` (`max77865-charger`, `max170xx_battery` or `max77865_battery`). | S |
| `Perf1` | Generic (`s9p_cpufreq` + `17500000.gpu` + caps) | ACPM DVFS (`exynos8895_acpm_dvfs.fw`), `exynos8895_tmu`, Mali-G71 devfreq | Install `exynos8895_acpm_dvfs.fw`, verify devfreq & thermal sysfs paths in `manifest.toml`. | S |
| `Haptics1` | Generic (`zrn-haptic`) | Not yet in `dream2lte-mainline` | Check motor driver in S8 vendor kernel or stub. | M |
| `Lights1` | Generic (`red:status`, `green:status`, `blue:status`, `white:torch`) | Not yet in `dream2lte-mainline` | Add LED/torch DT nodes or stub. | M |
| `Sleep1` | `starlte.py` (`zrn-sleepd`) | `s2idle` (`echo mem > /sys/power/state`) works in `dream2lte-mainline` | Implement `Sleep` backend using `/sys/power/state` (`s2idle`) + wakealarm. | M |
| `AudioDevice1` | `starlte.py` (`snd-zrn-abox`) | `snd-soc-exynos8895-abox` + `cs47l93` + `max98506` + Calliope firmware | Add Calliope firmware + UCM/amixer `Output` route (`Headphones`/`Speaker`). | M |
| `CallAudio1` | `starlte.py` (`ztoscorenetworkingd`) | Earpiece/mic not wired in `dream2lte-mainline` yet | Stub until modem + earpiece/mic routes are implemented. | L |
| `Sensors1` | `starlte.py` (`ztoscsf-sensord` SSP) | SSP sensor hub not in `dream2lte-mainline` | Port/adapt `ztoscsf` or IIO sensor bridge. | L |
| `Accel1` | `starlte.py` (`/dev/score`) | No SCORE DSP support | Keep stubbed (`Engine = "cpu"`, `Available = false`). | S |
| `Modem1` | `starlte.py` (`ztoscorenetworkingd`) | Shannon 335 modem not in `dream2lte-mainline` | Port Shannon IPC driver + `ztoscorenetworkingd` (last). | L |

---

## 2. Recommended Bring-Up Order

1. **Display1, Power1, Perf1, Android1** (S): Sysfs path verification in `manifest.toml` + `exynos8895_acpm_dvfs.fw`.
2. **Sleep1** (M): Wire `s2idle` power state management.
3. **AudioDevice1** (M): Install Calliope firmware and ALSA UCM/mixer controls for CS47L93 + MAX98506.
4. **Haptics1, Lights1** (M): Add DT/driver support for vibrator and status LEDs.
5. **Sensors1, CallAudio1** (L): Sensor hub and voice call audio routing.
6. **Modem1** (L): Shannon modem IPC (last).
