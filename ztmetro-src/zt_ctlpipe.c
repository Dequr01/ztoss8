#include "ztmetro_internal.h"
#include "zt_perf.h"
#include "zt_ctlpipe.h"

/* ---- control pipe: drive the shell without a finger ---------------------- */

/*
 * $XDG_RUNTIME_DIR/ztmetro.ctl takes one command per line, in points:
 *
 *     down ID X Y | move ID X Y | up ID | tap X Y | screen off | screen on | state
 *
 * It goes through the same code as the touchscreen, which is what makes the
 * shell testable over ssh.
 */
static void ctl_command(struct zt_server *server, char *line) {
	int id;
	double x, y;
	uint32_t t = now_ms();
	if (sscanf(line, "down %d %lf %lf", &id, &x, &y) == 3) {
		if (server->perf_enabled) zt_perf_input(server, true);
		touch_begin(server, 1000 + id, x, y, t);
	} else if (sscanf(line, "move %d %lf %lf", &id, &x, &y) == 3) {
		if (server->perf_enabled) zt_perf_input(server, false);
		touch_update(server, 1000 + id, x, y, t);
	} else if (sscanf(line, "up %d", &id) == 1) {
		touch_end(server, 1000 + id, t, false);
	} else if (sscanf(line, "tap %lf %lf", &x, &y) == 2) {
		touch_begin(server, 1999, x, y, t);
		touch_end(server, 1999, t + 30, false);
	} else if (strncmp(line, "modem", 5) == 0) {
		/* ztoscorenetworkingd: the SIM, the signal or the network changed */
		modem_read(server);
		if (server->width > 0) {
			draw_status(server);
			if (server->shade_open || server->shade_h > 0.1f) {
				draw_shade(server);
			}
		}
	} else if (strncmp(line, "focus ", 6) == 0) {
		/* A runtime launcher may reuse a mapped window hidden behind Start. */
		struct zt_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			const char *id = t->xdg_toplevel->app_id;
			if (t->mapped && id && !strcmp(id, line + 6)) {
				if (!server->locked) {
					if (t != server->shown) show_toplevel(server, t);
					if (!strncmp(id, "waydroid.", 9)) waydroid_visible(id);
				}
				break;
			}
		}
	} else if (!strcmp(line, "call_screen") || !strcmp(line, "calltest show")) {
		/* calltest show: a test of the call's arrival without a call: the same
		 * way in, with ztphone reading a made-up incoming call from
		 * $XDG_RUNTIME_DIR/ztmetro-fakecall (ZTPHONE_FAKE_CALL: nothing told
		 * to the modem, no ring, no vibration). calltest hide takes it away. */
		bool fake = line[0] == 'c' && line[4] == 't';
		if (fake) {
			char fpath[256];
			FILE *ff = fopen(runtime_file(fpath, sizeof(fpath), "ztmetro-fakecall"), "w");
			if (ff) {
				fputs("call=incoming\ncall_number=+10000000000\n", ff);
				fclose(ff);
			}
		}
		/* a call coming in: the clocks up before the call screen's first
		 * frame and its backdrop's blur, not after them (the arrival came at
		 * idle clocks, with nothing of the shell's moving to hold them) */
		motion_lease(now_ms() + 1500);
		if (server->shown && server->shown->xdg_toplevel->app_id &&
				strcmp(server->shown->xdg_toplevel->app_id, "ztphone")) {
			server->call_behind = server->shown;
		} else if (!server->shown) {
			server->call_behind = NULL;	/* (Start) */
		}
		server->call_over_lock = true;
		draw_status(server);
		char mark_path[256];
		runtime_file(mark_path, sizeof(mark_path), "ztmetro-call-locked");
		if (server->locked) {
			FILE *mark = fopen(mark_path, "w");
			if (mark) fclose(mark);
		} else unlink(mark_path);
		struct zt_toplevel *t;
		bool found = false;
		wl_list_for_each(t, &server->toplevels, link) {
			const char *id = t->xdg_toplevel->app_id;
			if (t->mapped && id && !strcmp(id, "ztphone")) {
				show_toplevel(server, t);
				found = true;
				break;
			}
		}
		/* started, not launched: nothing of a launch's (Start's turnstile,
		 * "Loading...", the black): its window swivels in when it maps */
		if (!found && fake) {
			char fpath[256], cmd[400];
			snprintf(cmd, sizeof(cmd), "exec env ZTMETRO_NO_ENTRANCE=1 ZTPHONE_FAKE_CALL=%s ztphone --call-screen",
				runtime_file(fpath, sizeof(fpath), "ztmetro-fakecall"));
			run_detached("/bin/sh", "-c", cmd, NULL);
		} else if (!found) {
			run_detached("/bin/sh", "-c", "exec env ZTMETRO_NO_ENTRANCE=1 ztphone --call-screen", NULL);
		}
		damage(server);
	} else if (!strcmp(line, "calltest power") || !strcmp(line, "calltest voldown")) {
		/* a test of the ringing keys, with a made-up call only (ztphone
		 * reads the call from the test file then, and tells the modem nothing) */
		char fpath[256];
		if (access(runtime_file(fpath, sizeof(fpath), "ztmetro-fakecall"), F_OK) == 0) {
			bool took = ringing_key(server, line[9] == 'p' ? KEY_POWER : KEY_VOLUMEDOWN);
			wlr_log(WLR_INFO, "calltest: %s %s", line + 9, took ? "taken by the call" : "not ringing: the key's own");
		}
	} else if (!strcmp(line, "ringing on") || !strcmp(line, "ringing off")) {
		server->ringing = !strcmp(line, "ringing on");
		if (!server->ringing) server->ring_silenced = false;
	} else if (!strcmp(line, "calltest hide")) {
		/* the made-up call ends: the phone says "call ended", flips its
		 * panels out and goes (the unmap brings back what it covered) */
		char fpath[256];
		unlink(runtime_file(fpath, sizeof(fpath), "ztmetro-fakecall"));
		if (!call_front(server)) call_end_begin(server, false);
	} else if (!strcmp(line, "test charging on") || !strcmp(line, "test charging off")) {
		test_charging = !strcmp(line + 14, "on");	/* (the once-a-second look picks it up) */
	} else if (strncmp(line, "backdrop ", 9) == 0) {
		/* backdrop APP RRGGBB | backdrop APP off: the call screen of APP is
		 * drawn over what is behind it frosted, RRGGBB (its own flat
		 * background) keyed out of its window (call_backdrop_draw) */
		char app_id[32], what[16];
		unsigned int rgb;
		if (sscanf(line + 9, "%31s %15s", app_id, what) == 2) {
			bool was = server->bd_app[0] != 0;
			if (strcmp(what, "off") != 0 && sscanf(what, "%x", &rgb) == 1) {
				snprintf(server->bd_app, sizeof(server->bd_app), "%s", app_id);
				server->bd_key = rgb & 0xffffff;
			} else if (!strcmp(server->bd_app, app_id)) {
				server->bd_app[0] = 0;
			}
			if (was != (server->bd_app[0] != 0)) {
				server->call_bd.valid = false;
				if (server->width > 0) draw_status(server);
				damage(server);
			}
		}
	} else if (!strcmp(line, "call_screen end")) {
		/* the phone shows "call ended", flips its panels out and goes: what
		 * it covered comes back when its window does (the unmap); at once
		 * when it is not in front */
		if (!call_front(server)) {
			call_end_begin(server, false);
		}
	} else if (strncmp(line, "launch ", 7) == 0) {
		/* launch COMMAND: as if its tile had been tapped */
		if (server->width > 0 && !server->locked) {
			launch(server, line + 7);
		}
	} else if (strncmp(line, "tile ", 5) == 0) {
		for (int i = 0; i < server->n_tiles; i++) {
			const char *icon = server->tiles[i].icon;
			if (!strcmp(server->tiles[i].command, line + 5) ||
			    !strcmp(server->tiles[i].label, line + 5) ||
			    (icon[0] == '@' && !strcmp(icon + 1, line + 5))) {
				launch_tile(server, i);
				break;
			}
		}
	} else if (strncmp(line, "item ", 5) == 0) {
		for (int i = 0; i < server->n_items; i++) {
			if (!server->items[i].header &&
			    (!strcmp(server->items[i].key, line + 5) ||
			     !strcmp(server->items[i].command, line + 5))) {
				launch_item(server, i);
				break;
			}
		}
	} else if (strncmp(line, "signal ", 7) == 0) {
		/* signal KEY|field=value|...: live content for an app's tile (see "live tiles") */
		live_signal(server, line + 7);
	} else if (strncmp(line, "flip ", 5) == 0 && !server->shown &&
			!server->locked && server->screen_on) {
		live_read(server);
		for (int i = 0; i < server->n_tiles; i++) {
			char key[128];
			tile_key(&server->tiles[i], key, sizeof(key));
			if (!strcmp(key, line + 5) && server->tiles[i].live && server->tiles[i].back_layer.tex) {
				tile_flip_to(server, &server->tiles[i], server->tiles[i].flip < 90.0f);
				break;
			}
		}
	} else if (strcmp(line, "home") == 0) {
		if (server->shown) show_toplevel(server, NULL);
		home_reset(server);
	} else if (strncmp(line, "style ", 6) == 0) {
		/* ztRetrofit's look: style metro | style dotmatrix (the session restarts) */
		style_switch(server, strcmp(line + 6, "dotmatrix") == 0 ? STYLE_DOTMATRIX : STYLE_METRO);
	} else if (strcmp(line, "applist") == 0) {
		if (!server->shown && !server->locked) page_go(server, 1.0f, 0.0f);
	} else if (strcmp(line, "close_front") == 0) {
		if (server->shown) {
			struct zt_toplevel *front = server->shown;
			if (!front->waydroid_boot && toplevel_pid(front) > 1) kill(toplevel_pid(front), SIGTERM);
			show_toplevel(server, NULL);
		}
	} else if (strcmp(line, "demoloop on") == 0) {
		server->demo_saved_timeout = server->screen_timeout;
		server->screen_timeout = 0;
		activity(server);
	} else if (strncmp(line, "demoloop off", 12) == 0) {
		int timeout = 0;
		if (sscanf(line + 12, "%d", &timeout) == 1 && timeout >= 0 && timeout <= 86400)
			server->screen_timeout = timeout;
		else
			server->screen_timeout = server->demo_saved_timeout > 0 ? server->demo_saved_timeout : SCREEN_TIMEOUT_S;
		activity(server);
	} else if (strncmp(line, "osk ", 4) == 0) {
		/* an app of ours has a box to type into, or is done with it */
		if (server->shown) {
			double y;
			bool show = strncmp(line + 4, "show", 4) == 0;
			if (show && sscanf(line + 8, "%lf", &y) == 1) {
				server->osk_box_bottom = y;	/* where the box ends, in the app */
			}
			/* "resize": the app lays itself out above the keyboard (it reads ztmetro-osk), so lifting it too would push its top off screen */
			server->osk_app_resizes = show && strstr(line + 8, "resize") != NULL;
			if (show != server->osk_visible) {
				osk_show(server, show);
			} else {
				osk_lift(server);	/* the same keyboard, another box (or it moved) */
			}
		}
	} else if (strncmp(line, "ready ", 6) == 0) {
		/* an SDK app has built its pages and prepared its entrance */
		struct zt_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			const char *id = t->xdg_toplevel->app_id;
			if (id && strcmp(id, line + 6) == 0) {
				if (server->perf_enabled) zt_perf_launch_ready(server, id);
				app_ready(server, t);
			}
		}
	} else if (strcmp(line, "perf on") == 0) {
		zt_perf_set(server, true);
	} else if (strcmp(line, "perf off") == 0) {
		zt_perf_set(server, false);
	} else if (strcmp(line, "perf reset") == 0) {
		zt_perf_reset();
	} else if (strcmp(line, "perf dump") == 0) {
		zt_perf_dump(server);
	} else if (strcmp(line, "clock") == 0) {
        clock_tick(server);
        damage(server);
	} else if (!strcmp(line, "wallpaper_ink")) {
		/* Recompute the lock status-bar ink from the current lock wallpaper and
		 * redraw the lock. For a wallpaper that is already set (no reload to
		 * trigger walls_load): load it first if it is not in memory yet. */
		if (!server->lock_wall) {
			walls_load(server);	/* also recomputes the ink */
		} else {
			lock_wall_ink(server);
		}
		if (server->width > 0) {
			draw_status(server);	/* the lock's plug is made there, in that ink */
			draw_lock(server);
			damage(server);
		}
	} else if (!strcmp(line, "background")) {
        windows_bg_reload();
        perf_focus(server->shown);
        perf_tell("background reload\n");
        run_detached("ztos-waydroid-power", "sync", NULL, NULL);
    } else if (strncmp(line, "apps", 4) == 0) {
		load_apps(server);	/* ztapps: an application came or went */
	} else if (strncmp(line, "haptic ", 7) == 0) {
		/* haptic tick|tap|click|heavy [nav|tiles|slide|apps|keys]: an app's
		 * own touches (ZrnMetroCore sends these), felt by the same rules */
		static const char *kinds[] = { "tick", "tap", "click", "heavy", "key" };
		static const char *groups[] = { "system", "nav", "tiles", "slide", "apps", "keys" };
		char kind[16] = "", group[16] = "apps";
		sscanf(line + 7, "%15s %15s", kind, group);
		for (int k = 0; k < HAP_KINDS; k++) {
			for (int g = 0; g < HG_GROUPS && strcmp(kind, kinds[k]) == 0; g++) {
				if (strcmp(group, groups[g]) == 0) {
					hap(server, k, g);
				}
			}
		}
	} else if (sscanf(line, "audio-active %d", &id) == 1) {
		server->audio_active = id != 0;
		server->audio_known = true;
	} else if (strncmp(line, "media ", 6) == 0) {
		/* media STATE|TITLE|ARTIST|PLAYER, or media none (ztnotifyd) */
		char *f[4] = { line + 6, "", "", "" };
		for (int k = 1; k < 4; k++) {
			char *bar = strchr(f[k - 1], '|');
			if (!bar) {
				break;
			}
			*bar = 0;
			f[k] = bar + 1;
		}
		bool was = server->media, played = server->media_playing;
		bool new_track = strcmp(server->media_title, f[1]) != 0;
		server->media = strcmp(f[0], "none") != 0 && f[0][0];
		server->media_playing = strcmp(f[0], "Playing") == 0;
		snprintf(server->media_title, sizeof(server->media_title), "%s", server->media ? f[1] : "");
		snprintf(server->media_artist, sizeof(server->media_artist), "%s", server->media ? f[2] : "");
		if (server->width > 0) {
			if (server->locked) {
				draw_lock_media(server);
				damage(server);
			}
			if (server->shade_open || server->shade_h > 0.1f) {
				draw_shade(server);
				damage(server);
			}
		}
		if (server->width > 0 && server->screen_on) {
			if (server->media && server->media_playing && (!was || !played || new_track)) {
				/* something started: the banner comes down to say what */
				draw_volume(server);
				animate(server, &server->volume_y, 0.0f, ZT_ANIM_VOL_SHOW_MS, 0, false);
				wl_event_source_timer_update(server->volume_timer, ZT_TIMER_VOL_HIDE_MS);
			} else if (server->volume_y > -10.0f) {
				draw_volume(server);
				damage(server);
			}
		}
    } else if (strncmp(line, "android-compile ", 16) == 0) {
        int pid, active;
        if (sscanf(line + 16, "%d %d", &pid, &active) == 2 &&
            pid > 0 && pid == server->pending_pid) {
            bool compiling = active != 0;
            if (server->android_compiling != compiling) {
                server->android_compiling = compiling;
                damage(server);
            }
        }
	} else if (strcmp(line, "clearnotes") == 0) {
		/* as CLEAR ALL in the Action Center */
		server->n_notes = 0;
		server->notes_dirty = true;
		server->note_scroll = 0;
		server->note_v = 0;
		lock_notes_changed(server);
		if (server->shade_open || server->shade_h > 0.1f) {
			draw_shade(server);
		}
		damage(server);
	} else if (strncmp(line, "notifyq ", 8) == 0) {
		/* notifyq APP|TITLE|TEXT: as notify, without alerting */
		char *bar = strchr(line + 8, '|'), *second = bar ? strchr(bar + 1, '|') : NULL;
		if (second) {
			*bar = *second = 0;
			note_quiet(server, "", line + 8, bar + 1, second + 1);
		}
	} else if (strncmp(line, "notifyx ", 8) == 0 || strncmp(line, "notifyxq ", 9) == 0) {
		/* notifyx ID|WHO|APP|TITLE|TEXT, from ztnotifyd: see note_by_id */
		bool quiet = line[7] == 'q';
		char *num = line + (quiet ? 9 : 8);
		char *who = strchr(num, '|'), *app = who ? strchr(who + 1, '|') : NULL;
		char *title = app ? strchr(app + 1, '|') : NULL;
		char *text = title ? strchr(title + 1, '|') : NULL;
		if (text) {
			*who++ = 0;
			*app++ = 0;
			*title++ = 0;
			*text++ = 0;
			note_by_id(server, (uint32_t)strtoul(num, NULL, 10), quiet, who, app, title, text);
		}
	} else if (strncmp(line, "notifyclose ", 12) == 0) {
		uint32_t nid = (uint32_t)strtoul(line + 12, NULL, 10);
		for (int i = 0; nid && i < server->n_notes; i++) {
			if (server->notes[i].nid == nid) {
				note_remove(server, i);
				if (server->width && (server->shade_open || server->shade_h > 0.1f)) {
					draw_shade(server);
				}
				damage(server);
				break;
			}
		}
	} else if (strncmp(line, "notifyh ", 8) == 0 || strncmp(line, "notifyqh ", 9) == 0) {
		/* notifyh WHO|APP|TITLE|TEXT, from ztnotifyd: WHO says whose it is */
		bool quiet = line[6] == 'q';
		char *who = line + (quiet ? 9 : 8);
		char *app = strchr(who, '|'), *title = app ? strchr(app + 1, '|') : NULL;
		char *text = title ? strchr(title + 1, '|') : NULL;
		if (text) {
			*app++ = 0;
			*title++ = 0;
			*text++ = 0;
			if (quiet) {
				note_quiet(server, who, app, title, text);
			} else {
				note_add_from(server, who, app, title, text);
			}
		}
	} else if (strncmp(line, "notify ", 7) == 0) {
		/* notify APP|TITLE|TEXT, or notify TITLE|TEXT from the system */
		char *bar = strchr(line + 7, '|'), *second = bar ? strchr(bar + 1, '|') : NULL;
		if (bar) {
			*bar = 0;
		}
		if (second) {
			*second = 0;
			note_add(server, line + 7, bar + 1, second + 1);
		} else {
			note_add(server, "System", line + 7, bar ? bar + 1 : "");
		}
	} else if (!strcmp(line, "boardtest open")) {
		if (!server->shown && !server->locked && server->page > 0.99f) board_open(server);
	} else if (sscanf(line, "boardtest go %d", &id) == 1) {
		if (server->board_state && id >= 0 && id < ZB_CELLS && server->board_live[id]) board_go(server, id);
	} else if (!strcmp(line, "boardtest close")) {
		board_close(server);
	} else if (sscanf(line, "frametrace %d", &id) == 1) {
		if (!server->ftrace) {
			server->ftrace = fopen("/tmp/zt-frametrace.log", "w");
		}
		server->ftrace_until = now_ms() + (uint32_t)id;
		damage(server);
	} else if (sscanf(line, "recordtop %d", &id) == 1) {
		mkdir("/tmp/ztrec", 0755);
		server->record_top = true;
		server->record_until = now_ms() + (uint32_t)id;
	} else if (sscanf(line, "record %d", &id) == 1) {
		server->record_top = false;
		/* save every frame drawn for the next `id` ms (see render_frame) */
		mkdir("/tmp/ztrec", 0755);
		server->record_until = now_ms() + (uint32_t)id;
		wlr_log(WLR_INFO, "recording frames for %d ms into /tmp/ztrec", id);
	} else if (sscanf(line, "brightness-fine %d", &id) == 1) {
		/* the settings slider under a finger: tenths of a percent */
		server->shade_brightness = id < 20 ? 2 : id > 1000 ? 100 : (id + 5) / 10;
		if (bl.mode == BL_TABLE) {
			ramp_goal(id / 10.0, 0.0, false);
		} else {
			backlight_set(server->shade_brightness);
		}
		if (bl.mode != BL_TABLE || server->shade_open || server->shade_h > 0) {
			damage(server);
		}
	} else if (sscanf(line, "brightness-auto %d", &id) == 1) {
		/* the light sensor's goal, tenths of a percent: a slow glide here */
		server->shade_brightness = id < 20 ? 2 : id > 1000 ? 100 : (id + 5) / 10;
		if (bl.mode == BL_TABLE) {
			ramp_goal(id / 10.0, BL_AUTO_SPEED, true);
		} else {
			backlight_set(server->shade_brightness);
		}
		if (bl.mode != BL_TABLE || server->shade_open || server->shade_h > 0) {
			damage(server);
		}
	} else if (sscanf(line, "brightness %d", &id) == 1) {
		/* from an ambient light program or settings: 1..100 */
		server->shade_brightness = id < 1 ? 1 : id > 100 ? 100 : id;
		backlight_set(server->shade_brightness);
		/* the panel does the dimming itself: only the shade's slider, if
		 * it is showing, has anything to draw */
		if (bl.mode != BL_TABLE || server->shade_open || server->shade_h > 0) {
			damage(server);
		}
	} else if (sscanf(line, "tone %d", &id) == 1) {
		/* colour temperature in Kelvin; 6500 is none */
		server->tone_k = id;
		server->tone_dirty = true;
		damage(server);
	} else if (sscanf(line, "volume %d", &id) == 1) {
		volume_step(server, id);
	} else if (strcmp(line, "back") == 0) {
		/* what the nav bar's back does to an app in front or keypad (for testing
		 * transitions without a finger on the glass) */
		if (server->locked && server->lock_state == LOCK_KEYPAD && !retro_on(server)) {
			lock_snap_down(server);
		} else if (server->shown) {
			vkbd_send(server, KEY_ESC, false);
		}
	} else if (strcmp(line, "restart") == 0) {
		/* a new display size: greetd starts the session again at it */
		wlr_log(WLR_INFO, "restart asked for");
		wl_display_terminate(server->wl_display);
	} else if (strncmp(line, "proximity ", 10) == 0) {
		/* ztoscsf-sensord, only while a call is up */
		prox_blank_set(server, call_active(server) && strncmp(line + 10, "near", 4) == 0);
	} else if (strncmp(line, "call-active ", 12) == 0) {
		char app[24];
		int on;
		if (sscanf(line + 12, "%23s %d", app, &on) == 2) {
			call_app_set(server, app, on != 0);
		}
	} else if (strncmp(line, "screen off", 10) == 0) {
		screen_set(server, false);
	} else if (strncmp(line, "screen on", 9) == 0) {
		screen_set(server, true);
		activity(server);
	} else if (strncmp(line, "dialog_sensorhub", 16) == 0) {
		dialog_show(server, "ztOSCoreSensorFramework",
			"Sensor hub failed to initialize, please boot into twrp, go to reboot, and select system to hot-boot the sensor hub.",
			"reboot to recovery", "reboot_recovery",
			"stop sensor hub in this boot", "stop_sensorhub");
	} else if (strncmp(line, "dialog_close", 12) == 0) {
		dialog_close(server);
	} else if (strncmp(line, "dialog ", 7) == 0) {
		/* dialog TITLE|TEXT|BTN1:ACT1|BTN2:ACT2 */
		char *f[4] = { line + 7, "", "", "" };
		for (int k = 1; k < 4; k++) {
			char *bar = strchr(f[k - 1], '|');
			if (!bar) break;
			*bar = 0;
			f[k] = bar + 1;
		}
		char b1[64] = "OK", a1[64] = "dismiss", b2[64] = "", a2[64] = "";
		char *c1 = strchr(f[2], ':');
		if (c1) {
			*c1 = 0;
			snprintf(b1, sizeof(b1), "%s", f[2]);
			snprintf(a1, sizeof(a1), "%s", c1 + 1);
		} else if (f[2][0]) {
			snprintf(b1, sizeof(b1), "%s", f[2]);
			snprintf(a1, sizeof(a1), "%s", f[2]);
		}
		char *c2 = strchr(f[3], ':');
		if (c2) {
			*c2 = 0;
			snprintf(b2, sizeof(b2), "%s", f[3]);
			snprintf(a2, sizeof(a2), "%s", c2 + 1);
		} else if (f[3][0]) {
			snprintf(b2, sizeof(b2), "%s", f[3]);
			snprintf(a2, sizeof(a2), "%s", f[3]);
		}
		dialog_show(server, f[0], f[1], b1, a1, b2, a2);
	} else if (strncmp(line, "wifi_suspend on", 15) == 0) {
		server->wifi_suspend = true;
	} else if (strncmp(line, "wifi_suspend off", 16) == 0) {
		server->wifi_suspend = false;
	} else if (strcmp(line, "orient auto") == 0) {
		/* the test override off: the sensor's orientation counts again (with
		 * the `rotation` switch on), and upright without it */
		server->orient_forced = -1;
		wlr_log(WLR_INFO, "orient: auto (rotation %s, lock %s, sensor %d)",
			server->rotation_enabled ? "on" : "off", server->rotation_lock ? "on" : "off",
			server->orient_sensor);
		damage(server);	/* (the next frame turns, if it is to) */
	} else if (sscanf(line, "orient %d", &id) == 1) {
		/* orient 0|90|270: a test override, in the shell's own terms (the
		 * angle the content turns by; 90 = physical top on the viewer's
		 * left). It turns the screen whatever `rotation` and ROTATION LOCK
		 * say; the rest of the policy (locked, an app in front...) holds. */
		if (id == 0 || id == 90 || id == 270) {
			server->orient_forced = id;
			wlr_log(WLR_INFO, "orient: forced %d", id);
			damage(server);
		} else {
			wlr_log(WLR_INFO, "orient: %d is not 0, 90 or 270; ignored", id);
		}
	} else if (strncmp(line, "shadefx", 7) == 0) {
		/* shadefx [scale X] [dim Y]: the action centre's recede and dim at full pull */
		float a, b;
		char k1[8], k2[8];
		int n = sscanf(line, "shadefx %7s %f %7s %f", k1, &a, k2, &b);
		for (int i = 0; i + 1 < n; i += 2) {
			const char *k = i ? k2 : k1;
			float v = i ? b : a;
			if (!strcmp(k, "scale") && v >= 0.5f && v <= 1.0f) server->shade_scale = v;
			if (!strcmp(k, "dim") && v >= 0.0f && v <= 1.0f) server->shade_dim = v;
		}
		wlr_log(WLR_INFO, "shadefx scale %.3f dim %.3f", server->shade_scale, server->shade_dim);
		damage(server);
	} else if (strncmp(line, "tilems", 6) == 0) {
		/* the launch's and the return's times, tuned live: tilems [out|in|gap|app N] */
		char which[8];
		double v;
		if (sscanf(line, "tilems %7s %lf", which, &v) == 2 && v >= 10 && v <= 3000) {
			if (!strcmp(which, "out")) g_tile_out_ms = (float)v;
			else if (!strcmp(which, "in")) g_tile_out_ms = (float)v;	/* (one life: the return mirrors the launch) */
			else if (!strcmp(which, "gap")) g_turn_gap_ms = (float)v;
			else if (!strcmp(which, "app")) g_app_in_ms = (float)v;
		}
		char path[256], text[160];
		snprintf(text, sizeof(text), "tilems out=in %.0f gap %.0f app %.0f (tapped %.0f, start out=back %.0f)\n",
			g_tile_out_ms, g_turn_gap_ms, g_app_in_ms, TILE_TAPPED_LIFE_MS, start_out_ms(server));
		wlr_log(WLR_INFO, "%s", text);
		FILE *f = fopen(runtime_file(path, sizeof(path), "ztmetro-tilems"), "w");
		if (f) {
			fputs(text, f);
			fclose(f);
		}
	} else if (sscanf(line, "orientation %d", &id) == 1) {
		/* ztoscsf-sensord: `orientation N[ instant]`, N the edge pointing up
		 * (see "the view frame" for the mapping). Not listened to with the
		 * `rotation` switch off or ROTATION LOCK on. */
		bool instant = strstr(line, "instant") != NULL;
		if (!server->rotation_enabled || server->rotation_lock) {
			wlr_log(WLR_DEBUG, "orientation %d: not followed (rotation %s, lock %s)", id,
				server->rotation_enabled ? "on" : "off", server->rotation_lock ? "on" : "off");
		} else {
			server->orient_sensor = orient_from_daemon(id, server->orient_sensor);
			server->rot_instant = instant;
			wlr_log(WLR_INFO, "orientation: edge %d up%s -> orient %d", id, instant ? ", instant" : "",
				server->orient_sensor);
			damage(server);
		}
	} else if (strncmp(line, "state", 5) == 0) {
		int mapped = 0;
		struct zt_toplevel *tl;
		wl_list_for_each(tl, &server->toplevels, link) {
			mapped += tl->mapped;
		}
		wlr_log(WLR_INFO, "state: front=%s apps=%d keyboard=%d%s app_height=%.0f scroll=%.0f "
			"page=%.2f list=%.0f/%d editing=%d(%d) menu=%d tiles=%d",
			server->shown ? app_name(server->shown) : "start", mapped,
			server->osk_visible, server->osk_symbols ? "(symbols)" : "",
			app_height(server), server->scroll, server->page, server->list_scroll,
			server->n_items, server->editing, server->edit, server->menu_open, server->n_tiles);
		wlr_log(WLR_INFO, "state: orient=%d sensor=%d forced=%d rotation=%d lock=%d phase=%d "
			"view=%dx%d content=%d,%d %dx%d",
			server->orient, server->orient_sensor, server->orient_forced,
			server->rotation_enabled, server->rotation_lock, server->rot_phase,
			view_w(server), view_h(server), area_x(server), area_y(server),
			area_w(server), area_h(server));
		wlr_log(WLR_INFO, "state: lock_state=%s lock_y=%.1f pc_pad=%d locked=%d pc_typed_len=%zu pc_failures=%d",
			lock_state_name(server->lock_state), server->lock_y, server->pc_pad,
			server->locked, strlen(server->pc_typed), server->pc_failures);
	}
}

static int ctl_readable(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	ssize_t n;
	while ((n = read(fd, server->ctl_buf + server->ctl_len,
			sizeof(server->ctl_buf) - 1 - server->ctl_len)) > 0) {
		server->ctl_len += n;
		server->ctl_buf[server->ctl_len] = 0;
		char *start = server->ctl_buf, *newline;
		while ((newline = strchr(start, '\n'))) {
			*newline = 0;
			if (server->ctl_skip) {
				/* the end of an over-long line: never a command of its own
				 * (it was the text of a message, which must not drive the shell) */
				server->ctl_skip = false;
			} else {
				ctl_command(server, start);
			}
			start = newline + 1;
		}
		server->ctl_len = strlen(start);
		memmove(server->ctl_buf, start, server->ctl_len + 1);
		if (server->ctl_len == sizeof(server->ctl_buf) - 1) {
			/* a line that long is not a command: dropped up to its newline */
			wlr_log(WLR_ERROR, "control pipe: a line over %zu bytes, dropped",
				sizeof(server->ctl_buf) - 1);
			server->ctl_len = 0;
			server->ctl_skip = true;
		}
	}
	return 0;
}

void ctl_init(struct zt_server *server) {
	char path[300];
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	snprintf(path, sizeof(path), "%s/ztmetro.ctl", runtime ? runtime : "/tmp");
	unlink(path);
	if (mkfifo(path, 0600) < 0) {
		wlr_log(WLR_ERROR, "control pipe: %s", strerror(errno));
		return;
	}
	/* read-write, so the pipe never reports end-of-file when a writer leaves */
	server->ctl_fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (server->ctl_fd >= 0) {
		server->ctl_source = wl_event_loop_add_fd(server->loop, server->ctl_fd,
			WL_EVENT_READABLE, ctl_readable, server);
	}
}

