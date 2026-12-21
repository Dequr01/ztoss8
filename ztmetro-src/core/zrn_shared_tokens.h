#ifndef ZRN_SHARED_TOKENS_H
#define ZRN_SHARED_TOKENS_H

/* Single source for FONT_* and TILT_* tokens shared between the ztmetro shell
 * (ztmetro_internal.h) and companion apps (core/zrnmetrocore.h).
 * Existing differences (TILT_IN_MS and font fallback chains) are preserved
 * verbatim so neither side changes visually or in timing. */

#define ZRN_TILT_DEG		14
#define ZRN_TILT_OUT_MS		200

#define ZRN_SHELL_TILT_IN_MS	70
#define ZRN_CORE_TILT_IN_MS	90

#define ZRN_SHELL_FONT_LIGHT		"Segoe UI Light, Selawik Light, Open Sans Light, sans-serif"
#define ZRN_SHELL_FONT_SEMILIGHT	"Segoe UI Semilight, Selawik Semilight, Open Sans, sans-serif"
#define ZRN_SHELL_FONT_REGULAR		"Segoe UI, Selawik, Open Sans, Noto Sans, sans-serif"
#define ZRN_SHELL_FONT_SEMIBOLD		"Segoe UI Semibold, Selawik Semibold, Open Sans Semibold, sans-serif"

#define ZRN_CORE_FONT_LIGHT		"Segoe UI Light, Selawik Light, Selawik, Open Sans Light, sans-serif"
#define ZRN_CORE_FONT_SEMILIGHT		"Segoe UI Semilight, Selawik Semilight, Selawik, Open Sans, sans-serif"
#define ZRN_CORE_FONT_REGULAR		"Segoe UI, Selawik, Open Sans, sans-serif"
#define ZRN_CORE_FONT_SEMIBOLD		"Segoe UI Semibold, Selawik Semibold, Selawik, Open Sans Semibold, sans-serif"
#define ZRN_CORE_FONT_MONO		"DejaVu Sans Mono, Liberation Mono, monospace"

/* Shared Metro slider geometry, track tones, and haptic notch step */
#define ZRN_SLIDER_TRACK_H		4.0
#define ZRN_SLIDER_THUMB_W		10.0
#define ZRN_SLIDER_THUMB_H		18.0
#define ZRN_SLIDER_HIT_H		46.0
#define ZRN_SLIDER_TRACK_DARK		0.22
#define ZRN_SLIDER_TRACK_LIGHT		0.84
#define ZRN_SLIDER_NOTCH_STEP		10

#endif /* ZRN_SHARED_TOKENS_H */
