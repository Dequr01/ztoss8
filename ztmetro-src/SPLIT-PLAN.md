# ztmetro.c Module Split Plan

Goal: Split `ztmetro-src/ztmetro.c` (23,689 lines) into cohesive, independently editable modules with **zero behavior/visual/timing changes**.

## Shared State Strategy
1. **`ztmetro_internal.h`**:
   - Holds system/wlroots/cairo/retro `#include`s, `#define` constants, `enum`/`struct` definitions (including `struct zt_server`, `struct zt_toplevel`, `struct tile`, `struct app_item`, `struct touch_point`, `struct zt_output`, `struct frost_strip`, `struct zt_buffer`, `struct app_draw`, `struct scissor_state`, etc.), `extern` declarations for shared globals, and prototypes for cross-module functions.
2. **`ztmetro_state.c`**:
   - Defines once all shared file-scope globals (`nav_h`, `g_tile_out_ms`, `g_turn_gap_ms`, `g_app_in_ms`, `g_style`, `g_palette`, `frost_frame`, `g_nested`, `g_dump_dir`, `g_dump_name`, `g_wd_badge`, `g_sys_toast`, `test_charging`, `ramp`, `bl`, etc.) and core runtime utilities (`runtime_file`, `publish_version`, `demoloop_active`, `torch_*`, `dots`, `backend_is_window`, `perflog`, `now_ms`).
3. **Rule on Cross-Module Functions (`static` -> non-`static`)**:
   - Any function called only within its module stays `static`.
   - Any function called across `.c` boundaries becomes non-`static` (keeping its existing name unless a symbol collision is likely, in which case use `zt_<module>_` prefix; cross-check `nm -g` against `baseline-symbols.txt` at every step).
4. **Incremental Build (`Makefile`)**:
   - Compile each `.c` to `obj/ztmetro/<name>.o` using the exact same `CFLAGS`, `WARN`, `PKGS`, `VERSION_FLAGS`, and `IAL_FLAGS`, then link all `obj/ztmetro/*.o` + `retro/*.c` with `DM_WRAP_LDFLAGS`, `PKGS`, `IAL_LIBS`, `-lm -lpthread`.

## Extraction Order (Leaf / Low-Coupling First -> Core Loop Last)

Because `MAP.md` shows `S01` and `S02` are pure leaf sections and `S03..S43` participate in a UI/compositor call cycle (via `render_retry`, `draw_*`, `frame_tint`, `hap`), we extract **domain/feature leaf-like modules first** (whose interactions are narrow and well-defined), then **UI bars/panels**, then **rendering/input infrastructure**, leaving core compositor lifecycle + `main()` in a slim `ztmetro.c`.

| Step | Module | Source Sections & Line Ranges | Lines | Key Globals Needed | Public API (`.h`) | Risk |
|---|---|---|---:|---|---|---|
| M00 | `ztmetro_internal.h` + `ztmetro_state.c` | `S00`+`S01` (`1–1354`) | 1,354 | Defines shared state & utility funcs | Shared types, `extern` globals, `now_ms`, `perflog`, `runtime_file`, `torch_*`, `dots` | Low |
| M01 | `zt_viewframe.c/.h` | `S02` (`1355–1686`) | 332 | `server->width/height/orient` | `view_w`, `view_h`, `glass_to_view`, `view_to_glass`, `surface_in_view`, `rot_apply_*` | Low |
| M02 | `zt_haptics.c/.h` | `S06` (`3885–4003`) | 119 | `g_nested`, `server->haptics_*` | `hap(server, kind, group)` | Low |
| M03 | `zt_splash.c/.h` | `S17` (`9518–10077`) | 560 | `g_nested`, `g_tree`, `g_tree_ok` | `splash_*`, `draw_splash`, `draw_sensorhub_fail`, `prepare_compiling` | Low |
| M04 | `zt_wallpaper.c/.h` | `S09` (`5295–5506`) | 212 | `g_dump_name`, `server->*wall*` | `walls_load`, `image_cover` | Low |
| M05 | `zt_proximity.c/.h` | `S34` (`15118–15268`) | 151 | `bl`, `ramp` | `prox_init`, `prox_update`, `call_screen_*` | Low |
| M06 | `zt_osk.c/.h` | `S18` (`10078–10419`), `S24` (`12493–12562`) | 412 | `vkbd_impl`, `OSK_EMOJIS`, `server->osk_*` | `osk_layout`, `osk_lift`, `draw_osk`, `osk_hit`, `vkbd_*` | Low |
| M07 | `zt_passcode.c/.h` | `S36` (`15770–16186`) | 417 | `g_nested`, `server->pc_*` | `pc_status_refresh`, `pc_pad_open`, `pc_pad_close`, `draw_pc`, `pc_render`, `pc_touch_*` | Low |
| M08 | `zt_retrofit.c/.h` | `S35` (`15269–15769`) | 501 | `g_nested`, `g_style`, `g_palette` | `retro_on`, `retro_setup`, `retro_apps`, `retro_draw`, `retro_paint_*`, `retro_strip`, `retro_signal` | Med |
| M09 | `zt_hyperscan.c/.h` | `S25`+`S26` (`12563–13166`) | 604 | `HYPER_SETTINGS`, `g_dump_name`, `server->hyper*` | `hyper_open`, `hyper_close`, `hyper_search`, `hyper_key`, `hyper_touch`, `draw_hyper`, `search_*` | Med |
| M10 | `zt_config.c/.h` | `S07` (`4004–5159`) | 1,156 | `nav_h`, `g_style`, `g_palette`, `bl`, `ramp`, `ACCENTS`, `QUICK` | `load_config`, `save_tiles`, `load_tiles`, `place_tiles`, `bl_*`, `config_keep_*` | Med |
| M11 | `zt_tiles.c/.h` | `S08` (`5160–5294`), `S10`–`S12` (`5507–6472`) | 1,101 | `g_wd_badge`, `g_dump_name`, `server->tiles` | `glyph_*`, `tile_sig_*`, `tile_faces`, `bat_draw_*`, `waydroid_badge*` | Med |
| M12 | `zt_applist.c/.h` | `S13` (`6473–6545`), `S14` (`6546–7287`), `S30` (`13730–13926`) | 1,012 | `server->apps*`, `server->swivel*` | `load_apps`, `draw_apps`, `letter_*`, `app_list_*`, `app_touch_*` | Med |
| M13 | `zt_notifications.c/.h` | `S32`+`S33` (`14380–15117`) | 738 | `g_sys_toast`, `bl`, `ramp`, `g_nested` | `pipe_tell`, `perf_tell`, `draw_volume`, `draw_toast`, `note_*`, `draw_dialog`, `dialog_*`, `auth_*` | Med |
| M14 | `zt_status.c/.h` | `S15`+`S16` (`7288–9517`) | 2,230 | `test_charging`, `g_dump_dir`, `QUICK`, `server->shade*` | `draw_status`, `status_tick`, `draw_shade`, `shade_*`, `draw_lock`, `draw_nav`, `ui_sound_*` | Med |
| M15 | `zt_switcher.c/.h` | `S20`–`S23` (`11230–12492`) | 1,263 | `g_wd_*`, `WD_NAMES`, `g_wd_badge` | `switcher_*`, `cf_*`, `rail_*`, `waydroid_bg_*`, `cf_rebuild` | Med |
| M16 | `zt_windows.c/.h` | `S19` (`10420–11229`), `S27`+`S28` (`13167–13562`) | 1,206 | `waydroid_woke_ms`, `waydroid_rewaking`, `server->toplevels` | `focus_app`, `launch_app`, `run_detached`, `xdg_*`, `text_input_*` | Med-High |
| M17 | `zt_rearrange.c/.h` | `S31` (`13927–14379`) | 453 | `server->editing`, `server->tiles` | `draw_badges`, `edit_*`, `tile_drag`, `tile_resize`, `tile_unpin`, `pin_item`, `nav_activate`, `nav_hold` | Med |
| M18 | `zt_input.c/.h` | `S29` (`13563–13729`), `S37` (`16187–17650`), `S39` (`18305–18590`) | 1,917 | `touch_points`, `ringing_key`, `keyboard_*`, `pointer_*` | `touch_begin`, `touch_update`, `touch_end`, `server_new_input`, `ringing_key`, `touch_*`, `pointer_*` | High |
| M19 | `zt_ctlpipe.c/.h` | `S38` (`17651–18304`) | 654 | `g_tile_out_ms`, `g_app_in_ms`, `g_turn_gap_ms`, `test_charging`, `bl` | `ctl_init`, `ctl_readable`, `ctl_command` | Med |
| M20 | `zt_cairo.c/.h` | `S05` (`3006–3884`) | 879 | `g_palette`, `frame_uploads`, `frame_upload_bytes`, `layer_gen`, `g_dump_*`, `g_dotting` | `zt_buffer_*`, `draw_icon*`, `layer_from_cairo`, `layer_draw`, `render_text` | Med-High |
| M21 | `zt_renderer.c/.h` | `S03`+`S04` (`1687–3005`) | 1,319 | `frame_quads`, `frost_recs`, `n_frost_recs`, `qb`, `ramp` | `renderer_init`, `gl_begin`, `gl_end`, `anim_*`, `quad_*`, `qb_*`, `wp_*` | High |
| M22 | `zt_frost.c/.h` | `S41` (`19092–20070`) | 979 | `frost_frame`, `frost_recs`, `frost_rec_*`, `frost_strip*` | `frost_prepare`, `bar_layer`, `bar_solid`, `bar_back`, `call_end_begin`, `call_front`, `call_backdrop_*` | High |
| M23 | `zt_turn.c/.h` | `S40` (`18591–19091`), `S42` (`20071–21148`), `S43` (`21149–21469`) | 1,900 | `g_logo_in`, `wall_job`, `rot_wait_*` | `turn_place`, `board_frame`, `boot_logo_*`, `rot_*`, `scissor_*`, `shade_sheet_draw`, `cf_draw`, `rail_draw`, `lf_*` | High |
| M24 | `zt_render_frame.c/.h` | `S44` (`21470–22775`) | 1,306 | `frame_*`, `anim_*`, `frost_*` | `render_frame`, `status_bar_draw`, `plug_draw`, `nav_bar_draw` | High |
| Core | `ztmetro.c` (remainder) | `S45`+`S46` (`22776–23689`) | 914 | `main`, compositor startup/shutdown | `output_*`, `server_new_output`, `surface_*`, `reload`, `uevent_*`, `render_to_files`, `main` | High |

## Per-Module Extraction Gates (Mandatory After Every Extraction)
1. **Clean incremental build**: `make -C /tmp/ztmetro-src ztmetro` succeeds; `diff` of `-Wall` warnings against `baseline-warnings.txt` shows **zero new warnings**.
2. **Symbol gate**: `nm -g --defined-only /tmp/ztmetro-src/ztmetro` contains 100% of `baseline-symbols.txt` (zero removed symbols), plus only the intended new non-static exports.
3. **Line-count gate**: `lines_removed(ztmetro.c) == lines_added(<module>.c) - boilerplate_headers_and_externs`.
4. **Smoke gate**: `/tmp/ztmetro-src/ztmetro --render <tmpdir>` exits `0` and produces all 22 PNGs. Modules exercised visually only on hardware (touch, haptics, proximity, waydroid, ctlpipe, orientation turn, frost, etc.) are logged in `ztmetro-src/HUMAN-TEST.md`.
5. **Commit / Rollback**: Pass all 4 gates -> commit `"cleanup: extract <module>"` and update `CLEANUP-STATE.md`. Fail twice -> `git reset --hard` to last good commit, log reason in `CLEANUP-STATE.md`, skip to next module.
