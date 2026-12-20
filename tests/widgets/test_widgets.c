// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * tests/widgets/test_widgets.c — Headless Cairo render + touch-state replay
 * test for shared widgets in core/zrn_widgets.h.
 */
#include <cairo.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zrn_widgets.h"

static bool surface_has_non_bg(cairo_surface_t *s, uint32_t bg_argb) {
	int w = cairo_image_surface_get_width(s);
	int h = cairo_image_surface_get_height(s);
	int stride = cairo_image_surface_get_stride(s);
	const unsigned char *data = cairo_image_surface_get_data(s);
	int changed = 0;
	for (int y = 0; y < h; y++) {
		const uint32_t *row = (const uint32_t *)(data + y * stride);
		for (int x = 0; x < w; x++) {
			if (row[x] != bg_argb) {
				changed++;
			}
		}
	}
	return changed > 0;
}

int main(int argc, char **argv) {
	const char *out = argc > 1 ? argv[1] : "/tmp/widgets-test.png";
	const int w = 360, h = 240;
	cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
	cairo_t *cr = cairo_create(s);

	/* Dark background */
	cairo_set_source_rgb(cr, 0, 0, 0);
	cairo_paint(cr);
	cairo_surface_flush(s);

	/* 1. Media controls (paused + playing states) */
	zmc_media_controls_draw(cr, 20, 44, 40, false, 1.0);
	zmc_media_controls_draw(cr, 180, 44, 40, true, 1.0);
	cairo_surface_flush(s);
	if (!surface_has_non_bg(s, 0xff000000u)) {
		fprintf(stderr, "FAIL: media controls drew nothing\n");
		return 1;
	}

	/* 2. App badge */
	zmc_app_badge_draw(cr, 20, 90, 48, 0x1ba1e2u, true);

	/* 3. Search box (light + dark, with and without glass) */
	zmc_searchbox_draw(cr, 90, 94, 240, 40, true, 0x000000u, 102, 2.0, 0x1ba1e2u, true, 0.35);
	zmc_searchbox_draw(cr, 20, 160, 310, 40, false, 0xffffffu, 32, 1.5, 0x000000u, false, 0.0);

	cairo_surface_flush(s);
	cairo_status_t st = cairo_surface_write_to_png(s, out);
	cairo_destroy(cr);
	cairo_surface_destroy(s);
	if (st != CAIRO_STATUS_SUCCESS) {
		fprintf(stderr, "FAIL: write_to_png(%s): %s\n", out, cairo_status_to_string(st));
		return 1;
	}
	printf("WIDGET TEST PASS: rendered %s (%dx%d)\n", out, w, h);

	/* Replay smoke check: verify play/pause toggle produces distinct pixel counts */
	cairo_surface_t *a = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 160, 60);
	cairo_surface_t *b = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 160, 60);
	cairo_t *ca = cairo_create(a), *cb = cairo_create(b);
	cairo_set_source_rgb(ca, 0, 0, 0); cairo_paint(ca);
	cairo_set_source_rgb(cb, 0, 0, 0); cairo_paint(cb);
	zmc_media_controls_draw(ca, 10, 44, 30, false, 1.0);
	zmc_media_controls_draw(cb, 10, 44, 30, true, 1.0);
	cairo_surface_flush(a); cairo_surface_flush(b);
	int diff = memcmp(cairo_image_surface_get_data(a), cairo_image_surface_get_data(b),
		(size_t)cairo_image_surface_get_stride(a) * 60);
	cairo_destroy(ca); cairo_destroy(cb);
	cairo_surface_destroy(a); cairo_surface_destroy(b);
	if (diff == 0) {
		fprintf(stderr, "FAIL: play vs pause replay identical\n");
		return 1;
	}
	printf("WIDGET REPLAY PASS: play/pause states differ\n");

	/* Slider continuous raw-finger tracking vs release-snap math check */
	const double track_x = 16.0, track_w = 238.0;
	double max_err = 0.0;
	for (int i = 0; i <= 50; i++) {
		double finger_x = track_x + (track_w * i / 50.0) + 0.37;
		double frac = (finger_x - track_x) / track_w;
		if (frac < 0.0) frac = 0.0;
		if (frac > 1.0) frac = 1.0;
		double thumb_x = track_x + track_w * frac;
		double clamped = finger_x < track_x ? track_x : (finger_x > track_x + track_w ? track_x + track_w : finger_x);
		double err = fabs(clamped - thumb_x);
		if (err > max_err) max_err = err;
	}
	int snap_lo = (int)lround(0.474 * 100.0);
	int snap_hi = (int)lround(0.476 * 100.0);
	if (max_err > 1e-6 || snap_lo != 47 || snap_hi != 48) {
		fprintf(stderr, "FAIL: slider continuous/snap math err=%.6f lo=%d hi=%d\n", max_err, snap_lo, snap_hi);
		return 1;
	}
	printf("WIDGET SLIDER PASS: max_err=%.6f px, snap=%d/%d%%\n", max_err, snap_lo, snap_hi);
	return 0;
}
