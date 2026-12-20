#include "ztmetro_internal.h"
#include "zt_switcher.h"
#include "core/zrn_widgets.h"

/* ---- the app switcher ------------------------------------------------------ */

/* Put a value where it should be now, whatever was moving it. */
void snap(struct zt_server *server, float *value, float to) {
	*value = to;
	animate(server, value, to, ZT_ANIM_SNAP_MS, 0, true);
}

void switcher_close(struct zt_server *server) {
	if (!server->switcher) {
		return;
	}
	server->switcher = false;
	for (int i = 0; i < server->n_cards; i++) {
		if (server->cards[i] == server->shown) {
			server->switch_moving = false;
		animate(server, &server->switch_x, (float)i, SWITCH_MS, 0, false);
		}
	}
	animate(server, &server->switch_t, 0.0f, SWITCH_MS, 0, false);
	if (server->shown && server->osk_terminal) {
		osk_show(server, true);
	}
}

/* Holding the Start button: every open app as a card, the one in front in
 * the middle and the older ones off to its left. */
static void switcher_bake_header(struct zt_server *server) {
	double w = area_w(server), h = 46.0;
	bool light = shell_light(server);
	cairo_t *cr;
	struct zt_buffer *buf = zt_buffer_create(server, w, h, &cr);
	set_rgb(cr, shell_fg_color(server));
	draw_text(cr, "open apps", FONT_LIGHT, 28, ZT_MARGIN_VOL, 6, w - 120, 0, false);
	char count[32];
	snprintf(count, sizeof(count), "%d running", server->n_cards);
	double cw = text_width(count, FONT_REGULAR, ZT_FONT_SWITCHER_TITLE - 1);
	if (light) cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_LIGHT);
	else set_rgb(cr, server->accent);
	draw_text(cr, count, FONT_REGULAR, ZT_FONT_SWITCHER_TITLE - 1, w - ZT_MARGIN_VOL - cw, 16, 0, 0, false);
	zt_buffer_show(server, &server->switcher_header_layer, buf, cr, w, h);

	if (!server->card_close_layer.tex) {
		double s = 26.0;
		cairo_t *cc;
		struct zt_buffer *cb = zt_buffer_create(server, s, s, &cc);
		if (light) cairo_set_source_rgb(cc, ZT_RGB_SURFACE_HIGH_LIGHT);
		else cairo_set_source_rgb(cc, ZT_RGB_SURFACE_HIGH_DARK);
		cairo_rectangle(cc, 0, 0, s, s);
		cairo_fill(cc);
		if (light) cairo_set_source_rgb(cc, ZT_RGB_OUTLINE_VARIANT_LIGHT);
		else cairo_set_source_rgb(cc, ZT_RGB_OUTLINE_VARIANT_DARK);
		cairo_set_line_width(cc, 1.0);
		cairo_rectangle(cc, 0.5, 0.5, s - 1.0, s - 1.0);
		cairo_stroke(cc);
		set_rgb(cc, shell_fg_color(server));
		cairo_set_line_width(cc, 1.8);
		cairo_move_to(cc, 8, 8);
		cairo_line_to(cc, s - 8, s - 8);
		cairo_move_to(cc, s - 8, 8);
		cairo_line_to(cc, 8, s - 8);
		cairo_stroke(cc);
		zt_buffer_show(server, &server->card_close_layer, cb, cc, s, s);
	}
}

void switcher_open(struct zt_server *server) {
	if (server->switcher) {
		return;
	}
	if (start_land(server)) {
		/* landscape: the cover-flow on Start's left is the switcher. The app
		 * in front goes back to Start, its card in the middle */
		if (server->shown) {
			show_toplevel(server, NULL);
		}
		server->cf_moving = false;
		snap(server, &server->cf_x, 0.0f);
		return;
	}
	server->n_cards = 0;
	struct zt_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		/* A recents card must show a real window. Skip anything with no
		 * drawn buffer yet (commit_ms == 0): the Waydroid boot surface, and
		 * a background task Android re-maps behind Start after a force-stop,
		 * which would otherwise list as a blank card. The container's own
		 * "Waydroid" UI is not an app either. */
		const char *tid = t->xdg_toplevel->app_id;
		if (t->mapped && !t->background_hidden && !t->waydroid_boot && t->commit_ms &&
				!(tid && !strcmp(tid, "Waydroid")) && server->n_cards < MAX_CARDS) {
			server->cards[server->n_cards++] = t;
		}
	}
	if (server->n_cards == 0) {
		return;	/* nothing is open */
	}
	osk_show(server, false);
	double w = area_w(server) * CARD_SCALE;
	for (int i = 0; i < server->n_cards; i++) {
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, w, 24, &cr);
		/* on the switcher's backdrop, which is the theme's background */
		double ink = shell_light(server) ? 0 : 1;
		cairo_set_source_rgb(cr, ink, ink, ink);
		const char *label = app_name(server->cards[i]);
        if (server->cards[i]->android_runtime) {
            char command[256];
            bool waydroid = !strncmp(label, "waydroid.", 9);
            android_window_command(server, waydroid ? label + 9 : label,
                waydroid ? "waydroid" : "atl", command, sizeof(command));
			for (int j = 0; j < server->n_items; j++) {
				if (!strcmp(server->items[j].command, command)) {
					label = server->items[j].name;
					break;
				}
			}
		}
		/* Square 20x20 accent app badge + lowercase label (Stitch WP8) */
		char low[128];
		size_t li = 0;
		for (; label[li] && li + 1 < sizeof(low); li++) low[li] = (char)tolower((unsigned char)label[li]);
		low[li] = 0;
		zmc_app_badge_draw(cr, 0, 2, 20, server->accent, true);
		char ch[2] = { label[0] ? (char)toupper((unsigned char)label[0]) : '?', 0 };
		cairo_set_source_rgb(cr, 1, 1, 1);
		draw_text(cr, ch, FONT_SEMIBOLD, 11, 0, 2, 20, 20, true);
		cairo_set_source_rgb(cr, ink, ink, ink);
		draw_text(cr, low, FONT_SEMILIGHT, ZT_FONT_SWITCHER_TITLE, 28, 1, w - 28, 22, false);
		zt_buffer_show(server, &server->card_title[i], buffer, cr, w, 24);
	}
	switcher_bake_header(server);
	server->switcher = true;
	server->drop_card = -1;
	server->drop = 0;
	server->switch_moving = false;
	snap(server, &server->switch_x, 0.0f);	/* the list has the newest first */
	animate(server, &server->switch_t, 1.0f, SWITCH_MS, 0, false);
	wlr_log(WLR_INFO, "switcher: %d apps", server->n_cards);
}

/* Card i was tapped: it comes forward and grows back to the whole screen. */
void switcher_pick(struct zt_server *server, int i) {
	struct zt_toplevel *t = server->cards[i];
	hap(server, HAP_TAP, HG_NAV);
	server->switcher = false;
	if (t != server->shown) {
		show_toplevel(server, t);
		/* no turnstile: the card itself is the way in */
		snap(server, &server->start_t, 1.0f);
		snap(server, &server->app_angle, 0.0f);
		snap(server, &server->app_alpha, 1.0f);
	} else if (server->osk_terminal) {
		osk_show(server, true);
	}
	server->switch_moving = false;
		animate(server, &server->switch_x, (float)i, SWITCH_MS, 0, false);
	animate(server, &server->switch_t, 0.0f, SWITCH_MS, 0, false);
}

/* An app has gone: its card goes with it. */
void switcher_forget(struct zt_server *server, struct zt_toplevel *toplevel) {
	for (int i = 0; i < server->n_cards; i++) {
		if (server->cards[i] != toplevel) {
			continue;
		}
		struct zt_layer title = server->card_title[i];
		for (int j = i; j < server->n_cards - 1; j++) {
			server->cards[j] = server->cards[j + 1];
			server->card_title[j] = server->card_title[j + 1];
		}
		server->n_cards--;
		server->card_title[server->n_cards] = title;	/* kept, to be drawn on again */
		server->drop_card = -1;
		snap(server, &server->drop, 0.0f);
		float last = server->n_cards > 0 ? (float)(server->n_cards - 1) : 0.0f;
		if (server->switch_x > last) {
			server->switch_moving = false;
		animate(server, &server->switch_x, last, ZT_ANIM_SWITCH_SNAP_MS, 0, false);
		}
		if (server->n_cards == 0 && server->switcher) {
			server->switcher = false;
			animate(server, &server->switch_t, 0.0f, SWITCH_MS, 0, false);
		} else if (server->switcher) {
			switcher_bake_header(server);
		}
		damage(server);
		return;
	}
}

/* Where card i is, with the switcher at t: the app area shrunk about its
 * middle, and a card's width and a gap between one and the next. */
/* (view points: the cards shrink from the apps' area) */
void card_place(struct zt_server *server, int i, float t, float *x, float *y, float *scale) {
	float w = area_w(server), h = area_h(server);
	float sc = 1.0f + (CARD_SCALE - 1.0f) * t;
	float pitch = w * sc + CARD_GAP;
	*scale = sc;
	*x = area_x(server) + w / 2 + (server->switch_x - i) * pitch - sc * w / 2;
	*y = area_y(server) + (h - sc * h) / 2 - 10.0f * t;
}

int card_at(struct zt_server *server, double px, double py) {
	for (int i = 0; i < server->n_cards; i++) {
		float x, y, sc;
		card_place(server, i, 1.0f, &x, &y, &sc);
		if (px >= x && px < x + sc * area_w(server) &&
				py >= y && py < y + sc * area_h(server)) {
			return i;
		}
	}
	return -1;
}

int card_close_at(struct zt_server *server, double px, double py) {
	for (int i = 0; i < server->n_cards; i++) {
		float x, y, sc;
		card_place(server, i, 1.0f, &x, &y, &sc);
		float cw = sc * area_w(server);
		float bx = x + cw - 32.0f, by = y + 6.0f;
		if (px >= bx - 4.0f && px < bx + 30.0f && py >= by - 4.0f && py < by + 30.0f) {
			return i;
		}
	}
	return -1;
}

/* ---- cover-flow: landscape Start's open apps ------------------------------
 *
 * In landscape, with any app open (the switcher's own filter), the viewer's
 * left of Start (cf_width: what the apps' area has beyond one portrait
 * screen's width) is a cover-flow of them, newest first: the card in the
 * middle facing the viewer, the others turned CF_TURN_DEG and pushed back,
 * each its window's own picture (live, or the last frame of one frozen or
 * paused: no frame callback asks a background app for more) at its own
 * aspect. Dragged across, the cards move with the switcher's spring; a tap
 * on the middle card opens its app (grown out of the card if it turns, else
 * turning the screen upright as it opens); a tap on another brings it to the
 * middle; the middle card thrown up closes its app (card_close). With no app
 * open, Start takes the whole area; split_t moves between the two. */
/* The classic Cover Flow (iPod touch, iTunes), as the owner asked, with
 * SQUARE cards like album covers: each a square cut from the top of its
 * window's last frame (from its middle when the window is wider than tall),
 * with a label band along its foot (the app's icon and name). The middle
 * card large and facing, a little forward; the others turned steeply on
 * their vertical axes, CF_TURN_DEG, near edges toward the middle, stood
 * back, close together and evenly spaced like record sleeves seen edge on,
 * a clear gap after the middle one; a card moving to the middle slides in,
 * swings open and comes forward while the old one swings away. Under each
 * its reflection on a black floor; on each a sleeve's light edge and sheen,
 * so that a dark window does not vanish into the black. */
#define CF_TURN_DEG	70.0f	/* a side card's turn */
#define CF_TURN_DIR	(-1.0f)	/* -1: classic, side cards face the middle (outer edges nearest);
				 * 1: their inner edges nearest */
#define CF_SIDE_H	0.34f	/* a card's side, of the area's height */
#define CF_SIDE_W	0.36f	/* and at most, of the cover-flow's width */
#define CF_FORWARD	0.08f	/* the middle card comes this share of the eye's distance forward */
#define CF_DEPTH	0.15f	/* and the side cards stand this far back */
#define CF_GAP_PAD	8.0f	/* the clear gap, points, between the middle card and its neighbours */
#define CF_STEP		28.0f	/* side cards apart, evenly: what shows of each (before the depth) */
#define CF_MID_Y	0.40f	/* the cards' middle, down the area: room below for the reflection */
#define CF_BAND_H	0.19f	/* the label band, of the card's side */
#define CF_BAND_ALPHA	0.58f	/* its black */
#define CF_SPLIT_MS	300
/* The sweep as the cover-flow appears (the owner: "the coverflow should
 * sweep from the first to last when rotated"): from the first card (the most
 * recent app) through to the last, CF_SWEEP_MS a card up to CF_SWEEP_MAX_MS,
 * easing out. CF_SWEEP_ENDS_ON_LAST 0 makes it come back to the first. */
#define CF_SWEEP_MS		120
#define CF_SWEEP_MAX_MS		900
#define CF_SWEEP_ENDS_ON_LAST	1

/* its size on the cover-flow, at its window's own aspect, and its scale */
/* a card's side, points: every card the same square */
static float cf_card_side_max(struct zt_server *server) {
	return area_h(server) * CF_SIDE_H;
}
float cf_card_side(struct zt_server *server) {
	return fminf(cf_card_side_max(server), (float)cf_width(server) * CF_SIDE_W);	/* (with the region) */
}

/* the gap from the middle card's centre to its neighbours': the middle card
 * (forward) and a side card's near half (turned, back) apart by CF_GAP_PAD */
static float cf_gap(struct zt_server *server, float side) {
	return (side * 0.5f / (1.0f - CF_FORWARD) + CF_GAP_PAD) * (1.0f + CF_DEPTH) +
		side * 0.5f * cosf(CF_TURN_DEG * (float)M_PI / 180.0f);
}

/* The square of a window shown on its card, in its surface's own points:
 * its top, its full width, from its window geometry; from the middle when it
 * is wider than tall. Kept within the surface. */
void cf_card_crop(struct zt_toplevel *t, double *x, double *y, double *w, double *h) {
	struct wlr_surface *surface = t->xdg_toplevel->base->surface;
	struct wlr_box *g = &t->xdg_toplevel->base->geometry;
	double sw = surface->current.width, sh = surface->current.height;
	double gx = g->width > 0 ? g->x : 0, gy = g->height > 0 ? g->y : 0;
	double gw = g->width > 0 ? g->width : sw, gh = g->height > 0 ? g->height : sh;
	double side = fmin(gw, gh);
	*x = gw > gh ? gx + (gw - gh) / 2 : gx;
	*y = gy;
	side = fmin(side, fmin(sw - *x, sh - *y));
	*w = *h = side > 1 ? side : 1;
}

/* `surface`'s picture, only the part (x, y, w, h) of its own points, through
 * `m` (the unit square to the screen). The main surface only: what a card
 * shows, and what grows out of it. */
void surface_crop_quad(struct zt_server *server, struct wlr_surface *surface, double x, double y,
		double w, double h, const float m[16], float alpha) {
	struct wlr_texture *texture = wlr_surface_get_texture(surface);
	if (!texture || !wlr_texture_is_gles2(texture)) {
		return;
	}
	double sw = surface->current.width, sh = surface->current.height;
	double bw = surface->current.buffer_width, bh = surface->current.buffer_height;
	if (sw <= 0 || sh <= 0 || bw <= 0 || bh <= 0 || w <= 0 || h <= 0) {
		return;
	}
	struct wlr_gles2_texture_attribs attribs;
	wlr_gles2_texture_get_attribs(texture, &attribs);
	struct wlr_fbox src;
	wlr_surface_get_buffer_source_box(surface, &src);
	server->uv_off[0] = (float)((src.x + x / sw * src.width) / bw);
	server->uv_off[1] = (float)((src.y + y / sh * src.height) / bh);
	quad(server, attribs.target, attribs.tex, m, alpha, false, !attribs.has_alpha,
		(float)(w / sw * src.width / bw), (float)(h / sh * src.height / bh));
	server->uv_off[0] = server->uv_off[1] = 0;
}

/* the cover-flow's left edge (sliding in from the left with split_t, and
 * away with the page), and the cards' middle height */
float cf_left(struct zt_server *server, float page_dx) {
	return (float)(area_x(server) - cf_width(server) * (1.0f - server->split_t)) + page_dx;
}
float cf_mid_y(struct zt_server *server) {
	return area_y(server) + area_h(server) * CF_MID_Y;
}

/* card i: its middle across, how far back, and its turn (degrees, round
 * the vertical: those right of the middle turn their right edges away) */
void cf_place(struct zt_server *server, int i, float left, float *cx, float *z, float *angle) {
	float d = (float)i - server->cf_x, ad = fabsf(d), sg = d < 0 ? -1.0f : 1.0f;
	float gap = cf_gap(server, cf_card_side(server)), k = fminf(ad, 1.0f);
	*cx = left + (float)cf_width(server) / 2 + (ad < 1.0f ? d * gap : sg * (gap + (ad - 1.0f) * CF_STEP));
	*angle = CF_TURN_DIR * CF_TURN_DEG * fmaxf(-1.0f, fminf(1.0f, d));
	/* forward in the middle, back at the side, and on between them */
	*z = (CF_FORWARD + (-CF_DEPTH - CF_FORWARD) * k) * server->eye;
}

/* the card under (x, y), view points, nearest first; -1: none */
int cf_card_at(struct zt_server *server, double x, double y) {
	float left = cf_left(server, -server->page * (float)view_w(server)), cy = cf_mid_y(server);
	int best = -1;
	float best_d = 1e9f;
	float side = cf_card_side(server);
	for (int i = 0; i < server->cf_n; i++) {
		float cx, z, angle, d = fabsf((float)i - server->cf_x);
		cf_place(server, i, left, &cx, &z, &angle);
		/* (as it looks: turned, and smaller or larger with its depth) */
		float k = server->eye / (server->eye - z);
		float hw = side / 2 * cosf(angle * (float)M_PI / 180.0f) * k + (d > 0.5f ? 6.0f : 0.0f);
		if (fabs(x - cx) <= hw && fabs(y - cy) <= side / 2 * k && d < best_d) {
			best = i;
			best_d = d;
		}
	}
	return best;
}

/* The app list's row for a window (its name and glyph), -1 if none: the
 * row its window was launched from, else the row whose program is named as
 * its app_id is, else (for Android) its package's row; then the window's
 * own title; then its app_id. */
static int app_item_index(struct zt_server *server, struct zt_toplevel *t) {
	const char *id = app_name(t);
	char command[256] = "";
	if (t->android_runtime) {
		bool waydroid = !strncmp(id, "waydroid.", 9);
		android_window_command(server, waydroid ? id + 9 : id,
			waydroid ? "waydroid" : "atl", command, sizeof(command));
	}
	for (int j = 0; j < server->n_items; j++) {
		struct app_item *it = &server->items[j];
		if (it->header) {
			continue;
		}
		if ((t->launch_command[0] && !strcmp(it->command, t->launch_command)) ||
				(command[0] && !strcmp(it->command, command))) {
			return j;
		}
	}
	for (int j = 0; j < server->n_items; j++) {
		struct app_item *it = &server->items[j];
		char name[128];
		if (it->header || sscanf(it->command, "%127s", name) != 1) {
			continue;
		}
		const char *base = strrchr(name, '/');
		if (!strcmp(base ? base + 1 : name, id)) {
			return j;
		}
	}
	return -1;
}

static const char *app_display_name(struct zt_server *server, struct zt_toplevel *t) {
	int j = app_item_index(server, t);
	if (j >= 0) {
		return server->items[j].name;
	}
	const char *title = t->xdg_toplevel->title;
	return title && title[0] ? title : app_name(t);
}

/* Card i's label, along the foot of its square (side points): a band of
 * black at CF_BAND_ALPHA, the app's icon at its left as the app list draws
 * it (its glyph on the accent, or its initial), its name beside it in white,
 * one line, cut short with an ellipsis. Made once per app and card size (and
 * again after an accent or theme change: reload). */
static void cf_band_bake(struct zt_server *server, int i, float side) {
	struct zt_toplevel *t = server->cf_cards[i];
	double w = side, h = round(side * CF_BAND_H);
	h = h < 14 ? 14 : h;
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
	cairo_set_source_rgba(cr, 0, 0, 0, CF_BAND_ALPHA);
	cairo_paint(cr);
	int j = app_item_index(server, t);
	const char *name = app_display_name(server, t);
	double icon = h * 0.72, ix = h * 0.16, iy = (h - icon) / 2;
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, ix, iy, icon, icon);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	char key[80];
	snprintf(key, sizeof(key), "@%s", j >= 0 ? server->items[j].key : "");
	draw_glyph(server, cr, key, name, ix + icon / 2, iy + icon / 2, icon * 0.62);
	double tx = ix + icon + h * 0.22, size = h * 0.46, right = w - h * 0.2;
	cairo_set_source_rgb(cr, 1, 1, 1);
	if (g_wd_badge && wd_app_id(t->xdg_toplevel->app_id)) {
		double bs = h * 0.5;	/* the runtime's badge at the band's end */
		wd_badge_glyph(cr, g_wd_badge, right - bs, (h - bs) / 2, bs);
		right -= bs + h * 0.2;
	}
	draw_text(cr, name, FONT_SEMILIGHT, size, tx, (h - size * 1.25) / 2, right - tx, 0, false);
	zt_buffer_show(server, &server->cf_band[i], buffer, cr, w, h);
	server->cf_band_of[i] = t;
}

/* Card i's app icon for the rail: as the app list draws it (its glyph on
 * the accent, or its initial), RAIL_ICON_PT square. */
#define RAIL_ICON_PT	64
static void cf_icon_bake(struct zt_server *server, int i) {
	struct zt_toplevel *t = server->cf_cards[i];
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, RAIL_ICON_PT, RAIL_ICON_PT, &cr);
	set_rgb(cr, server->accent);
	cairo_paint(cr);
	int j = app_item_index(server, t);
	char key[80];
	snprintf(key, sizeof(key), "@%s", j >= 0 ? server->items[j].key : "");
	cairo_set_source_rgb(cr, 1, 1, 1);
	draw_glyph(server, cr, key, app_display_name(server, t), RAIL_ICON_PT / 2.0, RAIL_ICON_PT / 2.0,
		RAIL_ICON_PT * 0.56);
	if (g_wd_badge && wd_app_id(t->xdg_toplevel->app_id)) {
		cairo_set_source_rgb(cr, 1, 1, 1);
		wd_badge_glyph(cr, g_wd_badge, RAIL_ICON_PT * 0.70, RAIL_ICON_PT * 0.06, RAIL_ICON_PT * 0.24);
	}
	zt_buffer_show(server, &server->cf_icon[i], buffer, cr, RAIL_ICON_PT, RAIL_ICON_PT);
	server->cf_icon_of[i] = t;
	/* drawn at RAIL_ICON (46 of its 64 points), turned and scrolling: its
	 * mipmaps, so that the glyph does not shimmer (only a power-of-two
	 * texture all drawn on, as at scale 4: 256 pixels; else linear alone) */
	struct zt_layer *l = &server->cf_icon[i];
	server->cf_icon_mip[i] = false;
	if (l->tex && l->tw == l->pw && l->th == l->ph && l->tw > 0 && !(l->tw & (l->tw - 1)) &&
			!(l->th & (l->th - 1)) && gl_begin(server)) {
		glBindTexture(GL_TEXTURE_2D, l->tex);
		glGenerateMipmap(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, 0);
		server->cf_icon_mip[i] = glGetError() == GL_NO_ERROR;
		gl_end(server);
	}
}

/* ---- Waydroid in the background --------------------------------------------
 *
 * The boot no longer waits for Android: the splash goes as soon as the shell
 * (and the sensor hub) is ready, and Waydroid is started WD_START_AFTER_MS
 * after the lock screen has come down and settled (nothing animating, no
 * finger on the glass: else the count starts again), silently: the same
 * ztos-waydroid-boot.service as before (prepare the container, start the
 * session, wait for Android, set the ready marker, freeze it idle), which
 * now waits for this shell's word (WD_GO_FILE) instead of starting at login,
 * and runs at a low priority (its unit's Nice and IO class). Its window is
 * the Waydroid boot surface, kept hidden as before (waydroid_boot).
 *
 * Its state, three ways, never by asking Waydroid (no `waydroid status` on
 * this thread): from the boot unit's and the session unit's control groups
 * (a unit's directory under the user manager while it runs) and the ready
 * marker, all watched by inotify, so a change wakes the shell and nothing
 * polls:
 *	ready     the session runs and the marker is there
 *	starting  the boot unit runs (or is waiting for the word), or the
 *		  session runs without the marker for less than WD_GRACE_MS, or
 *		  the start after the boot is still to come
 *	down      neither runs and none was started: "not running"
 *	failed    neither runs after it was started or had been ready, or the
 *		  session ran WD_GRACE_MS without becoming ready: "has stopped"
 * Not set up at all (no /var/lib/waydroid/waydroid.cfg): none of this.
 *
 * An Android app under Waydroid tapped while it is not ready is not
 * launched: the banner says why (WD_MSG_*), the tile springs back, and a
 * runtime that is down or failed is started again (once per tap, never
 * while a start is under way); one whose start is still to come starts now. */
#define WD_START_AFTER_MS	4000
#define WD_GRACE_MS		120000
#define WD_READY_MARKER		"/run/ztos-waydroid-boot-ready"
#define WD_CONFIG		"/var/lib/waydroid/waydroid.cfg"
#define WD_BOOT_UNIT		"ztos-waydroid-boot.service"
#define WD_SESSION_UNIT		"ztos-waydroid-session.service"
#define WD_GO_NAME		"ztmetro-android-go"	/* in XDG_RUNTIME_DIR */
#define WD_MSG_BOOTING		"ztOSARTv1 Android Virtual Runtime is still booting up..."
#define WD_MSG_DOWN		"ztOSARTv1 Android Virtual Runtime is not running."
#define WD_MSG_STOPPED		"ztOSARTv1 Android Virtual Runtime has stopped."

enum { WD_NONE, WD_READY, WD_STARTING, WD_DOWN, WD_FAILED };
static const char *const WD_NAMES[] = { "not set up", "ready", "starting", "not running", "failed" };
static int g_wd_state = -1;
static bool g_wd_pending;		/* the start after the boot is still to come */
static bool g_wd_was_ready;		/* ready once in this session */
static uint32_t g_wd_start_ms;		/* this shell started it then (0: never) */
static uint32_t g_wd_unready_ms;	/* the session seen running without the marker since */
static int g_wd_fd = -1;
static int g_wd_settle_tries;		/* the countdown started again (touch, animation) */
static struct wl_event_source *g_wd_source, *g_wd_timer, *g_wd_grace_timer, *g_wd_check_timer;

/* the user manager's directory for a unit's control group, if it runs */
static bool wd_unit_runs(const char *unit) {
	char path[256];
	unsigned uid = (unsigned)getuid();
	snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/app.slice/%s",
		uid, uid, unit);
	if (access(path, F_OK) == 0) {
		return true;
	}
	snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/%s", uid, uid, unit);
	return access(path, F_OK) == 0;
}

static void wd_badges_redraw(struct zt_server *server) {
	for (int i = 0; i < server->n_tiles; i++) {
		if (wd_command(server->tiles[i].command)) {
			draw_tile(server, i);
		}
	}
	for (int i = 0; i < server->n_items; i++) {
		if (!server->items[i].header && server->items[i].layer.tex && wd_command(server->items[i].command)) {
			draw_item(server, i);
		}
	}
	for (int i = 0; i < server->cf_n; i++) {
		struct zt_toplevel *t = server->cf_cards[i];
		if (t && wd_app_id(t->xdg_toplevel->app_id)) {
			if (server->cf_icon[i].tex) {
				cf_icon_bake(server, i);
			}
			if (server->cf_band[i].tex && server->cf_band_side > 0) {
				cf_band_bake(server, i, server->cf_band_side);
			}
		}
	}
	damage(server);
}

static int wd_grace_over(void *data);

/* The state now, from what is on the system; the badges follow it */
static int wd_eval(struct zt_server *server) {
	int st;
	bool session = false;
	if (g_nested || access(WD_CONFIG, F_OK) != 0) {
		st = WD_NONE;
	} else {
		bool booting = wd_unit_runs(WD_BOOT_UNIT), marker = access(WD_READY_MARKER, F_OK) == 0;
		session = wd_unit_runs(WD_SESSION_UNIT);
		uint32_t now = now_ms();
		if (session && marker && !booting) {
			st = WD_READY;
		} else if (booting || (g_wd_start_ms && now - g_wd_start_ms < 5000)) {
			st = WD_STARTING;	/* (asked for: its unit not there yet) */
		} else if (session) {
			/* up without having said it is ready: a while, then failed */
			if (!g_wd_unready_ms) {
				g_wd_unready_ms = now | 1;
				if (!g_wd_grace_timer) {
					g_wd_grace_timer = wl_event_loop_add_timer(server->loop, wd_grace_over, server);
				}
				if (g_wd_grace_timer) {
					wl_event_source_timer_update(g_wd_grace_timer, WD_GRACE_MS + 50);
				}
			}
			st = now - g_wd_unready_ms < WD_GRACE_MS ? WD_STARTING : WD_FAILED;
		} else if (g_wd_was_ready || g_wd_start_ms) {
			st = WD_FAILED;
		} else {
			st = g_wd_pending ? WD_STARTING : WD_DOWN;
		}
	}
	if (!session) {
		g_wd_unready_ms = 0;
	}
	if (st != g_wd_state) {
		if (st == WD_READY && g_wd_start_ms) {
			wlr_log(WLR_INFO, "waydroid: ready after %.1f s", (now_ms() - g_wd_start_ms) / 1000.0);
		} else {
			wlr_log(WLR_INFO, "waydroid: %s", WD_NAMES[st]);
		}
		if (st == WD_READY) {
			g_wd_was_ready = true;
			g_wd_start_ms = 0;
		}
		g_wd_state = st;
	}
	int badge = st == WD_STARTING ? WD_BADGE_WAIT : st == WD_DOWN || st == WD_FAILED ? WD_BADGE_FAIL :
		WD_BADGE_NONE;
	/* (not started yet after the boot: waiting, not failed) */
	if (st == WD_DOWN && g_wd_pending) {
		badge = WD_BADGE_WAIT;
	}
	if (badge != g_wd_badge) {
		g_wd_badge = badge;
		if (server->width > 0) {
			wd_badges_redraw(server);
		}
	}
	return st;
}

static int wd_grace_over(void *data) {
	wd_eval(data);
	return 0;
}

/* inotify: the marker in /run, a unit's control group made or removed */
static int wd_changed(int fd, uint32_t mask, void *data) {
	char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	while (read(fd, buf, sizeof(buf)) > 0) {
	}
	wd_eval(data);
	return 0;
}

/* At the shell's start: the watches, and the state as it is */
void wd_init(struct zt_server *server) {
	if (g_nested || access(WD_CONFIG, F_OK) != 0) {
		g_wd_state = WD_NONE;
		return;
	}
	int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd >= 0) {
		char path[256];
		unsigned uid = (unsigned)getuid();
		inotify_add_watch(fd, "/run", IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM | IN_CLOSE_WRITE);
		snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service", uid, uid);
		inotify_add_watch(fd, path, IN_CREATE | IN_DELETE | IN_ONLYDIR);
		snprintf(path, sizeof(path), "/sys/fs/cgroup/user.slice/user-%u.slice/user@%u.service/app.slice", uid, uid);
		inotify_add_watch(fd, path, IN_CREATE | IN_DELETE | IN_ONLYDIR);
		g_wd_fd = fd;
		g_wd_source = wl_event_loop_add_fd(server->loop, fd, WL_EVENT_READABLE, wd_changed, server);
	}
	/* not up: started once the lock screen has settled, the word not given yet */
	if (!wd_unit_runs(WD_SESSION_UNIT)) {
		char path[256];
		unlink(runtime_file(path, sizeof(path), WD_GO_NAME));
		g_wd_pending = true;
	}
	wd_eval(server);
}

/* Started (the word given, the boot unit asked for), unless it runs or a
 * start is under way */
static void wd_start(struct zt_server *server, const char *why) {
	if (g_wd_state != WD_NONE) {
		/* The word first, whatever else: at boot the unit is already running
		 * (login started it) and is waiting for exactly this file; returning
		 * below without it left Android to the unit's own 180 s limit. */
		char go[256];
		int gfd = open(runtime_file(go, sizeof(go), WD_GO_NAME), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
		if (gfd >= 0) {
			close(gfd);
		}
	}
	if (g_wd_state == WD_NONE || wd_unit_runs(WD_BOOT_UNIT) || wd_unit_runs(WD_SESSION_UNIT) ||
			(g_wd_start_ms && now_ms() - g_wd_start_ms < 5000)) {
		g_wd_pending = false;
		return;	/* (running, or on its way) */
	}
	if (g_wd_timer) {
		wl_event_source_timer_update(g_wd_timer, 0);
	}
	char path[256];
	int fd = open(runtime_file(path, sizeof(path), WD_GO_NAME), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
	if (fd >= 0) {
		close(fd);
	}
	run_detached("sh", "-c", "exec systemctl --user --no-block start " WD_BOOT_UNIT, NULL);
	g_wd_pending = false;
	g_wd_start_ms = now_ms() | 1;
	if (!g_wd_check_timer) {
		g_wd_check_timer = wl_event_loop_add_timer(server->loop, wd_grace_over, server);
	}
	if (g_wd_check_timer) {
		wl_event_source_timer_update(g_wd_check_timer, ZT_TIMER_WD_SETTLE_MS);	/* (no unit came: failed) */
	}
	wlr_log(WLR_INFO, "waydroid: starting in the background (%s)", why);
	wd_eval(server);
}

/* The lock screen settled after the boot: Waydroid, a few seconds on */
static int wd_settle_fired(void *data) {
	struct zt_server *server = data;
	bool touched = false;
	for (int i = 0; i < MAX_TOUCH; i++) {
		touched |= server->touches[i].used;
	}
	if (!g_wd_pending) {
		return 0;
	}
	if ((touched || animating(server, NULL) || server->splash) && ++g_wd_settle_tries < 8) {
		/* again, from now (at most 8 times: something that never stops
		 * moving does not keep Android off) */
		wl_event_source_timer_update(g_wd_timer, WD_START_AFTER_MS);
		return 0;
	}
	char why[64];
	snprintf(why, sizeof(why), "%.1f s after the lock screen", (now_ms() - server->boot_done_ms) / 1000.0);
	wlr_log(WLR_INFO, "waydroid: starting in the background %.0f s after the lock screen",
		(now_ms() - server->boot_done_ms) / 1000.0);
	wd_start(server, why);
	return 0;
}

void wd_after_boot(struct zt_server *server) {
	if (!g_wd_pending || g_wd_state == WD_NONE) {
		return;
	}
	if (!g_wd_timer) {
		g_wd_timer = wl_event_loop_add_timer(server->loop, wd_settle_fired, server);
	}
	if (g_wd_timer) {
		wl_event_source_timer_update(g_wd_timer, WD_START_AFTER_MS);
	}
}

/* the banner with the shell's word: one, refreshed, not kept anywhere */
static void wd_toast(struct zt_server *server, const char *text) {
	snprintf(g_sys_toast, sizeof(g_sys_toast), "%s", text);
	draw_toast(server);
	animate(server, &server->toast_y, 1.0f, ZT_ANIM_WD_TOAST_MS, 0, false);
	wl_event_source_timer_update(server->toast_timer, TOAST_MS);
	damage(server);
}

/* launch(): an app under Waydroid while it is not ready is not launched */
bool wd_launch_blocked(struct zt_server *server, const char *command) {
	if (!wd_command(command) || g_wd_state == WD_NONE) {
		return false;
	}
	struct zt_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->mapped && !t->waydroid_boot && t->launch_command[0] && !strcmp(t->launch_command, command)) {
			return false;	/* (its window is there: shown as ever) */
		}
	}
	int st = wd_eval(server);
	if (st == WD_READY) {
		return false;
	}
	server->tapped = -1;	/* (the tile springs back) */
	server->tapped_item = -1;
	if (st == WD_STARTING) {
		wd_toast(server, WD_MSG_BOOTING);
		if (g_wd_pending) {
			wd_start(server, "an Android app was tapped before the start was due");
		}
	} else {
		bool stopped = st == WD_FAILED;
		wd_toast(server, stopped ? WD_MSG_STOPPED : WD_MSG_DOWN);
		g_wd_start_ms = 0;	/* (a new start, for this tap) */
		wd_start(server, stopped ? "it had stopped; an Android app was tapped" : "an Android app was tapped");
	}
	wlr_log(WLR_INFO, "waydroid: '%s' not launched: %s", command, WD_NAMES[st]);
	return true;
}

/* The cards as the apps are now (landscape only; upright nothing is done):
 * on a map, an unmap, a first frame, an app in front or not. Titles are made
 * only for cards whose app changed. The split goes the way it now has to
 * (at once with `snap_split`, as the screen turns). */
void cf_rebuild(struct zt_server *server, bool snap_split) {
	if (!start_land(server) || server->width <= 0) {
		return;
	}
	int n = 0;
	struct zt_toplevel *t;
	wl_list_for_each(t, &server->toplevels, link) {
		const char *tid = t->xdg_toplevel->app_id;
		if (t->mapped && !t->background_hidden && !t->waydroid_boot && t->commit_ms &&
				!(tid && !strcmp(tid, "Waydroid")) && n < MAX_CARDS) {
			server->cf_cards[n++] = t;
		}
	}
	server->cf_n = n;
	if (n > 0) {
		cf_divider_bake(server);
	}
	/* (made at the largest a card can be, drawn at its size now: the
	 * divider's drag changes the size, never this) */
	float side = cf_card_side_max(server);
	if (side != server->cf_band_side) {
		memset(server->cf_band_of, 0, sizeof(server->cf_band_of));	/* (another size: all again) */
		memset(server->cf_icon_of, 0, sizeof(server->cf_icon_of));
		server->cf_band_side = side;
	}
	for (int i = 0; i < n; i++) {
		if (server->cf_band_of[i] != server->cf_cards[i] || !server->cf_band[i].tex) {
			cf_band_bake(server, i, side);
		}
		if (server->cf_icon_of[i] != server->cf_cards[i] || !server->cf_icon[i].tex) {
			cf_icon_bake(server, i);
		}
	}
	float last = n > 0 ? (float)(n - 1) : 0.0f;
	if (server->cf_x > last || server->cf_x < 0) {
		server->cf_moving = false;
		snap(server, &server->cf_x, server->cf_x < 0 ? 0.0f : last);
	}
	if (server->cf_drop_card >= 0) {
		server->cf_drop_card = -1;	/* (the card thrown off has gone) */
		snap(server, &server->cf_drop, 0.0f);
	}
	float target = n > 0 ? 1.0f : 0.0f;
	if (snap_split) {
		snap(server, &server->split_t, target);
	} else if (anim_target(server, &server->split_t) != target) {
		bool opening = target > 0.5f && anim_target(server, &server->split_t) < 0.5f;
		animate(server, &server->split_t, target, CF_SPLIT_MS, 0, false);
		if (opening) {
			cf_sweep(server);	/* (with more than one card come at once) */
		}
	}
	damage(server);
}

/* The cards run past from the first (the most recent app) to the last and
 * settle, easing out (or back to the first, CF_SWEEP_ENDS_ON_LAST 0): as the
 * screen has turned to landscape Start, and as the split opens. A finger on
 * the cover-flow stops it where it is (anim_stop). One card: nothing. */
void cf_sweep(struct zt_server *server) {
	int n = server->cf_n;
	if (n < 2 || server->cf_rail) {
		return;	/* (one card: nothing; the icon rail: no sweep) */
	}
	uint32_t ms = CF_SWEEP_MS * (uint32_t)(n - 1);
	ms = ms > CF_SWEEP_MAX_MS ? CF_SWEEP_MAX_MS : ms;
	anim_stop(server, &server->cf_x);
	server->cf_moving = false;
	server->cf_x = 0.0f;
	animate(server, &server->cf_x, (float)(n - 1), ms, 0, false);
	if (!CF_SWEEP_ENDS_ON_LAST) {
		animate(server, &server->cf_x, 0.0f, ms, ms, false);	/* (queued after the first) */
	}
	wlr_log(WLR_INFO, "cover-flow: sweep over %d cards in %u ms", n, ms);
}

/* A window going for good: no card or title points at it any more. */
void cf_forget(struct zt_server *server, struct zt_toplevel *toplevel) {
	for (int i = 0; i < MAX_CARDS; i++) {
		if (server->cf_band_of[i] == toplevel) {
			server->cf_band_of[i] = NULL;
		}
		if (server->cf_icon_of[i] == toplevel) {
			server->cf_icon_of[i] = NULL;
		}
	}
	int at = 0;
	for (int i = 0; i < server->cf_n; i++) {
		if (server->cf_cards[i] != toplevel) {
			server->cf_cards[at++] = server->cf_cards[i];
		}
	}
	server->cf_n = at;
	if (server->cf_prepared == toplevel) {
		server->cf_prepared = NULL;
	}
	cf_rebuild(server, false);
}

/* The middle card tapped: its app in front. One that turns grows out of its
 * card, in landscape; one that does not opens as usual and the screen turns
 * upright with it (rot_target). */
void cf_open(struct zt_server *server, int i) {
	if (i < 0 || i >= server->cf_n || !server->cf_cards[i]->mapped) {
		return;
	}
	struct zt_toplevel *t = server->cf_cards[i];
	hap(server, HAP_TAP, HG_NAV);
	bool grow = start_land(server) && app_turns(t);
	float side = cf_card_side(server), cx, z, angle, left = cf_left(server, -server->page * (float)view_w(server));
	cf_place(server, i, left, &cx, &z, &angle);
	float cy = cf_mid_y(server), k = server->eye / (server->eye - z);	/* (the middle card, forward) */
	wlr_log(WLR_INFO, "cover-flow: open '%s'%s", app_name(t), grow ? "" : " (upright)");
	show_toplevel(server, t);
	if (grow) {
		/* the launch flip, from the square as it looks (forward) */
		lf_begin(server, LF_CARD, i, cx - side * k / 2, cy - side * k / 2, side * k, side * k,
			server->accent, NULL, NULL, t);
	}
}

/* ---- the icon rail: the cover-flow's narrow form ----------------------------
 *
 * With the divider dragged in below CF_FLOW_MIN (with CF_MODE_HYST either
 * side, so a finger resting there does not flicker it), the open apps show
 * as their icons only (the app list's: glyph on the accent), RAIL_ICON big,
 * RAIL_PITCH apart, most recent at the top, scrolling up and down with the
 * lists' glide. The column is turned RAIL_SLANT_DEG about its vertical
 * middle so that its face looks toward Start: the edge by the divider
 * farther, the outer edge nearer, a shelf of icons turned to Start. Each
 * icon has the cards' light edge. A tap opens the app (the launch flip from
 * the icon); an icon thrown toward the outer edge closes it (card_close). */
#define RAIL_PITCH	60.0f
#define RAIL_TOP	18.0f

double rail_max(struct zt_server *server) {
	double h = 2 * RAIL_TOP + server->cf_n * RAIL_PITCH - (RAIL_PITCH - RAIL_ICON);
	return h > area_h(server) ? h - area_h(server) : 0;
}

/* icon i's top left, unslanted, view points */
void rail_icon_xy(struct zt_server *server, int i, float page_dx, float *x, float *y) {
	*x = cf_left(server, page_dx) + (float)cf_width(server) / 2 - RAIL_ICON / 2;
	*y = (float)(area_y(server) + RAIL_TOP + i * RAIL_PITCH - server->rail_scroll);
}

int rail_icon_at(struct zt_server *server, double x, double y) {
	for (int i = 0; i < server->cf_n; i++) {
		float ix, iy;
		rail_icon_xy(server, i, -server->page * (float)view_w(server), &ix, &iy);
		if (x >= ix - 8 && x < ix + RAIL_ICON + 8 && y >= iy - 6 && y < iy + RAIL_ICON + 6) {
			return i;
		}
	}
	return -1;
}

/* Cover-flow or rail, by where the divider is: with hysteresis, the change
 * over CF_MODE_MS; `snap_it` at once (as the screen turns). */
void cf_mode_update(struct zt_server *server, bool snap_it) {
	bool rail = server->cf_rail;
	if (snap_it) {
		rail = server->cf_w < CF_FLOW_MIN;
	} else if (!rail && server->cf_w < CF_FLOW_MIN - CF_MODE_HYST) {
		rail = true;
	} else if (rail && server->cf_w > CF_FLOW_MIN + CF_MODE_HYST) {
		rail = false;
	}
	if (snap_it) {
		server->cf_rail = rail;
		snap(server, &server->rail_t, rail ? 1.0f : 0.0f);
	} else if (rail != server->cf_rail) {
		server->cf_rail = rail;
		animate(server, &server->rail_t, rail ? 1.0f : 0.0f, CF_MODE_MS, 0, false);
		wlr_log(WLR_INFO, "split: %s at %.0f points", rail ? "icon rail" : "cover-flow", server->cf_w);
	}
}

/* The divider tapped: to the other form, at the width last used in it. The
 * divider springs there (as when let go past an end) and the form changes
 * on the way, by cf_mode_update (its CF_MODE_MS cross-fade and hysteresis);
 * into the cover-flow, the sweep once it lands. The choice is kept. */
void cf_split_toggle(struct zt_server *server) {
	bool flow = server->cf_rail;
	float to = cf_form_w(server, flow, flow ? server->cf_w_flow : server->cf_w_rail);
	server->cf_w_to = to;
	server->cf_w_v = 0;
	server->cf_w_moving = true;
	server->cf_sweep_landing = flow;
	server->physics_ms = now_ms();
	server->moving = true;
	server->cf_flow_kept = flow;
	config_keep_text("split_mode", flow ? "flow" : "rail");
	wlr_log(WLR_INFO, "split: divider tapped: %s at %.0f points", flow ? "cover-flow" : "icon rail", to);
	damage(server);
}

/* The cover-flow at rest on a card: that one window (only it) is asked for
 * its landscape size now, so that a tap finds it drawn at it. Not Waydroid's
 * or ATL's (upright only, and a frozen Android window would not redraw), not
 * one already at its size. A core app that does not draw while not in front
 * draws when it comes forward; nothing is lost either way (the launch flip
 * holds its picture until it has). */
void cf_prepare(struct zt_server *server, struct zt_toplevel *t) {
	if (t == server->cf_prepared) {
		return;
	}
	server->cf_prepared = t;
	if (!t->mapped || !app_turns(t) || t->android_runtime || t->conf_orient == server->orient ||
			!t->xdg_toplevel->base->initialized) {
		return;
	}
	int w = area_w(server), gw = t->xdg_toplevel->base->geometry.width;
	int h = (int)(area_h(server) / (gw > w ? (double)w / gw : 1.0));
	t->sent_w = w;
	t->sent_h = h;
	t->size_serial = wlr_xdg_toplevel_set_size(t->xdg_toplevel, w, h);
	t->rot_pending = true;
	t->rot_sent_ms = now_ms();
	t->conf_orient = server->orient;
	wlr_log(WLR_INFO, "cover-flow: '%s' asked for its landscape size ahead (%dx%d)", app_name(t), w, h);
}

/* An icon on the rail tapped: its app, with the launch flip from the icon */
void rail_open(struct zt_server *server, int i) {
	if (i < 0 || i >= server->cf_n || !server->cf_cards[i]->mapped) {
		return;
	}
	struct zt_toplevel *t = server->cf_cards[i];
	hap(server, HAP_TAP, HG_NAV);
	float x, y;
	rail_icon_xy(server, i, -server->page * (float)view_w(server), &x, &y);
	bool flip = start_land(server) && app_turns(t);
	wlr_log(WLR_INFO, "icon rail: open '%s'%s", app_name(t), flip ? "" : " (upright)");
	show_toplevel(server, t);
	if (flip) {
		lf_begin(server, LF_ICON, i, x, y, RAIL_ICON, RAIL_ICON, server->accent, NULL, NULL, t);
	}
}

/* The divider: a dark bar the view's height, three dots in its middle
 * (Windows 8.1's snap bar); black with lighter edges in dark, a dark grey on
 * the white of light. Made once per theme (and as the screen turns). */
void cf_divider_bake(struct zt_server *server) {
	int theme = shell_light(server) ? 1 : 0;
	if (server->cf_divider.tex && server->cf_divider_theme == theme) {
		return;
	}
	double w = CF_DIVIDER_W, h = server->width;	/* (the landscape view's height) */
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
	if (theme) {
		cairo_set_source_rgb(cr, ZT_RGB_DIVIDER_LIGHT);
		cairo_paint(cr);
	} else {
		cairo_set_source_rgb(cr, 0, 0, 0);
		cairo_paint(cr);
		cairo_set_source_rgb(cr, ZT_RGB_DIVIDER_DARK);
		cairo_rectangle(cr, 0, 0, 1, h);
		cairo_rectangle(cr, w - 1, 0, 1, h);
		cairo_fill(cr);
	}
	cairo_set_source_rgb(cr, theme ? 1.0 : ZT_LUM_DIVIDER_GRIP_DARK,
		theme ? 1.0 : ZT_LUM_DIVIDER_GRIP_DARK, theme ? 1.0 : ZT_LUM_DIVIDER_GRIP_DARK);
	for (int k = -1; k <= 1; k++) {
		cairo_arc(cr, w / 2, h / 2 + k * 7.0, 1.6, 0, 2 * M_PI);
		cairo_fill(cr);
	}
	zt_buffer_show(server, &server->cf_divider, buffer, cr, w, h);
	server->cf_divider_theme = theme;
}

static void launch_cmd(struct zt_server *server, const char *cmd) {
	for (int i = 0; i < server->n_tiles; i++) {
		if (strstr(server->tiles[i].command, cmd)) {
			launch_tile(server, i);
			return;
		}
	}
	launch(server, cmd);
}

/* Start a helper and do not wait for it: nothing here may block a frame. */
void run_detached(const char *program, const char *a1, const char *a2, const char *a3) {
	/* nested, these would act on the desktop (nmcli, wpctl, systemctl reboot,
	 * pacman…); only the app list's own helper runs */
	if (g_nested && strcmp(program, "ztapps") != 0) {
		wlr_log(WLR_INFO, "nested: not running %s %s", program, a1 ? a1 : "");
		return;
	}
	pid_t pid = vfork();	/* (not fork: see launch_core) */
	if (pid == 0) {
		setsid();
		child_priority();
		signal(SIGCHLD, SIG_DFL);
		int null = open("/dev/null", O_RDWR);
		if (null >= 0) {
			dup2(null, 1);
			dup2(null, 2);
		}
		close_inherited();
		execlp(program, program, a1, a2, a3, (char *)NULL);
		_exit(127);
	}
}

static void modem_tell(const char *line) {
	int fd = open("/run/ztoscorenetworking.ctl", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd >= 0) {
		if (write(fd, line, strlen(line)) < 0) {
			wlr_log(WLR_ERROR, "the modem daemon did not take '%s'", line);
		}
		close(fd);
	} else {
		wlr_log(WLR_INFO, "no modem daemon to tell '%s'", line);
	}
}

/* A notification goes from the list, by its place in it. */
void note_remove(struct zt_server *server, int i) {
	memmove(&server->notes[i], &server->notes[i + 1], sizeof(server->notes[0]) * (size_t)(server->n_notes - i - 1));
	server->n_notes--;
	server->notes_dirty = true;
	lock_notes_changed(server);
}

/* A tap on a notification whose sender offered to open: it hears of it. */
void note_invoke(uint32_t nid) {
	char id[16];
	snprintf(id, sizeof(id), "%u", nid);
	run_detached("ztnotifyd", "--invoke", id, NULL);
}

void shade_activate(struct zt_server *server, int index) {
	if (index >= 8) {
		hap(server, HAP_TICK, HG_SYSTEM);
	}
	switch (index < 8 ? 100 + server->quick[index] : index) {
	case 100 + Q_WIFI:
		hap(server, HAP_TAP, HG_SYSTEM);
		server->shade_wifi = !server->shade_wifi;
		run_detached("nmcli", "radio", "wifi", server->shade_wifi ? "on" : "off");
		if (!server->shade_wifi) {
			/* gone now, whatever was last measured */
			server->wifi_bars = -1;
			server->wifi_read_ms = now_ms();
		}
		draw_shade(server);
		draw_status(server);
		damage(server);
		break;
	case 100 + Q_DATA:
		/* ztoscorenetworkingd's: it says in its report what came of it */
		hap(server, HAP_TAP, HG_SYSTEM);
		server->cell_data_on = !server->cell_data_on;
		modem_tell(server->cell_data_on ? "data on\n" : "data off\n");
		draw_shade(server);
		damage(server);
		break;
	case 100 + Q_FLASHLIGHT: {
		const char *tpath = TORCH_PATH;
		FILE *f = tpath[0] ? fopen(tpath, "w") : NULL;
		if (!f) {
			break;	/* not loaded: the tile is drawn faint */
		}
		hap(server, HAP_TAP, HG_SYSTEM);
		server->shade_torch = !server->shade_torch;
		fprintf(f, "%d\n", server->shade_torch ? TORCH_LEVEL : 0);
		fclose(f);
		draw_shade(server);
		damage(server);
		break;
	}
	case 100 + Q_BLUETOOTH:
		/* bluetoothd's adapter (zrn-bluetooth.service attaches it) */
		if (access("/sys/class/bluetooth/hci0", F_OK) != 0) {
			break;	/* not attached: the tile is drawn faint */
		}
		hap(server, HAP_TAP, HG_SYSTEM);
		server->shade_bt = !server->shade_bt;
		run_detached("bluetoothctl", "power", server->shade_bt ? "on" : "off", NULL);
		draw_shade(server);
		damage(server);
		break;
	case 100 + Q_ROTATION:
		/* ROTATION LOCK: upright whatever the sensor says (kept in the
		 * config); the sensor's detection goes off with it */
		hap(server, HAP_TAP, HG_SYSTEM);
		server->rotation_lock = !server->rotation_lock;
		config_keep("rotation_lock", server->rotation_lock ? 1 : 0);
		rot_tell_sensor(server);
		wlr_log(WLR_INFO, "rotation lock %s", server->rotation_lock ? "on" : "off");
		draw_shade(server);
		damage(server);
		break;
	case 100 + Q_LOCATION:
	case 100 + Q_NONE:
		break;	/* nothing behind them yet: see shade_tile_draw */
	case 100 + Q_AIRPLANE: /* the modem's radio (ztoscorenetworkingd) and Wi-Fi */
		hap(server, HAP_CLICK, HG_SYSTEM);
		server->shade_airplane = !server->shade_airplane;
		server->cell_airplane = server->shade_airplane;
		modem_tell(server->shade_airplane ? "airplane on\n" : "airplane off\n");
		server->shade_wifi = !server->shade_airplane;
		run_detached("nmcli", "radio", "wifi", server->shade_airplane ? "off" : "on");
		if (!server->shade_wifi) {
			server->wifi_bars = -1;
			server->wifi_read_ms = now_ms();
		}
		draw_shade(server);
		draw_status(server);
		damage(server);
		break;
	case 100 + Q_VIBRATE:
		server->haptics_enabled = !server->haptics_enabled;
		config_keep("haptics", server->haptics_enabled);
		hap(server, HAP_CLICK, HG_SYSTEM);	/* felt, if it was switched on */
		draw_shade(server);
		damage(server);
		break;
	case 100 + Q_BRIGHTNESS:
		hap(server, HAP_TICK, HG_SYSTEM);
		if (server->shade_brightness <= 25) {
			server->shade_brightness = 50;
		} else if (server->shade_brightness <= 50) {
			server->shade_brightness = 75;
		} else if (server->shade_brightness <= 75) {
			server->shade_brightness = 100;
		} else {
			server->shade_brightness = 25;
		}
		config_keep("brightness", server->shade_brightness);	/* remembered */
		backlight_manual();	/* a hand on it: the light sensor steps back */
		backlight_set(server->shade_brightness);
		draw_shade(server);
		damage(server);
		break;
	case 100 + Q_SETTINGS:
		hap(server, HAP_TAP, HG_SYSTEM);
		shade_set_open(server, false);
		launch_cmd(server, "ztsettings");
		break;
	case 8: /* CLEAR ALL */
		server->n_notes = 0;
		server->notes_dirty = true;
		server->note_scroll = 0;
		server->note_v = 0;
		lock_notes_changed(server);
		draw_shade(server);
		damage(server);
		break;
	case 9: /* ALL SETTINGS */
		shade_set_open(server, false);
		launch_cmd(server, "ztsettings");
		break;
	case 10: /* the bar along the bottom */
		shade_set_open(server, false);
		break;
	case 11: case 12: case 13: {
		static const char *const what[] = { "previous", "play-pause", "next" };
		hap(server, HAP_TAP, HG_SYSTEM);
		run_detached("playerctl", what[index - 11], NULL, NULL);
		if (index == 12) {
			server->media_playing = !server->media_playing;
			draw_shade(server);
			draw_volume(server);
			draw_lock_media(server);
			damage(server);
		}
		break;
	}
	default:
		if (index >= 20 && index - 20 < server->n_notes) {
			int ni = index - 20;
			char target_cmd[128] = "";
			const char *nkey = note_key(server, server->notes[ni].app, server->notes[ni].who);
			if (nkey && nkey[0]) {
				for (int ti = 0; ti < server->n_tiles; ti++) {
					if (strcasestr(server->tiles[ti].command, nkey) ||
					    strcasestr(server->tiles[ti].label, nkey)) {
						snprintf(target_cmd, sizeof(target_cmd), "%s", server->tiles[ti].command);
						break;
					}
				}
				if (!target_cmd[0]) {
					for (int ii = 0; ii < server->n_items; ii++) {
						if (strcasestr(server->items[ii].command, nkey) ||
						    strcasestr(server->items[ii].name, nkey)) {
							snprintf(target_cmd, sizeof(target_cmd), "%s", server->items[ii].command);
							break;
						}
					}
				}
			}
			if (server->notes[ni].nid) {
				note_invoke(server->notes[ni].nid);
			}
			if (target_cmd[0] || server->notes[ni].nid) {
				note_remove(server, ni);
				draw_shade(server);
				shade_set_open(server, false);
				if (target_cmd[0]) {
					launch_cmd(server, target_cmd);
				}
				damage(server);
				break;
			}
			/* fallback if no app matched: expand/collapse text */
			server->notes[ni].expanded = !server->notes[ni].expanded;
			server->notes_dirty = true;
			draw_shade(server);
			damage(server);
		}
		break;
	}
}

