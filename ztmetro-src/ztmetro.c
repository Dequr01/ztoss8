#include "ztmetro_internal.h"
#include "zt_perf.h"

/* Every wl_surface: told which output it is on, and watched for commits. */
struct zt_surface {
	struct zt_server *server;
	struct wlr_surface *surface;
	struct wl_listener commit, destroy;
};

void auth_init(struct zt_server *server);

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
		if (server->perf_enabled) zt_perf_frame_begin(server, output->wlr_output->refresh);
		render_frame(server);
		if (server->perf_enabled) zt_perf_frame_end(server);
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
	if (output->server->perf_enabled && e->presented && e->when.tv_sec)
		zt_perf_present(output->server, e->when.tv_sec * 1e3 + e->when.tv_nsec / 1e6);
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
	server->locked = server->lock_enabled;
	server->lock_state = server->lock_enabled ? LOCK_SNAP_DOWN : LOCK_UNLOCKING;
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
	draw_volume(server);	/* warm: its fonts and icons are cold; the first HUD or turn took ~115 ms on the S8 */

	osk_layout(server);
	activity(server);
	rot_tell_sensor(server);	/* `rotation on` to ztoscsf-sensord, if it is on and unlocked */

	/* Start sensor hub test timer */
	server->boot_check_count = 0;
	server->boot_skip_sensorhub = false;
	server->boot_wait_started_ms = now_ms();
	server->boot_check_timer = wl_event_loop_add_timer(server->loop, boot_check_sensorhub, server);
	wl_event_source_timer_update(server->boot_check_timer, ZT_TIMER_BOOT_POLL_MS);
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
	draw_volume(server);	/* warm: its fonts and icons are cold; the first HUD or turn took ~115 ms on the S8 */
	const char *lsdir = getenv("ZTMETRO_LOCK_STATES_DIR");
	if (lsdir && lsdir[0]) {
		const char *prev_dir = g_dump_dir;
		g_dump_dir = lsdir;
		server->pc_required = true;
		server->pc_length = 4;
		server->pc_typed[0] = 0;
		server->pc_note[0] = 0;
		server->pc_pressed = -1;
		g_dump_name = "raw-pc";
		draw_pc(server);
		g_dump_name = "raw-lock";
		draw_lock(server);
		g_dump_dir = prev_dir;
	}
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
	zt_perf_init(&server);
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
	wl_event_source_timer_update(server.net_timer, ZT_TIMER_NET_BOOT_MS);
	server.st_plug = 1.0f;
	server.charging = on_charger();
	server.toast_timer = wl_event_loop_add_timer(server.loop, toast_hide, &server);
	server.pc_verify_timer = wl_event_loop_add_timer(server.loop, pc_verify_late, &server);
	server.pc_status_timer = wl_event_loop_add_timer(server.loop, pc_status_late, &server);
	server.pc_tick_timer = wl_event_loop_add_timer(server.loop, pc_tick, &server);
	server.pc_idle_timer = wl_event_loop_add_timer(server.loop, lock_pc_idle_fired, &server);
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
