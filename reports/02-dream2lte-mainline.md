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
