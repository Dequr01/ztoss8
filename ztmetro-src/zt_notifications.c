#include "ztmetro_internal.h"
#include "zt_notifications.h"
#include "core/zrn_widgets.h"

void pipe_tell(const char *path, const char *command) {
	int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd >= 0) {
		if (write(fd, command, strlen(command)) < 0) {
			wlr_log(WLR_DEBUG, "pipe '%s' did not take '%s'", path, command);
		}
		close(fd);
	}
}

/* Tell zrnperfd, if it is running, that the screen went off or on. */
void perf_tell(const char *command) {
	pipe_tell("/run/zrnperfd.ctl", command);
}

/* The volume keys: a banner drops from the top with the level, as a count
 * out of thirty, and goes again two seconds after the last press. */
/* The audio outputs, for the banner's last row. pactl is asked in the
 * background, into $XDG_RUNTIME_DIR/ztos-outputs ("*|name|description" for the
 * default, "-|..." for the others), and the banner only reads that file, so
 * drawing never waits on PipeWire. */
#define OUTPUTS_SH \
	"d=$(pactl get-default-sink 2>/dev/null); f=$XDG_RUNTIME_DIR/ztos-outputs; " \
	"pactl list sinks 2>/dev/null | awk -v d=\"$d\" '/^\\tName:/ { n = $2 } " \
	"/^\\tDescription:/ { sub(/^\\tDescription: /, \"\"); print (n == d ? \"*\" : \"-\") \"|\" n \"|\" $0 }' " \
	"> \"$f.new\" && mv \"$f.new\" \"$f\""
static void outputs_refresh(void) {
	run_detached("sh", "-c", OUTPUTS_SH, NULL);
}

#define MAX_OUTPUTS 8
struct output_entry { bool current; char name[160], desc[96]; };
static int outputs_read(struct output_entry *out) {
	char path[256], line[320];
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	snprintf(path, sizeof(path), "%s/ztos-outputs", runtime ? runtime : "/tmp");
	FILE *f = fopen(path, "r");
	int n = 0;
	while (f && n < MAX_OUTPUTS && fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\n")] = 0;
		char *a = strchr(line, '|'), *b = a ? strchr(a + 1, '|') : NULL;
		if (!a || !b) continue;
		*a = *b = 0;
		out[n].current = line[0] == '*';
		snprintf(out[n].name, sizeof(out[n].name), "%s", a + 1);
		snprintf(out[n].desc, sizeof(out[n].desc), "%s", b + 1);
		n++;
	}
	if (f) fclose(f);
	return n;
}

/* The next output: made the default, and what plays now moved to it. The name
 * reaches the shell as $0, never inside the command. */
void output_next(struct zt_server *server) {
	struct output_entry out[MAX_OUTPUTS];
	int n = outputs_read(out), cur = 0;
	if (n < 2) {
		outputs_refresh();
		return;
	}
	for (int i = 0; i < n; i++) {
		if (out[i].current) cur = i;
	}
	const char *to = out[(cur + 1) % n].name;
	run_detached("sh", "-c", "pactl set-default-sink \"$0\" && "
		"pactl list short sink-inputs | cut -f1 | while read -r i; do pactl move-sink-input \"$i\" \"$0\"; done; "
		OUTPUTS_SH, to);
	/* the file says so in a moment; the banner says so now */
	char path[256];
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	snprintf(path, sizeof(path), "%s/ztos-outputs", runtime ? runtime : "/tmp");
	FILE *f = fopen(path, "w");
	for (int i = 0; f && i < n; i++) {
		fprintf(f, "%c|%s|%s\n", i == (cur + 1) % n ? '*' : '-', out[i].name, out[i].desc);
	}
	if (f) fclose(f);
	wlr_log(WLR_INFO, "audio output: %s", out[(cur + 1) % n].desc);
}

double banner_h(struct zt_server *server) {
	return VOLUME_DUAL_H + VOLUME_CTRL_H + OUTPUT_H + 2.0;
}

static void draw_vol_row(struct zt_server *server, cairo_t *cr, double w, double y,
		const char *label, const char *icon, int level, bool active, bool light) {
	double ink = light ? 0.0 : 1.0;
	double sub = light ? 0.36 : 0.65;
	uint32_t sub_rgb = light ? 0x5c5c5c : 0xa6a6a6;
	cairo_set_source_rgb(cr, active ? ink : sub, active ? ink : sub, active ? ink : sub);
	draw_icon(cr, icon, ZT_MARGIN_VOL + 7, y + 14, 14);
	draw_text(cr, label, active ? FONT_SEMIBOLD : FONT_REGULAR, ZT_FONT_VOL_SUB,
		ZT_MARGIN_VOL + 22, y + 5, w - 120, 0, false);
	char num[24];
	snprintf(num, sizeof(num), "%02d / %d", level, VOLUME_MAX);
	double nw = text_width(num, FONT_REGULAR, ZT_FONT_VOL_SUB);
	if (active) set_rgb(cr, server->accent);
	else cairo_set_source_rgb(cr, sub, sub, sub);
	draw_text(cr, num, FONT_SEMIBOLD, ZT_FONT_VOL_SUB, w - ZT_MARGIN_VOL - nw, y + 5, 0, 0, false);
	double frac = level < 0 ? 0.0 : level > VOLUME_MAX ? 1.0 : (double)level / (double)VOLUME_MAX;
	zmc_slider_track_draw(cr, ZT_MARGIN_VOL, y + 30.0, w - 2.0 * ZT_MARGIN_VOL, frac,
		active ? server->accent : sub_rgb, light,
		active ? shell_fg_color(server) : sub_rgb);
}

void volume_slider_at(struct zt_server *server, bool is_media, double bxv, bool done) {
	double f = zmc_slider_hit_frac(bxv, ZT_MARGIN_VOL, area_w(server) - 2.0 * ZT_MARGIN_VOL);
	int lv = (int)lround(f * VOLUME_MAX);
	int *level = is_media ? &server->volume : &server->ring_volume;
	int prev = *level;
	bool switched = server->volume_is_media != is_media;
	server->volume_is_media = is_media;
	if (lv != prev || switched) {
		*level = lv;
		int prev_notch = (prev * 100 / VOLUME_MAX) / ZRN_SLIDER_NOTCH_STEP;
		int cur_notch = (lv * 100 / VOLUME_MAX) / ZRN_SLIDER_NOTCH_STEP;
		if (lv != prev && (cur_notch != prev_notch || done)) {
			hap(server, HAP_TICK, HG_SYSTEM);
		}
		if (is_media && lv != prev) {
			char pct[16];
			snprintf(pct, sizeof(pct), "%d%%", lv * 100 / VOLUME_MAX);
			run_detached("wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", pct);
		}
		draw_volume(server);
		damage(server);
	}
	if (server->volume_timer) {
		wl_event_source_timer_update(server->volume_timer, ZT_TIMER_VOL_HIDE_MS);
	}
	if (done) {
		config_keep(is_media ? "media_volume" : "ring_volume",
			(lv * 100 + VOLUME_MAX - 1) / VOLUME_MAX);
	}
}

/* (the volume and notification banners span the apps' area of the view) */
void draw_volume(struct zt_server *server) {
	cairo_t *cr;
	double w = area_w(server);
	double height = banner_h(server);
	struct zt_buffer *buffer = zt_buffer_create(server, w, height, &cr);
	bool light = shell_light(server);
	double ink = light ? 0.0 : 1.0;
	double grey2 = light ? 0.40 : 0.65;
	if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_LOW_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_LOW_DARK);
	cairo_paint(cr);

	/* Row 1: Ringer + Notifications slider */
	draw_vol_row(server, cr, w, 6.0,
		server->ring_volume ? "ringer + notifications" : "vibrate only",
		"bell", server->ring_volume, !server->volume_is_media, light);
	/* Row 2: Media + Apps slider */
	draw_vol_row(server, cr, w, 58.0,
		"media + apps", "music", server->volume, server->volume_is_media, light);

	/* Row 3: Vibrate toggle pill + compact Now Playing circular transport */
	double cy_row = VOLUME_DUAL_H;
	if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
	cairo_rectangle(cr, ZT_MARGIN_VOL, cy_row, w - 2 * ZT_MARGIN_VOL, 1.0);
	cairo_fill(cr);
	const char *vlabel = server->haptics_enabled ? "vibrate on" : "vibrate off";
	double vw = text_width(vlabel, FONT_SEMIBOLD, ZT_FONT_VOL_SUB) + 22.0;
	double vx = ZT_MARGIN_VOL, vy = cy_row + 8.0, vh = 28.0;
	if (server->haptics_enabled) {
		set_rgb(cr, server->accent);
		cairo_rectangle(cr, vx, vy, vw, vh);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
	} else {
		if (light) cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_LIGHT);
		else cairo_set_source_rgb(cr, ZT_RGB_SURFACE_CONTAINER_DARK);
		cairo_rectangle(cr, vx, vy, vw, vh);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, ink, ink, ink);
	}
	draw_text(cr, vlabel, FONT_SEMIBOLD, ZT_FONT_VOL_SUB, vx, vy, vw, vh, true);

	if (server->media) {
		double bw = 36.0, bx = w - ZT_MARGIN_VOL - 2.0 * bw, cym = cy_row + VOLUME_CTRL_H / 2.0;
		double tx = vx + vw + 10.0, tw = bx - tx - 8.0;
		if (tw > 28.0) {
			cairo_set_source_rgb(cr, ink, ink, ink);
			draw_text(cr, server->media_title[0] ? server->media_title : "Playing",
				FONT_SEMIBOLD, ZT_FONT_VOL_SUB, tx, cy_row + 5.0, tw, 0, false);
			cairo_set_source_rgb(cr, grey2, grey2, grey2);
			draw_text(cr, server->media_artist, FONT_REGULAR, ZT_FONT_VOL_SUB - 1.0,
				tx, cy_row + 22.0, tw, 0, false);
		}
		for (int k = 0; k < 2; k++) {
			double cx = bx + bw * k + bw / 2.0;
			cairo_new_path(cr);
			if (k == 0) {
				set_rgb(cr, server->accent);
				cairo_arc(cr, cx, cym, 14.0, 0, 2 * M_PI);
				cairo_fill(cr);
				cairo_new_path(cr);
			}
			cairo_set_source_rgb(cr, ink, ink, ink);
			cairo_set_line_width(cr, 1.6);
			cairo_arc(cr, cx, cym, 14.0, 0, 2 * M_PI);
			cairo_stroke(cr);
			cairo_set_source_rgb(cr, k == 0 ? 1.0 : ink, k == 0 ? 1.0 : ink, k == 0 ? 1.0 : ink);
			if (k == 0 && server->media_playing) {
				cairo_rectangle(cr, cx - 4, cym - 5.5, 2.8, 11);
				cairo_rectangle(cr, cx + 1.2, cym - 5.5, 2.8, 11);
			} else if (k == 0) {
				cairo_move_to(cr, cx - 3.5, cym - 6);
				cairo_line_to(cr, cx + 5.5, cym);
				cairo_line_to(cr, cx - 3.5, cym + 6);
				cairo_close_path(cr);
			} else {
				cairo_move_to(cr, cx - 4.5, cym - 5);
				cairo_line_to(cr, cx + 2.5, cym);
				cairo_line_to(cr, cx - 4.5, cym + 5);
				cairo_close_path(cr);
				cairo_rectangle(cr, cx + 3, cym - 5, 2, 10);
			}
			cairo_fill(cr);
		}
	}

	/* Row 4: audio output switcher + subtle hide affordance */
	struct output_entry out[MAX_OUTPUTS];
	int n_out = outputs_read(out);
	const char *where = "phone";
	for (int i = 0; i < n_out; i++) {
		if (out[i].current) where = out[i].desc;
	}
	double oy = VOLUME_DUAL_H + VOLUME_CTRL_H;
	if (light) cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_LIGHT);
	else cairo_set_source_rgb(cr, ZT_RGB_OUTLINE_VARIANT_DARK);
	cairo_rectangle(cr, ZT_MARGIN_VOL, oy, w - 2 * ZT_MARGIN_VOL, 1.0);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_icon(cr, "music", ZT_MARGIN_VOL + 9, oy + OUTPUT_H / 2, 15);
	draw_text(cr, where, FONT_REGULAR, ZT_FONT_VOL_OUTPUT, 40, oy + 11, w - 40 - 118, 0, false);
	if (n_out > 1) {
		set_rgb(cr, server->accent);
		draw_text(cr, "change ›", FONT_SEMIBOLD, ZT_FONT_VOL_OUTPUT, w - ZT_MARGIN_VOL - 108, oy + 11, 66, 0, false);
	}
	cairo_set_source_rgb(cr, grey2, grey2, grey2);
	draw_text(cr, "^ hide", FONT_REGULAR, ZT_FONT_VOL_SUB, w - ZT_MARGIN_VOL - 44, oy + 12, 44, 0, false);

	/* 2pt bottom accent rule (Stitch WP8.1) */
	set_rgb(cr, server->accent);
	cairo_rectangle(cr, 0, height - 2.0, w, 2.0);
	cairo_fill(cr);

	zt_buffer_show(server, &server->volume_layer, buffer, cr, w, height);
}

/* A notification: a banner in the accent colour drops from the top, as the
 * volume's does, and it is kept in the action centre until cleared there. */
void draw_toast(struct zt_server *server) {
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, area_w(server), TOAST_H, &cr);
	set_rgb(cr, server->accent);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	if (g_sys_toast[0]) {
		/* (on two lines where one is too short: 15 points, two fit in it) */
		double w = area_w(server) - 2 * ZT_MARGIN_TOAST;
		double h = wrap_text(NULL, g_sys_toast, FONT_SEMIBOLD, ZT_FONT_TOAST_TITLE, 0, 0, w, false);
		wrap_text(cr, g_sys_toast, FONT_SEMIBOLD, ZT_FONT_TOAST_TITLE, ZT_MARGIN_TOAST,
			(TOAST_H - fmin(h, TOAST_H - 8)) / 2, w, false);
		zt_buffer_show(server, &server->toast_layer, buffer, cr, area_w(server), TOAST_H);
		return;
	}
	draw_text(cr, server->notes[0].title, FONT_SEMIBOLD, ZT_FONT_TOAST_TITLE,
		ZT_MARGIN_TOAST, 9, area_w(server) - 2 * ZT_MARGIN_TOAST, 0, false);
	draw_text(cr, server->notes[0].text, FONT_REGULAR, ZT_FONT_TOAST_BODY,
		ZT_MARGIN_TOAST, 31, area_w(server) - 2 * ZT_MARGIN_TOAST, 0, false);
	zt_buffer_show(server, &server->toast_layer, buffer, cr, area_w(server), TOAST_H);
}

int toast_hide(void *data) {
	struct zt_server *server = data;
	animate(server, &server->toast_y, 0.0f, ZT_ANIM_TOAST_OUT_MS, 0, false);  /* swivel out */
	return 0;
}

/* An update that should not alert (a download's progress): the app's note with
 * this title changes in place, or a new one is kept; no sound, banner or buzz. */
static void shade_notes_changed(struct zt_server *server);
void note_quiet(struct zt_server *server, const char *who, const char *app, const char *title, const char *text) {
	int i = 0;
	while (i < server->n_notes && (strcmp(server->notes[i].app, app) || strcmp(server->notes[i].title, title)))
		i++;
	if (i == server->n_notes) {
		memmove(&server->notes[1], &server->notes[0], sizeof(server->notes[0]) * (MAX_NOTES - 1));
		memset(&server->notes[0], 0, sizeof(server->notes[0]));
		i = 0;
		snprintf(server->notes[0].app, sizeof(server->notes[0].app), "%s", app);
		snprintf(server->notes[0].title, sizeof(server->notes[0].title), "%s", title);
		server->notes[0].at = time(NULL);
		if (server->n_notes < MAX_NOTES) {
			server->n_notes++;
		}
	}
	snprintf(server->notes[i].who, sizeof(server->notes[i].who), "%s", who);
	snprintf(server->notes[i].text, sizeof(server->notes[i].text), "%s", text);
	server->notes_dirty = true;
	if (server->width == 0) {
		return;
	}
	shade_notes_changed(server);
	lock_notes_changed(server);
	damage(server);
}

/* A finger pulling the action centre, or it gliding open or shut */
bool shade_pulling(struct zt_server *server) {
	if (animating(server, &server->shade_h)) {
		return true;
	}
	for (int i = 0; i < MAX_TOUCH; i++) {
		if (server->touches[i].used && server->touches[i].role == ROLE_SHADE) {
			return true;
		}
	}
	return !server->shade_open && server->shade_h > 0.1f;
}

static int notes_later_fired(void *data) {
	struct zt_server *server = data;
	if (shade_pulling(server)) {
		wl_event_source_timer_update(server->notes_later, ZT_TIMER_SHADE_NOTES_MS);
		return 0;
	}
	if (server->shade_open || server->shade_h > 0.1f) {
		draw_shade(server);
		damage(server);
	}
	return 0;
}

/* The notifications changed: the panel brought up to date, if it shows.
 * During a pull, once the pull is over: the list's textures all drawn again
 * mid-pull were a 33-112 ms frame (round 9, 2026-11-22); till then it shows
 * the list as it was. */
static void shade_notes_changed(struct zt_server *server) {
	if (!server->shade_open && server->shade_h <= 0.1f) {
		return;
	}
	if (shade_pulling(server)) {
		if (!server->notes_later) {
			server->notes_later = wl_event_loop_add_timer(server->loop, notes_later_fired, server);
		}
		if (server->notes_later) {
			wl_event_source_timer_update(server->notes_later, ZT_TIMER_SHADE_NOTES_MS);
			return;
		}
	}
	draw_shade(server);
}

void note_add_from(struct zt_server *server, const char *who, const char *app, const char *title, const char *text) {
	memmove(&server->notes[1], &server->notes[0], sizeof(server->notes[0]) * (MAX_NOTES - 1));
	server->notes_dirty = true;
	memset(&server->notes[0], 0, sizeof(server->notes[0]));
	snprintf(server->notes[0].app, sizeof(server->notes[0].app), "%s", app);
	snprintf(server->notes[0].title, sizeof(server->notes[0].title), "%s", title);
	snprintf(server->notes[0].text, sizeof(server->notes[0].text), "%s", text);
	snprintf(server->notes[0].who, sizeof(server->notes[0].who), "%s", who);
	server->notes[0].at = time(NULL);
	if (server->n_notes < MAX_NOTES) {
		server->n_notes++;
	}
	wlr_log(WLR_INFO, "notification from %s", app);	/* (never who or what: a log is kept) */
	ui_sound(server, UIS_NOTIFY);
	if (server->width == 0) {
		return;	/* no screen yet: it is in the list when there is one */
	}
	g_sys_toast[0] = 0;	/* (a notification takes the banner from the shell's word) */
	draw_toast(server);
	animate(server, &server->toast_y, 1.0f, ZT_ANIM_TOAST_IN_MS, 0, false);  /* swivel in */
	wl_event_source_timer_update(server->toast_timer, TOAST_MS);
	shade_notes_changed(server);
	lock_notes_changed(server);
	hap(server, HAP_HEAVY, HG_SYSTEM);
	damage(server);
}

/* notifyx: one notification by its sender's id. A new message for it moves it to
 * the top and alerts; a quiet one changes it where it is. */
void note_by_id(struct zt_server *server, uint32_t nid, bool quiet, const char *who,
		const char *app, const char *title, const char *text) {
	int i = 0;
	while (i < server->n_notes && server->notes[i].nid != nid)
		i++;
	if (i < server->n_notes && quiet) {
		snprintf(server->notes[i].title, sizeof(server->notes[i].title), "%s", title);
		snprintf(server->notes[i].text, sizeof(server->notes[i].text), "%s", text);
		server->notes_dirty = true;
		if (server->width == 0) {
			return;
		}
		shade_notes_changed(server);
		lock_notes_changed(server);
		damage(server);
		return;
	}
	if (i < server->n_notes) {
		note_remove(server, i);
	}
	if (quiet) {
		note_quiet(server, who, app, title, text);
		for (i = 0; i < server->n_notes; i++) {
			if (!server->notes[i].nid && !strcmp(server->notes[i].app, app) && !strcmp(server->notes[i].title, title)) {
				server->notes[i].nid = nid;
				break;
			}
		}
	} else {
		note_add_from(server, who, app, title, text);
		server->notes[0].nid = nid;
	}
}

void note_add(struct zt_server *server, const char *app, const char *title, const char *text) {
	note_add_from(server, "", app, title, text);
}

/* Lumia Metro top modal dialog: slides down from the top with title, message,
/* ztOS Python SDK Dialog style: panel background #1f1f1f, margins (24, 40, 24, 20),
 * title FONT_SEMIBOLD 20pt, body FONT_REGULAR 15pt, buttons with 2px solid white border,
 * transparent background, height 40px in a row with 12px spacing. */
void draw_dialog(struct zt_server *server) {
	if (server->width <= 0) return;

	double w = area_w(server);	/* (across the apps' area of the view) */
	double pad = ZT_PAD_DIALOG;
	double content_w = w - 2 * pad;

	/* Measure text height */
	int th = (int)ceil(wrap_text(NULL, server->dialog_text, FONT_REGULAR, ZT_FONT_DIALOG_BODY, 0, 0, content_w, false));

	double title_y = 40.0;
	double title_h = 28.0;
	double text_y = title_y + title_h + 12.0;
	double btn_h = 40.0;
	double btn_y = text_y + th + 20.0;
    double auth_y = btn_y;
    if (server->auth_active) btn_y += 90;

	bool stack_buttons = false;
	if (server->dialog_btn2[0]) {
		double btn_gap = 12.0;
		double half_w = (content_w - btn_gap) / 2.0;
		double tw1 = text_width(server->dialog_btn1, FONT_REGULAR, ZT_FONT_DIALOG_BTN);
		double tw2 = text_width(server->dialog_btn2, FONT_REGULAR, ZT_FONT_DIALOG_BTN);
		if (tw1 + 24.0 > half_w || tw2 + 24.0 > half_w) {
			stack_buttons = true;
		}
	}
	server->dialog_stacked = stack_buttons;

	double total_h = stack_buttons ? (btn_y + 2 * btn_h + 12.0 + 20.0) : (btn_y + btn_h + 20.0);

	server->dialog_h = total_h;
	server->dialog_btn_y = btn_y;
	server->dialog_btn_h = btn_h;

	/* Render dialog */
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, (int)w, (int)total_h, &cr);

	/* Background: ztOS Python SDK panel style: #1f1f1f. On the light theme a
	 * light grey panel, its words, borders and labels in the theme's ink */
	bool light = shell_light(server);
	double ink = light ? 0.0 : 1.0;
	if (light) {
		cairo_set_source_rgb(cr, ZT_RGB_LIGHT_CELL);
	} else {
		cairo_set_source_rgb(cr, ZT_RGB_DIALOG_DARK);
	}
	cairo_rectangle(cr, 0, 0, w, total_h);
	cairo_fill(cr);

	/* Heading: FONT_SEMIBOLD, 20pt, pure white (black in light) */
	cairo_set_source_rgb(cr, ink, ink, ink);
	draw_text(cr, server->dialog_title, FONT_SEMIBOLD, ZT_FONT_DIALOG_TITLE, pad, title_y, content_w, 0, false);

	/* Body text: FONT_REGULAR, 15pt, pure white (black in light) */
	cairo_set_source_rgb(cr, ink, ink, ink);
	wrap_text(cr, server->dialog_text, FONT_REGULAR, ZT_FONT_DIALOG_BODY, pad, text_y, content_w, false);

	/* Buttons: QPushButton style: 2px solid white border, transparent background, white text (black in light) */
	cairo_set_line_width(cr, 2.0);
	if (server->dialog_btn2[0]) {
		if (stack_buttons) {
			/* Button 1 */
			cairo_rectangle(cr, pad, btn_y, content_w, btn_h);
			cairo_set_source_rgb(cr, ink, ink, ink);
			cairo_stroke(cr);
			draw_text(cr, server->dialog_btn1, FONT_REGULAR, ZT_FONT_DIALOG_BTN, pad, btn_y, content_w, btn_h, true);

			/* Button 2 */
			cairo_rectangle(cr, pad, btn_y + btn_h + 12.0, content_w, btn_h);
			cairo_set_source_rgb(cr, ink, ink, ink);
			cairo_stroke(cr);
			draw_text(cr, server->dialog_btn2, FONT_REGULAR, ZT_FONT_DIALOG_BTN, pad, btn_y + btn_h + 12.0, content_w, btn_h, true);
		} else {
			double btn_gap = 12.0;
			double btn_w = (content_w - btn_gap) / 2.0;

			/* Button 1 */
			cairo_rectangle(cr, pad, btn_y, btn_w, btn_h);
			cairo_set_source_rgb(cr, ink, ink, ink);
			cairo_stroke(cr);
			draw_text(cr, server->dialog_btn1, FONT_REGULAR, ZT_FONT_DIALOG_BTN, pad, btn_y, btn_w, btn_h, true);

			/* Button 2 */
			cairo_rectangle(cr, pad + btn_w + btn_gap, btn_y, btn_w, btn_h);
			cairo_set_source_rgb(cr, ink, ink, ink);
			cairo_stroke(cr);
			draw_text(cr, server->dialog_btn2, FONT_REGULAR, ZT_FONT_DIALOG_BTN, pad + btn_w + btn_gap, btn_y, btn_w, btn_h, true);
		}
	} else {
		/* Single Button */
		cairo_rectangle(cr, pad, btn_y, content_w, btn_h);
		cairo_set_source_rgb(cr, ink, ink, ink);
		cairo_stroke(cr);
		draw_text(cr, server->dialog_btn1, FONT_REGULAR, ZT_FONT_DIALOG_BTN, pad, btn_y, content_w, btn_h, true);
	}

    if (server->auth_active) {
        if (light) cairo_set_source_rgb(cr, ZT_RGB_AUTH_FIELD_LIGHT);
        else cairo_set_source_rgb(cr, ZT_RGB_AUTH_FIELD_DARK);
        cairo_rectangle(cr, pad, auth_y, content_w, 42); cairo_fill(cr);
        char masked[100]; int count = 0;
        for (size_t i = 0; i < server->auth_len && count < 96; i++)
            if (((unsigned char)server->auth_password[i] & 0xc0) != 0x80) masked[count++] = '*';
        masked[count] = 0;
        cairo_set_source_rgb(cr, ink, ink, ink);
        draw_text(cr, masked, FONT_REGULAR, ZT_FONT_AUTH_INPUT, pad+12, auth_y, content_w-24, 42, false);
        /* (darker green, red and grey on the light panel, to be read) */
        if (server->auth_success) {
            if (light) cairo_set_source_rgb(cr, ZT_RGB_AUTH_OK_LIGHT);
            else cairo_set_source_rgb(cr, ZT_RGB_AUTH_OK_DARK);
        } else if (!server->auth_busy && strncmp(server->auth_status, "Enter", 5)) {
            if (light) cairo_set_source_rgb(cr, ZT_RGB_AUTH_ERR_LIGHT);
            else cairo_set_source_rgb(cr, ZT_RGB_AUTH_ERR_DARK);
        } else {
            if (light) cairo_set_source_rgb(cr, ZT_RGB_AUTH_HINT_LIGHT);
            else cairo_set_source_rgb(cr, ZT_RGB_AUTH_HINT_DARK);
        }
        draw_text(cr, server->auth_status, FONT_REGULAR, ZT_FONT_AUTH_STATUS, pad, auth_y+50, content_w, 24, false);
    }
	zt_buffer_show(server, &server->dialog_layer, buffer, cr, (int)w, (int)total_h);
}

void dialog_close(struct zt_server *server) {
	if (server->auth_active || !server->dialog_open) return;
	animate(server, &server->dialog_y, (float)-server->dialog_h, ZT_ANIM_DIALOG_CLOSE_MS, 0, false);
	server->dialog_open = false;
	damage(server);
}

void dialog_handle_action(struct zt_server *server, const char *act) {
	if (!act || !act[0]) return;
    if (!strcmp(act, "auth_submit")) { auth_submit(server); return; }
    if (!strcmp(act, "auth_cancel")) {
        send(server->auth_fd, "CANCEL\n", 7, MSG_NOSIGNAL);
        auth_finish(server); return;
    }
	wlr_log(WLR_INFO, "dialog: executing action '%s'", act);
	if (strcmp(act, "reboot_recovery") == 0) {
		pipe_tell("/run/ztoscoru.ctl", "reboot_recovery\n");
		run_detached("reboot", "recovery", NULL, NULL);
		run_detached("systemctl", "reboot", NULL, NULL);
		run_detached("/bin/sh", "-c", "sudo -n systemctl reboot --reboot-argument=recovery 2>/dev/null", NULL);
	} else if (strcmp(act, "stop_sensorhub") == 0) {
		pipe_tell("/run/ztoscoru.ctl", "stop_sensorhub\n");
		run_detached("/bin/sh", "-c",
			"touch /run/ztoscsf-sensorhub.stopped /run/sensorhub.stopped; "
			"sudo -n systemctl stop zrn-sensorhub.service ztoscsf-sensorhub.service zrnsensord.service ztoscsf-sensord.service 2>/dev/null",
			NULL);
		note_add(server, "ztOSCoreSensorFramework", "Sensor Hub Stopped", "Sensor hub has been stopped for this boot.");
	} else if (act[0] == '/' || strchr(act, ' ')) {
		run_detached("/bin/sh", "-c", act, NULL);
	}
}

void dialog_show(struct zt_server *server, const char *title, const char *text,
		const char *btn1, const char *act1, const char *btn2, const char *act2) {
    if (server->auth_active && (!act1 || strcmp(act1, "auth_submit"))) return;
	snprintf(server->dialog_title, sizeof(server->dialog_title), "%s", title ? title : "Dialog");
	snprintf(server->dialog_text, sizeof(server->dialog_text), "%s", text ? text : "");
	snprintf(server->dialog_btn1, sizeof(server->dialog_btn1), "%s", btn1 ? btn1 : "ok");
	snprintf(server->dialog_act1, sizeof(server->dialog_act1), "%s", act1 ? act1 : "dismiss");
	snprintf(server->dialog_btn2, sizeof(server->dialog_btn2), "%s", btn2 ? btn2 : "");
	snprintf(server->dialog_act2, sizeof(server->dialog_act2), "%s", act2 ? act2 : "");

	if (server->width == 0) return;

	draw_dialog(server);
	server->dialog_open = true;
	server->dialog_y = (float)-server->dialog_h;
	animate(server, &server->dialog_y, 0.0f, ZT_ANIM_DIALOG_OPEN_MS, 0, false);
	hap(server, HAP_TAP, HG_SYSTEM);
	damage(server);
}

#include "auth/prompt.c"

/* Remove user SDK/Android apps locally, or ask the authenticated package
 * manager to remove a Linux package that owns the app's desktop entry. */
void uninstall_item(struct zt_server *server, int index) {
	if (index < 0 || index >= server->n_items) {
		return;
	}
	struct app_item *it = &server->items[index];
	char target[160] = "", name[64], want[200];
	enum app_uninstall_kind kind = item_uninstall_target(it, target);
	if (kind == APP_REMOVE_NONE) return;
	snprintf(name, sizeof(name), "%s", it->name);
	int tile = tile_of(server, it->command);
	if (tile >= 0) {
		tile_unpin(server, tile);
	}
	if (kind == APP_REMOVE_SDK) {
		snprintf(want, sizeof(want), "ztos.%s", target);
		struct zt_toplevel *t;
		wl_list_for_each(t, &server->toplevels, link) {
			const char *app_id = t->xdg_toplevel->app_id;
			if (app_id && strcmp(app_id, want) == 0) wlr_xdg_toplevel_send_close(t->xdg_toplevel);
		}
		/* IDs are restricted to [a-z0-9._-], so they cannot add shell syntax. */
		char script[1200];
		snprintf(script, sizeof(script),
			"a='%s'; d=\"$HOME/.local/share/ztos\"; sleep 0.6; pkill -f \"$d/apps/$a\"; "
			"rm -f \"$d/apps/$a\" \"$HOME/.local/share/applications/$a.desktop\" "
			"\"$HOME\"/.local/share/icons/hicolor/*/apps/\"$a\".* \"$HOME/.local/state/ztos/$a.log\"*; "
			"rm -rf \"$d/data/$a\"", target);
		run_detached("/bin/sh", "-c", script, NULL);
	} else if (kind == APP_REMOVE_ANDROID) {
        const char *runtime = strstr(it->command, "--runtime ");
        char option[32];
        snprintf(option, sizeof(option), "--runtime=%s",
            runtime && !strncmp(runtime + 10, "waydroid", 8) ? "waydroid" : "atl");
        run_detached("ztos-android", "remove", target, option);
	} else {
		char script[512];
		snprintf(script, sizeof(script), "exec ztos-auth pacman -R --noconfirm -- '%s'", target);
		run_detached("/bin/sh", "-c", script, NULL);
	}
	wlr_log(WLR_INFO, "uninstall requested for '%s' (%s)", name, target);
	note_add(server, "System", "Removal started", name);
}

int volume_hide(void *data) {
	struct zt_server *server = data;
	if (server->volume_timer)
		wl_event_source_timer_update(server->volume_timer, 0);
	animate(server, &server->volume_y, (float)-banner_h(server), ZT_ANIM_VOL_HIDE_MS, 0, false);
	return 0;
}

/* Android rings for its calls at the ringer's level (and plays no sound of
 * its own for notifications): ztos-waydroid-recover settings. */
void waydroid_ringer(void) {
    run_detached("sudo", "-n", "/usr/local/libexec/ztos-waydroid-recover", "settings");
}

int volume_pip(void *data) {
    ui_sound(data, UIS_PIP);	/* once, at the level the keys came to rest on */
    waydroid_ringer();
    return 0;
}

void volume_step(struct zt_server *server, int by) {
    /* the stream is chosen on the first press; repeats keep it */
    if (!server->volume_repeat_by)
        server->volume_is_media = server->audio_known ? server->audio_active : server->media_playing;
    int *level = server->volume_is_media ? &server->volume : &server->ring_volume;
    int previous = *level, to = previous + by;
    *level = to < 0 ? 0 : to > VOLUME_MAX ? VOLUME_MAX : to;
    config_keep(server->volume_is_media ? "media_volume" : "ring_volume",
        (*level * 100 + VOLUME_MAX - 1) / VOLUME_MAX);
    if (server->screen_on) {
        outputs_refresh();	/* a headset may have come or gone: for the next look */
        draw_volume(server);
        animate(server, &server->volume_y, 0.0f, ZT_ANIM_VOL_SHOW_MS, 0, false);
        wl_event_source_timer_update(server->volume_timer,
            server->media ? ZT_TIMER_VOL_HIDE_MS : ZT_TIMER_VOL_HIDE_SHORT_MS);
    }
    if (server->volume_is_media) {
        char percent[16];
        snprintf(percent, sizeof(percent), "%d%%", *level * 100 / VOLUME_MAX);
        run_detached("wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", percent);
    }
    hap(server, !server->volume_is_media && previous > 0 && *level == 0 ? HAP_TAP : HAP_TICK, HG_SYSTEM);
    if (!server->volume_is_media && *level != previous) {
        /* the ringer at its new level, as Windows Phone does: one pip after
         * the keys stop, not one per step */
        wl_event_source_timer_update(server->volume_pip_timer, ZT_TIMER_VOL_PIP_MS);
    }
}

/* A held volume key steps on, as on a phone: after 400 ms, every 90 ms. */
int volume_repeat(void *data) {
    struct zt_server *server = data;
    if (!server->volume_repeat_by) {
        return 0;
    }
    int *level = server->volume_is_media ? &server->volume : &server->ring_volume;
    int before = *level;
    volume_step(server, server->volume_repeat_by);
    if (*level == before) {	/* at the end of the scale: no more ticks */
        server->volume_repeat_by = 0;
        return 0;
    }
    wl_event_source_timer_update(server->volume_repeat_timer, ZT_TIMER_VOL_REPEAT_MS);
    return 0;
}

/* What white becomes at a colour temperature, against 6500 K as (1, 1, 1):
 * the usual fit to the black-body curve. */
void tone_rgb(int kelvin, float rgb[3]) {
	double t = (kelvin < 1900 ? 1900 : kelvin > 6500 ? 6500 : kelvin) / 100.0;
	double g = (99.4708025861 * log(t) - 161.1195681661) / 255.0;
	double b = t <= 19 ? 0 : (138.5177312231 * log(t - 10) - 305.0447927307) / 255.0;
	double g0 = (99.4708025861 * log(65.0) - 161.1195681661) / 255.0;
	double b0 = (138.5177312231 * log(55.0) - 305.0447927307) / 255.0;
	rgb[0] = 1.0f;
	rgb[1] = (float)fmin(1.0, fmax(0.0, g / g0));
	rgb[2] = (float)fmin(1.0, fmax(0.0, b / b0));
}

/* Switch the display itself off or on. Off, nothing is drawn and no frames
 * are scheduled; the power key brings it back. */
void screen_set(struct zt_server *server, bool on) {
	if (!on) {
		server->dm_hidden = 1;	/* the DotMatrix home boots again when it is next seen */
		server->prox_blank = false;	/* dark already, or about to be: a proper off now */
	}
	if (!server->output || server->screen_on == on) {
		return;
	}
	/* nested, a disabled output is the window gone, with nothing left to
	 * wake it; and the Waydroid freeze below is not this machine's */
	if (!on && g_nested) {
		wlr_log(WLR_INFO, "nested: the screen stays on");
		return;
	}
	if (!on && server->auth_active) auth_finish(server);
	bool demoloop = demoloop_active();
	/* Freeze completes before the display-off transition can let zrn-sleepd
	 * enter SoC sleep. The configured keep_awake list is honored by the helper. */
	if (!on && !demoloop) {
		/* system() must reap this child to confirm completion. Other launch
		 * children normally auto-reap through the ignored SIGCHLD action. */
		waydroid_power_request("screen-off");
		struct sigaction previous, reap = { .sa_handler = SIG_DFL };
		sigemptyset(&reap.sa_mask);
		sigaction(SIGCHLD, &reap, &previous);
		int status = system("/usr/local/bin/ztos-waydroid-power screen-off");
		sigaction(SIGCHLD, &previous, NULL);
		if (status != 0) {
			wlr_log(WLR_ERROR, "Waydroid did not confirm screen-off freeze");
		} else {
			wlr_log(WLR_INFO, "Waydroid screen-off policy completed");
		}
	} else {
		const char *id = server->shown ? server->shown->xdg_toplevel->app_id : NULL;
		/* an Android app under the lock screen (lock() below) is not in front */
		bool locking = server->locked || (on && server->lock_enabled && server->width);
		if (on && server->locked) pc_status_refresh(server);
		waydroid_power_request(demoloop || (waydroid_window(id) && !locking) ? "active" : "idle");
		run_detached("ztos-waydroid-power", "sync", NULL, NULL);
	}
	if (on) {
		perf_tell("screen on\n");	/* clocks back up before the first frame */
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, on);
	if (!wlr_output_commit_state(server->output->wlr_output, &state)) {
		wlr_log(WLR_ERROR, "screen: could not switch the display %s", on ? "on" : "off");
		wlr_output_state_finish(&state);
		return;
	}
	wlr_output_state_finish(&state);
	server->screen_on = on;
	if (on) {
		server->screen_on_ms = now_ms() | 1;	/* (for the sensor's `instant`: rot_step) */
	}
	if (demoloop_active()) {
		char path[256];
		FILE *state = fopen(runtime_file(path, sizeof(path), "ztos-demoloop.screen"), "w");
		if (state) { fputs(on ? "on\n" : "off\n", state); fclose(state); }
	}
	if (on) {
		/* the panel comes back at its boot level otherwise: a flash */
		if (bl.mode == BL_TABLE && ramp.goal > 0.0) {
			ramp_snap(ramp.goal);
		} else {
			backlight_set(server->shade_brightness);
		}
	}
	wlr_log(WLR_INFO, "screen %s", on ? "on" : "off");
	if (!on) {
		server->volume_repeat_by = 0;
		wl_event_source_timer_update(server->volume_repeat_timer, 0);
		/* locked as it goes dark (lock_screen_off preserves KEYPAD with a partial PIN) */
		lock_screen_off(server);
		ui_sound(server, UIS_LOCK);
		perf_tell("screen off\n");
		pin_file_pages();	/* (what Start and its libraries use, kept through the idle) */
		if (server->wifi_suspend && wifi_up()) {
			server->wifi_suspended_by_sleep = true;
			run_detached("nmcli", "radio", "wifi", "off");
			server->wifi_bars = -1;
			server->wifi_read_ms = now_ms();
		}
	}
	if (on) {
		if (server->wifi_suspended_by_sleep) {
			server->wifi_suspended_by_sleep = false;
			run_detached("nmcli", "radio", "wifi", "on");
			server->wifi_read_ms = 0;
		}
		server->idle_armed_ms = 0;
		wl_event_source_timer_update(server->net_timer, ZT_TIMER_NET_TICK_MS);
		draw_status(server);	/* the clock moved on while it slept */
		shade_set_open(server, false);
		lock_screen_on(server);
		damage(server);
	}
}

