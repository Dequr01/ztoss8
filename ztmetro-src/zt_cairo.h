#ifndef ZT_CAIRO_H
#define ZT_CAIRO_H

struct zt_buffer *zt_buffer_create(struct zt_server *server, double w, double h, cairo_t **cr);
void zt_buffer_show(struct zt_server *server, struct zt_layer *layer, struct zt_buffer *buffer, cairo_t *cr, double w, double h);
void layer_draw(struct zt_server *server, struct zt_layer *layer, float x, float y, float alpha);
void layer_draw_swivel(struct zt_server *server, struct zt_layer *layer, float t);
void app_ready(struct zt_server *server, struct zt_toplevel *toplevel);
bool loading_active(struct zt_server *server);
void prepare_loading(struct zt_server *server);
void prepare_compiling(struct zt_server *server);
void draw_loading(struct zt_server *server);
void set_rgb(cairo_t *cr, uint32_t color);
bool shell_light(struct zt_server *server);
uint32_t shell_bg_color(struct zt_server *server);
uint32_t shell_fg_color(struct zt_server *server);
GLuint shell_bg_tex(struct zt_server *server);
GLuint shell_fg_tex(struct zt_server *server);
void draw_text(cairo_t *cr, const char *text, const char *font, double size, double x, double y, double box_w, double box_h, bool centre);
double wrap_text(cairo_t *cr, const char *text, const char *font, double size, double x, double y, double width, bool centre);
bool draw_icon_symbol(cairo_t *cr, const char *name, double cx, double cy, double s);
void draw_icon_vector(cairo_t *cr, const char *name, double cx, double cy, double s);
void draw_icon(cairo_t *cr, const char *name, double cx, double cy, double s);

#endif /* ZT_CAIRO_H */
