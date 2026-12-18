#ifndef ZT_APPLIST_H
#define ZT_APPLIST_H

#define STATUS_STEP_MS	60

double text_width(const char *text, const char *font, double size);
double list_margin(struct zt_server *server);
bool start_land(struct zt_server *server);
int search_box_y(struct zt_server *server);
void draw_item(struct zt_server *server, int i);
double board_side(struct zt_server *server);
void board_cell_land(struct zt_server *server, int i, double *x, double *y, double *side);
void board_open(struct zt_server *server);
void board_close(struct zt_server *server);
void board_tap(struct zt_server *server, double x, double y);
void board_go(struct zt_server *server, int i);
void list_relayout(struct zt_server *server);
void draw_rounds(struct zt_server *server);
void draw_search(struct zt_server *server);
void load_apps(struct zt_server *server);
int list_pinned(struct zt_server *server, float *screen_y);
bool list_prepare(struct zt_server *server);
double scroll_max(struct zt_server *server, bool list);
double scroll_resist(double raw, double max);
bool scroll_held(struct zt_server *server, bool list);
void touch_resample(struct zt_server *server);
bool physics_step(struct zt_server *server, uint32_t now);
void page_go(struct zt_server *server, float to, float v);
void set_scroll(struct zt_server *server, double scroll);
int item_at(struct zt_server *server, double x, double y);
bool header_at(struct zt_server *server, double x, double y);
void item_press(struct zt_server *server, int index, double x, double y);
void item_release_after(struct zt_server *server, int index, uint32_t delay);
void item_release(struct zt_server *server, int index);
int tile_of(struct zt_server *server, const char *command);
float menu_h(struct zt_server *server);
float menu_top(struct zt_server *server);
enum app_uninstall_kind item_uninstall_target(const struct app_item *item, char target[160]);
void menu_draw(struct zt_server *server);
void menu_show(struct zt_server *server, int index);
void menu_hide(struct zt_server *server);

#endif /* ZT_APPLIST_H */
