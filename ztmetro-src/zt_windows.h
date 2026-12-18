#ifndef ZT_WINDOWS_H
#define ZT_WINDOWS_H

double app_height(struct zt_server *server);
void osk_lift(struct zt_server *server);
double app_fit(struct zt_server *server, struct zt_toplevel *toplevel);
void app_configure(struct zt_server *server, struct zt_toplevel *toplevel);
double app_draw_fit(struct zt_server *server, struct zt_toplevel *toplevel, double *dx);
void osk_show(struct zt_server *server, bool visible);
void text_inputs_focus(struct zt_server *server, struct wlr_surface *surface);
const char *app_name(struct zt_toplevel *toplevel);
bool background_app(struct zt_toplevel *toplevel);
float start_out_ms(struct zt_server *server);
void start_turn(struct zt_server *server, bool away, uint32_t delay);
void child_priority(void);
void perf_focus(struct zt_toplevel *toplevel);
bool waydroid_window(const char *app_id);
void waydroid_visible(const char *runtime_app_id);
void waydroid_power_request(const char *state);
void show_toplevel(struct zt_server *server, struct zt_toplevel *toplevel);
pid_t toplevel_pid(struct zt_toplevel *toplevel);
void close_inherited(void);
void launch(struct zt_server *server, const char *command);
void launch_tile(struct zt_server *server, int index);
void launch_item(struct zt_server *server, int index);
int launch_timed_out(void *data);
void show_next_app(struct zt_server *server);
void server_new_xdg_toplevel(struct wl_listener *listener, void *data);
void server_new_xdg_popup(struct wl_listener *listener, void *data);
void server_new_decoration(struct wl_listener *listener, void *data);
void server_new_text_input(struct wl_listener *listener, void *data);

void windows_bg_reload(void);

#endif /* ZT_WINDOWS_H */
