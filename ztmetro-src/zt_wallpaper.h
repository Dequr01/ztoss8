#ifndef ZT_WALLPAPER_H
#define ZT_WALLPAPER_H

#define WALL_TALL	1.6	/* and is this many screens tall, for that */
#define WALL_TINT	0.15	/* black over a tile's window onto the photo, for its label */

cairo_surface_t *image_cover(const char *path, int pw, int ph);
void lock_wall_ink(struct zt_server *server);
void walls_load(struct zt_server *server);
void wall_land_upload(struct zt_server *server, cairo_surface_t *img);
void wall_under(struct zt_server *server, const float model[16], double tx, double ty, double tw, double th, float alpha);
void tile_progress(cairo_t *cr, double w, double h, int pct, bool light);

#endif /* ZT_WALLPAPER_H */
