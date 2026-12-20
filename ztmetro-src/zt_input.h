#ifndef ZT_INPUT_H
#define ZT_INPUT_H

#define EDGE		18	/* how close to the glass edge a system gesture starts */
#define SWIPE		56	/* how far a system gesture has to travel */
#define PEEK_STAY_MS	3000	/* and how long it stays after the finger lifts */
#define SCROLL_MAX_V	7.0f	/* points per ms */
#define PAGE_FLICK_V	0.35f	/* points per ms across: a flick, whatever the distance */
#define MAGNET_RANGE	188.0	/* points: WP's 250 px threshold on its 480-px-wide screen */
#define MAGNET_SINK	0.12	/* how far a tile pressed at its middle shrinks (WP: 88 px deep) */
#define POINTER_TOUCH_ID	900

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

void app_origin(struct zt_toplevel *toplevel, double *x, double *y);
void tile_press(struct zt_server *server, int index, double x, double y);
void tile_release(struct zt_server *server, int index);
void touch_begin(struct zt_server *server, int32_t id, double px, double py, uint32_t time);
void touch_update(struct zt_server *server, int32_t id, double px, double py, uint32_t time);
void touch_end(struct zt_server *server, int32_t id, uint32_t time, bool cancelled);
int hwkey_held_fired(void *data);
bool hardware_nav_keys(void);
bool ringing_key(struct zt_server *server, uint32_t keycode);
void set_default_keymap(struct wlr_keyboard *keyboard);
void server_new_input(struct wl_listener *listener, void *data);
void seat_request_set_selection(struct wl_listener *listener, void *data);

#endif /* ZT_INPUT_H */
