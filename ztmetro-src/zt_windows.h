#ifndef ZT_WINDOWS_H
#define ZT_WINDOWS_H

#define BACK_GAP_MS	TURN_GAP_MS	/* black between an app leaving and Start returning: the launch's gap (was 150) */
#define APP_IN_MS	((uint32_t)g_app_in_ms)	/* an app swinging in from behind */
#define OSK_MS		200
#define LAUNCH_WAIT_MS	30000	/* allow cold starts and D-Bus activation to map a window */
#define LAUNCH_SRC_PT	96.0f	/* with nothing tapped: the flip starts this big in the middle */

struct zt_popup {
	struct wlr_xdg_popup *xdg_popup;
	struct wl_listener commit, destroy;
};

struct zt_decoration {
	struct wl_list link;
	struct wlr_xdg_toplevel_decoration_v1 *deco;
	struct wl_listener request_mode, destroy;
};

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
