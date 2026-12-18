# Verification & Permanent Hardware Fixes Summary

## 1. Touchscreen Direct Mapping
- **Rule Artifact:** `/home/defey/work/ztos-s8/99-dreamlte-touch.rules`
- **Deployed to:** `/etc/udev/rules.d/99-dreamlte-touch.rules` on rootfs & live device
- **Configuration:**
  ```udev
  ACTION=="add|change", KERNEL=="event*", ATTRS{name}=="*sec_ts*|*s6sy761*|*stmfts*", ENV{WL_OUTPUT}="DSI-1", ENV{LIBINPUT_CALIBRATION_MATRIX}="0.35156 0 0 0 0.72265 0"
  ```
- **Verification Command:**
  ```bash
  udevadm info -a /dev/input/event* | grep -iE 'name|calibration'
  ```

## 2. Audio Direct-Mapped Timing & Buffering
- **Clock Configuration Artifact:** `/home/defey/work/ztos-s8/10-dream2lte-clock.conf`
  - Deployed to `/etc/pipewire/pipewire.conf.d/10-dream2lte-clock.conf`
- **WirePlumber Buffer Rule Artifact:** `/home/defey/work/ztos-s8/51-dream2lte-softvol.conf`
  - Deployed to `/etc/wireplumber/wireplumber.conf.d/51-dream2lte-softvol.conf`
  - Locks `period-size = 8192`, `period-num = 2` (`buffer-size = 16384`), `format = S16LE`, `rate = 48000`, `session.suspend-timeout-seconds = 0`, `node.pause-on-idle = false`.
- **ALSA Mixer Persistence:** `/home/defey/work/ztos-s8/asound.state`
  - Deployed to `/var/lib/alsa/asound.state`
  - Systemd service drop-in: `/etc/systemd/system/alsa-restore.service.d/override.conf` ensures `/run/lock` is created and loads state cleanly.
- **Verification Result (`/proc/asound/card0/pcm0p/sub0/hw_params`):**
  ```text
  access: MMAP_INTERLEAVED
  format: S16_LE
  subformat: STD
  channels: 2
  rate: 48000 (48000/1)
  period_size: 8192
  buffer_size: 16384
  ```

## 3. Web Browsers & Waydroid Android App Support
- **Chromium Native Wayland Browser:**
  - Installed: `Chromium 158.0.8127.88`
  - Desktop Entry: `/usr/share/applications/chromium.desktop` configured with `--ozone-platform=wayland --enable-features=UseOzonePlatform`.
- **Waydroid Engine:**
  - LineageOS 20 stripped system & vendor image pipeline running via `ztos-waydroid-images`.
  - Android APKs can be directly installed via `waydroid app install <app.apk>`.
