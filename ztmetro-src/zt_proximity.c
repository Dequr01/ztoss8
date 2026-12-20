#include "ztmetro_internal.h"
#include "zt_proximity.h"

/* ---- proximity in a call --------------------------------------------------- */

#define PROX_GUARD_MS	300
void activity(struct zt_server *server);

void prox_blank_set(struct zt_server *server, bool blank) {
	if (blank == server->prox_blank || !server->output || g_nested) {
		return;
	}
	if (blank && !server->screen_on) {
		return;	/* already dark: the power key's business */
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, !blank);
	bool ok = wlr_output_commit_state(server->output->wlr_output, &state);
	wlr_output_state_finish(&state);
	if (!ok) {
		wlr_log(WLR_ERROR, "proximity: could not switch the display %s", blank ? "off" : "on");
		return;
	}
	server->prox_blank = blank;
	wlr_log(WLR_INFO, "proximity: %s", blank ? "blank" : "back");
	if (blank) {
		/* fingers on the glass as the ear came: cancelled, not lifted */
		for (int i = 0; i < MAX_TOUCH; i++) {
			if (server->touches[i].used) {
				touch_end(server, server->touches[i].id, now_ms(), true);
			}
		}
		return;
	}
	server->prox_guard_until = (now_ms() + PROX_GUARD_MS) | 1;
	if (bl.mode == BL_TABLE && ramp.goal > 0.0) {
		ramp_snap(ramp.goal);
	} else {
		backlight_set(server->shade_brightness);
	}
	activity(server);
	damage(server);
}

bool prox_touch_blocked(struct zt_server *server) {
	if (server->prox_blank) {
		return true;
	}
	if (server->prox_guard_until && (int32_t)(now_ms() - server->prox_guard_until) < 0) {
		return true;
	}
	server->prox_guard_until = 0;
	return false;
}

bool call_active(struct zt_server *server) {
	if (server->call_modem) {
		return true;
	}
	for (int i = 0; i < 4; i++) {
		if (server->call_apps[i][0]) {
			return true;
		}
	}
	return false;
}

/* Tell ztoscsf-sensord whether proximity is wanted: on a change, and again
 * (cheap, idempotent) on each modem read while a call is up, for a sensord
 * that restarted. */
void call_update(struct zt_server *server, bool again) {
	bool on = call_active(server);
	if (server->call_told != (on ? 1 : 2) || (on && again)) {
		if (server->call_told != (on ? 1 : 2)) {
			wlr_log(WLR_INFO, "call %s: proximity %s", on ? "up" : "over", on ? "on" : "off");
		}
		server->call_told = on ? 1 : 2;
		pipe_tell("/run/ztoscsf-sensord.ctl", on ? "call on\n" : "call off\n");
	}
	if (!on) {
		prox_blank_set(server, false);
	}
}

/* "call-active APP 1|0": an app (zrn-whatsapp, a Waydroid bridge) says it has a call */
void call_app_set(struct zt_server *server, const char *app, bool on) {
	int free_slot = -1;
	for (int i = 0; i < 4; i++) {
		if (server->call_apps[i][0] && !strcmp(server->call_apps[i], app)) {
			if (!on) {
				server->call_apps[i][0] = 0;
			}
			call_update(server, false);
			return;
		}
		if (!server->call_apps[i][0] && free_slot < 0) {
			free_slot = i;
		}
	}
	if (on && free_slot >= 0) {
		snprintf(server->call_apps[free_slot], sizeof(server->call_apps[0]), "%s", app);
	}
	call_update(server, false);
}

/* Something was touched or pressed: put the sleep timer back to the start.
 * Re-armed at most once a second, however many events a drag produces. */
void activity(struct zt_server *server) {
	uint32_t now = now_ms();
	if (!server->idle_timer || (server->idle_armed_ms && now - server->idle_armed_ms < 1000)) {
		return;
	}
	server->idle_armed_ms = now ? now : 1;
	wl_event_source_timer_update(server->idle_timer, server->screen_timeout * 1000);
	if (server->idle_notifier) {
		wlr_idle_notifier_v1_notify_activity(server->idle_notifier, server->seat);
	}
}

/* An Android app in front keeps its screen on (FLAG_KEEP_SCREEN_ON, as a map
 * does while it navigates). Waydroid does not pass that on; the location
 * bridge (android/waydroid/location) looks at Android's wake locks while it
 * serves location to a shown app and touches ztos-waydroid-keep-screen every
 * 15 s while one is held, so a stale file counts for nothing. */
static bool waydroid_keeps_screen_on(struct zt_server *server) {
	const char *id = server->shown && server->shown->xdg_toplevel ?
		server->shown->xdg_toplevel->app_id : NULL;
	if (!id || strncmp(id, "waydroid.", 9) || server->locked) return false;
	char path[256];
	struct stat st;
	if (stat(runtime_file(path, sizeof(path), "ztos-waydroid-keep-screen"), &st) != 0) return false;
	time_t age = time(NULL) - st.st_mtime;
	return age >= 0 && age < 40;
}

int idle_fired(void *data) {
	struct zt_server *server = data;
	if (server->screen_timeout > 0) {
		if (server->prox_blank) {	/* at the ear: no lock in the middle of a call */
			wl_event_source_timer_update(server->idle_timer, ZT_TIMER_IDLE_DIM_MS);
			return 0;
		}
		if (server->screen_on && waydroid_keeps_screen_on(server)) {
			/* look again soon: the screen sleeps once the app lets go */
			wl_event_source_timer_update(server->idle_timer, ZT_TIMER_IDLE_DIM_MS);
			return 0;
		}
		screen_set(server, false);
	}
	return 0;
}

