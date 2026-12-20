#include "ztmetro_internal.h"
#include "zt_perf.h"
#include "zt_input.h"

/* ---- touch --------------------------------------------------------------- */

static struct touch_point *touch_find(struct zt_server *server, int32_t id, bool create) {
	struct touch_point *spare = NULL;
	for (int i = 0; i < MAX_TOUCH; i++) {
		if (server->touches[i].used && server->touches[i].id == id) {
			return &server->touches[i];
		}
		if (!server->touches[i].used && !spare) {
			spare = &server->touches[i];
		}
	}
	if (create && spare) {
		memset(spare, 0, sizeof(*spare));
		spare->used = true;
		spare->id = id;
		return spare;
	}
	return NULL;
}

/* Where the app in front has its surface origin: its window geometry's top
 * left sits at the top left of the app area. */
void app_origin(struct zt_toplevel *toplevel, double *x, double *y) {
	struct wlr_box *geo = &toplevel->xdg_toplevel->base->geometry;
	*x = -geo->x;
	*y = STATUS_H - geo->y;
}

static struct wlr_surface *surface_at(struct zt_server *server, double x, double y,
		double *sx, double *sy) {
	if (!server->shown) {
		return NULL;
	}
	if (server->shown->awaiting) {
		return NULL;	/* still behind "Loading...": nothing of it to touch */
	}
	double ox, oy, dx, fit = app_draw_fit(server, server->shown, &dx);
	app_origin(server->shown, &ox, &oy);
	/* (x, y): view points; the app's area starts at (area_x, area_y). The
	 * STATUS_H after the fit only undoes app_origin's own. */
	return wlr_xdg_surface_surface_at(server->shown->xdg_toplevel->base,
		(x - area_x(server) - dx) / fit - ox, (y + server->app_lift - area_y(server)) / fit + STATUS_H - oy, sx, sy);
}

/* A point of the view in Start's own content (where tiles are placed):
 * upright Start scrolls down, in landscape across. */
static void start_content(struct zt_server *server, double x, double y, double *cx, double *cy) {
	if (start_land(server)) {
		*cx = x - land_start_x(server) + server->scroll;
		*cy = y - area_y(server);
	} else {
		*cx = x;
		*cy = y - STATUS_H + server->scroll;
	}
}

static int tile_at(struct zt_server *server, double x, double y) {
	double cx, cy;
	start_content(server, x, y, &cx, &cy);
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		if (cx >= t->x && cx < t->x + t->w && cy >= t->y && cy < t->y + t->h) {
			return i;
		}
	}
	return -1;
}

/* A pressed tile leans toward the finger and sinks a little; pressed near its
 * middle it only sinks. */
void tile_press(struct zt_server *server, int index, double x, double y) {
	struct tile *t = &server->tiles[index];
	/* Windows Phone's magnetic tilt (startmenu.dll MagneticTilt.uix): the
	 * lean grows with how far off centre the finger is, (|nx| + |ny|) of
	 * 25% of a radian, and both lean and sink fade out MAGNET_RANGE from the
	 * middle; in, linearly, over 75 ms (lean) and 90 ms (sink) */
	double cx, cy;
	start_content(server, x, y, &cx, &cy);
	double dx = cx - (t->x + t->w / 2.0), dy = cy - (t->y + t->h / 2.0);
	double nx = dx / t->w, ny = dy / t->h, dist = hypot(dx, dy);
	double fall = dist < MAGNET_RANGE ? 1.0 - dist / MAGNET_RANGE : 0.0;
	double deg = 0.25 * (fabs(nx) + fabs(ny)) * fall * 57.29578, len = hypot(nx, ny);
	double lx = len > 1e-6 ? nx / len : 0, ly = len > 1e-6 ? ny / len : 0;
	animate(server, &t->tilt_y, (float)(lx * deg), ZT_ANIM_TILE_TILT_MS, 0, true);
	animate(server, &t->tilt_x, (float)(ly * deg), ZT_ANIM_TILE_TILT_MS, 0, true);
	animate(server, &t->press, (float)(1.0 - MAGNET_SINK * fall), ZT_ANIM_TILE_PRESS_MS, 0, true);
}

/* The action centre's quick actions answer a finger the same way. `y` is in
 * the panel's own coordinates. */
static void shade_tile_press(struct zt_server *server, int index, double x, double y) {
	double tx, ty, tw, th;
	shade_tile_rect(server, index, &tx, &ty, &tw, &th);
	double fx = (x - tx) / tw * 2 - 1, fy = (y - ty) / th * 2 - 1;
	if (fabs(fx) < 0.25 && fabs(fy) < 0.25) {
		fx = fy = 0;
	}
	animate(server, &server->shade_tilt_y[index], (float)(fx * TILT_DEG), TILT_IN_MS, 0, false);
	animate(server, &server->shade_tilt_x[index], (float)(fy * TILT_DEG), TILT_IN_MS, 0, false);
	animate(server, &server->shade_press[index], 0.97f, TILT_IN_MS, 0, false);
}

static void shade_tile_release(struct zt_server *server, int index) {
	animate(server, &server->shade_tilt_y[index], 0.0f, TILT_OUT_MS, 0, false);
	animate(server, &server->shade_tilt_x[index], 0.0f, TILT_OUT_MS, 0, false);
	animate(server, &server->shade_press[index], 1.0f, TILT_OUT_MS, 0, false);
}

static void tile_release_after(struct zt_server *server, int index, uint32_t delay) {
	struct tile *t = &server->tiles[index];
	/* back up on Windows Phone's Log(10): fast, then slower and slower */
	animate_wplog(server, &t->tilt_y, 0.0f, TILT_OUT_MS, delay, 10.0f);
	animate_wplog(server, &t->tilt_x, 0.0f, TILT_OUT_MS, delay, 10.0f);
	animate_wplog(server, &t->press, 1.0f, TILT_OUT_MS, delay, 10.0f);
}

void tile_release(struct zt_server *server, int index) {
	tile_release_after(server, index, 0);
}

static double next_key_weight(const char *prefix, char next) {
    static const char *const words[] = {
        "the", "this", "that", "there", "thanks", "thank", "they", "then", "think",
        "hello", "hey", "how", "have", "happy", "here", "help", "home",
        "you", "your", "yes", "yeah", "what", "where", "when", "why", "with", "will",
        "would", "want", "was", "were", "good", "great", "going", "got", "get",
        "and", "are", "all", "about", "also", "can", "could", "come", "call",
        "please", "people", "phone", "play", "okay", "only", "one", "our", "out",
        "not", "now", "need", "nice", "no", "love", "like", "let", "later",
        "see", "soon", "sorry", "some", "sure", "send", "something", "really",
        "right", "remember", "tomorrow", "today", "time", "take", "tell", "talk",
        "from", "for", "fine", "friend", "but", "back", "because", "before",
        "message", "music", "more", "morning", "my", "me", "meet", "make",
        "just", "know", "keep", "is", "it", "in", "if", "im", "its", "dont" };
    size_t n = strlen(prefix);
    if (!n || n > 24) return 0;
    int total = 0, matches = 0;
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
        if (!strncmp(words[i], prefix, n) && strlen(words[i]) > n) {
            total++; if (words[i][n] == next) matches++;
        }
    }
    return total ? (double)matches / total : 0;
}

/* (x, y): view points; the keyboard spans the apps' area at its foot */
static int key_at(struct zt_server *server, double x, double y) {
    x -= area_x(server);
    y -= osk_top(server);
    if (x < 0 || x >= area_w(server) || y < 0 || y >= server->osk_h) return -1;
    int nearest = -1;
    double best = 1e9;
    for (int i = 0; i < server->n_keys; i++) {
        struct osk_key *key = &server->keys[i];
        double dx = (x - key->x - key->w / 2) / (key->w / 2 + KEY_GAP / 2);
        double dy = (y - key->y - key->h / 2) / (key->h / 2 + KEY_GAP / 2);
        if (fabs(dx) < .6 && fabs(dy) < .6) return i;
        double score = dx * dx + dy * dy;
        if (!server->osk_symbols && !server->osk_emoji && !server->osk_ctrl && !server->osk_alt &&
                key->action == ACT_CHAR && key->label && !key->label[1])
            score -= .5 * next_key_weight(server->key_prefix, key->label[0]);
        if (score < best) { best = score; nearest = i; }
    }
    return nearest;
}

void touch_begin(struct zt_server *server, int32_t id, double px, double py, uint32_t time) {
	double x, y;
	if (prox_touch_blocked(server)) {
		return;	/* at the ear, or just away from it: a cheek is not a finger */
	}
	phys_to_view(server, px, py, &x, &y);
	if (server->boot_logo_stage) {
		server->boot_logo_stage = 0;
		server->start_t = 1.0f;
		start_turn(server, false, 0);
		wlr_log(WLR_INFO, "boot logo: skipped by input");
		damage(server);
		return;
	}
	if (!server->screen_on) {
		return;	/* asleep: the glass does nothing until the power key */
	}
    if (!server->locked && server->android_compiling && server->pending_pid > 0 && !server->shown) {
        /* (draw_loading's "Compiling" panel, in the apps' area of the view) */
        float mid = area_y(server) + area_h(server) / 2.0f;
        double ax = x - area_x(server);
        if (ax >= 20 && ax <= 140 && y >= mid + 55 && y <= mid + 99) {
            pid_t job = server->pending_pid;
            /* Shell launches have a dedicated session/process group. */
            kill(-job, SIGTERM);
            kill(job, SIGTERM);
            server->pending_pid = 0;
            server->pending_command[0] = 0;
            server->android_compiling = false;
            server->loading_since = 0;
            wl_event_source_timer_update(server->launch_timer, 0);
            start_turn(server, false, 0);
            damage(server);
            return;
        }
    }
	activity(server);
	struct touch_point *p = touch_find(server, id, true);
	if (!p) {
		return;
	}
	p->x0 = p->x = x;
	p->y0 = p->y = y;
	p->px0 = p->px = px;
	p->py0 = p->py = py;
	p->scroll0 = server->scroll;
	if (server->show_touches) {
		damage(server);
	}
	if (server->rot_phase != ROT_IDLE) {
		p->role = ROLE_NONE;	/* the screen is turning: nothing is where it looks */
		return;
	}
	if (server->sensorhub_fail_screen) {
		/* (an upright screen of its own: the glass's points) */
		double pad = 28.0, btn_h = 48.0;
		double content_w = server->width - 2 * pad;
		double btn_y2 = server->height - NAV_H - 16.0 - btn_h;
		double btn_y1 = btn_y2 - 14.0 - btn_h;
		if (px >= pad && px <= pad + content_w) {
			if (py >= btn_y1 && py <= btn_y1 + btn_h) {
				hap(server, HAP_TAP, HG_SYSTEM);
				run_detached("/bin/sh", "-c", "sudo -n systemctl reboot --reboot-argument=recovery 2>/dev/null || reboot recovery 2>/dev/null || reboot 2>/dev/null", NULL);
				p->role = ROLE_NONE;
				return;
			} else if (py >= btn_y2 && py <= btn_y2 + btn_h) {
				hap(server, HAP_TAP, HG_SYSTEM);
				server->sensorhub_fail_screen = false;
				server->boot_skip_sensorhub = true;
				server->boot_check_timer = wl_event_loop_add_timer(server->loop, boot_check_sensorhub, server);
				wl_event_source_timer_update(server->boot_check_timer, ZT_TIMER_BOOT_POLL_MS);
				damage(server);
				p->role = ROLE_NONE;
				return;
			}
		}
		p->role = ROLE_NONE;
		return;
	}
	if (server->splash) {
		p->role = ROLE_NONE;
		return;
	}
    if (server->auth_active && py >= server->height-NAV_H) { p->role = ROLE_NONE; return; }
	if (server->dialog_open && server->dialog_y > (float)-server->dialog_h + 10.0f &&
            !(server->auth_active && server->osk_visible && y >= view_h(server)-inset_bottom(server)-server->osk_h)) {
		if (y >= server->dialog_y && y <= server->dialog_y + server->dialog_h) {
			double dy = y - server->dialog_y;
			double pad = 24.0, btn_gap = 12.0;
			double content_w = area_w(server) - 2 * pad;
			double dx = x - area_x(server);	/* the dialog spans the apps' area */
			if (server->dialog_btn2[0]) {
				if (server->dialog_stacked) {
					if (dx >= pad && dx <= pad + content_w) {
						if (dy >= server->dialog_btn_y && dy <= server->dialog_btn_y + server->dialog_btn_h) {
							hap(server, HAP_TAP, HG_SYSTEM);
							dialog_handle_action(server, server->dialog_act1);
							dialog_close(server);
							p->role = ROLE_NONE;
							return;
						} else if (dy >= server->dialog_btn_y + server->dialog_btn_h + 12.0 &&
								   dy <= server->dialog_btn_y + 2 * server->dialog_btn_h + 12.0) {
							hap(server, HAP_TAP, HG_SYSTEM);
							dialog_handle_action(server, server->dialog_act2);
							dialog_close(server);
							p->role = ROLE_NONE;
							return;
						}
					}
				} else {
					double btn_w = (content_w - btn_gap) / 2.0;
					if (dy >= server->dialog_btn_y && dy <= server->dialog_btn_y + server->dialog_btn_h) {
						if (dx >= pad && dx <= pad + btn_w) {
							hap(server, HAP_TAP, HG_SYSTEM);
							dialog_handle_action(server, server->dialog_act1);
							dialog_close(server);
							p->role = ROLE_NONE;
							return;
						} else if (dx >= pad + btn_w + btn_gap && dx <= pad + 2 * btn_w + btn_gap) {
							hap(server, HAP_TAP, HG_SYSTEM);
							dialog_handle_action(server, server->dialog_act2);
							dialog_close(server);
							p->role = ROLE_NONE;
							return;
						}
					}
				}
			} else {
				if (dy >= server->dialog_btn_y && dy <= server->dialog_btn_y + server->dialog_btn_h) {
					if (dx >= pad && dx <= pad + content_w) {
						hap(server, HAP_TAP, HG_SYSTEM);
						dialog_handle_action(server, server->dialog_act1);
						dialog_close(server);
						p->role = ROLE_NONE;
						return;
					}
				}
			}
		} else if (y > server->dialog_y + server->dialog_h) {
			/* Tap on dim area below dialog closes it, exactly as in ztOS python SDK mousePressEvent */
			hap(server, HAP_TAP, HG_SYSTEM);
			dialog_close(server);
		}
		p->role = ROLE_NONE;
		return;
	}
	/* (turned, the banners span the apps' area only: the bars beside them
	 * keep their own touches) */
	bool in_area = server->orient == 0 || (x >= area_x(server) && x < area_x(server) + area_w(server));
	if (server->volume_y > -10.0f && y < banner_h(server) && !server->locked && in_area) {
		double bxv = x - area_x(server), vw = area_w(server);
		if (y < VOLUME_DUAL_H) {
			bool is_media = (y >= 54.0);
			double f = (bxv - ZT_MARGIN_VOL) / fmax(1.0, vw - 2.0 * ZT_MARGIN_VOL);
			if (f < 0.0) f = 0.0;
			if (f > 1.0) f = 1.0;
			int lv = (int)round(f * VOLUME_MAX);
			server->volume_is_media = is_media;
			if (is_media) {
				server->volume = lv;
				config_keep("media_volume", (lv * 100 + VOLUME_MAX - 1) / VOLUME_MAX);
				char pct[16];
				snprintf(pct, sizeof(pct), "%d%%", lv * 100 / VOLUME_MAX);
				run_detached("wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", pct);
			} else {
				server->ring_volume = lv;
				config_keep("ring_volume", (lv * 100 + VOLUME_MAX - 1) / VOLUME_MAX);
			}
			hap(server, HAP_TICK, HG_SYSTEM);
			draw_volume(server);
			damage(server);
		} else if (y < VOLUME_DUAL_H + VOLUME_CTRL_H) {
			double bw = 36.0, bx = vw - ZT_MARGIN_VOL - 2.0 * bw;
			if (bxv < vw * 0.45) {
				server->haptics_enabled = !server->haptics_enabled;
				config_keep("haptics", server->haptics_enabled ? 1 : 0);
				hap(server, HAP_TAP, HG_SYSTEM);
				draw_volume(server);
				damage(server);
			} else if (server->media && bxv >= bx) {
				int k = (int)((bxv - bx) / bw);
				hap(server, HAP_TAP, HG_SYSTEM);
				run_detached("playerctl", k == 0 ? "play-pause" : "next", NULL, NULL);
				if (k == 0) {
					server->media_playing = !server->media_playing;
					draw_volume(server);
					damage(server);
				}
			}
		} else if (bxv >= vw - ZT_MARGIN_VOL - 52.0) {
			volume_hide(server);
			p->role = ROLE_NONE;
			return;
		} else {
			hap(server, HAP_TAP, HG_SYSTEM);
			output_next(server);
			draw_volume(server);
			damage(server);
		}
		wl_event_source_timer_update(server->volume_timer, ZT_TIMER_VOL_HIDE_MS);
		p->role = ROLE_NONE;
		return;
	}
	if (server->toast_y > 0.5f && y < TOAST_H && in_area) {
		/* a finger on a notification's banner puts it away, and opens it
		 * if its sender can (behind the lock, it stays in the list) */
		if (!g_sys_toast[0] && !server->locked && server->n_notes > 0 && server->notes[0].nid) {
			note_invoke(server->notes[0].nid);
			note_remove(server, 0);
		}
		wl_event_source_timer_update(server->toast_timer, 0);
		toast_hide(server);
		p->role = ROLE_NONE;
		return;
	}
	if (server->call_over_lock && server->shown && server->shown->mapped &&
			server->shown->xdg_toplevel->app_id &&
			!strcmp(server->shown->xdg_toplevel->app_id, "ztphone")) {
		double sx, sy;
		struct wlr_surface *surface = surface_at(server, x, y, &sx, &sy);
		if (surface) {
			p->role = ROLE_CLIENT;
			p->ox = sx; p->oy = sy;
			p->fit = app_fit(server, server->shown);
			wlr_seat_touch_notify_down(server->seat, surface, time, id, sx, sy);
			wlr_seat_touch_notify_frame(server->seat);
		} else p->role = ROLE_NONE;
		return;
	}
	if (server->locked) {
		/* (the lock is upright on the glass in every orientation) */
		p->role = ROLE_LOCK;	/* nothing under it can be reached */
		p->index = -1;
		if (!retro_on(server)) {
			if (server->lock_state == LOCK_KEYPAD) {
				if (NAV_H > 0 && py >= server->height - NAV_H) {
					p->role = ROLE_NAV;
					p->index = (int)(px / (server->width / 3.0));
					if (p->index > NAV_SEARCH) p->index = NAV_SEARCH;
					server->nav_pressed = p->index;
					draw_nav(server);
					hap(server, HAP_TAP, HG_NAV);
					return;
				}
				pc_touch_down(server, p, px, py);
				return;
			}
			if (server->lock_state == LOCK_LOCKED_IDLE && server->media &&
					py >= LOCK_MEDIA_Y && py < LOCK_MEDIA_Y + LOCK_MEDIA_H) {
				double bw = 44.0, bx = (server->width - 12.0) - 8.0 - 3.0 * bw;
				if (px >= bx && px < bx + 3.0 * bw) {
					int k = (int)((px - bx) / bw);
					if (k >= 0 && k <= 2) {
						p->index = 200 + k;
						return;
					}
				}
			}
			lock_drag_begin(server, p, py);
			return;
		}
		if (retro_on(server)) {
			/* the DotMatrix lock: only its box unlocks, swiped across */
			float x0, y0, x1, y1;
			dm_launcher_unlock_box(server->dm, &x0, &y0, &x1, &y1);
			if (px >= x0 - 12 && px <= x1 && py >= y0 - 16 && py <= y1 + 16) p->index = 1;
		}
		return;
	}

	if (server->switcher && py < server->height - NAV_H) {	/* (off the nav bar, on the glass) */
		p->role = ROLE_SWITCH;
		p->index = card_at(server, x, y);
		p->axis = 0;
		/* a row still on its way stops under the finger */
		server->switch_moving = false;
		server->switch_v = 0;
		snap(server, &server->switch_x, server->switch_x);
		p->scroll0 = server->switch_x;
		p->lx = x;
		p->ly = y;
		p->vx = p->vy = 0;
		p->t_last = time;
		return;
	}
	if (server->shade_open && py < server->height - NAV_H) {
		/* the panel is down: its buttons, or a drag to push it back up.
		 * (The action centre is still drawn on the glass: its points.) */
		p->role = ROLE_SHADE;
		double panel_x = px, panel_y = py - (server->shade_h - SHADE_MAX_H), list_at = py;
		bool on_panel = true;
		if (server->orient != 0) {
			/* turned: the side sheet, in its own points (its notifications
			 * scroll down the view, its pull runs on the glass) */
			double w = server->width, r = fmin(server->shade_h, w + SHADE_HANDLE);	/* (shade_sheet_draw's) */
			panel_x = x - shade_sheet_x0(server);
			panel_y = y;
			list_at = y;
			bool from_left = server->orient != 270;
			/* the uncovered part and the bar riding its edge */
			on_panel = from_left ? panel_x >= 0 && panel_x < r : panel_x >= w - r && panel_x < w;
			bool on_bar = from_left ? panel_x >= r - SHADE_HANDLE - 14 : panel_x < w - r + SHADE_HANDLE + 14;
			if (on_panel && on_bar) {
				panel_x = -1;	/* (its bar: moves it, as upright) */
			}
		}
		p->index = !on_panel ? -1 : panel_x < 0 && server->orient != 0 ? 10 : shade_hit(server, panel_x, panel_y);
		server->shade_pressed = p->index;
		if (p->index >= 0 && p->index < 8) {
			shade_tile_press(server, p->index, panel_x, panel_y);
		} else if (p->index == 14) {
			shade_brightness_at(server, panel_x);
		}
		p->scroll0 = server->shade_h;
		/* a drag that starts over the notifications scrolls them (see
		 * touch_update); one that starts anywhere else, or on the bar,
		 * moves the panel */
		p->axis = 0;
		p->holding = false;
		p->on_list = server->n_notes > 0 && p->index != 10 && on_panel && panel_y >= server->note_top &&
			panel_y < server->note_top + server->note_view;
		p->lx = px;
		p->ly = list_at;	/* (the list's axis: the glass upright, the view turned) */
		p->t_last = time;
		p->vx = p->vy = 0;
		p->gx = server->note_scroll;
		if (p->on_list && fabsf(server->note_v) > 0.4f) {
			/* a finger on a list that is coasting stops it, and is not a tap */
			server->note_v = 0;
			p->index = -1;
			server->shade_pressed = -1;
		}
		damage(server);
		return;
	}
	if (!server->shade_open && py <= STATUS_H + 12) {
		/* pulling it down, from the status bar on the glass: bring its
		 * contents up to date once, now */
		p->role = ROLE_SHADE;
		p->index = -1;
		p->on_list = false;
		p->axis = 0;
		p->holding = false;
		p->scroll0 = server->shade_h;
		if (server->shade_h < 1.0f) {
			server->note_scroll = 0;	/* it opens at the newest */
			server->note_v = 0;
		}
		p->down_ms = now_ms();
		server->shade_wifi = wifi_up();
		modem_read(server);
		server->shade_airplane = server->cell_airplane;
		/* the panel again only if what it shows has changed since it was
		 * last drawn (every change draws it at once anyway): painting it
		 * here made the pull's first frame 44-99 ms (2026-11-22) */
		if (server->shade_layer.tex && (server->shade_sig == shade_panel_sig(server) ||
				(server->shade_row && server->peek_sig == shade_panel_sig(server) && !retro_on(server) &&
				server->shade_sig_rest == shade_panel_sig_gen(server, 0)))) {
			/* (or the panel with the row over it, both as they are now) */
			draw_shade_tiles(server);
			notes_build(server);
		} else if (server->shade_sig_rest == shade_panel_sig_gen(server, 0) && server->shade_layer.tex &&
				!retro_on(server)) {
			/* only the status row has changed (the data arrows come and go
			 * all through a chat's traffic): that row alone, over the
			 * panel's, as while an icon moves (shade_row); the panel
			 * itself drawn again once the pull is over. Drawn here whole,
			 * the pull's first frame took 45-65 ms (2026-11-22) */
			draw_shade_tiles(server);
			notes_build(server);
			shade_row_paint(server);
			server->shade_row_only = true;
			if (!server->shade_later) {
				server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
			}
			if (server->shade_later) wl_event_source_timer_update(server->shade_later, ZT_TIMER_SHADE_LATE_MS);
		} else {
			wlr_log(WLR_INFO, "shade: drawn whole at the pull (tex %u, row sig %s, rest sig %s)",
				server->shade_layer.tex, server->shade_sig == shade_panel_sig(server) ? "same" : "changed",
				server->shade_sig_rest == shade_panel_sig_gen(server, 0) ? "same" : "changed");
			draw_shade(server);
		}
		/* resting on it instead of pulling: the second line only */
		wl_event_source_timer_update(server->long_press_timer, PEEK_HOLD_MS);
		return;
	}

	if (py >= server->height - NAV_H) {
		/* the nav bar: its buttons stay where they are on the glass */
		p->role = ROLE_NAV;
		p->index = (int)(px / (server->width / 3.0));
		if (p->index > NAV_SEARCH) {
			p->index = NAV_SEARCH;
		}
		server->nav_pressed = p->index;
		draw_nav(server);
		hap(server, HAP_TAP, HG_NAV);
		wl_event_source_timer_update(server->long_press_timer, LONG_PRESS_MS);
		return;
	}
	if (server->osk_visible && y >= osk_top(server)) {
        if (server->osk_cursor_touch) {
            p->role = ROLE_NONE;
            return;
        }
        double dot_y = osk_top(server) + osk_dot_y(server);
        if (!server->auth_active && hypot(x - area_x(server) - osk_dot_x(server), y - dot_y) <= 14) {
            /* Existing key contacts must not commit when trackpad mode starts. */
            for (int i = 0; i < MAX_TOUCH; i++)
                if (server->touches[i].used && server->touches[i].role == ROLE_KEY)
                    server->touches[i].role = ROLE_NONE;
            p->role = ROLE_CURSOR;
            p->down_ms = now_ms();
            server->osk_cursor_touch = p;
            server->osk_pressed = -1;
            draw_osk(server);
            wl_event_source_timer_update(server->long_press_timer, LONG_PRESS_MS);
            return;
        }
		p->role = ROLE_KEY;
		p->index = key_at(server, x, y);
		server->osk_pressed = p->index;
		if (p->index >= 0) keyboard_sound(server, &server->keys[p->index]);
		server->repeated = false;
		server->repeat_index = -1;
		if (p->index >= 0 && server->keys[p->index].keycode == KEY_BACKSPACE) {
			server->repeat_index = p->index;
			wl_event_source_timer_update(server->key_repeat_timer, KEY_REPEAT_DELAY_MS);
		}
		draw_osk(server);
		hap(server, HAP_KEY, HG_KEYS);
		return;
	}
	if (server->hyper) {
		p->role = ROLE_HYPER;
		server->hyper_scroll0 = server->hyper_scroll;
		return;
	}
	if (!server->shown && retro_on(server)) {
		p->role = ROLE_RETRO;
		int fingers = 0;
		for (int i = 0; i < MAX_TOUCH; i++) {
			fingers += server->touches[i].used && server->touches[i].role == ROLE_RETRO;
		}
		/* one finger is the launcher's; more are a gesture (three up: its settings) */
		/* (DotMatrix is never turned: the glass's points) */
		dm_launcher_touch(server->dm, fingers == 1 ? DM_TOUCH_DOWN : DM_TOUCH_CANCEL, (float)px, (float)py, wall_ms());
		damage(server);
		return;
	}
	if (!server->shown) {
		p->role = ROLE_START;
		p->index = -1;
		p->axis = 0;
		p->page0 = -1;
		/* a page on its way belongs to where it is going */
		p->on_list = (server->page_moving ? server->page_to : anim_target(server, &server->page)) > 0.5f;
		p->lx = x;
		p->ly = y;
		p->t_last = time;
		p->down_ms = now_ms();
		if (server->menu_open) {
			p->role = ROLE_MENU;	/* its one entry, or anywhere else to put it away */
			return;
		}
		if (server->board_state) {
			p->role = ROLE_BOARD;	/* the letters take every finger */
			return;
		}
		if (!server->start_back && server->start_t > 0.01f) {
			return;	/* Start is on its way out */
		}
		if (start_land(server) && !p->on_list && server->cf_n > 0 && server->split_t > 0.5f) {
			/* the divider (its generous reach either side): dragged, it
			 * moves; nothing else does */
			double bar = area_x(server) + cf_width(server) * server->split_t;
			bool on_bar = x >= bar && x <= bar + CF_DIVIDER_W;
			bool reach = x >= bar - CF_DIVIDER_HIT && x <= bar + CF_DIVIDER_W + CF_DIVIDER_HIT;
			/* (beside the bar itself, a tile or a rail icon under the
			 * finger is theirs: its tap, Start's scroll, the rail's) */
			if (reach && !on_bar && (x > bar ? tile_at(server, x, y) >= 0 :
					server->cf_rail && rail_icon_at(server, x, y) >= 0)) {
				reach = false;
			}
			if (on_bar || reach) {
				p->role = ROLE_DIVIDER;
				p->scroll0 = server->cf_w;
				server->cf_w_moving = false;
				server->cf_w_v = 0;
				server->cf_sweep_landing = false;
				return;
			}
		}
		if (start_land(server) && !p->on_list && server->cf_n > 0 && server->split_t > 0.5f &&
				x >= area_x(server) && x < land_start_x(server)) {
			/* the cover-flow: its cards dragged across, one tapped, the
			 * middle one thrown up; a row still moving stops under the finger */
			p->role = ROLE_COVER;
			p->index = server->cf_rail ? rail_icon_at(server, x, y) : cf_card_at(server, x, y);
			p->axis = 0;
			server->cf_moving = false;
			server->cf_v = 0;
			server->rail_v = 0;
			anim_stop(server, &server->cf_x);	/* (a sweep too, queued part and all) */
			damage(server);
			p->scroll0 = server->cf_rail ? server->rail_scroll : server->cf_x;
			p->lx = x;
			p->ly = y;
			p->vx = p->vy = 0;
			p->t_last = time;
			return;
		}
		/* a finger on a list that is coasting stops it, and is not a tap. Only
		 * a glide that can be seen counts (400 points a second): at 0.1 a list
		 * that had all but stopped after a scroll ate the next tap, its dip
		 * and its launch */
		float *v = p->on_list ? &server->list_v : &server->scroll_v;
		bool coasting = fabsf(*v) > 0.4f;
		if (perflog()) wlr_log(WLR_INFO, "touch on %s: v %.3f%s", p->on_list ? "list" : "Start", *v,
			coasting ? " (coasting: stopped, not a tap)" : "");
		*v = 0;
		p->scroll0 = p->on_list ? server->list_scroll : server->scroll;
		if (coasting) {
			return;
		}
		if (p->on_list && !server->searching && header_at(server, x, y)) {
			p->badge = 5;	/* a letter's square */
		} else if (p->on_list && !server->searching &&
				hypot(x - area_x(server) - SEARCH_X, y - (search_box_y(server) + ROUND / 2.0)) < ROUND) {
			p->badge = 4;	/* the search button */
		} else if (!p->on_list && !server->editing && server->n_items > 0 && (start_land(server) ?
				/* landscape: after the last tile (render_frame) */
				hypot(x - (server->arrow_x + land_start_x(server) - server->scroll + ROUND / 2.0),
					y - (server->arrow_y + area_y(server) + ROUND / 2.0)) < ROUND :
				hypot(x - (server->width - 2 * round(server->width * 0.02) - ROUND / 2.0),
					y - (server->arrow_y + STATUS_H - server->scroll + ROUND / 2.0)) < ROUND)) {
			p->badge = 3;	/* the arrow into the list */
		} else if (p->on_list) {
			p->index = item_at(server, x, y);
			if (p->index >= 0) {
				p->press_shown = false;	/* leans in after PRESS_DELAY_MS, if still */
				wl_event_source_timer_update(server->press_timer, PRESS_DELAY_MS);
				wl_event_source_timer_update(server->long_press_timer, LONG_PRESS_MS);
			}
		} else if (server->editing) {
			p->badge = badge_at(server, x, y);
			if (!p->badge && tile_at(server, x, y) == server->edit && !server->drag_touch) {
				/* the tile that is up: taken hold of again */
				struct tile *t = &server->tiles[server->edit];
				p->dragging = true;
				p->gx = x - t->x;
				p->gy = y - STATUS_H + server->scroll - t->y;
				server->drag_touch = p;
			}
		} else {
			p->index = tile_at(server, x, y);
			if (p->index >= 0) {
				p->press_shown = false;	/* leans in after PRESS_DELAY_MS, if still */
				wl_event_source_timer_update(server->press_timer, PRESS_DELAY_MS);
				wl_event_source_timer_update(server->long_press_timer, LONG_PRESS_MS);
			}
		}
		return;
	}
	if (x <= area_x(server) + EDGE) {	/* the apps' area's left edge, in the view */
		p->role = ROLE_CLOSE;
		return;
	}
	double sx, sy;
	struct wlr_surface *surface = surface_at(server, x, y, &sx, &sy);
	if (surface) {
		p->role = ROLE_CLIENT;
		p->ox = sx;
		p->oy = sy;
		double fdx;
		p->fit = app_draw_fit(server, server->shown, &fdx);	/* (as surface_at) */
		wlr_seat_touch_notify_down(server->seat, surface, time, id, sx, sy);
		wlr_seat_touch_notify_frame(server->seat);
		server->client_tap_ms = now_ms();
		server->client_tap_y = y + server->app_lift - area_y(server);
		if (server->osk_pending) {
			/* a field the page focused by itself: now the user is in it */
			server->osk_pending = false;
			server->osk_box_bottom = server->client_tap_y + 36;
			osk_show(server, true);
		}
	}
}

/* Which way a drag goes, from the line between where the finger touched down
 * and where it is. Scrolling is what a thumb mostly does, and its stroke is
 * an arc that may start at a slant, so only a nearly flat stroke (within 20
 * degrees of the horizontal, over 18 points) is across; anything else is
 * along, decided after 12 points. 0: not yet, 1: across, 2: along. */
static int drag_axis(double dx, double dy) {
	double len = hypot(dx, dy);
	if (len < 12) {
		return 0;
	}
	double deg = atan2(fabs(dy), fabs(dx)) * 180 / M_PI;
	if (deg > 20) {
		return 2;	/* any curve or slant: the list */
	}
	return len < 18 ? 0 : 1;	/* flat, and far enough to be sure: across */
}

/* (px, py) on the glass, as touch_begin's */
void touch_update(struct zt_server *server, int32_t id, double px, double py, uint32_t time) {
	struct touch_point *p = touch_find(server, id, false);
	if (!p) {
		return;
	}
	double x, y;
	phys_to_view(server, px, py, &x, &y);
	p->x = x;
	p->y = y;
	p->px = px;
	p->py = py;
	if (server->show_touches) {
		damage(server);
	}
	if (fabs(x - p->x0) > SLOP || fabs(y - p->y0) > SLOP) {
		p->moved = true;
	}
	if (p->moved && p->role != ROLE_CLIENT) {
		/* a finger moving something of the shell's (Start, the list, a
		 * page): zrnperfd holds the clocks steady while it does, as for
		 * any animation. Its own touch boost sees only the touchscreen,
		 * not a touch from the ctl pipe; and a clock that steps mid-drag
		 * stalls the SoC for a frame (see motion_lease) */
		motion_lease(now_ms() + 300);
		server->drag_until = now_ms() + 100;
	}
	switch (p->role) {
	case ROLE_RETRO:
		if (server->dm) {
			/* three fingers pushed up together: the launcher's settings */
			int fingers = 0;
			double rise = 0;
			for (int i = 0; i < MAX_TOUCH; i++) {
				struct touch_point *q = &server->touches[i];
				if (q->used && q->role == ROLE_RETRO) {
					fingers++;
					rise += q->py0 - q->py;	/* (DotMatrix: on the glass) */
				}
			}
			if (fingers == 3 && rise / 3 > 50) {
				for (int i = 0; i < MAX_TOUCH; i++) {
					if (server->touches[i].used && server->touches[i].role == ROLE_RETRO) {
						server->touches[i].role = ROLE_NONE;
					}
				}
				dm_launcher_three_up(server->dm, wall_ms());
			} else if (fingers == 1) {
				dm_launcher_touch(server->dm, DM_TOUCH_MOVE, (float)px, (float)py, wall_ms());
			}
			damage(server);
		}
		break;
	case ROLE_SWITCH:
		{
			/* how fast the finger is going, evened out, for when it lets go */
			float dt = (float)(int32_t)(time - p->t_last);
			if (dt > 0) {
				float keep = dt > 50 ? 0.0f : 0.45f;
				p->vx = p->vx * keep + (float)(x - p->lx) / dt * (1 - keep);
				p->vy = p->vy * keep + (float)(y - p->ly) / dt * (1 - keep);
				p->lx = x;
				p->ly = y;
				p->t_last = time;
			}
		}
		if (!p->moved || !server->switcher) {
			break;
		}
		if (p->axis == 0) {
			/* a card can be thrown up and off; anything else moves along the row */
			p->axis = p->index >= 0 && fabs(y - p->y0) > fabs(x - p->x0) ? 2 : 1;
		}
		if (p->axis == 1) {
			float pitch = area_w(server) * CARD_SCALE + CARD_GAP;	/* (card_place's) */
			float to = (float)(p->scroll0 + (x - p->x0) / pitch);
			float last = (float)(server->n_cards - 1);
			/* past either end it gives, a third as far as the finger goes */
			anim_stop(server, &server->switch_x);
			server->switch_x = to < 0 ? to * 0.35f : to > last ? last + (to - last) * 0.35f : to;
		} else {
			anim_stop(server, &server->drop);
			server->drop_card = p->index;
			/* up with the finger; down it only gives a little */
			server->drop = y < p->y0 ? (float)(y - p->y0) : (float)(y - p->y0) * 0.15f;
		}
		damage(server);
		break;
	case ROLE_DIVIDER: {
		if (!p->moved) {
			break;
		}
		/* it follows the finger, giving way softly past either end; Start
		 * keeps the tiles at its left edge where they are (its scroll) */
		double raw = p->scroll0 + (x - p->x0), lo = CF_RAIL_MIN, hi = cf_w_max(server);
		server->cf_w = (float)(raw < lo ? lo - (lo - raw) * 0.3 : raw > hi ? hi + (raw - hi) * 0.3 : raw);
		cf_mode_update(server, false);
		double max = scroll_max(server, false);
		if (server->scroll > max) {
			server->scroll = max;
		}
		damage(server);
		break;
	}
	case ROLE_COVER: {
		float dt = (float)(int32_t)(time - p->t_last);
		if (dt > 0) {
			float keep = dt > 50 ? 0.0f : 0.45f;
			p->vx = p->vx * keep + (float)(x - p->lx) / dt * (1 - keep);
			p->vy = p->vy * keep + (float)(y - p->ly) / dt * (1 - keep);
			p->lx = x;
			p->ly = y;
			p->t_last = time;
		}
		if (!p->moved) {
			break;
		}
		if (server->cf_rail) {
			/* the rail: up and down scrolls it; an icon thrown aside closes */
			if (p->axis == 0) {
				p->axis = p->index >= 0 && fabs(x - p->x0) > fabs(y - p->y0) ? 2 : 1;
				p->holding = p->axis == 1;
			}
			if (p->axis == 1) {
				server->rail_scroll = scroll_resist(p->scroll0 - (y - p->y0), rail_max(server));
			} else {
				anim_stop(server, &server->cf_drop);
				server->cf_drop_card = p->index;
				server->cf_drop = x < p->x0 ? (float)(x - p->x0) : (float)(x - p->x0) * 0.15f;
			}
			damage(server);
			break;
		}
		if (p->axis == 0) {
			/* the middle card can be thrown up and off; anything else moves the row */
			p->axis = p->index >= 0 && p->index == (int)lroundf(server->cf_x) &&
				fabs(y - p->y0) > fabs(x - p->x0) ? 2 : 1;
		}
		if (p->axis == 1) {
			float to = (float)(p->scroll0 - (x - p->x0) / CF_DRAG_PT), last = (float)(server->cf_n - 1);
			anim_stop(server, &server->cf_x);
			server->cf_x = to < 0 ? to * 0.35f : to > last ? last + (to - last) * 0.35f : to;
		} else {
			anim_stop(server, &server->cf_drop);
			server->cf_drop_card = p->index;
			server->cf_drop = y < p->y0 ? (float)(y - p->y0) : (float)(y - p->y0) * 0.15f;
		}
		damage(server);
		break;
	}
	case ROLE_LOCK:
		if (retro_on(server)) {
			if (p->index == 1 && server->locked) {
				float x0, y0, x1, y1;
				dm_launcher_unlock_box(server->dm, &x0, &y0, &x1, &y1);
				dm_launcher_unlock_drag(server->dm, (float)((px - p->px0) / (x1 - x0)));
				damage(server);
			}
			break;
		}
		if (p->moved && server->locked && server->lock_state == LOCK_KEYPAD) {
			if (server->pc_pressed >= 0) {	/* a key slid off: not pressed */
				server->pc_pressed = -1;
				draw_pc(server);
			}
			break;
		}
		if (p->moved && server->locked && server->lock_state == LOCK_DRAGGING) {
			/* single strip follows the finger vertically, clamped to [-height, 0] */
			lock_drag_move(server, p, py, time);
		}
		break;
	case ROLE_SHADE: {	/* (pulled on the glass; its list scrolls down the glass upright, down the view turned) */
		double list_at = server->orient != 0 ? y : py;
		if (p->on_list) {
			/* how fast the finger is going, evened out, for when it lets go */
			float dt = (float)(int32_t)(time - p->t_last);
			if (dt > 0) {
				float keep = dt > 50 ? 0.0f : 0.45f;
				p->vy = p->vy * keep + (float)(list_at - p->ly) / dt * (1 - keep);
				p->ly = list_at;
				p->t_last = time;
			}
		}
		if (p->moved && p->on_list && p->axis == 0) {
			double h_dx = server->orient != 0 ? (x - p->x0) : (px - p->px0);
			double h_dy = list_at - (server->orient != 0 ? p->y0 : p->py0);
			if (p->index >= 20 && p->index - 20 < server->n_notes &&
			    fabs(h_dx) > fabs(h_dy) * 1.15 && fabs(h_dx) > 10.0) {
				p->axis = 3;
				server->note_swipe_idx = p->index - 20;
				anim_stop(server, &server->note_swipe_x);
				server->note_swipe_x = (float)h_dx;
				p->lx = server->orient != 0 ? x : px;
				p->vx = 0;
			} else {
				bool up = list_at < (server->orient != 0 ? p->y0 : p->py0);
				bool at_end = server->note_scroll >= server->note_max - 1.0;
				if (server->note_max > 1.0 && !(up && at_end)) {
					p->axis = 1;
					p->holding = true;
					p->gy = list_at;	/* (where the list's drag starts) */
					p->gx = server->note_scroll;
				} else {
					p->axis = 2;
				}
			}
		}
		if (p->moved && p->axis == 3) {
			double cur_x = server->orient != 0 ? x : px;
			float dt = (float)(int32_t)(time - p->t_last);
			if (dt > 0) {
				float keep = dt > 50 ? 0.0f : 0.45f;
				p->vx = p->vx * keep + (float)(cur_x - p->lx) / dt * (1 - keep);
				p->lx = cur_x;
				p->t_last = time;
			}
			server->note_swipe_x = (float)(cur_x - (server->orient != 0 ? p->x0 : p->px0));
			damage(server);
			break;
		}
		if (p->moved && p->axis == 1) {
			p->index = -1;		/* it became a scroll */
			server->shade_pressed = -1;
			server->note_v = 0;
			server->note_scroll = scroll_resist(p->gx - (list_at - p->gy), server->note_max);
			damage(server);
			break;
		}
		if (p->index == 14) {
			double bx = server->orient != 0 ? x - shade_sheet_x0(server) : px;
			shade_brightness_at(server, bx);
			break;
		}
		if (p->moved) {
			if (server->peek > 0.0f && !server->shade_open) {
				peek_show(server, false);	/* pulled after all: the whole panel */
			}
			if (p->index >= 0 && p->index < 8) {
				shade_tile_release(server, p->index);	/* it became a drag */
			}
			p->index = -1;
			server->shade_pressed = -1;
			double target = p->scroll0 + (py - p->py0);
			if (target < 0) {
				target = 0;
			}
			if (target > SHADE_MAX_H) {
				target = SHADE_MAX_H;
			}
			anim_stop(server, &server->shade_h);
			server->shade_h = (float)target;
			damage(server);
		}
		break;
	}
	case ROLE_START: {
		/* how fast the finger is going, evened out over its last reports */
		float dt = (float)(int32_t)(time - p->t_last);
		if (dt > 0) {
			float keep = dt > 50 ? 0.0f : 0.45f;
			p->vx = p->vx * keep + (float)(x - p->lx) / dt * (1 - keep);
			p->vy = p->vy * keep + (float)(y - p->ly) / dt * (1 - keep);
			p->lx = x;
			p->ly = y;
			p->t_last = time;
		}
		if (!p->moved) {
			break;
		}
		if (p->dragging) {
			server->tiles[server->edit].held = true;
			tile_drag(server, p);
			break;
		}
		if (p->index >= 0) {
			/* it became a scroll */
			if (p->on_list) {
				item_release(server, p->index);
			} else {
				tile_release(server, p->index);
			}
			p->index = -1;
		}
		p->badge = 0;
		if (p->axis == 0) {
			/* across: Start and the app list change places; up and down:
			 * whichever is in front scrolls. From here, not from where the
			 * finger first touched: nothing jumps as the drag begins. */
			int axis = server->editing || server->n_items == 0 ? 2 : drag_axis(x - p->x0, y - p->y0);
			if (start_land(server) && !p->on_list) {
				/* Landscape Start scrolls across, and the list is reached by
				 * its arrow: a stroke more across than not scrolls (axis 2),
				 * a nearly upright one does nothing (3) */
				axis = drag_axis(y - p->y0, x - p->x0);
				axis = axis == 1 ? 3 : axis;
			}
			if (axis == 0) {
				break;	/* not clear yet which way: nothing moves */
			}
			p->axis = axis;
			p->x0 = x;
			p->y0 = y;
			p->holding = p->axis == 2;
		}
		if (p->axis == 1 && p->page0 < 0) {
			/* taken hold of: a page still sliding stops under the finger */
			snap(server, &server->page, server->page);
			server->page_moving = false;
			server->page_v = 0;
			p->page0 = server->page;
		}
		if (p->axis == 1) {
			float to = p->page0 - (float)((x - p->x0) / view_w(server));
			server->page = to < 0 ? to * 0.3f : to > 1 ? 1 + (to - 1) * 0.3f : to;
		} else if (p->axis == 3) {
			break;	/* (landscape Start, upright stroke: nothing) */
		} else if (p->on_list) {
			server->list_scroll = scroll_resist(p->scroll0 - (y - p->y0), scroll_max(server, true));
		} else if (start_land(server)) {
			server->scroll = scroll_resist(p->scroll0 - (x - p->x0), scroll_max(server, false));
		} else {
			server->scroll = scroll_resist(p->scroll0 - (y - p->y0), scroll_max(server, false));
		}
		if (p->axis != 1) {
			/* for touch_resample */
			p->rs_t[0] = p->rs_t[1];
			p->rs_c[0] = p->rs_c[1];
			p->rs_t[1] = ftrace_clock();
			p->rs_c[1] = !p->on_list && start_land(server) ? x : y;
			p->rs_n = p->rs_n < 2 ? p->rs_n + 1 : 2;
		}
		damage(server);
		break;
	}
	case ROLE_CLIENT:
		/* Coordinates stay relative to the surface the finger went down on. */
		wlr_seat_touch_notify_motion(server->seat, time, id,
			p->ox + (x - p->x0) / p->fit, p->oy + (y - p->y0) / p->fit);
		wlr_seat_touch_notify_frame(server->seat);
		break;
	case ROLE_HYPER:
		if (p->moved && server->hyper) {
			double bottom = server->osk_visible ? osk_top(server) : view_h(server) - inset_bottom(server);
			double room = bottom - area_y(server) - HYPER_LIST_Y;
			double max = fmax(0, server->hyper_content_h - room);
			double to = server->hyper_scroll0 - (y - p->y0);
			server->hyper_scroll = to < 0 ? 0 : to > max ? max : to;
			draw_hyper(server);
			damage(server);
		}
		break;
    case ROLE_CURSOR:
        if (!server->osk_trackpad && server->osk_cursor_touch == p && p->moved) {
            /* dragged off the dot at once: that starts the trackpad too,
             * not only a still hold (which a drag never becomes) */
            p->lx = p->x; p->ly = p->y;
            server->osk_trackpad = true;
            server->osk_pressed = -1;
            hap(server, HAP_TICK, HG_KEYS);
            draw_osk(server);
            damage(server);
        }
        if (server->osk_trackpad && server->osk_cursor_touch == p) {
            /* Accumulate sub-cell movement, with no acceleration or sound. */
            bool ctrl = server->osk_ctrl, alt = server->osk_alt;
            server->osk_ctrl = server->osk_alt = false;
            int dx = (int)((x - p->lx) / 10.0);
            int dy = (int)((y - p->ly) / 18.0);
            dx = dx < -32 ? -32 : dx > 32 ? 32 : dx;
            dy = dy < -16 ? -16 : dy > 16 ? 16 : dy;
            for (int i = 0; i < abs(dx); i++)
                vkbd_send(server, dx < 0 ? KEY_LEFT : KEY_RIGHT, false);
            for (int i = 0; i < abs(dy); i++)
                vkbd_send(server, dy < 0 ? KEY_UP : KEY_DOWN, false);
            p->lx += dx * 10.0; p->ly += dy * 18.0;
            server->osk_ctrl = ctrl; server->osk_alt = alt;
        }
        break;
	case ROLE_KEY: {
		/* sliding to another key before lifting picks that key instead */
		int index = key_at(server, x, y);
		if (index != p->index) {
			p->index = index;
			server->osk_pressed = index;
			if (index >= 0) {
				keyboard_sound(server, &server->keys[index]);
				hap(server, HAP_KEY, HG_KEYS);
			}
			draw_osk(server);
		}
		break;
	}
	default:
		break;
	}
}

void touch_end(struct zt_server *server, int32_t id, uint32_t time, bool cancelled) {
	struct touch_point *p = touch_find(server, id, false);
	if (!p) {
		return;
	}
	switch (p->role) {
	case ROLE_RETRO:
		if (server->dm) {
			dm_launcher_touch(server->dm, cancelled ? DM_TOUCH_CANCEL : DM_TOUCH_UP,
				(float)p->px, (float)p->py, wall_ms());
			damage(server);
		}
		break;
	case ROLE_SWITCH:
		if (!server->switcher) {
			break;
		}
		if (!p->moved) {
			if (cancelled) {
				break;
			}
			int ci = card_close_at(server, p->x, p->y);
			if (ci >= 0 && ci < server->n_cards && server->cards[ci]) {
				hap(server, HAP_TICK, HG_NAV);
				wlr_xdg_toplevel_send_close(server->cards[ci]->xdg_toplevel);
			} else if (p->index >= 0 && p->index < server->n_cards) {
				switcher_pick(server, p->index);
			} else {
				switcher_close(server);
			}
		} else if (p->axis == 1) {
			/* Let go: it carries on at the finger's speed and settles on the
			 * card it was heading for (a flick goes on to the next, a hard
			 * one further), drawn back from past an end. */
			float pitch = area_w(server) * CARD_SCALE + CARD_GAP, last = (float)(server->n_cards - 1);
			bool rested = (int32_t)(time - p->t_last) > 90;
			float v = rested || cancelled ? 0.0f : p->vx / pitch;
			float to = roundf(server->switch_x + v * 170.0f);
			server->switch_to = to < 0 ? 0 : to > last ? last : to;
			server->switch_v = v;
			server->switch_moving = true;
			server->physics_ms = now_ms();
			server->moving = true;
			damage(server);
		} else if (p->axis == 2 && server->drop_card >= 0 && server->drop_card < server->n_cards) {
			bool flung = !cancelled && (int32_t)(time - p->t_last) <= 90 && p->vy < -0.7f;
			if (!cancelled && (server->drop < -90.0f || flung)) {
				/* thrown off the top: asked to close, and its process told
				 * to end, so that nothing of it is left running. Swipe-up in
				 * recents always kills, background app or not: Home keeps a
				 * selected app running, this is the gesture that removes it. */
				card_close(server, server->cards[server->drop_card]);
				/* off the top at the speed it was thrown, not slower than a walk */
				float speed = fmaxf(-p->vy, 2.2f);
				uint32_t ms = (uint32_t)(((float)view_h(server) + server->drop) / speed);
				animate(server, &server->drop, (float)-view_h(server), ms < 90 ? 90 : ms > 240 ? 240 : ms,
					0, true);
			} else {
				animate(server, &server->drop, 0.0f, ZT_ANIM_DROP_SNAP_MS, 0, false);
			}
		}
		break;
	case ROLE_DIVIDER: {
		if (!p->moved) {
			if (!cancelled) {
				cf_split_toggle(server);	/* tapped: the other form */
			}
			break;
		}
		/* let go: back within its form's ends if past one, and kept, with
		 * the form, as that form's width */
		bool flow = !server->cf_rail;
		float to = cf_form_w(server, flow, server->cf_w);
		if (to != server->cf_w) {
			server->cf_w_to = to;
			server->cf_w_v = 0;
			server->cf_w_moving = true;
			server->physics_ms = now_ms();
			server->moving = true;
		}
		if (flow) {
			server->cf_w_flow = to;
		} else {
			server->cf_w_rail = to;
		}
		server->cf_flow_kept = flow;
		config_keep(flow ? "split" : "split_rail", (int)lroundf(to));
		config_keep_text("split_mode", flow ? "flow" : "rail");
		wlr_log(WLR_INFO, "split: %s at %.0f points kept", flow ? "cover-flow" : "icon rail", to);
		damage(server);
		break;
	}
	case ROLE_COVER:
		if (server->cf_rail) {
			if (!p->moved) {
				if (!cancelled && p->index >= 0 && p->index < server->cf_n) {
					rail_open(server, p->index);
				}
			} else if (p->axis == 1) {
				bool rested = (int32_t)(time - p->t_last) > 90;
				float v = rested || cancelled ? 0.0f : -p->vy;
				server->rail_v = v > SCROLL_MAX_V ? SCROLL_MAX_V : v < -SCROLL_MAX_V ? -SCROLL_MAX_V : v;
				p->holding = false;
				server->physics_ms = now_ms();
				server->moving = true;
				damage(server);
			} else if (p->axis == 2 && server->cf_drop_card >= 0 && server->cf_drop_card < server->cf_n) {
				bool flung = !cancelled && (int32_t)(time - p->t_last) <= 90 && p->vx < -0.7f;
				if (!cancelled && (server->cf_drop < -RAIL_THROW || flung)) {
					/* thrown off toward the outer edge: the app closes */
					card_close(server, server->cf_cards[server->cf_drop_card]);
					animate(server, &server->cf_drop, -(float)cf_width(server) - 40.0f, ZT_ANIM_CF_THROW_MS, 0, true);
				} else {
					animate(server, &server->cf_drop, 0.0f, ZT_ANIM_CF_SNAP_MS, 0, false);
				}
			}
			break;
		}
		if (!p->moved) {
			if (cancelled || p->index < 0 || p->index >= server->cf_n) {
				break;
			}
			if (p->index == (int)lroundf(server->cf_x)) {
				cf_open(server, p->index);	/* the middle card: its app */
			} else {
				hap(server, HAP_TAP, HG_NAV);
				server->cf_to = (float)p->index;	/* another: to the middle */
				server->cf_v = 0;
				server->cf_moving = true;
				server->physics_ms = now_ms();
				server->moving = true;
				damage(server);
			}
		} else if (p->axis == 1) {
			/* let go: on at the finger's speed, settling on a card */
			bool rested = (int32_t)(time - p->t_last) > 90;
			float v = rested || cancelled ? 0.0f : -p->vx / CF_DRAG_PT, last = (float)(server->cf_n - 1);
			float to = roundf(server->cf_x + v * 170.0f);
			server->cf_to = to < 0 ? 0 : to > last ? last : to;
			server->cf_v = v;
			server->cf_moving = true;
			server->physics_ms = now_ms();
			server->moving = true;
			damage(server);
		} else if (p->axis == 2 && server->cf_drop_card >= 0 && server->cf_drop_card < server->cf_n) {
			bool flung = !cancelled && (int32_t)(time - p->t_last) <= 90 && p->vy < -0.7f;
			if (!cancelled && (server->cf_drop < -90.0f || flung)) {
				card_close(server, server->cf_cards[server->cf_drop_card]);
				/* off the top at the speed it was thrown */
				float speed = fmaxf(-p->vy, 2.2f);
				uint32_t ms = (uint32_t)(((float)view_h(server) + server->cf_drop) / speed);
				animate(server, &server->cf_drop, (float)-view_h(server), ms < 90 ? 90 : ms > 240 ? 240 : ms,
					0, true);
			} else {
				animate(server, &server->cf_drop, 0.0f, ZT_ANIM_DROP_SNAP_MS, 0, false);
			}
		}
		break;
	case ROLE_LOCK:
		if (!server->locked) {
			break;
		}
		if (server->lock_state == LOCK_KEYPAD && !retro_on(server)) {
			pc_touch_up(server, p, cancelled);
			break;
		}
		bool dm_swiped = false;
		if (retro_on(server)) {
			float x0, y0, x1, y1;
			dm_launcher_unlock_box(server->dm, &x0, &y0, &x1, &y1);
			dm_swiped = p->index == 1 && !cancelled && p->px - p->px0 > (x1 - x0) * 0.6;
			if (!dm_swiped) {
				dm_launcher_unlock_drag(server->dm, 0);	/* the thumb goes back */
				damage(server);
				break;
			}
			lock_enter_unlocking(server);
			break;
		}
		if (!p->moved && !cancelled && p->index >= 200 && p->index <= 202) {
			static const char *const what[] = { "previous", "play-pause", "next" };
			hap(server, HAP_TAP, HG_SYSTEM);
			run_detached("playerctl", what[p->index - 200], NULL, NULL);
			if (p->index == 201) {
				server->media_playing = !server->media_playing;
				draw_lock_media(server);
				if (server->shade_open || server->shade_h > 0.1f) draw_shade(server);
				damage(server);
			}
			break;
		}
		lock_drag_end(server, p, cancelled);
		break;
	case ROLE_SHADE:
		wl_event_source_timer_update(server->long_press_timer, 0);
		if (p->long_pressed && !p->moved) {
			/* the held status bar stays a moment after the finger lifts */
			wl_event_source_timer_update(server->peek_timer, PEEK_STAY_MS);
			break;
		}
		if (p->index >= 0 && p->index < 8) {
			shade_tile_release(server, p->index);
		}
		if (p->index == 14) {
			config_keep("brightness", server->shade_brightness);
		} else if (p->axis == 3) {
			int ni = server->note_swipe_idx;
			if (!cancelled && ni >= 0 && ni < server->n_notes &&
			    (fabsf(server->note_swipe_x) > 85.0f || fabsf(p->vx) > 0.45f)) {
				hap(server, HAP_TICK, HG_SYSTEM);
				note_remove(server, ni);
				server->note_swipe_idx = -1;
				server->note_swipe_x = 0.0f;
				draw_shade(server);
			} else {
				animate_wplog(server, &server->note_swipe_x, 0.0f, ZT_ANIM_NOTE_SWIPE_MS, 0, 5.0f);
			}
		} else if (p->axis == 1) {
			/* the list let go: it carries on at the speed it had, unless
			 * the finger had stopped */
			bool rested = (int32_t)(time - p->t_last) > 90;
			float v = rested || cancelled ? 0.0f : -p->vy;
			server->note_v = v > SCROLL_MAX_V ? SCROLL_MAX_V : v < -SCROLL_MAX_V ? -SCROLL_MAX_V : v;
			p->holding = false;
			server->moving = true;
			server->physics_ms = now_ms();
		} else if (!cancelled && !p->moved) {
			if (server->shade_open && p->index >= 0) {
				shade_activate(server, p->index);
			}
		} else if (p->moved) {
			/* it goes the way it was last being moved, once it has moved enough */
			double dy = p->py - p->py0;	/* (on the glass, as touch_update's) */
			bool was_open = p->scroll0 > SHADE_MAX_H / 2;
			shade_set_open(server, was_open ? dy > -40 : dy > 40);
		}
		server->shade_pressed = -1;
		damage(server);
		break;
	case ROLE_START: {
		wl_event_source_timer_update(server->long_press_timer, 0);
		/* a finger that rested before it lifted throws nothing */
		bool rested = (int32_t)(time - p->t_last) > 90;
		/* a quick tap: it dips all the way, then comes back */
		uint32_t back_after = 0;
		float *dip = p->index < 0 ? NULL : p->on_list ? &server->items[p->index].press : &server->tiles[p->index].press;
		if (p->index >= 0 && !p->moved && !p->press_shown) {
			start_press_show(server, p);
			back_after = 0;
		}
		if (dip) {
			/* never cut the dip short: back up once it has gone all the way */
			uint32_t now = now_ms();
			for (int i = 0; i < MAX_ANIMS; i++) {
				struct zt_anim *a = &server->anims[i];
				if (a->active && a->value == dip && (int32_t)(a->start + a->duration - now) > (int32_t)back_after)
					back_after = a->start + a->duration - now;
			}
		}
		if (p->index >= 0) {
			if (p->on_list) {
				item_release_after(server, p->index, back_after);
			} else {
				tile_release_after(server, p->index, back_after);
			}
		}
		if (p->dragging) {
			if (server->drag_touch == p) {
				server->drag_touch = NULL;
			}
			if (server->editing && server->edit >= 0) {
				server->tiles[server->edit].held = false;	/* it settles into its place */
				server->moving = true;
				damage(server);
				if (p->moved) {
					save_tiles(server);
				} else if (!p->long_pressed && !cancelled) {
					edit_end(server);	/* a tap on it: done */
				}
			}
		} else if (p->axis == 1) {
			float vx = rested || cancelled ? 0.0f : p->vx;
			float to = vx < -PAGE_FLICK_V ? 1.0f : vx > PAGE_FLICK_V ? 0.0f : server->page > 0.5f ? 1.0f : 0.0f;
			page_go(server, to, -vx / (float)view_w(server));
			if (to == 0.0f) {
				search_end(server);
			}
		} else if (p->axis == 2) {
			/* (landscape Start coasts across) */
			float v = rested || cancelled ? 0.0f : start_land(server) && !p->on_list ? -p->vx : -p->vy;
			v = v > SCROLL_MAX_V ? SCROLL_MAX_V : v < -SCROLL_MAX_V ? -SCROLL_MAX_V : v;
			p->holding = false;
			*(p->on_list ? &server->list_v : &server->scroll_v) = v;
			server->moving = true;
			damage(server);
		} else if (!cancelled && !p->moved) {
			/* a tap */
			if (p->badge == 3) {
				hap(server, HAP_TAP, HG_NAV);
				page_go(server, 1.0f, 0.0f);
			} else if (p->badge == 4) {
				hap(server, HAP_TAP, HG_NAV);
				search_begin(server);
			} else if (p->badge == 5) {
				hap(server, HAP_TAP, HG_NAV);
				board_open(server);
			} else if (p->badge == 1) {
				tile_unpin(server, server->edit);
			} else if (p->badge == 2) {
				tile_resize(server, server->edit);
			} else if (server->editing) {
				edit_end(server);
			} else if (p->index >= 0 && p->on_list) {
				launch_item(server, p->index);
			} else if (p->index >= 0) {
				launch_tile(server, p->index);
			}
		}
		break;
	}
	case ROLE_BOARD:
		if (!cancelled && !p->moved) {
			board_tap(server, p->x, p->y);
		}
		break;
	case ROLE_MENU:
		if (p->long_pressed) {
			break;	/* the finger that opened it, lifting */
		}
		if (!cancelled && !p->moved && server->menu_open) {
			float top = menu_top(server);
			if (p->y >= top + MENU_H && p->y < top + menu_h(server)) {
				/* uninstall: asked once, done on the second tap */
				hap(server, HAP_TAP, HG_TILES);
				if (!server->menu_confirm) {
					server->menu_confirm = true;
					menu_draw(server);
					break;		/* the menu stays */
				}
				uninstall_item(server, server->menu_item);
					menu_hide(server);
			} else if (p->y >= top && p->y < top + MENU_H) {
				int item = server->menu_item;
				hap(server, HAP_TAP, HG_TILES);
				if (server->menu_unpin) {
					int at = tile_of(server, server->items[item].command);
					if (at >= 0) {
						tile_unpin(server, at);
					}
				} else {
					pin_item(server, item);
				}
			}
		}
		menu_hide(server);
		break;
	case ROLE_CLOSE:
		if (!cancelled && p->x - p->x0 > SWIPE && server->shown) {
			wlr_log(WLR_INFO, "gesture: close '%s'", app_name(server->shown));
			if (background_app(server->shown)) {
                server->shown->background_hidden = true;
                show_toplevel(server, NULL);
            } else wlr_xdg_toplevel_send_close(server->shown->xdg_toplevel);
		}
		break;
	case ROLE_NAV:
		wl_event_source_timer_update(server->long_press_timer, 0);
		server->nav_pressed = -1;
		draw_nav(server);
		if (cancelled || p->moved || p->long_pressed) {
			break;
		}
		nav_activate(server, p->index);
		break;
	case ROLE_HYPER:
		if (!cancelled && !p->moved) {
			hyper_tap(server, p->x0, p->y0);
		}
		break;
    case ROLE_CURSOR:
        if (server->osk_cursor_touch == p) {
            server->osk_cursor_touch = NULL;
            server->osk_trackpad = false;
            server->osk_pressed = -1;
            wl_event_source_timer_update(server->long_press_timer, 0);
            if (server->osk_visible) draw_osk(server);
        }
        break;
	case ROLE_KEY:
		wl_event_source_timer_update(server->key_repeat_timer, 0);
		server->repeat_index = -1;
		if (!cancelled && p->index >= 0 && !server->repeated) {
			osk_activate(server, p->index);
		}
		server->repeated = false;
		server->osk_pressed = -1;
		if (server->osk_visible) {
			draw_osk(server);
		}
		break;
	case ROLE_CLIENT:
		wlr_seat_touch_notify_up(server->seat, time, id);
		wlr_seat_touch_notify_frame(server->seat);
		break;
	default:
		break;
	}
	p->used = false;
	if (server->rot_phase == ROT_IDLE && rot_target(server) != server->orient) {
		damage(server);	/* a turn waiting for the finger to lift: the next frame makes it */
	}
}

static void touch_down(struct wl_listener *listener, void *data) {
	struct zt_touch_device *device = wl_container_of(listener, device, down);
	struct zt_server *server = device->server;
	struct wlr_touch_down_event *event = data;
	if (server->perf_enabled) zt_perf_input(server, true);
	touch_begin(server, event->touch_id, event->x * server->width,
		event->y * server->height, event->time_msec);
}

static void touch_motion(struct wl_listener *listener, void *data) {
	struct zt_touch_device *device = wl_container_of(listener, device, motion);
	struct zt_server *server = device->server;
	struct wlr_touch_motion_event *event = data;
	if (server->perf_enabled) zt_perf_input(server, false);
	touch_update(server, event->touch_id, event->x * server->width,
		event->y * server->height, event->time_msec);
}

static void touch_up(struct wl_listener *listener, void *data) {
	struct zt_touch_device *device = wl_container_of(listener, device, up);
	struct wlr_touch_up_event *event = data;
	touch_end(device->server, event->touch_id, event->time_msec, false);
}

static void touch_cancel(struct wl_listener *listener, void *data) {
	struct zt_touch_device *device = wl_container_of(listener, device, cancel);
	struct wlr_touch_cancel_event *event = data;
	touch_end(device->server, event->touch_id, event->time_msec, true);
}

static void touch_destroy(struct wl_listener *listener, void *data) {
	struct zt_touch_device *device = wl_container_of(listener, device, destroy);
	wl_list_remove(&device->down.link);
	wl_list_remove(&device->up.link);
	wl_list_remove(&device->motion.link);
	wl_list_remove(&device->cancel.link);
	wl_list_remove(&device->destroy.link);
	free(device);
}

static void pointer_moved(struct zt_server *server, uint32_t time) {
	server->pointer_x = server->pointer_x < 0 ? 0 : server->pointer_x > server->width ? server->width : server->pointer_x;
	server->pointer_y = server->pointer_y < 0 ? 0 : server->pointer_y > server->height ? server->height : server->pointer_y;
	if (server->pointer_down) {
		touch_update(server, POINTER_TOUCH_ID, server->pointer_x, server->pointer_y, time);
	}
}

static void pointer_motion(struct wl_listener *listener, void *data) {
	struct zt_pointer_device *device = wl_container_of(listener, device, motion);
	struct wlr_pointer_motion_event *event = data;
	struct zt_server *server = device->server;
	server->pointer_x += event->delta_x / server->scale;
	server->pointer_y += event->delta_y / server->scale;
	pointer_moved(server, event->time_msec);
}

static void pointer_motion_absolute(struct wl_listener *listener, void *data) {
	struct zt_pointer_device *device = wl_container_of(listener, device, motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	struct zt_server *server = device->server;
	server->pointer_x = event->x * server->width;
	server->pointer_y = event->y * server->height;
	pointer_moved(server, event->time_msec);
}

static void pointer_button(struct wl_listener *listener, void *data) {
	struct zt_pointer_device *device = wl_container_of(listener, device, button);
	struct wlr_pointer_button_event *event = data;
	struct zt_server *server = device->server;
	if (event->button != BTN_LEFT) {
		return;
	}
	bool pressed = event->state == WL_POINTER_BUTTON_STATE_PRESSED;
	if (pressed && !server->pointer_down) {
		server->pointer_down = true;
		touch_begin(server, POINTER_TOUCH_ID, server->pointer_x, server->pointer_y, event->time_msec);
	} else if (!pressed && server->pointer_down) {
		server->pointer_down = false;
		touch_end(server, POINTER_TOUCH_ID, event->time_msec, false);
	}
}

static void pointer_destroy(struct wl_listener *listener, void *data) {
	struct zt_pointer_device *device = wl_container_of(listener, device, destroy);
	wl_list_remove(&device->motion.link);
	wl_list_remove(&device->motion_absolute.link);
	wl_list_remove(&device->button.link);
	wl_list_remove(&device->destroy.link);
	free(device);
}

/* ---- keyboard (the phone's hardware keys, or a real one) ------------------ */

static void keyboard_handle_modifiers(struct wl_listener *listener, void *data) {
	struct zt_keyboard *keyboard = wl_container_of(listener, keyboard, modifiers);
	wlr_seat_set_keyboard(keyboard->server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_modifiers(keyboard->server->seat,
		&keyboard->wlr_keyboard->modifiers);
}

/* The nav button a phone's own key stands for: Samsung's are, from the left,
 * recents (Hyperscan here), home (Start) and back. -1: not one of them. */
static int hwkey_nav(uint32_t keycode) {
	switch (keycode) {
	case KEY_BACK:
		return NAV_BACK;
	case KEY_HOMEPAGE:
		return NAV_START;
	case KEY_APPSELECT:
	case KEY_MENU:
		return NAV_SEARCH;
	}
	return -1;
}

int hwkey_held_fired(void *data) {
	struct zt_server *server = data;
	if (server->hwkey_held >= 0 && !server->hwkey_long) {
		server->hwkey_long = true;
		nav_hold(server, server->hwkey_held);
	}
	return 0;
}

/* Whether the phone has its own back and home keys, so it needs no nav bar.
 * Read from sysfs (the session cannot open the event devices itself); USB
 * keyboards, which may have both, do not count. */
bool hardware_nav_keys(void) {
	bool back = false, home = false;
	DIR *dir = opendir("/sys/class/input");
	struct dirent *e;
	while (dir && !(back && home) && (e = readdir(dir))) {
		if (strncmp(e->d_name, "event", 5) != 0) {
			continue;
		}
		char path[300], real[PATH_MAX], caps[1024];
		snprintf(path, sizeof(path), "/sys/class/input/%s/device", e->d_name);
		if (!realpath(path, real) || strstr(real, "/usb")) {
			continue;
		}
		snprintf(path, sizeof(path), "/sys/class/input/%s/device/capabilities/key", e->d_name);
		FILE *f = fopen(path, "r");
		if (!f) {
			continue;
		}
		bool ok = fgets(caps, sizeof(caps), f) != NULL;
		fclose(f);
		if (!ok) {
			continue;
		}
		/* words of the key bitmap, the highest first */
		unsigned long words[16];
		int n = 0;
		for (char *tok = strtok(caps, " \n"); tok && n < 16; tok = strtok(NULL, " \n")) {
			words[n++] = strtoul(tok, NULL, 16);
		}
		int bits = sizeof(unsigned long) * 8;
		#define HAS_KEY(k) ((k) / bits < n && (words[n - 1 - (k) / bits] >> ((k) % bits) & 1))
		back |= HAS_KEY(KEY_BACK);
		home |= HAS_KEY(KEY_HOMEPAGE);
		#undef HAS_KEY
	}
	if (dir) {
		closedir(dir);
	}
	return back && home;
}

/* A press of power or volume down while a call rings (see keyboard_handle_key):
 * passed to ztphone, true if taken */
bool ringing_key(struct zt_server *server, uint32_t keycode) {
	if (!server->ringing || !call_front(server) || (keycode != KEY_POWER && keycode != KEY_VOLUMEDOWN)) {
		return false;
	}
	if (keycode == KEY_POWER && server->ring_silenced) {
		return false;	/* (the second press: the key's own) */
	}
	const char *word = keycode == KEY_POWER ? "silence" : "reject";
	char path[256];
	FILE *f = fopen(runtime_file(path, sizeof(path), "ztphone-callkey"), "w");
	if (f) {
		fprintf(f, "%s\n", word);
		fclose(f);
	}
	wlr_log(WLR_INFO, "ringing: %s pressed, the call told to %s", keycode == KEY_POWER ? "power" : "volume down", word);
	if (keycode == KEY_POWER) {
		server->ring_silenced = true;
	} else {
		server->ringing = false;	/* (rejected: nothing rings any more) */
	}
	activity(server);
	return true;
}

static void keyboard_handle_key(struct wl_listener *listener, void *data) {
	struct zt_keyboard *keyboard = wl_container_of(listener, keyboard, key);
	struct zt_server *server = keyboard->server;
	struct wlr_keyboard_key_event *event = data;
	/* A call ringing (ztphone says so, and its window is in front): power once
	 * silences it, volume down rejects it as its "ignore" does. ztphone acts
	 * on the word only if the call is still incoming (call_keys_take). The
	 * press goes no further (no screen change, no volume banner); its release
	 * neither. Not ringing, every key is as ever. */
	static uint32_t swallowed_key;
	if (event->state != WL_KEYBOARD_KEY_STATE_PRESSED && event->keycode == swallowed_key) {
		swallowed_key = 0;
		return;
	}
	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED && ringing_key(server, event->keycode)) {
		swallowed_key = event->keycode;
		return;
	}
	if (event->keycode == KEY_POWER) {
		/* the power key sleeps and wakes the screen, and goes no further */
		if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			/* blank at the ear: the screen goes off properly (the display
			 * is already dark; screen_set does the rest) */
			server->prox_blank = false;
			server->prox_guard_until = 0;
			screen_set(server, !server->screen_on);
			if (server->screen_on) {
				activity(server);
			}
		}
		return;
	}
	if (event->keycode == KEY_VOLUMEDOWN &&
	    event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		uint32_t now = now_ms();
		bool active = demoloop_active();
		bool stop = demoloop_volume_down(active, now, &server->demo_volume_first_ms,
			&server->demo_volume_count);
		if (active) {
			if (stop)
			run_detached("systemctl", "--user", "stop", "ztos-demoloop.service");
			return;
		}
	}
	int nav = hwkey_nav(event->keycode);
	if (nav == NAV_START && !server->screen_on &&
	    event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		/* home wakes the screen, as the power key does */
		screen_set(server, true);
		activity(server);
		server->hwkey_held = -1;	/* its release is not a Start press */
		return;
	}
	if (!server->screen_on) {
		return;
	}
	activity(server);
	if (nav >= 0) {
		wlr_log(WLR_INFO, "nav: key %u %s", event->keycode,
			event->state == WL_KEYBOARD_KEY_STATE_PRESSED ? "down" : "up");
		if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			/* the two touch keys answer every touch, locked or not: home
			 * is a button that clicks by itself */
			if (nav != NAV_START) {
				hap(server, HAP_TAP, HG_NAV);
			}
			if (server->locked || server->auth_active) {
				if (server->locked && nav == NAV_BACK &&
						server->lock_state == LOCK_KEYPAD && !retro_on(server)) {
					lock_snap_down(server);
				}
				return;
			}
			server->hwkey_held = nav;
			server->hwkey_long = false;
			wl_event_source_timer_update(server->hwkey_timer, LONG_PRESS_MS);
		} else if (server->hwkey_held == nav) {
			wl_event_source_timer_update(server->hwkey_timer, 0);
			server->hwkey_held = -1;
			if (!server->hwkey_long && !server->locked) {
				nav_activate(server, nav);
			}
		}
		return;
	}
	if (event->keycode == KEY_VOLUMEUP || event->keycode == KEY_VOLUMEDOWN) {
		/* DemoLoop owns volume down; three presses stop it, touches never do. */
		if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			if (demoloop_active()) {
				/* Volume down is handled above; volume up is suppressed too. */
			} else {
				server->volume_repeat_by = 0;
				volume_step(server, event->keycode == KEY_VOLUMEUP ? 1 : -1);
				server->volume_repeat_by = event->keycode == KEY_VOLUMEUP ? 1 : -1;
				wl_event_source_timer_update(server->volume_repeat_timer, ZT_TIMER_VOL_HOLD_MS);
			}
		} else {
			server->volume_repeat_by = 0;
			wl_event_source_timer_update(server->volume_repeat_timer, 0);
		}
		return;
	}
    if (server->auth_active) {
        if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
            char text[64] = "";
            xkb_state_key_get_utf8(keyboard->wlr_keyboard->xkb_state, event->keycode+8, text, sizeof(text));
            auth_input(server, event->keycode, text);
        }
        return;
    }
	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_key(server->seat, event->time_msec, event->keycode, event->state);
}

static void keyboard_handle_destroy(struct wl_listener *listener, void *data) {
	struct zt_keyboard *keyboard = wl_container_of(listener, keyboard, destroy);
	wl_list_remove(&keyboard->modifiers.link);
	wl_list_remove(&keyboard->key.link);
	wl_list_remove(&keyboard->destroy.link);
	wl_list_remove(&keyboard->link);
	free(keyboard);
}

void set_default_keymap(struct wlr_keyboard *keyboard) {
	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *keymap = xkb_keymap_new_from_names(context, NULL,
		XKB_KEYMAP_COMPILE_NO_FLAGS);
	wlr_keyboard_set_keymap(keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
}

void server_new_input(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, new_input);
	struct wlr_input_device *device = data;
	if (device->type == WLR_INPUT_DEVICE_TOUCH) {
		struct zt_touch_device *touch = calloc(1, sizeof(*touch));
		touch->server = server;
		touch->touch = wlr_touch_from_input_device(device);
		touch->down.notify = touch_down;
		wl_signal_add(&touch->touch->events.down, &touch->down);
		touch->up.notify = touch_up;
		wl_signal_add(&touch->touch->events.up, &touch->up);
		touch->motion.notify = touch_motion;
		wl_signal_add(&touch->touch->events.motion, &touch->motion);
		touch->cancel.notify = touch_cancel;
		wl_signal_add(&touch->touch->events.cancel, &touch->cancel);
		touch->destroy.notify = touch_destroy;
		wl_signal_add(&device->events.destroy, &touch->destroy);
		wlr_log(WLR_INFO, "touch device: %s", device->name);
	} else if (device->type == WLR_INPUT_DEVICE_POINTER) {
		struct zt_pointer_device *pointer = calloc(1, sizeof(*pointer));
		pointer->server = server;
		pointer->pointer = wlr_pointer_from_input_device(device);
		pointer->motion.notify = pointer_motion;
		wl_signal_add(&pointer->pointer->events.motion, &pointer->motion);
		pointer->motion_absolute.notify = pointer_motion_absolute;
		wl_signal_add(&pointer->pointer->events.motion_absolute, &pointer->motion_absolute);
		pointer->button.notify = pointer_button;
		wl_signal_add(&pointer->pointer->events.button, &pointer->button);
		pointer->destroy.notify = pointer_destroy;
		wl_signal_add(&device->events.destroy, &pointer->destroy);
		wlr_log(WLR_INFO, "pointer, used as a finger: %s", device->name);
	} else if (device->type == WLR_INPUT_DEVICE_KEYBOARD) {
		struct wlr_keyboard *wlr_keyboard = wlr_keyboard_from_input_device(device);
		struct zt_keyboard *keyboard = calloc(1, sizeof(*keyboard));
		keyboard->server = server;
		keyboard->wlr_keyboard = wlr_keyboard;
		set_default_keymap(wlr_keyboard);
		wlr_keyboard_set_repeat_info(wlr_keyboard, 25, 600);
		keyboard->modifiers.notify = keyboard_handle_modifiers;
		wl_signal_add(&wlr_keyboard->events.modifiers, &keyboard->modifiers);
		keyboard->key.notify = keyboard_handle_key;
		wl_signal_add(&wlr_keyboard->events.key, &keyboard->key);
		keyboard->destroy.notify = keyboard_handle_destroy;
		wl_signal_add(&device->events.destroy, &keyboard->destroy);
		wl_list_insert(&server->keyboards, &keyboard->link);
		wlr_log(WLR_INFO, "keys: %s", device->name);
	}
}

void seat_request_set_selection(struct wl_listener *listener, void *data) {
	struct zt_server *server = wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(server->seat, event->source, event->serial);
}

