#include "ztmetro_internal.h"
#include "zt_status.h"

/* ---- status bar ---------------------------------------------------------- */

static int read_battery(void) {
#ifdef HAVE_ZTOS_IAL
	/* the battery ztOSIAL's Power1 names, asked once */
	static char node[192];
	static bool asked;
	if (!asked) {
		asked = true;
		if (ztos_ial_get_string(NULL, "Power1", "CapacityNode", node, sizeof(node)) < 0)
			node[0] = 0;
	}
	if (node[0]) {
		FILE *f = fopen(node, "r");
		int capacity = -1;
		if (f) {
			if (fscanf(f, "%d", &capacity) != 1) capacity = -1;
			fclose(f);
		}
		if (capacity >= 0) return capacity;
	}
#endif
	static const char *names[] = { "battery", "max77705-battery", "max170xx_battery", NULL };
	for (int i = 0; names[i]; i++) {
		char path[128];
		int capacity = -1;
		snprintf(path, sizeof(path), "/sys/class/power_supply/%s/capacity", names[i]);
		FILE *f = fopen(path, "r");
		if (f) {
			if (fscanf(f, "%d", &capacity) != 1) {
				capacity = -1;
			}
			fclose(f);
		}
		if (capacity >= 0) {
			return capacity;
		}
	}
	return -1;
}

bool wifi_up(void) {
	DIR *dir = opendir("/sys/class/net");
	struct dirent *entry;
	bool up = false;
	while (dir && !up && (entry = readdir(dir))) {
		char path[300], state[16] = "";
		struct stat wst;
		/* Only a wireless device counts (wlp1s0 has wireless/ and phy80211):
		 * waydroid0, a bridge, also starts with w and always has carrier. */
		snprintf(path, sizeof(path), "/sys/class/net/%s/wireless", entry->d_name);
		if (entry->d_name[0] == '.' || stat(path, &wst) != 0) {
			continue;
		}
		snprintf(path, sizeof(path), "/sys/class/net/%s/carrier", entry->d_name);
		FILE *f = fopen(path, "r");
		if (f) {
			up = fgets(state, sizeof(state), f) && state[0] == '1';
			fclose(f);
		}
		if (!up) {
			snprintf(path, sizeof(path), "/sys/class/net/%s/operstate", entry->d_name);
			f = fopen(path, "r");
			if (f) {
				up = fgets(state, sizeof(state), f) &&
					(strncmp(state, "up", 2) == 0 || strncmp(state, "dormant", 7) == 0);
				fclose(f);
			}
		}
	}
	if (dir) {
		closedir(dir);
	}
	return up;
}

/*
 * Status glyphs. Proportions are measured off a Windows Phone 8.1 status bar
 * and expressed against the battery cell's height, which is what the eye
 * compares them with: signal 1.15 high and 1.75 wide, Wi-Fi 1.15 square. All of
 * them stand on one baseline. (x, base) is the glyph's bottom left corner.
 */
// moved to zt_applist.h

static bool cell_registered(struct zt_server *server) {
	return strcmp(server->cell_reg, "home") == 0 || strcmp(server->cell_reg, "roaming") == 0;
}

/* The modem reports and is not on a network: searching, or no service. */
bool cell_searching(struct zt_server *server) {
	return server->cell_known && !server->cell_airplane && !cell_registered(server);
}

#define SIGNAL_SWEEP_MS 280	/* one bar to the next */

/* Keeps the sweep going while a status row that shows it is drawn: each step
 * draws the row again, and that arms the next. Stops by itself on service or
 * with the screen off. */
static void signal_sweep_kick(struct zt_server *server) {
	if (!server->signal_sweep_armed && server->screen_on && cell_searching(server)) {
		server->signal_sweep_armed = true;
		wl_event_source_timer_update(server->signal_sweep_timer, SIGNAL_SWEEP_MS);
	}
}

#define BARS_STEP_MS 320	/* one bar to the next as the signal rises or falls */

/* The bars the row shows. The modem's count can jump (five to three in one
 * report): the row never does, it goes there a bar at a time. Each step draws
 * the row again, and that arms the next until it has arrived. With the screen
 * off nothing steps; the first row drawn after shows the true count at once. */
static int bars_lit(struct zt_server *server) {
	int want = server->cell_known && cell_registered(server) ? server->cell_bars : 0;
	if (!server->screen_on) {
		server->bars_shown = want;
	} else if (server->bars_shown != want && !server->bars_step_armed) {
		server->bars_step_armed = true;
		wl_event_source_timer_update(server->bars_step_timer, BARS_STEP_MS);
	}
	return server->bars_shown;
}

/* What ztoscorenetworkingd last wrote about the modem (and the Wi-Fi link): a small
 * file of key=value lines, read when it says so on the control pipe and with
 * the clock. Nothing here waits on a program. */
void modem_read(struct zt_server *server) {
	FILE *f = fopen("/run/ztoscorenetworking/status", "r");
	if (!f) f = fopen("/run/zrn-modem/status", "r");
	server->cell_known = f != NULL;
	server->cell_bars = 0;
	server->cell_sim[0] = server->cell_operator[0] = server->cell_tech[0] = server->cell_reg[0] = 0;
	server->cell_airplane = server->cell_data = false;
	int wifi = -2;
	char line[128];
	while (f && fgets(line, sizeof(line), f)) {
		char *eq = strchr(line, '=');
		if (!eq) {
			continue;
		}
		*eq = 0;
		char *value = eq + 1;
		value[strcspn(value, "\n")] = 0;
		if (strcmp(line, "sim") == 0) {
			snprintf(server->cell_sim, sizeof(server->cell_sim), "%s", value);
		} else if (strcmp(line, "operator") == 0) {
			snprintf(server->cell_operator, sizeof(server->cell_operator), "%s", value);
		} else if (strcmp(line, "tech") == 0) {
			snprintf(server->cell_tech, sizeof(server->cell_tech), "%s", value);
		} else if (strcmp(line, "registered") == 0) {
			snprintf(server->cell_reg, sizeof(server->cell_reg), "%s", value);
		} else if (strcmp(line, "bars") == 0) {
			server->cell_bars = atoi(value);
		} else if (strcmp(line, "airplane") == 0) {
			server->cell_airplane = atoi(value) != 0;
		} else if (strcmp(line, "data") == 0) {
			server->cell_data = atoi(value) > 0;
		} else if (strcmp(line, "data_on") == 0) {
			server->cell_data_on = atoi(value) != 0;
		} else if (strcmp(line, "wifi_bars") == 0) {
			wifi = atoi(value);
		} else if (strcmp(line, "call") == 0) {
			/* off-hook: not "incoming" (it is answered with a finger) */
			server->call_modem = !strcmp(value, "active") || !strcmp(value, "dialing") ||
				!strcmp(value, "ringing");
		}
	}
	if (f) {
		fclose(f);
	}
	call_update(server, true);
	if (wifi > -2) {
		if (wifi >= 0 && wifi_up()) {	/* the daemon's count only while a link is there */
			server->wifi_bars = wifi;
			server->wifi_read_ms = now_ms();
		} else if (server->wifi_bars >= 0 && wifi_up()) {
			if (now_ms() - server->wifi_read_ms > 25000) {
				server->wifi_bars = -1;
				server->wifi_read_ms = now_ms();
			}
		} else {
			server->wifi_bars = -1;
			server->wifi_read_ms = now_ms();
		}
	}
	if (cell_registered(server) && server->cell_bars <= 0) {
		server->cell_bars = 3;
	}
}

/* Five bars, `lit` of them white and the rest faint; with `sweep` 0..4 (no
 * service) only that one bar is lit instead. */
static void draw_signal(cairo_t *cr, double x, double base, double w, double h, int lit, int sweep,
		double fr, double fg, double fb) {
	double pitch = w / 4.8, bar = pitch * 0.8;	/* five bars, four gaps */
	for (int i = 0; i < 5; i++) {
		double bh = h * (0.2 + 0.2 * i);
		bool on = sweep >= 0 ? i == sweep : i < lit;
		cairo_set_source_rgba(cr, fr, fg, fb, on ? 1.0 : 0.3);
		cairo_rectangle(cr, x + i * pitch, base - bh, bar, bh);
		cairo_fill(cr);
	}
}

static void draw_wifi(cairo_t *cr, double x, double base, double s, int bars,
		double fr, double fg, double fb) {
	/* A quarter fan whose corner is the glyph's bottom right. Measured off
	 * the Windows Phone 8.1 glyph, as fractions of its size: three bands
	 * 0.115 wide with outer edges at 1.0, 0.756 and 0.513, square-ended and
	 * flush with the bottom and right edges, and a dot of radius 0.115
	 * tucked into the corner. */
	static const double outer[3] = { 1.0, 0.756, 0.513 };
	double cx = x + s, cy = base, band = s * 0.115;
	cairo_save(cr);
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
	cairo_set_line_width(cr, band);
	for (int i = 0; i < 3; i++) {
		/* the bands the signal does not reach stay, dimmed like the bars */
		cairo_set_source_rgba(cr, fr, fg, fb, bars >= 3 - i ? 1.0 : 0.35);
		cairo_new_sub_path(cr);
		cairo_arc(cr, cx, cy, s * outer[i] - band / 2, -M_PI, -M_PI / 2);
		cairo_stroke(cr);
	}
	cairo_set_source_rgb(cr, fr, fg, fb);
	cairo_arc(cr, cx - s * 0.115, cy - s * 0.115, s * 0.115, 0, 2 * M_PI);
	cairo_fill(cr);
	cairo_restore(cr);
}

void draw_shade(struct zt_server *server);

/* The mark of the network the data goes over: a small arrow up and to the
 * left, in a square of side `s` whose top left corner is (x, y). (Drawn
 * pointing right, and mirrored.) */
static void draw_data_arrow(cairo_t *cr, double x, double y, double s,
		double fr, double fg, double fb) {
	double w = s * 0.24;
	cairo_save(cr);
	cairo_translate(cr, 2 * x + s, 0);
	cairo_scale(cr, -1, 1);
	cairo_set_source_rgb(cr, fr, fg, fb);
	cairo_set_line_width(cr, w);
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
	cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
	/* the shaft, from the bottom left into the head's corner */
	cairo_move_to(cr, x + w * 0.35, y + s - w * 0.35);
	cairo_line_to(cr, x + s - w, y + w);
	cairo_stroke(cr);
	/* the head: along the top and down the right */
	cairo_move_to(cr, x + s * 0.3, y + w / 2);
	cairo_line_to(cr, x + s - w / 2, y + w / 2);
	cairo_line_to(cr, x + s - w / 2, y + s * 0.7);
	cairo_stroke(cr);
	cairo_restore(cr);
}

/* A status icon that is coming or going is drawn between these two: it grows
 * out of its own middle (cx, cy) as it fades in. `t` is 0 away, 1 there. */
static void status_pop(cairo_t *cr, double cx, double cy, float t) {
	double scale = 0.25 + 0.75 * t;
	cairo_save(cr);
	cairo_push_group(cr);
	cairo_translate(cr, cx, cy);
	cairo_scale(cr, scale, scale);
	cairo_translate(cr, -cx, -cy);
}

static void status_pop_end(cairo_t *cr, float t) {
	cairo_pop_group_to_source(cr);
	cairo_identity_matrix(cr);
	cairo_paint_with_alpha(cr, t > 1 ? 1 : t);
	cairo_restore(cr);
}

/* How many of the Wi-Fi glyph's three bands to light, or -1 with no link.
 * Asked of the driver when the status row is drawn anyway (the minute, a
 * power event, the action centre) and kept for a few seconds, as the row is
 * drawn in three places; nothing wakes up to ask. */
int wifi_bars(struct zt_server *server) {
	uint32_t now = now_ms();
	/* If ztoscorenetworkingd reported active bars, use it */
	if (server->wifi_read_ms && now - server->wifi_read_ms < 40000 && server->wifi_bars >= 0) {
		if (wifi_up()) {
			return server->wifi_bars;
		}
		server->wifi_bars = -1;	/* radio off or link gone: drop the cached count */
	}
	/* Without it or if ztoscorenetworkingd had -1: check sysfs carrier/operstate */
	if (wifi_up()) {
		if (server->wifi_bars < 0) {
			server->wifi_bars = 3;
		}
		server->wifi_read_ms = now ? now : 1;
		return server->wifi_bars;
	}
	server->wifi_read_ms = now ? now : 1;
	server->wifi_bars = -1;
	return server->wifi_bars;
}

/* Whether any supply other than the battery itself is connected. */
/* `test charging on|off` on the control pipe: the charging look without a
 * charger, for checking it on the screen (gone with the next start) */
bool test_charging;
bool on_charger(void) {
	if (test_charging) {
		return true;
	}
	bool charging = false;
	DIR *dir = opendir("/sys/class/power_supply");
	struct dirent *entry;
	while (dir && !charging && (entry = readdir(dir))) {
		char path[320], type[32] = "";
		if (entry->d_name[0] == '.') {
			continue;
		}
		snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", entry->d_name);
		FILE *f = fopen(path, "r");
		if (f) {
			if (!fgets(type, sizeof(type), f)) {
				type[0] = 0;
			}
			fclose(f);
		}
		if (strncmp(type, "Battery", 7) == 0) {
			continue;
		}
		snprintf(path, sizeof(path), "/sys/class/power_supply/%s/online", entry->d_name);
		f = fopen(path, "r");
		if (f) {
			charging = fgetc(f) == '1';
			fclose(f);
		}
	}
	if (dir) {
		closedir(dir);
	}
	return charging;
}

/*
 * The row of status glyphs, used by the status bar and as the top of the
 * action centre. With `details` a second line goes under it, the way the
 * action centre has it: the charge in per cent under the battery and the date
 * under the clock.
 */
/* The status bar's glyph groups, each turned about its own middle while the
 * screen is turned (status_bar_draw): their boxes in the status layer,
 * noted as draw_status draws its row (st_recording). */
static void st_cell_put(struct zt_server *server, int k, double x0, double y0, double x1, double y1) {
	if (!server->st_recording) {
		return;
	}
	server->st_cell[k].x0 = (float)(x0 - 1);	/* a point round it, for the edges' smoothing */
	server->st_cell[k].y0 = (float)(y0 - 1);
	server->st_cell[k].x1 = (float)(x1 + 1);
	server->st_cell[k].y1 = (float)(y1 + 1);
	server->st_cell[k].on = true;
}

static void status_row(struct zt_server *server, cairo_t *cr, bool details, bool live, bool themed,
		int lock_ink) {
	/* White ink on the lock screen (over the wallpaper/accent) and while a call
	 * rings; on the status bar, peek and shade it follows the shell theme.
	 * DotMatrix paints its own row, so themed is ignored under it. `lock_ink`
	 * (>= 0 only for the lock) overrides that white with ink chosen from the
	 * wallpaper's brightness: 1 bright -> black ink, 0 dark -> white ink. */
	bool theme = themed && !retro_on(server);
	double fgr = 1, fgg = 1, fgb = 1;	/* the row's ink */
	double hbr = 0, hbg = 0, hbb = 0;	/* the charger plug's halo, behind the ink */
	if (theme) {
		uint32_t fc = shell_fg_color(server), bc = shell_bg_color(server);
		fgr = ((fc >> 16) & 0xff) / 255.0; fgg = ((fc >> 8) & 0xff) / 255.0; fgb = (fc & 0xff) / 255.0;
		hbr = ((bc >> 16) & 0xff) / 255.0; hbg = ((bc >> 8) & 0xff) / 255.0; hbb = (bc & 0xff) / 255.0;
	} else if (lock_ink >= 0) {
		/* the lock over the wallpaper, not under the theme: bright wallpaper
		 * gets black ink on a white halo, a dark one the usual white on black */
		double ink = lock_ink == 1 ? 0.0 : 1.0;
		fgr = fgg = fgb = ink;
		hbr = hbg = hbb = 1.0 - ink;
	}
	cairo_set_source_rgb(cr, fgr, fgg, fgb);
	/* Sized against the screen, off photos of the real thing: the battery is
	 * about 6.8 % of the screen's width and 2.8 % of it high, and the clock's
	 * digits are as tall as the battery. */
	const double cell = round(server->width * 0.032 * 2) / 2;	/* battery cell height */
	const double right = server->width - 14;			/* Start's own side margin */
	const double base = (STATUS_H + cell) / 2;	/* the baseline everything stands on */
	double x = 14;
	const double arrow = cell * 0.4;
	/* the mobile network first: an aeroplane with the radio off, else the
	 * bars, and beside them what kind of data there is (4G, H+, H, 3G, E, G).
	 * Whichever of the two networks carries the data has a small arrow at its
	 * top; with Wi-Fi up that is the fan, and the bars stand alone. */
	if (server->cell_airplane) {
		draw_icon(cr, "airplane", x + cell * 0.8, base - cell * 0.55, cell * 1.5);
		st_cell_put(server, ST_SIGNAL, x + cell * 0.05, base - cell * 1.3, x + cell * 1.55, base + cell * 0.2);
		x += cell * 1.75 + 8;
	} else {
		bool there = server->cell_known && cell_registered(server);
		bool searching = cell_searching(server);
		draw_signal(cr, x, base, cell * 1.75, cell * 1.15, there ? bars_lit(server) : 0,
			searching ? server->signal_sweep % 5 : -1, fgr, fgg, fgb);
		if (searching) signal_sweep_kick(server);
		st_cell_put(server, ST_SIGNAL, x, base - cell * 1.15, x + cell * 1.75, base);	/* (its arrow is inside) */
		if (server->st_arrow_at == 1 && server->st_arrow > 0.001f) {
			status_pop(cr, x + arrow / 2, base - cell * 1.15 + arrow / 2, server->st_arrow);
			draw_data_arrow(cr, x, base - cell * 1.15, arrow, fgr, fgg, fgb);
			status_pop_end(cr, server->st_arrow);
		}
		x += cell * 1.75 + 5;
		double size = cell * 1.0;
		double tw = text_width(server->st_tech_text, FONT_SEMIBOLD, size);
		if (server->st_tech > 0.001f) {
			status_pop(cr, x + tw / 2, base - size * 0.5, server->st_tech);
			cairo_set_source_rgb(cr, fgr, fgg, fgb);
			draw_text(cr, server->st_tech_text, FONT_SEMIBOLD, size, x, base - size * 1.12, 0, 0, false);
			status_pop_end(cr, server->st_tech);
			st_cell_put(server, ST_TECH, x, base - size * 1.12, x + tw, base + size * 0.3);
		}
		/* what stands to the right of it moves over as it comes and goes */
		x += 3 + (tw + 3) * server->st_tech;
	}
	if (server->st_wifi > 0.001f) {
		double s = cell * 1.15;
		status_pop(cr, x + s / 2, base - s / 2, server->st_wifi);
		cairo_set_source_rgb(cr, fgr, fgg, fgb);
		draw_wifi(cr, x, base, s, server->st_wifi_bars, fgr, fgg, fgb);
		st_cell_put(server, ST_WIFI, x - s * 0.1, base - s * 1.1, x + s, base);	/* (and its arrow, out at the top left) */
		cairo_set_source_rgb(cr, fgr, fgg, fgb);
		if (server->st_arrow_at == 2 && server->st_arrow > 0.001f) {
			/* the fan's corner is its bottom right: its top left is free */
			/* and it stands a little out from that corner, clear of the
			 * outermost band */
			double as = s * 0.3, out = s * 0.1;
			status_pop(cr, x - out + as / 2, base - s - out + as / 2, server->st_arrow);
			draw_data_arrow(cr, x - out, base - s - out, as, fgr, fgg, fgb);
			status_pop_end(cr, server->st_arrow);
		}
		status_pop_end(cr, server->st_wifi);
		x += s + 8;
	}
	/* Bluetooth: white with a device connected, grey only on; it blinks
	 * (one second each) while sound streams to the device */
	if (server->bt_on && !(server->bt_streaming && server->bt_blink)) {
		double s = cell * 1.25;
		if (server->bt_name[0]) {
			cairo_set_source_rgb(cr, fgr, fgg, fgb);
		} else {
			cairo_set_source_rgb(cr, 0.6, 0.6, 0.6);
		}
		draw_icon(cr, "bluetooth", x + s * 0.35, base - s / 2, s);
		st_cell_put(server, ST_BT, x + s * 0.35 - s / 2, base - s, x + s * 0.35 + s / 2, base);
	}
	cairo_set_source_rgb(cr, fgr, fgg, fgb);

	char text[16], date[16];
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	strftime(text, sizeof(text), "%H:%M", &tm);
	strftime(date, sizeof(date), "%-d/%-m", &tm);
	double clock_size = cell * 1.3;		/* digits come out about as tall as the cell */
	PangoLayout *probe = pango_cairo_create_layout(cr);
	PangoFontDescription *probe_desc = pango_font_description_from_string(FONT_REGULAR);
	pango_font_description_set_absolute_size(probe_desc, clock_size * PANGO_SCALE);
	pango_layout_set_font_description(probe, probe_desc);
	pango_layout_set_text(probe, text, -1);
	int clock_px_w, clock_px_h;
	pango_layout_get_pixel_size(probe, &clock_px_w, &clock_px_h);
	int clock_baseline = pango_layout_get_baseline(probe) / PANGO_SCALE;
	pango_font_description_free(probe_desc);
	g_object_unref(probe);
	double clock_w = clock_px_w;

	int battery = read_battery();
	/* Windows Phone battery & charger: crisp outline (aspect ~ 1.95),
	 * terminal nub centered on the right, inner charge bar (warning red below 15%).
	 * When charging, the plug sits centered with pins rising above the top line
	 * and cord passing through the bottom line, with clean gaps cut in the outline. */
	double line = fmax(1.0, round(cell * 0.085));
	double gap = fmax(1.0, round(cell * 0.085));
	double bw = round(cell * 1.95);
	double nub_w = round(cell * 0.16);
	double nub_h = round(cell * 0.38);
	double bx = right - clock_w - cell * 0.9 - (bw + gap + nub_w);
	if (battery >= 0) {
		double cx = bx + bw / 2.0;
		double cy = base - cell / 2.0;
		/* its cell turns about the body's middle, where the plug is (the
		 * nub out on its right; while charging, the plug's pins and cord
		 * above and below) */
		double cell_hh = server->charging ?
			fmax(cell / 2.0, (2 * round(cell * 0.32) + round(cell * 0.58)) / 2.0 + 1.4) : cell / 2.0;
		st_cell_put(server, ST_BATTERY, cx - (bw / 2.0 + gap + nub_w), cy - cell_hh,
			cx + bw / 2.0 + gap + nub_w, cy + cell_hh);

		cairo_set_source_rgb(cr, fgr, fgg, fgb);
		/* Terminal nub on the right */
		cairo_rectangle(cr, bx + bw + gap, base - cell * 0.78, nub_w, cell * 0.56);
		cairo_fill(cr);

		/* Battery outline - solid unbroken continuous rectangle */
		cairo_set_line_width(cr, line);
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_SQUARE);
		cairo_rectangle(cr, bx + line / 2.0, base - cell + line / 2.0, bw - line, cell - line);
		cairo_stroke(cr);

		/* The charge: Windows Phone warning red below 15%, solid white otherwise */
		double inset = line + gap;
		double max_fill_w = bw - 2 * inset;
		double fill_w = max_fill_w * battery / 100.0;
		if (battery <= 15)
			cairo_set_source_rgb(cr, 0.898, 0.078, 0.0);
		else
			cairo_set_source_rgb(cr, fgr, fgg, fgb);
		if (fill_w > 0) {
			cairo_rectangle(cr, bx + inset, base - cell + inset, fill_w, cell - 2 * inset);
			cairo_fill(cr);
		}

		if (server->charging) {
			server->battery_full = battery >= 100;
			double pw = round(cell * 0.58);
			double body_h = round(cell * 0.58);
			double cw = round(cell * 0.18);
			if (cw < 2.0) cw = 2.0;
			double prong_w = round(cell * 0.13);
			double prong_gap = round(cell * 0.18);
			double prong_h = round(cell * 0.32);
			double cord_h = round(cell * 0.32);
			/* the halo round the plug, which cuts it out of the outline: as
			 * wide as the outline's own line, so the plug's edge is no heavier
			 * than the battery's (it was 1.4, 5.6 device pixels at scale 4
			 * against the outline's 4) */
			double halo = line;

			double total_plug_h = prong_h + body_h + cord_h;
			int pw_i = (int)ceil(pw) + 12;
			int ph_i = (int)ceil(total_plug_h) + 12;
			server->plug_x = (float)(cx - pw_i / 2.0);
			server->plug_y = (float)(cy - ph_i / 2.0);

			if (live) {
				cairo_t *pc;
				struct zt_buffer *pb = zt_buffer_create(server, pw_i, ph_i, &pc);
				cairo_set_operator(pc, CAIRO_OPERATOR_CLEAR);
				cairo_paint(pc);
				cairo_set_operator(pc, CAIRO_OPERATOR_OVER);

				double pcx = pw_i / 2.0;
				double pcy = ph_i / 2.0;
				double py_body_top = pcy - body_h / 2.0;
				double py_prongs_top = py_body_top - prong_h;
				double py_cord_top = py_body_top + body_h;

				/* 1. Black silhouette */
				cairo_set_source_rgb(pc, hbr, hbg, hbb);
				cairo_rectangle(pc, pcx - prong_gap / 2.0 - prong_w - halo, py_prongs_top - halo, prong_w + 2 * halo, prong_h + halo);
				cairo_rectangle(pc, pcx + prong_gap / 2.0 - halo, py_prongs_top - halo, prong_w + 2 * halo, prong_h + halo);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - pw / 2.0 - halo, py_body_top - halo, pw + 2 * halo, body_h + 2 * halo);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - cw / 2.0 - halo, py_cord_top, cw + 2 * halo, cord_h + halo);
				cairo_fill(pc);

				/* 2. White boxy plug */
				cairo_set_source_rgb(pc, fgr, fgg, fgb);
				cairo_rectangle(pc, pcx - prong_gap / 2.0 - prong_w, py_prongs_top, prong_w, prong_h);
				cairo_rectangle(pc, pcx + prong_gap / 2.0, py_prongs_top, prong_w, prong_h);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - pw / 2.0, py_body_top, pw, body_h);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - cw / 2.0, py_cord_top, cw, cord_h);
				cairo_fill(pc);

				zt_buffer_show(server, &server->plug_layer, pb, pc, pw_i, ph_i);

				/* The same plug for the lock screen, forced white-on-black so it
				 * reads over the wallpaper whatever the theme is: the layer above
				 * follows the theme and would be a dark, invisible plug in light.
				 * (In dark the status-bar plug is already white, so this matches
				 * what the lock showed before.) In light it takes the lock row's
				 * own ink, chosen from the wallpaper (lock_status_ink), so it
				 * turns dark on a bright wallpaper with the other lock icons. */
				double plug_ink = shell_light(server) && server->lock_status_ink == 1 ? 0.0 : 1.0;
				struct zt_buffer *lb = zt_buffer_create(server, pw_i, ph_i, &pc);
				cairo_set_operator(pc, CAIRO_OPERATOR_CLEAR);
				cairo_paint(pc);
				cairo_set_operator(pc, CAIRO_OPERATOR_OVER);
				/* 1. Black silhouette */
				cairo_set_source_rgb(pc, 1.0 - plug_ink, 1.0 - plug_ink, 1.0 - plug_ink);
				cairo_rectangle(pc, pcx - prong_gap / 2.0 - prong_w - halo, py_prongs_top - halo, prong_w + 2 * halo, prong_h + halo);
				cairo_rectangle(pc, pcx + prong_gap / 2.0 - halo, py_prongs_top - halo, prong_w + 2 * halo, prong_h + halo);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - pw / 2.0 - halo, py_body_top - halo, pw + 2 * halo, body_h + 2 * halo);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - cw / 2.0 - halo, py_cord_top, cw + 2 * halo, cord_h + halo);
				cairo_fill(pc);
				/* 2. White boxy plug */
				cairo_set_source_rgb(pc, plug_ink, plug_ink, plug_ink);
				cairo_rectangle(pc, pcx - prong_gap / 2.0 - prong_w, py_prongs_top, prong_w, prong_h);
				cairo_rectangle(pc, pcx + prong_gap / 2.0, py_prongs_top, prong_w, prong_h);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - pw / 2.0, py_body_top, pw, body_h);
				cairo_fill(pc);
				cairo_rectangle(pc, pcx - cw / 2.0, py_cord_top, cw, cord_h);
				cairo_fill(pc);
				zt_buffer_show(server, &server->lock_plug_layer, lb, pc, pw_i, ph_i);
			} else if (server->battery_full) {
				/* while charging it blinks: drawn over this row as plug_layer
				 * (plug_over), not baked into a picture redrawn once a minute */
				double py_body_top = cy - body_h / 2.0;
				double py_prongs_top = py_body_top - prong_h;
				double py_cord_top = py_body_top + body_h;

				cairo_set_source_rgb(cr, hbr, hbg, hbb);
				cairo_rectangle(cr, cx - prong_gap / 2.0 - prong_w - halo, py_prongs_top - halo, prong_w + 2 * halo, prong_h + halo);
				cairo_rectangle(cr, cx + prong_gap / 2.0 - halo, py_prongs_top - halo, prong_w + 2 * halo, prong_h + halo);
				cairo_fill(cr);
				cairo_rectangle(cr, cx - pw / 2.0 - halo, py_body_top - halo, pw + 2 * halo, body_h + 2 * halo);
				cairo_fill(cr);
				cairo_rectangle(cr, cx - cw / 2.0 - halo, py_cord_top, cw + 2 * halo, cord_h + halo);
				cairo_fill(cr);

				cairo_set_source_rgb(cr, fgr, fgg, fgb);
				cairo_rectangle(cr, cx - prong_gap / 2.0 - prong_w, py_prongs_top, prong_w, prong_h);
				cairo_rectangle(cr, cx + prong_gap / 2.0, py_prongs_top, prong_w, prong_h);
				cairo_fill(cr);
				cairo_rectangle(cr, cx - pw / 2.0, py_body_top, pw, body_h);
				cairo_fill(cr);
				cairo_rectangle(cr, cx - cw / 2.0, py_cord_top, cw, cord_h);
				cairo_fill(cr);
			}
			cairo_set_source_rgb(cr, fgr, fgg, fgb);
		}
	}
	/* the digits stand on the same baseline as the glyphs */
	draw_text(cr, text, FONT_REGULAR, clock_size, right - clock_w, base - clock_baseline,
		0, 0, false);
	st_cell_put(server, ST_CLOCK, right - clock_w, base - clock_baseline, right,
		base - clock_baseline + clock_px_h);

	if (details) {
		double y = base + 5, size = cell * 1.05;
		cairo_set_source_rgb(cr, fgr, fgg, fgb);
		draw_text(cr, date, FONT_REGULAR, size, right - clock_w, y, 0, 0, false);
		if (battery >= 0) {
			char percent[16];
			snprintf(percent, sizeof(percent), "%d%%", battery);
			draw_text(cr, percent, FONT_REGULAR, size, bx, y, 0, 0, false);
		}
		/* the SIM, by its network's name */
		const char *sim = server->cell_airplane ? "airplane mode" :
			!server->cell_known ? "No service" :
			strcmp(server->cell_sim, "ready") != 0 ? "No SIM" :
			server->cell_operator[0] ? server->cell_operator :
			strcmp(server->cell_reg, "searching") == 0 ? "Searching..." : "No service";
		draw_text(cr, sim, FONT_REGULAR, size, 14, y, 0, 0, false);
	}
}

/* What the status row should be showing, set against what it shows: an icon
 * whose turn has come or gone is started on its way. The first time, nothing
 * moves; everything is simply there. */
static void status_want(struct zt_server *server) {
	int bars = wifi_bars(server);
	bool wifi = bars >= 0;
	bool cell = !server->cell_airplane && server->cell_known && cell_registered(server);
	/* with Wi-Fi up the data goes over it: the bars stand alone */
	bool tech = cell && !wifi && server->cell_tech[0];
	/* the arrow: on the network in use, while something is going over it */
	int arrow = !server->net_active ? 0 : wifi ? 2 : cell && server->cell_data ? 1 : 0;
	if (wifi) {
		server->st_wifi_bars = bars;
	}
	if (tech) {
		snprintf(server->st_tech_text, sizeof(server->st_tech_text), "%s", server->cell_tech);
	}
	if (!server->st_ready) {
		server->st_ready = true;
		server->st_wifi_on = wifi;
		server->st_tech_on = tech;
		server->st_arrow_at = arrow;
		server->st_wifi = wifi;
		server->st_tech = tech;
		server->st_arrow = arrow != 0;
		return;
	}
	/* The icons come and go at once, with no fade: each step of a fade was
	 * the whole row painted again (5-11 ms on the little cores, more with
	 * WhatsApp's UI open, whose traffic brings the data arrow and takes it
	 * away all the time), a missed vblank each (2026-11-21, round 6). One
	 * paint per change, after any motion. */
	if (wifi != server->st_wifi_on) {
		server->st_wifi_on = wifi;
		snap(server, &server->st_wifi, wifi ? 1.0f : 0.0f);
	}
	if (tech != server->st_tech_on) {
		server->st_tech_on = tech;
		/* it waits for the fan to have gone, and is gone before the fan comes */
		snap(server, &server->st_tech, tech ? 1.0f : 0.0f);
	}
	if (arrow != server->st_arrow_at) {
		if (server->st_arrow_at == 0 || server->st_arrow < 0.01f) {
			/* it is not to be seen: it can change places, and come */
			server->st_arrow_at = arrow;
			snap(server, &server->st_arrow, 0.0f);
			if (arrow) {
				snap(server, &server->st_arrow, 1.0f);
			}
		} else if (anim_target(server, &server->st_arrow) != 0.0f) {
			snap(server, &server->st_arrow, 0.0f);
		}
	}
}

/* Whether the status row is not yet as it should be drawn. */
bool status_moving(struct zt_server *server) {
	int want = !server->net_active ? 0 : wifi_bars(server) >= 0 ? 2 : !server->cell_airplane &&
		server->cell_known && cell_registered(server) && server->cell_data ? 1 : 0;
	return server->st_ready && (server->st_wifi != server->st_drawn[0] ||
		server->st_tech != server->st_drawn[1] || server->st_arrow != server->st_drawn[2] ||

		want != server->st_arrow_at);
}

/* The clock for a turned screen: hours over minutes, upright for the viewer,
 * so that it fits across the 28-point bar when it is turned (the one-line
 * clock is some 36 points long). Made again only when the minute or the ink
 * changes. */
static void status_clock2_bake(struct zt_server *server) {
	char hh[8], mm[8], key[24];
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	strftime(hh, sizeof(hh), "%H", &tm);
	strftime(mm, sizeof(mm), "%M", &tm);
	uint32_t ink = shell_fg_color(server);
	snprintf(key, sizeof(key), "%s%s/%06x", hh, mm, ink & 0xffffff);
	if (server->status_clock2.tex && !strcmp(key, server->st_clock2_key)) {
		return;
	}
	snprintf(server->st_clock2_key, sizeof(server->st_clock2_key), "%s", key);
	const double cell = round(server->width * 0.032 * 2) / 2;
	double size = cell * 1.05, w = round(size * 1.7), h = round(size * 2.4);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
	set_rgb(cr, ink);
	draw_text(cr, hh, FONT_REGULAR, size, 0, 0, w, h / 2, true);
	draw_text(cr, mm, FONT_REGULAR, size, 0, h / 2, w, h / 2, true);
	zt_buffer_show(server, &server->status_clock2, buffer, cr, w, h);
}

// moved to zt_applist.h

/* Start or the list moving (a finger on it, gliding, the two changing
 * places): what is drawn on every frame then has to fit one vblank */
bool shell_in_motion(struct zt_server *server) {
	if (server->moving || server->page_moving || animating(server, &server->page) ||
			scroll_held(server, false) || scroll_held(server, true) ||
			(int32_t)(server->drag_until - now_ms()) > 0) {
		return true;
	}
	/* and anything else animating (the cover-flow after a turn, the bars'
	 * fade, a tile's flip...) but the status row's own icons, whose fades
	 * are what this holds back: their repaints (4-12 ms) after a turn were
	 * half of the turn's missed vblanks (2026-11-21) */
	for (int i = 0; i < MAX_ANIMS; i++) {
		const struct zt_anim *a = &server->anims[i];
		if (a->active && a->value != &server->st_wifi && a->value != &server->st_tech &&
				a->value != &server->st_arrow && a->value != &server->st_plug &&
				a->value != &server->peek) {
			return true;
		}
	}
	return false;
}

void draw_status(struct zt_server *server);
uint64_t shade_panel_sig(struct zt_server *server);
int shade_later_fired(void *data);
// moved to zt_notifications.h
int status_idle(void *data) {
	struct zt_server *server = data;
	if (server->st_pending && (shell_in_motion(server) || server->moving || server->rot_phase != ROT_IDLE ||
			shade_pulling(server))) {
		wl_event_source_timer_update(server->st_idle, 150);	/* (still settling: later) */
		return 0;
	}
	wl_event_source_remove(server->st_idle);
	server->st_idle = NULL;
	if (server->st_pending) {
		draw_status(server);
		damage(server);
	}
	return 0;
}

void draw_status(struct zt_server *server) {
	server->status_gen++;
	if (((shell_in_motion(server) || shade_pulling(server)) && server->rot_phase == ROT_IDLE) ||
			server->rot_phase == ROT_TURN) {
		/* (and while the action centre is pulled: the row and the panel's
		 * row over it, painted mid-pull, were a 33 ms frame, round 10) */
		/* The whole row painted and uploaded is 2-10 ms on the little cores:
		 * its timers (the network's arrows, Bluetooth, the battery, the
		 * modem) fired mid-swipe and that frame missed its vblank. Drawn
		 * once things are still (render_frame); a turn's own redraw
		 * (rot_relayout) is not held. */
		server->st_pending = true;
		return;
	}
	server->st_pending = false;
	status_want(server);
	server->st_drawn[0] = server->st_wifi;
	server->st_drawn[1] = server->st_tech;
	server->st_drawn[2] = server->st_arrow;
	server->st_drawn[3] = server->st_plug;
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, STATUS_H, &cr);
	/* Metro's row is drawn on nothing: its background, the theme's, is put
	 * under it as the frame is drawn (bar_back), opaque over an app and
	 * frosted over Start and the list */
	/* (the call's look from the frame its window is in front, as its backdrop) */
	server->status_clear = !call_front(server) && !retro_on(server);
	bool call_frosted = call_backdrop_on(server);
	if (call_front(server) && !call_frosted) {
		/* a call rings over the lock: dimmed; in light the theme's background,
		 * under the row's dark ink */
		if (shell_light(server)) {
			set_rgb(cr, shell_bg_color(server));
		} else {
			cairo_set_source_rgb(cr, 0.10, 0.10, 0.10);
		}
		cairo_paint(cr);
	} else if (retro_on(server)) {
		cairo_set_source_rgb(cr, 0, 0, 0);		/* DotMatrix repaints the whole strip */
		cairo_paint(cr);
	}
	if (retro_on(server)) {
		retro_paint_status(server, cr);	/* the DotMatrix style's row */
		signal_sweep_kick(server);
	} else {
		/* (its glyphs' boxes noted, for turning each in place) */
		for (int k = 0; k < ST_CELLS; k++) {
			server->st_cell[k].on = false;
		}
		server->st_recording = true;
		/* over the call's dark frost: white, as on the lock */
		status_row(server, cr, false, true, !call_frosted, -1);
		server->st_recording = false;
	}
	zt_buffer_show(server, &server->status_layer, buffer, cr, server->width, STATUS_H);
	if (!retro_on(server) && (server->orient != 0 || server->rot_phase != ROT_IDLE)) {
		status_clock2_bake(server);	/* turned: the clock as two lines */
	}
	bool in_shade = server->shade_open || server->shade_h > 0.1f;
	if (server->peek > 0.001f || in_shade) {
		/* held down: the same row with its second line. The action centre's
		 * top is the same thing: while an icon moves, it is drawn from here,
		 * not by drawing the whole panel again every frame */
		/* (the same row the panel's would be: kept over it, if it was) */
		server->shade_row = in_shade || (server->shade_row && !retro_on(server));
		server->peek_sig = shade_panel_sig(server);
		buffer = zt_buffer_create(server, server->width, PEEK_H, &cr);
		if (retro_on(server)) {
			cairo_set_source_rgb(cr, 0, 0, 0);
		} else {
			set_rgb(cr, shell_bg_color(server));		/* peek follows the theme */
		}
		cairo_paint(cr);
		status_row(server, cr, true, false, true, -1);
		zt_buffer_show(server, &server->peek_layer, buffer, cr, server->width, PEEK_H);
	}
	if (!in_shade && server->shade_layer.tex && !retro_on(server) && server->shade_sig != shade_panel_sig(server) &&
			(!server->shade_row || server->peek_sig != shade_panel_sig(server))) {
		/* the action centre's row painted again too, a while after, while
		 * it is shut and nothing is touched (shade_later_fired): painted at
		 * the pull, its first frame took 25 ms (round 10, 2026-11-22) */
		server->shade_row_only = true;
		if (!server->shade_later) {
			server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
		}
		if (server->shade_later) wl_event_source_timer_update(server->shade_later, 600);
	}
}

int signal_sweep_fired(void *data) {
	struct zt_server *server = data;
	server->signal_sweep_armed = false;
	if (server->screen_on && cell_searching(server)) {
		server->signal_sweep = (server->signal_sweep + 1) % 20;	/* a multiple of 5 and of 4 */
		draw_status(server);
	} else {
		server->signal_sweep = 0;
	}
	return 0;
}

void draw_lock(struct zt_server *server);
void lock_status_redraw(struct zt_server *server);

int bars_step_fired(void *data) {
	struct zt_server *server = data;
	server->bars_step_armed = false;
	int want = server->cell_known && cell_registered(server) ? server->cell_bars : 0;
	if (server->bars_shown < want) server->bars_shown++;
	else if (server->bars_shown > want) server->bars_shown--;
	if (server->screen_on) {
		draw_status(server);	/* arms the next step if it has not arrived */
		if (server->locked) lock_status_redraw(server);
	}
	return 0;
}

/* The status bar held: it comes down just far enough for the SIM's name, the
 * battery's per cent and the date, and goes back by itself. */
void peek_show(struct zt_server *server, bool show) {
	if (show) {
		server->peek = fmaxf(server->peek, 0.002f);
		modem_read(server);
		draw_status(server);
		animate(server, &server->peek, 1.0f, 180, 0, false);
		wl_event_source_timer_update(server->peek_timer, 0);
	} else {
		animate(server, &server->peek, 0.0f, 220, 0, false);
	}
}

int peek_timed_out(void *data) {
	peek_show(data, false);
	return 0;
}

/*
 * The lock screen: the status row, and low on the left the time large and
 * light with the day and the date under it. It is pushed up off the screen
 * to unlock.
 */
/* The charging plug, blinking, over a row drawn at oy that has it left
 * out (the lock screen's, the action centre's): the same layer and the
 * same once-a-second toggle as the status bar's. With `lock` the white-on-black
 * plug is used instead of the themed one, so it shows over the wallpaper. */
void plug_over(struct zt_server *server, float oy, bool lock) {
	if (retro_on(server)) {
		return;		/* the DotMatrix rows show charging in their own battery */
	}
	struct zt_layer *plug = lock ? &server->lock_plug_layer : &server->plug_layer;
	if (server->charging && !server->battery_full && plug->tex &&
	    server->st_plug > 0.5f) {
		layer_draw(server, plug, server->plug_x, server->plug_y + oy, 1.0f);
	}
}

/* The apps with notifications waiting, newest first, and how many each has:
 * the lock screen's row of marks. Returns how many apps (at most cap). */
static int note_apps(struct zt_server *server, const char **names, int *counts, int cap) {
	int n = 0;
	for (int i = 0; i < server->n_notes; i++) {
		const char *app = server->notes[i].app[0] ? server->notes[i].app : "System";
		int k = 0;
		while (k < n && strcmp(names[k], app) != 0) k++;
		if (k < n) {
			counts[k]++;
		} else if (n < cap) {
			names[n] = app;
			counts[n++] = 1;
		}
	}
	return n;
}

/* the Metro lock screen's glyph for an app, by what kind of app it is;
 * NULL: none fits (its initial is drawn instead) */
static const char *note_glyph(const char *app) {
	static const struct { const char *word, *icon; } KINDS[] = {
		{ "whatsapp", "message" }, { "message", "message" }, { "chat", "message" }, { "sms", "message" },
		{ "telegram", "message" }, { "signal", "message" }, { "phone", "phone" }, { "call", "phone" },
		{ "mail", "mail" }, { "music", "music" }, { "calendar", "calendar" }, { "alarm", "calendar" },
		{ "camera", "camera" }, { "photo", "photo" }, { "gallery", "photo" }, { "store", "store" },
		{ "browser", "globe" }, { "web", "globe" }, { "people", "people" }, { "contact", "people" },
		{ "map", "map" }, { "terminal", "terminal" }, { "setting", "gear" }, { "system", "gear" },
	};
	for (size_t i = 0; i < sizeof(KINDS) / sizeof(KINDS[0]); i++) {
		if (strcasestr(app, KINDS[i].word)) return KINDS[i].icon;
	}
	return NULL;
}

/* The two-shard ztMETRO mark (assets/logo/ztmetro-logo.svg, viewBox
 * 73.65 x 68.49), filled in the current source colour, centred on (cx,cy) and
 * s points wide. The same polygons the nav bar's centre and the unlock splash
 * draw; no SVG is parsed at draw time. */
static void draw_ztos_logo(cairo_t *cr, double cx, double cy, double s) {
	cairo_save(cr);
	cairo_translate(cr, cx - s / 2.0, cy - (68.49 * s / 73.65) / 2.0);
	cairo_scale(cr, s / 73.65, s / 73.65);
	cairo_move_to(cr, 46.47, 10.87); cairo_line_to(cr, 0, 18.23); cairo_line_to(cr, 0, 65.35); cairo_close_path(cr); cairo_fill(cr);
	cairo_move_to(cr, 73.65, 68.49); cairo_line_to(cr, 23.23, 61.63); cairo_line_to(cr, 73.64, 0); cairo_close_path(cr); cairo_fill(cr);
	cairo_restore(cr);
}

/* A notification from ztOS itself, not a Waydroid or desktop app: it brings no
 * icon of its own and its name is the shell's. These show the ztMETRO mark in
 * place of a generic glyph or an initial. `who` is what the sender said (empty
 * for the shell's own notes); a real sender id means an app, so not ztOS. */
static bool note_is_ztos(const char *app, const char *who) {
	if (who && who[0] && strcasecmp(who, "ztos") != 0 &&
			strcasecmp(who, "system") != 0 && strcasecmp(who, "ztmetro") != 0) {
		return false;
	}
	return app[0] == 0 || strcasecmp(app, "System") == 0 ||
		strncasecmp(app, "ztOS", 4) == 0 || strncasecmp(app, "ztMETRO", 7) == 0;
}

/* A glyph that says nothing about the app: the initial or a kind is better. */
static bool note_key_usable(struct zt_server *server, const char *key) {
	return key[0] && strcmp(key, "-") != 0 && strcmp(key, "applications-other") != 0 &&
		glyph_get(server, key);
}

/* The glyph ztapps made for a notification's app, or NULL. `who` is what the
 * sender said: "waydroid.<package>" from Android, a desktop entry's id, an
 * icon's name or file, or nothing; then the app's name is all there is. Looked
 * for at each drawing, as the app list can come after the notification. */
const char *note_key(struct zt_server *server, const char *app, const char *who) {
	char id[96];
	const char *base = strrchr(who, '/');
	snprintf(id, sizeof(id), "%s", base ? base + 1 : who);
	size_t len = strlen(id);
	if (len > 8 && strcmp(id + len - 8, ".desktop") == 0) {
		id[len - 8] = 0;
	}
	const char *package = strncmp(id, "waydroid.", 9) == 0 ? id + 9 : id;
	if (package[0]) {
		char launch[120];
		snprintf(launch, sizeof(launch), " launch %s ", package);
		for (int i = 0; i < server->n_items; i++) {
			const struct app_item *it = &server->items[i];
			if (it->header || !note_key_usable(server, it->key)) {
				continue;
			}
			const char *file = strrchr(it->desktop_path, '/');
			file = file ? file + 1 : it->desktop_path;
			size_t n = strlen(package);
			if (strstr(it->command, launch) ||
					(strncasecmp(file, package, n) == 0 && strcmp(file + n, ".desktop") == 0)) {
				return it->key;
			}
		}
		/* not in the app list (Waydroid's own launchers are kept out of it);
		 * ztapps still makes their glyphs, by the icon file's name */
		static char key[128];
		static const char *const FORMS[] = { "%s.png", "ztos-android-%s.png", "ztos-android-%s", "%s" };
		for (size_t i = 0; i < sizeof(FORMS) / sizeof(FORMS[0]); i++) {
			snprintf(key, sizeof(key), FORMS[i], package);
			if (note_key_usable(server, key)) {
				return key;
			}
		}
	}
	/* by name: its own first, then the one the phone runs in Waydroid */
	static const char SUFFIX[] = " (Waydroid)";
	for (int pass = 0; pass < 2 && app[0]; pass++) {
		for (int i = 0; i < server->n_items; i++) {
			const struct app_item *it = &server->items[i];
			if (it->header || !note_key_usable(server, it->key)) {
				continue;
			}
			size_t n = strlen(app);
			if (pass == 0 ? strcasecmp(it->name, app) == 0 :
					strncasecmp(it->name, app, n) == 0 && strcmp(it->name + n, SUFFIX) == 0) {
				return it->key;
			}
		}
	}
	return NULL;
}

/* What the sender said of the newest notification of the app called `app`. */
static const char *note_who(struct zt_server *server, const char *app) {
	for (int i = 0; i < server->n_notes; i++) {
		if (strcmp(server->notes[i].app[0] ? server->notes[i].app : "System", app) == 0) {
			return server->notes[i].who;
		}
	}
	return "";
}

/* The DotMatrix style's lock screen: dots on black, the clock in the middle
 * with the status icons over it and the waiting apps under the date. */
static void retro_paint_lock(struct zt_server *server, cairo_t *cr) {
	struct dm_screen field;
	uint8_t *buf;
	if (!retro_strip(server, server->height, &field, &buf)) {
		return;
	}
	retro_feed(server);
	const char *names[DM_LOCK_APPS];
	int counts[DM_LOCK_APPS];
	int n = note_apps(server, names, counts, DM_LOCK_APPS);
	struct dm_lock_app apps[DM_LOCK_APPS];
	for (int i = 0; i < n; i++) {
		apps[i].name = names[i];
		apps[i].count = counts[i];
	}
	struct dm_grid g;
	dm_grid_init(&g, &field, buf);
	struct dm_config cfg;
	dm_launcher_get_config(server->dm, &cfg);
	dm_chrome_lock(&g, &server->dm_st, wall_ms(), cfg.h24, apps, n);
	dm_cairo_paint(cr, &g, server->dm_palette, server->dm_amoled ? 0 : 0.09f, 0.7f);
	free(buf);
	dm_screen_finish(&field);
}

/* The Metro lock's clock block (time, day, date) is drawn low on the screen,
 * where Windows Phone has it. With notifications waiting it is raised by
 * LOCK_LIFT, so the row of marks under the date clears the bottom edge by the
 * nav bar's height and a little over: the row ends 43 points under the date
 * at rest, and NAV_H + 16 is the room wanted below it. */
#define LOCK_CLOCK_H 220.0
#define LOCK_NOTE_H 80.0

/* Shared Metro Now Playing card (Prev / Play-Pause / Next) used by both
 * Action Center and Lock Screen. */
static void draw_media_card(struct zt_server *server, cairo_t *cr, double x, double y,
		double w, double h, bool glass) {
	bool light = !glass && shell_light(server);
	double bg = glass ? 0.08 : (light ? 0.94 : 0.14);
	double ink = light ? 0.0 : 1.0;
	double grey = light ? 0.38 : 0.68;
	if (glass) {
		cairo_set_source_rgba(cr, bg, bg, bg, 0.72);
	} else {
		cairo_set_source_rgb(cr, bg, bg, bg);
	}
	cairo_rectangle(cr, x, y, w, h);
	cairo_fill(cr);
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, x, y, 4.0, h);
	cairo_fill(cr);

	double bw = 44.0, bx = x + w - 8.0 - 3.0 * bw, cy = y + h / 2.0;
	double tw = bx - (x + 14.0) - 8.0;
	if (tw < 40.0) tw = 40.0;
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_text(cr, server->media_title[0] ? server->media_title : "Now Playing",
		FONT_SEMIBOLD, 14.5, x + 14.0, y + 11.0, tw, 0, false);
	cairo_set_source_rgb(cr, grey, grey, grey);
	draw_text(cr, server->media_artist[0] ? server->media_artist : "Media",
		FONT_REGULAR, 12.5, x + 14.0, y + 34.0, tw, 0, false);

	cairo_set_source_rgb(cr, ink, ink, ink);
	for (int k = 0; k < 3; k++) {
		double cx = bx + bw * k + bw / 2.0;
		if (k == 1 && server->media_playing) {
			cairo_rectangle(cr, cx - 7, cy - 9, 5, 18);
			cairo_rectangle(cr, cx + 2, cy - 9, 5, 18);
		} else if (k == 1) {
			cairo_move_to(cr, cx - 6, cy - 10);
			cairo_line_to(cr, cx + 9, cy);
			cairo_line_to(cr, cx - 6, cy + 10);
			cairo_close_path(cr);
		} else {
			double d = k == 0 ? -1.0 : 1.0;
			for (int j = 0; j < 2; j++) {
				double x0 = cx - d * 9 + d * j * 8;
				cairo_move_to(cr, x0, cy - 7);
				cairo_line_to(cr, x0 + d * 8, cy);
				cairo_line_to(cr, x0, cy + 7);
				cairo_close_path(cr);
			}
			cairo_rectangle(cr, cx + d * 8 - 1, cy - 7, 2, 14);
		}
		cairo_fill(cr);
	}
}

static void draw_lock_clock(struct zt_server *server) {
	double y0 = LOCK_CLOCK_Y(server);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, LOCK_CLOCK_H, &cr);
	cairo_translate(cr, 0, -y0);	/* drawn in screen coordinates, at rest (low) */
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	char line[64];
	cairo_set_source_rgb(cr, 1, 1, 1);
	strftime(line, sizeof(line), "%H:%M", &tm);
	draw_text(cr, line, FONT_LIGHT, 92, 16, server->height - 268, 0, 0, false);
	strftime(line, sizeof(line), "%A", &tm);
	draw_text(cr, line, FONT_SEMILIGHT, 30, 20, server->height - 156, 0, 0, false);
	strftime(line, sizeof(line), "%B %-d", &tm);
	draw_text(cr, line, FONT_SEMILIGHT, 30, 20, server->height - 120, 0, 0, false);
	zt_buffer_show(server, &server->lock_clock_layer, buffer, cr, server->width, LOCK_CLOCK_H);
}

/* The row of each app's glyph (or initial) with its count, as Windows Phone's,
 * at its place under the raised date. With no notifications the last row
 * stays as it was, to fade out. */
static void draw_lock_notes(struct zt_server *server) {
	const char *names[5];
	int counts[5];
	int n = note_apps(server, names, counts, 5);
	if (n == 0 && server->lock_note_layer.tex) {
		return;
	}
	double y0 = LOCK_NOTE_Y(server);
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, LOCK_NOTE_H, &cr);
	cairo_translate(cr, 0, -y0);
	char line[64];
	double x = 22, cy = server->height - 120 - LOCK_LIFT + 30 + 34;
	for (int i = 0; i < n; i++) {
		const char *key = note_key(server, names[i], note_who(server, names[i]));
		const char *glyph = note_glyph(names[i]);
		cairo_set_source_rgb(cr, 1, 1, 1);
		if (key) {
			char icon[80];
			snprintf(icon, sizeof(icon), "@%s", key);
			draw_glyph(server, cr, icon, NULL, x + 13, cy, 26);
		} else if (note_is_ztos(names[i], note_who(server, names[i]))) {
			draw_ztos_logo(cr, x + 13, cy, 24);
		} else if (glyph) {
			draw_icon(cr, glyph, x + 13, cy, 26);
		} else {
			char initial[2] = { (char)toupper((unsigned char)names[i][0]), 0 };
			cairo_set_line_width(cr, 1.5);
			cairo_rectangle(cr, x + 1, cy - 12, 24, 24);
			cairo_stroke(cr);
			draw_text(cr, initial, FONT_SEMIBOLD, 15, x + 1, cy - 12, 24, 24, true);
		}
		snprintf(line, sizeof(line), "%d", counts[i]);
		draw_text(cr, line, FONT_SEMILIGHT, 22, x + 32, cy - 15, 0, 0, false);
		x += 32 + text_width(line, FONT_SEMILIGHT, 22) + 22;
	}
	zt_buffer_show(server, &server->lock_note_layer, buffer, cr, server->width, LOCK_NOTE_H);
}

// moved to zt_notifications.h

void draw_lock_media(struct zt_server *server) {
	if (server->width == 0 || g_dump_dir) {
		return;
	}
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, LOCK_MEDIA_H, &cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgba(cr, 0, 0, 0, 0);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
	if (server->media) {
		draw_media_card(server, cr, 12.0, 0.0, server->width - 24.0, LOCK_MEDIA_H, true);
	}
	zt_buffer_show(server, &server->lock_media_layer, buffer, cr, server->width, LOCK_MEDIA_H);
}

/* Raise the clock block (and show the row) while any notification waits, and
 * lower it again with the last gone: eased out over 300 ms when the lock
 * screen is in view and `animated`, else at once. */
static void lock_lift_sync(struct zt_server *server, bool animated) {
	const char *names[5];
	int counts[5];
	float to = note_apps(server, names, counts, 5) > 0 ? 1.0f : 0.0f;
	if (anim_target(server, &server->lock_lift) == to) {
		return;
	}
	if (animated && server->screen_on && server->locked && server->lock_y > -1.0f) {
		animate_wplog(server, &server->lock_lift, to, 300, 0, 8.0f);
	} else {
		server->lock_lift = to;
		if (animating(server, &server->lock_lift)) {
			animate(server, &server->lock_lift, to, 1, 0, true);
		}
	}
}

/* The notifications changed (one arrived, or they were cleared). */
void lock_notes_changed(struct zt_server *server) {
	if (server->width == 0 || retro_on(server) || !server->lock_layer.tex) {
		return;
	}
	draw_lock_notes(server);
	lock_lift_sync(server, true);
	damage(server);
}

/* the Metro lock's status row, in the ink the wallpaper chose */
static void draw_lock_status(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, STATUS_H, &cr);
	status_row(server, cr, false, false, false, server->lock_status_ink);
	zt_buffer_show(server, &server->lock_status_layer, buffer, cr, server->width, STATUS_H);
}

/* the lock's status row changed: under DotMatrix the lock is one picture */
void lock_status_redraw(struct zt_server *server) {
	if (retro_on(server)) {
		draw_lock(server);
	} else {
		draw_lock_status(server);
	}
}

void draw_lock(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, server->height, &cr);
	if (retro_on(server)) {
		cairo_set_source_rgb(cr, 0, 0, 0);
		cairo_paint(cr);
		retro_paint_lock(server, cr);
		zt_buffer_show(server, &server->lock_layer, buffer, cr, server->width, server->height);
		return;
	}
	double r = ((server->accent >> 16) & 0xff) / 255.0, g = ((server->accent >> 8) & 0xff) / 255.0,
		b = (server->accent & 0xff) / 255.0;
	cairo_pattern_t *fade = cairo_pattern_create_linear(0, 0, 0, server->height);
	cairo_pattern_add_color_stop_rgb(fade, 0.0, 0, 0, 0);
	cairo_pattern_add_color_stop_rgb(fade, 0.25, 0, 0, 0);
	cairo_pattern_add_color_stop_rgb(fade, 1.0, r * 0.5, g * 0.5, b * 0.5);
	cairo_set_source(cr, fade);
	cairo_paint(cr);
	cairo_pattern_destroy(fade);
	if (server->lock_wall) {
		/* the photo, and a shade rising from the bottom for the clock */
		cairo_save(cr);
		cairo_scale(cr, 1.0 / server->scale, 1.0 / server->scale);
		cairo_set_source_surface(cr, server->lock_wall, 0, 0);
		cairo_paint(cr);
		cairo_restore(cr);
		cairo_pattern_t *shade = cairo_pattern_create_linear(0, 0, 0, server->height);
		cairo_pattern_add_color_stop_rgba(shade, 0.0, 0, 0, 0, 0.25);
		cairo_pattern_add_color_stop_rgba(shade, 0.15, 0, 0, 0, 0.0);
		cairo_pattern_add_color_stop_rgba(shade, 0.55, 0, 0, 0, 0.0);
		cairo_pattern_add_color_stop_rgba(shade, 1.0, 0, 0, 0, 0.5);
		cairo_set_source(cr, shade);
		cairo_paint(cr);
		cairo_pattern_destroy(shade);
	}
	/* over the wallpaper/accent: white by default, or the ink the wallpaper's
	 * brightness chose (lock_status_ink; -1 until computed falls back to white) */
	zt_buffer_show(server, &server->lock_layer, buffer, cr, server->width, server->height);
	/* the status row is a layer of its own over the photo: a signal bar
	 * stepping or an icon coming in redraws that strip, not the whole
	 * screen (a full lock redraw every 320 ms stuttered the boot drop) */
	draw_lock_status(server);
	/* the clock block and the notification row are layers of their own, so
	 * that a notification arriving moves them without redrawing the photo */
	draw_lock_clock(server);
	draw_lock_notes(server);
	draw_lock_media(server);
	lock_lift_sync(server, false);
}

/* The system sounds (sounds/ztos-sounds.c plays them, indices as its
 * files[]): Windows Phone's own, from its sound kit. */

/* Played at the ring volume, and not at all with it at zero. */
void ui_sound(struct zt_server *server, enum ui_sound sound) {
	if (!server->ring_volume) return;
	if (server->key_sound_fd < 0)
		server->key_sound_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (server->key_sound_fd < 0) return;
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (!runtime) return;
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/ztos-sounds.sock", runtime);
	/* keyboard taps sit well under the ringer: at its level they were too loud */
	int percent = server->ring_volume * 100 / VOLUME_MAX;
	if (sound == UIS_KEY || sound == UIS_SPACE || sound == UIS_FUNCTION) percent = percent * 35 / 100;
	unsigned char packet[2] = { (unsigned char)sound, (unsigned char)percent };
	sendto(server->key_sound_fd, packet, sizeof(packet), MSG_DONTWAIT, (struct sockaddr *)&addr, sizeof(addr));
}

void lock(struct zt_server *server) {
	if (server->width == 0 || !server->lock_enabled) {
		return;
	}
	server->locked = true;
	server->switcher = false;
	server->switch_t = 0.0f;
	animate(server, &server->switch_t, 0.0f, 1, 0, true);
	animate(server, &server->lock_y, 0.0f, 1, 0, true);
	server->lock_y = 0.0f;
	server->pc_pad = false;
	draw_lock(server);
	pc_status_refresh(server);	/* whether a passcode is to be asked for */
	wlr_log(WLR_INFO, "locked");
}

/* Once a second, and only while the screen is on: whether the network in use
 * carried anything since the last look (its arrow shows for as long as it
 * does), and the plug in the battery while it charges. */
/* $XDG_RUNTIME_DIR/ztos-bt (os/overlay/usr/local/bin/ztos-bt-state): true if
 * anything the status bar or a tile shows of it changed. */
static bool bt_state_read(struct zt_server *server) {
	char path[256], line[160], name[64] = "";
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	snprintf(path, sizeof(path), "%s/ztos-bt", runtime ? runtime : "/tmp");
	FILE *f = fopen(path, "r");
	if (!f) {
		return false;
	}
	bool on = false, streaming = false;
	int battery = -1;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		if (strncmp(line, "on=", 3) == 0) on = line[3] == '1';
		else if (strncmp(line, "connected=", 10) == 0) snprintf(name, sizeof(name), "%s", line + 10);
		else if (strncmp(line, "battery=", 8) == 0 && line[8]) battery = atoi(line + 8);
		else if (strncmp(line, "streaming=", 10) == 0) streaming = line[10] == '1';
	}
	fclose(f);
	bool changed = on != server->bt_on || streaming != server->bt_streaming ||
		battery != server->bt_battery || strcmp(name, server->bt_name) != 0;
	server->bt_on = on;
	server->shade_bt = on;
	server->bt_streaming = streaming;
	server->bt_battery = battery;
	snprintf(server->bt_name, sizeof(server->bt_name), "%s", name);
	return changed;
}

int net_tick(void *data) {
	struct zt_server *server = data;
	if (!server->screen_on || server->width == 0) {
		return 0;	/* started again when the screen comes on */
	}
	/* the interface in use: Wi-Fi if it is up, else the mobile one */
	char path[320], name[64] = "rmnet0";
	if (wifi_bars(server) >= 0) {
		DIR *dir = opendir("/sys/class/net");
		struct dirent *entry;
		while (dir && (entry = readdir(dir))) {
			if (entry->d_name[0] == 'w') {
				snprintf(name, sizeof(name), "%s", entry->d_name);
			}
		}
		if (dir) {
			closedir(dir);
		}
	}
	unsigned long long bytes = 0, part = 0;
	for (int k = 0; k < 2; k++) {
		snprintf(path, sizeof(path), "/sys/class/net/%s/statistics/%s_bytes", name, k ? "tx" : "rx");
		FILE *f = fopen(path, "r");
		if (f) {
			if (fscanf(f, "%llu", &part) == 1) {
				bytes += part;
			}
			fclose(f);
		}
	}
	/* (a few bytes are the network keeping itself: not activity) */
	uint32_t tick = now_ms();
	if (server->net_bytes && bytes > server->net_bytes + 300) {
		server->net_active_ms = tick ? tick : 1;
	}
	/* shown from the first activity until three seconds after the last: a
	 * steady arrow while something is going on, and not the row drawn again
	 * every second that it stops and starts */
	bool active = server->net_active_ms && tick - server->net_active_ms < 3000;
	bool redraw = active != server->net_active;
	server->net_bytes = bytes ? bytes : 1;
	server->net_active = active;

	if (bt_state_read(server)) {
		redraw = true;
	}
	live_tick(server);
	if (server->bt_streaming) {
		server->bt_blink = !server->bt_blink;
		redraw = true;
	} else {
		server->bt_blink = false;
	}
	bool charging = on_charger();
	int battery = read_battery();
	/* unplugged and going down through 15 % or 5 %: the low battery chime */
	if (!charging && battery >= 0 && server->battery_level > battery &&
	    ((server->battery_level > 15 && battery <= 15) || (server->battery_level > 5 && battery <= 5))) {
		ui_sound(server, UIS_BATTERY_LOW);
	}
	if (charging != server->charging || (battery >= 0 && battery != server->battery_level)) {
		server->charging = charging;
		server->battery_level = battery;
		snap(server, &server->st_plug, 1.0f);
		redraw = true;
	} else if (charging && battery < 100) {
		/* Instant blink: toggle between fully visible (1.0f) and fully invisible (0.0f) with no after-image */
		/* set, not snapped: a snap is a 1 ms animation, and its second
		 * frame of the whole of Start each second was half the idle
		 * redraws on the charger (2026-11-22) */
		anim_stop(server, &server->st_plug);
		server->st_plug = server->st_plug > 0.5f ? 0.0f : 1.0f;
		damage(server);
	}
	if (redraw) {
		draw_status(server);
		damage(server);
	}
	wl_event_source_timer_update(server->net_timer, 1000);
	return 0;
}

/* Once a minute, on the minute: the only thing that wakes an idle shell. */
int clock_tick(void *data) {
	struct zt_server *server = data;
    tzset(); /* localtime_r does not refresh a changed /etc/localtime itself */
	if (server->width > 0) {
		modem_read(server);
		draw_status(server);
		if (server->locked) {
			draw_lock(server);
		}
		if (server->shade_open || server->shade_h > 0.1f) {
			draw_shade(server);
		}
	}
	time_t now = time(NULL);
	wl_event_source_timer_update(server->clock_timer, (60 - now % 60) * 1000 + 50);
	return 0;
}

/*
 * The action centre: pulled down from the status bar, it covers everything
 * above the nav bar. From the top: the status row with its second line, a
 * grid of quick actions four across, CLEAR ALL and COLLAPSE, the
 * notifications, and a bar in the accent colour to push it back up by.
 *
 * Laid out once here, in points from the top of the panel, for drawing and
 * for finding what a finger is on.
 */
#define SHADE_TOP	50	/* where the quick actions start */
#define SHADE_SIDE	4
#define SHADE_GAP	3
/* (SHADE_HANDLE, the bar along its bottom, is with SHADE_MAX_H at the top) */
#define NOTE_HEAD_H	40	/* an app's name above its first notification */
#define NOTE_GROUP_GAP	10	/* and the gap after its last */
#define NOTE_FIRST_Y	16	/* where the list's first line sits in its window */

void shade_tile_rect(struct zt_server *server, int index, double *x, double *y,
		double *w, double *h) {
	*w = (server->width - 2 * SHADE_SIDE - 3 * SHADE_GAP) / 4.0;
	*h = round(*w * 0.66);		/* the quick actions are about 3:2 */
	*x = SHADE_SIDE + (index % 4) * (*w + SHADE_GAP);
	*y = SHADE_TOP + (index / 4) * (*h + SHADE_GAP);
}

static double shade_links_y(struct zt_server *server) {
	double x, y, w, h;
	shade_tile_rect(server, 4, &x, &y, &w, &h);
	return y + h + 12;
}

#define SHADE_MEDIA_H 68.0
#define SHADE_MEDIA_Y(server) (shade_links_y(server) + 28.0)

/* What is at (x, y) of the panel: 0..7 a quick action, 8 CLEAR ALL,
 * 9 ALL SETTINGS, 10 the bar along the bottom, 11..13 media buttons,
 * 20.. a notification, -1 nothing. */
int shade_hit(struct zt_server *server, double x, double y) {
	for (int i = 0; i < 8; i++) {
		double tx, ty, tw, th;
		shade_tile_rect(server, i, &tx, &ty, &tw, &th);
		if (x >= tx && x < tx + tw && y >= ty && y < ty + th) {
			return i;
		}
	}
	double links = shade_links_y(server);
	if (y >= links - 8 && y < links + 26) {
		return x < server->width / 2.0 ? 8 : 9;
	}
	if (server->media) {
		double my = SHADE_MEDIA_Y(server);
		if (y >= my && y < my + SHADE_MEDIA_H) {
			double bw = 44.0, bx = (server->width - 10.0) - 8.0 - 3.0 * bw;
			if (x >= bx && x < bx + 3.0 * bw) {
				int k = (int)((x - bx) / bw);
				if (k >= 0 && k <= 2) return 11 + k;
			}
			return -1;
		}
	}
	if (server->orient == 0 && y >= SHADE_MAX_H - SHADE_HANDLE - 14) {
		return 10;	/* (turned, its bar is along its side: see touch_begin) */
	}
	/* a notification: only where the list shows through, and where it has
	 * been scrolled to */
	if (y >= server->note_top && y < server->note_top + server->note_view) {
		double at = y - server->note_top + server->note_scroll;
		for (int k = 0; k < server->n_notes; k++) {
			double from = server->note_ty[k] + (server->note_head[k] ? NOTE_HEAD_H : 0) - 4;
			if (at >= from && at < server->note_ty[k] + server->note_th[k] -
					(server->note_last[k] ? NOTE_GROUP_GAP : 0) - 12) {
				return 20 + server->note_slot[k];
			}
		}
	}
	return -1;
}

/* One quick action, drawn with its top left corner at the origin. */
static void shade_tile_draw(struct zt_server *server, cairo_t *cr, int i, double w, double h) {
	int q = server->quick[i];
	bool light = shell_light(server);
	if (q == Q_NONE) {
		if (light) {
			set_rgb(cr, shell_bg_color(server));	/* an empty place: the panel itself */
		} else {
			cairo_set_source_rgb(cr, 0.07, 0.07, 0.07);
		}
		cairo_rectangle(cr, 0, 0, w, h);
		cairo_fill(cr);
		return;
	}
	/* Location has nothing behind it on this phone yet (no service), nor
	 * Bluetooth or the flashlight while their drivers are not there: shown,
	 * faint, and not pretending to switch */
	bool missing = q == Q_LOCATION ||
		(q == Q_FLASHLIGHT && (!TORCH_PATH[0] || access(TORCH_PATH, W_OK) != 0)) ||
		(q == Q_BLUETOOTH && access("/sys/class/bluetooth/hci0", F_OK) != 0);
	bool on = q == Q_WIFI ? server->shade_wifi : q == Q_AIRPLANE ? server->shade_airplane :
		q == Q_DATA ? server->cell_data_on : q == Q_VIBRATE ? server->haptics_enabled :
		q == Q_FLASHLIGHT ? server->shade_torch : q == Q_BLUETOOTH ? server->shade_bt :
		q == Q_ROTATION ? server->rotation_lock : q == Q_BRIGHTNESS;
	/* on: the accent colour; off: a dark grey block (in light a light grey
	 * one, with the theme's ink on it; on the accent the ink stays white) */
	if (on) {
		set_rgb(cr, server->accent);
	} else if (light) {
		cairo_set_source_rgb(cr, 0.90, 0.90, 0.90);
	} else {
		cairo_set_source_rgb(cr, 0.122, 0.122, 0.122);
	}
	cairo_rectangle(cr, 0, 0, w, h);
	cairo_fill(cr);
	/* glyph in the top left corner, label along the bottom left */
	double ink = light && !on ? 0 : 1;
	cairo_set_source_rgba(cr, ink, ink, ink, missing ? 0.3 : 1.0);
	if (q == Q_WIFI) {
		draw_wifi(cr, 8, 8 + 17, 17, 3, ink, ink, ink);	/* white glyph on the tile's accent/grey */
	} else if (q == Q_DATA) {
		/* the bars with the data's arrow over them */
		draw_signal(cr, 8, 8 + 17, 22, 14, 5, -1, ink, ink, ink);
		draw_data_arrow(cr, 8, 8, 7, ink, ink, ink);
	} else if (q == Q_VIBRATE) {
		/* a phone standing, and the lines of its shaking either side */
		cairo_set_line_width(cr, 1.6);
		cairo_rectangle(cr, 8 + 6, 8 + 0.8, 8, 16.4);
		cairo_stroke(cr);
		for (int side = 0; side < 2; side++) {
			double x = side ? 8 + 17.5 : 8 + 2.5, d = side ? 3 : -3;
			cairo_move_to(cr, x, 8 + 5);
			cairo_line_to(cr, x, 8 + 13);
			cairo_move_to(cr, x + d, 8 + 7);
			cairo_line_to(cr, x + d, 8 + 11);
			cairo_stroke(cr);
		}
	} else {
		draw_icon(cr, QUICK[q].icon, 8 + 9, 8 + 9, 18);
	}
	char label[32];
	if (q == Q_BRIGHTNESS) {
		snprintf(label, sizeof(label), "BRIGHTNESS %d%%", server->shade_brightness);
	} else {
		snprintf(label, sizeof(label), "%s", QUICK[q].label);
	}
	draw_text(cr, label, FONT_SEMIBOLD, 7.6, 7, h - 15, w - 10, 0, false);
}

/* One place of the action centre's list, drawn with its top left at the
 * origin: the app's name when it is the first of its app, then the
 * notification: its title with the time beside it, and the text under. */
static void note_draw(struct zt_server *server, cairo_t *cr, int slot) {
	int i = server->note_slot[slot];
	double y = 0;
	if (server->note_head[slot]) {
		/* the app: a square in the accent colour with its glyph (its initial
		 * under DotMatrix, where a mask would not come out as dots, and when it
		 * has none), and its name */
		const char *app = server->notes[i].app;
		char initial[2] = { (char)toupper((unsigned char)app[0]), 0 };
		const char *key = dots() ? NULL : note_key(server, app, server->notes[i].who);
		set_rgb(cr, server->accent);
		cairo_rectangle(cr, 14, 0, 28, 28);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		if (key) {
			char icon[80];
			snprintf(icon, sizeof(icon), "@%s", key);
			draw_glyph(server, cr, icon, NULL, 28, 14, 22);
		} else if (!dots() && note_is_ztos(app, server->notes[i].who)) {
			draw_ztos_logo(cr, 28, 14, 20);
		} else if (!dots() && note_glyph(app)) {
			draw_icon(cr, note_glyph(app), 28, 14, 20);
		} else {
			draw_text(cr, initial, FONT_SEMIBOLD, 17, 14, 0, 28, 28, true);
		}
		if (shell_light(server)) {
			/* the name is on the panel, not the square: the theme's ink (dark
			 * keeps the glyph's white, as it was) */
			set_rgb(cr, shell_fg_color(server));
		}
		draw_text(cr, app, FONT_SEMILIGHT, 22, 52, -2, server->width - 66, 0, false);
		y = NOTE_HEAD_H;
	}
	time_t today = time(NULL);
	struct tm tm_now, tm_at;
	localtime_r(&today, &tm_now);
	char when[16];
	localtime_r(&server->notes[i].at, &tm_at);
	strftime(when, sizeof(when), tm_at.tm_yday == tm_now.tm_yday &&
		tm_at.tm_year == tm_now.tm_year ? "%H:%M" : "%a", &tm_at);
	double when_w = text_width(when, FONT_REGULAR, 13.5);
	set_rgb(cr, shell_fg_color(server));
	draw_text(cr, server->notes[i].title, FONT_SEMIBOLD, 14.5, 14, y,
		server->width - 28 - when_w - 12, 0, false);
	draw_text(cr, when, FONT_REGULAR, 13.5, server->width - 14 - when_w, y + 1, 0, 0, false);
	y += 21;
	if (shell_light(server)) {
		cairo_set_source_rgb(cr, 0.40, 0.40, 0.40);	/* the secondary grey on white */
	} else {
		cairo_set_source_rgb(cr, 0.62, 0.62, 0.62);
	}
	if (server->notes[i].expanded) {
		/* all of it, on as many lines as it takes */
		wrap_text(cr, server->notes[i].text, FONT_REGULAR, 13.5, 14, y, server->width - 28, false);
	} else {
		draw_text(cr, server->notes[i].text, FONT_REGULAR, 13.5, 14, y,
			server->width - 28 - when_w - 12, 0, false);
	}
}

/* Where each notification goes in the list, and how tall the list is. */
static void notes_layout(struct zt_server *server) {
	double links = shade_links_y(server), height = shade_panel_h(server);
	server->note_top = links + 30 + (server->media ? SHADE_MEDIA_H + 10.0 : 0.0);
	/* (turned, the sheet's bar is along its side, not under the list) */
	server->note_view = height - (server->orient ? 0 : SHADE_HANDLE) - 4 - server->note_top;
	bool listed[MAX_NOTES] = { false };
	double y = NOTE_FIRST_Y;
	int at = 0;
	for (int first = 0; first < server->n_notes; first++) {
		if (listed[first]) {
			continue;
		}
		const char *app = server->notes[first].app;
		int last = at;
		for (int i = first; i < server->n_notes; i++) {
			if (listed[i] || strcmp(server->notes[i].app, app) != 0) {
				continue;
			}
			listed[i] = true;
			double text_h = 19;
			if (server->notes[i].expanded) {
				text_h = wrap_text(NULL, server->notes[i].text, FONT_REGULAR, 13.5, 0, 0,
					server->width - 28, false);
			}
			server->note_slot[at] = i;
			server->note_head[at] = i == first;
			server->note_last[at] = false;
			server->note_ty[at] = (float)y;
			server->note_th[at] = (float)((i == first ? NOTE_HEAD_H : 0) + 21 + text_h + 16);
			y += server->note_th[at];
			last = at++;
		}
		server->note_last[last] = true;
		server->note_th[last] += NOTE_GROUP_GAP;
		y += NOTE_GROUP_GAP;
	}
	/* the furthest it scrolls: its last line just clear of the window's end */
	server->note_max = server->n_notes ? y - 6 - server->note_view : 0;
	if (server->note_max < 0) {
		server->note_max = 0;
	}
	if (server->note_scroll > server->note_max && server->note_v == 0) {
		server->note_scroll = server->note_max;
	}
}

/* The list's textures, drawn again only when what is on them has changed:
 * a notification came, was opened or shut, all were cleared, or the minute
 * the times on them show has turned over. */
void notes_build(struct zt_server *server) {
	time_t minute = time(NULL) / 60;
	if (!server->notes_dirty && minute == server->notes_built) {
		return;
	}
	server->notes_dirty = false;
	server->notes_built = minute;
	notes_layout(server);
	if (g_dump_dir) {
		return;		/* a render to files has no quads: draw_shade draws them */
	}
	for (int k = 0; k < server->n_notes; k++) {
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, server->width, server->note_th[k], &cr);
		note_draw(server, cr, k);
		zt_buffer_show(server, &server->note_layer[k], buffer, cr, server->width, server->note_th[k]);
	}
	/* places no longer used give their textures back */
	GLuint drop[MAX_NOTES];
	int n_drop = 0;
	for (int k = server->n_notes; k < MAX_NOTES; k++) {
		if (server->note_layer[k].tex) {
			drop[n_drop++] = server->note_layer[k].tex;
			memset(&server->note_layer[k], 0, sizeof(server->note_layer[k]));
		}
	}
	if (n_drop && gl_begin(server)) {
		glDeleteTextures(n_drop, drop);
		gl_end(server);
	}
}

/* the quick actions, each into a texture of its own */
/* What a quick action's tile is drawn from (shade_tile_draw) */
uint64_t shade_tile_sig(struct zt_server *server, int i, double w, double h) {
	int q = server->quick[i];
	bool missing = q == Q_LOCATION ||
		(q == Q_FLASHLIGHT && (!TORCH_PATH[0] || access(TORCH_PATH, W_OK) != 0)) ||
		(q == Q_BLUETOOTH && access("/sys/class/bluetooth/hci0", F_OK) != 0);
	bool on = q == Q_WIFI ? server->shade_wifi : q == Q_AIRPLANE ? server->shade_airplane :
		q == Q_DATA ? server->cell_data_on : q == Q_VIBRATE ? server->haptics_enabled :
		q == Q_FLASHLIGHT ? server->shade_torch : q == Q_BLUETOOTH ? server->shade_bt :
		q == Q_ROTATION ? server->rotation_lock : q == Q_BRIGHTNESS;
	uint64_t s = (uint64_t)q;
	s = s * 31 + (uint64_t)missing;
	s = s * 31 + (uint64_t)on;
	s = s * 31 + (uint64_t)(q == Q_BRIGHTNESS ? server->shade_brightness : 0);
	s = s * 31 + (uint64_t)shell_light(server);
	s = s * 31 + (uint64_t)shell_bg_color(server);
	s = s * 31 + (uint64_t)server->accent;
	s = s * 31 + (uint64_t)dots() * 2 + (uint64_t)retro_on(server);
	s = s * 31 + (uint64_t)(w * 64) * 7 + (uint64_t)(h * 64);
	s = s * 31 + (uint64_t)(server->scale * 1000);
	return s | 1;
}

void draw_shade_tiles(struct zt_server *server) {
	for (int i = 0; i < 8 && !g_dump_dir; i++) {
		double x, y, w, h;
		shade_tile_rect(server, i, &x, &y, &w, &h);
		/* only those changed: all eight painted and uploaded were 7-9 ms
		 * of a pull's first frame (round 10, 2026-11-22) */
		uint64_t sig = shade_tile_sig(server, i, w, h);
		if (server->shade_tile_layer[i].tex && server->shade_tile_sig[i] == sig) {
			continue;
		}
		server->shade_tile_sig[i] = sig;
		cairo_t *tile_cr;
		struct zt_buffer *tile = zt_buffer_create(server, w, h, &tile_cr);
		shade_tile_draw(server, tile_cr, i, w, h);
		zt_buffer_show(server, &server->shade_tile_layer[i], tile, tile_cr, w, h);
	}
}

/* What the shade's panel (one 1440x2800 texture: 23-72 ms to paint and
 * upload) is drawn from, outside its own tiles and notifications' textures. */
uint64_t shade_panel_sig_gen(struct zt_server *server, uint64_t gen) {
	uint64_t s = gen;
	s = s * 31 + (uint64_t)server->accent;
	s = s * 31 + (uint64_t)(server->n_notes == 0);
	s = s * 31 + (uint64_t)shell_light(server);
	s = s * 31 + (uint64_t)server->orient;
	s = s * 31 + (uint64_t)server->width * 7 + (uint64_t)server->height;
	s = s * 31 + (uint64_t)(server->media ? 1 : 0) * 3 + (uint64_t)(server->media_playing ? 1 : 0);
	for (const char *p = server->media_title; *p; p++) s = s * 31 + (uint8_t)*p;
	for (const char *p = server->media_artist; *p; p++) s = s * 31 + (uint8_t)*p;
	return s | 1;
}
uint64_t shade_panel_sig(struct zt_server *server) {
	return shade_panel_sig_gen(server, server->status_gen);
}

/* the action centre's top row alone, into the peek layer drawn over the panel */
void shade_row_paint(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, PEEK_H, &cr);
	set_rgb(cr, shell_bg_color(server));
	cairo_paint(cr);
	status_row(server, cr, true, false, true, -1);
	zt_buffer_show(server, &server->peek_layer, buffer, cr, server->width, PEEK_H);
	server->shade_row = true;
	server->peek_sig = shade_panel_sig(server);
}

void draw_shade(struct zt_server *server);
/* the panel drawn whole once nothing moves (shade_row_only) */
int shade_later_fired(void *data) {
	struct zt_server *server = data;
	if (!server->shade_row_only) {
		return 0;
	}
	bool touching = false;
	for (int i = 0; i < MAX_TOUCH; i++) {
		touching |= server->touches[i].used;
	}
	if (shell_in_motion(server) || server->moving || server->shade_open || server->shade_h > 0.1f || touching ||
			server->rot_phase != ROT_IDLE) {
		/* (open, the row over it is right; drawn whole while it is out of
		 * sight: at rest open, the finger pushing it back came in the
		 * middle of the 23-44 ms, 2026-11-22; and never with a finger down,
		 * which may be the next pull's) */
		wl_event_source_timer_update(server->shade_later, 500);
		return 0;
	}
	if (server->shade_sig_rest == shade_panel_sig_gen(server, 0) && server->shade_layer.tex && !retro_on(server)) {
		/* only its row out of date: the row over it (peek_layer) stays,
		 * and the panel is not drawn again at all. Drawn whole here, a pull
		 * begun as it ran took 33-112 ms for its first frame (round 9,
		 * 2026-11-22) */
		if (server->shade_sig != shade_panel_sig(server) &&
				(!server->shade_row || server->peek_sig != shade_panel_sig(server))) {
			shade_row_paint(server);
		}
		server->shade_row_only = false;
		return 0;
	}
	draw_shade(server);
	return 0;
}

/* The panel brought up to date: when only its status row has changed,
 * that row alone (shade_row_paint) and the panel whole later, at rest */
void shade_refresh(struct zt_server *server) {
	if (server->shade_sig_rest == shade_panel_sig_gen(server, 0) && server->shade_layer.tex &&
			!retro_on(server) && (shell_in_motion(server) || server->moving || server->shade_row_only ||
			(server->shade_h > 0.1f && !server->shade_open))) {
		shade_row_paint(server);
		server->shade_row_only = true;
		if (!server->shade_later) {
			server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
		}
		if (server->shade_later) wl_event_source_timer_update(server->shade_later, 1200);
		return;
	}
	draw_shade(server);
}

void draw_shade(struct zt_server *server) {
	const double height = shade_panel_h(server);
	if (!g_dump_dir && server->shade_layer.tex && !retro_on(server) &&
			(server->shade_open || server->shade_h > 0.1f) &&
			server->shade_sig_rest == shade_panel_sig_gen(server, 0)) {
		/* On screen, with nothing of the panel changed but perhaps its
		 * status row: its tiles and notifications (textures of their own),
		 * and the row alone over it (shade_row_paint); the panel whole once
		 * it is out of sight (shade_later_fired). Painted whole here, any
		 * redraw during a pull was a 23-44 ms frame (2026-11-22) */
		draw_shade_tiles(server);
		notes_build(server);
		if (server->shade_sig != shade_panel_sig(server)) {
			shade_row_paint(server);
			server->shade_row_only = true;
			if (!server->shade_later) {
				server->shade_later = wl_event_loop_add_timer(server->loop, shade_later_fired, server);
			}
			if (server->shade_later) wl_event_source_timer_update(server->shade_later, 1200);
		}
		return;
	}
	server->shade_row = false;	/* the panel's own row is as new as any */
	server->shade_sig = shade_panel_sig(server);
	server->shade_sig_rest = shade_panel_sig_gen(server, 0);
	server->shade_row_only = false;
	draw_shade_tiles(server);

	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, height, &cr);
	set_rgb(cr, shell_bg_color(server));
	cairo_paint(cr);
	status_row(server, cr, true, false, true, -1);
	/* rendering to a file has no quads to put them on: draw them in place */
	for (int i = 0; i < 8 && g_dump_dir; i++) {
		double x, y, w, h;
		shade_tile_rect(server, i, &x, &y, &w, &h);
		cairo_save(cr);
		cairo_translate(cr, x, y);
		shade_tile_draw(server, cr, i, w, h);
		cairo_restore(cr);
	}

	double links = shade_links_y(server);
	set_rgb(cr, shell_fg_color(server));
	draw_icon(cr, "close", 14 + 5, links + 7, 10);
	draw_text(cr, "CLEAR ALL", FONT_SEMIBOLD, 10, 14 + 18, links, 0, 0, false);
	double settings_w = text_width("ALL SETTINGS", FONT_SEMIBOLD, 10);
	draw_text(cr, "ALL SETTINGS", FONT_SEMIBOLD, 10, server->width - 14 - settings_w, links, 0, 0, false);
	draw_icon(cr, "gear", server->width - 14 - settings_w - 12, links + 7, 12);

	if (server->media) {
		draw_media_card(server, cr, 10.0, SHADE_MEDIA_Y(server), server->width - 20.0, SHADE_MEDIA_H, false);
	}

	/* What has been reported (`notify` on the control pipe), as the phone's
	 * action centre lists it: under each app's name the notifications from
	 * it, newest first, a title with the time beside it and a line of the
	 * text under it. A tap opens one to all of its text, and shuts it. The
	 * list scrolls: each is a texture of its own (notes_build), moved by the
	 * GPU. Only a render to files draws them here. */
	if (server->n_notes == 0) {
		set_rgb(cr, shell_fg_color(server));
		draw_text(cr, "No notifications", FONT_LIGHT, 21, 14, server->note_top + 14.0, 0, 0, false);
	}
	notes_build(server);
	if (g_dump_dir) {
		cairo_save(cr);
		cairo_rectangle(cr, 0, server->note_top, server->width, server->note_view);
		cairo_clip(cr);
		for (int k = 0; k < server->n_notes; k++) {
			cairo_save(cr);
			cairo_translate(cr, 0, server->note_top + server->note_ty[k] - server->note_scroll);
			note_draw(server, cr, k);
			cairo_restore(cr);
		}
		cairo_restore(cr);
	}

	/* the bar it is pushed back up by */
	if (server->orient == 0) {
		set_rgb(cr, server->accent);
		cairo_rectangle(cr, 0, height - SHADE_HANDLE, server->width, SHADE_HANDLE);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		cairo_rectangle(cr, server->width / 2.0 - 14, height - SHADE_HANDLE / 2.0 - 1.5, 28, 3);
		cairo_fill(cr);
	}

	zt_buffer_show(server, &server->shade_layer, buffer, cr, server->width, height);
	if (server->orient != 0 && !g_dump_dir) {
		/* turned: the bar runs down the sheet's moving side, a picture of
		 * its own (shade_sheet_draw) */
		cairo_t *hc;
		struct zt_buffer *hb = zt_buffer_create(server, SHADE_HANDLE, height, &hc);
		set_rgb(hc, server->accent);
		cairo_paint(hc);
		cairo_set_source_rgb(hc, 1, 1, 1);
		cairo_rectangle(hc, SHADE_HANDLE / 2.0 - 1.5, height / 2.0 - 14, 3, 28);
		cairo_fill(hc);
		zt_buffer_show(server, &server->shade_vhandle, hb, hc, SHADE_HANDLE, height);
	}
}

void shade_set_open(struct zt_server *server, bool open) {
	animate(server, &server->shade_h, open ? (float)SHADE_MAX_H : 0.0f, SHADE_MS, 0, false);
	server->shade_open = open;
}

/* ---- nav bar ------------------------------------------------------------- */

/* The Start button carries the distribution's own logo, read at run time from
 * where its packages install it. */
void load_logo(struct zt_server *server) {
	static const char *candidates[] = {
		"/usr/share/pixmaps/archlinux-logo.svg",
		"/usr/share/icons/hicolor/scalable/apps/archlinux-logo.svg",
		"/usr/share/pixmaps/archlinux.svg",
		NULL,
	};
	for (int i = 0; candidates[i] && !server->logo; i++) {
		GError *error = NULL;
		RsvgHandle *handle = rsvg_handle_new_from_file(candidates[i], &error);
		if (!handle) {
			g_clear_error(&error);
			continue;
		}
		int px = (int)(24 * server->scale);
		cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
		cairo_t *cr = cairo_create(surface);
		RsvgRectangle viewport = { 0, 0, px, px };
		if (rsvg_handle_render_document(handle, cr, &viewport, &error)) {
			server->logo = surface;
			wlr_log(WLR_INFO, "start logo: %s", candidates[i]);
		} else {
			g_clear_error(&error);
			cairo_surface_destroy(surface);
		}
		cairo_destroy(cr);
		g_object_unref(handle);
	}
	if (!server->logo) {
		wlr_log(WLR_INFO, "start logo: none found, drawing a plain square");
	}
}

void draw_nav(struct zt_server *server) {
	if (NAV_H == 0) {
		return;
	}
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, NAV_H, &cr);
	/* the buttons on nothing, as the status row is: bar_back puts the
	 * background under them. DotMatrix keeps its own. */
	server->nav_clear = !retro_on(server);
	if (retro_on(server)) {
		set_rgb(cr, shell_bg_color(server));
		cairo_paint(cr);
		retro_paint_nav(server, cr);	/* the DotMatrix style's: the dot field goes on under it */
		zt_buffer_show(server, &server->nav_layer, buffer, cr, server->width, NAV_H);
		return;
	}
	double third = server->width / 3.0;
	for (int i = 0; i < 3; i++) {
		double cx = third * i + third / 2, cy = NAV_H / 2.0;
		cairo_save(cr);
		cairo_rectangle(cr, third * i, 0, third, NAV_H);
		cairo_clip(cr);

		if (server->nav_pressed == i) {
			set_rgb(cr, server->accent);
		} else {
			set_rgb(cr, shell_fg_color(server));
		}
		if (i == NAV_BACK) {
			draw_icon(cr, "back", cx, cy, 20);
		} else if (i == NAV_SEARCH) {
			/* while the keyboard is up, the same button puts it away: the
			 * phone's keyboard glyph (Segoe UI Symbol E144) */
			if (server->osk_visible) {
				draw_text(cr, u8"\ue144", "Segoe UI Symbol, Segoe MDL2 Assets", 24, cx - 20, 0, 40, NAV_H, true);
			} else {
				draw_icon(cr, "search", cx, cy, 20);
			}
		} else {
			if (server->nav_center_icon == 1) {
				draw_text(cr, "ZRN", FONT_SEMILIGHT, 17, cx - 40, 0, 80, NAV_H, true);
			} else if (server->nav_center_icon == 2) {
				cairo_rectangle(cr, cx - 9, cy - 9, 18, 18); cairo_fill(cr);
			} else if (server->nav_center_icon == 3) {
				cairo_rectangle(cr, cx - 10, cy - 10, 9, 9); cairo_fill(cr);
				cairo_rectangle(cr, cx + 1, cy - 10, 9, 9); cairo_fill(cr);
				cairo_rectangle(cr, cx - 10, cy + 1, 9, 9); cairo_fill(cr);
				cairo_rectangle(cr, cx + 1, cy + 1, 9, 9); cairo_fill(cr);
			} else if (server->nav_center_icon == 4) {
				cairo_arc(cr, cx, cy, 9, 0, 2 * M_PI); cairo_fill(cr);
			} else {
				cairo_save(cr);
				cairo_translate(cr, cx - 9, cy - 8.4);
				cairo_scale(cr, 18.0 / 73.65, 18.0 / 73.65);
				cairo_move_to(cr, 46.47, 10.87); cairo_line_to(cr, 0, 18.23); cairo_line_to(cr, 0, 65.35); cairo_close_path(cr); cairo_fill(cr);
				cairo_move_to(cr, 73.65, 68.49); cairo_line_to(cr, 23.23, 61.63); cairo_line_to(cr, 73.64, 0); cairo_close_path(cr); cairo_fill(cr);
				cairo_restore(cr);
			}
			cairo_new_path(cr);
		}
		cairo_restore(cr);
	}
	zt_buffer_show(server, &server->nav_layer, buffer, cr, server->width, NAV_H);
}

/* points per SVG unit: the logo (73.65 x 68.49) at about a third of the screen's width */

// moved to zt_notifications.h

void boot_logo_prepare(struct zt_server *server) {
	if (!server->boot_logo_tiles[0].tex) {
		for (int i = 0; i < 2; i++) {
			const double x0 = i ? 23.23 : 0.0, y0 = i ? 0.0 : 10.87;
			const double x1 = i ? 73.65 : 46.47, y1 = i ? 68.49 : 65.35;
			const double scale = BOOT_LOGO_SCALE;
			double w = (x1 - x0) * scale, h = (y1 - y0) * scale;
			cairo_t *cr;
			struct zt_buffer *b = zt_buffer_create(server, w, h, &cr);
			set_rgb(cr, shell_fg_color(server));	/* the logo in the theme's ink */
			cairo_scale(cr, scale, scale);
			if (!i) { cairo_move_to(cr,46.47-x0,10.87-y0); cairo_line_to(cr,0-x0,18.23-y0); cairo_line_to(cr,0-x0,65.35-y0); }
			else { cairo_move_to(cr,73.65-x0,68.49-y0); cairo_line_to(cr,23.23-x0,61.63-y0); cairo_line_to(cr,73.64-x0,0-y0); }
			cairo_close_path(cr); cairo_fill(cr);
			zt_buffer_show(server, &server->boot_logo_tiles[i], b, cr, w, h);
		}
	}
	server->boot_logo_since = 0;	/* from its first frame: a slow one must not eat the way in */
	/* the logo and Start's tiles after it outlast the unlock swipe's touch boost */
	char motion[32];
	snprintf(motion, sizeof(motion), "motion %u\n", menu_ms(server, 2400) * (server->slow_motion ? 5 : 1));
	perf_tell(motion);
	server->boot_logo_stage = 1;
	server->boot_logo_done = true;
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (runtime) {
		char marker[256];
		snprintf(marker, sizeof(marker), "%s/ztmetro-logo-unlocked", runtime);
		int fd = open(marker, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
		if (fd >= 0) close(fd);
	}
	wlr_log(WLR_INFO, "boot logo: prepared");
}

void draw_splash(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, server->height, &cr);
	if (retro_on(server)) {
		cairo_set_source_rgb(cr, 0, 0, 0);	/* DotMatrix has its own palette */
	} else {
		set_rgb(cr, shell_bg_color(server));	/* Metro: white in light, black in dark */
	}
	cairo_paint(cr);

	struct dm_screen field;
	uint8_t *buf;
	if (retro_on(server) && retro_strip(server, server->height, &field, &buf)) {
		/* the DotMatrix style's: the mark in dots on the home's lattice */
		struct dm_grid g;
		dm_grid_init(&g, &field, buf);
		dm_chrome_logo(&g, "ALPHA");	/* the DotMatrix style is still an alpha */
		dm_cairo_paint(cr, &g, server->dm_palette, server->dm_amoled ? 0 : 0.09f, 0.7f);
		free(buf);
		dm_screen_finish(&field);
	} else {
		/* Plain ztOS logo: thin text in the theme's ink on its background */
		set_rgb(cr, shell_fg_color(server));
		draw_text(cr, "ztOS", FONT_LIGHT, 56.0, 0, 0, server->width, server->height, true);
	}

	zt_buffer_show(server, &server->splash_layer, buffer, cr, server->width, server->height);
}

