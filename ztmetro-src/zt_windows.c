#include "ztmetro_internal.h"
#include "zt_perf.h"
#include "background-apps.h"
#include "zt_windows.h"

/* ---- which app is in front, and how much room it gets -------------------- */

static bool is_terminal(struct zt_toplevel *toplevel);
double app_height(struct zt_server *server) {
	bool make_room = server->osk_visible && server->shown &&
		(is_terminal(server->shown) || server->shown->android_runtime);
	return area_h(server) - (make_room ? server->osk_h : 0);	/* (the view's apps' area) */
}

/* How far the app goes up while the keyboard is over it: enough for the box
 * being typed into to end above the keyboard, and no more. */
void osk_lift(struct zt_server *server) {
	float lift = 0;
	if (server->osk_visible && server->shown && !is_terminal(server->shown) &&
			!server->shown->android_runtime && server->osk_box_bottom >= 0 && !server->osk_app_resizes) {
		double keyboard_top = osk_top(server);
		double box = area_y(server) + server->osk_box_bottom + 10;
		lift = box > keyboard_top ? (float)(box - keyboard_top) : 0;
		if (lift > server->osk_h) {
			lift = server->osk_h;
		}
	}
	animate(server, &server->app_lift, lift, OSK_MS, 0, false);
}

/* Some apps will not go as narrow as the screen (a browser stops at 450
 * points or so). Such a window is shown smaller, so that all of it is there. */
double app_fit(struct zt_server *server, struct zt_toplevel *toplevel) {
	int w = toplevel->xdg_toplevel->base->geometry.width;
	return w > area_w(server) ? (double)area_w(server) / w : 1.0;
}

/* Ask an app for the room it has. Shown smaller, it has to be taller by as
 * much to reach the bottom. */
/* The orientation a window is laid out for: the screen's, unless it is
 * upright only (app_turns). */
static int app_orient(struct zt_server *server, struct zt_toplevel *toplevel) {
	return server->orient != 0 && !app_turns(toplevel) ? 0 : server->orient;
}

void app_configure(struct zt_server *server, struct zt_toplevel *toplevel) {
	int o = app_orient(server, toplevel);
	if (toplevel != server->shown && o != toplevel->conf_orient && toplevel->sent_w > 0) {
		/* a window not in front keeps the orientation it was laid out
		 * for until it comes forward (show_toplevel asks again then) */
		return;
	}
	double room;
	int w;
	if (o == server->orient) {
		room = toplevel == server->shown ? app_height(server) : area_h(server);
		w = area_w(server);		/* (the view's apps' area: wider when turned) */
	} else {
		/* upright only, the screen turned: the upright area */
		room = server->height - STATUS_H - NAV_H;
		w = server->width;
	}
	int gw = toplevel->xdg_toplevel->base->geometry.width;
	int h = (int)(room / (gw > w ? (double)w / gw : 1.0));	/* (as app_fit) */
	if ((h != toplevel->sent_h || w != toplevel->sent_w) &&
			toplevel->xdg_toplevel->base->initialized) {
		toplevel->sent_h = h;
		toplevel->sent_w = w;
		uint32_t serial = wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, w, h);
		if (o != toplevel->conf_orient) {
			/* turned: shown fitted until it has drawn at this size */
			toplevel->size_serial = serial;
			toplevel->rot_pending = true;
			toplevel->rot_sent_ms = now_ms();
		}
		toplevel->conf_orient = o;
	}
}

/* How much smaller the app in front is shown, and how far right (its area's
 * points). As app_fit; and while it has not yet drawn at the size it was
 * turned to (or is upright only on a turned screen), fitted whole into the
 * area and centred across it, so that nothing of it jumps or hangs out. */
double app_draw_fit(struct zt_server *server, struct zt_toplevel *toplevel, double *dx) {
	double fit = app_fit(server, toplevel);
	*dx = 0;
	if (toplevel->rot_pending || toplevel->conf_orient != server->orient) {
		struct wlr_box *g = &toplevel->xdg_toplevel->base->geometry;
		if (g->width > 0 && g->height > 0) {
			double f = fmin((double)area_w(server) / g->width, (double)area_h(server) / g->height);
			fit = f < fit ? f : fit;
			*dx = (area_w(server) - g->width * fit) / 2;
		}
	}
	return fit;
}

void osk_show(struct zt_server *server, bool visible) {
	if (visible && server->width == 0) {
		return;
	}
	if (visible != server->osk_visible) {
		wlr_log(WLR_INFO, "keyboard %s%s", visible ? "shown" : "hidden",
			visible && server->osk_terminal ? " (terminal row)" : "");
	}
    if (server->osk_cursor_touch) {
        server->osk_cursor_touch->role = ROLE_NONE;
        server->osk_cursor_touch = NULL;
    }
    server->osk_trackpad = false;
	server->osk_visible = visible;
	server->osk_pressed = -1;
	if (server->width > 0) {
		draw_nav(server);	/* the search button shows the keyboard while it is up */
	}
	if (visible) {
		osk_layout(server);
		draw_osk(server);
	} else {
		server->osk_shift = server->osk_ctrl = server->osk_alt = false;
		server->osk_symbols = false;
		server->osk_emoji = false;
		server->key_prefix[0] = 0;
		osk_publish(server);
	}
	animate(server, &server->osk_slide, visible ? 1.0f : 0.0f, OSK_MS, 0, false);
	if (!visible) {
		server->osk_box_bottom = -1;
		server->osk_app_resizes = false;
	}
	/* the keyboard over the app, the app lifted if it must be (a terminal is
	 * given the room instead) */
	if (server->shown) {
		app_configure(server, server->shown);
	}
	osk_lift(server);
}

static bool is_terminal(struct zt_toplevel *toplevel) {
	static const char *ids[] = { "foot", "kgx", "konsole", "console", "terminal",
		"alacritty", "kitty", NULL };
	const char *app_id = toplevel->xdg_toplevel->app_id;
	for (int i = 0; app_id && ids[i]; i++) {
		if (strcasestr(app_id, ids[i])) {
			return true;
		}
	}
	return false;
}

void text_inputs_focus(struct zt_server *server, struct wlr_surface *surface) {
	server->key_prefix[0] = 0;
	struct zt_text_input *ti;
	wl_list_for_each(ti, &server->text_inputs, link) {
		if (ti->input->focused_surface && ti->input->focused_surface != surface) {
			wlr_text_input_v3_send_leave(ti->input);
		}
		if (surface && !ti->input->focused_surface && wl_resource_get_client(
				ti->input->resource) == wl_resource_get_client(surface->resource)) {
			wlr_text_input_v3_send_enter(ti->input, surface);
		}
	}
}

const char *app_name(struct zt_toplevel *toplevel) {
	return toplevel->xdg_toplevel->app_id ? toplevel->xdg_toplevel->app_id : "?";
}

/* Resolve desktop selections through the launch command retained on a window.
 * app_id alone is insufficient for native apps with a different desktop ID. */
static const char *background_id(struct zt_toplevel *toplevel) {
    const char *id = app_name(toplevel);
    if (bg_contains(id)) return id;
    struct zt_server *server = toplevel->server;
    for (int i = 0; i < server->n_items; i++) {
        struct app_item *item = &server->items[i];
        if (!item->header && item->desktop_path[0] &&
                !strcmp(item->command, toplevel->launch_command)) {
            if (bg_contains(item->desktop_path)) return item->desktop_path;
        }
    }
    return id;
}

bool background_app(struct zt_toplevel *toplevel) {
    bg_reload();
    return bg_contains(background_id(toplevel));
}

/* Start swings away round the left edge (out) or back into place. */
/* How long Start takes to leave: the rows on screen one after another, the
 * left tile after the right, the last tile's own time, then the tapped tile
 * waiting and going. */
/* How many rows of medium tiles what is on the screen spans, top to bottom,
 * and where its bottom is (in Start's own coordinates, and in the list's):
 * the turnstile counts its rows up from there, not from the bottom of the
 * screen, so that with few tiles nothing waits for rows that are not there. */
static float start_rows(struct zt_server *server) {
	float pitch = 2.0f * (float)server->width / (float)(server->units > 0 ? server->units : 6);
	double visible = area_h(server), top = 1e9, bottom = -1e9;	/* (the apps' area of the view) */
	if (server->page <= 0.5f && start_land(server)) {
		/* landscape Start: the tiles across the screen, their rows counted
		 * up from the lowest of them (the block is a screen tall) */
		double across = land_start_w(server);
		for (int i = 0; i < server->n_tiles; i++) {
			struct tile *t = &server->tiles[i];
			if (t->x + t->w > server->scroll && t->x < server->scroll + across) {
				top = fmin(top, t->y);
				bottom = fmax(bottom, t->y + t->h);
			}
		}
		server->turn_bottom = bottom > top ? bottom : visible;
	} else if (server->page > 0.5f) {
		for (int i = 0; i < server->n_items; i++) {
			struct app_item *it = &server->items[i];
			if (!it->hidden && it->y + LIST_ICON > server->list_scroll &&
					it->y < server->list_scroll + visible) {
				top = fmin(top, it->y);
				bottom = fmax(bottom, it->y + LIST_ICON);
			}
		}
		server->list_turn_bottom = bottom > top ? bottom : server->list_scroll + visible;
	} else {
		for (int i = 0; i < server->n_tiles; i++) {
			struct tile *t = &server->tiles[i];
			if (t->y + t->h > server->scroll && t->y < server->scroll + visible) {
				top = fmin(top, t->y);
				bottom = fmax(bottom, t->y + t->h);
			}
		}
		server->turn_bottom = bottom > top ? bottom : server->scroll + visible;
	}
	float calc = bottom > top ? (float)((bottom - top) / pitch) : (float)(visible / pitch);
	return fmaxf(calc, (float)(visible / pitch) + 1.0f);
}

float start_out_ms(struct zt_server *server) {
	float rows = start_rows(server);
	return TILE_ROW_MS * (rows > 1 ? rows - 1 : 0) + TILE_LEFT_MS + TILE_OUT_LIFE_MS +
		TILE_TAPPED_WAIT_MS + TILE_TAPPED_LIFE_MS;
}

void start_turn(struct zt_server *server, bool away, uint32_t delay) {
	if (!away && !server->start_back) {
		server->turn_seed = (uint32_t)rand();
		for (int i = 0; i < server->n_tiles; i++) {
			struct tile *t = &server->tiles[i];
			t->jit_start = (float)rand() / RAND_MAX * 2 - 1;
			t->jit_speed = (float)rand() / RAND_MAX * 2 - 1;
			t->jit_travel = (float)rand() / RAND_MAX * 2 - 1;
		}
	}
	server->start_back = !away;
	server->out_ms = start_out_ms(server);
	if (!away) {
		/* long enough for the top row's left tile, the last one */
		/* the launch's schedule without the tapped tile's own slot at its
		 * end: coming back, that tile is one of the others */
		server->return_ms = server->out_ms - TILE_TAPPED_WAIT_MS - TILE_TAPPED_LIFE_MS;
	}
	animate(server, &server->start_t, away ? 1.0f : 0.0f,
		(uint32_t)(away ? server->out_ms : server->return_ms), delay, true);	/* animate() stretches it */
}

// moved to zt_notifications.h
pid_t toplevel_pid(struct zt_toplevel *toplevel);

/* In a child about to become something else: none of the shell's own place
 * in line for the CPU (zrnperfd raises it) goes with it. Lowering one's own
 * priority is always allowed. */
void child_priority(void) {
	struct {
		uint32_t size, policy;
		uint64_t flags;
		int32_t nice;
		uint32_t priority;
		uint64_t runtime, deadline, period;
		uint32_t util_min, util_max;
	} attr = { .size = sizeof(attr), .flags = 0x20 /* the least utilisation */ };
	syscall(SYS_sched_setattr, 0, &attr, 0);
	setpriority(PRIO_PROCESS, 0, 0);
}

/* zrnperfd's tickle pauses apps that are not in front: tell it which one is. */
void perf_focus(struct zt_toplevel *toplevel) {
	char line[512], id[256];
	bg_normalize(toplevel ? background_id(toplevel) : "-", id);
	for (char *c = id; *c; c++) {
		if (*c == ' ' || *c == '\n') {
			*c = '_';
		}
	}
	snprintf(line, sizeof(line), "focus %d %s\n", toplevel ? toplevel_pid(toplevel) : 0, id);
	perf_tell(line);
}

/* Acknowledge only the package actually visible in the compositor. */
/* An Android window that needs Android awake while it is in front: an app
 * ("waydroid.<package>") or Waydroid's full UI ("Waydroid", the Waydroid
 * tile). The full UI used to count as a plain window, so opening it put
 * Android's display to sleep and froze it, and it never came up. */
bool waydroid_window(const char *app_id) {
	return app_id && (!strncmp(app_id, "waydroid.", 9) || !strcmp(app_id, "Waydroid"));
}

void waydroid_visible(const char *runtime_app_id) {
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (runtime) {
		char path[512];
		snprintf(path, sizeof(path), "%s/ztos-waydroid-visible", runtime);
		FILE *ack = fopen(path, "w");
		if (ack) { fprintf(ack, "%s\n", runtime_app_id + 9); fclose(ack); }
	}
}

/* When Android was last woken for one of its windows in front. Its display
 * is asleep while none is (ztos-waydroid-power), so that a hidden app is
 * stopped and does not act as seen: a chat left open marks no messages read. */
static uint32_t waydroid_woke_ms;
static bool waydroid_rewaking;	/* waiting for the app in front to come back (waydroid_rewake) */

/* Publish policy before spawning: delayed children must apply the latest focus,
 * rather than replay an old thaw after Home or screen-off has frozen Android. */
void waydroid_power_request(const char *state) {
	static char last[16];
	if (!strcmp(state, "active") && strcmp(last, "active")) waydroid_woke_ms = now_ms() | 1;
	snprintf(last, sizeof(last), "%s", state);
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (!runtime) return;
	char path[512], temporary[520];
	snprintf(path, sizeof(path), "%s/ztos-waydroid-power-state", runtime);
	snprintf(temporary, sizeof(temporary), "%s.new", path);
	FILE *out = fopen(temporary, "w");
	if (out) {
		fprintf(out, "%s\n", state);
		fclose(out);
		if (rename(temporary, path) != 0) unlink(temporary);
	}
}

void show_toplevel(struct zt_server *server, struct zt_toplevel *toplevel) {
    bg_reload();
    if (toplevel) toplevel->background_hidden = false;
	struct zt_toplevel *t, *previous = server->shown;
	/* the phone coming to the front: what it covers is its call's backdrop */
	if (toplevel && toplevel != previous && toplevel->xdg_toplevel->app_id &&
			!strcmp(toplevel->xdg_toplevel->app_id, "ztphone")) {
		server->call_behind = previous;
	}
	wl_list_for_each(t, &server->toplevels, link) {
		if (t->mapped) {
			wlr_xdg_toplevel_set_activated(t->xdg_toplevel, t == toplevel);
		}
	}
	wl_event_source_timer_update(server->launch_timer, 0);
	server->shown = toplevel;
	waydroid_rewaking = false;
	const char *runtime_app_id = toplevel && toplevel->xdg_toplevel ?
		toplevel->xdg_toplevel->app_id : NULL;
	if (server->perf_enabled && toplevel && runtime_app_id)
		zt_perf_launch_first_frame(server, runtime_app_id);
	bool demoloop = demoloop_active();
	if (waydroid_window(runtime_app_id)) {
		/* in front only where it is seen: not under the lock screen or with
		 * the screen off (screen_set and unlocking wake Android then) */
		waydroid_power_request(!server->screen_on ? "screen-off" : server->locked ? "idle" : "active");
		run_detached("ztos-waydroid-power", "sync", NULL, NULL);
		if (runtime_app_id[8] == '.')
			waydroid_visible(runtime_app_id);
	} else {
		waydroid_power_request(demoloop ? "active" : "idle");
		run_detached("ztos-waydroid-power", "sync", NULL, NULL);
	}
	server->pending_command[0] = 0;
	server->pending_pid = 0;
    server->android_compiling = false;
	if (toplevel != previous) {
		perf_focus(toplevel);
	}
	if (toplevel && server->call_over_lock && toplevel->xdg_toplevel->app_id &&
			!strcmp(toplevel->xdg_toplevel->app_id, "ztphone") && !retro_on(server)) {
		/* A call: Start (or the app) stays where it is, under the call's
		 * backdrop, and the call's window is shown flat over it: its panels
		 * flip in by themselves (the owner, 2026-11-21: not Start's
		 * turnstile, and no tiles flying back after) */
		wlr_log(WLR_INFO, "showing the call over what it covers");
		wl_list_remove(&toplevel->link);
		wl_list_insert(&server->toplevels, &toplevel->link);
		struct wlr_surface *surface = toplevel->xdg_toplevel->base->surface;
		wlr_seat_set_keyboard(server->seat, &server->vkbd);
		wlr_seat_keyboard_notify_enter(server->seat, surface, NULL, 0, &server->vkbd.modifiers);
		text_inputs_focus(server, surface);
		server->leaving = NULL;
		server->loading_since = 0;
		snap(server, &server->app_angle, 0.0f);
		snap(server, &server->app_alpha, 1.0f);
		toplevel->introduced = true;
		if (toplevel != previous) {
			motion_lease(now_ms() + 700);	/* (its panels' flip in) */
		}
		app_configure(server, toplevel);
		draw_status(server);	/* (the status row's call look, in the same frame) */
		damage(server);
		return;
	}
	if (!toplevel) {
        server->pending_command[0] = 0;
        server->pending_pid = 0;
    server->android_compiling = false;
        server->loading_since = 0;
		wlr_log(WLR_INFO, "showing Start");
		wlr_seat_keyboard_notify_clear_focus(server->seat);
		text_inputs_focus(server, NULL);
		osk_show(server, false);
		if (server->searching) {
			/* back from an app found by searching: the whole list again */
			server->searching = false;
			server->search[0] = 0;
			list_relayout(server);
		}
		/* the app swings out, then the tiles swing back in */
		if (previous && previous->mapped) {
			server->leaving = previous;
			/* closing is the opening played backwards (the owner,
			 * 2026-11-21): the app swings back the way it came, over
			 * APP_IN_MS on the time-reversed curve, the launch's gap,
			 * then the tiles (start_turn, the launch's clock reversed) */
			animate_rev(server, &server->app_angle, TURN_IN_DEG, APP_IN_MS, 0);
			animate_rev(server, &server->app_alpha, 0.0f, APP_IN_MS, 0);
			start_turn(server, false, APP_IN_MS + BACK_GAP_MS);	/* animate() stretches it */
			home_flip_arm(server, previous,
				APP_IN_MS + BACK_GAP_MS + (uint32_t)server->return_ms);
		} else {
			/* it closed by itself: a moment of black, then Start */
			server->leaving = NULL;
			start_turn(server, false, BACK_GAP_MS);	/* animate() stretches it */
		}
		cf_rebuild(server, false);	/* (landscape: the cover-flow as Start comes back) */
		lf_end(server);		/* (a launch flip given up: Start is back) */
		return;
	}
	wlr_log(WLR_INFO, "showing app '%s'", app_name(toplevel));
	wl_list_remove(&toplevel->link);
	wl_list_insert(&server->toplevels, &toplevel->link);
	struct wlr_surface *surface = toplevel->xdg_toplevel->base->surface;
	wlr_seat_set_keyboard(server->seat, &server->vkbd);
	wlr_seat_keyboard_notify_enter(server->seat, surface, NULL, 0, &server->vkbd.modifiers);
	text_inputs_focus(server, surface);
	/* Start swings away if it has not already, and the app arrives */
	server->leaving = NULL;
	bool start_was_visible = server->start_t < 0.5f;
	if (anim_target(server, &server->start_t) < 0.999f) {
		start_turn(server, true, 0);
	}
	const char *app_id = toplevel->xdg_toplevel->app_id;
	if (!toplevel->introduced && app_id &&
			(strncmp(app_id, "zt", 2) == 0 || strncmp(app_id, "zrn", 3) == 0)) {
		/* Native apps turn their own rows in, on the same clock as Start's
		 * tiles turning away. The shell only uncovers the client at that time. */
		uint32_t now = now_ms(), at = server->launch_ms +
			menu_ms(server, (uint32_t)start_out_ms(server) + TURN_GAP_MS) * (server->slow_motion ? 5 : 1);
		if ((int32_t)(at - now) < 0 || at - now > 6000) {
			at = now;
		}
		server->app_angle = 0.0f;
		animate(server, &server->app_angle, 0.0f, ZT_ANIM_SNAP_MS, 0, true);
		server->app_alpha = 0.0f;
		if (strncmp(app_id, "ztos.", 5) == 0) {
			/* an SDK app: uncovered when it says it is ready ("ready ID") */
			toplevel->awaiting = true;
			toplevel->awaiting_since = now;
			wlr_log(WLR_INFO, "'%s' kept behind \"Loading...\" until it is ready", app_id);
			if (!server->loading_since) {
				server->loading_since = now;
			}
		} else {
			animate_at(server, &server->app_alpha, 1.0f, ZT_ANIM_SNAP_MS, at, true);
		}
	} else {
		/* anything else swings in whole, round the same edge */
		/* after what is left of Start's exit and the launch's gap, a
		 * window already open (reopened from a tile, the list, a toast)
		 * exactly as a new one: it was shown at once, before the tiles
		 * had flown out (the owner, 2026-11-21). Hidden till then. */
		uint32_t delay = 0;
		(void)start_was_visible;
		if (server->start_t < 0.999f && anim_target(server, &server->start_t) >= 0.999f) {
			delay = (uint32_t)((1.0f - server->start_t) * server->out_ms) + TURN_GAP_MS;
		}
		server->app_angle = TURN_IN_DEG;
		server->app_alpha = 0.0f;
		animate(server, &server->app_angle, 0.0f, APP_IN_MS, delay, false);
		animate(server, &server->app_alpha, 1.0f, APP_IN_MS, delay, false);
	}
	toplevel->introduced = true;
	if (!toplevel->awaiting) {
		server->loading_since = 0;	/* (an SDK app keeps "Loading..." until it is ready) */
	}
	/* A terminal never asks for a keyboard, and is useless without one. */
	server->osk_terminal = is_terminal(toplevel);
	osk_show(server, server->osk_terminal);
	app_configure(server, toplevel);	/* (turned since it was last in front: its new size now) */
	cf_rebuild(server, false);
	if (server->lf_on) {
		lf_adopt(server);	/* it arrives as the launch flip's back face */
	}
}

pid_t toplevel_pid(struct zt_toplevel *toplevel) {
	pid_t pid = 0;
	wl_client_get_credentials(toplevel->xdg_toplevel->base->client->client, &pid, NULL, NULL);
	return pid;
}

/* Where the pid of what `command` started is kept. */
static pid_t *started_pid(struct zt_server *server, const char *command) {
	struct started *spare = NULL;
	for (int i = 0; i < MAX_STARTED; i++) {
		struct started *st = &server->started[i];
		if (st->pid > 0 && strcmp(st->command, command) == 0) {
			return &st->pid;
		}
		if (!spare && (st->pid <= 0 || kill(st->pid, 0) != 0)) {
			spare = st;
		}
	}
	spare = spare ? spare : &server->started[0];
	snprintf(spare->command, sizeof(spare->command), "%s", command);
	spare->pid = 0;
	return &spare->pid;
}

/* Start `command`, or bring what it started before to the front. Whoever
 * calls says first which tile or row was tapped: that one leaves last. */

/* A child of ours keeps nothing of the shell's open: the DRM device and its
 * buffers above all. A program started from here that outlives the shell
 * (ztnotifyd, ztos-sounds, an app) otherwise holds the old shell's scanout
 * buffers in CMA, and after a few restarts the new shell cannot allocate one
 * and the screen stays blank. */
void close_inherited(void) {
	close_range(3, ~0U, 0);
}

static void launch_core(struct zt_server *server, const char *command) {
    struct zt_toplevel *existing;
    wl_list_for_each(existing, &server->toplevels, link) {
        if (existing->mapped && !existing->waydroid_boot && existing->launch_command[0] &&
                strcmp(existing->launch_command, command) == 0) {
            server->launch_ms = now_ms();
            show_toplevel(server, existing);
            return;
        }
    }
	/* An SDK app (~/.local/share/ztos/apps/ID) is forked from the warm
	 * runtime, not from what we start: its window is not that pid's. It is
	 * known by its app_id, "ztos.ID", instead. */
	const char *sdk = strstr(command, "/.local/share/ztos/apps/"), *sys = strstr(command, "/usr/local/lib/ztos/apps/");
	const char *id = sdk ? sdk + 24 : sys ? sys + 25 : NULL;	/* (a user's app, or one ztOS came with) */
	if (id) {
		char want[200];
		snprintf(want, sizeof(want), "ztos.%.*s", (int)strcspn(id, " "), id);
		struct zt_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			const char *id = t->xdg_toplevel->app_id;
			if (t->mapped && id && strcmp(id, want) == 0) {
				server->launch_ms = now_ms();
				show_toplevel(server, t);
				return;
			}
		}
	}
	pid_t *started = started_pid(server, command);
	if (*started > 0) {
		struct zt_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			if (t->mapped && toplevel_pid(t) == *started) {
				server->launch_ms = now_ms();
				show_toplevel(server, t);
				return;
			}
		}
        if (kill(*started, 0) == 0) {
            server->launch_ms = server->loading_since = now_ms();
            server->pending_pid = *started;
            server->android_compiling = false;
            snprintf(server->pending_command, sizeof(server->pending_command), "%s", command);
            prepare_loading(server);
            start_turn(server, true, 0);
            wl_event_source_timer_update(server->launch_timer, LAUNCH_WAIT_MS);
            return; /* wait for the existing launch, without another process */
        }
	}
	if (strncmp(command, "demo:", 5) == 0) {
		/* nothing to start: Start leaves as it would, and comes back */
		start_turn(server, true, 0);
		wl_event_source_timer_update(server->launch_timer, server->slow_motion ? 3500 : 900);
		return;
	}
	/* Waydroid's full UI only gets a window while Android's display is on, and
	 * no window is in front yet to ask for that (ztos-android does it for apps) */
	if (!strcmp(command, "waydroid")) {
		waydroid_power_request("active");
		run_detached("ztos-waydroid-power", "sync", NULL, NULL);
	}
	prepare_loading(server);
	uint32_t launch_at = now_ms();
	uint32_t enter_at = launch_at +
		menu_ms(server, (uint32_t)start_out_ms(server) + TURN_GAP_MS) * (server->slow_motion ? 5 : 1);
	/* The client has its first row snapshot ready before the shell
	 * uncovers it. Both sides use this monotonic deadline unchanged.
	 * (The environment is made here, not in the child: vfork, below.) */
	char e_enter[48], e_speed[48], e_slow[32], line[300];
	snprintf(e_enter, sizeof(e_enter), "ZTMETRO_ENTER_MS=%u", enter_at);
	snprintf(e_speed, sizeof(e_speed), "ZTMETRO_MENU_SPEED=%u", server->menu_speed);
	snprintf(e_slow, sizeof(e_slow), "ZTMETRO_SLOW_MOTION=%s", server->slow_motion ? "1" : "0");
	snprintf(line, sizeof(line), "exec %s", command);	/* exec, so that the pid we remember is the app's own */
	extern char **environ;
	int n_env = 0;
	while (environ[n_env]) n_env++;
	char **envp = calloc((size_t)n_env + 4, sizeof(char *));
	int k = 0;
	for (int i = 0; envp && i < n_env; i++) {
		if (strncmp(environ[i], "ZTMETRO_ENTER_MS=", 17) && strncmp(environ[i], "ZTMETRO_MENU_SPEED=", 19) &&
				strncmp(environ[i], "ZTMETRO_SLOW_MOTION=", 20)) {
			envp[k++] = environ[i];
		}
	}
	if (envp) {
		envp[k++] = e_enter;
		envp[k++] = e_speed;
		envp[k++] = e_slow;
		envp[k] = NULL;
	}
	/* vfork, not fork: a fork copied the shell's page tables (some 200 MB)
	 * and made every page it wrote after a copy, and the launch's first
	 * frames waited 25-75 ms on it (2026-11-21). The child only makes
	 * system calls until it execs. */
	pid_t pid = envp ? vfork() : -1;
	if (pid == 0) {
		setsid();
		child_priority();
		/* we ignore SIGCHLD so our children are reaped for us; an ignored
		 * signal survives exec, and an app with it ignored cannot wait for
		 * its own children (system() and pclose() fail) */
		signal(SIGCHLD, SIG_DFL);
		int input = open("/dev/null", O_RDONLY);
		if (input >= 0) { dup2(input, STDIN_FILENO); if (input > 2) close(input); }
		close_inherited();
		execle("/bin/sh", "/bin/sh", "-c", line, (char *)NULL, envp);
		_exit(127);
	}
	free(envp);
    if (pid < 0) {
        wlr_log(WLR_ERROR, "launch: fork failed: %s", strerror(errno));
        return;
    }
	*started = pid;
    server->pending_pid = pid;
    server->android_compiling = false;
    snprintf(server->pending_command, sizeof(server->pending_command), "%s", command);
	server->launch_ms = launch_at;
	server->loading_since = server->launch_ms;
	wlr_log(WLR_INFO, "launched '%s' as %d", command, pid);
	/* turnstile: Start swings away now, the app swings in when it maps */
	start_turn(server, true, 0);
	wl_event_source_timer_update(server->launch_timer, LAUNCH_WAIT_MS);
}

/* Whether a launch from landscape Start opens with the flip: an app that
 * turns (an upright-only one turns the screen upright and opens as such) */
static bool launch_flips(struct zt_server *server, const char *command) {
	if (!start_land(server) || server->lf_on) {
		return false;
	}
	return server->shown ? app_turns(server->shown) : command_turns(command);
}

/* Every launch (a tile, a row, Hyperscan, the control pipe, the call
 * screen) goes through here: in landscape, for an app that turns, with the
 * launch flip, from what was tapped (launch_tile, launch_item: lf_src_*),
 * else from the app's own tile if it is on Start, else from the middle of the
 * apps' area (LF_NONE); its splash in the tile's colour (or the accent) with
 * its icon. */
// moved to zt_switcher.h
void launch(struct zt_server *server, const char *command) {
	int kind = server->lf_src_kind, index = server->lf_src_index;
	float src[4] = { server->lf_src[0], server->lf_src[1], server->lf_src[2], server->lf_src[3] };
	server->lf_src_kind = -1;
	if (wd_launch_blocked(server, command)) {
		damage(server);
		return;	/* (Waydroid not ready: said on the banner, see "Waydroid in the background") */
	}
	if (server->perf_enabled) zt_perf_launch_start(server, command);
	launch_core(server, command);
	if (!launch_flips(server, command) || !(server->shown || server->pending_command[0])) {
		return;
	}
	if (kind < 0) {
		int ti = tile_of(server, command);
		if (ti >= 0 && tile_on_screen(server, &server->tiles[ti])) {
			struct tile *t = &server->tiles[ti];
			kind = LF_TILE;
			index = ti;
			src[0] = (float)(t->x + land_start_x(server) - server->scroll) + t->off_x - server->page * (float)view_w(server);
			src[1] = (float)(t->y + area_y(server)) + t->off_y;
			src[2] = (float)t->w;
			src[3] = (float)t->h;
		} else {
			kind = LF_NONE;
			index = -1;
			src[0] = area_x(server) + area_w(server) / 2.0f - LAUNCH_SRC_PT / 2;
			src[1] = area_y(server) + area_h(server) / 2.0f - LAUNCH_SRC_PT / 2;
			src[2] = src[3] = LAUNCH_SRC_PT;
		}
	}
	/* the splash: the tile's colour and glyph if it has a tile, else the
	 * accent and the list's glyph */
	uint32_t color = server->accent;
	char icon[80] = "@";
	const char *label = command;
	int ti = kind == LF_TILE ? index : tile_of(server, command);
	if (ti >= 0 && ti < server->n_tiles) {
		color = server->tiles[ti].color;
		snprintf(icon, sizeof(icon), "%s", server->tiles[ti].icon);
		label = server->tiles[ti].label;
	} else {
		int j = kind == LF_ITEM ? index : -1;
		for (int k = 0; j < 0 && k < server->n_items; k++) {
			if (!server->items[k].header && !strcmp(server->items[k].command, command)) {
				j = k;
			}
		}
		if (j >= 0 && j < server->n_items) {
			snprintf(icon, sizeof(icon), "@%s", server->items[j].key);
			label = server->items[j].name;
		}
	}
	lf_begin(server, kind, index, src[0], src[1], src[2], src[3], color, icon, label, server->shown);
}

void launch_tile(struct zt_server *server, int index) {
	hap(server, HAP_TAP, HG_TILES);
	server->tapped = index;
	server->tapped_item = -1;
	struct tile *t = &server->tiles[index];
	/* (landscape: the tile flips over to the app, see "the launch flip") */
	server->lf_src_kind = LF_TILE;
	server->lf_src_index = index;
	server->lf_src[0] = (float)(t->x + land_start_x(server) - server->scroll) + t->off_x - server->page * (float)view_w(server);
	server->lf_src[1] = (float)(t->y + area_y(server)) + t->off_y;
	server->lf_src[2] = (float)t->w;
	server->lf_src[3] = (float)t->h;
	launch(server, t->command);
}

void launch_item(struct zt_server *server, int index) {
	hap(server, HAP_TAP, HG_TILES);
	server->tapped = -1;
	server->tapped_item = index;
	struct app_item *it = &server->items[index];
	/* (landscape: the row's square flips over to the app) */
	server->lf_src_kind = LF_ITEM;
	server->lf_src_index = index;
	server->lf_src[0] = (float)list_margin(server) + (1.0f - server->page) * (float)view_w(server) + (float)area_x(server);
	server->lf_src[1] = (float)(it->y + area_y(server) - server->list_scroll);
	server->lf_src[2] = server->lf_src[3] = LIST_ICON;
	launch(server, it->command);
}

/* The app never showed a window: bring Start back. */
int launch_timed_out(void *data) {
	struct zt_server *server = data;
	if (waydroid_rewaking && !server->shown && server->pending_command[0]) {
		/* No new window: the app went while Android slept (closed, or
		 * stopped by Android), and is started again as from its tile. */
		waydroid_rewaking = false;
		char command[sizeof(server->pending_command)];
		snprintf(command, sizeof(command), "%s", server->pending_command);
		server->pending_command[0] = 0;
		wlr_log(WLR_INFO, "Waydroid woke: no window came back, launching");
		launch(server, command);
		return 0;
	}
	waydroid_rewaking = false;
    /* A live application may still be doing a slow first launch. */
    if (server->pending_pid > 0 && kill(server->pending_pid, 0) == 0 && !server->shown) {
        wl_event_source_timer_update(server->launch_timer, ZT_TIMER_LAUNCH_WAIT_MS);
        return 0;
    }
    server->pending_command[0] = 0;
    server->pending_pid = 0;
    server->android_compiling = false;
	server->loading_since = 0;
	if (!server->shown) {
		wlr_log(WLR_INFO, "launch: no window, back to Start");
		lf_end(server);
		start_turn(server, false, 0);
		/* (Android may have been kept awake for a window: waydroid_rewake) */
		waydroid_power_request(demoloop_active() ? "active" : "idle");
		run_detached("ztos-waydroid-power", "sync", NULL, NULL);
	}
	return 0;
}

/* The running app least recently in front, for long-press back. */
void show_next_app(struct zt_server *server) {
	struct zt_toplevel *t;
	wl_list_for_each_reverse(t, &server->toplevels, link) {
		if (t->mapped && !t->background_hidden && t != server->shown) {
			show_toplevel(server, t);
			return;
		}
	}
}

/* ---- xdg-shell ----------------------------------------------------------- */

static void xdg_toplevel_map(struct wl_listener *listener, void *data) {
	struct zt_toplevel *toplevel = wl_container_of(listener, toplevel, map);
	char proc[64], executable[512];
	snprintf(proc, sizeof(proc), "/proc/%d/exe", toplevel_pid(toplevel));
	ssize_t length = readlink(proc, executable, sizeof(executable) - 1);
	if (length > 0) {
		executable[length] = '\0';
		const char *name = strrchr(executable, '/');
		toplevel->android_runtime = name && strcmp(name + 1, "android-translation-layer") == 0;
	}
	const char *app_id = toplevel->xdg_toplevel->app_id;
	if (app_id && !strncmp(app_id, "waydroid.", 9)) {
		toplevel->android_runtime = true;
	}
    struct zt_server *server = toplevel->server;
	if (app_id && !strcmp(app_id, "Waydroid") &&
			!strncmp(server->pending_command, "ztos-android launch ", 20)) {
		/* The boot surface maps before the requested package. It must not
		 * consume pending_command or cancel the launch/loading timer. */
		toplevel->waydroid_boot = true;
		toplevel->android_runtime = true;
		wlr_log(WLR_INFO, "Waydroid boot surface: waiting for application");
		return;
	}
	toplevel->waydroid_boot = false;
	if (app_id && !strcmp(app_id, "waydroid.InputMethod")) {
		/* Waydroid exposes its IME as an ordinary toplevel, without
		 * text-input-v3. Keep keyboard focus on the Android application;
		 * showing this surface as an app makes Android hide its own IME.
		 * Use its map/unmap signals to show exactly one host keyboard. */
		toplevel->waydroid_ime = true;
		if (server->shown && server->shown->xdg_toplevel->app_id &&
				!strncmp(server->shown->xdg_toplevel->app_id, "waydroid.", 9)) {
			server->osk_box_bottom = server->client_tap_y + 36;
			osk_show(server, true);
		}
		return;
	}
	toplevel->mapped = true;
    bool matches = true;
    if (app_id && !strncmp(app_id, "waydroid.", 9)) {
        android_window_command(server, app_id + 9, "waydroid",
            toplevel->launch_command, sizeof(toplevel->launch_command));
        matches = android_command_matches(server->pending_command, app_id + 9, "waydroid");
    } else if (toplevel->android_runtime && app_id) {
        android_window_command(server, app_id, "atl",
            toplevel->launch_command, sizeof(toplevel->launch_command));
        matches = android_command_matches(server->pending_command, app_id, "atl");
    }
    bool requested = server->pending_command[0] && matches;
    if (requested) {
        snprintf(toplevel->launch_command, sizeof(toplevel->launch_command), "%s",
            server->pending_command);
        server->pending_command[0] = 0;
        server->pending_pid = 0;
    server->android_compiling = false;
    }
	if (app_id && !strncmp(app_id, "waydroid.", 9) && !requested) {
		const char *shown_id = server->shown ? server->shown->xdg_toplevel->app_id : NULL;
		if (!shown_id || strncmp(shown_id, "waydroid.", 9)) {
			/* Android can reveal a background task after recents force-stop.
			 * Keep it behind host Start; explicit launcher focus still works. */
			wlr_log(WLR_INFO, "background Waydroid map retained behind host: %s", app_id);
			return;
		}
	}
	if (matches || !server->pending_command[0]) show_toplevel(server, toplevel);
	cf_rebuild(server, false);
}

/* Waking Android takes its window in front away for a moment: its composer
 * drops a window from the first frame without it, and the first frames after
 * waking are such (the app is still stopped). The app comes back in a new
 * window, so it is waited for as a launch is, behind "Loading...", and not
 * left for Start; Android stays awake for it, and if no window comes in 2 s
 * the app is launched (launch_timed_out). Only for a window that has drawn
 * nothing since Android woke: one that goes later has closed. */
static bool waydroid_rewake(struct zt_server *server, struct zt_toplevel *toplevel) {
	const char *id = toplevel->xdg_toplevel->app_id;
	uint32_t now = now_ms();
	if (!id || strncmp(id, "waydroid.", 9) || !toplevel->launch_command[0] || !waydroid_woke_ms ||
			now - waydroid_woke_ms > 4000 || (int32_t)(toplevel->commit_ms - waydroid_woke_ms) >= 0 ||
			server->locked || server->switch_t > 0.001f) {
		return false;
	}
	wlr_log(WLR_INFO, "Waydroid woke: waiting for '%s' in its new window", id);
	snprintf(server->pending_command, sizeof(server->pending_command), "%s", toplevel->launch_command);
	server->pending_pid = 0;
	server->android_compiling = false;
	server->launch_ms = server->loading_since = now;
	prepare_loading(server);
	server->shown = NULL;
	server->leaving = NULL;
	wlr_seat_keyboard_notify_clear_focus(server->seat);
	text_inputs_focus(server, NULL);
	osk_show(server, false);
	waydroid_rewaking = true;
	wl_event_source_timer_update(server->launch_timer, ZT_TIMER_WD_REWAKE_MS);
	return true;
}

static void xdg_toplevel_unmap(struct wl_listener *listener, void *data) {
	struct zt_toplevel *toplevel = wl_container_of(listener, toplevel, unmap);
	struct zt_server *server = toplevel->server;
	if (call_front(server) == toplevel && server->shown == toplevel) {
		/* the phone gone (its call over, its panels flipped out): what it
		 * covered comes back as it was, the backdrop gone in the same frame */
		call_end_begin(server, false);
	}
	if (server->shown == toplevel && toplevel->xdg_toplevel->app_id &&
			!strcmp(toplevel->xdg_toplevel->app_id, "ztphone")) {
		server->call_over_lock = false;
		if (!strcmp(server->bd_app, "ztphone")) {
			server->bd_app[0] = 0;	/* (the app asks again when it shows a call) */
		}
		draw_status(server);
	}
	if (server->call_behind == toplevel) {
		server->call_behind = NULL;
	}
	toplevel->mapped = false;
	if (toplevel->waydroid_ime) {
		if (server->shown && server->shown->xdg_toplevel->app_id &&
				!strncmp(server->shown->xdg_toplevel->app_id, "waydroid.", 9)) {
			osk_show(server, false);
		}
		return;
	}
	switcher_forget(server, toplevel);
	if (server->leaving == toplevel) {
		server->leaving = NULL;
	}
	if (server->rot_wait == toplevel) {
		rot_freeze_end(server, false);	/* nothing to wait for any more */
	}
	cf_rebuild(server, false);
	if (server->shown == toplevel && waydroid_rewake(server, toplevel)) {
		damage(server);
		return;
	}
	if (server->shown == toplevel) {
		/* Closing an app lands on Start, as it does on the phone. */
		show_toplevel(server, NULL);
		server->leaving = NULL;	/* its buffer is gone: nothing to swing out */
	}
	damage(server);
}

static void apply_decoration(struct zt_server *server, struct wlr_xdg_toplevel *xdg_toplevel) {
	struct zt_decoration *d;
	wl_list_for_each(d, &server->decorations, link) {
		if (d->deco->toplevel == xdg_toplevel && xdg_toplevel->base->initialized) {
			wlr_xdg_toplevel_decoration_v1_set_mode(d->deco,
				WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
		}
	}
}

static void xdg_toplevel_commit(struct wl_listener *listener, void *data) {
	struct zt_toplevel *toplevel = wl_container_of(listener, toplevel, commit);
	struct zt_server *server = toplevel->server;
	struct wlr_xdg_surface *xdg = toplevel->xdg_toplevel->base;
	(void)xdg;
	const char *app_id = toplevel->xdg_toplevel->app_id;
	if (toplevel->waydroid_boot && app_id && !strncmp(app_id, "waydroid.", 9) &&
			xdg->surface->mapped) {
		xdg_toplevel_map(&toplevel->map, NULL);
	}
	bool first_frame = false, buffer = xdg->surface->current.committed & WLR_SURFACE_STATE_BUFFER;
	if (buffer) {
		first_frame = toplevel->commit_ms == 0;
		toplevel->commit_ms = now_ms();
	}
	if (toplevel->xdg_toplevel->base->initial_commit) {
		/* Every app gets the whole app area, and is told it is maximised so
		 * it draws no shadows or resize borders. */
		toplevel->sent_h = area_h(server);
		toplevel->sent_w = area_w(server);
		toplevel->conf_orient = app_orient(server, toplevel);
		if (toplevel->conf_orient != server->orient) {
			/* (upright only, the screen turned: the upright area) */
			toplevel->sent_h = server->height - STATUS_H - NAV_H;
			toplevel->sent_w = server->width;
		}
		wlr_xdg_toplevel_set_size(toplevel->xdg_toplevel, toplevel->sent_w, toplevel->sent_h);
		wlr_xdg_toplevel_set_maximized(toplevel->xdg_toplevel, true);
		wlr_xdg_toplevel_set_tiled(toplevel->xdg_toplevel,
			WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
		apply_decoration(server, toplevel->xdg_toplevel);
	} else {
		/* it may have come out wider than it was asked to be */
		app_configure(server, toplevel);
	}
	if (toplevel->rot_pending && buffer &&
			(int32_t)(xdg->current.configure_serial - toplevel->size_serial) >= 0) {
		/* drawn at the size it was turned to: shown as it is again */
		toplevel->rot_pending = false;
		uint32_t took = now_ms() - toplevel->rot_sent_ms;
		if (took > ROT_FREEZE_MS) {
			wlr_log(WLR_INFO, "rotation: '%s' drawn at its new size %u ms after it was asked", app_name(toplevel), took);
		}
		if (server->rot_phase == ROT_FREEZE && server->rot_wait == toplevel) {
			rot_freeze_end(server, false);	/* the turn starts from the frozen picture */
		}
		damage(server);
	}
	if (first_frame) {
		cf_rebuild(server, false);	/* a new card for the cover-flow */
	} else if (buffer && start_land(server) && !server->shown && server->split_t > 0.001f &&
			server->start_t < 0.999f) {
		/* a card on the cover-flow drew: shown (no frame callback asks it to) */
		for (int i = 0; i < server->cf_n; i++) {
			if (server->cf_cards[i] == toplevel) {
				damage(server);
				break;
			}
		}
	}
}

static void xdg_toplevel_destroy(struct wl_listener *listener, void *data) {
	struct zt_toplevel *toplevel = wl_container_of(listener, toplevel, destroy);
	struct zt_server *server = toplevel->server;
	if (server->shown == toplevel) {
		show_toplevel(server, NULL);
	}
	if (server->leaving == toplevel) {
		server->leaving = NULL;
	}
	wl_list_remove(&toplevel->map.link);
	wl_list_remove(&toplevel->unmap.link);
	wl_list_remove(&toplevel->commit.link);
	wl_list_remove(&toplevel->destroy.link);
	wl_list_remove(&toplevel->link);
	if (server->rot_wait == toplevel) {
		rot_freeze_end(server, false);
	}
	cf_forget(server, toplevel);	/* (no card points at it any more) */
	if (server->lf_card == toplevel) {
		server->lf_card = NULL;	/* (the launch flip's front face: gone) */
	}
	free(toplevel);
}

void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;
	struct zt_toplevel *toplevel = calloc(1, sizeof(*toplevel));
	toplevel->server = server;
	toplevel->xdg_toplevel = xdg_toplevel;
	wl_list_insert(server->toplevels.prev, &toplevel->link);

	toplevel->map.notify = xdg_toplevel_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &toplevel->map);
	toplevel->unmap.notify = xdg_toplevel_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &toplevel->unmap);
	toplevel->commit.notify = xdg_toplevel_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &toplevel->commit);
	toplevel->destroy.notify = xdg_toplevel_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &toplevel->destroy);
}

static void xdg_popup_commit(struct wl_listener *listener, void *data) {
	struct zt_popup *popup = wl_container_of(listener, popup, commit);
	if (popup->xdg_popup->base->initial_commit) {
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void xdg_popup_destroy(struct wl_listener *listener, void *data) {
	struct zt_popup *popup = wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);
	free(popup);
}

void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	struct wlr_xdg_popup *xdg_popup = data;
	/* popups are drawn and hit-tested with their toplevel's surface tree */
	struct zt_popup *popup = calloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;
	popup->commit.notify = xdg_popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);
	popup->destroy.notify = xdg_popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

/* Apps are asked not to draw their own title bars: there is nothing to drag. */
static void decoration_request_mode(struct wl_listener *listener, void *data) {
	struct zt_decoration *d = wl_container_of(listener, d, request_mode);
	if (d->deco->toplevel->base->initialized) {
		wlr_xdg_toplevel_decoration_v1_set_mode(d->deco,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	struct zt_decoration *d = wl_container_of(listener, d, destroy);
	wl_list_remove(&d->request_mode.link);
	wl_list_remove(&d->destroy.link);
	wl_list_remove(&d->link);
	free(d);
}

void server_new_decoration(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, new_decoration);
	struct zt_decoration *d = calloc(1, sizeof(*d));
	d->deco = data;
	d->request_mode.notify = decoration_request_mode;
	wl_signal_add(&d->deco->events.request_mode, &d->request_mode);
	d->destroy.notify = decoration_destroy;
	wl_signal_add(&d->deco->events.destroy, &d->destroy);
	wl_list_insert(&server->decorations, &d->link);
	decoration_request_mode(&d->request_mode, NULL);
}

/* ---- text-input-v3: a focused field asks for the keyboard ----------------- */

static void text_input_commit(struct wl_listener *listener, void *data) {
	struct zt_text_input *ti = wl_container_of(listener, ti, commit);
	struct zt_server *server = ti->server;
	if (!(ti->input->current.features & WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE) || !server->shown) {
		return;
	}
	struct wlr_box *r = &ti->input->current.cursor_rectangle;
	struct wlr_box *geo = &server->shown->xdg_toplevel->base->geometry;
	/* the line being typed on, and a little below for the box around it;
	 * in screen points, for a window shown smaller than it is (app_fit) */
	double fdx, bottom = (r->y + r->height - geo->y + 8) * app_draw_fit(server, server->shown, &fdx);
	if (bottom != server->osk_box_bottom) {
		server->osk_box_bottom = bottom;
		server->osk_app_resizes = false;	/* a text-input-v3 app: lifted as before */
		osk_lift(server);
	}
}

/* A field asking for the keyboard. Shown only when it follows the user's own
 * tap in the app, as Android does: a page that focuses a field by itself
 * (autofocus, a page loaded, the window coming back) does not pull the
 * keyboard up over it; it waits for the next tap. */
#define OSK_TAP_MS	1500
static void text_input_enable(struct wl_listener *listener, void *data) {
	struct zt_text_input *ti = wl_container_of(listener, ti, enable);
	struct zt_server *server = ti->server;
	if (now_ms() - server->client_tap_ms > OSK_TAP_MS) {
		server->osk_pending = true;
		return;
	}
	server->osk_pending = false;
	if (!(ti->input->current.features & WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE)) {
		/* no cursor rectangle from this app: the field is where the finger
		 * was, and a line below it is kept in view */
		server->osk_box_bottom = server->client_tap_y + 36;
	}
	osk_show(server, true);
}

static void text_input_disable(struct wl_listener *listener, void *data) {
	struct zt_text_input *ti = wl_container_of(listener, ti, disable);
	ti->server->osk_pending = false;
	if (!ti->server->osk_terminal) {
		osk_show(ti->server, false);
	}
}

static void text_input_destroy(struct wl_listener *listener, void *data) {
	struct zt_text_input *ti = wl_container_of(listener, ti, destroy);
	wl_list_remove(&ti->enable.link);
	wl_list_remove(&ti->disable.link);
	wl_list_remove(&ti->destroy.link);
	wl_list_remove(&ti->commit.link);
	wl_list_remove(&ti->link);
	free(ti);
}

void server_new_text_input(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, new_text_input);
	struct zt_text_input *ti = calloc(1, sizeof(*ti));
	ti->server = server;
	ti->input = data;
	ti->enable.notify = text_input_enable;
	wl_signal_add(&ti->input->events.enable, &ti->enable);
	ti->disable.notify = text_input_disable;
	wl_signal_add(&ti->input->events.disable, &ti->disable);
	ti->destroy.notify = text_input_destroy;
	wl_signal_add(&ti->input->events.destroy, &ti->destroy);
	ti->commit.notify = text_input_commit;
	wl_signal_add(&ti->input->events.commit, &ti->commit);
	wl_list_insert(&server->text_inputs, &ti->link);
	if (server->shown) {
		text_inputs_focus(server, server->shown->xdg_toplevel->base->surface);
	}
}


void windows_bg_reload(void) {
	bg_reload();
}
