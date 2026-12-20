#!/usr/bin/env bash
set -euo pipefail

# ztOS Galaxy S8 (dreamlte) Clean Restore & Rootfs Builder
# Builds a 6 GB ext4 rootfs.img with proper permissions, firmware blobs,
# device layer, services, and flashes it to USERDATA (/dev/block/sda28) in TWRP.
# Note: Build ztcamera with patches/ztcamera-s8-v4l2.patch when rebuilding from source.

WORK="${WORK:-$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)}"
KVER="${KVER:-7.3.0-exynos8895}"
GSI="$WORK/repos/ztOS/build/ztos/gsi/ztos-gsi-0.2.3-aarch64.tar.zst"
VENDOR="$WORK/device-layer/vendor"
MODULES="$WORK/repos/dream2lte-mainline/out/modules/lib/modules"
BLOBS="$WORK/blobs"
IMG="$WORK/out/rootfs.img"
MNT=/tmp/ztos-restore-mnt

echo "=== 1. Creating 6G ext4 image at $IMG ==="
rm -f "$IMG"
truncate -s 6G "$IMG"
mkfs.ext4 -F -O ^metadata_csum_seed,^orphan_file -L ztos "$IMG"

echo "=== 2. Mounting and extracting GSI ==="
sudo mkdir -p "$MNT"
sudo mount -o loop "$IMG" "$MNT"
trap 'sudo umount "$MNT" 2>/dev/null || true' EXIT

sudo bsdtar -C "$MNT" -xf "$GSI"

echo "=== 3. Installing samsung-dreamlte device layer & modules ($KVER) ==="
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
# Kernel requests BCM4347B0.hcd; keep BCM.hcd identical for compatibility
sudo install -Dm644 "$BLOBS/bcm4361B0_semco.hcd" "$MNT/usr/lib/firmware/brcm/BCM4347B0.hcd"
sudo install -Dm644 "$BLOBS/bcm4361B0_semco.hcd" "$MNT/usr/lib/firmware/brcm/BCM.hcd"
if [ -f "$BLOBS/bcm4773-sensorhub-dream.patch" ]; then
    sudo install -Dm644 "$BLOBS/bcm4773-sensorhub-dream.patch" "$MNT/usr/lib/firmware/bcm4773-sensorhub-dream.patch"
fi

echo "=== 5. Configuring user, SSH, greetd, udev, and services ==="
sudo mkdir -p "$MNT/etc/ztos" "$MNT/etc/greetd" "$MNT/etc/udev/rules.d" "$MNT/etc/modules-load.d" "$MNT/root/.ssh"
echo "USER=zerone" | sudo tee "$MNT/etc/ztos/user.conf" >/dev/null
printf "panfrost\nbrcmfmac\n" | sudo tee "$MNT/etc/modules-load.d/dreamlte.conf" >/dev/null

# Shannon 355 modem kernel module (Exynos 8895)
if [ -f "$WORK/modem-8895/zrn-modem/zrn-modem.ko" ]; then
    sudo install -Dm644 "$WORK/modem-8895/zrn-modem/zrn-modem.ko" "$MNT/usr/lib/modules/$KVER/extra/zrn-modem.ko"
fi

# Unified single-file hardware configurator (manifest.toml -> touch/LEDs/PipeWire/WirePlumber/ALSA Output=Speaker)
sudo install -Dm755 "$WORK/device-scripts/ztos-hw-apply" "$MNT/usr/local/bin/ztos-hw-apply"
sudo install -Dm644 "$WORK/device-scripts/ztos-hw-apply.service" "$MNT/etc/systemd/system/ztos-hw-apply.service"
sudo mkdir -p "$MNT/etc/systemd/system/sysinit.target.wants"
sudo ln -sf /etc/systemd/system/ztos-hw-apply.service "$MNT/etc/systemd/system/sysinit.target.wants/ztos-hw-apply.service"
sudo python3 "$WORK/device-scripts/ztos-hw-apply" "$MNT/vendor/ztos/manifest.toml" "$MNT"

# Device scripts, sound daemon, music app, hw-test, sensorhub, and zygote user unit
sudo install -Dm755 "$WORK/device-scripts/ztos-soundd" "$MNT/usr/local/bin/ztos-soundd"
sudo install -Dm755 "$WORK/device-scripts/ztos-music" "$MNT/usr/local/bin/ztos-music"
sudo install -Dm644 "$WORK/device-scripts/ztos-music.desktop" "$MNT/usr/share/applications/ztos-music.desktop"
sudo install -Dm644 "$WORK/device-scripts/ztos-music.svg" "$MNT/usr/share/icons/hicolor/scalable/apps/ztos-music.svg"
sudo install -Dm755 "$WORK/device-scripts/ztos-hw-test" "$MNT/usr/local/bin/ztos-hw-test"
sudo install -Dm644 "$WORK/device-scripts/ztos-hw-test.desktop" "$MNT/usr/share/applications/ztos-hw-test.desktop"
sudo install -Dm755 "$WORK/device-scripts/shub-setup-sar.sh" "$MNT/usr/local/bin/shub-setup-sar.sh"
sudo install -Dm644 "$WORK/device-scripts/ztos-sensorhub.service" "$MNT/etc/systemd/system/ztos-sensorhub.service"
sudo install -Dm644 "$WORK/device-scripts/50-dream-profile.conf" "$MNT/etc/wireplumber/wireplumber.conf.d/50-dream-profile.conf"
sudo install -Dm644 "$WORK/device-scripts/ztos-zygote.service" "$MNT/etc/systemd/user/ztos-zygote.service"
sudo mkdir -p "$MNT/etc/systemd/user/default.target.wants"
sudo ln -sf ../ztos-zygote.service "$MNT/etc/systemd/user/default.target.wants/ztos-zygote.service"

# Bluetooth runtime public BD address from EFS (read-only) + persistent static fallback
sudo install -Dm755 "$WORK/device-scripts/ztos-bt-set-addr" "$MNT/usr/local/sbin/ztos-bt-set-addr"
sudo install -Dm644 "$WORK/device-scripts/ztos-bt-addr.service" "$MNT/etc/systemd/system/ztos-bt-addr.service"
sudo mkdir -p "$MNT/etc/systemd/system/multi-user.target.wants"
sudo ln -sf /etc/systemd/system/ztos-bt-addr.service "$MNT/etc/systemd/system/multi-user.target.wants/ztos-bt-addr.service"

# networkd wait-online: --any --timeout=15 so charge-only usb0 does not stall boot
sudo install -Dm644 "$WORK/device-scripts/systemd-networkd-wait-online-10-any.conf" \
    "$MNT/etc/systemd/system/systemd-networkd-wait-online.service.d/10-any.conf"

# Memory policy service + timer (keep Waydroid softly bounded)
sudo install -Dm755 "$WORK/device-scripts/ztos-memory-policy" "$MNT/usr/local/sbin/ztos-memory-policy"
sudo install -Dm644 "$WORK/device-scripts/ztos-memory-policy.service" "$MNT/etc/systemd/system/ztos-memory-policy.service"
sudo install -Dm644 "$WORK/device-scripts/ztos-memory-policy.timer" "$MNT/etc/systemd/system/ztos-memory-policy.timer"
sudo mkdir -p "$MNT/etc/systemd/system/timers.target.wants"
sudo ln -sf /etc/systemd/system/ztos-memory-policy.service "$MNT/etc/systemd/system/multi-user.target.wants/ztos-memory-policy.service"
sudo ln -sf /etc/systemd/system/ztos-memory-policy.timer "$MNT/etc/systemd/system/timers.target.wants/ztos-memory-policy.timer"

sudo install -Dm644 "$WORK/chromium.desktop" "$MNT/usr/share/applications/chromium.desktop"

# Browser mobile-view flags (Arch wrappers read these for any launch method)
sudo install -Dm644 "$WORK/browser-flags/chromium-flags.conf" "$MNT/etc/chromium-flags.conf"
sudo install -Dm644 "$WORK/browser-flags/brave-flags.conf" "$MNT/etc/brave-flags.conf"
sudo install -Dm755 "$WORK/browser-flags/browser-wrapper" "$MNT/usr/local/bin/chromium"
sudo install -Dm755 "$WORK/browser-flags/browser-wrapper" "$MNT/usr/local/bin/brave"
sudo install -Dm644 "$WORK/browser-flags/brave.desktop" "$MNT/usr/share/applications/brave.desktop"

# ztmetro: ~/.config/ztmetro must exist or ztsettings cannot save theme/accent/wallpaper
sudo mkdir -p "$MNT/home/zerone/.config/ztmetro"
[ -f "$MNT/etc/skel/.config/ztmetro/tiles" ] && sudo cp -n "$MNT/etc/skel/.config/ztmetro/tiles" "$MNT/home/zerone/.config/ztmetro/tiles"
sudo chown -R 1001:1001 "$MNT/home/zerone/.config"

# Memory: 2G swapfile + zswap + vm tuning
sudo install -Dm644 "$WORK/memory/ztos-swap.service" "$MNT/etc/systemd/system/ztos-swap.service"
sudo install -Dm644 "$WORK/memory/99-ztos-memory.conf" "$MNT/etc/sysctl.d/99-ztos-memory.conf"
sudo ln -sf /etc/systemd/system/ztos-swap.service "$MNT/etc/systemd/system/multi-user.target.wants/ztos-swap.service"

# Android APK installer (UI handler for .apk + auto-install from ~/Downloads)
sudo install -Dm755 "$WORK/apk-installer/ztos-apk-install" "$MNT/usr/local/bin/ztos-apk-install"
sudo install -Dm644 "$WORK/apk-installer/ztos-apk-install.desktop" "$MNT/usr/share/applications/ztos-apk-install.desktop"
sudo install -Dm644 "$WORK/apk-installer/ztos-apk-watch.path" "$MNT/etc/systemd/user/ztos-apk-watch.path"
sudo install -Dm644 "$WORK/apk-installer/ztos-apk-watch.service" "$MNT/etc/systemd/user/ztos-apk-watch.service"
sudo ln -sf ../ztos-apk-watch.path "$MNT/etc/systemd/user/default.target.wants/ztos-apk-watch.path"

# Audio: PipeWire clock, WirePlumber rules, ALSA state, and alsa-restore override
sudo mkdir -p "$MNT/etc/pipewire/pipewire.conf.d" "$MNT/etc/wireplumber/wireplumber.conf.d" "$MNT/var/lib/alsa" "$MNT/etc/systemd/system/alsa-restore.service.d"
sudo install -Dm644 "$WORK/10-dream2lte-clock.conf" "$MNT/etc/pipewire/pipewire.conf.d/10-dream2lte-clock.conf"
sudo install -Dm644 "$WORK/51-dream2lte-softvol.conf" "$MNT/etc/wireplumber/wireplumber.conf.d/51-dream2lte-softvol.conf"
sudo install -Dm644 "$WORK/asound.state" "$MNT/var/lib/alsa/asound.state"
sudo install -Dm644 "$WORK/alsa-restore-override.conf" "$MNT/etc/systemd/system/alsa-restore.service.d/override.conf"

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
sudo sed -i "s/^#*UseDNS.*/UseDNS no/" "$MNT/etc/ssh/sshd_config"
sudo chown -R root:root "$MNT/etc/sudoers.d" 2>/dev/null || true

# Enable required units (keep S9-only ztoscoru disabled)
for u in zboot-usb-gadget.service seatd.service greetd.service zrn-passcoded.service ztos-touchkeyd.service ztos-sensorhub.service NetworkManager.service bluetooth.service alsa-restore.service; do
    if [ -f "$MNT/etc/systemd/system/$u" ]; then
        sudo ln -sf "/etc/systemd/system/$u" "$MNT/etc/systemd/system/multi-user.target.wants/$u"
    elif [ -f "$MNT/usr/lib/systemd/system/$u" ]; then
        sudo ln -sf "/usr/lib/systemd/system/$u" "$MNT/etc/systemd/system/multi-user.target.wants/$u"
    fi
done

# S8-specific clean components & power optimizations
sudo mkdir -p "$MNT/etc/ztoscoru" "$MNT/usr/local/bin"
[ -f /tmp/s8-components ] && sudo cp /tmp/s8-components "$MNT/etc/ztoscoru/components"
# USB mode switcher (MTP / SSH / Charge Only), prompt UI, watcher, and DWC3 PM rule
sudo install -Dm755 "$WORK/device-scripts/ztos-usb-mode" "$MNT/usr/local/bin/ztos-usb-mode"
sudo install -Dm755 "$WORK/device-scripts/ztos-usb-prompt" "$MNT/usr/local/bin/ztos-usb-prompt"
sudo install -Dm755 "$WORK/device-scripts/ztos-usb-watch" "$MNT/usr/local/bin/ztos-usb-watch"
sudo install -Dm644 "$WORK/device-scripts/ztos-usb-mode.desktop" "$MNT/usr/share/applications/ztos-usb-mode.desktop"
sudo install -Dm644 "$WORK/device-scripts/umtprd.conf" "$MNT/etc/umtprd/umtprd.conf"
sudo install -Dm644 "$WORK/device-scripts/99-dreamlte-usb-pm.rules" "$MNT/etc/udev/rules.d/99-dreamlte-usb-pm.rules"
sudo install -Dm644 "$WORK/device-scripts/10-default-charge.conf" "$MNT/etc/systemd/system/zboot-usb-gadget.service.d/10-default-charge.conf"
sudo install -Dm644 "$WORK/device-scripts/ztos-usb-watch.service" "$MNT/etc/systemd/user/ztos-usb-watch.service"
sudo ln -sf ../ztos-usb-watch.service "$MNT/etc/systemd/user/default.target.wants/ztos-usb-watch.service"

# Waydroid binderfs mount
if ! grep -q "binderfs" "$MNT/etc/fstab" 2>/dev/null; then
    echo "binder /dev/binderfs binder nofail,x-systemd.automount 0 0" | sudo tee -a "$MNT/etc/fstab" >/dev/null
fi

# Disable S9-only and broken sensor services
sudo rm -f "$MNT/etc/systemd/system/multi-user.target.wants/ztoscirrusaudio.service" 2>/dev/null || true
sudo rm -f "$MNT/etc/systemd/system/multi-user.target.wants/ztoscsf-sensorhub.service" 2>/dev/null || true
sudo rm -f "$MNT/etc/systemd/system/multi-user.target.wants/ztoscsf-sensord.service" 2>/dev/null || true
sudo rm -f "$MNT/etc/systemd/system/multi-user.target.wants/ztoscorenetworking-modem.service" 2>/dev/null || true
sudo rm -f "$MNT/etc/systemd/system/graphical.target.wants/ztoscoru.service" 2>/dev/null || true

# Create zerone user and run depmod via qemu-aarch64-static
if command -v qemu-aarch64-static >/dev/null 2>&1; then
    sudo cp /usr/bin/qemu-aarch64-static "$MNT/usr/bin/"
    sudo chroot "$MNT" /usr/bin/qemu-aarch64-static /bin/bash -c "
        id zerone >/dev/null 2>&1 || useradd -m -G wheel,video,input,audio,render,seat,network -s /bin/bash zerone
        echo 'zerone ALL=(ALL:ALL) NOPASSWD: ALL' > /etc/sudoers.d/zerone
        chmod 440 /etc/sudoers.d/zerone
        depmod -a '$KVER' || true
    "
    if [ -n "${ZTOS_USER_PASS:-}" ]; then
        printf 'zerone:%s\n' "$ZTOS_USER_PASS" | sudo chroot "$MNT" /usr/bin/qemu-aarch64-static /usr/sbin/chpasswd
    fi
    if [ -n "${ZTOS_ROOT_PASS:-}" ]; then
        printf 'root:%s\n' "$ZTOS_ROOT_PASS" | sudo chroot "$MNT" /usr/bin/qemu-aarch64-static /usr/sbin/chpasswd
    fi
    sudo rm -f "$MNT/usr/bin/qemu-aarch64-static"
fi

sudo umount "$MNT"
trap - EXIT
echo "=== 6. rootfs.img ready: $(ls -lh "$IMG") ==="
echo "To flash in TWRP (with adb devices showing recovery):"
echo "  adb shell 'umount -l /data 2>/dev/null; umount -l /sdcard 2>/dev/null || true'"
echo "  adb shell 'dd of=/dev/block/sda28 bs=4M' < $IMG"
echo "  adb shell 'sync && e2fsck -f -y /dev/block/sda28 && resize2fs /dev/block/sda28'"
