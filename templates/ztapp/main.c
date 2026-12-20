// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * templates/ztapp — Minimal ztOS Metro app template built on ZrnMetroCore.
 *
 * Features:
 *   - Design tokens only (core/zrnmetrocore.h; zero hardcoded UI literals)
 *   - Explicit lifecycle hooks (on_init, on_frame, on_touch, on_suspend, on_destroy)
 *   - Headless PNG render: ./ztapp --render <dir>
 *   - Instant-first-frame signal: writes "ready <app_id>\n" to $XDG_RUNTIME_DIR/ztmetro.ctl
 *   - Opt-in frame log: ZTAPP_PERF=1 -> /tmp/ztapp-frames.csv
 *   - Touch trace replay: ZTAPP_TRACE=<trace.csv>
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "zrnmetrocore.h"

#define APP_ID "ztapp"

enum page {
	PAGE_HOME = 0,
	PAGE_ABOUT = 1,
};

enum action {
	ACT_TOGGLE = 1,
	ACT_OPEN_ABOUT,
	ACT_PING,
};

struct app_state {
	bool enabled;
	int pings;
	bool ready_sent;
	bool perf_enabled;
	FILE *perf_fp;
	uint64_t frame_seq;
};

static struct app_state g_state;

static double now_ms_f(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static void notify_shell_ready(void) {
	if (g_state.ready_sent) {
		return;
	}
	g_state.ready_sent = true;
	const char *rt = getenv("XDG_RUNTIME_DIR");
	if (!rt || !rt[0]) {
		return;
	}
	char path[256];
	snprintf(path, sizeof(path), "%s/ztmetro.ctl", rt);
	int fd = open(path, O_WRONLY | O_NONBLOCK);
	if (fd < 0) {
		return;
	}
	const char msg[] = "ready " APP_ID "\n";
	ssize_t n = write(fd, msg, sizeof(msg) - 1);
	(void)n;
	close(fd);
}

static void perf_log_frame(int page, double dur_ms) {
	if (!g_state.perf_enabled || !g_state.perf_fp) {
		return;
	}
	g_state.frame_seq++;
	fprintf(g_state.perf_fp, "%llu,%d,%.3f\n",
		(unsigned long long)g_state.frame_seq, page, dur_ms);
	fflush(g_state.perf_fp);
}

/* ---- Lifecycle hooks ---- */

static void on_init(void) {
	memset(&g_state, 0, sizeof(g_state));
	g_state.enabled = true;
	const char *perf = getenv("ZTAPP_PERF");
	if (perf && strcmp(perf, "1") == 0) {
		g_state.perf_enabled = true;
		g_state.perf_fp = fopen("/tmp/ztapp-frames.csv", "w");
		if (g_state.perf_fp) {
			fprintf(g_state.perf_fp, "seq,page,dur_ms\n");
			fflush(g_state.perf_fp);
		}
	}
}

static void on_frame(int page, double dur_ms) {
	perf_log_frame(page, dur_ms);
	notify_shell_ready();
}

static void on_touch(int action, int arg) {
	(void)arg;
	if (action == ACT_TOGGLE) {
		g_state.enabled = !g_state.enabled;
		zmc_haptic("tap");
		zmc_redraw();
	} else if (action == ACT_OPEN_ABOUT) {
		zmc_go(PAGE_ABOUT, 1);
	} else if (action == ACT_PING) {
		g_state.pings++;
		zmc_haptic("click");
		zmc_redraw();
	}
}

static void on_suspend(void) {
	if (g_state.perf_fp) {
		fflush(g_state.perf_fp);
	}
}

static void on_destroy(void) {
	if (g_state.perf_fp) {
		fclose(g_state.perf_fp);
		g_state.perf_fp = NULL;
	}
}

/* ---- Rendering ---- */

static double render(cairo_t *cr, int page) {
	double t0 = now_ms_f();
	double y;
	if (page == PAGE_HOME) {
		char ping_buf[32];
		snprintf(ping_buf, sizeof(ping_buf), "%d", g_state.pings);
		y = zmc_header(cr, "hello");
		y = zmc_section(cr, y, "STATUS");
		y = zmc_hero(cr, y, g_state.enabled ? "ON" : "OFF", "template service state");
		y = zmc_divider(cr, y);
		y = zmc_switch(cr, y + ZMC_SPACE_SM, "active", g_state.enabled, ACT_TOGGLE);
		y = zmc_field(cr, y + ZMC_SPACE_SM, "interactions", ping_buf);
		y = zmc_button(cr, ZMC_MARGIN, y + ZMC_SPACE_MD,
			zmc.width - 2.0 * ZMC_MARGIN, "send ping", ACT_PING, 0);
		y = zmc_entry(cr, y + ZMC_SPACE_SM, "about", "tokens & lifecycle", ACT_OPEN_ABOUT, 0);
	} else {
		y = zmc_header(cr, "about");
		y = zmc_field(cr, y, "app id", APP_ID);
		y = zmc_field(cr, y + ZMC_SPACE_SM, "toolkit", "ZrnMetroCore");
		y = zmc_field(cr, y + ZMC_SPACE_SM, "layout", "token-driven (zero literals)");
	}
	on_frame(page, now_ms_f() - t0);
	return y + ZMC_SPACE_XL;
}

static bool back(void) {
	if (zmc.page != PAGE_HOME) {
		zmc_go(PAGE_HOME, -1);
		return true;
	}
	on_suspend();
	return false;
}

static int replay_trace(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) {
		fprintf(stderr, "ztapp: cannot open trace %s: %s\n", path, strerror(errno));
		return 1;
	}
	char line[128];
	int events = 0;
	while (fgets(line, sizeof(line), f)) {
		if (line[0] == '#' || line[0] == '\n') {
			continue;
		}
		double t_ms, x, y;
		char ev[16];
		int slot;
		if (sscanf(line, "%lf,%15[^,],%d,%lf,%lf", &t_ms, ev, &slot, &x, &y) == 5) {
			if (strcmp(ev, "down") == 0) {
				on_touch(ACT_PING, slot);
				events++;
			}
		}
	}
	fclose(f);
	fprintf(stdout, "ztapp: replayed %d touch events from %s (pings=%d)\n",
		events, path, g_state.pings);
	return 0;
}

static const struct zmc_app app = {
	.app_id = APP_ID,
	.title = "ztApp Template",
	.caps = "ZTAPP",
	.render = render,
	.activate = on_touch,
	.back = back,
};

int main(int argc, char **argv) {
	on_init();
	const char *trace = getenv("ZTAPP_TRACE");
	if (trace && trace[0]) {
		int rc = replay_trace(trace);
		on_frame(PAGE_HOME, 0.0);
		on_destroy();
		return rc;
	}
	if (argc >= 3 && strcmp(argv[1], "--render") == 0) {
		const char *dir = argv[2];
		mkdir(dir, 0755);
		char out_home[320];
		char out_about[320];
		snprintf(out_home, sizeof(out_home), "%s/home.png", dir);
		snprintf(out_about, sizeof(out_about), "%s/about.png", dir);
		int rc = zmc_render_png(&app, PAGE_HOME, 664, out_home);
		if (rc == 0) {
			rc = zmc_render_png(&app, PAGE_ABOUT, 664, out_about);
		}
		on_destroy();
		return rc;
	}
	int rc = zmc_run(&app, PAGE_HOME);
	on_destroy();
	return rc;
}
