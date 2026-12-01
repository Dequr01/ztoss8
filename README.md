# ztoss8

Public device layer, audio tuning, USB mode switcher (MTP / SSH / Charge Only), and `ztmetro` enhancements for **ztOS** on the **Samsung Galaxy S8 (`dreamlte` / Exynos 8895)** running mainline Linux (`7.3.0-dream2lte`).

## Repository Contents

- `device-layer/vendor/` — ztOSIAL device manifest (`manifest.toml`, `usb_gadget_udc = "10c00000.usb"`) and `dreamlte` vendor backends.
- `device-scripts/` — USB mode management and plug-in UI:
  - `ztos-usb-mode`: Switches USB gadget between **File Transfer (MTP via FunctionFS + `umtprd`)**, **USB Network & SSH (`ncm+acm`, `172.16.42.1` + DHCP)**, and **Charge Only**.
  - `ztos-usb-prompt` & `ztos-usb-mode.desktop`: Native ztMETRO (`ztos` Python SDK) USB mode picker using Settings accent color and haptics.
  - `ztos-usb-watch` & `ztos-usb-watch.service`: Debounced USB plug-in watcher that defaults to Charge Only on boot and unplug.
  - `umtprd.conf`: `uMTP-Responder` FunctionFS configuration exposing `/home/zerone` over MTP.
  - `99-dreamlte-usb-pm.rules`: Disables Exynos DWC3 runtime PM (`10c00000.usb`) for stable USB transfers.
  - `10-default-charge.conf`: `zboot-usb-gadget.service` drop-in to default to Charge Only on boot.
- `patches/ztmetro-s8-enhancements.patch` — Unified diff against `ztmetro.c` (`0.2.3`) adding:
  - Tap notification in Action Center → open/resume app (reusing running/frozen apps in memory).
  - 60 FPS GPU-accelerated horizontal swipe-to-dismiss on Action Center notifications.
  - Authentic Windows Phone 8.1 lockscreen passcode UI (wallpaper visible above dark panel, centered `enter your password` / dots, edge-to-edge 3×4 keypad, vector backspace icon, bottom-left `emergency call`).
- `10-dream2lte-clock.conf`, `51-dream2lte-softvol.conf`, `asound.state` — Tuned Madera ALSA / PipeWire / WirePlumber audio configuration.
- `restore-s8.sh` — Clean rootfs image builder for Galaxy S8 (`dreamlte`).

> **Note**: Proprietary Samsung firmware blobs (`blobs/`) and compiled GSI/kernel images (`out/`, `repos/`) are excluded from this repository.
