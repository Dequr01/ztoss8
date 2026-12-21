#ifndef ZT_SHADE_H
#define ZT_SHADE_H

#define SHADE_MS	220	/* Lumia-snappy settling after the finger lets go */

void shade_tile_rect(struct zt_server *server, int index, double *x, double *y, double *w, double *h);
void shade_brightness_at(struct zt_server *server, double x, bool done);
void shade_bright_live_draw(struct zt_server *server, float x_off);
int shade_hit(struct zt_server *server, double x, double y);
void notes_build(struct zt_server *server);
uint64_t shade_tile_sig(struct zt_server *server, int i, double w, double h);
void draw_shade_tiles(struct zt_server *server);
uint64_t shade_panel_sig_gen(struct zt_server *server, uint64_t gen);
uint64_t shade_panel_sig(struct zt_server *server);
void shade_row_paint(struct zt_server *server);
int shade_later_fired(void *data);
void shade_refresh(struct zt_server *server);
void draw_shade(struct zt_server *server);
void shade_set_open(struct zt_server *server, bool open);

#endif /* ZT_SHADE_H */
