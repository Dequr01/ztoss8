#include "ztmetro_internal.h"
#include "zt_config.h"

/* ---- configuration and tiles --------------------------------------------- */

static const struct { const char *name; uint32_t color; } ACCENTS[] = {
	{ "lime", 0xa4c400 }, { "green", 0x60a917 }, { "emerald", 0x008a00 },
	{ "teal", 0x00aba9 }, { "cyan", 0x1ba1e2 }, { "cobalt", 0x0050ef },
	{ "indigo", 0x6a00ff }, { "violet", 0xaa00ff }, { "pink", 0xf472d0 },
	{ "magenta", 0xd80073 }, { "crimson", 0xa20025 }, { "red", 0xe51400 },
	{ "orange", 0xfa6800 }, { "amber", 0xf0a30a }, { "yellow", 0xe3c800 },
	{ "brown", 0x825a2c }, { "olive", 0x6d8764 }, { "steel", 0x647687 },
	{ "mauve", 0x76608a }, { "taupe", 0x87794e },
};

/* A colour by palette name, as RRGGBB, or "accent". */
static uint32_t parse_color(struct zt_server *server, const char *text) {
	for (size_t i = 0; i < sizeof(ACCENTS) / sizeof(ACCENTS[0]); i++) {
		if (strcasecmp(text, ACCENTS[i].name) == 0) {
			return ACCENTS[i].color;
		}
	}
	if (strcasecmp(text, "accent") == 0) {
		return server->accent;
	}
	return (uint32_t)strtoul(text[0] == '#' ? text + 1 : text, NULL, 16);
}

static char *trim(char *s) {
	while (*s == ' ' || *s == '\t') {
		s++;
	}
	for (char *e = s + strlen(s) - 1; e >= s && (*e == ' ' || *e == '\t' || *e == '\n'); e--) {
		*e = 0;
	}
	return s;
}

/* The quick actions there are to choose from (Settings > notifications +
 * actions puts one in each of the eight places; `quick` in the config). */
const struct zt_quick_def QUICK[Q_COUNT] = {
	{ "wifi", "wifi", "WI-FI" }, { "data", "", "MOBILE DATA" },
	{ "bluetooth", "bluetooth", "BLUETOOTH" }, { "airplane", "airplane", "AIRPLANE MODE" },
	{ "rotation", "rotation", "ROTATION LOCK" }, { "flashlight", "flashlight", "FLASHLIGHT" },
	{ "location", "location", "LOCATION" }, { "brightness", "brightness", "BRIGHTNESS" },
	{ "settings", "gear", "ALL SETTINGS" }, { "vibrate", "", "VIBRATION" }, { "none", "", "" },
};
static const int QUICK_DEFAULT[8] = {
	Q_WIFI, Q_DATA, Q_BLUETOOTH, Q_AIRPLANE, Q_ROTATION, Q_FLASHLIGHT, Q_BRIGHTNESS, Q_SETTINGS,
};

/* "wifi,data,airplane,...": up to eight, the rest as they come by default. */
static void quick_parse(struct zt_server *server, const char *value) {
	char copy[200], *save = NULL;
	snprintf(copy, sizeof(copy), "%s", value);
	int n = 0;
	for (char *word = strtok_r(copy, ", ", &save); word && n < 8; word = strtok_r(NULL, ", ", &save)) {
		for (int q = 0; q < Q_COUNT; q++) {
			if (strcmp(word, QUICK[q].id) == 0) {
				server->quick[n++] = q;
				break;
			}
		}
	}
}

/* ~/.config/ztmetro/config: "key = value" lines (accent, haptics, scale,
 * columns). Read at start and again on SIGHUP; scale only at start. */
/* Keep one setting in the config file, so that it is there after a restart:
 * the line for `key` is replaced, or added, and the rest left as it is. */
void config_keep_text(const char *key, const char *value) {
	char path[512], tmp[520], line[256];
	const char *home = getenv("HOME");
	snprintf(path, sizeof(path), "%s/.config/ztmetro/config", home ? home : "");
	snprintf(tmp, sizeof(tmp), "%s.new", path);
	FILE *in = fopen(path, "r"), *out = fopen(tmp, "w");
	if (!out) {
		if (in) {
			fclose(in);
		}
		return;
	}
	size_t len = strlen(key);
	while (in && fgets(line, sizeof(line), in)) {
		const char *p = line + strspn(line, " \t");
		if (strncmp(p, key, len) == 0 && (p[len] == ' ' || p[len] == '=' || p[len] == '\t')) {
			continue;	/* the old value */
		}
		fputs(line, out);
	}
	fprintf(out, "%s = %s\n", key, value);
	if (in) {
		fclose(in);
	}
	fclose(out);
	rename(tmp, path);
}

void config_keep(const char *key, int value) {
	char text[24];
	snprintf(text, sizeof(text), "%d", value);
	config_keep_text(key, text);
}

/*
 * The panel's brightness, by two means, chosen at startup:
 *
 *  - On the Galaxy S9 (the s9p-panel: the AOR register, 0..572) the panel does
 *    not take an arbitrary level on its own; brightnessctl's plain write does
 *    not show. So it is driven at four levels only (20, 40, 70, 100 %, each the
 *    ceiling of its band) with our own timed write, and the rest of the way
 *    down to the exact brightness is made up by darkening the picture on the
 *    GPU. A change within a band is all software: no hardware write, no race.
 *    The write is made on a thread of its own (it waits for the panel to take a
 *    frame), which tells the event loop through an eventfd when it has landed.
 *
 *  - On any other device brightnessctl sets the exact percentage straight on
 *    the panel, run on the same thread, one call at a time (the last wins).
 *
 * Without a writable backlight at all, everything is done by darkening.
 */
#define BL_SETTLE_MS	300
#define BL_LAND_MS	20	/* the panel takes a level at its next frame */
/* BL_TABLE: the S9 with its L* brightness table loaded (ztos-panel-bl,
 * kernel/s9p-bl-table.py): 512 even steps of AOR, walked by the ramp below.
 * BL_S9: the S9 without it, four AOR levels and the rest darkened. */
#define BL_TABLE_MARK	"/run/ztos-panel-bl"	/* written once the table is in */

struct zt_bl_state bl = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, BL_NONE, -1, -1, -1, 100, 100, -1, -1, "", -1 };

/*
 * BL_TABLE's ramp. Brightness is percent L*: 50 % looks half way between black
 * and the panel's peak, and the table (kernel/s9p-bl-table.py) maps L* to
 * level evenly. The panel's floor is L* 18, the longest AOR the table uses;
 * below it the panel stays at level 0 and the picture is darkened, so the
 * scale carries on down to 2 with no join.
 *
 * Everything that moves the brightness sets a goal. This thread walks to it
 * every 16 ms, eased, and writes the panel only when the integer level
 * changes: one AOR packet, under 200 us, which the kernel holds between
 * frames. The light sensor's goals also have a speed limit, so a room change
 * is a slow glide; a finger's do not.
 */
#define BL_RAMP_STEP_NS	16000000L
#define BL_RAMP_TAU	0.070	/* s: the ease behind a finger */
#define BL_RAMP_SNAP	0.05	/* L*: close enough to land */
#define BL_L_FLOOR	18.03	/* level 0's L*: duty (3010-2934)/3010 */
#define BL_L_MIN	1.0

struct zt_ramp_state ramp = { .written = -1 };

static double lstar_to_y(double l) {
	return l > 8.0 ? pow((l + 16.0) / 116.0, 3.0) : l / 903.3;
}

/* below the panel's floor. Pixel values darkened by m give m^2.2 of the light */
static float ramp_dark_for(double l) {
	if (l >= BL_L_FLOOR) return 0.0f;
	return 1.0f - (float)pow(lstar_to_y(l) / lstar_to_y(BL_L_FLOOR), 1.0 / 2.2);
}

static int ramp_level_for(double l) {
	if (l <= BL_L_FLOOR) return 0;
	int level = (int)lround((l - BL_L_FLOOR) / (100.0 - BL_L_FLOOR) * bl.max);
	return level > bl.max ? bl.max : level;
}

static void ramp_write(int fd, int level) {
	char text[16];
	int n = snprintf(text, sizeof(text), "%d\n", level);
	if (fd >= 0 && pwrite(fd, text, n, 0) != n) {
		wlr_log(WLR_ERROR, "backlight: write %d failed", level);
	}
	ramp.written = level;
}

/* the settings page follows this file; written once a move has landed, not
 * for every step */
static void ramp_publish(double l) {
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (!runtime) return;
	char p[256], tmp[260], text[16];
	snprintf(p, sizeof(p), "%s/ztmetro.brightness", runtime);
	snprintf(tmp, sizeof(tmp), "%s.new", p);
	int n = snprintf(text, sizeof(text), "%d\n", (int)lround(l));
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0) return;
	bool ok = write(fd, text, n) == n;
	close(fd);
	if (!ok || rename(tmp, p) != 0) unlink(tmp);
}

static void *bl_ramp_thread(void *data) {
	int fd = open(bl.path, O_WRONLY | O_CLOEXEC);
	struct timespec next;
	for (;;) {
		pthread_mutex_lock(&bl.lock);
		bool idle = !ramp.moving;
		while (!ramp.moving) {
			pthread_cond_wait(&bl.wake, &bl.lock);
		}
		double goal = ramp.goal, speed = ramp.speed, cur = ramp.cur;
		bool force = ramp.force;
		ramp.force = false;
		if (idle) clock_gettime(CLOCK_MONOTONIC, &next);
		const double dt = BL_RAMP_STEP_NS / 1e9;
		double step = (goal - cur) * (1.0 - exp(-dt / BL_RAMP_TAU));
		if (speed > 0.0 && fabs(step) > speed * dt) {
			step = step > 0 ? speed * dt : -speed * dt;
		}
		cur += step;
		bool landed = fabs(goal - cur) < BL_RAMP_SNAP;
		if (landed) cur = goal;
		ramp.cur = cur;
		if (landed) ramp.moving = false;
		pthread_mutex_unlock(&bl.lock);

		int level = ramp_level_for(cur);
		if (level != ramp.written || force) ramp_write(fd, level);
		float dark = ramp_dark_for(cur);
		if (fabsf(dark - atomic_load(&ramp.dark)) > 0.0005f) {
			atomic_store(&ramp.dark, dark);
			uint64_t one = 1;
			if (write(bl.fd, &one, sizeof(one)) < 0) {}	/* a frame to tint */
		}
		if (landed) {
			/* the kernel drops a level it finds the DECON busy for: this
			 * one is the last, so it goes twice */
			ramp_write(fd, level);
			ramp_publish(cur);
			continue;
		}
		next.tv_nsec += BL_RAMP_STEP_NS;
		if (next.tv_nsec >= 1000000000L) {
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
	}
	return NULL;
}

static int bl_ramp_redraw(int fd, uint32_t mask, void *data) {
	uint64_t n;
	if (read(fd, &n, sizeof(n)) < 0) {}
	damage(bl.server);
	return 0;
}

/* the goal, in L*: a hand (speed 0) or the light sensor (BL_AUTO_SPEED) */
void ramp_goal(double l, double speed, bool automatic) {
	if (l < BL_L_MIN) l = BL_L_MIN;
	if (l > 100.0) l = 100.0;
	pthread_mutex_lock(&bl.lock);
	ramp.goal = l;
	ramp.speed = speed;
	ramp.automatic = automatic;
	ramp.moving = true;
	pthread_cond_signal(&bl.wake);
	pthread_mutex_unlock(&bl.lock);
}

/* straight there: the panel is dark or has just lost its level, so nothing
 * can be seen moving and the level must go out even if it looks unchanged */
void ramp_snap(double l) {
	if (l < BL_L_MIN) l = BL_L_MIN;
	if (l > 100.0) l = 100.0;
	pthread_mutex_lock(&bl.lock);
	ramp.goal = ramp.cur = l;
	ramp.force = true;
	ramp.moving = true;
	pthread_cond_signal(&bl.wake);
	pthread_mutex_unlock(&bl.lock);
}

static void *bl_thread(void *data) {
	if (bl.mode == BL_TABLE) {
		return bl_ramp_thread(data);
	}
	for (;;) {
		pthread_mutex_lock(&bl.lock);
		while (bl.want_raw < 0 && bl.want < 0) {
			pthread_cond_wait(&bl.wake, &bl.lock);
		}
		int raw = bl.want_raw, percent = bl.want;
		bl.want_raw = -1;
		bl.want = -1;
		pthread_mutex_unlock(&bl.lock);
		if (raw >= 0) {	/* S9: write the panel ourselves */
			int fd = open(bl.path, O_WRONLY | O_CLOEXEC);
			if (fd >= 0) {
				char text[16];
				int n = snprintf(text, sizeof(text), "%d\n", raw);
				if (write(fd, text, n) != n) {}
				close(fd);
			}
			pthread_mutex_lock(&bl.lock);
			bl.done_raw = raw;
			pthread_mutex_unlock(&bl.lock);
			uint64_t one = 1;
			if (write(bl.fd, &one, sizeof(one)) < 0) {}
		} else if (percent >= 0) {	/* BL_CTL: publish runtime file + write sysfs directly (fallback brightnessctl) */
			const char *runtime = getenv("XDG_RUNTIME_DIR");
			if (runtime) {
				char p[256], tmp[260], text[8];
				snprintf(p, sizeof(p), "%s/ztmetro.brightness", runtime);
				snprintf(tmp, sizeof(tmp), "%s.new", p);
				int n = snprintf(text, sizeof(text), "%d\n", percent);
				int rfd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
				if (rfd >= 0) {
					if (write(rfd, text, n) == n) {
						close(rfd);
						if (rename(tmp, p) != 0) { unlink(tmp); }
					} else {
						close(rfd);
						unlink(tmp);
					}
				}
			}
			bool wrote_sysfs = false;
			static int bl_sysfs_writable = -1;
			if (bl_sysfs_writable < 0) {
				bl_sysfs_writable = (bl.max > 0 && bl.path[0] && access(bl.path, W_OK) == 0);
			}
			if (bl_sysfs_writable) {
				int bfd = open(bl.path, O_WRONLY | O_CLOEXEC);
				if (bfd >= 0) {
					int target_raw = percent <= 1 ? 1 : (int)lround(lstar_to_y((double)percent) * bl.max);
					if (target_raw < 1) target_raw = 1;
					if (target_raw > bl.max) target_raw = bl.max;
					char text[16];
					int n = snprintf(text, sizeof(text), "%d\n", target_raw);
					wrote_sysfs = (write(bfd, text, n) == n);
					close(bfd);
				}
			}
			if (!wrote_sysfs) {
				int hw_pct = percent <= 1 ? 1 : (int)lround(lstar_to_y((double)percent) * 100.0);
				if (hw_pct < 1) hw_pct = 1;
				if (hw_pct > 100) hw_pct = 100;
				char arg[16];
				snprintf(arg, sizeof(arg), "%d%%", hw_pct);
				pid_t child = fork();
				if (child == 0) {
					int null = open("/dev/null", O_RDWR);
					if (null >= 0) {
						dup2(null, 1);
						dup2(null, 2);
					}
					execlp("brightnessctl", "brightnessctl", "-c", "backlight", "set", arg, (char *)NULL);
					_exit(127);
				}
				if (child > 0) {
					/* SIGCHLD is ignored, so this blocks until brightnessctl is
					 * done and then returns ECHILD: exactly the serialising wanted */
					while (waitpid(child, NULL, 0) >= 0) {}
				}
			}
		}
	}
	return NULL;
}

/* The S9's four levels: each the ceiling of its band, so the darkening only
 * ever makes the panel dimmer (it cannot brighten). */
static int bl_band(int percent) {
	if (percent > 70) return 100;
	if (percent > 40) return 70;
	if (percent > 20) return 40;
	return 20;
}

static void bl_request(int percent) {
	int raw = (int)lround((double)bl_band(percent) * bl.max / 100.0);
	pthread_mutex_lock(&bl.lock);
	bl.want_raw = raw < 1 ? 1 : raw;
	pthread_cond_signal(&bl.wake);
	pthread_mutex_unlock(&bl.lock);
}

/* the panel has had a frame to take the level: the darkening can go */
static int bl_landed(void *data) {
	pthread_mutex_lock(&bl.lock);
	int raw = bl.done_raw;
	pthread_mutex_unlock(&bl.lock);
	bl.hw = (int)lround((double)raw * 100 / bl.max);
	damage(bl.server);
	return 0;
}

static int bl_written(int fd, uint32_t mask, void *data) {
	uint64_t n;
	if (read(fd, &n, sizeof(n)) < 0) {}
	wl_event_source_timer_update(bl.land, BL_LAND_MS);
	return 0;
}

static int bl_settled(void *data) {
	if (bl_band(bl.target) != bl.hw) {
		bl_request(bl.target);
	}
	return 0;
}

static bool backlight_usable(void) {
	return bl.usable == 1;
}

static void backlight_start_thread(void) {
	/* the thread takes no signals: SIGHUP (settings changed) is read by the
	 * event loop through a signalfd, blocked only in the main thread; delivered
	 * to this thread it would end the shell */
	sigset_t all, old;
	sigfillset(&all);
	pthread_sigmask(SIG_BLOCK, &all, &old);
	pthread_t thread;
	if (pthread_create(&thread, NULL, bl_thread, NULL) == 0) {
		pthread_detach(thread);
		bl.usable = 1;
	}
	pthread_sigmask(SIG_SETMASK, &old, NULL);
}

void backlight_init(struct zt_server *server) {
	glob_t g;
	bl.usable = 0;
	bl.mode = BL_NONE;
	bl.server = server;
	if (g_nested) {
		wlr_log(WLR_INFO, "backlight: none (nested, the desktop's own is left alone)");
		return;
	}
	bool has_device = false, is_s9 = false;
#ifdef HAVE_ZTOS_IAL
	/* ztOSIAL's Display1 names the panel and how to drive it: "table" and
	 * "aor" are the S9 panel's own ways below (BL_TABLE, BL_S9), "linear" any
	 * other backlight's */
	char node[sizeof(bl.path) - 16] = "", mode[16] = "";
	if (ztos_ial_get_string(NULL, "Display1", "Node", node, sizeof(node)) >= 0 && node[0]) {
		ztos_ial_get_string(NULL, "Display1", "Mode", mode, sizeof(mode));
		snprintf(bl.path, sizeof(bl.path), "%s/brightness", node);
		has_device = access(bl.path, F_OK) == 0;
		is_s9 = has_device && (!strcmp(mode, "table") || !strcmp(mode, "aor"));
		wlr_log(WLR_INFO, "backlight: %s, %s (ztOSIAL)", node, mode[0] ? mode : "linear");
	}
#endif
	if (!has_device && glob("/sys/class/backlight/*/brightness", 0, NULL, &g) == 0 && g.gl_pathc > 0) {
		has_device = true;
		snprintf(bl.path, sizeof(bl.path), "%s", g.gl_pathv[0]);
		is_s9 = strstr(bl.path, "s9p-panel") != NULL;
		globfree(&g);
	} else if (!has_device) {
		globfree(&g);
	}
	bool has_tool = access("/usr/bin/brightnessctl", X_OK) == 0 || access("/bin/brightnessctl", X_OK) == 0;

	if (is_s9) {
		/* our own tuning: bands plus software darkening */
		char max_path[160], text[16] = "", now[16] = "";
		snprintf(max_path, sizeof(max_path), "%.*s/max_brightness",
			(int)(strrchr(bl.path, '/') - bl.path), bl.path);
		int fd = open(max_path, O_RDONLY | O_CLOEXEC);
		if (fd >= 0) { if (read(fd, text, sizeof(text) - 1) < 0) {} close(fd); }
		fd = open(bl.path, O_RDONLY | O_CLOEXEC);
		if (fd >= 0) { if (read(fd, now, sizeof(now) - 1) < 0) {} close(fd); }
		bl.max = atoi(text);
		bl.fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
		if (access(bl.path, W_OK) != 0) {
			wlr_log(WLR_ERROR, "%s is not writable by the shell (udev rule "
				"90-zrn-backlight.rules?): dimming in software instead", bl.path);
		} else if (bl.max > 0 && bl.fd >= 0) {
			if (access(BL_TABLE_MARK, F_OK) == 0) {
				bl.mode = BL_TABLE;	/* before the thread, which reads it */
			}
			backlight_start_thread();
		}
		if (bl.usable && bl.mode == BL_TABLE) {
			wl_event_loop_add_fd(server->loop, bl.fd, WL_EVENT_READABLE, bl_ramp_redraw, NULL);
			wlr_log(WLR_INFO, "backlight: the panel's own %d levels, by L*", bl.max + 1);
		} else if (bl.usable) {
			bl.mode = BL_S9;
			bl.hw = bl.target = (int)lround(atof(now) * 100 / bl.max);
			wl_event_loop_add_fd(server->loop, bl.fd, WL_EVENT_READABLE, bl_written, NULL);
			bl.settle = wl_event_loop_add_timer(server->loop, bl_settled, NULL);
			bl.land = wl_event_loop_add_timer(server->loop, bl_landed, NULL);
		}
	} else if (has_device && has_tool) {
		/* any other panel: direct sysfs when writable, else brightnessctl */
		const char *slash = strrchr(bl.path, '/');
		if (slash) {
			char max_path[160], text[16] = "";
			snprintf(max_path, sizeof(max_path), "%.*s/max_brightness",
				(int)(slash - bl.path), bl.path);
			int mfd = open(max_path, O_RDONLY | O_CLOEXEC);
			if (mfd >= 0) {
				if (read(mfd, text, sizeof(text) - 1) > 0) {
					bl.max = atoi(text);
				}
				close(mfd);
			}
		}
		backlight_start_thread();
		if (bl.usable) {
			bl.mode = BL_CTL;
		}
	}
	if (!bl.usable) {
		wlr_log(WLR_ERROR, "no usable backlight (%s%s): dimming the pixels instead, which "
			"saves no power. Is the kernel built with kernel/s9p-decon-backlight.patch, "
			"and (on other devices) is brightnessctl installed?",
			has_device ? "" : "no device", has_tool ? "" : "no brightnessctl");
	}
}

/* 1..100 %: a hand, or anything else that is not the light sensor. */
void backlight_set(int percent) {
	if (!backlight_usable()) {
		return;
	}
	if (percent < 1) percent = 1;
	if (percent > 100) percent = 100;
	bl.target = percent;
	if (bl.mode == BL_TABLE) {
		ramp_goal(percent, 0.0, false);
		return;
	}
	if (bl.mode == BL_S9) {
		const char *runtime = getenv("XDG_RUNTIME_DIR");
		if (runtime) {
			char p[256], tmp[260], text[8];
			snprintf(p, sizeof(p), "%s/ztmetro.brightness", runtime);
			snprintf(tmp, sizeof(tmp), "%s.new", p);
			int n = snprintf(text, sizeof(text), "%d\n", percent);
			int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
			if (fd >= 0) {
				if (write(fd, text, n) == n) {
					close(fd);
					if (rename(tmp, p) != 0) { unlink(tmp); }
				} else {
					close(fd);
					unlink(tmp);
				}
			}
		}
		if (bl_band(percent) > bl.hw) {
			bl_request(percent);	/* a higher band: only the panel can brighten */
			wl_event_source_timer_update(bl.settle, 0);
		} else if (bl_band(percent) < bl.hw) {
			wl_event_source_timer_update(bl.settle, BL_SETTLE_MS);
		}
		/* same band: the darkening alone, no hardware write at all */
	} else {	/* BL_CTL */
		pthread_mutex_lock(&bl.lock);
		bl.want = percent;
		pthread_cond_signal(&bl.wake);
		pthread_mutex_unlock(&bl.lock);
	}
	damage(bl.server);
}

/* How much of the picture to take away for the brightness wanted: all of it
 * without a backlight; BL_TABLE only below the panel's floor (the ramp); on the
 * S9's bands what the panel's level is above the target
 * (pixel values darkened by m give m^2.2 of the light); nothing with
 * brightnessctl, which the panel itself has set to the exact level. */
float backlight_darkening(int percent) {
	if (!backlight_usable()) {
		return percent < 100 ? 0.85f * (100 - percent) / 100.0f : 0.0f;
	}
	if (bl.mode == BL_S9) {
		if (bl.target >= bl.hw || bl.hw <= 0) {
			return 0.0f;
		}
		return 1.0f - powf((float)bl.target / bl.hw, 1.0f / 2.2f);
	}
	if (bl.mode == BL_TABLE) {
		return atomic_load(&ramp.dark);
	}
	if (bl.mode == BL_CTL && percent < 15) {
		float t = (15.0f - (float)(percent < 1 ? 1 : percent)) / 14.0f;
		return 0.65f * t * t;
	}
	return 0.0f;
}

// moved to zt_proximity.h

/* A hand on a brightness control takes over from the light sensor: tell
 * sensord to stop auto brightness, as the settings slider does. */
void backlight_manual(void) {
	pipe_tell("/run/ztoscsf-sensord.ctl", "auto off\n");
}

void load_config(struct zt_server *server) {
	char path[512];
	const char *home = getenv("HOME");
	snprintf(path, sizeof(path), "%s/.config/ztmetro/config", home ? home : "");
	server->accent = 0x0050ef;	/* cobalt */
	/* the Lumia Cyan photos, until a choice is saved (an empty one is "none") */
	snprintf(server->start_wall_path, sizeof(server->start_wall_path),
		"%s", "/usr/local/share/backgrounds/ztos/Lumia Cyan/Background_01.jpg");
	snprintf(server->lock_wall_path, sizeof(server->lock_wall_path),
		"%s", "/usr/local/share/backgrounds/ztos/Lumia Cyan lock screens/Wallpaper_01.jpg");
	server->haptics_enabled = true;
	server->haptic_strength = 80;
	for (int i = 0; i < 8; i++) {
		server->haptic_level[i] = 100;
	}
	server->scale = 0.0f;	/* automatic: from the panel's width (server_new_output) */
	server->size_step = 1.0f;
	server->units = 6;		/* three medium tiles across */
	server->shade_scale = 0.95f;
	server->shade_dim = 0.6f;
	server->recede = 1.0f;
	server->menu_speed = 75;
	server->key_height = DEFAULT_KEY_HEIGHT;
	server->key_sound = true;
	server->ring_volume = 21;
	server->screen_timeout = SCREEN_TIMEOUT_S;
	if (server->shade_brightness <= 0) {
		server->shade_brightness = 50;
	}
	server->shade_pressed = -1;
	memcpy(server->quick, QUICK_DEFAULT, sizeof(server->quick));
	server->style_config = STYLE_METRO;
	server->frost_off = false;	/* `frost = 0`: plain bars, no blur work */
	g_style = &server->style;
	g_palette = &server->dm_palette;
	server->quad_reveal = 1.0f;
	dm_wrap_active = dots;		/* the shell's own fills and strokes as dots in the style */
	dm_wrap_pitch = 2.3;
	server->dm_palette = 0;
	server->dm_amoled = false;
	server->dm_cfg = (struct dm_config){ .launch_delay = 800, .sys_stats = true, .event_banners = true };
	/* screen rotation: off until the sensor's axes are confirmed on the phone */
	server->rotation_enabled = false;
	server->rotation_lock = false;
	FILE *f = fopen(path, "r");
	if (!f) {
		return;
	}
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		char *eq = strchr(line, '=');
		if (line[0] == '#' || !eq) {
			continue;
		}
		*eq = 0;
		char *key = trim(line), *value = trim(eq + 1);
		if (strcmp(key, "start_wallpaper") == 0) {
			snprintf(server->start_wall_path, sizeof(server->start_wall_path), "%s", value);
		} else if (strcmp(key, "lock_wallpaper") == 0) {
			snprintf(server->lock_wall_path, sizeof(server->lock_wall_path), "%s", value);
		} else if (strcmp(key, "nav_bar") == 0) {
			if (strcmp(value, "on") == 0) {
				nav_h = NAV_BAR_H;
			} else if (strcmp(value, "off") == 0) {
				nav_h = 0;
			}
		} else if (strcmp(key, "nav_center_icon") == 0) {
			int n = atoi(value);
			server->nav_center_icon = n < 0 ? 0 : n > 4 ? 4 : n;
		} else if (strcmp(key, "accent") == 0) {
			server->accent = parse_color(server, value);
		} else if (strcmp(key, "frost") == 0) {
			/* the frosted diffusion of the bars, system-wide; live on SIGHUP */
			server->frost_off = strcmp(value, "0") == 0 || strcmp(value, "off") == 0;
		} else if (strcmp(key, "theme") == 0) {
			/* Metro's light/dark; applied live on SIGHUP, no session restart */
			server->theme = strcmp(value, "light") == 0 || strcmp(value, "1") == 0 ?
				THEME_LIGHT : THEME_DARK;
		} else if (strcmp(key, "key_height") == 0) {
            int n = atoi(value);
            server->key_height = n < 42 ? 42 : n > 72 ? 72 : n;
        } else if (strcmp(key, "key_sound") == 0) {
            server->key_sound = strcmp(value, "off") != 0 && strcmp(value, "0") != 0;
        } else if (strcmp(key, "ring_volume") == 0) {
            int n = atoi(value);
            server->ring_volume = (n < 0 ? 0 : n > 100 ? 100 : n) * VOLUME_MAX / 100;
        } else if (strcmp(key, "media_volume") == 0) {
            int n = atoi(value);
            server->volume = (n < 0 ? 0 : n > 100 ? 100 : n) * VOLUME_MAX / 100;
        } else if (strcmp(key, "haptics") == 0) {
			server->haptics_enabled = strcmp(value, "off") != 0 && strcmp(value, "0") != 0;
		} else if (strcmp(key, "haptic_strength") == 0) {
			int strength = atoi(value);
			server->haptic_strength = strength < 10 ? 10 : strength > 100 ? 100 : strength;
		} else if (strncmp(key, "haptic_", 7) == 0) {
			/* haptic_system, _nav, _tiles, _slide, _apps, _keys = 0..100 per
			 * cent of the strength (or on | off) */
			static const char *groups[] = { "system", "nav", "tiles", "slide", "apps", "keys" };
			for (int g = 0; g < 6; g++) {
				if (strcmp(key + 7, groups[g]) == 0) {
					int level = strcmp(value, "off") == 0 ? 0 : strcmp(value, "on") == 0 ? 100 : atoi(value);
					server->haptic_level[g] = level < 0 ? 0 : level > 100 ? 100 : level;
				}
			}
		} else if (strcmp(key, "quick") == 0) {
			quick_parse(server, value);
		} else if (strcmp(key, "scale") == 0) {
			server->scale = strcmp(value, "auto") == 0 ? 0.0f : strtof(value, NULL);
		} else if (strcmp(key, "display_size") == 0) {
			/* Settings' step either side of the automatic scale */
			server->size_step = strcmp(value, "compact") == 0 ? 0.875f :
				strcmp(value, "large") == 0 ? 1.125f : 1.0f;
		} else if (strcmp(key, "columns") == 0) {
			/* medium tiles across: 2, 3 or 4 */
			int columns = atoi(value);
			server->units = columns < 2 ? 4 : columns > 4 ? 8 : columns * 2;
		} else if (strcmp(key, "brightness") == 0) {
			server->shade_brightness = atoi(value);
		} else if (strcmp(key, "timeout") == 0) {
			/* seconds without input before the screen sleeps; 0: never */
			server->screen_timeout = atoi(value);
		} else if (strcmp(key, "demo_tiles") == 0) {
			server->demo_tiles = strcmp(value, "on") == 0;
		} else if (strcmp(key, "slow_motion") == 0) {
			server->slow_motion = strcmp(value, "on") == 0;
		} else if (strcmp(key, "menu_speed") == 0) {
			/* Start's tiles leaving and coming back, and the black beside
			 * them: 100 is as measured on the Lumia, 50 half as fast */
			int speed = atoi(value);
			server->menu_speed = speed < 25 ? 25 : speed > 300 ? 300 : speed;
		} else if (strcmp(key, "show_touches") == 0) {
			server->show_touches = strcmp(value, "on") == 0;
		} else if (strcmp(key, "perf_log") == 0) {
			server->perf_enabled = strcmp(value, "on") == 0 || strcmp(value, "1") == 0;
		} else if (strcmp(key, "rotation") == 0) {
			/* the master switch: the sensor's orientation followed at all */
			server->rotation_enabled = strcmp(value, "on") == 0 || strcmp(value, "1") == 0;
		} else if (strcmp(key, "split") == 0) {
			/* the landscape split's cover-flow width, points (its divider dragged) */
			int n = atoi(value);
			server->cf_w_flow = n > 0 ? (float)n : CF_SPLIT_DEFAULT;
		} else if (strcmp(key, "split_rail") == 0) {
			/* the icon rail's width, points */
			int n = atoi(value);
			server->cf_w_rail = n > 0 ? (float)n : CF_RAIL_W;
		} else if (strcmp(key, "split_mode") == 0) {
			/* the form the split opens in: rail (the default) or flow */
			server->cf_flow_kept = strcmp(value, "flow") == 0;
		} else if (strcmp(key, "rotation_lock") == 0) {
			/* the ROTATION LOCK quick action: upright whatever the sensor says */
			server->rotation_lock = strcmp(value, "on") == 0 || strcmp(value, "1") == 0;
		} else if (strcmp(key, "lock") == 0) {
			server->lock_enabled = strcmp(value, "off") != 0;
		} else if (strcmp(key, "wifi_suspend") == 0) {
			server->wifi_suspend = strcmp(value, "on") == 0 || strcmp(value, "1") == 0;
		} else if (strcmp(key, "style") == 0) {
			/* ztRetrofit's look: metro (Start), dotmatrix (ZrnDotMatrix).
			 * The session runs in one; this is the one the next starts in */
			server->style_config = strcmp(value, "dotmatrix") == 0 || strcmp(value, "1") == 0 ?
				STYLE_DOTMATRIX : STYLE_METRO;
		} else if (strcmp(key, "dotmatrix_palette") == 0) {
			int n = isdigit((unsigned char)value[0]) ? atoi(value) : dm_palette_index(value);
			server->dm_palette = n < 0 || n >= DM_PALETTES ? 0 : n;
		} else if (strcmp(key, "dotmatrix_amoled") == 0) {
			server->dm_amoled = strcmp(value, "on") == 0 || strcmp(value, "1") == 0;
		} else if (strcmp(key, "dotmatrix_stats") == 0) {
			server->dm_cfg.sys_stats = strcmp(value, "off") != 0 && strcmp(value, "0") != 0;
		} else if (strcmp(key, "dotmatrix_banners") == 0) {
			server->dm_cfg.event_banners = strcmp(value, "off") != 0 && strcmp(value, "0") != 0;
		} else if (strcmp(key, "dotmatrix_h24") == 0) {
			server->dm_cfg.h24 = strcmp(value, "on") == 0 || strcmp(value, "1") == 0;
		} else if (strcmp(key, "dotmatrix_launch_delay") == 0) {
			int ms = atoi(value);
			server->dm_cfg.launch_delay = ms < 0 ? 0 : ms > 3000 ? 3000 : ms;
		} else if (strncmp(key, "dotmatrix_dock", 14) == 0 && key[14] >= '1' && key[14] <= '5' && !key[15]) {
			/* a dock slot's app: its command, or "auto" */
			char *slot = server->dm_cfg.dock[key[14] - '1'];
			snprintf(slot, sizeof(server->dm_cfg.dock[0]), "%s", strcmp(value, "auto") == 0 ? "" : value);
		}
	}
	fclose(f);
	if (demoloop_active()) {
		server->demo_saved_timeout = server->screen_timeout;
		server->screen_timeout = 0;
	}
	if (bl.mode == BL_TABLE && ramp.automatic) {
		/* the light sensor has it: a saved manual level must not jump in */
		server->shade_brightness = (int)lround(ramp.goal);
	} else {
		backlight_set(server->shade_brightness);
	}
}

/* ztoscsf-sensord's orientation detection: on only while the master switch
 * (`rotation`) is on and ROTATION LOCK is off; said once per change. With the
 * switch off at start nothing is said at all. Off, any reading it gave
 * before is forgotten: only a new `orientation` line turns the screen. */
#define SENSORD_CTL	"/run/ztoscsf-sensord.ctl"
void rot_tell_sensor(struct zt_server *server) {
	int want = server->rotation_enabled && !server->rotation_lock ? 1 : 0;
	if (!want) {
		server->orient_sensor = -1;
	}
	if (want == server->rot_told || (server->rot_told < 0 && !want)) {
		server->rot_told = want;
		return;
	}
	server->rot_told = want;
	pipe_tell(SENSORD_CTL, want ? "rotation on\n" : "rotation off\n");
	wlr_log(WLR_INFO, "rotation: sensor detection %s", want ? "on" : "off");
}

void add_tile(struct zt_server *server, enum tile_size size, const char *color,
		const char *label, const char *icon, const char *command) {
	if (server->n_tiles == MAX_TILES) {
		return;
	}
	struct tile *t = &server->tiles[server->n_tiles++];
	memset(t, 0, sizeof(*t));
	t->size = size;
	t->color = parse_color(server, color);
	snprintf(t->color_name, sizeof(t->color_name), "%s", color);
	snprintf(t->label, sizeof(t->label), "%s", label);
	snprintf(t->icon, sizeof(t->icon), "%s", icon);
	snprintf(t->command, sizeof(t->command), "%s", command);
	t->press = 1.0f;
}

static bool in_path(const char *command) {
	char name[128];
	if (sscanf(command, "%127s", name) != 1) {
		return false;
	}
	if (strchr(name, '/')) {
		return access(name, X_OK) == 0;
	}
	const char *path = getenv("PATH");
	char *copy = strdup(path ? path : "/usr/local/bin:/usr/bin"), *save = NULL;
	bool found = false;
	for (char *dir = strtok_r(copy, ":", &save); dir && !found;
			dir = strtok_r(NULL, ":", &save)) {
		char full[512];
		snprintf(full, sizeof(full), "%s/%s", dir, name);
		found = access(full, X_OK) == 0;
	}
	free(copy);
	return found;
}

/*
 * ~/.config/ztmetro/tiles, one tile per line:
 *
 *     size | colour | label | icon | command
 *
 * size is small, medium or wide; colour is a palette name, RRGGBB or
 * "accent"; icon is one of the glyph names in draw_icon(), or "@" and the
 * name of a glyph ztapps made (a tile pinned from the app list). Without the
 * file, the tiles are whichever of a built-in list is installed. The file is
 * written again whenever Start is rearranged on the phone.
 */
static void load_builtin_tiles(struct zt_server *server);

void load_tiles(struct zt_server *server) {
	char path[512];
	const char *home = getenv("HOME");
	snprintf(path, sizeof(path), "%s/.config/ztmetro/tiles", home ? home : "");
	FILE *f = fopen(path, "r");
	if (f) {
		char line[512];
		while (fgets(line, sizeof(line), f)) {
			char size[16], color[16], label[48], icon[72], command[256];
			if (line[0] == '#' || sscanf(line,
					" %15[^|]| %15[^|]| %47[^|]| %71[^|]| %255[^\n]",
					size, color, label, icon, command) != 5) {
				continue;
			}
			char *s = trim(size);
			/* and its place, written after the command: "| at ROW COL" */
			int at_r = -1, at_c = -1;
			char *bar = strrchr(command, '|');
			if (bar && sscanf(bar + 1, " at %d %d", &at_r, &at_c) == 2) {
				*bar = 0;
			} else {
				at_r = at_c = -1;
			}
			add_tile(server, s[0] == 's' ? TILE_SMALL : s[0] == 'w' ? TILE_WIDE : TILE_MEDIUM,
				trim(color), trim(label), trim(icon), trim(command));
			if (at_r >= 0 && at_c >= 0 && at_r < MAX_TILES * 2 - 2 && at_c < MAX_UNITS &&
					server->n_tiles > 0) {
				struct tile *t = &server->tiles[server->n_tiles - 1];
				t->want_r = at_r;
				t->want_c = at_c;
				t->has_pos = true;
			}
		}
		fclose(f);
	}
	if (server->n_tiles == 0) {
		load_builtin_tiles(server);
	}
	if (server->demo_tiles) {
		/* Stand-ins for the phone's own apps, in its sizes: nothing behind
		 * them, they are there to try Start's layout and motion on. */
		static const struct {
			enum tile_size size;
			const char *color, *label, *icon;
		} demo[] = {
			{ TILE_MEDIUM, "accent", "Phone", "phone" }, { TILE_MEDIUM, "accent", "People", "people" },
			{ TILE_SMALL, "accent", "Messaging", "message" }, { TILE_SMALL, "accent", "Mail", "mail" },
			{ TILE_SMALL, "accent", "Maps", "map" }, { TILE_SMALL, "accent", "Camera", "camera" },
			{ TILE_WIDE, "accent", "Calendar", "calendar" },
			{ TILE_MEDIUM, "teal", "Photos", "photo" }, { TILE_MEDIUM, "orange", "Music", "music" },
			{ TILE_MEDIUM, "emerald", "Store", "store" }, { TILE_WIDE, "violet", "Games", "chart" },
			{ TILE_SMALL, "crimson", "Notes", "pencil" }, { TILE_SMALL, "steel", "Files", "folder" },
		};
		for (size_t i = 0; i < sizeof(demo) / sizeof(demo[0]); i++) {
			char command[32];
			snprintf(command, sizeof(command), "demo:%zu", i);
			add_tile(server, demo[i].size, demo[i].color, demo[i].label, demo[i].icon, command);
		}
	}
}

static void load_builtin_tiles(struct zt_server *server) {
	static const struct {
		enum tile_size size;
		const char *color, *label, *icon, *command;
	} builtin[] = {
		{ TILE_MEDIUM, "accent", "Terminal", "terminal", "foot" },
		{ TILE_MEDIUM, "accent", "Settings", "gear", "ztsettings" },
		{ TILE_MEDIUM, "steel", "ZrnDevTest", "code", "zrndevtest" },
		{ TILE_WIDE,   "emerald", "Files", "folder", "dolphin" },
		{ TILE_MEDIUM, "orange", "Firefox", "globe", "firefox" },
		{ TILE_MEDIUM, "accent", "Console", "terminal", "kgx" },
		{ TILE_SMALL,  "accent", "Discover", "store", "plasma-discover" },
		{ TILE_SMALL,  "teal", "Monitor", "chart", "plasma-systemmonitor" },
		{ TILE_SMALL,  "crimson", "btop", "chart", "foot btop" },
		{ TILE_SMALL,  "accent", "Editor", "pencil", "kwrite" },
		{ TILE_MEDIUM, "cyan", "Konsole", "terminal", "konsole" },
		{ TILE_MEDIUM, "teal", "Angelfish", "globe", "angelfish" },
		{ TILE_MEDIUM, "steel", "Files", "folder", "index" },
	};
	for (size_t i = 0; i < sizeof(builtin) / sizeof(builtin[0]); i++) {
		const char *binary = builtin[i].command;
		if (strncmp(binary, "foot ", 5) == 0) {
			binary += 5;
		}
		if (in_path(builtin[i].command) && in_path(binary)) {
			add_tile(server, builtin[i].size, builtin[i].color, builtin[i].label,
				builtin[i].icon, builtin[i].command);
		}
	}
}


static bool cells_free(const bool *taken, int r, int c, int cw, int ch, int units) {
	if (r < 0 || c < 0 || c + cw > units || r + ch > TILE_ROWS) {
		return false;
	}
	for (int y = r; y < r + ch; y++) {
		for (int x = c; x < c + cw; x++) {
			if (taken[y * MAX_UNITS + x]) {
				return false;
			}
		}
	}
	return true;
}

/* Start with its tiles where they were put (Windows Phone 8.1): each tile with
 * a place keeps it while it is free, a small tile in any cell, a medium or
 * wide one on even cells. The tile held while rearranging goes first, so the
 * ones it lands on are the ones that move: each to the first free place from
 * its own row down. Tiles without a place fill the first free places. The
 * rows used. */
static int place_tiles_free(struct zt_server *server, bool *taken, double unit, double gutter, double margin) {
	int units = server->units, rows = 0;
	bool *done = calloc(MAX_TILES, sizeof(bool));
	/* (the one being rearranged: held, or just made larger) */
	int held = server->editing && server->edit >= 0 && server->edit < server->n_tiles ? server->edit : -1;
	for (int pass = 0; pass < 3; pass++) {
		for (int k = -1; k < server->n_tiles; k++) {
			int i = k < 0 ? held : k;
			if (i < 0 || done[i] || (k >= 0 && i == held && pass == 0)) {
				continue;
			}
			struct tile *t = &server->tiles[i];
			int cw = t->size == TILE_SMALL ? 1 : t->size == TILE_MEDIUM ? 2 : 4;
			int ch = t->size == TILE_SMALL ? 1 : 2;
			int r = -1, c = -1;
			if (pass == 0) {
				/* its own place */
				if (!t->has_pos) {
					continue;
				}
				int wr = t->want_r, wc = t->want_c;
				if (cw > 1) {
					wc &= ~1;
					wr &= ~1;
				}
				if (wc + cw > units) {
					wc = units - cw;
				}
				if (!cells_free(taken, wr, wc, cw, ch, units)) {
					continue;
				}
				r = wr;
				c = wc;
			} else {
				/* pass 1: a tile pushed off its place, from its own row down;
				 * pass 2: the ones without a place, from the top */
				if ((pass == 1) != t->has_pos) {
					continue;
				}
				int from = pass == 1 ? (t->want_r & (cw > 1 ? ~1 : ~0)) * units : 0;
				for (int cell = from; cell < TILE_ROWS * units; cell++) {
					int cr = cell / units, cc = cell % units;
					if ((cw > 1 && cc % 2) || (ch > 1 && cr % 2)) {
						continue;
					}
					if (cells_free(taken, cr, cc, cw, ch, units)) {
						r = cr;
						c = cc;
						break;
					}
				}
				if (r < 0) {
					continue;
				}
			}
			for (int y = r; y < r + ch; y++) {
				for (int x = c; x < c + cw; x++) {
					taken[y * MAX_UNITS + x] = true;
				}
			}
			done[i] = true;
			t->row = r;
			t->col = c;
			t->x = margin + c * (unit + gutter);
			t->y = TOP_PAD + r * (unit + gutter);
			t->w = cw * unit + (cw - 1) * gutter;
			t->h = ch * unit + (ch - 1) * gutter;
			if (r + ch > rows) {
				rows = r + ch;
			}
		}
	}
	free(done);
	return rows;
}

/* First-fit packing into a grid `units` small tiles wide, the way Start flows.
 * The gutter is 2 % of the width and the side margins twice that. */
void place_tiles(struct zt_server *server) {
	double gutter = round(server->width * 0.02);
	double margin = 2 * gutter;
	double unit = (server->width - 2 * margin - (server->units - 1) * gutter) / server->units;
	bool *taken = calloc(MAX_UNITS * MAX_TILES * 2, sizeof(bool));
	int rows = 0;
	bool any_pos = false;
	for (int i = 0; i < server->n_tiles; i++) {
		any_pos = any_pos || server->tiles[i].has_pos;
	}
	if (any_pos) {
		rows = place_tiles_free(server, taken, unit, gutter, margin);
	}
	for (int i = 0; i < server->n_tiles && !any_pos; i++) {
		struct tile *t = &server->tiles[i];
		int cw = t->size == TILE_SMALL ? 1 : t->size == TILE_MEDIUM ? 2 : 4;
		int ch = t->size == TILE_SMALL ? 1 : 2;
		/* A small tile goes into a medium tile's place, four to each: top
		 * left, top right, bottom left, bottom right; the first such place
		 * with room, so that small tiles always stand as a block and never
		 * strung out along a row. */
		for (int block = 0; t->size == TILE_SMALL; block++) {
			int br = block / (server->units / 2) * 2, bc = block % (server->units / 2) * 2, k;
			for (k = 0; k < 4 && taken[(br + k / 2) * MAX_UNITS + bc + k % 2]; k++) {
			}
			if (k == 4) {
				continue;
			}
			/* (a place a medium tile fills is all taken, and passed over) */
			int r = br + k / 2, c = bc + k % 2;
			taken[r * MAX_UNITS + c] = true;
			t->row = r;
			t->col = c;
			t->x = margin + c * (unit + gutter);
			t->y = TOP_PAD + r * (unit + gutter);
			t->w = t->h = unit;
			if (r + 1 > rows) {
				rows = r + 1;
			}
			break;
		}
		for (int cell = 0; t->size != TILE_SMALL; cell++) {
			int r = cell / server->units, c = cell % server->units;
			/* medium and wide tiles sit on even cells, like the original */
			if (c + cw > server->units || (cw > 1 && c % 2) || (ch > 1 && r % 2)) {
				continue;
			}
			bool free_here = true;
			for (int y = r; y < r + ch && free_here; y++) {
				for (int x = c; x < c + cw; x++) {
					free_here = free_here && !taken[y * MAX_UNITS + x];
				}
			}
			if (!free_here) {
				continue;
			}
			for (int y = r; y < r + ch; y++) {
				for (int x = c; x < c + cw; x++) {
					taken[y * MAX_UNITS + x] = true;
				}
			}
			t->row = r;
			t->col = c;
			t->x = margin + c * (unit + gutter);
			t->y = TOP_PAD + r * (unit + gutter);
			t->w = cw * unit + (cw - 1) * gutter;
			t->h = ch * unit + (ch - 1) * gutter;
			if (r + ch > rows) {
				rows = r + ch;
			}
			break;
		}
	}
	free(taken);
	double visible = server->height - STATUS_H - NAV_H;
	/* under the last row, on the right: the arrow into the app list */
	server->arrow_y = TOP_PAD + rows * (unit + gutter) + 10;
	server->start_h = server->arrow_y + ROUND + 24;
	if (server->start_h < visible) {
		server->start_h = visible;
	}
	if (server->orient % 180) {
		/* Landscape: the same column cut into blocks of `units` rows, each a
		 * square as wide as the portrait screen (the landscape view is that
		 * tall), laid side by side; Start scrolls across them. A medium or
		 * wide tile starts on an even row and `units` is even, so none is cut
		 * in two. The tiles keep their sizes: none is drawn again. The arrow
		 * goes after the last tile, at the foot of the block. */
		int k = server->units > 0 ? server->units : 6;
		double pitch = unit + gutter, right = 0, block = land_block_w(server);
		for (int i = 0; i < server->n_tiles; i++) {
			struct tile *t = &server->tiles[i];
			t->x += (t->row / k) * block;	/* (blocks meet a gutter apart) */
			t->y = TOP_PAD + (t->row % k) * pitch;
			right = fmax(right, t->x + t->w);
		}
		server->arrow_x = (right > 0 ? right : margin - 2 * gutter) + 2 * gutter;
		server->arrow_y = TOP_PAD + k * pitch - gutter - ROUND;
		server->start_w = server->arrow_x + ROUND + 24;
		if (server->start_w < area_w(server)) {
			server->start_w = area_w(server);
		}
	}
}

/* Start as it is now, into the tiles file. */
void save_tiles(struct zt_server *server) {
	static const char *sizes[] = { "small", "medium", "wide" };
	char path[512], tmp[520];
	const char *home = getenv("HOME");
	snprintf(path, sizeof(path), "%s/.config/ztmetro", home ? home : "");
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/.config/ztmetro/tiles", home ? home : "");
	snprintf(tmp, sizeof(tmp), "%s.new", path);
	FILE *f = fopen(tmp, "w");
	if (!f) {
		wlr_log(WLR_ERROR, "tiles: cannot write %s: %s", tmp, strerror(errno));
		return;
	}
	fprintf(f, "# ztMETRO Start: size | colour | label | icon | command [| at ROW COL]\n");
	for (int i = 0; i < server->n_tiles; i++) {
		struct tile *t = &server->tiles[i];
		/* every tile keeps the place it is in now (upright: Start is
		 * rearranged only upright, and the grid is the upright one) */
		t->want_r = t->row;
		t->want_c = t->col;
		t->has_pos = true;
		if (strncmp(t->command, "demo:", 5) != 0) {
			fprintf(f, "%s | %s | %s | %s | %s | at %d %d\n", sizes[t->size], t->color_name, t->label,
				t->icon, t->command, t->row, t->col);
		}
	}
	if (fclose(f) == 0) {
		rename(tmp, path);
	}
}

