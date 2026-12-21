#include "ztmetro_internal.h"
#include "core/zrn_widgets.h"
#include "zt_shade.h"

/*
 * The action centre: pulled down from the status bar, it covers everything
 * above the nav bar. From the top: the status row with its second line, a
 * grid of quick actions four across, CLEAR ALL and COLLAPSE, the
 * notifications, and a bar in the accent colour to push it back up by.
 *
 * Laid out once here, in points from the top of the panel, for drawing and
 * for finding what a finger is on.
 */
#define SHADE_TOP	50	/* where the quick actions start */
#define SHADE_SIDE	4
#define SHADE_GAP	3
/* (SHADE_HANDLE, the bar along its bottom, is with SHADE_MAX_H at the top) */
#define NOTE_HEAD_H	40	/* an app's name above its first notification */
#define NOTE_GROUP_GAP	10	/* and the gap after its last */
#define NOTE_FIRST_Y	16	/* where the list's first line sits in its window */

void shade_tile_rect(struct zt_server *server, int index, double *x, double *y,
		double *w, double *h) {
	*w = (server->width - 2 * SHADE_SIDE - 3 * SHADE_GAP) / 4.0;
	*h = round(*w * 0.66);		/* the quick actions are about 3:2 */
	*x = SHADE_SIDE + (index % 4) * (*w + SHADE_GAP);
	*y = SHADE_TOP + (index / 4) * (*h + SHADE_GAP);
}

static double shade_bright_y(struct zt_server *server) {
	double x, y, w, h;
	shade_tile_rect(server, 4, &x, &y, &w, &h);
	return y + h + 10;
}

#define SHADE_BRIGHT_H	44.0

static double shade_links_y(struct zt_server *server) {
	return shade_bright_y(server) + SHADE_BRIGHT_H + 4;
}

#define SHADE_MEDIA_H 68.0
#define SHADE_MEDIA_Y(server) (shade_links_y(server) + 28.0)

void shade_brightness_at(struct zt_server *server, double x, bool done) {
	double x0 = ZT_MARGIN_SHADE + 24.0;
	double x1 = server->width - ZT_MARGIN_SHADE;
	double f = zmc_slider_hit_frac(x, x0, x1 - x0);
	server->shade_bright_dragging = !done;
	server->shade_bright_frac = (float)f;
	int pct = (int)lround(f * 100.0);
	if (pct < 5) pct = 5;
	int prev = server->shade_brightness;
	if (pct != prev) {
		server->shade_brightness = pct;
		if (pct / ZRN_SLIDER_NOTCH_STEP != prev / ZRN_SLIDER_NOTCH_STEP) {
			hap(server, HAP_TICK, HG_SYSTEM);
		}
		backlight_set(pct);
		backlight_manual();
	}
	if (done) {
		draw_shade(server);
		config_keep("brightness", server->shade_brightness);
	}
	damage(server);
}

static void shade_gpu_rect(struct zt_server *server, float x, float y, float w, float h,
		float r, float g, float b) {
	if (w <= 0.0f || h <= 0.0f || !server->white_tex) return;
	float saved[3] = { server->tint[0], server->tint[1], server->tint[2] };
	server->tint[0] = saved[0] * r;
	server->tint[1] = saved[1] * g;
	server->tint[2] = saved[2] * b;
	float m[16];
	mat_identity(m);
	mat_translate(m, x, y);
	mat_scale(m, w, h);
	quad(server, GL_TEXTURE_2D, server->white_tex, m, 1.0f, false, true, 1.0f, 1.0f);
	memcpy(server->tint, saved, sizeof(saved));
}

void shade_bright_live_draw(struct zt_server *server, float x_off) {
	if (!server->shade_bright_dragging) return;
	bool light = shell_light(server);
	double by = shade_bright_y(server);
	double sx = ZT_MARGIN_SHADE + 24.0;
	double sw = server->width - ZT_MARGIN_SHADE - sx;
	double frac = server->shade_bright_frac;
	if (frac < 0.0) frac = 0.0;
	if (frac > 1.0) frac = 1.0;
	double ty = by + 27.0;
	double bg_l[3] = { ZT_RGB_SURFACE_LOW_LIGHT };
	double bg_d[3] = { ZT_RGB_SURFACE_LOW_DARK };
	const double *bg = light ? bg_l : bg_d;
	float trk = (float)(light ? ZRN_SLIDER_TRACK_LIGHT : ZRN_SLIDER_TRACK_DARK);
	uint32_t fg = shell_fg_color(server);
	shade_gpu_rect(server, x_off + (float)(sx - 6.0), (float)(ty - 8.0),
		(float)(sw + 12.0), 20.0f, (float)bg[0], (float)bg[1], (float)bg[2]);
	shade_gpu_rect(server, x_off + (float)sx, (float)ty,
		(float)sw, (float)ZRN_SLIDER_TRACK_H, trk, trk, trk);
	shade_gpu_rect(server, x_off + (float)sx, (float)ty,
		(float)(sw * frac), (float)ZRN_SLIDER_TRACK_H,
		((server->accent >> 16) & 0xff) / 255.0f,
		((server->accent >> 8) & 0xff) / 255.0f,
		(server->accent & 0xff) / 255.0f);
	shade_gpu_rect(server,
		x_off + (float)(sx + sw * frac - ZRN_SLIDER_THUMB_W / 2.0),
		(float)(ty - (ZRN_SLIDER_THUMB_H - ZRN_SLIDER_TRACK_H) / 2.0),
		(float)ZRN_SLIDER_THUMB_W, (float)ZRN_SLIDER_THUMB_H,
		((fg >> 16) & 0xff) / 255.0f,
		((fg >> 8) & 0xff) / 255.0f,
		(fg & 0xff) / 255.0f);
}

/* What is at (x, y) of the panel: 0..7 a quick action, 8 CLEAR ALL,
 * 9 ALL SETTINGS, 10 the bar along the bottom, 11..13 media buttons,
 * 14 inline brightness slider, 20.. a notification, -1 nothing. */
int shade_hit(struct zt_server *server, double x, double y) {
	for (int i = 0; i < 8; i++) {
		double tx, ty, tw, th;
		shade_tile_rect(server, i, &tx, &ty, &tw, &th);
		if (x >= tx && x < tx + tw && y >= ty && y < ty + th) {
			return i;
		}
	}
	double by = shade_bright_y(server);
	if (y >= by && y < by + SHADE_BRIGHT_H && x >= ZT_MARGIN_SHADE && x < server->width - ZT_MARGIN_SHADE) {
		return 14;
	}
	double links = shade_links_y(server);
	if (y >= links - 8 && y < links + 26) {
		return x < server->width / 2.0 ? 8 : 9;
	}
	if (server->media) {
		double my = SHADE_MEDIA_Y(server);
		if (y >= my && y < my + SHADE_MEDIA_H) {
			double bw = 44.0, bx = (server->width - 10.0) - 8.0 - 3.0 * bw;
			if (x >= bx && x < bx + 3.0 * bw) {
				int k = (int)((x - bx) / bw);
				if (k >= 0 && k <= 2) return 11 + k;
			}
			return -1;
		}
	}
	if (server->orient == 0 && y >= SHADE_MAX_H - SHADE_HANDLE - 14) {
		return 10;	/* (turned, its bar is along its side: see touch_begin) */
	}
	/* a notification: only where the list shows through, and where it has
	 * been scrolled to */
	if (y >= server->note_top && y < server->note_top + server->note_view) {
		double at = y - server->note_top + server->note_scroll;
		for (int k = 0; k < server->n_notes; k++) {
			double from = server->note_ty[k] + (server->note_head[k] ? NOTE_HEAD_H : 0) - 4;
			if (at >= from && at < server->note_ty[k] + server->note_th[k] -
					(server->note_last[k] ? NOTE_GROUP_GAP : 0) - 12) {
				return 20 + server->note_slot[k];
			}
		}
	}
	return -1;
}

/* One quick action, drawn with its top left corner at the origin. */
static void shade_tile_draw(struct zt_server *server, cairo_t *cr, int i, double w, double h) {
	int q = server->quick[i];
	bool light = shell_light(server);
	if (q == Q_NONE) {
		if (light) {
			set_rgb(cr, shell_bg_color(server));	/* an empty place: the panel itself */
		} else {
			cairo_set_source_rgb(cr, ZT_RGB_SHADE_EMPTY_DARK);
		}
		cairo_rectangle(cr, 0, 0, w, h);
		cairo_fill(cr);
		return;
	}
	/* Location has nothing behind it on this phone yet (no service), nor
	 * Bluetooth or the flashlight while their drivers are not there: shown,
	 * faint, and not pretending to switch */
	bool missing = q == Q_LOCATION ||
		(q == Q_FLASHLIGHT && (!TORCH_PATH[0] || access(TORCH_PATH, W_OK) != 0)) ||
		(q == Q_BLUETOOTH && access("/sys/class/bluetooth/hci0", F_OK) != 0);
	bool on = q == Q_WIFI ? server->shade_wifi : q == Q_AIRPLANE ? server->shade_airplane :
		q == Q_DATA ? server->cell_data_on : q == Q_VIBRATE ? server->haptics_enabled :
		q == Q_FLASHLIGHT ? server->shade_torch : q == Q_BLUETOOTH ? server->shade_bt :
		q == Q_ROTATION ? server->rotation_lock : q == Q_BRIGHTNESS;
	/* on: the accent colour; off: themed surface container with crisp 1px border */
	if (on) {
		set_rgb(cr, server->accent);
	} else if (light) {
		cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
	}
	cairo_rectangle(cr, 0, 0, w, h);
	cairo_fill(cr);
	if (!on) {
		if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
		else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
		cairo_set_line_width(cr, 1.0);
		cairo_rectangle(cr, 0.5, 0.5, w - 1.0, h - 1.0);
		cairo_stroke(cr);
	}
	/* glyph in the top left corner, label along the bottom left */
	double ink = light && !on ? 0 : 1;
	cairo_set_source_rgba(cr, ink, ink, ink, missing ? ZT_ALPHA_TILE_MISSING : 1.0);
	if (q == Q_WIFI) {
		draw_wifi(cr, 8, 8 + 17, 17, 3, ink, ink, ink);	/* white glyph on the tile's accent/grey */
	} else if (q == Q_DATA) {
		/* the bars with the data's arrow over them */
		draw_signal(cr, 8, 8 + 17, 22, 14, 5, -1, ink, ink, ink);
		draw_data_arrow(cr, 8, 8, 7, ink, ink, ink);
	} else if (q == Q_VIBRATE) {
		/* a phone standing, and the lines of its shaking either side */
		cairo_set_line_width(cr, 1.6);
		cairo_rectangle(cr, 8 + 6, 8 + 0.8, 8, 16.4);
		cairo_stroke(cr);
		for (int side = 0; side < 2; side++) {
			double x = side ? 8 + 17.5 : 8 + 2.5, d = side ? 3 : -3;
			cairo_move_to(cr, x, 8 + 5);
			cairo_line_to(cr, x, 8 + 13);
			cairo_move_to(cr, x + d, 8 + 7);
			cairo_line_to(cr, x + d, 8 + 11);
			cairo_stroke(cr);
		}
	} else {
		draw_icon(cr, QUICK[q].icon, 8 + 9, 8 + 9, 18);
	}
	char label[32];
	if (q == Q_BRIGHTNESS) {
		snprintf(label, sizeof(label), "BRIGHTNESS %d%%", server->shade_brightness);
	} else {
		snprintf(label, sizeof(label), "%s", QUICK[q].label);
	}
	draw_text(cr, label, FONT_SEMIBOLD, ZT_FONT_SHADE_TILE, 7, h - 15, w - 10, 0, false);
}

/* One place of the action centre's list, drawn with its top left at the
 * origin: the app's name when it is the first of its app, then the
 * notification: its title with the time beside it, and the text under. */
static void note_draw(struct zt_server *server, cairo_t *cr, int slot) {
	int i = server->note_slot[slot];
	double y = 0;
	if (server->note_head[slot]) {
		/* the app: a square in the accent colour with its glyph (its initial
		 * under DotMatrix, where a mask would not come out as dots, and when it
		 * has none), and its name */
		const char *app = server->notes[i].app;
		char initial[2] = { (char)toupper((unsigned char)app[0]), 0 };
		const char *key = dots() ? NULL : note_key(server, app, server->notes[i].who);
		set_rgb(cr, server->accent);
		cairo_rectangle(cr, 14, 0, 28, 28);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		if (key) {
			char icon[80];
			snprintf(icon, sizeof(icon), "@%s", key);
			draw_glyph(server, cr, icon, NULL, 28, 14, 22);
		} else if (!dots() && note_is_ztos(app, server->notes[i].who)) {
			draw_ztos_logo(cr, 28, 14, 20);
		} else if (!dots() && note_glyph(app)) {
			draw_icon(cr, note_glyph(app), 28, 14, 20);
		} else {
			draw_text(cr, initial, FONT_SEMIBOLD, ZT_FONT_SHADE_INITIAL, ZT_MARGIN_SHADE, 0, 28, 28, true);
		}
		if (shell_light(server)) {
			/* the name is on the panel, not the square: the theme's ink (dark
			 * keeps the glyph's white, as it was) */
			set_rgb(cr, shell_fg_color(server));
		}
		draw_text(cr, app, FONT_SEMILIGHT, ZT_FONT_SHADE_APP, 52, -2, server->width - 66, 0, false);
		y = NOTE_HEAD_H;
	}
	time_t today = time(NULL);
	struct tm tm_now, tm_at;
	localtime_r(&today, &tm_now);
	char when[16];
	localtime_r(&server->notes[i].at, &tm_at);
	strftime(when, sizeof(when), tm_at.tm_yday == tm_now.tm_yday &&
		tm_at.tm_year == tm_now.tm_year ? "%H:%M" : "%a", &tm_at);
	bool light = shell_light(server);
	double when_w = text_width(when, FONT_REGULAR, ZT_FONT_SHADE_NOTE_TIME);
	double card_x = ZT_MARGIN_SHADE;
	double card_w = server->width - 2 * ZT_MARGIN_SHADE;
	double body_h = server->notes[i].expanded
		? wrap_text(NULL, server->notes[i].text, FONT_REGULAR, ZT_FONT_SHADE_NOTE_BODY, 0, 0, card_w - 24, false)
		: 19.0;
	double card_h = 21.0 + body_h + 16.0;
	if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
	cairo_rectangle(cr, card_x, y, card_w, card_h);
	cairo_fill(cr);
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, card_x, y, 2.0, card_h);
	cairo_fill(cr);
	set_rgb(cr, shell_fg_color(server));
	draw_text(cr, server->notes[i].title, FONT_SEMIBOLD, ZT_FONT_SHADE_NOTE_TITLE, card_x + 12, y + 7,
		card_w - 24 - when_w - 10, 0, false);
	draw_text(cr, when, FONT_REGULAR, ZT_FONT_SHADE_NOTE_TIME,
		card_x + card_w - 12 - when_w, y + 8, 0, 0, false);
	y += 28;
	if (light) {
		cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_LIGHT);	/* the secondary grey on white */
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_NOTE_TEXT_DARK);
	}
	if (server->notes[i].expanded) {
		/* all of it, on as many lines as it takes */
		wrap_text(cr, server->notes[i].text, FONT_REGULAR, ZT_FONT_SHADE_NOTE_BODY, card_x + 12, y, card_w - 24, false);
	} else {
		draw_text(cr, server->notes[i].text, FONT_REGULAR, ZT_FONT_SHADE_NOTE_BODY, card_x + 12, y,
			card_w - 24, 0, false);
	}
}

/* Where each notification goes in the list, and how tall the list is. */
static void notes_layout(struct zt_server *server) {
	double links = shade_links_y(server), height = shade_panel_h(server);
	server->note_top = links + 30 + (server->media ? SHADE_MEDIA_H + 10.0 : 0.0);
	/* (turned, the sheet's bar is along its side, not under the list) */
	server->note_view = height - (server->orient ? 0 : SHADE_HANDLE) - 4 - server->note_top;
	bool listed[MAX_NOTES] = { false };
	double y = NOTE_FIRST_Y;
	int at = 0;
	for (int first = 0; first < server->n_notes; first++) {
		if (listed[first]) {
			continue;
		}
		const char *app = server->notes[first].app;
		int last = at;
		for (int i = first; i < server->n_notes; i++) {
			if (listed[i] || strcmp(server->notes[i].app, app) != 0) {
				continue;
			}
			listed[i] = true;
			double text_h = 19;
			if (server->notes[i].expanded) {
				text_h = wrap_text(NULL, server->notes[i].text, FONT_REGULAR, ZT_FONT_SHADE_NOTE_BODY, 0, 0,
					server->width - 2 * ZT_MARGIN_SHADE - 24, false);
			}
			server->note_slot[at] = i;
			server->note_head[at] = i == first;
			server->note_last[at] = false;
			server->note_ty[at] = (float)y;
			server->note_th[at] = (float)((i == first ? NOTE_HEAD_H : 0) + 21 + text_h + 24);
			y += server->note_th[at];
			last = at++;
		}
		server->note_last[last] = true;
		server->note_th[last] += NOTE_GROUP_GAP;
		y += NOTE_GROUP_GAP;
	}
	/* the furthest it scrolls: its last line just clear of the window's end */
	server->note_max = server->n_notes ? y - 6 - server->note_view : 0;
	if (server->note_max < 0) {
		server->note_max = 0;
	}
	if (server->note_scroll > server->note_max && server->note_v == 0) {
		server->note_scroll = server->note_max;
	}
}

/* The list's textures, drawn again only when what is on them has changed:
 * a notification came, was opened or shut, all were cleared, or the minute
 * the times on them show has turned over. */
void notes_build(struct zt_server *server) {
	time_t minute = time(NULL) / 60;
	if (!server->notes_dirty && minute == server->notes_built) {
		return;
	}
	server->notes_dirty = false;
	server->notes_built = minute;
	notes_layout(server);
	if (g_dump_dir) {
		return;		/* a render to files has no quads: draw_shade draws them */
	}
	for (int k = 0; k < server->n_notes; k++) {
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, server->width, server->note_th[k], &cr);
		note_draw(server, cr, k);
		zt_buffer_show(server, &server->note_layer[k], buffer, cr, server->width, server->note_th[k]);
	}
	/* places no longer used give their textures back */
	GLuint drop[MAX_NOTES];
	int n_drop = 0;
	for (int k = server->n_notes; k < MAX_NOTES; k++) {
		if (server->note_layer[k].tex) {
			drop[n_drop++] = server->note_layer[k].tex;
			memset(&server->note_layer[k], 0, sizeof(server->note_layer[k]));
		}
	}
	if (n_drop && gl_begin(server)) {
		glDeleteTextures(n_drop, drop);
		gl_end(server);
	}
}

/* the quick actions, each into a texture of its own */
/* What a quick action's tile is drawn from (shade_tile_draw) */
uint64_t shade_tile_sig(struct zt_server *server, int i, double w, double h) {
	int q = server->quick[i];
	bool missing = q == Q_LOCATION ||
		(q == Q_FLASHLIGHT && (!TORCH_PATH[0] || access(TORCH_PATH, W_OK) != 0)) ||
		(q == Q_BLUETOOTH && access("/sys/class/bluetooth/hci0", F_OK) != 0);
	bool on = q == Q_WIFI ? server->shade_wifi : q == Q_AIRPLANE ? server->shade_airplane :
		q == Q_DATA ? server->cell_data_on : q == Q_VIBRATE ? server->haptics_enabled :
		q == Q_FLASHLIGHT ? server->shade_torch : q == Q_BLUETOOTH ? server->shade_bt :
		q == Q_ROTATION ? server->rotation_lock : q == Q_BRIGHTNESS;
	uint64_t s = (uint64_t)q;
	s = s * 31 + (uint64_t)missing;
	s = s * 31 + (uint64_t)on;
	s = s * 31 + (uint64_t)(q == Q_BRIGHTNESS ? server->shade_brightness : 0);
	s = s * 31 + (uint64_t)shell_light(server);
	s = s * 31 + (uint64_t)shell_bg_color(server);
	s = s * 31 + (uint64_t)server->accent;
	s = s * 31 + (uint64_t)dots() * 2 + (uint64_t)retro_on(server);
	s = s * 31 + (uint64_t)(w * 64) * 7 + (uint64_t)(h * 64);
	s = s * 31 + (uint64_t)(server->scale * 1000);
	return s | 1;
}

void draw_shade_tiles(struct zt_server *server) {
	for (int i = 0; i < 8 && !g_dump_dir; i++) {
		double x, y, w, h;
		shade_tile_rect(server, i, &x, &y, &w, &h);
		/* only those changed: all eight painted and uploaded were 7-9 ms
		 * of a pull's first frame (round 10, 2026-11-22) */
		uint64_t sig = shade_tile_sig(server, i, w, h);
		if (server->shade_tile_layer[i].tex && server->shade_tile_sig[i] == sig) {
			continue;
		}
		server->shade_tile_sig[i] = sig;
		cairo_t *tile_cr;
		struct zt_buffer *tile = zt_buffer_create(server, w, h, &tile_cr);
		shade_tile_draw(server, tile_cr, i, w, h);
		zt_buffer_show(server, &server->shade_tile_layer[i], tile, tile_cr, w, h);
	}
}

/* What the shade's panel (one 1440x2800 texture: 23-72 ms to paint and
 * upload) is drawn from, outside its own tiles and notifications' textures. */
uint64_t shade_panel_sig_gen(struct zt_server *server, uint64_t gen) {
	uint64_t s = gen;
	s = s * 31 + (uint64_t)server->accent;
	s = s * 31 + (uint64_t)server->shade_brightness;
	s = s * 31 + (uint64_t)(server->n_notes == 0);
	s = s * 31 + (uint64_t)shell_light(server);
	s = s * 31 + (uint64_t)server->orient;
	s = s * 31 + (uint64_t)server->width * 7 + (uint64_t)server->height;
	s = s * 31 + (uint64_t)(server->media ? 1 : 0) * 3 + (uint64_t)(server->media_playing ? 1 : 0);
	for (const char *p = server->media_title; *p; p++) s = s * 31 + (uint8_t)*p;
	for (const char *p = server->media_artist; *p; p++) s = s * 31 + (uint8_t)*p;
	return s | 1;
}
uint64_t shade_panel_sig(struct zt_server *server) {
	return shade_panel_sig_gen(server, server->status_gen);
}

/* the action centre's top row alone, into the peek layer drawn over the panel */
void shade_row_paint(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, PEEK_H, &cr);
	set_rgb(cr, shell_bg_color(server));
	cairo_paint(cr);
	status_row(server, cr, true, false, true, -1);
	zt_buffer_show(server, &server->peek_layer, buffer, cr, server->width, PEEK_H);
	server->shade_row = true;
	server->peek_sig = shade_panel_sig(server);
}

void draw_shade(struct zt_server *server);
/* the panel drawn whole once nothing moves (shade_row_only) */
int shade_later_fired(void *data) {
	struct zt_server *server = data;
	if (!server->shade_row_only) {
		return 0;
	}
	bool touching = false;
	for (int i = 0; i < MAX_TOUCH; i++) {
		touching |= server->touches[i].used;
	}
	if (shell_in_motion(server) || server->moving || server->shade_open || server->shade_h > 0.1f || touching ||
			server->rot_phase != ROT_IDLE) {
		/* (open, the row over it is right; drawn whole while it is out of
		 * sight: at rest open, the finger pushing it back came in the
		 * middle of the 23-44 ms, 2026-11-22; and never with a finger down,
		 * which may be the next pull's) */
		wl_event_source_timer_update(server->shade_later, ZT_TIMER_SHADE_REFRESH_MS);
		return 0;
	}
	if (server->shade_sig_rest == shade_panel_sig_gen(server, 0) && server->shade_layer.tex && !retro_on(server)) {
		/* only its row out of date: the row over it (peek_layer) stays,
		 * and the panel is not drawn again at all. Drawn whole here, a pull
		 * begun as it ran took 33-112 ms for its first frame (round 9,
		 * 2026-11-22) */
		if (server->shade_sig != shade_panel_sig(server) &&
				(!server->shade_row || server->peek_sig != shade_panel_sig(server))) {
			shade_row_paint(server);
		}
		server->shade_row_only = false;
		return 0;
	}
	draw_shade(server);
	return 0;
}

/* The panel brought up to date: when only its status row has changed,
 * that row alone (shade_row_paint) and the panel whole later, at rest */
void shade_refresh(struct zt_server *server) {
	if (server->shade_sig_rest == shade_panel_sig_gen(server, 0) && server->shade_layer.tex &&
			!retro_on(server) && (shell_in_motion(server) || server->moving || server->shade_row_only ||
			(server->shade_h > 0.1f && !server->shade_open))) {
		shade_row_paint(server);
		server->shade_row_only = true;
		if (!server->shade_later) {
			server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
		}
		if (server->shade_later) wl_event_source_timer_update(server->shade_later, ZT_TIMER_SHADE_LATE_MS);
		return;
	}
	draw_shade(server);
}

void draw_shade(struct zt_server *server) {
	const double height = shade_panel_h(server);
	if (!g_dump_dir && server->shade_layer.tex && !retro_on(server) &&
			(server->shade_open || server->shade_h > 0.1f) &&
			server->shade_sig_rest == shade_panel_sig_gen(server, 0)) {
		/* On screen, with nothing of the panel changed but perhaps its
		 * status row: its tiles and notifications (textures of their own),
		 * and the row alone over it (shade_row_paint); the panel whole once
		 * it is out of sight (shade_later_fired). Painted whole here, any
		 * redraw during a pull was a 23-44 ms frame (2026-11-22) */
		draw_shade_tiles(server);
		notes_build(server);
		if (server->shade_sig != shade_panel_sig(server)) {
			shade_row_paint(server);
			server->shade_row_only = true;
			if (!server->shade_later) {
				server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
			}
			if (server->shade_later) wl_event_source_timer_update(server->shade_later, ZT_TIMER_SHADE_LATE_MS);
		}
		return;
	}
	server->shade_row = false;	/* the panel's own row is as new as any */
	server->shade_sig = shade_panel_sig(server);
	server->shade_sig_rest = shade_panel_sig_gen(server, 0);
	server->shade_row_only = false;
	draw_shade_tiles(server);

	bool light = shell_light(server);
	double links = shade_links_y(server);
	double head_h = links + 26.0;
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, height, &cr);
	set_rgb(cr, shell_bg_color(server));
	cairo_paint(cr);
	/* Stitch WP8 elevated control header (status + quick toggles + brightness + links) */
	if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_LOW_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_LOW_DARK);
	cairo_rectangle(cr, 0, 0, server->width, head_h);
	cairo_fill(cr);
	if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
	cairo_rectangle(cr, 0, head_h - 1.0, server->width, 1.0);
	cairo_fill(cr);
	status_row(server, cr, true, false, true, -1);
	/* rendering to a file has no quads to put them on: draw them in place */
	for (int i = 0; i < 8 && g_dump_dir; i++) {
		double x, y, w, h;
		shade_tile_rect(server, i, &x, &y, &w, &h);
		cairo_save(cr);
		cairo_translate(cr, x, y);
		shade_tile_draw(server, cr, i, w, h);
		cairo_restore(cr);
	}

	/* Inline Metro brightness slider */
	double by = shade_bright_y(server);
	double sx = ZT_MARGIN_SHADE + 24.0;
	double sw = server->width - ZT_MARGIN_SHADE - sx;
	double br = server->shade_brightness < 0 ? 0 : server->shade_brightness > 100 ? 100 : server->shade_brightness;
	set_rgb(cr, shell_fg_color(server));
	cairo_new_path(cr);
	cairo_set_line_width(cr, 1.5);
	cairo_arc(cr, ZT_MARGIN_SHADE + 8, by + 22, 4.5, 0, 2 * M_PI);
	cairo_stroke(cr);
	for (int a = 0; a < 8; a++) {
		double ang = a * M_PI / 4.0;
		cairo_move_to(cr, ZT_MARGIN_SHADE + 8 + cos(ang) * 7.0, by + 22 + sin(ang) * 7.0);
		cairo_line_to(cr, ZT_MARGIN_SHADE + 8 + cos(ang) * 9.0, by + 22 + sin(ang) * 9.0);
	}
	cairo_stroke(cr);
	if (light) cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_NOTE_TEXT_DARK);
	draw_text(cr, "brightness", FONT_REGULAR, ZT_FONT_SHADE_LINK + 1.0, sx, by + 6, 0, 0, false);
	char btxt[16];
	snprintf(btxt, sizeof(btxt), "%d%%", (int)br);
	double bw_t = text_width(btxt, FONT_REGULAR, ZT_FONT_SHADE_LINK + 1.0);
	set_rgb(cr, server->accent);
	draw_text(cr, btxt, FONT_SEMIBOLD, ZT_FONT_SHADE_LINK + 1.0, sx + sw - bw_t, by + 6, 0, 0, false);
	zmc_slider_track_draw(cr, sx, by + 27.0, sw, br / 100.0,
		server->accent, light, shell_fg_color(server));

	set_rgb(cr, shell_fg_color(server));
	draw_icon(cr, "close", ZT_MARGIN_SHADE + 5, links + 7, 10);
	draw_text(cr, "CLEAR ALL", FONT_SEMIBOLD, ZT_FONT_SHADE_LINK, ZT_MARGIN_SHADE + 18, links, 0, 0, false);
	double settings_w = text_width("ALL SETTINGS", FONT_SEMIBOLD, ZT_FONT_SHADE_LINK);
	draw_text(cr, "ALL SETTINGS", FONT_SEMIBOLD, ZT_FONT_SHADE_LINK,
		server->width - ZT_MARGIN_SHADE - settings_w, links, 0, 0, false);
	draw_icon(cr, "gear", server->width - ZT_MARGIN_SHADE - settings_w - 12, links + 7, 12);

	if (server->media) {
		draw_media_card(server, cr, 10.0, SHADE_MEDIA_Y(server), server->width - 20.0, SHADE_MEDIA_H, false);
	}

	/* Compute layout (server->note_top) BEFORE drawing empty state so
	 * "No notifications" never overlaps the header on first render. */
	notes_build(server);
	if (server->n_notes == 0) {
		set_rgb(cr, shell_fg_color(server));
		draw_text(cr, "No notifications", FONT_LIGHT, ZT_FONT_SHADE_EMPTY,
			ZT_MARGIN_SHADE, server->note_top + 14.0, 0, 0, false);
	}
	if (g_dump_dir) {
		cairo_save(cr);
		cairo_rectangle(cr, 0, server->note_top, server->width, server->note_view);
		cairo_clip(cr);
		for (int k = 0; k < server->n_notes; k++) {
			cairo_save(cr);
			cairo_translate(cr, 0, server->note_top + server->note_ty[k] - server->note_scroll);
			note_draw(server, cr, k);
			cairo_restore(cr);
		}
		cairo_restore(cr);
	}

	/* the bar it is pushed back up by */
	if (server->orient == 0) {
		set_rgb(cr, server->accent);
		cairo_rectangle(cr, 0, height - SHADE_HANDLE, server->width, SHADE_HANDLE);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		cairo_rectangle(cr, server->width / 2.0 - 14, height - SHADE_HANDLE / 2.0 - 1.5, 28, 3);
		cairo_fill(cr);
	}

	zt_buffer_show(server, &server->shade_layer, buffer, cr, server->width, height);
	if (server->orient != 0 && !g_dump_dir) {
		/* turned: the bar runs down the sheet's moving side, a picture of
		 * its own (shade_sheet_draw) */
		cairo_t *hc;
		struct zt_buffer *hb = zt_buffer_create(server, SHADE_HANDLE, height, &hc);
		set_rgb(hc, server->accent);
		cairo_paint(hc);
		cairo_set_source_rgb(hc, 1, 1, 1);
		cairo_rectangle(hc, SHADE_HANDLE / 2.0 - 1.5, height / 2.0 - 14, 3, 28);
		cairo_fill(hc);
		zt_buffer_show(server, &server->shade_vhandle, hb, hc, SHADE_HANDLE, height);
	}
}

void shade_set_open(struct zt_server *server, bool open) {
	animate(server, &server->shade_h, open ? (float)SHADE_MAX_H : 0.0f, SHADE_MS, 0, false);
	server->shade_open = open;
}

