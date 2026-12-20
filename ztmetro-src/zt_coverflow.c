#include "ztmetro_internal.h"
#include "zt_coverflow.h"

/* The cover-flow (see "cover-flow"), in the view frame: far cards first, the
 * middle one last, each through its window's own surfaces; seen from the
 * cover-flow's own middle; the middle card's title under it. Nothing is made
 * here: it costs its quads. */
/* The cover-flow's stage: black in both themes, from the apps' area's edge
 * to the split line (not under the bar beside it, whose frost does not see
 * it: the round-5 rule), faded into the theme's base over its last
 * CF_STAGE_SEAM points with the veil's gradient; with split_t and cf_stage_t. */
void cf_stage_draw(struct zt_server *server, float page_dx) {
	float alpha = server->split_t * server->cf_stage_t;
	if (!start_land(server) || alpha <= 0.003f) {
		return;
	}
	float left = cf_left(server, page_dx), split = left + (float)cf_width(server);
	float h = (float)view_h(server), m[16];
	if (split <= 0.0f) {
		return;
	}
	mat_identity(m);
	mat_translate(m, left, 0);
	mat_scale(m, (float)cf_width(server), h);
	quad(server, GL_TEXTURE_2D, server->black_tex, m, alpha, false, false, 1.0f, 1.0f);
	if (server->veil_tex && server->veil_bg == shell_bg_color(server)) {
		/* the seam: the veil's column (the base, full to none) laid across,
		 * full at the split line, none CF_STAGE_SEAM points in */
		mat_identity(m);
		m[0] = 0.0f;
		m[1] = h;
		m[4] = -CF_STAGE_SEAM;
		m[5] = 0.0f;
		m[12] = split;
		m[13] = 0.0f;
		quad(server, GL_TEXTURE_2D, server->veil_tex, m, alpha, false, false, 1.0f, 1.0f);
	}
}

/* A rectangle in a card's own points (0..cw across, 0..ch down), drawn
 * through the card's matrix `pre`: its edge, its sheen, its reflection's fade. */
/* A reflection being drawn (cf_ramp_len > 0): its alpha down a quad at
 * local y0, h tall, as the floor's fade leaves it: none up to side - len,
 * all at the foot (side). Else none of it. */
static void cf_ramp(struct zt_server *server, float y0, float h) {
	float len = server->cf_ramp_len, side = server->cf_ramp_side;
	server->ramp_on = len > 0.0f;
	if (server->ramp_on) {
		server->quad_ramp[0] = (y0 - side + len) / len;
		server->quad_ramp[1] = h / len;
	}
}

static void cf_local_quad(struct zt_server *server, const float pre[16], float x, float y, float w, float h,
		GLuint tex, float alpha, bool swap_rb) {
	cf_ramp(server, y, h);
	float m[16];
	memcpy(m, pre, sizeof(m));
	mat_translate(m, x, y);
	mat_scale(m, w, h);
	quad(server, GL_TEXTURE_2D, tex, m, alpha, swap_rb, false, 1.0f, 1.0f);
}

/* the sleeve's light edge, a point wide, round a card cw x ch */
static void cf_edge(struct zt_server *server, const float pre[16], float cw, float ch, float alpha) {
	cf_local_quad(server, pre, 0, 0, cw, 1, server->white_tex, alpha, false);
	cf_local_quad(server, pre, 0, ch - 1, cw, 1, server->white_tex, alpha, false);
	cf_local_quad(server, pre, 0, 1, 1, ch - 2, server->white_tex, alpha, false);
	cf_local_quad(server, pre, cw - 1, 1, 1, ch - 2, server->white_tex, alpha, false);
}

/* a card's own label band along its foot, through its matrix */
static void cf_band_quad(struct zt_server *server, const float pre[16], int i, float side, float alpha) {
	struct zt_layer *l = &server->cf_band[i];
	if (!l->tex || server->cf_band_of[i] != server->cf_cards[i] || !l->tw || !l->th) {
		return;
	}
	float m[16], bh = side * (float)(l->h / l->w);	/* (made larger: drawn to this card's side) */
	cf_ramp(server, side - bh, bh);
	memcpy(m, pre, sizeof(m));
	mat_translate(m, 0, side - bh);
	mat_scale(m, side, bh);
	quad(server, GL_TEXTURE_2D, l->tex, m, alpha, true, false, (float)l->pw / l->tw, (float)l->ph / l->th);
}

void cf_draw(struct zt_server *server, float page_dx) {
	if (!start_land(server) || server->split_t <= 0.001f || server->cf_n <= 0) {
		return;
	}
	float left = cf_left(server, page_dx), rw = (float)cf_width(server), cy = cf_mid_y(server);
	float side = cf_card_side(server);
	if (left + rw <= 0) {
		return;
	}
	int n = server->cf_n, order[MAX_CARDS];
	for (int i = 0; i < n; i++) {
		order[i] = i;
	}
	for (int i = 1; i < n; i++) {	/* furthest from the middle first */
		int k = order[i], j = i - 1;
		float dk = fabsf((float)k - server->cf_x);
		for (; j >= 0 && fabsf((float)order[j] - server->cf_x) < dk; j--) {
			order[j + 1] = order[j];
		}
		order[j + 1] = k;
	}
	/* the vanishing point: the cover-flow's middle, on the glass */
	float vx = left + rw / 2, vy = cy, px = vx, py = vy;
	if (server->frame_on && !server->frame_ident) {
		const float *f = server->frame;
		px = f[0] * vx + f[4] * vy + f[12];
		py = f[1] * vx + f[5] * vy + f[13];
	}
	server->vp_on = true;
	server->vp_x = px;
	server->vp_y = py;
	server->quad_aa = true;
	for (int k = 0; k < n; k++) {
		int i = order[k];
		struct zt_toplevel *t = server->cf_cards[i];
		if (!t->mapped || !t->commit_ms || (t->background_hidden && i != server->cf_drop_card) ||
				(server->lf_on && server->lf_kind == LF_CARD && t == server->lf_card)) {
			continue;	/* (the card being opened is the launch flip) */
		}
		float cx, z, angle, d = (float)i - server->cf_x, ad = fabsf(d);
		cf_place(server, i, left, &cx, &z, &angle);
		float alpha = server->split_t * fminf(1.0f, fmaxf(0.0f, 4.5f - ad)), dy = 0.0f;
		if (i == server->cf_drop_card) {
			dy = server->cf_drop;
			alpha *= server->cf_drop > -300 ? 1.0f + server->cf_drop / 300 : 0.0f;
		}
		if (alpha <= 0.003f) {
			continue;
		}
		struct wlr_surface *surface = t->xdg_toplevel->base->surface;
		double crop_x, crop_y, crop_w, crop_h;
		cf_card_crop(t, &crop_x, &crop_y, &crop_w, &crop_h);
		float m[16];
		/* its reflection on the floor: the square and its band flipped about
		 * the card's foot, at CF_REFLECT, then the floor's black laid over,
		 * none at the foot to all CF_REFLECT_LEN of the side down (the floor
		 * is black: that is exact). Its edge, not its sheen. */
		/* (smoothed: the floor's black first, one quad, ramping from none
		 * at the foot to all CF_REFLECT_LEN up, over what is behind; then
		 * the reflection with the opposite ramp in its own alpha. Black
		 * laid over the reflection left a faint line where their two
		 * smoothed edges met) */
		float rpre[16];
		mat_identity(rpre);
		mat_translate3(rpre, cx, cy + dy, z);
		mat_rotate_y(rpre, angle);
		mat_translate(rpre, -side / 2, 1.5f * side);
		mat_scale(rpre, 1.0f, -1.0f);
		float len = CF_REFLECT_LEN * side;
		server->ramp_on = true;
		server->quad_ramp[0] = side / len;
		server->quad_ramp[1] = -side / len;
		memcpy(m, rpre, sizeof(m));
		mat_scale(m, side, side);
		quad(server, GL_TEXTURE_2D, server->black_tex, m, alpha, false, false, 1.0f, 1.0f);
		server->cf_ramp_side = side;
		server->cf_ramp_len = len;
		cf_ramp(server, 0, side);
		surface_crop_quad(server, surface, crop_x, crop_y, crop_w, crop_h, m, alpha * CF_REFLECT);
		cf_band_quad(server, rpre, i, side, alpha * CF_REFLECT);
		cf_edge(server, rpre, side, side, alpha * CF_REFLECT * CF_EDGE_ALPHA);
		server->cf_ramp_len = 0.0f;
		server->ramp_on = false;
		/* the card: its square, its band, its sleeve's edge and sheen (from
		 * the top corner nearest the viewer: a side card's inner one) */
		float pre[16];
		mat_identity(pre);
		mat_translate3(pre, cx, cy + dy, z);
		mat_rotate_y(pre, angle);
		mat_translate(pre, -side / 2, -side / 2);
		memcpy(m, pre, sizeof(m));
		mat_scale(m, side, side);
		surface_crop_quad(server, surface, crop_x, crop_y, crop_w, crop_h, m, alpha);
		cf_band_quad(server, pre, i, side, alpha);
		cf_edge(server, pre, side, side, alpha * CF_EDGE_ALPHA);
		if (server->cf_sheen_tex) {
			float sheen = alpha * (CF_SHEEN + CF_SHEEN_SIDE * fminf(ad, 1.0f));
			if (angle < 0) {
				/* (its right edge nearest the viewer: the sheen from there) */
				cf_local_quad(server, pre, side, 0, -side, side, server->cf_sheen_tex, sheen, false);
			} else {
				cf_local_quad(server, pre, 0, 0, side, side, server->cf_sheen_tex, sheen, false);
			}
		}
	}
	server->quad_aa = false;
	server->vp_on = false;
}

/* The icon rail (see "the icon rail"), in the view frame: the column
 * turned toward Start, each icon with its light edge; growing in as the
 * rail comes (rail_t), one thrown aside following the finger. */
void rail_draw(struct zt_server *server, float page_dx) {
	float a = server->split_t * server->rail_t;
	if (!start_land(server) || a <= 0.003f || server->cf_n <= 0) {
		return;
	}
	float left = cf_left(server, page_dx), rw = (float)cf_width(server);
	float ccx = left + rw / 2, ccy = area_y(server) + area_h(server) / 2.0f, px = ccx, py = ccy;
	if (server->frame_on && !server->frame_ident) {
		const float *f = server->frame;
		px = f[0] * ccx + f[4] * ccy + f[12];
		py = f[1] * ccx + f[5] * ccy + f[13];
	}
	server->vp_on = true;
	server->vp_x = px;
	server->vp_y = py;
	float pre[16];
	mat_identity(pre);
	mat_translate(pre, ccx, ccy);
	mat_rotate_y(pre, RAIL_SLANT_DEG);	/* (the divider's edge back: it looks toward Start) */
	mat_translate(pre, -ccx, -ccy);
	float grow = 0.6f + 0.4f * server->rail_t;
	for (int i = 0; i < server->cf_n; i++) {
		struct zt_toplevel *t = server->cf_cards[i];
		struct zt_layer *l = &server->cf_icon[i];
		if (!t->mapped || (t->background_hidden && i != server->cf_drop_card) || !l->tex ||
				server->cf_icon_of[i] != t || (server->lf_on && server->lf_kind == LF_ICON && t == server->lf_card)) {
			continue;
		}
		float x, y;
		rail_icon_xy(server, i, page_dx, &x, &y);
		if (y > view_h(server) || y + RAIL_ICON < 0) {
			continue;
		}
		float alpha = a, dx = 0.0f;
		if (i == server->cf_drop_card && server->cf_rail) {
			dx = server->cf_drop;
			alpha *= fmaxf(0.0f, fminf(1.0f, 1.0f + server->cf_drop / 120.0f));
		}
		float sz = RAIL_ICON * grow, ip[16], m[16];
		memcpy(ip, pre, sizeof(ip));
		mat_translate(ip, x + RAIL_ICON / 2 - sz / 2 + dx, y + RAIL_ICON / 2 - sz / 2);
		memcpy(m, ip, sizeof(m));
		mat_scale(m, sz, sz);
		server->quad_aa = true;
		server->quad_mip = server->cf_icon_mip[i];
		quad(server, GL_TEXTURE_2D, l->tex, m, alpha, true, false, (float)l->pw / l->tw, (float)l->ph / l->th);
		server->quad_mip = false;
		cf_edge(server, ip, sz, sz, alpha * CF_EDGE_ALPHA);
		server->quad_aa = false;
	}
	server->vp_on = false;
}

/* the divider between the cover-flow (or the rail) and Start */
void cf_divider_draw(struct zt_server *server, float page_dx) {
	struct zt_layer *l = &server->cf_divider;
	if (!start_land(server) || server->split_t <= 0.003f || server->cf_n <= 0 || !l->tex) {
		return;
	}
	layer_draw(server, l, cf_left(server, page_dx) + (float)cf_width(server), (float)area_y(server), server->split_t);
}

