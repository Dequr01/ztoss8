# ztOS on Samsung Galaxy S8 (`dreamlte`, SM-G950F) — Complete Porting & Recovery Guide
## Table of Contents
1. Overview & Architecture
2. Hardware Specifications & S8 vs S8+ Delta
3. Host Environment & Toolchain Setup
4. Repository Layout & Device Layer (`samsung-dreamlte`)
5. Mainline Linux 7.3+ Kernel & Device Tree
6. Boot Chain, Shim, DTBH & TWRP Fallback
7. Firmware Blobs & Extraction (ACPM, MFC, Wi-Fi, BT, Audio)
8. Root Filesystem (`ztos-gsi-0.2.3-aarch64`) & Userspace Bring-Up
9. Display, GPU (`panfrost`) & `ztMETRO` Compositor
10. Touchscreen (`s6sy761`) & Calibration
11. USB Networking (`172.16.42.1`) & SSH Access
12. Audio (`CS47L93` + `MAX98506` + `Calliope`)
13. Wi-Fi (`BCM4361`) & Bluetooth (`hci0`)
14. Waydroid (`binderfs`) & Android Runtime
15. ztOSIAL (`ztos-iald`) Interfaces & Backends
16. Haptics (`pwm-vibrator` / `max77865`) Findings
17. Clean Restore Procedure (`restore-s8.sh`)
18. Partition Table & Safety Rules
19. Known Quirks & Troubleshooting
20. Appendices: Full Configs, DTS, Scripts, and Reports
## 1. Overview & Architecture
ztOS is a mobile Linux distribution built on Arch Linux ARM (`aarch64`) with a custom C Wayland compositor (`ztMETRO` on `wlroots` + OpenGL ES 2), a D-Bus hardware abstraction layer (`ztOSIAL` / `ztos-iald`), and Waydroid for Android app compatibility.
ztOS separates the Generic System Image (GSI) from the per-device hardware layer (`/vendor/ztos/manifest.toml` + Python backends + kernel/DTB/firmware).
Target device: **Samsung Galaxy S8 (SM-G950F, codename `dreamlte`, Exynos 8895)**.
Reference port: **Samsung Galaxy S8+ (`dream2lte`, `dream2lte-mainline`)** on mainline Linux 7.3+.
## 2. Hardware Specifications & S8 vs S8+ Delta
| Component | Galaxy S8+ (`dream2lte`) | Galaxy S8 (`dreamlte`) | Notes |
|---|---|---|---|
| SoC | Exynos 8895 (4x M2 + 4x A53) | Exynos 8895 (4x M2 + 4x A53) | Identical |
| RAM | 4 GB | 4 GB | Identical memory banks |
| Display | 6.2" 1440x2960 (`69x142 mm`) | 5.8" 1440x2960 (`65x134 mm`) | `exynosdrm` `DSI-1` |
| Touch | STM FTS8 (`0x49` on `i2c-1`) | Samsung `s6sy761` (`0x48` on `108e0000.hsi2c`) | Uses mainline `s6sy761.c` |
| Battery | 3500 mAh | 3000 mAh | `max170xx_battery` + `max77865-charger` |
| Audio | `CS47L93` + `MAX98506` | `CS47L93` + `MAX98506` | `Calliope` DSP firmware |
| Wi-Fi / BT | `BCM4361` (PCIe + UART1) | `BCM4361` (PCIe + UART1) | `brcmfmac` + `BCM.hcd` |
| Haptics | `max77865` + PWM | `max77865` (`0x66`) + `pwm@104c0000` ch 1 | `pwm_tout1` (`gpd0-5`), `LDO36` |
## 3. Host Environment & Toolchain Setup
Host OS: Ubuntu 24.04 (`x86_64`) with `aarch64-linux-gnu-gcc`, `dtc`, `python3`, `uidmap`, `libarchive-tools` (`bsdtar`), `mtools`, `qemu-user-static`, `qt6-base-dev-tools` (`uic`), `lz4`, `sshpass`.
Workspace root: `~/work/ztos-s8/` with subdirectories `repos/`, `reports/`, `out/`, `blobs/`, `backup/`, `src/`.
## 4. Repository Layout & Device Layer (`samsung-dreamlte`)
Working branch `dreamlte-port` in `~/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/`:
- `vendor/ztos/manifest.toml`: Device metadata (`Samsung Galaxy S8 (dequr01)`), `Power1`, `Perf1`, `Display1`, `Android1`, `usb_gadget_udc = "10c00000.usb"`.
- `vendor/ztos/ial/dreamlte.py`: `Sleep1` (`s2idle`), plus stubbed `Sensors1`, `Modem1`, `CallAudio1`, `AudioDevice1`, `Accel1`.
- `kernel/exynos8895-dreamlte.dts`: S8 device tree.
## 5. Mainline Linux 7.3+ Kernel & Device Tree
Base commit: `a804c5742bff224d4cb4d25dd383554d598be32b` + 53 patches from `dream2lte-mainline/patches/`.
Additional kernel configs enabled in `config/dream2lte.fragment`: `CONFIG_TOUCHSCREEN_S6SY761=y`, `CONFIG_ANDROID_BINDER_IPC=y`, `CONFIG_ANDROID_BINDERFS=y`, `CONFIG_PWM_SAMSUNG=y`, `CONFIG_INPUT_PWM_VIBRA=y`.
Additional regulator in `drivers/regulator/s2mps17-regulator.c`: `S2MPS17_LDO36` (`0x61`) for `VDD_MOTOR_3P3` (3.3 V).
## 6. Boot Chain, Shim, DTBH & TWRP Fallback
S-Boot loads `boot.img` at `0x80080000` and requires a Samsung DTBH (`dt-4.4.img` extracted from `backup/BOOT.img`).
The `shim` (`DEV_RECOVERY=1`) aligns `Image` to a 2 MiB boundary and presets reboot reason to `recovery` so any crash lands in TWRP.
Embedded `d2l-initramfs` dynamically finds `PARTNAME=USERDATA` (`/dev/sda28`) and switches root to `/sbin/init`.
## 7. Firmware Blobs & Extraction
- `exynos8895_acpm_dvfs.fw`: Extracted from `RECOVERY` (`/dev/sda8`) via `kfw` (`blobs/exynos8895_acpm_dvfs.fw.0`, 23 KB). Unlocks CPU DVFS (455-1690 MHz A53, 741-2314 MHz M2) and Mali-G71 (`panfrost`).
- `s5p-mfc-v11.fw`: Extracted from `SAMFW.COM_SM-G950F_BTU_G950FXXUCDVG4_fac.zip` (`mfc_fw.bin`).
- `calliope_dram.bin`, `calliope_sram.bin`, `calliope_iva.bin`: Audio DSP firmware.
- `brcmfmac4361-pcie.bin` (`bcmdhd_sta.bin_b0`), `brcmfmac4361-pcie.txt` (`nvram.txt_r02j_b0`), `brcmfmac4361-pcie.clm_blob` (`bcmdhd_clm.blob`), `BCM.hcd` (`bcm4361B0_semco.hcd`).
## 8. Root Filesystem & Userspace Bring-Up
Built `ztos-gsi-0.2.3-aarch64.tar.zst` (1.8 GB) via `./installer/ztos build --target gsi`.
Users: `zerone` and `root` (password `3739`), SSH key in `/root/.ssh/authorized_keys`.
Enabled services: `zboot-usb-gadget`, `seatd`, `greetd`, `zrn-passcoded`, `ztos-touchkeyd`, `NetworkManager`, `bluetooth`, `waydroid-container`, `ztos-iald`, `sshd`.
Disabled S9-only `ztoscoru.service` (`0` failed systemd units).
## 9. Display, GPU (`panfrost`) & `ztMETRO`
DRM device: `/dev/dri/card1` (`exynosdrm`, `DSI-1`, `1440x2960 @ 59.986 Hz`, `65x134 mm`).
GPU: Mali-G71 MP20 (`panfrost` 1.6.0, `13900000.gpu` devfreq).
Backlight: `/sys/class/backlight/panel` (`0..2916`).
`greetd` auto-launches `/usr/local/bin/ztmetro` as `zerone` on `vt = 1`.
## 10. Touchscreen (`s6sy761`) & Calibration
Controller: Samsung `s6sy761` at `0x48` on `108e0000.hsi2c` (`i2c-1`), IRQ `gpa1 0` (`IRQ_TYPE_LEVEL_LOW`), rails `tsp_io` (`LDO34`, 1.85 V) & `tsp_avdd` (`LDO35`, 3.3 V).
Raw coordinates span `0..4095 x 0..4095`; `/etc/udev/rules.d/99-dreamlte-touch.rules` applies `LIBINPUT_CALIBRATION_MATRIX="0.35156 0 0 0 0.72265 0"`.
Quirk: Cold boot or TWRP -> ztOS boot initializes `s6sy761` cleanly; warm `reboot` can leave `s6sy761` uninitialized.
## 11. USB Networking & SSH
UDC: `10c00000.usb` (`zboot-usb-gadget.service`).
Phone IP: `172.16.42.1/24`; Host IP: `172.16.42.2/24`.
## 12. Audio (`CS47L93` + `MAX98506` + `Calliope`)
ALSA card 0: `dream2lte` (`Playback multicodec-0`).
Audio routing (`cs47l92` -> `SPKDAT1` -> speaker) saved in `/etc/asound.state` and restored by `dreamlte-audio.service` + WirePlumber.
## 13. Wi-Fi & Bluetooth
Wi-Fi: `wlp1s0` (`BCM4361/3`, PCIe `116a0000.pcie`, `brcmfmac`).
Bluetooth: `hci0` (`BCM4347B0`, `brcm/BCM.hcd`).
## 14. Waydroid (`binderfs`)
`CONFIG_ANDROID_BINDER_IPC=y` and `CONFIG_ANDROID_BINDERFS=y` enabled (`nodev binder` in `/proc/filesystems`).
`waydroid-container.service` active and running.
## 15. ztOSIAL (`ztos-iald`) Interfaces
All 17 `ztos-ial test` checks pass (`Device1`, `Power1`, `Perf1`, `Display1`, `Sleep1`, `Android1`, etc.).
## 16. Haptics (`pwm-vibrator` / `max77865`) Findings
S8 uses `max77865` (`0x66`) + `pwm@104c0000` channel 1 (`pwm_tout1`, `gpd0-5`, `period=48828`), supplied by `LDO36` (`VDD_MOTOR_3P3`, 3.3 V).
`pwmchip0` (`npwm: 5`) is live; `0xBB = 0x82` on `0x66` must be written via kernel `max77865` MFD regmap.
## 17. Clean Restore Procedure (`restore-s8.sh`)
Run `~/work/ztos-s8/restore-s8.sh` to build `~/work/ztos-s8/out/rootfs.img` (6 GB) with all files, blobs, permissions, and services.
In TWRP: `adb shell "umount -l /sdcard 2>/dev/null || true"`, `adb shell "dd of=/dev/block/sda28 bs=4M" < ~/work/ztos-s8/out/rootfs.img`, `adb shell "sync && e2fsck -f -y /dev/block/sda28 && resize2fs /dev/block/sda28"`.
## 18. Partition Table & Safety Rules
- `BOOT`: `/dev/sda7` (40 MiB) — safe to flash with SHA-256 verification.
- `RECOVERY`: `/dev/sda8` (TWRP) — keep intact for recovery.
- `USERDATA`: `/dev/sda28` (50.6 GiB) — ztOS rootfs.
- `EFS` (`/dev/sda3`), `CPEFS` (`/dev/sdd1`) — **NEVER TOUCH**.
## 19. Known Quirks & Troubleshooting
- If touch doesn't respond after a warm reboot, power off completely (`poweroff`) or boot TWRP -> ztOS.
- If SSH times out, press Power to wake the phone from `s2idle`.
## Appendix A: `restore-s8.sh`
```
#!/usr/bin/env bash
set -euo pipefail

# ztOS Galaxy S8 (dreamlte) Clean Restore & Rootfs Builder
# Builds a 6 GB ext4 rootfs.img with proper permissions, firmware blobs,
# device layer, services, and flashes it to USERDATA (/dev/block/sda28) in TWRP.

WORK=/home/defey/work/ztos-s8
GSI="$WORK/repos/ztOS/build/ztos/gsi/ztos-gsi-0.2.3-aarch64.tar.zst"
VENDOR="$WORK/repos/ztOS/devices/samsung-dreamlte/vendor"
MODULES="$WORK/repos/dream2lte-mainline/out/modules/lib/modules"
BLOBS="$WORK/blobs"
IMG="$WORK/out/rootfs.img"
MNT=/tmp/ztos-restore-mnt

echo "=== 1. Creating 6G ext4 image at $IMG ==="
rm -f "$IMG"
truncate -s 6G "$IMG"
mkfs.ext4 -F -L ztos "$IMG"

echo "=== 2. Mounting and extracting GSI ==="
sudo mkdir -p "$MNT"
sudo mount -o loop "$IMG" "$MNT"
trap 'sudo umount "$MNT" 2>/dev/null || true' EXIT

sudo bsdtar -C "$MNT" -xf "$GSI"

echo "=== 3. Installing samsung-dreamlte device layer & modules ==="
sudo cp -a "$VENDOR" "$MNT/"
sudo chown -R 0:0 "$MNT/vendor"
sudo cp -a "$MODULES"/* "$MNT/usr/lib/modules/"

echo "=== 4. Installing Samsung firmware blobs ==="
sudo install -Dm644 "$BLOBS/exynos8895_acpm_dvfs.fw.0" "$MNT/usr/lib/firmware/exynos8895_acpm_dvfs.fw"
sudo install -Dm644 "$BLOBS/mfc_fw.bin" "$MNT/usr/lib/firmware/s5p-mfc-v11.fw"
sudo install -Dm644 "$BLOBS/calliope_dram.bin" "$MNT/usr/lib/firmware/calliope_dram.bin"
sudo install -Dm644 "$BLOBS/calliope_sram.bin" "$MNT/usr/lib/firmware/calliope_sram.bin"
sudo install -Dm644 "$BLOBS/calliope_iva.bin" "$MNT/usr/lib/firmware/calliope_iva.bin"
sudo install -d "$MNT/usr/lib/firmware/brcm"
sudo install -Dm644 "$BLOBS/bcmdhd_sta.bin_b0" "$MNT/usr/lib/firmware/brcm/brcmfmac4361-pcie.bin"
sudo install -Dm644 "$BLOBS/nvram.txt_r02j_b0" "$MNT/usr/lib/firmware/brcm/brcmfmac4361-pcie.txt"
sudo install -Dm644 "$BLOBS/bcmdhd_clm.blob" "$MNT/usr/lib/firmware/brcm/brcmfmac4361-pcie.clm_blob"
sudo install -Dm644 "$BLOBS/bcm4361B0_semco.hcd" "$MNT/usr/lib/firmware/brcm/BCM.hcd"

echo "=== 5. Configuring user, SSH, greetd, udev, and services ==="
sudo mkdir -p "$MNT/etc/ztos" "$MNT/etc/greetd" "$MNT/etc/udev/rules.d" "$MNT/etc/modules-load.d" "$MNT/root/.ssh"
echo "USER=zerone" | sudo tee "$MNT/etc/ztos/user.conf" >/dev/null
printf "panfrost\nbrcmfmac\n" | sudo tee "$MNT/etc/modules-load.d/dreamlte.conf" >/dev/null
echo 'ACTION=="add|change", KERNEL=="event*", ATTRS{name}=="*s6sy761*", ENV{LIBINPUT_CALIBRATION_MATRIX}="0.35156 0 0 0 0.72265 0"' | sudo tee "$MNT/etc/udev/rules.d/99-dreamlte-touch.rules" >/dev/null

sudo tee "$MNT/etc/greetd/config.toml" >/dev/null <<'EOF'
[terminal]
vt = 1

[default_session]
command = "/usr/local/bin/ztmetro"
user = "zerone"

[initial_session]
command = "/usr/local/bin/ztmetro"
user = "zerone"
EOF

if [ -f "$HOME/.ssh/id_ed25519.pub" ]; then
    sudo cp "$HOME/.ssh/id_ed25519.pub" "$MNT/root/.ssh/authorized_keys"
    sudo chmod 700 "$MNT/root/.ssh"
    sudo chmod 600 "$MNT/root/.ssh/authorized_keys"
fi
sudo sed -i 's/^#*PermitRootLogin.*/PermitRootLogin prohibit-password/' "$MNT/etc/ssh/sshd_config"

# Enable required units, disable S9-only ztoscoru
for u in zboot-usb-gadget.service seatd.service greetd.service zrn-passcoded.service ztos-touchkeyd.service NetworkManager.service bluetooth.service; do
    if [ -f "$MNT/etc/systemd/system/$u" ]; then
        sudo ln -sf "/etc/systemd/system/$u" "$MNT/etc/systemd/system/multi-user.target.wants/$u"
    elif [ -f "$MNT/usr/lib/systemd/system/$u" ]; then
        sudo ln -sf "/usr/lib/systemd/system/$u" "$MNT/etc/systemd/system/multi-user.target.wants/$u"
    fi
done
sudo rm -f "$MNT/etc/systemd/system/graphical.target.wants/ztoscoru.service"

# Create zerone user and set passwords via qemu-aarch64-static
if command -v qemu-aarch64-static >/dev/null 2>&1; then
    sudo cp /usr/bin/qemu-aarch64-static "$MNT/usr/bin/"
    sudo chroot "$MNT" /usr/bin/qemu-aarch64-static /bin/bash -c '
        id zerone >/dev/null 2>&1 || useradd -m -G wheel,video,input,audio,render,seat,network -s /bin/bash zerone
        echo "zerone:3739" | chpasswd
        echo "root:3739" | chpasswd
        depmod -a 7.3.0-dream2lte || true
    '
    sudo rm -f "$MNT/usr/bin/qemu-aarch64-static"
fi

sudo umount "$MNT"
trap - EXIT
echo "=== 6. rootfs.img ready: $(ls -lh "$IMG") ==="
echo "To flash in TWRP (with adb devices showing recovery):"
echo "  adb shell 'umount -l /sdcard 2>/dev/null || true'"
echo "  adb shell 'dd of=/dev/block/sda28 bs=4M' < $IMG"
echo "  adb shell 'sync && e2fsck -f -y /dev/block/sda28 && resize2fs /dev/block/sda28'"
```
## Appendix B: `manifest.toml`
```
# ztOSIAL manifest: Samsung Galaxy S8 (SM-G950F, dreamlte), Exynos 8895.
# Stubbed skeleton for Phase 4; backends marked TODO.

[device]
codename = "samsung-dreamlte"
name = "Samsung Galaxy S8 (dequr01)"
form_factor = "phone"
scale = 2.5

[gsi]
min = "0.2.0"

[ial.Power1]
backend = "generic"
battery = "/sys/class/power_supply/max170xx_battery"
charger = "/sys/class/power_supply/max77865-charger"
current_sign = 1
current_node = "/sys/class/power_supply/max170xx_battery/current_now"

[ial.Perf1]
backend = "generic"
# TODO: Verify Exynos 8895 GPU devfreq node and thermal paths
gpu_devfreq = "/sys/class/devfreq/13900000.mali"
thermal_unit = "celsius"
thermal_marks = [70, 76, 82]

[ial.Display1]
backend = "generic"
node = "/sys/class/backlight/panel"

[ial.Sleep1]
backend = "vendor"
module = "/vendor/ztos/ial/dreamlte.py"

[ial.Sensors1]
backend = "vendor"
module = "/vendor/ztos/ial/dreamlte.py"

[ial.Haptics1]
backend = "generic"
# TODO: Verify haptics device on dreamlte

[ial.Lights1]
backend = "generic"
# TODO: Verify LED sysfs nodes on dreamlte

[ial.Modem1]
backend = "vendor"
module = "/vendor/ztos/ial/dreamlte.py"

[ial.CallAudio1]
backend = "vendor"
module = "/vendor/ztos/ial/dreamlte.py"

[ial.AudioDevice1]
backend = "vendor"
module = "/vendor/ztos/ial/dreamlte.py"

[ial.Accel1]
backend = "vendor"
module = "/vendor/ztos/ial/dreamlte.py"

[ial.Android1]
backend = "generic"

[android]
binder = "binderfs"
gralloc = "gbm"
memory_budget_mb = 1600

[boot]
# TODO: Verify DWC3 UDC address on Exynos 8895
usb_gadget_udc = "15400000.dwc3"
```
## Appendix C: `dreamlte.py`
```
"""ztOSIAL backend stubs for Samsung Galaxy S8 (dreamlte, Exynos 8895).
All vendor-specific interfaces are stubbed with TODOs for Phase 8.
"""

from ztos_ial.backends import Backend, NotSupported


class Sleep(Backend):
    interface = 'Sleep1'

    def available(self):
        return True

    def props(self):
        return {'Method': 's2idle', 'Enabled': True, 'State': 'awake', 'Inhibitors': []}

    def m_SetEnabled(self, enabled):
        pass  # s2idle is always available


class Sensors(Backend):
    interface = 'Sensors1'

    def available(self):
        return False  # TODO: Implement sensor hub / IIO sensors

    def props(self):
        return {'Available': []}


class Modem(Backend):
    interface = 'Modem1'

    def available(self):
        return False  # TODO: Implement Shannon modem support (last priority)

    def props(self):
        return {'Present': False, 'Powered': False, 'SimState': 'absent', 'Operator': '',
                'Signal': 0, 'Technology': '', 'Registration': 'none',
                'DataEnabled': False, 'DataConnected': False, 'CallState': 'idle', 'CallNumber': ''}


class CallAudio(Backend):
    interface = 'CallAudio1'

    def available(self):
        return False  # TODO: Implement voice call audio routing

    def props(self):
        return {'Route': 'earpiece', 'Routes': ['earpiece', 'speaker'], 'Muted': False}


class AudioDevice(Backend):
    interface = 'AudioDevice1'

    def available(self):
        return False  # TODO: Implement CS47L93 / MAX98506 / ABOX status

    def props(self):
        return {'SpeakerProtection': False, 'Calibrated': False, 'AmpHealthy': True, 'Details': {}}


class Accel(Backend):
    interface = 'Accel1'

    def available(self):
        return False  # TODO: No SCORE DSP on S8

    def props(self):
        return {'Engine': 'cpu', 'Available': False, 'DevicePath': ''}
```
## Appendix D: `exynos8895-dreamlte.dts`
```
// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
/*
 * Samsung Galaxy S8+ (dream2lte/SM-G955F) device tree source
 *
 * Based on exynos8895-dreamlte.dts,
 * Copyright (c) 2024, Ivaylo Ivanov <ivo.ivanov.ivanov1@gmail.com>
 */

/dts-v1/;
#include "exynos8895.dtsi"
#include <dt-bindings/gpio/gpio.h>
#include <dt-bindings/input/input.h>
#include <dt-bindings/interrupt-controller/irq.h>
#include <dt-bindings/soc/samsung,exynos-usi.h>

/ {
	model = "Samsung Galaxy S8 (SM-G950F)";
	compatible = "samsung,dreamlte", "samsung,exynos8895";
	chassis-type = "handset";

	aliases {
		mmc0 = &mmc;
	};

	chosen {
		#address-cells = <2>;
		#size-cells = <1>;
		ranges;

		/*
		 * Filled in by the boot shim with S-Boot's androidboot.mode
		 * ("charger" when plugging in a cable powered the phone on),
		 * or "none". 32 characters of room.
		 */
		dream2lte,sboot-mode = "@D2L-SBOOT-MODE@@@@@@@@@@@@@@@@@";

		framebuffer: framebuffer@cc000000 {
			compatible = "simple-framebuffer";
			reg = <0 0xcc000000 (1440 * 2960 * 4)>;
			width = <1440>;
			height = <2960>;
			stride = <(1440 * 4)>;
			format = "a8r8g8b8";
		};
	};

	memory@80000000 {
		device_type = "memory";
		reg = <0x0 0x80000000 0x3c800000>,
		      <0x0 0xc0000000 0x40000000>,
		      <0x8 0x80000000 0x80000000>;
	};

	reserved-memory {
		#address-cells = <2>;
		#size-cells = <1>;
		ranges;

		/*
		 * Same location and layout as the "log_pstore" item of the
		 * vendor kernel's exynos-snapshot, so the console log can be
		 * read back from the vendor kernel (and TWRP) as pmsg-ramoops-0.
		 */
		ramoops@92000000 {
			compatible = "ramoops";
			reg = <0 0x92000000 0x8000>;
			record-size = <0x4000>;
			console-size = <0x4000>;
		};

		tima@b1000000 {
			reg = <0 0xb1000000 0x200000>;
			no-map;
		};

		seclog@c0000000 {
			reg = <0 0xc0000000 0x10000>;
			no-map;
		};

		cont_splash_mem: framebuffer@cc000000 {
			reg = <0 0xcc000000 (1440 * 2960 * 4)>;
			no-map;
		};

		/*
		 * Carve-outs of the vendor firmware, some of them are protected
		 * by the secure world. Any access from Linux faults.
		 */
		secure_camera@d0000000 {
			reg = <0 0xd0000000 0x1400000>;
			no-map;
		};

		video_stream@e3c00000 {
			reg = <0 0xe3c00000 0x3800000>;
			no-map;
		};

		tui@e7400000 {
			reg = <0 0xe7400000 0x3400000>;
			no-map;
		};

		abox@ea800000 {
			reg = <0 0xea800000 0x400000>;
			no-map;
		};

		crypto@f3400000 {
			reg = <0 0xf3400000 0x1800000>;
			no-map;
		};

		modem_if@f4c00000 {
			reg = <0 0xf4c00000 0x9000000>;
			no-map;
		};

		cp_ram_logging@fdc00000 {
			reg = <0 0xfdc00000 0x2000000>;
			no-map;
		};

		gnss_if@ffc00000 {
			reg = <0 0xffc00000 0x400000>;
			no-map;
		};
	};

	sound {
		compatible = "samsung,dream2lte-audio";
		samsung,cpu = <&abox>;
		samsung,codec = <&codec>;
		samsung,speaker-amp = <&speaker_amp>;
	};

	sd_vmmc: regulator-sd-vmmc {
		compatible = "regulator-fixed";
		regulator-name = "sd-vmmc";
		regulator-min-microvolt = <2800000>;
		regulator-max-microvolt = <2800000>;
		gpio = <&gpb1 1 GPIO_ACTIVE_HIGH>;
		enable-active-high;
		pinctrl-names = "default";
		pinctrl-0 = <&sd2_pwr>;
	};

	ufs_vcc: regulator-ufs-vcc {
		compatible = "regulator-fixed";
		regulator-name = "ufs-vcc";
		gpio = <&gpg0 0 GPIO_ACTIVE_HIGH>;
		enable-active-high;
		regulator-boot-on;
		regulator-always-on;
	};

	wlan_pwr: regulator-wlan {
		compatible = "regulator-fixed";
		regulator-name = "wlan-en";
		regulator-min-microvolt = <3300000>;
		regulator-max-microvolt = <3300000>;
		gpio = <&gpj1 3 GPIO_ACTIVE_HIGH>;
		enable-active-high;
		/* the vendor driver waits this long after WLAN_REG_ON */
		startup-delay-us = <200000>;
		pinctrl-names = "default";
		pinctrl-0 = <&wlan_en>;
	};

	gpio-keys {
		compatible = "gpio-keys";

		pinctrl-0 = <&key_power &key_voldown &key_volup &key_wink>;
		pinctrl-names = "default";

		power-key {
			label = "Power";
			linux,code = <KEY_POWER>;
			gpios = <&gpa2 4 GPIO_ACTIVE_LOW>;
			wakeup-source;
		};

		voldown-key {
			label = "Volume Down";
			linux,code = <KEY_VOLUMEDOWN>;
			gpios = <&gpa0 4 GPIO_ACTIVE_LOW>;
		};

		volup-key {
			label = "Volume Up";
			linux,code = <KEY_VOLUMEUP>;
			gpios = <&gpa0 3 GPIO_ACTIVE_LOW>;
		};

		/* Typically used for Bixby. Map it as a camera button for now */
		wink-key {
			label = "Camera";
			linux,code = <KEY_CAMERA>;
			gpios = <&gpa0 6 GPIO_ACTIVE_LOW>;
			wakeup-source;
		};
	};

	battery: battery {
		compatible = "simple-battery";
		device-chemistry = "lithium-ion";
		charge-full-design-microamp-hours = <3000000>;
		/* vendor max_charging_current, reached with USB PD or Type-C 3 A */
		constant-charge-current-max-microamp = <2500000>;
		constant-charge-voltage-max-microvolt = <4350000>;
		charge-term-current-microamp = <150000>;
	};

	/* NTC thermistors read by the AP ADC, values from the vendor kernel */
	battery_temp: thermal-sensor-battery {
		compatible = "generic-adc-thermal";
		#thermal-sensor-cells = <0>;
		io-channels = <&adc 4>;
		io-channel-names = "sensor-channel";
		temperature-lookup-table = <
			(-20000) 3686 (-15000) 3575 (-10000) 3445 (-5000) 3293
			0 3122 5000 2932 10000 2726 15000 2512
			20000 2291 25000 2048 30000 1811 35000 1586
			40000 1378 45000 1189 50000 1021 55000 887
			60000 769 65000 655 70000 558 75000 474
			80000 404 85000 345 90000 294>;
	};

	/* next to the charger */
	charger_temp: thermal-sensor-charger {
		compatible = "generic-adc-thermal";
		#thermal-sensor-cells = <0>;
		io-channels = <&adc 3>;
		io-channel-names = "sensor-channel";
		temperature-lookup-table = <
			(-20000) 3686 (-15000) 3575 (-10000) 3445 (-5000) 3293
			0 3122 5000 2932 10000 2726 15000 2512
			20000 2291 25000 2048 30000 1811 35000 1586
			40000 1378 45000 1189 50000 1021 55000 887
			60000 769 65000 655 70000 558 75000 474
			80000 404 85000 345 90000 294>;
	};

	/* at the USB connector */
	usb_temp: thermal-sensor-usb {
		compatible = "generic-adc-thermal";
		#thermal-sensor-cells = <0>;
		io-channels = <&adc 1>;
		io-channel-names = "sensor-channel";
		temperature-lookup-table = <
			(-20000) 3686 (-15000) 3575 (-10000) 3445 (-5000) 3293
			0 3122 5000 2932 10000 2726 15000 2512
			20000 2291 25000 2048 30000 1811 35000 1586
			40000 1378 45000 1189 50000 1021 55000 887
			60000 769 65000 655 70000 558 75000 474
			80000 404 85000 345 90000 294>;
	};

	thermal-zones {
		battery-thermal {
			polling-delay-passive = <0>;
			polling-delay = <10000>;
			thermal-sensors = <&battery_temp>;

			trips {
				battery-crit {
					temperature = <75000>;
					hysteresis = <0>;
					type = "critical";
				};
			};
		};

		charger-thermal {
			polling-delay-passive = <0>;
			polling-delay = <10000>;
			thermal-sensors = <&charger_temp>;

			trips {
				charger-crit {
					temperature = <90000>;
					hysteresis = <0>;
					type = "critical";
				};
			};
		};

		usb-thermal {
			polling-delay-passive = <0>;
			polling-delay = <10000>;
			thermal-sensors = <&usb_temp>;

			trips {
				usb-crit {
					temperature = <90000>;
					hysteresis = <0>;
					type = "critical";
				};
			};
		};
	};
};

&abox {
	status = "okay";
};

&adc {
	status = "okay";
};

&decon {
	width-mm = <65>;
	height-mm = <134>;
	status = "okay";
};

/* microSD. No UHS yet, the card stays at 3.3 V signalling. */
&mmc {
	pinctrl-0 = <&sd2_clk &sd2_cmd &sd2_bus1 &sd2_bus4 &sd2_cd>;
	pinctrl-names = "default";

	bus-width = <4>;
	cap-sd-highspeed;
	card-detect-delay = <200>;
	cd-gpios = <&gpa1 5 GPIO_ACTIVE_LOW>;
	clock-frequency = <800000000>;
	disable-wp;
	vmmc-supply = <&sd_vmmc>;
	vqmmc-supply = <&sd_vqmmc>;

	samsung,dw-mshc-ciu-div = <3>;
	samsung,dw-mshc-ddr-timing = <1 2>;
	samsung,dw-mshc-sdr-timing = <0 2>;

	status = "okay";
};

&hsi2c_23 {
	status = "okay";

	touchscreen@48 {
		compatible = "samsung,s6sy761";
		reg = <0x48>;

		interrupt-parent = <&gpa1>;
		interrupts = <0 IRQ_TYPE_LEVEL_LOW>;

		pinctrl-0 = <&ts_int>;
		pinctrl-names = "default";

		touchscreen-size-x = <1440>;
		touchscreen-size-y = <2960>;

		avdd-supply = <&tsp_avdd>;
		vdd-supply = <&tsp_io>;
	};
};

&hsi2c_32 {
	status = "okay";

	fuel-gauge@36 {
		compatible = "maxim,max17050";
		reg = <0x36>;
		maxim,rsns-microohm = <10000>;
		power-supplies = <&charger>;
	};

	charger: charger@69 {
		compatible = "maxim,max77865-charger";
		reg = <0x69>;
		monitored-battery = <&battery>;

		otg_vbus: usb-otg-vbus {
			regulator-name = "usb_otg_vbus";
			regulator-min-microvolt = <5000000>;
			regulator-max-microvolt = <5000000>;
		};
	};
};

&oscclk {
	clock-frequency = <26000000>;
};

&pcie_wifi0 {
	reset-gpios = <&gpj1 2 GPIO_ACTIVE_LOW>;
	vpcie3v3-supply = <&wlan_pwr>;
	pinctrl-names = "default";
	pinctrl-0 = <&pcie0_clkreq &pcie0_perst>;

	status = "okay";
};

&pinctrl_alive {
	sd2_cd: sd2-cd-pins {
		samsung,pins = "gpa1-5";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_UP>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV4>;
	};

	pmic_irq: pmic-irq-pins {
		samsung,pins = "gpa3-6";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_UP>;
	};

	usbpd_irq: usbpd-irq-pins {
		samsung,pins = "gpa1-7";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_UP>;
	};

	key_power: key-power-pins {
		samsung,pins = "gpa2-4";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV1>;
	};

	key_voldown: key-voldown-pins {
		samsung,pins = "gpa0-4";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV1>;
	};

	key_volup: key-volup-pins {
		samsung,pins = "gpa0-3";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV1>;
	};

	ts_int: ts-int-pins {
		samsung,pins = "gpa1-0";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV1>;
	};

	key_wink: key-wink-pins {
		samsung,pins = "gpa0-6";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV1>;
	};
};

&serial_1 {
	pinctrl-0 = <&uart1_bus &bt_hostwake &bt_btwake &bt_en>;

	status = "okay";

	bluetooth {
		compatible = "brcm,bcm4361-bt";
		shutdown-gpios = <&gpj1 7 GPIO_ACTIVE_HIGH>;
		device-wakeup-gpios = <&gpj1 4 GPIO_ACTIVE_HIGH>;
		host-wakeup-gpios = <&gpa2 3 GPIO_ACTIVE_HIGH>;
		max-speed = <3000000>;
	};
};

&spi_3 {
	cs-gpios = <&gpd1 6 GPIO_ACTIVE_LOW>;
	pinctrl-0 = <&spi3_bus &spi3_cs>;

	status = "okay";

	codec: audio-codec@0 {
		compatible = "cirrus,cs47l93";
		reg = <0>;
		spi-max-frequency = <25000000>;

		interrupt-parent = <&gpa2>;
		interrupts = <6 IRQ_TYPE_LEVEL_LOW>;
		interrupt-controller;
		#interrupt-cells = <2>;
		gpio-controller;
		#gpio-cells = <2>;
		#sound-dai-cells = <1>;

		pinctrl-0 = <&codec_pins>;
		pinctrl-names = "default";

		reset-gpios = <&gpe7 0 GPIO_ACTIVE_LOW>;

		/* MCLK1: 26 MHz from the SoC's XCLKOUT, the FLL1 reference */
		clocks = <&pmu_system_controller 0>;
		clock-names = "mclk1";
		assigned-clocks = <&pmu_system_controller 0>;
		assigned-clock-parents = <&oscclk>;

		AVDD-supply = <&codec_vdd_1v8>;
		DBVDD1-supply = <&codec_vdd_1v8>;
		CPVDD1-supply = <&codec_vdd_1v8>;
		CPVDD2-supply = <&codec_vdd_1v2>;
		DCVDD-supply = <&codec_vdd_1v2>;

		cirrus,inmode = <0 2 2 0 2 2 0 0>;
		cirrus,out-mono = <0 0 0 1 0 0>;

		controller-data {
			samsung,spi-feedback-delay = <1>;
		};

		codec_pins: pin-settings {
			aif1-pins {
				groups = "aif1";
				function = "aif1";
				bias-bus-hold;
			};

			pdmspk1-pins {
				groups = "pdmspk1";
				function = "pdmspk1";
			};

			aif3-pins {
				groups = "aif3";
				function = "aif3";
				bias-bus-hold;
			};
		};
	};
};

&usi1 {
	samsung,mode = <USI_MODE_SPI>;

	status = "okay";
};

&usi12 {
	samsung,mode = <USI_MODE_I2C0_1>;

	status = "okay";
};

&hsi2c_30 {
	clock-frequency = <400000>;

	status = "okay";

	typec@33 {
		compatible = "samsung,s2mm005";
		reg = <0x33>;
		interrupt-parent = <&gpa1>;
		interrupts = <7 IRQ_TYPE_EDGE_FALLING>;
		pinctrl-0 = <&usbpd_irq>;
		pinctrl-names = "default";
		vbus-supply = <&otg_vbus>;

		connector {
			compatible = "usb-c-connector";
			label = "USB-C";
			data-role = "dual";
			power-role = "dual";

			ports {
				#address-cells = <1>;
				#size-cells = <0>;

				port@0 {
					reg = <0>;

					usbc_hs: endpoint {
						remote-endpoint = <&dwc3_hs>;
					};
				};
			};
		};
	};
};

&usi3 {
	samsung,mode = <USI_MODE_I2C>;

	status = "okay";
};

&hsi2c_11 {
	status = "okay";

	speaker_amp: audio-amplifier@31 {
		compatible = "maxim,max98506";
		reg = <0x31>;
		#sound-dai-cells = <0>;
	};
};

&usi9 {
	samsung,mode = <USI_MODE_I2C0_1>;

	status = "okay";
};

&usi13 {
	samsung,mode = <USI_MODE_I2C1>;

	status = "okay";
};

&usbdrd {
	status = "okay";
};

&usbdrd_dwc3 {
	dr_mode = "otg";
	maximum-speed = "super-speed";
	usb-role-switch;
	role-switch-default-mode = "peripheral";

	port {
		dwc3_hs: endpoint {
			remote-endpoint = <&usbc_hs>;
		};
	};
};

&usbdrd_phy {
	/* plug orientation from the Type-C controller (low: flipped) */
	orientation-gpios = <&gpi1 7 GPIO_ACTIVE_LOW>;
	pinctrl-names = "default";
	pinctrl-0 = <&usb_orientation>;

	status = "okay";
};

&acpm_pmic {
	status = "okay";

	pmic@1 {
		compatible = "samsung,s2mps17-pmic";
		reg = <0x1>;

		regulators {
			sd_vqmmc: LDO2 {
				regulator-name = "sd-vqmmc";
				regulator-min-microvolt = <1800000>;
				regulator-max-microvolt = <3300000>;
			};

			codec_vdd_1v8: LDO32 {
				regulator-name = "codec_1.8v";
				regulator-min-microvolt = <1800000>;
				regulator-max-microvolt = <1800000>;
				regulator-boot-on;
			};

			codec_vdd_1v2: LDO33 {
				regulator-name = "codec_1.2v";
				regulator-min-microvolt = <1200000>;
				regulator-max-microvolt = <1200000>;
				regulator-enable-ramp-delay = <5000>;
			};

			tsp_io: LDO34 {
				regulator-name = "tsp_io";
				regulator-min-microvolt = <1850000>;
				regulator-max-microvolt = <1850000>;
			};

			ldo36_reg: LDO36 {
				regulator-name = "VDD_MOTOR_3P3";
				regulator-min-microvolt = <3300000>;
				regulator-max-microvolt = <3300000>;
				regulator-always-on;
			};

			tsp_avdd: LDO35 {
				regulator-name = "tsp_avdd";
				regulator-min-microvolt = <3300000>;
				regulator-max-microvolt = <3300000>;
			};
		};
	};

	rtc@2 {
		compatible = "samsung,s2mps17-rtc";
		reg = <0x2>;
		/* the PMIC interrupt line; only the RTC alarm is unmasked */
		interrupts-extended = <&gpa3 6 IRQ_TYPE_LEVEL_LOW>;
		pinctrl-names = "default";
		pinctrl-0 = <&pmic_irq>;
		wakeup-source;
	};
};

&ufs {
	vcc-supply = <&ufs_vcc>;
	vcc-fixed-regulator;

	status = "okay";
};

&ufs_phy {
	status = "okay";
};

&pmu_system_controller {
	reboot: syscon-reboot {
		compatible = "syscon-reboot";
		offset = <0x400>; /* SWRESET */
		mask = <0x1>;
		value = <0x1>;
	};

	poweroff: syscon-poweroff {
		compatible = "syscon-poweroff";
		offset = <0x330c>; /* PS_HOLD_CONTROL */
		mask = <0x100>;
		value = <0x0>;
	};

	/* S-Boot reads the reboot reason from INFORM3 */
	reboot-mode {
		compatible = "syscon-reboot-mode";
		offset = <0x80c>;
		mode-normal = <0x12345670>;
		mode-bootloader = <0x1234567d>;
		mode-download = <0x12345671>;
		mode-recovery = <0x12345674>;
	};
};

&pinctrl_fsys0 {
	usb_orientation: usb-orientation-pins {
		samsung,pins = "gpi1-7";
		samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_UP>;
	};
};

&pinctrl_fsys1 {
	pcie0_clkreq: pcie0-clkreq-pins {
		samsung,pins = "gpj1-0";
		samsung,pin-function = <EXYNOS_PIN_FUNC_2>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_UP>;
		samsung,pin-drv = <3>;
	};

	pcie0_perst: pcie0-perst-pins {
		samsung,pins = "gpj1-2";
		samsung,pin-function = <EXYNOS_PIN_FUNC_OUTPUT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <3>;
	};

	wlan_en: wlan-en-pins {
		samsung,pins = "gpj1-3";
		samsung,pin-function = <EXYNOS_PIN_FUNC_OUTPUT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <3>;
	};
};

&pinctrl_peric0 {
	sd2_pwr: sd2-pwr-pins {
		samsung,pins = "gpb1-1";
		samsung,pin-function = <EXYNOS_PIN_FUNC_OUTPUT>;
		samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
		samsung,pin-drv = <EXYNOS7_PIN_DRV_LV4>;
	};
};

&pinctrl_peric0 {
	pwm_tout1: pwm-tout1 {
		samsung,pins = "gpd0-5";
		samsung,pin-function = <2>;
		samsung,pin-pud = <1>;
		samsung,pin-drv = <0>;
	};
};

&soc {
	pwm: pwm@104c0000 {
		compatible = "samsung,exynos4210-pwm";
		reg = <0x104c0000 0x1000>;
		clocks = <&cmu_peric0 CLK_GOUT_PERIC0_PWM_I_PCLK_S0>;
		clock-names = "timers";
		#pwm-cells = <3>;
		samsung,pwm-outputs = <1>;
		status = "okay";
	};
};

/ {
	vibrator {
		compatible = "pwm-vibrator";
		pwms = <&pwm 1 48828 0>;
		vcc-supply = <&ldo36_reg>;
		pinctrl-names = "default";
		pinctrl-0 = <&pwm_tout1>;
	};
};
```
## Appendix E: `TODO.md`
```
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
```

## Appendix Report: `00-env.md`
```
# Phase 0: Workspace & Environment Report

### Summary
- Workspace initialized at `~/work/ztos-s8/` with all 7 repositories cloned.
- Cross-compiler toolchain, python3, dtc, and static aarch64 busybox verified.
- QEMU and system mkbootimg are not installed at system level (mkbootimg Python tool is bundled in repos; qemu-user-static/qemu-system-aarch64 can be installed via apt if needed).

---

## 1. Cloned Repositories

| Repository | Path | Status |
|---|---|---|
| ztOS | `~/work/ztos-s8/repos/ztOS` | Cloned |
| dream2lte-mainline | `~/work/ztos-s8/repos/dream2lte-mainline` | Cloned |
| armtix-on-s8plus | `~/work/ztos-s8/repos/armtix-on-s8plus` | Cloned |
| ztos-ial | `~/work/ztos-s8/repos/ztos-ial` | Cloned |
| ztconflo | `~/work/ztos-s8/repos/ztconflo` | Cloned |
| ztos-devices | `~/work/ztos-s8/repos/ztos-devices` | Cloned |
| ztos-device-samsung-starlte | `~/work/ztos-s8/repos/ztos-device-samsung-starlte` | Cloned |

---

## 2. Host Toolchain & Tool Check

| Tool | Status | Details / Path |
|---|---|---|
| aarch64 cross-compiler | INSTALLED | `/usr/bin/aarch64-linux-gnu-gcc` (Ubuntu 13.3.0) |
| Device tree compiler (`dtc`) | INSTALLED | `/usr/bin/dtc` (Version 1.7.0) |
| Python 3 | INSTALLED | `/usr/bin/python3` (Python 3.12.3) |
| mkbootimg | REPO BUNDLED / SYSTEM MISSING | Available at `repos/dream2lte-mainline/tools/mkbootimg.py`. (System package `mkbootimg` available in apt) |
| Static aarch64 busybox | REPO BUNDLED / HOST X86_64 ONLY | Host `/usr/bin/busybox` is x86_64. Static ARM aarch64 binary available at `repos/armtix-on-s8plus/rootfs/overlay/usr/local/sbin/busybox` |
| qemu-user-static | NOT INSTALLED | Package `qemu-user-static` available in apt |
| qemu-system-aarch64 | NOT INSTALLED | Package `qemu-system-arm` available in apt |

---

## 3. Directory Layout
```
/home/defey/work/ztos-s8/
├── blobs/ (.gitignore created)
├── out/
├── reports/
│   └── 00-env.md
└── repos/
    ├── armtix-on-s8plus/
    ├── dream2lte-mainline/
    ├── ztconflo/
    ├── ztOS/
    ├── ztos-devices/
    ├── ztos-device-samsung-starlte/
    └── ztos-ial/
```
```
## Appendix Report: `01-ztos-device-layer.md`
```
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
```
## Appendix Report: `02-dream2lte-mainline.md`
```
# Phase 2: `dream2lte-mainline` (S8+ Mainline Port) Report

### Summary
- Analyzed `dream2lte-mainline` (base commit `a804c5742bff224d4cb4d25dd383554d598be32b`, 53 patches), `build.sh`, `shim/`, `initramfs/`, and `tools/`.
- Grouped all 53 patches by subsystem and classified each as shared (Exynos 8895 / S8+S8+) or S8+ (`dream2lte`) specific.
- Documented the exact build pipeline and Samsung firmware blob extraction steps.

---

## 1. Patch List Grouped by Subsystem

### Core SoC, Storage, & Peripherals (Shared with S8)
| Patch | Summary | S8+ Specific? |
|---|---|---|
| `0001` | Exynos8895 UFS host/PHY support & `dream2lte` DTS base | Partially (DTS is `dream2lte`, UFS/PHY is shared) |
| `0002` | Exynos8895 USB DRD PHY, DWC3 glue, USB gadget | Partially (DTS is `dream2lte`, PHY/DWC3 is shared) |
| `0043` | `phy-samsung-exynos5-usbdrd`: Exynos8895 SuperSpeed | Shared |
| `0044` | `usb-dwc3-exynos`: Exynos8895 link PHY reset | Shared |
| `0045` | `scsi-ufs-exynos`: ungate clocks after power mode | Shared |
| `0049` | Exynos8895 USB 3 reference clock | Shared |
| `0012` | `dream2lte` microSD reduced speed | `dream2lte` DTS |
| `0052` | `dw_mmc-exynos`: Exynos8895 extended data timeout | Shared |
| `0053` | `dream2lte` microSD in high-speed mode | `dream2lte` DTS |

### Power, PMIC, Charger, CPU Idle & Thermal (Shared with S8)
| Patch | Summary | S8+ Specific? |
|---|---|---|
| `0003` | SPEEDY bus, S2MPS17 touch LDOs, FTS8 touchscreen | Partially (DTS is `dream2lte`, drivers shared) |
| `0004` | S2MPS17 RTC driver | Shared |
| `0048` | S2MPS17 RTC alarm support | Shared |
| `0005` | MAX77865 charger state, MUIC USB routing, PS_HOLD | Shared |
| `0006` | Exynos8895 ACPM DVFS, cpufreq, TMU thermal | Shared |
| `0009` | Exynos8895 PMIC access through ACPM, APM stop on reset | Shared |
| `0011` | Exynos8895 CPU idle core power-down | Shared |
| `0014` | `exynos-adc` dt-bindings for Exynos8895 | Shared |
| `0015` | `exynos_adc` Exynos8895 support | Shared |
| `0016` | `dream2lte` charger cable type, current limits, battery | `dream2lte` DTS (battery/capacity values may differ) |
| `0030` | `max77865`: OTG VBUS regulator | Shared |
| `0031` | `s2mm005`: Samsung S2MM005 USB-C controller driver | Shared |
| `0032` | `dream2lte` USB-C role switch | `dream2lte` DTS |
| `0039` | `s2mm005`: report source power selection | Shared |
| `0040` | `max77865`: charge from USB PD / Type-C | Shared |
| `0041` | `dream2lte` battery charge current | `dream2lte` DTS (capacity/current limits may differ) |
| `0047` | `max77865`: stop charger watchdog | Shared |

### Display, GPU & Touch (Shared with S8, except panel DTS)
| Patch | Summary | S8+ Specific? |
|---|---|---|
| `0008` | Exynos8895 Mali-G71 GPU for `panfrost` | Shared |
| `0010` | Exynos8895 DECON-F scanout driver for `exynosdrm` | Shared |
| `0013` | Exynos8895 panel brightness and screen off | Shared |
| `0026` | `drm/exynos`: allow devices without IOMMU when EXYNOS_IOMMU set | Shared |
| `0042` | `dream2lte` placeholder for simplefb/panel | `dream2lte` DTS |
| `0050` | `stmfts`: sync MT frame | Shared |

### Connectivity: Wi-Fi & Bluetooth (Shared with S8)
| Patch | Summary | S8+ Specific? |
|---|---|---|
| `0007` | Exynos8895 PCIe host & BCM4361 Wi-Fi | Shared (DTS node in `dream2lte`) |
| `0027` | dt-bindings: `brcm,bcm4361` Bluetooth | Shared |
| `0028` | `hci_bcm`/`btbcm`: add BCM4361 | Shared |
| `0029` | `dream2lte` Bluetooth DTS | `dream2lte` DTS |
| `0033` | `brcmfmac`: turn off BSS max idle on BCM4361 | Shared |

### Audio & Video Codec (Shared with S8)
| Patch | Summary | S8+ Specific? |
|---|---|---|
| `0017` | dt-bindings: `s5p-mfc` Exynos8895 | Shared |
| `0018` | `s5p-mfc`: MFC v11 Exynos8895 | Shared |
| `0019` | `exynos8895` DTS: MFC video codec | Shared |
| `0020` | `s5p-mfc`: restart and queue frames | Shared |
| `0021` | `s2mps17`: LDO32 and LDO33 audio codec regulators | Shared |
| `0022` | `exynos8895` DTS: ABOX, SysMMU, power domain | Shared |
| `0023` | `dream2lte` DTS: CS47L93 codec | `dream2lte` DTS (S8 also uses CS47L93) |
| `0024` | `ASoC: samsung`: Exynos8895 ABOX driver | Shared |
| `0025` | `ASoC: samsung`: `dream2lte` sound card | `dream2lte` machine driver / DTS |
| `0034` | `exynos-clkout`: Exynos8895 support | Shared |
| `0035` | `ASoC: codecs`: Maxim MAX98506 speaker amp | Shared |
| `0036` | `exynos8895-abox`: play on UAIF0 or UAIF4 | Shared |
| `0037` | `ASoC: samsung`: `dream2lte` loudspeaker | `dream2lte` machine driver |
| `0038` | `dream2lte` DTS: speaker amp | `dream2lte` DTS |
| `0046` | `mfd: madera`: system sleep callbacks | Shared |

### Android / Misc
| Patch | Summary | S8+ Specific? |
|---|---|---|
| `0051` | `mm/memfd`: answer ashmem ioctls on memfd files | Shared (Waydroid/Android compat) |

---

## 2. Build Steps (in order)

1. **Fetch mainline Linux at `patches/BASE` and apply patches:**
   ```sh
   tools/get-linux.sh
   ```
2. **Build kernel `Image`, modules, and DTB (with embedded initramfs):**
   ```sh
   BUSYBOX=/path/to/static/aarch64/busybox ./build.sh
   ```
   - `build.sh` compiles `tools/rbt`, `tools/devmem`, `tools/chgmode`, generates `initramfs/list.txt`, merges `config/dream2lte.fragment`, and builds `Image`, `modules`, and `exynos/exynos8895-dream2lte.dtb`.
3. **Extract Samsung DTBH from stock/TWRP `boot.img`:**
   ```sh
   tools/extract-dtbh.py your-current-boot.img backup/dt-4.4.img
   ```
4. **Build the 2 MiB alignment & DTB shim:**
   ```sh
   DEV_RECOVERY=1 make -C shim
   ```
   - `DEV_RECOVERY=1` sets reboot reason to recovery on crash (so a failed boot lands in TWRP).
   - `LZ4=1` can be passed if `Image` is too large for the 40 MiB BOOT partition.
5. **Pack `boot.img`:**
   ```sh
   tools/mkbootimg.py --kernel shim/shim.bin --dt backup/dt-4.4.img -o out/boot-mainline.img
   ```

---

## 3. Samsung Blobs Required & Extraction

| Blob | Destination on Target | Source & Extraction Method |
|---|---|---|
| `exynos8895_acpm_dvfs.fw` | `/usr/lib/firmware/exynos8895_acpm_dvfs.fw` | From Samsung kernel source (`firmware/exynos8895_acpm_dvfs.fw.ihex`), converted via `tools/get-firmware.sh` (`aarch64-linux-gnu-objcopy -I ihex -O binary`). |
| `s5p-mfc-v11.fw` | `/usr/lib/firmware/s5p-mfc-v11.fw` | From phone's `VENDOR` partition: `/vendor/firmware/mfc_fw.bin`. |
| Wi-Fi firmware | `/usr/lib/firmware/brcm/brcmfmac4361-pcie.{bin,txt,clm_blob}` | From phone's `VENDOR` partition: `/vendor/etc/wifi/bcmdhd_sta.bin_b0`, `nvram.txt_r02j_b0`, `bcmdhd_clm.blob`. (Note: exact NVRAM/revision on S8 needs verification). |
| Bluetooth firmware | `/usr/lib/firmware/brcm/BCM.hcd` (or `BCM4361...hcd`) | From phone's `VENDOR` partition (`/vendor/etc/wifi/` or `/vendor/firmware/`). |
| Audio Calliope firmware | `/usr/lib/firmware/calliope_*.bin` | From phone's `VENDOR` partition (`/vendor/firmware/calliope_*.bin`). |
```
## Appendix Report: `03-s8-vs-s8plus.md`
```
# Phase 3: Galaxy S8 (`dreamlte`) vs Galaxy S8+ (`dream2lte`) Delta

### Summary
- Diffed upstream mainline `exynos8895-dreamlte.dts` against `dream2lte-mainline`'s patched `exynos8895-dream2lte.dts`.
- Documented hardware differences across display, touch, battery/fuel gauge, charger/USB-C, audio, and memory.
- Marked confidence levels (`CONFIRMED`, `LIKELY`, `UNKNOWN`) and listed TWRP shell checks needed to resolve `UNKNOWN` items.

---

## 1. S8 vs S8+ Hardware Delta

| Subsystem | S8+ (`dream2lte`, SM-G955F) | S8 (`dreamlte`, SM-G950F) | Status | Notes / Impact |
|---|---|---|---|---|
| **SoC** | Exynos 8895 | Exynos 8895 | `CONFIRMED` | Identical SoC, clocks, UFS, GPU (Mali-G71 MP20), PCIe, USB, MFC. |
| **Memory** | 4 GB (`0x80000000` + `0xc0000000` + `0x8_80000000`) | 4 GB (same banks in upstream `exynos8895-dreamlte.dts`) | `CONFIRMED` | Same 4 GB memory layout and secure carve-outs (`tima`, `seclog`, `secure_camera`, `abox`, `modem_if`, etc.). |
| **Display & DSI** | 6.2" 1440×2960 (`width-mm = 69`, `height-mm = 142`), `0xcc000000` | 5.8" 1440×2960 (`width-mm = 65`?, `height-mm = 134`?), `0xcc000000` | `LIKELY` | Same resolution (1440×2960) and `0xcc000000` simplefb address (confirmed in upstream `dreamlte.dts`). Physical `width-mm`/`height-mm` differ slightly; DSI panel/DECON timing is bootloader-initialized. |
| **Touch Controller** | STM FTS8 (`st,stmfts8`) on `hsi2c_23` (`0x49`), `gpa1 0` | STM FTS8 (`st,stmfts8`) on `hsi2c_23` (`0x49`) | `LIKELY` | Same controller family; exact `touchscreen-size-x/y` or inverted/swapped flags should be verified. |
| **Battery & Fuel Gauge** | 3500 mAh (`charge-full-design-microamp-hours = <3500000>`), `max77865` FG | 3000 mAh (`3000000` µAh), `max77865` FG | `CONFIRMED` | S8 has a 3000 mAh battery vs S8+ 3500 mAh. `constant-charge-current-max-microamp` may also be lower (e.g. ~2100–2500 mA). |
| **Charger & USB-C** | `max77865-charger` (`0x69`), `s2mm005` (`0x33` on `gpa1 7`) | `max77865-charger`, `s2mm005` | `LIKELY` | Same PMIC, charger, and USB-C PD controller. |
| **Audio Codec & Amp** | CS47L93 on `spi3` + MAX98506 on `hsi2c_11` (`0x31`) | CS47L93 + MAX98506 | `LIKELY` | Same codec and speaker amp; pinmux (`gph3-0..3`) is likely identical. |
| **Wi-Fi / BT** | BCM4361 (PCIe + UART1), NVRAM `nvram.txt_r02j_b0` | BCM4361 (PCIe + UART1) | `UNKNOWN` | Chip is BCM4361, but exact NVRAM filename (`nvram.txt_*`) on `/vendor/etc/wifi/` may differ on S8. |
| **Partition Layout** | `BOOT` (`sda7`), `USERDATA` (`sda27`/`sda28`) | `BOOT`, `USERDATA` (by `PARTNAME=USERDATA`) | `LIKELY` | Initramfs looks up `PARTNAME=USERDATA` dynamically, avoiding hardcoded `sdaNN`. |

---

## 2. Checks to Run on the Real S8 (TWRP Shell)

When the S8 is connected in TWRP (`adb shell`), run these read-only commands to settle the `UNKNOWN` / `LIKELY` rows:
```sh
# 1. Check Wi-Fi NVRAM & firmware files on VENDOR
mount -o ro /dev/block/by-name/VENDOR /vendor 2>/dev/null || mount -o ro /dev/block/by-name/vendor /vendor
ls -la /vendor/etc/wifi/
ls -la /vendor/firmware/

# 2. Check partition names
ls -la /dev/block/by-name/

# 3. Check touch & display info from sysfs/dmesg
dmesg | grep -iE "fts|panel|decon|bcmdhd|nvram" | head -n 40
```
```
## Appendix Report: `04-skeleton.md`
```
# Phase 4: Device Layer Skeleton (`samsung-dreamlte`) Report

### Summary
- Created working branch `dreamlte-port` in `repos/ztOS` and added `devices/samsung-dreamlte/`.
- Derived `kernel/exynos8895-dreamlte.dts` from `dream2lte-mainline` with S8-specific model, compatible, 3000 mAh battery, and panel dimensions.
- Stubbed all vendor ztOSIAL backends (`Sleep1`, `Sensors1`, `Modem1`, `CallAudio1`, `AudioDevice1`, `Accel1`) in `vendor/ztos/ial/dreamlte.py` with `TODO` markers.

---

## 1. File Tree

```
devices/samsung-dreamlte/
├── kernel/
│   └── exynos8895-dreamlte.dts
├── layer.sh
├── overlay/
│   └── etc/
│       └── udev/
│           └── rules.d/
├── packages.txt
└── vendor/
    └── ztos/
        ├── ial/
        │   └── dreamlte.py
        └── manifest.toml
```

---

## 2. References to `dream2lte-mainline`
- **Kernel & Patches**: Uses `dream2lte-mainline/patches/BASE` (`a804c5742bff224d4cb4d25dd383554d598be32b`) and all 53 patches in `dream2lte-mainline/patches/`.
- **Shim & TWRP Fallback**: Uses `dream2lte-mainline/shim/` built with `DEV_RECOVERY=1` so crashes reboot to TWRP.
- **Initramfs**: Uses `dream2lte-mainline/initramfs/boot/init`, which dynamically locates `PARTNAME=USERDATA` instead of hardcoding `sdaNN`.
- **DTBH**: Extracted from the target S8's own `BOOT` or `RECOVERY` image using `dream2lte-mainline/tools/extract-dtbh.py` (requires device attachment).

---

## 3. Open Questions
1. Exact Wi-Fi NVRAM filename on `/vendor/etc/wifi/` for SM-G950F.
2. Exact DWC3 UDC sysfs name (`15400000.dwc3` vs other) and Mali-G71 devfreq node name on Exynos 8895.
3. Stock `BOOT.img` / `RECOVERY.img` from the target S8 needed to extract the S-Boot DTBH for `mkbootimg.py`.
```
## Appendix Report: `05-build.md`
```
# Phase 5: Build Report

### Summary
- Built the mainline Linux kernel (`Image`, 30M), modules (62M), `exynos8895-dreamlte.dtb` (62K), and boot shim (`shim.bin`, 30M, with `DEV_RECOVERY=1` for TWRP fallback).
- Copied build artifacts to `~/work/ztos-s8/out/`.
- Packing `boot-dreamlte.img` is blocked on extracting the Samsung DTBH (`dt-4.4.img`) from the target S8's `BOOT` or `RECOVERY` partition.

---

## 1. Commands Run

```sh
# 1. Copy S8 DTS into patched Linux tree
cp ~/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/kernel/exynos8895-dreamlte.dts \
   ~/work/ztos-s8/repos/dream2lte-mainline/linux/arch/arm64/boot/dts/exynos/exynos8895-dreamlte.dts

# 2. Build kernel Image, modules, and embedded initramfs
cd ~/work/ztos-s8/repos/dream2lte-mainline
BUSYBOX=/home/defey/work/ztos-s8/repos/armtix-on-s8plus/rootfs/overlay/usr/local/sbin/busybox \
DEV=1 ./build.sh

# 3. Build S8 DTB and DEV_RECOVERY=1 shim
make -C linux O=$PWD/build ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- exynos/exynos8895-dreamlte.dtb
DEV_RECOVERY=1 make -C shim DTB=../build/arch/arm64/boot/dts/exynos/exynos8895-dreamlte.dtb

# 4. Copy outputs to ~/work/ztos-s8/out/
cp build/arch/arm64/boot/Image ~/work/ztos-s8/out/
cp build/arch/arm64/boot/dts/exynos/exynos8895-dreamlte.dtb ~/work/ztos-s8/out/
cp shim/shim.bin ~/work/ztos-s8/out/
```

---

## 2. Build Outputs (`~/work/ztos-s8/out/`)

| File | Size | Notes |
|---|---|---|
| `Image` | 30M (31,349,248 B) | Mainline 7.3+ kernel with embedded `dream2lte-mainline` initramfs |
| `exynos8895-dreamlte.dtb` | 62K | S8 device tree (3000 mAh battery, S8 dimensions) |
| `shim.bin` | 30M | 2 MiB-aligned kernel+DTB shim with `DEV_RECOVERY=1` |
| `out/modules` (in `dream2lte-mainline`) | 62M | Stripped kernel modules |

---

## 3. Next Step (Device Required)
Attach the Galaxy S8 booted into **TWRP** with `adb` enabled so we can:
1. Verify `EFS` and `BOOT` backups exist.
2. Extract `dt-4.4.img` from `BOOT` using `tools/extract-dtbh.py` and pack `out/boot-dreamlte.img`.
3. Run the Phase 3 read-only checks on `/vendor/etc/wifi/` and `/dev/block/by-name/`.
```
## Appendix Report: `06-first-boot.md`
```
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
```
## Appendix Report: `07-ztos-boot.md`
```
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
```
## Appendix Report: `08-backend-gaps.md`
```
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
```
## Appendix Report: `10-touch-evidence.md`
```
# Phase 1A: Touch Evidence (`dreamlte`)

| Item | S8+ (`dream2lte`, FTS8) | S8 (`dreamlte`, FTS9) | Where Found |
|---|---|---|---|
| I2C Bus | `hsi2c_23` (`108e0000.i2c`, `i2c-1`) | `hsi2c_23` (`108e0000.i2c`, `i2c-1`) | `exynos8895-dreamlte_common.dtsi` L1020 |
| I2C Address | `0x49` | `0x48` (live scan), `0x49` (stock DT) | Live `/dev/i2c-1` scan (`['0x48']`) |
| Compatible | `st,stmfts8` | `stm,fts_touch` (stock) / `st,stmfts9` (mainline) | `exynos8895-dreamlte_common.dtsi` L1024 |
| IRQ GPIO | `gpa1 0` (`IRQ_TYPE_LEVEL_LOW`) | `gpa1 0` (`stm,irq_type = <8200>`) | `exynos8895-dreamlte_common.dtsi` L1032 |
| Reset GPIO | None | None | `exynos8895-dreamlte_common.dtsi` |
| Supplies | `tsp_io` (`LDO34`), `tsp_avdd` (`LDO35`) | `tsp_io` (`LDO34`), `tsp_avdd` (`LDO35`) | `exynos8895-dreamlte_common.dtsi` L1035-1036 |
| Max Coords | `1439 x 2959` | `1439 x 2959` | `exynos8895-dreamlte_common.dtsi` L1034 |
| Firmware | Flash-resident | `tsp_stm/fts9cd56_dream1.fw` (flash-resident) | `dt-4.4.img` |

### Raw Live Output (from S8)
```
/dev/i2c-1 ['0x48']
[    4.973114] stmfts 1-0048: error code: 0xffffffffffff
[    4.981225] stmfts 1-0048: probe with driver stmfts failed with error -110
```
```
## Appendix Report: `11-touch-approach.md`
```
# Phase 1B: Touch Driver Approach (`stmfts9.c`)

- **Power-up & Reset:** Enable `tsp_io` (`LDO34`) and `tsp_avdd` (`LDO35`), sleep 20 ms, send `fts_systemreset` (`0xB6 0x00 0x28 0x80`).
- **Init:** Poll `READ_ONE_EVENT` (`0x85`) for `EVENTID_CONTROLLER_READY` (`0x10`), then enable sense (`0x93`) and interrupt (`0xB6 0x00 0x2C 0x01`).
- **Events:** 8-byte events via `0x85` (`READ_ONE_EVENT`) / `0x86` (`READ_ALL_EVENT`). `EVENTID_ENTER_POINTER` (`0x03`), `EVENTID_LEAVE_POINTER` (`0x04`), `EVENTID_MOTION_POINTER` (`0x05`).
- **Multitouch:** Standard `input_mt_slot` / `ABS_MT_POSITION_X` (0..1439) / `ABS_MT_POSITION_Y` (0..2959).
- **Firmware:** Chip keeps its own flash firmware (`fts9cd56_dream1.fw`); no runtime download needed (`UNVERIFIED` until tested).

**Decision:** **(b) Write a small new driver `stmfts9.c`** based on `stmfts.c` + `fts_ts.c`. It is ~250 lines, leaves `stmfts.c` (S8+) untouched, and avoids carrying 113 KB of Samsung 4.4 code.
```
## Appendix Report: `12-touch-debug.md`
```
# Phase 1F: Touch Debug (`0xff` Investigation)

## 1–4. Live Checks on S8

| Check | Result | What It Means |
|---|---|---|
| 1. Unbind `stmfts9` | `echo 1-0048 > /sys/bus/i2c/drivers/stmfts9/unbind` succeeded; `stmfts9` removed from `/proc/interrupts` | Interrupt storm stopped. |
| 2. Power (`regulator_summary`) | `tsp_io` enabled (`1850mV`, use=1), `tsp_avdd` enabled (`3300mV`, use=1) | Power rails are up and at correct voltages. |
| 3. GPIO `gpa1` | `gpa1 0` is not claimed when unbound (`gpiochip28` only shows `gpio-5` and `gpio-7`) | `gpa1 0` is free when unbound. |
| 4. Combined `I2C_RDWR` (`w1@0x48 0x85 r8`) | `ffffffffffffffff` (5x before reset, `ok` on `0xB6 0x00 0x28 0x80`, `ffffffffffffffff` 5x after `sleep 0.1`) | Even with combined repeated-START `I2C_RDWR`, `0x48` returns `0xff`s. |

---

## 5. Samsung `fts_ts.c` Behavior

- **`fts_read_reg`:** Uses one combined `i2c_transfer` with 2 messages (write reg, read data).
- **Wait after `fts_systemreset`:** `fts_systemreset(info, 10)` sleeps 10 ms, then calls `fts_wait_for_ready(info)` which polls `READ_ONE_EVENT` (`0x85`) for `EVENTID_CONTROLLER_READY` (`0x10`).
- **Dummy byte / extra command:** No dummy byte before `READ_ONE_EVENT` (`0x85`).
- **Wait for `0x10`:** Yes, `fts_wait_for_ready()` waits for `EVENTID_CONTROLLER_READY` (`0x10`) before enabling sense.

---

## 6. Differences Between `stmfts9.c` and Samsung `fts_ts.c`

| Item | `stmfts9.c` | Samsung `fts_ts.c` |
|---|---|---|
| I2C Address | `0x48` | `0x49` in `exynos8895-dreamlte_common.dtsi` (but `0x48` ACKs on live S8) |
| Reset | `0xB6 0x00 0x28 0x80` + 20 ms | `0xB6 0x00 0x28 0x80` + `fts_wait_for_ready()` |
| Sense / IRQ | `0x93` + `0xB6 0x00 0x2C 0x01` | `0x93` + `0xB6 0x00 0x2C 0x01` + `fts_fw_init()` |
| Pinmux | `hsi2c23_bus` only | `attn_irq` / `attn_input` pinctrl states + `stm,tsp-icid_gpio = <&gpe6 5 0>` |
```
## Appendix Report: `14-touch-accuracy.md`
```
# Phase 1H: Touch Accuracy Report (`dreamlte`)

## 1. ABS Ranges & Panel Mode
- **`/dev/input/event1` (`s6sy761`):** `ABS_MT_POSITION_X: min=0 max=1439`, `ABS_MT_POSITION_Y: min=0 max=2959`
- **DRM mode (`DSI-1`):** `1440x2960`
- **DT (`touchscreen@48`):** `touchscreen-size-x = <1440>;`, `touchscreen-size-y = <2960>;` (no `swapped-x-y` or `inverted-x/y`)

---

## 2. Raw Tap Table

| Target | Expected Raw (if 1440x2960) | Measured Raw (`s6sy761` 12-bit) | Spread |
|---|---|---|---|
| Top-Left | ~0, 0 | `x=181..313, y=70..128` | ~132 x 58 |
| Top-Right | ~1439, 0 | `x=3787..3984, y=37..134` | ~197 x 97 |
| Bottom-Left | ~0, 2959 | `x=281..355, y=3967..4002` | ~74 x 35 |
| Bottom-Right | ~1439, 2959 | `x=3734..4095, y=4002..4095` | ~361 x 93 |

---

## 3. Diagnosis

| Symptom | Evidence | Cause | Fix |
|---|---|---|---|
| Touch clamped/inaccurate | Raw X/Y spans `0..4095` x `0..4095`, while `ABS_MT_POSITION_X/Y` max is `1439 x 2959` | `exynos8895-dreamlte.dts` sets `touchscreen-size-x = <1440>` and `touchscreen-size-y = <2960>` instead of `4096 x 4096` | Set `touchscreen-size-x = <4096>;` and `touchscreen-size-y = <4096>;` in `exynos8895-dreamlte.dts` |

**ONE Fix:** Update `touchscreen@48` in `exynos8895-dreamlte.dts` to `touchscreen-size-x = <4096>;` and `touchscreen-size-y = <4096>;`.
```
## Appendix Report: `15-final-status.md`
```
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
```
## Appendix Report: `first-boot-pmsg.log`
```
PU6: 0x00000084448005
[    0.013445] CPU features: SANITY CHECK: Unexpected variation in SYS_ID_AA64DFR0_EL1. Boot CPU: 0x00000010305106, CPU6: 0x00000010305116
[    0.013456] CPU features: SANITY CHECK: Unexpected variation in SYS_ID_DFR0_EL1. Boot CPU: 0x00000003010066, CPU6: 0x00000003011066
[    0.013520] CPU6: Booted secondary processor 0x0000000002 [0x534f0010]
[    0.014296] CPU features: SANITY CHECK: Unexpected variation in SYS_CTR_EL0. Boot CPU: 0x00000084448004, CPU7: 0x00000084448005
[    0.014307] CPU features: SANITY CHECK: Unexpected variation in SYS_ID_AA64DFR0_EL1. Boot CPU: 0x00000010305106, CPU7: 0x00000010305116
[    0.014317] CPU features: SANITY CHECK: Unexpected variation in SYS_ID_DFR0_EL1. Boot CPU: 0x00000003010066, CPU7: 0x00000003011066
[    0.014382] CPU7: Booted secondary processor 0x0000000003 [0x534f0010]
[    0.014532] smp: Brought up 1 node, 8 CPUs
[    0.014838] SMP: Total of 8 processors activated.
[    0.014850] CPU: All CPU(s) started at EL1
[    0.014874] CPU features: detected: 32-bit EL0 Support
[    0.014887] CPU features: detected: 32-bit EL1 Support
[    0.014903] CPU features: detected: CRC32 instructions
[    0.014928] CPU features: detected: PMUv3
[    0.015025] alternatives: applying system-wide alternatives
[    0.023451] Memory: 3328888K/4136956K available (15872K kernel code, 1558K rwdata, 7004K rodata, 6016K init, 624K bss, 541004K reserved, 262144K cma-reserved)
[    0.024441] devtmpfs: initialized
[    0.033679] posixtimers hash table entries: 4096 (order: 4, 65536 bytes, linear)
[    0.033746] futex hash table entries: 2048 (131072 bytes on 1 NUMA nodes, total 128 KiB, linear).
[    0.035151] 24928 pages in range for non-PLT usage
[    0.035161] 516448 pages in range for PLT usage
[    0.036591] DMI: not present or invalid.
[    0.038341] NET: Registered PF_NETLINK/PF_ROUTE protocol family
[    0.039220] DMA: preallocated 512 KiB GFP_KERNEL pool for atomic allocations
[    0.039403] DMA: preallocated 512 KiB GFP_KERNEL|GFP_DMA pool for atomic allocations
[    0.039453] audit: initializing netlink subsys (disabled)
[    0.039619] audit: type=2000 audit(0.032:1): state=initialized audit_enabled=0 res=1
[    0.040060] thermal_sys: Registered thermal governor 'step_wise'
[    0.040066] thermal_sys: Registered thermal governor 'power_allocator'
[    0.040149] cpuidle: using governor menu
[    0.040291] hw-breakpoint: found 6 breakpoint and 4 watchpoint registers.
[    0.040514] ASID allocator initialised with 32768 entries
[    0.040920] Serial: AMBA PL011 UART driver
[    0.041250] printk: legacy console [ramoops-1] enabled
[    0.041781] pstore: Registered ramoops as persistent store backend
[    0.041794] ramoops: using 0x8000@0x92000000, ecc: 0
[    0.048422] /soc@0/interrupt-controller@10201000: Fixed dependency cycle(s) with /soc@0/interrupt-controller@10201000
[    0.048658] /soc@0/usb@10c00000/usb@0: Fixed dependency cycle(s) with /soc@0/usi@10940000/i2c@10000/typec@33/connector
[    0.048699] /soc@0/usi@10940000/i2c@10000/typec@33/connector: Fixed dependency cycle(s) with /soc@0/usb@10c00000/usb@0
[    0.062621] samsung-pinctrl 14080000.pinctrl: irq number not available
[    0.064928] samsung-pinctrl 164b0000.pinctrl: irq number not available
[    0.069743] HugeTLB: registered 1.00 GiB page size, pre-allocated 0 pages
[    0.069767] HugeTLB: 0 KiB vmemmap can be freed for a 1.00 GiB page
[    0.069783] HugeTLB: registered 32.0 MiB page size, pre-allocated 0 pages
[    0.069798] HugeTLB: 0 KiB vmemmap can be freed for a 32.0 MiB page
[    0.069812] HugeTLB: registered 2.00 MiB page size, pre-allocated 0 pages
[    0.069825] HugeTLB: 0 KiB vmemmap can be freed for a 2.00 MiB page
[    0.069838] HugeTLB: registered 64.0 KiB page size, pre-allocated 0 pages
[    0.069851] HugeTLB: 0 KiB vmemmap can be freed for a 64.0 KiB page
[    0.071976] ACPI: Interpreter disabled.
[    0.072850] iommu: Default domain type: Translated
[    0.072870] iommu: DMA domain TLB invalidation policy: strict mode
[    0.073785] SCSI subsystem initialized
[    0.074168] usbcore: registered new interface driver usbfs
[    0.074208] usbcore: registered new interface driver hub
[    0.074246] usbcore: registered new device driver usb
[    0.074703] pps_core: LinuxPPS API ver. 1 registered
[    0.074720] pps_core: Software ver. 5.3.6 - Copyright 2005-2007 Rodolfo Giometti <giometti@linux.it>
[    0.074744] PTP clock support registered
[    0.074814] EDAC MC: Ver: 3.0.0
[    0.075117] scmi_core: SCMI protocol bus registered
[    0.075721] FPGA manager framework
[    0.076470] vgaarb: loaded
[    0.076783] clocksource: Switched to clocksource arch_sys_counter
[    0.077069] VFS: Disk quotas dquot_6.6.0
[    0.077098] VFS: Dquot-cache hash table entries: 512 (4096 bytes)
[    0.077399] pnp: PnP ACPI: disabled
[    0.083553] NET: Registered PF_INET protocol family
[    0.083742] IP idents hash table entries: 65536 (order: 7, 524288 bytes, linear)
[    0.085590] tcp_listen_portaddr_hash hash table entries: 2048 (order: 3, 32768 bytes, linear)
[    0.085621] Table-perturb hash table entries: 65536 (order: 6, 262144 bytes, linear)
[    0.085642] TCP established hash table entries: 32768 (order: 6, 262144 bytes, linear)
[    0.085760] TCP bind hash table entries: 32768 (order: 8, 1048576 bytes, linear)
[    0.085986] TCP: Hash tables configured (established 32768 bind 32768)
[    0.086073] UDP hash table entries: 2048 (order: 5, 131072 bytes, linear)
[    0.086211] NET: Registered PF_UNIX/PF_LOCAL protocol family
[    0.086600] RPC: Registered named UNIX socket transport module.
[    0.086618] RPC: Registered udp transport module.
[    0.086630] RPC: Registered tcp transport module.
[    0.086642] RPC: Registered tcp-with-tls transport module.
[    0.086654] RPC: Registered tcp NFSv4.1 backchannel transport module.
[    0.086671] PCI: CLS 0 bytes, default 64
[    0.092911] kvm [1]: HYP mode not available
[    0.093820] Initialise system trusted keyrings
[    0.094031] workingset: timestamp_bits=42 (anon: 37) max_order=20 bucket_order=0 (anon: 0)
[    0.094373] squashfs: version 4.0 (2009/01/31) Phillip Lougher
[    0.094664] NFS: Registering the id_resolver key type
[    0.094708] Key type id_resolver registered
[    0.094720] Key type id_legacy registered
[    0.094748] nfs4filelayout_init: NFSv4 File Layout Driver Registering...
[    0.094763] nfs4flexfilelayout_init: NFSv4 Flexfile Layout Driver Registering...
[    0.094899] fuse: init (API version 7.46)
[    0.095221] Key type asymmetric registered
[    0.095241] Asymmetric key parser 'x509' registered
[    0.095280] Block layer SCSI generic (bsg) driver version 0.4 loaded (major 244)
[    0.095297] io scheduler mq-deadline registered
[    0.095312] io scheduler kyber registered
[    0.095358] io scheduler bfq registered
[    0.096195] samsung-pinctrl 164b0000.pinctrl: Failed to create device link (0x180) with supplier soc@0 for /soc@0/pinctrl@164b0000/wakeup-interrupt-controller
[    0.097631] genirq: irq_chip gpi1 did not update eff. affinity mask of irq 45
[    0.097756] exynos5_usb3drd_phy 10e00000.phy: supply vbus not found, using dummy regulator
[    0.097875] exynos5_usb3drd_phy 10e00000.phy: supply vbus-boost not found, using dummy regulator
[    0.099723] ledtrig-cpu: registered to indicate activity on CPUs
[    0.101128] exynos8895-pcie 116a0000.pcie: host bridge /soc@0/pcie@116a0000 ranges:
[    0.101177] exynos8895-pcie 116a0000.pcie:      MEM 0x0011800000..0x0011afefff -> 0x0011800000
[    0.101204] exynos8895-pcie 116a0000.pcie:      MEM 0x0011b00000..0x0011bfffff -> 0x0011c00000
[    0.325144] exynos8895-pcie 116a0000.pcie: iATU: unroll F, 3 ob, 5 ib, align 4K, limit 4G
[    0.420807] exynos8895-pcie 116a0000.pcie: PCIe Gen.1 x1 link up
[    0.421119] exynos8895-pcie 116a0000.pcie: PCI host bridge to bus 0000:00
[    0.421141] pci_bus 0000:00: root bus resource [bus 00-ff]
[    0.421157] pci_bus 0000:00: root bus resource [mem 0x11800000-0x11afefff pref]
[    0.421175] pci_bus 0000:00: root bus resource [mem 0x11b00000-0x11bfffff] (bus address [0x11c00000-0x11cfffff])
[    0.421221] pci 0000:00:00.0: [144d:a5e9] type 01 class 0x060400 PCIe Root Port
[    0.421254] pci 0000:00:00.0: PCI bridge to [bus 01-ff]
[    0.421276] pci 0000:00:00.0:   bridge window [io  0x0000-0x0fff]
[    0.421293] pci 0000:00:00.0:   bridge window [mem 0x00000000-0x000fffff]
[    0.421312] pci 0000:00:00.0:   bridge window [mem 0x00000000-0x000fffff pref]
[    0.421372] pci 0000:00:00.0: PME# supported from D0 D3hot D3cold
[    0.424769] pci 0000:01:00.0: [14e4:441f] type 00 class 0x028000 PCIe Endpoint
[    0.425132] pci 0000:01:00.0: BAR 0 [mem 0x00000000-0x00007fff 64bit]
[    0.425168] pci 0000:01:00.0: BAR 2 [mem 0x00000000-0x003fffff 64bit]
[    0.425439] pci 0000:01:00.0: BAR 2: clipping [mem 0x00000000-0x003fffff 64bit] to [mem 0x11800000-0x11afefff pref]
[    0.426028] pci 0000:01:00.0: supports D1 D2
[    0.426043] pci 0000:01:00.0: PME# supported from D0 D1 D2 D3hot D3cold
[    0.432829] pci 0000:01:00.0: ASPM: default states L1
[    0.432971] pci 0000:00:00.0: bridge window [mem 0x11b00000-0x11bfffff]: assigned
[    0.432993] pci 0000:01:00.0: BAR 0 [mem 0x11b00000-0x11b07fff 64bit]: assigned
[    0.433077] pci 0000:00:00.0: PCI bridge to [bus 01-ff]
[    0.433095] pci 0000:00:00.0:   bridge window [mem 0x11b00000-0x11bfffff]
[    0.433114] pci_bus 0000:00: resource 4 [mem 0x11800000-0x11afefff pref]
[    0.433128] pci_bus 0000:00: resource 5 [mem 0x11b00000-0x11bfffff]
[    0.433142] pci_bus 0000:01: resource 1 [mem 0x11b00000-0x11bfffff]
[    0.433320] pcieport 0000:00:00.0: PME: Signaling with IRQ 46
[    0.433612] pcieport 0000:00:00.0: AER: enabled with IRQ 46
[    0.445149] Serial: 8250/16550 driver, 4 ports, IRQ sharing enabled
[    0.447969] 10830000.serial: ttySAC0 MMIO:0x0000000010830000 (irq = 47, base_baud = 0) is a S3C6400/10
[    0.448169] serial serial0: tty port ttySAC0 registered
[    0.449756] [drm] Initialized simpledrm 1.0.0 for cc000000.framebuffer on minor 0
[    0.512401] Console: switching to colour frame buffer device 180x185
[    0.537892] simple-framebuffer cc000000.framebuffer: [drm] fb0: simpledrmdrmfb frame buffer device
[    0.544724] loop: module loaded
[    0.545702] megasas: 07.734.00.00-rc1
[    0.548635] /soc@0/usi@10460000/spi@0/audio-codec@0: Fixed dependency cycle(s) with /soc@0/usi@10460000/spi@0/audio-codec@0/pin-settings
[    0.551074] tun: Universal TUN/TAP device driver, 1.6
[    0.551642] VFIO - User Level meta-driver version: 0.3
[    0.552121] exynos-dwc3 soc@0:usb@10c00000: supply vdd33 not found, using dummy regulator
[    0.552275] exynos-dwc3 soc@0:usb@10c00000: supply vdd10 not found, using dummy regulator
[    0.553160] exynos5_usb3drd_phy 10e00000.phy: USBCON version 0x10000
[    0.562363] usbcore: registered new interface driver usb-storage
[    0.564995] i2c_dev: i2c /dev entries driver
[    0.575404] s3c2410-wdt 10060000.watchdog: watchdog inactive, reset disabled, irq disabled
[    0.579637] exynos-ufshc 11120000.ufs: ufshcd_populate_vreg: Unable to find vdd-hba-supply regulator, assuming enabled
[    0.579708] exynos-ufshc 11120000.ufs: ufshcd_populate_vreg: unable to find vcc-max-microamp
[    0.579748] exynos-ufshc 11120000.ufs: ufshcd_populate_vreg: Unable to find vccq-supply regulator, assuming enabled
[    0.579793] exynos-ufshc 11120000.ufs: ufshcd_populate_vreg: Unable to find vccq2-supply regulator, assuming enabled
[    0.582800] scsi host0: ufshcd
[    0.643157] exynos-ufshc 11120000.ufs: Power mode changed to : FAST series_B G_3 L_2
[    0.644418] scsi 0:0:0:49488: Well-known LUN    SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.644679] usbcore: registered new interface driver usbhid
[    0.644723] usbhid: USB HID core driver
[    0.645966] exynos-adc 15b70000.adc: supply vdd not found, using dummy regulator
[    0.648083] hw perfevents: enabled with armv8_cortex_a53 PMU driver, 7 (0,8000003f) counters available
[    0.648427] scsi 0:0:0:49476: Well-known LUN    SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.650030] hw perfevents: enabled with armv8_samsung_mongoose PMU driver, 7 (0,8000003f) counters available
[    0.650755] watchdog: NMI not fully supported
[    0.650788] watchdog: Hard watchdog permanently disabled
[    0.650866] scsi 0:0:0:49456: Well-known LUN    SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.652727] NET: Registered PF_INET6 protocol family
[    0.653426] scsi 0:0:0:0: Direct-Access     SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.653943] Segment Routing with IPv6
[    0.654019] In-situ OAM (IOAM) with IPv6
[    0.654097] NET: Registered PF_PACKET protocol family
[    0.654187] Key type dns_resolver registered
[    0.655988] sd 0:0:0:0: [sda] 15616000 4096-byte logical blocks: (64.0 GB/59.6 GiB)
[    0.656097] sd 0:0:0:0: [sda] Write Protect is off
[    0.656201] scsi 0:0:0:1: Direct-Access     SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.656245] sd 0:0:0:0: [sda] Write cache: enabled, read cache: enabled, supports DPO and FUA
[    0.656396] sd 0:0:0:0: [sda] Preferred minimum I/O size 8192 bytes
[    0.656432] sd 0:0:0:0: [sda] Optimal transfer size 8192 bytes
[    0.658583] scsi 0:0:0:2: Direct-Access     SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.658669] sd 0:0:0:1: [sdb] 1024 4096-byte logical blocks: (4.19 MB/4.00 MiB)
[    0.658887] sd 0:0:0:1: [sdb] Write Protect is on
[    0.659274] sd 0:0:0:1: [sdb] Write cache: disabled, read cache: enabled, supports DPO and FUA
[    0.659606] sd 0:0:0:1: [sdb] Preferred minimum I/O size 8192 bytes
[    0.659691] sd 0:0:0:1: [sdb] Optimal transfer size 8192 bytes
[    0.662099] scsi 0:0:0:3: Direct-Access     SAMSUNG  KLUCG4J1ED-B0C1  0003 PQ: 0 ANSI: 6
[    0.662651] sd 0:0:0:2: [sdc] 2048 4096-byte logical blocks: (8.39 MB/8.00 MiB)
[    0.663035] sd 0:0:0:2: [sdc] Write Protect is on
[    0.663514] sd 0:0:0:2: [sdc] Write cache: disabled, read cache: enabled, supports DPO and FUA
[    0.663800] sd 0:0:0:2: [sdc] Preferred minimum I/O size 8192 bytes
[    0.663874] sd 0:0:0:2: [sdc] Optimal transfer size 8192 bytes
[    0.665565] sd 0:0:0:3: [sdd] 2048 4096-byte logical blocks: (8.39 MB/8.00 MiB)
[    0.666135] sd 0:0:0:3: [sdd] Write Protect is on
[    0.666654] sd 0:0:0:3: [sdd] Write cache: disabled, read cache: enabled, supports DPO and FUA
[    0.667205] sd 0:0:0:3: [sdd] Preferred minimum I/O size 8192 bytes
[    0.667296] sd 0:0:0:3: [sdd] Optimal transfer size 8192 bytes
[    0.670894] registered taskstats version 1
[    0.671157] Loading compiled-in X.509 certificates
[    0.672164]  sda: sda1 sda2 sda3 sda4 sda5 sda6 sda7 sda8 sda9 sda10 sda11 sda12 sda13 sda14 sda15 sda16 sda17 sda18 sda19 sda20 sda21 sda22 sda23 sda24 sda25 sda26 sda27 sda28
[    0.674054] sd 0:0:0:1: [sdb] Attached SCSI disk
[    0.682375] Demotion targets for Node 0: null
[    0.683287] sd 0:0:0:0: [sda] Attached SCSI disk
[    0.685817] sd 0:0:0:2: [sdc] Attached SCSI disk
[    0.688606]  sdd: sdd1
[    0.689178] sd 0:0:0:3: [sdd] Attached SCSI disk
[    0.704677] platform 13e50000.audio-controller: Adding to iommu group 0
[    0.709523] s2mm005 2-0033: device mode
[    0.713594] max77865-charger 3-0069: source: Type-C, 5000 mV, 3000 mA
[    0.722493] max77865-charger 3-0069: battery at 26.0 C: normal
[    0.724314] input: gpio-keys as /devices/platform/gpio-keys/input/input0
[    0.725676] clk: Not disabling unused clocks
[    0.725838] PM: genpd: Not disabling unused power domains
[    0.728986] Freeing unused kernel memory: 6016K
[    0.729243] Run /init as init process
[    0.756170] d2l-initramfs: S-Boot boot mode: none
[    0.813482] d2l-initramfs: root: /dev/sda28
[    0.824731] EXT4-fs (sda28): mounted filesystem 9db8b8bc-6d8b-4378-a096-fa2f26424c75 r/w with ordered data mode. Quota mode: none.
[    0.826682] d2l-initramfs: /root/mainline/init-wrapper not found on /dev/sda28, using /sbin/init
[    0.826999] d2l-initramfs: /sbin/init not found on /dev/sda28
[    0.829575] EXT4-fs (sda28): unmounting filesystem 9db8b8bc-6d8b-4378-a096-fa2f26424c75.
[    0.832241] d2l-initramfs: rebooting to recovery in 10s
[   10.835996] sd 0:0:0:0: [sda] Synchronizing SCSI cache
[   10.852463] wake enabled for irq 67 (gpa2-4)
[   10.852551] wake enabled for irq 70 (gpa0-6)
[   10.853103] reboot: Restarting system with command 'recovery'
```
## Appendix Reference: `dream2lte-mainline README.md`
```
# dream2lte-mainline

Mainline Linux for the **Samsung Galaxy S8+ (SM-G955F, "dream2lte", Exynos 8895)**,
made for the [ARMtix (Artix Linux) port](https://github.com/proshiv85-byte/armtix-on-s8plus).

> [!WARNING]
> **This is in early development.** It boots and is usable over USB, but a lot of
> hardware is not supported yet (see below). Expect breakage, and keep a working
> boot image and TWRP at hand. Nothing here is upstream yet.

The kernel is current mainline (7.3 and the start of the 7.4 merge window, the
commit in [`patches/BASE`](patches/BASE)) plus the patches in [`patches/`](patches/).
It boots the ARMtix root filesystem from the internal UFS (the USERDATA partition, `sda27` on most units, `sda28` on some).

## Status

| Hardware | State |
|---|---|
| CPUs (8 cores), RAM (3.5 GB usable) | works, idle cores are powered down |
| CPU frequency scaling | works: A53 455–1690 MHz, Mongoose 741–2314 MHz, via the APM firmware (needs the DVFS plugin, see below) |
| GPU (Mali-G71 MP20) | works: `panfrost` + Mesa (OpenGL ES 3.1, OpenGL 3.1, reported as 3.3 for apps, see Rootfs notes), DVFS 260–546 MHz, sway renders on it |
| WiFi (BCM4361) | works: scan and connect, 2.4 + 5 GHz, via `brcmfmac` (needs the Samsung firmware, see below) |
| Thermal | works: CPU, GPU and ISP sensors, CPUs throttle at 80 °C (big) / 90 °C (little), shutdown at 115 °C; battery, charger and USB connector thermistors |
| microSD | works: SD high-speed mode (41.6 MHz), reads ~18 MB/s, writes as fast as the card allows (~6 MB/s on mine). No UHS (1.8 V) modes yet |
| Display | works: DRM driver (`exynosdrm`), GPU buffers flipped straight to the panel at 60 Hz; brightness (`/sys/class/backlight/panel`), screen off (`swaymsg "output * power off"`) |
| Touchscreen (STM FTS8) | works |
| Buttons | works |
| UFS storage | works (HS-G3, 2 lanes), verified reads/writes |
| USB device mode | works, high-speed (RNDIS/NCM/... via configfs). SuperSpeed (USB 3) support is in the PHY driver but untested: no USB 3 cable at hand yet |
| Battery fuel gauge | works (MAX77865 FG, `max17042` driver) |
| Charging | works: computer port 500 mA, charging port (CDP) 1.5 A, wall charger 2.1 A, Quick Charge 2.0 chargers at 9 V (1.65 A in, 2.5 A to the battery), slower or stopped when the battery is too cold or too hot. USB PD (up to 15 W) and Type-C 1.5 / 3 A are in but untested; no Samsung AFC yet |
| RTC | works (S2MPS17, through the APM firmware), with a wake-up alarm (`rtcwake`, `/sys/class/rtc/rtc0/wakealarm`) |
| Reboot, reboot to recovery | works; hardware watchdog available |
| Power off | works. Plugging a charger into the powered-off phone starts off-mode charging (battery screen, hold power to boot, unplug to power off), see Booting |
| Video decoding (MFC) | works: H.264, HEVC, VP8, VP9 through V4L2 (the older codecs it lists are untested), e.g. FFmpeg's `h264_v4l2m2m`; in Firefox for H.264/HEVC with the patched libavcodec below (1080p at ~4% CPU); VP9 in Firefox still in software |
| Bluetooth | works (BCM4361 over UART1, BlueZ): pairing, A2DP headphones through PulseAudio. Needs the vendor patch file, see Rootfs notes |
| USB host (OTG) | works through the USB-C controller (S2MM005) with 5 V from the charger (up to 1.5 A). Devices without the CC resistor (cheap USB-C gadgets) aren't detected, also not by the Samsung kernel: `echo source > /sys/class/typec/port0/port_type` forces host mode, `dual` goes back (do that before plugging in a PC or charger) |
| Audio | headphone jack playback works (ABOX with the vendor Calliope firmware, CS47L93 codec), 48 kHz; needs the firmware, see Rootfs notes. loudspeaker works too (MAX98506 on UAIF4, [notes](notes/loudspeaker.md)); earpiece, mics and jack detection not yet. USB audio devices work |
| Suspend | suspend-to-idle (s2idle, `echo mem > /sys/power/state`): devices and the screen are off, the CPUs idle until the power key or the RTC alarm wakes the phone. No deep sleep yet (the SoC stays powered) |
| Cameras, modem | not supported yet |

## What's in the patches

- `exynos8895-dream2lte.dts` (based on the upstream Galaxy S8 one), with the
  firmware's secure memory carve-outs reserved
- UFS: Exynos8895 host and PHY support for `ufs-exynos` / `phy-samsung-ufs`
  (+ a `get_upmcrs` hook in the UFS core: this host reports power mode
  results in its UniPro block)
- USB: Exynos8895 USB DRD PHY (`phy-exynos5-usbdrd`) and DWC3 glue; DWC3
  switches between device and host mode (default: device) from the Type-C
  controller
- S2MM005 USB-C controller (new driver, `s2mm005`): its firmware runs
  Type-C and USB PD; the driver follows the attach state for the USB role
  and VBUS, and as a sink reports the Rp current and the USB PD contract (it
  asks the firmware for the best PDO up to 15 W / 9 V, like the vendor
  kernel) as the `s2mm005-source` power supply for the charger
- PMIC access: the APM firmware drives the SPEEDY bus to the PMIC itself
  (voltage changes), so PMIC registers are read and written through it
  (`i2c-exynos-acpm-pmic`), as on the vendor kernel. Accessing SPEEDY
  directly from Linux while the firmware does DVFS hangs the phone. The
  direct SPEEDY driver (`i2c-exynos-speedy`) is still in the patches but
  unused.
- S2MPS17 PMIC: touchscreen and audio codec regulators (LDO32, LDO33) and RTC
- display: Exynos8895 DECON-F driver for `exynosdrm`. It keeps the display
  path set up by the bootloader (command mode panel, DSC, DSI) and only
  flips buffers; with the name `exynos`, Mesa scans out panfrost-rendered
  buffers directly. Panel commands go through the DSI host: the panel
  sleeps while the screen is off, and brightness sets how long each frame
  is lit (AOR), on the bootloader's gamma curve. No render node on this SoC
  (Mesa would leak scanout buffers through it). `exynosdrm` also accepts
  devices without a SysMMU when `EXYNOS_IOMMU` is set (enabled for ABOX)
- CPU idle: PSCI core power-down; `exynos8895-cpupm` sets the core's PMU
  power configuration around it (and disarms the cluster power-down the
  bootloader leaves enabled, which loses the L2 contents)
- microSD: card supplies (S2MPS17 LDO2 + switched VDD) and slot; the
  Exynos8895 `dw_mmc` data timeout register uses the extended layout
  (multiplier in TMOUT[10:8], like ARTPEC-8), without which every read above
  ~7 MHz timed out at once; an mmc block fix for requests stuck in
  single-block mode after a retry
- watchdog: Exynos8895 variant of `s3c2410_wdt`; the APM firmware is
  stopped before a reset like on the vendor kernel
- MAX77865 charger: charge current by charger type (BC1.2 detection of the
  MUIC), battery temperature limits like the vendor kernel, and the
  charger's watchdog cleared regularly (without it, charging stopped about
  a minute and a half after boot); USB routing of the MUIC; input limits
  from the S2MM005 (Type-C current, USB PD contract); 9 V with Quick
  Charge 2.0 on D+/D- through the MUIC; the 5 V boost for USB host mode as
  a regulator
- video codec: MFC v11 support for `s5p-mfc` (v10 interface; firmware start,
  buffer sizes, keyframe and timestamp fixes, single-buffer NV12 output),
  and fixes for players like Firefox: more capture buffers, restart after a
  drain (`V4L2_DEC_CMD_START`) for loops and seeks
- audio: an ABOX driver (`snd-soc-exynos8895-abox`) that boots the vendor
  Calliope firmware on the ABOX Cortex-A7, talks its IPC protocol and plays
  through RDMA0 and the mixer to UAIF0 (or UAIF4); the dream2lte sound card
  with the CS47L93 codec on SPI (headphones on HPOUT2, FLL1 from a 26 MHz
  MCLK1 out of the SoC's XCLKOUT, hence the Exynos8895 variant of
  `exynos-clkout`); ABOX, its SysMMU and power domain in the DT. A MAX98506
  loudspeaker amplifier on UAIF4 (pins gph3-0..3, not the vendor DT's
  gph0-5..7, see [notes](notes/loudspeaker.md))
- Bluetooth: BCM4361 on UART1 for `hci_bcm`/`btbcm` (its placeholder
  address is marked unconfigured, so userspace sets the real one)
- ADC: Exynos8895 variant of `exynos_adc`; the battery, charger and USB
  connector thermistors are read through it with `generic-adc-thermal`
- `stmfts`: FTS8 variant (`st,stmfts8`)
- ACPM (the APM power-management firmware): loading of the firmware plugins
  the 8895 expects from the kernel, DVFS clocks for `clk-acpm`, mailbox and
  OPP tables, so `cpufreq-dt` drives the CPU clusters
- PCIe: Exynos8895 host driver (`pcie-exynos8895`, DesignWare based) for the
  WiFi chip; its outbound window is only 4 MiB, so the chip's 4 MiB RAM BAR
  is clipped and the register BAR moved above it on the bus
- `brcmfmac`: BCM4361 support (PCIe, Samsung's firmware); BSS max idle is
  turned off, the firmware crashed while joining some Wi-Fi 7 routers with it
- GPU: Mali-G71 node for `panfrost`, clocked through ACPM like the CPUs
- `exynos8895_tmu`: temperature sensors of the 8895 TMU, thermal zones with
  cpufreq cooling

The vendor kernel (Samsung 4.4) was used as the reference for the hardware
sequences; the code was written for mainline with an AI assistant (Claude),
see the `Assisted-by` tags. No `Signed-off-by` is added: these are not
submissions.

## Using it

- brightness: `echo 1500 > /sys/class/backlight/panel/brightness` (0–2916;
  `brightnessctl` works too). It is not saved across reboots.
- screen off and on: `swaymsg "output * power off"` / `power on`, or
  swayidle
- charger: `/sys/class/power_supply/max77865-charger/` shows the charger
  type (`usb_type`), the current limits and the battery temperature state
  (`health`). `echo inhibit-charge > charge_behaviour` stops charging while
  the phone keeps running from USB; writing `constant_charge_current` (µA)
  lowers the charge current. `voltage_now` is the charger's voltage (9 V with
  Quick Charge); `echo N > /sys/module/max77865_charger/parameters/fast_charge`
  keeps chargers at 5 V (or `max77865_charger.fast_charge=0` on the command
  line).
- USB-C: `/sys/class/power_supply/s2mm005-source/` shows what a USB-C
  charger offers (`usb_type` C or PD, `voltage_now`, `current_max`), and
  `/sys/class/typec/port0/power_operation_mode` the Type-C current
- audio: the `Output` mixer control picks `Headphones` or `Speaker` (`amixer
  sset Output Headphones`); [`rootfs/armtix-audio`](rootfs/armtix-audio)
  sets the headphone route at boot

## Booting

S-Boot loads the boot.img kernel at `0x80080000` and only accepts boot images
with a Samsung DTBH. A mainline Image must sit on a 2 MiB boundary, so the
boot image carries a tiny shim ([`shim/shim.S`](shim/shim.S)) that

1. enables the display controller's trigger so the framebuffer keeps refreshing,
2. copies the DTB and the Image to aligned addresses and jumps to the kernel,
3. with `DEV_RECOVERY=1`, presets the Samsung reboot reason to "recovery" so a
   crash or reset of the new kernel lands in TWRP instead of boot looping,
4. copies S-Boot's boot mode (`androidboot.mode=` in the bootargs of the DTB
   S-Boot passes) into `/chosen/dream2lte,sboot-mode` of our DTB, or `none`,
5. hands a real boot.img ramdisk over to the kernel: S-Boot loads it to
   `0x89000000` and puts its bounds into the DTB it passes; the shim copies
   them into `/chosen/linux,initrd-start/-end` of ours
   ([`shim/initrd.c`](shim/initrd.c)). The zero-filled dummy ramdisk of our
   own boot images is left alone,
6. with `LZ4=1`, carries the Image LZ4-compressed (legacy format, `lz4 -l`)
   and unpacks it ([`shim/lz4.c`](shim/lz4.c)), for kernels that don't fit
   the 40 MiB BOOT partition uncompressed (postmarketOS). This runs with the
   MMU and caches off, so it adds about 15 s to the boot.

[`shim/shim.lds`](shim/shim.lds) keeps all shim code and data below the
payload, which the Image is copied or unpacked over; without it, lld puts
`.rodata` after the payload.

Otherwise the DTB passed by S-Boot is ignored, the kernel command line is
built in. A small initramfs mounts the USERDATA partition (found by its GPT name) and switches to `/sbin/init`.

**Off-mode charging:** plugging a charger into the powered-off phone powers
it on with the boot mode `charger`. The initramfs then runs
[`tools/chgmode.c`](tools/chgmode.c) instead of booting: it shows the battery
level for 5 s and then turns the screen black (the panel is AMOLED; in the
initramfs the framebuffer is simpledrm, which can't put the panel to sleep),
a short press of the power key shows it again, holding the power key for
1.5 s boots the system, and unplugging the charger powers the phone off. The
kernel's charger driver charges meanwhile (QC 2.0 included).

## Building

Needs an `aarch64-linux-gnu-` cross toolchain, `dtc`, python3 and a static
aarch64 busybox (e.g. from the Alpine `busybox-static` package).

```sh
tools/get-linux.sh                     # mainline at patches/BASE + patches
BUSYBOX=/path/to/busybox.static ./build.sh
tools/extract-dtbh.py your-current-boot.img backup/dt-4.4.img
DEV_RECOVERY=0 make -C shim
tools/mkbootimg.py --kernel shim/shim.bin --dt backup/dt-4.4.img -o out/boot-mainline.img
```

Install `out/modules/lib/modules/<version>` to `/usr/lib/modules/` on the phone.

### CPU frequency firmware

CPU clocks and voltages are set by the APM firmware, which only accepts
requests after the kernel has loaded its DVFS plugin,
`exynos8895_acpm_dvfs.fw`. The plugin is Samsung's and is not included here.
It ships (as `firmware/exynos8895_acpm_dvfs.fw.ihex`) in Samsung's kernel
source releases for the S8/S8+ (opensource.samsung.com):

```sh
tools/get-firmware.sh /path/to/samsung/kernel/source   # -> out/firmware/
```

Install it as `/usr/lib/firmware/exynos8895_acpm_dvfs.fw` (`tools/flash-ssh.sh`
does that). Without it the CPUs stay at the bootloader's clocks, about half
of their top speed.

### Video decoder firmware

The MFC firmware is `firmware/mfc_fw.bin` on the phone's VENDOR partition.
Install it as `/usr/lib/firmware/s5p-mfc-v11.fw`:

```sh
mount -o ro,noload /dev/disk/by-partlabel/VENDOR /mnt
cp /mnt/firmware/mfc_fw.bin /usr/lib/firmware/s5p-mfc-v11.fw
umount /mnt
```

### Hardware video decoding in Firefox

Firefox decodes through the system FFmpeg, but needs its V4L2 decoders to
output DRM-PRIME frames (dmabufs), which Arch's FFmpeg doesn't do.
[`tools/ffmpeg-v4l2/build.sh`](tools/ffmpeg-v4l2/build.sh) cross-compiles the
phone's FFmpeg version with LibreELEC's v4l2-drmprime patches (plus a
timestamp fix for Firefox) against a copy of the phone's libraries and the
same configure options, checks that the exports match, and with `install`
replaces only `libavcodec` on the phone (original kept in
`/root/mainline/ffmpeg-orig`):

```sh
PH="ssh root@172.16.42.1" tools/ffmpeg-v4l2/build.sh install
```

An FFmpeg update from pacman overwrites it; run the script again after one.
VP9 is decoded by Firefox's own bundled decoders, so it stays in software.

### Mesa fix for the Mali-G71 (rounded corners)

On the G71, panfrost's shader derivatives (`dFdx`/`dFdy`/`fwidth`) are
wrong: the cross-lane read they rely on returns zero there. Anything that
antialiases with `fwidth()` breaks, e.g. Firefox draws its rounded tabs and
address bar as half transparent blocks, and GTK4 too.
[`tools/mesa-g71`](tools/mesa-g71) patches Mesa to return a tiny positive
derivative, scaled to the input, on the G71 (correct shapes, hard edges;
plus a fix for the lane constant of the G72/G31 path). Zero would not do:
GTK4 builds a pixel-sized box from `fwidth()` and gets 0/0 coverage, so it
draws no text or icons. The script cross-builds a panfrost-only Mesa and installs it to
`/opt/mesa-g71`, which [`gpu-env`](rootfs/armtix-gpu-env) uses when present. Nothing in `/usr` is
replaced, so pacman updates don't break it; rebuild after a Mesa update:

```sh
PH="ssh root@172.16.42.1" tools/mesa-g71/build.sh install
```

### WiFi firmware

The WiFi firmware is Samsung's and comes from the phone's vendor partition
(`/vendor/etc/wifi`). Which files fit depends on the WiFi module; the vendor
kernel prints its choice (`dhd_bus_download_firmware: firmware path=...`).
For the SM-G955F used here it is the B0 firmware with the `r02j` NVRAM:

```sh
cd /usr/lib/firmware/brcm
cp /vendor/etc/wifi/bcmdhd_sta.bin_b0    brcmfmac4361-pcie.bin
cp /vendor/etc/wifi/nvram.txt_r02j_b0    brcmfmac4361-pcie.txt
cp /vendor/etc/wifi/bcmdhd_clm.blob      brcmfmac4361-pcie.clm_blob
```

The `_b2` firmware loads but never starts on this module.

## ARMtix TWRP zip

The easiest way to try it: `ARMtix-dream2lte-mainline-*.zip` from the
[ARMtix releases](https://github.com/proshiv85-byte/armtix-on-s8plus/releases),
flashed from TWRP. It **erases internal storage** (USERDATA), installs ARMtix
with this kernel and flashes BOOT. The zip has no Samsung blobs: its
installer ([`tools/twrp/update-binary`](tools/twrp/update-binary)) copies the
WiFi, Bluetooth, audio and video decoder firmware from the phone's VENDOR
partition and takes the CPU frequency plugin out of the Samsung kernel in
BOOT, or TWRP's kernel in RECOVERY ([`tools/twrp/kfw.c`](tools/twrp/kfw.c)
finds it through the kernel's built-in firmware table).

[`tools/make-twrp-zip.sh`](tools/make-twrp-zip.sh) builds the zip: the
kernel and boot image, the modules, and the rootfs streamed from a phone
running this kernel, sanitized with ARMtix's `rootfs_export.py` (no WiFi
passwords, SSH keys, logs or personal data; passwords reset to `armtix`;
Samsung firmware left out). The home directory is ARMtix's `rootfs/overlay`
with the mainline fixes (sway output name, brightness restore, the dusk
theme). Needs a checkout of the ARMtix project (`ARTIXP`, default
`~/work/artixp`):

```sh
tools/make-twrp-zip.sh [root@172.16.42.1]   # -> out/ARMtix-dream2lte-mainline-<date>.zip
```

## Flashing

**Back up your BOOT partition first** (`dd if=/dev/block/sda7 of=...` in TWRP).

- from TWRP: `tools/flash-twrp.sh` (adb)
- from a running Linux on the phone: `tools/flash-ssh.sh` (also installs the
  modules and the CPU frequency plugin, reboots and waits for ssh).
  `PHONE=<ip>` reaches it another way than USB (e.g. WiFi, when the phone is
  on a charger), `NOREBOOT=1` only writes BOOT. It builds the shim with
  `DEV_RECOVERY=1` unless told otherwise, so a crash or reset of the new
  kernel lands in TWRP; with `DEV_RECOVERY=0` resets reboot normally

To go back, write your old boot image to `sda7` from TWRP.

## Rootfs notes (ARMtix)

ARMtix was made for the 4.4 kernel. To run the same rootfs on both kernels:

- [`rootfs/usbnet`](rootfs/usbnet): the `usbnet` service uses the Samsung
  `android_usb` flow on 4.4 and plain configfs on mainline
- sway: on mainline the screen is the DRM output `DSI-1` instead of
  `FBDEV-fb0`; [`armtix-sway`](rootfs/armtix-sway) writes the right name to
  `~/.config/sway/output.conf`. The sway config must include it after its
  own `set $out FBDEV-fb0` (`include ~/.config/sway/output.conf`), or the
  scale and the touchscreen mapping go to a screen that doesn't exist (tiny
  UI, dead touch)
- GPU environment: [`rootfs/armtix-gpu-env`](rootfs/armtix-gpu-env)
  (`/usr/local/lib/armtix/gpu-env`, sourced by `armtix-sway`) picks the
  driver: Mesa `panfrost` on mainline (no `GALLIUM_DRIVER=llvmpipe`, no
  libhybris), libhybris on 4.4
- OpenGL 3.3: panfrost reports OpenGL 3.1 on the G71, and programs that ask
  for 3.3 fail to create a context. Of what 3.2 and 3.3 add it only lacks
  geometry shaders and timer queries, so `gpu-env` sets
  `MESA_GL_VERSION_OVERRIDE=3.3` and `MESA_GLSL_VERSION_OVERRIDE=330` (core
  and compatibility profile). Programs using geometry shaders get an error
  when they compile one. Set the two variables to `3.1` / `140` for an app
  to see the real versions
- graphical programs from SSH or a text console:
  [`rootfs/armtix-session.sh`](rootfs/armtix-session.sh) in
  `/etc/profile.d` gives login shells the running sway session's
  `WAYLAND_DISPLAY`, `DISPLAY` (Xwayland), `SWAYSOCK` and the GPU
  environment, so programs open on the phone screen without setup (root
  gets the socket's full path). Without it, GLFW programs fail with
  "Failed to detect any supported platform". One-shot `ssh phone command`
  doesn't read login scripts: `ssh -t phone 'bash -lc command'`
- PulseAudio: sinks that may be missing (the 4.4 speaker sink, cards that
  aren't plugged in) have to be optional (`.nofail`), otherwise waybar's
  volume module hangs
- [`rootfs/60-by-name.rules`](rootfs/60-by-name.rules): udev rule for the
  Android-style `/dev/block/by-name/<GPT name>` links (`BOOT`, `USERDATA`,
  `EFS`, ...) to the UFS partitions, as on the vendor kernel; the TWRP zip
  installs it to `/etc/udev/rules.d`
- [`rootfs/firefox-user.js`](rootfs/firefox-user.js): Firefox settings for
  the phone (copy to the profile as `user.js`): pinch zoom in and out with
  phone-style page layout
- Bluetooth: install `bluez bluez-utils bluez-openrc` and copy the patch
  file from the vendor partition, `/vendor/firmware/bcm4361B0_semco.hcd` (or
  `_murata`, whichever matches the `WIFI` entry in
  `/efs/FactoryApp/HwPartInform`), to `/usr/lib/firmware/brcm/BCM4347B0.hcd`.
  [`rootfs/armtix-btaddr`](rootfs/armtix-btaddr) (`/etc/init.d`, default
  runlevel, with `bluetoothd`) sets the phone's real address from EFS; the
  chip starts with a placeholder one
- USB sound cards: [`armtix-sway`](rootfs/armtix-sway) uses libudev-zero
  only on 4.4 now; with it PulseAudio's `module-udev-detect` finds no cards.
  A custom `default.pa` needs `module-udev-detect`, and a fixed
  `module-alsa-sink` must name its card (`hw:CARD=...`), not `hw:0,0`, or it
  grabs whatever card comes first
- Audio: the ABOX firmware comes from the vendor partition:
  `/vendor/firmware/calliope_{sram,dram,iva}.bin` to `/usr/lib/firmware/`,
  and `SoundBoosterParam.bin`, `dsm.bin`, `dsm_tune.bin`,
  `APBargeIn_AUDIO_SLSI.bin`, `APBiBF_AUDIO_SLSI.bin`, `AP_AUDIO_SLSI.bin`
  to `/usr/lib/firmware/abox/`. [`rootfs/armtix-audio`](rootfs/armtix-audio)
  (`/etc/init.d`) routes the codec to the headphone output on mainline
- Bluetooth audio: install `pulseaudio-bluetooth`; a custom
  `~/.config/pulse/default.pa` must load `module-bluetooth-policy`,
  `module-bluetooth-discover` and `module-switch-on-connect` itself.
  Without a sound server registering A2DP, connecting a headset fails with
  `br-connection-unknown`
- [`rootfs/init-wrapper`](rootfs/init-wrapper): bring-up helper used with
  `DEV=1` builds; collects logs and returns to TWRP if USB networking does not
  come up

## Development

`DEV=1 ./build.sh` builds with a verbose log and the init wrapper. Kernel
messages survive resets in ramoops at `0x92000000`, the same place as the
vendor kernel's pstore, so TWRP shows the last mainline log as
`/sys/fs/pstore/pmsg-ramoops-0` (`tools/getlog.sh`). `tools/i2c`, `tools/devmem`
and `tools/gpioget` are small static helpers for poking hardware on the phone.

## License

The kernel patches are GPL-2.0, like the kernel. Everything else here is
GPL-2.0 as well.
```
## Appendix Reference: `dream2lte-mainline build.sh`
```
#!/bin/sh
# Build the mainline kernel, DTB and modules for dream2lte into ./build and
# ./out/modules.
#
#   BUSYBOX=/path/to/static/aarch64/busybox ./build.sh
#
# Environment:
#   BUSYBOX    static aarch64 busybox for the initramfs (required)
#   INITRAMFS  boot (default) or test
#   DEV=1      add config/dev.fragment (verbose log, bring-up init wrapper)
set -e
cd "$(dirname "$0")"
TOP=$PWD
CROSS=${CROSS_COMPILE:-aarch64-linux-gnu-}
M="make -C linux O=$TOP/build ARCH=arm64 CROSS_COMPILE=$CROSS LOCALVERSION= -j$(nproc)"

[ -d linux ] || tools/get-linux.sh
if [ -z "$BUSYBOX" ] || [ ! -f "$BUSYBOX" ]; then
	echo "set BUSYBOX to a static aarch64 busybox" >&2
	exit 1
fi

# initramfs helpers
[ tools/rbt -nt tools/rbt.c ] ||
	${CROSS}gcc -Os -static -nostdlib -fno-stack-protector -o tools/rbt tools/rbt.c
[ tools/devmem -nt tools/devmem.c ] ||
	${CROSS}gcc -O2 -static -o tools/devmem tools/devmem.c
[ tools/chgmode -nt tools/chgmode.c ] ||
	${CROSS}gcc -O2 -static -Wall -o tools/chgmode tools/chgmode.c

V=${INITRAMFS:-boot}
mkdir -p build
{
	echo "dir /bin 755 0 0"
	echo "dir /dev 755 0 0"
	echo "dir /proc 755 0 0"
	echo "dir /sys 755 0 0"
	echo "dir /tmp 755 0 0"
	echo "dir /mnt 755 0 0"
	echo "nod /dev/console 600 0 0 c 5 1"
	echo "nod /dev/kmsg 644 0 0 c 1 11"
	echo "file /bin/busybox $(realpath "$BUSYBOX") 755 0 0"
	echo "file /bin/rbt $TOP/tools/rbt 755 0 0"
	echo "file /bin/devmem $TOP/tools/devmem 755 0 0"
	echo "file /bin/chgmode $TOP/tools/chgmode 755 0 0"
	echo "file /init $TOP/initramfs/$V/init 755 0 0"
} > initramfs/list.txt.new
cmp -s initramfs/list.txt.new initramfs/list.txt || mv initramfs/list.txt.new initramfs/list.txt
rm -f initramfs/list.txt.new
touch initramfs/$V/init

FRAGS="config/dream2lte.fragment"
[ "${DEV:-0}" = 1 ] && FRAGS="$FRAGS config/dev.fragment"
echo "CONFIG_INITRAMFS_SOURCE=\"$TOP/initramfs/list.txt\"" > build/local.fragment.new
cmp -s build/local.fragment.new build/local.fragment ||
	mv build/local.fragment.new build/local.fragment
rm -f build/local.fragment.new
if [ ! -f build/.config ] || [ "$(cat build/.frags 2>/dev/null)" != "$FRAGS" ] ||
   [ -n "$(find $FRAGS build/local.fragment -newer build/.config)" ]; then
	$M defconfig
	linux/scripts/kconfig/merge_config.sh -m -O build build/.config \
		$FRAGS build/local.fragment >/dev/null
	$M olddefconfig
	echo "$FRAGS" > build/.frags
fi

$M Image modules exynos/exynos8895-dream2lte.dtb
rm -rf out/modules
$M INSTALL_MOD_PATH=$TOP/out/modules INSTALL_MOD_STRIP=1 modules_install >/dev/null
ls -l build/arch/arm64/boot/Image
du -sh out/modules
```
## Appendix Reference: `dream2lte-mainline initramfs/boot/init`
```
#!/bin/busybox sh
# dream2lte mainline: mount the ARMtix root filesystem and switch to it.
# d2l.root=<dev> and d2l.init=<path> on the command line override the defaults.
/bin/busybox --install -s /bin
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev

log() { echo "d2l-initramfs: $*" > /dev/kmsg; }

root=
init=/sbin/init
for arg in $(cat /proc/cmdline); do
	case $arg in
	d2l.root=*) root=${arg#*=} ;;
	d2l.init=*) init=${arg#*=} ;;
	esac
done

# The root is the USERDATA partition, found by its GPT name: its sdaN differs
# between S8+ units (sda27 on most, sda28 on some UFS layouts).
find_userdata() {
	for u in /sys/class/block/*/uevent; do
		if grep -qx 'PARTNAME=USERDATA' "$u" 2>/dev/null; then
			sed -n 's/^DEVNAME=//p' "$u"
			return 0
		fi
	done
	return 1
}

# S-Boot's boot mode, copied into the DTB by the boot shim: "charger" when
# plugging in a cable powered the phone on. Charge without booting then,
# until the power key is held (boot) or the cable is unplugged (power off).
mode=$(tr '\0' '\n' < /proc/device-tree/chosen/dream2lte,sboot-mode 2>/dev/null | head -n 1)
log "S-Boot boot mode: ${mode:-unknown}"
if [ "$mode" = charger ] && [ -x /bin/chgmode ]; then
	for c in /sys/class/vtconsole/vtcon*/bind; do echo 0 > "$c"; done 2>/dev/null
	/bin/chgmode
	for c in /sys/class/vtconsole/vtcon*/bind; do echo 1 > "$c"; done 2>/dev/null
fi

if [ -z "$root" ]; then
	for i in $(seq 1 100); do
		dev=$(find_userdata) && [ -b "/dev/$dev" ] && { root=/dev/$dev; break; }
		sleep 0.1
	done
	if [ -z "$root" ]; then
		log "USERDATA partition not found, trying /dev/sda27"
		root=/dev/sda27
	fi
	log "root: $root"
fi

for i in $(seq 1 100); do
	[ -b "$root" ] && break
	sleep 0.1
done

mkdir -p /newroot
if mount -t ext4 -o rw "$root" /newroot; then
	if ! [ -e "/newroot$init" ] && ! [ -L "/newroot$init" ]; then
		log "$init not found on $root, using /sbin/init"
		init=/sbin/init
	fi
	if [ -e "/newroot$init" ] || [ -L "/newroot$init" ]; then
		log "switching to $root $init"
		mount --move /dev /newroot/dev
		umount /sys /proc
		exec switch_root /newroot "$init"
	fi
	log "$init not found on $root"
	umount /newroot
else
	log "cannot mount $root"
fi

log "rebooting to recovery in 10s"
sleep 10
/bin/rbt recovery
```
## Appendix Reference: `dream2lte-mainline shim/shim.S`
```
/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Minimal boot shim for Samsung Galaxy S8+ (dream2lte, Exynos 8895).
 *
 * S-Boot copies the boot.img "kernel" to 0x80080000 and jumps to it with the
 * MMU off.  A mainline arm64 Image must sit on a 2 MiB boundary, so this shim
 * is what S-Boot loads; it carries the real Image and its DTB and:
 *
 *   1. sets the DECON-F HW/SW trigger control so the bootloader framebuffer
 *      (simple-framebuffer at 0xcc000000) keeps being scanned out,
 *   2. optionally (DEV_RECOVERY) presets the Samsung reboot reason to
 *      "recovery", so any reset of the new kernel lands in TWRP,
 *   3. copies the DTB to DTB_DEST and the Image to IMAGE_DEST (with
 *      LZ4_IMAGE, the Image is LZ4-compressed: moved to LZ4_SCRATCH first,
 *      then decompressed to IMAGE_DEST by lz4.c),
 *   4. copies S-Boot's boot mode (the value of "androidboot.mode=" in the
 *      bootargs of the DTB S-Boot hands over, e.g. "charger" when a cable
 *      powered the phone on) into the placeholder of /chosen/
 *      dream2lte,sboot-mode in our DTB, or "none" (no androidboot.mode),
 *      or "no-dtb" (no DTB found), for the initramfs,
 *   5. hands S-Boot's ramdisk (if the boot.img has a real one) over to the
 *      kernel, see initrd.c,
 *   6. enters the kernel per Documentation/arch/arm64/booting.rst.
 *
 * Otherwise the DTB handed over by S-Boot (at 0x8a000000) is ignored.
 */

#define IMAGE_DEST		0x80200000
#define DTB_DEST		0x8b000000
/* above the decompressed Image and its BSS, below S-Boot's ramdisk */
#define LZ4_SCRATCH		0x84000000

#define DECON_F_HW_SW_TRIG	0x12860070
#define DECON_TRIG_VAL		0x1281

#define PMU_INFORM2		0x16480808
#define PMU_INFORM3		0x1648080c
#define SEC_POWER_RESET		0x12345678
#define SEC_REASON_RECOVERY	0x12345674

/* FDT magic 0xd00dfeed as a little-endian word, and a bound for the search */
#define SBOOT_DTB		0x8a000000
#define FDT_MAGIC_LE		0xedfe0dd0
#define SBOOT_DTB_MAX		0x200000
/* room for the mode in the placeholder, with its NUL */
#define MODE_MAX		31

	.text
	.globl	_head
_head:
	/* arm64 Image header, so S-Boot treats us like any other kernel */
	b	start			/* code0 */
	.long	0			/* code1 */
	.quad	0x80000			/* text_offset */
	.quad	_end - _head		/* image_size */
	.quad	0xa			/* flags: LE, 4K pages */
	.quad	0, 0, 0			/* res2-res4 */
	.ascii	"ARM\x64"		/* magic */
	.long	0			/* res5 */

start:
	/* a stack for initrd.c, inside the shim below IMAGE_DEST */
	adrp	x4, stack_top
	add	x4, x4, :lo12:stack_top
	mov	sp, x4

	ldr	x4, =DECON_F_HW_SW_TRIG
	ldr	w5, =DECON_TRIG_VAL
	str	w5, [x4]

#ifdef DEV_RECOVERY
	ldr	x4, =PMU_INFORM2
	ldr	w5, =SEC_POWER_RESET
	str	w5, [x4]
	ldr	x4, =PMU_INFORM3
	ldr	w5, =SEC_REASON_RECOVERY
	str	w5, [x4]
#endif

	/* DTB -> DTB_DEST (forward copy, regions are disjoint) */
	adrp	x4, dtb_start
	add	x4, x4, :lo12:dtb_start
	adrp	x5, dtb_end
	add	x5, x5, :lo12:dtb_end
	ldr	x6, =DTB_DEST
1:	ldp	x7, x8, [x4], #16
	stp	x7, x8, [x6], #16
	cmp	x4, x5
	b.lo	1b

#ifdef LZ4_IMAGE
	/* compressed Image -> LZ4_SCRATCH (disjoint, forward copy) */
	adrp	x4, image_start
	add	x4, x4, :lo12:image_start
	adrp	x5, image_end
	add	x5, x5, :lo12:image_end
	ldr	x6, =LZ4_SCRATCH
2:	ldp	x7, x8, [x4], #16
	stp	x7, x8, [x6], #16
	cmp	x4, x5
	b.lo	2b

	/* lz4_unpack(LZ4_SCRATCH, length, IMAGE_DEST); hang if not LZ4 */
	adrp	x4, image_start
	add	x4, x4, :lo12:image_start
	sub	x1, x5, x4
	ldr	x0, =LZ4_SCRATCH
	ldr	x2, =IMAGE_DEST
	bl	lz4_unpack
5:	cbz	x0, 5b
#else
	/*
	 * Image -> IMAGE_DEST.  The destination lies above the source and
	 * the two may overlap, so copy backwards.
	 */
	adrp	x4, image_start
	add	x4, x4, :lo12:image_start
	adrp	x5, image_end
	add	x5, x5, :lo12:image_end
	ldr	x6, =IMAGE_DEST
	sub	x7, x5, x4
	add	x6, x6, x7
2:	ldp	x7, x8, [x5, #-16]!
	stp	x7, x8, [x6, #-16]!
	cmp	x5, x4
	b.hi	2b
#endif

	bl	sboot_mode

	ldr	x0, =DTB_DEST
	ldr	x1, =SBOOT_DTB
	bl	initrd_handover

	/* The copied code must not be fetched through stale I-cache lines */
	dsb	sy
	ic	iallu
	dsb	sy
	isb

	ldr	x0, =DTB_DEST
	mov	x1, xzr
	mov	x2, xzr
	mov	x3, xzr
	ldr	x4, =IMAGE_DEST
	br	x4

/*
 * memfind: x0 haystack, x1 its length, x2 needle, x3 needle length (> 0).
 * Returns the first match in x0, or 0. Byte accesses only: the MMU is off,
 * so memory is Device memory and unaligned word accesses would fault.
 */
memfind:
	cmp	x1, x3
	b.lo	3f
	sub	x1, x1, x3
	add	x4, x0, x1		/* last possible start */
1:	mov	x5, xzr
2:	ldrb	w6, [x0, x5]
	ldrb	w7, [x2, x5]
	cmp	w6, w7
	b.ne	4f
	add	x5, x5, #1
	cmp	x5, x3
	b.lo	2b
	ret
4:	add	x0, x0, #1
	cmp	x0, x4
	b.ls	1b
3:	mov	x0, xzr
	ret

/* step 4 above; uses x19-x22. S-Boot's DTB is always at SBOOT_DTB. */
sboot_mode:
	mov	x22, x30
	ldr	x0, =DTB_DEST
	adrp	x1, dtb_start
	add	x1, x1, :lo12:dtb_start
	adrp	x2, dtb_end
	add	x2, x2, :lo12:dtb_end
	sub	x1, x2, x1
	adr	x2, placeholder
	mov	x3, #(placeholder_end - placeholder)
	bl	memfind
	cbz	x0, 9f			/* DTB without the placeholder */
	mov	x20, x0

	adr	x21, mode_nodtb
	ldr	x19, =SBOOT_DTB
	ldr	w4, [x19]
	ldr	w5, =FDT_MAGIC_LE
	cmp	w4, w5
	b.ne	6f
	adr	x21, mode_none
	ldr	w1, [x19, #4]		/* totalsize, big-endian */
	rev	w1, w1
	ldr	x4, =SBOOT_DTB_MAX
	cmp	x1, x4
	csel	x1, x1, x4, ls
	mov	x0, x19
	adr	x2, mode_key
	mov	x3, #(mode_key_end - mode_key)
	bl	memfind
	cbz	x0, 6f
	add	x21, x0, #(mode_key_end - mode_key)

	/* copy up to a space or NUL, at most MODE_MAX bytes, then a NUL */
6:	mov	x5, xzr
7:	ldrb	w6, [x21, x5]
	cmp	w6, #' '
	b.ls	8f
	strb	w6, [x20, x5]
	add	x5, x5, #1
	cmp	x5, #MODE_MAX
	b.lo	7b
8:	strb	wzr, [x20, x5]
9:	ret	x22

	.ltorg

placeholder:
	.ascii	"@D2L-SBOOT-MODE@"
placeholder_end:
mode_key:
	.ascii	"androidboot.mode="
mode_key_end:
mode_none:
	.asciz	"none"
mode_nodtb:
	.asciz	"no-dtb"

	.balign	16
stack:
	.space	4096
stack_top:

	/* the payload goes after all code, initrd.c included */
	.section .payload, "a"
	.balign	16
dtb_start:
	.incbin	DTB_PATH
	.balign	16
dtb_end:

	.balign	4096
image_start:
	.incbin	IMAGE_PATH
	.balign	16
image_end:
_end:
```
## Appendix Reference: `dream2lte-mainline shim/initrd.c`
```
// SPDX-License-Identifier: GPL-2.0
/*
 * Hand S-Boot's ramdisk over to the kernel.
 *
 * S-Boot copies the boot.img ramdisk to 0x89000000 and puts its bounds into
 * /chosen of the DTB it passes (linux,initrd-start/-end). Our own DTB carries
 * both properties with zero values (added by the Makefile); copy S-Boot's
 * values into them when the ramdisk is real. Boot images without a ramdisk
 * carry a zero-filled dummy, which is left alone, so the kernel only uses its
 * built-in initramfs then.
 *
 * Runs with the MMU off: memory is Device memory, so no unaligned accesses
 * (-mstrict-align) and byte-wise big-endian reads.
 */

#define FDT_BEGIN_NODE	1
#define FDT_END_NODE	2
#define FDT_PROP	3
#define FDT_NOP		4
#define FDT_END		9

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long u64;

static u32 be32(const volatile u8 *p)
{
	return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static int streq(const volatile u8 *a, const char *b)
{
	while (*a && *a == (u8)*b) {
		a++;
		b++;
	}
	return *a == (u8)*b;
}

static u32 slen(const volatile u8 *s)
{
	u32 n = 0;

	while (s[n])
		n++;
	return n;
}

/* the value of property @name of /chosen, its length in *len, or 0 */
static volatile u8 *chosen_prop(volatile u8 *fdt, const char *name, u32 *len)
{
	volatile u8 *p, *strings;
	int depth = 0, in_chosen = 0;

	if (be32(fdt) != 0xd00dfeed)
		return 0;
	p = fdt + be32(fdt + 8);		/* off_dt_struct */
	strings = fdt + be32(fdt + 12);		/* off_dt_strings */

	for (;;) {
		u32 tag = be32(p), plen;

		p += 4;
		switch (tag) {
		case FDT_BEGIN_NODE:
			depth++;
			if (depth == 2)
				in_chosen = streq(p, "chosen");
			p += (slen(p) + 4) & ~3u;
			break;
		case FDT_END_NODE:
			if (depth == 2)
				in_chosen = 0;
			depth--;
			break;
		case FDT_PROP:
			plen = be32(p);
			if (in_chosen && streq(strings + be32(p + 4), name)) {
				*len = plen;
				return p + 8;
			}
			p += 8 + ((plen + 3) & ~3u);
			break;
		case FDT_NOP:
			break;
		default:	/* FDT_END or garbage */
			return 0;
		}
	}
}

static u64 read_cells(const volatile u8 *v, u32 len)
{
	return len == 8 ? (u64)be32(v) << 32 | be32(v + 4) : be32(v);
}

static void write_cells(volatile u8 *v, u32 len, u64 val)
{
	u32 i;

	for (i = 0; i < len; i++)
		v[i] = val >> (8 * (len - 1 - i));
}

void initrd_handover(volatile u8 *ours, volatile u8 *sboot)
{
	volatile u8 *ss, *se, *os, *oe;
	u32 ssl, sel, osl, oel;
	u64 start, end;

	ss = chosen_prop(sboot, "linux,initrd-start", &ssl);
	se = chosen_prop(sboot, "linux,initrd-end", &sel);
	os = chosen_prop(ours, "linux,initrd-start", &osl);
	oe = chosen_prop(ours, "linux,initrd-end", &oel);
	if (!ss || !se || !os || !oe || osl != 8 || oel != 8 ||
	    (ssl != 4 && ssl != 8) || (sel != 4 && sel != 8))
		return;

	start = read_cells(ss, ssl);
	end = read_cells(se, sel);
	/* no ramdisk, or the zero-filled dummy */
	if (end <= start || !*(volatile u8 *)start)
		return;

	write_cells(os, 8, start);
	write_cells(oe, 8, end);
}
```
## Appendix Reference: `dream2lte-mainline config/dream2lte.fragment`
```
# CONFIG_ARCH_ACTIONS is not set
# CONFIG_ARCH_AIROHA is not set
# CONFIG_ARCH_SUNXI is not set
# CONFIG_ARCH_ALPINE is not set
# CONFIG_ARCH_APPLE is not set
# CONFIG_ARCH_ARTPEC is not set
# CONFIG_ARCH_ASPEED is not set
# CONFIG_ARCH_AXIADO is not set
# CONFIG_ARCH_BCM2835 is not set
# CONFIG_ARCH_BCM_IPROC is not set
# CONFIG_ARCH_BCMBCA is not set
# CONFIG_ARCH_BRCMSTB is not set
# CONFIG_ARCH_BERLIN is not set
# CONFIG_ARCH_BITMAIN is not set
# CONFIG_ARCH_BLAIZE is not set
# CONFIG_ARCH_BST is not set
# CONFIG_ARCH_CIX is not set
# CONFIG_ARCH_K3 is not set
# CONFIG_ARCH_LG1K is not set
# CONFIG_ARCH_HISI is not set
# CONFIG_ARCH_KEEMBAY is not set
# CONFIG_ARCH_MEDIATEK is not set
# CONFIG_ARCH_MESON is not set
# CONFIG_ARCH_LAN969X is not set
# CONFIG_ARCH_SPARX5 is not set
# CONFIG_ARCH_MMP is not set
# CONFIG_ARCH_MVEBU is not set
# CONFIG_ARCH_LAYERSCAPE is not set
# CONFIG_ARCH_MXC is not set
# CONFIG_ARCH_S32 is not set
# CONFIG_ARCH_MA35 is not set
# CONFIG_ARCH_NPCM is not set
# CONFIG_ARCH_PENSANDO is not set
# CONFIG_ARCH_QCOM is not set
# CONFIG_ARCH_REALTEK is not set
# CONFIG_ARCH_RENESAS is not set
# CONFIG_ARCH_ROCKCHIP is not set
# CONFIG_ARCH_SEATTLE is not set
# CONFIG_ARCH_INTEL_SOCFPGA is not set
# CONFIG_ARCH_SOPHGO is not set
# CONFIG_ARCH_STM32 is not set
# CONFIG_ARCH_SYNQUACER is not set
# CONFIG_ARCH_TEGRA is not set
# CONFIG_ARCH_TESLA_FSD is not set
# CONFIG_ARCH_SPRD is not set
# CONFIG_ARCH_THUNDER is not set
# CONFIG_ARCH_THUNDER2 is not set
# CONFIG_ARCH_UNIPHIER is not set
# CONFIG_ARCH_VEXPRESS is not set
# CONFIG_ARCH_VISCONTI is not set
# CONFIG_ARCH_XGENE is not set
# CONFIG_ARCH_ZYNQMP is not set
CONFIG_ARCH_EXYNOS=y
CONFIG_LOCALVERSION="-dream2lte"
# CONFIG_LOCALVERSION_AUTO is not set
CONFIG_CMDLINE="console=tty0 loglevel=4 panic=10 pstore.compress=none clk_ignore_unused pd_ignore_unused"
CONFIG_CMDLINE_FORCE=y
CONFIG_BLK_DEV_INITRD=y
CONFIG_INITRAMFS_COMPRESSION_GZIP=y
# CONFIG_RANDOMIZE_BASE is not set
CONFIG_DRM=y
CONFIG_DRM_SIMPLEDRM=y
CONFIG_SYSFB_SIMPLEFB=y
CONFIG_FRAMEBUFFER_CONSOLE=y
CONFIG_DRM_FBDEV_EMULATION=y
CONFIG_VT=y
CONFIG_VT_CONSOLE=y
CONFIG_PSTORE=y
CONFIG_PSTORE_RAM=y
CONFIG_PSTORE_CONSOLE=y
CONFIG_POWER_RESET=y
CONFIG_POWER_RESET_SYSCON=y
CONFIG_REBOOT_MODE=y
CONFIG_SYSCON_REBOOT_MODE=y
CONFIG_DEVMEM=y
# CONFIG_STRICT_DEVMEM is not set
CONFIG_KEYBOARD_GPIO=y
CONFIG_MMC_DW=y
CONFIG_MMC_DW_EXYNOS=y
CONFIG_SOFTLOCKUP_DETECTOR=y
CONFIG_BOOTPARAM_SOFTLOCKUP_PANIC=1
CONFIG_DETECT_HUNG_TASK=y
CONFIG_BOOTPARAM_HUNG_TASK_PANIC=1
CONFIG_PANIC_ON_OOPS=y
CONFIG_PANIC_TIMEOUT=3
# CONFIG_MODULE_SIG is not set
CONFIG_SCSI=y
CONFIG_BLK_DEV_SD=y
CONFIG_SCSI_UFSHCD=y
CONFIG_SCSI_UFSHCD_PLATFORM=y
CONFIG_SCSI_UFS_EXYNOS=y
# CONFIG_SCSI_UFS_CRYPTO is not set
CONFIG_PHY_SAMSUNG_UFS=y
CONFIG_EFI_PARTITION=y
CONFIG_EXT4_FS=y
CONFIG_REGULATOR_FIXED_VOLTAGE=y
CONFIG_INPUT_UINPUT=y
CONFIG_ZSWAP=y
CONFIG_CRYPTO_LZ4=y
CONFIG_FUSE_FS=y
CONFIG_TMPFS_POSIX_ACL=y
CONFIG_USER_NS=y
CONFIG_IKCONFIG=y
CONFIG_IKCONFIG_PROC=y
CONFIG_USB=y
CONFIG_USB_GADGET=y
CONFIG_USB_DWC3=y
CONFIG_USB_DWC3_EXYNOS=y
CONFIG_PHY_EXYNOS5_USBDRD=y
CONFIG_USB_CONFIGFS=y
CONFIG_USB_CONFIGFS_NCM=y
CONFIG_USB_CONFIGFS_RNDIS=y
CONFIG_USB_CONFIGFS_ECM=y
CONFIG_USB_CONFIGFS_ACM=y
CONFIG_USB_CONFIGFS_MASS_STORAGE=y
CONFIG_USB_ETH=n
CONFIG_NET_SCH_FQ_CODEL=y
CONFIG_NET_SCH_FQ=y
CONFIG_TYPEC=y
CONFIG_DYNAMIC_DEBUG=y
CONFIG_I2C_CHARDEV=y
CONFIG_BATTERY_MAX17042=y

CONFIG_REGULATOR_S2MPS17=y
CONFIG_TOUCHSCREEN_STMFTS=y
CONFIG_RTC_DRV_S2MPS17=y
CONFIG_CHARGER_MAX77865=y
CONFIG_PCIE_EXYNOS8895=y
CONFIG_BRCMFMAC=m
CONFIG_BRCMFMAC_PCIE=y
CONFIG_CMA_SIZE_MBYTES=256
CONFIG_DRM_EXYNOS8895_DECON=y
# CONFIG_DRM_EXYNOS5433_DECON is not set
# CONFIG_DRM_EXYNOS7_DECON is not set
# CONFIG_DRM_EXYNOS_DSI is not set
# CONFIG_DRM_EXYNOS_HDMI is not set
# CONFIG_DRM_EXYNOS_MIC is not set
CONFIG_S3C2410_WATCHDOG=y
CONFIG_I2C_EXYNOS_ACPM_PMIC=m
CONFIG_EXYNOS_ADC=y
CONFIG_GENERIC_ADC_THERMAL=y
CONFIG_MFD_MADERA=y
CONFIG_MFD_MADERA_SPI=y
CONFIG_MFD_CS47L92=y
CONFIG_PINCTRL_CS47L92=y
CONFIG_GPIO_MADERA=y
CONFIG_SND_SOC_SAMSUNG_EXYNOS8895_ABOX=m
CONFIG_SND_SOC_SAMSUNG_DREAM2LTE=m
CONFIG_EXYNOS_IOMMU=y
CONFIG_BT_LE=y
CONFIG_BT_RFCOMM=m
CONFIG_BT_RFCOMM_TTY=y
CONFIG_BT_BNEP=m
CONFIG_BT_BNEP_MC_FILTER=y
CONFIG_BT_BNEP_PROTO_FILTER=y
CONFIG_BT_HIDP=m
CONFIG_UHID=m
CONFIG_USB_DWC3_DUAL_ROLE=y
CONFIG_TYPEC_S2MM005=y
CONFIG_TOUCHSCREEN_S6SY761=y
CONFIG_ANDROID_BINDER_IPC=y
CONFIG_ANDROID_BINDERFS=y
CONFIG_PWM_SAMSUNG=y
CONFIG_INPUT_PWM_VIBRA=y
```
## Appendix Reference: `ztOS design/ztOSIAL.md`
```
# ztOSIAL — design

Written 2026-10-26; implemented for BETA-1 (0.2.0) the same night.

## Status (BETA-1)

| Step | State |
|---|---|
| 1. Spec | done: `ial/spec/`, 13 interfaces; `ztos-ial check` |
| 2. Read-only interfaces | done: `ztos-iald` with generic backends (`ial/ztos_ial/backends/generic.py`), the S9's (`devices/samsung-starlte/vendor/ztos/ial/starlte.py`); `libztos-ial` (C, LGPL) and the Python client (`ztos.ial` in the SDK); ztMETRO takes its backlight and battery from Display1 and Power1, Settings and the hardware test their nodes through `core/ztos-hw.h` |
| 3. Policy interfaces | done for Perf1: zrnperfd takes its caps, thermal sensors, GPU and battery nodes from `/run/ztos-ial/Perf1.env` (`perfd/perfial.c`), the S9's as fallback. Sleep1 serves zrn-sleepd's state; zrn-sleepd itself is unchanged |
| 4. Optional interfaces | served (Sensors1, Haptics1, Lights1, Modem1, CallAudio1, AudioDevice1, Accel1, Android1); the apps still talk to the S9 daemons directly for calls, SMS and sensors |
| 5. Packages and `/vendor` | layout done, not pacman packages yet: the installer builds the GSI (`ztos build --target gsi`, a tarball) and adds a device layer (`devices/<dir>/layer.sh`, `vendor/`, `overlay/`, `packages.txt`); the running S9 was moved in place (`devices/samsung-starlte/migrate-beta1.sh`) |
| 6. Waydroid in the GSI | done: `ztos-waydroid-images` fetches, checks and strips the pinned image at first boot; Waydroid is in `os/packages/common` |
| 7. Split repositories | ready, not run: `scripts/split/split.py` (`preview` / `git`), rules in `scripts/split/map.txt`; needs ztOSMobile committed first |
| 8. ztConflo | done: `--gsi`, kernel contract, generated device layers, `ztos-ial check`, `ztos-ial test` in promote; the S9 is the registry's first native entry |
| 9. BETA-1 | VERSION 0.2.0-BETA-1 |

The user is no longer hard-coded: `/etc/ztos/user.conf` (written at install
and first boot; UID 1000's passwd entry without it), read through
`/usr/lib/ztos/user.sh`, `ztos_user.py` and `ztmetro/ztos-user.h`;
`ztos-user-dropins` writes what cannot read it.

Decisions taken (2026-10-26): the Waydroid image ships as a recipe only;
`libztos-ial` and the interface specs are LGPL-2.1-or-later; the system stays
read-write (version 2's read-only `/usr` is not planned for now); where the
pacman repository lives is still open.

## Summary

ztOS splits into a **generic system** that is the same on every phone and a
**device layer** that is different on each one. The two meet only at
**ztOSIAL**, the Zerone Technologies Operating System Interface Abstraction Layer: a set of small, versioned
interfaces for the hardware that standard Linux does not already cover.

- The generic system is built once per release for all aarch64 phones: the
  **ztOS GSI** (generic system image). It holds ztMETRO, the apps, the SDK,
  the generic services, the Android runtimes (ATL and the stripped Waydroid)
  and generic ztOSIAL backends.
- A device layer holds the kernel, modules, firmware, boot setup, a manifest
  and the device's own ztOSIAL backends.
- Porting ztOS to a phone means writing a device layer. Nothing in the GSI
  changes for a new phone.
- ztConflo builds both halves and puts them together, for phones in the ztOS
  registry and, through postmarketOS, for phones nobody has ported yet
  (cross-porting).

This is ztOS's equivalent of Android's Project Treble: GSI against the
vendor image, HIDL/AIDL against ztOSIAL, VINTF against the device manifest.

## Why now

The Galaxy S9 port is the only real device, and its knowledge is spread
through the whole tree. Examples from today's code:

| Where | What is S9-only |
|---|---|
| `ztmetro/perfd/zrnperfd.c` | cluster layout, `BIG_KHZ_1/2/4` caps, `s9p_cpufreq` temperatures, `17500000.gpu` devfreq |
| `rootfs/overlay/usr/local/sbin/ztos-panel-bl`, ztMETRO | Samsung AOR brightness table, `/sys/class/backlight/s9p-panel` |
| ztMETRO, Power Management, perfd | battery at `max170xx_battery`, charger at `max77705-charger` |
| `zrn-sleepd` | Exynos SoC sleep, its wake sources and traps |
| `ztoscsf-sensord`, `ztoscsf-sensorhub` | Samsung SSP sensor hub (`/sys/class/sec/sensorhub`) |
| `ztoscorenetworkingd`, `zrn-modem` | Samsung Shannon modem (`/dev/umts_ipc0`) |
| `snd-zrn-abox`, `ztoscirrusaudio`, `ztos-speaker-cal` | ABOX DSP, MAX98512 amps, call audio routes |
| `zrn_haptic`, `zrn_led`, `zrn-hotplug`, `zrn-cpuidle`, `zrn-score` | S9 drivers that apps check by module name |

Every one of these blocks a second phone. ztConflo can already build an
image for 135 mainline phones, but ztMETRO on them finds none of the paths
above.

## Goals and non-goals

Goals:

- One GSI per release, booted unchanged on every supported phone.
- A device layer that a community porter can write without reading ztMETRO's
  source.
- Each interface versioned, with a compatibility check at build time and at
  boot.
- Generic backends good enough that a phone with full mainline support (a
  postmarketOS `main` device) needs no device code beyond its registry entry.
- The stripped Waydroid in every GSI, on by default where the kernel allows it.
- ztConflo builds GSI + device layer for registry phones and for
  postmarketOS phones alike.
- The S9 keeps working at every step of the move.

Non-goals:

- Downstream (vendor Android) kernels. Unchanged from ztConflo: no Mesa GPU
  driver, no ztMETRO.
- 32-bit phones.
- A stable in-kernel ABI. Kernel and modules always ship together in the
  device layer.
- Wrapping what Linux already standardises (see the next section).

## What is not in ztOSIAL

Standard Linux interfaces are used directly by the GSI, on every phone:

| Area | Standard used | Device layer's job |
|---|---|---|
| Display scanout | DRM/KMS, Wayland (wlroots) | a working DRM driver |
| GPU | Mesa (freedreno, panfrost, panthor…) | the kernel driver, firmware |
| Touch, buttons | evdev / libinput | drivers; quirks in `/vendor/ztos/udev` |
| Audio streams | ALSA, PipeWire, ALSA UCM | driver, UCM profile |
| Wi-Fi | NetworkManager, cfg80211 | driver, firmware |
| Bluetooth | BlueZ | driver, firmware, address setup at boot |
| Camera | libcamera | driver, IPA tuning (when it exists) |
| Storage, USB gadget | block devices, configfs | partitions, gadget UDC name in the manifest |

Device bring-up (loading firmware, setting the Bluetooth address, starting a
Qualcomm `rmtfs`) is a systemd unit in the device layer, not an interface.

## The interfaces

Each interface is a D-Bus interface on the system bus, named
`org.ztos.ial.<Area><Major>`, with its spec as introspection XML in
`ztos-ial/spec/`. Why D-Bus:

- Language-neutral: porters write backends in C, Python or Rust.
- Process isolation, as in Treble: a crashing backend restarts under systemd
  and does not take ztMETRO with it.
- Introspection, polkit for privileged calls, bus activation for backends
  that are only needed sometimes.
- ztOS already depends on it (BlueZ, NetworkManager, logind).

Hot paths stay off the bus. A high-rate stream (sensor samples, modem audio)
is a file descriptor passed once over D-Bus, then read directly. Policy loops
(zrnperfd, every 250 ms) read sysfs paths the backend names, rather than make
a D-Bus call per sample.

Version rules: a major version (`Power1` → `Power2`) breaks compatibility and
is a new interface; both can be served during a transition. Minor additions
(new methods, properties, signals) raise the `Version` property and never
remove anything.

### Version 1 set

| Interface | Required | Covers | Generic backend | S9 backend (today's code) |
|---|---|---|---|---|
| `Device1` | yes | model, codename, manifest, capabilities, form factor, scale | from manifest | from manifest |
| `Power1` | yes | battery (capacity, current, voltage, temperature, status), charger (online, type, input limit), charge control | `power_supply` class | max1720x + max77705, `zrn-charge`, `zboot-charge-hold` |
| `Perf1` | yes | CPU topology and frequency tables, per-cluster caps by cores online, cores that must stay online, idle-state constraints, thermal sensors and trip points, GPU devfreq node | cpufreq, thermal, devfreq; conservative caps | `s9p_cpufreq`, `zrn-hotplug`, `zrn-cpuidle` (mask 0x0c), big-core caps |
| `Display1` | yes | brightness on a 0..1 perceptual scale to the panel's units, panel power, ambient-light curve | `backlight` class, linear | `ztos-panel-bl`, AOR table, `ztos-panel-selfmask` |
| `Sleep1` | yes | suspend method (s2idle, deep, SoC sleep), wake sources, inhibitors, "safe to sleep" checks, resume hooks | `systemd-sleep`, s2idle | `zrn-sleepd` (SYS_SLEEP, BT wake, Wi-Fi quirk) |
| `Sensors1` | no | accelerometer, gyroscope, light, proximity, magnetometer, steps; claim/release; fd stream | iio / `iio-sensor-proxy` | `ztoscsf-sensord`, SSP hub |
| `Haptics1` | no | named patterns (tap, click, notify), amplitude, duration | evdev force feedback | `zrn_haptic` |
| `Lights1` | no | notification LED colour and blink, torch | `leds` class | `zrn_led` |
| `Modem1` | no | radio power, SIM, network, data, SMS, calls, signal | ModemManager | `ztoscorenetworkingd`, `zrn-modem` |
| `CallAudio1` | no | voice-call route (earpiece, speaker, headset, Bluetooth), mute, in-call volume | ALSA UCM `Voice Call` verb | ABOX voice path, CP VSS, `ztoscirrusaudio` |
| `AudioDevice1` | no | speaker protection and calibration, amp health, jack and button state | none (nothing to do) | `ztos-speaker-cal`, DSM, `snd-zrn-abox` parameters |
| `Accel1` | no | an inference accelerator for small models (IntelligentBoost) | CPU | `zrn-score` (SCORE DSP) |
| `Android1` | no | what the Android container needs from the device: GPU mode for Waydroid (`gbm`, `minigbm`), codec hints, sensor and haptic bridges, memory budget | from kernel config and manifest | manifest values used today in `waydroid.cfg` |

A capability the device lacks is absent from the manifest. ztMETRO and the
apps ask `Device1.Capabilities` and hide what is not there (the dialer
without `Modem1`, the auto-brightness toggle without a light sensor), instead
of probing module names as they do now.

### Client side

`libztos-ial` (C, with Python bindings for the SDK) wraps the interfaces:
connect, version check, typed calls, change signals. ztMETRO, the apps and the
generic services use only this library, never a device path. ztOS SDK apps
get the same through `ztos.ial`.

## The device manifest

Every device layer ships `/vendor/ztos/manifest.toml`:

```toml
[device]
codename = "samsung-starlte"
name = "Samsung Galaxy S9"
form_factor = "phone"
scale = 2.5

[gsi]
min = "0.2.0"                 # oldest GSI this layer works with

[ial.Power1]
backend = "vendor"            # vendor | generic
service = "ztos-ial-power-starlte.service"
version = 1

[ial.Perf1]
backend = "vendor"
service = "ztos-ial-perf-starlte.service"
version = 1

[ial.Display1]
backend = "generic"           # generic backends need only parameters
node = "/sys/class/backlight/s9p-panel"
curve = "table:/vendor/ztos/brightness.csv"

[ial.Modem1]
backend = "vendor"
service = "ztos-ial-modem-starlte.service"
version = 1

[android]
binder = "binderfs"           # binderfs | none
gralloc = "gbm"
memory_budget_mb = 1600

[boot]
usb_gadget_udc = "10c00000.dwc3"
```

`ztos-ial check` compares the manifest against the GSI's required interfaces
and versions. ztConflo runs it at build time and refuses an image that fails;
the GSI runs it at boot and shows the gaps in Settings > About.

## Image layout

Version 1 keeps one root filesystem, because most phones flash ztOS into one
partition (`userdata`). Ownership is by package, so the two halves can still
update apart:

| Path | Owner | Contents |
|---|---|---|
| `/usr`, `/etc` defaults | GSI packages (`ztos-*`) | ztMETRO, apps, SDK, generic services, generic backends, Waydroid and ATL |
| `/vendor` | device packages (`ztos-vendor-<codename>`) | manifest, backends, units, udev rules, UCM profiles, brightness tables, firmware overrides |
| `/usr/lib/modules/<kver>`, `/boot` | device packages (`ztos-kernel-<codename>`) | kernel, modules, dtb, initramfs |
| `/etc`, `/var`, `/home` | the user | settings and data |

A device unit is installed as `/vendor/ztos/systemd/*.service` and linked in
by a generator, so the GSI's `/usr/lib/systemd` holds no device units.

Version 2 makes the split physical where the phone allows it: the GSI as a
read-only erofs image mounted on `/usr`, the device layer as a second image
on `/vendor`, with A/B slots for updates. Swapping the GSI image is then the
whole OS update, as on Android.

## Waydroid in every GSI

The stripped Waydroid (`android/waydroid/`) becomes part of the GSI.

- Package `ztos-waydroid`: Waydroid, our services (`ztos-waydroid-boot`,
  `-session`, `-network`, `-audio-reconnect`), the launcher, the background
  policy, the storage repair, the app-list sync, the `~/Android` link.
- The stripped system image is built by `strip-image.sh` from the pinned
  Waydroid Android 13 image. The GSI ships a recipe, not the image: a
  first-boot unit downloads the pinned image, checks its SHA-256, strips it
  and installs it in the background. Until it finishes, Android apps show as
  "preparing". (Shipping the stripped image prebuilt is an open question
  below.)
- On by default when the kernel has binderfs (`[android] binder` in the
  manifest, checked against the running kernel). Without binder, Waydroid is
  installed but hidden, and ATL still runs Android apps.
- Device-specific values (gralloc mode, memory budget, which sensors and
  haptics to bridge) come from `Android1` and the manifest, not from a
  hand-edited `waydroid.cfg`.
- Required kernel options are part of the GSI's kernel contract (below);
  ztConflo checks them in the kernel it builds or reuses.

## Kernel contract

The GSI needs these from any device kernel. ztConflo checks them from the
built kernel's config; `ztos-ial check` checks them at boot.

| Need | Options | Without it |
|---|---|---|
| systemd, cgroups v2, namespaces | `CGROUPS`, `MEMCG`, `CPUSETS`, `NAMESPACES`, `PSI` | no boot (hard requirement) |
| GPU | the Mesa driver's kernel side | no ztMETRO (hard, already enforced) |
| zram, PSI memory pressure | `ZRAM`, `PSI` | memory policy off |
| Waydroid | `ANDROID_BINDER_IPC`, `ANDROID_BINDERFS`, `MEMFD_CREATE`, `VETH`, `BRIDGE`, `NF_TABLES`, `NETFILTER_XT_*` | Waydroid hidden |
| USB networking | `USB_CONFIGFS_NCM` or `_ECM`, `_RNDIS` | no SSH over USB |
| Evdev force feedback | `INPUT_FF_MEMLESS` | generic haptics off |

## Repositories

| Repository | Contents | Released as |
|---|---|---|
| `ztos-core` | ztMETRO, apps, SDK, generic services (perf policy, memory policy, store, updater), Android runtimes (ATL glue, `ztos-waydroid`), `os/` package lists, overlays and wallpapers | `ztos-*` pacman packages, GSI |
| `ztos-ial` | interface specs (XML), `libztos-ial` and Python bindings, `ztos-ial check` and `ztos-ial test`, generic backends, porting guide | `ztos-ial*` packages, part of the GSI |
| `ztos-device-samsung-starlte` | kernel patches and config, device tree, out-of-tree modules (abox, bbd, haptics, LED, modem, SCORE, hotplug, cpuidle), firmware, S9 backends, units, manifest, boot image build (uniLoader) | `ztos-kernel-starlte`, `ztos-vendor-starlte` |
| `ztos-build` | GSI assembly, release signing, the pacman repository, the installer (`installer/ztos`), QEMU target | GSI images, installer |
| `ztconflo` | unchanged role: codename in, flashable image out | — |
| `ztos-devices` | the registry; gains `[ial]`, `[android]` and `[source.native]` | — |

The QEMU target becomes a device layer too (`ztos-device-qemu-virt`), so the
emulator tests the same GSI as the phone.

What moves where, from today's `ztOSMobile`:

| Today | Goes to |
|---|---|
| `ztmetro/` (shell, apps), `sdk/`, `apps/`, `os/` (except `overlay-starlte`, `packages/starlte`) | `ztos-core` |
| `android/waydroid/`, `android/atl/`, `os/overlay/usr/local/bin/ztos-android` | `ztos-core` (`ztos-waydroid`, `ztos-atl`) |
| `ztmetro/perfd` | `ztos-core` as the policy engine; topology, caps and sensors read from `Perf1` |
| `ztmetro/sensord`, `ztmetro/modemd`, `ztmetro/csf` | split: client side to `ztos-core`, S9 backends to the device repo |
| `kernel/`, `scripts/build-boot.sh`, `initramfs/`, `firmware/`, `prebuilts/modules` | `ztos-device-samsung-starlte` |
| `audio/`, `sensors/`, `haptics/`, `leds/`, `modem/`, `score/`, `power/`, `bluetooth/`, `camera/` | `ztos-device-samsung-starlte` |
| `rootfs/overlay` | split by file: generic to `ztos-core`, S9 to the device repo |
| `installer/` | `ztos-build` |
| `third_party/` | stays with whichever repo uses it (the S9+ port and the vendor kernel with the device repo) |

History: each repository is cut from `ztOSMobile` with `git filter-repo`
on its paths, so history follows the files. `ztOSMobile` stays as an
archive with a pointer to the new repositories.

## ztConflo

ztConflo keeps its job and its resolution order (registry, then
postmarketOS). What changes is what it assembles.

New pipeline:

1. **GSI.** Take the GSI for the requested release: download the signed GSI
   (or build it once with `ztos-build`), verify it, cache it in
   `~/.cache/ztconflo/gsi/<version>/`. Shared by every phone, so building a
   second phone does not rebuild ztMETRO under qemu.
2. **Kernel side.** As now: `origin = "pmos"` builds the pmaports kernel,
   firmware and initramfs; `origin = "native"` installs `ztos-kernel-<codename>`
   from the ztOS repository, or builds it from `[source.native]`.
3. **Kernel contract.** Read the kernel config; check the table above. Hard
   failures stop the build; Waydroid and other soft gaps are written into the
   manifest and reported.
4. **Device layer.** Native phones: install `ztos-vendor-<codename>`.
   postmarketOS phones: generate a device layer from the registry entry:
   a manifest with generic backends, `[userspace].daemons` as vendor units,
   the entry's `overlay/` under `/vendor`, and UCM and udev files from the
   pmaports device package.
5. **Assemble.** Unpack the GSI, add the device layer, modules and firmware,
   configure (user, hostname, `[ztmetro]`), and run `ztos-ial check` inside the
   root under qemu.
6. **Images.** `boot.img` and `rootfs.img` as today; later, `system.img` and
   `vendor.img` for phones with room for version 2.

Registry schema additions:

```toml
[source.native]               # origin = "native"
repo = "https://github.com/Zerone-Laboratories/ztos-device-samsung-starlte"
commit = "<sha>"

[ial]                         # overrides for the generated manifest (pmos phones)
Display1 = { node = "/sys/class/backlight/backlight", curve = "gamma:2.2" }
Haptics1 = { backend = "generic", device = "pmic_vib" }

[android]
binder = "binderfs"
gralloc = "gbm"
```

`ztconflo promote` adds `ztos-ial test` to the hardware checklist: each
manifest interface is called and checked (battery reports, brightness moves,
a haptic pulse is felt, the modem registers). A phone reaches `tested` only
when every interface its manifest declares passes.

## Cross-porting

A postmarketOS phone with mainline support becomes a ztOS phone with no
device code at all: GSI + generated device layer + generic backends. When a
porter needs more (a better brightness curve, a vendor modem), the path is:

1. Override parameters in the registry entry's `[ial]` table.
2. When parameters are not enough, write a backend for that one interface in
   a device repository, and switch the entry to `origin = "native"` for that
   layer.
3. Promote; the entry moves `untested` → `boots` → `tested`.

The S9 is the other direction: a fully native device whose backends are
examples for the porting guide. Because both kinds of phone run the same GSI,
an app or ztMETRO fix reaches every phone in the next GSI release.

## Migration plan

Each step leaves the S9 working and is its own release-candidate build.

1. **Spec.** Write the version 1 interface XML and `ztos-ial check`. No
   behaviour change.
2. **Read-only interfaces first.** `Device1`, `Power1`, `Display1`: S9
   backends wrap today's paths; ztMETRO, Power Management and Settings switch
   to `libztos-ial`. The generic backends are tested on the QEMU target.
3. **Policy interfaces.** `Perf1`, `Sleep1`: zrnperfd and zrn-sleepd split
   into generic policy (core) and S9 backend (device repo). IntelligentBoost,
   the thermal and power limits move with the policy.
4. **Optional interfaces.** `Sensors1`, `Haptics1`, `Lights1`, `Modem1`,
   `CallAudio1`, `AudioDevice1`, `Accel1`, `Android1`.
5. **Packages and `/vendor`.** Package the GSI and the S9 device layer;
   install the S9 from them.
6. **Waydroid in the GSI.** `ztos-waydroid` with the first-boot image
   recipe; on by default.
7. **Split repositories** with `git filter-repo`.
8. **ztConflo** builds from the GSI and generated device layers; first
   postmarketOS phone through the new pipeline to `boots`.
9. **BETA-1**: GSI 0.2.0 and the S9 device layer released together.

## Open questions

- Where do the pacman repository and signed GSIs live: GitHub releases or
  self-hosted (already open in ztConflo's spec)?
```
## Appendix Reference: `ztOS devices/samsung-starlte/layer.sh`
```
# The Galaxy S9 (starlte) device layer, run by the installer inside the build
# namespace after the GSI part, with $R (the root), $DEVSRC (this folder:
# vendor/, overlay/, packages.txt), $DEVROOT (the device repository: kernel/,
# firmware/, prebuilts/...; ztOSMobile itself before the split), $P (pacman),
# step and ch (run in the root). Everything here is the S9's own: the GSI
# carries none of it.
D=$DEVSRC

step "adding the Galaxy S9 device layer"
# (packages.txt went in with the GSI's packages, and the kernel was held
# back from pacman before the first update: build.py)

# ztOSIAL: the manifest and the S9's backends
install -d "$R/vendor/ztos"
cp -a "$D/vendor/ztos/." "$R/vendor/ztos/"
chown -R 0:0 "$R/vendor"

cp -a "$D/overlay/." "$R/"                   # the phone's own: charger, panel, sensor hub, modem, sleep
if [ -f "$R/etc/fstab" ]; then
	sed -i 's/\([[:space:]]\)default\([,[:space:]]\)/\1defaults\2/g' "$R/etc/fstab"
fi
# the panel's brightness table is made from its calibration (ztos-panel-bl)
install -Dm755 "$DEVROOT/kernel/s9p-bl-table.py" "$R/usr/local/lib/ztos/s9p-bl-table.py"
# SYS_SLEEP needs its backend and RTC/TMU helpers as well as the daemon.
PW=$R/usr/local/libexec/ztos-power
install -d "$PW/mif-trial"
install -m755 "$DEVROOT/third_party/s9plus/extras/debug-tools/files/usr/local/sbin/s9p-acpm" "$PW/s9p-acpm"
install -m755 "$DEVROOT/power/rtc/initialize-calendar.py" \
	"$DEVROOT/power/suspend/load-acpm-tmu.py" "$PW/mif-trial/"
install -m644 "$DEVROOT/prebuilts/power/zrn-sleep-init.ko" \
	"$DEVROOT/prebuilts/power/zrn-exynos-rtc.ko" \
	"$DEVROOT/prebuilts/power/exynos9810_acpm_tmu.fw" "$PW/mif-trial/"
# the cameras: loaded by hand with zrn-cam-probe, never at boot
install -Dm755 "$DEVROOT/camera/driver/zrn-cam-probe" "$R/usr/local/sbin/zrn-cam-probe"
install -Dm644 "$DEVROOT/camera/driver/90-zrn-cam.rules" "$R/etc/udev/rules.d/90-zrn-cam.rules"
if [ -f "$DEVROOT/camera/driver/zrn-cam.ko" ]; then
	install -Dm644 "$DEVROOT/camera/driver/zrn-cam.ko" "$R/var/lib/zrn-cam/zrn-cam.ko"
else
	echo "WARNING: no camera/driver/zrn-cam.ko: this image has no camera driver" >&2
fi
install -Dm644 -t "$R/usr/lib/firmware/brcm" "$DEVROOT"/firmware/bcmdhd* "$DEVROOT"/firmware/nvram*
install -Dm644 "$DEVROOT/third_party/s9plus/firmware/bcm4361B2_semco.hcd" \
	"$R/usr/lib/firmware/brcm/BCM.samsung,starlte.hcd"
for f in "$DEVROOT"/firmware/calliope_*.bin; do
	[ -f "$f" ] && install -Dm644 -t "$R/usr/lib/firmware" "$f"
done
install -d "$R/usr/lib/modules/7.1.0-zboot/extra"
install -d "$R/usr/local/lib"
if [ -f "$DEVROOT/modem/zrn-modem/zrn-modem.ko" ]; then
	install -m644 "$DEVROOT/modem/zrn-modem/zrn-modem.ko" "$R/usr/local/lib/zrn-modem.ko"
	install -m644 "$DEVROOT/modem/zrn-modem/zrn-modem.ko" "$R/usr/lib/modules/7.1.0-zboot/extra/"
elif [ -f "$DEVROOT/prebuilts/modules/zrn-modem.ko" ]; then
	install -m644 "$DEVROOT/prebuilts/modules/zrn-modem.ko" "$R/usr/local/lib/zrn-modem.ko"
	install -m644 "$DEVROOT/prebuilts/modules/zrn-modem.ko" "$R/usr/lib/modules/7.1.0-zboot/extra/"
fi
MODULES="$DEVROOT/prebuilts/modules/*.ko $DEVROOT/power/idle/zrn-cpuidle.ko $DEVROOT/haptics/zrn-haptic.ko
	$DEVROOT/power/hotplug/zrn-hotplug.ko $DEVROOT/leds/zrn-led.ko $DEVROOT/sensors/driver/zrn-bbd.ko
	$DEVROOT/audio/driver/snd-zrn-abox.ko $DEVROOT/audio/modules/*.ko $DEVROOT/score/driver/zrn-score.ko"
for k in $MODULES; do
	[ -f "$k" ] && install -m644 "$k" "$R/usr/lib/modules/7.1.0-zboot/extra/"
done
if [ -f "$DEVROOT/build/linux-7.1/out/modules.builtin" ]; then
	install -m644 "$DEVROOT/build/linux-7.1/out/modules.builtin" "$R/usr/lib/modules/7.1.0-zboot/"
	install -m644 "$DEVROOT/build/linux-7.1/out/modules.builtin.modinfo" "$R/usr/lib/modules/7.1.0-zboot/"
fi
ch depmod -a 7.1.0-zboot > /dev/null 2>&1 || true
for moddir in "$R"/usr/lib/modules/*; do
	[ -d "$moddir" ] || continue
	kver=$(basename "$moddir")
	[ "$kver" = "7.1.0-zboot" ] && continue
	install -d "$moddir/extra"
	for k in $MODULES; do
		[ -f "$k" ] && install -m644 "$k" "$moddir/extra/"
	done
	ch depmod -a "$kver" > /dev/null 2>&1 || true
done
chmod 755 "$R"/usr/local/sbin/* 2>/dev/null || true

DEVICE_UNITS="zboot-boot-ok zboot-usb-gadget zboot-firstboot zboot-charge-hold zrn-charge zrn-cpuidle ztoscirrusaudio
	ztoscsf-sensorhub ztoscsf-sensord ztoscorenetworking-modem ztoscorenetworking zrnperfd zrn-sleepd
	ztos-panel-selfmask ztos-panel-bl zrn-bluetooth bluetooth ztos-gnss-gate ztos-gnss-lto.timer ztos-waydroid-location"
```
## Appendix Reference: `ztOS devices/samsung-starlte/vendor/ztos/ial/starlte.py`
```
"""ztOSIAL backends for the Galaxy S9 (starlte), for what generic Linux does
not cover: the panel's brightness table, Exynos SoC sleep (zrn-sleepd), the
SSP sensor hub (ztoscsf-sensord), the Shannon modem (ztoscorenetworkingd),
the ABOX DSP's call routes and speaker protection, and the SCORE DSP.

Each class wraps what the S9 already had; nothing here drives hardware
directly that its own daemon did not.
"""
import os
import subprocess
import time

from ztos_ial.backends import Backend, NotSupported, exists, read, read_int
from ztos_ial.backends import generic


def tell(pipe, line):
    """A line down one of the S9 daemons' control pipes (they read lines)."""
    try:
        fd = os.open(pipe, os.O_WRONLY | os.O_NONBLOCK)
    except OSError as error:
        raise NotSupported(f'{pipe}: {error.strerror}') from None
    try:
        os.write(fd, (line.rstrip('\n') + '\n').encode())
    finally:
        os.close(fd)


def key_values(path):
    values = {}
    for line in (read(path, '') or '').splitlines():
        key, sep, value = line.partition('=')
        if sep:
            values[key.strip()] = value.strip()
    return values


# ---- Display1: the S6E3HA8's brightness -------------------------------------

class Display(generic.Display):
    """With its full table loaded (ztos-panel-bl, /run/ztos-panel-bl) the panel
    takes every level of it; without, only the AOR register, and the shell
    dims the picture for the rest (ztmetro.c, BL_TABLE and BL_S9)."""

    def props(self):
        values = super().props()
        values['Mode'] = 'table' if exists('/run/ztos-panel-bl') else 'aor'
        values['Curve'] = 'table:' + self.config.get('nits_path', '') if values['Mode'] == 'table' else 'linear'
        return values


# ---- Sleep1: zrn-sleepd -----------------------------------------------------

SLEEP_STATE = '/var/lib/zrn-sleep/enabled'
SLEEP_STATUS = '/run/zrn-sleepd/status'
SLEEP_INHIBIT = '/run/zrn-sleepd/inhibit'
INHIBIT_S = 300         # an inhibitor's file lasts this long unless renewed
RENEW_S = 60


class Sleep(Backend):
    """An inhibitor is a timed-ial-N file in zrn-sleepd's inhibit directory
    that lasts INHIBIT_S and is renewed every RENEW_S while its caller is on
    the bus: a client that crashes, or ztos-iald itself, no longer holds the
    phone awake until a reboot. It goes at once when the caller's name does
    (NameOwnerChanged)."""
    interface = 'Sleep1'
    poll_s = 10

    def __init__(self, config, manifest):
        super().__init__(config, manifest)
        self.held = {}          # cookie: (sender or None, its subscription id)
        self.renewing = False

    def props(self):
        status = key_values(SLEEP_STATUS)
        held = sorted(os.listdir(SLEEP_INHIBIT)) if os.path.isdir(SLEEP_INHIBIT) else []
        return {'Method': 'soc', 'Enabled': exists(SLEEP_STATE), 'State': status.get('state', 'unknown'),
                'Inhibitors': held}

    def m_SetEnabled(self, enabled):
        subprocess.run(['/usr/local/sbin/zrn-sleepd', 'enable' if enabled else 'disable'],
                       check=True, timeout=20)

    @staticmethod
    def _path(cookie):
        return os.path.join(SLEEP_INHIBIT, f'timed-ial-{cookie}')

    @staticmethod
    def _stamp(cookie, text=None):
        """Write (or renew) the file atomically: its mtime is when it lapses,
        set before it appears, so zrn-sleepd never sees it expired."""
        os.makedirs(SLEEP_INHIBIT, exist_ok=True)
        tmp = os.path.join(os.path.dirname(SLEEP_INHIBIT), f'.ial-{cookie}.tmp')
        if text is None:
            try:
                with open(Sleep._path(cookie)) as stream:
                    text = stream.read()
            except OSError:
                text = ''
        with open(tmp, 'w') as stream:
            stream.write(text)
        expiry = time.time() + INHIBIT_S
        os.utime(tmp, (expiry, expiry))
        os.replace(tmp, Sleep._path(cookie))

    def m_Inhibit(self, who, why):
        cookie = 1
        while cookie in self.held or exists(self._path(cookie)) or \
                exists(os.path.join(SLEEP_INHIBIT, f'ial-{cookie}')):
            cookie += 1
        sender = self.sender
        self._stamp(cookie, f'{who}: {why} ({sender or "unknown caller"})\n')
        watch = None
        if sender and self.connection is not None:
            from gi.repository import Gio
            watch = self.connection.signal_subscribe(
                'org.freedesktop.DBus', 'org.freedesktop.DBus', 'NameOwnerChanged',
                '/org/freedesktop/DBus', sender, Gio.DBusSignalFlags.NONE,
                lambda *args: self._gone(args[5].unpack()), None)
        self.held[cookie] = (sender, watch)
        if not self.renewing:
            from gi.repository import GLib
            self.renewing = True
            GLib.timeout_add_seconds(RENEW_S, self._renew)
        return cookie

    def _gone(self, args):
        name, _old, new = args
        if new:
            return
        for cookie, (sender, _watch) in list(self.held.items()):
            if sender == name:
                self.m_Uninhibit(cookie)

    def _owned(self, sender):
        if not sender or self.connection is None:
            return True
        from gi.repository import Gio, GLib
        try:
            reply = self.connection.call_sync(
                'org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                'NameHasOwner', GLib.Variant('(s)', (sender,)), GLib.VariantType('(b)'),
                Gio.DBusCallFlags.NONE, 1000, None)
            return reply.unpack()[0]
        except Exception:
            return True     # the bus did not answer: keep it, it lapses anyway

    def _renew(self):
        for cookie, (sender, _watch) in list(self.held.items()):
            if not self._owned(sender):
                self.m_Uninhibit(cookie)    # gone without a signal reaching us
                continue
            try:
                self._stamp(cookie)
            except OSError:
                pass
        self.renewing = bool(self.held)
        return self.renewing

    def m_Uninhibit(self, cookie):
        cookie = int(cookie)
        _sender, watch = self.held.pop(cookie, (None, None))
        if watch is not None and self.connection is not None:
            self.connection.signal_unsubscribe(watch)
        for path in (self._path(cookie), os.path.join(SLEEP_INHIBIT, f'ial-{cookie}')):
            try:
                os.unlink(path)
            except FileNotFoundError:
                pass


# ---- Sensors1: the sensor hub, through ztoscsf-sensord ----------------------

SENSORS = '/run/zrn-sensors'


class Sensors(Backend):
    interface = 'Sensors1'

    def available(self):
        return exists(os.path.join(SENSORS, 'light'))

    def props(self):
        return {'Available': ['light'] if self.available() else []}

    def m_Read(self, sensor):
        if sensor != 'light' or not self.available():
            raise NotSupported(sensor)
        text = read(os.path.join(SENSORS, 'light'), '') or ''
        return [float(text.split()[0])] if text.split() else [0.0]

    def m_SetAutoBrightness(self, enabled):
        tell('/run/ztoscsf-sensord.ctl', 'auto on' if enabled else 'auto off')


# ---- Modem1: ztoscorenetworkingd --------------------------------------------

MODEM_STATUS = '/run/ztoscorenetworking/status'
MODEM_CTL = '/run/ztoscorenetworking.ctl'


class Modem(Backend):
    interface = 'Modem1'
    poll_s = 5

    def available(self):
        return exists(MODEM_STATUS)

    def props(self):
        s = key_values(MODEM_STATUS)
        bars = int(s.get('bars', '0') or 0)
        return {
            'Present': self.available(), 'Powered': s.get('airplane', '1') != '1',
            'SimState': s.get('sim', 'absent') or 'absent', 'Operator': s.get('operator', ''),
            'Signal': max(0, min(100, bars * 25)), 'Technology': s.get('tech', ''),
            'Registration': s.get('registered', 'none') or 'none',
            'DataEnabled': s.get('data_on', '0') == '1', 'DataConnected': s.get('data', '0') == '1',
            'CallState': s.get('call', 'idle') or 'idle', 'CallNumber': s.get('call_number', ''),
        }

    def m_SetPowered(self, powered):
        tell(MODEM_CTL, 'airplane off' if powered else 'airplane on')

    def m_SetDataEnabled(self, enabled):
        tell(MODEM_CTL, 'data on' if enabled else 'data off')

    def m_Dial(self, number):
        tell(MODEM_CTL, 'call ' + number.split()[0])

    def m_Answer(self):
        tell(MODEM_CTL, 'answer')

    def m_Hangup(self):
        tell(MODEM_CTL, 'hangup')

    def m_SendSms(self, number, text):
        escaped = text.replace('\\', '\\\\').replace('\n', '\\n').replace('\t', '\\t')
        tell(MODEM_CTL, f'smse {number.split()[0]} {escaped}')


# ---- CallAudio1: the voice path in the ABOX, through the modem daemon -------

class CallAudio(Backend):
    interface = 'CallAudio1'

    def __init__(self, config, manifest):
        super().__init__(config, manifest)
        self.route = 'earpiece'

    def available(self):
        return exists(MODEM_STATUS)

    def props(self):
        return {'Route': self.route, 'Routes': ['earpiece', 'speaker'], 'Muted': False}

    def m_SetRoute(self, route):
        if route not in ('earpiece', 'speaker'):
            raise NotSupported(route)
        tell(MODEM_CTL, 'speaker on' if route == 'speaker' else 'speaker off')
        self.route = route

    def m_SetMuted(self, muted):
        raise NotSupported('mute is not wired on this phone yet')


# ---- AudioDevice1: snd-zrn-abox's own state ---------------------------------

ABOX = '/sys/module/snd_zrn_abox/parameters'


class AudioDevice(Backend):
    interface = 'AudioDevice1'
    poll_s = 30

    def available(self):
        return os.path.isdir(ABOX)

    def props(self):
        details = {}
        if os.path.isdir(ABOX):
            for name in ('fast_rebuilds', 'mixp_flushes', 'dsp_restarts', 'watchdog_recoveries',
                         'ipc_retries', 'dsm_temp', 'aud_cycles'):
                value = read(os.path.join(ABOX, name))
                if value is not None:
                    details[name] = value
        return {
            'SpeakerProtection': read_int(os.path.join(ABOX, 'dsm_temp')) > 0,
            # ztos-speaker-cal hands the module EFS's factory values at boot
            'Calibrated': (read(os.path.join(ABOX, 'dsm_rdc'), '0,0') or '0,0').replace('0', '').strip(',') != '',
            'AmpHealthy': read_int(os.path.join(ABOX, 'watchdog_recoveries')) == 0,
            'Details': details,
        }


# ---- Accel1: the SCORE vision DSP (zrn-score) -------------------------------

class Accel(Backend):
    interface = 'Accel1'

    def available(self):
        return exists('/dev/score')

    def props(self):
        return {'Engine': 'score' if self.available() else 'cpu', 'Available': self.available(),
                'DevicePath': '/dev/score' if self.available() else ''}
```
## Appendix Reference: `ztOS installer/README.md`
```
# Installing ztOS

This guide installs **ztOS BETA-1.3**. The release version is recorded in the
repository's `VERSION` file.

ztOS is a phone operating system: the ztMETRO shell on Arch Linux ARM, with
its own apps, an updater and the ztOS SDK. `ztos` builds it and installs it,
either into an emulator on your computer or onto a Samsung Galaxy S9.

```
installer/ztos                      the guided installer (asks for mode, target, and user)
installer/ztos install --mode build-install  build locally and install immediately
installer/ztos install --mode build-store    build locally and store image for later
installer/ztos emulator             start the emulator again later
installer/ztos guide                how installing on the phone goes, step by step
installer/ztos doctor               is this computer ready?
installer/ztos build --target gsi   the generic system image alone (for ztConflo)
```

> **Default Credentials:**
> - **Username:** `zerone`
> - **Password:** `toor` (has full `sudo` privileges)


## What you need

A Linux computer (x86-64 or ARM), about 15 GB free, and an internet
connection: the build downloads Arch Linux ARM and about 2 GB of packages. On
Arch Linux:

```
sudo pacman -S --needed util-linux libarchive dosfstools mtools e2fsprogs \
    qemu-user-static qemu-user-static-binfmt qemu-system-aarch64 edk2-aarch64 \
    qemu-hw-display-virtio-gpu qemu-hw-display-virtio-gpu-gl \
    qemu-hw-display-virtio-gpu-pci qemu-hw-display-virtio-gpu-pci-gl qemu-ui-gtk qemu-ui-opengl
```

The build never needs `sudo`. It runs in a user namespace, so your account
needs a subordinate ID range in `/etc/subuid` and `/etc/subgid` (most
distributions add one per user). ARM programs run through qemu-user, so a
build takes 30–60 minutes.

Instead of the `pacman` packages above, run the installer from the repository's
Nix development shell. It supplies QEMU, the aarch64 UEFI firmware, and the
image and build tools:

```sh
nix develop
./installer/ztos install --target qemu
```

On x86-64 hosts you still need `qemu-user-static-binfmt` on Arch Linux, or
`boot.binfmt.emulatedSystems = [ "aarch64-linux" ];` on NixOS.

## Trying it in the emulator

```
installer/ztos install --target qemu
```

It asks for a user name, a password, the phone's name and your time zone,
builds ztOS, and writes it to a disk image in `build/ztos/qemu/`. Then it
starts a window shaped like a phone (540×1110).

- **The mouse is your finger.** Click to tap, drag to swipe, hold to hold.
- **Escape** is the phone's back button.
- **The computer's keyboard** types, or use the on-screen one.
- **ssh** into it with `ssh -p 2222 <user>@localhost`.

The emulator has no modem, sensors or battery, so the phone-only parts of
ztOS stay off there.

## Installing on a Galaxy S9 (SM-G960, "starlte")

> **Read the [known quirks](../README.md#known-quirks) first** (the modem and sensor hub sometimes need a pass through TWRP).
>
> **This erases the phone.** Android and everything in the phone's user data
> are replaced. The phone's identity (IMEI and modem calibration, in the EFS
> partitions) is never touched.

```
installer/ztos guide                 read this first
installer/ztos install --target starlte
```

1. **Unlock the bootloader and put TWRP in RECOVERY.** In Android: Settings >
   Developer options > OEM unlocking. Then, from download mode (Volume Down
   + Bixby + Power), flash TWRP for starlte with Odin or Heimdall.
2. **Back up what you want to keep.**
3. **Start TWRP:** power off, then hold Volume Up + Bixby + Power. Plug the
   phone into the computer (`adb devices` shows it as `recovery`).
4. **Run the installer.** It builds ztOS's boot image and system, then:
   - builds the Galaxy S9 boot image with WLAN enabled; the build applies the
     Exynos9810 PCIe and pinctrl resume fixes automatically
   - asks before writing the boot image to BOOT, and reads it back to check it
   - asks you to **type `ERASE`** before writing the system to USERDATA, in
     256 MiB pieces that are each checked (if the cable comes out, run it
     again and it carries on)
   - offers to restart the phone
5. **The first start takes about a minute** while ztOS grows to fill the
   storage. Then the Welcome app shows how ztOS is used.

The phone image arms `zboot-firstboot.service` on every build, including
reused build trees. It expands the ext4 filesystem to fill the existing
USERDATA partition. Failed initialization keeps its marker so the next boot
retries. Check the result with `df -h /`.

If the phone ever fails to start, it falls back to TWRP by itself. Run the
installer again from step 3.

The Wi-Fi resume support is part of the phone kernel/device tree, not a
separate package. A fresh install that rebuilds the boot image includes it.
Choosing to reuse a previously built `out/ztos-boot.img` reuses that image as
is; rebuild it from the current source to include later kernel fixes.

## What you get

| | |
|---|---|
| Shell | ztMETRO, and only ztMETRO: no other desktop is installed |
| First start | Welcome: Start and tiles, getting around (back, the app switcher, the action centre, the keyboard), your apps, making apps |
| Apps | Settings, ZrnDevTest, Phone, Messaging, People, Music (eco; streaming and offline playback), GNOME Terminal. No desktop browser |
| Updates | Command-line updater (`ztos-update check` / `apply`) and daily check; the Updates application is not preloaded yet |
| Equalizers | Equalizer applications and EasyEffects are not preinstalled |
| Developing | the ztOS SDK is installed (`ztos-sdk`), with its warm runtime started with the session; see `sdk/README.md` |

## The GSI and device layers (BETA-1)

ztOS is a generic system image (GSI) plus a device layer per phone, meeting
at ztOSIAL (`design/ztOSIAL.md`). Every build is the GSI's part first, then
the target's layer from `devices/<dir>/` (`layer.sh`, `vendor/ztos/manifest.toml`,
`overlay/`, `packages.txt`): `starlte` takes `devices/samsung-starlte`, `qemu`
takes `devices/qemu-virt`.

```
installer/ztos build --target gsi   build/ztos/gsi/ztos-gsi-<version>-aarch64.tar.zst (+ .sha256)
```

The GSI has no user, no kernel and no device layer: ztConflo
(`ztconflo build <phone> --gsi <that tarball>`) adds the phone's. After the
repositories are split, point the installer at a device repository checkout
with `ZTOS_DEVICE=<path>`.

## How the build works

`installer/ztos_installer/build.py`:

1. Unpacks Arch Linux ARM in a user namespace (root and the system users
   mapped onto your subordinate IDs).
2. Runs ARM `pacman` in a chroot through qemu-user to install the packages in
   `os/packages/`.
3. Builds ztMETRO and its apps from `ztmetro/` inside the system.
4. Adds `os/overlay/` (ztOS's identity, session, updater, default tiles,
   fonts), the target's own overlay, the SDK, and ztOS's apps (built from
   selected projects in `os/apps/` and Music in `apps/music/` with the SDK).
5. Creates your account, turns on ztOS's services, and writes:
   - for the emulator, a GPT disk with systemd-boot and the generic kernel
   - for the phone, the system image for USERDATA (the boot image comes from
     `scripts/build-boot.sh`)
```
## Appendix Reference: `ztOS kernel/make-dts.py`
```
#!/usr/bin/env python3
"""Derive the Galaxy S9 (starlte, SM-G960N) device tree from the S9+ port's.

  make-dts.py <exynos9810-star2lte.dts> <out.dts> [--ufs] [--power] [--touch]
              [--gpu] [--decon] [--wlan] [--fallback boot|recovery]

The two phones share the board design; what differs is listed here, and every
edit is asserted, so a changed upstream file fails the build instead of
silently producing an S9+ tree.

  memory     4 GB: the bank at 0x9_00000000 does not exist (bootloader FDT)
  battery    3000 mAh, 4.35 V float (stock battery,chg_float_voltage = 4350)
  fallback   which INFORM3 magic the kernel arms first thing. "boot" means a
             watchdog reset or panic comes up from BOOT; "recovery" from
             RECOVERY. Point it at whichever one holds TWRP.

Blocks are off unless asked for, because a read into a gated or unpowered
block on this SoC is a silent bus hang rather than an error:

  --ufs      the UFS host (the root filesystem lives there)
  --power    MAX77705 PMIC, charger and fuel gauge
  --touch    the S6SY761 touch controller (its rails are cycled by s9p-acpm)
  --gpu      Mali-G72, its power domain and the G3D clock provider
  --decon    DECON scanout, taking the display from the bootloader framebuffer
  --wlan     the PCIe root complex the BCM4361 sits on
"""
import argparse
import sys
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument("src")
ap.add_argument("out")
ap.add_argument("--ufs", action="store_true")
ap.add_argument("--power", action="store_true")
ap.add_argument("--touch", action="store_true")
ap.add_argument("--gpu", action="store_true")
ap.add_argument("--decon", action="store_true")
ap.add_argument("--wlan", action="store_true")
ap.add_argument("--fallback", choices=("boot", "recovery"), default="boot")
args = ap.parse_args()

s = Path(args.src).read_text()


def sub(old, new, count=1):
    global s
    if s.count(old) != count:
        sys.exit(f"make-dts: expected {count}x {old!r}, found {s.count(old)}")
    s = s.replace(old, new)


def enable(marker, count=1):
    """Turn on a node the S9+ build switches with a sed of its own."""
    sub(f'status = "disabled"; /* {marker}-STATUS */',
        f'status = "okay"; /* {marker}-STATUS */', count)


def disable(anchor, count=1):
    """Turn off a node that is on in the source, after its last property."""
    sub(anchor, anchor + '\n\t\t\tstatus = "disabled";', count)


sub('model = "Samsung Galaxy S9+ (SM-G965F)";', 'model = "Samsung Galaxy S9 (SM-G960N)";')
sub('compatible = "samsung,star2lte", "samsung,exynos9810";',
    'compatible = "samsung,starlte", "samsung,exynos9810";')

sub("""		      <0x8 0x80000000 0x80000000>,
		      <0x9 0x00000000 0x80000000>;""",
    """		      <0x8 0x80000000 0x80000000>;""")

sub("energy-full-design-microwatt-hours = <13480000>;", "energy-full-design-microwatt-hours = <11550000>;")
sub("charge-full-design-microamp-hours = <3500000>;", "charge-full-design-microamp-hours = <3000000>;")
sub("voltage-max-design-microvolt = <4400000>;", "voltage-max-design-microvolt = <4350000>;")
sub("constant-charge-current-max-microamp = <2150000>;", "constant-charge-current-max-microamp = <1500000>;")
sub("constant-charge-voltage-max-microvolt = <4400000>;", "constant-charge-voltage-max-microvolt = <4350000>;")

if args.fallback == "boot":
    sub("<0x1406080c 0x12345674>,	/* PMU INFORM3 = recovery */",
        "<0x1406080c 0x12345670>,	/* PMU INFORM3 = normal boot: TWRP sits on BOOT */")

if args.ufs:
    enable("UFS", count=2)
if args.gpu:
    enable("GPU")
if args.decon:
    enable("DECON")
if args.wlan:
    enable("WLAN")
    s += '''
/* PCI restores endpoint configuration in resume_noirq. Restore its GPIO
 * providers first, including WL_REG_ON and PERST# mux/data registers. */
&pinctrl_fsys1 { samsung,noirq-resume; };
&pinctrl_peric0 { samsung,noirq-resume; };
'''

if not args.power:
    disable("""			interrupt-controller;
			#interrupt-cells = <1>;""")
    disable("""			interrupt-parent = <&max77705>;
			interrupts = <0>;""")
    disable("""			interrupt-parent = <&max77705>;
			interrupts = <2>;""")

if not args.touch:
    disable("			touchscreen-size-y = <4096>;")

if not args.gpu:
    # A power domain with no consumer is powered off by genpd, and that
    # sequence is only validated with the GPU running.
    sub("""		#power-domain-cells = <0>;
		label = "G3D";""", """		#power-domain-cells = <0>;
		label = "G3D";
		status = "disabled";""")
    sub("""		clock-output-names = "g3d";""", """		clock-output-names = "g3d";
		status = "disabled";""")

Path(args.out).write_text(s)
print("make-dts: {} (ufs={} power={} touch={} gpu={} decon={} wlan={} fallback={})".format(
    args.out, args.ufs, args.power, args.touch, args.gpu, args.decon, args.wlan, args.fallback))
```
## Appendix Reference: `Linux drv2624.c`
```
// SPDX-License-Identifier: GPL-2.0
/*
 * TI DRV2624 Haptic Driver (FF_RUMBLE) for Samsung Galaxy S8 (dreamlte)
 */

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/workqueue.h>

#define DRV2624_REG_MODE	0x07
#define DRV2624_REG_GO		0x0C
#define DRV2624_REG_RTP_INPUT	0x0E

struct drv2624_data {
	struct i2c_client *client;
	struct input_dev *input;
	struct gpio_desc *rst_gpio;
	struct gpio_desc *en_gpio;
	struct work_struct work;
	u8 magnitude;
};

static void drv2624_work(struct work_struct *work)
{
	struct drv2624_data *d = container_of(work, struct drv2624_data, work);

	if (d->magnitude) {
		i2c_smbus_write_byte_data(d->client, DRV2624_REG_MODE, 0x00); /* RTP, active */
		i2c_smbus_write_byte_data(d->client, DRV2624_REG_RTP_INPUT, d->magnitude);
		i2c_smbus_write_byte_data(d->client, DRV2624_REG_GO, 0x01);
	} else {
		i2c_smbus_write_byte_data(d->client, DRV2624_REG_GO, 0x00);
	}
}

static int drv2624_play(struct input_dev *dev, void *data, struct ff_effect *effect)
{
	struct drv2624_data *d = input_get_drvdata(dev);
	u32 mag = effect->u.rumble.strong_magnitude;

	if (!mag)
		mag = effect->u.rumble.weak_magnitude;
	d->magnitude = mag ? (u8)(mag >> 9) : 0; /* 0..127 */
	schedule_work(&d->work);
	return 0;
}

static int drv2624_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct drv2624_data *d;
	int err;

	d = devm_kzalloc(dev, sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;

	d->client = client;
	INIT_WORK(&d->work, drv2624_work);

	d->rst_gpio = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(d->rst_gpio))
		return PTR_ERR(d->rst_gpio);
	d->en_gpio = devm_gpiod_get_optional(dev, "enable", GPIOD_OUT_HIGH);
	if (IS_ERR(d->en_gpio))
		return PTR_ERR(d->en_gpio);
	if (d->rst_gpio || d->en_gpio)
		msleep(5);

	/* Configure LRA mode, rated voltage (~2.0V), overdrive clamp, and auto-calibrate */
	i2c_smbus_write_byte_data(client, 0x08, 0x00); /* LRA, closed-loop */
	i2c_smbus_write_byte_data(client, 0x1F, 0x55); /* Rated voltage */
	i2c_smbus_write_byte_data(client, 0x20, 0x8A); /* Overdrive clamp */
	i2c_smbus_write_byte_data(client, DRV2624_REG_MODE, 0x03); /* Auto-cal */
	i2c_smbus_write_byte_data(client, DRV2624_REG_GO, 0x01);
	msleep(500);

	d->input = devm_input_allocate_device(dev);
	if (!d->input)
		return -ENOMEM;

	d->input->name = "drv2624";
	d->input->id.bustype = BUS_I2C;
	input_set_drvdata(d->input, d);
	input_set_capability(d->input, EV_FF, FF_RUMBLE);

	err = input_ff_create_memless(d->input, NULL, drv2624_play);
	if (err)
		return err;

	return input_register_device(d->input);
}

static const struct of_device_id drv2624_of_match[] = {
	{ .compatible = "ti,drv2624" },
	{ }
};
MODULE_DEVICE_TABLE(of, drv2624_of_match);

static struct i2c_driver drv2624_driver = {
	.driver = {
		.name = "drv2624",
		.of_match_table = drv2624_of_match,
	},
	.probe = drv2624_probe,
};
module_i2c_driver(drv2624_driver);

MODULE_DESCRIPTION("TI DRV2624 Haptic Driver");
MODULE_LICENSE("GPL");
```
## Appendix Reference: `Linux stmfts9.c`
```
// SPDX-License-Identifier: GPL-2.0
/*
 * STMicroelectronics FTS9 (fts9cd56) Touchscreen Driver for Galaxy S8 (dreamlte)
 * Based on mainline stmfts.c and Samsung fts_ts.c.
 */

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>

#define STMFTS9_READ_ONE_EVENT		0x85
#define STMFTS9_SENSE_ON		0x93
#define STMFTS9_SENSE_OFF		0x92

#define STMFTS9_EVENT_SIZE		8
#define STMFTS9_MAX_FINGERS		10

#define STMFTS9_EV_NO_EVENT		0x00
#define STMFTS9_EV_ENTER_POINTER	0x03
#define STMFTS9_EV_LEAVE_POINTER	0x04
#define STMFTS9_EV_MOTION_POINTER	0x05
#define STMFTS9_EV_CONTROLLER_READY	0x10

struct stmfts9_data {
	struct i2c_client *client;
	struct input_dev *input;
	struct touchscreen_properties prop;
	struct regulator_bulk_data supplies[2];
};

static int stmfts9_read_event(struct stmfts9_data *sdata, u8 *buf)
{
	u8 reg = STMFTS9_READ_ONE_EVENT;
	struct i2c_msg msgs[2] = {
		{
			.addr = sdata->client->addr,
			.flags = 0,
			.len = 1,
			.buf = &reg,
		},
		{
			.addr = sdata->client->addr,
			.flags = I2C_M_RD,
			.len = STMFTS9_EVENT_SIZE,
			.buf = buf,
		},
	};
	int ret = i2c_transfer(sdata->client->adapter, msgs, 2);

	return ret == 2 ? 0 : (ret < 0 ? ret : -EIO);
}

static void stmfts9_parse_event(struct stmfts9_data *sdata, const u8 *ev)
{
	u8 id = ev[0] & 0x0f;
	u8 slot = (ev[0] >> 4) & 0x0f;
	u16 x, y;
	bool down;

	if (slot >= STMFTS9_MAX_FINGERS)
		return;

	switch (id) {
	case STMFTS9_EV_ENTER_POINTER:
	case STMFTS9_EV_MOTION_POINTER:
		down = true;
		break;
	case STMFTS9_EV_LEAVE_POINTER:
		down = false;
		break;
	default:
		return;
	}

	x = ev[1] | ((ev[3] & 0x0f) << 8);
	y = ev[2] | ((ev[3] & 0xf0) << 4);

	input_mt_slot(sdata->input, slot);
	input_mt_report_slot_state(sdata->input, MT_TOOL_FINGER, down);
	if (down)
		touchscreen_report_pos(sdata->input, &sdata->prop, x, y, true);
}

static irqreturn_t stmfts9_irq_handler(int irq, void *dev_id)
{
	struct stmfts9_data *sdata = dev_id;
	u8 ev[STMFTS9_EVENT_SIZE];
	int i;

	for (i = 0; i < 32; i++) {
		if (stmfts9_read_event(sdata, ev))
			break;
		if (ev[0] == STMFTS9_EV_NO_EVENT || ev[0] == 0xff)
			break;
		stmfts9_parse_event(sdata, ev);
	}

	input_mt_sync_frame(sdata->input);
	input_sync(sdata->input);
	return IRQ_HANDLED;
}

static int stmfts9_power_on(struct stmfts9_data *sdata)
{
	u8 rst[4] = { 0xB6, 0x00, 0x28, 0x80 };
	u8 irq_en[4] = { 0xB6, 0x00, 0x2C, 0x01 };
	u8 sense = STMFTS9_SENSE_ON;
	u8 ev[STMFTS9_EVENT_SIZE];
	int err, i;

	err = regulator_bulk_enable(ARRAY_SIZE(sdata->supplies), sdata->supplies);
	if (err)
		return err;

	msleep(20);
	i2c_master_send(sdata->client, rst, sizeof(rst));
	msleep(20);

	for (i = 0; i < 25; i++) {
		if (!stmfts9_read_event(sdata, ev) && ev[0] == STMFTS9_EV_CONTROLLER_READY)
			break;
		msleep(20);
	}

	i2c_master_send(sdata->client, &sense, 1);
	msleep(10);
	i2c_master_send(sdata->client, irq_en, sizeof(irq_en));
	return 0;
}

static void stmfts9_power_off(void *data)
{
	struct stmfts9_data *sdata = data;

	regulator_bulk_disable(ARRAY_SIZE(sdata->supplies), sdata->supplies);
}

static int stmfts9_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct stmfts9_data *sdata;
	int err;

	sdata = devm_kzalloc(dev, sizeof(*sdata), GFP_KERNEL);
	if (!sdata)
		return -ENOMEM;

	sdata->client = client;
	i2c_set_clientdata(client, sdata);

	sdata->supplies[0].supply = "vdd";
	sdata->supplies[1].supply = "avdd";
	err = devm_regulator_bulk_get(dev, ARRAY_SIZE(sdata->supplies), sdata->supplies);
	if (err)
		return err;

	sdata->input = devm_input_allocate_device(dev);
	if (!sdata->input)
		return -ENOMEM;

	sdata->input->name = "stmfts9";
	sdata->input->id.bustype = BUS_I2C;
	input_set_abs_params(sdata->input, ABS_MT_POSITION_X, 0, 1439, 0, 0);
	input_set_abs_params(sdata->input, ABS_MT_POSITION_Y, 0, 2959, 0, 0);
	touchscreen_parse_properties(sdata->input, true, &sdata->prop);

	err = input_mt_init_slots(sdata->input, STMFTS9_MAX_FINGERS,
				  INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (err)
		return err;

	err = stmfts9_power_on(sdata);
	if (err)
		return err;

	err = devm_add_action_or_reset(dev, stmfts9_power_off, sdata);
	if (err)
		return err;

	err = devm_request_threaded_irq(dev, client->irq, NULL,
					stmfts9_irq_handler,
					IRQF_ONESHOT, "stmfts9", sdata);
	if (err)
		return err;

	return input_register_device(sdata->input);
}

static const struct of_device_id stmfts9_of_match[] = {
	{ .compatible = "st,stmfts9" },
	{ }
};
MODULE_DEVICE_TABLE(of, stmfts9_of_match);

static struct i2c_driver stmfts9_driver = {
	.driver = {
		.name = "stmfts9",
		.of_match_table = stmfts9_of_match,
	},
	.probe = stmfts9_probe,
};
module_i2c_driver(stmfts9_driver);

MODULE_DESCRIPTION("STMicroelectronics FTS9 Touchscreen Driver");
MODULE_LICENSE("GPL");
```
## Appendix Reference: `Linux s2mps17-regulator.c`
```
// SPDX-License-Identifier: GPL-2.0-only
/*
 * Regulators of the Samsung S2MPS17 PMIC
 *
 * The S2MPS17 is the main PMIC of Exynos8895 boards, connected over the
 * SPEEDY bus. Only the regulators that have been verified against the
 * vendor kernel are described, the others are left as the bootloader set
 * them up.
 */

#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>

#define S2MPS17_REG_L2CTRL		0x3e
#define S2MPS17_REG_L32CTRL		0x5d
#define S2MPS17_REG_L33CTRL		0x5e
#define S2MPS17_REG_L34CTRL		0x5f
#define S2MPS17_REG_L35CTRL		0x60
#define S2MPS17_REG_L36CTRL		0x61

#define S2MPS17_LDO_VSEL_MASK		0x3f
#define S2MPS17_LDO_N_VOLTAGES		(S2MPS17_LDO_VSEL_MASK + 1)
#define S2MPS17_ENABLE_MASK		(0x3 << 6)
/* "on in normal mode", the other modes follow the PMIC power states */
#define S2MPS17_ENABLE_NORMAL		(0x3 << 6)
#define S2MPS17_ENABLE_TIME_LDO		128

enum s2mps17_regulators {
	S2MPS17_LDO2,
	S2MPS17_LDO32,
	S2MPS17_LDO33,
	S2MPS17_LDO34,
	S2MPS17_LDO35,
	S2MPS17_LDO36,
	S2MPS17_REGULATOR_MAX,
};

static const struct regulator_ops s2mps17_ldo_ops = {
	.list_voltage		= regulator_list_voltage_linear,
	.map_voltage		= regulator_map_voltage_linear,
	.is_enabled		= regulator_is_enabled_regmap,
	.enable			= regulator_enable_regmap,
	.disable		= regulator_disable_regmap,
	.get_voltage_sel	= regulator_get_voltage_sel_regmap,
	.set_voltage_sel	= regulator_set_voltage_sel_regmap,
	.set_voltage_time_sel	= regulator_set_voltage_time_sel,
};

#define S2MPS17_LDO(_num, _min, _step) {			\
	.name		= "LDO" #_num,				\
	.of_match	= of_match_ptr("LDO" #_num),		\
	.regulators_node = of_match_ptr("regulators"),		\
	.id		= S2MPS17_LDO##_num,			\
	.ops		= &s2mps17_ldo_ops,			\
	.type		= REGULATOR_VOLTAGE,			\
	.owner		= THIS_MODULE,				\
	.min_uV		= _min,					\
	.uV_step	= _step,				\
	.n_voltages	= S2MPS17_LDO_N_VOLTAGES,		\
	.vsel_reg	= S2MPS17_REG_L##_num##CTRL,		\
	.vsel_mask	= S2MPS17_LDO_VSEL_MASK,		\
	.enable_reg	= S2MPS17_REG_L##_num##CTRL,		\
	.enable_mask	= S2MPS17_ENABLE_MASK,			\
	.enable_val	= S2MPS17_ENABLE_NORMAL,		\
	.enable_time	= S2MPS17_ENABLE_TIME_LDO,		\
}

static const struct regulator_desc s2mps17_regulators[] = {
	S2MPS17_LDO(2, 1800000, 25000),
	S2MPS17_LDO(32, 700000, 25000),
	S2MPS17_LDO(33, 700000, 12500),
	S2MPS17_LDO(34, 700000, 25000),
	S2MPS17_LDO(35, 1800000, 25000),
	S2MPS17_LDO(36, 1800000, 25000),
};

static const struct regmap_config s2mps17_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0xff,
};

static int s2mps17_regulator_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct regulator_config config = { };
	struct regmap *regmap;
	int i;

	regmap = devm_regmap_init_i2c(client, &s2mps17_regmap_config);
	if (IS_ERR(regmap))
		return dev_err_probe(dev, PTR_ERR(regmap),
				     "failed to init regmap\n");

	config.dev = dev;
	config.regmap = regmap;

	for (i = 0; i < ARRAY_SIZE(s2mps17_regulators); i++) {
		struct regulator_dev *rdev;

		rdev = devm_regulator_register(dev, &s2mps17_regulators[i],
					       &config);
		if (IS_ERR(rdev))
			return dev_err_probe(dev, PTR_ERR(rdev),
					     "failed to register %s\n",
					     s2mps17_regulators[i].name);
	}

	return 0;
}

static const struct of_device_id s2mps17_regulator_of_match[] = {
	{ .compatible = "samsung,s2mps17-pmic" },
	{ }
};
MODULE_DEVICE_TABLE(of, s2mps17_regulator_of_match);

static struct i2c_driver s2mps17_regulator_driver = {
	.driver = {
		.name = "s2mps17-regulator",
		.of_match_table = s2mps17_regulator_of_match,
	},
	.probe = s2mps17_regulator_probe,
};
module_i2c_driver(s2mps17_regulator_driver);

MODULE_DESCRIPTION("Samsung S2MPS17 regulator driver");
MODULE_LICENSE("GPL");
```

## Appendix: `Original Port Plan (ztos-s8-port.md)`

```
# Antigravity prompt: port ztOS to Samsung Galaxy S8 (Exynos 8895)

Paste everything below into Antigravity.

---

## Role

You are a Linux kernel and embedded-systems engineer.
You are helping port **ztOS** to the **Samsung Galaxy S8 (Exynos 8895)**.
Work in the terminal and the editor.
Write short, clear notes. Use bullets and tables.

## Goal

Get ztOS (ztMETRO shell on Arch Linux ARM, mainline Linux) booting on the S8.
Do it by **reusing an existing mainline port**, not by starting from zero.

## Test device

- The S8 is a **test device**. It is fine to flash it early and often.
- The one condition: it must always be **recoverable** (TWRP works, stock firmware on the PC).
- Prefer a fast flash-and-test loop over long offline analysis.

## Target

- `TARGET_MODEL` = Galaxy S8, SM-G950F, codename `dreamlte`.
- Reference model = Galaxy S8+, SM-G955F, codename `dream2lte`.
- If the human says the phone is an S8+, switch `TARGET_MODEL` to `dream2lte`.
- Exynos variants only. No Snapdragon models.

## Repos to clone

| Name | URL | Why |
|---|---|---|
| ztOS | https://github.com/Zerone-Laboratories/ztOS | The OS. Has the S9 port to copy from. |
| dream2lte-mainline | https://github.com/proshiv85-byte/dream2lte-mainline | Mainline kernel patches, shim, initramfs, build scripts for S8+. |
| ARMtix on S8+ | https://github.com/proshiv85-byte/armtix-on-s8plus | Rootfs and TWRP zip for the same kernel. |
| ztos-ial | https://github.com/Zerone-Laboratories/ztos-ial | ztOSIAL interfaces and porting guide. |
| ztconflo | https://github.com/Zerone-Laboratories/ztconflo | Tool that builds ztOS for other phones from the GSI. |
| ztos-devices | https://github.com/Zerone-Laboratories/ztos-devices | Phone registry used by ztconflo. |
| ztos-device-samsung-starlte | https://github.com/Zerone-Laboratories/ztos-device-samsung-starlte | The S9 device layer. Use as a template. |

Clone into `~/work/ztos-s8/`.
Do not edit the upstream repos in place. Make working branches or copies.

## What I already know (do not re-research)

### ztOS
- It is a generic system image (GSI) plus one device layer per phone.
- They meet at **ztOSIAL** (hardware interface layer).
- Only the Galaxy S9 (starlte, Exynos 9810) is supported today.
- Boot on S9: uniLoader + mainline kernel + initramfs.
- The S9 fallback: crash or watchdog goes to TWRP.
- S9 hardware daemons: ztoscsf (sensors), ztOSCoreNetworking (modem, Samsung IPC), ztOSCirrusAudio, zrnperfd (power).
- ztMETRO is a C compositor on wlroots with its own OpenGL ES 2 renderer.
- The installer is `installer/ztos`. The README says its phone flow is not validated end to end.

### Exynos 8895 mainline status
- Upstream Linux has a minimal `exynos8895-dreamlte.dts`: CPUs, pinctrl, GPIO, simple-framebuffer, pstore.
- The community repo `dream2lte-mainline` adds about 51 patches on mainline 7.3.
- It is S8+ only. It is not upstream. It was written with an AI assistant, so review it.

### Works in the community port (S8+)
- 8 CPU cores with frequency scaling (needs Samsung DVFS plugin).
- Mali-G71 GPU with panfrost. Sway renders on it.
- Display (exynosdrm, DECON-F, panel on `DSI-1`), touch (STM FTS8), buttons.
- UFS storage, USB device mode (RNDIS/NCM).
- Wi-Fi (BCM4361), Bluetooth.
- Battery gauge, charging, RTC.
- Headphone audio and loudspeaker.
- Video decode (MFC).

### Missing in the community port
- Cameras.
- Modem (calls, SMS, mobile data).
- Earpiece, mics, jack detect.
- Samsung AFC fast charge.

### Boot facts (S8+ port)
- S-Boot loads boot.img at `0x80080000`.
- S-Boot only accepts boot images with a Samsung DTBH.
- A mainline Image must be on a 2 MiB boundary, so a tiny shim copies the DTB and Image and jumps.
- The shim can preset the reboot reason to "recovery" (`DEV_RECOVERY=1`), so a crash lands in TWRP.
- BOOT partition on that phone: `sda7`. USERDATA: `sda27` (some phones differ, e.g. `sda28`).

### Blobs needed from Samsung (never commit these)
- `exynos8895_acpm_dvfs.fw` from Samsung kernel source (opensource.samsung.com).
- Wi-Fi, Bluetooth, audio and MFC firmware from the phone's VENDOR partition.

## Hard rules

1. **Flashing is allowed, but only on these terms.**
   - Only write BOOT and USERDATA. Write RECOVERY only if I ask.
   - Before the first write: TWRP boots, EFS and BOOT backups exist and are verified, stock firmware is on the PC.
   - Before every write: print the exact command, say what it overwrites, wait for me to say `go`.
   - After every write: read it back and verify.
   - If anything is unclear, stop and ask. Do not improvise.
2. **Never touch EFS, CPEFS, RADIO or modem partitions.** They hold IMEI and calibration.
3. **Never commit Samsung blobs.** Add paths to `.gitignore`.
4. Never use `rmmod` as a test step. Reboot instead.
5. Do not invent hardware facts. If a register, pin or address is unknown, say so and mark it `UNKNOWN`.
6. Do not guess S8 vs S8+ differences. Diff the device trees and list the real differences.
7. If a command needs sudo, tell me why before running it.
8. Keep every change small and reversible. Commit often with clear messages.

## Plan

Work phase by phase.
At the end of each phase, write a short report in `~/work/ztos-s8/reports/` and **stop for my go-ahead**.

### Phase 0: workspace
- Create `~/work/ztos-s8/` with `repos/`, `reports/`, `out/`, `blobs/` (blobs is gitignored).
- Clone the repos above.
- Check the host has: aarch64 cross toolchain, dtc, python3, qemu-user-static or qemu-system-aarch64, mkbootimg tooling, static aarch64 busybox.
- Write `reports/00-env.md`: what is installed, what is missing.

### Phase 1: understand ztOS device layers
- Read in the ztOS repo:
  - `README.md`, `design/ztOSIAL.md`, `ial/README.md`
  - `devices/samsung-starlte/` and `devices/qemu-virt/`
  - `installer/README.md`, `scripts/build-boot.sh`, `kernel/make-dts.py`
  - `scripts/split/split.py`
- Read `ztconflo` and `ztos-devices`.
- Write `reports/01-ztos-device-layer.md`:
  - Exact files a device layer must contain.
  - Which ztOSIAL interfaces exist and which backends starlte implements.
  - How ztconflo would add a new phone.
  - Which parts are Exynos 9810 specific.

### Phase 2: understand the S8+ mainline port
- Read in `dream2lte-mainline`: `README.md`, `ROADMAP.md`, `build.sh`, `patches/BASE`, `patches/`, `shim/`, `initramfs/`, `notes/`, `tools/`.
- Write `reports/02-dream2lte-mainline.md`:
  - Patch list grouped by subsystem (one line each).
  - Which patches are S8+ specific vs shared with S8.
  - Build steps, in order, as I would run them.
  - Where it needs Samsung blobs and how it extracts them.

### Phase 3: S8 vs S8+ delta
- Get the upstream `exynos8895-dreamlte.dts` (mainline) and the `dream2lte` DTS from the community repo.
- Diff them.
- Write `reports/03-s8-vs-s8plus.md` as a table:
  - Panel and DSI settings
  - Touch controller
  - Battery and fuel gauge values
  - Charger and USB-C
  - Audio codec and amp wiring
  - Memory size and carve-outs
  - Anything else that differs
- Mark each row `CONFIRMED`, `LIKELY` or `UNKNOWN`.
- List what the human must read from the real S8 (for example from TWRP shell) to settle the `UNKNOWN` rows.

### Phase 4: device layer skeleton
- In a working copy of ztOS, create `devices/samsung-dreamlte/` by copying the structure of `samsung-starlte`.
- Add:
  - Device tree for `dreamlte` (from Phase 3).
  - Kernel config and patch series reference (point at dream2lte-mainline `patches/BASE` and `patches/`).
  - Shim and boot image build step (DTBH extracted from the phone's own boot image).
  - Initramfs with the S8 partition name lookup (by partition label, not fixed `sdaNN`).
  - Fallback to TWRP on crash.
- Do not implement ztOSIAL backends yet. Stub them and mark each `TODO`.
- Write `reports/04-skeleton.md` with the file tree and open questions.

### Phase 5: build
- Build the kernel, modules, shim and boot image into `out/`.
- Build a kernel-only boot image first (display, USB networking, pstore, TWRP fallback). Keep it small.
- Build the ztOS GSI the same way the installer does for starlte (option "build and store").
- Write `reports/05-build.md`: commands run, outputs, errors, fixes.

### Phase 6: first on-device boot (kernel-only)
- Pre-flight, in this order:
  1. TWRP for the S8 boots and `adb` works.
  2. EFS, BOOT and the other small partitions are backed up and verified. Do not dump userdata.
  3. Stock firmware package is on the PC and Download mode is confirmed.
- Flash the kernel-only boot image to BOOT (after my `go`).
- Capture on failure: pstore log, USB network, TWRP `adb` log, a photo-description of the screen from me.
- Iterate: fix the device tree or kernel, rebuild, reflash. Repeat until display and USB networking work.
- Write `reports/06-first-boot.md` with each attempt, what changed, what happened.
- Include rollback steps (reflash stock BOOT from backup).

### Phase 7: root filesystem and full ztOS
- Only start when Phase 6 boots with display and USB networking.
- Check USERDATA size and free space with `blockdev --getsize64`. Pick a root image size (8 to 16 GB is enough).
- Write the root image to USERDATA in verified, resumable chunks (after my `go`). This wipes Android data.
- Boot ztOS. Fix what breaks.
- Write `reports/07-ztos-boot.md`.

### Phase 8: ztOSIAL backend gap list
- For each ztOSIAL interface, make a table row: interface, S9 backend, S8 kernel support, work needed, size (S/M/L).
- Cover at least: display and brightness, touch, power and charger, CPU boost (zrnperfd), Wi-Fi, Bluetooth, audio (S8 uses a CS47L93 codec; speaker amp is MAX98506), sensors (sensor hub), modem, haptics, LEDs.
- Rank by effort. Suggest an order. Modem should be last.
- Write `reports/08-backend-gaps.md`.

### Phase 9 (optional): ztOS in QEMU
- Skip this if disk space or time is short.
- Boot the ztOS image in QEMU (`ztos emulator`) to check the shell and apps work.
- Check that ztMETRO's wlroots build is happy with a DRM output that has no render node. Say what could break.
- Write `reports/09-qemu.md`.

## Output rules

- Plain markdown only. No colors. No emoji.
- Short sentences. Bullets and tables.
- Every report starts with a 3-line summary: what was done, what failed, what is next.
- Put every command you ran in a fenced block so I can repeat it.
- Mark anything you did not verify as `UNVERIFIED`.
- When blocked, ask **one** clear question.

## Start

Begin with Phase 0.
Then Phase 1.
Stop and report after Phase 1.

```

## Appendix: `Remaining Phases Plan (Antigravity_s8_remaining_phases)`

```
# Antigravity prompts: ztOS S8 remaining work

Continues from the main S8 port prompt.
Covers: touch, stock firmware, sound, Wi-Fi, Bluetooth, video decode, ztOSIAL backends.

---

## How to use this file

1. Paste the **RULES block** first. Paste it again in every new chat.
2. Paste **one phase** at a time.
3. Do not paste the next phase until the current phase shows its **PROOF**.
4. If agy stalls, paste only the sub-step it is stuck on (for example only 1A).

## Why agy stalls

- Big vague asks ("fix touch") let it write plans instead of code.
- These prompts split work into small steps.
- Every step has a **PROOF** line. No proof means not done.

## Who does what

| Step | You | Agy |
|---|---|---|
| Download stock SM-G950F firmware | Yes | No |
| Read Samsung source, write code | No | Yes |
| Build kernel and boot image | No | Yes |
| Flash BOOT to the phone | Say `go` | Prints the command |
| Tap the screen, listen to sound | Yes | No |
| Paste results back | Yes | No |

## Order and why

| Phase | Topic | Why this order |
|---|---|---|
| 1 | Touch (FTS9) | ztMETRO is unusable without touch |
| 2 | Stock firmware extraction | Unblocks sound, Wi-Fi, Bluetooth, video |
| 3 | Sound | Needs Phase 2 |
| 4 | Wi-Fi, Bluetooth, video decode | Needs Phase 2 |
| 5 | Small ztOSIAL checks | Quick wins |
| 6 | Medium ztOSIAL backends | Sleep, haptics, lights |
| 7 | Large items (scoping only) | Sensors, call audio, modem |
| 8 | Status table | Wrap up |

You can do the Phase 2 download while agy works on Phase 1.

---

## RULES block (paste with every phase)

```
RULES

- Do the work. Do not write plans or summaries instead of doing it.
- Edit files inside ~/work/ztos-s8/ without asking me.
- Every step ends with PROOF: real command output, file paths, and `git diff --stat`.
- Never say "done" without PROOF.
- If you hit the same error 3 times, stop. Write BLOCKED.md with the exact error and the 3 attempts.
- Mark anything you did not verify as UNVERIFIED. Do not guess hardware facts.
- Never commit Samsung blobs. Keep them under blobs/ and in .gitignore.
- Never touch EFS, CPEFS, RADIO or modem partitions.
- Only write BOOT (/dev/sda7) or USERDATA. Before any write: print the exact command, say what it overwrites, wait for me to say `go`.
- After every phase, update ~/work/ztos-s8/TODO.md.
- Keep reports short. Bullets and tables. Plain markdown.
```

---

## Phase 1: Touch (FTS9)

### Known facts (from the last agy run)

- S8 (dreamlte) touch chip is **FTS9** (`fts9cd56_dream1`).
- It is at address **0x48** on **i2c-1**.
- The S8+ port's `stmfts.c` only supports **FTS8** at **0x49**.
- Samsung's driver is in `SM-G950F_PP_Opensource.zip`, file `fts_ts.c`.
- Fix path: port FTS9 support to mainline 7.3+, rebuild Image and `boot-dreamlte.img`, reflash BOOT (`/dev/sda7`).

### 1A: Gather evidence (no code changes)

```
PHASE 1A: touch evidence. Do not change any source yet.

Do all of this:

1. Unzip ~/work/SM-G950F_PP_Opensource.zip into ~/work/ztos-s8/src/samsung/ (add to .gitignore).
   List the inner archives. Extract the kernel one.
2. Find the Samsung FTS9 driver:
   grep -ril "fts9cd56\|fts_ts" in the extracted kernel.
   List every related file with its size.
3. Find the dreamlte device tree touch node.
   Record: i2c bus, address, IRQ gpio, reset gpio, supplies, screen size, firmware name.
4. Find stmfts.c and its device tree binding in the dream2lte-mainline patches.
   Record the compatible string and what it expects.
5. On the phone (ssh), run:
   i2cdetect -y 1
   ls /sys/bus/i2c/devices
   dmesg | grep -i -E 'fts|stm|i2c'
   Paste the raw output.

Write ~/work/ztos-s8/reports/10-touch-evidence.md with a table:
item | S8+ (FTS8) | S8 (FTS9) | where I found it

PROOF: the table, plus the raw i2cdetect and dmesg output.
```

If `i2cdetect` does not show **0x48**, the problem is power or the device tree, not the driver. Agy must fix that first.

### 1B: Decide the approach

```
PHASE 1B: choose the approach.

Compare Samsung's fts_ts.c with mainline stmfts.c. Cover:
- power-up and reset sequence
- init commands
- event buffer format and event IDs
- how multitouch slots are reported
- whether the chip needs firmware downloaded, or keeps its own flash firmware (mark UNVERIFIED if you are not sure)

Pick ONE:
(a) add an FTS9 variant to stmfts.c with its own compatible string, or
(b) write a small new driver (stmfts9.c) based on stmfts.c.

Choose the smaller and safer one. Explain in 10 lines or less.
Then continue to 1C. Do not wait for me unless blocked.

PROOF: reports/11-touch-approach.md
```

### 1C: Implement

```
PHASE 1C: implement the touch driver.

Scope: power up, reset, init, read events, report multitouch, suspend/resume.
Leave out: Samsung sysfs interfaces, factory tests, command interface, firmware flashing.

Do:
1. Write the driver change as a numbered patch in the dream2lte-mainline patches style.
   Apply it to the kernel tree.
2. Fix the dreamlte device tree touch node with the real values from 1A:
   address 0x48, i2c-1, IRQ, reset, supplies, touchscreen-size-x and touchscreen-size-y.
3. Enable the driver in the kernel config.

PROOF: `git diff --stat`, the patch file path, and the new device tree node pasted in full.
```

### 1D: Build

```
PHASE 1D: build.

Rebuild the kernel Image, dtb, and boot-dreamlte.img using the existing build script.
Do not flash.

PROOF:
- build log tail (last 30 lines)
- file sizes and sha256 of Image, dtb, boot-dreamlte.img
- check that boot-dreamlte.img fits the BOOT partition size (read it from the phone with blockdev --getsize64 /dev/sda7)
```

### 1E: Flash and test

```
PHASE 1E: flash and test.

1. Print the exact command to write boot-dreamlte.img to /dev/sda7.
   Print the rollback command that restores the BOOT backup.
   Wait for me to say `go`.
2. After I boot the phone, over ssh run:
   dmesg | grep -i -E 'fts|stm|touch'
   cat /proc/bus/input/devices
   evtest   (pick the touchscreen device)
3. Tell me to tap the 4 corners and the center.
   Show the ABS_MT_POSITION_X and ABS_MT_POSITION_Y values.
   X should stay inside 0 to 1439 and Y inside 0 to 2959 (S8 panel size, UNVERIFIED).

PROOF: the evtest output with 5 taps.
```

If there are no events, agy checks, in this order:

- `/proc/interrupts` (does the touch IRQ count rise when you tap?)
- i2c errors in dmesg
- `/sys/kernel/debug/regulator/regulator_summary` (are the touch supplies on?)
- reset line state

### 1F: IRQ storm and 0xff reads (stmfts9 probes but no touch)

Symptoms seen: `stmfts9` probes, `/dev/input/event1` exists, IRQ 82 (`gpa1 0`) count is huge, reads of `0x85` return `0xff`.
Do NOT just change the IRQ to edge-falling. That hides the storm but does not fix the 0xff reads.

```
PHASE 1F: find why the chip returns 0xff. Do not edit the IRQ type yet. Do not reflash.

Run on the S8 over ssh. Paste raw output for each step.

1. Stop the storm:
   ls /sys/bus/i2c/drivers | grep -i stm
   echo 1-0048 > /sys/bus/i2c/drivers/<driver name>/unbind
   Then check /proc/interrupts again. The count must stop rising.

2. Power:
   cat /sys/kernel/debug/regulator/regulator_summary | grep -i -E 'ldo34|ldo35|tsp'
   Report: enabled? voltage? use count?

3. IRQ line level:
   cat /sys/kernel/debug/gpio | grep -i -B1 -A3 gpa1
   Report: is gpa1 0 high or low with the driver unbound?

4. Raw reads with one combined transfer (repeated start):
   i2ctransfer -y 1 w1@0x48 0x85 r8     (run 5 times)
   Then reset the chip:
   i2ctransfer -y 1 w4@0x48 0xB6 0x00 0x28 0x80
   sleep 0.1
   i2ctransfer -y 1 w1@0x48 0x85 r8     (run 5 times)

5. Compare with Samsung's fts_ts.c:
   - How does fts_read_reg do the read: one combined i2c_transfer with 2 messages, or two separate transfers?
   - How long does it wait after fts_systemreset?
   - What does it do before reading events (any dummy byte, any extra command)?
   - Does the driver wait for the controller-ready event (0x10) before enabling sense?

6. Compare with stmfts9.c and list every difference.

Write reports/12-touch-debug.md as a table:
check | result | what it means

PROOF: raw output of steps 1 to 4, and the comparison table from 5 and 6.
```

How to read step 4:

| Result | Meaning | Next |
|---|---|---|
| Event bytes, first event `0x10` after reset | Protocol is right | Fix the driver's read form or timing. Edge IRQ is optional. |
| `0xff` before and after reset | Power, timing, or the i2c controller | Check step 2 and step 5 (read form, delays) |
| All `0x00` | Chip is asleep or not ready | Longer wait after reset, check supplies |
| Regulator disabled or wrong voltage | Power problem | Fix the supplies in the device tree |

### Phase 1 done when

- `evtest` shows correct coordinates for taps.
- ztMETRO responds to a finger.

---

## Phase 2: Stock firmware extraction

Sound, Wi-Fi, Bluetooth and video decode all need firmware blobs.
The phone's VENDOR partition (`/dev/sda19`) reports `data`, so it is unreadable on this unit.
The blobs must come from a stock SM-G950F firmware package on the PC.

### 2A: You download the firmware

- Get a stock **SM-G950F** firmware for your region.
- Use a source you trust (Samsung firmware tools or a firmware site).
- It is a large download, several GB (UNVERIFIED).
- Put the `AP_*.tar.md5` file in `~/work/stock/`.
- The firmware should match the phone's own version if you can. Check it in TWRP or Download mode.

### 2B: Agy extracts

```
PHASE 2: extract firmware blobs from the stock package.

Input: ~/work/stock/AP_*.tar.md5 (stock SM-G950F).

Do:
1. Install what is needed: lz4, simg2img (android-sdk-libsparse-utils), e2fsprogs. Tell me before using sudo and why.
2. Extract the AP tar. Find vendor.img.lz4 (and system.img.lz4 if the vendor files are inside system).
3. lz4 -d, then simg2img if it is a sparse image, then mount read-only with a loop device, or use debugfs.
4. Find the blobs:
   find the mount -name 'calliope*' -o -name 'mfc_fw.bin' -o -name 'bcmdhd*' -o -name 'nvram*' -o -name '*.hcd' -o -name '*clm_blob*'
5. Copy them into ~/work/ztos-s8/blobs/firmware-tree/ with these target names:

   | Source | Target |
   |---|---|
   | calliope_*.bin | usr/lib/firmware/ |
   | bcmdhd_sta.bin_b0 | usr/lib/firmware/brcm/brcmfmac4361-pcie.bin |
   | nvram.txt_* | usr/lib/firmware/brcm/brcmfmac4361-pcie.txt |
   | bcmdhd_clm.blob | usr/lib/firmware/brcm/brcmfmac4361-pcie.clm_blob |
   | *.hcd (Bluetooth) | usr/lib/firmware/brcm/ |
   | mfc_fw.bin | usr/lib/firmware/s5p-mfc-v11.fw |

6. Write blobs/MANIFEST.md: source path, target path, size, sha256 for every file.
7. Make sure blobs/ is in .gitignore.
8. Write scripts/install-firmware.sh that copies the tree to the phone over ssh/rsync.
   Print the command. Wait for my `go` before running it.

Note: mainline brcmfmac asks for board-specific file names.
After install, check dmesg for lines like "Direct firmware load for ... failed".
Copy or symlink the files to the exact names the kernel asks for.

PROOF: blobs/MANIFEST.md, and the dmesg firmware lines after the install.
```

### 2-ALT: the blobs are already on the PC

Use this instead of 2A and 2B if you already have the files.
Replace `<FIRMWARE_PATH>` with the real folder.

```
PHASE 2-ALT: use the blobs I already have.

Input folder: <FIRMWARE_PATH>

Do:
1. Find every file in that folder (and its subfolders) that matches:
   calliope*, mfc_fw.bin, bcmdhd*, nvram*, *.hcd, *clm_blob*, brcmfmac4361*, s5p-mfc*
   List them with size and sha256.
2. Say which of these are MISSING: calliope_*.bin, mfc_fw.bin, a Wi-Fi firmware, an nvram file, a clm blob, a Bluetooth .hcd.
3. Check the files are real (not empty, not text error pages, not Git LFS pointers). Use `file` and the size.
4. Copy them to ~/work/ztos-s8/blobs/firmware-tree/ using the same target names as the table in Phase 2B.
5. Write blobs/MANIFEST.md and make sure blobs/ is in .gitignore.
6. Write scripts/install-firmware.sh. Print the command. Wait for my `go` before running it.
7. After install, check dmesg for "Direct firmware load ... failed" lines and fix any name mismatches.

If any file is MISSING, stop and tell me exactly which one. Do not invent or download blobs from the internet.

PROOF: the file list with sizes and sha256, the MISSING list, and the dmesg firmware lines.
```

### Phase 2 done when

- Every target file exists on the phone under `/usr/lib/firmware/`.
- dmesg has no firmware "failed" lines for these blobs.

---

## Phase 3: Sound (CS47L93 + MAX98506 + ABOX)

### Known facts

- Codec: **CS47L93**. Speaker amp: **MAX98506**. Audio engine: **ABOX** (Exynos 8895).
- Needs `calliope_*.bin` in `/usr/lib/firmware/` (Phase 2).
- Modules: `snd-soc-exynos8895-abox`, `snd-soc-cs47l93`, `snd-soc-max98506`, `snd-soc-dream2lte`.
- ztOS wiring goes in `~/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/vendor/ztos/ial/dreamlte.py` (`AudioDevice1`).

### 3A: Bring-up

```
PHASE 3A: audio bring-up. Do not edit dreamlte.py yet.

On the phone over ssh:
1. Check the modules exist (built-in or under /lib/modules). Load them in this order:
   snd-soc-exynos8895-abox, snd-soc-cs47l93, snd-soc-max98506, snd-soc-dream2lte
2. dmesg | grep -i -E 'abox|cs47l93|max98506|calliope|firmware|asoc'
3. cat /proc/asound/cards
4. aplay -l

If a module is missing, tell me which kernel config option enables it. Rebuild only if needed.

PROOF: raw output of every command above.
```

### 3B: Mixer map

```
PHASE 3B: find the mixer controls.

1. Run: amixer -c 0 contents > ~/work/ztos-s8/reports/audio-mixer-dump.txt
2. From that dump and from the dream2lte-mainline notes, find the controls that route audio to:
   - Headphones
   - Speaker
3. Write reports/12-audio-routes.md with a table:
   output | controls to set | values | where I found it

PROOF: the table, and the first 40 lines of the dump.
```

### 3C: Play a test sound

```
PHASE 3C: play a sound.

1. Apply the routes for Speaker. Run:
   speaker-test -t sine -f 440 -c 2 -l 1
2. Apply the routes for Headphones. Run the same test.
3. Tell me to listen and answer: speaker yes/no, headphones yes/no.
```

You answer: heard it or not, for each output.

### 3D: Wire into ztOS

```
PHASE 3D: wire audio into ztOS.

Edit dreamlte.py:
- AudioDevice1 sets the routes on start.
- Output switch: Speaker or Headphones.
- Volume control mapped to the correct mixer control.
Save the mixer state so it survives reboot (alsactl store or a UCM profile).

PROOF: `git diff` of dreamlte.py, and a test that switches output through the ztOSIAL call (show the command and its result).
```

### Phase 3 done when

- You hear sound on the speaker and on headphones.
- ztOS can switch output and change volume.

Out of scope here: microphone, earpiece, jack detect.

---

## Phase 4: Wi-Fi, Bluetooth, video decode

### 4A: Wi-Fi (BCM4361)

```
PHASE 4A: Wi-Fi.

1. After the Phase 2 install, check: dmesg | grep -i brcm
2. Fix any firmware file name mismatches (see the note in Phase 2).
3. Show: ip link, iw dev
4. Scan: iw dev wlan0 scan | grep SSID | head -20
5. Connect to my 2.4 GHz network. Ask me for the SSID and password at this step.
   Do not store the password in git.
6. Test: ping -c 4 1.1.1.1 and ping -c 4 archlinux.org

PROOF: dmesg lines, scan list, ping output.
```

### 4B: Bluetooth

```
PHASE 4B: Bluetooth.

1. Find which UART the Bluetooth chip uses in the device tree.
2. Load the .hcd firmware with the right tool (btattach or the kernel's own driver). Show the dmesg.
3. bluetoothctl: power on, scan on. Show 5 nearby devices.

PROOF: dmesg, bluetoothctl output.
```

### 4C: Video decode (MFC)

```
PHASE 4C: video decode.

1. ls /dev/video*
2. v4l2-ctl --list-devices
3. dmesg | grep -i mfc
4. Try one H.264 test clip with a V4L2 stateful decoder (ffmpeg or gstreamer).
   Report the exact command and result. If it fails, report the exact error.
   Mark anything you did not run as UNVERIFIED.

PROOF: command output.
```

### Phase 4 done when

- Wi-Fi connects and pings work.
- Bluetooth finds devices.
- MFC shows a video device, and one clip decodes or you have the exact error.

---

## Phase 5: Small ztOSIAL checks (effort S)

Interfaces: `Display1`, `Power1`, `Perf1`, `Android1`.
File: `~/work/ztos-s8/repos/ztOS/devices/samsung-dreamlte/vendor/ztos/manifest.toml`.

```
PHASE 5: verify sysfs paths.

For each of Display1, Power1, Perf1, Android1:
1. List every sysfs path in manifest.toml.
2. On the phone, check each path: does it exist? Is it readable? Writable?
3. Read a real value from each. For writable ones, write a safe value, read it back, restore the old value.
4. Fix wrong paths in manifest.toml.

Expected places to look (UNVERIFIED):
- Display: /sys/class/backlight/*
- Power: /sys/class/power_supply/*
- Perf: /sys/devices/system/cpu/cpu*/cpufreq/*, /sys/class/devfreq/*

Write reports/13-small-backends.md with a table:
interface | path | exists | read value | writable | fixed?

PROOF: the table, and `git diff` of manifest.toml.
```

---

## Phase 6: Medium ztOSIAL backends (effort M)

Interfaces: `Sleep1` (s2idle), `Haptics1`, `Lights1`.
File: `.../vendor/ztos/ial/dreamlte.py`.

### 6A: Sleep1

```
PHASE 6A: s2idle.

1. cat /sys/power/mem_sleep and /sys/power/state
2. Find wake sources: power button (gpio-keys wakeup), RTC alarm.
3. Test: rtcwake -m freeze -s 20
   Report: did it sleep and wake? Check dmesg for errors.
4. Implement Sleep1 in dreamlte.py: enter s2idle, wake on power button and RTC.
5. Test the power button wake. Tell me to press it.

PROOF: dmesg around the suspend, and the result of both wake tests.
```

### 6B: Haptics1

```
PHASE 6B: haptics.

1. Find the vibrator:
   ls /sys/class/leds /sys/class/input; dmesg | grep -i -E 'vib|haptic|motor'
2. If a kernel driver exists, implement Haptics1 with it and test a 100 ms pulse. Tell me if I felt it.
3. If no driver exists, do NOT fake it. Write the exact kernel work needed in reports/14-haptics.md.

PROOF: the discovery output, and either the working test or the kernel work list.
```

### 6C: Lights1

```
PHASE 6C: lights.

1. List /sys/class/leds/* and /sys/class/backlight/*
2. Implement Lights1: backlight brightness, and the notification LED if one exists (UNVERIFIED).
3. Test a few brightness values. Tell me what you see.

PROOF: paths used, `git diff`, test output.
```

---

## Phase 7: Large items (scoping only, no code)

Interfaces: `Sensors1` (sensor hub), `CallAudio1`, `Modem1` (Shannon 335 IPC).
These are big. This phase only **scopes** them.

```
PHASE 7: scope Sensors1, CallAudio1, Modem1. Write NO code and do NOT flash.

For each one:
1. Search the Samsung kernel source in src/samsung/ for the relevant drivers.
   Hints (UNVERIFIED): sensor hub (ssp), modem interface (modem_if, shannon, link_device, ipc).
   List the files and sizes.
2. Read how the S9 port does it:
   - ztoscsf (sensors)
   - ztOSCoreNetworking (modem, Samsung IPC)
   Summarize in 10 lines each.
3. Check what the dream2lte-mainline kernel already has for it.
4. Write reports/15-large-backends.md with a table:
   item | what Samsung's kernel does | what mainline has | what the S9 port does | work needed | size | first small step

End with a ranked order. Modem goes last.

PROOF: the report, with file paths for every claim.
```

---

## Phase 8: Status table and wrap-up

```
PHASE 8: wrap up.

1. Update TODO.md with the real state of every item.
2. Write ~/work/ztos-s8/STATUS.md as a table:
   feature | status (works / partial / not started) | proof (command or report)
3. Commit all work on a branch with clear messages. No blobs.
4. List the patches that could be sent upstream, and the ones that are S8-specific.

PROOF: STATUS.md, `git log --oneline` (last 20).
```

---

## Quick reference

| Thing | Value |
|---|---|
| Phone | Galaxy S8, SM-G950F, `dreamlte` |
| Touch chip | FTS9 (`fts9cd56_dream1`), 0x48, i2c-1 |
| BOOT partition | `/dev/sda7` |
| VENDOR partition | `/dev/sda19` (unreadable on this unit) |
| Audio | CS47L93 + MAX98506 + ABOX |
| Wi-Fi / BT | BCM4361 |
| Video | MFC |
| Modem | Shannon 335 |
| Backend file | `.../samsung-dreamlte/vendor/ztos/ial/dreamlte.py` |
| Manifest | `.../samsung-dreamlte/vendor/ztos/manifest.toml` |
| Samsung source | `~/work/SM-G950F_PP_Opensource.zip` |

```
