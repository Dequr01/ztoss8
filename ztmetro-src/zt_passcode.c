#include "ztmetro_internal.h"
#include "zt_passcode.h"

/* ---- the passcode over the lock (zrn-passcoded; passcoded/LOCKSCREEN-SPEC.md) ----
 *
 * The shell never waits on the daemon: every request is a non-blocking
 * SOCK_SEQPACKET connection watched from the event loop, with a timer. A
 * passcode is asked for only while the last status (under 10 s old) said
 * enabled=1; the daemon down, slow, or answering anything else lets the
 * owner in with the swipe, as before. The digits are wiped after every send
 * and never logged. A password (kind alnum) is not typed on the lock yet:
 * Settings offers only a PIN; one set some other way falls back to the swipe
 * (logged). */
#define PC_STALE_MS	10000
#define PC_KEYS		12	/* 1-9, delete, 0, ok */
#define PC_EMERGENCY	12	/* the hit index of "emergency call" */

static int pc_cb_status(int fd, uint32_t mask, void *data);
static int pc_cb_verify(int fd, uint32_t mask, void *data);
void draw_pc(struct zt_server *server);

/* a request on a fresh non-blocking connection; the fd, or -1 */
static int pc_send(const char *msg, size_t len) {
	int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (fd < 0) return -1;
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", pc_socket_path());
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
			send(fd, msg, len, MSG_NOSIGNAL | MSG_DONTWAIT) != (ssize_t)len) {
		close(fd);
		return -1;
	}
	return fd;
}

static void pc_drop(struct zt_server *server, bool verify) {
	struct wl_event_source **w = verify ? &server->pc_watch : &server->pc_status_watch;
	int *fd = verify ? &server->pc_fd : &server->pc_status_fd;
	if (*w) { wl_event_source_remove(*w); *w = NULL; }
	if (*fd >= 0) { close(*fd); *fd = -1; }
	wl_event_source_timer_update(verify ? server->pc_verify_timer : server->pc_status_timer, 0);
}

bool pc_needed(struct zt_server *server) {
	return server->pc_required && server->pc_status_ms &&
		now_ms() - server->pc_status_ms < PC_STALE_MS;
}

void pc_status_refresh(struct zt_server *server) {
	if (server->pc_status_fd >= 0) return;	/* one already on its way */
	const char *req = "status\n";
	server->pc_status_fd = pc_send(req, strlen(req));
	if (server->pc_status_fd < 0) {
		if (server->pc_required) wlr_log(WLR_ERROR, "passcode: daemon unreachable, falling back to swipe");
		server->pc_required = false;
		return;
	}
	server->pc_status_watch = wl_event_loop_add_fd(server->loop, server->pc_status_fd,
		WL_EVENT_READABLE, pc_cb_status, server);
	wl_event_source_timer_update(server->pc_status_timer, PC_TIMEOUT_STATUS_MS);
}

int pc_status_late(void *data) {
	struct zt_server *server = data;
	pc_drop(server, false);
	if (server->pc_required) wlr_log(WLR_ERROR, "passcode: status timed out, falling back to swipe");
	server->pc_required = false;
	return 0;
}

static void pc_take_wait(struct zt_server *server, const char *reply) {
	long until = pc_get_long(reply, "locked_until", 0), now = pc_get_long(reply, "now", 0);
	server->pc_failures = (int)pc_get_long(reply, "failures", server->pc_failures);
	if (now > 0) server->pc_skew = (long)time(NULL) - now;
	server->pc_locked_until = until;
}

static long pc_wait_left(struct zt_server *server) {
	if (!server->pc_locked_until) return 0;
	long left = server->pc_locked_until - ((long)time(NULL) - server->pc_skew);
	return left > 0 ? left : 0;
}

static void pc_note_wait(struct zt_server *server) {
	long left = pc_wait_left(server);
	if (left > 0) {
		snprintf(server->pc_note, sizeof(server->pc_note), "try again in %ld:%02ld", left / 60, left % 60);
		server->pc_note_err = false;
		wl_event_source_timer_update(server->pc_tick_timer, ZT_TIMER_PC_TICK_MS);
	}
}

static int pc_cb_status(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	char reply[PC_MAX + 1];
	ssize_t n = recv(fd, reply, PC_MAX, MSG_DONTWAIT);
	pc_drop(server, false);
	if (n <= 0) {
		wlr_log(WLR_ERROR, "passcode: no status, falling back to swipe");
		server->pc_required = false;
		return 0;
	}
	reply[n] = 0;
	char kind[16];
	if (!pc_ok(reply)) {
		wlr_log(WLR_ERROR, "passcode: status not ok, falling back to swipe");
		server->pc_required = false;
		return 0;
	}
	pc_get(reply, "kind", kind, sizeof(kind));
	bool enabled = pc_get_long(reply, "enabled", 0) == 1;
	server->pc_length = (int)pc_get_long(reply, "length", 0);
	if (enabled && (strcmp(kind, "pin") || server->pc_length < 4 || server->pc_length > 16)) {
		wlr_log(WLR_ERROR, "passcode: kind %s not typed on the lock yet, falling back to swipe", kind);
		enabled = false;
	}
	server->pc_required = enabled;
	server->pc_status_ms = now_ms() | 1;
	pc_take_wait(server, reply);
	if (!enabled && server->pc_pad) {
		lock_snap_down(server);	/* turned off meanwhile: the plain lock again */
	} else if (server->pc_pad && pc_wait_left(server) > 0) {
		pc_note_wait(server);
		draw_pc(server);
	} else if (enabled && server->locked && !server->pc_layer.tex && !retro_on(server)) {
		draw_pc(server);	/* pre-bake opaque keypad while idle, never during drag */
	}
	return 0;
}

void pc_pad_reset(struct zt_server *server) {
	server->pc_pad = false;
	explicit_bzero(server->pc_typed, sizeof(server->pc_typed));
	pc_drop(server, true);
	server->pc_checking = false;
	server->pc_pressed = -1;
	if (server->pc_tick_timer) wl_event_source_timer_update(server->pc_tick_timer, 0);
	if (server->pc_idle_timer) wl_event_source_timer_update(server->pc_idle_timer, 0);
}

void pc_pad_open(struct zt_server *server) {
	lock_enter_keypad(server);
	pc_note_wait(server);
}

void pc_pad_close(struct zt_server *server) {
	if (!server->pc_pad && server->lock_state != LOCK_KEYPAD) return;
	lock_snap_down(server);
}

/* the answer to a check: in, a shake, a wait, or (anything odd) the swipe */
static void pc_verdict(struct zt_server *server, const char *reply) {
	server->pc_checking = false;
	char code[24] = "";
	if (reply && pc_ok(reply)) {
		wlr_log(WLR_INFO, "passcode ok");
		server->pc_failures = 0;
		server->pc_locked_until = 0;
		lock_enter_unlocking(server);
		return;
	}
	if (reply) pc_get(reply, "code", code, sizeof(code));
	if (reply && (!strcmp(code, "wrong") || !strcmp(code, "locked"))) {
		pc_take_wait(server, reply);
		wlr_log(WLR_INFO, "passcode wrong (%d)", server->pc_failures);
		server->pc_shake = 1.0f;
		animate(server, &server->pc_shake, 0.0f, ZT_ANIM_PC_SHAKE_MS, 0, true);
		hap(server, HAP_HEAVY, HG_SYSTEM);
		server->pc_note_err = true;
		if (!strcmp(code, "locked") || pc_wait_left(server) > 0) {
			pc_note_wait(server);
		} else if (server->pc_failures >= 3 && server->pc_failures < 5) {
			snprintf(server->pc_note, sizeof(server->pc_note), "wrong PIN. %d more tr%s before a wait",
				5 - server->pc_failures, 5 - server->pc_failures == 1 ? "y" : "ies");
		} else {
			snprintf(server->pc_note, sizeof(server->pc_note), "wrong PIN");
		}
		lock_pc_idle_arm(server);
		draw_pc(server);
		return;
	}
	wlr_log(WLR_ERROR, "passcode fallback: %s, falling back to swipe", reply ? (code[0] ? code : "bad reply") : "no reply");
	lock_enter_unlocking(server);
}

static int pc_cb_verify(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	char reply[PC_MAX + 1];
	ssize_t n = recv(fd, reply, PC_MAX, MSG_DONTWAIT);
	pc_drop(server, true);
	if (n > 0) reply[n] = 0;
	pc_verdict(server, n > 0 ? reply : NULL);
	explicit_bzero(reply, sizeof(reply));
	return 0;
}

int pc_verify_late(void *data) {
	struct zt_server *server = data;
	pc_drop(server, true);	/* a late reply is ignored */
	pc_verdict(server, NULL);
	return 0;
}

static void draw_pc_box(struct zt_server *server) {
	if (!server->width) return;
	double W = server->width;
	bool light = shell_light(server);
	double ar = ((server->accent >> 16) & 0xff) / 255.0, ag = ((server->accent >> 8) & 0xff) / 255.0,
		ab = (server->accent & 0xff) / 255.0;
	cairo_t *cr;
	struct zt_buffer *bb = zt_buffer_create(server, W, ZT_PC_BOX_H, &cr);
	int n = server->pc_length > 0 ? server->pc_length : 4;
	int typed = server->pc_checking ? n : (int)strlen(server->pc_typed);
	const char *prompt = server->pc_note[0] ? server->pc_note : "enter your password";
	if (server->pc_note[0] && server->pc_note_err) {
		cairo_set_source_rgb(cr, ar, ag, ab);
	} else if (server->pc_note[0]) {
		if (light) cairo_set_source_rgb(cr, ZT_RGB_PC_NOTE_LIGHT);
		else cairo_set_source_rgb(cr, ZT_RGB_PC_NOTE);
	} else {
		if (light) cairo_set_source_rgb(cr, ZT_RGB_PC_INK_LIGHT);
		else cairo_set_source_rgb(cr, 1, 1, 1);
	}
	draw_text(cr, prompt, FONT_REGULAR, server->pc_note[0] ? ZT_FONT_PC_NOTE : ZT_FONT_PC_PROMPT,
		0, typed > 0 ? 4 : 0, W, typed > 0 ? 28 : ZT_PC_BOX_H, true);
	if (typed > 0) {
		double spacing = 22.0, total_w = (typed - 1) * spacing;
		double sx = (W - total_w) / 2.0;
		if (light) cairo_set_source_rgb(cr, ZT_RGB_PC_INK_LIGHT);
		else cairo_set_source_rgb(cr, 1, 1, 1);
		for (int i = 0; i < typed; i++) {
			cairo_new_path(cr);
			cairo_arc(cr, sx + i * spacing, 46, 5.2, 0, 2 * M_PI);
			cairo_fill(cr);
		}
	}
	if (g_dump_name && !strcmp(g_dump_name, "pc-bg")) g_dump_name = "pc-box";
	zt_buffer_show(server, &server->pc_box_layer, bb, cr, W, ZT_PC_BOX_H);
	if (g_dump_name && !strcmp(g_dump_name, "pc-box")) g_dump_name = "raw-pc";
}

int pc_tick(void *data) {
	struct zt_server *server = data;
	if (!server->pc_pad) return 0;
	if (pc_wait_left(server) > 0) {
		pc_note_wait(server);
		draw_pc_box(server);
		damage(server);
		return 0;
	}
	server->pc_locked_until = 0;
	server->pc_note[0] = 0;
	draw_pc(server);
	return 0;
}

static void pc_submit(struct zt_server *server) {
	char msg[128];
	int len = snprintf(msg, sizeof(msg), "verify\npass=%s", server->pc_typed);
	explicit_bzero(server->pc_typed, sizeof(server->pc_typed));
	server->pc_fd = len > 0 && len < (int)sizeof(msg) ? pc_send(msg, (size_t)len) : -1;
	explicit_bzero(msg, sizeof(msg));
	if (server->pc_fd < 0) {
		pc_verdict(server, NULL);	/* the daemon went: never trapped */
		return;
	}
	server->pc_checking = true;
	motion_lease(now_ms() + 2500);	/* Argon2 at the clocks of a moving screen, not idle ones */
	server->pc_watch = wl_event_loop_add_fd(server->loop, server->pc_fd, WL_EVENT_READABLE, pc_cb_verify, server);
	wl_event_source_timer_update(server->pc_verify_timer, PC_TIMEOUT_CHECK_MS);
	snprintf(server->pc_note, sizeof(server->pc_note), "checking...");
	server->pc_note_err = false;
	draw_pc(server);
}

/* the pad's geometry, in screen points (Stitch WP8 passcode pad layout) */
struct pc_geo { double peek_h, pad_x, top, box_y, note_y, keys_y, kw, kh, gap, em_y; };
static struct pc_geo pc_geo(struct zt_server *server) {
	struct pc_geo g;
	g.gap = ZT_PC_KEY_GAP;
	g.pad_x = ZT_PC_PAD_X;
	g.kh = 58;
	g.kw = (server->width - 2.0 * g.pad_x - 2.0 * g.gap) / 3.0;
	double em_h = 40;
	g.em_y = server->height - NAV_H - em_h - 10;
	g.keys_y = g.em_y - 4 * g.kh - 3 * g.gap - 12;
	double max_peek = g.keys_y - ZT_PC_BOX_H - 16;
	double want_peek = round(server->height * ZT_PC_PEEK_FRAC);
	g.peek_h = want_peek < max_peek ? want_peek : (max_peek > 40 ? max_peek : 40);
	if (g.keys_y < g.peek_h + ZT_PC_BOX_H + 8) {
		g.kh = fmax(44, floor((g.em_y - g.peek_h - ZT_PC_BOX_H - 20 - 3 * g.gap) / 4.0));
		g.keys_y = g.em_y - 4 * g.kh - 3 * g.gap - 12;
	}
	g.box_y = g.peek_h + (g.keys_y - g.peek_h - ZT_PC_BOX_H) / 2.0;
	if (g.box_y < g.peek_h + 4) g.box_y = g.peek_h + 4;
	g.top = g.peek_h;
	g.note_y = g.box_y;
	return g;
}

/* which key (0..11), PC_EMERGENCY, or -1 */
static int pc_hit(struct zt_server *server, double x, double y) {
	struct pc_geo g = pc_geo(server);
	if (y >= g.em_y && y < g.em_y + 42 && x >= g.pad_x && x < server->width * 0.6) return PC_EMERGENCY;
	if (y < g.keys_y || y >= g.keys_y + 4 * g.kh + 3 * g.gap ||
			x < g.pad_x || x >= server->width - g.pad_x) return -1;
	int row = (int)((y - g.keys_y) / (g.kh + g.gap));
	int col = (int)((x - g.pad_x) / (g.kw + g.gap));
	if (row < 0 || row > 3 || col < 0 || col > 2) return -1;
	int k = row * 3 + col;
	if (k == 9) return -1; /* blank bottom-left cell */
	return k;
}

void draw_pc(struct zt_server *server) {
	if (!server->width) return;
	struct pc_geo g = pc_geo(server);
	double W = server->width, H = server->height;
	bool light = shell_light(server);
	double ar = ((server->accent >> 16) & 0xff) / 255.0, ag = ((server->accent >> 8) & 0xff) / 255.0,
		ab = (server->accent & 0xff) / 255.0;
	bool waiting = pc_wait_left(server) > 0, off = waiting || server->pc_checking;
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, W, H, &cr);

	/* Opaque base: top peeking lock wallpaper + themed passcode sheet below.
	 * Sits underneath the lock strip so Start/app never shows through. */
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgb(cr, 0, 0, 0);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

	/* Top peeking lockscreen wallpaper band with system tray (cached) */
	static cairo_surface_t *pc_peek_cache;
	static cairo_surface_t *pc_peek_wall;
	static int pc_peek_w, pc_peek_h, pc_peek_scale;
	static uint32_t pc_peek_accent;
	static uint64_t pc_peek_sgen;
	int peek_ih = (int)ceil(g.peek_h);
	if (!pc_peek_cache || pc_peek_wall != server->lock_wall ||
			pc_peek_w != (int)W || pc_peek_h != peek_ih ||
			pc_peek_scale != server->scale ||
			pc_peek_accent != server->accent ||
			pc_peek_sgen != server->status_gen) {
		if (pc_peek_cache) cairo_surface_destroy(pc_peek_cache);
		double s = server->scale > 0 ? server->scale : 1.0;
		pc_peek_cache = cairo_image_surface_create(CAIRO_FORMAT_RGB24,
			(int)ceil(W * s), (int)ceil(peek_ih * s));
		cairo_t *pc = cairo_create(pc_peek_cache);
		cairo_scale(pc, s, s);
		cairo_save(pc);
		cairo_rectangle(pc, 0, 0, W, g.peek_h);
		cairo_clip(pc);
		if (server->lock_wall) {
			double wh = cairo_image_surface_get_height(server->lock_wall) / s;
			cairo_scale(pc, 1.0 / s, 1.0 / s);
			cairo_set_source_surface(pc, server->lock_wall, 0, -(wh - g.peek_h) * s);
			cairo_paint(pc);
		} else {
			cairo_pattern_t *fade = cairo_pattern_create_linear(0, 0, 0, g.peek_h);
			cairo_pattern_add_color_stop_rgb(fade, 0.0, 0.04, 0.05, 0.06);
			cairo_pattern_add_color_stop_rgb(fade, 1.0, ar * 0.42, ag * 0.42, ab * 0.42);
			cairo_set_source(pc, fade);
			cairo_paint(pc);
			cairo_pattern_destroy(fade);
		}
		cairo_restore(pc);
		cairo_pattern_t *scrim = cairo_pattern_create_linear(0, 0, 0, g.peek_h);
		cairo_pattern_add_color_stop_rgba(scrim, 0.0, 0.04, 0.05, 0.06, 0.72);
		cairo_pattern_add_color_stop_rgba(scrim, 0.5, 0.0, 0.0, 0.0, 0.05);
		cairo_pattern_add_color_stop_rgba(scrim, 1.0, 0.04, 0.05, 0.06, 0.40);
		cairo_set_source(pc, scrim);
		cairo_rectangle(pc, 0, 0, W, g.peek_h);
		cairo_fill(pc);
		cairo_pattern_destroy(scrim);
		status_row(server, pc, false, false, false, 1);
		cairo_destroy(pc);
		pc_peek_wall = server->lock_wall;
		pc_peek_w = (int)W;
		pc_peek_h = peek_ih;
		pc_peek_scale = server->scale;
		pc_peek_accent = server->accent;
		pc_peek_sgen = server->status_gen;
	}
	cairo_save(cr);
	double ps = server->scale > 0 ? server->scale : 1.0;
	cairo_scale(cr, 1.0 / ps, 1.0 / ps);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_surface(cr, pc_peek_cache, 0, 0);
	cairo_paint(cr);
	cairo_restore(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

	/* Themed passcode sheet (dark surface in dark mode, light in light mode) */
	if (light) cairo_set_source_rgb(cr, ZT_RGB_PC_SHEET_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_PC_SHEET_DARK);
	cairo_rectangle(cr, 0, g.peek_h, W, H - g.peek_h - NAV_H);
	cairo_fill(cr);
	if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
	cairo_rectangle(cr, 0, g.peek_h, W, 1.0);
	cairo_fill(cr);

	/* Bottom hardware nav bar strip (opaque theme background + border) */
	if (NAV_H > 0) {
		set_rgb(cr, shell_bg_color(server));
		cairo_rectangle(cr, 0, H - NAV_H, W, NAV_H);
		cairo_fill(cr);
		if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
		else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
		cairo_rectangle(cr, 0, H - NAV_H, W, 1.0);
		cairo_fill(cr);
	}

	/* Classic WP8 3x4 keypad grid (empty bottom-left cell at index 9) */
	static const char *labels[PC_KEYS] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0", "" };
	for (int i = 0; i < PC_KEYS; i++) {
		if (i == 9) continue; /* authentic empty bottom-left cell */
		double x = g.pad_x + (i % 3) * (g.kw + g.gap);
		double y = g.keys_y + (i / 3) * (g.kh + g.gap);
		bool down = server->pc_pressed == i && !off;
		if (down) {
			cairo_set_source_rgb(cr, ar, ag, ab);
		} else if (light) {
			cairo_set_source_rgba(cr, ZT_RGB_PC_KEY_LIGHT, off ? ZT_ALPHA_PC_DISABLED_KEY : 1.0);
		} else {
			cairo_set_source_rgba(cr, ZT_RGB_PC_KEY_DARK, off ? ZT_ALPHA_PC_DISABLED_KEY : 1.0);
		}
		cairo_rectangle(cr, x, y, g.kw, g.kh);
		cairo_fill(cr);
		double ink_a = off ? ZT_ALPHA_PC_DISABLED_INK : 1.0;
		if (down || !light) cairo_set_source_rgba(cr, 1, 1, 1, ink_a);
		else cairo_set_source_rgba(cr, ZT_RGB_PC_INK_LIGHT, ink_a);
		if (i == 11) {
			/* Crisp vector backspace icon (pentagon + X) like WP8 */
			double cx = x + g.kw / 2.0, cy = y + g.kh / 2.0;
			cairo_set_line_width(cr, 2.0);
			cairo_move_to(cr, cx - 14, cy);
			cairo_line_to(cr, cx - 6, cy - 8.5);
			cairo_line_to(cr, cx + 13, cy - 8.5);
			cairo_line_to(cr, cx + 13, cy + 8.5);
			cairo_line_to(cr, cx - 6, cy + 8.5);
			cairo_close_path(cr);
			cairo_stroke(cr);
			cairo_move_to(cr, cx - 0.5, cy - 3.5);
			cairo_line_to(cr, cx + 6.5, cy + 3.5);
			cairo_move_to(cr, cx + 6.5, cy - 3.5);
			cairo_line_to(cr, cx - 0.5, cy + 3.5);
			cairo_stroke(cr);
		} else {
			draw_text(cr, labels[i], FONT_SEMILIGHT, ZT_FONT_PC_DIGIT, x, y, g.kw, g.kh, true);
		}
	}

	/* Bottom-left sharp 2pt-bordered "emergency call" button */
	double ew = text_width("emergency call", FONT_REGULAR, ZT_FONT_PC_EMERGENCY) + 26;
	double ex = g.pad_x + 2, ey = g.em_y + 2, eh = 36;
	bool em_down = server->pc_pressed == PC_EMERGENCY;
	if (!em_down) {
		if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
		else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
		cairo_rectangle(cr, ex, ey, ew, eh);
		cairo_fill(cr);
	}
	if (light) cairo_set_source_rgb(cr, ZT_RGB_PC_INK_LIGHT);
	else cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_set_line_width(cr, 2.0);
	cairo_rectangle(cr, ex, ey, ew, eh);
	if (em_down) cairo_fill(cr); else cairo_stroke(cr);
	if (em_down) {
		if (light) cairo_set_source_rgb(cr, 1, 1, 1);
		else cairo_set_source_rgb(cr, 0, 0, 0);
	}
	draw_text(cr, "emergency call", FONT_REGULAR, ZT_FONT_PC_EMERGENCY, ex, ey, ew, eh, true);
	if (g_dump_name && !strcmp(g_dump_name, "raw-pc")) g_dump_name = "pc-bg";
	zt_buffer_show(server, &server->pc_layer, buffer, cr, W, H);

	/* Centered prompt + masked dots layer (both visible; shakes on wrong PIN) */
	draw_pc_box(server);
	damage(server);
}

/* the pad drawn underneath the lock strip (revealed by lock_y moving up) */
void pc_render(struct zt_server *server) {
	if (!lock_keypad_under(server) || !server->pc_layer.tex) return;
	layer_draw(server, &server->pc_layer, 0, 0, 1.0f);
	if (server->pc_box_layer.tex) {
		float s = server->pc_shake;
		float dx = s > 0 ? 14.0f * s * sinf(s * 6.0f * (float)M_PI) : 0;
		layer_draw(server, &server->pc_box_layer, dx, (float)pc_geo(server).box_y, 1.0f);
	}
}

static void pc_emergency(struct zt_server *server) {
	wlr_log(WLR_INFO, "passcode: emergency call (the lock stays locked)");
	server->call_over_lock = true;
	run_detached("/bin/sh", "-c", "exec env ZTMETRO_NO_ENTRANCE=1 ztphone --emergency", NULL);
}

/* a finger on the pad (touch down): which key, lit at once */
void pc_touch_down(struct zt_server *server, struct touch_point *p, double x, double y) {
	int k = pc_hit(server, x, y);
	bool off = pc_wait_left(server) > 0 || server->pc_checking;
	p->index = k >= 0 && (k == PC_EMERGENCY || !off) ? 100 + k : -1;
	if (p->index >= 0) {
		server->pc_pressed = k;
		ui_sound(server, UIS_KEY);
		hap(server, HAP_TAP, HG_KEYS);
		draw_pc(server);
	}
}

/* the finger lifted: the key's action, or a swipe down closing the pad */
void pc_touch_up(struct zt_server *server, struct touch_point *p, bool cancelled) {
	int k = p->index >= 100 ? p->index - 100 : -1;
	bool was = server->pc_pressed >= 0;
	server->pc_pressed = -1;
	if (!cancelled && p->moved && p->py - p->py0 > server->height / ZT_LOCK_KEYPAD_CLOSE_FRAC) {
		lock_snap_down(server);
		return;
	}
	if (cancelled || k < 0 || p->moved) {
		if (was) draw_pc(server);
		return;
	}
	if (k == PC_EMERGENCY) {
		draw_pc(server);
		pc_emergency(server);
		return;
	}
	if (pc_wait_left(server) > 0 || server->pc_checking) return;
	lock_pc_idle_arm(server);
	size_t len = strlen(server->pc_typed);
	if (k == 11) {
		if (len) server->pc_typed[len - 1] = 0;
	} else if (len + 1 < sizeof(server->pc_typed) && (int)len < 16) {
		server->pc_typed[len] = (char)(k == 10 ? '0' : '1' + k);
		server->pc_typed[len + 1] = 0;
		if (server->pc_note_err) server->pc_note[0] = 0;
		if ((int)len + 1 == server->pc_length) {	/* the last digit: sent at once */
			pc_submit(server);
			return;
		}
	}
	draw_pc(server);
}

