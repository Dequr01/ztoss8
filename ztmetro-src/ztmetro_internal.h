#ifndef ZTMETRO_INTERNAL_H
#define ZTMETRO_INTERNAL_H

// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * ztMETRO: a Wayland compositor and shell for a touch phone, in the manner of
 * the Windows Phone 8.1 Start screen.
 *
 * One process. Start, the status bar, the nav bar and the on-screen keyboard
 * are drawn by the compositor itself, so nothing but the running app talks
 * Wayland while the phone is in use.
 *
 * Rendering is our own: every tile, bar, key sheet and app surface is a
 * textured quad with a 4x4 model matrix, drawn with OpenGL ES 2 under one
 * perspective projection into the output's swapchain buffer. That is what
 * lets tiles tilt and whole screens swing; a 2D scene graph cannot. Text and
 * glyphs are drawn once with cairo and pango and kept as textures. Frames are
 * rendered only while something is damaged or animating.
 *
 * Screen model: Start is always there, underneath. An app, when one is shown,
 * fills the area between the status bar and the nav bar (or the keyboard).
 *
 *   tap a tile                  launch the app, or return to it if it runs
 *   drag on Start               scroll the tiles
 *   nav bar: back               Escape to the app; long press: next running app
 *   nav bar: Start              back to Start (the app keeps running)
 *   nav bar: search             show or hide the keyboard (until search exists)
 *   left edge, swipe right      close the app
 *
 * Built on wlroots 0.20; the xdg-shell plumbing follows wlroots' tinywl.
 */
#define _GNU_SOURCE
#include "core/zrnboard.h"
#include "passcoded/passcode-proto.h"
#ifdef HAVE_ZTOS_IAL
#include <ztos-ial.h>
#endif
#include "retro/dm-launcher.h"
#include "retro/dm-chrome.h"
#include "demoloop/stop-key.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/wait.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <ctype.h>
#include <cairo.h>
#include <librsvg/rsvg.h>
#include <linux/input.h>
#include <linux/netlink.h>
#include <pango/pangocairo.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/wayland.h>
#include <wlr/config.h>
#if WLR_HAS_X11_BACKEND
#include <wlr/backend/x11.h>
#endif
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/render/allocator.h>
#include <wlr/render/egl.h>
#include <wlr/render/gles2.h>
#include <wlr/render/swapchain.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/render/dmabuf.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_touch.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <wlr/version.h>
#include <xkbcommon/xkbcommon.h>

/* the Makefile's, from VERSION and git */
#ifndef ZTMETRO_VERSION
#define ZTMETRO_VERSION "unknown"
#endif
#ifndef ZTMETRO_COMMIT
#define ZTMETRO_COMMIT ""
#endif


/* All layout below is in logical points; the output scale turns them into pixels. */
#define STATUS_H	28	/* status bar */
/* the nav bar: none on phones with their own back, Start and search keys */
#define NAV_BAR_H	40
extern int nav_h;
#define NAV_H		nav_h
#define DEFAULT_KEY_HEIGHT 56
#define KEY_GAP		3	/* between keys: the gap is the border */
#define TERM_ROW_H	38	/* the Esc / Tab / Ctrl / arrows row for terminals */
/* The action centre comes down over everything but the nav bar. */
#define SHADE_HANDLE	16	/* the bar along the bottom */
#define SHADE_MAX_H	(shade_travel(server))	/* (how far it is pulled: shade_travel) */
#define SHADE_MS	220	/* Lumia-snappy settling after the finger lets go */
#define SCREEN_TIMEOUT_S 60	/* idle time before the screen sleeps, by default */
#define TOP_PAD		14	/* Start: above the first row */
#define MAX_UNITS	8	/* Start: the most small tiles a row can hold */
#define EDGE		18	/* how close to the glass edge a system gesture starts */
#define SWIPE		56	/* how far a system gesture has to travel */
#define SLOP		8	/* movement that turns a tap into a drag */
#define LONG_PRESS_MS	450
/* A tile or row leans in only once the finger has stayed put this long: shown
 * at once, the start of every scroll pressed the tile under it first */
#define PRESS_DELAY_MS	80
#define PEEK_H		(STATUS_H + 22)	/* the status bar held: its second line too */
#define PEEK_HOLD_MS	320	/* how long a finger rests on it first */
#define PEEK_STAY_MS	3000	/* and how long it stays after the finger lifts */
#define MAX_TILES	64
#define BOARD_MARGIN	16
#define MAX_ITEMS	640	/* the app list: every application, and the letters between */
#define MAX_GLYPHS	640
#define MAX_STARTED	48
#define GLYPH_PX	192	/* a glyph made by ztapps, pixels each way */
/* The app list, as measured on the Lumia (0:175 of the capture, 506 px of
 * screen to our 360 points): the column starts 80 points in, each square is
 * 45, one row to the next 55, the first square's top 17 below the status bar;
 * a letter is an outline of the accent colour with the letter in its corner. */
#define LIST_ICON	45
#define LIST_ROW_H	55
#define LIST_LEFT	80
#define LIST_TOP	17
#define ROUND		31	/* the round buttons: search on the list, the arrow on Start */
#define SEARCH_X	51	/* the search button's middle, from the left */
#define SEARCH_BOX_H	40	/* the box typed into while searching the list */
#define SEARCH_BOX_Y	(STATUS_H + 12)
#define LIST_SPAN	110.0f	/* a row turns in and out as a tile this wide would */
/* Scrolling with weight. Let go, a list coasts and loses its speed by e every
 * SCROLL_TAU_MS; past either end it follows the finger at a third of the
 * finger's speed and is drawn back by a spring that does not bounce. */
#define SCROLL_TAU_MS	380.0f
#define SCROLL_RESIST	0.35
#define SCROLL_MAX_V	7.0f	/* points per ms */
#define SCROLL_EDGE_V	1.4f	/* the most it may carry past an end */
#define SPRING_W	0.016f	/* per ms: back in place in about a quarter of a second */
#define PAGE_MS		300	/* Start and the app list changing places */
#define PAGE_FLICK_V	0.35f	/* points per ms across: a flick, whatever the distance */
#define EDIT_MS		180
#define BADGE		32	/* the round buttons on a tile being edited */
#define MENU_H		62
#define MAX_TOUCH	10
#define MAX_CARDS	8	/* apps in the switcher */
#define VOLUME_H	58
#define MEDIA_H		74	/* what is playing, and its buttons, under the volume */
#define OUTPUT_H	44	/* where the sound goes, at the banner's foot: tap for the next */
#define TOAST_H		58	/* a notification's banner, where the volume's goes */
#define TOAST_MS	4500
#define MAX_NOTES	12
#define STATUS_IN_MS	150	/* a status icon growing from its middle */
#define STATUS_OUT_MS	70	/* and going: a frame or two, as on the phone */
#define VOLUME_MAX	30
#define CARD_SCALE	0.6f	/* a card against the app at full size */
#define CARD_GAP	18
#define SWITCH_MS	260
#define MAX_KEYS	48
#define MAX_ANIMS	96

/* Motion, in milliseconds and degrees. Starting values, to be tuned by eye. */
#define FOV_DEG		34	/* vertical field of view of the one projection */
/* the press, as everywhere (ZMC_TILT_* in core/zrnmetrocore.h) */
#define TILT_DEG	14	/* how far a pressed tile leans toward the finger */
const char *torch_sysfs_path(void);
int torch_sysfs_level(void);
#define TORCH_PATH	torch_sysfs_path()
#define TORCH_LEVEL	torch_sysfs_level()
#define TILT_IN_MS	70
#define TILT_OUT_MS	200	/* back up on Log(10) (Windows Phone's TiltUp) */
#define MAGNET_RANGE	188.0	/* points: WP's 250 px threshold on its 480-px-wide screen */
#define MAGNET_SINK	0.12	/* how far a tile pressed at its middle shrinks (WP: 88 px deep) */
/* Turns round the screen's left edge; positive takes the right-hand side
 * away from the viewer. As on a Lumia (screen capture, 60 fps): whatever
 * arrives comes from behind and swings forward into place; what leaves swings
 * toward the viewer going forward (launching) and away going back (closing). */
#define TURN_OUT_DEG	80	/* Start's tiles leaving, and an app closing */
#define TURN_IN_DEG	80	/* an app arriving, from behind */
/* Start's tiles turn on their own left edges, with depth (see render_frame) */
/* Leaving (the Lumia's Office launch at 0:06.3, the same tiles tracked): a
 * tile turns on its left edge, its right edge toward the viewer, 10 then 25
 * then 40 degrees over three frames; grows about a tenth; is swept to the
 * left, some 24 px of the Lumia's 508 on the left of the screen and 50 on the
 * right; and is gone. Rows from the bottom up 50 ms apart, the left of two
 * neighbours 50 ms after the right, the tapped tile alone at the end. */
#define TILE_OUT_DEG	88.0f	/* edge-on as it ends: it is seen to swing out, not to fade (was 45) */
#define TILE_OUT_DEPTH	0.09f	/* this share of the eye's distance closer */
/* A leaving tile's life: 85 ms swung it out about twice as fast as a returning
 * one turns flat (88 deg ease-in, peak 2.1 deg/ms, against ~1.1 coming back),
 * and with the pivot on the view's left edge the right column flew off; the
 * owner felt launches faster than closes (2026-11-21). 180 ms brings the peak
 * to ~1.0 deg/ms. The return is now this launch backwards, one life for
 * both: `tilems out N` (or `in`). */
extern float g_tile_out_ms;
#define TILE_OUT_LIFE_MS	g_tile_out_ms
#define TILE_OUT_SWEEP_L	0.047f	/* swept left, shares of the screen's width: */
#define TILE_OUT_SWEEP_R	0.098f	/* at its left edge, and at its right */
#define TILE_TAPPED_WAIT_MS	80.0f	/* the tapped tile on its own before it goes */
#define TILE_TAPPED_LIFE_MS	(g_tile_out_ms * (55.0f / 85.0f))	/* and its own, quicker, exit (scaled with the others) */
#define TILE_IN_DEG	69.8f	/* arriving: turned this far away at first */
#define TILE_IN_DEPTH	0.182f	/* and this share of the eye's distance behind the screen */
#define TILE_ROW_MS	50.0f	/* each row after the one below */
#define TILE_LAST_LATE_MS 70.0f	/* the top left tile, the last one: this much after its turn */
#define TILE_LEFT_MS	51.0f	/* the left of two neighbours after the right */
#define TILE_SMALL_EARLY_MS	33.0f	/* a small tile sets off this much sooner */
/* imperfection, per tile and per return: when it sets off, its speed, and
 * how far it swings past its place */
#define TILE_JITTER_MS	6.0f
#define TILE_JITTER_SPEED	0.05f
#define TILE_JITTER_TRAVEL	0.15f
/* Off a 30 fps recording of the phone: Start is gone eight or nine frames
 * after it starts to leave, each tile taking three or four of them, and the
 * screen is black for a few frames before what comes next. */
/* Launching and closing, timed from a Lumia 820's screen capture at 60 fps:
 * tiles out from the bottom row up ~270 ms and the tapped one ~130 ms after,
 * black ~110 ms, the app in ~300 ms; closing, the app out ~250 ms, black
 * ~150 ms, the tiles in from the bottom row up ~270 ms. */
/* The launch slowed to about 1.4x as a whole (the owner, 2026-11-21): the
 * whole launch ~1.4x: the gap 110 -> 170, the app's swing 350 -> 520; `tilems gap N`, `tilems app N` */
extern float g_turn_gap_ms, g_app_in_ms;
#define TURN_GAP_MS	((uint32_t)g_turn_gap_ms)	/* black between Start leaving and an app arriving */
#define BACK_GAP_MS	TURN_GAP_MS	/* black between an app leaving and Start returning: the launch's gap (was 150) */
#define APP_IN_MS	((uint32_t)g_app_in_ms)	/* an app swinging in from behind */
#define APP_OUT_MS	250	/* and out, backward: away from the viewer */
#define OSK_MS		200
#define LAUNCH_WAIT_MS	30000	/* allow cold starts and D-Bus activation to map a window */

#define FONT_LIGHT	"Segoe UI Light, Selawik Light, Open Sans Light, sans-serif"
#define FONT_SEMILIGHT	"Segoe UI Semilight, Selawik Semilight, Open Sans, sans-serif"
#define FONT_REGULAR	"Segoe UI, Selawik, Open Sans, Noto Sans, sans-serif"
#define FONT_SEMIBOLD	"Segoe UI Semibold, Selawik Semibold, Open Sans Semibold, sans-serif"

enum tile_size { TILE_SMALL, TILE_MEDIUM, TILE_WIDE };

/* Something the shell drew, as a texture. */
struct zt_layer {
	GLuint tex;
	int pw, ph;		/* pixels drawn */
	int tw, th;		/* pixels of the texture, padded */
	int alloc_tw, alloc_th;	/* dimensions last allocated on the GPU */
	double w, h;		/* points */
};

struct tile {
	enum tile_size size;
	uint32_t color;		/* 0xRRGGBB */
	char label[48];
	char icon[72];		/* one of the line glyphs in draw_icon(), or "@" and a glyph
				 * ztapps made from the application's own icon */
	char color_name[16];	/* as written in the tiles file */
	char command[256];
	double x, y, w, h;	/* placed, in points, relative to the Start content */
	int row, col;		/* its grid cell, for the turnstile's stagger */
	/* the cell it was put in, upright (has_pos): kept there by place_tiles
	 * while it is free; from the tiles file's "at ROW COL", or set when
	 * Start is rearranged. Without one it goes in the first free place. */
	int want_r, want_c;
	bool has_pos;
	struct zt_layer layer;
	float tilt_x, tilt_y;	/* degrees, toward the finger pressing it */
	float press;		/* scale, 1 at rest */
	/* drawn this far from its place: under the finger moving it, or on its
	 * way to a new place after the others were moved about */
	float off_x, off_y;
	bool held;
	double px, py;		/* where it was drawn before a rearrangement */
	/* drawn afresh every time Start comes back, each -1..1: when this tile
	 * sets off, how fast it comes and from how far. Nothing lands twice
	 * the same way. */
	float jit_start, jit_speed, jit_travel;
	/* live: a back face, as a Windows Phone Flip tile has, from
	 * $XDG_RUNTIME_DIR/ztos-live/<its command's name> (see live_read) */
	bool live;
	char live_title[48], live_lines[3][128];
	int live_count;
	/* and the rest of what a signal can carry (see "tile signals" below) */
	char live_value[32], live_badge[16], live_image[256];
	int live_progress;	/* 0..100, -1: none */
	bool sig_builtin;	/* the shell itself feeds this one (power), not a file or `signal` */
	bool front_stale, back_stale;	/* changed while it was off the screen */
	double back_x, back_y, back_w;	/* where the back's lines go: after a picture, after a value */
	/* back lines too long for the tile, each drawn on its own to sweep
	 * across (see draw_tile_back and the tile loop) */
	struct zt_layer sweep_layer[3];
	double sweep_w[3];		/* the whole line, points; 0: it fits */
	uint32_t sweep_since;		/* when the back last came round */
	int64_t live_mtime;	/* ns: an app may write twice in a second */
	struct zt_layer back_layer;
	float flip;		/* degrees about its horizontal axis: 0 front, 180 back */
	uint32_t next_flip_ms;
};

enum app_uninstall_kind { APP_REMOVE_NONE, APP_REMOVE_SDK, APP_REMOVE_ANDROID, APP_REMOVE_PACKAGE };

/* One line of the app list: an application, or the letter above a group. */
struct app_item {
	bool header;
	char name[64];
	char key[72];		/* its glyph (see ztapps), "-" when it has none */
	char command[256];
	char desktop_path[768];
	double y;		/* in the list, points */
	double y0;		/* and where it is when nothing is searched for */
	bool hidden;		/* not among what is searched for */
	struct zt_layer layer;	/* drawn while it is near the screen */
	float tilt_x, tilt_y, press;
};

struct glyph {
	char key[72];
	cairo_surface_t *surface;	/* A8; NULL: looked for and not there */
};

/* What was started from a tile or the list, to bring it forward instead of
 * starting it twice. */
struct started {
	char command[256];
	pid_t pid;
};

struct zt_server;

struct zt_toplevel {
	struct wl_list link;	/* zt_server.toplevels, most recently shown first */
	struct zt_server *server;
	struct wlr_xdg_toplevel *xdg_toplevel;
	bool mapped;
    bool background_hidden;
	bool introduced;	/* it has been in front before */
	bool android_runtime;	/* resize Android layouts above the keyboard */
	bool waydroid_ime;	/* Android IME visibility drives the host keyboard */
	bool waydroid_boot;	/* temporary boot surface, never an app */
	uint32_t commit_ms;	/* when it last committed a buffer */
	char launch_command[256];	/* survives launcher exit / D-Bus handoff */
	/* an SDK app, first time up: kept out of sight behind "Loading..." until
	 * it says "ready" (its pages built, its entrance prepared), so that its
	 * start-up work never shares the processor with an animation on screen */
	bool awaiting;
	uint32_t awaiting_since;
	int sent_h;		/* the height it was last asked to take */
	int sent_w;		/* and the width (the view's content width: see "the view frame") */
	int conf_orient;	/* the orientation that size was for */
	uint32_t size_serial;	/* the configure that turned it */
	bool rot_pending;	/* turned and not yet drawn at the new size: shown fitted (app_draw_fit) */
	uint32_t rot_sent_ms;	/* when that configure went */
	struct wl_listener map, unmap, commit, destroy;
};

struct zt_popup {
	struct wlr_xdg_popup *xdg_popup;
	struct wl_listener commit, destroy;
};

struct zt_decoration {
	struct wl_list link;
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct wl_listener request_mode, destroy;
};

/* Every wl_surface: told which output it is on, and watched for commits. */
struct zt_surface {
	struct zt_server *server;
	struct wlr_surface *surface;
	struct wl_listener commit, destroy;
};

struct zt_anim {
	bool active;
	float *value;
	float from, to;
	uint32_t start, duration;	/* ms */
	bool linear;			/* otherwise exponential ease-out */
	bool rev_ease;			/* that ease-out run backwards in time (an ease-in): animate_rev */
	float overshoot;		/* >0: a back-ease-out, past the target then back */
	float wplog;			/* >0: Windows Phone's Log(weight) interpolation */
	bool queued;			/* set off after another on the same value: starts from where that left it */
};

struct zt_text_input {
	struct wl_list link;
	struct zt_server *server;
	struct wlr_text_input_v3 *input;
	struct wl_listener enable, disable, destroy, commit;
};

struct zt_keyboard {
	struct wl_list link;
	struct zt_server *server;
	struct wlr_keyboard *wlr_keyboard;
	struct wl_listener modifiers, key, destroy;
};

struct zt_touch_device {
	struct zt_server *server;
	struct wlr_touch *touch;
	struct wl_listener down, up, motion, cancel, destroy;
};

/* A mouse (or an emulator's pointer) taken as a finger: the left button
 * touches, moving drags, letting go lifts. Where it is, in points. */
#define POINTER_TOUCH_ID	900
struct zt_pointer_device {
	struct zt_server *server;
	struct wlr_pointer *pointer;
	struct wl_listener motion, motion_absolute, button, destroy;
};

enum shell_style { STYLE_METRO, STYLE_DOTMATRIX };
enum shell_theme { THEME_DARK, THEME_LIGHT };	/* Metro's light/dark (SDK Z_THEME_*); DotMatrix ignores it */
extern const int *g_style;
extern const int *g_palette;
bool dots(void);


enum touch_role {
	ROLE_NONE,
	ROLE_CLIENT,	/* forwarded to the app under the finger */
	ROLE_START,	/* tapping or scrolling the Start screen */
	ROLE_CLOSE,	/* started at the left edge over an app */
	ROLE_NAV,	/* on the nav bar */
	ROLE_LOCK,	/* on the lock screen */
	ROLE_SWITCH,	/* among the app switcher's cards */
	ROLE_KEY,	/* on the keyboard */
	ROLE_CURSOR,	/* holding the keyboard cursor dot */
	ROLE_SHADE,	/* dragging or interacting with the status bar shade / Action Center */
	ROLE_MENU,	/* while the app list's menu is open */
	ROLE_BOARD,	/* while the app list's letters are up */
	ROLE_HYPER,	/* on Hyperscan, the search over everything */
	ROLE_RETRO,	/* on a ztRetrofit style's home (the DotMatrix launcher) */
	ROLE_COVER,	/* on landscape Start's cover-flow (or its icon rail) */
	ROLE_DIVIDER,	/* the split's divider, dragged */
};

struct touch_point {
	bool used;
	int32_t id;
	enum touch_role role;
	double x0, y0, x, y;	/* points, in the view frame (see "the view frame"):
				 * the same as the output's while the screen is upright */
	double px0, py0, px, py;	/* and on the glass itself, output coordinates: the
				 * bars, the lock and the action centre's pull use these */
	double ox, oy;		/* where on its surface it went down */
	double fit;		/* and how much smaller that app is shown */
	int axis;		/* in the switcher: 0 undecided, 1 along the row, 2 down */
	bool moved;
	double scroll0;
	int index;		/* nav button, key, tile or list row it went down on */
	bool long_pressed;
	/* on Start and the app list */
	bool on_list;
	float page0;
	float vx, vy;		/* how fast the finger is going, points per ms */
	double lx, ly;
	uint32_t t_last, down_ms;
	bool holding;		/* it has hold of the scrolling */
	double rs_t[2], rs_c[2];	/* its last two positions along the scroll and when (ms): */
	int rs_n;		/* touch_resample's, how many of them there are */
	bool dragging;		/* it carries the tile being edited */
	double gx, gy;		/* where on that tile it took hold */
	int badge;		/* 1 unpin, 2 resize: the button it went down on */
	bool press_shown;	/* its tile or row has leant in (PRESS_DELAY_MS) */
};

/* ---- the on-screen keyboard's keys ---------------------------------------- */

enum key_action {
	ACT_CHAR,	/* sends keycode, with shift when the key says so */
	ACT_SHIFT, ACT_PAGE, ACT_CTRL, ACT_ALT, ACT_EMOJI,
};

struct osk_key {
	const char *label;	/* what is drawn; NULL: draw the icon instead */
	const char *icon;
	uint32_t keycode;	/* evdev code */
	bool shift;		/* needs shift on a US layout */
	enum key_action action;
	double weight;		/* width relative to a letter key */
	double x, y, w, h;	/* placed, points, relative to the keyboard */
};

/* left to right, as on the phone it follows: back, Start, search */
enum nav_button { NAV_BACK, NAV_START, NAV_SEARCH };

struct zt_output {
	struct zt_server *server;
	struct wlr_output *wlr_output;
	struct wl_listener frame, request_state, destroy, present;	/* TRACE-ZWA present */
	struct wlr_buffer *last_submitted; /* identity only; never dereferenced */
};

/* One bar's strip of the frame, for the frosted look over Start and the list:
 * the strip as drawn (the bar and a margin inside it for the blur to read),
 * and two quarter-size buffers it is brought down and blurred in. The blur
 * ends in tex[0]. `sig` is what was under it when it was last blurred. */
struct frost_strip {
	GLuint src, tex[2], fbo[2];
	int w, h, qw, qh;	/* pixels: the strip, and the quarter */
	uint32_t sig;
	bool valid;		/* tex[0] holds the blur of `sig` */
	bool checked;		/* the first copy into it went through */
	uint32_t made;		/* frost_frame when it was blurred */
	GLuint src_fbo;		/* src as a target: what lies under the bar drawn into it again */
	GLuint down_tex, down_fbo;	/* the quarter-size picture before its blur */
};
extern uint32_t frost_frame;

struct zt_server {
	struct wl_display *wl_display;
	struct wl_event_loop *loop;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_output_layout *output_layout;
	struct zt_output *output;
	float scale;
	float size_step;	/* Settings' display size: 0.875, 1 or 1.125 of the automatic scale */
	/* what every colour drawn this frame is multiplied by: the software
	 * brightness and the colour temperature (see frame_tint) */
	float tint[3];
	/* the display driver waits for the GPU's fences before it shows a buffer
	 * (implicit sync): a frame is flushed, not finished, before it goes */
	bool implicit_sync;
	int width, height;	/* of the output, in points */
	/* Screen rotation (see "the view frame"). The output is never transformed:
	 * the bars stay on the glass's short edges and what lies between them is
	 * drawn through `frame`, from the view's points to the output's. */
	int orient;		/* 0, 90 or 270: what the layout is laid out for (stage 0: always 0) */
	int orient_sensor;	/* what ztoscsf-sensord last said, as an orient value; -1: nothing yet */
	int orient_forced;	/* `orient N` on the control pipe; -1: auto (the sensor) */
	bool frame_on;		/* the quads being drawn are in the view frame */
	/* The action centre pulled down: what is behind it (Start or an app)
	 * goes back by shade_scale about the screen's middle and dims by up to
	 * shade_dim, both with the pull (ctl "shadefx scale X dim Y"). recede is
	 * this frame's scale, applied to every quad while recede_on. */
	float shade_scale, shade_dim, recede;
	bool recede_on;
	bool frame_ident;	/* the frame is the identity (upright): nothing is multiplied in */
	float frame[16];	/* view points to output points */
	/* the turn between two orientations (see "the turn") */
	bool rotation_enabled;	/* config `rotation`: the sensor's orientation is followed at all */
	bool rotation_lock;	/* config `rotation_lock`: the ROTATION LOCK quick action (upright) */
	int rot_told;		/* what ztoscsf-sensord was last told: -1 nothing, 0 off, 1 on */
	bool rot_instant;	/* the sensor's last line said `instant`: no animation for it */
	uint32_t screen_on_ms, unlock_ms;	/* when the screen last came on, and was last unlocked */
	int rot_phase;		/* ROT_IDLE, ROT_SNAP (copy this frame), ROT_TURN */
	int rot_next;		/* ROT_SNAP: the orientation it goes to */
	int rot_from;		/* ROT_TURN: from this orientation (to is `orient`) */
	float rot_w0, rot_h0;	/* the apps' area the old orientation had, view points */
	float rot_t;		/* 0..1 through the turn, by the clock (linear; eased when drawn) */
	bool rot_snap_ok;	/* this frame's picture went into rot_tex */
	bool rot_snap_early;	/* this ROT_SNAP frame's copy made from the last frame shown */
	GLuint rot_tex;		/* the old picture of the area between the bars (allocated once) */
	int rot_tw, rot_th;	/* its pixels */
	bool rot_tex_failed;	/* no texture or no copy here: every turn is instant */
	struct zt_toplevel *rot_wait;	/* ROT_FREEZE: the app in front, being laid out anew */
	struct wl_event_source *rot_timer;	/* ROT_FREEZE: how long it is waited for */
	struct wl_event_source *rot_recheck;	/* a turn held back: looked at again (rot_waiting) */
	struct wl_event_source *rot_prep_timer;	/* the landscape photo and rot_tex, made while idle */
	int rot_prep_fd;		/* the photo's thread says it is done */
	struct wl_event_source *rot_prep_source;
	/* landscape Start with apps open: their cover-flow on the viewer's left
	 * (see "cover-flow"); split_t 0 Start alone, 1 split */
	float split_t;
	struct zt_toplevel *cf_cards[MAX_CARDS];
	struct zt_toplevel *cf_band_of[MAX_CARDS];	/* whose band cf_band[i] shows */
	struct zt_layer cf_band[MAX_CARDS];	/* the label along a card's foot: icon and name */
	float cf_band_side;		/* the card side the bands were made for */
	int cf_n;
	float cf_x, cf_v, cf_to;	/* the card in the middle (fractions while moving), its speed, where it settles */
	float cf_stage_t;		/* the cover-flow's black stage: 0 none, 1 there (with split_t) */
	/* the split's divider (Windows 8.1's snap bar): its place, dragged */
	float cf_w;			/* the cover-flow's width, points (config `split`); live while dragged */
	float cf_w_v, cf_w_to;		/* let go past an end: its spring back */
	bool cf_w_moving;
	/* the width last used in each form (config `split`, `split_rail`) and
	 * the form last chosen (`split_mode`: rail unless cover-flow was) */
	float cf_w_flow, cf_w_rail;
	bool cf_flow_kept;
	bool cf_sweep_landing;		/* tapped into the cover-flow: the sweep once it lands */
	struct zt_layer cf_divider;	/* the bar, made once per theme */
	int cf_divider_theme;		/* the theme it was made in; -1 none */
	/* narrower than the cover-flow can be: the icon rail */
	bool cf_rail;
	float rail_t;			/* 0 cover-flow, 1 icon rail */
	double rail_scroll;
	float rail_v;
	struct zt_layer cf_icon[MAX_CARDS];	/* each open app's icon, for the rail */
	struct zt_toplevel *cf_icon_of[MAX_CARDS];
	bool cf_icon_mip[MAX_CARDS];	/* its mipmaps made (a power-of-two texture) */
	float cf_ramp_side, cf_ramp_len;	/* a reflection being drawn: its fade (cf_ramp) */
	GLuint cf_sheen_tex;		/* a card's sleeve sheen (white, top corner, gone by half way) */
	GLuint cf_fade_tex;		/* black, none at one end to all at the other: the reflection's fade */
	bool cf_moving;
	int cf_drop_card;		/* the one pulled up to close, or -1 */
	float cf_drop;
	/* the landscape launch (Windows 8.1's): what was tapped flips over to
	 * the app as it grows to its area (see "the launch flip") */
	bool lf_on;
	int lf_kind, lf_index;		/* LF_TILE, LF_ITEM, LF_CARD; which */
	struct zt_toplevel *lf_card;	/* LF_CARD: its window */
	float lf_t;			/* 0..1 by the clock, eased when drawn */
	float lf_x, lf_y, lf_w, lf_h;	/* what was tapped, view points */
	uint32_t lf_color;		/* the splash's colour */
	float lf_splash;		/* the splash over the app: 1 until its first frame, then fading */
	struct zt_layer lf_icon;	/* the splash's icon, made at the tap */
	float alpha_mul;		/* every quad's opacity times this (1 but under a launch flip) */
	uint32_t lf_hold_ms;		/* the flip over and the app not yet drawn at its size: since */
	struct wl_event_source *lf_timer;	/* how long that is held at most (LAUNCH_HOLD_MS) */
	struct zt_toplevel *cf_prepared;	/* the cover-flow's middle window, already asked for its landscape size */
	int lf_src_kind, lf_src_index;	/* what launch_tile/launch_item tapped, for launch() */
	float lf_src[4];
	/* the status bar's glyphs, each turned about its own middle while the
	 * screen is turned (see status_bar_draw): their boxes in the status layer */
	struct { float x0, y0, x1, y1; bool on; } st_cell[6];
	bool st_recording;		/* status_row is drawing the status bar's own row */
	struct zt_layer status_clock2;	/* the clock as two lines (hours over minutes), for landscape */
	char st_clock2_key[24];		/* what it shows, and in which ink */
	/* landscape Start: how wide its content is, where its arrow is, and the
	 * photo laid out for it (see wall_under) */
	double start_w;
	double arrow_x;
	struct zt_layer wall_land;
	double wall_land_w;
	uint32_t accent;
	bool haptics_enabled;
	int nav_center_icon;
	int units;		/* Start: small tiles per row; twice the medium columns */

	/* renderer */
	EGLDisplay egl_display;
	EGLContext egl_context;
	GLuint prog_2d, prog_ext;	/* GL_TEXTURE_2D and GL_TEXTURE_EXTERNAL_OES */
	GLuint prog_batch;	/* quad_batch_*: many 2D quads, up to QB_UNITS textures, one draw */
	float projection[16];
	float eye;			/* the eye's distance from the screen, points */
	bool dirty;			/* something changed: render the next frame */
	struct zt_anim anims[MAX_ANIMS];
	uint32_t anim_frames, anim_last_ms, anim_worst_ms, anim_first_ms;
	double anim_draw_ms, anim_finish_ms, anim_commit_ms;	/* where the frame time goes */
	float uv_off[2];		/* where in its texture the next quad starts (0, 0 but for a cropped surface) */
	float quad_reveal;		/* below 1: quads show through dots (the DotMatrix style's arrival) */
	/* zrn-frosted-diffusion behind the call screen: the app asks for it with
	 * `backdrop APP RRGGBB` on the control pipe, RRGGBB being its own flat
	 * background. The shell draws what is behind the call (the lock or Start)
	 * blurred and grainy under that colour as a veil, and the app's window
	 * over it with that colour keyed out (quad_key), so its text and buttons
	 * keep their full contrast. Blurred once, again only when what is behind
	 * changes (call_bd_sig). */
	char bd_app[32];
	uint32_t bd_key;
	float quad_key[4];		/* rgb and on: the app pixels of that colour are see-through */
	GLuint prog_backdrop;
	struct frost_strip call_bd;
	struct zt_toplevel *call_behind;	/* the app in front when the call came: blurred behind it */
	float quad_dpitch;		/* those dots' spacing, in pixels */
	/* Quads turned in perspective (the rail, the cover-flow, the launch
	 * flip) have no multisampling to smooth their edges: with quad_aa each
	 * is drawn a pixel and a half larger and fades out across its own edge
	 * in the shader (quad_aa_grow). quad_mip: the texture has mipmaps
	 * (the rail's icons), sampled trilinear. ramp_on: alpha also ramps down
	 * the quad by quad_ramp (a + b * y), for the reflections' fade. */
	bool quad_aa, quad_mip, ramp_on;
	float quad_ramp[2];
	bool sweeping;			/* a live tile's long line is moving: keep drawing */

	/* ztRetrofit: the shell's style. Metro is Start and its tiles; DotMatrix
	 * (ZrnDotMatrix) puts its own dot-matrix home where Start was, over the
	 * same apps, status and radios (see "ztRetrofit" below) */
	int style;			/* STYLE_*: fixed for the session (ZTRF_SHELL_STYLE) */
	int style_config;		/* the config file's: another one restarts the session */
	int theme;			/* THEME_*: Metro light/dark; re-read live on SIGHUP (DotMatrix ignores it) */
	bool frost_off;		/* config `frost = 0`: the bars plain, nothing blurred; re-read live on SIGHUP */
	struct dm_launcher *dm;
	struct dm_renderer dm_gl;
	bool dm_gl_ok;
	struct dm_frame dm_last;	/* what was drawn last, drawn again when nothing changed */
	bool dm_have_frame;
	int dm_hidden;			/* what last covered it: 0 nothing, 1 the lock or the dark, 2 an app */
	int dm_palette;
	bool dm_amoled;
	struct dm_config dm_cfg;	/* the launcher's settings sheet, kept in the config */
	struct wl_event_source *dm_timer;
	uint32_t dm_sample_ms, dm_frames;
	unsigned long long dm_cpu_busy, dm_cpu_total;
	int dm_cpu, dm_ram, dm_gpu;
	uint32_t dm_launch_fired_ms;	/* the launcher asked for an app: when */
	struct dm_status dm_st;		/* what it was last told */
	bool dm_fed;
	uint32_t boot_done_ms;		/* when the boot splash went away */

	struct zt_layer osk_layer, nav_layer, status_layer, shade_layer;
	struct zt_layer lock_layer, keypop_layer;
	struct zt_layer lock_clock_layer, lock_note_layer, lock_media_layer;	/* Metro lock clock, notifications, and media card */
	struct zt_layer lock_status_layer;	/* the Metro lock's status row, a layer over its photo */
	/* wallpapers (config start_wallpaper, lock_wallpaper): Start's photo
	 * as a texture taller than the screen for its parallax, the lock
	 * screen's as an image painted under the clock */
	char start_wall_path[256], lock_wall_path[256];
	struct zt_layer wall_layer;
	double wall_h;			/* points: the start photo's height */
	cairo_surface_t *lock_wall;
	bool locked;
	bool call_over_lock;	/* only the phone call may cover the lock */
	bool ringing;		/* ztphone: an incoming call is ringing ("ringing on|off") */
	bool ring_silenced;	/* power has silenced it once: power is its own again */

	/* app switcher: the apps as a row of cards, newest on the right */
	bool switcher;
	float switch_t;			/* 0 the app at full size, 1 cards */
	float switch_x;			/* which card is in the middle; fractions while dragged */
	float switch_v, switch_to;	/* let go: cards per ms, and the card it is settling on */
	bool switch_moving;
	struct zt_toplevel *cards[MAX_CARDS];
	struct zt_layer card_title[MAX_CARDS];
	int n_cards;
	int drop_card;			/* the one being pulled down to close, or -1 */
	float drop;
	int wifi_bars;			/* -1 no link, else 0..3 */
	/* the modem, as ztoscorenetworkingd reports it (/run/ztoscorenetworking/status) */
	bool cell_known;		/* there is a report at all */
	char cell_sim[16], cell_operator[48], cell_tech[8], cell_reg[16];
	int cell_bars;			/* 0..5 */
	/* No service (searching): one bar lit at a time, sweeping up the five */
	int signal_sweep;
	bool signal_sweep_armed;
	struct wl_event_source *signal_sweep_timer;
	int bars_shown;			/* the bars lit on the screen: follows cell_bars one bar at a time */
	bool bars_step_armed;
	struct wl_event_source *bars_step_timer;
	bool cell_airplane;
	bool cell_data;			/* a data connection is up on the mobile network */
	bool cell_data_on;		/* and whether one is wanted */
	/* the status row's icons come and go: each grows from its middle, and
	 * what stands beside it slides */
	float st_wifi, st_tech, st_arrow;	/* 0 away, 1 there */
	bool st_ready, st_wifi_on, st_tech_on, st_was_moving;
	bool st_pending;	/* a redraw of the status row held while Start or the list moves */
	uint32_t drag_until;	/* a finger moving something of the shell's, until then */
	bool frame_wanted;	/* the last frame asked for the next one */
	struct wl_event_source *st_idle;	/* that redraw, due once the frame is out */
	int st_arrow_at;		/* 0 nowhere, 1 by the signal bars, 2 on the Wi-Fi fan */
	int st_wifi_bars;		/* what the fan last showed, kept while it goes */
	char st_tech_text[8];
	float st_drawn[4];
	/* looked at once a second while the screen is on: whether the network
	 * in use is carrying anything (its arrow), and the charger's plug */
	struct wl_event_source *net_timer;
	/* tile signals (see "live tiles"): the directory watched, and the battery's draw */
	int live_fd;
	struct wl_event_source *live_source;
	bool live_started;
	uint32_t power_ms;		/* when the battery was last read for the tile */
	double power_amps;		/* its current, smoothed */
	int power_sign;			/* 1 charging, -1 discharging, 0 neither */
	bool power_have;
	char power_text[16];		/* "+4.1W", for DotMatrix's charging widget */
	unsigned long long net_bytes;
	bool net_active, charging;
	float st_plug;			/* the plug in the battery while it charges: it comes and goes */
	/* ...as a small picture of its own laid over the status bar, so that its
	 * coming and going costs a quad and not the whole row drawn again */
	struct zt_layer plug_layer;
	/* the same plug for the lock screen, always white-on-halo so it reads over
	 * the wallpaper whatever the shell theme is (the status bar's plug follows
	 * the theme, so in light it is a dark plug that would vanish on the lock) */
	struct zt_layer lock_plug_layer;
	float plug_x, plug_y;
	bool plug_live;			/* the status bar leaves the plug to that picture */
	bool battery_full;
	/* The lock status row's ink, chosen from the wallpaper's brightness under
	 * the top strip (not the shell theme): 1 dark ink on a bright wallpaper,
	 * 0 white ink on a dark one, -1 not yet computed (falls back to white).
	 * Computed once when the wallpaper loads (walls_load) and on the
	 * "wallpaper_ink" ctl command, never per frame. */
	int lock_status_ink;
	int battery_level;
	uint32_t net_active_ms;		/* when the network last carried anything */
	bool shade_row;			/* the action centre's own status row is being redrawn apart */
	bool shade_row_only;		/* the panel's row is stale under that: the panel drawn again at rest */
	uint64_t shade_sig_rest;	/* shade_sig but for the status row */
	struct wl_event_source *shade_later;	/* when to draw it */
	/* which quick action is in each of the action centre's eight places */
	int quick[8];
	/* notifications: a banner as each arrives, and the list in the action centre */
	struct {
		char app[32], title[48], text[200];
		char who[96];		/* whose it is, as the sender said (note_key) */
		uint32_t nid;		/* ztnotifyd's id, when a tap is to reach its sender */
		time_t at;
		bool expanded;		/* tapped in the action centre: all of its text */
	} notes[MAX_NOTES];
	int n_notes;
	/* The action centre's list scrolls. Each notification (with its app's
	 * name above the first of an app) is a texture of its own, by its place
	 * in the list, moved by the GPU: scrolling draws nothing with cairo. */
	struct zt_layer note_layer[MAX_NOTES];
	int note_slot[MAX_NOTES];	/* the notification in each place of the list */
	bool note_head[MAX_NOTES];	/* an app's name above it */
	bool note_last[MAX_NOTES];	/* the last of its app: a gap after it */
	float note_ty[MAX_NOTES], note_th[MAX_NOTES];	/* from the list's top, points */
	double note_scroll, note_max;	/* how far it is scrolled; the furthest it goes */
	float note_v;			/* and how fast it is coasting, points per ms */
	int note_swipe_idx;		/* notification being swiped to dismiss (-1: none) */
	float note_swipe_x;		/* horizontal swipe offset in points */
	double note_top, note_view;	/* the window it shows through, in the panel */
	bool notes_dirty;		/* the textures are out of date */
	time_t notes_built;		/* the minute they were drawn in (the times on them) */
	float toast_y;			/* 1 fully in, 0 out of sight (swivel progress) */
	struct zt_layer toast_layer;
	struct wl_event_source *toast_timer;
	struct wl_event_source *home_flip_timer;	/* see home_flip_arm */
	int home_flip_tile;				/* -1: none waiting */
	float page_rest;		/* the page last come to rest on */
	/* the status bar held down a little: the SIM, the battery, the date */
	float peek;			/* 0 away, 1 shown */
	struct zt_layer peek_layer;
	struct wl_event_source *peek_timer;
	/* developer switches, from the config */
	bool demo_tiles;		/* stand-in tiles on Start, for trying its motion */
	bool slow_motion;		/* every animation five times as long */
	int menu_speed;			/* the whole UI's motion, percent of normal speed */
	bool show_touches;
	bool lock_enabled;
	unsigned status_gen;		/* draw_status's count: the shade's row is as old as this */
	uint64_t shade_sig;		/* what the shade's panel was last drawn from (shade_panel_sig) */
	uint64_t peek_sig;		/* shade_panel_sig when the row over the panel (peek_layer) was last painted */
	struct wl_event_source *notes_later;	/* a notification come during a pull: the panel once it ends */
	/* zrn-passcoded (the passcode over the lock; see pc_needed) */
	bool pc_required;		/* the last status said enabled=1 */
	uint32_t pc_status_ms;		/* when that status came */
	int pc_length;			/* the PIN's length: as many boxes */
	char pc_typed[72];		/* wiped (explicit_bzero) after every send */
	bool pc_pad, pc_checking, pc_note_err;
	int pc_pressed;			/* the key lit, -1 none */
	int pc_fd, pc_status_fd;	/* a verify / a status in flight, -1 none */
	struct wl_event_source *pc_watch, *pc_status_watch;
	struct wl_event_source *pc_verify_timer, *pc_status_timer, *pc_tick_timer;
	long pc_locked_until, pc_skew;	/* the daemon's wait and clock skew */
	int pc_failures;
	char pc_note[96];		/* "wrong PIN", "try again in 0:30" */
	float pc_shake;			/* the boxes' shake on a wrong PIN, 1 to 0 */
	struct zt_layer pc_layer, pc_box_layer;
	float pc_slide;			/* 0..1 smooth slide-up entrance of passcode pad */
	int demo_saved_timeout;
	/* the volume keys' banner */
	int volume;			/* 0..30, as the phone counts it */
	float volume_y;			/* 0 shown, minus its height out of sight */
	/* what is playing, as ztnotifyd reports it: carried by the volume banner */
	bool media;			/* there is a player */
	bool media_playing;
	char media_title[100], media_artist[80];
	struct zt_layer volume_layer;
	struct wl_event_source *volume_timer;
	struct wl_event_source *volume_repeat_timer, *volume_pip_timer;
	int volume_repeat_by;	/* +1 or -1 while a volume key is held, else 0 */
	/* Lumia Metro top modal dialog */
    bool auth_active, auth_busy, auth_success, auth_osk_was_visible;
    int auth_fd;
    struct wl_event_source *auth_source;
    char auth_password[512], auth_status[160], auth_read[1024];
    size_t auth_len, auth_read_len;
	bool dialog_open;
	float dialog_y;			/* 0 shown, -dialog_h out of sight */
	double dialog_h;
	char dialog_title[96];
	char dialog_text[256];
	char dialog_btn1[64];
	char dialog_act1[64];
	char dialog_btn2[64];
	char dialog_act2[64];
	double dialog_btn_y, dialog_btn_h;
	bool dialog_stacked;
	struct zt_layer dialog_layer;
	/* colour temperature: every pixel multiplied by this */
	int tone_k;			/* Kelvin; 6500 is no change */
	GLuint tone_tex;
	bool tone_dirty;
	struct wlr_idle_notifier_v1 *idle_notifier;	/* for hypridle and the like */
	uint32_t wifi_read_ms;
	bool wifi_suspend;
	bool wifi_suspended_by_sleep;
	float lock_y;			/* 0 covering the screen, -height pushed off the top */
	float lock_lift;		/* the Metro lock's clock block: 0 low, 1 raised with the notification row shown */
	bool keypop;			/* the pressed key shown enlarged above the finger */
	float keypop_x, keypop_y;
	float shade_h;			/* pull-down height of the Action Center shade */
	bool shade_open;
	bool shade_wifi;
	bool shade_bt;
	/* Bluetooth as ztos-bt-state writes it: the status icon, the live tile */
	bool bt_on, bt_streaming, bt_blink;
	char bt_name[64];
	int bt_battery;			/* percent, -1 unknown */
	bool shade_torch;
	bool shade_rotation;
	bool shade_airplane;
	bool shade_location;
	bool shade_notifs_cleared;
	int shade_brightness;
	int shade_pressed;		/* -1: none, 0..7: quick toggles, 8: clear all, 9: collapse */
	GLuint white_tex, black_tex;	/* 1x1 each, for plain rectangles */
	/* The status and nav bars over Start and the app list: what passes
	 * under them shows through blurred and grainy (frost_prepare, bar_back) */
	GLuint prog_down, prog_blur, prog_frost;
	GLuint prog_blur2d;	/* the bars' blur in one pass, from the half-size atlas */
	GLuint frost_atlas, frost_atlas_fbo;
	int frost_aw, frost_ah;
	GLuint grain_tex;		/* 64x64 of fixed noise, tiled across the bars */
	GLuint veil_tex;		/* a column of the background fading out: without the blur */
	uint32_t veil_bg;		/* the background veil_tex was made in */
	bool frost_failed;		/* no offscreen buffers here: the veil alone */
	struct frost_strip frost[2];	/* the status bar's, the nav bar's */
	/* the bars through a turn (bar_back_mix): what they showed at rest
	 * last frame, held while the screen turns, then faded from (bar_mix,
	 * 1 to 0) into the new layout's once it is at rest */
	bool bar_rest_hit[2], bar_rest_frosted[2], bar_rest_ok;
	float bar_rest_diffuse, bar_rest_veil;
	int bar_rest_orient;
	bool bar_holding, bar_held_hit[2], bar_frost_held[2], bar_held_ok[2];
	float bar_held_diffuse, bar_held_veil, bar_mix;
	GLuint bar_held_tex[2];	/* the held blur, copied aside as the new one is made */
	int bar_held_w[2], bar_held_h[2];
	bool status_clear, nav_clear;	/* their layers were drawn without a background */
	struct zt_layer shade_tile_layer[8];	/* the quick actions, one texture each */
	uint64_t shade_tile_sig[8];	/* what each was drawn from (shade_tile_sig) */
	struct zt_layer shade_vhandle;		/* turned: the sheet's bar, down its moving side */
	float shade_tilt_x[8], shade_tilt_y[8], shade_press[8];
	/* Splash screen & boot transition */
	bool splash;
	struct zt_layer splash_layer;
	/* the boot splash daemon's tree, continued under the logo (see "the
	 * splash's tree"): its layer, where it is drawn, the watch on its file */
	struct zt_layer tree_layer;
	float tree_y;			/* the layer's top, points (on a whole pixel) */
	bool tree_shown;
	uint32_t tree_sig;		/* the file's text last baked */
	int tree_fd;
	struct wl_event_source *tree_source;
	uint32_t main_ms;		/* now_ms() as main began */
	struct zt_layer boot_logo_tiles[2];
	bool boot_logo_done;
	uint32_t boot_logo_since;
	int boot_logo_stage;
	float nav_icon_y[3];		/* per-icon vertical offset: starts at NAV_H + 20, swipes up to 0 */
	bool sensorhub_fail_screen;
	bool boot_skip_sensorhub;
	struct zt_layer sensorhub_fail_layer;
	struct wl_event_source *boot_check_timer;
	int boot_check_count;
	uint32_t boot_wait_started_ms;

	/* power */
	bool screen_on;
	/* In a call (the modem's, or an app's "call-active"), proximity near
	 * blanks the display without the screen-off path: no lock, no sleep,
	 * no Waydroid freeze; touches are dropped while blank and PROX_GUARD_MS
	 * after (cheek taps). */
	bool call_modem;
	char call_apps[4][24];
	int call_told;			/* what ztoscsf-sensord was told: 0 nothing yet, 1 on, 2 off */
	bool prox_blank;
	uint32_t prox_guard_until;	/* now_ms() before which touches still count for nothing */
	int screen_timeout;		/* seconds of no input before the screen sleeps; 0: never */
	uint32_t idle_armed_ms;
	struct wl_event_source *idle_timer;
	int uevent_fd;
	struct wl_event_source *uevent_source;
	float osk_slide;		/* 0 hidden, 1 up */
	/* The keyboard lies over the app (the app keeps its size: a resize had it
	 * lay itself out again), and the app is lifted just enough for the box
	 * being typed into to stay in sight: where that box ends, in the app's
	 * points (from "osk show Y", or a text-input cursor), <0 when not known. */
	float app_lift;
	double osk_box_bottom;
	/* the app shrinks itself above the keyboard ("osk show Y resize", zrnapp v2): never lifted */
	bool osk_app_resizes;
	double pointer_x, pointer_y;	/* (see zt_pointer_device) */
	bool pointer_down;
	float start_t;			/* 0 Start in place, 1 swung away */
	bool start_back;		/* Start is coming back (bottom rows first) */
	float return_ms;		/* how long that takes this time, at full speed */
	float out_ms;			/* and how long Start takes to leave */
	bool vp_on;			/* a vanishing point of its own for the next quads */
	float vp_x, vp_y;
	int tapped;			/* tile that leaves last, or -1 */
	float app_angle, app_alpha;	/* of the app in front, or the one leaving */
	struct zt_toplevel *leaving;	/* still drawn while it swings out */
	struct wl_event_source *launch_timer;
	uint32_t launch_ms;		/* when the tile was tapped */
	/* the last finger down in an app: a text field that asks for the
	 * keyboard soon after it was the user's doing (see text_input_enable) */
	uint32_t client_tap_ms;
	double client_tap_y;		/* below the status bar, in screen points, unlifted */
	bool osk_pending;		/* a field asked by itself: shown at the next tap */
	/* Hyperscan: the search button's search over apps, settings, files
	 * and the web (see hyper_open) */
	bool hyper;
	float hyper_t;			/* 0 gone .. 1 in place */
	char hyper_q[128];
	struct hyper_hit *hyper_hits;
	int n_hyper;
	struct zt_layer hyper_layer;
	double hyper_scroll, hyper_scroll0, hyper_content_h;
	char (*hyper_files)[256];	/* names under the home folders, read when it opens */
	int n_hyper_files;
	uint32_t record_until;		/* "record MS": frames saved to /tmp/ztrec until then */
	uint32_t ftrace_until;		/* "frametrace MS": frame times to /tmp/zt-frametrace.log */
	FILE *ftrace;
	bool record_top;

	struct tile tiles[MAX_TILES];
	int n_tiles;
	double start_h;		/* height of the Start content, points */
	double scroll;		/* how far Start is scrolled, points */
	double turn_bottom, list_turn_bottom;	/* where the turnstile counts rows up from */
	float scroll_v;		/* and how fast it is coasting, points per ms */
	bool moving;		/* something coasts or settles: keep drawing frames */
	uint32_t app_live_until;	/* the app sent a frame lately: a frame every vblank until then */
	/* The page on a display plane: an app's DMA-BUF subsurface (Superscan's
	 * WebKit frames) scanned out by the display controller, over the frame
	 * the GPU draws, which then leaves it out. See plane_pick(). */
	struct wlr_output_layer *plane_layer;
	struct wlr_surface *plane_surface;	/* on the plane this frame, or NULL */
	bool plane_off;		/* the backend refused it for 2 s on end: drawn by the GPU from then on */
	int plane_refusals;	/* frames in a row the backend did not take the plane */
	bool plane_shown;	/* the plane had a buffer at the last commit */
	uint32_t physics_ms;

	/* the app list, to the right of Start */
	float page;		/* 0 Start, 1 the list */
	float page_v, page_to;	/* let go: how fast, per ms, and where to */
	bool page_moving;
	struct app_item *items;
	int n_items;
	double list_h, list_scroll;
	float list_v;
	int tapped_item;	/* the row that leaves last, or -1 */
	/* the app list's letters, swivelled in over it (core/zrnboard.h) */
	int board_state;	/* 0 hidden, 1 in, 2 shown, 3 out */
	uint32_t board_start;
	double board_came_ms;	/* closing: how far it had got coming in */
	bool board_more;	/* it moves: another frame, asked for once this one is done */
	bool board_clock_waits;	/* the clock starts at the frame that shows it */
	struct zt_layer board_layer;	/* all the tiles, one texture */
	bool board_live[ZB_CELLS], board_drawn[ZB_CELLS];	/* what the layer shows */
	unsigned board_drawn_accent;
	bool board_drawn_light;		/* and the theme it was drawn in */
	uint32_t turn_seed;	/* for the chance in each return */
	struct glyph *glyphs;
	int n_glyphs;
	struct started started[MAX_STARTED];
	bool menu_open;		/* a row was held: pin to Start, or unpin */
	int menu_item;
	bool menu_unpin;
	int menu_rows;		/* pin (and, for an SDK app, uninstall) */
	bool menu_confirm;	/* "uninstall" was tapped once: the next tap does it */
	enum app_uninstall_kind menu_remove_kind;
	char menu_remove_target[160];
	float menu_t;
	struct zt_layer menu_layer;
	/* an app asked for and not yet showing anything: "Loading..." and the dots,
	 * as the phone's own, once Start has gone (0: none) */
	char pending_command[256];
	pid_t pending_pid;
	uint32_t loading_since;
	struct zt_layer loading_text, loading_dot, compiling_text, compiling_bar;
	bool android_compiling;

	/* rearranging Start: one tile held up, the others standing back */
	bool editing;
	int edit;
	float edit_t;
	struct touch_point *drag_touch;
	uint32_t reorder_ms;
	struct zt_layer badge_unpin, badge_grow, badge_shrink;
	/* the arrow under the tiles, into the list; the list's search */
	struct zt_layer round_arrow, round_search, search_layer;
	double arrow_y;		/* the arrow's top, in Start's content */
	bool searching;
	char search[48];

	struct wlr_xdg_shell *xdg_shell;
	struct wlr_xdg_decoration_manager_v1 *deco_mgr;
	struct wlr_text_input_manager_v3 *text_input_mgr;
	struct wl_list toplevels;
	struct wl_list decorations;
	struct wl_list text_inputs;
	struct zt_toplevel *shown;	/* NULL while Start is in front */

	struct wlr_seat *seat;
	struct wl_list keyboards;
	struct touch_point touches[MAX_TOUCH];
	struct wl_event_source *long_press_timer;
	struct wl_event_source *press_timer;	/* PRESS_DELAY_MS after a finger came down on Start */
	int nav_pressed;		/* -1: none */
	int hwkey_held;			/* the nav button whose own key is down; -1: none */
	bool hwkey_long;		/* ... and held long enough to count as a long press */
	struct wl_event_source *hwkey_timer;

	/* on-screen keyboard */
	struct wlr_keyboard vkbd;
	bool osk_visible;
	bool osk_terminal;		/* extra row for terminals */
	bool osk_symbols;
	bool osk_emoji;
	int key_height;
	bool key_sound;
	char key_prefix[32];
	int ring_volume;
	bool volume_is_media;
	bool audio_active, audio_known;
	int key_sound_fd;
	bool osk_shift, osk_ctrl, osk_alt;
	struct osk_key keys[MAX_KEYS];
	int n_keys;
	int osk_pressed;		/* -1: none */
	struct wl_event_source *key_repeat_timer;	/* backspace held: delete on and on */
	int repeat_index;		/* the key repeating, -1: none */
	bool repeated;			/* it fired while held: the lift adds no more */
	bool osk_trackpad;
	struct touch_point *osk_cursor_touch;
	double osk_h;
	cairo_surface_t *osk_base_surface;
	bool osk_base_dirty;

	cairo_surface_t *logo;		/* the distribution's logo, for the Start button */

	int haptic_fd;
	int haptic_effect[8];		/* by enum hap_kind */
	int haptic_strength;		/* percent */
	int haptic_level[8];		/* by enum hap_group: percent of the strength; 0 off */
	int haptic_mag[8];		/* the magnitude each pulse is kept in the driver at */
	uint32_t haptic_scan_ms;

	uint32_t demo_volume_first_ms;
	unsigned demo_volume_count;
	int ctl_fd;
	struct wl_event_source *ctl_source;
	/* (ztnotifyd's lines run to 900 bytes: a long message's notification) */
	char ctl_buf[1024];
	size_t ctl_len;
	bool ctl_skip;		/* the rest of a line too long to be a command */

	struct wl_event_source *clock_timer;

	struct wl_listener new_output, new_input, new_xdg_toplevel, new_xdg_popup,
		new_decoration, new_text_input, new_surface, request_set_selection;
};


extern bool g_nested;
const char *runtime_file(char *out, size_t size, const char *name);
void publish_version(void);
bool demoloop_active(void);
void backend_is_window(struct wlr_backend *backend, void *data);
bool perflog(void);
uint32_t now_ms(void);

#include "zt_viewframe.h"

#include "zt_haptics.h"


/* cross-module prototypes needed by zt_splash */
void animate(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t delay, bool linear);
void damage(struct zt_server *server);
void draw_text(cairo_t *cr, const char *text, const char *font, double size, double x, double y, double box_w, double box_h, bool centre);
void frame_tint(struct zt_server *server);
bool gl_begin(struct zt_server *server);
void gl_end(struct zt_server *server);
void layer_draw(struct zt_server *server, struct zt_layer *layer, float x, float y, float alpha);
bool retro_on(struct zt_server *server);
void set_rgb(cairo_t *cr, uint32_t color);
uint32_t shell_bg_color(struct zt_server *server);
uint32_t shell_fg_color(struct zt_server *server);
bool shell_light(struct zt_server *server);
double wrap_text(cairo_t *cr, const char *text, const char *font, double size, double x, double y, double width, bool centre);
struct zt_buffer *zt_buffer_create(struct zt_server *server, double w, double h, cairo_t **cr);
void zt_buffer_show(struct zt_server *server, struct zt_layer *layer, struct zt_buffer *buffer, cairo_t *cr, double w, double h);
#include "zt_splash.h"


/* cross-module globals needed by zt_wallpaper */
extern const char *g_dump_dir, *g_dump_name;

/* cross-module prototypes needed by zt_wallpaper */
void quad(struct zt_server *server, GLenum target, GLuint tex, const float model[16], float alpha, bool swap_rb, bool opaque, float u_max, float v_max);
#include "zt_wallpaper.h"

enum bl_mode { BL_NONE, BL_S9, BL_CTL, BL_TABLE };

struct zt_bl_state {
	pthread_mutex_t lock;
	pthread_cond_t wake;
	enum bl_mode mode;
	int max;
	int want_raw;
	int done_raw;
	int hw;
	int target;
	int want;
	int fd;
	char path[128];
	int usable;
	struct wl_event_source *settle, *land;
	struct zt_server *server;
};

struct zt_ramp_state {
	double goal, cur;
	double speed;
	bool moving;
	bool force;
	bool automatic;
	int written;
	_Atomic float dark;
};

extern struct zt_bl_state bl;
extern struct zt_ramp_state ramp;


/* cross-module prototypes needed by zt_proximity */
void backlight_set(int percent);
void pipe_tell(const char *path, const char *command);
void ramp_snap(double l);
void screen_set(struct zt_server *server, bool on);
void touch_end(struct zt_server *server, int32_t id, uint32_t time, bool cancelled);
#include "zt_proximity.h"

struct zt_buffer {
	cairo_surface_t *surface;
	int pw, ph;	/* the part that is drawn on */
	double t0;	/* made at (ftrace_clock): the frame trace's paint time */
};

void draw_icon(cairo_t *cr, const char *name, double cx, double cy, double s);

#include "zt_osk.h"


enum ui_sound { UIS_KEY, UIS_SPACE, UIS_FUNCTION, UIS_LOCK, UIS_UNLOCK, UIS_NOTIFY,
	UIS_COPY, UIS_MENU, UIS_BATTERY_LOW, UIS_PIP };


/* cross-module prototypes needed by zt_passcode */
void animate_wplog(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t delay, float weight);
void lock_open(struct zt_server *server);
void motion_lease(uint32_t until);
void run_detached(const char *program, const char *a1, const char *a2, const char *a3);
double text_width(const char *text, const char *font, double size);
void ui_sound(struct zt_server *server, enum ui_sound sound);
#include "zt_passcode.h"


/* cross-module prototypes needed by zt_retrofit */
const char *app_name(struct zt_toplevel *toplevel);
void boot_logo_prepare(struct zt_server *server);
bool cell_searching(struct zt_server *server);
void config_keep(const char *key, int value);
void config_keep_text(const char *key, const char *value);
void draw_lock(struct zt_server *server);
void draw_nav(struct zt_server *server);
void draw_splash(struct zt_server *server);
void draw_status(struct zt_server *server);
void launch(struct zt_server *server, const char *command);
bool loading_active(struct zt_server *server);
void shade_activate(struct zt_server *server, int index);
void show_toplevel(struct zt_server *server, struct zt_toplevel *toplevel);
const char *signal_short(struct zt_server *server, const char *command, char *out, size_t size);
pid_t toplevel_pid(struct zt_toplevel *toplevel);
void waydroid_power_request(const char *state);
bool waydroid_window(const char *app_id);
int wifi_bars(struct zt_server *server);
bool wifi_up(void);
#include "zt_retrofit.h"


enum quick {
	Q_WIFI, Q_DATA, Q_BLUETOOTH, Q_AIRPLANE, Q_ROTATION, Q_FLASHLIGHT, Q_LOCATION,
	Q_BRIGHTNESS, Q_SETTINGS, Q_VIBRATE, Q_NONE, Q_COUNT,
};
struct zt_quick_def { const char *id, *icon, *label; };
extern const struct zt_quick_def QUICK[Q_COUNT];

struct quad_rec {
	GLenum target;
	GLuint tex;
	float mvp[16];
	float alpha, u_max, v_max, uv_off[2], tint[3], reveal, dpitch, grow[2], px[2], ramp[2], key[4];
	bool swap_rb, opaque, mip, scissor;
	GLint box[4];
};

struct app_draw {
	struct zt_server *server;
	struct wlr_surface *skip;	/* on a display plane: not drawn */
	double ox, oy, fit;
	float x, y, scale;	/* where the app area's corner goes, and how large */
	float angle, alpha;
	struct timespec when;
	bool pre_on;		/* drawn through `pre` (a cover-flow card), not turned by `angle` */
	float pre[16];
};

struct frost_scan {
	bool hit[2];
	uint32_t sig[2];
	float bar[2][2];	/* the bar's top and bottom, points */
	float reach[2][2];	/* and with the margin its blur reads */
	float shown_top;	/* above it the lock or the action centre covers all */
};

struct scissor_state {
	GLboolean on;
	GLint box[4];
};


/* cross-module prototypes needed by zt_hyperscan */
void draw_glyph(struct zt_server *server, cairo_t *cr, const char *icon, const char *label, double cx, double cy, double s);
void draw_search(struct zt_server *server);
void launch_item(struct zt_server *server, int index);
void list_relayout(struct zt_server *server);
void osk_show(struct zt_server *server, bool visible);
#include "zt_hyperscan.h"

void auth_init(struct zt_server *server);
void auth_input(struct zt_server *server, uint32_t keycode, const char *text);
void auth_submit(struct zt_server *server);
void auth_finish(struct zt_server *server);

#include "zt_config.h"


/* cross-module prototypes needed by zt_tiles */
void animate_spring(struct zt_server *server, float *value, float to, uint32_t duration, float overshoot);
bool draw_icon_symbol(cairo_t *cr, const char *name, double cx, double cy, double s);
void draw_icon_vector(cairo_t *cr, const char *name, double cx, double cy, double s);
void mat_scale(float m[16], float x, float y);
void mat_translate(float m[16], float x, float y);
bool shell_in_motion(struct zt_server *server);
int tile_of(struct zt_server *server, const char *command);
#include "zt_tiles.h"


enum { ROT_IDLE, ROT_SNAP, ROT_FREEZE, ROT_TURN };
enum { LF_TILE, LF_ITEM, LF_CARD, LF_ICON, LF_NONE };
#define LAUNCH_SRC_PT		96.0f	/* with nothing tapped: the flip starts this big in the middle */
#define ROT_FREEZE_MS	400
#define ROT_INSTANT_MS	700


/* cross-module prototypes needed by zt_applist */
bool animating(struct zt_server *server, float *value);
void cf_mode_update(struct zt_server *server, bool snap_it);
void cf_sweep(struct zt_server *server);
double ftrace_clock(void);
void ftrace_mark(struct zt_server *server, const char *what, double ms);
double rail_max(struct zt_server *server);
void tile_drag(struct zt_server *server, struct touch_point *p);
void snap(struct zt_server *server, float *value, float to);

#include "zt_applist.h"


/* cross-module prototypes needed by zt_notifications */
void draw_shade(struct zt_server *server);
void lock(struct zt_server *server);
void lock_notes_changed(struct zt_server *server);
void note_remove(struct zt_server *server, int i);
void pin_file_pages(void);
void shade_set_open(struct zt_server *server, bool open);
void tile_unpin(struct zt_server *server, int index);
#include "zt_notifications.h"


/* cross-module prototypes needed by zt_status */
void anim_stop(struct zt_server *server, float *value);
float anim_target(struct zt_server *server, float *value);
bool call_backdrop_on(struct zt_server *server);
struct zt_toplevel *call_front(struct zt_server *server);
uint32_t menu_ms(struct zt_server *server, uint32_t ms);
#include "zt_status.h"
#include "zt_lockscreen.h"
#include "zt_navbar.h"


/* cross-module prototypes needed by zt_switcher */
void child_priority(void);
void close_inherited(void);
void launch_tile(struct zt_server *server, int index);
void lf_begin(struct zt_server *server, int kind, int index, float x, float y, float w, float h, uint32_t color, const char *icon, const char *label, struct zt_toplevel *live);
#include "zt_switcher.h"


/* cross-module prototypes needed by zt_windows */
void animate_at(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t at, bool linear);
void animate_rev(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t delay);
void call_end_begin(struct zt_server *server, bool close_after);
void lf_adopt(struct zt_server *server);
void lf_end(struct zt_server *server);
void prepare_loading(struct zt_server *server);
void rot_freeze_end(struct zt_server *server, bool late);
#include "zt_windows.h"


/* cross-module prototypes needed by zt_rearrange */
void tile_press(struct zt_server *server, int index, double x, double y);
void tile_release(struct zt_server *server, int index);
#include "zt_rearrange.h"


/* cross-module prototypes needed by zt_input */
int rot_target(struct zt_server *server);
#include "zt_input.h"


/* cross-module prototypes needed by zt_ctlpipe */
void app_ready(struct zt_server *server, struct zt_toplevel *toplevel);
#include "zt_ctlpipe.h"


/* cross-module globals needed by zt_cairo */
extern double frame_px, frame_upload_bytes, anim_px, anim_upload_bytes;
extern unsigned frame_quads, frame_uploads, anim_quads, anim_uploads;
extern unsigned layer_gen;

/* cross-module prototypes needed by zt_cairo */
void mat_identity(float m[16]);
void mat_rotate_x(float m[16], float degrees);
#include "zt_cairo.h"

#include "zt_renderer.h"


/* cross-module prototypes needed by zt_frost */
float smooth01(float x);
#include "zt_frost.h"

#include "zt_turn.h"

#include "zt_render_frame.h"

#endif /* ZTMETRO_INTERNAL_H */
