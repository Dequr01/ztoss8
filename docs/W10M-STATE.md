# W10M First-Boot State

- **Branch**: `shifting-to-w10m` (branched from `ef48513`; `main` untouched, nothing pushed)
- **Phase**: First boot completed (stopped at ~180 s on user request for `sudo reboot`)
- **S8 Host**: `ztos` (Tailscale) — reboot issued cleanly (`ztos-w10m.service` is `disabled`, so S8 reboots back into `greetd`/`ztmetro`)
- **Vendored WinDroid**: `WindySha/WinDroid` `main` (`0.7.10-beta2`, `versionCode 22`; PocketNT base `757a4b8bf4e1`)
- **Image Release Used**: `v0.7.6` (`windows.w10p`, 672,366,957 bytes)
- **SHA-256 Verified (PC & S8)**: `699642fe3120616318868dd790d2729b856e0faeaf6e6513431a5ec1a80624f9`
- **Unpack Result**: `w10m-pack unpack` — 7,650 files, 2,611,233,045 bytes (`2.5G`), 63 blocks, 5 threads, **106.3 s** (19G free remaining on `/`)
- **Self-Test (as `w10m` user on S8)**: `[ztos-w10m-host] self-test PASS`, `ldd` 0 missing libs (`pocketnt` static)
- **First Boot Result**: **BOOTED REAL W10M 10.0.15254 ARM64 TO OOBE `Welcome` SCREEN**
  - Peak W10M processes: 23 (`0` restarts)
  - Frames presented: `86` (`drm-dumb-cpu`, `1440x2960` panel, `1440x2560` W10M surface)
  - Verified screenshot captured (`1440x2560` RGB): shows real W10M status bar (no-SIM, Wi-Fi, battery), `Welcome`, `English (Philippines)`, `English (United States)`, `Emergency call`, `Next`, and Back/Start/Search nav bar
  - **Root cause found — Touch not working**: `socket_client.cpp:send_touch()` sends `T <id> <x> <y> <action>`, while `pocketnt` `win32k/rim.cpp:touch_line()` expects `T <ms> <count> <id> <d|m|u|c> <x> <y> ...` (so every touch event was dropped).
  - **Display dimensions**: W10M runs fixed `1440x2560` (16:9); S8 panel is `1440x2960` (18.5:9), so `drm_display.cpp` centers `1440x2560` with 200 px top/bottom black borders.
  - **Minor systemd note**: `StartLimitIntervalSec=30` belonged in `[Unit]`, not `[Service]` (harmless warning).
- **S8 State**: `sudo reboot` issued; `w10m-deadman.timer` and `w10m-inhibit.service` stopped; `ztos-w10m.service` disabled.
