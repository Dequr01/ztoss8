#include "ztmetro_internal.h"
#include "zt_tiles.h"

/* ---- glyphs made from the applications' own icons (see ztapps) ------------- */

void cache_path(char *out, size_t size, const char *below) {
	const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
	if (cache && cache[0]) {
		snprintf(out, size, "%s/ztmetro/%s", cache, below);
	} else {
		snprintf(out, size, "%s/.cache/ztmetro/%s", home ? home : "", below);
	}
}

/* The glyph `key` as a mask to paint through, or NULL. Read once and kept: a
 * glyph is 37 kB. */
cairo_surface_t *glyph_get(struct zt_server *server, const char *key) {
	if (!key[0] || strcmp(key, "-") == 0) {
		return NULL;
	}
	for (int i = 0; i < server->n_glyphs; i++) {
		if (strcmp(server->glyphs[i].key, key) == 0) {
			return server->glyphs[i].surface;
		}
	}
	if (!server->glyphs) {
		server->glyphs = calloc(MAX_GLYPHS, sizeof(*server->glyphs));
	}
	if (!server->glyphs || server->n_glyphs == MAX_GLYPHS) {
		return NULL;
	}
	struct glyph *glyph = &server->glyphs[server->n_glyphs++];
	snprintf(glyph->key, sizeof(glyph->key), "%s", key);
	glyph->surface = NULL;
	char below[128], path[640];
	snprintf(below, sizeof(below), "icons/%s.a8", key);
	cache_path(path, sizeof(path), below);
	FILE *f = fopen(path, "rb");
	if (!f) {
		return NULL;
	}
	unsigned char head[8];
	if (fread(head, 1, 8, f) == 8 && memcmp(head, "ZA8", 3) == 0 &&
			(head[4] | head[5] << 8) == GLYPH_PX && (head[6] | head[7] << 8) == GLYPH_PX) {
		cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, GLYPH_PX, GLYPH_PX);
		unsigned char *data = cairo_image_surface_get_data(surface);
		int stride = cairo_image_surface_get_stride(surface);
		bool whole = true;
		for (int y = 0; y < GLYPH_PX && whole; y++) {
			whole = fread(data + (size_t)y * stride, 1, GLYPH_PX, f) == GLYPH_PX;
		}
		cairo_surface_mark_dirty(surface);
		if (whole) {
			glyph->surface = surface;
		} else {
			cairo_surface_destroy(surface);
		}
	}
	fclose(f);
	return glyph->surface;
}

void glyphs_forget(struct zt_server *server) {
	for (int i = 0; i < server->n_glyphs; i++) {
		if (server->glyphs[i].surface) {
			cairo_surface_destroy(server->glyphs[i].surface);
		}
	}
	server->n_glyphs = 0;
}

/* A tile's or a row's picture in a box of `s` points centred on (cx, cy), in
 * the current colour: a line glyph of ours by name, or "@" and the glyph made
 * from the application's icon, or, with neither, the name's first letter. */
/* A known Windows Phone app, by its name: its tile shows the real Segoe UI
 * Symbol glyph (the firmware's) rather than whatever icon the app ships. */
static const char *app_symbol_name(const char *label) {
	static const struct { const char *label, *name; } apps[] = {
		{ "music", "music" }, { "phone", "phone" }, { "people", "people" },
		{ "contacts", "people" }, { "messaging", "message" }, { "messages", "message" },
		{ "mail", "mail" }, { "email", "mail" }, { "calendar", "calendar" },
		{ "store", "store" }, { "app store", "store" },
		{ "camera", "camera" }, { "maps", "map" }, { "map", "map" },
		{ "settings", "gear" }, { "power management", "battery" }, { "power manager", "battery" },
		{ "photos", "photos" }, { "files", "folder" }, { "superscan", "browser" },
		{ "calendar", "calendar" }, { "clock", "clock" }, { "calculator", "calculator" },
		{ "devices and services", "devices" },
	};
	char low[32];
	size_t i = 0;
	for (; label[i] && i < sizeof(low) - 1; i++) {
		low[i] = label[i] >= 'A' && label[i] <= 'Z' ? label[i] + 32 : label[i];
	}
	low[i] = 0;
	for (size_t k = 0; k < sizeof(apps) / sizeof(apps[0]); k++) {
		if (strcmp(low, apps[k].label) == 0) {
			return apps[k].name;
		}
	}
	return NULL;
}

void draw_glyph(struct zt_server *server, cairo_t *cr, const char *icon,
		const char *label, double cx, double cy, double s) {
	const char *sym = label ? app_symbol_name(label) : NULL;
	if (sym && dots()) {
		draw_icon_vector(cr, sym, cx, cy, s);	/* the same glyph, dotted */
		return;
	}
	if (sym && draw_icon_symbol(cr, sym, cx, cy, s)) {
		return;	/* a known Windows Phone app: its real tile glyph */
	}
	if (icon[0] != '@') {
		draw_icon(cr, icon, cx, cy, s);
		return;
	}
	cairo_surface_t *glyph = glyph_get(server, icon + 1);
	if (glyph) {
		cairo_save(cr);
		cairo_translate(cr, cx - s / 2, cy - s / 2);
		cairo_scale(cr, s / GLYPH_PX, s / GLYPH_PX);
		cairo_mask_surface(cr, glyph, 0, 0);
		cairo_restore(cr);
		return;
	}
	char initial[8] = "";
	size_t n = 1;
	while (((unsigned char)label[n] & 0xc0) == 0x80 && n < 4) {
		n++;	/* the rest of a letter of several bytes */
	}
	memcpy(initial, label, label[0] ? n : 0);
	if (n == 1 && initial[0] >= 'a' && initial[0] <= 'z') {
		initial[0] -= 'a' - 'A';
	}
	draw_text(cr, initial, FONT_LIGHT, s * 0.9, cx - s, cy - s * 0.62, s * 2, s * 1.24, true);
}

/* Each tile is its own texture, so each can lean and swing on its own. */
/* ---- Android apps under Waydroid: the runtime's badge ----------------------
 *
 * Until Waydroid is up, every Android app that runs under it shows a small
 * hourglass beside its icon (its tile's corner, its row's and its rail
 * icon's square, its card's band); a warning sign (a triangle with "!") if
 * Waydroid failed or stopped. None when it is ready, and never on ATL or
 * native apps. "Under Waydroid": a launch command `ztos-android launch PKG
 * --runtime waydroid` (as ztos-android writes the desktop files; the same
 * test the launch path's android_command_matches makes) or `waydroid`
 * itself, and a window whose app_id is waydroid.PKG. g_wd_badge is set by
 * the runtime's state (see "Waydroid in the background") and the textures
 * that carry it are made again only when it changes. */
int g_wd_badge;
/* The shell's own word (wd_toast): on the notifications' banner, but not a
 * notification and not kept in the action centre; one at a time, the next
 * replacing it */
char g_sys_toast[200];

bool wd_command(const char *command) {
	if (!command) {
		return false;
	}
	if (!strncmp(command, "/usr/local/bin/", 15)) {
		command += 15;
	}
	if (!strcmp(command, "waydroid")) {
		return true;
	}
	if (strncmp(command, "ztos-android launch ", 20)) {
		return false;
	}
	const char *o = strstr(command, "--runtime ");
	return o && !strncmp(o + 10, "waydroid", 8) && (o[18] == 0 || o[18] == ' ' || o[18] == '\t');
}

bool wd_app_id(const char *id) {
	return id && !strncmp(id, "waydroid.", 9);
}

/* the badge's glyph, s square at x, y, filled in the source colour: an
 * hourglass (its two bulbs between two bars), or a warning triangle with
 * its "!" cut out (what is under it shows through) */
void wd_badge_glyph(cairo_t *cr, int kind, double x, double y, double s) {
	cairo_save(cr);
	cairo_new_path(cr);
	if (kind == WD_BADGE_FAIL) {
		cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
		cairo_move_to(cr, x + s * 0.5, y + s * 0.02);
		cairo_line_to(cr, x + s, y + s * 0.92);
		cairo_line_to(cr, x, y + s * 0.92);
		cairo_close_path(cr);
		cairo_rectangle(cr, x + s * 0.43, y + s * 0.32, s * 0.14, s * 0.32);
		cairo_rectangle(cr, x + s * 0.43, y + s * 0.71, s * 0.14, s * 0.12);
		cairo_fill(cr);
	} else {
		double bar = s * 0.12, neck = s * 0.07;
		cairo_rectangle(cr, x + s * 0.1, y, s * 0.8, bar);
		cairo_rectangle(cr, x + s * 0.1, y + s - bar, s * 0.8, bar);
		cairo_fill(cr);
		cairo_move_to(cr, x + s * 0.2, y + bar);
		cairo_line_to(cr, x + s * 0.8, y + bar);
		cairo_line_to(cr, x + s * 0.5 + neck, y + s * 0.5);
		cairo_line_to(cr, x + s * 0.8, y + s - bar);
		cairo_line_to(cr, x + s * 0.2, y + s - bar);
		cairo_line_to(cr, x + s * 0.5 - neck, y + s * 0.5);
		cairo_close_path(cr);
		cairo_fill(cr);
	}
	cairo_restore(cr);
}

/* A signal's badge on the front's top right corner: a small glyph for the
 * words play, pause and bolt (and the runtime's hourglass and warning),
 * else the text itself (a few characters). */
static void tile_badge(cairo_t *cr, const struct tile *t, const char *badge) {
	double s = t->size == TILE_SMALL ? 14 : 20, x = t->w - 8 - s, y = 6;
	cairo_set_source_rgb(cr, 1, 1, 1);
	if (!strcmp(badge, "hourglass") || !strcmp(badge, "warning")) {
		wd_badge_glyph(cr, badge[0] == 'h' ? WD_BADGE_WAIT : WD_BADGE_FAIL, x, y, s);
	} else if (!strcmp(badge, "play")) {
		cairo_move_to(cr, x + s * 0.12, y);
		cairo_line_to(cr, x + s * 0.12, y + s);
		cairo_line_to(cr, x + s, y + s / 2);
		cairo_close_path(cr);
		cairo_fill(cr);
	} else if (!strcmp(badge, "pause")) {
		cairo_rectangle(cr, x + s * 0.12, y, s * 0.3, s);
		cairo_rectangle(cr, x + s * 0.62, y, s * 0.3, s);
		cairo_fill(cr);
	} else if (!strcmp(badge, "bolt")) {
		cairo_move_to(cr, x + s * 0.65, y);
		cairo_line_to(cr, x + s * 0.15, y + s * 0.58);
		cairo_line_to(cr, x + s * 0.5, y + s * 0.58);
		cairo_line_to(cr, x + s * 0.35, y + s);
		cairo_line_to(cr, x + s * 0.9, y + s * 0.38);
		cairo_line_to(cr, x + s * 0.55, y + s * 0.38);
		cairo_close_path(cr);
		cairo_fill(cr);
	} else {
		double size = t->size == TILE_SMALL ? 12 : 15;
		draw_text(cr, badge, FONT_SEMIBOLD, size, t->w - 8 - text_width(badge, FONT_SEMIBOLD, size), 5, 0, 0, false);
	}
}

void draw_tile(struct zt_server *server, int i) {
	struct tile *t = &server->tiles[i];
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, t->w, t->h, &cr);
	if (server->wall_h > 0) {
		/* a window onto Start's photo (wall_under), darkened a little */
		cairo_set_source_rgba(cr, 0, 0, 0, WALL_TINT);
	} else {
		set_rgb(cr, t->color);
	}
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	/* a glyph made from an icon fills its box to the edge: a little smaller */
	double k = t->icon[0] == '@' ? 0.86 : 1.0;
	if (t->size == TILE_SMALL) {
		draw_glyph(server, cr, t->icon, t->label, t->w / 2, t->h / 2, t->h * 0.56 * k);
	} else {
		/* icon slightly above centre, label at the bottom left */
		draw_glyph(server, cr, t->icon, t->label, t->w / 2, t->h * 0.44, t->h * 0.46 * k);
		draw_text(cr, t->label, FONT_REGULAR, ZT_FONT_TILE_LABEL, 8, t->h - 23, t->w - 16, 0, false);
	}
	if (g_wd_badge && wd_command(t->command)) {
		/* Waydroid not up yet, or failed: that, in the corner, over any count */
		tile_badge(cr, t, g_wd_badge == WD_BADGE_FAIL ? "warning" : "hourglass");
	} else if (t->live && t->live_count > 0) {
		/* the count, top right, as a Flip tile's front has it */
		char count[16];
		snprintf(count, sizeof(count), "%d", t->live_count);
		cairo_set_source_rgb(cr, 1, 1, 1);
		draw_text(cr, count, FONT_LIGHT, t->size == TILE_SMALL ? ZT_FONT_TILE_COUNT_S : ZT_FONT_TILE_COUNT_M,
			t->w - 8 - text_width(count, FONT_LIGHT, t->size == TILE_SMALL ? ZT_FONT_TILE_COUNT_S : ZT_FONT_TILE_COUNT_M), 4, 0, 0, false);
	} else if (t->live && t->live_badge[0]) {
		tile_badge(cr, t, t->live_badge);
	}
	if (t->live && t->live_progress >= 0) {
		tile_progress(cr, t->w, t->h, t->live_progress, shell_light(server));
	}
	zt_buffer_show(server, &t->layer, buffer, cr, t->w, t->h);
}

/* ---- live tiles: tile signals ---------------------------------------------------
 *
 * Any program can give an app's tile live content, without a notification:
 * a "signal" for the tile. The tile is found by a key: the last element of
 * its command ("ztsettings", "com.zerone.music"), or for an Android app the
 * package (a command "ztos-android launch com.spotify.music ..."). A signal
 * is lines of key=value:
 *
 *	title=Caption		along the bottom of the back, where the front's name is
 *	line=First line		up to three, at the top (after the value, if any)
 *	value=-3.2 W		one large figure at the top of the back
 *	image=/path.jpg		a picture: beside the lines on a wide tile, behind
 *				them (dimmed) on a medium one. A file the sender keeps.
 *	progress=65		0..100: a thin bar along the bottom of both faces
 *	badge=play		on the front's corner: play, pause, bolt, or a few characters
 *	count=3			on the front's corner (0: none); wins over the badge
 *
 * It reaches the shell in either of two ways, both applied by the same code:
 *
 *	a file in $XDG_RUNTIME_DIR/ztos-live/KEY, replaced atomically (write
 *	KEY.new, rename). Kept until deleted or the session ends; the shell
 *	watches the directory (inotify), so nothing polls for it. The SDK
 *	writes it (ztos.tile_update, ztos.tile_signal).
 *
 *	a line on the control pipe, fields apart by "|":
 *		signal KEY|title=Playing|line=Song|line=Artist|badge=play
 *	and "signal KEY" alone takes the signal away. ztnotifyd and the
 *	Waydroid media bridge use it.
 *
 * Start then turns the tile over now and then, about its horizontal axis,
 * and back again: a random 4 to 10 s apart, one tile at a time, as Windows
 * Phone's Flip tiles do. Small tiles have no back and keep still, but carry
 * the front's count, badge and bar. A face that changes while its tile is
 * off the screen is drawn when the tile comes back, not before.
 *
 * Power Management's tile is fed by the shell itself (power_sample): the
 * battery's draw in watts, read every 2 s while that tile (or, under
 * DotMatrix, the home that shows it) is on the screen and the screen is on,
 * and when the kernel says a supply changed. Nothing is read otherwise.
 *
 * DotMatrix has no tiles: the same signals show in its app list (a short
 * text at the row's end) and on the dock, through the launcher's host.
 */
static void command_key(const char *command, char *out, size_t size) {
	char word[256], pkg[160];
	snprintf(word, sizeof(word), "%s", command);
	word[strcspn(word, " \t")] = 0;
	const char *base = strrchr(word, '/');
	base = base ? base + 1 : word;
	const char *after = command + strcspn(command, " \t");
	if (!strcmp(base, "ztos-android") && sscanf(after, " launch %159s", pkg) == 1) {
		snprintf(out, size, "%s", pkg);	/* the package is the app */
		return;
	}
	snprintf(out, size, "%s", base);
}

void tile_key(const struct tile *t, char *out, size_t size) {
	command_key(t->command, out, size);
}

/* the tile a signal's key is for: the same name, else one that holds the
 * other's (a player called "spotify" for com.spotify.music) */
static int tile_for_key(struct zt_server *server, const char *key) {
	if (!key[0]) {
		return -1;
	}
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < server->n_tiles; i++) {
			char own[128];
			tile_key(&server->tiles[i], own, sizeof(own));
			if (pass == 0 ? strcasecmp(own, key) == 0 :
					(strlen(key) >= 4 && strcasestr(own, key)) ||
					(strlen(own) >= 4 && strcasestr(key, own))) {
				return i;
			}
		}
	}
	return -1;
}

// moved to zt_retrofit.h

/* where back line k sits on a tile, points */
#define BACK_LINE_SIZE(t)	((t)->size == TILE_WIDE ? 17.0 : (t)->live_value[0] ? 12.5 : 15.0)
#define BACK_VALUE_SIZE(t)	((t)->size == TILE_WIDE ? 32.0 : 20.0)
#define BACK_LINE_Y(t, k)	((t)->back_y + (k) * (BACK_LINE_SIZE(t) + 5))

static void draw_tile_back(struct zt_server *server, int i) {
	struct tile *t = &server->tiles[i];
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, t->w, t->h, &cr);
	if (server->wall_h > 0) {
		cairo_set_source_rgba(cr, 0, 0, 0, WALL_TINT);
	} else {
		set_rgb(cr, t->color);
	}
	cairo_paint(cr);
	t->back_x = 8;
	t->back_y = 8;
	t->back_w = t->w - 16;
	if (t->live_image[0]) {
		int pw = (int)ceil((t->size == TILE_WIDE ? t->h : t->w) * server->scale), ph = (int)ceil(t->h * server->scale);
		struct stat st;
		cairo_surface_t *art = stat(t->live_image, &st) == 0 && st.st_size < (4 << 20) ?
			image_cover(t->live_image, pw, ph) : NULL;
		if (art) {
			cairo_save(cr);
			cairo_scale(cr, 1.0 / server->scale, 1.0 / server->scale);
			cairo_set_source_surface(cr, art, 0, 0);
			cairo_paint(cr);
			cairo_restore(cr);
			cairo_surface_destroy(art);
			if (t->size == TILE_WIDE) {
				/* a square of the picture, the lines beside it */
				t->back_x = t->h + 8;
				t->back_w = t->w - t->h - 16;
			} else {
				/* the picture behind them, dimmed so they read */
				cairo_set_source_rgba(cr, 0, 0, 0, ZT_ALPHA_TILE_DIM);
				cairo_paint(cr);
			}
		}
	}
	cairo_set_source_rgb(cr, 1, 1, 1);
	if (t->live_value[0]) {
		double size = BACK_VALUE_SIZE(t);
		draw_text(cr, t->live_value, FONT_LIGHT, size, t->back_x, 2, t->back_w, 0, false);
		t->back_y = 2 + size * 1.25;
	}
	double size = BACK_LINE_SIZE(t);
	for (int k = 0; k < 3; k++) {
		t->sweep_w[k] = 0;
		if (!t->live_lines[k][0] || BACK_LINE_Y(t, k) + size > t->h - 25) {
			continue;	/* (a line that would run into the caption is left out) */
		}
		const char *font = k == 0 && !t->live_value[0] ? FONT_SEMIBOLD : FONT_REGULAR;
		double whole = ceil(text_width(t->live_lines[k], font, size)) + 1;
		if (whole <= t->back_w) {
			draw_text(cr, t->live_lines[k], font, size, t->back_x, BACK_LINE_Y(t, k), t->back_w, 0, false);
			continue;
		}
		/* too long: on a strip of its own, which the tile loop slides
		 * along under a window the width of the box */
		cairo_t *lc;
		struct zt_buffer *strip = zt_buffer_create(server, whole, size * 1.6, &lc);
		cairo_set_source_rgb(lc, 1, 1, 1);
		draw_text(lc, t->live_lines[k], font, size, 0, 0, 0, 0, false);
		g_dump_name = "tile-back-line";
		zt_buffer_show(server, &t->sweep_layer[k], strip, lc, whole, size * 1.6);
		t->sweep_w[k] = whole;
	}
	/* (the caption goes over the picture's square on a wide tile: it sits
	 * where the lines do) */
	draw_text(cr, t->live_title[0] ? t->live_title : t->label, FONT_REGULAR, ZT_FONT_TILE_LABEL, t->back_x, t->h - 23,
		t->back_w, 0, false);
	if (t->live_progress >= 0) {
		tile_progress(cr, t->w, t->h, t->live_progress, shell_light(server));
	}
	g_dump_name = "tile-back";
	zt_buffer_show(server, &t->back_layer, buffer, cr, t->w, t->h);
	t->back_stale = false;
}

/* Whether a tile is being looked at: Start in front, the screen on, and the
 * tile within the part of Start that shows. */
bool tile_on_screen(struct zt_server *server, const struct tile *t) {
	if (server->width <= 0 || !server->screen_on || server->locked || server->shown ||
			server->hyper || server->page > 0.5f || retro_on(server)) {
		return false;
	}
	if (server->orient % 180) {
		/* landscape: Start scrolls across */
		double x = t->x + land_start_x(server) - server->scroll;
		return x < land_start_x(server) + land_start_w(server) && x + t->w > land_start_x(server);
	}
	double y = t->y + STATUS_H - server->scroll;
	return y < server->height - NAV_H && y + t->h > STATUS_H;
}

/* A tile's faces drawn again after its signal changed, if it is looked at;
 * if not, they are remembered as out of date (and the first back is always
 * made, for the tile to turn to). Under DotMatrix there are no tiles to draw. */
void tile_faces(struct zt_server *server, int i) {
	struct tile *t = &server->tiles[i];
	if (server->width <= 0) {
		return;
	}
	if (retro_on(server)) {
		/* no tiles in DotMatrix: the launcher shows it in its list */
		if (server->dm) {
			dm_launcher_dirty(server->dm);
		}
		damage(server);
		return;
	}
	/* while Start moves or turns it waits, stale, for the next tick at rest
	 * (live_tick): a chat's traffic rewrote a live tile's signal several
	 * times a second, and each repaint (two faces, 4-7 ms) in a turn made
	 * its frames 30-60 ms apart (2026-11-22) */
	bool seen = tile_on_screen(server, t) && !shell_in_motion(server) && server->rot_phase == ROT_IDLE;
	bool has_back = t->size != TILE_SMALL && t->live;
	if (has_back && (seen || !t->back_layer.tex)) {
		draw_tile_back(server, i);
	} else {
		t->back_stale = has_back;
	}
	if (seen || !t->layer.tex) {
		draw_tile(server, i);
		t->front_stale = false;
	} else {
		t->front_stale = true;
	}
}

static void tile_signal_clear(struct zt_server *server, int i) {
	struct tile *t = &server->tiles[i];
	if (!t->live) {
		return;
	}
	t->live = false;
	t->live_mtime = 0;
	t->live_count = 0;
	t->live_badge[0] = t->live_image[0] = t->live_value[0] = 0;
	t->live_progress = -1;
	if (t->flip > 1.0f) {
		animate(server, &t->flip, 0.0f, ZT_ANIM_TILE_UNFLIP_MS, 0, false);	/* back to its front */
	}
	if (server->width > 0 && !retro_on(server)) {
		draw_tile(server, i);
	}
}

/* One field of a signal onto a tile. n_lines counts the lines so far. */
static void tile_signal_field(struct tile *t, int *n_lines, const char *key, const char *value) {
	if (!strcmp(key, "title")) {
		snprintf(t->live_title, sizeof(t->live_title), "%s", value);
	} else if (!strcmp(key, "line") && *n_lines < 3) {
		snprintf(t->live_lines[(*n_lines)++], sizeof(t->live_lines[0]), "%s", value);
	} else if (!strcmp(key, "count")) {
		t->live_count = atoi(value);
	} else if (!strcmp(key, "value")) {
		snprintf(t->live_value, sizeof(t->live_value), "%s", value);
	} else if (!strcmp(key, "badge")) {
		snprintf(t->live_badge, sizeof(t->live_badge), "%s", value);
	} else if (!strcmp(key, "image")) {
		snprintf(t->live_image, sizeof(t->live_image), "%s", value);
	} else if (!strcmp(key, "progress")) {
		t->live_progress = atoi(value);
		if (t->live_progress > 100) {
			t->live_progress = 100;
		}
	}
}

static void tile_signal_begin(struct tile *t) {
	t->live_title[0] = 0;
	memset(t->live_lines, 0, sizeof(t->live_lines));
	t->live_count = 0;
	t->live_value[0] = t->live_badge[0] = t->live_image[0] = 0;
	t->live_progress = -1;
}

/* The signal has been set on tile i: show it. */
static void tile_signal_commit(struct zt_server *server, int i) {
	struct tile *t = &server->tiles[i];
	if (!t->live) {
		t->next_flip_ms = now_ms() + 2000 + (uint32_t)(rand() % 4000);
	}
	t->live = true;
	tile_faces(server, i);
}

/* Signals that came as a file: once for each tile that has one, and for the
 * ones whose file has gone. Told by inotify when the directory changes. */
void live_read(struct zt_server *server) {
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		char key[128], path[384];
		if (t->sig_builtin) {
			continue;
		}
		tile_key(t, key, sizeof(key));
		snprintf(path, sizeof(path), "%s/ztos-live/%s", runtime ? runtime : "/tmp", key);
		struct stat st;
		if (stat(path, &st) != 0) {
			if (t->live && t->live_mtime) {
				tile_signal_clear(server, i);	/* (a signal that came by the pipe has no file) */
			}
			continue;
		}
		int64_t mtime = (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec;
		if (t->live && mtime == t->live_mtime) {
			continue;
		}
		FILE *f = fopen(path, "r");
		if (!f) {
			continue;
		}
		char line[300];
		int n = 0;
		tile_signal_begin(t);
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\n")] = 0;
			char *eq = strchr(line, '=');
			if (eq) {
				*eq = 0;
				tile_signal_field(t, &n, line, eq + 1);
			}
		}
		fclose(f);
		t->live_mtime = mtime;
		tile_signal_commit(server, i);
	}
}

/* `signal KEY|field=value|...` on the control pipe */
void live_signal(struct zt_server *server, char *args) {
	char *field = strchr(args, '|');
	if (field) {
		*field++ = 0;
	}
	int i = tile_for_key(server, args);
	if (i < 0 || server->tiles[i].sig_builtin) {
		return;
	}
	struct tile *t = &server->tiles[i];
	if (!field) {
		tile_signal_clear(server, i);
		return;
	}
	int n = 0;
	tile_signal_begin(t);
	while (field && *field) {
		char *next = strchr(field, '|');
		if (next) {
			*next++ = 0;
		}
		char *eq = strchr(field, '=');
		if (eq) {
			*eq = 0;
			tile_signal_field(t, &n, field, eq + 1);
		}
		field = next;
	}
	t->live_mtime = 0;	/* no file behind it: a missing file does not take it away */
	tile_signal_commit(server, i);
}

/* ztos-live/ is watched, so that a file written there shows at once and
 * nothing has to look for them. If the watch cannot be had, live_tick looks
 * every third second instead. */
static int live_watch_readable(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	char buf[2048];
	bool gone = false;
	ssize_t n;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		for (char *at = buf; at < buf + n; ) {
			struct inotify_event *event = (struct inotify_event *)at;
			gone = gone || (event->mask & (IN_IGNORED | IN_DELETE_SELF | IN_MOVE_SELF));
			at += sizeof(*event) + event->len;
		}
	}
	live_read(server);
	if (gone) {
		/* the directory itself went: poll until it is back */
		wl_event_source_remove(server->live_source);
		close(server->live_fd);
		server->live_source = NULL;
		server->live_fd = -1;
	}
	return 0;
}

void live_watch_start(struct zt_server *server) {
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	char dir[300];
	snprintf(dir, sizeof(dir), "%s/ztos-live", runtime ? runtime : "/tmp");
	mkdir(dir, 0700);
	int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd < 0) {
		return;
	}
	if (inotify_add_watch(fd, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE |
			IN_DELETE_SELF | IN_MOVE_SELF) < 0) {
		close(fd);
		return;
	}
	server->live_fd = fd;
	server->live_source = wl_event_loop_add_fd(server->loop, fd, WL_EVENT_READABLE,
		live_watch_readable, server);
}

/* ---- the battery's draw (Power Management's tile) ------------------------------ */

static const char *power_dir(void) {
	static char dir[300];
	if (!dir[0]) {
		DIR *d = opendir("/sys/class/power_supply");
		struct dirent *entry;
		while (d && (entry = readdir(d))) {
			char path[320], type[24] = "";
			if (entry->d_name[0] == '.') {
				continue;
			}
			snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", entry->d_name);
			FILE *f = fopen(path, "r");
			if (f) {
				if (!fgets(type, sizeof(type), f)) {
					type[0] = 0;
				}
				fclose(f);
			}
			if (strncmp(type, "Battery", 7) == 0) {
				snprintf(dir, sizeof(dir), "/sys/class/power_supply/%s", entry->d_name);
				break;
			}
		}
		if (d) {
			closedir(d);
		}
		if (!dir[0]) {
			snprintf(dir, sizeof(dir), "-");	/* none: not looked for again */
		}
	}
	return dir[0] == '-' ? NULL : dir;
}

static long power_read(const char *dir, const char *name, long missing) {
	char path[360];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	FILE *f = fopen(path, "r");
	long value = missing;
	if (f) {
		if (fscanf(f, "%ld", &value) != 1) {
			value = missing;
		}
		fclose(f);
	}
	return value;
}

/* Whether the draw is wanted now: Power Management's tile is looked at, or
 * under DotMatrix the home (its charging widget, its app list). */
static int power_tile(struct zt_server *server) {
	for (int i = 0; i < server->n_tiles; i++) {
		char key[128];
		tile_key(&server->tiles[i], key, sizeof(key));
		if (!strcmp(key, "ztpower")) {
			return i;
		}
	}
	return -1;
}

/*
 * The battery's current (µA) times its voltage (µV) is the draw. The
 * gauge reports the current charging as positive; the direction shown comes
 * from the supply's status all the same (the sign is a driver's choice),
 * and a status that is neither ("Full", "Not charging") from the sign. The
 * current is smoothed over a few readings: the gauge is noisy.
 */
static void power_sample(struct zt_server *server) {
	const char *dir = power_dir();
	if (!dir) {
		return;
	}
	char path[360], status[24] = "";
	snprintf(path, sizeof(path), "%s/status", dir);
	FILE *f = fopen(path, "r");
	if (f) {
		if (!fgets(status, sizeof(status), f)) {
			status[0] = 0;
		}
		fclose(f);
	}
	status[strcspn(status, "\n")] = 0;
	long ua = power_read(dir, "current_now", 0), uv = power_read(dir, "voltage_now", 0);
	long cap = power_read(dir, "capacity", -1);
	long now_uah = power_read(dir, "charge_now", -1), full_uah = power_read(dir, "charge_full", -1);
	double temp = power_read(dir, "temp", -9999) / 10.0;
	/* a gauge just resumed reads 0 mA for a moment: once, it is not believed */
	static bool zero_seen;
	if (ua == 0 && !zero_seen) {
		zero_seen = true;
		server->power_ms = 0;		/* and again at the next tick */
		return;
	}
	zero_seen = false;
	double amps = fabs(ua) / 1e6, volts = uv / 1e6;
	int sign = !strcmp(status, "Charging") ? 1 : !strcmp(status, "Discharging") ? -1 :
		ua > 20000 ? 1 : ua < -20000 ? -1 : 0;
	if (!server->power_have || sign != server->power_sign) {
		server->power_amps = amps;	/* a new state: no average to speak of */
	} else {
		server->power_amps = server->power_amps * 0.5 + amps * 0.5;
	}
	server->power_have = true;
	server->power_sign = sign;
	double watts = server->power_amps * volts;
	char value[32], badge[16], title[48], l0[128], l1[128], l2[128] = "";
	snprintf(value, sizeof(value), sign > 0 ? "+%.1f W" : sign < 0 ? "-%.1f W" : "%.1f W", watts);
	snprintf(badge, sizeof(badge), sign > 0 ? "+%.1fW" : sign < 0 ? "-%.1fW" : "%.1fW", watts);
	bool full = !strcmp(status, "Full");
	snprintf(title, sizeof(title), "%s", sign < 0 ? "On battery" : full ? "Full" : sign > 0 ? "Charging" :
		status[0] ? status : "Power");
	/* short lines: a medium tile's back is about 90 points wide, and a line
	 * that does not fit sweeps, which is a frame every 16 ms while it shows */
	char temp_text[16] = "";
	if (temp > -999) {
		snprintf(temp_text, sizeof(temp_text), "  %.0f\xc2\xb0""C", temp);
	}
	if (cap >= 0) {
		snprintf(l0, sizeof(l0), "%ld%%%s", cap, temp_text);
	} else {
		snprintf(l0, sizeof(l0), "%s", temp_text[0] ? temp_text + 2 : "Battery");
	}
	snprintf(l1, sizeof(l1), "%.0f mA  %.2f V", server->power_amps * 1000, volts);
	if (full && sign >= 0) {
		snprintf(l2, sizeof(l2), "Fully charged");
	} else if (full_uah > 0 && server->power_amps > 0.02 && sign != 0) {
		/* the rate in per cent an hour, and what that comes to */
		double rate = server->power_amps * 1e6 / full_uah * 100.0;
		double hours = sign > 0 ? (full_uah - (now_uah < 0 ? 0 : now_uah)) / (server->power_amps * 1e6) :
			now_uah >= 0 ? now_uah / (server->power_amps * 1e6) : 0;
		int mins = (int)(hours * 60 + 0.5);
		if (hours > 99) {
			snprintf(l2, sizeof(l2), "%s%.0f%%/h", sign > 0 ? "+" : "-", rate);
		} else if (sign < 0 || mins > 0) {
			snprintf(l2, sizeof(l2), "%s%.0f%%/h %dh%02dm", sign > 0 ? "+" : "-", rate, mins / 60, mins % 60);
		}
	}
	bool text_changed = strcmp(server->power_text, badge) != 0;
	snprintf(server->power_text, sizeof(server->power_text), "%s", badge);
	int i = power_tile(server);
	if (i < 0) {
		if (text_changed && retro_on(server)) {
			damage(server);		/* its charging widget shows it */
		}
		return;
	}
	struct tile *t = &server->tiles[i];
	int progress = cap < 0 ? -1 : (int)cap;
	if (t->live && !strcmp(t->live_value, value) && !strcmp(t->live_title, title) &&
			!strcmp(t->live_lines[0], l0) && !strcmp(t->live_lines[1], l1) &&
			!strcmp(t->live_lines[2], l2) && t->live_progress == progress) {
		return;		/* the same to the eye: nothing to draw */
	}
	int n = 0;
	t->sig_builtin = true;
	tile_signal_begin(t);
	tile_signal_field(t, &n, "title", title);
	tile_signal_field(t, &n, "value", value);
	tile_signal_field(t, &n, "line", l0);
	tile_signal_field(t, &n, "line", l1);
	if (l2[0]) {
		tile_signal_field(t, &n, "line", l2);
	}
	tile_signal_field(t, &n, "badge", badge);
	t->live_progress = progress;
	tile_signal_commit(server, i);
}

/* Whether to read the battery now, and so at what moment: only with the
 * tile (or the DotMatrix home) in view, the screen on, and not more than
 * every 2 s. `force`: a supply has just said it changed. */
void power_tick(struct zt_server *server, bool force) {
	bool wanted;
	int i = power_tile(server);
	if (retro_on(server)) {
		wanted = server->screen_on && !server->locked && !server->shown && server->width > 0;
	} else {
		wanted = i >= 0 && tile_on_screen(server, &server->tiles[i]);
	}
	uint32_t now = now_ms();
	if (!wanted) {
		server->power_ms = 0;		/* the next time it is wanted: at once */
		return;
	}
	/* every 5 s: each new reading repaints the tile and costs Start two
	 * whole frames, and at rest that was most of the idle redraws (2026-11-22) */
	if (!force && server->power_ms && now - server->power_ms < 4900) {
		return;
	}
	server->power_ms = now ? now : 1;
	power_sample(server);
}

/* a signal's short text for DotMatrix, by the app's command: the badge, else
 * the value, else the count; "" when it has none */
const char *signal_short(struct zt_server *server, const char *command, char *out, size_t size) {
	char key[128];
	out[0] = 0;
	command_key(command, key, sizeof(key));
	int i = tile_for_key(server, key);
	if (i >= 0 && server->tiles[i].live) {
		struct tile *t = &server->tiles[i];
		if (t->live_count > 0) {
			snprintf(out, size, "%d", t->live_count);
		} else if (t->live_badge[0]) {
			snprintf(out, size, "%s", t->live_badge);
		} else if (t->live_value[0]) {
			snprintf(out, size, "%s", t->live_value);
		}
	}
	return out;
}

/* a live tile turns to its back (or its front) */
void tile_flip_to(struct zt_server *server, struct tile *t, bool to_back) {
	uint32_t now = now_ms();
	if (to_back) {
		t->sweep_since = now;	/* its long lines start again from their beginnings */
	}
	if (to_back && t->back_stale) {
		draw_tile_back(server, (int)(t - server->tiles));
	} else if (!to_back && t->front_stale) {
		draw_tile(server, (int)(t - server->tiles));
		t->front_stale = false;
	}
	/* the Windows Phone live-tile notify flip: the face turns in and rocks
	 * back a little (NotificationCycleShow overshoots -180 -> 35 -> -6 -> 0) */
	animate_spring(server, &t->flip, to_back ? 180.0f : 0.0f, ZT_ANIM_TILE_FLIP_MS, 0.08f);
	/* the back stays up a while to be read; the front a random while */
	t->next_flip_ms = now + (to_back ? 5000 + (uint32_t)(rand() % 3000) :
		4000 + (uint32_t)(rand() % 6000));
	damage(server);
}

/* Once a second while the screen is on: a tile off the screen that has come
 * back gets its up-to-date faces, the power draw is read when it is looked
 * at, at most one tile turns, and signal files are looked for only if the
 * directory could not be watched. */
#define LIVE_FLIP_GAP_MS	12000
void live_tick(struct zt_server *server) {
	static int ticks;
	if (server->live_fd < 0 && ++ticks % 3 == 0) {
		live_read(server);
	}
	if (!server->live_started) {
		server->live_started = true;
		live_read(server);
	}
	if (shell_in_motion(server) || server->rot_phase != ROT_IDLE) {
		/* nothing painted while Start moves or turns: the power tile's two
		 * faces (2-4 ms each) and a stale tile repainted each second landed
		 * in the first swipe after the screen came on (2026-11-21); the
		 * next tick after it stops does it */
		return;
	}
	power_tick(server, false);
	if (server->shown || !server->screen_on || server->locked || server->editing) {
		return;
	}
	uint32_t now = now_ms();
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		if ((t->front_stale || t->back_stale) && !retro_on(server) && tile_on_screen(server, t)) {
			if (t->back_stale && t->flip > 90.0f) {
				draw_tile_back(server, i);
			}
			if (t->front_stale && t->flip < 90.0f) {
				draw_tile(server, i);
				t->front_stale = false;
			}
		}
	}
	/* One turn on Start at a time, and none within LIVE_FLIP_GAP_MS of the
	 * last: each turn is ~43 frames of the whole of Start, and with every
	 * live tile on its own 4-10 s clock they came every few seconds, most of
	 * Start's idle cost (2026-11-22: 410 frames a minute at rest) */
	static uint32_t last_flip;
	if (last_flip && now - last_flip < LIVE_FLIP_GAP_MS) {
		return;
	}
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		if (!t->live || !t->back_layer.tex || now < t->next_flip_ms) {
			continue;
		}
		bool to_back = t->flip < 90.0f;
		if ((to_back && t->back_stale) || (!to_back && t->front_stale)) {
			/* the face it turns to painted now, at rest, and the turn on the
			 * next tick: painted (3-5 ms), uploaded and the frost made again
			 * in the turn's first frame, it missed a vblank (30 ms, 2026-11-22) */
			if (to_back) draw_tile_back(server, i);
			else { draw_tile(server, i); t->front_stale = false; }
			t->next_flip_ms = now + 900;
			damage(server);
			break;
		}
		tile_flip_to(server, t, to_back);
		last_flip = now;
		break;
	}
}

/* Back on Start from an app with a live tile: 1 s after the tiles have come
 * back in, its tile turns to what the app has to say. */
#define HOME_FLIP_MS	1000
/* Match managed Android windows by package AND runtime. Legacy commands remain
 * usable for installations that have not refreshed their desktop files yet. */
bool android_command_matches(const char *command, const char *package, const char *runtime) {
    const char *prefix = "ztos-android launch ";
    if (!strncmp(command, "/usr/local/bin/", 15)) command += 15;
    if (strncmp(command, prefix, strlen(prefix))) return false;
    command += strlen(prefix);
    size_t n = strlen(package);
    if (strncmp(command, package, n) || (command[n] && command[n] != ' ' && command[n] != '\t')) return false;
    const char *option = strstr(command + n, "--runtime ");
    if (!option) return true;
    option += strlen("--runtime ");
    return !strncmp(option, runtime, strlen(runtime)) &&
        (option[strlen(runtime)] == 0 || option[strlen(runtime)] == ' ' || option[strlen(runtime)] == '\t');
}

void android_window_command(struct zt_server *server, const char *package,
        const char *runtime, char *out, size_t size) {
    snprintf(out, size, "ztos-android launch %s --runtime %s", package, runtime);
    for (int i = 0; i < server->n_items; i++) {
        if (android_command_matches(server->items[i].command, package, runtime)) {
            snprintf(out, size, "%s", server->items[i].command);
            return;
        }
    }
}


int home_flip_fired(void *data) {
	struct zt_server *server = data;
	int i = server->home_flip_tile;
	server->home_flip_tile = -1;
	if (i < 0 || i >= server->n_tiles || server->shown || !server->screen_on ||
			server->locked || server->editing) {
		return 0;
	}
	struct tile *t = &server->tiles[i];
	if (t->live && t->back_layer.tex && t->flip < 90.0f) {
		wlr_log(WLR_INFO, "back from %s: its live tile turns", t->label);
		tile_flip_to(server, t, true);
	}
	return 0;
}

/* `app` has just left for Start, which arrives in `in_ms` */
void home_flip_arm(struct zt_server *server, struct zt_toplevel *app, uint32_t in_ms) {
	int i = app->launch_command[0] ? tile_of(server, app->launch_command) : -1;
	const char *app_id = app->xdg_toplevel ? app->xdg_toplevel->app_id : NULL;
	for (int k = 0; i < 0 && app_id && k < server->n_tiles; k++) {
		char key[128];
		tile_key(&server->tiles[k], key, sizeof(key));
		bool match = strcmp(key, app_id) == 0;
		if (!strncmp(app_id, "waydroid.", 9)) {
            match = android_command_matches(server->tiles[k].command, app_id + 9, "waydroid");
		}
		if (match) {
			i = k;
		}
	}
	if (i < 0 || !server->tiles[i].live || server->tiles[i].flip >= 90.0f) {
		return;
	}
	/* no random turn of its own before this one */
	server->tiles[i].next_flip_ms = now_ms() + in_ms + HOME_FLIP_MS + 3000;
	server->home_flip_tile = i;
	wl_event_source_timer_update(server->home_flip_timer, in_ms + HOME_FLIP_MS);
}

/* A long line on a live tile's back sweeps across, the way Windows Phone
 * marquees what does not fit: it rests at its start, slides until its end
 * shows, rests there, and starts again. `m` maps the unit square onto the
 * tile's face as it is drawn now (turning or not); each line is a quad over
 * its own box on that face, sampling a window of its strip. */
#define SWEEP_REST_MS	1200
#define SWEEP_SPEED	30.0	/* points a second */

void tile_back_sweep(struct zt_server *server, struct tile *t, const float m[16], float alpha) {
	uint32_t now = now_ms();
	for (int k = 0; k < 3; k++) {
		struct zt_layer *strip = &t->sweep_layer[k];
		if (t->sweep_w[k] <= 0 || !strip->tex) {
			continue;
		}
		double box_w = t->back_w, box_h = strip->h;
		double travel = t->sweep_w[k] - box_w;
		double slide_ms = travel / SWEEP_SPEED * 1000.0;
		double cycle = 2 * SWEEP_REST_MS + slide_ms;
		double at = fmod((double)(now - t->sweep_since), cycle);
		double off = at < SWEEP_REST_MS ? 0 :
			at < SWEEP_REST_MS + slide_ms ? (at - SWEEP_REST_MS) * SWEEP_SPEED / 1000.0 : travel;
		float lm[16];
		memcpy(lm, m, sizeof(lm));
		mat_translate(lm, (float)(t->back_x / t->w), (float)(BACK_LINE_Y(t, k) / t->h));
		mat_scale(lm, (float)(box_w / t->w), (float)(box_h / t->h));
		float u_per_pt = (float)strip->pw / strip->tw / (float)t->sweep_w[k];
		server->uv_off[0] = (float)off * u_per_pt;
		server->uv_off[1] = 0;
		quad(server, GL_TEXTURE_2D, strip->tex, lm, alpha, true, false,
			(float)box_w * u_per_pt, (float)strip->ph / strip->th);
		server->uv_off[0] = 0;
		server->sweeping = true;
	}
}

void draw_start(struct zt_server *server) {
	for (int i = 0; i < server->n_tiles; i++) {
		draw_tile(server, i);
		/* a signal that came before the screen was known: its back too */
		if (server->tiles[i].live && server->tiles[i].size != TILE_SMALL && !server->tiles[i].back_layer.tex &&
				!retro_on(server)) {
			draw_tile_back(server, i);
		}
	}
}

