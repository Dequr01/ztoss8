#ifndef ZT_TURN_H
#define ZT_TURN_H

#define LAUNCH_FADE		0.85f	/* how far the rest of Start fades */
#define LAUNCH_RECEDE		0.05f	/* and shrinks back */
#define TILE_OUT_DEG		88.0f	/* edge-on as it ends: it is seen to swing out, not to fade (was 45) */
#define TILE_OUT_DEPTH		0.09f	/* this share of the eye's distance closer */
#define TILE_OUT_SWEEP_L	0.047f	/* swept left, shares of the screen's width: */
#define TILE_OUT_SWEEP_R	0.098f	/* at its left edge, and at its right */
#define TILE_IN_DEG		69.8f	/* arriving: turned this far away at first */
#define TILE_IN_DEPTH		0.182f	/* and this share of the eye's distance behind the screen */
#define TILE_SMALL_EARLY_MS	33.0f	/* a small tile sets off this much sooner */
#define TILE_JITTER_TRAVEL	0.15f
#define ROT_INSTANT_MS		700

void draw_app_surface(struct wlr_surface *surface, int sx, int sy, void *data);
void frame_done_surface(struct wlr_surface *surface, int sx, int sy, void *data);
float turn_alpha(float turn);
float turn_at(struct zt_server *server, float rows_up, float left, bool small, bool last, bool tapped, float jit_start, float jit_speed);
float turn_pitch(struct zt_server *server);
float tile_turn(struct zt_server *server, int i);
float turn_chance(struct zt_server *server, int i, int which);
float item_turn(struct zt_server *server, int i);
float smooth01(float x);
void board_frame(struct zt_server *server);
float turn_place(struct zt_server *server, float m[16], float x, float y, float w, float h, float span, float turn, float jit_travel, bool hinge_right);
void boot_logo_tick(struct zt_server *server, uint32_t now);
void boot_logo_draw(struct zt_server *server, uint32_t now);
void render_retry_later(struct zt_server *server);
bool plane_pick(struct zt_server *server, struct zt_toplevel *app, const struct app_draw *draw, bool app_covers, struct wlr_output_layer_state *ls);
void ftrace_mark(struct zt_server *server, const char *what, double ms);
double ftrace_clock(void);
float rot_angle(struct zt_server *server);
void rot_prep_arm(struct zt_server *server, uint32_t ms);
void rot_snapshot(struct zt_server *server, struct wlr_output *output);
void rot_snapshot_draw(struct zt_server *server);
int rot_target(struct zt_server *server);
void rot_freeze_end(struct zt_server *server, bool late);
void rot_apply(struct zt_server *server, int to, bool turn);
void rot_step(struct zt_server *server);
void scissor_save(struct scissor_state *st);
void scissor_restore(const struct scissor_state *st);
void scissor_view_cols(struct zt_server *server, float x0, float x1, const struct scissor_state *base);
void shade_sheet_draw(struct zt_server *server, bool shade_folded);
float lf_e(struct zt_server *server);
void lf_adopt(struct zt_server *server);
void lf_begin(struct zt_server *server, int kind, int index, float x, float y, float w, float h, uint32_t color, const char *icon, const char *label, struct zt_toplevel *live);
void lf_end(struct zt_server *server);
void lf_step(struct zt_server *server);
void lf_draw(struct zt_server *server, struct zt_toplevel *app, struct app_draw *draw);

#endif /* ZT_TURN_H */
