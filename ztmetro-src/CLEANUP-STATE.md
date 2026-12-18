# ztmetro.c Cleanup State

- **Branch**: `cleanup/ztmetro-split` (pre-cleanup snapshot on `wip-before-cleanup`)
- **Current Phase**: COMPLETE (Phase N+2 Docs & Rules)
- **Last Good Commit**: `6a3298d` (dead code cleanup; docs commit pending)

## Baseline (clean native build on S8 `zerone@192.168.100.99`)
- **Source**: `ztmetro-src/ztmetro.c` (23,689 lines, sha256 `b2881ea86b3eabf62802c0d7d0f0b762d1db6edcda6b2d12925fed092d5898b4`)
- **Build Command**: `make -C /tmp/ztmetro-src ztmetro`
- **Build Time**: `2m10.398s` real (`2m5.854s` user, `0m0.887s` sys)
- **Binary Size**: `2,222,192` bytes
- **Warnings (`-Wall`)**: `11` warnings recorded in `baseline-warnings.txt`
- **Defined Globals (`nm -g --defined-only`)**: `110` symbols recorded in `baseline-symbols.txt`
- **Headless Smoke Test (`--render`)**: `exit=0`, 22 PNGs (`android-compiling.png`, `authentication-retry.png`, `authentication.png`, `hyperscan-query.png`, `hyperscan.png`, `keyboard-terminal.png`, `keyboard-trackpad.png`, `keyboard.png`, `lock.png`, `nav.png`, `sensorhub_fail.png`, `shade.png`, `splash.png`, `status.png`, `tile-0.png`..`tile-7.png`)

## Modules Done
- M00 `ztmetro_internal.h` + `ztmetro_state.c` + incremental `Makefile` (1,357L extracted from L1–1354; `ztmetro.c` 23,689L -> 22,366L)
- M01 `zt_viewframe.c/.h` (275L extracted, `ztmetro.c` -> 22,091L, 0 new warnings, 22/22 PNGs)
- M02 `zt_haptics.c/.h` (119L extracted, `ztmetro.c` -> 21,972L, 0 new warnings, 22/22 PNGs)
- M03 `zt_splash.c/.h` (560L extracted, `ztmetro.c` -> 21,412L, 0 new warnings, 22/22 PNGs)
- M04 `zt_wallpaper.c/.h` (212L extracted, `ztmetro.c` -> 21,202L, 0 new warnings, 22/22 PNGs)
- M05 `zt_proximity.c/.h` (151L extracted + named `zt_bl_state`/`zt_ramp_state`, `ztmetro.c` -> 21,029L, 0 new warnings, 22/22 PNGs)
- M06 `zt_osk.c/.h` (412L extracted + `struct zt_buffer` in `ztmetro_internal.h`, `ztmetro.c` -> 20,612L, 0 new warnings, 22/22 PNGs)
- M07 `zt_passcode.c/.h` (417L extracted + `enum ui_sound` in `ztmetro_internal.h`, `ztmetro.c` -> 20,195L, 0 new warnings, 22/22 PNGs)
- M08 `zt_retrofit.c/.h` (501L extracted + shared `quick`/`quad_rec`/`app_draw`/`frost_scan`/`scissor_state` in `ztmetro_internal.h`, `ztmetro.c` -> 19,651L, 0 new warnings, 22/22 PNGs)
- M09 `zt_hyperscan.c/.h` (604L extracted + `auth/*` linkage, `ztmetro.c` -> 19,057L, 0 new warnings, 22/22 PNGs)
- M10 `zt_config.c/.h` (1,128L extracted, `ztmetro.c` -> 17,931L, 0 new warnings, 22/22 PNGs)
- M11 `zt_tiles.c/.h` (1,101L extracted + `ROT_*`/`LF_*` in `ztmetro_internal.h`, `ztmetro.c` -> 16,830L, 0 new warnings, 22/22 PNGs)
- M12 `zt_applist.c/.h` (1,012L extracted, `ztmetro.c` -> 15,822L, 0 new warnings, 22/22 PNGs)
- M13 `zt_notifications.c/.h` (738L extracted + `auth/prompt.c` linkage, `ztmetro.c` -> 15,084L, 0 new warnings, 22/22 PNGs)
- M14 `zt_status.c/.h` (2,228L extracted, `ztmetro.c` -> 12,858L, 0 new warnings, 22/22 PNGs)
- M15 `zt_switcher.c/.h` (1,263L extracted, `ztmetro.c` -> 11,595L, 0 new warnings, 22/22 PNGs)
- M16 `zt_windows.c/.h` (1,206L extracted + `windows_bg_reload()` wrapper, `ztmetro.c` -> 10,392L, 0 new warnings, 22/22 PNGs)
- M17 `zt_rearrange.c/.h` (453L extracted, `ztmetro.c` -> 9,938L, 0 new warnings, 22/22 PNGs)
- M18 `zt_input.c/.h` (1,917L extracted, `ztmetro.c` -> 8,021L, 0 new warnings, 22/22 PNGs)
- M19 `zt_ctlpipe.c/.h` (654L extracted, `ztmetro.c` -> 7,367L, 0 new warnings, 22/22 PNGs)
- M20 `zt_cairo.c/.h` (874L extracted, `ztmetro.c` -> 6,495L, 0 new warnings, 22/22 PNGs)
- M21 `zt_renderer.c/.h` (1,311L extracted, `ztmetro.c` -> 5,183L, 0 new warnings, 22/22 PNGs)
- M22 `zt_frost.c/.h` (972L extracted, `ztmetro.c` -> 4,211L, 0 new warnings, 22/22 PNGs)
- M23 `zt_turn.c/.h` (1,886L extracted, `ztmetro.c` -> 2,324L, 0 new warnings, 22/22 PNGs)
- M24 `zt_render_frame.c/.h` (1,306L extracted, `ztmetro.c` -> 1,018L, 0 new warnings, 22/22 PNGs)

## Dead Code Removed (Phase N+1)
- Removed unused static `wp_exp()` from `zt_renderer.c` (`1f10600`, incremental build `0m3.109s`, 0 new warnings, 22/22 PNGs)
- Removed unused variable `nub_h` in `status_row()` in `zt_status.c` (`6a3298d`, build `0m17.914s`, 0 new warnings, 22/22 PNGs)

## Final Clean Build Benchmark (Phase N+2)
- **Clean Build Time (`-j4`)**: `2m23.974s` real (single-module incremental: `0m3.109s`)
- **Final `ztmetro.c`**: `1,018` lines (down from `23,689` lines)
- **Binary Size**: `2,788,064` bytes
- **Warnings / Symbols / Render**: `0` new warnings, `0` missing symbols, `--render` `exit=0` (22/22 PNGs)

## Modules Remaining
- (none — all 25 modules M00–M24 extracted, dead code cleaned, docs updated)

## Failures
- (none)
