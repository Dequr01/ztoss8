#include "ztmetro_internal.h"
#include "zt_perf.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define PERF_MAX_FRAMES	4096
#define PERF_MAX_INPUT	4096
#define PERF_MAX_LAUNCH	256
#define PERF_DEFAULT_BUDGET_MS	16.6667

struct perf_frame_row {
	uint32_t seq;
	double start_ms;
	double end_ms;
	double dur_ms;
	double budget_ms;
	double input_lat_ms;
	double present_ms;
	int over_budget;
	char screen[32];
};

struct perf_input_row {
	double input_ms;
	double frame_end_ms;
	double latency_ms;
	uint8_t is_down;
};

struct perf_launch_row {
	char app[48];
	double launch_ms;
	double first_frame_ms;
	double ready_ms;
	bool got_first;
	bool got_ready;
};

static struct perf_frame_row g_frames[PERF_MAX_FRAMES];
static uint32_t g_frame_head, g_frame_count, g_frame_seq;

static struct perf_input_row g_inputs[PERF_MAX_INPUT];
static uint32_t g_input_head, g_input_count;

static struct perf_launch_row g_launches[PERF_MAX_LAUNCH];
static uint32_t g_launch_head, g_launch_count;

static double g_cur_start_ms, g_cur_budget_ms;
static double g_pending_input_ms;
static uint8_t g_pending_input_down;
static bool g_has_pending_input;
static int g_pending_launch_idx = -1;
static uint32_t g_live_tick;

static double mono_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

static void perf_screen(struct zt_server *server, char *out, size_t n) {
	if (server->locked) {
		snprintf(out, n, "lock");
	} else if (server->dialog_open) {
		snprintf(out, n, "dialog");
	} else if (server->shade_open || server->shade_h > 0.5f) {
		snprintf(out, n, "shade");
	} else if (server->hyper) {
		snprintf(out, n, "hyper");
	} else if (server->switcher) {
		snprintf(out, n, "switcher");
	} else if (server->osk_visible) {
		snprintf(out, n, "osk");
	} else if (server->shown && server->shown->xdg_toplevel && server->shown->xdg_toplevel->app_id) {
		snprintf(out, n, "app:%.27s", server->shown->xdg_toplevel->app_id);
	} else if (server->page > 0.5f) {
		snprintf(out, n, "applist");
	} else {
		snprintf(out, n, "start");
	}
}

static const char *perf_dir(char *buf, size_t n) {
	if (mkdir("/run/ztmetro", 0755) == 0 || errno == EEXIST) {
		if (access("/run/ztmetro", W_OK) == 0) {
			snprintf(buf, n, "/run/ztmetro");
			return buf;
		}
	}
	const char *rt = getenv("XDG_RUNTIME_DIR");
	snprintf(buf, n, "%s/ztmetro-perf", rt ? rt : "/tmp");
	mkdir(buf, 0700);
	return buf;
}

static int cmp_double(const void *a, const void *b) {
	double da = *(const double *)a, db = *(const double *)b;
	return (da > db) - (da < db);
}

static void perf_write_live(struct zt_server *server) {
	char dir[256], tmp[300], dst[300];
	perf_dir(dir, sizeof(dir));
	snprintf(tmp, sizeof(tmp), "%s/.perf_live.tmp", dir);
	snprintf(dst, sizeof(dst), "%s/perf_live", dir);
	uint32_t take = g_frame_count < 120 ? g_frame_count : 120;
	if (!take) return;
	double durs[120];
	uint32_t over = 0;
	for (uint32_t i = 0; i < take; i++) {
		uint32_t idx = (g_frame_head + PERF_MAX_FRAMES - take + i) % PERF_MAX_FRAMES;
		durs[i] = g_frames[idx].dur_ms;
		if (g_frames[idx].over_budget) over++;
	}
	qsort(durs, take, sizeof(double), cmp_double);
	double p95 = durs[(uint32_t)((take - 1) * 0.95)];
	char scr[32];
	perf_screen(server, scr, sizeof(scr));
	FILE *f = fopen(tmp, "w");
	if (!f) return;
	fprintf(f, "frames=%u over=%u p95_ms=%.3f screen=%s\n", take, over, p95, scr);
	fclose(f);
	rename(tmp, dst);
}

void zt_perf_init(struct zt_server *server) {
	const char *env = getenv("ZTMETRO_PERF");
	if (env && (env[0] == '1' || env[0] == 'y' || env[0] == 'Y')) {
		server->perf_enabled = true;
		wlr_log(WLR_INFO, "perf: enabled via ZTMETRO_PERF");
	}
}

void zt_perf_set(struct zt_server *server, bool on) {
	server->perf_enabled = on;
	wlr_log(WLR_INFO, "perf: %s", on ? "on" : "off");
}

void zt_perf_reset(void) {
	g_frame_head = g_frame_count = g_frame_seq = 0;
	g_input_head = g_input_count = 0;
	g_launch_head = g_launch_count = 0;
	g_has_pending_input = false;
	g_pending_launch_idx = -1;
	g_live_tick = 0;
}

void zt_perf_input(struct zt_server *server, bool is_down) {
	if (!server->perf_enabled) return;
	double now = mono_ms();
	if (!g_has_pending_input || is_down) {
		g_pending_input_ms = now;
		g_pending_input_down = is_down ? 1 : 0;
		g_has_pending_input = true;
	}
}

void zt_perf_frame_begin(struct zt_server *server, int refresh_mhz) {
	if (!server->perf_enabled) return;
	g_cur_start_ms = mono_ms();
	g_cur_budget_ms = refresh_mhz > 0 ? (1000000.0 / (double)refresh_mhz) : PERF_DEFAULT_BUDGET_MS;
}

void zt_perf_frame_end(struct zt_server *server) {
	if (!server->perf_enabled) return;
	double end = mono_ms();
	double dur = end - g_cur_start_ms;
	if (dur < 0.0) dur = 0.0;
	double in_lat = -1.0;
	if (g_has_pending_input) {
		in_lat = end - g_pending_input_ms;
		if (in_lat < 0.0) in_lat = 0.0;
		struct perf_input_row *ir = &g_inputs[g_input_head];
		ir->input_ms = g_pending_input_ms;
		ir->frame_end_ms = end;
		ir->latency_ms = in_lat;
		ir->is_down = g_pending_input_down;
		g_input_head = (g_input_head + 1) % PERF_MAX_INPUT;
		if (g_input_count < PERF_MAX_INPUT) g_input_count++;
		g_has_pending_input = false;
	}
	struct perf_frame_row *fr = &g_frames[g_frame_head];
	fr->seq = ++g_frame_seq;
	fr->start_ms = g_cur_start_ms;
	fr->end_ms = end;
	fr->dur_ms = dur;
	fr->budget_ms = g_cur_budget_ms;
	fr->input_lat_ms = in_lat;
	fr->present_ms = -1.0;
	fr->over_budget = dur > g_cur_budget_ms ? 1 : 0;
	perf_screen(server, fr->screen, sizeof(fr->screen));
	g_frame_head = (g_frame_head + 1) % PERF_MAX_FRAMES;
	if (g_frame_count < PERF_MAX_FRAMES) g_frame_count++;
	if (++g_live_tick >= 60) {
		g_live_tick = 0;
		perf_write_live(server);
	}
}

void zt_perf_present(struct zt_server *server, double present_ms) {
	if (!server->perf_enabled || g_frame_count == 0) return;
	uint32_t last = (g_frame_head + PERF_MAX_FRAMES - 1) % PERF_MAX_FRAMES;
	g_frames[last].present_ms = present_ms;
}

void zt_perf_launch_start(struct zt_server *server, const char *command) {
	if (!server->perf_enabled || !command) return;
	struct perf_launch_row *lr = &g_launches[g_launch_head];
	memset(lr, 0, sizeof(*lr));
	const char *base = strrchr(command, '/');
	snprintf(lr->app, sizeof(lr->app), "%s", base ? base + 1 : command);
	char *sp = strchr(lr->app, ' ');
	if (sp) *sp = 0;
	lr->launch_ms = mono_ms();
	g_pending_launch_idx = (int)g_launch_head;
	g_launch_head = (g_launch_head + 1) % PERF_MAX_LAUNCH;
	if (g_launch_count < PERF_MAX_LAUNCH) g_launch_count++;
}

void zt_perf_launch_first_frame(struct zt_server *server, const char *app_id) {
	if (!server->perf_enabled || g_pending_launch_idx < 0) return;
	struct perf_launch_row *lr = &g_launches[g_pending_launch_idx];
	if (lr->got_first) return;
	double now = mono_ms();
	lr->first_frame_ms = now - lr->launch_ms;
	lr->got_first = true;
	if (app_id && app_id[0]) {
		snprintf(lr->app, sizeof(lr->app), "%s", app_id);
	}
	if (strncmp(lr->app, "ztos.", 5) != 0) {
		lr->ready_ms = lr->first_frame_ms;
		lr->got_ready = true;
		g_pending_launch_idx = -1;
	}
}

void zt_perf_launch_ready(struct zt_server *server, const char *app_id) {
	if (!server->perf_enabled || !app_id) return;
	double now = mono_ms();
	for (uint32_t i = 0; i < g_launch_count; i++) {
		uint32_t idx = (g_launch_head + PERF_MAX_LAUNCH - 1 - i) % PERF_MAX_LAUNCH;
		struct perf_launch_row *lr = &g_launches[idx];
		if (!lr->got_ready && strcmp(lr->app, app_id) == 0) {
			lr->ready_ms = now - lr->launch_ms;
			lr->got_ready = true;
			if ((int)idx == g_pending_launch_idx) g_pending_launch_idx = -1;
			return;
		}
	}
}

void zt_perf_dump(struct zt_server *server) {
	char dir[256], path[300];
	perf_dir(dir, sizeof(dir));

	snprintf(path, sizeof(path), "%s/frames.csv", dir);
	FILE *f = fopen(path, "w");
	if (f) {
		fputs("seq,start_ms,end_ms,dur_ms,budget_ms,over_budget,screen,input_lat_ms,present_ms\n", f);
		uint32_t start = g_frame_count < PERF_MAX_FRAMES ? 0 : g_frame_head;
		for (uint32_t i = 0; i < g_frame_count; i++) {
			const struct perf_frame_row *r = &g_frames[(start + i) % PERF_MAX_FRAMES];
			fprintf(f, "%u,%.3f,%.3f,%.3f,%.3f,%d,%s,%.3f,%.3f\n",
				r->seq, r->start_ms, r->end_ms, r->dur_ms, r->budget_ms,
				r->over_budget, r->screen, r->input_lat_ms, r->present_ms);
		}
		fclose(f);
	}

	snprintf(path, sizeof(path), "%s/input.csv", dir);
	f = fopen(path, "w");
	if (f) {
		fputs("input_ms,frame_end_ms,latency_ms,kind\n", f);
		uint32_t start = g_input_count < PERF_MAX_INPUT ? 0 : g_input_head;
		for (uint32_t i = 0; i < g_input_count; i++) {
			const struct perf_input_row *r = &g_inputs[(start + i) % PERF_MAX_INPUT];
			fprintf(f, "%.3f,%.3f,%.3f,%s\n",
				r->input_ms, r->frame_end_ms, r->latency_ms, r->is_down ? "down" : "move");
		}
		fclose(f);
	}

	snprintf(path, sizeof(path), "%s/launch.csv", dir);
	f = fopen(path, "w");
	if (f) {
		fputs("app,launch_ms,first_frame_ms,ready_ms\n", f);
		uint32_t start = g_launch_count < PERF_MAX_LAUNCH ? 0 : g_launch_head;
		for (uint32_t i = 0; i < g_launch_count; i++) {
			const struct perf_launch_row *r = &g_launches[(start + i) % PERF_MAX_LAUNCH];
			fprintf(f, "%s,%.3f,%.3f,%.3f\n",
				r->app, r->launch_ms,
				r->got_first ? r->first_frame_ms : -1.0,
				r->got_ready ? r->ready_ms : -1.0);
		}
		fclose(f);
	}

	perf_write_live(server);
	wlr_log(WLR_INFO, "perf: dumped %u frames, %u input, %u launches to %s",
		g_frame_count, g_input_count, g_launch_count, dir);
}
