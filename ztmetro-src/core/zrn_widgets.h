// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * core/zrn_widgets.h — Pure Cairo shared UI widgets usable by both the ztmetro
 * compositor shell and ZrnMetroCore Wayland client apps.
 *
 * Each helper documents an RN-style props mapping so new apps and parallel
 * agents reuse identical Metro geometry with zero pixel drift.
 */
#ifndef ZRN_WIDGETS_H
#define ZRN_WIDGETS_H

#include <cairo.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include "zrn_shared_tokens.h"

#ifndef ZRN_PI
#define ZRN_PI 3.14159265358979323846
#endif

/*
 * zmc_media_controls_draw — Three-button Metro media transport strip
 * (Prev | Play/Pause | Next).
 *
 * RN-style usage:
 *   <MediaControls x={bx} buttonWidth={bw} centerY={cy}
 *                  playing={isPlaying} ink={0..1} />
 *
 * Props -> C args:
 *   cr      : target Cairo context
 *   bx      : left X coordinate of the 3-button strip (points)
 *   bw      : width of each button slot (points; 44 in cards, 46 in volume HUD)
 *   cy      : vertical center of the icons (points)
 *   playing : true draws Pause bars, false draws Play triangle
 *   ink     : grayscale icon ink (0.0 black on light, 1.0 white on dark/glass)
 */
static inline void zmc_media_controls_draw(cairo_t *cr, double bx, double bw,
		double cy, bool playing, double ink) {
	cairo_set_source_rgb(cr, ink, ink, ink);
	for (int k = 0; k < 3; k++) {
		double cx = bx + bw * k + bw / 2.0;
		if (k == 1 && playing) {
			cairo_rectangle(cr, cx - 7, cy - 9, 5, 18);
			cairo_rectangle(cr, cx + 2, cy - 9, 5, 18);
		} else if (k == 1) {
			cairo_move_to(cr, cx - 6, cy - 10);
			cairo_line_to(cr, cx + 9, cy);
			cairo_line_to(cr, cx - 6, cy + 10);
			cairo_close_path(cr);
		} else {
			double d = k == 0 ? -1.0 : 1.0;
			for (int j = 0; j < 2; j++) {
				double x0 = cx - d * 9 + d * j * 8;
				cairo_move_to(cr, x0, cy - 7);
				cairo_line_to(cr, x0 + d * 8, cy);
				cairo_line_to(cr, x0, cy + 7);
				cairo_close_path(cr);
			}
			cairo_rectangle(cr, cx + d * 8 - 1, cy - 7, 2, 14);
		}
		cairo_fill(cr);
	}
}

/*
 * zmc_app_badge_draw — Solid Metro accent icon square backing an app glyph.
 * Leaves the Cairo source set to white (1, 1, 1) so the caller immediately
 * draws its glyph/initial or runtime badge centered inside (x, y, size, size).
 *
 * RN-style usage:
 *   <AppBadge x={x} y={y} size={sq} accent={theme.accent} />
 *
 * Props -> C args:
 *   cr          : target Cairo context
 *   x, y        : top-left origin of the square (points)
 *   size        : square side length (points; e.g. LIST_ICON, 42, or 56)
 *   accent_rgb  : 0xRRGGBB accent color; if set_accent is false, uses the
 *                 caller's current Cairo source (for pre-set tile colors)
 *   set_accent  : true to set Cairo source from accent_rgb before filling
 */
static inline void zmc_app_badge_draw(cairo_t *cr, double x, double y,
		double size, uint32_t accent_rgb, bool set_accent) {
	if (set_accent) {
		cairo_set_source_rgb(cr,
			((accent_rgb >> 16) & 0xff) / 255.0,
			((accent_rgb >> 8) & 0xff) / 255.0,
			(accent_rgb & 0xff) / 255.0);
	}
	cairo_rectangle(cr, x, y, size, size);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
}

/*
 * zmc_searchbox_draw — Metro white text-input box with optional light-theme
 * 2px border and vertical caret. Caller draws text/placeholder and optional
 * magnifying glass inside.
 *
 * RN-style usage:
 *   <SearchBox x={x} y={y} width={w} height={h} light={isLight}
 *              borderColor={fg} caretX={cx} caretWidth={cw} caretColor={cc} />
 *
 * Props -> C args:
 *   cr          : target Cairo context
 *   x, y, w, h  : box rectangle (points)
 *   light       : true draws a 2px inset stroke in border_rgb
 *   border_rgb  : 0xRRGGBB stroke color for light theme
 *   caret_x     : absolute X coordinate of the caret bar (points)
 *   caret_w     : caret bar width (points; 2.0 in app list, 1.5 in Hyperscan)
 *   caret_rgb   : 0xRRGGBB caret color (accent in app list, black in Hyperscan)
 *   draw_glass  : true to draw the right-aligned magnifying glass icon
 */
static inline void zmc_searchbox_bg_draw(cairo_t *cr, double x, double y,
		double w, double h, bool light, uint32_t border_rgb) {
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_rectangle(cr, x, y, w, h);
	cairo_fill(cr);
	if (light) {
		cairo_set_source_rgb(cr,
			((border_rgb >> 16) & 0xff) / 255.0,
			((border_rgb >> 8) & 0xff) / 255.0,
			(border_rgb & 0xff) / 255.0);
		cairo_set_line_width(cr, 2);
		cairo_rectangle(cr, x + 1, y + 1, w - 2, h - 2);
		cairo_stroke(cr);
	}
}

static inline void zmc_searchbox_overlay_draw(cairo_t *cr, double x, double y,
		double w, double h, double caret_x, double caret_w, uint32_t caret_rgb,
		bool draw_glass, double glass_rgb) {
	cairo_set_source_rgb(cr,
		((caret_rgb >> 16) & 0xff) / 255.0,
		((caret_rgb >> 8) & 0xff) / 255.0,
		(caret_rgb & 0xff) / 255.0);
	cairo_rectangle(cr, caret_x, y + 9, caret_w, h - 18);
	cairo_fill(cr);
	if (draw_glass) {
		cairo_set_source_rgb(cr, glass_rgb, glass_rgb, glass_rgb);
		cairo_set_line_width(cr, 2.2);
		cairo_arc(cr, x + w - 20, y + h / 2 - 2, 6.5, 0, 2 * ZRN_PI);
		cairo_stroke(cr);
		cairo_move_to(cr, x + w - 24.5, y + h / 2 + 3);
		cairo_line_to(cr, x + w - 30, y + h / 2 + 9);
		cairo_stroke(cr);
	}
}

static inline void zmc_searchbox_draw(cairo_t *cr, double x, double y,
		double w, double h, bool light, uint32_t border_rgb,
		double caret_x, double caret_w, uint32_t caret_rgb,
		bool draw_glass, double glass_rgb) {
	zmc_searchbox_bg_draw(cr, x, y, w, h, light, border_rgb);
	zmc_searchbox_overlay_draw(cr, x, y, w, h, caret_x, caret_w, caret_rgb,
		draw_glass, glass_rgb);
}

/*
 * zmc_slider_hit_frac — Clamp a horizontal touch X onto [0, 1] along a slider
 * track spanning [track_x, track_x + track_w].
 */
static inline double zmc_slider_hit_frac(double touch_x, double track_x, double track_w) {
	if (track_w <= 0.0) return 0.0;
	double f = (touch_x - track_x) / track_w;
	if (f < 0.0) return 0.0;
	if (f > 1.0) return 1.0;
	return f;
}

/*
 * zmc_slider_track_draw — Shared Metro slider track, accent fill, and sharp
 * vertical bar thumb using global ZRN_SLIDER_* tokens.
 */
static inline void zmc_slider_track_draw(cairo_t *cr, double x, double track_y,
		double w, double frac, uint32_t fill_rgb, bool light, uint32_t thumb_rgb) {
	if (frac < 0.0) frac = 0.0;
	if (frac > 1.0) frac = 1.0;
	double trk = light ? ZRN_SLIDER_TRACK_LIGHT : ZRN_SLIDER_TRACK_DARK;
	cairo_set_source_rgb(cr, trk, trk, trk);
	cairo_rectangle(cr, x, track_y, w, ZRN_SLIDER_TRACK_H);
	cairo_fill(cr);

	double fill_w = w * frac;
	cairo_set_source_rgb(cr,
		((fill_rgb >> 16) & 0xff) / 255.0,
		((fill_rgb >> 8) & 0xff) / 255.0,
		(fill_rgb & 0xff) / 255.0);
	cairo_rectangle(cr, x, track_y, fill_w, ZRN_SLIDER_TRACK_H);
	cairo_fill(cr);

	cairo_set_source_rgb(cr,
		((thumb_rgb >> 16) & 0xff) / 255.0,
		((thumb_rgb >> 8) & 0xff) / 255.0,
		(thumb_rgb & 0xff) / 255.0);
	cairo_rectangle(cr,
		x + fill_w - ZRN_SLIDER_THUMB_W / 2.0,
		track_y - (ZRN_SLIDER_THUMB_H - ZRN_SLIDER_TRACK_H) / 2.0,
		ZRN_SLIDER_THUMB_W, ZRN_SLIDER_THUMB_H);
	cairo_fill(cr);
}

#endif
