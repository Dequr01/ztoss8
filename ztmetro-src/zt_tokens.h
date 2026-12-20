#ifndef ZT_TOKENS_H
#define ZT_TOKENS_H

/* Value-identical design tokens for ztmetro shell UI.
 * Every constant matches the exact hardcoded literal it replaces so visuals
 * and timings remain unchanged. Near-matches with core/zrnmetrocore.h
 * (ZMC_*) are tracked in docs/TOKEN-DRIFT.md. */

/* ---- Typography (points) ------------------------------------------------- */
#define ZT_FONT_LOCK_CLOCK		92
#define ZT_FONT_SPLASH_LOGO		56.0
#define ZT_FONT_KEYPOP			34
#define ZT_FONT_LOCK_DATE		30
#define ZT_FONT_PC_DIGIT		28
#define ZT_FONT_LIST_LETTER		27
#define ZT_FONT_VOL_LEVEL		26
#define ZT_FONT_MENU_ITEM		24
#define ZT_FONT_HYPER_TITLE		24
#define ZT_FONT_NAV_GLYPH		24
#define ZT_FONT_OSK_EMOJI		24
#define ZT_FONT_LIST_APP		22
#define ZT_FONT_HYPER_BEST		22
#define ZT_FONT_LOCK_COUNT		22
#define ZT_FONT_SHADE_APP		22
#define ZT_FONT_TILE_COUNT_M		22
#define ZT_FONT_SHADE_EMPTY		21
#define ZT_FONT_LOADING			20
#define ZT_FONT_DIALOG_TITLE		20.0
#define ZT_FONT_AUTH_INPUT		20
#define ZT_FONT_OSK_LETTER		20
#define ZT_FONT_SEARCH_INPUT		19
#define ZT_FONT_HYPER_HIT		19
#define ZT_FONT_PC_PROMPT		19
#define ZT_FONT_PC_NOTE			18
#define ZT_FONT_HYPER_QUERY		17
#define ZT_FONT_SHADE_INITIAL		17
#define ZT_FONT_NAV_ZRN			17
#define ZT_FONT_FAIL_BODY		17.0
#define ZT_FONT_OSK_TRACKPAD		16
#define ZT_FONT_PC_EMERGENCY		16
#define ZT_FONT_FAIL_BTN		16.0
#define ZT_FONT_TILE_COUNT_S		16
#define ZT_FONT_HYPER_HINT		15
#define ZT_FONT_HYPER_GROUP		15
#define ZT_FONT_TOAST_TITLE		15
#define ZT_FONT_DIALOG_BODY		15.0
#define ZT_FONT_DIALOG_BTN		15.0
#define ZT_FONT_LOCK_INITIAL		15
#define ZT_FONT_SWITCHER_TITLE		15
#define ZT_FONT_MEDIA_TITLE		14.5
#define ZT_FONT_SHADE_NOTE_TITLE	14.5
#define ZT_FONT_VOL_OUTPUT		13.5
#define ZT_FONT_SHADE_NOTE_TIME		13.5
#define ZT_FONT_SHADE_NOTE_BODY		13.5
#define ZT_FONT_HYPER_MORE		13
#define ZT_FONT_TOAST_BODY		13
#define ZT_FONT_AUTH_STATUS		13
#define ZT_FONT_OSK_FN			13
#define ZT_FONT_TILE_LABEL		13
#define ZT_FONT_HYPER_SUB		12.5
#define ZT_FONT_MEDIA_ARTIST		12.5
#define ZT_FONT_VOL_SUB			12
#define ZT_FONT_SHADE_LINK		10
#define ZT_FONT_SHADE_TILE		7.6

/* ---- Animation & Timer Durations (ms) ------------------------------------ */
#define ZT_ANIM_SNAP_MS			1
#define ZT_ANIM_TILE_TILT_MS		75
#define ZT_ANIM_TILE_PRESS_MS		90
#define ZT_ANIM_MENU_CLOSE_MS		140
#define ZT_ANIM_VOL_SHOW_MS		140
#define ZT_ANIM_CF_THROW_MS		160
#define ZT_ANIM_DIALOG_CLOSE_MS		170
#define ZT_ANIM_HYPER_CLOSE_MS		180
#define ZT_ANIM_NOTE_SWIPE_MS		180
#define ZT_ANIM_VOL_HIDE_MS		180
#define ZT_ANIM_PEEK_SHOW_MS		180
#define ZT_ANIM_SWITCH_SNAP_MS		180
#define ZT_ANIM_TOAST_OUT_MS		199
#define ZT_ANIM_MENU_OPEN_MS		200
#define ZT_ANIM_RETRO_LOCK_MS		200
#define ZT_ANIM_CF_SNAP_MS		220
#define ZT_ANIM_LOCK_SNAP_MS		220
#define ZT_ANIM_PC_LOCK_MS		220
#define ZT_ANIM_PEEK_HIDE_MS		220
#define ZT_ANIM_PC_SLIDE_MS		240
#define ZT_ANIM_HYPER_OPEN_MS		250
#define ZT_ANIM_DROP_SNAP_MS		260
#define ZT_ANIM_DIALOG_OPEN_MS		260
#define ZT_ANIM_TOAST_IN_MS		300
#define ZT_ANIM_PC_SHAKE_MS		300
#define ZT_ANIM_LOCK_LIFT_MS		300
#define ZT_ANIM_WD_TOAST_MS		300
#define ZT_ANIM_LOCK_RETURN_MS		320
#define ZT_ANIM_PIN_PRESS_MS		320
#define ZT_ANIM_RETRO_APP_MS		450
#define ZT_ANIM_NAV_RISE_MS		480
#define ZT_ANIM_TILE_UNFLIP_MS		500
#define ZT_ANIM_TILE_FLIP_MS		520
#define ZT_ANIM_BOOT_UNLOCK_MS		750

#define ZT_TIMER_VOL_REPEAT_MS		90
#define ZT_TIMER_BOOT_POLL_MS		100
#define ZT_TIMER_RENDER_RETRY_MS	100
#define ZT_TIMER_ROT_POLL_MS		100
#define ZT_TIMER_SHADE_NOTES_MS		120
#define ZT_TIMER_STATUS_SETTLE_MS	150
#define ZT_TIMER_VOL_PIP_MS		250
#define ZT_TIMER_STATUS_IDLE_MS		250
#define ZT_TIMER_VOL_HOLD_MS		400
#define ZT_TIMER_ROT_RETRY_MS		400
#define ZT_TIMER_SHADE_REFRESH_MS	500
#define ZT_TIMER_SHADE_ROW_MS		600
#define ZT_TIMER_NET_TICK_MS		1000
#define ZT_TIMER_PC_TICK_MS		1000
#define ZT_TIMER_LAUNCH_WAIT_MS		1000
#define ZT_TIMER_SHADE_LATE_MS		1200
#define ZT_TIMER_VOL_HIDE_SHORT_MS	2000
#define ZT_TIMER_WD_REWAKE_MS		2000
#define ZT_TIMER_NET_BOOT_MS		3000
#define ZT_TIMER_VOL_HIDE_MS		4000
#define ZT_TIMER_WD_SETTLE_MS		5100
#define ZT_TIMER_IDLE_DIM_MS		15000
#define ZT_TIMER_PC_IDLE_MS		30000

/* ---- Lockscreen Strip Geometry & Gesture Thresholds ---------------------- */
#define ZT_LOCK_THRESHOLD_FRAC		5.0f	/* release past -H/5 snaps up */
#define ZT_LOCK_FLICK_VY		0.45f	/* upward flick speed, pt/ms */
#define ZT_LOCK_FLICK_MIN_PX		20.0f	/* minimum travel before flick counts */
#define ZT_LOCK_FLICK_MAX_MS		200	/* max gesture window for avg-velocity flick */
#define ZT_LOCK_TAP_NUDGE_PX		26.0f	/* tap bounce hint height */
#define ZT_LOCK_KEYPAD_CLOSE_FRAC	6.0f	/* downward swipe > H/6 closes keypad */

/* ---- Spacing & Margins (points) ------------------------------------------ */
#define ZT_MARGIN_STATUS		14
#define ZT_MARGIN_SHADE			14
#define ZT_MARGIN_HYPER			12
#define ZT_MARGIN_VOL			16
#define ZT_MARGIN_TOAST			16
#define ZT_MARGIN_LOCK_MEDIA		12.0
#define ZT_PAD_DIALOG			24.0
#define ZT_PAD_SENSORHUB_FAIL		28.0

/* ---- Colors & Alphas ----------------------------------------------------- */
#define ZT_RGB_LIGHT_CELL		0.90, 0.90, 0.90
#define ZT_RGB_PLACEHOLDER		0.55, 0.55, 0.55
#define ZT_RGB_SEARCH_GLYPH		0.2, 0.2, 0.2
#define ZT_RGB_SUBTEXT_LIGHT		0.40, 0.40, 0.40
#define ZT_RGB_SUBTEXT_DARK		0.6, 0.6, 0.6
#define ZT_RGB_NOTE_TEXT_DARK		0.62, 0.62, 0.62
#define ZT_RGB_DIALOG_DARK		(31.0 / 255.0), (31.0 / 255.0), (31.0 / 255.0)
#define ZT_RGB_OSK_BG_LIGHT		0.80, 0.80, 0.80
#define ZT_RGB_OSK_KEY_LIGHT		0.96, 0.96, 0.96
#define ZT_RGB_OSK_KEY_DARK		0.2, 0.2, 0.2
#define ZT_RGB_OSK_FN_LIGHT		0.88, 0.88, 0.88
#define ZT_RGB_OSK_FN_DARK		0.12, 0.12, 0.12
#define ZT_RGB_OSK_TRACK_LIGHT		0.92, 0.92, 0.92
#define ZT_RGB_OSK_TRACK_DARK		0.08, 0.08, 0.08
#define ZT_RGB_PC_PANEL			0.08, 0.08, 0.08
#define ZT_RGB_PC_SHEET_DARK		(18.0 / 255.0), (22.0 / 255.0), (26.0 / 255.0)
#define ZT_RGB_PC_SHEET_LIGHT		(228.0 / 255.0), (232.0 / 255.0), (238.0 / 255.0)
#define ZT_RGB_PC_KEY_RGB		0.22, 0.22, 0.22
#define ZT_RGB_PC_KEY_DARK		(26.0 / 255.0), (30.0 / 255.0), (34.0 / 255.0)
#define ZT_RGB_PC_KEY_LIGHT		1.0, 1.0, 1.0
#define ZT_RGB_PC_INK_LIGHT		(23.0 / 255.0), (28.0 / 255.0), (32.0 / 255.0)
#define ZT_RGB_PC_NOTE			0.75, 0.75, 0.75
#define ZT_RGB_PC_NOTE_LIGHT		(62.0 / 255.0), (72.0 / 255.0), (80.0 / 255.0)
#define ZT_PC_PEEK_FRAC			0.24
#define ZT_PC_KEY_GAP			4.0
#define ZT_PC_PAD_X			8.0
#define ZT_PC_BOX_H			64.0
#define ZT_RGB_SURFACE_LOW_DARK		(18.0 / 255.0), (22.0 / 255.0), (26.0 / 255.0)
#define ZT_RGB_SURFACE_LOW_LIGHT	(240.0 / 255.0), (244.0 / 255.0), (250.0 / 255.0)
#define ZT_RGB_SURFACE_CONTAINER_DARK	(26.0 / 255.0), (30.0 / 255.0), (34.0 / 255.0)
#define ZT_RGB_SURFACE_CONTAINER_LIGHT	(234.0 / 255.0), (238.0 / 255.0), (244.0 / 255.0)
#define ZT_RGB_SURFACE_HIGH_DARK	(37.0 / 255.0), (43.0 / 255.0), (49.0 / 255.0)
#define ZT_RGB_SURFACE_HIGH_LIGHT	(228.0 / 255.0), (232.0 / 255.0), (238.0 / 255.0)
#define ZT_RGB_OUTLINE_VARIANT_DARK	(44.0 / 255.0), (51.0 / 255.0), (58.0 / 255.0)
#define ZT_RGB_OUTLINE_VARIANT_LIGHT	(190.0 / 255.0), (200.0 / 255.0), (209.0 / 255.0)
#define ZT_RGB_SHADE_EMPTY_DARK		0.07, 0.07, 0.07
#define ZT_RGB_SHADE_TILE_DARK		0.122, 0.122, 0.122
#define ZT_RGB_FAIL_RED			0.95, 0.2, 0.2
#define ZT_RGB_FAIL_BTN_DARK		0.7, 0.7, 0.7
#define ZT_RGB_BATTERY_LOW		0.898, 0.078, 0.0
#define ZT_RGB_CALL_STATUS_DARK		0.10, 0.10, 0.10
#define ZT_RGB_DIVIDER_LIGHT		0.36, 0.36, 0.36
#define ZT_RGB_DIVIDER_DARK		0.24, 0.24, 0.24
#define ZT_LUM_DIVIDER_GRIP_DARK	0.85
#define ZT_RGB_AUTH_FIELD_LIGHT		.78, .78, .78
#define ZT_RGB_AUTH_FIELD_DARK		.3, .3, .3
#define ZT_RGB_AUTH_OK_LIGHT		0, .5, .15
#define ZT_RGB_AUTH_OK_DARK		.4, 1, .5
#define ZT_RGB_AUTH_ERR_LIGHT		.8, .1, .1
#define ZT_RGB_AUTH_ERR_DARK		1, .5, .5
#define ZT_RGB_AUTH_HINT_LIGHT		.4, .4, .4
#define ZT_RGB_AUTH_HINT_DARK		.8, .8, .8

#define ZT_ALPHA_CAMERA_LENS		0.55
#define ZT_ALPHA_TILE_DIM		0.58
#define ZT_ALPHA_PROGRESS_TRACK		0.28
#define ZT_ALPHA_MEDIA_GLASS		0.72
#define ZT_ALPHA_SIGNAL_DIM		0.3
#define ZT_ALPHA_WIFI_DIM		0.35
#define ZT_ALPHA_PC_DISABLED_KEY	0.5
#define ZT_ALPHA_PC_DISABLED_INK	0.4
#define ZT_ALPHA_TILE_MISSING		0.3

#endif /* ZT_TOKENS_H */
