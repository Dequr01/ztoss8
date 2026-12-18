#include "ztmetro_internal.h"

/* A file in the session's runtime directory: $XDG_RUNTIME_DIR, or
 * /run/user/<our UID> when whatever started us did not set it. */
const char *runtime_file(char *out, size_t size, const char *name) {
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (runtime) snprintf(out, size, "%s/%s", runtime, name);
	else snprintf(out, size, "/run/user/%u/%s", (unsigned)getuid(), name);
	return out;
}

/* $XDG_RUNTIME_DIR/ztmetro.version: what this running shell is, for Settings'
 * About page ("key=value" lines), replaced whole so it is never half written */
void publish_version(void) {
	char path[256], tmp[272];
	runtime_file(path, sizeof(path), "ztmetro.version");
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *f = fopen(tmp, "w");
	if (!f) return;
	fprintf(f, "version=%s\ncommit=%s\nwlroots=%s\npid=%d\n", ZTMETRO_VERSION, ZTMETRO_COMMIT,
		WLR_VERSION_STR, (int)getpid());
	if (fclose(f) == 0) rename(tmp, path);
	else unlink(tmp);
}

/* ztos-demoloop is running (its flag file is there) */
bool demoloop_active(void) {
	char flag[256];
	return access(runtime_file(flag, sizeof(flag), "ztos-demoloop.active"), F_OK) == 0;
}

int nav_h = NAV_BAR_H;

/* Torch LED path & level resolved at runtime from /vendor/ztos/manifest.toml
 * ([ial.Lights1] torch) or /sys/class/leds/ (*:torch, *:flash). */
static char torch_path_buf[160];
static int torch_level_val = -1;

static void torch_resolve(void) {
	if (torch_level_val >= 0) return;
	char name[96] = "";
	FILE *mf = fopen("/vendor/ztos/manifest.toml", "r");
	if (mf) {
		char line[256];
		bool in_lights = false;
		while (fgets(line, sizeof(line), mf)) {
			char *p = line;
			while (*p == ' ' || *p == '\t') p++;
			if (*p == '#' || !*p) continue;
			if (*p == '[') {
				in_lights = strncmp(p, "[ial.Lights1]", 13) == 0;
				continue;
			}
			if (in_lights && strncmp(p, "torch", 5) == 0) {
				char *eq = strchr(p, '=');
				char *q1 = eq ? strchr(eq, '"') : NULL;
				char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
				if (q1 && q2 && q2 > q1 + 1 && (size_t)(q2 - q1 - 1) < sizeof(name)) {
					memcpy(name, q1 + 1, (size_t)(q2 - q1 - 1));
					name[q2 - q1 - 1] = 0;
					break;
				}
			}
		}
		fclose(mf);
	}
	if (!name[0]) {
		static const char *const suffixes[] = { ":torch", ":flash" };
		DIR *d = opendir("/sys/class/leds");
		if (d) {
			for (int pass = 0; pass < 2 && !name[0]; pass++) {
				rewinddir(d);
				size_t slen = strlen(suffixes[pass]);
				for (struct dirent *e; (e = readdir(d)) != NULL; ) {
					size_t nlen = strlen(e->d_name);
					if (nlen > slen && strcmp(e->d_name + nlen - slen, suffixes[pass]) == 0) {
						snprintf(name, sizeof(name), "%s", e->d_name);
						break;
					}
				}
			}
			closedir(d);
		}
	}
	if (name[0]) {
		snprintf(torch_path_buf, sizeof(torch_path_buf), "/sys/class/leds/%s/brightness", name);
		char mp[192];
		snprintf(mp, sizeof(mp), "/sys/class/leds/%s/max_brightness", name);
		int mx = 15;
		FILE *f = fopen(mp, "r");
		if (f) {
			if (fscanf(f, "%d", &mx) != 1 || mx < 1) mx = 15;
			fclose(f);
		}
		torch_level_val = mx > 1 ? mx / 2 : 1;
	} else {
		torch_path_buf[0] = 0;
		torch_level_val = 0;
	}
}
const char *torch_sysfs_path(void) { torch_resolve(); return torch_path_buf; }
int torch_sysfs_level(void) { torch_resolve(); return torch_level_val; }

float g_tile_out_ms = 180.0f;
float g_turn_gap_ms = 170.0f, g_app_in_ms = 520.0f;

/* The shell's style, for the drawing helpers that have no server to ask:
 * under DotMatrix their text and glyphs come out as dots. */
const int *g_style;
const int *g_palette;		/* and its palette */
bool dots(void) {
	bool on = g_style && *g_style == STYLE_DOTMATRIX;
	if (on && g_palette && *g_palette >= 0 && *g_palette < DM_PALETTES) {
		dm_wrap_main = dm_palettes[*g_palette][0];	/* what the dots are drawn in */
		dm_wrap_accent = dm_palettes[*g_palette][1];
	}
	return on;
}

uint32_t frost_frame;

/* In a window on another desktop (scripts/dev/run-nested.sh, any machine),
 * not on a phone's own screen: the machine's backlight, radios, volume and
 * power are not the shell's to change, and there is no sensor hub or Waydroid
 * to wait for at boot. Asked for with ZTMETRO_NESTED=1, and only taken when
 * wlroots did open a window (see main). */
bool g_nested;

void backend_is_window(struct wlr_backend *backend, void *data) {
	bool *window = data;
	if (wlr_backend_is_wl(backend)) {
		*window = true;
	}
#if WLR_HAS_X11_BACKEND
	if (wlr_backend_is_x11(backend)) {
		*window = true;
	}
#endif
}

/* ZTMETRO_PERFLOG=1: frame timings into the session log. Off, as every line
 * is a write to the log file, and the slow frames it reports are the ones
 * with the least time to spare */
bool perflog(void) {
	static int on = -1;
	if (on < 0) {
		const char *v = getenv("ZTMETRO_PERFLOG");
		on = v && *v && *v != '0';
	}
	return on;
}

uint32_t now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

