#ifndef ZT_TILES_H
#define ZT_TILES_H

#define MAX_GLYPHS	640
#define GLYPH_PX	192	/* a glyph made by ztapps, pixels each way */

enum { WD_BADGE_NONE, WD_BADGE_WAIT, WD_BADGE_FAIL };

extern char g_sys_toast[200];
extern int g_wd_badge;

void cache_path(char *out, size_t size, const char *below);
cairo_surface_t *glyph_get(struct zt_server *server, const char *key);
void glyphs_forget(struct zt_server *server);
void draw_glyph(struct zt_server *server, cairo_t *cr, const char *icon, const char *label, double cx, double cy, double s);
bool wd_command(const char *command);
bool wd_app_id(const char *id);
void wd_badge_glyph(cairo_t *cr, int kind, double x, double y, double s);
void draw_tile(struct zt_server *server, int i);
void tile_key(const struct tile *t, char *out, size_t size);
bool tile_on_screen(struct zt_server *server, const struct tile *t);
void tile_faces(struct zt_server *server, int i);
void live_read(struct zt_server *server);
void live_signal(struct zt_server *server, char *args);
void live_watch_start(struct zt_server *server);
void power_tick(struct zt_server *server, bool force);
const char *signal_short(struct zt_server *server, const char *command, char *out, size_t size);
void tile_flip_to(struct zt_server *server, struct tile *t, bool to_back);
void live_tick(struct zt_server *server);
bool android_command_matches(const char *command, const char *package, const char *runtime);
void android_window_command(struct zt_server *server, const char *package, const char *runtime, char *out, size_t size);
int home_flip_fired(void *data);
void home_flip_arm(struct zt_server *server, struct zt_toplevel *app, uint32_t in_ms);
void tile_back_sweep(struct zt_server *server, struct tile *t, const float m[16], float alpha);
void draw_start(struct zt_server *server);

#endif /* ZT_TILES_H */
