#ifndef ZT_SPLASH_H
#define ZT_SPLASH_H

void splash_tree_start(struct zt_server *server);
void splash_tree_end(struct zt_server *server);
void splash_draw(struct zt_server *server);
void splash_tree_draw(struct zt_server *server);
void boot_times(double *age_ms, double *boot_s);
bool splash_first_frame(struct zt_server *server, struct wlr_output *wlr_output, struct wlr_output_state *state);
void draw_sensorhub_fail(struct zt_server *server);
int boot_check_sensorhub(void *data);

#endif /* ZT_SPLASH_H */
