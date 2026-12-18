# Shell vs. Core Token Drift (`cleanup/split-2`)

Records near-duplicate design constants between the `ztmetro` shell (`zt_tokens.h`, `ztmetro_internal.h`, `core/zrn_shared_tokens.h`) and companion-app shared tokens (`core/zrnmetrocore.h` `ZMC_*` / `ZRN_CORE_*`) where values differ.

> **Policy**: No values were altered during `cleanup/split-2`. Each shell token matches its exact historical literal (`22/22` PNG `AE=0`). Harmonizing any row below is a visual/timing decision to evaluate separately on the S8.

## Summary

- **Shell UI token macros (`zt_tokens.h`)**: tracked alongside shared tokens in `core/zrn_shared_tokens.h` and layout constants in `ztmetro_internal.h`.
- **Near-duplicate drift entries**: **31** shell tokens across 4 categories (Typography, Spacing/Margins, Motion/Tilt, Font Fallback Chains).

## Drift Table

| File:Line | Shell Token | Shell Value | Core Token | Core Value (`core/zrnmetrocore.h`) | Category |
|---|---|---:|---|---:|---|
| `ztmetro-src/zt_tokens.h:11` | `ZT_FONT_SPLASH_LOGO` | `56.0` | `ZMC_TYPE_HERO` (`:55`) | `52.0` | Typography |
| `ztmetro-src/zt_tokens.h:27` | `ZT_FONT_LOADING` | `20` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:28` | `ZT_FONT_DIALOG_TITLE` | `20.0` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:29` | `ZT_FONT_AUTH_INPUT` | `20` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:30` | `ZT_FONT_OSK_LETTER` | `20` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:31` | `ZT_FONT_SEARCH_INPUT` | `19` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:32` | `ZT_FONT_HYPER_HIT` | `19` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:33` | `ZT_FONT_PC_PROMPT` | `19` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:34` | `ZT_FONT_PC_NOTE` | `18` | `ZMC_TYPE_TITLE` (`:59`) | `18.5` | Typography |
| `ztmetro-src/zt_tokens.h:39` | `ZT_FONT_OSK_TRACKPAD` | `16` | `ZMC_TYPE_BODY` (`:60`) | `15.0` | Typography |
| `ztmetro-src/zt_tokens.h:40` | `ZT_FONT_PC_EMERGENCY` | `16` | `ZMC_TYPE_BODY` (`:60`) | `15.0` | Typography |
| `ztmetro-src/zt_tokens.h:41` | `ZT_FONT_FAIL_BTN` | `16.0` | `ZMC_TYPE_BODY` (`:60`) | `15.0` | Typography |
| `ztmetro-src/zt_tokens.h:42` | `ZT_FONT_TILE_COUNT_S` | `16` | `ZMC_TYPE_BODY` (`:60`) | `15.0` | Typography |
| `ztmetro-src/zt_tokens.h:50` | `ZT_FONT_MEDIA_TITLE` | `14.5` | `ZMC_TYPE_BODY` (`:60`) | `15.0` | Typography |
| `ztmetro-src/zt_tokens.h:51` | `ZT_FONT_SHADE_NOTE_TITLE` | `14.5` | `ZMC_TYPE_BODY` (`:60`) | `15.0` | Typography |
| `ztmetro-src/zt_tokens.h:52` | `ZT_FONT_VOL_OUTPUT` | `13.5` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:53` | `ZT_FONT_SHADE_NOTE_TIME` | `13.5` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:54` | `ZT_FONT_SHADE_NOTE_BODY` | `13.5` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:55` | `ZT_FONT_HYPER_MORE` | `13` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:56` | `ZT_FONT_TOAST_BODY` | `13` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:57` | `ZT_FONT_AUTH_STATUS` | `13` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:58` | `ZT_FONT_OSK_FN` | `13` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:59` | `ZT_FONT_TILE_LABEL` | `13` | `ZMC_TYPE_CAPTION` (`:61`) | `12.5` | Typography |
| `ztmetro-src/zt_tokens.h:62` | `ZT_FONT_VOL_SUB` | `12` | `ZMC_TYPE_SECTION` (`:62`) | `11.5` | Typography |
| `ztmetro-src/zt_tokens.h:63` | `ZT_FONT_SHADE_LINK` | `10` | `ZMC_TYPE_SECTION` (`:62`) | `11.5` | Typography |
| `ztmetro-src/zt_tokens.h:126` | `ZT_MARGIN_STATUS` | `14` | `ZMC_MARGIN` (`:38`) | `16` | Spacing |
| `ztmetro-src/zt_tokens.h:127` | `ZT_MARGIN_SHADE` | `14` | `ZMC_MARGIN` (`:38`) | `16` | Spacing |
| `ztmetro-src/ztmetro_internal.h:139` | `TOP_PAD` | `14` | `ZMC_SPACE_LG` (`:67`) | `16.0` | Spacing |
| `ztmetro-src/zt_tokens.h:133` | `ZT_PAD_SENSORHUB_FAIL` | `28.0` | `ZMC_SPACE_XL` (`:68`) | `24.0` | Spacing |
| `ztmetro-src/core/zrn_shared_tokens.h:12` | `ZRN_SHELL_TILT_IN_MS` (`TILT_IN_MS`) | `70` | `ZRN_CORE_TILT_IN_MS` (`ZMC_TILT_IN_MS` `:36`) | `90` | Motion |
| `ztmetro-src/zt_tokens.h:68` | `ZT_ANIM_TILE_TILT_MS` | `75` | `ZMC_TILT_IN_MS` (`:36`) | `90` | Motion |

*(Note: `ZT_ANIM_MENU_CLOSE_MS`/`ZT_ANIM_VOL_SHOW_MS` (`140`) vs `ZMC_ANIM_NORMAL_MS` (`120`) / `ZMC_ANIM_PAGE_OUT_MS` (`128`), and `ZT_ANIM_MENU_OPEN_MS`/`ZT_ANIM_RETRO_LOCK_MS` (`200`) vs `ZMC_ANIM_PAGE_IN_MS` (`180`) also differ intentionally by 12–20 ms; `core/zrn_shared_tokens.h:15-23` additionally records the minor fallback-family difference between `ZRN_SHELL_FONT_*` and `ZRN_CORE_FONT_*`.)*
