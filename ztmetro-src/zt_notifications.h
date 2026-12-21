#ifndef ZT_NOTIFICATIONS_H
#define ZT_NOTIFICATIONS_H

void pipe_tell(const char *path, const char *command);
void perf_tell(const char *command);
void output_next(struct zt_server *server);
double banner_h(struct zt_server *server);
void draw_volume(struct zt_server *server);
void volume_slider_at(struct zt_server *server, bool is_media, double bxv, bool done);
void draw_toast(struct zt_server *server);
int toast_hide(void *data);
void note_quiet(struct zt_server *server, const char *who, const char *app, const char *title, const char *text);
bool shade_pulling(struct zt_server *server);
void note_add_from(struct zt_server *server, const char *who, const char *app, const char *title, const char *text);
void note_by_id(struct zt_server *server, uint32_t nid, bool quiet, const char *who, const char *app, const char *title, const char *text);
void note_add(struct zt_server *server, const char *app, const char *title, const char *text);
void draw_dialog(struct zt_server *server);
void dialog_close(struct zt_server *server);
void dialog_handle_action(struct zt_server *server, const char *act);
void dialog_show(struct zt_server *server, const char *title, const char *text, const char *btn1, const char *act1, const char *btn2, const char *act2);
void uninstall_item(struct zt_server *server, int index);
int volume_hide(void *data);
void waydroid_ringer(void);
int volume_pip(void *data);
void volume_step(struct zt_server *server, int by);
int volume_repeat(void *data);
void tone_rgb(int kelvin, float rgb[3]);
void screen_set(struct zt_server *server, bool on);

#endif /* ZT_NOTIFICATIONS_H */
