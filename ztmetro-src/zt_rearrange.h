#ifndef ZT_REARRANGE_H
#define ZT_REARRANGE_H

#define PAGE_MS		300	/* Start and the app list changing places */
#define EDIT_MS		180

void draw_badges(struct zt_server *server);
void edit_end(struct zt_server *server);
int badge_at(struct zt_server *server, double x, double y);
void tile_drag(struct zt_server *server, struct touch_point *p);
void tile_resize(struct zt_server *server, int index);
void tile_unpin(struct zt_server *server, int index);
void pin_item(struct zt_server *server, int index);
void home_reset(struct zt_server *server);
void start_press_show(struct zt_server *server, struct touch_point *p);
int press_fired(void *data);
void nav_activate(struct zt_server *server, int index);
void nav_hold(struct zt_server *server, int index);
int long_press_fired(void *data);

#endif /* ZT_REARRANGE_H */
