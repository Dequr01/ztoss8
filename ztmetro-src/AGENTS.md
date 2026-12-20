# ztmetro Agent Guidelines

## Rules
- Never load whole `.c` files: read `MAP.md` first, then inspect only the needed line ranges.
- Keep all code device-agnostic: never hardcode S8 or device-specific paths, sizes, or parameters.
- Shared `FONT_*` and `TILT_*` definitions live in `core/zrn_shared_tokens.h`; app widgets and `ZMC_*` tokens live in `core/zrnmetrocore.{h,c}`—reuse them, do not duplicate.
- Use `zt_tokens.h` for shell UI font sizes, durations (ms), margins/padding, and colors; do not introduce new hardcoded UI literals.
- Work on one module per task; build natively on S8 (`make`) and verify `ZTMETRO_SCALE=2 ./ztmetro --render <dir>` after every change.
- Keep `CLEANUP-STATE.md` and `MAP.md` current when adding or moving functions across modules.

## Parallel Agent Rules
- Assign **one module per task**; never edit the same `.c/.h` file in two parallel tasks.
- Always run `scripts/perf-report.sh` **before and after** any change affecting rendering, input, or launch paths, and keep only changes that improve `p95` without regressing other metrics.
- **Never skip `tests/edge/run_edge.sh`**: verify 0 crashes, idle state return, no frames `> 4×` budget, and `/proc/<pid>/fd` stability before merging.
- Reuse shared pure-Cairo widgets in `core/zrn_widgets.h` (`zmc_media_controls_draw`, `zmc_app_badge_draw`, `zmc_searchbox_draw`) rather than duplicating paths.

## File Layout
| Module | Responsibility |
|---|---|
| `ztmetro.c` | Compositor lifecycle, output hotplug/frame dispatch, `reload()`, `uevent`, `--render`, `main()` |
| `ztmetro_internal.h` | Shared structs/enums (`zt_server`, `tile`, `zt_toplevel`), constants, `extern` globals |
| `zt_tokens.h` | Value-identical shell UI design tokens (fonts, durations ms, spacing, colors, alphas) |
| `core/zrn_shared_tokens.h` | Single source for `FONT_*` and `TILT_*` shared between shell and `core/zrnmetrocore.h` |
| `core/zrn_widgets.h` | Shared pure-Cairo widgets (`zmc_media_controls_draw`, `zmc_app_badge_draw`, `zmc_searchbox_draw`) |
| `zt_perf.c/.h` | Opt-in allocation-free ring-buffer telemetry for frames, input-to-photon, and app launch TTID/TTFD |
| `ztmetro_state.c` | Shared global definitions (`nav_h`, `g_style`, `frost_frame`) and runtime/sysfs helpers |
| `zt_applist.c/.h` | Installed `.desktop` app list, Swivel alphabetical letter board, context menu, scroll physics |
| `zt_cairo.c/.h` | Cairo texture bridge, vector & symbol icon drawing, theme colors, Pango text rendering |
| `zt_config.c/.h` | Config parser, Start tile persistence/layout, L* backlight ramp and worker thread |
| `zt_coverflow.c/.h` | Landscape switcher Cover-Flow stage/cards, Icon Rail, and split divider rendering |
| `zt_ctlpipe.c/.h` | Non-blocking control FIFO parser (`ctl_init`, `ctl_command`) for automation/testing |
| `zt_frost.c/.h` | Dual-pass quarter-res frosted glass blur strips and in-call backdrop |
| `zt_haptics.c/.h` | Force-feedback vibration device discovery and `hap()` triggers |
| `zt_hyperscan.c/.h` | App-list live search and Hyperscan universal search overlay |
| `zt_input.c/.h` | Touch state machine, pointer emulation, hardware keyboard/volume/power keys |
| `zt_lockscreen.c/.h` | Metro & DotMatrix lockscreen, clock/notifications row, `draw_media_card`, `lock()` |
| `zt_navbar.c/.h` | Navigation bar start logo loader and back/Start/search/OSK-dismiss button drawing |
| `zt_notifications.c/.h` | Volume HUD & audio sink switcher, toast banners, notification shade helpers, auth prompt |
| `zt_osk.c/.h` | On-screen keyboard geometry/drawing and virtual keyboard key emitter |
| `zt_passcode.c/.h` | Lockscreen passcode pad rendering and `zrn-passcoded` non-blocking socket IPC |
| `zt_proximity.c/.h` | In-call proximity sensor screen blanking and display idle timeout |
| `zt_rearrange.c/.h` | Start tile edit mode (drag, resize, unpin, pin), press/long-press timers, nav actions |
| `zt_render_frame.c/.h` | Top-level compositor `render_frame()` pass and rotating chrome bars |
| `zt_renderer.c/.h` | OpenGL ES 2 shaders, animation engine, 4x4 matrix math, quad emitter & batching |
| `zt_retrofit.c/.h` | ztRetrofit DotMatrix style bridge (`retro_setup`, `retro_draw`, `style_switch`) |
| `zt_shade.c/.h` | Action Center pull-down shade, Quick Actions grid, notification list layout & rendering |
| `zt_splash.c/.h` | Boot splash screen, process-tree monitor, compiling screen, sensorhub failure UI |
| `zt_status.c/.h` | Status bar, cellular/Wi-Fi/BT polling (`net_tick`, `modem_read`), `draw_splash`, peek hold |
| `zt_switcher.c/.h` | Task switcher cards, landscape Cover-Flow/Icon Rail baking, Waydroid background manager |
| `zt_tiles.c/.h` | App icon glyphs, Waydroid badge, live tile signals, Power Management tile, Start grid |
| `zt_turn.c/.h` | Turnstile/swivel output animations, boot logo, smooth orientation turn, launch flip |
| `zt_viewframe.c/.h` | Orientation rotation math, glass-to-view coordinate transforms, Cover-Flow split layout |
| `zt_wallpaper.c/.h` | Wallpaper cover cropping, lock ink luminance check, landscape wallpaper preload |
| `zt_windows.c/.h` | App launching/focusing, `background-apps.h` state, `xdg-shell` and `text-input-v3` |
