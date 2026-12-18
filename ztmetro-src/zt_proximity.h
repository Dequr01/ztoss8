#ifndef ZT_PROXIMITY_H
#define ZT_PROXIMITY_H

void prox_blank_set(struct zt_server *server, bool blank);
bool prox_touch_blocked(struct zt_server *server);
bool call_active(struct zt_server *server);
void call_update(struct zt_server *server, bool again);
void call_app_set(struct zt_server *server, const char *app, bool on);
void activity(struct zt_server *server);
int idle_fired(void *data);

#endif /* ZT_PROXIMITY_H */
