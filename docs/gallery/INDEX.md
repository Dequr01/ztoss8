# ztmetro Headless Render Gallery Index

## Status

- **Render execution**: **SKIPPED** (`ztmetro-src/ztmetro` is an `aarch64` ELF executable; running `./ztmetro-src/ztmetro --render docs/gallery` on this `x86_64` host failed with `Exec format error`, exit `126`, no `qemu-aarch64` binary or host `wlroots`/Wayland dev libraries are installed, and S8 `zerone@192.168.100.99` is offline/timed out).
- **Contact sheet (`docs/gallery/contact-sheet.png`)**: **SKIPPED** (no rendered PNGs available yet; ImageMagick `/usr/bin/montage` IS installed on host).
- **Read-only code rule**: Respected (no `.c`, `.h`, or `Makefile` modified to cross-compile or force a host build).

## Screens Emitted by `--render` (`ztmetro.c:render_to_files`, L599–672)

`render_to_files()` runs at `360x740` logical points and writes the following PNGs (22 files verified in `ztmetro-src/CLEANUP-STATE.md` with built-in/default Start tiles `tile-0`..`tile-7`):

| Name | File | Source Function (`file:line`) | What It Shows | Status |
|---|---|---|---|---|
| `android-compiling` | `docs/gallery/android-compiling.png` | `zt_cairo.c:prepare_compiling` (L181-202) | Android runtime compilation screen (`Compiling with ztOSAndroidRuntimeV1`, progress bar outline, `Stop` button) | Not rendered (host `aarch64` exec error) |
| `status` | `docs/gallery/status.png` | `zt_status.c:draw_status` (L801-888) | Portrait status bar (`STATUS_H=28`: signal, tech, Wi-Fi, BT, battery, clock) | Not rendered |
| `lock` | `docs/gallery/lock.png` | `zt_status.c:draw_lock` (L1308-1356) | Metro lockscreen background/wallpaper + gradient shade (plus clock/notes/media sub-layers) | Not rendered |
| `hyperscan` | `docs/gallery/hyperscan.png` | `zt_hyperscan.c:hyper_open` -> `draw_hyper` (L273-373) | Hyperscan universal search empty state with prompt | Not rendered |
| `hyperscan-query` | `docs/gallery/hyperscan-query.png` | `zt_hyperscan.c:draw_hyper` (L273-373) | Hyperscan universal search with active query (`"th"` or `$ZTMETRO_HYPER`) and grouped hits | Not rendered |
| `nav` | `docs/gallery/nav.png` | `zt_status.c:draw_nav` (L2091-2154) | Portrait 3-button navigation bar (`Back`, `Start`, `Search`) | Not rendered |
| `splash` | `docs/gallery/splash.png` | `zt_status.c:draw_splash` (L2194-2221) | Boot splash (`ztOS` 56pt light or DotMatrix `"ALPHA"`) | Not rendered |
| `sensorhub_fail` | `docs/gallery/sensorhub_fail.png` | `zt_splash.c:draw_sensorhub_fail` (L417-484) | SensorHub init failure screen with warning triangle, `Reboot` and `Continue Anyway` buttons | Not rendered |
| `shade` | `docs/gallery/shade.png` | `zt_status.c:draw_shade` (L1945-2047) | Action Center / Shade (expanded status row, 8 quick action tiles, `CLEAR ALL`/`ALL SETTINGS`, notifications, handle) | Not rendered |
| `authentication` | `docs/gallery/authentication.png` | `zt_notifications.c:draw_dialog` (L343-466) | Polkit/system authentication modal dialog (`Enter your password`) | Not rendered |
| `authentication-retry` | `docs/gallery/authentication-retry.png` | `zt_notifications.c:draw_dialog` (L343-466) | Authentication modal dialog showing `Incorrect password. Try again.` state | Not rendered |
| `keyboard` | `docs/gallery/keyboard.png` | `zt_osk.c:draw_osk` (L218-344) | Standard QWERTY on-screen keyboard with trackpad dot nub | Not rendered |
| `keyboard-trackpad` | `docs/gallery/keyboard-trackpad.png` | `zt_osk.c:draw_osk` (L325-333) | OSK in `"move cursor"` trackpad overlay mode | Not rendered |
| `keyboard-terminal` | `docs/gallery/keyboard-terminal.png` | `zt_osk.c:draw_osk` (L218-344) | OSK with extra terminal row (`Esc`, `Tab`, `Ctrl`, arrows) | Not rendered |
| `tile-0` .. `tile-7` | `docs/gallery/tile-0.png` .. `tile-7.png` | `ztmetro.c:render_to_files` (L658-670) | Individual Start screen tiles (`t->color`, centered `draw_glyph`, no bottom label) | Not rendered |

*(Note: `render_to_files()` does not currently emit standalone PNGs for Start Grid assembled, App List, Swivel Letter Board, Passcode Pad, Toast Banner, Volume HUD, Task Switcher, Landscape Cover-Flow, or Icon Rail.)*

## How to Generate Gallery & Contact Sheet (when S8 is connected)

```bash
# 1. On S8 (aarch64): render all headless PNGs
ssh zerone@192.168.100.99 'mkdir -p /tmp/zt-gallery && ZTMETRO_SCALE=2 /tmp/ztmetro-src/ztmetro --render /tmp/zt-gallery'

# 2. Copy PNGs into docs/gallery/
scp 'zerone@192.168.100.99:/tmp/zt-gallery/*.png' docs/gallery/

# 3. Build labeled contact sheet on host with ImageMagick montage
montage docs/gallery/*.png -label '%t' -geometry 240x+8+8 -tile 5x -background '#111111' -fill '#ffffff' docs/gallery/contact-sheet.png
```
