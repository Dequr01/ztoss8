#ifndef ZT_PASSCODE_H
#define ZT_PASSCODE_H

bool pc_needed(struct zt_server *server);
void pc_status_refresh(struct zt_server *server);
int pc_status_late(void *data);
void pc_pad_open(struct zt_server *server);
void pc_pad_close(struct zt_server *server);
void pc_pad_reset(struct zt_server *server);
int pc_verify_late(void *data);
int pc_tick(void *data);
double pc_split_y(struct zt_server *server);
void draw_pc(struct zt_server *server);
void pc_render(struct zt_server *server);
void pc_touch_down(struct zt_server *server, struct touch_point *p, double x, double y);
void pc_touch_up(struct zt_server *server, struct touch_point *p, bool cancelled);

#endif /* ZT_PASSCODE_H */
