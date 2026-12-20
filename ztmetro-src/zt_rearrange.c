#include "ztmetro_internal.h"
#include "zt_rearrange.h"

/* ---- rearranging Start ------------------------------------------------------ */

/* The round buttons a tile shows while it is held up: a pin struck through,
 * and an arrow for the next size. */
void draw_badges(struct zt_server *server) {
	struct zt_layer *layers[3] = { &server->badge_unpin, &server->badge_grow, &server->badge_shrink };
	for (int i = 0; i < 3; i++) {
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, BADGE, BADGE, &cr);
		double c = BADGE / 2.0;
		/* the theme's background inside, its ink for the ring and the mark */
		double ink = shell_light(server) ? 0 : 1;
		cairo_arc(cr, c, c, c - 1.5, 0, 2 * M_PI);
		cairo_set_source_rgb(cr, 1 - ink, 1 - ink, 1 - ink);
		cairo_fill_preserve(cr);
		cairo_set_source_rgb(cr, ink, ink, ink);
		cairo_set_line_width(cr, 2);
		cairo_stroke(cr);
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_SQUARE);
		cairo_translate(cr, c, c);
		if (i == 0) {
			/* a pin, and the stroke through it */
			cairo_rotate(cr, M_PI / 4);
			cairo_rectangle(cr, -3.5, -8, 7, 8);
			cairo_fill(cr);
			cairo_rectangle(cr, -6, 0, 12, 2.2);
			cairo_fill(cr);
			cairo_move_to(cr, 0, 2);
			cairo_line_to(cr, 0, 9);
			cairo_stroke(cr);
			cairo_rotate(cr, -M_PI / 2);
			cairo_move_to(cr, 0, -10);
			cairo_line_to(cr, 0, 10);
			cairo_stroke(cr);
		} else {
			/* down and to the right for larger, back up for small again */
			if (i == 2) {
				cairo_rotate(cr, M_PI);
			}
			cairo_move_to(cr, -6, -6);
			cairo_line_to(cr, 6, 6);
			cairo_move_to(cr, 6, -1);
			cairo_line_to(cr, 6, 6);
			cairo_line_to(cr, -1, 6);
			cairo_stroke(cr);
		}
		zt_buffer_show(server, layers[i], buffer, cr, BADGE, BADGE);
	}
}

/* Nothing may go on moving a tile's lean while the tiles change places in
 * the array: every tile at rest. */
static void tiles_rest(struct zt_server *server) {
	for (int i = 0; i < MAX_ANIMS; i++) {
		float *v = server->anims[i].value;
		if (server->anims[i].active && (void *)v >= (void *)server->tiles &&
				(void *)v < (void *)(server->tiles + MAX_TILES)) {
			server->anims[i].active = false;
		}
	}
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		t->tilt_x = t->tilt_y = 0;
		t->press = 1.0f;
		t->px = t->x + t->off_x;
		t->py = t->y + t->off_y;
	}
}

/* Start laid out again after a change: every tile starts from where it was
 * drawn and slides to its new place (see physics_step). */
static void tiles_replace(struct zt_server *server) {
	place_tiles(server);
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		if (!t->held) {
			t->off_x = (float)(t->px - t->x);
			t->off_y = (float)(t->py - t->y);
		}
	}
	server->moving = true;
	damage(server);
}

static void edit_begin(struct zt_server *server, int index) {
	if (!server->badge_unpin.tex) {
		draw_badges(server);
	}
	menu_hide(server);
	server->editing = true;
	server->edit = index;
	animate(server, &server->edit_t, 1.0f, EDIT_MS, 0, false);
	wlr_log(WLR_INFO, "start: editing '%s'", server->tiles[index].label);
}

void edit_end(struct zt_server *server) {
	if (!server->editing) {
		return;
	}
	server->editing = false;
	if (server->edit >= 0 && server->edit < server->n_tiles) {
		server->tiles[server->edit].held = false;
	}
	server->drag_touch = NULL;
	server->moving = true;
	animate(server, &server->edit_t, 0.0f, EDIT_MS, 0, false);
	wlr_log(WLR_INFO, "start: editing done");
}

/* 1: the unpin button of the tile being edited is under (x, y); 2: its size
 * button; 0: neither. Fingers are wider than the buttons. */
int badge_at(struct zt_server *server, double x, double y) {
	if (!server->editing || server->edit < 0 || server->edit >= server->n_tiles) {
		return 0;
	}
	struct tile *t = &server->tiles[server->edit];
	double grow = 1.06, cx = t->x + t->w / 2, cy = t->y + t->h / 2 + STATUS_H - server->scroll;
	/* the buttons' middles, as drawn (render_frame) */
	double bx = fmin(cx + t->w / 2 * grow - BADGE / 2.0 - 4, server->width - BADGE - 2) + BADGE / 2.0;
	double reach = BADGE / 2.0 + 9;
	if (fabs(x - bx) < reach && fabs(y - (cy - t->h / 2 * grow + 4)) < reach) {
		return 1;
	}
	if (fabs(x - bx) < reach && fabs(y - (cy + t->h / 2 * grow - 4)) < reach) {
		return 2;
	}
	return 0;
}

/* The finger carrying a tile has moved, or Start has moved under it: the tile
 * goes where the finger is, and when its middle comes over another tile it
 * takes that one's place in the order, the rest closing up behind. */
void tile_drag(struct zt_server *server, struct touch_point *p) {
	if (server->edit < 0 || server->edit >= server->n_tiles) {
		return;
	}
	struct tile *t = &server->tiles[server->edit];
	double left = p->x - p->gx, top = p->y - STATUS_H + server->scroll - p->gy;
	t->off_x = (float)(left - t->x);
	t->off_y = (float)(top - t->y);
	/* The cell under it: a small tile drops into the small cell its middle
	 * is over, any of them (Windows Phone 8.1); a medium or wide one onto
	 * the even cell its top left is nearest. The tiles it lands on move
	 * aside (place_tiles_free). */
	double gutter = round(server->width * 0.02), margin = 2 * gutter;
	double unit = (server->width - 2 * margin - (server->units - 1) * gutter) / server->units;
	double pitch = unit + gutter;
	int cw = t->size == TILE_SMALL ? 1 : t->size == TILE_MEDIUM ? 2 : 4;
	int r, c;
	if (cw == 1) {
		c = (int)floor((left + t->w / 2 - margin + gutter / 2) / pitch);
		r = (int)floor((top + t->h / 2 - TOP_PAD + gutter / 2) / pitch);
	} else {
		c = (int)lround((left - margin) / (2 * pitch)) * 2;
		r = (int)lround((top - TOP_PAD) / (2 * pitch)) * 2;
	}
	c = c < 0 ? 0 : c + cw > server->units ? server->units - cw : c;
	r = r < 0 ? 0 : r > TILE_ROWS - 4 ? TILE_ROWS - 4 : r;
	uint32_t now = now_ms();
	if ((r != t->row || c != t->col) && now - server->reorder_ms > 120) {
		server->reorder_ms = now;
		tiles_rest(server);
		/* every tile keeps the place it has now; the held one wants the new
		 * one (a tile laid out first-fit gets its place here) */
		for (int i = 0; i < server->n_tiles; i++) {
			struct tile *o = &server->tiles[i];
			if (!o->has_pos) {
				o->want_r = o->row;
				o->want_c = o->col;
				o->has_pos = true;
			}
		}
		t->want_r = r;
		t->want_c = c;
		t->has_pos = true;
		hap(server, HAP_TICK, HG_TILES);
		server->tapped = -1;
		tiles_replace(server);
		t->off_x = (float)(left - t->x);
		t->off_y = (float)(top - t->y);
	}
	damage(server);
}

/* The next size: small, medium, wide, and small again. */
void tile_resize(struct zt_server *server, int index) {
	tiles_rest(server);
	struct tile *t = &server->tiles[index];
	t->size = t->size == TILE_SMALL ? TILE_MEDIUM : t->size == TILE_MEDIUM ? TILE_WIDE : TILE_SMALL;
	tiles_replace(server);
	t->off_x = t->off_y = 0;	/* it changes shape where it stands */
	draw_tile(server, index);
	save_tiles(server);
	hap(server, HAP_CLICK, HG_TILES);
}

void tile_unpin(struct zt_server *server, int index) {
	wlr_log(WLR_INFO, "start: unpinned '%s'", server->tiles[index].label);
	tiles_rest(server);
	GLuint tex = server->tiles[index].layer.tex;
	if (tex && gl_begin(server)) {
		glDeleteTextures(1, &tex);
		gl_end(server);
	}
	memmove(&server->tiles[index], &server->tiles[index + 1],
		(size_t)(server->n_tiles - 1 - index) * sizeof(struct tile));
	server->n_tiles--;
	memset(&server->tiles[server->n_tiles], 0, sizeof(struct tile));
	server->tapped = -1;
	/* no tile is held up any more: the others come back at once */
	server->editing = false;
	server->edit = -1;
	server->drag_touch = NULL;
	snap(server, &server->edit_t, 0.0f);
	tiles_replace(server);
	save_tiles(server);
	hap(server, HAP_CLICK, HG_TILES);
}

/* A row of the app list onto Start, as a medium tile in the accent colour
 * with the glyph made from its icon: last on Start, which goes there to show
 * it arrive. */
void pin_item(struct zt_server *server, int index) {
	struct app_item *it = &server->items[index];
	int at = tile_of(server, it->command);
	if (at < 0 && server->n_tiles < MAX_TILES) {
		char label[48], icon[80];
		snprintf(label, sizeof(label), "%s", it->name);
		snprintf(icon, sizeof(icon), "@%s", it->key);
		tiles_rest(server);
		add_tile(server, TILE_MEDIUM, "accent", label, icon, it->command);
		at = server->n_tiles - 1;
		tiles_replace(server);
		draw_tile(server, at);
		save_tiles(server);
		wlr_log(WLR_INFO, "start: pinned '%s'", it->name);
		server->tiles[at].press = 0.4f;
		animate(server, &server->tiles[at].press, 1.0f, ZT_ANIM_PIN_PRESS_MS, PAGE_MS - 80, false);
	}
	if (at >= 0) {
		struct tile *t = &server->tiles[at];
		double visible = server->height - STATUS_H - NAV_H, max = scroll_max(server, false);
		double to = t->y + t->h + 24 - visible;
		if (start_land(server)) {
			to = t->x + t->w + 24 - land_start_w(server);	/* (landscape scrolls across) */
		}
		server->scroll = to < 0 ? 0 : to > max ? max : to;
		server->scroll_v = 0;
	}
	page_go(server, 0.0f, 0.0f);
}

/* The Start button on Start itself: out of whatever was going on, then back
 * to the tiles, then to the top of them. */
void home_reset(struct zt_server *server) {
	server->board_state = 0;
	if (server->menu_open) {
		menu_hide(server);
	} else if (server->editing) {
		edit_end(server);
	} else if (server->page > 0.5f) {
		search_end(server);
		page_go(server, 0.0f, 0.0f);
	} else if (server->scroll > 1) {
		/* thrown just hard enough to come to rest at the top */
		server->scroll_v = (float)(-server->scroll / SCROLL_TAU_MS);
		server->moving = true;
		damage(server);
	}
}

/* The lean of the tile or row a still finger is on (see PRESS_DELAY_MS). */
void start_press_show(struct zt_server *server, struct touch_point *p) {
	p->press_shown = true;
	if (p->on_list) {
		item_press(server, p->index, p->x0, p->y0);
	} else {
		tile_press(server, p->index, p->x0, p->y0);
	}
}

int press_fired(void *data) {
	struct zt_server *server = data;
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
		if (p->used && p->role == ROLE_START && p->index >= 0 && !p->moved && !p->press_shown &&
				!p->dragging && !p->long_pressed) {
			start_press_show(server, p);
		}
	}
	return 0;
}

/* A nav button, or the phone's own key for it, pressed and let go. */
void nav_activate(struct zt_server *server, int index) {
	if (server->locked && server->pc_pad) {
		if (index == NAV_BACK) pc_pad_close(server);	/* the lock drops back */
		return;
	}
	if (server->switcher) {
		switcher_close(server);	/* any button: back to where we were */
		return;
	}
	if (index == NAV_SEARCH && server->osk_visible) {
		wlr_log(WLR_INFO, "nav: search while the keyboard is up (keyboard dismissed)");
		osk_show(server, false);
		return;
	}
	if (server->hyper && index != NAV_SEARCH) {
		hyper_close(server);	/* back, or Start: it goes, and nothing else */
		if (index == NAV_BACK) {
			return;
		}
	}
	if (index == NAV_START) {
		wlr_log(WLR_INFO, "nav: start");
		if (server->shown) {
			show_toplevel(server, NULL);
		} else if (retro_on(server)) {
			dm_launcher_home(server->dm, wall_ms());
			damage(server);
		} else {
			home_reset(server);
		}
	} else if (index == NAV_BACK) {
		wlr_log(WLR_INFO, "nav: back");
		if (server->shade_open || server->shade_h > 10.0f) {
			shade_set_open(server, false);
			return;
		}
		if (server->shown && server->shown->android_runtime && server->osk_visible) {
			osk_show(server, false);
			const char *id = server->shown->xdg_toplevel->app_id;
			if (id && !strncmp(id, "waydroid.", 9)) {
				vkbd_send(server, KEY_ESC, false);
			}
		} else if (server->shown && background_app(server->shown)) {
                server->shown->background_hidden = true;
                show_toplevel(server, NULL);
            } else if (server->shown) {
			vkbd_send(server, KEY_ESC, false);
		} else if (retro_on(server)) {
			dm_launcher_back(server->dm, wall_ms());
			damage(server);
		} else if (server->menu_open) {
			menu_hide(server);
		} else if (server->board_state) {
			board_close(server);	/* no scroll */
		} else if (server->searching) {
			search_end(server);
		} else if (server->editing) {
			edit_end(server);
		} else if (server->page > 0.5f) {
			page_go(server, 0.0f, 0.0f);
		}
	} else {
		wlr_log(WLR_INFO, "nav: search (Hyperscan)");
		if (server->hyper) {
			hyper_close(server);
		} else {
			if (server->shade_open || server->shade_h > 10.0f) {
				shade_set_open(server, false);
			}
			if (server->searching) {
				search_end(server);
			}
			hyper_open(server);
		}
	}
}

/* A nav button, or the phone's own key for it, held. */
void nav_hold(struct zt_server *server, int index) {
	hap(server, HAP_HEAVY, HG_NAV);
	if (index == NAV_BACK) {
		wlr_log(WLR_INFO, "nav: long press on back");
		show_next_app(server);
	} else if (index == NAV_START) {
		wlr_log(WLR_INFO, "nav: long press on start");
		switcher_open(server);
	} else if (index == NAV_SEARCH) {
		/* held: the keyboard, for an app that does not ask for it */
		wlr_log(WLR_INFO, "nav: long press on search (keyboard toggle)");
		if (server->shown && !server->hyper) {
			osk_show(server, !server->osk_visible);
		}
	}
}

int long_press_fired(void *data) {
	struct zt_server *server = data;
	uint32_t now = now_ms();
	for (int i = 0; i < MAX_TOUCH; i++) {
		struct touch_point *p = &server->touches[i];
        if (p->used && p == server->osk_cursor_touch && p->role == ROLE_CURSOR &&
                !p->long_pressed && !p->moved && server->osk_visible &&
                now - p->down_ms >= LONG_PRESS_MS - 30) {
            p->long_pressed = true;
            p->lx = p->x; p->ly = p->y;
            server->osk_trackpad = true;
            server->osk_pressed = -1;
            hap(server, HAP_TICK, HG_KEYS);
            draw_osk(server);
            continue;
        }
		if (p->used && p->role == ROLE_SHADE && !server->shade_open && !p->moved && server->orient == 0 &&
				!p->long_pressed && p->py0 <= STATUS_H + 12 && now - p->down_ms >= PEEK_HOLD_MS - 30) {
			/* (upright only: the peek's second line is laid out for it) */
			/* resting on the status bar: its second line comes down */
			p->long_pressed = true;
			hap(server, HAP_TICK, HG_SYSTEM);
			peek_show(server, true);
			continue;
		}
		if (p->used && p->role == ROLE_START && !p->moved && p->index >= 0 && !p->long_pressed &&
				now - p->down_ms >= LONG_PRESS_MS - 30) {
			p->long_pressed = true;
			if (!p->on_list && start_land(server)) {
				/* Start is rearranged upright only: held in landscape, the
				 * tile only comes back up, and the lift launches nothing */
				tile_release(server, p->index);
				p->index = -1;
				continue;
			}
			hap(server, HAP_HEAVY, HG_TILES);
			if (p->on_list) {
				/* held on a row: its menu */
				item_release(server, p->index);
				menu_show(server, p->index);
				p->index = -1;
				p->role = ROLE_MENU;
			} else {
				/* held on a tile: it comes up, to be moved, resized or unpinned */
				struct tile *t = &server->tiles[p->index];
				tile_release(server, p->index);
				edit_begin(server, p->index);
				p->dragging = true;
				p->gx = p->x - t->x;
				p->gy = p->y - STATUS_H + server->scroll - t->y;
				t->held = true;
				server->drag_touch = p;
				p->index = -1;
			}
			continue;
		}
		if (p->used && p->role == ROLE_NAV && !p->moved) {
			p->long_pressed = true;
			nav_hold(server, p->index);
		}
	}
	return 0;
}

