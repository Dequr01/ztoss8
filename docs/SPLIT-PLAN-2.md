# ztmetro Second-Pass Split Plan (`docs/SPLIT-PLAN-2.md`)

Read-only plan for decomposing the four largest remaining shell files (`zt_status.c`, `zt_input.c`, `zt_turn.c`, and `ztmetro_internal.h`) by UI component and concern. **Not executed.**

---

## 1. Internal Section Breakdowns (No Gaps)

### `zt_status.c` (2,222 lines)
| Line Range | Lines | Section / Concern | Key Functions |
|---|---:|---|---|
| L1–955 | 955 | **Status Bar & Hardware Polling** (battery, Wi-Fi, modem status, signal sweep, `status_row` 300L, `status_clock2_bake`, `draw_status`, peek bar, charging `plug_over`) | `read_battery`, `wifi_up`, `modem_read`, `draw_signal`, `draw_wifi`, `status_row`, `draw_status`, `peek_show`, `plug_over` |
| L956–1356 | 401 | **Lockscreen & Shared Media Card** (notification badge summary, `draw_media_card`, Metro clock/notes/media/status layers, `retro_paint_lock`, `draw_lock`) | `note_apps`, `note_key`, `retro_paint_lock`, `draw_media_card`, `draw_lock_clock`, `draw_lock_notes`, `draw_lock_media`, `lock_lift_sync`, `draw_lock` |
| L1357–1526 | 170 | **System Audio & Periodic Timers** (`ui_sound`, `lock()`, `bt_state_read`, `net_tick`, `clock_tick`) | `ui_sound`, `lock`, `bt_state_read`, `net_tick`, `clock_tick` |
| L1527–2052 | 526 | **Action Center / Shade** (quick-tile grid geometry & hit-test, `shade_tile_draw`, `note_draw`, `notes_layout`, `notes_build`, `draw_shade`, `shade_set_open`) | `shade_tile_rect`, `shade_hit`, `shade_tile_draw`, `note_draw`, `notes_layout`, `notes_build`, `draw_shade_tiles`, `shade_refresh`, `draw_shade` |
| L2053–2155 | 103 | **Navigation Bar** (`load_logo`, `draw_nav` 3-button bar & DotMatrix dispatch) | `load_logo`, `draw_nav` |
| L2156–2222 | 67 | **Boot Logo & Static Splash** (`boot_logo_prepare`, `draw_splash`) | `boot_logo_prepare`, `draw_splash` |

### `zt_input.c` (1,920 lines)
| Line Range | Lines | Section / Concern | Key Functions |
|---|---:|---|---|
| L1–170 | 170 | **Touch Hit-Testing & Press Helpers** (`touch_find`, `app_origin`, `surface_at`, `tile_at`, `tile_press`, `shade_tile_press`, `key_at`) | `touch_find`, `surface_at`, `tile_at`, `tile_press`, `shade_tile_press`, `key_at` |
| L171–719 | 549 | **Touch Down State Machine** (`touch_begin` — lock, passcode, dialog, shade, OSK, switcher, Cover-Flow/rail, board, Hyperscan, app list, Start) | `touch_begin` |
| L720–1125 | 406 | **Touch Move / Drag State Machine** (`drag_axis`, `touch_update` — swipe-to-dismiss, scroll, page flip, divider drag, tile rearrange) | `drag_axis`, `touch_update` |
| L1126–1581 | 456 | **Touch Up / Cancel & wlroots Touch Listeners** (`touch_end`, `touch_down`, `touch_motion`, `touch_up`, `touch_cancel`, `touch_destroy`) | `touch_end`, `touch_down`, `touch_motion`, `touch_up` |
| L1582–1633 | 52 | **Pointer Emulation** (mouse motion/button to touch-id 900) | `pointer_moved`, `pointer_motion`, `pointer_motion_absolute`, `pointer_button`, `pointer_destroy` |
| L1634–1855 | 222 | **Hardware Keys & Keyboard Listener** (`hwkey_nav`, `hardware_nav_keys`, `ringing_key`, `keyboard_handle_key`, `keyboard_handle_destroy`) | `hwkey_nav`, `hardware_nav_keys`, `ringing_key`, `keyboard_handle_key` |
| L1856–1920 | 65 | **Seat / Input Device Registration** (`set_default_keymap`, `server_new_input`, `seat_request_set_selection`) | `set_default_keymap`, `server_new_input`, `seat_request_set_selection` |

### `zt_turn.c` (1,887 lines)
| Line Range | Lines | Section / Concern | Key Functions |
|---|---:|---|---|
| L1–56 | 56 | **App Surface Draw & Frame-Done Iterators** (`draw_app_surface`, `frame_done_surface`) | `draw_app_surface`, `frame_done_surface` |
| L57–311 | 255 | **Turnstile & Swivel Tile/Row Motion** (`turn_alpha`, `turn_at`, `tile_turn`, `turn_chance`, `item_turn`, `board_frame`, `turn_place`) | `turn_at`, `tile_turn`, `board_frame`, `turn_place` |
| L312–493 | 182 | **Boot Logo, Direct Scanout & Frame Trace** (`boot_logo_tick/draw`, `render_retry*`, `plane_pick`, `ftrace_mark/clock`) | `boot_logo_draw`, `plane_pick`, `ftrace_mark` |
| L494–1190 | 697 | **Display Orientation Turn Engine** (`rot_angle`, `rot_tex_ready`, `rot_prep_*`, `rot_snapshot*`, `rot_defer_reason`, `rot_relayout`, `rot_apply`, `rot_step`) | `rot_prep_fired`, `rot_snapshot_draw`, `rot_relayout`, `rot_apply`, `rot_step` |
| L1191–1311 | 121 | **View Scissor & Landscape Shade Sheet** (`scissor_save/restore/view_box`, `shade_sheet_draw`) | `scissor_view_box`, `shade_sheet_draw` |
| L1312–1567 | 256 | **Landscape Cover-Flow & Icon Rail GL Renderer** (`cf_stage_draw`, `cf_ramp`, `cf_draw`, `rail_draw`, `cf_divider_draw`) | `cf_stage_draw`, `cf_draw`, `rail_draw`, `cf_divider_draw` |
| L1568–1887 | 320 | **Landscape Launch Flip (Windows 8.1 Flip)** (`lf_window_crop`, `lf_adopt`, `lf_begin`, `lf_end`, `lf_step`, `lf_draw`) | `lf_begin`, `lf_step`, `lf_draw` |

### `ztmetro_internal.h` (1,483 lines)
| Line Range | Lines | Section / Concern | Contents |
|---|---:|---|---|
| L1–125 | 125 | **Include Guard & System/wlroots Headers** | `core/zrnboard.h`, `retro/*`, `ztos-ial.h`, EGL/GLES2/Cairo/Pango/wlroots headers |
| L126–271 | 146 | **UI Geometry, Scroll, Motion & Font Constants** | `STATUS_H`, `NAV_BAR_H`, `LIST_*`, `SCROLL_*`, `TILT_*`, `TILE_*`, `FONT_*` |
| L272–546 | 275 | **Shared Structs & Enums** | `tile`, `app_item`, `zt_toplevel`, `zt_surface`, `zt_anim`, `touch_point`, `osk_key`, `zt_output`, `frost_strip` |
| L547–1190 | 644 | **`struct zt_server` Definition** | Monolithic compositor/shell state (~300 fields across all screens) |
| L1191–1483 | 293 | **Cross-Module Globals, Late Structs & Module Header Includes** | `zt_bl_state`, `zt_ramp_state`, `enum quick`, `quad_rec`, `app_draw`, `frost_scan`, `scissor_state`, `extern` globals, `#include "zt_*.h"` |

---

## 2. Proposed New Modules & Split Order (Easiest First)

| Order | Proposed Module | From (`file:lines`) | Est. Lines | Responsibility | Risk | Why |
|---:|---|---|---:|---|---|---|
| 1 | `zt_navbar.c/.h` | `zt_status.c` L2053–2155 (+ `zt_render_frame.c` L75–115 optional later) | ~110 | Nav bar logo loading (`load_logo`) and `draw_nav` | **Low** | Self-contained leaf UI strip; only reads `nav_h`, `nav_pressed`, `osk_visible`, `nav_center_icon`. |
| 2 | `zt_lockscreen.c/.h` | `zt_status.c` L956–1356, L1378–1392 | ~420 | Metro & DotMatrix lockscreen (`draw_lock`, clock, notes row, `draw_media_card`, `lock`) | **Low** | Clean boundary via `draw_lock`/`lock_notes_changed`/`lock_status_redraw`; `draw_media_card` also exposed in `.h` for `zt_shade` & `zt_notifications`. |
| 3 | `zt_shade.c/.h` | `zt_status.c` L1527–2052 (+ `zt_turn.c` L1247–1311 optional) | ~530 | Action Center / Shade (quick-action tiles, hit-testing, notification list layout/draw, `draw_shade`) | **Low-Med** | High fan-in from `zt_input` and `zt_notifications`, but clean API (`shade_hit`, `draw_shade`, `shade_set_open`). |
| 4 | `zt_coverflow.c/.h` | `zt_turn.c` L1312–1567 (+ `zt_switcher.c` `cf_*`/`rail_*` later) | ~260 | Landscape Cover-Flow stage/cards, Icon Rail, and split divider GL rendering | **Low-Med** | Pure GL draw passes (`cf_stage_draw`, `cf_draw`, `rail_draw`, `cf_divider_draw`) with minimal shared state. |
| 5 | `zt_launchflip.c/.h` | `zt_turn.c` L1568–1887 | ~320 | Landscape Windows 8.1 launch flip animation (`lf_begin`, `lf_step`, `lf_draw`) | **Med** | Coupled to `zt_windows` (`lf_adopt`, `lf_end`) and `render_frame`, but isolated state machine (`lf_*`). |
| 6 | `zt_hwkeys.c/.h` | `zt_input.c` L1582–1920 | ~340 | Pointer emulation, hardware nav/volume/power keys, `wlr_keyboard`, and seat input registration | **Med** | Clean boundary from touch state machine; shares `ringing_key` and `zt_input` helpers. |
| 7 | `zt_rotation.c/.h` | `zt_turn.c` L494–1190 | ~700 | Smooth display orientation turn state machine (`rot_prep_*`, `rot_snapshot*`, `rot_relayout`, `rot_step`) | **Med-High** | Crosses GL FBO snapshot, background wallpaper thread, and layout invalidation (`rot_relayout` touches Start/List/OSK/Shade). |
| 8 | `zt_touch_handlers.c` (or split `zt_touch_down/move/up`) | `zt_input.c` L171–1581 | ~1,410 | Per-screen touch state machine (`touch_begin` 549L, `touch_update` 406L, `touch_end` 456L) | **High** | Three monolithic switch-by-overlay functions touching every screen's state; best decomposed by registering per-surface touch handlers after `zt_hwkeys` is extracted. |
| 9 | `ztmetro_internal.h` prune | `ztmetro_internal.h` L1–1483 | -250+ | Move 57 single-module macros/structs/vars + 16 single/2-module prototypes & split `zt_server` sub-structs later | **Low (phase 1) / High (`zt_server`)** | Moving single-module `#define`s and private `struct`s is mechanical; splitting `struct zt_server` touches all 26 `.c` files. |

*(Remaining in `zt_status.c` after steps 1–3: ~1,160 lines of Status Bar, `status_row`, hardware/modem/net polling, `ui_sound`, and `boot_logo_prepare`/`draw_splash`.)*

---

## 3. `ztmetro_internal.h` Single-Module Declaration Audit

Parsed **165** top-level `#define`, `struct`, `enum`, and `extern` declarations plus **110** non-`extern` function prototypes across `ztmetro_internal.h` (excluding `ztmetro_state.c` when it only provides storage for an `extern` global):
- **Shared by 2+ modules**: **101** top-level declarations (and **108** non-`extern` prototypes).
- **Used by only 1 module** (can move directly to that module's `.h` or `.c`): **57** top-level declarations + **2** non-`extern` prototypes (**59** total).
- **Zero external references** (unused macros outside `ztmetro_internal.h`, dead code candidates): **7** macros (`_GNU_SOURCE` L32, `STATUS_IN_MS` L192, `STATUS_OUT_MS` L193, `TILE_LAST_LATE_MS` L243, `TILE_JITTER_MS` L248, `TILE_JITTER_SPEED` L249, `APP_OUT_MS` L264).

### Movable Single-Module Declarations (`59` total, grouped by target module)

| Target Module | Count | Declarations (`line`: `kind` `name`) |
|---|---:|---|
| `zt_input` | 11 | `L142` macro `EDGE`, `L143` macro `SWIPE`, `L151` macro `PEEK_STAY_MS`, `L176` macro `SCROLL_MAX_V`, `L180` macro `PAGE_FLICK_V`, `L211` macro `MAGNET_RANGE`, `L212` macro `MAGNET_SINK`, `L426-431` `struct zt_keyboard`, `L433-437` `struct zt_touch_device`, `L441` macro `POINTER_TOUCH_ID`, `L442-446` `struct zt_pointer_device` |
| `zt_turn` | 9 | `L226` macro `TILE_OUT_DEG`, `L227` macro `TILE_OUT_DEPTH`, `L236` macro `TILE_OUT_SWEEP_L`, `L237` macro `TILE_OUT_SWEEP_R`, `L240` macro `TILE_IN_DEG`, `L241` macro `TILE_IN_DEPTH`, `L245` macro `TILE_SMALL_EARLY_MS`, `L250` macro `TILE_JITTER_TRAVEL`, `L1391` macro `ROT_INSTANT_MS` |
| `zt_windows` | 8 | `L156` macro `MAX_STARTED`, `L262` macro `BACK_GAP_MS`, `L263` macro `APP_IN_MS`, `L265` macro `OSK_MS`, `L266` macro `LAUNCH_WAIT_MS`, `L389-392` `struct zt_popup`, `L394-398` `struct zt_decoration`, `L1389` macro `LAUNCH_SRC_PT` |
| `zt_applist` | 6 | `L154` macro `MAX_ITEMS`, `L165` macro `LIST_TOP`, `L169` macro `SEARCH_BOX_Y`, `L175` macro `SCROLL_RESIST`, `L177` macro `SCROLL_EDGE_V`, `L178` macro `SPRING_W` |
| `zt_config` | 6 | `L132` macro `DEFAULT_KEY_HEIGHT`, `L141` macro `MAX_UNITS`, `L450` extern `g_style`, `L1232-1247` `struct zt_bl_state`, `L1249-1257` `struct zt_ramp_state`, `L1323` `struct zt_quick_def` |
| `zt_ctlpipe` | 3 | `L234` extern `g_tile_out_ms`, `L260` extern `g_turn_gap_ms`, `L260` extern `g_app_in_ms` |
| `zt_osk` | 2 | `L134` macro `TERM_ROW_H`, `L198` macro `MAX_KEYS` |
| `zt_rearrange` | 2 | `L179` macro `PAGE_MS`, `L181` macro `EDIT_MS` |
| `zt_render_frame` | 2 | `L170` macro `LIST_SPAN`, `L217` macro `TURN_OUT_DEG` |
| `zt_switcher` | 2 | `L197` macro `SWITCH_MS`, `L208` macro `TORCH_LEVEL` (and `L206` fn `torch_sysfs_level` called only via `TORCH_LEVEL` + `ztmetro_state.c`) |
| `zt_tiles` | 2 | `L155` macro `MAX_GLYPHS`, `L157` macro `GLYPH_PX` |
| `ztmetro` | 2 | `L401-405` `struct zt_surface`, `L1368` proto `auth_init` (defined in `auth/prompt.c`) |
| `zt_frost` | 1 | `L535-544` `struct frost_strip` |
| `zt_renderer` | 1 | `L202` macro `FOV_DEG` |
| `zt_status` | 1 | `L138` macro `SHADE_MS` |
| `ztmetro_state` | 1 | `L205` proto `torch_sysfs_path` (called externally via `TORCH_PATH` macro) |

*(Note: 18 additional cross-module prototypes in `L1193–1458` are used by only 2 modules — e.g. `zt_windows`+`zt_turn`, `zt_windows`+`zt_switcher`, `zt_tiles`+`zt_cairo` — and can move from `ztmetro_internal.h` into the defining module's `.h`.)*
