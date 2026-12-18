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
