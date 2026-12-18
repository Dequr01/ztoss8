#include "ztmetro_internal.h"

// moved to zt_renderer.h

// moved to zt_renderer.h

// moved to zt_frost.h

// moved to zt_status.h
// moved to zt_switcher.h
// moved to zt_rearrange.h

// moved to zt_notifications.h
// moved to zt_status.h
// moved to zt_status.h
// moved to zt_applist.h

// moved to zt_notifications.h

// moved to zt_retrofit.h

// moved to zt_input.h

// moved to zt_applist.h

/* ztRetrofit (see "ztRetrofit: the shell's styles") */
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h
// moved to zt_retrofit.h

void auth_input(struct zt_server *, uint32_t, const char *);
void auth_submit(struct zt_server *);
void auth_finish(struct zt_server *);
// moved to zt_notifications.h
// moved to zt_turn.h
// moved to zt_turn.h
// moved to zt_switcher.h
// moved to zt_passcode.h
// moved to zt_passcode.h
// moved to zt_passcode.h
// moved to zt_frost.h
// moved to zt_frost.h
// moved to zt_input.h


/* ---- the view frame: which way is up for the viewer -----------------------
 *
 * The output is never transformed. The status bar and the nav bar stay on the
 * glass's short edges in every orientation, drawn in output points; what lies
 * between them (Start, the apps, the keyboard, the banners) is laid out in the
 * VIEW frame, the glass as the viewer holds it, and drawn through
 * server->frame (view points to output points) while server->frame_on is set.
 *
 * `orient` is the angle the content is turned by for the viewer:
 *   0    upright (portrait): the view is the output, 360 x 740 points;
 *   90   the phone turned counter-clockwise: the glass's physical top edge is
 *        on the viewer's LEFT; the view is 740 x 360;
 *   270  turned clockwise: the physical top edge is on the viewer's RIGHT.
 * Upside down (180) is not supported.
 *
 * ztoscsf-sensord says `orientation N` with N the edge pointing UP: 0 the top
 * edge, 90 the right edge, 270 the left edge, 180 the bottom edge. The right
 * edge up means turned counter-clockwise, top on the left: our 90; the left
 * edge up is our 270; 0 is 0; 180 keeps whatever is in place
 * (orient_from_daemon).
 *
 * Where the bars land in the view, as insets (points):
 *   orient 0:   status bar at the top,   nav bar at the bottom;
 *   orient 90:  status bar on the left,  nav bar on the right;
 *   orient 270: nav bar on the left,     status bar on the right.
 *
 * View to output (points; W, H the output's width and height):
 *   90:  px = W - vy, py = vx        270:  px = vy, py = H - vx
 *
 * Upright (orient 0) every helper below returns exactly what the portrait
 * code used before (STATUS_H, NAV_H, server->width, ...), in the same types,
 * so that nothing drawn or touched moves by a pixel. */

/* the turn between two orientations (see "the turn", before render_frame) */
// moved to zt_turn.h
// moved to zt_switcher.h
// moved to zt_switcher.h
// moved to zt_switcher.h
// moved to zt_turn.h
// moved to zt_turn.h
// moved to zt_turn.h
// moved to zt_switcher.h
// moved to zt_switcher.h
// moved to zt_switcher.h
// moved to zt_turn.h
/* ROT_FREEZE: the app in front has been asked for its new size, and the old
 * picture stays until it has drawn at it, or for this long at most */
/* the sensor's `instant` is taken only this soon after the screen came on
 * or was unlocked (or while it is covered): else the change turns */
// moved to zt_turn.h

static void bar_cell_quad(struct zt_server *server, struct zt_layer *layer, float x0, float y0,
		float x1, float y1, float cx, float cy, float angle, float alpha) {
	x0 = fmaxf(x0, 0.0f);
	y0 = fmaxf(y0, 0.0f);
	x1 = fminf(x1, (float)layer->w);
	y1 = fminf(y1, (float)layer->h);
	float w = x1 - x0, h = y1 - y0, m[16];
	if (w <= 0 || h <= 0 || !layer->tex || !layer->tw || !layer->th) {
		return;
	}
	mat_identity(m);
	mat_translate(m, cx, cy);
	mat_rotate_z(m, angle);
	mat_translate(m, -w / 2, -h / 2);
	mat_scale(m, w, h);
	server->uv_off[0] = x0 * (float)layer->pw / (float)layer->w / (float)layer->tw;
	server->uv_off[1] = y0 * (float)layer->ph / (float)layer->h / (float)layer->th;
	quad(server, GL_TEXTURE_2D, layer->tex, m, alpha, true, false,
		w * (float)layer->pw / (float)layer->w / (float)layer->tw,
		h * (float)layer->ph / (float)layer->h / (float)layer->th);
	server->uv_off[0] = server->uv_off[1] = 0;
}

static void status_bar_draw(struct zt_server *server, float angle) {
	if (fabsf(angle) < 0.01f || retro_on(server)) {
		layer_draw(server, &server->status_layer, 0, 0, 1.0f);
		return;
	}
	struct zt_layer *l = &server->status_layer;
	float lean = fminf(fabsf(angle), 180.0f - fabsf(angle));	/* from upright, either way */
	float two = smooth01((lean - 30.0f) / 30.0f);	/* the two-line clock's share */
	for (int k = 0; k < ST_CELLS; k++) {
		if (!server->st_cell[k].on) {
			continue;
		}
		float x0 = server->st_cell[k].x0, y0 = server->st_cell[k].y0;
		float x1 = server->st_cell[k].x1, y1 = server->st_cell[k].y1;
		float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
		if (k == ST_CLOCK) {
			bar_cell_quad(server, l, x0, y0, x1, y1, cx, cy, angle, 1.0f - two);
			struct zt_layer *c2 = &server->status_clock2;
			if (two > 0.003f && c2->tex) {
				bar_cell_quad(server, c2, 0, 0, (float)c2->w, (float)c2->h, cx, cy, angle, two);
			}
			continue;
		}
		bar_cell_quad(server, l, x0, y0, x1, y1, cx, cy, angle, 1.0f);
	}
}

/* The charging plug over the battery: turned with the battery's cell. */
static void plug_draw(struct zt_server *server, float angle) {
	struct zt_layer *pl = &server->plug_layer;
	if (fabsf(angle) < 0.01f || !server->st_cell[ST_BATTERY].on) {
		layer_draw(server, pl, server->plug_x, server->plug_y, 1.0f);
		return;
	}
	float bx = (server->st_cell[ST_BATTERY].x0 + server->st_cell[ST_BATTERY].x1) / 2;
	float by = (server->st_cell[ST_BATTERY].y0 + server->st_cell[ST_BATTERY].y1) / 2;
	float m[16];
	mat_identity(m);
	mat_translate(m, bx, by);
	mat_rotate_z(m, angle);
	mat_translate(m, server->plug_x - bx, server->plug_y - by);
	mat_scale(m, (float)pl->w, (float)pl->h);
	quad(server, GL_TEXTURE_2D, pl->tex, m, 1.0f, true, false,
		(float)pl->pw / pl->tw, (float)pl->ph / pl->th);
}

/* The nav bar: its three buttons each turned about its own middle, a square
 * as tall as the bar round each (a wider glyph is cut: the "ZRN" word). */
static void nav_bar_draw(struct zt_server *server, float angle) {
	float top = (float)(server->height - NAV_H);
	bool rising = !retro_on(server) && NAV_H > 0 &&
		(server->nav_icon_y[0] > 0.01f || server->nav_icon_y[1] > 0.01f || server->nav_icon_y[2] > 0.01f);
	if (rising && fabsf(angle) < 0.01f) {
		/* the boot's buttons rising one by one: the bar's three cells of
		 * the one texture, each lower by its nav_icon_y and cut at the
		 * bar, so nothing is drawn with cairo while they move */
		GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
		GLint box[4];
		glGetIntegerv(GL_SCISSOR_BOX, box);
		glEnable(GL_SCISSOR_TEST);
		/* (the frame's buffer has the screen's top at row 0, as
		 * frost_prepare reads the status strip there) */
		int bar_px = (int)ceilf(NAV_H * server->scale);
		glScissor(0, (int)lroundf(server->height * server->scale) - bar_px,
			(int)ceilf(server->width * server->scale), bar_px);
		float third = server->width / 3.0f;
		for (int i = 0; i < 3; i++) {
			if (server->nav_icon_y[i] < (float)NAV_H) {
				bar_cell_quad(server, &server->nav_layer, third * i, 0, third * (i + 1), (float)NAV_H,
					third * i + third / 2, top + NAV_H / 2.0f + server->nav_icon_y[i], 0.0f, 1.0f);
			}
		}
		glScissor(box[0], box[1], box[2], box[3]);
		if (!scissor) {
			glDisable(GL_SCISSOR_TEST);
		}
		return;
	}
	if (fabsf(angle) < 0.01f || retro_on(server) || NAV_H <= 0) {
		layer_draw(server, &server->nav_layer, 0, top, 1.0f);
		return;
	}
	float third = server->width / 3.0f, half = NAV_H / 2.0f;
	for (int i = 0; i < 3; i++) {
		float cx = third * i + third / 2;
		bar_cell_quad(server, &server->nav_layer, cx - half, 0, cx + half, (float)NAV_H,
			cx, top + half, angle, 1.0f);
	}
}

static void render_frame(struct zt_server *server) {
	struct wlr_output *output = server->output->wlr_output;
	uint32_t now = now_ms();
	bool running = anims_step(server, now);
	boot_logo_tick(server, now);
	running = running || server->boot_logo_stage != 0;
	rot_step(server);	/* the turn: on its way, finished, or due (see "the turn") */
	lf_step(server);	/* a landscape launch flip: over, cross-faded, done */
	if (start_land(server) && !server->shown && server->start_t < 0.001f && !server->cf_rail &&
			server->cf_n > 0 && server->split_t > 0.999f && !server->cf_moving &&
			!animating(server, &server->cf_x) && server->rot_phase == ROT_IDLE) {
		/* the cover-flow at rest: its middle window readied for a tap */
		int c = (int)lroundf(server->cf_x);
		if (c >= 0 && c < server->cf_n) {
			cf_prepare(server, server->cf_cards[c]);
		}
	}
	server->alpha_mul = 1.0f;
	float bar_angle = rot_angle(server);	/* what the bars' glyphs are turned by */
	touch_resample(server);
	server->moving = physics_step(server, now);
	/* (before the frame's own drawing: it makes textures of its own) */
	bool preparing = !server->splash && !server->loading_since && list_prepare(server);
	/* Start or the list under a finger, gliding, or the two changing places:
	 * the row's fades wait. Each step redraws the whole row (and, charging,
	 * both plugs): 5-13 ms on the little cores, which with the scroll's own
	 * frame missed every other vblank whenever the data arrow came and went
	 * (as it does all through a chat's traffic). Drawn as it ends up once
	 * things are still. */
	if (server->shade_layer.tex && !server->shade_open && server->shade_h <= 0.1f && !server->shade_row_only &&
			!retro_on(server) && server->shade_sig_rest != shade_panel_sig_gen(server, 0)) {
		/* the action centre's panel out of date in more than its row (a
		 * notification come or gone, a turn, the accent): drawn again out
		 * of sight once things are still, not in the next pull's first
		 * frame (23-44 ms, 2026-11-22) */
		server->shade_row_only = true;
		if (!server->shade_later) {
			server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
		}
		if (server->shade_later) wl_event_source_timer_update(server->shade_later, 600);
	}
	bool st_defer = shell_in_motion(server) || shade_pulling(server);
	if (!st_defer && server->st_pending && server->rot_phase != ROT_TURN && !server->st_idle) {
		/* what was held while things moved: painted once this frame is
		 * out (the loop's next idle), not before it is drawn, where its
		 * 3-12 ms made the swipe's last frame miss its vblank */
		/* (a moment after, not at the loop's next idle: that came between
		 * the last moving frame and the settle's frame after it, and its
		 * 3-5 ms made that one miss its vblank, 2026-11-22) */
		server->st_idle = wl_event_loop_add_timer(server->loop, status_idle, server);
		if (server->st_idle) wl_event_source_timer_update(server->st_idle, 250);
	}
	if (status_moving(server) && st_defer) {
		server->st_was_moving = true;
		running = true;	/* (and comes back to it when they stop) */
	} else if (status_moving(server)) {
		/* an icon in the status row on its way in or out: the whole row is
		 * painted again for it (3-13 ms on the little cores), so at most
		 * every STATUS_STEP_MS, not every frame: a missed vblank on each
		 * step of the network arrow's fade after a swipe (2026-11-21) */
		static uint32_t st_step_ms;
		uint32_t st_t = now_ms();
		if (st_t - st_step_ms >= STATUS_STEP_MS) {
			st_step_ms = st_t;
			draw_status(server);
		}
		server->st_was_moving = true;
		running = running || status_moving(server);
	} else if (server->st_was_moving) {
		/* and at rest again: the other places the row is drawn */
		server->st_was_moving = false;
		if (server->locked) {
			lock_status_redraw(server);
		}
		if (server->shade_open || server->shade_h > 0.1f) {
			shade_refresh(server);	/* (a pull's frame: 23-44 ms whole, 2026-11-22) */
		}
	}
	running = running || server->moving;
	if (!retro_on(server)) {
		veil_bake(server);	/* (only when the theme has changed: it makes a texture) */
	}
	if (server->leaving && !animating(server, &server->app_alpha)) {
		server->leaving = NULL;	/* it has swung out of sight */
	}

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	if (!wlr_output_configure_primary_swapchain(output, &state, &output->swapchain)) {
		wlr_output_state_finish(&state);
		render_retry_later(server);
		return;
	}
	struct wlr_buffer *buffer = wlr_swapchain_acquire(output->swapchain);
	if (!buffer) {
		wlr_output_state_finish(&state);
		render_retry_later(server);
		return;
	}
	if (buffer == server->output->last_submitted) {
		/* The buffer the panel is showing: cleared to black and drawn
		 * again while it is scanned out, the screen went black but for
		 * the first tiles drawn (seen as a live tile turned). Hold it so
		 * the swapchain gives another, and draw into that one. */
		struct wlr_buffer *other = wlr_swapchain_acquire(output->swapchain);
		wlr_buffer_unlock(buffer);
		if (!other || other == server->output->last_submitted) {
			wlr_log(WLR_ERROR, "output: only the scanout buffer is free; the frame waits");
			if (other) wlr_buffer_unlock(other);
			wlr_output_state_finish(&state);
			render_retry_later(server);
			return;
		}
		wlr_log(WLR_INFO, "output: the scanout buffer came back; drawing into another");
		buffer = other;
	}
	GLuint fbo = wlr_gles2_renderer_get_buffer_fbo(server->renderer, buffer);
	if (!fbo || !gl_begin(server)) {
		wlr_log(WLR_ERROR, "render: no framebuffer for the output buffer (fbo %u)", fbo);
		wlr_buffer_unlock(buffer);
		wlr_output_state_finish(&state);
		render_retry_later(server);
		return;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	server->rot_snap_early = false;
	if (server->rot_phase == ROT_SNAP && server->output->last_submitted) {
		/* The turn's picture from the frame on the glass (the swapchain
		 * holds it while it is shown), before this frame is begun: copied
		 * out of this frame half-way, the tiler wrote the frame out and read
		 * it back in for the rest, and that frame took 12-14 ms of the GPU
		 * and missed its vblank (2026-11-21) */
		GLuint prev = wlr_gles2_renderer_get_buffer_fbo(server->renderer, server->output->last_submitted);
		if (prev) {
			glBindFramebuffer(GL_FRAMEBUFFER, prev);
			rot_snapshot(server, output);
			server->rot_snap_early = server->rot_snap_ok;
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		}
	}
	glViewport(0, 0, output->width, output->height);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	/* the base behind everything: the Start screen's tile gaps show it, so it
	 * is the shell background (white in light). Lock, apps, the call and the
	 * splash all draw opaque over it, so only Start and the app list see it. */
	frame_tint(server);	/* compute the tone/brightness tint first, so the base gets it too */
	server->frame_on = false;	/* (on the glass until a part of the view says otherwise) */
	uint32_t clear = shell_bg_color(server);
	/* the action centre: what is behind it goes back and dims with the pull
	 * (the margin it leaves round Start is the background, dimmed as well) */
	float shade_p = server->shade_layer.tex && server->orient == 0 && server->shade_h > 0.5f ?
		fminf(1.0f, server->shade_h / (float)SHADE_MAX_H) : 0.0f;
	server->recede = 1.0f - (1.0f - server->shade_scale) * shade_p;
	server->recede_on = shade_p > 0.0f;
	float clear_k = 1.0f - server->shade_dim * shade_p;
	glClearColor(((clear >> 16) & 0xff) / 255.0f * server->tint[0] * clear_k,
		((clear >> 8) & 0xff) / 255.0f * server->tint[1] * clear_k, (clear & 0xff) / 255.0f * server->tint[2] * clear_k, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	/* what is drawn from here, kept where it lies under the bars, for their
	 * blur (frost_prepare) */
	n_frost_recs = 0;
	frost_rec_full = false;
	frost_recording = !server->frost_failed && !server->frost_off;
	frost_rec_height = output->height;
	glGetFloatv(GL_COLOR_CLEAR_VALUE, frost_rec_clear);
	for (int k = 0; k < 2; k++) {
		int h = (int)ceilf(((k == 0 ? STATUS_H : NAV_H) + FROST_MARGIN) * server->scale);
		frost_rec_reach[k] = (float)((h + 3) / 4 * 4);
	}

	struct zt_toplevel *app = server->shown ? server->shown : server->leaving;
	/* (the app's area in the view: drawn with view_begin) */
	struct app_draw draw = { .server = server, .x = area_x(server), .y = area_y(server) - server->app_lift, .scale = 1.0f,
		.angle = server->app_angle,
		.alpha = fminf(1.0f, server->app_alpha * 4.0f) * turn_alpha(fabsf(server->app_angle) / TURN_OUT_DEG) };
	/* The app's frame callback goes out as this frame starts, not after it is drawn and committed: the app paints its
	 * next frame while the shell composes this one, and has the whole vblank for it. Sent at the end, the shell's own
	 * drawing (several ms on the efficiency cores) came off the app's time, its commit often missed the next vblank,
	 * and a moving app got a frame every ~19 ms instead of every 16.7 (QA 2026-11-20). */
	if (app && app->mapped) {
		clock_gettime(CLOCK_MONOTONIC, &draw.when);
		if (server->ftrace) fprintf(server->ftrace, "fdone %.2f\n", ftrace_clock());	/* TRACE-ZWA */
		wlr_xdg_surface_for_each_surface(app->xdg_toplevel->base, frame_done_surface, &draw);
	}
	struct wlr_output_layer_state plane_state = {0};
	bool plane = false;	/* the page on a display plane this frame (plane_pick) */
	/* The lock screen is opaque too: what it covers is not drawn, and while it
	 * slides up only the strip below it is. Each screen of pixels costs the
	 * J5's Adreno 306 about 3 ms, and Start, an app and the panel under a
	 * resting lock screen were 4.5 screens a frame. */
	/* (the DotMatrix style's lock is a screen of its home, not this picture) */
	bool lock_shown = server->lock_layer.tex && (server->locked || server->lock_y > 1.0f - server->height) &&
		!retro_on(server);
	float under = lock_shown ? server->lock_y + server->height : 0.0f;	/* the first row it leaves */
	bool lock_covers = lock_shown && under >= server->height - 0.5f;
	int under_top = lock_shown && under > 0.5f ? (int)floorf(under * server->scale) : 0;
	/* The action centre's panel and the nav bar are opaque black as well, and
	 * what the panel uncovers below its bar goes dim: that dim is folded
	 * into the tint (as the brightness is) instead of a layer over it all */
	float tint_saved[3] = { server->tint[0], server->tint[1], server->tint[2] };
	bool shade_folded = false;
	if (server->shade_h > 0.5f && server->shade_layer.tex) {
		float cover = server->shade_h > SHADE_HANDLE ? server->shade_h - SHADE_HANDLE : 0.0f;
		int top = (int)floorf(cover * server->scale);
		if (server->orient == 0) {
			under_top = top > under_top ? top : under_top;	/* (turned, the sheet is at the side) */
		}
		if (cover >= STATUS_H) {
			float k = 1.0f - server->shade_dim * (server->shade_h / (float)SHADE_MAX_H);
			for (int i = 0; i < 3; i++) server->tint[i] *= k;
			shade_folded = true;
		}
	}
	/* How far Start and the app list show through the status and nav bars:
	 * 0 the bars are opaque, as over an app; 1 what passes under them shows
	 * through, frosted (bar_back). It follows the animations that take Start
	 * away or bring an app, the switcher, the lock, the action centre, the
	 * keyboard, Hyperscan or a row's menu in, so the bars fade from one to
	 * the other with them. Never in DotMatrix, a call or the boot splash. */
	float diffuse = 0.0f;
	if (!retro_on(server) && !server->splash && !server->sensorhub_fail_screen &&
			!call_front(server) && server->veil_tex && !server->frost_off) {
		float app_in = app && app->mapped ? fminf(1.0f, fmaxf(0.0f, draw.alpha)) : 0.0f;
		if (server->lf_on && start_land(server)) {
			/* a launch flip: the bars go opaque as the flip covers Start,
			 * not when the app's window happens to map */
			app_in = lf_e(server);
		}
		float lock_off = server->locked || lock_shown ? -server->lock_y / (float)server->height : 1.0f;
		float shade_off = 1.0f - server->shade_h / (float)(SHADE_MAX_H * 0.5);
		float f[8] = { 1.0f - server->start_t, 1.0f - app_in, 1.0f - server->switch_t,
			1.0f - server->hyper_t, 1.0f - server->osk_slide, 1.0f - server->menu_t, lock_off, shade_off };
		diffuse = 1.0f;
		for (int i = 0; i < 8; i++) {
			diffuse *= f[i] < 0.0f ? 0.0f : f[i] > 1.0f ? 1.0f : f[i];
		}
		if (diffuse <= 0.003f) {
			diffuse = 0.0f;
		}
	}
	/* While the screen turns the bars hold what they showed at rest, and
	 * nothing is blurred again; at rest after it (or after a turn at once)
	 * they fade from that into the new layout's (bar_back_mix) */
	bool bar_turning = server->rot_phase == ROT_TURN || server->rot_phase == ROT_FREEZE;
	/* Through a turn the bars blur what is behind them live, every frame
	 * (frost_live, after the turning picture is drawn), so nothing of the
	 * old layout is held or faded out after it. */
	bool frost_live = bar_turning && diffuse > 0.0f;
	(void)bar_hold_begin;
	(void)bar_fade_begin;
	/* (and what shows through a held bar is still drawn under it) */
	bool under_held = server->bar_held_diffuse > 0.003f && (bar_turning || server->bar_mix > 0.003f);
	/* frosted, they have Start and the list drawn under them too */
	int under_bottom = server->sensorhub_fail_screen || diffuse > 0.0f || under_held ? output->height :
		output->height - (int)floorf(NAV_H * server->scale);
	/* the lock screen nearly down: only the nav bar's strip, which covers
	 * the rest, is left. An empty scissor (height below zero) was a GL
	 * error, and every frame of the lock screen's last 0.5 s was dropped */
	if (under_bottom <= under_top) {
		lock_covers = true;
	}
	if (lock_covers) {
		diffuse = 0.0f;
	}
	/* what of Start and the list reaches under each bar, noted as it is drawn */
	struct frost_scan scan;
	bool frosted[2] = { false, false };
	frost_scan_begin(server, &scan, under_top, under_bottom);
	if (!lock_covers && (under_top > 0 || under_bottom < output->height)) {
		glEnable(GL_SCISSOR_TEST);
		glScissor(0, under_top, output->width, under_bottom - under_top);	/* row 0 is the top */
	}
	/* The opaque boot splash covers these layers; avoid drawing them underneath. */
	if (server->splash || lock_covers) {
		retro_draw(server, output->width, output->height, true, false);	/* only notes it is covered */
	}
	/* the call with its frosted backdrop: the call is drawn last, over the
	 * lock (call_backdrop_draw); what is behind it is blurred again only when
	 * it changes, and only then is Start drawn under it, at rest */
	bool bd = call_backdrop_on(server);
	uint32_t bd_sig = bd ? call_backdrop_sig(server) : 0;
	bool bd_fresh = bd && (!server->call_bd.valid || server->call_bd.sig != bd_sig);
	struct zt_toplevel *cfront = call_front(server);
	bool bd_live = bd_fresh;
	struct zt_toplevel *bd_behind = bd_live && !server->locked && server->call_behind &&
		server->call_behind->mapped && server->call_behind != server->shown ? server->call_behind : NULL;
	bool bd_start = bd_live && !server->locked && !bd_behind;
	if (!server->splash && !lock_covers) {
	/* An app at rest in front covers them as the lock screen does: Superscan
	 * scrolling over a Start left in place drew 3.5 screens a frame, and the
	 * GPU (about 3 ms a screen) ran out of frame before WebKit did */
	/* (the DotMatrix lock is the home's screen: what is under it is not drawn) */
	bool dm_lock = retro_on(server) && server->locked;
	bool app_covers = app && app->mapped && !server->leaving && server->switch_t <= 0.001f &&
		draw.alpha >= 0.999f && fabsf(draw.angle) < 0.01f && server->app_lift == 0 && !dm_lock &&
		!server->lf_on && !bd_start;	/* (opening with the flip, Start shows round it) */
	server->plane_surface = NULL;
	if (app && app->mapped && !dm_lock) {
		app_origin(app, &draw.ox, &draw.oy);
		double gdx;
		draw.fit = app_draw_fit(server, app, &gdx);
		draw.x = area_x(server) + (float)gdx;
		plane = plane_pick(server, app, &draw, app_covers, &plane_state);
	}
	if (plane) {
		wlr_output_state_set_buffer(&state, buffer);
		wlr_output_state_set_layers(&state, &plane_state, 1);
		bool tested = wlr_output_test_state(output, &state);
		if (!tested || !plane_state.accepted) {
			/* libliftoff ranks layers by how often they change: a new one
			 * waits a few frames for a plane. Only a refusal that lasts 2 s
			 * turns it off */
			if (++server->plane_refusals == 120) {
				wlr_log(WLR_INFO, "plane: refused (test %s, layer %s) for %dx%d at %d,%d; the GPU draws the page",
					tested ? "passed" : "failed", plane_state.accepted ? "accepted" : "not accepted",
					plane_state.dst_box.width, plane_state.dst_box.height, plane_state.dst_box.x, plane_state.dst_box.y);
				server->plane_off = true;
			}
			plane = false;
			server->plane_surface = NULL;
		}
	}
	if (plane) {
		server->plane_refusals = 0;
		draw.skip = server->plane_surface;
	} else if (server->plane_shown && server->plane_layer) {
		plane_state = (struct wlr_output_layer_state){ .layer = server->plane_layer };	/* off */
		wlr_output_state_set_layers(&state, &plane_state, 1);
	}
	float lf_saved_frame[16];	/* (Start under a launch flip: its frame, put back after) */
	bool lf_saved_ident = false, lf_recede = false;
	/* Start and the app list beside it, unless they have swung away completely;
	 * or, in the DotMatrix style, its home in their place */
	float bd_start_t = server->start_t;
	if (bd_start) {
		server->start_t = 0.0f;	/* (Start at rest, for the call's backdrop) */
	}
	if (retro_on(server)) {
		retro_draw(server, output->width, output->height, server->boot_logo_stage != 0, app_covers);
	} else if (server->start_t < 0.999f && !app_covers) {
		/* (Start and the list are laid out in the view frame) */
		view_begin(server);
		float page_dx = -server->page * (float)view_w(server);
		if (server->lf_on && start_land(server)) {
			/* a launch flip over it: Start fades and stands back */
			float e = lf_e(server), k = 1.0f - LAUNCH_RECEDE * e;
			float ccx = area_x(server) + area_w(server) / 2.0f, ccy = area_y(server) + area_h(server) / 2.0f;
			memcpy(lf_saved_frame, server->frame, sizeof(lf_saved_frame));
			lf_saved_ident = server->frame_ident;
			lf_recede = true;
			mat_translate(server->frame, ccx, ccy);
			mat_scale(server->frame, k, k);
			mat_translate(server->frame, -ccx, -ccy);
			server->frame_ident = false;
			/* (and what is left of it goes with the splash, or with the
			 * flip when there is none: nothing of it left round the app) */
			server->alpha_mul = 1.0f - LAUNCH_FADE * e - (1.0f - LAUNCH_FADE) * e * (1.0f - server->lf_splash);
		}
		if (start_land(server)) {
			/* the cover-flow's black stage, under it all on its side */
			cf_stage_draw(server, page_dx);
		}
		/* landscape beside the cover-flow: the tiles keep to their side
		 * (not while turning: a band is then no upright rectangle) */
		struct scissor_state tiles_ss;
		bool tiles_clip = start_land(server) && server->split_t > 0.001f && server->cf_n > 0 &&
			server->rot_phase == ROT_IDLE;
		if (tiles_clip) {
			scissor_save(&tiles_ss);
			scissor_view_cols(server, (float)land_start_x(server) + page_dx, (float)view_w(server), &tiles_ss);
		}
		int n = server->page < 0.999f ? server->n_tiles : 0, draw_order[n > 0 ? n : 1];
		float turns[n > 0 ? n : 1];
		for (int i = 0; i < n; i++) {
			turns[i] = tile_turn(server, i);
			draw_order[i] = i;
		}
		if (false) {	/* (the return is the launch backwards: the launch's order) */
			/* coming back, a tile still on its way passes behind those that
			 * have landed: the ones with furthest to go are drawn first */
			for (int i = 1; i < n; i++) {
				int k = draw_order[i], j = i - 1;
				for (; j >= 0 && turns[draw_order[j]] < turns[k]; j--) {
					draw_order[j + 1] = draw_order[j];
				}
				draw_order[j + 1] = k;
			}
		}
		if (server->edit_t > 0.001f && server->edit >= 0 && server->edit < n) {
			/* the tile being moved goes over all the others */
			int at = 0;
			for (int d = 0; d < n; d++) {
				if (draw_order[d] != server->edit) {
					draw_order[at++] = draw_order[d];
				}
			}
			draw_order[n - 1] = server->edit;
		}
		quad_batch_begin(server);
		for (int d = 0; d < n; d++) {
			int i = draw_order[d];
			struct tile *t = &server->tiles[i];
			float turn = turns[i];
			if (server->lf_on && server->lf_kind == LF_TILE && i == server->lf_index) {
				continue;	/* (lifted out: it is the launch flip) */
			}
			float x = (float)t->x + t->off_x + page_dx;
			float y = (float)(t->y + STATUS_H - server->scroll) + t->off_y;
			bool hinge_right = (float)(t->x + t->w / 2) < (float)server->width / 2 - 1.0f;
			if (start_land(server)) {
				/* landscape: across the apps' area, scrolled along x */
				x = (float)(t->x + land_start_x(server) - server->scroll) + t->off_x + page_dx;
				y = (float)(t->y + area_y(server)) + t->off_y;
				hinge_right = x - page_dx + (float)t->w / 2 < (float)view_w(server) / 2 - 1.0f;
			}
			if (y > view_h(server) || y + t->h < 0 || x > view_w(server) || x + t->w < 0) {
				continue;
			}
			float m[16], grow = 1.0f, dim = 1.0f;
			float alpha = turn_place(server, m, x, y, (float)t->w, (float)t->h, (float)t->w, turn,
				t->jit_travel, hinge_right);
			if (server->edit_t > 0.001f) {
				/* rearranging: the one held comes forward, the others stand back */
				if (i == server->edit) {
					grow = 1.0f + 0.06f * server->edit_t;
				} else {
					grow = 1.0f - 0.08f * server->edit_t;
					dim = 1.0f - 0.45f * server->edit_t;
				}
			}
			mat_rotate_x(m, t->tilt_x);			/* lean, about the tile's centre */
			mat_rotate_y(m, t->tilt_y);
			/* a live tile turning over: the face that is toward us */
			struct zt_layer *face = &t->layer;
			if (t->flip > 0.01f) {
				float a = t->flip;
				if (a > 90.0f && t->back_layer.tex) {
					a -= 180.0f;
					face = &t->back_layer;
				}
				mat_rotate_x(m, a);
			}
			mat_scale(m, t->press * grow, t->press * grow);
			mat_translate(m, (float)(-t->w / 2), (float)(-t->h / 2));
			mat_scale(m, (float)t->w, (float)t->h);
			/* (a tile wholly behind the cover-flow is cut away: it reaches no bar) */
			if (diffuse > 0.0f && !(tiles_clip && x + (float)t->w <= (float)land_start_x(server) + page_dx)) {
				frost_note(server, &scan, m, alpha * dim, face->tex, 0.0f, face == &t->back_layer &&
					(t->sweep_w[0] > 0 || t->sweep_w[1] > 0 || t->sweep_w[2] > 0));
			}
			wall_under(server, m, t->x, t->y, t->w, t->h, alpha * dim);
			quad(server, GL_TEXTURE_2D, face->tex, m, alpha * dim, true, false,
				(float)face->pw / face->tw, (float)face->ph / face->th);
			if (face == &t->back_layer) {
				tile_back_sweep(server, t, m, alpha * dim);
			}
		}
		quad_batch_end(server);
		if (server->edit_t > 0.3f && server->edit >= 0 && server->edit < n && server->badge_unpin.tex) {
			/* its two buttons, on its right-hand corners */
			struct tile *t = &server->tiles[server->edit];
			float grow = 1.0f + 0.06f * server->edit_t;
			float cx = (float)(t->x + t->w / 2) + t->off_x + page_dx;
			float cy = (float)(t->y + t->h / 2 + STATUS_H - server->scroll) + t->off_y;
			float bx = cx + (float)t->w / 2 * grow - BADGE / 2.0f - 4;
			bx = fminf(bx, (float)server->width - BADGE - 2);	/* on the screen */
			float a = (server->edit_t - 0.3f) / 0.7f;
			struct zt_layer *size_badge = t->size == TILE_WIDE ? &server->badge_shrink : &server->badge_grow;
			if (diffuse > 0.0f) {
				frost_note_layer(server, &scan, &server->badge_unpin, bx,
					cy - (float)t->h / 2 * grow - BADGE / 2.0f + 4, a);
				frost_note_layer(server, &scan, size_badge, bx, cy + (float)t->h / 2 * grow - BADGE / 2.0f - 4, a);
			}
			layer_draw(server, &server->badge_unpin, bx, cy - (float)t->h / 2 * grow - BADGE / 2.0f + 4, a);
			layer_draw(server, size_badge, bx, cy + (float)t->h / 2 * grow - BADGE / 2.0f - 4, a);
		}

		if (server->n_items > 0 && server->round_arrow.tex && server->page < 0.999f &&
				server->edit_t < 0.999f) {
			/* the arrow into the app list, under the last tiles on the right */
			float y = (float)(server->arrow_y + STATUS_H - server->scroll);
			float x = (float)(server->width - 2 * round(server->width * 0.02)) - ROUND + page_dx;
			bool across = true;
			if (start_land(server)) {
				/* landscape: after the last tile, at the foot of its block */
				y = (float)(server->arrow_y + area_y(server));
				x = (float)(server->arrow_x + land_start_x(server) - server->scroll) + page_dx;
				across = x < view_w(server) && x + ROUND > 0;
			}
			if (y < view_h(server) && y + ROUND > 0 && across) {
				float m[16];
				float turn = turn_at(server, (float)((server->turn_bottom - server->arrow_y - ROUND) /
					turn_pitch(server)), 0, true, false, false, 0, 0);
				float alpha = turn_place(server, m, x, y, ROUND, ROUND, LIST_SPAN, turn, 0, false);
				mat_translate(m, -ROUND / 2.0f, -ROUND / 2.0f);
				mat_scale(m, ROUND, ROUND);
				if (diffuse > 0.0f && !(tiles_clip && x + ROUND <= (float)land_start_x(server) + page_dx)) {
					frost_note(server, &scan, m, alpha * (1.0f - server->edit_t), server->round_arrow.tex,
						0.0f, false);
				}
				quad(server, GL_TEXTURE_2D, server->round_arrow.tex, m, alpha * (1.0f - server->edit_t), true,
					false, (float)server->round_arrow.pw / server->round_arrow.tw,
					(float)server->round_arrow.ph / server->round_arrow.th);
			}
		}
		if (tiles_clip) {
			scissor_restore(&tiles_ss);
		}
		if (start_land(server)) {
			/* the open apps' cover-flow, on the viewer's left */
			struct scissor_state cf_ss;
			bool cf_clip = server->rot_phase == ROT_IDLE;
			if (cf_clip) {
				scissor_save(&cf_ss);
				scissor_view_cols(server, (float)area_x(server) + page_dx,
					(float)land_start_x(server) + page_dx, &cf_ss);
			}
			/* (it leaves with Start: an app launched without the flip) */
			float cf_keep = server->alpha_mul;
			server->alpha_mul = cf_keep * fmaxf(0.0f, fminf(1.0f, 1.0f - server->start_t));
			if (server->rail_t < 0.999f) {
				/* the cover-flow, fading as the rail comes */
				float keep = server->alpha_mul;
				server->alpha_mul = keep * (1.0f - server->rail_t);
				cf_draw(server, page_dx);
				server->alpha_mul = keep;
			}
			rail_draw(server, page_dx);
			cf_divider_draw(server, page_dx);
			server->alpha_mul = cf_keep;
			if (cf_clip) {
				scissor_restore(&cf_ss);
			}
		}
		if (server->page > 0.001f) {
			/* the app list: only the rows on the screen */
			float lx = (float)list_margin(server) + (1.0f - server->page) * (float)view_w(server) +
				(float)area_x(server);
			if (server->searching) {
				/* nothing of what was found shows over the box or above it */
				int top = (int)((search_box_y(server) + SEARCH_BOX_H + 4) * server->scale);
				glEnable(GL_SCISSOR_TEST);
				scissor_view(server, 0, top, view_pw(server), view_ph(server) - top);
			}
			/* Frosted, the rows go on under both bars, but none shows behind
			 * the pinned letter's band, which then runs up to the screen's top
			 * (below): rows wholly behind it are not drawn, and none of it
			 * counts as under the status bar. Searching, nothing shows above
			 * the box either. */
			float rows_top = 0.0f;
			if (diffuse > 0.0f) {
				float py, pm[16];
				int pin = list_pinned(server, &py);
				if (server->searching) {
					rows_top = (float)(search_box_y(server) + SEARCH_BOX_H + 4);
				} else if (pin >= 0 && server->items[pin].layer.tex &&
						turn_place(server, pm, lx, py, (float)server->items[pin].layer.w, LIST_ICON,
							LIST_SPAN, item_turn(server, pin), turn_chance(server, pin, 2), false) >= 0.999f) {
					rows_top = py + LIST_ROW_H;
				}
				frost_mix(&scan.sig[0], &rows_top, sizeof(rows_top));
			}
			for (int i = 0; i < server->n_items; i++) {
				struct app_item *it = &server->items[i];
				float y = (float)(it->y + area_y(server) - server->list_scroll);
				if (it->hidden || !it->layer.tex ||
						(server->lf_on && server->lf_kind == LF_ITEM && i == server->lf_index)) {
					continue;	/* (a row being opened is the launch flip) */
				}
				if (diffuse > 0.0f ? y > view_h(server) || y + LIST_ICON <= rows_top :
						y > view_h(server) - inset_bottom(server) || y + LIST_ICON < area_y(server)) {
					continue;
				}
				float m[16], w = (float)it->layer.w;
				float alpha = turn_place(server, m, lx, y, w, LIST_ICON, LIST_SPAN,
					item_turn(server, i), turn_chance(server, i, 2), false);
				mat_rotate_x(m, it->tilt_x);
				mat_rotate_y(m, it->tilt_y);
				mat_scale(m, it->press, it->press);
				mat_translate(m, -w / 2, -LIST_ICON / 2.0f);
				mat_scale(m, w, LIST_ICON);
				if (diffuse > 0.0f) {
					/* (rows_top is a view y: it only holds on the glass upright;
					 * turned, the list never passes under a bar) */
					frost_note(server, &scan, m, alpha, it->layer.tex, start_land(server) ? 0.0f : rows_top, false);
				}
				quad(server, GL_TEXTURE_2D, it->layer.tex, m, alpha, true, false,
					(float)it->layer.pw / it->layer.tw, (float)it->layer.ph / it->layer.th);
			}
			glDisable(GL_SCISSOR_TEST);
			{
				/* The letter whose rows are passing stays at the top, over a clear
				 * band across the list: no row shows behind it. Its own texture,
				 * nothing drawn; the next letter pushes it up and off. */
				float pin_y, m[16];
				int pin = list_pinned(server, &pin_y);
				if (pin >= 0 && server->items[pin].layer.tex) {
					struct app_item *it = &server->items[pin];
					float w = (float)it->layer.w;
					float alpha = turn_place(server, m, lx, pin_y, w, LIST_ICON, LIST_SPAN,
						item_turn(server, pin), turn_chance(server, pin, 2), false);
					/* (frosted, from the screen's top: what is under the status
					 * bar there is the band, not rows) */
					float band_top = diffuse > 0.0f ? 0.0f : (float)area_y(server);
					float band[16], band_h = pin_y + LIST_ROW_H - band_top;
					if (band_h > 0) {
						mat_identity(band);
						mat_translate(band, lx, band_top);
						mat_scale(band, view_w(server), band_h);
						/* the clear band behind the pinned letter is the themed bg
						 * (white in light, black in dark), tinted like the list */
						quad(server, GL_TEXTURE_2D,
							shell_bg_tex(server),
							band, alpha, false, false, 1.0f, 1.0f);
					}
					mat_translate(m, -w / 2, -LIST_ICON / 2.0f);
					mat_scale(m, w, LIST_ICON);
					if (diffuse > 0.0f) {
						frost_note(server, &scan, m, alpha, it->layer.tex, 0.0f, false);
					}
					quad(server, GL_TEXTURE_2D, it->layer.tex, m, alpha, true, false,
						(float)it->layer.pw / it->layer.tw, (float)it->layer.ph / it->layer.th);
				}
			}
			/* the search button, fixed at the top of the app list (absolute, not scrollable);
			 * or, searching, the box with what has been typed, which stays */
			{
				float search_rows_up = (float)(area_h(server) / turn_pitch(server));
				float turn = turn_at(server, search_rows_up, 0.5f, true, false, false, 0, 0);
				float m[16];
				struct zt_layer *l = server->searching ? &server->search_layer : &server->round_search;
				float x = server->searching ? 16.0f + (1.0f - server->page) * (float)view_w(server) +
					(float)area_x(server) : lx - (float)LIST_LEFT + SEARCH_X - ROUND / 2.0f;
				float yy = (float)search_box_y(server);
				if (l->tex && yy + l->h > area_y(server)) {
					float alpha = turn_place(server, m, x, yy, (float)l->w, (float)l->h, LIST_SPAN, turn,
						0, false);
					mat_translate(m, (float)-l->w / 2, (float)-l->h / 2);
					mat_scale(m, (float)l->w, (float)l->h);
					if (diffuse > 0.0f) {
						frost_note(server, &scan, m, alpha, l->tex, 0.0f, false);
					}
					quad(server, GL_TEXTURE_2D, l->tex, m, alpha, true, false,
						(float)l->pw / l->tw, (float)l->ph / l->th);
				}
			}
			board_frame(server);
			if (server->menu_t > 0.01f && server->menu_layer.tex &&
					server->menu_item >= 0 && server->menu_item < server->n_items) {
				/* a held row's menu: the list goes dim and the panel opens
				 * out from its middle */
				float m[16], t = server->menu_t, y = menu_top(server);
				mat_identity(m);
				mat_translate(m, area_x(server), area_y(server));
				mat_scale(m, area_w(server), area_h(server));
				/* (the dim is the theme's background: whiter in light) */
				quad(server, GL_TEXTURE_2D, shell_bg_tex(server), m, 0.5f * t, false, false, 1.0f, 1.0f);
				mat_identity(m);
				mat_translate(m, area_x(server), y + menu_h(server) / 2.0f * (1.0f - t));
				mat_scale(m, area_w(server), menu_h(server) * t);
				if (diffuse > 0.0f) {
					frost_note(server, &scan, m, 1.0f, server->menu_layer.tex, 0.0f, false);
				}
				quad(server, GL_TEXTURE_2D, server->menu_layer.tex, m, 1.0f, true, false,
					(float)server->menu_layer.pw / server->menu_layer.tw,
					(float)server->menu_layer.ph / server->menu_layer.th);
			}
		}
	}
	view_end(server);
	server->start_t = bd_start_t;
	if (lf_recede) {
		memcpy(server->frame, lf_saved_frame, sizeof(lf_saved_frame));
		server->frame_ident = lf_saved_ident;
		server->alpha_mul = 1.0f;
	}
	if (diffuse > 0.0f && !frost_live) {
		/* the bars' strips, while they hold Start and the list alone */
		frost_prepare(server, output, fbo, &scan, frosted);
	}

	/* the app in front, or the one swinging out: from here to the keyboard,
	 * in the view frame (upright that changes nothing) */
	view_begin(server);

	if (server->lf_on && start_land(server)) {
		lf_draw(server, app, &draw);	/* landscape: the launch flip (Windows 8.1's) */
	} else if (server->switch_t > 0.001f && server->n_cards > 0) {
		/* the switcher: the theme's background (black in dark) over whatever
		 * was there, and the apps as cards */
		float t = server->switch_t, m[16];
		mat_identity(m);
		mat_scale(m, view_w(server), view_h(server));
		quad(server, GL_TEXTURE_2D, shell_bg_tex(server), m, t, false, false, 1.0f, 1.0f);
		for (int i = 0; i < server->n_cards; i++) {
			struct zt_toplevel *card = server->cards[i];
			if (!card->mapped || !card->commit_ms) {
				continue;	/* never draw a card with no window behind it */
			}
			struct app_draw d = { .server = server, .angle = 0 };
			card_place(server, i, t, &d.x, &d.y, &d.scale);
			if (d.x > view_w(server) || d.x + d.scale * area_w(server) < 0) {
				continue;
			}
			/* from Start they fade in; from an app, that app is simply there */
			d.alpha = server->shown ? 1.0f : t;
			if (i == server->drop_card) {
				d.y += server->drop;
				d.alpha *= server->drop > -300 ? 1.0f + server->drop / 300 : 0.0f;
			}
			app_origin(card, &d.ox, &d.oy);
			d.fit = app_fit(server, card);
			wlr_xdg_surface_for_each_surface(card->xdg_toplevel->base, draw_app_surface, &d);
			if (server->card_title[i].tex) {
				layer_draw(server, &server->card_title[i], d.x,
					d.y + d.scale * area_h(server) + 8, t * d.alpha);
			}
		}
	} else if (bd_behind) {
		/* the call's backdrop: the app that was in front, at rest, as it
		 * would be seen without the call */
		struct app_draw bdraw = { .server = server, .x = area_x(server), .y = area_y(server),
			.scale = 1.0f, .alpha = 1.0f };
		app_origin(bd_behind, &bdraw.ox, &bdraw.oy);
		double gdx;
		bdraw.fit = app_draw_fit(server, bd_behind, &gdx);
		bdraw.x += (float)gdx;
		wlr_xdg_surface_for_each_surface(bd_behind->xdg_toplevel->base, draw_app_surface, &bdraw);
	} else if (app && app->mapped && !dm_lock && !bd && app != cfront) {
		app_origin(app, &draw.ox, &draw.oy);
		double gdx;
		draw.fit = app_draw_fit(server, app, &gdx);
		draw.x = area_x(server) + (float)gdx;
		if (retro_on(server)) {
			/* no turn in this style: the app lights up dot by dot as it
			 * arrives and goes out the same way, on the turn's clock */
			server->quad_reveal = 1.0f - fminf(1.0f, fabsf(server->app_angle) / TURN_IN_DEG);
			server->quad_dpitch = dm_launcher_screen(server->dm)->pitch * server->scale;
			draw.angle = 0;
			draw.alpha = server->app_alpha > 0.001f ? 1.0f : 0.0f;
		}
		wlr_xdg_surface_for_each_surface(app->xdg_toplevel->base, draw_app_surface, &draw);
		server->quad_reveal = 1.0f;
	}
	draw_loading(server);

	if (server->hyper_t > 0.003f && server->hyper_layer.tex) {
		/* Hyperscan, rising into place and fading in */
		layer_draw(server, &server->hyper_layer, area_x(server),
			(float)area_y(server) + (1.0f - server->hyper_t) * 40.0f, server->hyper_t);
	}
	if (server->osk_slide > 0.003f && server->osk_layer.tex) {
		layer_draw(server, &server->osk_layer, area_x(server),
			(float)(view_h(server) - inset_bottom(server) - server->osk_h * server->osk_slide), 1.0f);
	}
	view_end(server);	/* (the logo, the bars and the lock are on the glass) */
	server->recede_on = false;	/* (the bars and the action centre stay where they are) */
	if (server->rot_phase == ROT_SNAP) {
		if (!server->rot_snap_early) {
			rot_snapshot(server, output);	/* what is between the bars now, for the turn */
		}
	} else {
		rot_snapshot_draw(server);	/* turning: the old picture over the new */
	}
	if (frost_live) {
		/* turning: blur what is under the bars now, the turning picture */
		scan.hit[0] = scan.hit[1] = true;
		/* (a new picture every frame: every other one blurred, as above) */
		scan.sig[0] ^= frost_frame * 2654435761u;
		scan.sig[1] ^= frost_frame * 2654435761u;
		frost_prepare(server, output, fbo, &scan, frosted);
	}
	boot_logo_draw(server, now);
	bool retro_home = (retro_home_shown(server) && !lock_shown) ||
		(retro_on(server) && server->locked);	/* it has its own status column, as its lock has */
	if (!retro_home) {
		if (server->status_clear) {
			bar_back_mix(server, 0, scan.hit[0], frosted[0], diffuse, false);
		}
		status_bar_draw(server, bar_angle);	/* (its glyphs turned in place when turned) */
	}
	if (server->charging && server->plug_layer.tex && !retro_on(server)) {
		float a = server->battery_full ? 1.0f : server->st_plug;
		if (a > 0.5f) {
			plug_draw(server, bar_angle);
		}
	}
	if (server->peek > 0.001f && server->peek_layer.tex) {
		/* held: the taller row stays where it is and its lower edge comes
		 * down over it, as the action centre's does, only as far as its
		 * second line */
		glEnable(GL_SCISSOR_TEST);
		glScissor(0, 0, output->width, (int)((STATUS_H + (PEEK_H - STATUS_H) * server->peek) * server->scale));
		layer_draw(server, &server->peek_layer, 0, 0, 1.0f);
		plug_over(server, 0.0f, false);
		glDisable(GL_SCISSOR_TEST);
	}
	if (server->shade_h > 0.5f && server->shade_layer.tex && server->orient != 0) {
		/* turned: the side sheet (undimmed, as the panel is) */
		memcpy(server->tint, tint_saved, sizeof(tint_saved));
		glDisable(GL_SCISSOR_TEST);
		shade_sheet_draw(server, shade_folded);
	} else if (server->shade_h > 0.5f && server->shade_layer.tex) {
		/* the panel itself undimmed, and wherever it draws */
		memcpy(server->tint, tint_saved, sizeof(tint_saved));
		glDisable(GL_SCISSOR_TEST);
		/*
		 * The panel does not travel. Its contents stay where they are, at
		 * the top, and the bar along its bottom edge comes down the screen
		 * uncovering them, while what lies below the bar goes dim. (Seen on
		 * the phone: the quick actions are already in place while the bar
		 * is still half way down.)
		 */
		float reveal = server->shade_h, bar = SHADE_HANDLE;
		float cover = reveal > bar ? reveal - bar : 0;
		int px_w = output->width;
		int px_cover = (int)(cover * server->scale), px_bar = (int)(bar * server->scale);
		float m[16];
		mat_identity(m);
		mat_translate(m, 0, STATUS_H);
		mat_scale(m, server->width, (float)(SHADE_MAX_H - STATUS_H));
		if (!shade_folded) {
			quad(server, GL_TEXTURE_2D, server->black_tex, m,
				server->shade_dim * (reveal / (float)SHADE_MAX_H), false, false, 1.0f, 1.0f);
		}

		glEnable(GL_SCISSOR_TEST);
		/* the frame buffer's first row is the top of the screen */
		glScissor(0, 0, px_w, px_cover);
		layer_draw(server, &server->shade_layer, 0, 0, 1.0f);
		if (server->shade_row && server->peek_layer.tex) {
			layer_draw(server, &server->peek_layer, 0, 0, 1.0f);
		}
		plug_over(server, 0.0f, false);
		/* the notifications, through the window the list shows in: no
		 * further down than the panel has been uncovered */
		double win_top = server->note_top, win_end = fmin(server->note_top + server->note_view, cover);
		if (win_end > win_top) {
			glScissor(0, (int)(win_top * server->scale), px_w, (int)ceil((win_end - win_top) * server->scale));
			for (int k = 0; k < server->n_notes; k++) {
				struct zt_layer *layer = &server->note_layer[k];
				double y = server->note_top + server->note_ty[k] - server->note_scroll;
				if (!layer->tex || y >= win_end || y + server->note_th[k] <= win_top) {
					continue;
				}
				if (dots()) {
					/* on the dots' own lattice, so they do not shimmer as it moves */
					y = round(y / dm_wrap_pitch) * dm_wrap_pitch;
				}
				float swx = (server->note_slot[k] == server->note_swipe_idx) ? server->note_swipe_x : 0.0f;
				float swa = swx != 0.0f ? fmaxf(0.15f, 1.0f - fabsf(swx) / (float)(server->width * 0.85)) : 1.0f;
				layer_draw(server, layer, swx, (float)y, swa);
			}
			glScissor(0, 0, px_w, px_cover);
		}
		for (int i = 0; i < 8; i++) {
			struct zt_layer *layer = &server->shade_tile_layer[i];
			double x, y, w, h;
			shade_tile_rect(server, i, &x, &y, &w, &h);
			mat_identity(m);
			mat_translate(m, (float)(x + w / 2), (float)(y + h / 2));
			/* lean, about its centre. Negated: without Start's turn_place
			 * in front of it, the same angles brought the pressed corner
			 * forward instead of pushing it in */
			mat_rotate_x(m, -server->shade_tilt_x[i]);
			mat_rotate_y(m, -server->shade_tilt_y[i]);
			mat_scale(m, server->shade_press[i], server->shade_press[i]);
			mat_translate(m, (float)(-w / 2), (float)(-h / 2));
			mat_scale(m, (float)w, (float)h);
			quad(server, GL_TEXTURE_2D, layer->tex, m, 1.0f, true, false,
				layer->tw ? (float)layer->pw / layer->tw : 1.0f,
				layer->th ? (float)layer->ph / layer->th : 1.0f);
		}
		/* the bar: the bottom strip of the panel, riding on the edge */
		glScissor(0, px_cover, px_w, px_bar);
		layer_draw(server, &server->shade_layer, 0, reveal - (float)SHADE_MAX_H, 1.0f);
		glDisable(GL_SCISSOR_TEST);
	}
	} /* layers hidden by the boot splash */
	glDisable(GL_SCISSOR_TEST);
	memcpy(server->tint, tint_saved, sizeof(tint_saved));
	splash_draw(server);
	if (server->sensorhub_fail_screen && server->sensorhub_fail_layer.tex) {
		layer_draw(server, &server->sensorhub_fail_layer, 0, 0, 1.0f);
	}
	/* the nav bar stays on top: the panel comes down behind it */
	if (!server->sensorhub_fail_screen && !(retro_on(server) && server->locked)) {
		if (server->nav_clear) {
			bar_back_mix(server, 1, scan.hit[1], frosted[1], diffuse, false);
		}
		nav_bar_draw(server, bar_angle);	/* (its buttons turned in place when turned) */
	}
	/* the daemon's tree under the logo: over the nav bar's plain strip (it
	 * reaches lower than the bar's top, as the daemon drew it), under the
	 * lock that slides down over the splash */
	splash_tree_draw(server);
	if (!bar_turning) {
		/* what the bars showed at rest, for a turn to hold */
		for (int k = 0; k < 2; k++) {
			server->bar_rest_hit[k] = diffuse > 0.0f && scan.hit[k];
			server->bar_rest_frosted[k] = diffuse > 0.0f && frosted[k];
		}
		server->bar_rest_diffuse = diffuse;
		server->bar_rest_veil = server->orient ? FROST_VEIL_LAND : FROST_VEIL;
		server->bar_rest_orient = server->orient;
		server->bar_rest_ok = true;
	}
	if (server->keypop && server->osk_visible && server->keypop_layer.tex) {
		view_begin(server);	/* (keypop_x/y are view points) */
		layer_draw(server, &server->keypop_layer, server->keypop_x, server->keypop_y, 1.0f);
		view_end(server);
	}
	if (server->lock_layer.tex && (server->locked || server->lock_y > 1.0f - server->height) && !retro_on(server)) {
		layer_draw(server, &server->lock_layer, 0, server->lock_y, 1.0f);
		if (server->lock_status_layer.tex) {
			layer_draw(server, &server->lock_status_layer, 0, server->lock_y, 1.0f);
		}
		/* the clock block rises by LOCK_LIFT as the notification row comes in;
		 * depth parallax lifts clock/notes/media faster than wallpaper when sliding */
		float lift = server->lock_lift < 0.0f ? 0.0f : server->lock_lift > 1.0f ? 1.0f : server->lock_lift;
		float lp = fminf(1.0f, fmaxf(0.0f, -server->lock_y / (float)server->height));
		float lalpha = fmaxf(0.0f, 1.0f - lp * 1.6f);
		if (server->lock_clock_layer.tex && !server->pc_pad) {
			layer_draw(server, &server->lock_clock_layer, 0,
				server->lock_y * 1.32f + (float)LOCK_CLOCK_Y(server) - LOCK_LIFT * lift, lalpha);
		}
		if (server->lock_note_layer.tex && lift > 0.0f && !server->pc_pad) {
			layer_draw(server, &server->lock_note_layer, 0,
				server->lock_y * 1.24f + (float)LOCK_NOTE_Y(server) + LOCK_LIFT * (1.0f - lift), lift * lalpha);
		}
		if (server->lock_media_layer.tex && server->media && !server->pc_pad) {
			float malpha = fmaxf(0.0f, 1.0f - lp * 1.5f);
			layer_draw(server, &server->lock_media_layer, 0,
				(float)LOCK_MEDIA_Y + server->lock_y * 1.18f, malpha);
		}
		plug_over(server, server->lock_y, true);
		pc_render(server);
	}
	/* The call: its backdrop over the whole screen, the nav bar's strip
	 * included, as one picture, from the call's first frame to its last; then
	 * the call's window flat over it (it flips its own panels) */
	if (cfront) {
		/* Opaque margins keep the lock clock and navigation behind the call:
		 * the 0.10 grey of the status bar over it in dark, its white in light */
		float m[16];
		mat_identity(m);
		mat_scale(m, server->width, server->height);
		/* or, asked for, what is behind it frosted (zrn-frosted-diffusion):
		 * the frame so far is the lock, or Start drawn at rest for it */
		double cb0 = server->ftrace ? ftrace_clock() : 0;	/* TRACE-ZWA */
		bool frosted_back = bd && call_backdrop_draw(server, output, fbo, bd_fresh, 1.0f);
		if (server->ftrace) fprintf(server->ftrace, "call %.2f bd %d fresh %d frosted %d bdms %.2f\n",	/* TRACE-ZWA */
			ftrace_clock(), bd, bd_fresh, frosted_back, ftrace_clock() - cb0);
		if (frosted_back) {
			server->call_bd.sig = bd_sig;
		} else if (shell_light(server)) {
			quad(server, GL_TEXTURE_2D, server->white_tex, m, 1, false, false, 1, 1);
		} else {
			quad(server, GL_TEXTURE_2D, server->black_tex, m, 1, false, false, 1, 1);
			quad(server, GL_TEXTURE_2D, server->white_tex, m, 0.10f, false, false, 1, 1);
		}
		struct app_draw call_draw = { .server = server, .x = 0, .y = STATUS_H,
			.scale = 1, .alpha = 1 };
		app_origin(cfront, &call_draw.ox, &call_draw.oy);
		call_draw.fit = app_fit(server, cfront);
		if (frosted_back) {
			/* the app's own flat background keyed out: the frost shows there */
			server->quad_key[0] = ((server->bd_key >> 16) & 0xff) / 255.0f;
			server->quad_key[1] = ((server->bd_key >> 8) & 0xff) / 255.0f;
			server->quad_key[2] = (server->bd_key & 0xff) / 255.0f;
			server->quad_key[3] = 1.0f;
		}
		wlr_xdg_surface_for_each_surface(cfront->xdg_toplevel->base, draw_app_surface, &call_draw);
		server->quad_key[3] = 0.0f;
		/* The call fills the margins; status glyphs still belong above it. */
		layer_draw(server, &server->status_layer, 0, 0, 1.0f);
	}
	if (server->splash && !animating(server, &server->lock_y) && server->lock_y >= 0.0f) {
		server->splash = false;
		server->boot_done_ms = now_ms();
		rot_prep_arm(server, 4000);	/* what a turn needs, a while after, while idle */
		wlr_log(WLR_INFO, "boot: transition complete, splash removed");
		splash_tree_end(server);	/* (and the splash daemon told to quit) */
		wd_after_boot(server);	/* Waydroid, once the lock screen has settled */
		ui_sound(server, UIS_NOTIFY);	/* a chime as the phone finishes starting */
	}
	/* the banners and the dialog: in the view frame, across the apps' area */
	view_begin(server);
	if (server->volume_y > 1.0f - (float)banner_h(server) && server->volume_layer.tex) {
		layer_draw(server, &server->volume_layer, area_x(server), server->volume_y, 1.0f);
	}
	if (server->toast_y > 0.02f && server->toast_layer.tex) {
		layer_draw_swivel(server, &server->toast_layer, server->toast_y);
	}
	if (server->dialog_y > 1.0f - (float)server->dialog_h && server->dialog_layer.tex) {
		float t = (server->dialog_y + (float)server->dialog_h) / (float)server->dialog_h;
		if (t > 0.01f) {
			float m[16];
			mat_identity(m);
			mat_scale(m, view_w(server), view_h(server));
			quad(server, GL_TEXTURE_2D, server->black_tex, m, 0.627f * fminf(1.0f, t), false, false, 1.0f, 1.0f);
		}
		layer_draw(server, &server->dialog_layer, area_x(server), server->dialog_y, 1.0f);
	}
	view_end(server);
	if (server->show_touches) {
		for (int i = 0; i < MAX_TOUCH; i++) {
			struct touch_point *p = &server->touches[i];
			if (!p->used) {
				continue;
			}
			float m[16];
			mat_identity(m);
			mat_translate(m, (float)p->px - 9, (float)p->py - 9);	/* (where it is on the glass) */
			mat_scale(m, 18, 18);
			/* in the theme's ink: white in dark, black on the light theme */
			quad(server, GL_TEXTURE_2D, shell_fg_tex(server), m, 0.55f, false, false, 1.0f, 1.0f);
		}
	}
	/* the colour temperature and the software brightness are not drawn here:
	 * every quad is multiplied by them as it is drawn (frame_tint) */

	if (server->record_until && (int32_t)(server->record_until - now) > 0) {
		/* Read a smaller title region when debugging resume, and write each
		 * image once. Per-pixel stdio used to stall the transition we measured. */
		static uint8_t *pixels;
		static size_t capacity;
		int w = output->width, h = output->height;
		if (server->record_top && h > 240 * server->scale) h = 240 * server->scale;
		size_t rgba = (size_t)w * h * 4, rgb = (size_t)(w/4) * (h/4) * 3;
		if (capacity < rgba + rgb) {
			uint8_t *next = realloc(pixels, rgba + rgb);
			if (next) { pixels = next; capacity = rgba + rgb; }
		}
		if (pixels && capacity >= rgba + rgb) {
			glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
			uint8_t *packed = pixels + rgba;
			for (int y = 0; y < h/4; y++) for (int x = 0; x < w/4; x++)
				memcpy(packed + ((size_t)y*(w/4)+x)*3,
					pixels + ((size_t)(y*4)*w+x*4)*4, 3);
			char path[64];
			wlr_log(WLR_INFO, "rec %u: app %s alpha %.2f angle %.1f",
				now, app ? app_name(app) : "Start", server->app_alpha,
				server->app_angle);
			snprintf(path, sizeof(path), "/tmp/ztrec/%010u.ppm", now);
			FILE *f = fopen(path, "wb");
			if (f) {
				fprintf(f, "P6\n%d %d\n255\n", w/4, h/4);
				fwrite(packed, 1, rgb, f);
				fclose(f);
			}
		}
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	struct timespec t1, t2, t3;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	if (server->implicit_sync) {
		/* msm waits on the buffer's fences before the flip: the CPU need
		 * not wait for the GPU. glFinish here cost the J5 about 2.7 ms a
		 * frame, CPU and GPU taking turns instead of overlapping */
		glFlush();
	} else {
		glFinish();	/* the buffer goes to the display as it is: it has to be complete */
	}
	GLenum frame_error = glGetError();
	gl_end(server);
	clock_gettime(CLOCK_MONOTONIC, &t2);
	if (frame_error != GL_NO_ERROR) {
		wlr_log(WLR_ERROR, "skipping failed output frame (GL 0x%x)", frame_error);
		wlr_buffer_unlock(buffer);
		wlr_output_state_finish(&state);
		render_retry_later(server);
		return;
	}

	wlr_output_state_set_buffer(&state, buffer);
	wlr_buffer_unlock(buffer);
	if (!wlr_output_commit_state(output, &state)) {
		wlr_log(WLR_ERROR, "output commit failed");
	} else {
		bool was = server->plane_shown;
		server->plane_shown = plane;
		if (plane != was) {
			wlr_log(WLR_INFO, "plane: the page %s", plane ? "on a display plane" : "drawn by the GPU");
		}
		server->output->last_submitted = buffer;
	}
	frost_recording = false;
	wlr_output_state_finish(&state);
	server->dirty = false;
	if (server->rot_phase == ROT_SNAP) {
		/* the frame before the turn is out: laid out anew, the turn starts
		 * (at once, with no picture to turn from) */
		rot_apply(server, server->rot_next, server->rot_snap_ok);
	}
	if (server->board_more) {
		server->board_more = false;
		damage(server);
	}
	if (server->boot_logo_stage) {
		damage(server);	/* drawn by time, not by an anim slot: ask for the next frame */
	}
	if (server->sweeping) {
		server->sweeping = false;	/* set again by the next frame's tiles if still so */
		damage(server);
	}
	clock_gettime(CLOCK_MONOTONIC, &t3);
	if (server->ftrace) {
		/* when, then ms drawing, finishing, committing; quads; uploads;
		 * where Start's scroll stood (points) */
		/* (and last: whether a next frame is due, something moving: a gap
		 * after a frame without it is rest, not a stall) */
		fprintf(server->ftrace, "frame %.1f %.1f %.1f %.1f %d %d %.3f %d\n", t3.tv_sec * 1e3 + t3.tv_nsec / 1e6,
			(t1.tv_sec * 1e3 + t1.tv_nsec / 1e6) - now,
			(t2.tv_sec - t1.tv_sec) * 1e3 + (t2.tv_nsec - t1.tv_nsec) / 1e6,
			(t3.tv_sec - t2.tv_sec) * 1e3 + (t3.tv_nsec - t2.tv_nsec) / 1e6, (int)frame_quads, (int)frame_uploads, server->scroll,
			/* 1: the next frame is asked for (below); 2: not, but a finger
			 * or a settle is still under way (frames come from input) */
			running || loading_active(server) ? 1 :
			shell_in_motion(server) || server->rot_phase != ROT_IDLE ? 2 : 0);
		if ((int32_t)(now - server->ftrace_until) >= 0) {
			fclose(server->ftrace);
			server->ftrace = NULL;
		}
	}
	running = running || loading_active(server);
	if (running) {
		server->anim_draw_ms += (t1.tv_sec * 1e3 + t1.tv_nsec / 1e6) - now;
		server->anim_finish_ms += (t2.tv_sec - t1.tv_sec) * 1e3 + (t2.tv_nsec - t1.tv_nsec) / 1e6;
		server->anim_commit_ms += (t3.tv_sec - t2.tv_sec) * 1e3 + (t3.tv_nsec - t2.tv_nsec) / 1e6;
		anim_quads += frame_quads;
		anim_uploads += frame_uploads;
		anim_px += frame_px;
		anim_upload_bytes += frame_upload_bytes;
	}
	frame_quads = frame_uploads = 0;
	frame_px = frame_upload_bytes = 0;

	/* frame times while animating, reported once things settle */
	if (running) {
		if (server->anim_frames == 0) {
			server->anim_first_ms = now;
			server->anim_worst_ms = 0;
		} else if (now - server->anim_last_ms > server->anim_worst_ms) {
			server->anim_worst_ms = now - server->anim_last_ms;
		}
		if (server->anim_frames > 0 && now - server->anim_last_ms > 25) {
			/* a frame missed: say what was going on, to find what held it up */
			if (perflog()) wlr_log(WLR_INFO, "slow frame: %u ms since the last; start_t %.2f back %d page %.2f "
				"shown %s leaving %d alpha %.2f moving %d; this one drew in %.1f ms",
				now - server->anim_last_ms, server->start_t, server->start_back, server->page,
				server->shown ? app_name(server->shown) : "-", server->leaving != NULL,
				server->app_alpha, server->moving,
				(t1.tv_sec * 1e3 + t1.tv_nsec / 1e6) - now);
		}
		server->anim_frames++;
		server->anim_last_ms = now;
		/* and drawn when it comes: output_frame looked only at damage and
		 * the animations, so a frame asked for by something else (the status
		 * row's fade held back while Start moved) was skipped, and nothing
		 * was drawn for up to 0.7 s (2026-11-21) */
		server->frame_wanted = true;
		wlr_output_schedule_frame(output);
	} else if (server->anim_frames > 1) {
		if (perflog()) wlr_log(WLR_INFO, "animation: %u frames in %u ms (%.1f ms each, worst %u ms); "
			"per frame: draw %.1f, finish %.1f, commit %.1f ms; %.0f quads covering %.1f screens, "
			"%.2f uploads (%.1f MB)",
			server->anim_frames, now - server->anim_first_ms,
			(float)(now - server->anim_first_ms) / (server->anim_frames - 1),
			server->anim_worst_ms, server->anim_draw_ms / server->anim_frames,
			server->anim_finish_ms / server->anim_frames,
			server->anim_commit_ms / server->anim_frames,
			(double)anim_quads / server->anim_frames,
			anim_px / server->anim_frames / ((double)server->output->wlr_output->width *
				server->output->wlr_output->height),
			(double)anim_uploads / server->anim_frames, anim_upload_bytes / server->anim_frames / 1e6);
		anim_quads = anim_uploads = 0;
		anim_px = anim_upload_bytes = 0;
		server->anim_frames = 0;
		server->anim_draw_ms = server->anim_finish_ms = server->anim_commit_ms = 0;
	} else {
		server->anim_frames = 0;
	}
	if (preparing && !running) {
		server->dirty = true;	/* more of the list to draw, a little each frame */
		wlr_output_schedule_frame(output);
	}
}

static void output_frame(struct wl_listener *listener, void *data) {
	struct zt_output *output = wl_container_of(listener, output, frame);
	struct zt_server *server = output->server;
	if (server->ftrace) fprintf(server->ftrace, "fev %.2f\n", ftrace_clock());	/* TRACE-ZWA */
	/* An app that is moving (a scroll, its own animation) gets a frame, and
	 * its frame callback, on every vblank, not only when its commit came in
	 * before this one: a commit just after it waited for the one after, and
	 * Superscan's scroll fell into frames two vblanks apart */
	bool app_live = (int32_t)(server->app_live_until - now_ms()) > 0;
	/* A finger dragging Start or the list, and moved in the last 100 ms:
	 * a frame on every vblank, drawn as it begins, from where the finger is
	 * then (touch_resample). Drawn only when a touch came in, a slow drag's
	 * frames started wherever in the interval the touch landed, and late
	 * ones missed the vblank: 35-40 % of frames 33 ms apart. */
	bool drag_live = false;
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
		if (p->used && p->role == ROLE_START && p->holding && p->rs_n > 0 &&
				ftrace_clock() - p->rs_t[1] < 100.0) {
			drag_live = true;
		}
	}
	/* nothing damaged and nothing moving: no frame, and no further wake-ups */
	bool wanted = server->frame_wanted;
	server->frame_wanted = false;
	if (wanted || server->dirty || server->moving || app_live || drag_live || loading_active(server) ||
			animating(server, NULL)) {
		render_frame(server);
	}
	if (app_live || drag_live) {
		wlr_output_schedule_frame(output->wlr_output);
	}
}

static void output_present(struct wl_listener *listener, void *data) {	/* TRACE-ZWA */
	struct zt_output *output = wl_container_of(listener, output, present);
	const struct wlr_output_event_present *e = data;
	if (output->server->ftrace && e->presented && e->when.tv_sec)
		fprintf(output->server->ftrace, "pres %.2f %.2f %u\n", e->when.tv_sec * 1e3 + e->when.tv_nsec / 1e6, ftrace_clock(), e->seq);
}

static void output_request_state(struct wl_listener *listener, void *data) {
	struct zt_output *output = wl_container_of(listener, output, request_state);
	const struct wlr_output_event_request_state *event = data;
	/* a window on a desktop asks for its new size when it is resized; the
	 * layout is worked out once, for the phone-shaped size it opened at */
	if (wl_list_empty(&output->wlr_output->modes)) {
		return;
	}
	wlr_output_commit_state(output->wlr_output, event->state);
}

static void output_destroy(struct wl_listener *listener, void *data) {
	struct zt_output *output = wl_container_of(listener, output, destroy);
	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->request_state.link);
	wl_list_remove(&output->present.link);	/* TRACE-ZWA */
	wl_list_remove(&output->destroy.link);
	if (output->server->output == output) {
		output->server->output = NULL;
	}
	free(output);
}

/* the panel's short side: portrait phones, but a mode may come either way round */
static int mode_height(const struct wlr_output_mode *mode, const struct wlr_output *wlr_output) {
	return mode ? mode->height : wlr_output->height;
}

static void server_new_output(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, new_output);
	struct wlr_output *wlr_output = data;
	if (server->output) {
		return;	/* a phone has one screen */
	}
	wlr_output_init_render(wlr_output, server->allocator, server->renderer);

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
	int px_w = wlr_output->width, px_h = wlr_output->height;
	if (mode) {
		wlr_output_state_set_mode(&state, mode);
	} else if (wl_list_empty(&wlr_output->modes)) {
		/* a window on a desktop (Wayland or X11): no panel to take a mode
		 * from, so a phone's shape, ZTMETRO_SIZE=WxH in pixels */
		int w = 540, h = 1110;
		const char *size = getenv("ZTMETRO_SIZE");
		if (size && (sscanf(size, "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0)) {
			w = 540, h = 1110;
		}
		wlr_output_state_set_custom_mode(&state, w, h, 0);
		px_w = w, px_h = h;	/* the automatic scale below works from these */
	}
	if (server->scale <= 0.0f) {
		/* automatic: 360 points across the panel, as the S9 (1440 px, 4.0)
		 * was laid out, so every phone shows the same layout; the J5's
		 * 720 px give 2.0. Settings' display size steps it either side */
		int px = mode ? mode->width : px_w;
		int py = mode ? mode_height(mode, wlr_output) : px_h;
		if (px > py) px = py;
		float s = px > 0 ? px / 360.0f * server->size_step : 4.0f;
		server->scale = roundf(s * 20.0f) / 20.0f;	/* a step of 0.05 */
		if (server->scale < 1.0f) server->scale = 1.0f;
	}
	/* the apps it starts draw at this scale too (zrnmetrocore reads it) */
	char scale_text[16];
	snprintf(scale_text, sizeof(scale_text), "%.2f", server->scale);
	setenv("ZTMETRO_SCALE", scale_text, 1);
	wlr_output_state_set_scale(&state, server->scale);
	/* ZTMETRO_DEPTH=16: the screen drawn in RGB565, half the bytes the GPU
	 * writes out every frame (3.7 MB at 720x1280 in 32 bits, about 4 ms of
	 * the J5's frame); GL dithers what is drawn into it */
	const char *depth = getenv("ZTMETRO_DEPTH");
	if (depth && atoi(depth) == 16) {
		wlr_output_state_set_render_format(&state, DRM_FORMAT_RGB565);
		if (!wlr_output_test_state(wlr_output, &state)) {
			wlr_log(WLR_ERROR, "output: RGB565 not accepted, staying at 32 bits");
			wlr_output_state_set_render_format(&state, DRM_FORMAT_XRGB8888);
		} else {
			wlr_log(WLR_INFO, "output: drawn in RGB565");
		}
	}
	struct zt_output *output = calloc(1, sizeof(*output));
	output->wlr_output = wlr_output;
	output->server = server;
	server->output = output;
	output->frame.notify = output_frame;
	wl_signal_add(&wlr_output->events.frame, &output->frame);
	output->present.notify = output_present;	/* TRACE-ZWA */
	wl_signal_add(&wlr_output->events.present, &output->present);
	output->request_state.notify = output_request_state;
	wl_signal_add(&wlr_output->events.request_state, &output->request_state);
	output->destroy.notify = output_destroy;
	wl_signal_add(&wlr_output->events.destroy, &output->destroy);

	/* The first frame is the splash, committed with the mode itself: the
	 * points worked out here as wlroots will (wlr_output_effective_resolution:
	 * the mode's pixels over the scale, cut to whole points; the transform is
	 * normal), the splash and the daemon's tree baked, and drawn into the
	 * buffer the mode is set with. Committed without one, wlroots cleared a
	 * buffer of its own to black for the mode set, and the screen stayed black
	 * from the daemon's last frame until the first frame after all the
	 * loading below. Everything heavy comes after this. */
	uint32_t splash_from = now_ms();
	{
		int mw = mode ? mode->width : px_w, mh = mode ? mode->height : px_h;
		server->width = (int)(mw / server->scale);
		server->height = (int)(mh / server->scale);
	}
	projection_set(server);
	renderer_init(server);
	server->splash = true;
	draw_splash(server);
	if (server->tree_fd < 0 && !server->tree_source) {
		splash_tree_start(server);	/* (once: not again for a new output) */
	}
	bool first = splash_first_frame(server, wlr_output, &state);
	if (!first) {
		wlr_log(WLR_ERROR, "boot: the splash could not be drawn into the first frame; the mode is set without it");
	}
	if (!wlr_output_commit_state(wlr_output, &state)) {
		wlr_log(WLR_ERROR, "output: the first commit failed");
		output->last_submitted = NULL;
	} else if (first) {
		double age_ms, boot_s;
		boot_times(&age_ms, &boot_s);
		wlr_log(WLR_INFO, "boot: first frame after %.0f ms (%.3f s since boot; %u ms after main, the splash "
			"drawn in %u ms%s)", age_ms, boot_s, now_ms() - server->main_ms, now_ms() - splash_from,
			server->tree_shown ? ", with the tree" : "");
	}
	wlr_output_state_finish(&state);

	wlr_output_layout_add_auto(server->output_layout, wlr_output);

	wlr_output_effective_resolution(wlr_output, &server->width, &server->height);
	wlr_log(WLR_INFO, "output %s: %dx%d points at scale %g", wlr_output->name,
		server->width, server->height, server->scale);
	projection_set(server);	/* (the same, unless wlroots' points differ) */
	uint32_t load_from = now_ms();

	/* Nav bar icons start offset below the bar */
	server->nav_icon_y[0] = NAV_H + 20.0f;
	server->nav_icon_y[1] = NAV_H + 20.0f;
	server->nav_icon_y[2] = NAV_H + 20.0f;
	draw_nav(server);

	/* Lockscreen starts above the screen, off the top */
	server->locked = true;
	server->switcher = false;
	server->switch_t = 0.0f;
	server->lock_y = (float)-server->height;

	server->screen_on = true;
	damage(server);

	wd_init(server);	/* Waydroid's state, for the Android apps' badges */
	load_tiles(server);	/* (after the first frame: it was in main, before the mode set; still first) */
	load_logo(server);
	walls_load(server);
	/* (the landscape photo and the turn's texture: once the boot is over,
	 * while idle, see rot_prep) */
	place_tiles(server);
	draw_start(server);
	set_scroll(server, 0);
	draw_rounds(server);
	load_apps(server);
	draw_status(server);
	draw_shade(server);
	draw_lock(server);

	osk_layout(server);
	activity(server);
	rot_tell_sensor(server);	/* `rotation on` to ztoscsf-sensord, if it is on and unlocked */

	/* Start sensor hub test timer */
	server->boot_check_count = 0;
	server->boot_skip_sensorhub = false;
	server->boot_wait_started_ms = now_ms();
	server->boot_check_timer = wl_event_loop_add_timer(server->loop, boot_check_sensorhub, server);
	wl_event_source_timer_update(server->boot_check_timer, 100);
	wlr_log(WLR_INFO, "boot: loaded in %u ms after the first frame", now_ms() - load_from);
}

static void surface_commit(struct wl_listener *listener, void *data) {
	struct zt_surface *zs = wl_container_of(listener, zs, commit);
	if (zs->server->shown || zs->server->leaving) {
		zs->server->app_live_until = now_ms() + 50;
		if (zs->server->ftrace) fprintf(zs->server->ftrace, "acm %.2f\n", ftrace_clock());	/* TRACE-ZWA */
		damage(zs->server);
	}
}

static void surface_destroy(struct wl_listener *listener, void *data) {
	struct zt_surface *zs = wl_container_of(listener, zs, destroy);
	wl_list_remove(&zs->commit.link);
	wl_list_remove(&zs->destroy.link);
	free(zs);
}

/* With no scene graph to do it, every surface is told here that it is on the
 * one output and at which scale to draw. */
static void server_new_surface(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, new_surface);
	struct wlr_surface *surface = data;
	struct zt_surface *zs = calloc(1, sizeof(*zs));
	zs->server = server;
	zs->surface = surface;
	zs->commit.notify = surface_commit;
	wl_signal_add(&surface->events.commit, &zs->commit);
	zs->destroy.notify = surface_destroy;
	wl_signal_add(&surface->events.destroy, &zs->destroy);
	if (server->output) {
		wlr_surface_send_enter(surface, server->output->wlr_output);
	}
	wlr_surface_set_preferred_buffer_scale(surface, (int32_t)ceilf(server->scale));
	wlr_fractional_scale_v1_notify_scale(surface, server->scale);
}

/* SIGHUP: the configuration changed (the settings app sends it). Scale stays
 * as it is: apps are already drawing at it. */
static int reload(int signal_number, void *data) {
	struct zt_server *server = data;
	float scale = server->scale;
	int n = server->n_tiles;
	uint32_t accent = server->accent;
	int strength = server->haptic_strength;
	int ring_before = server->ring_volume;
	int theme = server->theme;
	int old_units = server->units;
	bool old_demo = server->demo_tiles;
	bool old_frost = server->frost_off;
	int old_nav_icon = server->nav_center_icon;
	int old_nav_h = nav_h;
	int old_key_h = server->key_height;
	int old_quick[8];
	memcpy(old_quick, server->quick, sizeof(old_quick));
	char old_start_wall[256], old_lock_wall[256];
	snprintf(old_start_wall, sizeof(old_start_wall), "%s", server->start_wall_path);
	snprintf(old_lock_wall, sizeof(old_lock_wall), "%s", server->lock_wall_path);
	load_config(server);
	if (server->style_config != server->style) {
		/* the settings app chose the other style: the session starts again */
		style_switch(server, server->style_config);
		return 0;
	}
	rot_tell_sensor(server);	/* `rotation` or `rotation_lock` may have changed */
	if (ring_before > 0 && server->ring_volume == 0) hap(server, HAP_TAP, HG_SYSTEM);
	if (ring_before != server->ring_volume) waydroid_ringer();
	server->scale = scale;
	retro_setup(server);
	retro_apps(server);
	if (server->dm) {
		dm_launcher_set_palette(server->dm, server->dm_palette, server->dm_amoled);
		dm_launcher_set_config(server->dm, &server->dm_cfg);
	}
	if (strength != server->haptic_strength) {
		hap(server, HAP_CLICK, HG_SYSTEM);	/* this is how it feels now */
	}
	bool start_wall_changed = strcmp(old_start_wall, server->start_wall_path) != 0;
	bool lock_wall_changed = strcmp(old_lock_wall, server->lock_wall_path) != 0;
	bool theme_changed = theme != server->theme;
	bool accent_changed = accent != server->accent;
	bool start_changed = accent_changed || theme_changed || old_units != server->units ||
			old_demo != server->demo_tiles || start_wall_changed;
	bool status_changed = accent_changed || theme_changed || old_frost != server->frost_off;
	bool shade_changed = status_changed || memcmp(old_quick, server->quick, sizeof(old_quick)) != 0;
	bool lock_changed = accent_changed || theme_changed || lock_wall_changed;
	bool nav_changed = theme_changed || old_nav_icon != server->nav_center_icon ||
			old_nav_h != nav_h || old_frost != server->frost_off;
	bool osk_changed = theme_changed || old_key_h != server->key_height;
	if (start_changed) {
		/* nothing may keep animating a tile that is about to be replaced */
		for (int i = 0; i < MAX_ANIMS; i++) {
			float *v = server->anims[i].value;
			if (server->anims[i].active && (void *)v >= (void *)server->tiles &&
					(void *)v < (void *)(server->tiles + MAX_TILES)) {
				server->anims[i].active = false;
			}
		}
		if (gl_begin(server)) {
			for (int i = 0; i < n; i++) {
				if (server->tiles[i].layer.tex) {
					glDeleteTextures(1, &server->tiles[i].layer.tex);
				}
				if (server->tiles[i].back_layer.tex) {
					glDeleteTextures(1, &server->tiles[i].back_layer.tex);
				}
				for (int k = 0; k < 3; k++) {
					if (server->tiles[i].sweep_layer[k].tex) {
						glDeleteTextures(1, &server->tiles[i].sweep_layer[k].tex);
					}
				}
			}
			gl_end(server);
		}
		/* what the tiles were told stays with them (a signal sent down the
		 * pipe is not in any file to read again) */
		struct tile *old_tiles = malloc(sizeof(server->tiles));
		int n_old = server->n_tiles;
		if (old_tiles) {
			memcpy(old_tiles, server->tiles, sizeof(server->tiles));
		}
		memset(server->tiles, 0, sizeof(server->tiles));
		server->n_tiles = 0;
		server->tapped = -1;
		server->editing = false;
		server->edit = -1;
		server->drag_touch = NULL;
		server->edit_t = 0;
		load_tiles(server);
		for (int i = 0; old_tiles && i < server->n_tiles; i++) {
			char key[128], old_key[128];
			tile_key(&server->tiles[i], key, sizeof(key));
			for (int k = 0; k < n_old; k++) {
				tile_key(&old_tiles[k], old_key, sizeof(old_key));
				if (old_tiles[k].live && !strcmp(key, old_key)) {
					struct tile *t = &server->tiles[i], *o = &old_tiles[k];
					t->live = true;
					memcpy(t->live_title, o->live_title, sizeof(t->live_title));
					memcpy(t->live_lines, o->live_lines, sizeof(t->live_lines));
					memcpy(t->live_value, o->live_value, sizeof(t->live_value));
					memcpy(t->live_badge, o->live_badge, sizeof(t->live_badge));
					memcpy(t->live_image, o->live_image, sizeof(t->live_image));
					t->live_count = o->live_count;
					t->live_progress = o->live_progress;
					t->live_mtime = o->live_mtime;
					t->sig_builtin = o->sig_builtin;
					t->next_flip_ms = now_ms() + 2000 + (uint32_t)(rand() % 4000);
					break;
				}
			}
		}
		free(old_tiles);
	}
	if (server->width > 0) {
		if (start_wall_changed || lock_wall_changed) {
			walls_load(server);
			rot_prep_arm(server, 2000);	/* the landscape photo again, while idle */
		}
		if (start_changed) {
			place_tiles(server);
			draw_start(server);
			for (int i = 0; i < server->n_tiles; i++) {
				if (server->tiles[i].live) {
					tile_faces(server, i);
				}
			}
			set_scroll(server, server->scroll);
		}
		if (accent_changed || theme_changed) {
			load_apps(server);	/* the list's squares are the accent colour, its names the theme's */
			memset(server->cf_band_of, 0, sizeof(server->cf_band_of));	/* (the cards' icons: the accent) */
			memset(server->cf_icon_of, 0, sizeof(server->cf_icon_of));
			server->cf_divider_theme = -1;	/* (the divider: the theme's) */
			cf_rebuild(server, true);
		}
		if (theme_changed) {
			draw_rounds(server);	/* the round buttons are drawn in the theme's ink */
			/* and what else was drawn once in the theme's colours: made again
			 * the next time it is wanted (the letter board keys on the theme
			 * itself), or now if it is up */
			if (gl_begin(server)) {
				struct zt_layer *once[] = { &server->loading_text, &server->compiling_text,
					&server->boot_logo_tiles[0], &server->boot_logo_tiles[1] };
				for (size_t k = 0; k < sizeof(once) / sizeof(once[0]); k++) {
					if (k >= 2 && server->boot_logo_stage) {
						continue;	/* the logo is on its way: not from under it */
					}
					if (once[k]->tex) {
						glDeleteTextures(1, &once[k]->tex);
						once[k]->tex = 0;
					}
				}
				gl_end(server);
			}
			server->notes_dirty = true;	/* the action centre's list, in draw_shade below */
			memset(server->cf_band_of, 0, sizeof(server->cf_band_of));	/* (the cover-flow's labels) */
			cf_rebuild(server, true);
			if (server->badge_unpin.tex) {
				draw_badges(server);
			}
			if (server->searching) {
				draw_search(server);
			}
			if (server->hyper) {
				draw_hyper(server);
			}
			if (server->menu_open) {
				menu_draw(server);
			}
			if (server->dialog_open) {
				draw_dialog(server);
			}
			if (server->sensorhub_fail_screen) {
				draw_sensorhub_fail(server);
			}
		}
		if (status_changed) draw_status(server);
		if (shade_changed) draw_shade(server);
		if (lock_changed) draw_lock(server);	/* its photo may have changed */
		if (nav_changed) draw_nav(server);
		if (osk_changed) {
			osk_layout(server);
			if (server->osk_visible) {
				osk_lift(server);
				draw_osk(server);
			}
		}
	}
	wlr_log(WLR_INFO, "configuration reloaded: accent %06x, %d columns, haptics %s",
		server->accent, server->units / 2, server->haptics_enabled ? "on" : "off");
	return 0;
}

/* A power supply changed (plugged in, unplugged, another per cent): redraw
 * the status glyphs. Told by the kernel, so nothing has to poll for it. */
static int uevent_readable(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	char buf[4096];
	bool power = false;
	ssize_t n;
	while ((n = recv(fd, buf, sizeof(buf) - 1, MSG_DONTWAIT)) > 0) {
		buf[n] = 0;
		for (char *field = buf; field < buf + n; field += strlen(field) + 1) {
			power = power || strcmp(field, "SUBSYSTEM=power_supply") == 0;
		}
	}
	if (power && server->width > 0 && server->screen_on) {
		power_tick(server, true);	/* (only if the draw is being looked at) */
		draw_status(server);
		if (server->shade_h > 0.5f) {
			draw_shade(server);
		}
	}
	return 0;
}

static void uevent_init(struct zt_server *server) {
	struct sockaddr_nl address = { .nl_family = AF_NETLINK, .nl_groups = 1 };
	server->uevent_fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,
		NETLINK_KOBJECT_UEVENT);
	if (server->uevent_fd < 0 ||
			bind(server->uevent_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
		wlr_log(WLR_INFO, "power: no kernel events (%s); charging shows within a minute",
			strerror(errno));
		return;
	}
	server->uevent_source = wl_event_loop_add_fd(server->loop, server->uevent_fd,
		WL_EVENT_READABLE, uevent_readable, server);
}

/* --render DIR: draw what the shell draws into PNG files and leave. */
static int render_to_files(struct zt_server *server, const char *dir) {
	g_dump_dir = dir;
	server->width = 360;
	server->height = 740;
	server->screen_on = true;
	load_logo(server);
	load_tiles(server);
	place_tiles(server);
	g_dump_name = "android-compiling";
	prepare_compiling(server);
	g_dump_name = "status";
	draw_status(server);
	/* ZTMETRO_WALL=photo: the lock screen and Start's photo with it */
	const char *wall = getenv("ZTMETRO_WALL");
	if (wall) {
		snprintf(server->start_wall_path, sizeof(server->start_wall_path), "%s", wall);
		snprintf(server->lock_wall_path, sizeof(server->lock_wall_path), "%s", wall);
		walls_load(server);
	}
	g_dump_name = "lock";
	draw_lock(server);
	load_apps(server);
	hyper_open(server);	/* saved as hyperscan.png: empty, then a query */
	snprintf(server->hyper_q, sizeof(server->hyper_q), "%s", getenv("ZTMETRO_HYPER") ? getenv("ZTMETRO_HYPER") : "th");
	hyper_search(server);
	g_dump_name = "hyperscan-query";
	draw_hyper(server);
	server->hyper = false;
	g_dump_name = "nav";
	draw_nav(server);
	g_dump_name = "splash";
	draw_splash(server);
	g_dump_name = "sensorhub_fail";
	draw_sensorhub_fail(server);
	g_dump_name = "shade";
	server->shade_wifi = wifi_up();
	draw_shade(server);
    g_dump_name = "authentication";
    server->auth_active = true;
    snprintf(server->auth_status, sizeof(server->auth_status), "Enter your password");
    dialog_show(server, "Authentication required", "Authenticate to change system settings",
        "authenticate", "auth_submit", "cancel", "auth_cancel");
    g_dump_name = "authentication-retry";
    snprintf(server->auth_status, sizeof(server->auth_status), "Incorrect password. Try again.");
    draw_dialog(server);
    server->auth_active = false;
    server->dialog_open = false;
	g_dump_name = "keyboard";
	server->osk_terminal = false;
	osk_layout(server);
	draw_osk(server);
    g_dump_name = "keyboard-trackpad";
    server->osk_trackpad = true;
    draw_osk(server);
    server->osk_trackpad = false;
    g_dump_name = "keyboard-terminal";
    server->osk_terminal = true;
    osk_layout(server);
    draw_osk(server);
	for (int i = 0; i < server->n_tiles; i++) {
		char name[32];
		snprintf(name, sizeof(name), "tile-%d", i);
		g_dump_name = name;
		struct tile *t = &server->tiles[i];
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, t->w, t->h, &cr);
		set_rgb(cr, t->color);
		cairo_paint(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		draw_glyph(server, cr, t->icon, t->label, t->w / 2, t->h * 0.44, t->h * 0.46);
		zt_buffer_show(server, &t->layer, buffer, cr, t->w, t->h);
	}
	return 0;
}

int main(int argc, char *argv[]) {
	if (argc > 1 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-V") == 0)) {
		printf("ztMETRO %s%s%s%s (wlroots %s)\n", ZTMETRO_VERSION, ZTMETRO_COMMIT[0] ? " (" : "",
			ZTMETRO_COMMIT, ZTMETRO_COMMIT[0] ? ")" : "", WLR_VERSION_STR);
		return 0;
	}
	wlr_log_init(getenv("ZTMETRO_DEBUG") ? WLR_DEBUG : WLR_INFO, NULL);
	wlr_log(WLR_INFO, "ztMETRO %s %s, wlroots %s", ZTMETRO_VERSION, ZTMETRO_COMMIT, WLR_VERSION_STR);
	publish_version();
	/* children are reaped by the kernel; nothing here waits for them */
	signal(SIGCHLD, SIG_IGN);

	struct zt_server server = {0};
	server.main_ms = now_ms();
	server.tree_fd = -1;
	server.nav_pressed = -1;
	server.hwkey_held = -1;
	if (hardware_nav_keys()) {
		nav_h = 0;	/* until the config says otherwise */
		wlr_log(WLR_INFO, "nav: the phone has its own keys; no nav bar");
	}
	server.osk_pressed = -1;
	server.ctl_fd = -1;
    server.auth_fd = -1;
	server.tapped = -1;
	server.tapped_item = -1;
	server.edit = -1;
	server.menu_item = -1;
	server.osk_box_bottom = -1;
	server.app_alpha = 1.0f;
	server.lock_enabled = true;
	server.key_sound_fd = -1;
	server.pc_fd = server.pc_status_fd = -1;
	server.pc_pressed = -1;
	server.volume = 24;
	server.volume_y = -(VOLUME_H + MEDIA_H + OUTPUT_H);
	server.toast_y = 0.0f;
	server.dialog_h = 240;
	server.dialog_y = -240.0f;
	server.drop_card = -1;
	server.battery_level = -1;
	server.lock_status_ink = -1;	/* computed from the wallpaper when it loads */
	server.shade_brightness = 50;	/* until the config says what it was left at */
	server.tint[0] = server.tint[1] = server.tint[2] = 1.0f;
	/* upright: the view frame is the output itself */
	server.orient = 0;
	server.orient_sensor = -1;
	server.orient_forced = -1;
	server.rot_told = -1;
	server.rot_prep_fd = -1;
	server.cf_drop_card = -1;
	server.alpha_mul = 1.0f;
	server.lf_src_kind = -1;
	server.cf_w = CF_RAIL_W;
	server.cf_w_flow = CF_SPLIT_DEFAULT;
	server.cf_w_rail = CF_RAIL_W;
	server.cf_divider_theme = -1;
	frame_set(&server);
	server.shade_wifi = wifi_up();
	server.shade_pressed = -1;
	server.note_swipe_idx = -1;
	server.uevent_fd = -1;
	for (int i = 0; i < 8; i++) {
		server.shade_press[i] = 1.0f;
	}
	load_config(&server);
	/* The style, once for the whole session: ztmetro-session exports it from
	 * the config as ZTRF_SHELL_STYLE; every app started from here inherits it.
	 * The two styles never meet: changing it starts the session again. */
	const char *style = getenv("ZTRF_SHELL_STYLE");
	server.style = style ? (strcmp(style, "dotmatrix") == 0 ? STYLE_DOTMATRIX : STYLE_METRO) : server.style_config;
	setenv("ZTRF_SHELL_STYLE", server.style == STYLE_DOTMATRIX ? "dotmatrix" : "metro", 1);
	wlr_log(WLR_INFO, "ztRetrofit: the %s style", server.style == STYLE_DOTMATRIX ? "DotMatrix" : "Metro");
	const char *scale = getenv("ZTMETRO_SCALE");
	if (scale) {
		server.scale = strtof(scale, NULL);
	}
	if (argc == 3 && strcmp(argv[1], "--render") == 0) {
		return render_to_files(&server, argv[2]);
	}
	if (server.scale > 0.0f && server.scale < 1.0f) {
		server.scale = 1.0f;
	}

	/* Panfrost compresses textures that sit unchanged (AFBC) and on the
	 * Mali-G72 writes some blocks wrong: a tile came out as streaks. Our own
	 * textures are small and few, so the compositor goes without; the variable
	 * is taken back before any app is started, so apps keep their own setting. */
	const char *pan_debug = getenv("PAN_MESA_DEBUG");
	char *pan_debug_saved = pan_debug ? strdup(pan_debug) : NULL;
	/* Linear too: wlroots copies every software-drawn app frame (foot, our
	 * own apps) into a texture, and into Panfrost's tiled layout that copy is
	 * a CPU swizzle of the whole buffer, 130 ms for a terminal's first frames.
	 * Linear it is a plain copy, and the GPU barely notices on our few quads. */
	setenv("PAN_MESA_DEBUG", "noafbc,linear", true);

	server.wl_display = wl_display_create();
	server.loop = wl_display_get_event_loop(server.wl_display);
	server.backend = wlr_backend_autocreate(server.loop, NULL);
	if (server.backend) {
		int drm_fd = wlr_backend_get_drm_fd(server.backend);
		drmVersion *version = drm_fd >= 0 ? drmGetVersion(drm_fd) : NULL;
		/* drivers known to wait on implicit fences before scanout; the S9's
		 * DECON is not among them and keeps the glFinish */
		server.implicit_sync = version && version->name && !strcmp(version->name, "msm") &&
			!getenv("ZTMETRO_FINISH");	/* to measure the GPU's time per frame */
		wlr_log(WLR_INFO, "display driver %s: frames %s", version && version->name ? version->name : "?",
			server.implicit_sync ? "flushed (implicit sync)" : "finished before they are shown");
		if (version) drmFreeVersion(version);
	}
	if (!server.backend) {
		wlr_log(WLR_ERROR, "failed to create the backend");
		return 1;
	}
	/* Nested mode is asked for, and checked against what wlroots opened: a
	 * window without the ask would act on the desktop's own Wi-Fi, volume and
	 * power, so it does not start; the ask on a screen of its own (a phone) is
	 * ignored, so the phone keeps its hardware. */
	bool window = false;
	if (wlr_backend_is_multi(server.backend)) {
		wlr_multi_for_each_backend(server.backend, backend_is_window, &window);
	} else {
		backend_is_window(server.backend, &window);
	}
	const char *nested = getenv("ZTMETRO_NESTED");
	bool asked = nested && strcmp(nested, "1") == 0;
	if (window && !asked) {
		wlr_log(WLR_ERROR, "nested: in a window on another desktop without ZTMETRO_NESTED=1; "
			"start it with scripts/dev/run-nested.sh");
		wlr_backend_destroy(server.backend);
		return 1;
	}
	if (asked && !window) {
		wlr_log(WLR_ERROR, "nested: ZTMETRO_NESTED=1 on a screen of its own, ignored");
	}
	g_nested = window;
	if (g_nested) {
		wlr_log(WLR_INFO, "nested: in a window, hardware and system actions off");
	}
	backlight_init(&server);
	/* (load_config ran before the loop) */
	if (bl.mode == BL_TABLE) {
		ramp_snap(server.shade_brightness);
	} else {
		backlight_set(server.shade_brightness);
	}
	server.renderer = wlr_renderer_autocreate(server.backend);
	if (!server.renderer) {
		wlr_log(WLR_ERROR, "failed to create the renderer");
		return 1;
	}
	wlr_renderer_init_wl_display(server.renderer, server.wl_display);
	server.allocator = wlr_allocator_autocreate(server.backend, server.renderer);
	if (!server.allocator) {
		wlr_log(WLR_ERROR, "failed to create the allocator");
		return 1;
	}

	struct wlr_compositor *compositor =
		wlr_compositor_create(server.wl_display, 5, server.renderer);
	server.new_surface.notify = server_new_surface;
	wl_signal_add(&compositor->events.new_surface, &server.new_surface);
	wlr_fractional_scale_manager_v1_create(server.wl_display, 1);
	wlr_subcompositor_create(server.wl_display);
	wlr_data_device_manager_create(server.wl_display);
	wlr_viewporter_create(server.wl_display);

	server.output_layout = wlr_output_layout_create(server.wl_display);
	/* (load_tiles: in server_new_output, after the first frame) */
	haptics_init(&server);

	wl_list_init(&server.toplevels);
	wl_list_init(&server.decorations);
	wl_list_init(&server.text_inputs);
	wl_list_init(&server.keyboards);

	server.seat = wlr_seat_create(server.wl_display, "seat0");
	wlr_seat_set_capabilities(server.seat,
		WL_SEAT_CAPABILITY_TOUCH | WL_SEAT_CAPABILITY_KEYBOARD);
	wlr_keyboard_init(&server.vkbd, &vkbd_impl, "ztmetro-osk");
	set_default_keymap(&server.vkbd);
    {
        char map[8192];
        size_t used = snprintf(map, sizeof(map),
            "xkb_keymap { xkb_keycodes { include \"evdev+aliases(qwerty)\" }; "
            "xkb_types { include \"complete\" }; xkb_compatibility { include \"complete\" }; "
            "xkb_symbols { include \"pc+us+inet(evdev)\" ");
        for (int i = 0; i < 24; i++) {
            const char *name = xkb_keymap_key_get_name(server.vkbd.keymap, KEY_F13 + i + 8);
            if (name) used += snprintf(map + used, sizeof(map) - used,
                "key <%s> { [ U%04X ] }; ", name, OSK_EMOJI_CODES[i]);
        }
        snprintf(map + used, sizeof(map) - used, "}; };");
        struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        struct xkb_keymap *emoji_map = xkb_keymap_new_from_string(ctx, map,
            XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
        if (emoji_map) { wlr_keyboard_set_keymap(&server.vkbd, emoji_map); xkb_keymap_unref(emoji_map); }
        xkb_context_unref(ctx);
    }
	wlr_keyboard_set_repeat_info(&server.vkbd, 0, 0);
	wlr_seat_set_keyboard(server.seat, &server.vkbd);

	server.long_press_timer = wl_event_loop_add_timer(server.loop, long_press_fired, &server);
	server.hwkey_timer = wl_event_loop_add_timer(server.loop, hwkey_held_fired, &server);
	server.press_timer = wl_event_loop_add_timer(server.loop, press_fired, &server);
	server.key_repeat_timer = wl_event_loop_add_timer(server.loop, key_repeat_fired, &server);
	server.repeat_index = -1;
	server.idle_timer = wl_event_loop_add_timer(server.loop, idle_fired, &server);
	uevent_init(&server);
	wl_event_loop_add_signal(server.loop, SIGHUP, reload, &server);
	server.launch_timer = wl_event_loop_add_timer(server.loop, launch_timed_out, &server);
	server.volume_timer = wl_event_loop_add_timer(server.loop, volume_hide, &server);
	server.volume_repeat_timer = wl_event_loop_add_timer(server.loop, volume_repeat, &server);
	server.volume_pip_timer = wl_event_loop_add_timer(server.loop, volume_pip, &server);
	server.peek_timer = wl_event_loop_add_timer(server.loop, peek_timed_out, &server);
	server.live_fd = -1;
	live_watch_start(&server);
	server.net_timer = wl_event_loop_add_timer(server.loop, net_tick, &server);
	wl_event_source_timer_update(server.net_timer, 3000);
	server.st_plug = 1.0f;
	server.charging = on_charger();
	server.toast_timer = wl_event_loop_add_timer(server.loop, toast_hide, &server);
	server.pc_verify_timer = wl_event_loop_add_timer(server.loop, pc_verify_late, &server);
	server.pc_status_timer = wl_event_loop_add_timer(server.loop, pc_status_late, &server);
	server.pc_tick_timer = wl_event_loop_add_timer(server.loop, pc_tick, &server);
	server.home_flip_timer = wl_event_loop_add_timer(server.loop, home_flip_fired, &server);
	server.signal_sweep_timer = wl_event_loop_add_timer(server.loop, signal_sweep_fired, &server);
	server.bars_step_timer = wl_event_loop_add_timer(server.loop, bars_step_fired, &server);
	server.home_flip_tile = -1;
	modem_read(&server);
	server.idle_notifier = wlr_idle_notifier_v1_create(server.wl_display);

	server.new_output.notify = server_new_output;
	wl_signal_add(&server.backend->events.new_output, &server.new_output);

	server.xdg_shell = wlr_xdg_shell_create(server.wl_display, 3);
	server.new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server.xdg_shell->events.new_toplevel, &server.new_xdg_toplevel);
	server.new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server.xdg_shell->events.new_popup, &server.new_xdg_popup);
	server.deco_mgr = wlr_xdg_decoration_manager_v1_create(server.wl_display);
	server.new_decoration.notify = server_new_decoration;
	wl_signal_add(&server.deco_mgr->events.new_toplevel_decoration, &server.new_decoration);
	/* screenshots (grim): how the shell's look is checked on the phone */
	wlr_screencopy_manager_v1_create(server.wl_display);
	wlr_xdg_output_manager_v1_create(server.wl_display, server.output_layout);
	server.text_input_mgr = wlr_text_input_manager_v3_create(server.wl_display);
	server.new_text_input.notify = server_new_text_input;
	wl_signal_add(&server.text_input_mgr->events.new_text_input, &server.new_text_input);

	server.new_input.notify = server_new_input;
	wl_signal_add(&server.backend->events.new_input, &server.new_input);
	server.request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server.seat->events.request_set_selection, &server.request_set_selection);

	const char *socket = wl_display_add_socket_auto(server.wl_display);
	if (!socket) {
		wlr_backend_destroy(server.backend);
		return 1;
	}
	if (!wlr_backend_start(server.backend)) {
		wlr_backend_destroy(server.backend);
		wl_display_destroy(server.wl_display);
		return 1;
	}

	if (pan_debug_saved) {
		setenv("PAN_MESA_DEBUG", pan_debug_saved, true);
		free(pan_debug_saved);
	} else {
		unsetenv("PAN_MESA_DEBUG");
	}
	setenv("WAYLAND_DISPLAY", socket, true);
	setenv("XDG_SESSION_TYPE", "wayland", true);
	setenv("XDG_CURRENT_DESKTOP", "ztMETRO", true);
	setenv("QT_QPA_PLATFORM", "wayland", false);
	setenv("GDK_BACKEND", "wayland", false);
	setenv("MOZ_ENABLE_WAYLAND", "1", false);
	/* greetd starts us with no locale, which is plain ASCII: btop refuses to
	 * run at all then, and foot and others fall back with a warning */
	const char *lang = getenv("LANG");
	if (!lang || !lang[0] || strcmp(lang, "C") == 0 || strcmp(lang, "POSIX") == 0) {
		setenv("LANG", "C.UTF-8", true);
	}

    setenv("SUDO_ASKPASS", "/usr/local/bin/ztos-askpass", 1);
	ctl_init(&server);
    auth_init(&server);
    run_detached("ztos-polkit-agent", NULL, NULL, NULL);
	run_detached("/usr/local/bin/ztos-sounds", NULL, NULL, NULL);
	{
		char percent[16];
		snprintf(percent, sizeof(percent), "%d%%", server.volume * 100 / VOLUME_MAX);
		run_detached("wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", percent);
	}
	{
		/* zrnperfd puts the shell first in line for the CPU (see there) */
		char line[32];
		snprintf(line, sizeof(line), "shell %d\n", getpid());
		perf_tell(line);
		/* and that the screen is on: the shell before this one, going away,
		 * said off, and zrnperfd (and sensord's auto brightness after it)
		 * would believe that until the next time the screen changes */
		perf_tell("screen on\n");
	}
	server.clock_timer = wl_event_loop_add_timer(server.loop, clock_tick, &server);
	clock_tick(&server);

	{
		/* the logo plays at the first unlock after a boot, not after a shell restart */
		char marker[256];
		server.boot_logo_done = access(runtime_file(marker, sizeof(marker), "ztmetro-logo-unlocked"), F_OK) == 0;
	}
	wlr_log(WLR_INFO, "ztMETRO on WAYLAND_DISPLAY=%s, %d tiles", socket, server.n_tiles);
	/* the idle daemon, if there is one: it sleeps until we tell it something */
	run_detached("sh", "-c", "command -v hypridle >/dev/null && exec hypridle", NULL);
	/* and the one that keeps the list of applications (see apps/ztapps.c) */
	run_detached("ztapps", NULL, NULL, NULL);
	/* notifications from programs, media, push: one of it, which outlives a
	 * restart of the shell */
	/* ztnotifyd outlives the shell: one still running is told to send what it
	 * knows again (the tile signals are in the old shell's memory) */
	run_detached("sh", "-c", "if pgrep -x ztnotifyd >/dev/null; then pkill -USR1 -x ztnotifyd; else exec ztnotifyd; fi", NULL);
	run_detached("sh", "-c", "pgrep -x ztos-bt-state >/dev/null || exec /usr/local/bin/ztos-bt-state", NULL);
	/* whether Bluetooth is on, for its quick action (bluetoothd keeps it
	 * across restarts) */
	FILE *bt = popen("timeout 2 bluetoothctl show 2>/dev/null", "r");
	if (bt) {
		char line[128];
		while (fgets(line, sizeof(line), bt)) {
			if (strstr(line, "Powered: yes")) {
				server.shade_bt = true;
			}
		}
		pclose(bt);
	}
	wl_display_run(server.wl_display);

	wl_display_destroy_clients(server.wl_display);
	wlr_allocator_destroy(server.allocator);
	wlr_renderer_destroy(server.renderer);
	wlr_backend_destroy(server.backend);
	wl_display_destroy(server.wl_display);
	return 0;
}
