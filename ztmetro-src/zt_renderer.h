#ifndef ZT_RENDERER_H
#define ZT_RENDERER_H

#define FROST_MARGIN	10
#define FROST_SPREAD	1.6f
#define FROST_VEIL	0.30f
#define FROST_VEIL_LAND	0.50f
#define FROST_GRAIN	0.10f
#define CALL_VEIL	0.72f	/* the call's backdrop: its own colour over the blur */
#define FROST_RECS	256
#define FOV_DEG		34	/* vertical field of view of the one projection */

extern GLfloat frost_rec_clear[4];
extern bool frost_recording, frost_rec_full;
extern int frost_rec_height;
extern float frost_rec_reach[2];
extern struct quad_rec frost_recs[FROST_RECS];
extern int n_frost_recs;

void damage(struct zt_server *server);
uint32_t menu_ms(struct zt_server *server, uint32_t ms);
void pin_file_pages(void);
void motion_lease(uint32_t until);
void animate(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t delay, bool linear);
void animate_spring(struct zt_server *server, float *value, float to, uint32_t duration, float overshoot);
void animate_rev(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t delay);
void animate_at(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t at, bool linear);
void animate_wplog(struct zt_server *server, float *value, float to, uint32_t duration, uint32_t delay, float weight);
float anim_target(struct zt_server *server, float *value);
bool animating(struct zt_server *server, float *value);
void anim_stop(struct zt_server *server, float *value);
bool anims_step(struct zt_server *server, uint32_t now);
void mat_identity(float m[16]);
void mat_translate(float m[16], float x, float y);
void mat_translate3(float m[16], float x, float y, float z);
void mat_scale(float m[16], float x, float y);
void mat_rotate_y(float m[16], float degrees);
void mat_rotate_z(float m[16], float degrees);
float cubic_bezier(float x1, float y1, float x2, float y2, float t);
void mat_rotate_x(float m[16], float degrees);
void projection_set(struct zt_server *server);
bool gl_begin(struct zt_server *server);
void gl_end(struct zt_server *server);
void renderer_init(struct zt_server *server);
void frame_tint(struct zt_server *server);
void quad_mvp(struct zt_server *server, const float model[16], float mvp[16]);
void quad_emit(struct zt_server *server, const struct quad_rec *r);
void quad_batch_begin(struct zt_server *server);
void quad_batch_end(struct zt_server *server);
void quad(struct zt_server *server, GLenum target, GLuint tex, const float model[16], float alpha, bool swap_rb, bool opaque, float u_max, float v_max);

#endif /* ZT_RENDERER_H */
