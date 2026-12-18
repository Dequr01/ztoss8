#ifndef ZT_RETROFIT_H
#define ZT_RETROFIT_H

bool retro_on(struct zt_server *server);
int64_t wall_ms(void);
void retro_apps(struct zt_server *server);
void style_switch(struct zt_server *server, int style);
void retro_setup(struct zt_server *server);
void retro_signal(void *data, const char *act, char *out, size_t size);
void retro_feed(struct zt_server *server);
void retro_draw(struct zt_server *server, int width_px, int height_px, bool covered, bool app_covers);
bool retro_strip(struct zt_server *server, float h, struct dm_screen *strip, uint8_t **buf);
void retro_paint_status(struct zt_server *server, cairo_t *cr);
void retro_paint_nav(struct zt_server *server, cairo_t *cr);
bool retro_home_shown(struct zt_server *server);
void card_close(struct zt_server *server, struct zt_toplevel *gone);
void lock_open(struct zt_server *server);

#endif /* ZT_RETROFIT_H */
