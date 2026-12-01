#!/usr/bin/env bash
set -euo pipefail

# ztOS Galaxy S8 (dreamlte) Clean Restore & Rootfs Builder
# Builds a 6 GB ext4 rootfs.img with proper permissions, firmware blobs,
# device layer, services, and flashes it to USERDATA (/dev/block/sda28) in TWRP.

WORK=$HOME/ztos-s8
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
trap '# Install tuned Madera ALSA state and WirePlumber soft-mixer limit
sudo mkdir -p "$MNT/var/lib/alsa" "$MNT/etc/wireplumber/wireplumber.conf.d"
[ -f "$HOME/ztos-s8/asound.state" ] && sudo cp "$HOME/ztos-s8/asound.state" "$MNT/var/lib/alsa/asound.state"
[ -f "$HOME/ztos-s8/51-dream2lte-softvol.conf" ] && sudo cp "$HOME/ztos-s8/51-dream2lte-softvol.conf" "$MNT/etc/wireplumber/wireplumber.conf.d/51-dream2lte-softvol.conf"
sudo chown -R root:root "$MNT/etc/sudoers.d" 2>/dev/null || true
sudo sed -i "s/^#*UseDNS.*/UseDNS no/" "$MNT/etc/ssh/sshd_config"

# Install tuned Madera ALSA state, PipeWire clock, WirePlumber S16LE rule, and alsa-restore -L override
sudo mkdir -p "$MNT/var/lib/alsa" "$MNT/etc/pipewire/pipewire.conf.d" "$MNT/etc/wireplumber/wireplumber.conf.d" "$MNT/etc/systemd/system/alsa-restore.service.d"
[ -f "$HOME/ztos-s8/asound.state" ] && sudo cp "$HOME/ztos-s8/asound.state" "$MNT/var/lib/alsa/asound.state"
[ -f "$HOME/ztos-s8/10-dream2lte-clock.conf" ] && sudo cp "$HOME/ztos-s8/10-dream2lte-clock.conf" "$MNT/etc/pipewire/pipewire.conf.d/10-dream2lte-clock.conf"
[ -f "$HOME/ztos-s8/51-dream2lte-softvol.conf" ] && sudo cp "$HOME/ztos-s8/51-dream2lte-softvol.conf" "$MNT/etc/wireplumber/wireplumber.conf.d/51-dream2lte-softvol.conf"
sudo tee "$MNT/etc/systemd/system/alsa-restore.service.d/override.conf" >/dev/null <<'EOF'
[Service]
ExecStartPre=/usr/bin/mkdir -p /run/lock
ExecStart=
ExecStart=-/usr/bin/alsactl -L restore
ExecStop=
ExecStop=-/usr/bin/alsactl -L store
EOF

sudo umount "$MNT"  2>/dev/null || true' EXIT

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

# Install tuned Madera ALSA state, WirePlumber soft-mixer limit, and alsa-restore -L override
sudo mkdir -p "$MNT/var/lib/alsa" "$MNT/etc/wireplumber/wireplumber.conf.d" "$MNT/etc/systemd/system/alsa-restore.service.d"
[ -f "$HOME/ztos-s8/asound.state" ] && sudo cp "$HOME/ztos-s8/asound.state" "$MNT/var/lib/alsa/asound.state"
[ -f "$HOME/ztos-s8/51-dream2lte-softvol.conf" ] && sudo cp "$HOME/ztos-s8/51-dream2lte-softvol.conf" "$MNT/etc/wireplumber/wireplumber.conf.d/51-dream2lte-softvol.conf"
sudo tee "$MNT/etc/systemd/system/alsa-restore.service.d/override.conf" >/dev/null <<'EOF'
[Service]
ExecStartPre=/usr/bin/mkdir -p /run/lock
ExecStart=
ExecStart=-/usr/bin/alsactl -L restore
ExecStop=
ExecStop=-/usr/bin/alsactl -L store
EOF
sudo chown -R root:root "$MNT/etc/sudoers.d" 2>/dev/null || true
sudo sed -i "s/^#*UseDNS.*/UseDNS no/" "$MNT/etc/ssh/sshd_config"

sudo umount "$MNT"
trap - EXIT
echo "=== 6. rootfs.img ready: $(ls -lh "$IMG") ==="
echo "To flash in TWRP (with adb devices showing recovery):"
echo "  adb shell 'umount -l /sdcard 2>/dev/null || true'"
echo "  adb shell 'dd of=/dev/block/sda28 bs=4M' < $IMG"
echo "  adb shell 'sync && e2fsck -f -y /dev/block/sda28 && resize2fs /dev/block/sda28'"
