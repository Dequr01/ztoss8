#include "ztmetro_internal.h"
#include "zt_retrofit.h"

/* ---- ztRetrofit: the shell's styles ---------------------------------------- */

/*
 * ztRetrofit is this shell; Metro, DotMatrix and (to come) zXperia are its
 * styles. A style is how the shell looks and moves, never what it does: the
 * DotMatrix home (retro/dm-launcher.c, a port of ZrnDotMatrix) launches the
 * same apps through launch(), turns the same radios through the action
 * centre's code, and shows the same battery, network and media state the
 * status bar does. It is drawn where Start was, with the GPU, as point
 * sprites, between the top of the screen and the nav bar.
 */

bool retro_on(struct zt_server *server) {
	return server->style == STYLE_DOTMATRIX && server->dm;
}

int64_t wall_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool word_in(const char *text, const char *word) {
	return text && strcasestr(text, word);
}

/* the first app, in the order of `words`, whose name or command has the word */
static const struct app_item *retro_find(struct zt_server *server, const char *const *words) {
	for (int w = 0; words[w]; w++) {
		for (int i = 0; i < server->n_items; i++) {
			const struct app_item *it = &server->items[i];
			if (!it->header && it->command[0] && (word_in(it->name, words[w]) || word_in(it->command, words[w]))) {
				return it;
			}
		}
	}
	return NULL;
}

static const char *const RETRO_PHONE[] = { "ztphone", "phone", "dialer", NULL };

/* the app list and the dock, from the same list the Metro app list shows */
void retro_apps(struct zt_server *server) {
	if (!server->dm) {
		return;
	}
	struct dm_app *apps = calloc(server->n_items + 1, sizeof(*apps));
	int n = 0;
	for (int i = 0; apps && i < server->n_items; i++) {
		const struct app_item *it = &server->items[i];
		if (it->header || !it->command[0]) {
			continue;
		}
		snprintf(apps[n].label, sizeof(apps[n].label), "%s", it->name);
		snprintf(apps[n].act, sizeof(apps[n].act), "%s", it->command);
		n++;
	}
	dm_launcher_apps(server->dm, apps, n);	/* (the dock picks its apps from these) */
	free(apps);
}

static void retro_launch(void *data, const char *act, const char *name) {
	struct zt_server *server = data;
	if (strcmp(act, "dial") == 0) {
		const struct app_item *it = retro_find(server, RETRO_PHONE);
		if (!it) {
			dm_launcher_launch_failed(server->dm, wall_ms());
			return;
		}
		act = it->command;
	}
	wlr_log(WLR_INFO, "dotmatrix: opening %s (%s)", name, act);
	server->tapped = -1;
	server->tapped_item = -1;
	server->dm_launch_fired_ms = now_ms();
	launch(server, act);
}

static void retro_media(void *data, int cmd) {
	run_detached("playerctl", cmd < 0 ? "previous" : cmd > 0 ? "next" : "play-pause", NULL, NULL);
}

/* the action centre's own toggles: the same code, another face */
static bool retro_radio(void *data, const char *id) {
	struct zt_server *server = data;
	server->shade_wifi = wifi_up();
	server->shade_bt = server->bt_on;
	if (!strcmp(id, "wifi")) {
		shade_activate(server, 100 + Q_WIFI);
	} else if (!strcmp(id, "bt")) {
		shade_activate(server, 100 + Q_BLUETOOTH);
	} else if (!strcmp(id, "data")) {
		shade_activate(server, 100 + Q_DATA);
	} else {
		shade_activate(server, 100 + Q_LOCATION);
	}
	return true;
}

static void retro_saved(void *data) {
	struct zt_server *server = data;
	server->dm_palette = dm_launcher_palette(server->dm);
	server->dm_amoled = dm_launcher_amoled(server->dm);
	config_keep("dotmatrix_palette", server->dm_palette);
	config_keep("dotmatrix_amoled", server->dm_amoled);
	struct dm_config c;
	dm_launcher_get_config(server->dm, &c);
	if (memcmp(&c, &server->dm_cfg, sizeof(c))) {
		server->dm_cfg = c;
		config_keep_text("dotmatrix_stats", c.sys_stats ? "on" : "off");
		config_keep_text("dotmatrix_banners", c.event_banners ? "on" : "off");
		config_keep_text("dotmatrix_h24", c.h24 ? "on" : "off");
		config_keep("dotmatrix_launch_delay", c.launch_delay);
		for (int i = 0; i < 5; i++) {
			char key[24];
			snprintf(key, sizeof(key), "dotmatrix_dock%d", i + 1);
			config_keep_text(key, c.dock[i][0] ? c.dock[i] : "auto");
		}
	}
	draw_status(server);
	draw_nav(server);
}

static void retro_haptic(void *data, int kind, int ms) {
	struct zt_server *server = data;
	switch (kind) {
	case DM_HAPTIC_RIPPLE:
		hap(server, HAP_TICK, HG_TILES);
		break;
	case DM_HAPTIC_TRANSITION:
		hap(server, HAP_TAP, HG_SLIDE);
		break;
	default:
		hap(server, HAP_CLICK, HG_SYSTEM);
		break;
	}
}

void retro_setup(struct zt_server *server);

/* The settings sheet asked for Metro. Not from inside the launcher's own
 * call: it is freed on the way, so the change waits for the loop to idle. */
/* Another style: kept for the next session, and the session started again
 * in it (greetd runs ztmetro-session anew, which exports ZTRF_SHELL_STYLE;
 * the apps go with the display and come back in the new style). */
static void style_restart_idle(void *data) {
	struct zt_server *server = data;
	wlr_log(WLR_INFO, "ztRetrofit: the session starts again in the %s style",
		server->style_config == STYLE_DOTMATRIX ? "DotMatrix" : "Metro");
	wl_display_terminate(server->wl_display);
}

void style_switch(struct zt_server *server, int style) {
	server->style_config = style;
	config_keep_text("style", style == STYLE_DOTMATRIX ? "dotmatrix" : "metro");
	if (style != server->style) {
		wl_event_loop_add_idle(server->loop, style_restart_idle, server);
	}
}

static void retro_style(void *data, const char *name) {
	style_switch(data, strcmp(name, "dotmatrix") == 0 ? STYLE_DOTMATRIX : STYLE_METRO);
}

static int retro_timer_fired(void *data) {
	damage(data);
	return 0;
}

static void retro_free(struct zt_server *server) {
	if (server->dm_gl_ok && gl_begin(server)) {
		dm_gl_finish(&server->dm_gl);
		gl_end(server);
	}
	server->dm_gl_ok = false;
	dm_launcher_free(server->dm);
	server->dm = NULL;
	server->dm_have_frame = false;
}

/* Made when the style is DotMatrix and the screen's size is known; the GL
 * side waits for the first frame, which has the context current. */
void retro_setup(struct zt_server *server) {
	if (server->style != STYLE_DOTMATRIX) {
		if (server->dm) {
			retro_free(server);
			draw_status(server);	/* Metro's own again */
			draw_nav(server);
			if (server->splash) draw_splash(server);
			if (server->locked) draw_lock(server);
		}
		return;
	}
	float w = server->width, h = server->height - NAV_H;
	if (w <= 0 || h <= 0) {
		return;
	}
	if (server->dm && dm_launcher_screen(server->dm)->w == w && dm_launcher_screen(server->dm)->h == h) {
		return;
	}
	retro_free(server);
	struct dm_host host = {
		.data = server, .launch = retro_launch, .media = retro_media, .toggle_radio = retro_radio,
		.saved = retro_saved, .haptic = retro_haptic, .style = retro_style, .signal = retro_signal,
		.version = "ztRetrofit",
	};
	server->dm = dm_launcher_new(&host, w, h);
	server->dm_fed = false;
	if (!server->dm) {
		wlr_log(WLR_ERROR, "dotmatrix: no launcher (%.0fx%.0f points)", w, h);
		return;
	}
	dm_launcher_set_palette(server->dm, server->dm_palette, server->dm_amoled);
	retro_apps(server);
	dm_launcher_set_config(server->dm, &server->dm_cfg);
	if (!server->dm_timer && server->loop) {	/* (none when only rendering to files) */
		server->dm_timer = wl_event_loop_add_timer(server->loop, retro_timer_fired, server);
	}
	const struct dm_screen *s = dm_launcher_screen(server->dm);
	wlr_log(WLR_INFO, "dotmatrix: %dx%d dots, pitch %.2f points", s->cols, s->rows, s->pitch);
	draw_status(server);
	draw_nav(server);
	if (server->splash) draw_splash(server);	/* the mark in dots */
}

/* CPU and memory once a second for the load meters; the GPU's is how much
 * of the last second the shell spent drawing frames */
static void retro_sample(struct zt_server *server) {
	uint32_t now = now_ms();
	if (server->dm_sample_ms && now - server->dm_sample_ms < 1000) {
		return;
	}
	uint32_t span = server->dm_sample_ms ? now - server->dm_sample_ms : 1000;
	server->dm_sample_ms = now;
	FILE *f = fopen("/proc/stat", "r");
	unsigned long long v[8] = { 0 };
	if (f && fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
			&v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8) {
		unsigned long long total = 0, idle = v[3] + v[4];
		for (int i = 0; i < 8; i++) total += v[i];
		unsigned long long busy = total - idle;
		if (server->dm_cpu_total && total > server->dm_cpu_total) {
			server->dm_cpu = (int)(100 * (busy - server->dm_cpu_busy) / (total - server->dm_cpu_total));
		}
		server->dm_cpu_busy = busy;
		server->dm_cpu_total = total;
	}
	if (f) fclose(f);
	f = fopen("/proc/meminfo", "r");
	if (f) {
		char line[128];
		long total = 0, avail = 0;
		while (fgets(line, sizeof(line), f)) {
			sscanf(line, "MemTotal: %ld", &total);
			sscanf(line, "MemAvailable: %ld", &avail);
		}
		fclose(f);
		if (total > 0) server->dm_ram = (int)(100 - 100 * avail / total);
	}
	int gpu = (int)(server->dm_frames * 1667 / (span ? span : 1000) / 10);
	server->dm_gpu = gpu > 100 ? 100 : gpu;
	server->dm_frames = 0;
}

/* what the launcher shows, from what the status bar shows */
/* a tile signal for the launcher's app list and dock (see "live tiles") */
void retro_signal(void *data, const char *act, char *out, size_t size) {
	signal_short(data, act, out, size);
}

void retro_feed(struct zt_server *server) {
	struct dm_status st = { 0 };
	if (server->charging) {
		snprintf(st.power, sizeof(st.power), "%s", server->power_text);
	}
	st.batt = server->battery_level;
	st.charging = server->charging;
	st.wifi = wifi_bars(server) >= 0;
	st.data = server->cell_data;
	st.signal = server->cell_known && !server->cell_airplane ? (server->cell_bars * 4 + 2) / 5 : 0;
	st.searching = cell_searching(server) ? server->signal_sweep % 4 + 1 : 0;
	st.bt = server->bt_on;
	st.bt_audio = server->bt_streaming;
	st.playing = server->media && server->media_playing;
	snprintf(st.track, sizeof(st.track), "%s", server->media_title);
	snprintf(st.artist, sizeof(st.artist), "%s", server->media_artist);
	st.loc = server->shade_location;
	st.cpu = server->dm_cpu;
	st.ram = server->dm_ram;
	st.gpu = server->dm_gpu;
	/* the apps with notifications waiting: their dock icons pulse */
	for (int k = 0; k < server->n_notes && st.n_notif < DM_MAX_NOTIF; k++) {
		const char *app = server->notes[k].app[0] ? server->notes[k].app : "System";
		int i = 0;
		while (i < st.n_notif && strcasecmp(st.notif[i], app) != 0) i++;
		if (i < st.n_notif) {
			st.notif_count[i]++;
		} else {
			st.notif_count[st.n_notif] = 1;
			snprintf(st.notif[st.n_notif++], sizeof(st.notif[0]), "%s", app);
		}
	}
	if (!server->dm_fed || memcmp(&st, &server->dm_st, sizeof(st))) {
		server->dm_st = st;
		server->dm_fed = true;
		/* the radios report in during the first seconds after the shell
		 * starts: those are not events */
		if (server->splash || !server->boot_done_ms || now_ms() - server->boot_done_ms < 20000) {
			dm_launcher_seed(server->dm, &st);
		} else {
			dm_launcher_status(server->dm, &st);
		}
	}
}

/* The DotMatrix home in this frame. `covered`: the lock screen, the boot
 * screens or the dark are over it; `app_covers`: an app at rest is. */
void retro_draw(struct zt_server *server, int width_px, int height_px, bool covered, bool app_covers) {
	if (!retro_on(server)) {
		return;
	}
	if (covered || !server->screen_on) {
		server->dm_hidden = 1;
		return;
	}
	if (app_covers) {
		if (server->dm_hidden != 1) server->dm_hidden = 2;
		return;
	}
	struct dm_launcher *L = server->dm;
	int64_t now = wall_ms();
	if (!server->dm_gl_ok) {
		server->dm_gl_ok = dm_gl_init(&server->dm_gl, dm_launcher_screen(L)) &&
			dm_gl_screen2(&server->dm_gl, dm_launcher_screen2(L));
		if (!server->dm_gl_ok) {
			/* no dots to draw with: the session starts again in Metro,
			 * rather than one style half over the other */
			wlr_log(WLR_ERROR, "dotmatrix: the dot shader did not build");
			if (server->style_config != STYLE_METRO) style_switch(server, STYLE_METRO);
			return;
		}
		server->dm_gl.top_down = true;
	}
	/* uncovered: from the dark (or the lock) the boot plays, from an app
	 * the launch runs backwards into home */
	if (server->dm_hidden == 1) {
		dm_launcher_wake(L, now);
	} else if (server->dm_hidden == 2) {
		dm_launcher_resume(L, now);
	}
	server->dm_hidden = 0;
	if (dm_launcher_locked(L) != server->locked) {
		dm_launcher_lock(L, server->locked, now);	/* the dots rearrange */
	}
	if (dm_launcher_waiting(L) && !server->shown && !loading_active(server) &&
			now_ms() - server->dm_launch_fired_ms > 1500) {
		dm_launcher_launch_failed(L, now);	/* nothing came */
	}
	retro_sample(server);
	retro_feed(server);
	struct dm_frame f;
	if (dm_launcher_frame(L, now, &f)) {
		server->dm_last = f;
		server->dm_have_frame = true;
	}
	if (server->dm_have_frame) {
		/* the output's first row is the top: the field ends above the nav bar */
		int nav_px = (int)lroundf(NAV_H * server->scale);
		glViewport(0, 0, width_px, height_px - nav_px);
		dm_gl_draw(&server->dm_gl, &server->dm_last, dm_launcher_palette(L), server->scale, server->tint, 0);
		glViewport(0, 0, width_px, height_px);
	}
	server->dm_frames++;
	int wake = dm_launcher_next_wake(L, now);
	if (wake <= 0) {
		server->sweeping = true;	/* animating: the next frame straight away */
	} else {
		wl_event_source_timer_update(server->dm_timer, wake);
	}
}

/* A strip of the DotMatrix home's dot field, `h` points tall, for the status
 * row and the nav bar: the same pitch, so their dots line up with home's. */
bool retro_strip(struct zt_server *server, float h, struct dm_screen *strip, uint8_t **buf) {
	float pitch = dm_launcher_screen(server->dm)->pitch;
	if (!dm_screen_init(strip, server->width, h, pitch, 0)) {
		return false;
	}
	*buf = calloc((size_t)strip->cols * strip->rows, 1);
	if (!*buf) {
		dm_screen_finish(strip);
		return false;
	}
	return true;
}

void retro_paint_status(struct zt_server *server, cairo_t *cr) {
	struct dm_screen strip;
	uint8_t *buf;
	if (!retro_strip(server, STATUS_H, &strip, &buf)) {
		return;
	}
	retro_feed(server);
	struct dm_grid g;
	dm_grid_init(&g, &strip, buf);
	dm_chrome_status(&g, &server->dm_st, wall_ms(), false);
	dm_cairo_paint(cr, &g, server->dm_palette, server->dm_amoled ? 0 : 0.09f, 0.7f);
	free(buf);
	dm_screen_finish(&strip);
}

void retro_paint_nav(struct zt_server *server, cairo_t *cr) {
	struct dm_screen strip;
	uint8_t *buf;
	if (!retro_strip(server, NAV_H, &strip, &buf)) {
		return;
	}
	struct dm_grid g;
	dm_grid_init(&g, &strip, buf);
	float centres[3];
	for (int i = 0; i < 3; i++) {
		float x = server->width / 3.0f * (i + 0.5f);
		centres[i] = (x - strip.ox) / strip.pitch;
	}
	dm_chrome_nav(&g, centres, server->nav_pressed, server->osk_visible);
	dm_cairo_paint(cr, &g, server->dm_palette, server->dm_amoled ? 0 : 0.09f, 0.7f);
	free(buf);
	dm_screen_finish(&strip);
}

/* the DotMatrix home is up and nothing of the shell's own is over it */
bool retro_home_shown(struct zt_server *server) {
	return retro_on(server) && !server->shown && !server->leaving && !server->locked &&
		server->switch_t <= 0.001f && server->shade_h < 0.5f && !server->hyper && server->screen_on;
}

/* A card thrown off the top (the switcher's, the cover-flow's): its app
 * asked to close, and its process told to end, so that nothing of it is left
 * running. Swipe-up always kills, background app or not: Home keeps a
 * selected app running, this is the gesture that removes it. */
void card_close(struct zt_server *server, struct zt_toplevel *gone) {
	pid_t pid = toplevel_pid(gone);
	const char *gid = gone->xdg_toplevel->app_id;
	wlr_log(WLR_INFO, "switcher: kill '%s' (%d)", app_name(gone), pid);
	if (gid && !strncmp(gid, "waydroid.", 9)) {
		/* Force-stop the Android package. ztos-android close thaws
		 * the container first, so even a frozen background app is
		 * really stopped and will not reappear. Hide it at once so
		 * recents never lists it again before it unmaps; never
		 * SIGTERM pid here -- it is the shared Waydroid container. */
		run_detached("ztos-android", "close", gid + 9, NULL);
		gone->background_hidden = true;
		if (server->shown == gone) show_toplevel(server, NULL);
	} else {
		/* ATL app or a native ztOS app: its own process. Close the
		 * window and end it; hide it so recents drops it at once. */
		gone->background_hidden = true;
		if (server->shown == gone) show_toplevel(server, NULL);
		wlr_xdg_toplevel_send_close(gone->xdg_toplevel);
		if (pid > 1 && pid != getpid()) {
			kill(pid, SIGTERM);
		}
	}
	hap(server, HAP_CLICK, HG_NAV);
}

/* (px, py): where the finger is on the glass, output points. Everything in
 * the view frame (the apps, Start, the keyboard, the banners) goes by (x, y),
 * the same point in the view; the bars, the lock and the action centre's pull
 * go by the glass. Upright the two are the same. */
/* The lock opens: the swipe, or a right passcode. The only place the lock
 * is let go. */
void lock_open(struct zt_server *server) {
	pc_pad_reset(server);
	server->locked = false;
	server->lock_state = LOCK_UNLOCKING;
	server->unlock_ms = now_ms() | 1;
	if (!server->boot_logo_done) {
		char marker[256];
		if (access(runtime_file(marker, sizeof(marker), "ztmetro-logo-unlocked"), F_OK) == 0) server->boot_logo_done = true;
		else if (!retro_on(server)) boot_logo_prepare(server);	/* (DotMatrix: its home's own) */
	}
	hap(server, HAP_TAP, HG_SLIDE);
	ui_sound(server, UIS_UNLOCK);
	anim_stop(server, &server->lock_y);
	if (retro_on(server)) {
		animate(server, &server->lock_y, (float)-server->height, ZT_ANIM_RETRO_LOCK_MS, 0, false);
	} else {
		server->lock_y = (float)-server->height;
	}
	if (retro_on(server) && server->shown) {
		/* the app that was open lights up again, dot by dot */
		server->app_angle = TURN_IN_DEG;
		animate(server, &server->app_angle, 0.0f, ZT_ANIM_RETRO_APP_MS, 0, false);
	}
	const char *shown_id = server->shown ? server->shown->xdg_toplevel->app_id : NULL;
	if (waydroid_window(shown_id)) {
		/* the Android app that was open is in front again */
		waydroid_power_request("active");
		run_detached("ztos-waydroid-power", "sync", NULL, NULL);
	}
	wlr_log(WLR_INFO, "unlocked");
}

