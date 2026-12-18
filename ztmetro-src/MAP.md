# ztmetro.c Structural Map

- **File**: `ztmetro-src/ztmetro.c` (23689 lines, 47 sections, 689 functions, 65 file-scope globals/statics)

## 1. Sections (Gap-Free Line Ranges)

| ID | Lines | Count | Slug | Banner / Responsibility | Functions | Outbound Deps | Leaf? |
|---|---|---:|---|---|---:|---|---|
| S00 | 1–604 | 604 | `preamble_types_globals` | Preamble, includes, #defines, structs, core server state | 7 | (none) |  |
| S01 | 605–1354 | 750 | `the_on_screen_keyboard_s_keys` | the on-screen keyboard's keys | 3 | (none) | YES |
| S02 | 1355–1686 | 332 | `the_view_frame_which_way_is_up_for_t` | the view frame: which way is up for the viewer ----------------------- | 31 | (none) | YES |
| S03 | 1687–2804 | 1118 | `renderer_animation_matrices_textured` | renderer: animation, matrices, textured quads | 38 | S01, S07, S32, S33 |  |
| S04 | 2805–3005 | 201 | `quad_batch_start_s_quads_each_tile_s` | quad_batch: Start's quads (each tile's photo window and its face) in | 5 | S03 |  |
| S05 | 3006–3884 | 879 | `what_the_shell_draws_itself_cairo_th` | what the shell draws itself: cairo, then a texture | 22 | S00, S01, S02, S03, S04, S19, S35, S40 |  |
| S06 | 3885–4003 | 119 | `haptics` | haptics | 2 | S01 |  |
| S07 | 4004–5159 | 1156 | `configuration_and_tiles` | configuration and tiles | 36 | S00, S02, S03, S32 |  |
| S08 | 5160–5294 | 135 | `glyphs_made_from_the_applications_ow` | glyphs made from the applications' own icons (see ztapps) | 5 | S00, S05 |  |
| S09 | 5295–5506 | 212 | `wallpapers` | wallpapers | 6 | S02, S04, S05 |  |
| S10 | 5507–5652 | 146 | `android_apps_under_waydroid_the_runt` | Android apps under Waydroid: the runtime's badge ---------------------- | 5 | S05, S08, S09, S13 |  |
| S11 | 5653–6048 | 396 | `live_tiles_tile_signals` | live tiles: tile signals --------------------------------------------------- | 14 | S01, S02, S03, S05, S09, S10, S13, S15, S35 |  |
| S12 | 6049–6472 | 424 | `the_battery_s_draw_power_management_` | the battery's draw (Power Management's tile) | 14 | S01, S03, S04, S10, S11, S15, S30, S35 |  |
| S13 | 6473–6545 | 73 | `the_app_list` | the app list | 5 | S00, S02, S05, S08, S10 |  |
| S14 | 6546–7287 | 742 | `the_app_list_s_letters_swivel_over_t` | the app list's letters: Swivel over the list ---------------------------- | 21 | S01, S02, S03, S05, S06, S08, S10, S13, S15, S20, S22, S23, S31, S35, S40 |  |
| S15 | 7288–9347 | 2060 | `status_bar` | status bar | 65 | S00, S01, S02, S03, S05, S08, S12, S13, S14, S20, S32, S34, S35, S36, S41 |  |
| S16 | 9348–9517 | 170 | `nav_bar` | nav bar | 4 | S03, S05, S32, S35 |  |
| S17 | 9518–10077 | 560 | `the_splash_s_tree` | the splash's tree ------------------------------------------------------ | 14 | S01, S03, S05, S35 |  |
| S18 | 10078–10419 | 342 | `on_screen_keyboard_layout_and_drawin` | on-screen keyboard: layout and drawing | 10 | S00, S02, S03, S05 |  |
| S19 | 10420–11229 | 810 | `which_app_is_in_front_and_how_much_r` | which app is in front, and how much room it gets | 31 | S00, S01, S02, S03, S05, S06, S11, S12, S13, S14, S15, S16, S18, S20, S22, S23, S30, S32, S35, S43 |  |
| S20 | 11230–11392 | 163 | `the_app_switcher` | the app switcher | 7 | S02, S03, S05, S06, S12, S13, S19 |  |
| S21 | 11393–11658 | 266 | `cover_flow_landscape_start_s_open_ap` | cover-flow: landscape Start's open apps ------------------------------ | 13 | S02, S03, S04, S05, S08, S10, S12, S19 |  |
| S22 | 11659–12094 | 436 | `waydroid_in_the_background` | Waydroid in the background -------------------------------------------- | 15 | S00, S01, S02, S03, S06, S10, S13, S19, S20, S21, S23, S32, S43 |  |
| S23 | 12095–12492 | 398 | `the_icon_rail_the_cover_flow_s_narro` | the icon rail: the cover-flow's narrow form ---------------------------- | 14 | S01, S02, S03, S05, S06, S07, S13, S15, S19, S20, S21, S32, S43 |  |
| S24 | 12493–12562 | 70 | `virtual_keyboard` | virtual keyboard | 2 | S01 |  |
| S25 | 12563–12616 | 54 | `searching_the_app_list` | searching the app list | 3 | S14, S19 |  |
| S26 | 12617–13166 | 550 | `hyperscan_one_search_over_everything` | Hyperscan: one search over everything ---------------------------------- | 15 | S02, S03, S05, S06, S08, S13, S15, S18, S19, S23, S24, S25 |  |
| S27 | 13167–13484 | 318 | `xdg_shell` | xdg-shell | 13 | S01, S02, S03, S05, S12, S13, S15, S19, S20, S22, S41, S42 |  |
| S28 | 13485–13562 | 78 | `text_input_v3_a_focused_field_asks_f` | text-input-v3: a focused field asks for the keyboard | 5 | S01, S19 |  |
| S29 | 13563–13729 | 167 | `touch` | touch | 12 | S02, S03, S13, S15, S18, S19 |  |
| S30 | 13730–13926 | 197 | `the_app_list_under_a_finger` | the app list under a finger | 14 | S02, S03, S05, S13, S14 |  |
| S31 | 13927–14379 | 453 | `rearranging_start` | rearranging Start | 16 | S01, S02, S03, S05, S06, S07, S10, S13, S14, S15, S18, S19, S20, S24, S25, S26, S29, S30, S35, S36 |  |
| S32 | 14380–14714 | 335 | `volume_hud_toast_notifications` | pipe_tell, audio output switcher/volume HUD, toast & notification helpers | 16 | S02, S03, S05, S06, S15, S23 |  |
| S33 | 14715–15117 | 403 | `modal_dialog_and_auth_prompt` | Metro top modal dialog & #include auth/prompt.c | 12 | S00, S01, S02, S03, S05, S06, S07, S13, S15, S19, S23, S30, S31, S32, S36 |  |
| S34 | 15118–15268 | 151 | `proximity_in_a_call` | proximity in a call | 8 | S00, S01, S03, S07, S32, S33, S37 |  |
| S35 | 15269–15769 | 501 | `ztretrofit_the_shell_s_styles` | ztRetrofit: the shell's styles | 26 | S00, S01, S03, S05, S06, S07, S12, S15, S16, S19, S23 |  |
| S36 | 15770–16186 | 417 | `the_passcode_over_the_lock_zrn_passc` | the passcode over the lock (zrn-passcoded; passcoded/LOCKSCREEN-SPEC.md) ---- | 23 | S01, S03, S05, S06, S13, S15, S23, S35 |  |
| S37 | 16187–17650 | 1464 | `touch_and_pointer_input` | Touch begin/update/end & Wayland touch/pointer listeners | 14 | S01, S02, S03, S06, S07, S13, S14, S15, S16, S18, S19, S20, S21, S22, S23, S24, S25, S26, S29, S30, S31, S32, S33, S34, S35, S36, S40, S42 |  |
| S38 | 17651–18304 | 654 | `control_pipe_drive_the_shell_without` | control pipe: drive the shell without a finger | 3 | S00, S01, S02, S03, S05, S06, S07, S09, S11, S12, S14, S15, S19, S23, S24, S31, S32, S33, S34, S35, S37, S39, S41 |  |
| S39 | 18305–18590 | 286 | `keyboard_the_phone_s_hardware_keys_o` | keyboard (the phone's hardware keys, or a real one) | 10 | S00, S01, S06, S23, S31, S33, S34, S41 |  |
| S40 | 18591–19091 | 501 | `output` | output | 20 | S01, S02, S03, S04, S05, S13, S14, S19 |  |
| S41 | 19092–20070 | 979 | `the_status_and_nav_bars_over_start_a` | the status and nav bars over Start and the app list | 21 | S00, S01, S03, S04, S05, S15, S19, S20, S35, S40 |  |
| S42 | 20071–21148 | 1078 | `the_turn_from_one_orientation_to_ano` | the turn: from one orientation to another ---------------------------- | 41 | S01, S02, S03, S04, S05, S07, S09, S13, S14, S15, S18, S19, S21, S22, S23, S26, S30, S32, S33, S35, S40 |  |
| S43 | 21149–21469 | 321 | `the_launch_flip_windows_8_1_s_in_lan` | the launch flip: Windows 8.1's, in landscape ---------------------------- | 9 | S01, S02, S03, S04, S05, S08, S19, S20, S21, S29 |  |
| S44 | 21470–22775 | 1306 | `bar_draw_and_render_frame` | Bar drawing helpers & render_frame compositor pass | 5 | S00, S01, S02, S03, S04, S05, S09, S12, S13, S14, S15, S17, S19, S20, S22, S23, S29, S30, S32, S35, S36, S40, S41, S42, S43 |  |
| S45 | 22776–23034 | 259 | `output_and_surface_events` | Output frame/mode/new_output & wl_surface lifecycle | 9 | S01, S03, S05, S07, S09, S12, S14, S15, S16, S17, S18, S22, S34, S40, S44 |  |
| S46 | 23035–23689 | 655 | `reload_uevent_render_main` | SIGHUP reload(), uevent, --render DIR, main() | 5 | S00, S01, S02, S03, S05, S06, S07, S08, S09, S11, S12, S14, S15, S16, S17, S18, S19, S22, S23, S26, S30, S31, S32, S33, S35, S38, S39, S42 |  |

## 2. Strongly Connected Components (Cycles)

- **Cycle**: S03, S04, S05, S07, S08, S09, S10, S11, S12, S13, S14, S15, S16, S18, S19, S20, S21, S22, S23, S25, S26, S29, S30, S31, S32, S33, S34, S35, S36, S37, S40, S41, S42, S43

**Leaf Sections (excluding `S00`)**: S01, S02


## 3. Functions per Section (>200 lines flagged with `**>200**`)

- Total functions > 200 lines: **8**

  - `draw_icon_vector` (S05, L3427–L3868, **442 lines**)
  - `status_row` (S15, L7649–L7949, **301 lines**)
  - `touch_begin` (S37, L16187–L16735, **549 lines**)
  - `touch_update` (S37, L16755–L17141, **387 lines**)
  - `touch_end` (S37, L17143–L17559, **417 lines**)
  - `ctl_command` (S38, L17661–L18254, **594 lines**)
  - `render_frame` (S44, L21583–L22774, **1192 lines**)
  - `main` (S46, L23345–L23689, **345 lines**)

### Complete Function Index by Section

#### S00 `preamble_types_globals` (L1–L604, 7 functions)
- `runtime_file`: L125–L130 (6L)
- `publish_version`: L134–L144 (11L)
- `demoloop_active`: L147–L150 (4L)
- `torch_resolve`: L236–L297 (62L)
- `torch_sysfs_path`: L298–L298 (1L)
- `torch_sysfs_level`: L299–L299 (1L)
- `dots`: L547–L554 (8L)

#### S01 `the_on_screen_keyboard_s_keys` (L605–L1354, 3 functions)
- `backend_is_window`: L1325–L1335 (11L)
- `perflog`: L1340–L1347 (8L)
- `now_ms`: L1349–L1353 (5L)

#### S02 `the_view_frame_which_way_is_up_for_t` (L1355–L1686, 31 functions)
- `orient_from_daemon`: L1412–L1419 (8L)
- `app_id_turns`: L1463–L1470 (8L)
- `command_turns`: L1475–L1487 (13L)
- `app_turns`: L1490–L1501 (12L)
- `view_w`: L1504–L1506 (3L)
- `view_h`: L1507–L1509 (3L)
- `view_pw`: L1511–L1514 (4L)
- `view_ph`: L1515–L1518 (4L)
- `inset_top`: L1520–L1522 (3L)
- `inset_bottom`: L1523–L1525 (3L)
- `inset_left`: L1526–L1528 (3L)
- `inset_right`: L1529–L1531 (3L)
- `area_x`: L1533–L1535 (3L)
- `area_y`: L1536–L1538 (3L)
- `area_w`: L1539–L1541 (3L)
- `area_h`: L1542–L1544 (3L)
- `cf_w_max`: L1568–L1570 (3L)
- `cf_form_w`: L1573–L1580 (8L)
- `cf_width`: L1581–L1586 (6L)
- `land_start_x`: L1587–L1589 (3L)
- `land_start_w`: L1590–L1592 (3L)
- `land_block_w`: L1595–L1598 (4L)
- `shade_travel`: L1604–L1608 (5L)
- `shade_panel_h`: L1609–L1611 (3L)
- `shade_sheet_x0`: L1614–L1616 (3L)
- `phys_to_view`: L1619–L1625 (7L)
- `view_to_phys`: L1627–L1633 (7L)
- `frame_set`: L1638–L1658 (21L)
- `view_begin`: L1662–L1664 (3L)
- `view_end`: L1665–L1667 (3L)
- `scissor_view`: L1672–L1685 (14L)

#### S03 `renderer_animation_matrices_textured` (L1687–L2804, 38 functions)
- `damage`: L1689–L1694 (6L)
- `menu_ms`: L1698–L1700 (3L)
- `pin_file_pages`: L1728–L1785 (58L)
- `motion_lease`: L1787–L1801 (15L)
- `wp_g`: L1807–L1809 (3L)
- `wp_log`: L1810–L1810 (1L)
- `wp_exp`: L1811–L1811 (1L)
- `animate`: L1813–L1843 (31L)
- `animate_spring`: L1847–L1856 (10L)
- `animate_rev`: L1861–L1870 (10L)
- `animate_at`: L1875–L1884 (10L)
- `animate_wplog`: L1888–L1897 (10L)
- `anim_target`: L1900–L1907 (8L)
- `animating`: L1909–L1916 (8L)
- `anim_stop`: L1919–L1925 (7L)
- `anims_step`: L1929–L1970 (42L)
- `mat_identity`: L1973–L1976 (4L)
- `mat_mul`: L1978–L1987 (10L)
- `mat_translate`: L1990–L1996 (7L)
- `mat_translate3`: L1998–L2005 (8L)
- `mat_scale`: L2007–L2013 (7L)
- `mat_rotate_y`: L2017–L2025 (9L)
- `mat_rotate_z`: L2029–L2037 (9L)
- `cubic_bezier`: L2041–L2067 (27L)
- `mat_rotate_x`: L2070–L2078 (9L)
- `projection_set`: L2087–L2102 (16L)
- `gl_begin`: L2104–L2110 (7L)
- `gl_end`: L2112–L2114 (3L)
- `gl_program`: L2118–L2198 (81L)
- `gl_program_batch`: L2206–L2280 (75L)
- `gl_link`: L2284–L2314 (31L)
- `frost_init`: L2333–L2497 (165L)
- `renderer_init`: L2499–L2553 (55L)
- `frame_tint`: L2574–L2583 (10L)
- `quad_mvp`: L2587–L2622 (36L)
- `quad_aa_grow`: L2629–L2652 (24L)
- `quad_emit`: L2674–L2772 (99L)
- `frost_rec_note`: L2775–L2803 (29L)

#### S04 `quad_batch_start_s_quads_each_tile_s` (L2805–L3005, 5 functions)
- `quad_batch_flush`: L2824–L2892 (69L)
- `quad_batch_begin`: L2894–L2897 (4L)
- `quad_batch_end`: L2899–L2902 (4L)
- `quad_batch_add`: L2905–L2972 (68L)
- `quad`: L2974–L3004 (31L)

#### S05 `what_the_shell_draws_itself_cairo_th` (L3006–L3884, 22 functions)
- `zt_buffer_create`: L3016–L3031 (16L)
- `zt_buffer_show`: L3040–L3116 (77L)
- `layer_draw`: L3118–L3126 (9L)
- `layer_draw_swivel`: L3131–L3139 (9L)
- `app_ready`: L3143–L3155 (13L)
- `loading_active`: L3168–L3171 (4L)
- `prepare_loading`: L3173–L3187 (15L)
- `prepare_compiling`: L3189–L3210 (22L)
- `draw_loading`: L3212–L3263 (52L)
- `set_rgb`: L3265–L3273 (9L)
- `shell_light`: L3281–L3283 (3L)
- `shell_bg_color`: L3284–L3286 (3L)
- `shell_fg_color`: L3287–L3289 (3L)
- `shell_bg_tex`: L3291–L3293 (3L)
- `shell_fg_tex`: L3294–L3296 (3L)
- `draw_text`: L3300–L3326 (27L)
- `wrap_text`: L3330–L3364 (35L)
- `shift_arrow_path`: L3366–L3375 (10L)
- `draw_icon_symbol`: L3384–L3421 (38L)
- `draw_icon_vector`: L3427–L3868 (442L) **>200**
- `icon_shape`: L3872–L3875 (4L)
- `draw_icon`: L3877–L3882 (6L)

#### S06 `haptics` (L3885–L4003, 2 functions)
- `haptics_init`: L3908–L3961 (54L)
- `hap`: L3963–L4002 (40L)

#### S07 `configuration_and_tiles` (L4004–L5159, 36 functions)
- `parse_color`: L4017–L4027 (11L)
- `trim`: L4029–L4037 (9L)
- `quick_parse`: L4057–L4069 (13L)
- `config_keep_text`: L4075–L4101 (27L)
- `config_keep`: L4103–L4107 (5L)
- `lstar_to_y`: L4181–L4183 (3L)
- `ramp_dark_for`: L4186–L4189 (4L)
- `ramp_level_for`: L4191–L4195 (5L)
- `ramp_write`: L4197–L4204 (8L)
- `ramp_publish`: L4208–L4220 (13L)
- `bl_ramp_thread`: L4222–L4270 (49L)
- `bl_ramp_redraw`: L4272–L4277 (6L)
- `ramp_goal`: L4280–L4290 (11L)
- `ramp_snap`: L4294–L4303 (10L)
- `bl_thread`: L4305–L4352 (48L)
- `bl_band`: L4356–L4361 (6L)
- `bl_request`: L4363–L4369 (7L)
- `bl_landed`: L4372–L4379 (8L)
- `bl_written`: L4381–L4386 (6L)
- `bl_settled`: L4388–L4393 (6L)
- `backlight_usable`: L4395–L4397 (3L)
- `backlight_start_thread`: L4399–L4412 (14L)
- `backlight_init`: L4414–L4490 (77L)
- `backlight_set`: L4493–L4539 (47L)
- `backlight_darkening`: L4546–L4560 (15L)
- `backlight_manual`: L4567–L4569 (3L)
- `load_config`: L4571–L4760 (190L)
- `rot_tell_sensor`: L4767–L4779 (13L)
- `add_tile`: L4781–L4795 (15L)
- `in_path`: L4797–L4816 (20L)
- `load_tiles`: L4831–L4890 (60L)
- `load_builtin_tiles`: L4892–L4921 (30L)
- `cells_free`: L4925–L4937 (13L)
- `place_tiles_free`: L4945–L5019 (75L)
- `place_tiles`: L5023–L5126 (104L)
- `save_tiles`: L5129–L5158 (30L)

#### S08 `glyphs_made_from_the_applications_ow` (L5160–L5294, 5 functions)
- `cache_path`: L5162–L5169 (8L)
- `glyph_get`: L5173–L5217 (45L)
- `glyphs_forget`: L5219–L5226 (8L)
- `app_symbol_name`: L5233–L5257 (25L)
- `draw_glyph`: L5259–L5292 (34L)

#### S09 `wallpapers` (L5295–L5506, 6 functions)
- `image_cover`: L5304–L5340 (37L)
- `lock_wall_ink`: L5349–L5385 (37L)
- `walls_load`: L5389–L5421 (33L)
- `wall_land_upload`: L5427–L5438 (12L)
- `wall_under`: L5444–L5489 (46L)
- `tile_progress`: L5496–L5505 (10L)

#### S10 `android_apps_under_waydroid_the_runt` (L5507–L5652, 5 functions)
- `wd_command`: L5527–L5542 (16L)
- `wd_app_id`: L5544–L5546 (3L)
- `wd_badge_glyph`: L5551–L5578 (28L)
- `tile_badge`: L5583–L5611 (29L)
- `draw_tile`: L5613–L5651 (39L)

#### S11 `live_tiles_tile_signals` (L5653–L6048, 14 functions)
- `command_key`: L5696–L5708 (13L)
- `tile_key`: L5710–L5712 (3L)
- `tile_for_key`: L5716–L5732 (17L)
- `draw_tile_back`: L5741–L5815 (75L)
- `tile_on_screen`: L5819–L5831 (13L)
- `tile_faces`: L5837–L5867 (31L)
- `tile_signal_clear`: L5869–L5885 (17L)
- `tile_signal_field`: L5888–L5907 (20L)
- `tile_signal_begin`: L5909–L5915 (7L)
- `tile_signal_commit`: L5918–L5925 (8L)
- `live_read`: L5929–L5969 (41L)
- `live_signal`: L5972–L6002 (31L)
- `live_watch_readable`: L6007–L6028 (22L)
- `live_watch_start`: L6030–L6047 (18L)

#### S12 `the_battery_s_draw_power_management_` (L6049–L6472, 14 functions)
- `power_dir`: L6051–L6082 (32L)
- `power_read`: L6084–L6096 (13L)
- `power_tile`: L6100–L6109 (10L)
- `power_sample`: L6118–L6217 (100L)
- `power_tick`: L6222–L6242 (21L)
- `signal_short`: L6246–L6262 (17L)
- `tile_flip_to`: L6265–L6283 (19L)
- `live_tick`: L6291–L6352 (62L)
- `android_command_matches`: L6359–L6371 (13L)
- `android_window_command`: L6373–L6382 (10L)
- `home_flip_fired`: L6386–L6400 (15L)
- `home_flip_arm`: L6403–L6424 (22L)
- `tile_back_sweep`: L6434–L6460 (27L)
- `draw_start`: L6462–L6471 (10L)

#### S13 `the_app_list` (L6473–L6545, 5 functions)
- `text_width`: L6475–L6495 (21L)
- `list_margin`: L6497–L6499 (3L)
- `start_land`: L6502–L6504 (3L)
- `search_box_y`: L6507–L6509 (3L)
- `draw_item`: L6513–L6542 (30L)

#### S14 `the_app_list_s_letters_swivel_over_t` (L6546–L7287, 21 functions)
- `board_side`: L6552–L6554 (3L)
- `board_cell_land`: L6560–L6568 (9L)
- `board_open`: L6570–L6641 (72L)
- `board_close`: L6645–L6655 (11L)
- `board_tap`: L6659–L6698 (40L)
- `board_go`: L6701–L6713 (13L)
- `list_relayout`: L6718–L6739 (22L)
- `draw_rounds`: L6743–L6767 (25L)
- `draw_search`: L6772–L6805 (34L)
- `load_apps`: L6812–L6899 (88L)
- `list_pinned`: L6904–L6928 (25L)
- `list_prepare`: L6936–L7002 (67L)
- `scroll_max`: L7004–L7016 (13L)
- `scroll_resist`: L7019–L7027 (9L)
- `scroll_step`: L7030–L7057 (28L)
- `scroll_held`: L7060–L7068 (9L)
- `note_held`: L7071–L7079 (9L)
- `touch_resample`: L7092–L7114 (23L)
- `physics_step`: L7116–L7265 (150L)
- `page_go`: L7270–L7279 (10L)
- `set_scroll`: L7281–L7286 (6L)

#### S15 `status_bar` (L7288–L9347, 65 functions)
- `read_battery`: L7290–L7327 (38L)
- `wifi_up`: L7329–L7362 (34L)
- `cell_registered`: L7372–L7374 (3L)
- `cell_searching`: L7377–L7379 (3L)
- `signal_sweep_kick`: L7386–L7391 (6L)
- `bars_lit`: L7399–L7408 (10L)
- `modem_read`: L7413–L7475 (63L)
- `draw_signal`: L7479–L7489 (11L)
- `draw_wifi`: L7491–L7514 (24L)
- `draw_data_arrow`: L7521–L7541 (21L)
- `status_pop`: L7545–L7552 (8L)
- `status_pop_end`: L7554–L7559 (6L)
- `wifi_bars`: L7565–L7585 (21L)
- `on_charger`: L7591–L7625 (35L)
- `st_cell_put`: L7637–L7646 (10L)
- `status_row`: L7649–L7949 (301L) **>200**
- `status_want`: L7954–L8004 (51L)
- `status_moving`: L8007–L8014 (8L)
- `status_clock2_bake`: L8020–L8041 (22L)
- `shell_in_motion`: L8047–L8066 (20L)
- `status_idle`: L8072–L8086 (15L)
- `draw_status`: L8088–L8175 (88L)
- `signal_sweep_fired`: L8177–L8187 (11L)
- `bars_step_fired`: L8192–L8203 (12L)
- `peek_show`: L8207–L8217 (11L)
- `peek_timed_out`: L8219–L8222 (4L)
- `plug_over`: L8233–L8242 (10L)
- `note_apps`: L8246–L8260 (15L)
- `note_glyph`: L8264–L8277 (14L)
- `draw_ztos_logo`: L8283–L8290 (8L)
- `note_is_ztos`: L8296–L8303 (8L)
- `note_key_usable`: L8306–L8309 (4L)
- `note_key`: L8315–L8367 (53L)
- `note_who`: L8370–L8377 (8L)
- `retro_paint_lock`: L8381–L8404 (24L)
- `draw_media_card`: L8421–L8472 (52L)
- `draw_lock_clock`: L8474–L8491 (18L)
- `draw_lock_notes`: L8496–L8533 (38L)
- `draw_lock_media`: L8537–L8551 (15L)
- `lock_lift_sync`: L8556–L8571 (16L)
- `lock_notes_changed`: L8574–L8581 (8L)
- `draw_lock_status`: L8584–L8589 (6L)
- `lock_status_redraw`: L8592–L8598 (7L)
- `draw_lock`: L8600–L8648 (49L)
- `ui_sound`: L8656–L8670 (15L)
- `lock`: L8672–L8686 (15L)
- `bt_state_read`: L8693–L8719 (27L)
- `net_tick`: L8721–L8801 (81L)
- `clock_tick`: L8804–L8820 (17L)
- `shade_tile_rect`: L8839–L8845 (7L)
- `shade_links_y`: L8847–L8851 (5L)
- `shade_hit`: L8859–L8898 (40L)
- `shade_tile_draw`: L8901–L8967 (67L)
- `note_draw`: L8972–L9030 (59L)
- `notes_layout`: L9033–L9077 (45L)
- `notes_build`: L9082–L9112 (31L)
- `shade_tile_sig`: L9116–L9136 (21L)
- `draw_shade_tiles`: L9138–L9154 (17L)
- `shade_panel_sig_gen`: L9158–L9169 (12L)
- `shade_panel_sig`: L9170–L9172 (3L)
- `shade_row_paint`: L9175–L9184 (10L)
- `shade_later_fired`: L9188–L9220 (33L)
- `shade_refresh`: L9224–L9237 (14L)
- `draw_shade`: L9239–L9341 (103L)
- `shade_set_open`: L9343–L9346 (4L)

#### S16 `nav_bar` (L9348–L9517, 4 functions)
- `load_logo`: L9352–L9383 (32L)
- `draw_nav`: L9385–L9448 (64L)
- `boot_logo_prepare`: L9455–L9487 (33L)
- `draw_splash`: L9489–L9516 (28L)

#### S17 `the_splash_s_tree` (L9518–L10077, 14 functions)
- `splash_tree_parse`: L9563–L9612 (50L)
- `splash_tree_text`: L9614–L9622 (9L)
- `splash_tree_bake`: L9626–L9727 (102L)
- `splash_tree_read`: L9731–L9769 (39L)
- `splash_tree_changed`: L9771–L9792 (22L)
- `splash_tree_start`: L9796–L9813 (18L)
- `splash_tree_end`: L9816–L9836 (21L)
- `splash_draw`: L9839–L9843 (5L)
- `splash_tree_draw`: L9844–L9848 (5L)
- `boot_times`: L9852–L9880 (29L)
- `splash_first_frame`: L9886–L9929 (44L)
- `draw_sensorhub_fail`: L9931–L9998 (68L)
- `boot_anim_start`: L10000–L10009 (10L)
- `boot_check_sensorhub`: L10011–L10076 (66L)

#### S18 `on_screen_keyboard_layout_and_drawin` (L10078–L10419, 10 functions)
- `osk_key_h`: L10083–L10085 (3L)
- `osk_row`: L10087–L10104 (18L)
- `osk_grid_row`: L10107–L10130 (24L)
- `osk_dot_x`: L10132–L10135 (4L)
- `osk_dot_y`: L10137–L10139 (3L)
- `osk_top`: L10143–L10145 (3L)
- `osk_publish`: L10157–L10178 (22L)
- `osk_layout`: L10180–L10256 (77L)
- `draw_keypop`: L10260–L10290 (31L)
- `draw_osk`: L10292–L10418 (127L)

#### S19 `which_app_is_in_front_and_how_much_r` (L10420–L11229, 31 functions)
- `app_height`: L10423–L10427 (5L)
- `osk_lift`: L10433–L10445 (13L)
- `app_fit`: L10449–L10452 (4L)
- `app_orient`: L10458–L10460 (3L)
- `app_configure`: L10462–L10494 (33L)
- `app_draw_fit`: L10500–L10512 (13L)
- `osk_show`: L10514–L10553 (40L)
- `is_terminal`: L10555–L10565 (11L)
- `text_inputs_focus`: L10567–L10579 (13L)
- `app_name`: L10581–L10583 (3L)
- `background_id`: L10587–L10599 (13L)
- `background_app`: L10601–L10604 (4L)
- `start_rows`: L10614–L10651 (38L)
- `start_out_ms`: L10653–L10657 (5L)
- `start_turn`: L10659–L10679 (21L)
- `child_priority`: L10687–L10698 (12L)
- `perf_focus`: L10701–L10711 (11L)
- `waydroid_window`: L10718–L10720 (3L)
- `waydroid_visible`: L10722–L10730 (9L)
- `waydroid_power_request`: L10740–L10755 (16L)
- `show_toplevel`: L10757–L10921 (165L)
- `toplevel_pid`: L10923–L10927 (5L)
- `started_pid`: L10930–L10945 (16L)
- `close_inherited`: L10955–L10957 (3L)
- `launch_core`: L10959–L11082 (124L)
- `launch_flips`: L11086–L11091 (6L)
- `launch`: L11100–L11153 (54L)
- `launch_tile`: L11155–L11168 (14L)
- `launch_item`: L11170–L11182 (13L)
- `launch_timed_out`: L11185–L11217 (33L)
- `show_next_app`: L11220–L11228 (9L)

#### S20 `the_app_switcher` (L11230–L11392, 7 functions)
- `snap`: L11233–L11236 (4L)
- `switcher_close`: L11238–L11253 (16L)
- `switcher_open`: L11257–L11319 (63L)
- `switcher_pick`: L11322–L11338 (17L)
- `switcher_forget`: L11341–L11367 (27L)
- `card_place`: L11372–L11379 (8L)
- `card_at`: L11381–L11391 (11L)

#### S21 `cover_flow_landscape_start_s_open_ap` (L11393–L11658, 13 functions)
- `cf_card_side_max`: L11448–L11450 (3L)
- `cf_card_side`: L11451–L11453 (3L)
- `cf_gap`: L11457–L11460 (4L)
- `cf_card_crop`: L11465–L11476 (12L)
- `surface_crop_quad`: L11481–L11501 (21L)
- `cf_left`: L11505–L11507 (3L)
- `cf_mid_y`: L11508–L11510 (3L)
- `cf_place`: L11514–L11521 (8L)
- `cf_card_at`: L11524–L11541 (18L)
- `app_item_index`: L11547–L11577 (31L)
- `app_display_name`: L11579–L11586 (8L)
- `cf_band_bake`: L11593–L11621 (29L)
- `cf_icon_bake`: L11626–L11657 (32L)

#### S22 `waydroid_in_the_background` (L11659–L12094, 15 functions)
- `wd_unit_runs`: L11712–L11722 (11L)
- `wd_badges_redraw`: L11724–L11747 (24L)
- `wd_eval`: L11752–L11811 (60L)
- `wd_grace_over`: L11813–L11816 (4L)
- `wd_changed`: L11819–L11825 (7L)
- `wd_init`: L11828–L11852 (25L)
- `wd_start`: L11856–L11891 (36L)
- `wd_settle_fired`: L11894–L11915 (22L)
- `wd_after_boot`: L11917–L11927 (11L)
- `wd_toast`: L11930–L11936 (7L)
- `wd_launch_blocked`: L11939–L11968 (30L)
- `cf_rebuild`: L11974–L12027 (54L)
- `cf_sweep`: L12033–L12048 (16L)
- `cf_forget`: L12051–L12071 (21L)
- `cf_open`: L12076–L12093 (18L)

#### S23 `the_icon_rail_the_cover_flow_s_narro` (L12095–L12492, 14 functions)
- `rail_max`: L12112–L12115 (4L)
- `rail_icon_xy`: L12118–L12121 (4L)
- `rail_icon_at`: L12123–L12132 (10L)
- `cf_mode_update`: L12136–L12153 (18L)
- `cf_split_toggle`: L12159–L12172 (14L)
- `cf_prepare`: L12180–L12198 (19L)
- `rail_open`: L12201–L12215 (15L)
- `cf_divider_bake`: L12220–L12246 (27L)
- `launch_cmd`: L12248–L12256 (9L)
- `run_detached`: L12259–L12280 (22L)
- `modem_tell`: L12282–L12292 (11L)
- `note_remove`: L12295–L12300 (6L)
- `note_invoke`: L12303–L12307 (5L)
- `shade_activate`: L12309–L12491 (183L)

#### S24 `virtual_keyboard` (L12493–L12562, 2 functions)
- `vkbd_send`: L12499–L12538 (40L)
- `osk_commit_text`: L12543–L12561 (19L)

#### S25 `searching_the_app_list` (L12563–L12616, 3 functions)
- `search_begin`: L12565–L12573 (9L)
- `search_end`: L12575–L12585 (11L)
- `search_key`: L12588–L12615 (28L)

#### S26 `hyperscan_one_search_over_everything` (L12617–L13166, 15 functions)
- `hyper_score`: L12663–L12683 (21L)
- `hyper_files_read`: L12685–L12704 (20L)
- `hyper_add`: L12706–L12731 (26L)
- `hyper_order`: L12733–L12742 (10L)
- `hyper_search`: L12744–L12810 (67L)
- `hyper_row`: L12812–L12835 (24L)
- `draw_hyper`: L12838–L12938 (101L)
- `hyper_open`: L12940–L12969 (30L)
- `hyper_close`: L12971–L12981 (11L)
- `hyper_launch`: L12983–L13018 (36L)
- `hyper_key`: L13021–L13052 (32L)
- `hyper_tap`: L13055–L13070 (16L)
- `keyboard_sound`: L13072–L13077 (6L)
- `osk_activate`: L13079–L13147 (69L)
- `key_repeat_fired`: L13153–L13165 (13L)

#### S27 `xdg_shell` (L13167–L13484, 13 functions)
- `xdg_toplevel_map`: L13169–L13237 (69L)
- `waydroid_rewake`: L13246–L13268 (23L)
- `xdg_toplevel_unmap`: L13270–L13315 (46L)
- `apply_decoration`: L13317–L13325 (9L)
- `xdg_toplevel_commit`: L13327–L13387 (61L)
- `xdg_toplevel_destroy`: L13389–L13411 (23L)
- `server_new_xdg_toplevel`: L13413–L13429 (17L)
- `xdg_popup_commit`: L13431–L13436 (6L)
- `xdg_popup_destroy`: L13438–L13443 (6L)
- `server_new_xdg_popup`: L13445–L13454 (10L)
- `decoration_request_mode`: L13457–L13463 (7L)
- `decoration_destroy`: L13465–L13471 (7L)
- `server_new_decoration`: L13473–L13483 (11L)

#### S28 `text_input_v3_a_focused_field_asks_f` (L13485–L13562, 5 functions)
- `text_input_commit`: L13487–L13503 (17L)
- `text_input_enable`: L13510–L13524 (15L)
- `text_input_disable`: L13526–L13532 (7L)
- `text_input_destroy`: L13534–L13542 (9L)
- `server_new_text_input`: L13544–L13561 (18L)

#### S29 `touch` (L13563–L13729, 12 functions)
- `touch_find`: L13565–L13582 (18L)
- `app_origin`: L13586–L13590 (5L)
- `surface_at`: L13592–L13606 (15L)
- `start_content`: L13610–L13618 (9L)
- `tile_at`: L13620–L13630 (11L)
- `tile_press`: L13634–L13650 (17L)
- `shade_tile_press`: L13654–L13664 (11L)
- `shade_tile_release`: L13666–L13670 (5L)
- `tile_release_after`: L13672–L13678 (7L)
- `tile_release`: L13680–L13682 (3L)
- `next_key_weight`: L13684–L13707 (24L)
- `key_at`: L13710–L13728 (19L)

#### S30 `the_app_list_under_a_finger` (L13730–L13926, 14 functions)
- `item_at`: L13733–L13749 (17L)
- `header_at`: L13752–L13769 (18L)
- `item_press`: L13772–L13782 (11L)
- `item_release_after`: L13784–L13789 (6L)
- `item_release`: L13791–L13793 (3L)
- `tile_of`: L13795–L13802 (8L)
- `menu_h`: L13806–L13808 (3L)
- `menu_top`: L13810–L13818 (9L)
- `sdk_app_id`: L13822–L13834 (13L)
- `package_for_item`: L13838–L13863 (26L)
- `item_uninstall_target`: L13865–L13884 (20L)
- `menu_draw`: L13886–L13906 (21L)
- `menu_show`: L13908–L13918 (11L)
- `menu_hide`: L13920–L13925 (6L)

#### S31 `rearranging_start` (L13927–L14379, 16 functions)
- `draw_badges`: L13931–L13975 (45L)
- `tiles_rest`: L13979–L13994 (16L)
- `tiles_replace`: L13998–L14009 (12L)
- `edit_begin`: L14011–L14020 (10L)
- `edit_end`: L14022–L14034 (13L)
- `badge_at`: L14038–L14054 (17L)
- `tile_drag`: L14059–L14109 (51L)
- `tile_resize`: L14112–L14121 (10L)
- `tile_unpin`: L14123–L14144 (22L)
- `pin_item`: L14149–L14177 (29L)
- `home_reset`: L14181–L14196 (16L)
- `start_press_show`: L14199–L14206 (8L)
- `press_fired`: L14208–L14218 (11L)
- `nav_activate`: L14221–L14296 (76L)
- `nav_hold`: L14299–L14314 (16L)
- `long_press_fired`: L14316–L14378 (63L)

#### S32 `volume_hud_toast_notifications` (L14380–L14714, 16 functions)
- `pipe_tell`: L14380–L14388 (9L)
- `perf_tell`: L14391–L14393 (3L)
- `outputs_refresh`: L14406–L14408 (3L)
- `outputs_read`: L14412–L14430 (19L)
- `output_next`: L14434–L14458 (25L)
- `banner_h`: L14460–L14462 (3L)
- `draw_volume`: L14465–L14544 (80L)
- `draw_toast`: L14548–L14565 (18L)
- `toast_hide`: L14567–L14571 (5L)
- `note_quiet`: L14576–L14600 (25L)
- `shade_pulling`: L14603–L14613 (11L)
- `notes_later_fired`: L14615–L14626 (12L)
- `shade_notes_changed`: L14632–L14646 (15L)
- `note_add_from`: L14648–L14673 (26L)
- `note_by_id`: L14677–L14709 (33L)
- `note_add`: L14711–L14713 (3L)

#### S33 `modal_dialog_and_auth_prompt` (L14715–L15117, 12 functions)
- `draw_dialog`: L14719–L14842 (124L)
- `dialog_close`: L14844–L14849 (6L)
- `dialog_handle_action`: L14851–L14874 (24L)
- `dialog_show`: L14876–L14894 (19L)
- `uninstall_item`: L14900–L14941 (42L)
- `volume_hide`: L14943–L14947 (5L)
- `waydroid_ringer`: L14951–L14953 (3L)
- `volume_pip`: L14955–L14959 (5L)
- `volume_step`: L14961–L14985 (25L)
- `volume_repeat`: L14988–L15003 (16L)
- `tone_rgb`: L15007–L15016 (10L)
- `screen_set`: L15020–L15116 (97L)

#### S34 `proximity_in_a_call` (L15118–L15268, 8 functions)
- `prox_blank_set`: L15124–L15159 (36L)
- `prox_touch_blocked`: L15161–L15170 (10L)
- `call_active`: L15172–L15182 (11L)
- `call_update`: L15187–L15199 (13L)
- `call_app_set`: L15202–L15220 (19L)
- `activity`: L15224–L15234 (11L)
- `waydroid_keeps_screen_on`: L15241–L15250 (10L)
- `idle_fired`: L15252–L15267 (16L)

#### S35 `ztretrofit_the_shell_s_styles` (L15269–L15769, 26 functions)
- `retro_on`: L15281–L15283 (3L)
- `wall_ms`: L15285–L15289 (5L)
- `word_in`: L15291–L15293 (3L)
- `retro_find`: L15296–L15306 (11L)
- `retro_apps`: L15311–L15328 (18L)
- `retro_launch`: L15330–L15345 (16L)
- `retro_media`: L15347–L15349 (3L)
- `retro_radio`: L15352–L15366 (15L)
- `retro_saved`: L15368–L15390 (23L)
- `retro_haptic`: L15392–L15405 (14L)
- `style_restart_idle`: L15414–L15419 (6L)
- `style_switch`: L15421–L15427 (7L)
- `retro_style`: L15429–L15431 (3L)
- `retro_timer_fired`: L15433–L15436 (4L)
- `retro_free`: L15438–L15447 (10L)
- `retro_setup`: L15451–L15492 (42L)
- `retro_sample`: L15496–L15531 (36L)
- `retro_signal`: L15535–L15537 (3L)
- `retro_feed`: L15539–L15582 (44L)
- `retro_draw`: L15586–L15648 (63L)
- `retro_strip`: L15652–L15663 (12L)
- `retro_paint_status`: L15665–L15678 (14L)
- `retro_paint_nav`: L15680–L15697 (18L)
- `retro_home_shown`: L15700–L15703 (4L)
- `card_close`: L15709–L15733 (25L)
- `lock_open`: L15741–L15768 (28L)

#### S36 `the_passcode_over_the_lock_zrn_passc` (L15770–L16186, 23 functions)
- `pc_send`: L15790–L15801 (12L)
- `pc_drop`: L15803–L15809 (7L)
- `pc_needed`: L15811–L15814 (4L)
- `pc_status_refresh`: L15816–L15828 (13L)
- `pc_status_late`: L15830–L15836 (7L)
- `pc_take_wait`: L15838–L15843 (6L)
- `pc_wait_left`: L15845–L15849 (5L)
- `pc_note_wait`: L15851–L15858 (8L)
- `pc_cb_status`: L15860–L15897 (38L)
- `pc_pad_open`: L15899–L15914 (16L)
- `pc_pad_close`: L15916–L15924 (9L)
- `pc_verdict`: L15927–L15958 (32L)
- `pc_cb_verify`: L15960–L15969 (10L)
- `pc_verify_late`: L15971–L15976 (6L)
- `pc_tick`: L15978–L15989 (12L)
- `pc_submit`: L15991–L16008 (18L)
- `pc_geo`: L16012–L16024 (13L)
- `pc_hit`: L16027–L16036 (10L)
- `draw_pc`: L16038–L16118 (81L)
- `pc_render`: L16121–L16131 (11L)
- `pc_emergency`: L16133–L16137 (5L)
- `pc_touch_down`: L16140–L16150 (11L)
- `pc_touch_up`: L16153–L16185 (33L)

#### S37 `touch_and_pointer_input` (L16187–L17650, 14 functions)
- `touch_begin`: L16187–L16735 (549L) **>200**
- `drag_axis`: L16742–L16752 (11L)
- `touch_update`: L16755–L17141 (387L) **>200**
- `touch_end`: L17143–L17559 (417L) **>200**
- `touch_down`: L17561–L17567 (7L)
- `touch_motion`: L17569–L17575 (7L)
- `touch_up`: L17577–L17581 (5L)
- `touch_cancel`: L17583–L17587 (5L)
- `touch_destroy`: L17589–L17597 (9L)
- `pointer_moved`: L17599–L17605 (7L)
- `pointer_motion`: L17607–L17614 (8L)
- `pointer_motion_absolute`: L17616–L17623 (8L)
- `pointer_button`: L17625–L17640 (16L)
- `pointer_destroy`: L17642–L17649 (8L)

#### S38 `control_pipe_drive_the_shell_without` (L17651–L18304, 3 functions)
- `ctl_command`: L17661–L18254 (594L) **>200**
- `ctl_readable`: L18256–L18286 (31L)
- `ctl_init`: L18288–L18303 (16L)

#### S39 `keyboard_the_phone_s_hardware_keys_o` (L18305–L18590, 10 functions)
- `keyboard_handle_modifiers`: L18307–L18312 (6L)
- `hwkey_nav`: L18316–L18327 (12L)
- `hwkey_held_fired`: L18329–L18336 (8L)
- `hardware_nav_keys`: L18341–L18380 (40L)
- `ringing_key`: L18384–L18406 (23L)
- `keyboard_handle_key`: L18408–L18516 (109L)
- `keyboard_handle_destroy`: L18518–L18525 (8L)
- `set_default_keymap`: L18527–L18534 (8L)
- `server_new_input`: L18536–L18583 (48L)
- `seat_request_set_selection`: L18585–L18589 (5L)

#### S40 `output` (L18591–L19091, 20 functions)
- `draw_app_surface`: L18604–L18646 (43L)
- `frame_done_surface`: L18648–L18653 (6L)
- `turn_alpha`: L18658–L18660 (3L)
- `turn_at`: L18668–L18718 (51L)
- `turn_pitch`: L18720–L18722 (3L)
- `tile_turn`: L18724–L18736 (13L)
- `turn_chance`: L18740–L18746 (7L)
- `item_turn`: L18750–L18755 (6L)
- `smooth01`: L18761–L18764 (4L)
- `board_frame`: L18769–L18842 (74L)
- `turn_place`: L18845–L18908 (64L)
- `boot_logo_times`: L18913–L18923 (11L)
- `boot_logo_tick`: L18928–L18945 (18L)
- `boot_logo_draw`: L18947–L18984 (38L)
- `render_retry`: L18986–L18990 (5L)
- `render_retry_later`: L18992–L18997 (6L)
- `plane_find_surface`: L19005–L19018 (14L)
- `plane_pick`: L19025–L19076 (52L)
- `ftrace_mark`: L19079–L19084 (6L)
- `ftrace_clock`: L19086–L19090 (5L)

#### S41 `the_status_and_nav_bars_over_start_a` (L19092–L20070, 21 functions)
- `veil_bake`: L19098–L19127 (30L)
- `frost_mix`: L19142–L19147 (6L)
- `frost_scan_begin`: L19149–L19178 (30L)
- `frost_note`: L19185–L19229 (45L)
- `frost_note_layer`: L19232–L19239 (8L)
- `frost_strip_free`: L19241–L19249 (9L)
- `frost_strip_alloc`: L19254–L19357 (104L)
- `frost_atlas_draw`: L19368–L19512 (145L)
- `frost_prepare`: L19514–L19704 (191L)
- `bar_layer`: L19715–L19770 (56L)
- `call_front`: L19775–L19782 (8L)
- `call_end_begin`: L19790–L19826 (37L)
- `call_backdrop_on`: L19829–L19834 (6L)
- `call_backdrop_sig`: L19837–L19851 (15L)
- `call_backdrop_draw`: L19857–L19952 (96L)
- `bar_solid`: L19955–L19966 (12L)
- `bar_back`: L19968–L19974 (7L)
- `bar_hold_copy`: L19985–L20013 (29L)
- `bar_hold_begin`: L20017–L20029 (13L)
- `bar_fade_begin`: L20033–L20041 (9L)
- `bar_back_mix`: L20049–L20069 (21L)

#### S42 `the_turn_from_one_orientation_to_ano` (L20071–L21148, 41 functions)
- `rot_ang`: L20089–L20091 (3L)
- `rot_e`: L20094–L20096 (3L)
- `rot_angle`: L20100–L20106 (7L)
- `rot_centre`: L20109–L20112 (4L)
- `rot_box`: L20115–L20118 (4L)
- `rot_frame_turn`: L20123–L20134 (12L)
- `rot_tex_ready`: L20138–L20177 (40L)
- `wall_job_run`: L20193–L20201 (9L)
- `rot_prep_later`: L20204–L20207 (4L)
- `rot_prep_done`: L20209–L20249 (41L)
- `rot_prep_fired`: L20251–L20291 (41L)
- `rot_prep_arm`: L20293–L20300 (8L)
- `rot_snapshot`: L20304–L20323 (20L)
- `rot_snapshot_draw`: L20328–L20356 (29L)
- `rot_front_turns`: L20361–L20369 (9L)
- `rot_target_urgent`: L20376–L20395 (20L)
- `rot_target`: L20397–L20400 (4L)
- `rot_defer_reason`: L20406–L20446 (41L)
- `rot_recheck_arm`: L20458–L20465 (8L)
- `rot_waiting`: L20468–L20480 (13L)
- `rot_recheck_fired`: L20482–L20495 (14L)
- `rot_relayout`: L20499–L20589 (91L)
- `rot_cancel_touches`: L20593–L20610 (18L)
- `rot_turn_start`: L20615–L20632 (18L)
- `rot_freeze_end`: L20636–L20646 (11L)
- `rot_timer_fired`: L20648–L20651 (4L)
- `rot_apply`: L20656–L20689 (34L)
- `rot_step`: L20693–L20766 (74L)
- `scissor_save`: L20776–L20779 (4L)
- `scissor_restore`: L20781–L20788 (8L)
- `scissor_view_box`: L20792–L20820 (29L)
- `scissor_view_cols`: L20823–L20825 (3L)
- `shade_sheet_draw`: L20832–L20891 (60L)
- `cf_stage_draw`: L20901–L20927 (27L)
- `cf_ramp`: L20934–L20941 (8L)
- `cf_local_quad`: L20943–L20951 (9L)
- `cf_edge`: L20954–L20959 (6L)
- `cf_band_quad`: L20962–L20973 (12L)
- `cf_draw`: L20975–L21082 (108L)
- `rail_draw`: L21087–L21138 (52L)
- `cf_divider_draw`: L21141–L21147 (7L)

#### S43 `the_launch_flip_windows_8_1_s_in_lan` (L21149–L21469, 9 functions)
- `lf_ready`: L21182–L21185 (4L)
- `lf_window_crop`: L21190–L21207 (18L)
- `lf_e`: L21209–L21211 (3L)
- `lf_adopt`: L21215–L21226 (12L)
- `lf_begin`: L21228–L21267 (40L)
- `lf_end`: L21271–L21281 (11L)
- `lf_timer_fired`: L21283–L21286 (4L)
- `lf_step`: L21292–L21327 (36L)
- `lf_draw`: L21331–L21465 (135L)

#### S44 `bar_draw_and_render_frame` (L21470–L22775, 5 functions)
- `bar_cell_quad`: L21470–L21491 (22L)
- `status_bar_draw`: L21493–L21518 (26L)
- `plug_draw`: L21521–L21537 (17L)
- `nav_bar_draw`: L21541–L21581 (41L)
- `render_frame`: L21583–L22774 (1192L) **>200**

#### S45 `output_and_surface_events` (L22776–L23034, 9 functions)
- `output_frame`: L22776–L22808 (33L)
- `output_present`: L22810–L22815 (6L)
- `output_request_state`: L22817–L22826 (10L)
- `output_destroy`: L22828–L22838 (11L)
- `mode_height`: L22841–L22843 (3L)
- `server_new_output`: L22845–L22999 (155L)
- `surface_commit`: L23001–L23008 (8L)
- `surface_destroy`: L23010–L23015 (6L)
- `server_new_surface`: L23019–L23034 (16L)

#### S46 `reload_uevent_render_main` (L23035–L23689, 5 functions)
- `reload`: L23038–L23230 (193L)
- `uevent_readable`: L23234–L23253 (20L)
- `uevent_init`: L23255–L23267 (13L)
- `render_to_files`: L23270–L23343 (74L)
- `main`: L23345–L23689 (345L) **>200**

## 4. File-Scope Globals & Statics (Read / Write Matrix)

| Symbol | Decl Line | Decl Sec | Snippet | Readers | Writers |
|---|---:|---|---|---|---|
| `nav_h` | 156 | S00 | `static int nav_h = NAV_BAR_H;` | S00, S07, S46 | S07, S46 |
| `torch_path_buf` | 233 | S00 | `static char torch_path_buf[160];` | S00 | S00 |
| `torch_level_val` | 234 | S00 | `static int torch_level_val = -1;` | S00 | S00 |
| `g_tile_out_ms` | 327 | S00 | `static float g_tile_out_ms = 180.0f;` | S00, S38 | S38 |
| `g_app_in_ms` | 353 | S00 | `static float g_turn_gap_ms = 170.0f, g_app_in_ms = 520.0f;` | S00, S38 | S38 |
| `g_turn_gap_ms` | 353 | S00 | `static float g_turn_gap_ms = 170.0f, g_app_in_ms = 520.0f;` | S00, S38 | S38 |
| `g_style` | 545 | S00 | `static const int *g_style;` | S00, S07 | S07 |
| `g_palette` | 546 | S00 | `static const int *g_palette;		/* and its palette */` | S00, S05, S07 | S00, S07 |
| `frost_frame` | 646 | S01 | `static uint32_t frost_frame;	/* counts the frames that drew Start or the list (frost_scan_begin) */` | S41, S44 | S41 |
| `g_nested` | 1323 | S01 | `static bool g_nested;` | S06, S07, S17, S22, S23, S33, S34, S46 | S33, S46 |
| `ROTATE_APPS` | 1441 | S02 | `} ROTATE_APPS[] = {` | S02 | - |
| `anim_quads` | 2559 | S03 | `static unsigned frame_quads, frame_uploads, anim_quads, anim_uploads;` | S44 | S44 |
| `anim_uploads` | 2559 | S03 | `static unsigned frame_quads, frame_uploads, anim_quads, anim_uploads;` | S44 | S44 |
| `frame_quads` | 2559 | S03 | `static unsigned frame_quads, frame_uploads, anim_quads, anim_uploads;` | S04, S41, S44 | S04, S41, S44 |
| `frame_uploads` | 2559 | S03 | `static unsigned frame_quads, frame_uploads, anim_quads, anim_uploads;` | S05, S44 | S05, S44 |
| `anim_px` | 2560 | S03 | `static double frame_px, frame_upload_bytes, anim_px, anim_upload_bytes;` | S44 | S44 |
| `anim_upload_bytes` | 2560 | S03 | `static double frame_px, frame_upload_bytes, anim_px, anim_upload_bytes;` | S44 | S44 |
| `frame_px` | 2560 | S03 | `static double frame_px, frame_upload_bytes, anim_px, anim_upload_bytes;` | S04, S41, S44 | S04, S41, S44 |
| `frame_upload_bytes` | 2560 | S03 | `static double frame_px, frame_upload_bytes, anim_px, anim_upload_bytes;` | S05, S44 | S05, S44 |
| `layer_gen` | 2563 | S03 | `static unsigned layer_gen;` | S05, S41 | S05 |
| `frost_recs` | 2667 | S03 | `static struct quad_rec frost_recs[FROST_RECS];` | S03, S41 | S03 |
| `n_frost_recs` | 2668 | S03 | `static int n_frost_recs;` | S03, S41, S44 | S03, S44 |
| `frost_rec_full` | 2669 | S03 | `static bool frost_recording, frost_rec_full;` | S03, S41, S44 | S03, S44 |
| `frost_recording` | 2669 | S03 | `static bool frost_recording, frost_rec_full;` | S04, S41, S44 | S41, S44 |
| `frost_rec_reach` | 2670 | S03 | `static float frost_rec_reach[2];	/* rows (GL, pixels from the top) each strip reaches to */` | S03, S44 | S44 |
| `frost_rec_height` | 2671 | S03 | `static int frost_rec_height;		/* the output's height, pixels */` | S03, S44 | S44 |
| `frost_rec_clear` | 2672 | S03 | `static GLfloat frost_rec_clear[4];	/* the frame's clear colour */` | S41, S44 | - |
| `qb` | 2822 | S04 | `} qb;` | S04 | S04 |
| `g_dump_dir` | 3036 | S05 | `static const char *g_dump_dir, *g_dump_name;` | S05, S15, S46 | S15, S46 |
| `g_dump_name` | 3036 | S05 | `static const char *g_dump_dir, *g_dump_name;` | S05, S09, S11, S26, S46 | S05, S09, S11, S26, S46 |
| `g_dotting` | 3424 | S05 | `static bool g_dotting;		/* drawing a glyph's shape for dm_dotify */` | S05 | S05 |
| `HAPS` | 3898 | S06 | `static const struct { int ms; double level; } HAPS[HAP_KINDS] = {` | S06 | - |
| `ACCENTS` | 4006 | S07 | `static const struct { const char *name; uint32_t color; } ACCENTS[] = {` | S07 | - |
| `QUICK` | 4045 | S07 | `static const struct { const char *id, *icon, *label; } QUICK[Q_COUNT] = {` | S07, S15 | - |
| `QUICK_DEFAULT` | 4052 | S07 | `static const int QUICK_DEFAULT[8] = {` | S07 | - |
| `bl` | 4149 | S07 | `} bl = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, BL_NONE, -1, -1, -1, 100, 100, -1, -1,` | S07, S33, S34, S38, S46 | S07 |
| `ramp` | 4179 | S07 | `} ramp = { .written = -1 };` | S03, S04, S07, S33, S34 | S03, S04, S07, S33, S34 |
| `g_wd_badge` | 5520 | S10 | `static int g_wd_badge;` | S10, S13, S21, S22 | S22 |
| `g_sys_toast` | 5524 | S10 | `static char g_sys_toast[200];` | S22, S32, S37 | S32 |
| `test_charging` | 7590 | S15 | `static bool test_charging;` | S15, S38 | S38 |
| `g_tree` | 9558 | S17 | `static struct splash_tree g_tree;	/* as last read (kept for a theme change) */` | S17 | S17 |
| `g_tree_ok` | 9559 | S17 | `static bool g_tree_ok;` | S17 | S17 |
| `OSK_EMOJIS` | 10151 | S18 | `static const char *const OSK_EMOJIS[] = {"😀", "😂", "😍", "😊", "😭", "😎", "🤔", "😅", "👍", "👎", "🙏", "👏",` | S18 | - |
| `OSK_EMOJI_CODES` | 10152 | S18 | `static const unsigned OSK_EMOJI_CODES[] = {0x1f600, 0x1f602, 0x1f60d, 0x1f60a, 0x1f62d, 0x1f60e, 0x1` | S46 | - |
| `waydroid_woke_ms` | 10735 | S19 | `static uint32_t waydroid_woke_ms;` | S19, S27 | S19 |
| `waydroid_rewaking` | 10736 | S19 | `static bool waydroid_rewaking;	/* waiting for the app in front to come back (waydroid_rewake) */` | S19, S27 | S19, S27 |
| `WD_NAMES` | 11701 | S22 | `static const char *const WD_NAMES[] = { "not set up", "ready", "starting", "not running", "failed" }` | S22 | - |
| `g_wd_state` | 11702 | S22 | `static int g_wd_state = -1;` | S22 | S22 |
| `g_wd_pending` | 11703 | S22 | `static bool g_wd_pending;		/* the start after the boot is still to come */` | S22 | S22 |
| `g_wd_was_ready` | 11704 | S22 | `static bool g_wd_was_ready;		/* ready once in this session */` | S22 | S22 |
| `g_wd_start_ms` | 11705 | S22 | `static uint32_t g_wd_start_ms;		/* this shell started it then (0: never) */` | S22 | S22 |
| `g_wd_unready_ms` | 11706 | S22 | `static uint32_t g_wd_unready_ms;	/* the session seen running without the marker since */` | S22 | S22 |
| `g_wd_fd` | 11707 | S22 | `static int g_wd_fd = -1;` | S22 | S22 |
| `g_wd_settle_tries` | 11708 | S22 | `static int g_wd_settle_tries;		/* the countdown started again (touch, animation) */` | S22 | S22 |
| `g_wd_check_timer` | 11709 | S22 | `static struct wl_event_source *g_wd_source, *g_wd_timer, *g_wd_grace_timer, *g_wd_check_timer;` | S22 | S22 |
| `g_wd_grace_timer` | 11709 | S22 | `static struct wl_event_source *g_wd_source, *g_wd_timer, *g_wd_grace_timer, *g_wd_check_timer;` | S22 | S22 |
| `g_wd_source` | 11709 | S22 | `static struct wl_event_source *g_wd_source, *g_wd_timer, *g_wd_grace_timer, *g_wd_check_timer;` | S22 | S22 |
| `g_wd_timer` | 11709 | S22 | `static struct wl_event_source *g_wd_source, *g_wd_timer, *g_wd_grace_timer, *g_wd_check_timer;` | S22 | S22 |
| `vkbd_impl` | 12495 | S24 | `static const struct wlr_keyboard_impl vkbd_impl = { .name = "ztmetro-osk" };` | S46 | S46 |
| `HYPER_SETTINGS` | 12640 | S26 | `static const struct { const char *page, *title, *words; } HYPER_SETTINGS[] = {` | S26 | - |
| `RETRO_PHONE` | 15308 | S35 | `static const char *const RETRO_PHONE[] = { "ztphone", "phone", "dialer", NULL };` | S35 | - |
| `g_logo_in` | 18844 | S40 | `static bool g_logo_in;	/* the boot logo's halves coming in: the old arrival pose */` | S40 | S40 |
| `wall_job` | 20191 | S42 | `} wall_job = { .fd = -1 };` | S42 | S42 |
| `rot_wait_since` | 20453 | S42 | `static uint32_t rot_wait_since;` | S42 | S42 |
| `rot_wait_said` | 20454 | S42 | `static const char *rot_wait_said;` | S42 | S42 |

## 5. Structs, Enums & Typedefs

| Kind | Name | Lines | Used in Sections |
|---|---|---|---|
| enum | `tile_size` | 366–366 | S00, S07 |
| struct | `zt_layer` | 369–375 | S00, S01, S05, S09, S12, S15, S20, S21, S31, S40, S41, S42 ... |
| struct | `tile` | 377–424 | S00, S01, S07, S10, S11, S12, S14, S15, S19, S29, S31, S33 ... |
| enum | `app_uninstall_kind` | 426–426 | S00, S01, S30, S33 |
| struct | `app_item` | 429–440 | S00, S01, S13, S14, S15, S19, S21, S26, S30, S31, S33, S35 ... |
| struct | `glyph` | 442–445 | S00, S01, S05, S08, S15 |
| struct | `started` | 449–452 | S00, S01, S19 |
| struct | `zt_toplevel` | 456–480 | S00, S01, S02, S05, S12, S19, S20, S21, S22, S23, S27, S29 ... |
| struct | `zt_popup` | 482–485 | S00, S27 |
| struct | `zt_decoration` | 487–491 | S00, S27 |
| struct | `zt_surface` | 494–498 | S00, S45 |
| struct | `zt_anim` | 500–510 | S00, S01, S03, S15, S37 |
| struct | `zt_text_input` | 512–517 | S00, S19, S24, S28 |
| struct | `zt_keyboard` | 519–524 | S00, S39 |
| struct | `zt_touch_device` | 526–530 | S00, S37, S39 |
| struct | `zt_pointer_device` | 535–539 | S00, S37, S39 |
| enum | `shell_style` | 541–541 | S00 |
| enum | `shell_theme` | 542–542 | S00 |
| enum | `touch_role` | 556–573 | S00 |
| struct | `touch_point` | 575–603 | S00, S01, S14, S29, S31, S36, S37, S42, S44, S45 |
| enum | `key_action` | 607–610 | S01 |
| struct | `osk_key` | 612–620 | S01, S18, S25, S26, S29 |
| enum | `nav_button` | 623–623 | S01 |
| struct | `zt_output` | 625–630 | S01, S17, S45 |
| struct | `frost_strip` | 636–645 | S01, S41 |
| struct | `zt_server` | 648–1289 | S00, S01, S02, S03, S04, S05, S06, S07, S08, S09, S10, S11 ... |
| struct | `quad_rec` | 2656–2663 | S03, S04, S41 |
| struct | `zt_buffer` | 3008–3012 | S05, S09, S10, S11, S13, S14, S15, S16, S17, S18, S20, S21 ... |
| struct | `icon_args` | 3423–3423 | S05 |
| enum | `hap_kind` | 3891–3891 | S06 |
| enum | `hap_group` | 3892–3892 | S06 |
| enum | `quick` | 4041–4044 | S01, S07, S15, S23, S46 |
| enum | `bl_mode` | 4131–4131 | S07 |
| enum | `ui_sound` | 8652–8653 | S15, S26, S32, S33, S35, S36, S44 |
| struct | `splash_tree` | 9547–9557 | S17 |
| enum | `hyper_kind` | 12626–12626 | S26 |
| struct | `hyper_hit` | 12627–12631 | S01, S26 |
| struct | `output_entry` | 14411–14411 | S32 |
| struct | `pc_geo` | 16011–16011 | S36 |
| struct | `app_draw` | 18593–18602 | S40, S43, S44 |
| struct | `boot_logo_times` | 18911–18911 | S40 |
| struct | `plane_find` | 18999–19003 | S40 |
| struct | `frost_scan` | 19134–19140 | S41, S44 |
| struct | `scissor_state` | 20771–20774 | S42, S44 |

## 6. Dead Code & Duplicate Blocks

### `#if 0` Blocks

- None

### Compiler-Warned Unused Statics / Variables (`baseline-warnings.txt`)

- `ztmetro.c:7773:16: warning: unused variable 'nub_h' [-Wunused-variable]`
- `ztmetro.c:1811:14: warning: 'wp_exp' defined but not used [-Wunused-function]`
- `background-apps.h:99:13: warning: 'bg_set' defined but not used [-Wunused-function]`
- `background-apps.h:92:13: warning: 'bg_waydroid' defined but not used [-Wunused-function]`
- `background-apps.h:91:12: warning: 'bg_count' defined but not used [-Wunused-function]`

### Notable Duplicate Code Blocks (>= 8 normalized lines)

- 3x at L16810, L16857, L17003: `float dt = (float)(int32_t)(time - p->t_last);`
- 3x at L16811, L16858, L17004: `if (dt > 0) {`
- 2x at L5006, L5084: `t->row = r;`
- 2x at L5007, L5085: `t->col = c;`
- 2x at L6058, L7600: `if (entry->d_name[0] == ) {`
- 2x at L6059, L7601: `continue;`
- 2x at L6060, L7602: `}`
- 2x at L6061, L7603: `snprintf(path, sizeof(path), , entry->d_name);`
- 2x at L6062, L7604: `FILE *f = fopen(path, );`
- 2x at L7847, L7881: `cairo_rectangle(pc, pcx - prong_gap / 2.0 - prong_w - halo, py_prongs_top - halo`
- 2x at L8451, L14502: `if (k == 1 && server->media_playing) {`
- 2x at L8452, L14503: `cairo_rectangle(cr, cx - 7, cy - 9, 5, 18);`
- 2x at L8461, L14513: `for (int j = 0; j < 2; j++) {`
- 2x at L8462, L14514: `double x0 = cx - d * 9 + d * j * 8;`
- 2x at L8463, L14515: `cairo_move_to(cr, x0, cy - 7);`
- 2x at L12641, L12649: `{ , , },`
- 2x at L14592, L14684: `snprintf(server->notes[i].text, sizeof(server->notes[i].text), , text);`
- 2x at L16809, L17002: ``
- 2x at L16859, L17005: `float keep = dt > 50 ? 0.0f : 0.45f;`
- 2x at L16860, L17006: `p->vx = p->vx * keep + (float)(x - p->lx) / dt * (1 - keep);`
- 2x at L19576, L19692: `glBindFramebuffer(GL_FRAMEBUFFER, fbo);`
- 2x at L19743, L19931: `glUniform1f(glGetUniformLocation(p, ), FROST_GRAIN);`
- 2x at L19752, L19940: `glBindBuffer(GL_ARRAY_BUFFER, 0);`
- 2x at L19753, L19941: `glEnableVertexAttribArray(0);`
- 2x at L19754, L19942: `glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);`

## 7. Hardcoded Device-Specific Values & Paths

| Line | Category | Match | Context |
|---:|---|---|---|
| 164 | device_name_or_soc | `Lumia` | `#define SHADE_MS	220	/* Lumia-snappy settling after the finger lets go */` |
| 184 | device_name_or_soc | `Lumia` | `/* The app list, as measured on the Lumia (0:175 of the capture, 506 px of` |
| 266 | sysfs_path | `"/sys/class/leds"` | `DIR *d = opendir("/sys/class/leds");` |
| 283 | sysfs_path | `"/sys/class/leds/%s/brightness"` | `snprintf(torch_path_buf, sizeof(torch_path_buf), "/sys/class/leds/%s/brightness", name);` |
| 285 | sysfs_path | `"/sys/class/leds/%s/max_brightness"` | `snprintf(mp, sizeof(mp), "/sys/class/leds/%s/max_brightness", name);` |
| 307 | device_name_or_soc | `Lumia` | `* away from the viewer. As on a Lumia (screen capture, 60 fps): whatever` |
| 313 | device_name_or_soc | `Lumia` | `/* Leaving (the Lumia's Office launch at 0:06.3, the same tiles tracked): a` |
| 316 | device_name_or_soc | `Lumia` | `* left, some 24 px of the Lumia's 508 on the left of the screen and 50 on the` |
| 347 | device_name_or_soc | `Lumia` | `/* Launching and closing, timed from a Lumia 820's screen capture at 60 fps:` |
| 997 | device_name_or_soc | `Lumia` | `/* Lumia Metro top modal dialog */` |
| 3024 | device_name_or_soc | `Mali` | `* came out as horizontal streaks on the Mali-G72 under Panfrost. The quad` |
| 3024 | device_name_or_soc | `Panfrost` | `* came out as horizontal streaks on the Mali-G72 under Panfrost. The quad` |
| 3918 | dev_path | `"/dev/input"` | `DIR *dir = opendir("/dev/input");` |
| 3925 | dev_path | `"/dev/input/%s"` | `snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);` |
| 4336 | dev_path | `"/dev/null"` | `int null = open("/dev/null", O_RDWR);` |
| 4437 | sysfs_path | `"/sys/class/backlight/*/brightness"` | `if (!has_device && glob("/sys/class/backlight/*/brightness", 0, NULL, &g) == 0 && g.gl_pathc > 0) {` |
| 4576 | device_name_or_soc | `Lumia` | `/* the Lumia Cyan photos, until a choice is saved (an empty one is "none") */` |
| 4578 | device_name_or_soc | `Lumia` | `"%s", "/usr/local/share/backgrounds/ztos/Lumia Cyan/Background_01.jpg");` |
| 4580 | device_name_or_soc | `Lumia` | `"%s", "/usr/local/share/backgrounds/ztos/Lumia Cyan lock screens/Wallpaper_01.jpg");` |
| 4698 | device_name_or_soc | `Lumia` | `* them: 100 is as measured on the Lumia, 50 half as fast */` |
| 6054 | sysfs_path | `"/sys/class/power_supply"` | `DIR *d = opendir("/sys/class/power_supply");` |
| 6061 | sysfs_path | `"/sys/class/power_supply/%s/type"` | `snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", entry->d_name);` |
| 6070 | sysfs_path | `"/sys/class/power_supply/%s"` | `snprintf(dir, sizeof(dir), "/sys/class/power_supply/%s", entry->d_name);` |
| 7314 | sysfs_path | `"/sys/class/power_supply/%s/capacity"` | `snprintf(path, sizeof(path), "/sys/class/power_supply/%s/capacity", names[i]);` |
| 7330 | sysfs_path | `"/sys/class/net"` | `DIR *dir = opendir("/sys/class/net");` |
| 7338 | sysfs_path | `"/sys/class/net/%s/wireless"` | `snprintf(path, sizeof(path), "/sys/class/net/%s/wireless", entry->d_name);` |
| 7342 | sysfs_path | `"/sys/class/net/%s/carrier"` | `snprintf(path, sizeof(path), "/sys/class/net/%s/carrier", entry->d_name);` |
| 7349 | sysfs_path | `"/sys/class/net/%s/operstate"` | `snprintf(path, sizeof(path), "/sys/class/net/%s/operstate", entry->d_name);` |
| 7596 | sysfs_path | `"/sys/class/power_supply"` | `DIR *dir = opendir("/sys/class/power_supply");` |
| 7603 | sysfs_path | `"/sys/class/power_supply/%s/type"` | `snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", entry->d_name);` |
| 7614 | sysfs_path | `"/sys/class/power_supply/%s/online"` | `snprintf(path, sizeof(path), "/sys/class/power_supply/%s/online", entry->d_name);` |
| 8729 | sysfs_path | `"/sys/class/net"` | `DIR *dir = opendir("/sys/class/net");` |
| 8742 | sysfs_path | `"/sys/class/net/%s/statistics/%s_bytes"` | `snprintf(path, sizeof(path), "/sys/class/net/%s/statistics/%s_bytes", name, k ? "tx" : "rx");` |
| 8919 | sysfs_path | `"/sys/class/bluetooth/hci0"` | `(q == Q_BLUETOOTH && access("/sys/class/bluetooth/hci0", F_OK) != 0);` |
| 9120 | sysfs_path | `"/sys/class/bluetooth/hci0"` | `(q == Q_BLUETOOTH && access("/sys/class/bluetooth/hci0", F_OK) != 0);` |
| 10019 | sysfs_path | `"/sys/class/sec"` | `if (!sensor_ready && !test_fail && access("/sys/class/sec", F_OK) != 0) {` |
| 10024 | sysfs_path | `"/sys/class/sec/sensorhub/ready"` | `int fd = open("/sys/class/sec/sensorhub/ready", O_RDONLY);` |
| 11061 | dev_path | `"/dev/null"` | `int input = open("/dev/null", O_RDONLY);` |
| 11715 | sysfs_path | `"/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/app.slice/%s"` | `snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/app.slice/%s",` |
| 11720 | sysfs_path | `"/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/%s"` | `snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/%s", uid, uid,` |
| 11838 | sysfs_path | `"/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service"` | `snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service", uid, uid);` |
| 11840 | sysfs_path | `"/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/app.slice"` | `snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/app.slice", ui` |
| 12271 | dev_path | `"/dev/null"` | `int null = open("/dev/null", O_RDWR);` |
| 12351 | sysfs_path | `"/sys/class/bluetooth/hci0"` | `if (access("/sys/class/bluetooth/hci0", F_OK) != 0) {` |
| 14715 | device_name_or_soc | `Lumia` | `/* Lumia Metro top modal dialog: slides down from the top with title, message,` |
| 18343 | sysfs_path | `"/sys/class/input"` | `DIR *dir = opendir("/sys/class/input");` |
| 18350 | sysfs_path | `"/sys/class/input/%s/device"` | `snprintf(path, sizeof(path), "/sys/class/input/%s/device", e->d_name);` |
| 18354 | sysfs_path | `"/sys/class/input/%s/device/capabilities/key"` | `snprintf(path, sizeof(path), "/sys/class/input/%s/device/capabilities/key", e->d_name);` |
| 18656 | device_name_or_soc | `Lumia` | `* Lumia tiles and pages stay solid while they turn and only go in the last` |
| 18853 | device_name_or_soc | `Lumia` | `* below is the Lumia's, solved from the edges of its Office,` |
| 18866 | device_name_or_soc | `Lumia` | `* edge heights of four of the Lumia's tiles over 12 frames` |
| 19774 | device_name_or_soc | `Lumia` | `* flips its own panels in and out, as the Lumia's PhoneShellUI does) */` |
| 20180 | panel_dim_literal | `1440` | `* landscape photo (image_cover of a picture some 4736 x 1440 pixels, hundreds` |
| 20218 | panel_dim_literal | `1440` | `/* not while anything moves: its upload (4736 x 1440) was a 30 ms` |
| 22872 | panel_dim_literal | `1440` | `/* automatic: 360 points across the panel, as the S9 (1440 px, 4.0)` |
| 23429 | device_name_or_soc | `Panfrost` | `/* Panfrost compresses textures that sit unchanged (AFBC) and on the` |
| 23430 | device_name_or_soc | `Mali` | `* Mali-G72 writes some blocks wrong: a tile came out as streaks. Our own` |
| 23436 | device_name_or_soc | `Panfrost` | `* own apps) into a texture, and into Panfrost's tiled layout that copy is` |
