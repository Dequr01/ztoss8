#ifndef ZT_INPUT_H
#define ZT_INPUT_H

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
