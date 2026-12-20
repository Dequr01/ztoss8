#include "ztmetro_internal.h"
#include "zt_applist.h"

/* ---- the app list ----------------------------------------------------------- */

double text_width(const char *text, const char *font, double size) {
	if (dots()) {
		return dm_type_width(text, size);
	}
	static cairo_surface_t *surface;
	static cairo_t *cr;
	if (!cr) {
		surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
		cr = cairo_create(surface);
	}
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = pango_font_description_from_string(font);
	pango_font_description_set_absolute_size(desc, size * PANGO_SCALE);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_text(layout, text, -1);
	int w, h;
	pango_layout_get_pixel_size(layout, &w, &h);
	pango_font_description_free(desc);
	g_object_unref(layout);
	return w;
}

double list_margin(struct zt_server *server) {
	return LIST_LEFT;
}

/* Start laid out sideways: across the landscape view, scrolling along x */
bool start_land(struct zt_server *server) {
	return server->orient % 180 != 0;
}

/* the list's search box top, in the view (SEARCH_BOX_Y upright) */
int search_box_y(struct zt_server *server) {
	return area_y(server) + 12;
}

/* One row: the application's glyph on a square of the accent colour and its
 * name beside it; or a letter, lower case in the corner of its square. */
void draw_item(struct zt_server *server, int i) {
	struct app_item *it = &server->items[i];
	double max = server->width - list_margin(server) - 8;
	double w = it->header ? LIST_ICON :
		fmin(max, LIST_ICON + 13 + text_width(it->name, FONT_SEMILIGHT, ZT_FONT_LIST_APP) + 6);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, LIST_ICON, &cr);
	set_rgb(cr, server->accent);
	if (it->header) {
		cairo_set_line_width(cr, 1.5);
		cairo_rectangle(cr, 0.75, 0.75, LIST_ICON - 1.5, LIST_ICON - 1.5);
		cairo_stroke(cr);
		draw_text(cr, it->name, FONT_SEMILIGHT, ZT_FONT_LIST_LETTER, 4, LIST_ICON - 38, 0, 0, false);
	} else {
		cairo_rectangle(cr, 0, 0, LIST_ICON, LIST_ICON);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		char icon[80];
		snprintf(icon, sizeof(icon), "@%s", it->key);
		draw_glyph(server, cr, icon, it->name, LIST_ICON / 2.0, LIST_ICON / 2.0, 25);
		if (g_wd_badge && wd_command(it->command)) {
			/* (the runtime's badge in the square's corner, in its ink) */
			cairo_set_source_rgb(cr, 1, 1, 1);
			wd_badge_glyph(cr, g_wd_badge, LIST_ICON - 15, 3, 12);
		}
		set_rgb(cr, shell_fg_color(server));	/* the name: themed, dark on light */
		draw_text(cr, it->name, FONT_SEMILIGHT, ZT_FONT_LIST_APP, LIST_ICON + 13, 7, w - LIST_ICON - 13, 0, false);
	}
	zt_buffer_show(server, &it->layer, buffer, cr, w, LIST_ICON);
}

double scroll_max(struct zt_server *server, bool list);

/* ---- the app list's letters: Swivel over the list ----------------------------
 * The same numbers and motion as ZrnMetroCore's (core/zrnboard.h), on the
 * shell's own quads: one texture, kept until the letters or accent change, so
 * opening again is nothing but the motion. Metro only:
 * DotMatrix's launcher has its own letter index, in dots. */

double board_side(struct zt_server *server) {
	return (server->width - 2 * BOARD_MARGIN - (ZB_COLS - 1) * ZB_GAP) / ZB_COLS;
}

/* Landscape: the letters seven across and four down, as big as fit the apps'
 * area, centred across it. Cell i's top left (view points) and side. (The
 * texture keeps its upright layout: only where each cell is drawn changes.) */
#define BOARD_LAND_COLS	7
void board_cell_land(struct zt_server *server, int i, double *x, double *y, double *side) {
	int cols = BOARD_LAND_COLS, rows = (ZB_CELLS + cols - 1) / cols;
	double s = fmin((area_w(server) - 2 * BOARD_MARGIN - (cols - 1) * ZB_GAP) / cols,
		(area_h(server) - ZB_TOP - BOARD_MARGIN - (rows - 1) * ZB_GAP) / rows);
	double x0 = area_x(server) + (area_w(server) - (cols * s + (cols - 1) * ZB_GAP)) / 2;
	*x = x0 + (i % cols) * (s + ZB_GAP);
	*y = area_y(server) + ZB_TOP + (i / cols) * (s + ZB_GAP);
	*side = s;
}

void board_open(struct zt_server *server) {
	if (server->board_state || !server->n_items) {
		return;
	}
	double trace0 = ftrace_clock();
	memset(server->board_live, 0, sizeof(server->board_live));
	for (int i = 0; i < server->n_items; i++) {
		struct app_item *it = &server->items[i];
		if (it->header) {
			for (int c = 0; c < 27; c++) {
				if (zb_letter(c) == it->name[0]) server->board_live[c] = true;
			}
		}
	}
	double side = board_side(server);
	/* the dim cells and letters are core/zrnboard.h's on the dark theme; in
	 * light the shell's own: a light grey cell with a dark grey letter (the
	 * lit ones are the accent with white in both) */
	bool light = shell_light(server);
	if (!server->board_layer.tex || server->board_drawn_accent != (unsigned)server->accent ||
			server->board_drawn_light != light ||
			memcmp(server->board_live, server->board_drawn, sizeof(server->board_live))) {
		cairo_t *cr;
		double pitch = side + ZB_GAP;
		struct zt_buffer *buffer = zt_buffer_create(server, server->width, ZB_ROWS * pitch - ZB_GAP, &cr);
		for (int i = 0; i < ZB_CELLS; i++) {
			double x = BOARD_MARGIN + (i % ZB_COLS) * pitch, top = (i / ZB_COLS) * pitch;
			bool has = server->board_live[i];
			if (has) {
				set_rgb(cr, server->accent);
			} else if (light) {
				cairo_set_source_rgb(cr, ZT_RGB_LIGHT_CELL);
			} else {
				set_rgb(cr, ZB_DIM_RGB);
			}
			cairo_rectangle(cr, x, top, side, side);
			cairo_fill(cr);
			double k = has ? 1 : light ? 0.40 : ZB_DIM_TEXT;
			cairo_set_source_rgb(cr, k, k, k);
			if (i < 27) {
				char text[2] = { zb_letter(i), 0 };
				draw_text(cr, text, FONT_SEMILIGHT, ZB_FONT, x + ZB_INSET, top + side - ZB_INSET - ZB_FONT * 1.2,
					0, 0, false);
			} else {
				double gr = 11, cx = x + ZB_INSET + gr, cy = top + side - ZB_INSET - gr;
				cairo_set_line_width(cr, 1.5);
				cairo_arc(cr, cx, cy, gr, 0, 2 * M_PI);
				cairo_stroke(cr);
				cairo_save(cr);
				cairo_translate(cr, cx, cy);
				cairo_scale(cr, 0.45, 1);
				cairo_arc(cr, 0, 0, gr, 0, 2 * M_PI);
				cairo_restore(cr);
				cairo_stroke(cr);
				cairo_move_to(cr, cx - gr, cy);
				cairo_line_to(cr, cx + gr, cy);
				cairo_stroke(cr);
			}
		}
		zt_buffer_show(server, &server->board_layer, buffer, cr, server->width, ZB_ROWS * pitch - ZB_GAP);
		memcpy(server->board_drawn, server->board_live, sizeof(server->board_live));
		server->board_drawn_accent = (unsigned)server->accent;
		server->board_drawn_light = light;
	}
	server->list_v = 0;
	motion_lease(now_ms() + (uint32_t)(zb_delay(ZB_CELLS - 1) + ZB_RB_IN_MS));	/* as for any other animation */
	ftrace_mark(server, "board_open", ftrace_clock() - trace0);
	server->board_state = 1;
	server->board_start = now_ms();
	server->board_clock_waits = true;
	damage(server);
}

void board_go(struct zt_server *server, int i);

void board_close(struct zt_server *server) {
	if (server->board_state == 1 || server->board_state == 2) {
		/* closed on its way in: each tile goes from the angle it has */
		server->board_came_ms = server->board_state == 1 ? (uint32_t)(now_ms() - server->board_start) : HUGE_VAL;
		server->board_state = 3;
		motion_lease(now_ms() + (uint32_t)(zb_delay(ZB_CELLS - 1) + ZB_RB_OUT_MS));
		server->board_start = now_ms();
		server->board_clock_waits = true;
		damage(server);
	}
}

/* A lift on the letters: a lit one moves the list there at once, and the rows
 * go with the list showing under them. Anything else does nothing. */
void board_tap(struct zt_server *server, double x, double y) {
	if (server->board_state != 1 && server->board_state != 2) {
		return;
	}
	double side = board_side(server), pitch = side + ZB_GAP;
	int i = -1;
	if (start_land(server)) {
		/* landscape: whichever cell is under it */
		for (int k = 0; k < ZB_CELLS; k++) {
			double cx, cy, cs;
			board_cell_land(server, k, &cx, &cy, &cs);
			if (x >= cx && x < cx + cs && y >= cy && y < cy + cs) {
				i = k;
				break;
			}
		}
		if (i < 0) {
			return;
		}
	} else {
	double px = x - BOARD_MARGIN, py = y - STATUS_H - ZB_TOP;
	if (px < 0 || py < 0) {
		return;
	}
	int c = (int)(px / pitch), r = (int)(py / pitch);
	if (c >= ZB_COLS || r >= ZB_ROWS || px - c * pitch >= side || py - r * pitch >= side) {
		return;
	}
	i = r * ZB_COLS + c;
	}
	if (!server->board_live[i]) {
		return;
	}
	if (server->board_state == 1 &&
			(server->board_clock_waits ||
			(uint32_t)(now_ms() - server->board_start) < zb_delay(i) + ZB_TAP_READY_MS)) {
		return;	/* not where it looks yet: a double tap must not choose */
	}
	board_go(server, i);
}

/* Cell `i` chosen: the list goes there and the board leaves. */
void board_go(struct zt_server *server, int i) {
	hap(server, HAP_TAP, HG_NAV);
	ftrace_mark(server, "board_go", 0);
	for (int k = 0; k < server->n_items; k++) {
		struct app_item *it = &server->items[k];
		if (it->header && it->name[0] == zb_letter(i)) {
			double at = it->y0 - LIST_TOP, max = scroll_max(server, true);
			server->list_scroll = at < 0 ? 0 : at > max ? max : at;
			break;
		}
	}
	board_close(server);
}

/* The rows' places: all of them under their letters, or, while something is
 * searched for, only the applications whose names hold it, one after
 * another under the search box. */
void list_relayout(struct zt_server *server) {
	/* (searching: under the box, which does not move) */
	double y = server->searching ? SEARCH_BOX_Y - STATUS_H + SEARCH_BOX_H + 14 : LIST_TOP;
	for (int i = 0; i < server->n_items; i++) {
		struct app_item *it = &server->items[i];
		if (!server->searching) {
			it->hidden = false;
			it->y = it->y0;
			y = it->y0 + LIST_ROW_H;
			continue;
		}
		it->hidden = it->header || !strcasestr(it->name, server->search);
		if (!it->hidden) {
			it->y = y;
			y += LIST_ROW_H;
		}
	}
	server->list_h = y + 40;
	server->list_scroll = 0;
	server->list_v = 0;
	damage(server);
}

/* The two round buttons: a circle with an arrow to the right, and one with a
 * magnifying glass. */
void draw_rounds(struct zt_server *server) {
	for (int k = 0; k < 2; k++) {
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, ROUND, ROUND, &cr);
		double c = ROUND / 2.0;
		set_rgb(cr, shell_fg_color(server));	/* on Start's and the list's base: themed */
		cairo_set_line_width(cr, 2);
		cairo_arc(cr, c, c, c - 1.5, 0, 2 * M_PI);
		cairo_stroke(cr);
		if (k == 0) {
			cairo_move_to(cr, c - 7, c);
			cairo_line_to(cr, c + 7, c);
			cairo_move_to(cr, c + 1, c - 6);
			cairo_line_to(cr, c + 7, c);
			cairo_line_to(cr, c + 1, c + 6);
		} else {
			cairo_arc(cr, c + 2, c - 2, 6, 0, 2 * M_PI);
			cairo_move_to(cr, c - 2.2, c + 2.2);
			cairo_line_to(cr, c - 8, c + 8);
		}
		cairo_stroke(cr);
		zt_buffer_show(server, k == 0 ? &server->round_arrow : &server->round_search, buffer, cr,
			ROUND, ROUND);
	}
}

/* What is being searched for: a white box across the screen with a caret
 * after the letters, "search" in grey while there are none, and a magnifying
 * glass at its right. It stays where it is; what it finds scrolls under it. */
void draw_search(struct zt_server *server) {
	double w = area_w(server) - 32, h = SEARCH_BOX_H;	/* (across the apps' area) */
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_paint(cr);
	if (shell_light(server)) {
		/* white on the white list: an edge in the theme's ink */
		set_rgb(cr, shell_fg_color(server));
		cairo_set_line_width(cr, 2);
		cairo_rectangle(cr, 1, 1, w - 2, h - 2);
		cairo_stroke(cr);
	}
	double tw = server->search[0] ? text_width(server->search, FONT_REGULAR, ZT_FONT_SEARCH_INPUT) : 0;
	if (server->search[0]) {
		cairo_set_source_rgb(cr, 0, 0, 0);
		draw_text(cr, server->search, FONT_REGULAR, ZT_FONT_SEARCH_INPUT, 10, 8, w - 52, 0, false);
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_PLACEHOLDER);
		draw_text(cr, "search", FONT_REGULAR, ZT_FONT_SEARCH_INPUT, 10, 8, w - 52, 0, false);
	}
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, 10 + fmin(tw, w - 54) + 1, 9, 2, h - 18);
	cairo_fill(cr);
	/* the glass */
	cairo_set_source_rgb(cr, ZT_RGB_SEARCH_GLYPH);
	cairo_set_line_width(cr, 2.2);
	cairo_arc(cr, w - 20, h / 2 - 2, 6.5, 0, 2 * M_PI);
	cairo_stroke(cr);
	cairo_move_to(cr, w - 24.5, h / 2 + 3);
	cairo_line_to(cr, w - 30, h / 2 + 9);
	cairo_stroke(cr);
	zt_buffer_show(server, &server->search_layer, buffer, cr, w, h);
}

/*
 * The list ztapps keeps in ~/.cache/ztmetro/apps (name|glyph|command|desktop path, in
 * order), read again whenever it says "apps" on the control pipe: every
 * application installed on the phone, under its letter.
 */
void load_apps(struct zt_server *server) {
	char path[640], line[1600];
	cache_path(path, sizeof(path), "apps");
	FILE *f = fopen(path, "r");
	if (!f) {
		return;
	}
	if (!server->items) {
		server->items = calloc(MAX_ITEMS, sizeof(*server->items));
		if (!server->items) {
			fclose(f);
			return;
		}
	}
	for (int i = 0; i < MAX_ANIMS; i++) {
		float *v = server->anims[i].value;
		if (server->anims[i].active && (void *)v >= (void *)server->items &&
				(void *)v < (void *)(server->items + MAX_ITEMS)) {
			server->anims[i].active = false;
		}
	}
	if (gl_begin(server)) {
		for (int i = 0; i < server->n_items; i++) {
			if (server->items[i].layer.tex) {
				glDeleteTextures(1, &server->items[i].layer.tex);
			}
		}
		gl_end(server);
	}
	memset(server->items, 0, MAX_ITEMS * sizeof(*server->items));
	server->n_items = 0;
	server->tapped_item = -1;
	server->menu_open = false;
	server->menu_t = 0;
	glyphs_forget(server);
	double y = LIST_TOP;
	char letter = 0;
	while (fgets(line, sizeof(line), f) && server->n_items < MAX_ITEMS - 1) {
		line[strcspn(line, "\n")] = 0;
		char *key = strchr(line, '|'), *command = key ? strchr(key + 1, '|') : NULL;
		if (!command || !line[0]) {
			continue;
		}
		*key++ = 0;
		*command++ = 0;
		char *desktop_path = strrchr(command, '|');
		if (desktop_path) *desktop_path++ = 0;
		char first = line[0] >= 'a' && line[0] <= 'z' ? (char)(line[0] - 'a' + 'A') : line[0];
		if (first < 'A' || first > 'Z') {
			first = '#';
		}
		if (first != letter) {
			letter = first;
			struct app_item *head = &server->items[server->n_items++];
			head->header = true;
			head->name[0] = first == '#' ? '#' : (char)(first - 'A' + 'a');
			head->y = head->y0 = y;
			head->press = 1.0f;
			y = head->y + LIST_ROW_H;
		}
		struct app_item *it = &server->items[server->n_items++];
		snprintf(it->name, sizeof(it->name), "%.*s", (int)sizeof(it->name) - 1, line);
		snprintf(it->key, sizeof(it->key), "%s", key);
		snprintf(it->command, sizeof(it->command), "%s", command);
		if (desktop_path) snprintf(it->desktop_path, sizeof(it->desktop_path), "%s", desktop_path);
		it->y = it->y0 = y;
		it->press = 1.0f;
		y += LIST_ROW_H;
	}
	fclose(f);
	server->list_h = y + 40;
	if (server->searching) {
		list_relayout(server);
	}
	wlr_log(WLR_INFO, "app list: %d rows", server->n_items);
	/* tiles pinned from the list may have waited for their glyphs */
	if (server->width > 0) {
		for (int i = 0; i < server->n_tiles; i++) {
			if (server->tiles[i].icon[0] == '@') {
				draw_tile(server, i);
			}
		}
		server->moving = true;	/* the rows near the screen are drawn over the next frames */
		damage(server);
	}
	retro_setup(server);
	retro_apps(server);
}

/* The letter pinned at the top of the app list while its rows pass: which item
 * it is, and how far down the screen its top is (the next letter pushes it up).
 * -1: none, at the very top of the list or searching. */
int list_pinned(struct zt_server *server, float *screen_y) {
	if (server->searching || server->list_scroll <= 0) {
		return -1;
	}
	double top = server->list_scroll + LIST_TOP;
	int head = -1, next = -1;
	for (int i = 0; i < server->n_items; i++) {
		if (!server->items[i].header) continue;
		if (server->items[i].y0 <= top) {
			head = i;
		} else {
			next = i;
			break;
		}
	}
	if (head < 0) {
		return -1;
	}
	double y = top;
	if (next >= 0 && server->items[next].y0 - LIST_ROW_H < y) {
		y = server->items[next].y0 - LIST_ROW_H;
	}
	*screen_y = (float)(y + area_y(server) - server->list_scroll);	/* (view points) */
	return head;
}

/* Rows near the screen have their textures, the rest do not: all of the first
 * that are in sight at once, and two a frame of those about to be, so that no
 * frame waits for more than that. Returns whether there is more to do. */
#define LIST_ROWS_MOVING	3
bool list_prepare(struct zt_server *server) {
	if (!server->n_items || server->width <= 0) {
		return false;
	}
	double visible = area_h(server);	/* (the apps' area of the view) */
	double top = server->list_scroll, bottom = top + visible;
	bool in_sight = server->page > 0.001f, more = false;
	int built = 0, n_drop = 0, moving_now = 0;
	/* ahead of need, a couple of rows a frame; none while the lock screen
	 * drops or slides (the boot's hand-over stuttered under them) */
	int ahead = server->board_state == 3 ? 1 : 2;
	if (animating(server, &server->lock_y)) {
		ahead = 0;
	}
	/* nor in the first 250 ms after anything stopped moving: that frame is
	 * the motion's last one, and two rows painted in it (3-4 ms, and the
	 * frost made again) made it miss its vblank after every turn (22 ms,
	 * 2026-11-22). Rows wanted in sight are still drawn at once. */
	static uint32_t moved_at;
	if (server->rot_phase != ROT_IDLE || shell_in_motion(server)) {
		moved_at = now_ms() | 1;
	} else if (moved_at && now_ms() - moved_at < 250) {
		ahead = 0;
	}
	if (!in_sight && (server->rot_phase != ROT_IDLE || shell_in_motion(server))) {
		/* nor while Start turns or moves with the list out of sight: a
		 * turn lays every row out anew, and two of them painted on each of
		 * its first frames (3-7 ms) made those frames miss (2026-11-21) */
		ahead = 0;
	}
	GLuint drop[16];
	float pin_y;
	int pinned = list_pinned(server, &pin_y);	/* its texture stays, wherever its row is */
	for (int i = 0; i < server->n_items; i++) {
		struct app_item *it = &server->items[i];
		bool on = i == pinned || (in_sight && !it->hidden && it->y + LIST_ICON > top && it->y < bottom);
		bool near = it->y + LIST_ICON > top - visible && it->y < bottom + visible;
		if (!it->layer.tex && (on || near)) {
			/* the letters leaving over a list that has just jumped: a little
			 * each frame under them, or their first frames wait for it all */
			bool now_needed = on && (server->board_state != 3 || i == pinned);
			/* in sight but moving: at most LIST_ROWS_MOVING a frame, the rest
			 * the frames after. All the rows of a screen at once (17, every
			 * one laid out anew after a turn) were a 58 ms frame as the list
			 * swung in (2026-11-21) */
			if (now_needed && moving_now >= LIST_ROWS_MOVING && i != pinned &&
					(shell_in_motion(server) || server->rot_phase != ROT_IDLE)) {
				more = true;
			} else if (now_needed || built < ahead) {
				draw_item(server, i);
				built += !now_needed;
				moving_now += now_needed;
			} else {
				more = true;
			}
		} else if (it->layer.tex && n_drop < 16 && i != pinned &&
				(it->y + LIST_ICON < top - 2.5 * visible || it->y > bottom + 2.5 * visible)) {
			drop[n_drop++] = it->layer.tex;
			it->layer.tex = 0;
		}
	}
	if (n_drop && gl_begin(server)) {
		glDeleteTextures(n_drop, drop);
		gl_end(server);
	}
	return more;
}

double scroll_max(struct zt_server *server, bool list) {
	double visible = area_h(server);	/* (the apps' area of the view) */
	if (list && server->searching && server->osk_visible) {
		visible -= server->osk_h;	/* the keyboard is over the bottom of what was found */
	}
	if (!list && start_land(server)) {
		/* landscape Start scrolls across */
		double max = server->start_w - land_start_w(server);
		return max > 0 ? max : 0;
	}
	double max = (list ? server->list_h : server->start_h) - visible;
	return max > 0 ? max : 0;
}

/* Where content dragged to `raw` is shown: past an end it gives way slowly. */
double scroll_resist(double raw, double max) {
	if (raw < 0) {
		return raw * SCROLL_RESIST;
	}
	if (raw > max) {
		return max + (raw - max) * SCROLL_RESIST;
	}
	return raw;
}

/* `dt` ms of a list that was let go. Returns whether it is still moving. */
static bool scroll_step(double *pos, float *v, double max, float dt) {
	while (dt > 0) {
		float step = dt > 4 ? 4 : dt;
		dt -= step;
		if (*pos < 0 || *pos > max) {
			double target = *pos < 0 ? 0 : max, x = *pos - target;
			*v += ((float)(-SPRING_W * SPRING_W * x) - 2 * SPRING_W * *v) * step;
			double next = x + *v * step;
			if ((next > 0) != (x > 0) || (fabs(next) < 0.25 && fabsf(*v) < 0.01f)) {
				*pos = target;
				*v = 0;
				return false;
			}
			*pos = target + next;
		} else {
			*v *= expf(-step / SCROLL_TAU_MS);
			*pos += *v * step;
			if (*pos < 0 || *pos > max) {
				/* it runs past the end a little and is brought back */
				*v = *v > SCROLL_EDGE_V ? SCROLL_EDGE_V : *v < -SCROLL_EDGE_V ? -SCROLL_EDGE_V : *v;
			} else if (fabsf(*v) < 0.012f) {
				*v = 0;
				return false;
			}
		}
	}
	return true;
}

/* Whether a finger has hold of Start's scrolling, or the app list's. */
bool scroll_held(struct zt_server *server, bool list) {
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
		if (p->used && p->role == ROLE_START && p->holding && p->on_list == list) {
			return true;
		}
	}
	return false;
}

/* Whether a finger has hold of the action centre's list. */
static bool note_held(struct zt_server *server) {
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
		if (p->used && p->role == ROLE_SHADE && p->holding) {
			return true;
		}
	}
	return false;
}

/* Everything on Start that moves by itself: a list coasting, a tile settling
 * into a new place, Start following a tile held at its edge. By the clock. */

/* A finger scrolling Start or the list: where it was RESAMPLE_MS before the
 * frame, between the two touches either side of then (Android's
 * resampling). Taken as it last was, a frame moved by however many touches
 * happened to land in it, one or two or none: at a slow drag, steps of 0.8,
 * 1.6, 0.8 points that read as stutter. Never ahead of the last touch. */
#define RESAMPLE_MS	5.0
double scroll_resist(double scroll, double max);
void touch_resample(struct zt_server *server) {
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
		if (!p->used || p->role != ROLE_START || !p->holding || p->axis == 1 || p->axis == 3 ||
				p->rs_n < 2 || p->rs_t[1] <= p->rs_t[0]) {
			continue;
		}
		double t = ftrace_clock() - RESAMPLE_MS;
		if (t >= p->rs_t[1]) {
			continue;	/* (the last touch is older: it stands) */
		}
		double a = (t - p->rs_t[0]) / (p->rs_t[1] - p->rs_t[0]);
		a = a < 0 ? 0 : a;
		double c = p->rs_c[0] + (p->rs_c[1] - p->rs_c[0]) * a;
		if (p->on_list) {
			server->list_scroll = scroll_resist(p->scroll0 - (c - p->y0), scroll_max(server, true));
		} else if (start_land(server)) {
			server->scroll = scroll_resist(p->scroll0 - (c - p->x0), scroll_max(server, false));
		} else {
			server->scroll = scroll_resist(p->scroll0 - (c - p->y0), scroll_max(server, false));
		}
	}
}

bool physics_step(struct zt_server *server, uint32_t now) {
	float dt = (float)(int32_t)(now - server->physics_ms);
	server->physics_ms = now;
	if (dt < 0) {
		dt = 0;	/* drawn twice in the same millisecond: no time has passed */
	} else if (dt > 100) {
		dt = 16;	/* the first step after a rest */
	}
	bool moving = false;
	for (int list = 0; list < 2; list++) {
		double *pos = list ? &server->list_scroll : &server->scroll, max = scroll_max(server, list);
		float *v = list ? &server->list_v : &server->scroll_v;
		if (scroll_held(server, list) || (*v == 0 && *pos >= 0 && *pos <= max)) {
			continue;
		}
		moving |= scroll_step(pos, v, max, dt);
	}
	if (moving) {
		/* a glide after the finger let go outlasts zrnperfd's touch boost
		 * (600 ms from the last touch): its slow tail, on idle clocks,
		 * missed every other vblank. Held up until it stops. */
		motion_lease(now + 120);
	}
	if (!note_held(server) && (server->note_v != 0 || server->note_scroll < 0 ||
			server->note_scroll > server->note_max)) {
		/* the action centre's list let go: the same glide and spring */
		moving |= scroll_step(&server->note_scroll, &server->note_v, server->note_max, dt);
	}
	if (server->switch_moving) {
		/* the switcher's row let go: the same spring as the pages, from
		 * the speed the finger left it with */
		const float k = 0.014f;
		for (float left = dt; left > 0; left -= 4) {
			float step = left > 4 ? 4 : left, before = server->switch_x - server->switch_to;
			server->switch_v += (-k * k * before - 2 * k * server->switch_v) * step;
			server->switch_x += server->switch_v * step;
			float after = server->switch_x - server->switch_to;
			if (after * before < 0 || (fabsf(after) < 0.002f && fabsf(server->switch_v) < 0.00005f)) {
				server->switch_x = server->switch_to;
				server->switch_v = 0;
				server->switch_moving = false;
				break;
			}
		}
		moving |= server->switch_moving;
	}
	if (server->cf_w_moving) {
		/* the divider let go past an end: back to it, as the pages settle */
		const float k = 0.018f;
		for (float left = dt; left > 0; left -= 4) {
			float step = left > 4 ? 4 : left, before = server->cf_w - server->cf_w_to;
			server->cf_w_v += (-k * k * before - 2 * k * server->cf_w_v) * step;
			server->cf_w += server->cf_w_v * step;
			float after = server->cf_w - server->cf_w_to;
			if (after * before < 0 || (fabsf(after) < 0.3f && fabsf(server->cf_w_v) < 0.01f)) {
				server->cf_w = server->cf_w_to;
				server->cf_w_v = 0;
				server->cf_w_moving = false;
				break;
			}
		}
		cf_mode_update(server, false);
		double max = scroll_max(server, false);
		if (server->scroll > max) {
			server->scroll = max;	/* (Start wider: its end nearer) */
		}
		if (!server->cf_w_moving && server->cf_sweep_landing) {
			server->cf_sweep_landing = false;
			cf_sweep(server);	/* (the cover-flow only: nothing on the rail) */
		}
		moving |= server->cf_w_moving;
	}
	bool rail_held = false;
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *q = &server->touches[i];
		rail_held |= q->used && q->role == ROLE_COVER && q->holding;
	}
	if (server->cf_rail && !rail_held && (server->rail_v != 0 || server->rail_scroll < 0 ||
			server->rail_scroll > rail_max(server))) {
		/* the icon rail let go: the lists' glide and spring */
		moving |= scroll_step(&server->rail_scroll, &server->rail_v, rail_max(server), dt);
	}
	if (server->cf_moving) {
		/* the cover-flow let go, or sent to a card: the same spring */
		const float k = 0.014f;
		for (float left = dt; left > 0; left -= 4) {
			float step = left > 4 ? 4 : left, before = server->cf_x - server->cf_to;
			server->cf_v += (-k * k * before - 2 * k * server->cf_v) * step;
			server->cf_x += server->cf_v * step;
			float after = server->cf_x - server->cf_to;
			if (after * before < 0 || (fabsf(after) < 0.002f && fabsf(server->cf_v) < 0.00005f)) {
				server->cf_x = server->cf_to;
				server->cf_v = 0;
				server->cf_moving = false;
				break;
			}
		}
		moving |= server->cf_moving;
	}
	if (server->page_moving) {
		/* Start and the list let go: a critically damped spring from the
		 * finger's own speed, so nothing lurches as the finger leaves, and
		 * never past where it is going */
		const float k = 0.018f;
		for (float left = dt; left > 0; left -= 4) {
			float step = left > 4 ? 4 : left, before = server->page - server->page_to;
			server->page_v += (-k * k * before - 2 * k * server->page_v) * step;
			server->page += server->page_v * step;
			float after = server->page - server->page_to;
			if (after * before < 0 || (fabsf(after) * server->width < 0.4f &&
					fabsf(server->page_v) * server->width < 0.02f)) {
				server->page = server->page_to;
				server->page_v = 0;
				server->page_moving = false;
				break;
			}
		}
		moving |= server->page_moving;
	}
	float keep = expf(-dt / 70.0f);
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		if (t->held || (t->off_x == 0 && t->off_y == 0)) {
			continue;
		}
		t->off_x *= keep;
		t->off_y *= keep;
		if (fabsf(t->off_x) < 0.3f && fabsf(t->off_y) < 0.3f) {
			t->off_x = t->off_y = 0;
		} else {
			moving = true;
		}
	}
	struct touch_point *p = server->drag_touch;
	if (p && p->used && p->dragging && p->moved) {
		/* a tile held near the top or the bottom takes Start along */
		double visible_top = STATUS_H + 56, visible_bottom = server->height - NAV_H - 56;
		double max = scroll_max(server, false), before = server->scroll;
		if (p->y < visible_top && server->scroll > 0) {
			server->scroll = fmax(0, server->scroll - 0.45 * dt);
		} else if (p->y > visible_bottom && server->scroll < max) {
			server->scroll = fmin(max, server->scroll + 0.45 * dt);
		}
		if (server->scroll != before) {
			tile_drag(server, p);
			moving = true;
		}
	}
	return moving;
}


/* Start (0) or the list (1), from where the page is, at `v` pages per ms. */
void page_go(struct zt_server *server, float to, float v) {
	if (animating(server, &server->page)) {
		snap(server, &server->page, server->page);
	}
	server->page_to = to;
	server->page_v = v;
	server->page_moving = true;
	server->physics_ms = now_ms();
	damage(server);
}

void set_scroll(struct zt_server *server, double scroll) {
	double max = scroll_max(server, false);
	server->scroll = scroll > max ? max : scroll < 0 ? 0 : scroll;
	server->scroll_v = 0;
	damage(server);
}

/* ---- the app list under a finger ------------------------------------------- */

/* (x, y): view points; the list starts at the apps' area's top left */
int item_at(struct zt_server *server, double x, double y) {
	double cy = y - area_y(server) + server->list_scroll;
	if (y < area_y(server) || x - area_x(server) < list_margin(server) - 6) {
		return -1;
	}
	float pin_y;
	if (list_pinned(server, &pin_y) >= 0 && y < pin_y + LIST_ROW_H) {
		return -1;	/* the clear band: what is under it does not show, nor take a tap */
	}
	for (int i = 0; i < server->n_items; i++) {
		struct app_item *it = &server->items[i];
		if (!it->header && !it->hidden && cy >= it->y - 4 && cy < it->y + LIST_ICON + 4) {
			return i;
		}
	}
	return -1;
}

/* A letter's square, in the list or pinned at the top of it. */
bool header_at(struct zt_server *server, double x, double y) {
	x -= area_x(server);	/* (view points, as item_at) */
	if (y < area_y(server) || x < list_margin(server) - 6 || x >= list_margin(server) + LIST_ICON + 6) {
		return false;
	}
	float pin_y;
	if (list_pinned(server, &pin_y) >= 0 && y < pin_y + LIST_ROW_H) {
		return y >= pin_y;
	}
	double cy = y - area_y(server) + server->list_scroll;
	for (int i = 0; i < server->n_items; i++) {
		struct app_item *it = &server->items[i];
		if (it->header && !it->hidden && cy >= it->y - 4 && cy < it->y + LIST_ICON + 4) {
			return true;
		}
	}
	return false;
}

/* A row leans toward the finger as a tile does, about its own middle. */
void item_press(struct zt_server *server, int index, double x, double y) {
	struct app_item *it = &server->items[index];
	double w = it->layer.w > 0 ? it->layer.w : LIST_ICON;
	double fx = (x - area_x(server) - list_margin(server)) / w * 2 - 1;
	double fy = (y - area_y(server) + server->list_scroll - it->y) / LIST_ICON * 2 - 1;
	fx = fx < -1 ? -1 : fx > 1 ? 1 : fx;
	fy = fy < -1 ? -1 : fy > 1 ? 1 : fy;
	animate(server, &it->tilt_y, (float)(fx * TILT_DEG * 0.7), TILT_IN_MS, 0, false);
	animate(server, &it->tilt_x, (float)(fy * TILT_DEG), TILT_IN_MS, 0, false);
	animate(server, &it->press, 0.91f, TILT_IN_MS, 0, false);
}

void item_release_after(struct zt_server *server, int index, uint32_t delay) {
	struct app_item *it = &server->items[index];
	animate_wplog(server, &it->tilt_y, 0.0f, TILT_OUT_MS, delay, 10.0f);
	animate_wplog(server, &it->tilt_x, 0.0f, TILT_OUT_MS, delay, 10.0f);
	animate_wplog(server, &it->press, 1.0f, TILT_OUT_MS, delay, 10.0f);
}

void item_release(struct zt_server *server, int index) {
	item_release_after(server, index, 0);
}

int tile_of(struct zt_server *server, const char *command) {
	for (int i = 0; i < server->n_tiles; i++) {
		if (strcmp(server->tiles[i].command, command) == 0) {
			return i;
		}
	}
	return -1;
}

/* Where the menu of the row it belongs to opens: under the row, or over it
 * when there is no room left below. */
float menu_h(struct zt_server *server) {
	return (float)(MENU_H * (server->menu_rows > 0 ? server->menu_rows : 1));
}

float menu_top(struct zt_server *server) {
	struct app_item *it = &server->items[server->menu_item];
	float row = (float)(it->y + area_y(server) - server->list_scroll);	/* (view points) */
	float y = row + LIST_ICON + 6;
	if (y + menu_h(server) > view_h(server) - inset_bottom(server)) {
		y = row - 6 - menu_h(server);
	}
	return y < area_y(server) ? area_y(server) : y;
}

/* An app installed by the ztOS SDK (ztos-sdk install): the user's own, in
 * ~/.local/share/ztos/apps/ID; it can be uninstalled from here. Its id, or NULL. */
static const char *sdk_app_id(const char *command) {
	const char *at = strstr(command, "/.local/share/ztos/apps/");
	if (!at) {
		return NULL;
	}
	at += 24;
	for (const char *c = at; *c && *c != ' '; c++) {
		if (!(islower((unsigned char)*c) || isdigit((unsigned char)*c) || *c == '.' || *c == '_' || *c == '-')) {
			return NULL;	/* not an id the SDK makes: leave it alone */
		}
	}
	return *at ? at : NULL;
}

/* The app list carries the exact desktop path so a package-managed Linux app
 * can be mapped back to its exact file owner without guessing from Exec. */
static bool package_for_item(const struct app_item *item, char package[160]) {
	if (!item->desktop_path[0] || access(item->desktop_path, R_OK) < 0) return false;
	int fds[2];
	if (pipe(fds) < 0) return false;
	pid_t pid = fork();
	if (pid == 0) {
		dup2(fds[1], STDOUT_FILENO);
		close(fds[0]); close(fds[1]);
		execlp("pacman", "pacman", "-Qoq", "--", item->desktop_path, (char *)NULL);
		_exit(127);
	}
	close(fds[1]);
	char result[256];
	ssize_t n = read(fds[0], result, sizeof(result) - 1);
	close(fds[0]);
	int status = 0;
	if (pid <= 0 || waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0 || n <= 0) return false;
	result[n] = 0;
	result[strcspn(result, "\r\n")] = 0;
	if (!result[0]) return false;
	bool safe = true;
	for (const char *c = result; *c; c++) safe &= isalnum((unsigned char)*c) || strchr("@._+-", *c) != NULL;
	if (!safe || strlen(result) >= 160) return false;
	strcpy(package, result);
	return true;
}

enum app_uninstall_kind item_uninstall_target(const struct app_item *item, char target[160]) {
	const char *sdk = sdk_app_id(item->command);
	if (sdk) {
		snprintf(target, 160, "%.*s", (int)strcspn(sdk, " "), sdk);
		return APP_REMOVE_SDK;
	}
	const char *android = NULL;
	if (!strncmp(item->command, "ztos-android launch ", 20)) android = item->command + 20;
	else if (!strncmp(item->command, "/usr/local/bin/ztos-android launch ", 35)) android = item->command + 35;
	if (android) {
		size_t n = strcspn(android, " \t");
		if (n && n < 160) {
			memcpy(target, android, n); target[n] = 0;
			bool safe = true;
			for (size_t i = 0; i < n; i++) safe &= isalnum((unsigned char)target[i]) || target[i] == '.' || target[i] == '_' || target[i] == '-';
			if (safe) return APP_REMOVE_ANDROID;
		}
	}
	return package_for_item(item, target) ? APP_REMOVE_PACKAGE : APP_REMOVE_NONE;
}

void menu_draw(struct zt_server *server) {
	int h = (int)menu_h(server);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, area_w(server), h, &cr);
	/* white on the dark theme, as the phone's own menus are; black on the
	 * light one: the panel in the theme's ink, its words in its background */
	double ink = shell_light(server) ? 0 : 1;
	cairo_set_source_rgb(cr, ink, ink, ink);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1 - ink, 1 - ink, 1 - ink);
	draw_text(cr, server->menu_unpin ? "unpin from start" : "pin to start", FONT_SEMILIGHT, ZT_FONT_MENU_ITEM,
		list_margin(server) + 6, 14, 0, 0, false);
	if (server->menu_rows > 1) {
		if (server->menu_confirm) {
			set_rgb(cr, server->accent);
		}
		draw_text(cr, server->menu_confirm ? "tap again to uninstall" : "uninstall", FONT_SEMILIGHT, ZT_FONT_MENU_ITEM,
			list_margin(server) + 6, MENU_H + 14, 0, 0, false);
	}
	zt_buffer_show(server, &server->menu_layer, buffer, cr, area_w(server), h);
}

void menu_show(struct zt_server *server, int index) {
	server->menu_item = index;
	server->menu_unpin = tile_of(server, server->items[index].command) >= 0;
	server->menu_remove_target[0] = 0;
	server->menu_remove_kind = item_uninstall_target(&server->items[index], server->menu_remove_target);
	server->menu_rows = server->menu_remove_kind != APP_REMOVE_NONE ? 2 : 1;
	server->menu_confirm = false;
	menu_draw(server);
	server->menu_open = true;
	animate(server, &server->menu_t, 1.0f, ZT_ANIM_MENU_OPEN_MS, 0, false);
}

void menu_hide(struct zt_server *server) {
	if (server->menu_open) {
		server->menu_open = false;
		animate(server, &server->menu_t, 0.0f, ZT_ANIM_MENU_CLOSE_MS, 0, false);
	}
}

