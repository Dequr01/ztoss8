#include "ztmetro_internal.h"
#include "zt_lockscreen.h"
#include "core/zrn_widgets.h"

/* The apps with notifications waiting, newest first, and how many each has:
 * the lock screen's row of marks. Returns how many apps (at most cap). */
static int note_apps(struct zt_server *server, const char **names, int *counts, int cap) {
	int n = 0;
	for (int i = 0; i < server->n_notes; i++) {
		const char *app = server->notes[i].app[0] ? server->notes[i].app : "System";
		int k = 0;
		while (k < n && strcmp(names[k], app) != 0) k++;
		if (k < n) {
			counts[k]++;
		} else if (n < cap) {
			names[n] = app;
			counts[n++] = 1;
		}
	}
	return n;
}

/* the Metro lock screen's glyph for an app, by what kind of app it is;
 * NULL: none fits (its initial is drawn instead) */
const char *note_glyph(const char *app) {
	static const struct { const char *word, *icon; } KINDS[] = {
		{ "whatsapp", "message" }, { "message", "message" }, { "chat", "message" }, { "sms", "message" },
		{ "telegram", "message" }, { "signal", "message" }, { "phone", "phone" }, { "call", "phone" },
		{ "mail", "mail" }, { "music", "music" }, { "calendar", "calendar" }, { "alarm", "calendar" },
		{ "camera", "camera" }, { "photo", "photo" }, { "gallery", "photo" }, { "store", "store" },
		{ "browser", "globe" }, { "web", "globe" }, { "people", "people" }, { "contact", "people" },
		{ "map", "map" }, { "terminal", "terminal" }, { "setting", "gear" }, { "system", "gear" },
	};
	for (size_t i = 0; i < sizeof(KINDS) / sizeof(KINDS[0]); i++) {
		if (strcasestr(app, KINDS[i].word)) return KINDS[i].icon;
	}
	return NULL;
}

/* The two-shard ztMETRO mark (assets/logo/ztmetro-logo.svg, viewBox
 * 73.65 x 68.49), filled in the current source colour, centred on (cx,cy) and
 * s points wide. The same polygons the nav bar's centre and the unlock splash
 * draw; no SVG is parsed at draw time. */
void draw_ztos_logo(cairo_t *cr, double cx, double cy, double s) {
	cairo_save(cr);
	cairo_translate(cr, cx - s / 2.0, cy - (68.49 * s / 73.65) / 2.0);
	cairo_scale(cr, s / 73.65, s / 73.65);
	cairo_move_to(cr, 46.47, 10.87); cairo_line_to(cr, 0, 18.23); cairo_line_to(cr, 0, 65.35); cairo_close_path(cr); cairo_fill(cr);
	cairo_move_to(cr, 73.65, 68.49); cairo_line_to(cr, 23.23, 61.63); cairo_line_to(cr, 73.64, 0); cairo_close_path(cr); cairo_fill(cr);
	cairo_restore(cr);
}

/* A notification from ztOS itself, not a Waydroid or desktop app: it brings no
 * icon of its own and its name is the shell's. These show the ztMETRO mark in
 * place of a generic glyph or an initial. `who` is what the sender said (empty
 * for the shell's own notes); a real sender id means an app, so not ztOS. */
bool note_is_ztos(const char *app, const char *who) {
	if (who && who[0] && strcasecmp(who, "ztos") != 0 &&
			strcasecmp(who, "system") != 0 && strcasecmp(who, "ztmetro") != 0) {
		return false;
	}
	return app[0] == 0 || strcasecmp(app, "System") == 0 ||
		strncasecmp(app, "ztOS", 4) == 0 || strncasecmp(app, "ztMETRO", 7) == 0;
}

/* A glyph that says nothing about the app: the initial or a kind is better. */
static bool note_key_usable(struct zt_server *server, const char *key) {
	return key[0] && strcmp(key, "-") != 0 && strcmp(key, "applications-other") != 0 &&
		glyph_get(server, key);
}

/* The glyph ztapps made for a notification's app, or NULL. `who` is what the
 * sender said: "waydroid.<package>" from Android, a desktop entry's id, an
 * icon's name or file, or nothing; then the app's name is all there is. Looked
 * for at each drawing, as the app list can come after the notification. */
const char *note_key(struct zt_server *server, const char *app, const char *who) {
	char id[96];
	const char *base = strrchr(who, '/');
	snprintf(id, sizeof(id), "%s", base ? base + 1 : who);
	size_t len = strlen(id);
	if (len > 8 && strcmp(id + len - 8, ".desktop") == 0) {
		id[len - 8] = 0;
	}
	const char *package = strncmp(id, "waydroid.", 9) == 0 ? id + 9 : id;
	if (package[0]) {
		char launch[120];
		snprintf(launch, sizeof(launch), " launch %s ", package);
		for (int i = 0; i < server->n_items; i++) {
			const struct app_item *it = &server->items[i];
			if (it->header || !note_key_usable(server, it->key)) {
				continue;
			}
			const char *file = strrchr(it->desktop_path, '/');
			file = file ? file + 1 : it->desktop_path;
			size_t n = strlen(package);
			if (strstr(it->command, launch) ||
					(strncasecmp(file, package, n) == 0 && strcmp(file + n, ".desktop") == 0)) {
				return it->key;
			}
		}
		/* not in the app list (Waydroid's own launchers are kept out of it);
		 * ztapps still makes their glyphs, by the icon file's name */
		static char key[128];
		static const char *const FORMS[] = { "%s.png", "ztos-android-%s.png", "ztos-android-%s", "%s" };
		for (size_t i = 0; i < sizeof(FORMS) / sizeof(FORMS[0]); i++) {
			snprintf(key, sizeof(key), FORMS[i], package);
			if (note_key_usable(server, key)) {
				return key;
			}
		}
	}
	/* by name: its own first, then the one the phone runs in Waydroid */
	static const char SUFFIX[] = " (Waydroid)";
	for (int pass = 0; pass < 2 && app[0]; pass++) {
		for (int i = 0; i < server->n_items; i++) {
			const struct app_item *it = &server->items[i];
			if (it->header || !note_key_usable(server, it->key)) {
				continue;
			}
			size_t n = strlen(app);
			if (pass == 0 ? strcasecmp(it->name, app) == 0 :
					strncasecmp(it->name, app, n) == 0 && strcmp(it->name + n, SUFFIX) == 0) {
				return it->key;
			}
		}
	}
	return NULL;
}

/* What the sender said of the newest notification of the app called `app`. */
static const char *note_who(struct zt_server *server, const char *app) {
	for (int i = 0; i < server->n_notes; i++) {
		if (strcmp(server->notes[i].app[0] ? server->notes[i].app : "System", app) == 0) {
			return server->notes[i].who;
		}
	}
	return "";
}

/* The DotMatrix style's lock screen: dots on black, the clock in the middle
 * with the status icons over it and the waiting apps under the date. */
static void retro_paint_lock(struct zt_server *server, cairo_t *cr) {
	struct dm_screen field;
	uint8_t *buf;
	if (!retro_strip(server, server->height, &field, &buf)) {
		return;
	}
	retro_feed(server);
	const char *names[DM_LOCK_APPS];
	int counts[DM_LOCK_APPS];
	int n = note_apps(server, names, counts, DM_LOCK_APPS);
	struct dm_lock_app apps[DM_LOCK_APPS];
	for (int i = 0; i < n; i++) {
		apps[i].name = names[i];
		apps[i].count = counts[i];
	}
	struct dm_grid g;
	dm_grid_init(&g, &field, buf);
	struct dm_config cfg;
	dm_launcher_get_config(server->dm, &cfg);
	dm_chrome_lock(&g, &server->dm_st, wall_ms(), cfg.h24, apps, n);
	dm_cairo_paint(cr, &g, server->dm_palette, server->dm_amoled ? 0 : 0.09f, 0.7f);
	free(buf);
	dm_screen_finish(&field);
}

/* The Metro lock's clock block (time, day, date) is drawn low on the screen,
 * where Windows Phone has it. With notifications waiting it is raised by
 * LOCK_LIFT, so the row of marks under the date clears the bottom edge by the
 * nav bar's height and a little over: the row ends 43 points under the date
 * at rest, and NAV_H + 16 is the room wanted below it. */
#define LOCK_CLOCK_H 220.0
#define LOCK_NOTE_H 80.0

/* Shared Metro Now Playing card (Prev / Play-Pause / Next) used by both
 * Action Center and Lock Screen. */
void draw_media_card(struct zt_server *server, cairo_t *cr, double x, double y,
		double w, double h, bool glass) {
	bool light = !glass && shell_light(server);
	double ink = light ? 0.0 : 1.0;
	double grey = light ? 0.38 : 0.68;
	if (glass) {
		cairo_set_source_rgba(cr, 0.04, 0.05, 0.06, 0.85);
	} else if (light) {
		cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
	}
	cairo_rectangle(cr, x, y, w, h);
	cairo_fill(cr);
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, x, y, 2.0, h);
	cairo_fill(cr);

	double bw = 44.0, bx = x + w - 8.0 - 3.0 * bw, cy = y + (h - 4.0) / 2.0;
	double tw = bx - (x + 14.0) - 8.0;
	if (tw < 40.0) tw = 40.0;
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_text(cr, server->media_title[0] ? server->media_title : "Now Playing",
		FONT_SEMIBOLD, ZT_FONT_MEDIA_TITLE, x + 14.0, y + 11.0, tw, 0, false);
	cairo_set_source_rgb(cr, grey, grey, grey);
	draw_text(cr, server->media_artist[0] ? server->media_artist : "Media",
		FONT_REGULAR, ZT_FONT_MEDIA_ARTIST, x + 14.0, y + 33.0, tw, 0, false);

	/* Circular 2pt-bordered WP8 transport controls (hitboxes match bw=44) */
	double r = 16.0;
	for (int k = 0; k < 3; k++) {
		double cx = bx + bw * k + bw / 2.0;
		cairo_new_path(cr);
		if (k == 1) {
			set_rgb(cr, server->accent);
			cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
			cairo_fill(cr);
			cairo_new_path(cr);
		}
		cairo_set_source_rgb(cr, ink, ink, ink);
		cairo_set_line_width(cr, 1.8);
		cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
		cairo_stroke(cr);
		double gink = (k == 1) ? 1.0 : ink;
		cairo_set_source_rgb(cr, gink, gink, gink);
		if (k == 1 && server->media_playing) {
			cairo_rectangle(cr, cx - 4.5, cy - 6, 3.2, 12);
			cairo_rectangle(cr, cx + 1.3, cy - 6, 3.2, 12);
			cairo_fill(cr);
		} else if (k == 1) {
			cairo_move_to(cr, cx - 4, cy - 6.5);
			cairo_line_to(cr, cx + 6, cy);
			cairo_line_to(cr, cx - 4, cy + 6.5);
			cairo_close_path(cr);
			cairo_fill(cr);
		} else {
			double d = k == 0 ? -1.0 : 1.0;
			cairo_move_to(cr, cx - d * 5, cy - 5.5);
			cairo_line_to(cr, cx + d * 3, cy);
			cairo_line_to(cr, cx - d * 5, cy + 5.5);
			cairo_close_path(cr);
			cairo_rectangle(cr, cx + d * 3 - (d > 0 ? 0 : 2), cy - 5.5, 2, 11);
			cairo_fill(cr);
		}
	}
	/* Flat 2pt bottom progress track */
	if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
	cairo_rectangle(cr, x + 2.0, y + h - 2.0, w - 2.0, 2.0);
	cairo_fill(cr);
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, x + 2.0, y + h - 2.0, (w - 2.0) * (server->media_playing ? 0.42 : 0.15), 2.0);
	cairo_fill(cr);
}

static void draw_lock_clock(struct zt_server *server) {
	double y0 = LOCK_CLOCK_Y(server);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, LOCK_CLOCK_H, &cr);
	cairo_translate(cr, 0, -y0);	/* drawn in screen coordinates, at rest (low) */
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	char line[64];
	cairo_set_source_rgb(cr, 1, 1, 1);
	strftime(line, sizeof(line), "%H:%M", &tm);
	draw_text(cr, line, FONT_LIGHT, ZT_FONT_LOCK_CLOCK, 16, server->height - 268, 0, 0, false);
	strftime(line, sizeof(line), "%A", &tm);
	draw_text(cr, line, FONT_SEMILIGHT, ZT_FONT_LOCK_DATE, 20, server->height - 156, 0, 0, false);
	strftime(line, sizeof(line), "%B %-d", &tm);
	draw_text(cr, line, FONT_SEMILIGHT, ZT_FONT_LOCK_DATE, 20, server->height - 120, 0, 0, false);
	zt_buffer_show(server, &server->lock_clock_layer, buffer, cr, server->width, LOCK_CLOCK_H);
}

/* The row of each app's glyph (or initial) with its count, as Windows Phone's,
 * at its place under the raised date. With no notifications the last row
 * stays as it was, to fade out. */
static void draw_lock_notes(struct zt_server *server) {
	const char *names[5];
	int counts[5];
	int n = note_apps(server, names, counts, 5);
	if (n == 0 && server->lock_note_layer.tex) {
		return;
	}
	double y0 = LOCK_NOTE_Y(server);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, LOCK_NOTE_H, &cr);
	cairo_translate(cr, 0, -y0);
	char line[64];
	double x = 22, cy = server->height - 120 - LOCK_LIFT + 30 + 34;
	for (int i = 0; i < n; i++) {
		const char *key = note_key(server, names[i], note_who(server, names[i]));
		const char *glyph = note_glyph(names[i]);
		cairo_set_source_rgb(cr, 1, 1, 1);
		if (key) {
			char icon[80];
			snprintf(icon, sizeof(icon), "@%s", key);
			draw_glyph(server, cr, icon, NULL, x + 13, cy, 26);
		} else if (note_is_ztos(names[i], note_who(server, names[i]))) {
			draw_ztos_logo(cr, x + 13, cy, 24);
		} else if (glyph) {
			draw_icon(cr, glyph, x + 13, cy, 26);
		} else {
			char initial[2] = { (char)toupper((unsigned char)names[i][0]), 0 };
			cairo_set_line_width(cr, 1.5);
			cairo_rectangle(cr, x + 1, cy - 12, 24, 24);
			cairo_stroke(cr);
			draw_text(cr, initial, FONT_SEMIBOLD, ZT_FONT_LOCK_INITIAL, x + 1, cy - 12, 24, 24, true);
		}
		snprintf(line, sizeof(line), "%d", counts[i]);
		draw_text(cr, line, FONT_SEMILIGHT, ZT_FONT_LOCK_COUNT, x + 32, cy - 15, 0, 0, false);
		x += 32 + text_width(line, FONT_SEMILIGHT, ZT_FONT_LOCK_COUNT) + 22;
	}
	zt_buffer_show(server, &server->lock_note_layer, buffer, cr, server->width, LOCK_NOTE_H);
}

// moved to zt_notifications.h

void draw_lock_media(struct zt_server *server) {
	if (server->width == 0 || g_dump_dir) {
		return;
	}
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, LOCK_MEDIA_H, &cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgba(cr, 0, 0, 0, 0);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	if (server->media) {
		draw_media_card(server, cr, ZT_MARGIN_LOCK_MEDIA, 0.0,
			server->width - 2 * ZT_MARGIN_LOCK_MEDIA, LOCK_MEDIA_H, true);
	}
	zt_buffer_show(server, &server->lock_media_layer, buffer, cr, server->width, LOCK_MEDIA_H);
}

/* Raise the clock block (and show the row) while any notification waits, and
 * lower it again with the last gone: eased out over 300 ms when the lock
 * screen is in view and `animated`, else at once. */
static void lock_lift_sync(struct zt_server *server, bool animated) {
	const char *names[5];
	int counts[5];
	float to = note_apps(server, names, counts, 5) > 0 ? 1.0f : 0.0f;
	if (anim_target(server, &server->lock_lift) == to) {
		return;
	}
	if (animated && server->screen_on && server->locked && server->lock_y > -1.0f) {
		animate_wplog(server, &server->lock_lift, to, ZT_ANIM_LOCK_LIFT_MS, 0, 8.0f);
	} else {
		server->lock_lift = to;
		if (animating(server, &server->lock_lift)) {
			animate(server, &server->lock_lift, to, ZT_ANIM_SNAP_MS, 0, true);
		}
	}
}

/* The notifications changed (one arrived, or they were cleared). */
void lock_notes_changed(struct zt_server *server) {
	if (server->width == 0 || retro_on(server) || !server->lock_layer.tex) {
		return;
	}
	draw_lock_notes(server);
	lock_lift_sync(server, true);
	damage(server);
}

/* the Metro lock's status row, in the ink the wallpaper chose */
static void draw_lock_status(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, STATUS_H, &cr);
	status_row(server, cr, false, false, false, server->lock_status_ink);
	zt_buffer_show(server, &server->lock_status_layer, buffer, cr, server->width, STATUS_H);
}

/* the lock's status row changed: under DotMatrix the lock is one picture */
void lock_status_redraw(struct zt_server *server) {
	if (retro_on(server)) {
		draw_lock(server);
	} else {
		draw_lock_status(server);
	}
}

void draw_lock(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, server->height, &cr);
	if (retro_on(server)) {
		cairo_set_source_rgb(cr, 0, 0, 0);
		cairo_paint(cr);
		retro_paint_lock(server, cr);
		zt_buffer_show(server, &server->lock_layer, buffer, cr, server->width, server->height);
		return;
	}
	double r = ((server->accent >> 16) & 0xff) / 255.0, g = ((server->accent >> 8) & 0xff) / 255.0,
		b = (server->accent & 0xff) / 255.0;
	cairo_pattern_t *fade = cairo_pattern_create_linear(0, 0, 0, server->height);
	cairo_pattern_add_color_stop_rgb(fade, 0.0, 0, 0, 0);
	cairo_pattern_add_color_stop_rgb(fade, 0.25, 0, 0, 0);
	cairo_pattern_add_color_stop_rgb(fade, 1.0, r * 0.5, g * 0.5, b * 0.5);
	cairo_set_source(cr, fade);
	cairo_paint(cr);
	cairo_pattern_destroy(fade);
	if (server->lock_wall) {
		/* the photo, and a shade rising from the bottom for the clock */
		cairo_save(cr);
		cairo_scale(cr, 1.0 / server->scale, 1.0 / server->scale);
		cairo_set_source_surface(cr, server->lock_wall, 0, 0);
		cairo_paint(cr);
		cairo_restore(cr);
		cairo_pattern_t *shade = cairo_pattern_create_linear(0, 0, 0, server->height);
		cairo_pattern_add_color_stop_rgba(shade, 0.0, 0.04, 0.05, 0.06, 0.34);
		cairo_pattern_add_color_stop_rgba(shade, 0.16, 0.0, 0.0, 0.0, 0.0);
		cairo_pattern_add_color_stop_rgba(shade, 0.50, 0.04, 0.05, 0.06, 0.18);
		cairo_pattern_add_color_stop_rgba(shade, 0.80, 0.04, 0.05, 0.06, 0.55);
		cairo_pattern_add_color_stop_rgba(shade, 1.0, 0.04, 0.05, 0.06, 0.82);
		cairo_set_source(cr, shade);
		cairo_paint(cr);
		cairo_pattern_destroy(shade);
	}
	/* over the wallpaper/accent: white by default, or the ink the wallpaper's
	 * brightness chose (lock_status_ink; -1 until computed falls back to white) */
	if (g_dump_name && !strcmp(g_dump_name, "raw-lock")) g_dump_name = "lock-bg";
	zt_buffer_show(server, &server->lock_layer, buffer, cr, server->width, server->height);
	/* the status row is a layer of its own over the photo: a signal bar
	 * stepping or an icon coming in redraws that strip, not the whole
	 * screen (a full lock redraw every 320 ms stuttered the boot drop) */
	if (g_dump_name && !strcmp(g_dump_name, "lock-bg")) g_dump_name = "lock-status";
	draw_lock_status(server);
	/* the clock block and the notification row are layers of their own, so
	 * that a notification arriving moves them without redrawing the photo */
	if (g_dump_name && !strcmp(g_dump_name, "lock-status")) g_dump_name = "lock-clock";
	draw_lock_clock(server);
	if (g_dump_name && !strcmp(g_dump_name, "lock-clock")) g_dump_name = "lock-notes";
	draw_lock_notes(server);
	if (g_dump_name && !strcmp(g_dump_name, "lock-notes")) g_dump_name = "lock-media";
	draw_lock_media(server);
	if (g_dump_name && !strcmp(g_dump_name, "lock-media")) g_dump_name = "raw-lock";
	lock_lift_sync(server, false);
}

const char *lock_state_name(enum zt_lock_state s) {
	switch (s) {
	case LOCK_LOCKED_IDLE: return "LOCKED_IDLE";
	case LOCK_DRAGGING:    return "DRAGGING";
	case LOCK_SNAP_UP:     return "SNAP_UP";
	case LOCK_KEYPAD:      return "KEYPAD";
	case LOCK_SNAP_DOWN:   return "SNAP_DOWN";
	case LOCK_UNLOCKING:   return "UNLOCKING";
	}
	return "UNKNOWN";
}

float lock_keypad_y(struct zt_server *server) {
	return server->height > 0 ? -(float)(server->height - pc_split_y(server)) : 0.0f;
}

bool lock_keypad_under(struct zt_server *server) {
	if (!server->locked || retro_on(server)) return false;
	return server->lock_state == LOCK_KEYPAD ||
		((pc_needed(server) || server->pc_layer.tex) && server->lock_y < -0.5f &&
		 server->pc_required);
}

void lock_pc_idle_arm(struct zt_server *server) {
	if (!server->pc_idle_timer) return;
	wl_event_source_timer_update(server->pc_idle_timer,
		server->lock_state == LOCK_KEYPAD ? ZT_TIMER_PC_IDLE_MS : 0);
}

int lock_pc_idle_fired(void *data) {
	struct zt_server *server = data;
	if (server->locked && server->lock_state == LOCK_KEYPAD && !retro_on(server)) {
		wlr_log(WLR_INFO, "lock: keypad idle timeout -> snap down");
		lock_snap_down(server);
	}
	return 0;
}

void lock_enter_idle(struct zt_server *server) {
	anim_stop(server, &server->lock_y);
	server->lock_y = 0.0f;
	server->lock_drag_start_y = 0.0f;
	server->lock_state = LOCK_LOCKED_IDLE;
	pc_pad_reset(server);
	damage(server);
}

void lock_boot_drop(struct zt_server *server) {
	anim_stop(server, &server->lock_y);
	server->lock_state = LOCK_SNAP_DOWN;
	animate(server, &server->lock_y, 0.0f, ZT_ANIM_BOOT_UNLOCK_MS, 2200, false);
}

void lock_drag_begin(struct zt_server *server, struct touch_point *p, double py) {
	anim_stop(server, &server->lock_y);
	server->lock_drag_start_y = server->lock_y;
	server->lock_state = LOCK_DRAGGING;
	p->ly = py;
	p->vy = 0.0f;
	p->down_ms = now_ms();
	p->t_last = p->down_ms;
	pc_status_refresh(server);
}

void lock_drag_move(struct zt_server *server, struct touch_point *p, double py, uint32_t time) {
	if (server->lock_state != LOCK_DRAGGING) return;
	int32_t dt = (int32_t)(time - p->t_last);
	if (dt > 0) {
		float keep = dt > 50 ? 0.0f : 0.45f;
		p->vy = p->vy * keep + (float)(py - p->ly) / (float)dt * (1.0f - keep);
		p->ly = py;
		p->t_last = time;
	}
	float target = server->lock_drag_start_y + (float)(py - p->py0);
	float min_y = (server->pc_required || pc_needed(server)) ? lock_keypad_y(server) : -(float)server->height;
	if (target < min_y) target = min_y;
	if (target > 0.0f) target = 0.0f;
	server->lock_y = target;
	damage(server);
}

void lock_drag_end(struct zt_server *server, struct touch_point *p, bool cancelled) {
	if (!server->locked || server->lock_state != LOCK_DRAGGING) return;
	bool need_pc = server->pc_required || pc_needed(server);
	float dest = need_pc ? lock_keypad_y(server) : -(float)server->height;
	float travel = -dest;
	bool past = server->lock_y < -travel / ZT_LOCK_THRESHOLD_FRAC;
	float flick_vy = p->vy;
	if (p->moved) {
		int32_t total_dt = (int32_t)(now_ms() - p->down_ms);
		if (total_dt > 0 && total_dt <= ZT_LOCK_FLICK_MAX_MS) {
			float avg_vy = (server->lock_y - server->lock_drag_start_y) / (float)total_dt;
			if (avg_vy < flick_vy) flick_vy = avg_vy;
		}
	}
	bool flick = flick_vy < -ZT_LOCK_FLICK_VY && server->lock_y < -ZT_LOCK_FLICK_MIN_PX;
	anim_stop(server, &server->lock_y);
	if (!cancelled && (past || flick)) {
		server->lock_state = LOCK_SNAP_UP;
		animate(server, &server->lock_y, dest, ZT_ANIM_LOCK_SNAP_MS, 0, false);
	} else if (!p->moved && server->lock_drag_start_y > -1.0f) {
		/* a tap at rest: brief upward hint and smooth return */
		server->lock_y = -ZT_LOCK_TAP_NUDGE_PX;
		server->lock_state = LOCK_SNAP_DOWN;
		animate(server, &server->lock_y, 0.0f, ZT_ANIM_LOCK_RETURN_MS, 0, false);
	} else {
		server->lock_state = LOCK_SNAP_DOWN;
		animate(server, &server->lock_y, 0.0f, ZT_ANIM_LOCK_SNAP_MS, 0, false);
	}
	damage(server);
}

void lock_enter_keypad(struct zt_server *server) {
	bool was_keypad = server->lock_state == LOCK_KEYPAD;
	anim_stop(server, &server->lock_y);
	server->lock_y = lock_keypad_y(server);
	server->lock_state = LOCK_KEYPAD;
	server->pc_pad = true;
	server->pc_slide = 1.0f;
	if (!was_keypad) {
		explicit_bzero(server->pc_typed, sizeof(server->pc_typed));
		server->pc_note[0] = 0;
		server->pc_pressed = -1;
	}
	draw_pc(server);
	pc_status_refresh(server);
	lock_pc_idle_arm(server);
	damage(server);
	wlr_log(WLR_INFO, "passcode: pad up (strip off top)");
}

void lock_snap_down(struct zt_server *server) {
	pc_pad_reset(server);
	anim_stop(server, &server->lock_y);
	server->lock_state = LOCK_SNAP_DOWN;
	animate(server, &server->lock_y, 0.0f, ZT_ANIM_LOCK_SNAP_MS, 0, false);
	damage(server);
}

void lock_enter_unlocking(struct zt_server *server) {
	if (server->pc_idle_timer) {
		wl_event_source_timer_update(server->pc_idle_timer, 0);
	}
	anim_stop(server, &server->lock_y);
	server->lock_state = LOCK_UNLOCKING;
	lock_open(server);
}

void lock_anim_step(struct zt_server *server) {
	if (!server->locked || retro_on(server) || animating(server, &server->lock_y)) {
		return;
	}
	float snap_dest = (server->pc_required || pc_needed(server)) ? lock_keypad_y(server) : -(float)server->height;
	if (server->lock_state == LOCK_SNAP_UP && server->lock_y <= snap_dest + 0.5f) {
		if (pc_needed(server)) {
			lock_enter_keypad(server);
		} else {
			if (server->pc_required) {
				wlr_log(WLR_ERROR, "passcode: status stale, falling back to swipe");
			}
			lock_enter_unlocking(server);
		}
	} else if (server->lock_state == LOCK_SNAP_DOWN && server->lock_y >= -0.5f) {
		server->lock_y = 0.0f;
		server->lock_state = LOCK_LOCKED_IDLE;
	}
}

void lock_screen_off(struct zt_server *server) {
	anim_stop(server, &server->lock_y);
	for (int i = 0; i < MAX_TOUCH; i++) {
		if (server->touches[i].used && server->touches[i].role == ROLE_LOCK) {
			server->touches[i].used = false;
			server->touches[i].role = ROLE_NONE;
		}
	}
	if (server->locked && server->lock_state == LOCK_KEYPAD && server->pc_typed[0] != '\0') {
		server->lock_y = lock_keypad_y(server);
		server->pc_pad = true;
		if (server->pc_idle_timer) {
			wl_event_source_timer_update(server->pc_idle_timer, 0);
		}
		return;
	}
	if (server->lock_enabled) {
		lock_enter_idle(server);
	}
}

void lock_screen_on(struct zt_server *server) {
	if (server->locked && server->lock_state == LOCK_KEYPAD && server->pc_typed[0] != '\0') {
		server->lock_y = lock_keypad_y(server);
		server->pc_pad = true;
		pc_status_refresh(server);
		draw_pc(server);
		lock_pc_idle_arm(server);
		damage(server);
		return;
	}
	lock(server);
}

void lock(struct zt_server *server) {
	if (server->width == 0 || !server->lock_enabled) {
		return;
	}
	server->locked = true;
	server->switcher = false;
	server->switch_t = 0.0f;
	animate(server, &server->switch_t, 0.0f, ZT_ANIM_SNAP_MS, 0, true);
	lock_enter_idle(server);
	draw_lock(server);
	pc_status_refresh(server);	/* whether a passcode is to be asked for */
	wlr_log(WLR_INFO, "locked");
}

