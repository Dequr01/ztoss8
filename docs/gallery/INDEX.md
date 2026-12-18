# ztmetro Headless Render Gallery Index

## Host Baseline (`docs/gallery/baseline-host/`)

- **Environment**: `ztbuild` (`archlinux:latest`, `x86_64`, `wlroots0.20` `0.20.3-1`, `cairo` `1.18.6-1`, `pango` `1:1.59.0-1`, `ttf-dejavu`)
- **Command**: `HOME=/tmp/zt-render-home TZ=UTC LD_PRELOAD=/tmp/fixed_time.so WLR_BACKENDS=headless WLR_RENDERER=pixman ZTMETRO_SCALE=2 ./ztmetro --render`
- **Stability check**: Rendered twice (`baseline-a/` vs `baseline-b/`): **22/22 PNGs** matched with `compare -metric AE` = `0`.
- **Contact sheet**: `docs/gallery/baseline-host/contact-sheet.png` (labeled, 5-column `montage`).
- **Rule**: Host renders are compared **only** against `docs/gallery/baseline-host/`. S8 on-device parity remains pending in `docs/PENDING-S8-VERIFY.md`.

## Rendered Files (22 PNGs + Contact Sheet)

| Name | File | Source Function (`file:line`) | What It Shows | Host Baseline |
|---|---|---|---|---|
| `android-compiling` | `docs/gallery/baseline-host/android-compiling.png` | `zt_cairo.c:prepare_compiling` | Android runtime progress bar (`128x8` bar layer overwrites text layer under same `g_dump_name`) | `AE=0` |
| `authentication` | `docs/gallery/baseline-host/authentication.png` | `zt_notifications.c:draw_dialog` | Polkit/system authentication modal dialog (`Enter your password`) | `AE=0` |
| `authentication-retry` | `docs/gallery/baseline-host/authentication-retry.png` | `zt_notifications.c:draw_dialog` | Authentication modal dialog showing `Incorrect password. Try again.` | `AE=0` |
| `hyperscan` | `docs/gallery/baseline-host/hyperscan.png` | `zt_hyperscan.c:hyper_open` -> `draw_hyper` | Hyperscan universal search empty state | `AE=0` |
| `hyperscan-query` | `docs/gallery/baseline-host/hyperscan-query.png` | `zt_hyperscan.c:draw_hyper` | Hyperscan universal search with active `"th"` query | `AE=0` |
| `keyboard` | `docs/gallery/baseline-host/keyboard.png` | `zt_osk.c:draw_osk` | Standard QWERTY on-screen keyboard with trackpad dot nub | `AE=0` |
| `keyboard-terminal` | `docs/gallery/baseline-host/keyboard-terminal.png` | `zt_osk.c:draw_osk` | OSK with extra terminal row (`Esc`, `Tab`, `Ctrl`, arrows) | `AE=0` |
| `keyboard-trackpad` | `docs/gallery/baseline-host/keyboard-trackpad.png` | `zt_osk.c:draw_osk` | OSK in `"move cursor"` trackpad overlay mode | `AE=0` |
| `lock` | `docs/gallery/baseline-host/lock.png` | `zt_status.c:draw_lock` | Metro lockscreen background/wallpaper + gradient shade | `AE=0` |
| `nav` | `docs/gallery/baseline-host/nav.png` | `zt_status.c:draw_nav` | Portrait 3-button navigation bar (`Back`, `Start`, `Search`) | `AE=0` |
| `sensorhub_fail` | `docs/gallery/baseline-host/sensorhub_fail.png` | `zt_splash.c:draw_sensorhub_fail` | SensorHub init failure screen with `Reboot` & `Continue Anyway` | `AE=0` |
| `shade` | `docs/gallery/baseline-host/shade.png` | `zt_status.c:draw_shade` | Action Center / Shade (status, 8 quick tiles, links, handle) | `AE=0` |
| `splash` | `docs/gallery/baseline-host/splash.png` | `zt_status.c:draw_splash` | Boot splash (`ztOS` 56pt light) | `AE=0` |
| `status` | `docs/gallery/baseline-host/status.png` | `zt_status.c:draw_status` | Portrait status bar (`STATUS_H=28`: signal, Wi-Fi, battery, clock) | `AE=0` |
| `tile-0` .. `tile-7` | `docs/gallery/baseline-host/tile-0.png` .. `tile-7.png` | `ztmetro.c:render_to_files` | Start screen tiles (`Phone`, `Settings`, `Files`, `Browser`, `Mail`, `Camera`, `Music`, `Terminal`) | `AE=0` |
| `contact-sheet` | `docs/gallery/baseline-host/contact-sheet.png` | `montage` | Labeled 5-column contact sheet of all 22 baseline PNGs | Built |
