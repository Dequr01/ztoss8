#ifndef ZT_FROST_H
#define ZT_FROST_H

void veil_bake(struct zt_server *server);
void frost_mix(uint32_t *h, const void *data, size_t n);
void frost_scan_begin(struct zt_server *server, struct frost_scan *scan, int under_top, int under_bottom);
void frost_note(struct zt_server *server, struct frost_scan *scan, const float m[16], float alpha, GLuint tex, float top, bool timed);
void frost_note_layer(struct zt_server *server, struct frost_scan *scan, struct zt_layer *layer, float x, float y, float alpha);
void frost_prepare(struct zt_server *server, struct wlr_output *output, GLuint fbo, const struct frost_scan *scan, bool frosted[2]);
struct zt_toplevel *call_front(struct zt_server *server);
void call_end_begin(struct zt_server *server, bool close_after);
bool call_backdrop_on(struct zt_server *server);
uint32_t call_backdrop_sig(struct zt_server *server);
bool call_backdrop_draw(struct zt_server *server, struct wlr_output *output, GLuint fbo, bool fresh, float alpha);
void bar_hold_begin(struct zt_server *server);
void bar_fade_begin(struct zt_server *server, GLuint fbo, float diffuse);
void bar_back_mix(struct zt_server *server, int k, bool hit, bool frosted, float diffuse, bool turning);

#endif /* ZT_FROST_H */
