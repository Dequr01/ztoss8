#include "ztmetro_internal.h"
#include "zt_viewframe.h"

int orient_from_daemon(int edge_up, int current) {
	switch (edge_up) {
	case 0: return 0;
	case 90: return 90;	/* right edge up: top edge on the viewer's left */
	case 270: return 270;	/* left edge up: top edge on the viewer's right */
	default: return current;	/* 180 (upside down) and anything else: as it is */
	}
}

/* The turn between two orientations (stage 2 uses these; tune on the
 * device): how long a quarter turn and a half turn take, and the curve, a CSS
 * cubic-bezier(x1, y1, x2, y2) with a fast start. It starts on the frame after
 * the orientation arrives, with no delay of its own. */

/* Which apps turn with the phone (stage 4). An app in front that does not
 * keeps the whole screen upright, as a portrait-only app does on an iPhone.
 * By app_id; edit freely. Every Waydroid ("waydroid.*") and ATL window stays
 * upright whatever this says (app_turns). An app not listed: the ztOS SDK's
 * own ("zt*", "zrn*") stay upright until they are listed (their layouts were
 * made for 360 points), anything else (GTK, Qt, WebKit, foot) turns. */
static const struct {
	const char *app_id;
	bool turns;
} ROTATE_APPS[] = {
	/* ZrnMetroCore apps: the core lays them out again live (zmc_apply_resize) */
	{ "ztsettings", true },
	{ "ztstore", true },
	{ "ztdevices", true },
	{ "ztosial", true },
	{ "ztfiles", true },
	{ "ztpower", true },
	{ "ztsound", true },
	{ "ztcontacts", true },
	{ "ztmessages", true },
	{ "superscan", true },		/* the browser */
	/* upright only */
	{ "ztphone", false },
	{ "ztcamera", false },
	{ "ztzroovmusic", false },
	{ "zrndevtest", false },
	{ "ztwhatsapp", false },	/* for now */
};

/* Whether an app_id turns with the phone (see ROTATE_APPS): listed, its
 * entry; else not one of the SDK's own ("zt*", "zrn*"). */
static bool app_id_turns(const char *id) {
	for (size_t i = 0; id && i < sizeof(ROTATE_APPS) / sizeof(ROTATE_APPS[0]); i++) {
		if (!strcmp(id, ROTATE_APPS[i].app_id)) {
			return ROTATE_APPS[i].turns;
		}
	}
	return !(id && (!strncmp(id, "zt", 2) || !strncmp(id, "zrn", 3)));
}

/* The same for an app about to be launched, by its command: its program's
 * name stands for its app_id (as the SDK's own are named), Android's launcher
 * is upright. Corrected by app_turns once its window is there. */
bool command_turns(const char *command) {
	char name[128];
	if (!command || sscanf(command, "%127s", name) != 1) {
		return true;
	}
	const char *base = strrchr(name, '/');
	base = base ? base + 1 : name;
	if (!strcmp(base, "ztos-android") || !strncmp(base, "waydroid", 8) ||
			!strcmp(base, "android-translation-layer") || !strcmp(base, "atl")) {
		return false;
	}
	return app_id_turns(base);
}

/* Whether this window turns with the phone (see ROTATE_APPS). */
bool app_turns(struct zt_toplevel *toplevel) {
	const char *id = toplevel->xdg_toplevel->app_id;
	if (toplevel->android_runtime || (id && (!strncmp(id, "waydroid.", 9) || !strcmp(id, "Waydroid")))) {
		return false;	/* Waydroid and ATL: upright (their landscape is stage 7) */
	}
	for (size_t i = 0; id && i < sizeof(ROTATE_APPS) / sizeof(ROTATE_APPS[0]); i++) {
		if (!strcmp(id, ROTATE_APPS[i].app_id)) {
			return ROTATE_APPS[i].turns;
		}
	}
	return !(id && (!strncmp(id, "zt", 2) || !strncmp(id, "zrn", 3)));
}

/* the view's size, points */
int view_w(struct zt_server *server) {
	return server->orient % 180 ? server->height : server->width;
}
int view_h(struct zt_server *server) {
	return server->orient % 180 ? server->width : server->height;
}
/* and pixels (the output's, turned) */
__attribute__((unused)) int view_pw(struct zt_server *server) {
	struct wlr_output *o = server->output->wlr_output;
	return server->orient % 180 ? o->height : o->width;
}
__attribute__((unused)) int view_ph(struct zt_server *server) {
	struct wlr_output *o = server->output->wlr_output;
	return server->orient % 180 ? o->width : o->height;
}
/* where the bars are, in the view */
static int inset_top(struct zt_server *server) {
	return server->orient == 0 ? STATUS_H : 0;
}
int inset_bottom(struct zt_server *server) {
	return server->orient == 0 ? NAV_H : 0;
}
static int inset_left(struct zt_server *server) {
	return server->orient == 90 ? STATUS_H : server->orient == 270 ? NAV_H : 0;
}
static __attribute__((unused)) int inset_right(struct zt_server *server) {
	return server->orient == 90 ? NAV_H : server->orient == 270 ? STATUS_H : 0;
}
/* the area between the bars, in the view: the apps' room */
int area_x(struct zt_server *server) {
	return inset_left(server);
}
int area_y(struct zt_server *server) {
	return inset_top(server);
}
int area_w(struct zt_server *server) {
	return view_w(server) - inset_left(server) - inset_right(server);
}
int area_h(struct zt_server *server) {
	return view_h(server) - inset_top(server) - inset_bottom(server);
}

/* Landscape Start beside the apps' cover-flow (see "cover-flow"): the
 * cover-flow is what the apps' area has beyond one portrait screen's width,
 * on the viewer's left, as far in as split_t; Start the rest. Upright there
 * is no cover-flow. */
/* The split (Windows 8.1's dual screen): the cover-flow on the left, the
 * divider (CF_DIVIDER_W, dragged to resize), Start on the right. The
 * cover-flow's width is `split` in the config (CF_SPLIT_DEFAULT), kept
 * between CF_RAIL_MIN and what leaves Start CF_START_MIN; below CF_FLOW_MIN
 * it is the icon rail instead (see "the icon rail"). */
#define CF_START_MIN		180.0f
/* The split opens as the icon rail, CF_RAIL_W wide (the 46-point icons
 * turned 30 degrees, about 13 points either side), unless the cover-flow
 * was the last form chosen. A tap on the divider (within SLOP) changes the
 * form, to the width last used in the other one. */
double cf_w_max(struct zt_server *server) {
	return area_w(server) - CF_START_MIN - CF_DIVIDER_W;
}
/* a width kept to its form's side, clear of the change's hysteresis: the
 * rail below CF_FLOW_MIN - CF_MODE_HYST, the cover-flow above + */
float cf_form_w(struct zt_server *server, bool flow, float w) {
	float lo = flow ? CF_FLOW_MIN + CF_MODE_HYST + 1.0f : CF_RAIL_MIN;
	float hi = flow ? (float)cf_w_max(server) : CF_FLOW_MIN - CF_MODE_HYST - 1.0f;
	if (hi < lo) {
		hi = lo;
	}
	return w < lo ? lo : w > hi ? hi : w;
}
double cf_width(struct zt_server *server) {
	if (!(server->orient % 180)) {
		return 0;
	}
	return server->cf_w > 1 ? server->cf_w : 1;
}
double land_start_x(struct zt_server *server) {
	return area_x(server) + (cf_width(server) + CF_DIVIDER_W) * server->split_t;
}
double land_start_w(struct zt_server *server) {
	return area_w(server) - (cf_width(server) + CF_DIVIDER_W) * server->split_t;
}
/* landscape Start's block pitch: a portrait screen of tiles less its side
 * margins, and one gutter, so that blocks join as one sheet */
double land_block_w(struct zt_server *server) {
	double gutter = round(server->width * 0.02);
	return server->width - 4 * gutter + gutter;
}

/* The action centre: upright, the panel the screen's height less the nav
 * bar, pulled down that far; turned, a side sheet one portrait screen wide
 * and the view's height, pulled across from the status bar's side (the same
 * pull on the glass: away from the status bar) its width. */
double shade_travel(struct zt_server *server) {
	/* (turned: its full width uncovered, and its bar beyond it, as upright
	 * the bar is the panel's last SHADE_HANDLE) */
	return server->orient ? (double)server->width + SHADE_HANDLE : (double)(server->height - NAV_H);
}
double shade_panel_h(struct zt_server *server) {
	return server->orient ? (double)view_h(server) : (double)(server->height - NAV_H);
}
/* the side sheet's left edge in the view: by the status bar, on whichever
 * side it is */
double shade_sheet_x0(struct zt_server *server) {
	return server->orient == 270 ? view_w(server) - inset_right(server) - server->width : inset_left(server);
}

/* A point on the glass (output points) in the view, and back. */
void phys_to_view(struct zt_server *server, double px, double py, double *vx, double *vy) {
	switch (server->orient) {
	case 90: *vx = py; *vy = server->width - px; break;
	case 270: *vx = server->height - py; *vy = px; break;
	default: *vx = px; *vy = py; break;
	}
}

static __attribute__((unused)) void view_to_phys(struct zt_server *server, double vx, double vy, double *px, double *py) {
	switch (server->orient) {
	case 90: *px = server->width - vy; *py = vx; break;
	case 270: *px = vy; *py = server->height - vx; break;
	default: *px = vx; *py = vy; break;
	}
}

/* server->frame for the orientation in place: view points to output points.
 * Upright it is the identity and is not multiplied in at all (frame_ident).
 * (The turn between two orientations will set frames of its own: stage 2.) */
void frame_set(struct zt_server *server) {
	float *m = server->frame;
	memset(m, 0, 16 * sizeof(float));
	m[10] = m[15] = 1.0f;
	switch (server->orient) {
	case 90:	/* px = -vy + W, py = vx */
		m[1] = 1.0f;
		m[4] = -1.0f;
		m[12] = (float)server->width;
		break;
	case 270:	/* px = vy, py = -vx + H */
		m[1] = -1.0f;
		m[4] = 1.0f;
		m[13] = (float)server->height;
		break;
	default:
		m[0] = m[5] = 1.0f;
		break;
	}
	server->frame_ident = server->orient == 0;
}

/* What is drawn from here on is in the view frame (view_begin), or on the
 * glass again (view_end): the bars, the lock, the splash. */
void view_begin(struct zt_server *server) {
	server->frame_on = true;
}
void view_end(struct zt_server *server) {
	server->frame_on = false;
}

/* glScissor for a rectangle of the view, in the view's PIXELS with row 0 at
 * its top (as the output's scissors are here). Upright it is exactly
 * glScissor(x, y, w, h); turned, the same rectangle of the glass. */
__attribute__((unused)) void scissor_view(struct zt_server *server, int x, int y, int w, int h) {
	struct wlr_output *o = server->output->wlr_output;
	switch (server->orient) {
	case 90:	/* view x runs down the glass, view y from its right edge */
		glScissor(o->width - (y + h), x, h, w);
		break;
	case 270:	/* view x runs up the glass, view y from its left edge */
		glScissor(y, o->height - (x + w), h, w);
		break;
	default:
		glScissor(x, y, w, h);
		break;
	}
}

