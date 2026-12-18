#include "ztmetro_internal.h"
#include "zt_turn.h"

/* ---- output -------------------------------------------------------------- */


void draw_app_surface(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct app_draw *draw = data;
	struct zt_server *server = draw->server;
	if (surface == draw->skip) {
		return;
	}
	struct wlr_texture *texture = wlr_surface_get_texture(surface);
	if (!texture || !wlr_texture_is_gles2(texture)) {
		return;
	}
	struct wlr_gles2_texture_attribs attribs;
	wlr_gles2_texture_get_attribs(texture, &attribs);
	float m[16];
	if (draw->pre_on) {
		memcpy(m, draw->pre, sizeof(m));	/* (a card: placed, turned and pushed back) */
	} else {
		mat_identity(m);
		mat_rotate_y(m, draw->angle);	/* round the screen's left edge */
	}
	mat_translate(m, draw->x, draw->y);
	mat_scale(m, (float)draw->fit * draw->scale, (float)draw->fit * draw->scale);	/* about the app area's corner */
	mat_translate(m, (float)(draw->ox + sx), (float)(draw->oy - STATUS_H + sy));
	mat_scale(m, surface->current.width, surface->current.height);
	/* The part of its buffer the surface shows (wp_viewport): all of it,
	 * usually; our own apps' lists show the stretch of a long page that is on
	 * the screen, and scroll by changing that alone. */
	struct wlr_fbox src;
	float u = 1.0f, v = 1.0f;
	wlr_surface_get_buffer_source_box(surface, &src);
	if (surface->current.buffer_width > 0 && surface->current.buffer_height > 0) {
		server->uv_off[0] = (float)(src.x / surface->current.buffer_width);
		server->uv_off[1] = (float)(src.y / surface->current.buffer_height);
		u = (float)(src.width / surface->current.buffer_width);
		v = (float)(src.height / surface->current.buffer_height);
	}
	/* (smoothed edges, as a launch flip's face: the window's own surface
	 * only, not its subsurfaces, whose edges inside it would show) */
	bool aa = server->quad_aa;
	server->quad_aa = aa && sx == 0 && sy == 0;
	quad(server, attribs.target, attribs.tex, m, draw->alpha, false, !attribs.has_alpha, u, v);
	server->quad_aa = aa;
	server->uv_off[0] = server->uv_off[1] = 0;
}

void frame_done_surface(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct app_draw *draw = data;
	wlr_surface_send_frame_done(surface, &draw->when);
	/* out now, not when the event loop next goes idle (after this frame is drawn and committed): see render_frame */
	wl_client_flush(wl_resource_get_client(surface->resource));
}

/* How opaque something is at `turn` (0 flat, 1 turned all the way): on the
 * Lumia tiles and pages stay solid while they turn and only go in the last
 * stretch, so the turn is seen, not a fade. */
float turn_alpha(float turn) {
	return turn < 0.7f ? 1.0f : turn >= 1.0f ? 0.0f : (1.0f - turn) / 0.3f;
}

/* How far through its own swing something on Start is when Start as a whole
 * is at start_t: a tile, or a row of the app list. `rows_up` is how many rows
 * of medium tiles its bottom edge is above the bottom of the screen, `left`
 * how far to the left it is (0..1). Things low on the screen and to the right
 * go first; the one that was tapped waits for all the others. Coming back
 * runs the same clock backwards. */
float turn_at(struct zt_server *server, float rows_up, float left, bool small,
		bool last, bool tapped, float jit_start, float jit_speed) {
	rows_up = rows_up < 0 ? 0 : rows_up;
	/* Coming back is each tile's launch played backwards (the owner,
	 * 2026-11-21: the tiles used to come in from the other side, turned the
	 * other way): the same arc, the ease-in out an ease-out in, the last
	 * tenth's fade a fade in; on the launch's own schedule (below), so the
	 * bottom row still comes first. One clock, out_ms long, for both. */
	(void)last;
	(void)jit_start;
	(void)jit_speed;
	if (server->start_back && server->start_t <= 0.0001f) {
		return 0.0f;
	}
	if (server->start_back && server->start_t >= 0.999f) {
		return 1.0f;
	}
	if (server->start_t >= 0.999f) {
		return 1.0f;
	}
	/* Leaving: the same order as coming back (lower rows first, right before
	 * left), each gone in TILE_OUT_LIFE_MS; the tapped one waits for all the
	 * others and goes last. Returns how far gone it is, 0..1. */
	float start = TILE_ROW_MS * rows_up + TILE_LEFT_MS * left;
	if (small) {
		start -= TILE_SMALL_EARLY_MS;
	}
	float life = TILE_OUT_LIFE_MS;
	float others = server->out_ms - TILE_TAPPED_WAIT_MS - TILE_TAPPED_LIFE_MS;
	if (tapped && !server->start_back) {
		/* (coming back it is one of the others: no last slot of its own,
		 * the owner, 2026-11-21) */
		life = TILE_TAPPED_LIFE_MS;
		start = server->out_ms - life;
	} else if (start + life > others) {
		start = others - life;	/* nothing outlasts the tapped one's wait */
	}
	start = start < 0 ? 0 : start;
	if (server->start_back) {
		/* each tile's own motion reversed in time, but set off on the
		 * launch's schedule: the bottom row first, right before left, the
		 * rows above after it (the owner, 2026-11-21: the whole launch
		 * reversed brought the top row first) */
		float back = (1.0f - server->start_t) * server->return_ms;
		float p = (back - start) / life;
		p = p < 0 ? 0 : p > 1 ? 1 : p;
		return 1.0f - p;
	}
	float u = (server->start_t * server->out_ms - start) / life;
	return u < 0 ? 0 : u > 1 ? 1 : u;
}

float turn_pitch(struct zt_server *server) {
	return 2.0f * (float)server->width / (float)(server->units > 0 ? server->units : 6);
}

float tile_turn(struct zt_server *server, int i) {
	struct tile *t = &server->tiles[i];
	float bottom = (float)server->turn_bottom;
	float cx = start_land(server) ?
		/* landscape: where it is across the screen now */
		(float)((t->x + land_start_x(server) - server->scroll + t->w / 2) / (double)view_w(server)) :
		(float)((t->x + t->w / 2) / (double)server->width);
	float left = (0.75f - cx) / 0.5f;
	left = left < 0 ? 0 : left > 1 ? 1 : left;
	return turn_at(server, (bottom - (float)(t->y + t->h)) / turn_pitch(server), left,
		t->size == TILE_SMALL, t->row == 0 && t->col == 0, i == server->tapped,
		t->jit_start, t->jit_speed);
}

/* A number from -1 to 1 that is the same all through one return and another
 * the next time. */
float turn_chance(struct zt_server *server, int i, int which) {
	uint32_t h = server->turn_seed ^ ((uint32_t)i * 2654435761u) ^ ((uint32_t)which * 40503u);
	h ^= h >> 15;
	h *= 2246822519u;
	h ^= h >> 13;
	return (float)(h & 0xffff) / 32767.5f - 1.0f;
}

/* The app list's rows go by the tiles' rule: each as a small tile at the
 * left would. */
float item_turn(struct zt_server *server, int i) {
	struct app_item *it = &server->items[i];
	float bottom = (float)server->list_turn_bottom;
	return turn_at(server, (bottom - (float)(it->y + LIST_ICON)) / turn_pitch(server), 0.5f,
		true, false, i == server->tapped_item, turn_chance(server, i, 0), turn_chance(server, i, 1));
}

/* Where something of Start's is at `turn` of its swing: `m` is left at its
 * middle, turned, ready for its own lean and size. x, y: its top left on the
 * screen; `span`: the width it swings as. Returns how solid it is. */
/* 1 - smoothstep's complement: 0 at 0, 1 at 1, flat at both ends */
float smooth01(float x) {
	x = x < 0 ? 0 : x > 1 ? 1 : x;
	return x * x * (3.0f - 2.0f * x);
}

/* A frame of the letters, over the list: each tile turns about its own middle,
 * with its own start. Time alone moves them, so it asks for its next frame
 * through board_more: damage from inside a frame is lost when the frame ends. */
void board_frame(struct zt_server *server) {
	if (!server->board_state) {
		return;
	}
	if (server->board_clock_waits) {
		server->board_clock_waits = false;
		server->board_start = now_ms();
	}
	double ms = (uint32_t)(now_ms() - server->board_start);
	bool out = server->board_state == 3;
	double last = zb_delay(ZB_CELLS - 1);
	double run = last + (out ? ZB_RB_OUT_MS : ZB_RB_IN_MS);	/* Readerboard's keyframes (zrnboard.h) */
	if (out && ms >= run) {
		server->board_state = 0;
		server->board_more = true;
		return;
	}
	if (server->board_state == 1 && ms >= run) {
		server->board_state = 2;
		server->board_more = true;	/* (one more: at rest) */
	}
	float m[16];
	double scrim = out ? ZB_SCRIM * (1 - ms / run) : ZB_SCRIM * fmin(1, ms / ZB_SCRIM_IN_MS);
	mat_identity(m);
	mat_translate(m, area_x(server), area_y(server));	/* (the apps' area of the view) */
	mat_scale(m, area_w(server), area_h(server));
	/* the scrim is the theme's background: white over the list in light */
	quad(server, GL_TEXTURE_2D, shell_bg_tex(server), m, (float)scrim, false, false, 1.0f, 1.0f);
	struct zt_layer *l = &server->board_layer;
	double side = board_side(server), pitch = side + ZB_GAP;
	for (int i = 0; l->tex && i < ZB_CELLS; i++) {
		double delay = zb_delay(i), own = server->board_state == 2 ? run : ms - delay;
		double from = ZB_RB_IN_DEG, deg;
		if (out) {
			double came = server->board_came_ms - delay;
			if (came <= 0 || own >= ZB_RB_OUT_MS) {
				continue;	/* never came, or gone */
			}
			from = came < ZB_RB_IN_MS ? ZB_RB_IN_DEG * (1 - zb_rb_ease(came / ZB_RB_IN_MS, 1)) : 0;
			deg = from + (ZB_RB_OUT_DEG - from) * zb_rb_ease(own / ZB_RB_OUT_MS, 0);
		} else {
			if (own < 0) {
				continue;	/* its turn has not come */
			}
			deg = from * (1 - zb_rb_ease(own / ZB_RB_IN_MS, 1));
		}
		float x = BOARD_MARGIN + (float)((i % ZB_COLS) * pitch), y = (float)((i / ZB_COLS) * pitch);
		mat_identity(m);
		if (start_land(server)) {
			/* landscape: drawn where board_cell_land says, from the same
			 * place in the texture (x, y) */
			double bx, by, bs;
			board_cell_land(server, i, &bx, &by, &bs);
			mat_translate(m, (float)bx, (float)(by + bs / 2));
			mat_rotate_x(m, (float)-deg);
			mat_translate(m, 0, (float)-bs / 2);
			mat_scale(m, (float)bs, (float)bs);
		} else {
		mat_translate(m, x, (float)(STATUS_H + ZB_TOP + y + side / 2));
		/* as the firmware numbers them; mat_rotate_x has the other sign */
		mat_rotate_x(m, (float)-deg);
		mat_translate(m, 0, (float)-side / 2);
		mat_scale(m, (float)side, (float)side);
		}
		server->uv_off[0] = x * (float)l->pw / (float)l->w / l->tw;
		server->uv_off[1] = y * (float)l->ph / (float)l->h / l->th;
		quad(server, GL_TEXTURE_2D, l->tex, m, 1.0f, true, false,
			(float)(side * l->pw / l->w / l->tw), (float)(side * l->ph / l->h / l->th));
	}
	server->uv_off[0] = server->uv_off[1] = 0;
	if (server->board_state != 2) {
		server->board_more = true;
	}
}

static bool g_logo_in;	/* the boot logo's halves coming in: the old arrival pose */
float turn_place(struct zt_server *server, float m[16], float x, float y, float w,
		float h, float span, float turn, float jit_travel, bool hinge_right) {
	/* Each turns on its own edge, with depth: leaving, it comes a little
	 * toward the viewer turning toward it, and is gone; coming back, it flies
	 * in from the right and from behind the screen, turning flat as it comes. */
	float angle, z, dx = 0, shade = -1.0f;
	if (g_logo_in) {	/* (only the boot logo's halves arrive this way now) */
		/* u is how far through its own time this tile is; everything
		 * below is the Lumia's, solved from the edges of its Office,
		 * HERE Maps and pink tiles frame by frame (their hinge edges
		 * trace the same path to within a few pixels):
		 *  - it turns on the edge nearest the screen's centre line,
		 *    its far side away, from 65 degrees: 38 after 35 ms, 22
		 *    after 70, 8 after 105, flat by the end;
		 *  - that edge starts 0.2 of the eye's distance behind the
		 *    screen and comes forward the same way;
		 *  - and it starts 0.3 of the tile's width left of its
		 *    place, is 0.08 past it to the right after some 60 ms
		 *    (under its neighbour's edge, across the gap), and glides
		 *    back to rest over what remains: no dead stop. */
		/* The constants are a least-squares fit to both edges and both
		 * edge heights of four of the Lumia's tiles over 12 frames
		 * each: 2.9 px rms on tiles 215 px wide (scripts/anim). */
		float u = 1.0f - turn;
		/* Landing: the fit's (1-u)^0.165 and sqrt(1-u) reach zero with an
		 * upright slope, so the last degrees and the last of the slide went
		 * in about one frame, a click, seen on the top left tile that lands
		 * alone. Both now come to rest with no speed left (smoothstep). */
		float land = u <= 0.5f ? 1.0f : 1.0f - smooth01((u - 0.5f) / 0.5f);
		float fade = 1.0f - smooth01(u);
		angle = TILE_IN_DEG * expf(-2.649f * u) * powf(1.0f - (u < 0.5f ? u : 0.5f), 0.165f) * land;
		z = -TILE_IN_DEPTH * server->eye * expf(-1.656f * u) * (1.0f - u) * (1.0f - u);
		dx = span * (-0.476f * expf(-7.157f * u) +
			(1.0f + TILE_JITTER_TRAVEL * jit_travel) * 0.193f * expf(-0.849f * u)) * fade;
		/* a turned tile catches less light, and one that has not
		 * set off yet is not there */
		shade = (0.7f + 0.3f * cosf(angle * (float)M_PI / 180.0f)) *
			(u <= 0 ? 0.0f : u < 0.08f ? u / 0.08f : 1.0f);
	} else {
		/* gathering speed all the way: nothing for a moment, then gone */
		float right = (x + span / 2) / (float)view_w(server);	/* (the view's width) */
		right = right < 0 ? 0 : right > 1 ? 1 : right;
		angle = -TILE_OUT_DEG * turn * turn;
		z = TILE_OUT_DEPTH * server->eye * turn * turn;
		dx = -(TILE_OUT_SWEEP_L + (TILE_OUT_SWEEP_R - TILE_OUT_SWEEP_L) * right) *
			(float)view_w(server) * powf(turn, 2.5f);
		/* Solid all the way round to edge-on, only the last sliver let go:
		 * faded from 0.7 of its swing (at 22 of 45 degrees, hardly moved)
		 * the tiles were seen to vanish in place, not to leave (the
		 * owner, 2026-11-21; Metro: each stays until it is off or edge-on) */
		shade = turn < 0.9f ? 1.0f : turn >= 1.0f ? 0.0f : (1.0f - turn) / 0.1f;
	}
	/* Everything turns round one axis, the view's left edge (x 0), as the
	 * Windows Phone turnstile's page does on its hinge: the same angle
	 * carries a tile on the right along a longer arc than one on the left,
	 * further across and in depth (the owner, 2026-11-21; each used to turn
	 * on its own edge). Each one's own timing is as it was. */
	(void)hinge_right;
	mat_identity(m);
	mat_translate3(m, dx, y + h / 2, z);
	mat_rotate_y(m, angle);
	mat_translate(m, x + w / 2, 0);
	return shade >= 0 ? shade : turn_alpha(turn);
}

/* The logo's times, at the speed the user set, as animate() runs everything else. */
struct boot_logo_times { float in_ms[2], hold_ms, out_ms, stagger, out_start, end; };

static struct boot_logo_times boot_logo_times(struct zt_server *server) {
	float speed = (float)menu_ms(server, 1000) / 1000.0f * (server->slow_motion ? 5.0f : 1.0f);
	struct boot_logo_times t = {
		/* the left half comes in quicker than the right */
		.in_ms = { 280.0f * speed, 460.0f * speed },
		.hold_ms = 450.0f * speed, .out_ms = 85.0f * speed, .stagger = 40.0f * speed,
	};
	t.out_start = t.in_ms[1] + t.hold_ms;
	t.end = t.out_start + t.out_ms + t.stagger;
	return t;
}

/* Before anything is drawn: Start stays swung away (nothing of it shows, not
 * even under the lock screen as it is pulled up) until the logo has played,
 * and is sent in on the frame the logo is done. */
void boot_logo_tick(struct zt_server *server, uint32_t now) {
	if (!server->boot_logo_done && !server->locked && !server->boot_logo_stage) {
		/* unlocked some other way (or no lock screen): no logo, Start comes in */
		server->boot_logo_done = true;
		start_turn(server, false, 0);
	}
	if (!server->boot_logo_done || server->boot_logo_stage) {
		server->start_t = 1.0f;
	}
	if (!server->boot_logo_stage || !server->boot_logo_since) {
		return;
	}
	if ((float)(now - server->boot_logo_since) >= boot_logo_times(server).end) {
		server->boot_logo_stage = 0;
		start_turn(server, false, 0);
		wlr_log(WLR_INFO, "boot logo: complete in %ums; Start tiles in", now - server->boot_logo_since);
	}
}

void boot_logo_draw(struct zt_server *server, uint32_t now) {
	if (!server->boot_logo_stage) return;
	if (!server->boot_logo_since) server->boot_logo_since = now ? now : 1;
	/* The two halves of the logo come in as tiles do, rest together as the
	 * logo, and leave as Start's tiles leave. */
	struct boot_logo_times times = boot_logo_times(server);
	float elapsed = (float)(now - server->boot_logo_since);
	const float *in_ms = times.in_ms;
	float stagger = times.stagger, out_ms = times.out_ms, out_start = times.out_start;
	float m[16]; mat_identity(m); mat_scale(m, server->width, server->height);
	quad(server, GL_TEXTURE_2D, shell_bg_tex(server),
		m, 1.0f, false, false, 1.0f, 1.0f);	/* the logo's backdrop: the theme's background */
	bool entering = elapsed < out_start;
	bool old = server->start_back; server->start_back = entering;
	g_logo_in = entering;
	for (int i = 0; i < 2; i++) {
		float full_w = 73.65f * BOOT_LOGO_SCALE, full_h = 68.49f * BOOT_LOGO_SCALE;
		float x = (float)server->width / 2.0f - full_w / 2.0f + (i ? 23.23f : 0.0f) * BOOT_LOGO_SCALE;
		float y = (float)server->height / 2.0f - full_h / 2.0f + (i ? 0.0f : 10.87f) * BOOT_LOGO_SCALE;
		struct zt_layer *l = &server->boot_logo_tiles[i];
		float w = (float)l->w, h = (float)l->h;
		float turn;
		if (entering) {
			float p = elapsed / in_ms[i];
			p = p < 0 ? 0 : p > 1 ? 1 : p;
			turn = 1.0f - p;
		} else {
			float p = (elapsed - out_start - i * stagger) / out_ms;
			turn = p < 0 ? 0 : p > 1 ? 1 : p;
		}
		float alpha = turn_place(server, m, x, y, w, h, w, turn, 0, false);
		mat_translate(m, -w / 2, -h / 2); mat_scale(m, w, h);
		quad(server, GL_TEXTURE_2D, l->tex, m, alpha, true, false,
			(float)l->pw / l->tw, (float)l->ph / l->th);
	}
	server->start_back = old;
	g_logo_in = false;
}

static int render_retry(void *data) {
	struct zt_server *server = data;
	damage(server);
	return 0;
}

void render_retry_later(struct zt_server *server) {
	static struct wl_event_source *timer;
	if (!timer) timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->wl_display), render_retry, server);
	if (timer) wl_event_source_timer_update(timer, 100);
}

struct plane_find {
	struct wlr_surface *root, *found;
	struct wlr_buffer *buffer;
	int sx, sy;
};

static void plane_find_surface(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct plane_find *f = data;
	struct wlr_dmabuf_attributes attribs;
	/* the client's own buffer: wlroots keeps it as the client buffer's source */
	struct wlr_buffer *buf = surface->current.buffer ? surface->current.buffer :
		surface->buffer ? surface->buffer->source : NULL;
	if (surface != f->root && buf && surface->current.width >= 100 &&
			surface->current.height >= 100 && wlr_buffer_get_dmabuf(buf, &attribs)) {
		f->buffer = buf;
		f->found = surface;
		f->sx = sx;
		f->sy = sy;
	}
}

/* The page goes on a display plane when nothing of the shell's is drawn over
 * it, the app is at rest in front, and every pixel the GPU would draw of it
 * is drawn unchanged (no dimming tint): then a scroll frame is a plane flip,
 * no composition. Superscan's frames on the J5: 3 ms of GPU each, and the
 * shell's whole frame with them, saved. */
bool plane_pick(struct zt_server *server, struct zt_toplevel *app, const struct app_draw *draw,
		bool app_covers, struct wlr_output_layer_state *ls) {
	static const char *last_why;
	const char *why = NULL;
#define PLANE_NO(reason) do { why = reason; goto no; } while (0)
	if (server->plane_off || getenv("ZTMETRO_NO_PLANE")) PLANE_NO("off");
	/* (the plane cannot turn: a turned page is the GPU's) */
	if (server->orient != 0 || !server->frame_ident) PLANE_NO("turned");
	if (!app_covers || !app || !app->mapped) PLANE_NO("no app at rest in front");
	if (server->peek > 0.001f || server->shade_h > 0.5f || server->splash ||
			server->sensorhub_fail_screen || server->osk_slide > 0.003f || server->hyper_t > 0.003f ||
			server->locked || server->lock_y > 1.0f - server->height || server->call_over_lock ||

			server->switch_t > 0.001f || server->keypop) {
		PLANE_NO("something of the shell's over the app");
	}
	for (int i = 0; i < 3; i++) {
		if (fabsf(server->tint[i] - 1.0f) > 0.002f) {
			PLANE_NO("tinted");
		}
	}
	struct plane_find f = { .root = app->xdg_toplevel->base->surface };
	wlr_xdg_surface_for_each_surface(app->xdg_toplevel->base, plane_find_surface, &f);
	if (!f.found) {
		PLANE_NO("no DMA-BUF subsurface");
	}
	if (!server->plane_layer) {
		server->plane_layer = wlr_output_layer_create(server->output->wlr_output);
	}
	double k = draw->fit * draw->scale * server->scale;
	*ls = (struct wlr_output_layer_state){
		.layer = server->plane_layer,
		.buffer = f.buffer,
		.dst_box = {
			.x = (int)lround((draw->x + draw->fit * draw->scale * (draw->ox + f.sx)) * server->scale),
			.y = (int)lround((draw->y + draw->fit * draw->scale * (draw->oy - STATUS_H + f.sy)) * server->scale),
			.width = (int)lround(f.found->current.width * k),
			.height = (int)lround(f.found->current.height * k),
		},
	};
	wlr_surface_get_buffer_source_box(f.found, &ls->src_box);
	server->plane_surface = f.found;
	last_why = NULL;
	return true;
no:
	if (why != last_why) {
		wlr_log(WLR_INFO, "plane: not used: %s", why);
		last_why = why;
	}
	return false;
#undef PLANE_NO
}

/* A mark in the frame trace ("frametrace MS" on the control pipe). */
void ftrace_mark(struct zt_server *server, const char *what, double ms) {
	if (server->ftrace) {
		fprintf(server->ftrace, "mark %u %s %.1f\n", now_ms(), what, ms);
		fflush(server->ftrace);
	}
}

double ftrace_clock(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

/* ---- the turn: from one orientation to another ----------------------------
 *
 * When the orientation to be in changes (rot_target: the sensor or `orient N`,
 * then the policy), the next frame is drawn as before and, before the bars go
 * on, the area between them is copied into rot_tex (ROT_SNAP). After that
 * frame everything is laid out for the new orientation (rot_relayout) and the
 * turn runs (ROT_TURN, rot_t 0..1 by the clock over ROT_MS_90 or ROT_MS_180,
 * eased on ROT_BEZIER_*): the new layout is drawn live through a frame that
 * turns from the old angle to the new, and the old picture over it, turning
 * with it and fading. Both are fitted to one box whose sides go from the old
 * area's to the new one's (iOS's bounds animation). The bars stay where they
 * are, opaque while it turns; their glyphs turn in place by the same angle.
 * Nothing new is allocated per frame and nothing is drawn with cairo while it
 * turns. Covered (the screen off, under the lock, the splash) the change is
 * made at once, as it is for the sensor's `instant`. */

/* The angle of an orientation as mat_rotate_z takes it: 270 is a quarter turn
 * the other way, so that 0 to 270 is a quarter turn and 90 to 270 a half. */
static float rot_ang(int orient) {
	return orient == 270 ? -90.0f : (float)orient;
}

/* how far through the turn it is, eased: 0..1 */
static float rot_e(struct zt_server *server) {
	return cubic_bezier(ROT_BEZIER_X1, ROT_BEZIER_Y1, ROT_BEZIER_X2, ROT_BEZIER_Y2, server->rot_t);
}

/* The angle what is turned is drawn at now, degrees: the bars' glyphs, the
 * view. At rest, the orientation's own. */
float rot_angle(struct zt_server *server) {
	if (server->rot_phase != ROT_TURN && server->rot_phase != ROT_FREEZE) {
		return rot_ang(server->orient);
	}
	float a0 = rot_ang(server->rot_from), a1 = rot_ang(server->orient);
	return a0 + (a1 - a0) * rot_e(server);
}

/* the middle of the area between the bars, on the glass: what turns, turns about it */
static void rot_centre(struct zt_server *server, float *cx, float *cy) {
	*cx = server->width / 2.0f;
	*cy = STATUS_H + (server->height - STATUS_H - NAV_H) / 2.0f;
}

/* the box both pictures are fitted to at e, in their own (turning) frame */
static void rot_box(struct zt_server *server, float e, float *bw, float *bh) {
	*bw = server->rot_w0 + ((float)area_w(server) - server->rot_w0) * e;
	*bh = server->rot_h0 + ((float)area_h(server) - server->rot_h0) * e;
}

/* server->frame at this point of the turn: the new layout's apps' area,
 * fitted to the box, turned to the angle, about the area's middle. At e = 1
 * it is frame_set's. */
static void rot_frame_turn(struct zt_server *server) {
	float e = rot_e(server), bw, bh, cx, cy;
	rot_box(server, e, &bw, &bh);
	rot_centre(server, &cx, &cy);
	float *m = server->frame;
	mat_identity(m);
	mat_translate(m, cx, cy);
	mat_rotate_z(m, rot_angle(server));
	mat_scale(m, bw / (float)area_w(server), bh / (float)area_h(server));
	mat_translate(m, -(area_x(server) + area_w(server) / 2.0f), -(area_y(server) + area_h(server) / 2.0f));
	server->frame_ident = false;
}

/* rot_tex: the area between the bars, in pixels, made once and kept. False
 * (and every turn instant from then on) if it cannot be had. `y0`: its top row. */
static bool rot_tex_ready(struct zt_server *server, struct wlr_output *output, int *y0) {
	int top = (int)floorf(STATUS_H * server->scale);
	int bottom = output->height - (int)floorf(NAV_H * server->scale);
	int w = output->width, h = bottom - top;
	*y0 = top;
	if (server->rot_tex_failed || h <= 0 || w <= 0) {
		return false;
	}
	if (server->rot_tex && server->rot_tw == w && server->rot_th == h) {
		return true;
	}
	if (server->rot_tex) {
		glDeleteTextures(1, &server->rot_tex);	/* (the output changed size) */
		server->rot_tex = 0;
	}
	while (glGetError() != GL_NO_ERROR) {
		/* (what is pending is not this one's to answer for) */
	}
	glGenTextures(1, &server->rot_tex);
	glBindTexture(GL_TEXTURE_2D, server->rot_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	/* RGB: the frame's buffer may have no alpha to copy (as the frost's) */
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);
	GLenum error = glGetError();
	if (error != GL_NO_ERROR) {
		wlr_log(WLR_ERROR, "rotation: no %dx%d texture for the turn (GL 0x%x); turns are instant", w, h, error);
		glDeleteTextures(1, &server->rot_tex);
		server->rot_tex = 0;
		server->rot_tex_failed = true;
		return false;
	}
	server->rot_tw = w;
	server->rot_th = h;
	wlr_log(WLR_INFO, "rotation: a %dx%d texture for the turn", w, h);
	return true;
}

/* What a turn needs, made while idle and never on a turn's way: the
 * landscape photo (image_cover of a picture some 4736 x 1440 pixels, hundreds
 * of ms on the little cores) decoded on a thread of its own and uploaded at
 * the next quiet moment, a few seconds after the boot or a new photo; and
 * rot_tex, allocated then too. A turn before that shows landscape Start
 * without its photo (wall_under leaves it out) until it is there. */
static struct {
	atomic_int state;	/* 0 nothing, 1 decoding, 2 decoded (img) */
	char path[256];
	int pw, ph;
	cairo_surface_t *img;
	int fd;			/* written by the thread when it is done */
} wall_job = { .fd = -1 };

static void *wall_job_run(void *data) {
	wall_job.img = image_cover(wall_job.path, wall_job.pw, wall_job.ph);
	atomic_store(&wall_job.state, 2);
	uint64_t one = 1;
	if (write(wall_job.fd, &one, sizeof(one)) < 0) {
		/* (the main loop finds it on its next look) */
	}
	return NULL;
}

static int rot_prep_done(int fd, uint32_t mask, void *data);
static int rot_prep_later(void *data) {
	rot_prep_done(-1, 0, data);
	return 0;
}

static int rot_prep_done(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	uint64_t n;
	while (fd >= 0 && read(fd, &n, sizeof(n)) > 0) {
	}
	if (atomic_load(&wall_job.state) != 2) {
		return 0;
	}
	if (shell_in_motion(server) || server->rot_phase != ROT_IDLE) {
		/* not while anything moves: its upload (4736 x 1440) was a 30 ms
		 * paint and a 39 ms GPU frame in the middle of an app's launch
		 * (2026-11-21). Looked at again in a moment. */
		static struct wl_event_source *later;
		if (!later) {
			later = wl_event_loop_add_timer(server->loop, rot_prep_later, server);
		}
		if (later) {
			wl_event_source_timer_update(later, 400);
		}
		return 0;
	}
	cairo_surface_t *img = wall_job.img;
	wall_job.img = NULL;
	double w = server->height * WALL_TALL, h = server->width;
	bool current = img && !strcmp(wall_job.path, server->start_wall_path) &&
		wall_job.pw == (int)ceil(w * server->scale) && wall_job.ph == (int)ceil(h * server->scale);
	atomic_store(&wall_job.state, 0);
	if (current && server->wall_land_w <= 0) {
		wall_land_upload(server, img);	/* (frees img) */
		wlr_log(WLR_INFO, "rotation: the landscape photo is ready");
		damage(server);
	} else {
		if (img) {
			cairo_surface_destroy(img);
		}
		if (!current) {
			rot_prep_arm(server, 2000);	/* the photo changed meanwhile: again */
		}
	}
	return 0;
}

static int rot_prep_fired(void *data) {
	struct zt_server *server = data;
	if (!server->output || server->width <= 0) {
		return 0;
	}
	bool busy = !server->screen_on || animating(server, NULL) || server->moving;
	for (int i = 0; i < MAX_TOUCH && !busy; i++) {
		busy = server->touches[i].used;
	}
	if (busy) {
		rot_prep_arm(server, 1000);	/* only at a quiet moment */
		return 0;
	}
	if (!server->rot_tex && !server->rot_tex_failed && gl_begin(server)) {
		int y0;
		rot_tex_ready(server, server->output->wlr_output, &y0);
		gl_end(server);
	}
	if (server->wall_land_w <= 0 && server->start_wall_path[0] && atomic_load(&wall_job.state) == 0) {
		if (wall_job.fd < 0) {
			wall_job.fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
			if (wall_job.fd < 0) {
				return 0;
			}
			server->rot_prep_source = wl_event_loop_add_fd(server->loop, wall_job.fd, WL_EVENT_READABLE,
				rot_prep_done, server);
		}
		snprintf(wall_job.path, sizeof(wall_job.path), "%s", server->start_wall_path);
		double w = server->height * WALL_TALL, h = server->width;
		wall_job.pw = (int)ceil(w * server->scale);
		wall_job.ph = (int)ceil(h * server->scale);
		atomic_store(&wall_job.state, 1);
		pthread_t thread;
		if (pthread_create(&thread, NULL, wall_job_run, NULL) == 0) {
			pthread_detach(thread);
		} else {
			atomic_store(&wall_job.state, 0);
		}
	}
	return 0;
}

void rot_prep_arm(struct zt_server *server, uint32_t ms) {
	if (!server->rot_prep_timer) {
		server->rot_prep_timer = wl_event_loop_add_timer(server->loop, rot_prep_fired, server);
	}
	if (server->rot_prep_timer) {
		wl_event_source_timer_update(server->rot_prep_timer, ms);
	}
}

/* The frame being drawn, between the bars, into rot_tex (ROT_SNAP; the
 * context current, the frame's buffer bound). */
void rot_snapshot(struct zt_server *server, struct wlr_output *output) {
	int y0;
	server->rot_snap_ok = false;
	if (!rot_tex_ready(server, output, &y0)) {
		return;
	}
	while (glGetError() != GL_NO_ERROR) {
	}
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, server->rot_tex);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, y0, server->rot_tw, server->rot_th);
	glBindTexture(GL_TEXTURE_2D, 0);
	GLenum error = glGetError();
	if (error != GL_NO_ERROR) {
		wlr_log(WLR_ERROR, "rotation: the frame cannot be copied (GL 0x%x); turns are instant", error);
		server->rot_tex_failed = true;
		return;
	}
	server->rot_snap_ok = true;
}

/* The old picture over the new layout while it turns: turned from its own
 * angle with everything else, fitted to the same box, fading out. Drawn
 * untinted (it was tinted when it was drawn). */
void rot_snapshot_draw(struct zt_server *server) {
	if ((server->rot_phase != ROT_TURN && server->rot_phase != ROT_FREEZE) || !server->rot_snap_ok ||
			!server->rot_tex) {
		return;
	}
	float e = rot_e(server), bw, bh, cx, cy;
	float alpha = 1.0f - smooth01((e - 0.15f) / 0.6f);
	if (alpha <= 0.003f) {
		return;
	}
	rot_box(server, e, &bw, &bh);
	rot_centre(server, &cx, &cy);
	float m[16];
	mat_identity(m);
	mat_translate(m, cx, cy);
	mat_rotate_z(m, rot_angle(server));
	mat_scale(m, bw / server->rot_w0, bh / server->rot_h0);
	mat_rotate_z(m, -rot_ang(server->rot_from));	/* (the glass into the old view's axes) */
	mat_translate(m, -cx, -cy);
	mat_translate(m, 0, STATUS_H);
	mat_scale(m, server->width, server->height - STATUS_H - NAV_H);
	float tint[3] = { server->tint[0], server->tint[1], server->tint[2] };
	bool frame_on = server->frame_on;
	server->tint[0] = server->tint[1] = server->tint[2] = 1.0f;
	server->frame_on = false;
	quad(server, GL_TEXTURE_2D, server->rot_tex, m, alpha, false, true, 1.0f, 1.0f);
	server->frame_on = frame_on;
	memcpy(server->tint, tint, sizeof(tint));
}

/* Whether what is in front, or about to be, may turn: the app in front (by
 * its window), or the one being launched (by its command); else Start, which
 * may. An app swinging out leaves Start in front. */
static bool rot_front_turns(struct zt_server *server) {
	if (server->shown) {
		return app_turns(server->shown);
	}
	if (server->pending_command[0]) {
		return command_turns(server->pending_command);
	}
	return true;
}

/* Which orientation the screen should be in now: the test override, else the
 * sensor's (only with the master switch on and ROTATION LOCK off), then
 * upright for anything that is only laid out upright. `urgent`: upright
 * because an upright-only app is in front or coming, so it turns at once
 * whatever else is moving. */
static int rot_target_urgent(struct zt_server *server, bool *urgent) {
	int want = 0;
	*urgent = false;
	if (server->orient_forced >= 0) {
		want = server->orient_forced;
	} else if (server->rotation_enabled && !server->rotation_lock && server->orient_sensor >= 0) {
		want = server->orient_sensor;
	}
	if (want != 0 && (server->width <= 0 || !server->screen_on || server->locked ||
			server->lock_y > 1.0f - server->height || server->splash || !server->boot_logo_done ||
			server->boot_logo_stage || server->sensorhub_fail_screen || retro_on(server) ||
			server->call_over_lock || server->switcher || server->switch_t > 0.001f)) {
		want = 0;	/* (the portrait switcher only opens upright) */
	}
	if (!rot_front_turns(server)) {
		*urgent = want != 0 || server->orient != 0;
		want = 0;
	}
	return want;
}

int rot_target(struct zt_server *server) {
	bool urgent;
	return rot_target_urgent(server, &urgent);
}

/* Whether a change has to wait, and why: a finger down, or something moving
 * or open that would be caught half way (it turns once that is over). Each
 * of these ends by itself, and rot_recheck looks again while one holds, so a
 * screen at rest turns at the next frame. NULL: nothing in the way. */
static const char *rot_defer_reason(struct zt_server *server) {
	for (int i = 0; i < MAX_TOUCH; i++) {
		if (server->touches[i].used && server->touches[i].role != ROLE_NONE) {
			return "a finger is down";
		}
	}
	if (server->shade_h > 0.5f || server->shade_open) return "the action centre is open";
	if (server->peek > 0.001f) return "the status bar's second line is down";
	if (animating(server, &server->start_t) || (server->start_t > 0.001f && server->start_t < 0.999f)) {
		return "Start is moving";
	}
	if (server->scroll_v != 0.0f || server->scroll < 0 || server->scroll > scroll_max(server, false)) {
		return "Start is coasting";	/* (a fling, or the spring back from an end) */
	}
	if (server->list_v != 0.0f || server->list_scroll < 0 || server->list_scroll > scroll_max(server, true)) {
		return "the list is coasting";
	}
	for (int i = 0; i < server->n_tiles; i++) {
		if (server->tiles[i].off_x != 0.0f || server->tiles[i].off_y != 0.0f) {
			return "tiles are settling";
		}
	}
	if (server->leaving && animating(server, &server->app_alpha)) return "an app is leaving";
	if (animating(server, &server->app_angle) || animating(server, &server->app_alpha)) return "an app is arriving";
	if (server->lf_on) return "an app is opening";
	if (server->cf_moving || animating(server, &server->cf_x) || animating(server, &server->cf_drop)) {
		return "the cover-flow is moving";
	}
	if (animating(server, &server->split_t)) return "the split is moving";
	if (server->cf_w_moving || animating(server, &server->rail_t)) return "the divider is moving";
	if (server->rail_v != 0.0f) return "the icon rail is coasting";
	if (server->page_moving || animating(server, &server->page)) return "Start and the list are changing places";
	if (server->editing || server->edit_t > 0.001f) return "tiles are being rearranged";
	if (server->menu_open || server->menu_t > 0.01f) return "a row's menu is open";
	if (server->board_state) return "the letters are up";
	if (server->searching) return "the list is being searched";
	if (server->dialog_open || animating(server, &server->dialog_y)) return "a dialog is up";
	if (animating(server, &server->osk_slide)) return "the keyboard is moving";
	if (animating(server, &server->hyper_t)) return "Hyperscan is moving";
	return NULL;
}

/* A turn waiting (rot_defer_reason): looked at again every 100 ms without
 * drawing anything, and a frame asked for the moment nothing is in the way
 * (some of what holds it ends without a frame of its own). Said in the log
 * when it has waited over 200 ms, and again if the reason changes. Off as
 * soon as there is no turn to wait for. */
static uint32_t rot_wait_since;
static const char *rot_wait_said;

static int rot_recheck_fired(void *data);

static void rot_recheck_arm(struct zt_server *server) {
	if (!server->rot_recheck) {
		server->rot_recheck = wl_event_loop_add_timer(server->loop, rot_recheck_fired, server);
	}
	if (server->rot_recheck) {
		wl_event_source_timer_update(server->rot_recheck, 100);
	}
}

/* Whether a turn is waiting on `reason` (logged once it has waited 200 ms) */
static void rot_waiting(struct zt_server *server, int want, const char *reason) {
	uint32_t now = now_ms();
	if (!rot_wait_since) {
		rot_wait_since = now | 1;
		rot_wait_said = NULL;
	}
	if (now - rot_wait_since > 200 && reason != rot_wait_said) {
		wlr_log(WLR_INFO, "rotation: %d -> %d waiting %u ms: %s", server->orient, want,
			now - rot_wait_since, reason);
		rot_wait_said = reason;
	}
	rot_recheck_arm(server);
}

static int rot_recheck_fired(void *data) {
	struct zt_server *server = data;
	if (server->rot_phase != ROT_IDLE || rot_target(server) == server->orient) {
		rot_wait_since = 0;	/* nothing to wait for any more */
		return 0;
	}
	const char *reason = rot_defer_reason(server);
	if (!reason) {
		damage(server);		/* clear: the next frame turns */
		return 0;
	}
	rot_waiting(server, rot_target(server), reason);
	return 0;
}

/* Start, the list, the keyboard and what was drawn at the old width, laid
 * out for `orient` (once, as the turn begins: the cairo of the turn). */
static void rot_relayout(struct zt_server *server) {
	bool was_land = server->rot_from % 180 != 0, land = start_land(server);
	/* Start: where it was scrolled to, as near as a block goes */
	double gutter = round(server->width * 0.02), margin = 2 * gutter;
	int units = server->units > 0 ? server->units : 6;
	double unit = (server->width - 2 * margin - (units - 1) * gutter) / units;
	double block = units * (unit + gutter);	/* a landscape block's rows, upright */
	/* The same tiles in sight after the turn as before: upright, the row
	 * at the top of the screen (the row r stands at the top when the scroll
	 * is r rows) and its block across; across, the block at the left and
	 * its first row at the top. Clamped to the new layout's ends, which
	 * (in landscape) depend on the split: that is settled first. */
	double scroll = server->scroll, from = scroll;
	int at_block = -1;
	if (land && !was_land) {
		int row = (int)floor(fmax(0.0, scroll) / (unit + gutter) + 0.5);
		at_block = row / units;
		scroll = at_block * land_block_w(server);
	} else if (!land && was_land) {
		at_block = (int)floor(fmax(0.0, scroll) / land_block_w(server) + 0.5);
		scroll = at_block * block;
	}
	/* (the landscape photo is made while idle, never here: rot_prep) */
	if (land && !was_land) {
		/* into landscape: the form last chosen, at its own width */
		server->cf_w = cf_form_w(server, server->cf_flow_kept,
			server->cf_flow_kept ? server->cf_w_flow : server->cf_w_rail);
		server->cf_sweep_landing = false;
	}
	if (land) {
		/* the divider within its ends, and cover-flow or rail by its place */
		double hi = cf_w_max(server);
		server->cf_w = (float)(server->cf_w < CF_RAIL_MIN ? CF_RAIL_MIN : server->cf_w > hi ? hi : server->cf_w);
		server->cf_w_moving = false;
		cf_mode_update(server, true);
	}
	cf_rebuild(server, true);	/* the cover-flow and the split, as they are */
	place_tiles(server);
	set_scroll(server, scroll);	/* (and no coasting: scroll_v 0) */
	wlr_log(WLR_INFO, "rotation: Start scrolled %.0f -> %.0f (block %d; the new end %.0f)",
		from, server->scroll, at_block, scroll_max(server, false));
	double list_max = scroll_max(server, true);
	server->list_scroll = server->list_scroll > list_max ? list_max : server->list_scroll < 0 ? 0 : server->list_scroll;
	server->list_v = 0;
	if (land && !was_land) {
		/* into landscape: on the first card, for the sweep after the turn,
		 * and the field to fade in with it (there at once without a turn) */
		anim_stop(server, &server->cf_x);
		server->cf_moving = false;
		server->cf_x = 0.0f;
		anim_stop(server, &server->cf_stage_t);
		server->cf_stage_t = server->rot_phase == ROT_IDLE ? 1.0f : 0.0f;
	}
	if (server->shown) {
		app_configure(server, server->shown);	/* asked for its new size (rot_pending) */
	}
	/* what was baked at the old width */
	osk_layout(server);
	if (server->osk_visible) {
		draw_osk(server);
		osk_lift(server);
	}
	if (server->hyper) {
		draw_hyper(server);
	}
	if (server->dialog_open || server->dialog_y > 1.0f - (float)server->dialog_h) {
		draw_dialog(server);
	}
	if (server->volume_y > 1.0f - (float)banner_h(server)) {
		draw_volume(server);
	}
	if (server->toast_y > 0.02f) {
		draw_toast(server);
	}
	if (server->searching) {
		draw_search(server);
	}
	if (server->menu_open) {
		menu_draw(server);
	}
	if (server->compiling_text.tex && gl_begin(server)) {
		glDeleteTextures(1, &server->compiling_text.tex);	/* made again when it is wanted */
		server->compiling_text.tex = 0;
		server->compiling_text.alloc_tw = server->compiling_text.alloc_th = 0;
		gl_end(server);
	}
	/* (the switcher's titles are made each time it opens; it is upright here) */
	server->notes_dirty = true;	/* the action centre is laid out anew when it is next pulled */
	draw_status(server);	/* and the clock as two lines, for the turned bar */
	server->moving = true;	/* the list's rows near the screen, over the next frames */
}

/* A finger on the app as the screen turns: the app is told to forget it
 * (wl_touch.cancel), and the shell does too. */
static void rot_cancel_touches(struct zt_server *server) {
	bool any = false;
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
		if (p->used && p->role == ROLE_CLIENT) {
			p->role = ROLE_NONE;
			any = true;
		}
	}
	if (any && server->shown && server->shown->mapped) {
		struct wlr_surface *surface = server->shown->xdg_toplevel->base->surface;
		struct wlr_seat_client *client = wlr_seat_client_for_wl_client(server->seat,
			wl_resource_get_client(surface->resource));
		if (client) {
			wlr_seat_touch_notify_cancel(server->seat, client);
		}
	}
}

/* The turn itself, from the frozen picture: ROT_MS_90 or ROT_MS_180, exactly
 * (not stretched by Settings' animation speed as animate() would; only the
 * developer's slow motion still applies). */
static void rot_turn_start(struct zt_server *server) {
	float span = fabsf(rot_ang(server->orient) - rot_ang(server->rot_from));
	uint32_t ms = span > 135.0f ? ROT_MS_180 : ROT_MS_90;
	if (server->rot_timer) {
		wl_event_source_timer_update(server->rot_timer, 0);
	}
	server->rot_wait = NULL;
	server->rot_phase = ROT_TURN;
	server->rot_t = 0.0f;
	animate(server, &server->rot_t, 1.0f, ms, 0, true);
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == &server->rot_t) {
			server->anims[i].duration = ms * (server->slow_motion ? 5 : 1);
			break;
		}
	}
	rot_frame_turn(server);
}

/* ROT_FREEZE over: the app drew at its new size, or did not in time (`late`:
 * it turns anyway, drawn fitted until it does) */
void rot_freeze_end(struct zt_server *server, bool late) {
	if (server->rot_phase != ROT_FREEZE) {
		return;
	}
	if (late && server->rot_wait) {
		wlr_log(WLR_INFO, "rotation: '%s' late: nothing at its new size in %d ms; turning, shown fitted",
			app_name(server->rot_wait), ROT_FREEZE_MS);
	}
	rot_turn_start(server);
	damage(server);
}

static int rot_timer_fired(void *data) {
	rot_freeze_end(data, true);
	return 0;
}

/* Lay out for `to`, and turn to it (`turn`) or be there at once. With an
 * app in front asked for a new size, the old picture is held (ROT_FREEZE)
 * until it has drawn at it, or for ROT_FREEZE_MS. */
void rot_apply(struct zt_server *server, int to, bool turn) {
	rot_cancel_touches(server);
	server->rot_from = server->orient;
	server->rot_w0 = (float)area_w(server);
	server->rot_h0 = (float)area_h(server);
	server->orient = to;
	server->rot_phase = turn ? ROT_FREEZE : ROT_IDLE;
	server->rot_t = 0.0f;
	double relayout0 = ftrace_clock();
	rot_relayout(server);
	ftrace_mark(server, "rot_relayout", ftrace_clock() - relayout0);
	if (turn) {
		struct zt_toplevel *app = server->shown;
		if (app && app->mapped && app->rot_pending) {
			server->rot_wait = app;
			if (!server->rot_timer) {
				server->rot_timer = wl_event_loop_add_timer(server->loop, rot_timer_fired, server);
			}
			if (server->rot_timer) {
				wl_event_source_timer_update(server->rot_timer, ROT_FREEZE_MS);
			}
			rot_frame_turn(server);	/* (at its start: the old picture, as it was) */
			wlr_log(WLR_INFO, "rotation: %d -> %d, waiting for '%s' at its new size",
				server->rot_from, to, app_name(app));
		} else {
			rot_turn_start(server);
			wlr_log(WLR_INFO, "rotation: %d -> %d", server->rot_from, to);
		}
	} else {
		frame_set(server);
		wlr_log(WLR_INFO, "rotation: %d -> %d (at once)", server->rot_from, to);
	}
	damage(server);
}

/* At the start of a frame: the turn moved on (or finished), or a new one is
 * due. Never asks for a frame by itself while nothing changes. */
void rot_step(struct zt_server *server) {
	if (server->rot_phase == ROT_TURN) {
		if (!animating(server, &server->rot_t)) {
			server->rot_phase = ROT_IDLE;
			frame_set(server);	/* exactly the orientation's own */
			if (start_land(server) && anim_target(server, &server->cf_stage_t) < 0.999f) {
				/* the cross-fade over: the cover-flow's field fades in */
				animate(server, &server->cf_stage_t, 1.0f, CF_STAGE_MS, 0, false);
			}
			if (start_land(server) && server->rot_from % 180 == 0 && !server->shown &&
					server->start_t < 0.5f && server->page < 0.5f) {
				/* into landscape, the turn's cross-fade over: the cards run
				 * past (from the first, where rot_relayout put them) */
				cf_sweep(server);
			}
		} else {
			rot_frame_turn(server);
			return;
		}
	}
	if (server->rot_phase == ROT_FREEZE) {
		rot_frame_turn(server);	/* (held at its start) */
		return;
	}
	if (server->rot_phase != ROT_IDLE) {
		return;
	}
	bool urgent;
	int want = rot_target_urgent(server, &urgent);
	if (want == server->orient) {
		server->rot_instant = false;	/* (an `instant` that was not needed is spent) */
		rot_wait_since = 0;
		return;
	}
	const char *reason = urgent ? NULL : rot_defer_reason(server);	/* (an upright-only app turns it at once) */
	if (reason) {
		rot_waiting(server, want, reason);
		return;
	}
	if (rot_wait_since && now_ms() - rot_wait_since > 200) {
		wlr_log(WLR_INFO, "rotation: %d -> %d after waiting %u ms", server->orient, want,
			now_ms() - rot_wait_since);
	}
	rot_wait_since = 0;
	bool covered = !server->screen_on || (server->locked && server->lock_y >= -0.5f) ||
		server->splash || server->sensorhub_fail_screen;
	if (server->rot_instant && !covered) {
		/* The sensor's `instant` (its first decision after it was switched
		 * on or the screen came on) can come long after, the phone picked up
		 * from flat: only taken while nobody can have seen the old
		 * orientation, the screen just on or just unlocked; else it turns. */
		uint32_t now = now_ms();
		bool fresh = (server->screen_on_ms && now - server->screen_on_ms < ROT_INSTANT_MS) ||
			(server->unlock_ms && now - server->unlock_ms < ROT_INSTANT_MS);
		wlr_log(WLR_INFO, "rotation: `instant` %s (screen on %u ms ago, unlocked %u ms ago)",
			fresh ? "taken: no animation" : "not taken: it turns", now - server->screen_on_ms,
			server->unlock_ms ? now - server->unlock_ms : 0);
		server->rot_instant = fresh;
	}
	if (covered || server->rot_instant || server->rot_tex_failed) {
		if (covered && server->rot_instant) {
			wlr_log(WLR_INFO, "rotation: `instant` taken: covered");
		}
		server->rot_instant = false;
		rot_apply(server, want, false);
		return;
	}
	server->rot_next = want;
	/* the clocks held from this frame on (the copy, the new layout, the
	 * turn), not from the turn's own animate() a frame later */
	motion_lease(now_ms() + ROT_MS_180 + 200);
	server->rot_phase = ROT_SNAP;	/* this frame is copied; the turn starts after it */
	server->rot_snap_ok = false;
}

/* The scissor in force, kept to be put back; and a band of view columns
 * (x0..x1 points, the view's whole height) cut out of it. Upright, or turned
 * at rest: the band is an upright rectangle on the glass either way. */

void scissor_save(struct scissor_state *st) {
	st->on = glIsEnabled(GL_SCISSOR_TEST);
	glGetIntegerv(GL_SCISSOR_BOX, st->box);
}

void scissor_restore(const struct scissor_state *st) {
	glScissor(st->box[0], st->box[1], st->box[2], st->box[3]);
	if (st->on) {
		glEnable(GL_SCISSOR_TEST);
	} else {
		glDisable(GL_SCISSOR_TEST);
	}
}

/* A box of the view (points), as an upright rectangle on the glass, cut out
 * of the scissor in `base` if one was in force there. */
static void scissor_view_box(struct zt_server *server, float x0, float x1, float y0, float y1,
		const struct scissor_state *base) {
	struct wlr_output *o = server->output->wlr_output;
	int vw = view_pw(server), vh = view_ph(server);
	int a = (int)floorf(x0 * server->scale), b = (int)ceilf(x1 * server->scale);
	int c = (int)floorf(y0 * server->scale), d = (int)ceilf(y1 * server->scale);
	a = a < 0 ? 0 : a > vw ? vw : a;
	b = b < a ? a : b > vw ? vw : b;
	c = c < 0 ? 0 : c > vh ? vh : c;
	d = d < c ? c : d > vh ? vh : d;
	int r[4];	/* on the glass: x, y (row 0 the top), w, h */
	switch (server->orient) {
	case 90: r[0] = o->width - d; r[1] = a; r[2] = d - c; r[3] = b - a; break;
	case 270: r[0] = c; r[1] = o->height - b; r[2] = d - c; r[3] = b - a; break;
	default: r[0] = a; r[1] = c; r[2] = b - a; r[3] = d - c; break;
	}
	if (base && base->on) {
		int x1b = base->box[0] + base->box[2], y1b = base->box[1] + base->box[3];
		int x1r = r[0] + r[2], y1r = r[1] + r[3];
		r[0] = r[0] > base->box[0] ? r[0] : base->box[0];
		r[1] = r[1] > base->box[1] ? r[1] : base->box[1];
		r[2] = (x1r < x1b ? x1r : x1b) - r[0];
		r[3] = (y1r < y1b ? y1r : y1b) - r[1];
		r[2] = r[2] < 0 ? 0 : r[2];
		r[3] = r[3] < 0 ? 0 : r[3];
	}
	glEnable(GL_SCISSOR_TEST);
	glScissor(r[0], r[1], r[2], r[3]);
}

/* a band of view columns, the view's whole height */
void scissor_view_cols(struct zt_server *server, float x0, float x1, const struct scissor_state *base) {
	scissor_view_box(server, x0, x1, 0.0f, (float)view_h(server), base);
}

/* The action centre turned: a side sheet in the view frame, one portrait
 * screen wide and the view's height, by the status bar. As upright, its
 * contents stay where they are and its bar (shade_vhandle), riding the edge
 * that moves away from the status bar, uncovers them as it is pulled; what
 * is beside it goes dim. */
void shade_sheet_draw(struct zt_server *server, bool shade_folded) {
	view_begin(server);
	float w = (float)server->width, h = (float)view_h(server);
	float x0 = (float)shade_sheet_x0(server), x1 = x0 + w;
	float bar = SHADE_HANDLE, r = fminf(server->shade_h, w + bar);	/* (open: all w, then the bar) */
	float cover = r > bar ? r - bar : 0.0f;
	bool from_left = server->orient != 270;	/* (the status bar on the viewer's left at 90) */
	float c0 = from_left ? x0 : x1 - cover, c1 = from_left ? x0 + cover : x1;
	float h0 = from_left ? x0 + cover : x1 - r;
	float m[16];
	if (!shade_folded) {
		mat_identity(m);
		mat_scale(m, view_w(server), h);
		quad(server, GL_TEXTURE_2D, server->black_tex, m, 0.6f * (r / (w + bar)), false, false, 1.0f, 1.0f);
	}
	if (cover > 0.0f) {
		scissor_view_box(server, c0, c1, 0.0f, h, NULL);
		layer_draw(server, &server->shade_layer, x0, 0, 1.0f);
		if (server->shade_row && server->peek_layer.tex) {
			layer_draw(server, &server->peek_layer, x0, 0, 1.0f);
		}
		double win_top = server->note_top, win_end = server->note_top + server->note_view;
		if (win_end > win_top) {
			scissor_view_box(server, c0, c1, (float)win_top, (float)win_end, NULL);
			for (int k = 0; k < server->n_notes; k++) {
				struct zt_layer *layer = &server->note_layer[k];
				double y = server->note_top + server->note_ty[k] - server->note_scroll;
				if (!layer->tex || y >= win_end || y + server->note_th[k] <= win_top) {
					continue;
				}
				float swx = (server->note_slot[k] == server->note_swipe_idx) ? server->note_swipe_x : 0.0f;
				float swa = swx != 0.0f ? fmaxf(0.15f, 1.0f - fabsf(swx) / (float)(server->width * 0.85)) : 1.0f;
				layer_draw(server, layer, x0 + swx, (float)y, swa);
			}
			scissor_view_box(server, c0, c1, 0.0f, h, NULL);
		}
		for (int i = 0; i < 8; i++) {
			struct zt_layer *layer = &server->shade_tile_layer[i];
			double x, y, tw, th;
			shade_tile_rect(server, i, &x, &y, &tw, &th);
			mat_identity(m);
			mat_translate(m, (float)(x0 + x + tw / 2), (float)(y + th / 2));
			mat_rotate_x(m, -server->shade_tilt_x[i]);
			mat_rotate_y(m, -server->shade_tilt_y[i]);
			mat_scale(m, server->shade_press[i], server->shade_press[i]);
			mat_translate(m, (float)(-tw / 2), (float)(-th / 2));
			mat_scale(m, (float)tw, (float)th);
			quad(server, GL_TEXTURE_2D, layer->tex, m, 1.0f, true, false,
				layer->tw ? (float)layer->pw / layer->tw : 1.0f,
				layer->th ? (float)layer->ph / layer->th : 1.0f);
		}
		glDisable(GL_SCISSOR_TEST);
	}
	if (server->shade_vhandle.tex) {
		scissor_view_box(server, h0, h0 + fminf(r, bar), 0.0f, h, NULL);
		layer_draw(server, &server->shade_vhandle, h0, 0, 1.0f);
		glDisable(GL_SCISSOR_TEST);
	}
	view_end(server);
}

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

/* ---- the launch flip: Windows 8.1's, in landscape ----------------------------
 *
 * In landscape an app opened from a tile on Start, a row of the app list or
 * the cover-flow's middle card opens as on Windows 8.1: what was tapped lifts
 * out and turns over about its vertical axis, LAUNCH_FLIP_DEG (180: its back
 * is the app; 360: round and back to the app), LAUNCH_FLIP_DIR the way (-1:
 * clockwise seen from above, the right edge toward the viewer first), as its
 * box grows to the app's area, over LAUNCH_MS, eased fast to slow. The face
 * past the first edge-on point is the app: its window if it has drawn,
 * otherwise its splash (the tile's colour, its icon large in the middle,
 * Loading... under it if it is slow), held until its first frame and then
 * cross-faded (LAUNCH_XFADE_MS). The rest of Start fades (LAUNCH_FADE) and
 * stands back (LAUNCH_RECEDE) behind it. At the end the app is exactly where
 * it is then drawn whole: nothing jumps. Upright (portrait) the turnstile
 * launch is unchanged; an upright-only app from landscape is not flipped: the
 * screen turns upright and it opens as upright apps do. Going back to Start
 * is the usual return (the app swings out, the tiles turn in). */
#define LAUNCH_MS		380
#define LAUNCH_FLIP_DEG		180.0f
#define LAUNCH_FLIP_DIR		(-1.0f)
#define LAUNCH_XFADE_MS		150
#define LAUNCH_ICON		0.30f	/* the splash's icon, of the box's smaller side */
#define LAUNCH_ICON_PT		96	/* made this big */
#define LAUNCH_BEZIER_X1	0.2f
#define LAUNCH_BEZIER_Y1	0.0f
#define LAUNCH_BEZIER_X2	0.0f
#define LAUNCH_BEZIER_Y2	1.0f
#define LAUNCH_HOLD_MS		1000	/* a window that has not redrawn at its size by then: shown fitted */

/* Whether the app can be shown as itself: drawn, ready, and at the size it
 * was asked for (not still its portrait shape) */
static bool lf_ready(struct zt_server *server, struct zt_toplevel *app) {
	return app && app->mapped && app->commit_ms && !app->awaiting && !app->rot_pending &&
		app->conf_orient == server->orient;
}

/* A part of a window's frame of the box's shape, from its top (centred
 * across if the window is wider): the card's square growing into the box
 * while the window has not redrawn at its new size */
static void lf_window_crop(struct zt_toplevel *t, float bw, float bh, double *x, double *y, double *w, double *h) {
	struct wlr_surface *surface = t->xdg_toplevel->base->surface;
	struct wlr_box *g = &t->xdg_toplevel->base->geometry;
	double gx = g->width > 0 ? g->x : 0, gy = g->height > 0 ? g->y : 0;
	double gw = g->width > 0 ? g->width : surface->current.width;
	double gh = g->height > 0 ? g->height : surface->current.height;
	double aspect = bh > 0 ? bw / bh : 1;
	if (gw / gh > aspect) {
		*w = gh * aspect;
		*h = gh;
		*x = gx + (gw - *w) / 2;
	} else {
		*w = gw;
		*h = gw / aspect;
		*x = gx;
	}
	*y = gy;
}

float lf_e(struct zt_server *server) {
	return cubic_bezier(LAUNCH_BEZIER_X1, LAUNCH_BEZIER_Y1, LAUNCH_BEZIER_X2, LAUNCH_BEZIER_Y2, server->lf_t);
}

/* The app in front takes no arrival of its own: it is the flip's back face,
 * and Start stays where it is (faded by the flip), not turning away. */
void lf_adopt(struct zt_server *server) {
	anim_stop(server, &server->start_t);
	server->start_t = 0.0f;
	if (server->shown) {
		anim_stop(server, &server->app_angle);
		server->app_angle = 0.0f;
		if (!server->shown->awaiting) {
			anim_stop(server, &server->app_alpha);
			server->app_alpha = 1.0f;
		}
	}
}

void lf_begin(struct zt_server *server, int kind, int index, float x, float y, float w, float h,
		uint32_t color, const char *icon, const char *label, struct zt_toplevel *live) {
	server->lf_on = true;
	server->lf_kind = kind;
	server->lf_index = index;
	server->lf_card = kind == LF_CARD || kind == LF_ICON ? live : NULL;
	server->lf_x = x;
	server->lf_y = y;
	server->lf_w = w;
	server->lf_h = h;
	server->lf_color = color;
	bool drawn = lf_ready(server, live);
	server->lf_splash = drawn ? 0.0f : 1.0f;	/* (the stand-in: the window's picture, or the splash) */
	server->lf_hold_ms = 0;
	anim_stop(server, &server->lf_splash);
	if (!drawn && icon) {
		/* the splash's icon, white, made now (not per frame) */
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, LAUNCH_ICON_PT, LAUNCH_ICON_PT, &cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		draw_glyph(server, cr, icon, label ? label : "", LAUNCH_ICON_PT / 2.0, LAUNCH_ICON_PT / 2.0,
			LAUNCH_ICON_PT * 0.8);
		zt_buffer_show(server, &server->lf_icon, buffer, cr, LAUNCH_ICON_PT, LAUNCH_ICON_PT);
	}
	lf_adopt(server);
	server->lf_t = 0.0f;
	anim_stop(server, &server->lf_t);
	animate(server, &server->lf_t, 1.0f, LAUNCH_MS, 0, true);
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == &server->lf_t) {
			server->anims[i].duration = LAUNCH_MS * (server->slow_motion ? 5 : 1);	/* (exactly) */
			break;
		}
	}
	wlr_log(WLR_INFO, "launch flip from %s %d%s", kind == LF_TILE ? "tile" : kind == LF_ITEM ? "row" :
		kind == LF_ICON ? "rail icon" : kind == LF_CARD ? "card" : "the middle",
		index, drawn ? " to its window" : live && live->mapped ? ", its picture until it redraws at its size" :
		", splash until its first frame");
	damage(server);
}

/* Done (the app in front, at rest), or given up (no app came: the launch
 * timed out, or Start was asked for): off, and Start away or back. */
void lf_end(struct zt_server *server) {
	if (!server->lf_on) {
		return;
	}
	server->lf_on = false;
	server->alpha_mul = 1.0f;
	if (server->shown) {
		snap(server, &server->start_t, 1.0f);	/* Start is behind the app now */
	}
	damage(server);
}

static int lf_timer_fired(void *data) {
	damage(data);	/* (lf_step looks at the hold again) */
	return 0;
}

/* At the start of a frame: the flip over, its stand-in (the splash, or the
 * window's picture) cross-faded once the app has drawn at its size, and
 * done. Held meanwhile; a window (not a cold start) that has not redrawn
 * LAUNCH_HOLD_MS after the flip is shown as it is, and said to be late. */
void lf_step(struct zt_server *server) {
	if (!server->lf_on || animating(server, &server->lf_t)) {
		return;
	}
	struct zt_toplevel *app = server->shown;
	if (!lf_ready(server, app)) {
		uint32_t now = now_ms();
		if (!server->lf_hold_ms) {
			server->lf_hold_ms = now | 1;
			if (!server->lf_timer) {
				server->lf_timer = wl_event_loop_add_timer(server->loop, lf_timer_fired, server);
			}
			if (server->lf_timer) {
				wl_event_source_timer_update(server->lf_timer, LAUNCH_HOLD_MS + 20);
			}
		}
		bool window = app && app->mapped && app->commit_ms && !app->awaiting;
		if (!window || now - server->lf_hold_ms < LAUNCH_HOLD_MS) {
			return;	/* held: the splash or the picture stays */
		}
		if (server->lf_splash > 0.003f && !animating(server, &server->lf_splash)) {
			wlr_log(WLR_INFO, "launch: '%s' late: not redrawn at its size %u ms after the flip; shown as it is",
				app_name(app), now - server->lf_hold_ms);
		}
	}
	if (server->lf_splash > 0.003f) {
		if (!animating(server, &server->lf_splash)) {
			animate(server, &server->lf_splash, 0.0f, LAUNCH_XFADE_MS, 0, false);
		}
		return;
	}
	if (server->lf_timer) {
		wl_event_source_timer_update(server->lf_timer, 0);
	}
	lf_end(server);
}

/* The flip, drawn in the view frame where the app is: `draw` carries where
 * the app is drawn whole (its fit and place). */
void lf_draw(struct zt_server *server, struct zt_toplevel *app, struct app_draw *draw) {
	float e = lf_e(server);
	bool ready = lf_ready(server, app);
	bool window = app && app->mapped && app->commit_ms && !app->awaiting;
	/* where it ends: the window's place once it is drawn at its size, else
	 * the apps' area (never a mis-sized window's shape) */
	float x1 = (float)area_x(server), y1 = (float)area_y(server) - server->app_lift;
	float w1 = (float)area_w(server), h1 = (float)area_h(server);
	struct wlr_box *g = app && app->mapped ? &app->xdg_toplevel->base->geometry : NULL;
	bool given_up = !ready && window && server->lf_splash < 0.999f;	/* (late: shown as it is) */
	if ((ready || given_up) && g && g->width > 0 && g->height > 0) {
		double dx, fit = app_draw_fit(server, app, &dx);
		x1 = (float)(area_x(server) + dx);
		w1 = (float)(g->width * fit);
		h1 = (float)(g->height * fit);
		draw->fit = fit;
		draw->x = x1;
	}
	float bx = server->lf_x + (x1 - server->lf_x) * e, by = server->lf_y + (y1 - server->lf_y) * e;
	float bw = server->lf_w + (w1 - server->lf_w) * e, bh = server->lf_h + (h1 - server->lf_h) * e;
	float cx = bx + bw / 2, cy = by + bh / 2;
	float theta = LAUNCH_FLIP_DIR * LAUNCH_FLIP_DEG * e;
	bool back = fabsf(theta) >= 90.0f;	/* past the first edge-on point: the app's face */
	float turn = theta - 180.0f * roundf(theta / 180.0f);	/* (that face, unmirrored) */
	/* seen from in front of its own middle */
	float px = cx, py = cy;
	if (server->frame_on && !server->frame_ident) {
		const float *f = server->frame;
		px = f[0] * cx + f[4] * cy + f[12];
		py = f[1] * cx + f[5] * cy + f[13];
	}
	server->vp_on = true;
	server->vp_x = px;
	server->vp_y = py;
	server->quad_aa = true;	/* (its turning box's edges smoothed) */
	float pre[16], m[16];
	mat_identity(pre);
	mat_translate(pre, cx, cy);
	mat_rotate_y(pre, turn);
	mat_translate(pre, -bw / 2, -bh / 2);
	if (!back) {
		/* what was tapped: the tile, the row's square, the card's square */
		memcpy(m, pre, sizeof(m));
		mat_scale(m, bw, bh);
		if (server->lf_kind == LF_TILE && server->lf_index >= 0 && server->lf_index < server->n_tiles) {
			struct zt_layer *l = &server->tiles[server->lf_index].layer;
			if (l->tex && l->tw && l->th) {
				quad(server, GL_TEXTURE_2D, l->tex, m, 1.0f, true, false, (float)l->pw / l->tw, (float)l->ph / l->th);
			}
		} else if (server->lf_kind == LF_ITEM && server->lf_index >= 0 && server->lf_index < server->n_items) {
			struct zt_layer *l = &server->items[server->lf_index].layer;
			if (l->tex && l->tw && l->th && l->w > 0) {
				quad(server, GL_TEXTURE_2D, l->tex, m, 1.0f, true, false,
					(float)(LIST_ICON * l->pw / l->w / l->tw), (float)l->ph / l->th);
			}
		} else if (server->lf_kind == LF_ICON && server->lf_card) {
			/* (its icon wherever it is now: opening it moved it to the top) */
			for (int i = 0; i < server->cf_n; i++) {
				struct zt_layer *l = &server->cf_icon[i];
				if (server->cf_cards[i] == server->lf_card && server->cf_icon_of[i] == server->lf_card &&
						l->tex && l->tw && l->th) {
					server->quad_mip = server->cf_icon_mip[i];
					quad(server, GL_TEXTURE_2D, l->tex, m, 1.0f, true, false, (float)l->pw / l->tw,
						(float)l->ph / l->th);
					server->quad_mip = false;
					break;
				}
			}
		} else if (server->lf_kind == LF_CARD && server->lf_card && server->lf_card->mapped) {
			double qx, qy, qw, qh;
			cf_card_crop(server->lf_card, &qx, &qy, &qw, &qh);
			surface_crop_quad(server, server->lf_card->xdg_toplevel->base->surface, qx, qy, qw, qh, m, 1.0f);
		} else if (server->lf_kind == LF_NONE) {
			/* nothing was tapped: the splash's own square turning */
			float tint[3] = { server->tint[0], server->tint[1], server->tint[2] };
			uint32_t c = server->lf_color;
			server->tint[0] = tint[0] * ((c >> 16) & 0xff) / 255.0f;
			server->tint[1] = tint[1] * ((c >> 8) & 0xff) / 255.0f;
			server->tint[2] = tint[2] * (c & 0xff) / 255.0f;
			quad(server, GL_TEXTURE_2D, server->white_tex, m, 1.0f, false, false, 1.0f, 1.0f);
			memcpy(server->tint, tint, sizeof(tint));
			struct zt_layer *l = &server->lf_icon;
			if (l->tex && l->tw && l->th) {
				float is = fminf(bw, bh) * 0.6f;
				memcpy(m, pre, sizeof(m));
				mat_translate(m, bw / 2 - is / 2, bh / 2 - is / 2);
				mat_scale(m, is, is);
				quad(server, GL_TEXTURE_2D, l->tex, m, 1.0f, true, false, (float)l->pw / l->tw, (float)l->ph / l->th);
			}
		}
	} else {
		bool live = (ready || server->lf_splash < 0.999f) && window;	/* (late: as it is, once given up on) */
		if (live && g && g->width > 0 && g->height > 0) {
			/* the window itself, all of it, filling the box */
			struct app_draw d = { .server = server, .pre_on = true, .scale = 1.0f, .fit = 1.0, .alpha = 1.0f };
			memcpy(d.pre, pre, sizeof(d.pre));
			mat_scale(d.pre, bw / (float)g->width, bh / (float)g->height);
			app_origin(app, &d.ox, &d.oy);
			wlr_xdg_surface_for_each_surface(app->xdg_toplevel->base, draw_app_surface, &d);
		}
		float splash = live ? server->lf_splash : 1.0f;
		struct zt_toplevel *pic = window ? app : server->lf_card && server->lf_card->mapped &&
			server->lf_card->commit_ms ? server->lf_card : NULL;
		if (splash > 0.003f && pic) {
			/* the stand-in: the window's own picture, of the box's shape
			 * (the card's square grown), until it has redrawn at its size */
			double qx, qy, qw, qh;
			lf_window_crop(pic, bw, bh, &qx, &qy, &qw, &qh);
			memcpy(m, pre, sizeof(m));
			mat_scale(m, bw, bh);
			surface_crop_quad(server, pic->xdg_toplevel->base->surface, qx, qy, qw, qh, m, splash);
		} else if (splash > 0.003f) {
			/* the splash: the tile's colour, its icon in the middle */
			memcpy(m, pre, sizeof(m));
			mat_scale(m, bw, bh);
			float tint[3] = { server->tint[0], server->tint[1], server->tint[2] };
			uint32_t c = server->lf_color;
			server->tint[0] = tint[0] * ((c >> 16) & 0xff) / 255.0f;
			server->tint[1] = tint[1] * ((c >> 8) & 0xff) / 255.0f;
			server->tint[2] = tint[2] * (c & 0xff) / 255.0f;
			quad(server, GL_TEXTURE_2D, server->white_tex, m, splash, false, false, 1.0f, 1.0f);
			memcpy(server->tint, tint, sizeof(tint));
			struct zt_layer *l = &server->lf_icon;
			if (l->tex && l->tw && l->th) {
				float is = fminf(bw, bh) * LAUNCH_ICON;
				memcpy(m, pre, sizeof(m));
				mat_translate(m, bw / 2 - is / 2, bh / 2 - is / 2);
				mat_scale(m, is, is);
				quad(server, GL_TEXTURE_2D, l->tex, m, splash, true, false, (float)l->pw / l->tw, (float)l->ph / l->th);
			}
		}
	}
	server->quad_aa = false;
	server->vp_on = false;
}

/* The status bar, drawn on the glass: as one picture upright, else each
 * glyph group turned about its own middle by `angle` (the clock as two lines
 * past 45 degrees, the two cross-fading). */
