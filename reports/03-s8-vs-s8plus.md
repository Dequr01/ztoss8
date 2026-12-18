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
