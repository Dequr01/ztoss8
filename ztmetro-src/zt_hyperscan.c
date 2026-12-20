#include "ztmetro_internal.h"
#include "zt_hyperscan.h"
#include "core/zrn_widgets.h"

/* ---- searching the app list ---------------------------------------------- */

void search_begin(struct zt_server *server) {
	server->searching = true;
	server->search[0] = 0;
	draw_search(server);
	list_relayout(server);
	server->osk_terminal = false;
	osk_show(server, true);
	wlr_log(WLR_INFO, "app list: search");
}

void search_end(struct zt_server *server) {
	if (!server->searching) {
		return;
	}
	server->searching = false;
	server->search[0] = 0;
	list_relayout(server);
	if (!server->shown) {
		osk_show(server, false);
	}
}

/* A key from the on-screen keyboard while the list is searched. */
static void search_key(struct zt_server *server, struct osk_key *key) {
	size_t len = strlen(server->search);
	if (key->keycode == KEY_BACKSPACE) {
		while (len > 0 && ((unsigned char)server->search[len - 1] & 0xc0) == 0x80) {
			len--;	/* the rest of a letter of several bytes */
		}
		server->search[len > 0 ? len - 1 : 0] = 0;
	} else if (key->keycode == KEY_ENTER) {
		for (int i = 0; i < server->n_items; i++) {
			if (!server->items[i].hidden && !server->items[i].header) {
				launch_item(server, i);	/* the first that matches */
				return;
			}
		}
		return;
	} else if (key->keycode == KEY_SPACE) {
		if (len + 1 < sizeof(server->search)) {
			server->search[len] = ' ';
			server->search[len + 1] = 0;
		}
	} else if (key->label && key->label[0] && len + strlen(key->label) < sizeof(server->search)) {
		strcat(server->search, key->label);
	} else {
		return;
	}
	draw_search(server);
	list_relayout(server);
}

/* ---- Hyperscan: one search over everything ----------------------------------
 *
 * The search button opens it, over Start or an app: a box at the top with
 * the keyboard up, and what matches below it in groups, as Windows Phone's
 * search did: the best match, then apps, settings, files, and the web.
 * Tapping a row opens it; back closes. Files are the names under the home
 * folders (Documents, Downloads, Pictures, Music, Videos), read each time
 * it opens.
 */
enum hyper_kind { HK_APP, HK_SETTING, HK_FILE, HK_WEB, HK_KINDS };
#define HYPER_MAX	40
#define HYPER_GROUP	4		/* rows a group shows */
#define HYPER_BOX_Y	56
#define HYPER_BOX_H	40
#define HYPER_ROW_H	56
#define HYPER_BEST_H	68

static const struct { const char *page, *title, *words; } HYPER_SETTINGS[] = {
	{ "theme", "theme", "accent colour color background wallpaper photo start columns" },
	{ "display", "display", "brightness screen timeout scale sleep" },
	{ "wifi", "Wi-Fi", "wireless network internet hotspot" },
	{ "bluetooth", "Bluetooth", "headset headphones speaker pair audio earbuds" },
	{ "mobile", "cellular + SIM", "mobile data network roaming sim" },
	{ "apn", "access point", "apn mobile data internet" },
	{ "audio", "ringtones + sounds", "volume sound ringtone vibrate media" },
	{ "battery", "battery", "power saver charge" },
	{ "keyboard", "keyboard", "typing key height key sound" },
	{ "haptics", "haptics", "vibration feedback" },
	{ "quick", "notifications + actions", "quick actions action centre" },
	{ "date", "date + time", "clock time zone" },
	{ "about", "about", "phone version software information" },
	{ "cpu", "processor", "cpu governor performance" },
	{ "gpu", "graphics", "gpu governor" },
	{ "vm", "memory", "ram zram swap" },
	{ "perf", "performance", "speed profile" },
	{ "dev", "developer", "debug touches slow motion" },
};

/* How well `text` answers the query: its start 300, a word's start 200,
 * anywhere 100, not at all 0. Both already lower case. */
static int hyper_score(const char *text, const char *q) {
	char low[256];
	size_t n = 0;
	for (; text[n] && n + 1 < sizeof(low); n++) {
		low[n] = (char)tolower((unsigned char)text[n]);
	}
	low[n] = 0;
	const char *at = strstr(low, q);
	if (!at) {
		return 0;
	}
	if (at == low) {
		return 300;
	}
	for (const char *w = low; (w = strstr(w, q)); w++) {
		if (w == low || w[-1] == ' ' || w[-1] == '-' || w[-1] == '_' || w[-1] == '.') {
			return 200;
		}
	}
	return 100;
}

static void hyper_files_read(struct zt_server *server, const char *dir, int depth) {
	DIR *d = opendir(dir);
	struct dirent *e;
	while (d && (e = readdir(d)) && server->n_hyper_files < 3000) {
		if (e->d_name[0] == '.') {
			continue;
		}
		char path[256];
		if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path)) {
			continue;
		}
		snprintf(server->hyper_files[server->n_hyper_files++], 256, "%s", path);
		if (depth < 4 && e->d_type == DT_DIR) {
			hyper_files_read(server, path, depth + 1);
		}
	}
	if (d) {
		closedir(d);
	}
}

static void hyper_add(struct zt_server *server, int kind, int score, int item, const char *title,
		const char *sub, const char *icon, const char *arg) {
	if (server->n_hyper >= HYPER_MAX) {
		/* full: a better one takes the place of the weakest of its kind */
		int weakest = -1;
		for (int i = 0; i < server->n_hyper; i++) {
			struct hyper_hit *h = &server->hyper_hits[i];
			if (h->kind == kind && h->score < score && (weakest < 0 || h->score < server->hyper_hits[weakest].score)) {
				weakest = i;
			}
		}
		if (weakest < 0) {
			return;
		}
		server->hyper_hits[weakest] = server->hyper_hits[--server->n_hyper];
	}
	struct hyper_hit *h = &server->hyper_hits[server->n_hyper++];
	memset(h, 0, sizeof(*h));
	h->kind = kind;
	h->score = score;
	h->item = item;
	snprintf(h->title, sizeof(h->title), "%s", title);
	snprintf(h->sub, sizeof(h->sub), "%s", sub);
	snprintf(h->icon, sizeof(h->icon), "%s", icon);
	snprintf(h->arg, sizeof(h->arg), "%s", arg);
}

static int hyper_order(const void *a, const void *b) {
	const struct hyper_hit *x = a, *y = b;
	if (x->kind != y->kind) {
		return x->kind - y->kind;
	}
	if (x->score != y->score) {
		return y->score - x->score;
	}
	return strcasecmp(x->title, y->title);
}

void hyper_search(struct zt_server *server) {
	server->n_hyper = 0;
	server->hyper_scroll = 0;
	char q[128];
	size_t n = 0;
	for (const char *c = server->hyper_q; *c == ' '; c++) {
		;
	}
	for (const char *c = server->hyper_q; *c && n + 1 < sizeof(q); c++) {
		q[n++] = (char)tolower((unsigned char)*c);
	}
	while (n > 0 && q[n - 1] == ' ') {
		n--;
	}
	q[n] = 0;
	if (!q[0]) {
		return;
	}
	for (int i = 0; i < server->n_items; i++) {
		struct app_item *it = &server->items[i];
		int sc = it->header ? 0 : hyper_score(it->name, q);
		if (sc) {
			char icon[80];
			snprintf(icon, sizeof(icon), "@%s", it->key);
			hyper_add(server, HK_APP, sc + 20, i, it->name, "app", icon, it->command);
		}
	}
	for (size_t i = 0; i < sizeof(HYPER_SETTINGS) / sizeof(HYPER_SETTINGS[0]); i++) {
		int sc = hyper_score(HYPER_SETTINGS[i].title, q);
		int sw = hyper_score(HYPER_SETTINGS[i].words, q);
		if (sw > sc) {
			sc = sw - 50;
		}
		if (sc > 0) {
			hyper_add(server, HK_SETTING, sc, -1, HYPER_SETTINGS[i].title,
				"settings", "gear", HYPER_SETTINGS[i].page);
		}
	}
	const char *home = getenv("HOME");
	size_t home_len = home ? strlen(home) : 0;
	for (int i = 0; i < server->n_hyper_files; i++) {
		const char *path = server->hyper_files[i], *base = strrchr(path, '/');
		base = base ? base + 1 : path;
		int sc = hyper_score(base, q);
		if (!sc) {
			continue;
		}
		char where[160];
		size_t dir_len = (size_t)(base - path) - 1;
		if (home && strncmp(path, home, home_len) == 0) {
			snprintf(where, sizeof(where), "~%.*s", (int)(dir_len - home_len), path + home_len);
		} else {
			snprintf(where, sizeof(where), "%.*s", (int)dir_len, path);
		}
		const char *dot = strrchr(base, '.');
		const char *icon = !dot ? "folder" :
			!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") || !strcasecmp(dot, ".png") ||
			!strcasecmp(dot, ".webp") ? "photo" :
			!strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".flac") || !strcasecmp(dot, ".ogg") ||
			!strcasecmp(dot, ".m4a") || !strcasecmp(dot, ".wav") ? "music" : "pencil";
		hyper_add(server, HK_FILE, sc - 10, -1, base, where, icon, path);
	}
	char sub[160];
	snprintf(sub, sizeof(sub), "search the web for \"%.120s\"", server->hyper_q);
	hyper_add(server, HK_WEB, 1, -1, server->hyper_q, sub, "globe", server->hyper_q);
	qsort(server->hyper_hits, server->n_hyper, sizeof(server->hyper_hits[0]), hyper_order);
}

static void hyper_row(struct zt_server *server, cairo_t *cr, struct hyper_hit *h, double y, bool best) {
	double row = best ? HYPER_BEST_H : HYPER_ROW_H, sq = best ? 56 : 42, x = 12;
	zmc_app_badge_draw(cr, x, y + (row - sq) / 2, sq, server->accent, true);
	draw_glyph(server, cr, h->icon, h->title, x + sq / 2, y + row / 2, sq * 0.55);
	double tx = x + sq + 14, tw = area_w(server) - tx - 12;	/* (Hyperscan spans the apps' area) */
	bool light = shell_light(server);
	if (light) {
		/* the title is on the panel, not the square: the theme's ink (dark
		 * keeps the glyph's white, as it was) */
		set_rgb(cr, shell_fg_color(server));
	}
	draw_text(cr, h->title, FONT_SEMILIGHT, best ? ZT_FONT_HYPER_BEST : ZT_FONT_HYPER_HIT,
		tx, y + row / 2 - (best ? ZT_FONT_HYPER_BEST : ZT_FONT_HYPER_HIT), tw, 0, false);
	if (light) {
		cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_LIGHT);	/* the secondary grey on white */
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_DARK);
	}
	draw_text(cr, h->sub, FONT_REGULAR, ZT_FONT_HYPER_SUB, tx, y + row / 2 + 4, tw, 0, false);
	h->y0 = y;
	h->y1 = y + row;
}

/* The whole of it, from under the status bar to the nav bar. */
void draw_hyper(struct zt_server *server) {
	double w = area_w(server), h = area_h(server);	/* (the apps' area of the view) */
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
	bool light = shell_light(server);
	double ink = light ? 0 : 1, grey = light ? 0.38 : 0.65;
	set_rgb(cr, shell_bg_color(server));
	cairo_paint(cr);
	/* Stitch WP8 Search Center: ring + lowercase display title */
	set_rgb(cr, server->accent);
	cairo_set_line_width(cr, 2.5);
	cairo_arc(cr, ZT_MARGIN_HYPER + 12, 16 + 14, 10, 0, 2 * M_PI);
	cairo_stroke(cr);
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_text(cr, "hyperscan", FONT_LIGHT, ZT_FONT_HYPER_TITLE + 4, ZT_MARGIN_HYPER + 32, 10, 0, 0, false);

	/* Themed 2pt-bordered sharp search box */
	double bx = ZT_MARGIN_HYPER, bw = w - 2 * ZT_MARGIN_HYPER;
	if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
	cairo_rectangle(cr, bx, HYPER_BOX_Y, bw, HYPER_BOX_H);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, ink, ink, ink);
	cairo_set_line_width(cr, 2.0);
	cairo_rectangle(cr, bx + 1.0, HYPER_BOX_Y + 1.0, bw - 2.0, HYPER_BOX_H - 2.0);
	cairo_stroke(cr);
	if (server->hyper_q[0]) {
		cairo_set_source_rgb(cr, ink, ink, ink);
		draw_text(cr, server->hyper_q, FONT_REGULAR, ZT_FONT_HYPER_QUERY, bx + 10, HYPER_BOX_Y + 9, bw - 26, 0, false);
	} else {
		cairo_set_source_rgb(cr, grey, grey, grey);
		draw_text(cr, "search apps, settings, files and the web", FONT_REGULAR, ZT_FONT_HYPER_HINT, bx + 10,
			HYPER_BOX_Y + 11, bw - 26, 0, false);
	}
	double caret = bx + 10 + (server->hyper_q[0] ? text_width(server->hyper_q, FONT_REGULAR, ZT_FONT_HYPER_QUERY) + 1 : 0);
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, fmin(caret, bx + bw - 12), HYPER_BOX_Y + 9, 2.0, HYPER_BOX_H - 18);
	cairo_fill(cr);

	/* Panorama category filter tabs (all | apps | settings | files | web) */
	static const char *const tabs[5] = { "all", "apps", "settings", "files", "web" };
	double tx = ZT_MARGIN_HYPER, ty = 104.0;
	for (int t = 0; t < 5; t++) {
		bool active = (server->hyper_filter == t);
		double tw = text_width(tabs[t], active ? FONT_SEMIBOLD : FONT_REGULAR, ZT_FONT_HYPER_GROUP);
		if (active) cairo_set_source_rgb(cr, ink, ink, ink);
		else cairo_set_source_rgb(cr, grey, grey, grey);
		draw_text(cr, tabs[t], active ? FONT_SEMIBOLD : FONT_REGULAR, ZT_FONT_HYPER_GROUP, tx, ty + 2, 0, 0, false);
		if (active) {
			set_rgb(cr, server->accent);
			cairo_rectangle(cr, tx, ty + 24, tw, 2.0);
			cairo_fill(cr);
		}
		tx += tw + 16.0;
	}

	/* Results area clipped beneath category tabs */
	cairo_rectangle(cr, 0, HYPER_LIST_Y - 6, w, h - HYPER_LIST_Y + 6);
	cairo_clip(cr);
	double y = HYPER_LIST_Y - server->hyper_scroll;
	if (!server->hyper_q[0]) {
		static const struct { const char *title, *sub, *icon; } quick[4] = {
			{ "Settings", "system & theme", "gear" },
			{ "Files", "local storage", "folder" },
			{ "Phone", "history & dialer", "call" },
			{ "Messages", "threads & SMS", "chat" },
		};
		set_rgb(cr, server->accent);
		draw_text(cr, "QUICK ACCESS", FONT_SEMIBOLD, ZT_FONT_HYPER_GROUP - 2, ZT_MARGIN_HYPER, y, 0, 0, false);
		y += 24;
		double gap = 8.0, cw = (w - 2 * ZT_MARGIN_HYPER - gap) / 2.0, ch = 72.0;
		for (int i = 0; i < 4; i++) {
			double qx = ZT_MARGIN_HYPER + (i % 2) * (cw + gap);
			double qy = y + (i / 2) * (ch + gap);
			if (i == 0 || i == 3) set_rgb(cr, server->accent);
			else if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
			else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
			cairo_rectangle(cr, qx, qy, cw, ch);
			cairo_fill(cr);
			double qink = (i == 0 || i == 3) ? 1.0 : ink;
			cairo_set_source_rgb(cr, qink, qink, qink);
			draw_icon(cr, quick[i].icon, qx + 16, qy + 18, 16);
			draw_text(cr, quick[i].title, FONT_SEMIBOLD, ZT_FONT_HYPER_HINT, qx + 10, qy + 34, cw - 20, 0, false);
			cairo_set_source_rgba(cr, qink, qink, qink, 0.78);
			draw_text(cr, quick[i].sub, FONT_REGULAR, ZT_FONT_HYPER_SUB - 1, qx + 10, qy + 52, cw - 20, 0, false);
		}
		y += 2 * ch + gap + 18;
		cairo_set_source_rgb(cr, grey, grey, grey);
		draw_text(cr, "Type to search everything on this phone.", FONT_REGULAR, ZT_FONT_HYPER_HINT,
			ZT_MARGIN_HYPER, y, w - 2 * ZT_MARGIN_HYPER, 0, false);
	}
	static const char *names[HK_KINDS] = { "apps", "settings", "files", "web" };
	int filter = server->hyper_filter;
	/* the best match: the strongest of all, above the groups */
	int best = -1;
	for (int i = 0; i < server->n_hyper; i++) {
		server->hyper_hits[i].y0 = server->hyper_hits[i].y1 = -1;
		if (filter != 0 && server->hyper_hits[i].kind != filter - 1) continue;
		if (server->hyper_hits[i].kind != HK_WEB &&
				(best < 0 || server->hyper_hits[i].score > server->hyper_hits[best].score)) {
			best = i;
		}
	}
	if (best >= 0) {
		set_rgb(cr, server->accent);
		draw_text(cr, "best match", FONT_SEMIBOLD, ZT_FONT_HYPER_GROUP, ZT_MARGIN_HYPER, y, 0, 0, false);
		y += 30;
		hyper_row(server, cr, &server->hyper_hits[best], y, true);
		y += HYPER_BEST_H + 18;
	}
	for (int k = 0; k < HK_KINDS; k++) {
		if (filter != 0 && k != filter - 1) continue;
		int shown = 0, total = 0;
		for (int i = 0; i < server->n_hyper; i++) {
			if (server->hyper_hits[i].kind == k && i != best) {
				total++;
			}
		}
		if (!total) {
			continue;
		}
		set_rgb(cr, server->accent);
		draw_text(cr, names[k], FONT_SEMIBOLD, ZT_FONT_HYPER_GROUP, ZT_MARGIN_HYPER, y, 0, 0, false);
		y += 30;
		for (int i = 0; i < server->n_hyper && shown < HYPER_GROUP; i++) {
			if (server->hyper_hits[i].kind != k || i == best) {
				continue;
			}
			hyper_row(server, cr, &server->hyper_hits[i], y, false);
			y += HYPER_ROW_H;
			shown++;
		}
		if (total > shown) {
			char more[48];
			snprintf(more, sizeof(more), "and %d more", total - shown);
			cairo_set_source_rgb(cr, grey, grey, grey);
			draw_text(cr, more, FONT_REGULAR, ZT_FONT_HYPER_MORE, 68, y + 2, 0, 0, false);
			y += 24;
		}
		y += 14;
	}
	server->hyper_content_h = y + server->hyper_scroll - HYPER_LIST_Y;
	if (!g_dump_name || strcmp(g_dump_name, "hyperscan-query") != 0) {
		g_dump_name = "hyperscan";
	}
	zt_buffer_show(server, &server->hyper_layer, buffer, cr, w, h);
}

void hyper_open(struct zt_server *server) {
	if (server->hyper) {
		return;
	}
	if (!server->hyper_hits) {
		server->hyper_hits = calloc(HYPER_MAX, sizeof(*server->hyper_hits));
		server->hyper_files = calloc(3000, sizeof(*server->hyper_files));
		if (!server->hyper_hits || !server->hyper_files) {
			return;
		}
	}
	server->hyper = true;
	server->hyper_q[0] = 0;
	server->n_hyper = 0;
	server->hyper_scroll = 0;
	server->n_hyper_files = 0;
	const char *home = getenv("HOME");
	static const char *dirs[] = { "Documents", "Downloads", "Pictures", "Music", "Videos", "Desktop" };
	for (size_t i = 0; home && i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		char dir[256];
		snprintf(dir, sizeof(dir), "%s/%s", home, dirs[i]);
		hyper_files_read(server, dir, 0);
	}
	draw_hyper(server);
	server->hyper_t = 0;
	animate(server, &server->hyper_t, 1.0f, ZT_ANIM_HYPER_OPEN_MS, 0, false);
	server->osk_terminal = false;
	osk_show(server, true);
	wlr_log(WLR_INFO, "hyperscan: open (%d files)", server->n_hyper_files);
}

void hyper_close(struct zt_server *server) {
	if (!server->hyper) {
		return;
	}
	server->hyper = false;
	animate(server, &server->hyper_t, 0.0f, ZT_ANIM_HYPER_CLOSE_MS, 0, true);
	if (!server->osk_terminal) {
		osk_show(server, false);
	}
	damage(server);
}

static void hyper_launch(struct zt_server *server, struct hyper_hit *h) {
	hap(server, HAP_TAP, HG_APPS);
	struct hyper_hit hit = *h;	/* the list goes with the close */
	hyper_close(server);
	char cmd[300];
	switch (hit.kind) {
	case HK_APP:
		if (hit.item >= 0 && hit.item < server->n_items) {
			launch_item(server, hit.item);
		}
		break;
	case HK_SETTING:
		snprintf(cmd, sizeof(cmd), "ztsettings %s", hit.arg);
		launch(server, cmd);
		break;
	case HK_FILE:
		run_detached("xdg-open", hit.arg, NULL, NULL);
		break;
	case HK_WEB: {
		char url[700] = "https://duckduckgo.com/?q=";
		size_t n = strlen(url);
		for (const unsigned char *c = (const unsigned char *)hit.arg; *c && n + 4 < sizeof(url); c++) {
			if (isalnum(*c) || *c == '-' || *c == '_' || *c == '.') {
				url[n++] = (char)*c;
			} else if (*c == ' ') {
				url[n++] = '+';
			} else {
				n += (size_t)snprintf(url + n, 4, "%%%02X", *c);
			}
		}
		url[n] = 0;
		run_detached("xdg-open", url, NULL, NULL);
		break;
	}
	}
}

/* A key from the on-screen keyboard while Hyperscan is open. */
static void hyper_key(struct zt_server *server, struct osk_key *key) {
	size_t len = strlen(server->hyper_q);
	if (key->keycode == KEY_BACKSPACE) {
		while (len > 0 && ((unsigned char)server->hyper_q[len - 1] & 0xc0) == 0x80) {
			len--;
		}
		server->hyper_q[len > 0 ? len - 1 : 0] = 0;
	} else if (key->keycode == KEY_ENTER) {
		int best = -1;
		for (int i = 0; i < server->n_hyper; i++) {
			if (best < 0 || server->hyper_hits[i].score > server->hyper_hits[best].score) {
				best = i;
			}
		}
		if (best >= 0) {
			hyper_launch(server, &server->hyper_hits[best]);
		}
		return;
	} else if (key->keycode == KEY_SPACE) {
		if (len + 1 < sizeof(server->hyper_q)) {
			server->hyper_q[len] = ' ';
			server->hyper_q[len + 1] = 0;
		}
	} else if (key->label && key->label[0] && len + strlen(key->label) < sizeof(server->hyper_q)) {
		strcat(server->hyper_q, key->label);
	} else {
		return;
	}
	hyper_search(server);
	draw_hyper(server);
	damage(server);
}

/* A tap on it at (x, y) on the screen. */
void hyper_tap(struct zt_server *server, double x, double y) {
	double ly = y - area_y(server);
	if (ly >= HYPER_BOX_Y && ly < HYPER_BOX_Y + HYPER_BOX_H) {
		if (!server->osk_visible) {
			osk_show(server, true);
		}
		return;
	}
	/* Category filter tabs */
	if (ly >= 100.0 && ly < 134.0) {
		static const char *const tabs[5] = { "all", "apps", "settings", "files", "web" };
		double tx = ZT_MARGIN_HYPER;
		for (int t = 0; t < 5; t++) {
			bool active = (server->hyper_filter == t);
			double tw = text_width(tabs[t], active ? FONT_SEMIBOLD : FONT_REGULAR, ZT_FONT_HYPER_GROUP);
			if (x >= tx - 6.0 && x < tx + tw + 10.0) {
				if (server->hyper_filter != t) {
					server->hyper_filter = t;
					server->hyper_scroll = 0;
					hap(server, HAP_TAP, HG_SYSTEM);
					draw_hyper(server);
					damage(server);
				}
				return;
			}
			tx += tw + 16.0;
		}
		return;
	}
	/* Quick access 2x2 grid when query is empty */
	if (!server->hyper_q[0]) {
		static const char *const qcmd[4] = { "ztsettings", "ztfiles", "ztphone", "ztmessages" };
		double w = area_w(server), gap = 8.0, cw = (w - 2 * ZT_MARGIN_HYPER - gap) / 2.0, ch = 72.0;
		double qy0 = HYPER_LIST_Y + 24.0;
		for (int i = 0; i < 4; i++) {
			double qx = ZT_MARGIN_HYPER + (i % 2) * (cw + gap);
			double qy = qy0 + (i / 2) * (ch + gap);
			if (x >= qx && x < qx + cw && ly >= qy && ly < qy + ch) {
				hap(server, HAP_TAP, HG_APPS);
				hyper_close(server);
				launch(server, qcmd[i]);
				return;
			}
		}
		return;
	}
	for (int i = 0; i < server->n_hyper; i++) {
		struct hyper_hit *h = &server->hyper_hits[i];
		if (h->y1 > h->y0 && ly >= h->y0 && ly < h->y1 && ly >= HYPER_LIST_Y - 6) {
			hyper_launch(server, h);
			return;
		}
	}
}

void keyboard_sound(struct zt_server *server, const struct osk_key *key) {
    if (!server->key_sound) return;
    ui_sound(server, key->keycode == KEY_SPACE ? UIS_SPACE :
        key->action != ACT_CHAR || key->keycode == KEY_BACKSPACE || key->keycode == KEY_ENTER ?
        UIS_FUNCTION : UIS_KEY);
}

void osk_activate(struct zt_server *server, int index) {
	if (index < 0 || index >= server->n_keys) return;
	struct osk_key *key = &server->keys[index];
	if (server->hyper && key->action == ACT_CHAR) {
		hyper_key(server, key);
		if (server->osk_shift || server->osk_ctrl || server->osk_alt) server->osk_base_dirty = true;
		server->osk_shift = server->osk_ctrl = server->osk_alt = false;
		return;
	}
	if (!server->shown && server->searching && key->action == ACT_CHAR) {
		search_key(server, key);
		if (server->osk_shift || server->osk_ctrl || server->osk_alt) server->osk_base_dirty = true;
		server->osk_shift = server->osk_ctrl = server->osk_alt = false;
		return;
	}
	switch (key->action) {
	case ACT_SHIFT:
		server->osk_shift = !server->osk_shift;
		server->osk_base_dirty = true;
		break;
	case ACT_CTRL:
		server->osk_ctrl = !server->osk_ctrl;
		server->osk_base_dirty = true;
		break;
	case ACT_ALT:
		server->osk_alt = !server->osk_alt;
		server->osk_base_dirty = true;
		break;
	case ACT_EMOJI:
		server->osk_emoji = !server->osk_emoji;
		server->osk_shift = false;
		osk_layout(server);
		break;
	case ACT_PAGE:
		server->osk_emoji = false;
		server->osk_symbols = !server->osk_symbols;
		server->osk_shift = false;
		osk_layout(server);
		break;
	case ACT_CHAR:
        if (server->auth_active) {
            const xkb_keysym_t *syms = NULL;
            int level = key->shift || server->osk_shift ? 1 : 0;
            int n = xkb_keymap_key_get_syms_by_level(server->vkbd.keymap, key->keycode+8, 0, level, &syms);
            char text[64] = "";
            if (n > 0) xkb_keysym_to_utf8(syms[0], text, sizeof(text));
            auth_input(server, key->keycode, text);
            if (server->osk_shift) server->osk_base_dirty = true;
            server->osk_shift = server->osk_ctrl = server->osk_alt = false;
            server->key_prefix[0] = 0;
            break;
        }
		if (!osk_commit_text(server, key->keycode, key->shift || server->osk_shift)) {
			vkbd_send(server, key->keycode, key->shift || server->osk_shift);
		}
		size_t n = strlen(server->key_prefix);
        if (key->keycode == KEY_BACKSPACE) {
            if (n) server->key_prefix[n - 1] = 0;
        } else if (key->label && key->label[0] >= 'a' && key->label[0] <= 'z' && !key->label[1]) {
            if (n + 1 < sizeof(server->key_prefix)) {
                server->key_prefix[n] = key->label[0]; server->key_prefix[n + 1] = 0;
            }
        } else server->key_prefix[0] = 0;
		/* shift, ctrl and alt apply to one key, then let go */
		if (server->osk_shift || server->osk_ctrl || server->osk_alt) server->osk_base_dirty = true;
		server->osk_shift = server->osk_ctrl = server->osk_alt = false;
		break;
	}
}

#define KEY_REPEAT_MS		60
/* backspace held down: once it has been held a moment it deletes again and
 * again until the finger lifts or slides off it */
int key_repeat_fired(void *data) {
	struct zt_server *server = data;
	int i = server->repeat_index;
	if (i < 0 || server->osk_pressed != i || !server->osk_visible || i >= server->n_keys ||
			server->keys[i].keycode != KEY_BACKSPACE) {
		server->repeat_index = -1;
		return 0;
	}
	osk_activate(server, i);
	server->repeated = true;
	wl_event_source_timer_update(server->key_repeat_timer, KEY_REPEAT_MS);
	return 0;
}

