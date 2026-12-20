# Pending Galaxy S8 On-Device Verification (`cleanup/split-2`)

All changes on `cleanup/split-2` passed the `ztbuild` x86_64 container gates (`make ztmetro`, `0` new warnings, `nm -g` symbol check, `22/22` headless PNG `compare -metric AE == 0`). Because host container renders use `ttf-dejavu`, lack `-DHAVE_ZTOS_IAL`, and run headless `pixman`, the following items require on-device S8 verification.

## Modules / Phases Pending S8 Verification
*(Populated step-by-step as phases complete.)*

### 1. `zt_navbar` (Phase 1)
- **What changed**: Extracted `load_logo` and `draw_nav` from `zt_status.c` into `zt_navbar.c/.h`.
- **Render command**: `ZTMETRO_SCALE=2 /tmp/ztmetro-src/ztmetro --render /tmp/s8-after`
- **Screens affected**: `nav.png` (and on-device landscape rotated nav cells, DotMatrix nav bar, boot rising nav icons).

### 2. `zt_lockscreen` (Phase 2)
- **What changed**: Extracted Metro/DotMatrix lockscreen, `draw_media_card`, `note_*`, and `lock()` from `zt_status.c` into `zt_lockscreen.c/.h`. Exported `status_row`, `draw_media_card`, `draw_ztos_logo`, `note_glyph`, `note_is_ztos`.
- **Render command**: `ZTMETRO_SCALE=2 /tmp/ztmetro-src/ztmetro --render /tmp/s8-after`
- **Screens affected**: `lock.png`, `shade.png` (and on-device lock wallpaper luminance ink, lock clock lift on notification arrival, lock media card, DotMatrix lockscreen).

### 3. `zt_shade` (Phase 3)
- **What changed**: Extracted Action Center / Shade (`SHADE_*`, `NOTE_*`, `shade_*`, `note_draw`, `notes_layout`, `notes_build`, `draw_shade`) from `zt_status.c` into `zt_shade.c/.h`, and moved `SHADE_MS` out of `ztmetro_internal.h`. Exported `draw_signal`, `draw_wifi`, `draw_data_arrow`.
- **Render command**: `ZTMETRO_SCALE=2 /tmp/ztmetro-src/ztmetro --render /tmp/s8-after`
- **Screens affected**: `shade.png`, `status.png` (and on-device shade pull/dismiss, quick-action tilt, notification swipe-to-dismiss, landscape side-sheet shade).

### 4. `zt_coverflow` (Phase 4)
- **What changed**: Extracted `cf_stage_draw`, `cf_ramp`, `cf_local_quad`, `cf_edge`, `cf_band_quad`, `cf_draw`, `rail_draw`, `cf_divider_draw` from `zt_turn.c` into `zt_coverflow.c/.h`.
- **Render command**: `ZTMETRO_SCALE=2 /tmp/ztmetro-src/ztmetro --render /tmp/s8-after`
- **Screens affected**: All 22 baseline PNGs verified `AE=0`; landscape Cover-Flow, Icon Rail, and split divider require live landscape testing on S8 (`render_to_files()` does not render landscape Cover-Flow).

### 5. Header Prune & `core/zrn_shared_tokens.h` (Phase 5)
- **What changed**: Moved 47 single-module declarations out of `ztmetro_internal.h` into module headers across 5 batches; removed 6 unused macros (`STATUS_IN_MS`, `STATUS_OUT_MS`, `TILE_LAST_LATE_MS`, `TILE_JITTER_MS`, `TILE_JITTER_SPEED`, `APP_OUT_MS`; kept `_GNU_SOURCE`); unified `FONT_*` and `TILT_*` via `core/zrn_shared_tokens.h` (preserving all existing values verbatim).
- **Build & Render check**: Build `ztmetro` and `ztsettings` on S8; run `--render` and `compare -metric AE` (`22/22` PNGs verified `AE=0` on host).

### 6. Token Consolidation (`zt_tokens.h`, Phase 6)
- `zt_navbar.c`: replaced hardcoded font sizes `24`, `17` with `ZT_FONT_NAV_GLYPH`, `ZT_FONT_NAV_ZRN` (`nav.png` / on-device OSK glyph & ZRN label, `22/22` host PNGs `AE=0`).
- `zt_wallpaper.c`: replaced progress bar track alpha `0.28` with `ZT_ALPHA_PROGRESS_TRACK` (`tile-*` live progress overlays, `22/22` host PNGs `AE=0`).
- `zt_ctlpipe.c`: replaced volume show anim `140` (`ZT_ANIM_VOL_SHOW_MS`) and volume hide timer `4000` (`ZT_TIMER_VOL_HIDE_MS`); runtime volume pipe behavior (`22/22` host PNGs `AE=0`).
- `zt_proximity.c`: replaced proximity/waydroid idle dim timer `15000` with `ZT_TIMER_IDLE_DIM_MS` (`22/22` host PNGs `AE=0`).
- `zt_rearrange.c`: replaced pinned-tile press animation duration `320` with `ZT_ANIM_PIN_PRESS_MS` (`22/22` host PNGs `AE=0`).
- `zt_render_frame.c`: replaced deferred shade row timer `600` (`ZT_TIMER_SHADE_ROW_MS`) and status idle timer `250` (`ZT_TIMER_STATUS_IDLE_MS`) (`22/22` host PNGs `AE=0`).
- `zt_retrofit.c`: replaced unlock slide duration `200` (`ZT_ANIM_RETRO_LOCK_MS`) and DotMatrix unlock app turn-in `450` (`ZT_ANIM_RETRO_APP_MS`) (`22/22` host PNGs `AE=0`).
- `zt_turn.c`: added `ZT_TIMER_RENDER_RETRY_MS` (`100`) to `zt_tokens.h`; replaced `100`, `400`, `100` timers with `ZT_TIMER_RENDER_RETRY_MS`, `ZT_TIMER_ROT_RETRY_MS`, `ZT_TIMER_ROT_POLL_MS` (`22/22` host PNGs `AE=0`).
- `zt_windows.c`: replaced snap animations `1` (`ZT_ANIM_SNAP_MS`), slow-launch poll `1000` (`ZT_TIMER_LAUNCH_WAIT_MS`), and Waydroid rewake timer `2000` (`ZT_TIMER_WD_REWAKE_MS`) (`22/22` host PNGs `AE=0`).
- `ztmetro.c`: replaced boot sensorhub poll `100` (`ZT_TIMER_BOOT_POLL_MS`) and startup net poll `3000` (`ZT_TIMER_NET_BOOT_MS`) (`22/22` host PNGs `AE=0`).
- `zt_cairo.c`: added `ZT_ALPHA_CAMERA_LENS` (`0.55`) to `zt_tokens.h`; replaced loading/compiling font `20` (`ZT_FONT_LOADING`) and camera icon lens alpha `0.55` (`ZT_ALPHA_CAMERA_LENS`) (`22/22` host PNGs `AE=0`).
- `zt_tiles.c`: replaced tile label/count fonts (`13`, `16`, `22`), back scrim alpha `0.58` (`ZT_ALPHA_TILE_DIM`), and flip anims (`500`, `520`) (`tile-*`, `22/22` host PNGs `AE=0`).
- `zt_switcher.c`: added `ZT_LUM_DIVIDER_GRIP_DARK` (`0.85`); replaced `1` snap (`ZT_ANIM_SNAP_MS`), card title `15` (`ZT_FONT_SWITCHER_TITLE`), switcher snap `180` (`ZT_ANIM_SWITCH_SNAP_MS`), Waydroid timer/toast (`5100`, `300`), and divider colors (`22/22` host PNGs `AE=0`).
- `zt_applist.c`: replaced list/search/menu fonts (`22`, `27`, `19`, `24`), menu anims (`200`, `140`), and board/search colors (`22/22` host PNGs `AE=0`).
- `zt_hyperscan.c`: replaced search/hit/group/more fonts, `ZT_MARGIN_HYPER` (`12`), open/close anims (`250`, `180`), and subtext/placeholder colors (`hyperscan`, `hyperscan-query`, `22/22` host PNGs `AE=0`).
- `zt_splash.c`: replaced sensorhub fail screen padding/fonts/colors (`28.0`, `17.0`, `16.0`, red/grey), boot nav/unlock anims (`480`, `750`), and poll timer (`100`) (`sensorhub_fail.png`, `splash.png`, `22/22` host PNGs `AE=0`).
- `zt_osk.c`: replaced keypop/emoji/letter/fn/trackpad fonts (`34`, `24`, `20`, `13`, `16`) and light/dark keyboard/trackpad colors (`keyboard.png`, `keyboard-terminal.png`, `keyboard-trackpad.png`, `22/22` host PNGs `AE=0`).
- `zt_passcode.c`: replaced PIN pad fonts (`28`, `16`, `18`, `19`), lock/slide/shake anims (`220`, `240`, `300`), tick timer (`1000`), and panel/key/disabled colors/alphas (`22/22` host PNGs `AE=0`).
- `zt_lockscreen.c`: replaced media glass alpha `0.72`, media/clock/date/count fonts (`14.5`, `12.5`, `92`, `30`, `15`, `22`), media margin `12.0` (`ZT_MARGIN_LOCK_MEDIA`), lift `300`, and snap `1` (`lock.png`, `22/22` host PNGs `AE=0`).
- `zt_status.c`: replaced signal/wifi dims (`0.3`, `0.35`), status margin `14` (`ZT_MARGIN_STATUS`), bluetooth/battery/call colors, peek anims (`180`, `220`), settle/row/net timers (`150`, `600`, `1000`), and splash logo `56.0` (`status.png`, `splash.png`, `22/22` host PNGs `AE=0`).
- `zt_shade.c`: replaced quick-tile & notification fonts (`7.6`, `17`, `22`, `14.5`, `13.5`, `10`, `21`), dark/light colors & missing alpha, `ZT_MARGIN_SHADE` (`14`), and refresh/late timers (`500`, `1200`) (`shade.png`, `22/22` host PNGs `AE=0`).
- `zt_input.c`: renamed `ZT_ANIM_SHADE_{TILT,PRESS}_MS` to `ZT_ANIM_TILE_{TILT,PRESS}_MS`; replaced tilt/press (`75`, `90`), coverflow/drop/lock/note anims (`160`, `180`, `220`, `260`, `320`), and boot/vol/shade timers (`100`, `400`, `1200`, `4000`) (`22/22` host PNGs `AE=0`).
- `zt_notifications.c`: added `ZT_TIMER_VOL_HIDE_SHORT_MS` (`2000`) and `ZT_RGB_AUTH_*` colors to `zt_tokens.h`; replaced volume/toast/dialog/auth fonts, anims (`140`, `170`, `180`, `199`, `260`, `300`), timers (`90`, `120`, `250`, `1000`, `2000`, `4000`), margins (`16`, `24.0`), and panel/auth colors (`22/22` host PNGs `AE=0`).
- `zt_status.c` (margin follow-up): replaced remaining `14` margin in `status_row()` (`L660`) with `ZT_MARGIN_STATUS` (`22/22` host PNGs `AE=0`).

## Ordered S8 Verification Checklist

> Run Steps 1–2 on `main` **before** checking out `cleanup/split-2` so the S8 baseline gallery comes from the unsplit code.

1. **Render S8 baseline from `main`**:
   ```bash
   git checkout main
   cd ztmetro-src
   make clean && make -j$(nproc) ztmetro
   mkdir -p ../docs/gallery/s8-baseline
   # Optional: test with a clean temporary HOME carrying nav_bar=on & sample tiles to capture nav.png + tile-0..7.png
   ZTMETRO_SCALE=2 ./ztmetro --render ../docs/gallery/s8-baseline
   nm -g --defined-only ztmetro | awk '{print $3}' | sort -u > /tmp/s8-baseline-syms.txt
   ```
2. **Build & render `cleanup/split-2` on S8**:
   ```bash
   git checkout cleanup/split-2
   cd ztmetro-src
   make clean && make -j$(nproc) ztmetro settings/ztsettings
   mkdir -p ../docs/gallery/s8-after
   ZTMETRO_SCALE=2 ./ztmetro --render ../docs/gallery/s8-after
   ```
3. **Compare S8 pixel output (`0` differing pixels required)**:
   ```bash
   cd ../docs/gallery
   for f in s8-baseline/*.png; do
     b=$(basename "$f")
     echo -n "$b: "
     compare -metric AE "$f" "s8-after/$b" null: 2>&1 || true
     echo ""
   done
   ```
   *(If clock HH:MM or live uptime differs between runs on `lock.png`/`status.png`/`shade.png`, run with fixed `TZ=UTC` and `LD_PRELOAD` or mask the clock box when comparing.)*
4. **Live S8 hardware & orientation checks** (not covered by `--render`):
   - Landscape orientation rotation (`rot_step`), Cover-Flow (`cf_draw`), Icon Rail (`rail_draw`), split divider (`cf_divider_draw`), landscape Action Center side sheet (`shade_sheet_draw`).
   - Action Center pull/dismiss, quick-tile magnetic tilt, notification expand/swipe-to-dismiss.
   - Lockscreen wallpaper luminance ink, passcode pad IPC (`zrn-passcoded`), media transport card, proximity blanking.
   - Hardware keyboard / volume keys repeat, `ztos-ial` hardware integration (`-DHAVE_ZTOS_IAL`).
   - DotMatrix (`ztRetrofit`) home/lock/status/nav rendering (`g_style`) and companion `ztsettings` launch.

## S8 Verification Result (2026-12-19, `zerone@192.168.100.47`)
- **Build**: Native `aarch64` (`wlroots 0.20.2`, `ztos-ial 0.2.3`). `main`: `7` warnings (`2.7M`). `cleanup/split-2`: `7` `ztmetro` warnings (`2.8M`) + `ztsettings` (`1.3M`, `20` pre-existing warnings).
- **Symbols**: `0` removed; `+8` intended exports (`draw_data_arrow`, `draw_media_card`, `draw_signal`, `draw_wifi`, `draw_ztos_logo`, `note_glyph`, `note_is_ztos`, `status_row`).
- **22-PNG Comparison (`docs/gallery/baseline-s8/`)**: `22/22` `AE=0` back-to-back (initial 90s-apart run showed `status.png` `AE=16` and `shade.png` `AE=171` exclusively in the live battery bar/percentage region `x=565..587, y=20..78`).
- **Automated `ctlpipe`**: `state`, `clock`, `wallpaper_ink`, `applist`, `home`, `osk show/hide` responded in `5–10 ms`, PID unchanged.
- **Remaining human checks**: see `docs/HUMAN-TODO.md`.
