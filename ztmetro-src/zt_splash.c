#include "ztmetro_internal.h"
#include "zt_splash.h"

/* ---- the splash's tree ------------------------------------------------------
 *
 * The boot splash daemon (splash/ztos-splash.c) draws "ztOS" on the
 * framebuffer with what systemd is starting as a `tree` under it, and stops
 * drawing when this shell takes the display. It goes on writing that tree to
 * SPLASH_TREE_FILE (replaced whole: a temporary file renamed over it), and
 * under the same logo the shell draws the same picture while its splash is
 * up: the guides, unit names in the theme's ink, processes in grey, finished
 * ones dimmed, failed ones red with "failed" at the right, and a long-running
 * one's seconds. The file:
 *
 *	geometry <x_pt> <y_pt> <row_pt> <font_pt> <rows_max> <font family...>
 *	<depth> <state> <secs> <text>		(state: run done failed more init)
 *
 * Read when its directory says it changed (inotify on the event loop: no
 * timer, no frame while nothing changes); a missing file or directory, or a
 * daemon already told to go (SPLASH_TREE_DONE), is no tree; a malformed one
 * leaves the picture as it was. The splash removed, SPLASH_TREE_DONE tells
 * the daemon to quit. The colours and the guides' geometry are the daemon's
 * (paint_row), so that its last frame and the shell's first are the same. */
#define SPLASH_TREE_DIR		"/run/ztos-splash"
#define SPLASH_TREE_FILE	SPLASH_TREE_DIR "/tree"
#define SPLASH_TREE_DONE	SPLASH_TREE_DIR "/done"
#define SPLASH_TREE_ROWS	48
#define SPLASH_TREE_DEPTH	6
#define SPLASH_TREE_GUIDE_PT	0.5	/* the daemon's GUIDE_PT */

enum { TREE_RUN, TREE_DONE, TREE_FAILED, TREE_MORE, TREE_INIT };

struct splash_tree {
	double x, y, row, font;
	int rows_max;
	char family[128];
	int n;
	struct {
		int depth, state, secs;
		char guides[SPLASH_TREE_DEPTH];	/* per level: ' ', 'v' │, 't' ├──, 'l' └── */
		char text[160];
	} rows[SPLASH_TREE_ROWS];
};
static struct splash_tree g_tree;	/* as last read (kept for a theme change) */
static bool g_tree_ok;

/* the file's text into `t`; false (and `t` untouched in what matters) if it
 * is not as described */
static bool splash_tree_parse(char *text, struct splash_tree *t) {
	char *save = NULL, *line = strtok_r(text, "\n", &save);
	int off = 0;
	if (!line || sscanf(line, "geometry %lf %lf %lf %lf %d %n", &t->x, &t->y, &t->row, &t->font,
			&t->rows_max, &off) != 5 || off <= 0) {
		return false;
	}
	snprintf(t->family, sizeof(t->family), "%s", line + off);
	if (!t->family[0] || t->x < 0 || t->x > 200 || t->y < 0 || t->y > 4000 || t->row < 4 ||
			t->row > 100 || t->font < 3 || t->font > 72 || t->rows_max < 0) {
		return false;
	}
	int max = t->rows_max < SPLASH_TREE_ROWS ? t->rows_max : SPLASH_TREE_ROWS;
	t->n = 0;
	while ((line = strtok_r(NULL, "\n", &save)) && t->n < max) {
		int depth, secs, at = 0;
		char state[16];
		if (sscanf(line, "%d %15s %d %n", &depth, state, &secs, &at) != 3 || at <= 0 || depth < 0) {
			return false;
		}
		int st = strcmp(state, "run") == 0 ? TREE_RUN : strcmp(state, "done") == 0 ? TREE_DONE :
			strcmp(state, "failed") == 0 ? TREE_FAILED : strcmp(state, "more") == 0 ? TREE_MORE :
			strcmp(state, "init") == 0 ? TREE_INIT : -1;
		if (st < 0) {
			return false;
		}
		t->rows[t->n].depth = depth > SPLASH_TREE_DEPTH ? SPLASH_TREE_DEPTH : depth;
		t->rows[t->n].state = st;
		t->rows[t->n].secs = secs < 0 ? 0 : secs;
		snprintf(t->rows[t->n].text, sizeof(t->rows[t->n].text), "%s", line + at);
		t->n++;
	}
	/* `tree`'s guides (the daemon's build_rows): level e of row i goes on
	 * when a later row at depth e comes before any row shallower than e */
	for (int i = 0; i < t->n; i++) {
		int d = t->rows[i].depth;
		memset(t->rows[i].guides, ' ', sizeof(t->rows[i].guides));
		for (int e = 1; e <= d; e++) {
			bool more = false;
			for (int j = i + 1; j < t->n; j++) {
				if (t->rows[j].depth <= e) {
					more = t->rows[j].depth == e;
					break;
				}
			}
			t->rows[i].guides[e - 1] = e == d ? (more ? 't' : 'l') : (more ? 'v' : ' ');
		}
	}
	return true;
}

static PangoLayout *splash_tree_text(cairo_t *cr, const struct splash_tree *t, const char *text) {
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = pango_font_description_from_string(t->family);
	pango_font_description_set_absolute_size(desc, t->font * PANGO_SCALE);
	pango_layout_set_font_description(layout, desc);
	pango_font_description_free(desc);
	pango_layout_set_text(layout, text, -1);
	return layout;
}

/* g_tree as its layer: rows at the daemon's whole pixels (row_px), from a
 * layer whose top is on a whole pixel */
static void splash_tree_bake(struct zt_server *server) {
	const struct splash_tree *t = &g_tree;
	server->tree_shown = false;
	if (!g_tree_ok || t->n <= 0 || server->width <= 0 || retro_on(server)) {
		return;
	}
	double s = server->scale;
	int base = (int)floor(t->y * s);
	int bottom = (int)lround((t->y + t->n * t->row) * s) + 1;
	double h = (bottom - base) / s;
	if (h <= 0) {
		return;
	}
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, h, &cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	/* the daemon's measures: a monospace cell, a row's text height */
	PangoLayout *cell = splash_tree_text(cr, t, "0000000000");
	PangoRectangle ink, logical;
	pango_layout_get_extents(cell, &ink, &logical);
	double cw = logical.width / (double)PANGO_SCALE / 10.0, text_h = logical.height / (double)PANGO_SCALE;
	g_object_unref(cell);
	bool light = shell_light(server);
	uint32_t ink_rgb = shell_fg_color(server);
	double proc = light ? 0.38 : 0.62, dim = light ? 0.62 : 0.38, guide = light ? 0.55 : 0.45;
	const double fail[3] = { 0.898, 0.078, 0.0 };	/* Metro red, #E51400 */
	int pw = (int)ceil(server->width * s);
	for (int i = 0; i < t->n; i++) {
		int y0 = (int)lround((t->y + i * t->row) * s) - base;
		int rh = (int)lround((t->y + (i + 1) * t->row) * s) - base - y0;
		if (rh <= 0) {
			continue;
		}
		int depth = t->rows[i].depth, state = t->rows[i].state;
		cairo_save(cr);
		cairo_identity_matrix(cr);	/* (pixels, as the daemon's strip) */
		cairo_rectangle(cr, 0, y0, pw, rh);
		cairo_clip(cr);
		int lw = (int)lround(SPLASH_TREE_GUIDE_PT * s);
		if (lw < 1) lw = 1;
		int ym = rh / 2 - lw / 2;
		double cwp = cw * s;
		cairo_set_source_rgb(cr, guide, guide, guide);
		for (int k = 0; k < depth; k++) {
			char g = t->rows[i].guides[k];
			double x0 = (t->x + k * 4 * cw) * s;
			int xc = (int)lround(x0 + cwp / 2) - lw / 2;
			int arm = (int)lround(x0 + 2.75 * cwp) - xc;
			if (g == 'v' || g == 't') cairo_rectangle(cr, xc, y0, lw, rh);
			if (g == 'l') cairo_rectangle(cr, xc, y0, lw, ym + lw);
			if (g == 't' || g == 'l') cairo_rectangle(cr, xc, y0 + ym, arm, lw);
		}
		cairo_fill(cr);
		cairo_translate(cr, 0, y0);
		cairo_scale(cr, s, s);
		double tx = t->x + depth * 4 * cw, ty = (t->row - text_h) / 2, right = server->width - t->x;
		char suffix[24] = "";
		if (state == TREE_FAILED) {
			snprintf(suffix, sizeof(suffix), "failed");
		} else if (t->rows[i].secs > 0) {
			snprintf(suffix, sizeof(suffix), "%d s", t->rows[i].secs);
		}
		if (suffix[0]) {
			PangoLayout *sl = splash_tree_text(cr, t, suffix);
			int sw, sh;
			pango_layout_get_size(sl, &sw, &sh);
			double w = sw / (double)PANGO_SCALE;
			if (state == TREE_FAILED) {
				cairo_set_source_rgb(cr, fail[0], fail[1], fail[2]);
			} else {
				cairo_set_source_rgb(cr, dim, dim, dim);
			}
			cairo_move_to(cr, right - w, ty);
			pango_cairo_show_layout(cr, sl);
			g_object_unref(sl);
			right -= w + 2 * cw;
		}
		PangoLayout *tl = splash_tree_text(cr, t, t->rows[i].text);
		if (right > tx) {
			pango_layout_set_width(tl, (int)((right - tx) * PANGO_SCALE));
		}
		pango_layout_set_ellipsize(tl, PANGO_ELLIPSIZE_END);
		if (state == TREE_FAILED) {
			cairo_set_source_rgb(cr, fail[0], fail[1], fail[2]);
		} else if (state == TREE_DONE || state == TREE_MORE) {
			cairo_set_source_rgb(cr, dim, dim, dim);
		} else if (state == TREE_RUN && depth >= 2) {
			cairo_set_source_rgb(cr, proc, proc, proc);	/* a unit's process */
		} else {
			set_rgb(cr, ink_rgb);	/* INIT and the units */
		}
		cairo_move_to(cr, tx, ty);
		pango_cairo_show_layout(cr, tl);
		g_object_unref(tl);
		cairo_restore(cr);
	}
	zt_buffer_show(server, &server->tree_layer, buffer, cr, server->width, h);
	server->tree_y = (float)(base / s);
	server->tree_shown = server->tree_layer.tex != 0;
}

/* The file read (non-blocking, a few KB on tmpfs) and, if it changed and
 * reads well, baked; true if what is shown changed. */
static bool splash_tree_read(struct zt_server *server) {
	if (access(SPLASH_TREE_DONE, F_OK) == 0) {
		bool was = server->tree_shown;
		server->tree_shown = false;
		g_tree_ok = false;
		return was;
	}
	char text[16384];
	int fd = open(SPLASH_TREE_FILE, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		bool was = server->tree_shown;
		server->tree_shown = false;	/* (no file: no tree, and nothing said) */
		g_tree_ok = false;
		server->tree_sig = 0;
		return was;
	}
	ssize_t n = read(fd, text, sizeof(text) - 1);
	close(fd);
	if (n <= 0 || n >= (ssize_t)sizeof(text) - 1) {
		return false;	/* empty (being written) or too long: as it was */
	}
	text[n] = 0;
	uint32_t sig = 2166136261u;
	for (ssize_t i = 0; i < n; i++) {
		sig = (sig ^ (unsigned char)text[i]) * 16777619u;
	}
	if (sig == server->tree_sig && g_tree_ok) {
		return false;
	}
	static struct splash_tree parsed;
	if (!splash_tree_parse(text, &parsed)) {
		return false;	/* malformed: the picture stays as it was */
	}
	g_tree = parsed;
	g_tree_ok = true;
	server->tree_sig = sig;
	splash_tree_bake(server);
	return true;
}

static int splash_tree_changed(int fd, uint32_t mask, void *data) {
	struct zt_server *server = data;
	char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	bool ours = false;
	ssize_t n;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		for (char *p = buf; p < buf + n;) {
			struct inotify_event *ev = (struct inotify_event *)p;
			if (ev->len && (strcmp(ev->name, "tree") == 0 || strcmp(ev->name, "done") == 0)) {
				ours = true;
			}
			if (ev->mask & IN_IGNORED) {
				ours = true;	/* (the directory went) */
			}
			p += sizeof(*ev) + ev->len;
		}
	}
	if (ours && server->splash && splash_tree_read(server)) {
		damage(server);
	}
	return 0;
}

/* At the splash's start: the tree as it is now, and its directory watched;
 * nothing if the daemon is not there or was told to go */
void splash_tree_start(struct zt_server *server) {
	server->tree_fd = -1;
	if (access(SPLASH_TREE_DONE, F_OK) == 0) {
		return;
	}
	int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd < 0) {
		return;
	}
	if (inotify_add_watch(fd, SPLASH_TREE_DIR, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE |
			IN_MOVED_FROM) < 0) {
		close(fd);	/* (no daemon: no tree) */
		return;
	}
	server->tree_fd = fd;
	server->tree_source = wl_event_loop_add_fd(server->loop, fd, WL_EVENT_READABLE, splash_tree_changed, server);
	splash_tree_read(server);
}

/* The splash removed: the daemon told to quit, the watch and the layer gone */
void splash_tree_end(struct zt_server *server) {
	int fd = open(SPLASH_TREE_DONE, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	if (fd >= 0) {
		close(fd);
	}
	if (server->tree_source) {
		wl_event_source_remove(server->tree_source);
		server->tree_source = NULL;
	}
	if (server->tree_fd >= 0) {
		close(server->tree_fd);
		server->tree_fd = -1;
	}
	server->tree_shown = false;
	g_tree_ok = false;
	if (server->tree_layer.tex) {
		glDeleteTextures(1, &server->tree_layer.tex);	/* (in the frame: the context is current) */
		server->tree_layer.tex = 0;
		server->tree_layer.alloc_tw = server->tree_layer.alloc_th = 0;
	}
}

/* the splash and its tree, as every frame with the splash up draws them */
void splash_draw(struct zt_server *server) {
	if (server->splash && server->splash_layer.tex) {
		layer_draw(server, &server->splash_layer, 0, 0, 1.0f);
	}
}
void splash_tree_draw(struct zt_server *server) {
	if (server->splash && server->tree_shown && server->tree_layer.tex && !server->sensorhub_fail_screen) {
		layer_draw(server, &server->tree_layer, 0, server->tree_y, 1.0f);
	}
}

/* The process's age, ms (from its start in /proc/self/stat), and the time
 * since boot, s: for "boot: first frame after" */
void boot_times(double *age_ms, double *boot_s) {
	struct timespec ts;
	clock_gettime(CLOCK_BOOTTIME, &ts);
	*boot_s = ts.tv_sec + ts.tv_nsec / 1e9;
	*age_ms = -1;
	char stat[1024];
	int fd = open("/proc/self/stat", O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		return;
	}
	ssize_t n = read(fd, stat, sizeof(stat) - 1);
	close(fd);
	if (n <= 0) {
		return;
	}
	stat[n] = 0;
	char *p = strrchr(stat, ')');
	unsigned long long start = 0;
	for (int field = 2; p && *p; p++) {
		if (*p == ' ' && ++field == 22) {
			start = strtoull(p + 1, NULL, 10);
			break;
		}
	}
	long hz = sysconf(_SC_CLK_TCK);
	if (start && hz > 0) {
		*age_ms = (*boot_s - (double)start / hz) * 1000.0;
	}
}

/* The very first frame the shell commits, with the mode set: the splash
 * (and the daemon's tree), never an empty one. Without a buffer of its own
 * wlroots made one for the mode set and cleared it to black, and that black
 * stayed until the first frame after all the loading (2.5 s and more). */
bool splash_first_frame(struct zt_server *server, struct wlr_output *wlr_output,
		struct wlr_output_state *state) {
	struct zt_output *output = server->output;
	if (!wlr_output_configure_primary_swapchain(wlr_output, state, &wlr_output->swapchain)) {
		return false;
	}
	struct wlr_buffer *buffer = wlr_swapchain_acquire(wlr_output->swapchain);
	if (!buffer) {
		return false;
	}
	GLuint fbo = wlr_gles2_renderer_get_buffer_fbo(server->renderer, buffer);
	if (!fbo || !gl_begin(server)) {
		wlr_buffer_unlock(buffer);
		return false;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glViewport(0, 0, buffer->width, buffer->height);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	frame_tint(server);
	server->frame_on = false;
	uint32_t clear = retro_on(server) ? 0 : shell_bg_color(server);
	glClearColor(((clear >> 16) & 0xff) / 255.0f * server->tint[0], ((clear >> 8) & 0xff) / 255.0f * server->tint[1],
		(clear & 0xff) / 255.0f * server->tint[2], 1);
	glClear(GL_COLOR_BUFFER_BIT);
	splash_draw(server);
	splash_tree_draw(server);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glFinish();
	GLenum error = glGetError();
	gl_end(server);
	if (error != GL_NO_ERROR) {
		wlr_log(WLR_ERROR, "boot: the first frame failed (GL 0x%x)", error);
		wlr_buffer_unlock(buffer);
		return false;
	}
	wlr_output_state_set_buffer(state, buffer);
	wlr_buffer_unlock(buffer);
	output->last_submitted = buffer;
	return true;
}

void draw_sensorhub_fail(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, server->height, &cr);
	/* the theme's background and ink; the warning's red is the same in both */
	bool light = shell_light(server);
	double ink = light ? 0.0 : 1.0;
	cairo_set_source_rgb(cr, 1.0 - ink, 1.0 - ink, 1.0 - ink);
	cairo_paint(cr);

	double cx = server->width / 2.0;
	double cy = server->height * 0.25;

	/* Red warning sign: triangle */
	double tri_w = 72.0, tri_h = 64.0;
	cairo_set_source_rgb(cr, ZT_RGB_FAIL_RED);
	cairo_set_line_width(cr, 4.0);
	cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
	cairo_move_to(cr, cx, cy - tri_h / 2.0);
	cairo_line_to(cr, cx + tri_w / 2.0, cy + tri_h / 2.0);
	cairo_line_to(cr, cx - tri_w / 2.0, cy + tri_h / 2.0);
	cairo_close_path(cr);
	cairo_stroke(cr);

	/* Exclamation mark inside triangle */
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
	cairo_move_to(cr, cx, cy - 8.0);
	cairo_line_to(cr, cx, cy + 12.0);
	cairo_stroke(cr);
	cairo_arc(cr, cx, cy + 22.0, 2.8, 0, 2 * M_PI);
	cairo_fill(cr);

	/* Warning text */
	double pad = ZT_PAD_SENSORHUB_FAIL;
	double content_w = server->width - 2 * pad;
	double text_y = cy + tri_h / 2.0 + 36.0;

	cairo_set_source_rgb(cr, ink, ink, ink);
	wrap_text(cr, "ztOSCoreSensorFramework failed to initialize Samsung SensorHub. "
		"Please do a hot reboot (Go to twrp -> Reboot -> System). "
		"This will initialize the SensorHub.", FONT_REGULAR, ZT_FONT_FAIL_BODY, pad, text_y, content_w, true);

	/* Buttons: Reboot & Continue Anyway, positioned comfortably above nav bar */
	double btn_h = 48.0;
	double btn_y2 = server->height - NAV_H - 16.0 - btn_h;
	double btn_y1 = btn_y2 - 14.0 - btn_h;

	cairo_set_line_width(cr, 2.0);

	/* Reboot button */
	cairo_set_source_rgb(cr, ZT_RGB_FAIL_RED);
	cairo_rectangle(cr, pad, btn_y1, content_w, btn_h);
	cairo_stroke(cr);
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_text(cr, "Reboot", FONT_SEMIBOLD, ZT_FONT_FAIL_BTN, pad, btn_y1, content_w, btn_h, true);

	/* Continue Anyway button */
	if (light) {
		cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_LIGHT);	/* the secondary grey on white */
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_FAIL_BTN_DARK);
	}
	cairo_rectangle(cr, pad, btn_y2, content_w, btn_h);
	cairo_stroke(cr);
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_text(cr, "Continue Anyway", FONT_REGULAR, ZT_FONT_FAIL_BTN, pad, btn_y2, content_w, btn_h, true);

	zt_buffer_show(server, &server->sensorhub_fail_layer, buffer, cr, server->width, server->height);
}

static void boot_anim_start(struct zt_server *server) {
	/* 1. Hold the ztOS splash, then swipe up nav bar icons one by one from below */
	animate(server, &server->nav_icon_y[0], 0.0f, ZT_ANIM_NAV_RISE_MS, 700, false);
	animate(server, &server->nav_icon_y[1], 0.0f, ZT_ANIM_NAV_RISE_MS, 1050, false);
	animate(server, &server->nav_icon_y[2], 0.0f, ZT_ANIM_NAV_RISE_MS, 1400, false);

	/* 2. Pause to let the full nav bar settle, then gracefully drop the lockscreen from top */
	if (server->lock_enabled) {
		animate(server, &server->lock_y, 0.0f, ZT_ANIM_BOOT_UNLOCK_MS, 2200, false);
	}
	damage(server);
}

int boot_check_sensorhub(void *data) {
	struct zt_server *server = data;
	bool test_fail = getenv("ZT_TEST_SENSORHUB_FAIL") != NULL;

	bool sensor_ready = server->boot_skip_sensorhub || g_nested;
	/* Samsung's sensor hub (SSP) is on the S9's vendor kernel only, under
	 * the sec class; a phone without that class has none to wait for (the
	 * J5 sat on the boot splash 45 s, then warned that it had failed) */
	if (!sensor_ready && !test_fail && access("/sys/class/sec", F_OK) != 0) {
		sensor_ready = true;
	}
	if (!sensor_ready && !test_fail) {
		char buf[16] = {0};
		int fd = open("/sys/class/sec/sensorhub/ready", O_RDONLY);
		if (fd >= 0) {
			ssize_t n = read(fd, buf, sizeof(buf) - 1);
			close(fd);
			if (n > 0 && buf[0] == '1') {
				sensor_ready = true;
			}
		}
	}

	uint32_t elapsed = now_ms() - server->boot_wait_started_ms;
	/* Android is no longer waited for: Waydroid starts in the background
	 * once the lock screen has settled (see "Waydroid in the background").
	 * It used to be: the ready marker (/run/ztos-waydroid-boot-ready) where
	 * Waydroid was set up, with the sensor hub, up to 45 s. */
	if (sensor_ready || server->sensorhub_fail_screen || elapsed >= 45000) {
		if (sensor_ready) {
			wlr_log(WLR_INFO, "boot: starting the transition: the sensor hub ready after %u ms "
				"(Waydroid not waited for)", elapsed);
		} else if (server->sensorhub_fail_screen) {
			wlr_log(WLR_ERROR, "boot: starting the transition after the sensor-hub warning, %u ms", elapsed);
		} else {
			wlr_log(WLR_ERROR, "boot: readiness timed out after 45s, continuing");
		}
		if (server->boot_check_timer) {
			wl_event_source_remove(server->boot_check_timer);
			server->boot_check_timer = NULL;
		}
		boot_anim_start(server);
		return 0;
	}

	server->boot_check_count++;
	/*
	 * Show the sensor-hub warning only once the hub has had its time: lhd
	 * loads the firmware patch for ~13 s and the hub is ready ~27 s into a
	 * boot, long after the shell starts (~5 s). At 2.5 s it warned every boot.
	 */
	if (sensor_ready || (server->boot_check_count < 350 && !test_fail)) {
		wl_event_source_timer_update(server->boot_check_timer, ZT_TIMER_BOOT_POLL_MS);
		return 0;
	}

	/* Show the warning, then continue automatically when Android is ready or timeout expires. */
	if (!server->sensorhub_fail_screen) {
		wlr_log(WLR_ERROR, "boot: sensor hub failed to initialize, showing warning screen");
		server->sensorhub_fail_screen = true;
		draw_sensorhub_fail(server);
		damage(server);
	}
	wl_event_source_timer_update(server->boot_check_timer, ZT_TIMER_BOOT_POLL_MS);
	return 0;
}

