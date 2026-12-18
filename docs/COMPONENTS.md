# ztmetro UI Component Map, Design Tokens & State Flow

Inventory of `ztmetro-src/` shell UI (compositor + shell chrome). Companion apps (`settings/`, `phone/`, `contacts/`, `messages/`, `zroovmusic/`, `browser/`, `camera/`, `store/`, `whatsapp/ui/`, `files/`, `power/`, `sound/`, `devices/`, `osial/`, `devtest/`) include `core/zrnmetrocore.h` directly; **the shell itself does not `#include "core/zrnmetrocore.h"`** — it only shares `core/zrnboard.h` (Swivel letter-board constants) and `retro/dotmatrix.h` (DotMatrix renderer).

## Summary Counts

| Metric | Count | Notes |
|---|---:|---|
| Top-level screens / surfaces mapped | 15 | 13 core surfaces + Landscape Cover-Flow/Rail & DotMatrix/In-call variants |
| Total component nodes in tree | 58 | Screens + sub-components |
| `core/zrnmetrocore` shared widgets used by shell | 0 | Shell uses `core/zrnboard.h` constants only (1 module: `zt_applist.c`) |
| `retro/dotmatrix.h` components used by shell | 4 | Home dot field, lockscreen, status/nav strips, splash mark (`zt_retrofit.c`, `zt_status.c`) |
| Hand-drawn shell components | 54 | Cairo + GLES2 textured quads |
| Repeated UI patterns identified | 9 | 8 should be shared in `core/zrnmetrocore` or a shared shell helper |
| Hardcoded token bypasses (total sites) | 183 | 77 font-size literals + 46 literal `animate*` ms + 14 `timer_update` non-zero ms (31 total sites, 14 distinct wait intervals) + 46 decimal RGBA calls (note: spacing/coord literals also widespread, key sites listed) |

---

## Phase A: UI Component Tree (React Native Style)

Legend:
- `[hand-drawn]` — rendered directly in `ztmetro` via Cairo + GLES2 quads (`zt_buffer_create` / `zt_buffer_show` / `quad`)
- `[core/zrnboard.h]` — uses shared Swivel/Readerboard constants/easing from `core/zrnboard.h`
- `[retro/dotmatrix.h]` — rendered via `retro/dm-*` dot-lattice library
- `[core/zrnmetrocore]` — widget from `core/zrnmetrocore.{h,c}` (**0** used in shell; companion apps only)

### 1. Start Screen
```text
<StartScreen>  (zt_render_frame.c:render_frame L470-628; zt_tiles.c:draw_start L1089-1098)  [hand-drawn]
  props: tiles[0..n_tiles-1], start_scroll, start_t, page_t, wall_h, edit, orient
  ├── <StartWallpaper>  (zt_wallpaper.c:wall_under L151-196)  [hand-drawn]
  │     props: start_wall_tex, start_scroll, start_scroll_max
  ├── <TileGrid>  (zt_config.c:place_tiles L992-1095; zt_render_frame.c:render_frame L483-598)  [hand-drawn]
  │     props: tiles[], width, start_land(orient), tile_press_state, edit_mode
  │     └── <LiveTile i>  (zt_tiles.c:draw_tile L243-281; zt_turn.c:turn_place L248-311)  [hand-drawn]
  │           props: size(S/M/W), color|WALL_TINT, icon, label, live_count, live_badge, live_progress
  │           ├── <TileFront>  (zt_tiles.c:draw_tile L243-281)  [hand-drawn]
  │           │     ├── <AppGlyph>  (zt_tiles.c:draw_glyph L103-136)  [hand-drawn]
  │           │     ├── <TileBadge>  (zt_tiles.c:tile_badge L213-241; wd_badge_glyph L181-208)  [hand-drawn]
  │           │     └── <TileProgressBar>  (zt_wallpaper.c:tile_progress L202-211)  [hand-drawn]
  │           ├── <TileBack>  (zt_tiles.c:draw_tile_back L371-445)  [hand-drawn]
  │           │     props: live_image, live_value, live_lines[0..2], live_title, sweep_layer[0..2]
  │           └── <EditBadges>  (zt_rearrange.c:draw_badges L8-52)  [hand-drawn]
  │                 props: edit_tile, badge_unpin, badge_grow, badge_shrink
  └── <RoundArrowButton>  (zt_applist.c:draw_rounds L274-298)  [hand-drawn]
        props: round_arrow, shell_fg_color
```

### 2. App List & Swivel Letter Board
```text
<AppListScreen>  (zt_render_frame.c:render_frame L656-795)  [hand-drawn]
  props: items[0..n_items-1], list_scroll, search[], board_state, menu_open
  ├── <RoundSearchButton>  (zt_applist.c:draw_rounds L274-298)  [hand-drawn]
  │     props: round_search, shell_fg_color
  ├── <AppSearchBox>  (zt_applist.c:draw_search L303-336)  [hand-drawn]
  │     props: search[], accent, shell_light, area_w
  ├── <AppListRows>  (zt_applist.c:draw_item L44-73)  [hand-drawn]
  │     props: items[], list_scroll, list_pressed, tilt_x/y
  │     └── <AppListRow i>  (zt_applist.c:draw_item L44-73)  [hand-drawn]
  │           props: header(bool), name, key, command, g_wd_badge, accent
  ├── <PinnedLetterHeader>  (zt_render_frame.c:render_frame L712-742)  [hand-drawn]
  │     props: sticky header item, shell_bg_color
  ├── <LetterJumpBoard>  (zt_applist.c:board_open L101-172; zt_turn.c:board_frame L172-245)  [hand-drawn + core/zrnboard.h]
  │     props: board_live[28], board_state, accent, shell_light, orient (4x7 portrait / 7x4 landscape)
  └── <RowContextMenu>  (zt_applist.c:menu_draw L971-991)  [hand-drawn]
        props: menu_unpin, menu_rows, menu_confirm, menu_t, accent, shell_light
```

### 3. Lockscreen (Metro + DotMatrix)
```text
<LockScreen>  (zt_status.c:draw_lock L1308-1356)  [hand-drawn / retro/dotmatrix.h]
  props: locked, lock_y, lock_lift, lock_wall, accent, lock_status_ink, media
  ├── <LockWallpaper>  (zt_status.c:draw_lock L1318-1342; zt_wallpaper.c:lock_wall_ink L56-92)  [hand-drawn]
  ├── <LockStatusRow>  (zt_status.c:draw_lock_status L1292-1297)  [hand-drawn]
  │     props: lock_status_ink (overridden white/black from wallpaper luminance)
  ├── <LockClockBlock>  (zt_status.c:draw_lock_clock L1182-1199)  [hand-drawn]
  │     props: wall clock HH:MM / weekday / month-day, lock_lift
  ├── <LockNotificationBadges>  (zt_status.c:draw_lock_notes L1204-1241)  [hand-drawn]
  │     props: notes[0..n_notes-1], top 5 app icons/initials + counts
  ├── <LockMediaCard>  (zt_status.c:draw_lock_media L1245-1259 -> draw_media_card L1129-1180)  [hand-drawn]
  │     props: media, media_title, media_artist, media_playing, glass=true
  └── <DotMatrixLock>  (zt_status.c:retro_paint_lock L1094-1117)  [retro/dotmatrix.h]
        props: dm_st, dm_palette, dm_amoled, note_apps()
```

### 4. Action Center / Shade (Portrait & Landscape Side Sheet)
```text
<ActionCenter>  (zt_status.c:draw_shade L1945-2047; zt_turn.c:shade_sheet_draw L1252-1311)  [hand-drawn]
  props: shade_open, shade_h, orient, quick[8], notes[], media, note_scroll
  ├── <ShadeStatusHeader>  (zt_status.c:status_row(..., details=true) L363-662; shade_row_paint L1881-1890)  [hand-drawn]
  ├── <QuickActionsGrid>  (zt_status.c:draw_shade_tiles L1844-1860; shade_tile_draw L1607-1673)  [hand-drawn]
  │     props: quick[0..7], shade_wifi/airplane/torch/bt/brightness, cell_data_on, haptics_enabled, rotation_lock
  ├── <ShadeLinkRow>  (zt_status.c:draw_shade L1988-1995)  [hand-drawn]
  │     props: "CLEAR ALL" (close icon), "ALL SETTINGS" (gear icon)
  ├── <ShadeMediaCard>  (zt_status.c:draw_shade L1996-1998 -> draw_media_card L1129-1180)  [hand-drawn]
  │     props: media, media_title, media_artist, media_playing, glass=false
  ├── <NotificationList>  (zt_status.c:notes_build L1788-1818; note_draw L1678-1736)  [hand-drawn]
  │     props: notes[], note_slot[], note_swipe_idx, note_swipe_x, note_scroll
  └── <ShadeGrabHandle>  (zt_status.c:draw_shade L2025-2046)  [hand-drawn]
        props: orient==0 bottom bar (shade_layer) / orient!=0 side bar (shade_vhandle)
```

### 5. Task Switcher (Portrait Cards + Landscape Cover-Flow & Icon Rail)
```text
<SwitcherPortrait>  (zt_switcher.c:switcher_open L31-93, card_place L146-153; zt_render_frame.c L809-838)  [hand-drawn]
  props: switcher, n_cards, cards[0..7], switch_x, switch_t, drop_card, drop
  └── <SwitcherCard i>  (zt_switcher.c:switcher_open L63-85; zt_render_frame.c)  [hand-drawn]
        props: card_title[i], toplevel surface, CARD_SCALE=0.6

<LandscapeSplitSwitcher>  (zt_turn.c:cf_stage_draw L1321-1347, cf_draw L1395-1502, rail_draw L1507-1558, cf_divider_draw L1561-1567)  [hand-drawn]
  props: start_land(orient), split_t, cf_n, cf_x, cf_rail, rail_t, cf_w_user
  ├── <CoverFlowStage>  (zt_turn.c:cf_stage_draw L1321-1347)  [hand-drawn]
  ├── <CoverFlowCard i>  (zt_turn.c:cf_draw L1395-1502; zt_switcher.c:cf_band_bake L359-387)  [hand-drawn]
  │     props: surface crop, floor reflection, edge highlight, sheen, app title band
  ├── <IconRail>  (zt_turn.c:rail_draw L1507-1558; zt_switcher.c:cf_icon_bake L392-423)  [hand-drawn]
  │     props: cf_icon[i] (64pt mipmapped accent square + glyph + Waydroid badge)
  └── <SplitDivider>  (zt_switcher.c:cf_divider_bake L983-1009; zt_turn.c:cf_divider_draw L1561-1567)  [hand-drawn]
```

### 6. On-Screen Keyboard (OSK)
```text
<OnScreenKeyboard>  (zt_osk.c:osk_layout L106-182, draw_osk L218-344)  [hand-drawn]
  props: osk_visible, osk_h, osk_shift/ctrl/alt, osk_sym, osk_emoji, osk_terminal, osk_trackpad, osk_pressed
  ├── <KeyGrid>  (zt_osk.c:draw_osk L244-322)  [hand-drawn]
  │     props: keys[0..n_keys-1], accent, shell_light (includes optional Esc/Tab/Ctrl/Arrows terminal row)
  ├── <KeyPopup>  (zt_osk.c:draw_keypop L186-216)  [hand-drawn]
  │     props: osk_pressed, osk_shift, accent
  ├── <TrackpadOverlay>  (zt_osk.c:draw_osk L325-333)  [hand-drawn]
  │     props: osk_trackpad ("move cursor")
  └── <TrackpadDotNub>  (zt_osk.c:draw_osk L335-341)  [hand-drawn]
        props: osk_dot_x, osk_dot_y, accent
```

### 7. Passcode Lock Pad
```text
<PasscodePad>  (zt_passcode.c:pc_geo L245-257, draw_pc L271-351, pc_render L354-364)  [hand-drawn]
  props: pc_pad, pc_slide, pc_shake, pc_typed, pc_length, pc_checking, pc_note, pc_note_err, pc_pressed
  ├── <PasscodeHeaderBox>  (zt_passcode.c:draw_pc L330-349)  [hand-drawn]
  │     props: typed PIN dots | pc_note | "enter your password"
  ├── <PasscodeKeypad3x4>  (zt_passcode.c:draw_pc L289-318)  [hand-drawn]
  │     props: digits 1..9, 0, vector backspace pentagon+X
  └── <EmergencyCallButton>  (zt_passcode.c:draw_pc L320-327)  [hand-drawn]
        props: pc_pressed==PC_EMERGENCY ("emergency call")
```

### 8. Toast Banner
```text
<ToastBanner>  (zt_notifications.c:draw_toast L172-189)  [hand-drawn]
  props: toast_y, g_sys_toast | notes[0].{title,text}, accent, area_w
```

### 9. Volume HUD & Media/Output Switcher
```text
<VolumeHUD>  (zt_notifications.c:draw_volume L89-168, banner_h L84-86)  [hand-drawn]
  props: volume, ring_volume, volume_is_media, media, media_title/artist/playing, outputs[], accent, shell_light
  ├── <VolumeLevelBar>  (zt_notifications.c:draw_volume L101-113)  [hand-drawn]
  ├── <VolumeMediaControls>  (zt_notifications.c:draw_volume L114-148)  [hand-drawn — inline duplicate of draw_media_card]
  └── <AudioOutputRow>  (zt_notifications.c:draw_volume L150-166)  [hand-drawn]
```

### 10. Modal Dialog & Polkit Auth Prompt
```text
<ModalDialog>  (zt_notifications.c:draw_dialog L343-466)  [hand-drawn]
  props: dialog_open, dialog_y, dialog_title, dialog_text, dialog_btn1/2, dialog_stacked, auth_active, auth_password, auth_status
  ├── <DialogHeaderAndBody>  (zt_notifications.c:draw_dialog L395-401)  [hand-drawn]
  ├── <AuthPasswordField>  (zt_notifications.c:draw_dialog L442-464)  [hand-drawn]
  │     props: masked password '*', auth_status, auth_success/auth_busy
  └── <DialogActionButtons>  (zt_notifications.c:draw_dialog L403-440)  [hand-drawn]
```

### 11. Hyperscan Universal Search
```text
<HyperscanOverlay>  (zt_hyperscan.c:draw_hyper L273-373)  [hand-drawn]
  props: hyper, hyper_q, hyper_hits[], n_hyper, hyper_scroll, accent, shell_light
  ├── <HyperscanHeader>  (zt_hyperscan.c:draw_hyper L284-289)  [hand-drawn]
  ├── <HyperscanInputBox>  (zt_hyperscan.c:draw_hyper L292-312)  [hand-drawn]
  └── <HyperscanResultGroup>  (zt_hyperscan.c:draw_hyper L331-367 -> hyper_row L247-270)  [hand-drawn]
        props: best match + HK_KINDS ("apps", "settings", "files", "web")
```

### 12. Splash, Boot Logo, Loading / Compiling & Sensorhub Failure
```text
<BootSplashAndLoading>  [hand-drawn / retro/dotmatrix.h]
  ├── <StaticSplash>  (zt_status.c:draw_splash L2194-2221)  [hand-drawn / retro/dotmatrix.h]
  │     props: splash_layer ("ztOS" 56pt light or dm_chrome_logo("ALPHA"))
  ├── <BootProcessTree>  (zt_splash.c:splash_tree_bake L112-213, splash_tree_draw L330-334)  [hand-drawn]
  │     props: g_tree (/run/ztos-splash), tree_y, shell_light
  ├── <UnlockBootLogo>  (zt_status.c:boot_logo_prepare L2160-2192; zt_turn.c:boot_logo_draw L350-387)  [hand-drawn]
  │     props: boot_logo_tiles[0..1], boot_logo_stage, shell_fg_color
  ├── <AppLoadingOverlay>  (zt_cairo.c:prepare_loading L165-179, draw_loading L204-255)  [hand-drawn]
  │     props: loading_since, android_compiling=false, 5 sliding accent dots
  ├── <AndroidCompilingOverlay>  (zt_cairo.c:prepare_compiling L181-202, draw_loading L236-243)  [hand-drawn]
  │     props: android_compiling=true, "Compiling with ztOSAndroidRuntimeV1", progress bar, "Stop" button
  └── <SensorhubFailureScreen>  (zt_splash.c:draw_sensorhub_fail L417-484)  [hand-drawn]
        props: sensorhub_fail_layer, warning triangle, "Reboot" & "Continue Anyway" buttons
```

### 13. Navigation Bar
```text
<NavBar>  (zt_status.c:draw_nav L2091-2154; zt_render_frame.c:nav_bar_draw L75-115)  [hand-drawn / retro/dotmatrix.h]
  props: nav_h, nav_pressed, nav_center_icon, osk_visible, nav_icon_y[0..2], angle (landscape cell rotation)
  ├── <BarFrostBackground>  (zt_frost.c:bar_layer L620-675, bar_back L873-879)  [hand-drawn]
  ├── <NavBackButton> / <NavStartLogo> / <NavSearchOrDismissOSK>  (zt_status.c:draw_nav L2108-2152)  [hand-drawn]
  └── <DotMatrixNav>  (zt_retrofit.c:retro_paint_nav L415-432)  [retro/dotmatrix.h]
```

### 14. Status Bar
```text
<StatusBar>  (zt_status.c:draw_status L801-888, status_row L363-662; zt_render_frame.c:status_bar_draw L27-52)  [hand-drawn / retro/dotmatrix.h]
  props: st_wifi/tech/arrow/plug, charging, battery_full, cell_*, bt_*, orient, peek, call_front
  ├── <BarFrostBackground>  (zt_frost.c:frost_prepare L419-609, bar_layer L620-675)  [hand-drawn]
  ├── <CellularAndAirplaneCell>  (zt_status.c:status_row L397-425)  [hand-drawn]
  ├── <WifiAndDataArrowCell>  (zt_status.c:status_row L426-444)  [hand-drawn]
  ├── <BluetoothCell>  (zt_status.c:status_row L447-456)  [hand-drawn]
  ├── <BatteryAndPlugOverlay>  (zt_status.c:status_row L478-638; zt_render_frame.c:plug_draw L55-71)  [hand-drawn]
  ├── <StatusClockAndTwoLineClock>  (zt_status.c:status_row L640-643; status_clock2_bake L733-754)  [hand-drawn]
  ├── <StatusPeekRow>  (zt_status.c:draw_status L860-876 -> status_row(..., details=true) L645-661)  [hand-drawn]
  └── <DotMatrixStatus>  (zt_retrofit.c:retro_paint_status L400-413)  [retro/dotmatrix.h]
```

### 15. Landscape & Alternate-Style Transitions / Backdrops
```text
<LandscapeAndStyleVariants>  [hand-drawn / retro/dotmatrix.h]
  ├── <OrientationTurnSnapshot>  (zt_turn.c:rot_snapshot_draw L752-780; zt_viewframe.c:frame_set L216-236)  [hand-drawn]
  ├── <LandscapeLaunchFlip>  (zt_turn.c:lf_draw L1749-1883)  [hand-drawn]
  ├── <InCallFrostedBackdrop>  (zt_frost.c:call_backdrop_draw L762-857)  [hand-drawn]
  └── <DotMatrixHomeField>  (zt_retrofit.c:retro_draw L321-383)  [retro/dotmatrix.h]
```

---

## Phase A.3: Repeated UI Patterns (Copy-Pasted vs Shared)

| Pattern | Occurrences (`file:line`) | Existing `core/zrnmetrocore` Equivalent | Recommend Shared in `zrnmetrocore` / Core Helper? |
|---|---|---|---|
| **Media transport card (title + artist + Prev/Play-Pause/Next)** | `zt_status.c:1129-1180` (`draw_media_card`, shared by lock + shade) **duplicated in** `zt_notifications.c:114-148` (`draw_volume`) | None | **Yes** — move `draw_media_card` (or `zmc_media_card`) into a shared component; `draw_volume` duplicates the exact Prev/Play-Pause/Next Cairo paths. |
| **App accent icon square + glyph/initial badge** | `zt_applist.c:58-68`, `zt_hyperscan.c:249-253`, `zt_status.c:1688-1702`, `zt_switcher.c:369-383` (`cf_band_bake`), `zt_switcher.c:395-407` (`cf_icon_bake`) | `zmc_icon` (`zrnmetrocore.h:290`) | **Yes** — extract `zmc_app_badge` / shared shell helper for accent square + glyph + optional Waydroid badge. |
| **Icon + title + subtitle list row** | `zt_applist.c:44-73` (`draw_item`), `zt_hyperscan.c:247-270` (`hyper_row`), `zt_status.c:1678-1736` (`note_draw`) | `zmc_entry` / `zmc_icon_entry` (`zrnmetrocore.h:285,291`) | **Yes** — unify spacing/font scale with `zmc_icon_entry` / `ZMC_ROW_H`. |
| **Search box + placeholder + caret** | `zt_applist.c:303-336` (`draw_search`), `zt_hyperscan.c:292-312` (`draw_hyper`) | `zmc_textbox` (`zrnmetrocore.h:309`) | **Yes** — extract `zmc_searchbox` (or reuse `zmc_textbox`) for white box + light-theme 2px border + placeholder + caret. |
| **2px white-bordered Metro button** | `zt_notifications.c:403-440` (`draw_dialog`), `zt_passcode.c:320-327` (`emergency call`), `zt_splash.c:463-482` (`Reboot` / `Continue Anyway`), `zt_cairo.c:194-196` (`Stop`) | `zmc_button` (`zrnmetrocore.h:326`) | **Yes** — `zmc_button` already implements the Metro outline button contract. |
| **Tile card (solid/tinted fill + centered glyph + bottom-left label)** | `zt_tiles.c:243-263` (`draw_tile`), `zt_status.c:1632-1673` (`shade_tile_draw`), `zt_applist.c:126-144` (`board_open`) | None (Swivel board constants in `zrnboard.h`) | **Partial** — `shade_tile_draw` and `draw_tile` share color/press/tilt logic; keep Swivel in `zrnboard.h`, unify quick-tile/Start-tile press helpers. |
| **Circular outline button / badge** | `zt_applist.c:274-298` (`draw_rounds`), `zt_rearrange.c:8-52` (`draw_badges`) | `zmc_round_button` (`zrnmetrocore.h:322`) | **Yes** — `zmc_round_button` already exists for circular glyph buttons. |
| **Hairline / full-width divider** | `zt_notifications.c:157-159` (`draw_volume`), `zt_switcher.c:983-1009` (`cf_divider_bake`) | `zmc_divider` (`zrnmetrocore.h:289`) | **Low priority** — 1px `draw_volume` separator can use `zmc_divider`; `cf_divider_bake` is an interactive 3-dot GL grip. |
| **Duplicated design constants (`FONT_*`, `TILT_*`, `PRESS_*`)** | `ztmetro_internal.h:204,209-210,268-271` vs `core/zrnmetrocore.h:32-36,47-51` | `core/zrnmetrocore.h` | **Yes** — shell defines its own `FONT_*` and `TILT_*` instead of including shared tokens (note `TILT_IN_MS=70` in shell vs `ZMC_TILT_IN_MS=90` in core, `FONT_REGULAR` adds `Noto Sans` in shell). |

---

## Phase A.4: Design Tokens & Hardcoded Token Bypasses

### Shared Tokens (`core/zrnmetrocore.h:32-87`, NOT included by shell)
- **Typography**: `ZMC_TYPE_HERO` (`52.0`), `ZMC_TYPE_HEADER` (`46.0`), `ZMC_TYPE_HEADER_LS` (`30.0`), `ZMC_TYPE_SUBHEAD` (`22.0`), `ZMC_TYPE_TITLE` (`18.5`), `ZMC_TYPE_BODY` (`15.0`), `ZMC_TYPE_CAPTION` (`12.5`), `ZMC_TYPE_SECTION` (`11.5`)
- **Spacing & Layout**: `ZMC_MARGIN` (`16`), `ZMC_SPACE_XS` (`4.0`), `ZMC_SPACE_SM` (`8.0`), `ZMC_SPACE_MD` (`12.0`), `ZMC_SPACE_LG` (`16.0`), `ZMC_SPACE_XL` (`24.0`), `ZMC_ROW_H` (`60.0`), `ZMC_ROW_COMPACT_H` (`52.0`), `ZMC_ICON_SIZE` (`24.0`), `ZMC_HEADER_H` (`104`), `ZMC_HEADER_H_LANDSCAPE` (`64`)
- **Motion & Tilt**: `ZMC_ANIM_FAST_MS` (`100`), `ZMC_ANIM_NORMAL_MS` (`120`), `ZMC_ANIM_PAGE_OUT_MS` (`128`), `ZMC_ANIM_PAGE_IN_MS` (`180`), `ZMC_ANIM_STAGGER_MS` (`28`), `ZMC_TILT_DEG` (`14.0`), `ZMC_TILT_LIFT` (`40.0`), `ZMC_PRESS_SINK` (`0.045`), `ZMC_TILT_IN_MS` (`90`), `ZMC_TILT_OUT_MS` (`200`), `zmc_ease_out()`, `zmc_ease_in()`

### Shell Tokens (`ztmetro_internal.h:127-271, 1389-1391` & `core/zrnboard.h:25-60`)
- **Bars & Geometry**: `STATUS_H` (`28`), `NAV_BAR_H` (`40`), `PEEK_H` (`STATUS_H + 22`), `SHADE_HANDLE` (`16`), `TOP_PAD` (`14`), `BOARD_MARGIN` (`16`), `LIST_ICON` (`45`), `LIST_ROW_H` (`55`), `LIST_LEFT` (`80`), `LIST_TOP` (`17`), `ROUND` (`31`), `SEARCH_X` (`51`), `SEARCH_BOX_H` (`40`), `BADGE` (`32`), `MENU_H` (`62`), `VOLUME_H` (`58`), `MEDIA_H` (`74`), `OUTPUT_H` (`44`), `TOAST_H` (`58`), `CARD_SCALE` (`0.6f`), `CARD_GAP` (`18`), `DEFAULT_KEY_HEIGHT` (`56`), `KEY_GAP` (`3`), `TERM_ROW_H` (`38`)
- **Motion & Timing**: `SHADE_MS` (`220`), `PAGE_MS` (`300`), `EDIT_MS` (`180`), `SWITCH_MS` (`260`), `TILT_IN_MS` (`70`), `TILT_OUT_MS` (`200`), `APP_OUT_MS` (`250`), `OSK_MS` (`200`), `ROT_FREEZE_MS` (`400`), `ROT_INSTANT_MS` (`700`), `TOAST_MS` (`4500`), `LONG_PRESS_MS` (`450`), `PRESS_DELAY_MS` (`80`), `PEEK_HOLD_MS` (`320`), `PEEK_STAY_MS` (`3000`), `SCROLL_TAU_MS` (`380.0f`), `TILE_*_MS` (`80/50/70/51/33/6`), `ZB_SWIVEL_*` (`300/200/12 ms`), `ZB_RB_*` (`350/250/30 ms`)
- **Easing**: `animate()` (WP exponential / cubic), `animate_wplog()` (WP `Log(weight)`), `animate_spring()` (overshoot spring), `cubic_bezier()`, `smooth01()`, `zb_swivel_ease()`, `zb_rb_ease()`

### Hardcoded Bypasses Flagged (`file:line`, value -> token bypassed)

1. **Font sizes (`77` literal call sites out of `90` total `draw_text`/`wrap_text`/`text_width` sites; `0` use `ZMC_TYPE_*`)**:
   - `zt_status.c:1193` (`92` — lock clock HH:MM, larger than `ZMC_TYPE_HERO`), `zt_status.c:2217` (`56.0` — splash `ztOS` vs `ZMC_TYPE_HERO` `52.0`), `zt_status.c:1195,1197` (`30` — lock day/date vs `ZMC_TYPE_HEADER_LS` `30.0`), `zt_osk.c:203` (`34` — keypop), `zt_passcode.c:316` (`28` — keypad digits), `zt_applist.c:56` (`27` — letter header vs `ZB_FONT`), `zt_notifications.c:105` (`26` — volume level), `zt_applist.c:981,987`, `zt_hyperscan.c:289`, `zt_osk.c:276,319`, `zt_status.c:2125` (`24`), `zt_applist.c:48,70`, `zt_hyperscan.c:261`, `zt_status.c:1237,1238,1708`, `zt_tiles.c:272,273` (`22` vs `ZMC_TYPE_SUBHEAD`), `zt_status.c:2008` (`21`), `zt_cairo.c:172,189,190,196`, `zt_notifications.c:397,451`, `zt_osk.c:276,319` (`20` vs `ZMC_TYPE_TITLE` `18.5`), `zt_applist.c:316,319,322`, `zt_hyperscan.c:261`, `zt_passcode.c:347` (`19`), `zt_passcode.c:344` (`18`), `zt_hyperscan.c:303,309`, `zt_splash.c:456`, `zt_status.c:1701,2131` (`17`), `zt_osk.c:331`, `zt_passcode.c:320,327`, `zt_splash.c:470,481`, `zt_tiles.c:272` (`16`), `zt_hyperscan.c:306,319,333,349`, `zt_notifications.c:181,182,186,351,365,366,401,411,417,426,432,439`, `zt_status.c:1234`, `zt_switcher.c:83` (`15` vs `ZMC_TYPE_BODY`), `zt_notifications.c:119`, `zt_status.c:1150,1720` (`14.5`), `zt_notifications.c:162,165`, `zt_status.c:1718,1722,1731,1733,1760` (`13.5`), `zt_hyperscan.c:363`, `zt_notifications.c:187,463`, `zt_osk.c:276,319`, `zt_tiles.c:262,437` (`13`), `zt_hyperscan.c:267`, `zt_notifications.c:122`, `zt_status.c:1153` (`12.5` vs `ZMC_TYPE_CAPTION`), `zt_notifications.c:107` (`12` vs `ZMC_TYPE_SECTION`), `zt_status.c:1991,1992,1993` (`10` — shade links), `zt_status.c:1672` (`7.6` — quick tile label).

2. **Animation & timer durations (`46` literal `animate*` calls out of `89`; `31` nonzero literal `wl_event_source_timer_update` calls)**:
   - `zt_applist.c:1002,1008` (`200`, `140` — context menu vs `ZMC_ANIM_PAGE_IN_MS` / `ZMC_ANIM_NORMAL_MS`)
   - `zt_ctlpipe.c:308` (`140`)
   - `zt_hyperscan.c:400,411` (`250`, `180` — hyperscan open/close)
   - `zt_input.c:88-90` (`75`, `75`, `90` — shade tile press vs `TILT_IN_MS` `70` / `ZMC_TILT_IN_MS` `90`)
   - `zt_input.c:1181,1234,1236,1277,1322,1324,1347` (`260`, `160`, `220`, `260`, `320`, `220`, `180` — swipe settle/snap)
   - `zt_notifications.c:193,291,470,515,569,596` (`199`, `300`, `170`, `260`, `180`, `140` — toast/dialog/volume hide/show)
   - `zt_passcode.c:123,142,143,155,175` (`220`, `220`, `240`, `220`, `300` — pad slide & shake)
   - `zt_rearrange.c:241` (`320` — pin scroll)
   - `zt_retrofit.c:490,494` (`200`, `450` — DotMatrix unlock fade)
   - `zt_splash.c:488-490,493` (`480`, `750` — boot nav icon rise)
   - `zt_status.c:925,928,1272,1276,1385,1386` (`180`, `220`, `300`, `1` — peek/lock lift/lock snap)
   - `zt_switcher.c:9,132,699` (`1`, `180`, `300`)
   - `zt_tiles.c:509,907` (`500`, `520` — live tile crossfade/flip)
   - `zt_windows.c:463,474` (`1`)
   - Key hardcoded `wl_event_source_timer_update` waits: `zt_proximity.c:141,146` (`15000`), `zt_switcher.c:653` (`5100`), `zt_ctlpipe.c:309` / `zt_input.c:344` (`4000`), `ztmetro.c:892` (`3000`), `zt_windows.c:912` (`2000`), `zt_status.c:1939,1963` (`1200`), `zt_notifications.c:734` / `zt_passcode.c:89` / `zt_status.c:1505` / `zt_windows.c:784` (`1000`), `zt_render_frame.c:156` / `zt_status.c:886` (`600`), `zt_status.c:1909` (`500`), `zt_input.c:1828` / `zt_turn.c:650` (`400`), `zt_notifications.c:607` / `zt_render_frame.c:167` (`250`), `zt_status.c:789` (`150`), `zt_notifications.c:242,265` (`120`), `zt_input.c:241` / `zt_splash.c:549,560` / `zt_turn.c:399,887` / `ztmetro.c:326` (`100`), `zt_notifications.c:625` (`90`).

3. **Hardcoded Cairo colors (`46` decimal `cairo_set_source_rgb/rgba` calls bypassing theme/palette tokens)**:
   - Neutrals/surfaces: `zt_applist.c:132,321,328`, `zt_hyperscan.c:263,265,305`, `zt_notifications.c:388,390` (`#1f1f1f` / `0.90`), `zt_osk.c:238,253,254,256,257,326,327,329,330`, `zt_passcode.c:286,294,343`, `zt_splash.c:474,476`, `zt_status.c:452,835,1136,1614,1635,1637,1725,1727`, `zt_switcher.c:992,997,1002`
   - Semantic red / overlays: `zt_status.c:515` (`0.898, 0.078, 0.0` low-battery `#E51400`, duplicated in `zt_splash.c:139`), `zt_splash.c:431,466` (`0.95, 0.2, 0.2` warning red), `zt_cairo.c:725` (`0.55` scrim), `zt_tiles.c:402` (`0.58` dim), `zt_wallpaper.c:205` (`0.28` progress track), `zt_status.c:201,221,1643`, `zt_passcode.c:300,315`

4. **Hardcoded spacing & geometry bypassing `ZMC_MARGIN`/`ZMC_SPACE_*`**:
   - Margins `14` (`zt_status.c:389,391,660,1689,1720,1722,1731,1733,1991,1993,2008`), `12` (`zt_hyperscan.c:248,254,286,289,293,319,333,349`, `zt_status.c:1256`, `zt_passcode.c:321`), `24` (`zt_notifications.c:347`), `28` (`zt_splash.c:449`) vs `ZMC_MARGIN` (`16`) / `ZMC_SPACE_MD` (`12`) / `ZMC_SPACE_LG` (`16`) / `ZMC_SPACE_XL` (`24`).

---

## Phase B: State and Data Flow

| Screen | State Read (globals, config, sysfs, pipes) | Events Handled | Redraw Trigger |
|---|---|---|---|
| **Start** | `tiles[]`, `n_tiles`, `start_scroll`, `start_t`, `page_t`, `edit`, `edit_tile`, `wall_h`, `start_wall_tex`, `g_wd_badge`, `$XDG_RUNTIME_DIR/ztos-live/*`, `/sys/class/power_supply/*` (`power_sample`), `~/.config/ztmetro/{config,tiles}` | Touch tap/press/drag (`ROLE_START`, `ROLE_TILE`, `ROLE_EDIT`), `long_press_fired`, `press_fired`, `live_watch_readable` (inotify), `home_flip_fired`, `SIGHUP` `reload()`, `ctl` (`tiles`, `signal`, `edit`) | `draw_start`, `draw_tile`, `draw_tile_back`, `draw_badges`, `damage()`, `anims_step()` |
| **App List & Swivel Board** | `items[]`, `n_items`, `list_scroll`, `search[]`, `board_state`, `board_live[]`, `menu_open`, `menu_item`, `g_wd_badge`, `~/.cache/ztmetro/apps` | Touch swipe/tap/long-press (`ROLE_LIST`, `ROLE_BOARD`, `ROLE_MENU`), `keyboard_handle_key` (search filter), `ctl` (`apps`, `search`) | `draw_item`, `draw_rounds`, `draw_search`, `board_open`, `menu_draw`, `damage()` |
| **Lockscreen** | `locked`, `lock_y`, `lock_lift`, `lock_wall`, `lock_status_ink`, `accent`, `notes[]`, `media*`, `pc_pad`, `dm_st` | Touch unlock swipe (`ROLE_LOCK`), `power` key (`lock`), `clock_tick`, `note_add_from`/`note_quiet`, `ctl` (`lock`, `unlock`, `media`) | `draw_lock`, `draw_lock_clock`, `draw_lock_notes`, `draw_lock_media`, `draw_lock_status`, `damage()` |
| **Action Center (Shade)** | `shade_open`, `shade_h`, `quick[8]`, `shade_wifi/bt/torch/airplane/brightness`, `cell_data_on`, `haptics_enabled`, `rotation_lock`, `notes[]`, `note_scroll`, `note_swipe_*`, `media*`, `/sys/class/bluetooth/hci0`, `TORCH_PATH` | Top-edge pull (`ROLE_SHADE`), quick-tile tap/press, note tap/expand/swipe-dismiss, "CLEAR ALL" / "ALL SETTINGS" tap, media buttons, `shade_later_fired`, `notes_later_fired` | `draw_shade`, `draw_shade_tiles`, `notes_build`, `shade_row_paint`, `damage()` |
| **Switcher & Cover-Flow / Rail** | `switcher`, `cards[]`, `n_cards`, `switch_x`, `switch_t`, `drop_card`, `cf_cards[]`, `cf_n`, `cf_x`, `cf_rail`, `rail_t`, `split_t`, `cf_w_user`, `/run/ztos-waydroid-boot-ready`, `/var/lib/waydroid/waydroid.cfg`, `/sys/fs/cgroup/...` | Long-press Back (`nav_hold`), horizontal swipe (`ROLE_SWITCH`, `ROLE_CF`, `ROLE_RAIL`), vertical swipe-to-close, `ROLE_DIVIDER` drag/double-tap, `wd_changed` (inotify), `wd_settle_fired` | `switcher_open`, `cf_rebuild`, `cf_band_bake`, `cf_icon_bake`, `cf_divider_bake`, `damage()` |
| **OSK** | `osk_visible`, `osk_h`, `osk_keys[]`, `osk_shift/ctrl/alt`, `osk_sym`, `osk_emoji`, `osk_terminal`, `osk_trackpad`, `osk_pressed`, `key_height`, `active_text_input` | `text_input_enable/disable`, touch down/move/up (`ROLE_KEY`, trackpad dot drag), nav Dismiss-OSK button, `ctl` (`osk`) | `osk_layout`, `draw_osk`, `draw_keypop`, `damage()` |
| **Passcode** | `pc_pad`, `pc_slide`, `pc_shake`, `pc_typed`, `pc_length`, `pc_checking`, `pc_note`, `pc_wait_until`, `zrn-passcoded` socket IPC | Lockscreen swipe-up (`pc_pad_open`), digit/backspace/emergency touch (`pc_touch_down/up`), `pc_cb_status`/`pc_cb_verify` fd events, `pc_tick`, `pc_status_late`/`pc_verify_late` | `draw_pc`, `pc_render`, `damage()` |
| **Toast Banner** | `toast_y`, `g_sys_toast`, `notes[0].{title,text}`, `accent`, `toast_timer` | `note_add_from`, `ctl` (`toast`, `notify`), tap toast to open app (`touch_begin`), `toast_hide` timer (`TOAST_MS=4500`) | `draw_toast`, `damage()` |
| **Volume HUD** | `volume`, `ring_volume`, `volume_is_media`, `volume_y`, `media*`, `outputs` (PipeWire/Pulse via `outputs_read`), `accent` | Hardware `KEY_VOLUMEUP`/`KEY_VOLUMEDOWN`, `volume_repeat`, `volume_pip`, `volume_hide`, touch tap media controls / "change ›" output switch | `draw_volume`, `damage()` |
| **Modal Dialog / Auth** | `dialog_open`, `dialog_y`, `dialog_title/text/btn1/btn2`, `auth_active`, `auth_password`, `auth_status`, `auth_busy`, `auth_success`, `/run/ztoscoru.ctl` | `dialog_show`, `auth_input`, `auth_submit`, touch tap buttons (`dialog_handle_action`), `ctl` (`dialog`) | `draw_dialog`, `damage()` |
| **Hyperscan** | `hyper`, `hyper_q`, `hyper_hits[]`, `n_hyper`, `hyper_scroll`, `items[]`, file index (`hyper_files_read`), `accent` | Nav Search tap/hold (`nav_activate`/`nav_hold`), `keyboard_handle_key` / OSK input (`hyper_key`), touch scroll/tap (`hyper_tap`), `key_repeat_fired` | `hyper_open`, `hyper_search`, `draw_hyper`, `damage()` |
| **Splash / Loading / Compiling / Sensorhub Fail** | `splash_layer`, `g_tree` (`/run/ztos-splash`), `boot_logo_stage`, `loading_since`, `android_compiling`, `sensorhub_fail`, `/sys/class/sec/sensorhub/ready`, `/proc/self/stat` | `splash_tree_changed` (inotify), `boot_check_sensorhub` timer, touch tap Stop/Reboot/Continue (`touch_begin`), `xdg_toplevel_map` (`app_ready`), `ctl` (`compiling`) | `draw_splash`, `splash_tree_bake`, `prepare_loading`, `prepare_compiling`, `draw_sensorhub_fail`, `damage()` |
| **Nav Bar** | `nav_h`, `nav_pressed`, `nav_center_icon`, `nav_icon_y[0..2]`, `osk_visible`, `hardware_nav_keys()` (`/sys/class/input/*/capabilities/key`) | Touch down/hold/up in bottom `NAV_H` band (`nav_activate`, `nav_hold`), `hwkey_nav`, `osk_show`, `boot_anim_start` | `draw_nav`, `retro_paint_nav`, `damage()` |
| **Status Bar** | `st_*`, `cell_*`, `bt_*`, `charging`, `battery_full`, `orient`, `peek`, `/sys/class/power_supply/*`, `/sys/class/net/*`, `/run/ztoscorenetworking/status`, `/run/zrn-modem/status`, `bt_state_read` | `net_tick` (1000ms), `clock_tick` (1/min), `uevent_readable` (netlink power supply), `signal_sweep_fired`, `bars_step_fired`, `status_idle`, status hold (`PEEK_HOLD_MS`) | `draw_status`, `status_clock2_bake`, `plug_over`, `damage()` |
| **Orientation Turn / In-Call Backdrop / DotMatrix** | `orient`, `orient_sensor`, `orient_forced`, `rot_phase`, `rot_tex`, `call_bd`, `call_active`, `prox_blank`, `g_style`, `dm`, `/run/ztoscsf-sensord.ctl`, `/proc/stat`, `/proc/meminfo` | `rot_target` sensor change, `rot_prep_fired`, `rot_recheck_fired`, `rot_timer_fired`, `call_update`, `dm_timer`, `SIGHUP` `reload()` | `rot_snapshot`, `rot_step`, `call_backdrop_draw`, `retro_draw`, `damage()` |
