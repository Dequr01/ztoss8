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
