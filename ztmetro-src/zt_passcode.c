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
		server->pc_pad = false;	/* turned off meanwhile: the plain lock again */
		explicit_bzero(server->pc_typed, sizeof(server->pc_typed));
		animate(server, &server->lock_y, 0.0f, ZT_ANIM_PC_LOCK_MS, 0, false);
		damage(server);
	} else if (server->pc_pad && pc_wait_left(server) > 0) {
		pc_note_wait(server);
		draw_pc(server);
	}
	return 0;
}

void pc_pad_open(struct zt_server *server) {
	server->pc_pad = true;
	explicit_bzero(server->pc_typed, sizeof(server->pc_typed));
	server->pc_note[0] = 0;
	server->pc_pressed = -1;
	pc_note_wait(server);
	/* the lock settles back (the finger lifted it): only the photo shows
	 * round the pad, never what is under the lock; the clock and the
	 * notification row go while the pad is up */
	server->pc_slide = 0.0f;
	animate(server, &server->lock_y, 0.0f, ZT_ANIM_PC_LOCK_MS, 0, false);
	animate_wplog(server, &server->pc_slide, 1.0f, ZT_ANIM_PC_SLIDE_MS, 0, 5.0f);
	draw_pc(server);
	pc_status_refresh(server);	/* (a wait set meanwhile shows) */
	wlr_log(WLR_INFO, "passcode: pad up");
}

void pc_pad_close(struct zt_server *server) {
	if (!server->pc_pad) return;
	server->pc_pad = false;
	explicit_bzero(server->pc_typed, sizeof(server->pc_typed));
	pc_drop(server, true);
	server->pc_checking = false;
	animate(server, &server->lock_y, 0.0f, ZT_ANIM_PC_LOCK_MS, 0, false);
	damage(server);
}

/* the answer to a check: in, a shake, a wait, or (anything odd) the swipe */
static void pc_verdict(struct zt_server *server, const char *reply) {
	server->pc_checking = false;
	char code[24] = "";
	if (reply && pc_ok(reply)) {
		wlr_log(WLR_INFO, "passcode ok");
		server->pc_failures = 0;
		server->pc_locked_until = 0;
		lock_open(server);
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
		draw_pc(server);
		return;
	}
	wlr_log(WLR_ERROR, "passcode fallback: %s, falling back to swipe", reply ? (code[0] ? code : "bad reply") : "no reply");
	lock_open(server);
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

int pc_tick(void *data) {
	struct zt_server *server = data;
	if (!server->pc_pad) return 0;
	if (pc_wait_left(server) > 0) {
		pc_note_wait(server);
	} else {
		server->pc_locked_until = 0;
		server->pc_note[0] = 0;
	}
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

/* the pad's geometry, in screen points (exact Windows Phone 8.1 layout) */
struct pc_geo { double top, box_y, note_y, keys_y, kw, kh, gap, em_y; };
static struct pc_geo pc_geo(struct zt_server *server) {
	struct pc_geo g;
	g.gap = 3;
	g.kh = 60;
	g.kw = (server->width - 2 * g.gap) / 3.0;
	double em_h = 44;
	g.em_y = server->height - NAV_H - em_h - 10;
	g.keys_y = g.em_y - 4 * g.kh - 3 * g.gap - 12;
	g.box_y = g.keys_y - 54;
	g.top = g.box_y - 10;
	g.note_y = g.top + 2;
	return g;
}

/* which key (0..11), PC_EMERGENCY, or -1 */
static int pc_hit(struct zt_server *server, double x, double y) {
	struct pc_geo g = pc_geo(server);
	if (y >= g.em_y && y < g.em_y + 44 && x >= 10 && x < server->width * 0.55) return PC_EMERGENCY;
	if (y < g.keys_y || y >= g.keys_y + 4 * (g.kh + g.gap) || x < 0 || x >= server->width) return -1;
	int row = (int)((y - g.keys_y) / (g.kh + g.gap)), col = (int)(x / (g.kw + g.gap));
	if (row > 3 || col > 2) return -1;
	int k = row * 3 + col;
	if (k == 9) return -1; /* blank bottom-left tile */
	return k;
}

void draw_pc(struct zt_server *server) {
	if (!server->width) return;
	struct pc_geo g = pc_geo(server);
	double W = server->width, H = server->height;
	double ar = ((server->accent >> 16) & 0xff) / 255.0, ag = ((server->accent >> 8) & 0xff) / 255.0,
		ab = (server->accent & 0xff) / 255.0;
	bool waiting = pc_wait_left(server) > 0, off = waiting || server->pc_checking;
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, W, H, &cr);
	/* Transparent upper half so the lockscreen wallpaper shows above the pad */
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgba(cr, 0, 0, 0, 0);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	/* Solid dark charcoal panel below wallpaper (exact WP 8.1 look) */
	cairo_set_source_rgb(cr, ZT_RGB_PC_PANEL);
	cairo_rectangle(cr, 0, g.top, W, H - g.top);
	cairo_fill(cr);
	static const char *labels[PC_KEYS] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0", "" };
	for (int i = 0; i < PC_KEYS; i++) {
		double x = (i % 3) * (g.kw + g.gap), y = g.keys_y + (i / 3) * (g.kh + g.gap);
		bool down = (i != 9) && server->pc_pressed == i && !off;
		if (down) cairo_set_source_rgb(cr, ar, ag, ab);
		else cairo_set_source_rgba(cr, ZT_RGB_PC_KEY_RGB, off ? ZT_ALPHA_PC_DISABLED_KEY : 1.0);
		cairo_rectangle(cr, x, y, g.kw, g.kh);
		cairo_fill(cr);
		if (i == 11) {
			/* Crisp vector backspace icon (pentagon + X) like WP 8.1 */
			double cx = x + g.kw / 2.0, cy = y + g.kh / 2.0;
			cairo_set_source_rgba(cr, 1, 1, 1, off ? ZT_ALPHA_PC_DISABLED_INK : 1.0);
			cairo_set_line_width(cr, 2.0);
			cairo_move_to(cr, cx - 15, cy);
			cairo_line_to(cr, cx - 7, cy - 9);
			cairo_line_to(cr, cx + 14, cy - 9);
			cairo_line_to(cr, cx + 14, cy + 9);
			cairo_line_to(cr, cx - 7, cy + 9);
			cairo_close_path(cr);
			cairo_stroke(cr);
			cairo_move_to(cr, cx - 1, cy - 4);
			cairo_line_to(cr, cx + 7, cy + 4);
			cairo_move_to(cr, cx + 7, cy - 4);
			cairo_line_to(cr, cx - 1, cy + 4);
			cairo_stroke(cr);
		} else if (labels[i][0]) {
			cairo_set_source_rgba(cr, 1, 1, 1, off ? ZT_ALPHA_PC_DISABLED_INK : 1.0);
			draw_text(cr, labels[i], FONT_SEMILIGHT, ZT_FONT_PC_DIGIT, x, y, g.kw, g.kh, true);
		}
	}
	/* Bottom-left white-bordered "emergency call" button */
	double ew = text_width("emergency call", FONT_REGULAR, ZT_FONT_PC_EMERGENCY) + 26;
	double ex = 12, ey = g.em_y + 3, eh = 36;
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_set_line_width(cr, 2.0);
	cairo_rectangle(cr, ex, ey, ew, eh);
	if (server->pc_pressed == PC_EMERGENCY) cairo_fill(cr); else cairo_stroke(cr);
	if (server->pc_pressed == PC_EMERGENCY) cairo_set_source_rgb(cr, 0, 0, 0);
	draw_text(cr, "emergency call", FONT_REGULAR, ZT_FONT_PC_EMERGENCY, ex, ey, ew, eh, true);
	zt_buffer_show(server, &server->pc_layer, buffer, cr, W, H);
	/* Centered header/dots layer (shakes on wrong PIN, stays filled while checking!) */
	struct zt_buffer *bb = zt_buffer_create(server, W, 52, &cr);
	int n = server->pc_length > 0 ? server->pc_length : 4;
	int typed = server->pc_checking ? n : (int)strlen(server->pc_typed);
	if (typed > 0) {
		double spacing = 22.0, total_w = (typed - 1) * spacing;
		double sx = (W - total_w) / 2.0;
		cairo_set_source_rgb(cr, 1, 1, 1);
		for (int i = 0; i < typed; i++) {
			cairo_arc(cr, sx + i * spacing, 26, 5.5, 0, 2 * M_PI);
			cairo_fill(cr);
		}
	} else if (server->pc_note[0]) {
		if (server->pc_note_err) cairo_set_source_rgb(cr, ar, ag, ab);
		else cairo_set_source_rgb(cr, ZT_RGB_PC_NOTE);
		draw_text(cr, server->pc_note, FONT_REGULAR, ZT_FONT_PC_NOTE, 0, 0, W, 52, true);
	} else {
		cairo_set_source_rgb(cr, 1, 1, 1);
		draw_text(cr, "enter your password", FONT_REGULAR, ZT_FONT_PC_PROMPT, 0, 0, W, 52, true);
	}
	zt_buffer_show(server, &server->pc_box_layer, bb, cr, W, 52);
	damage(server);
}

/* the pad drawn over the lock (render): the boxes shaken by pc_shake */
void pc_render(struct zt_server *server) {
	if (!server->pc_pad || !server->locked || !server->pc_layer.tex) return;
	float s_slide = server->pc_slide < 0.0f ? 0.0f : (server->pc_slide > 1.0f ? 1.0f : server->pc_slide);
	float pad_off = (1.0f - s_slide) * (float)(server->height - pc_geo(server).top);
	layer_draw(server, &server->pc_layer, 0, pad_off, 1.0f);
	if (server->pc_box_layer.tex) {
		float s = server->pc_shake;
		float dx = s > 0 ? 14.0f * s * sinf(s * 6.0f * (float)M_PI) : 0;
		layer_draw(server, &server->pc_box_layer, dx, (float)pc_geo(server).box_y + pad_off, 1.0f);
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
	if (!cancelled && p->moved && p->py - p->py0 > server->height / 6.0) {
		pc_pad_close(server);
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
	size_t len = strlen(server->pc_typed);
	if (k == 11) {
		if (len) server->pc_typed[len - 1] = 0;
	} else if (len + 1 < sizeof(server->pc_typed) && (int)len < 16) {
		server->pc_typed[len] = (char)(k == 10 ? '0' : '1' + k);
		server->pc_typed[len + 1] = 0;
		if (server->pc_note_err) server->pc_note[0] = 0;
		if ((int)len + 1 == server->pc_length) {	/* the last digit: sent at once */
			draw_pc(server);
			pc_submit(server);
			return;
		}
	}
	draw_pc(server);
}

