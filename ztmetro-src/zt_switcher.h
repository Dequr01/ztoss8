#ifndef ZT_SWITCHER_H
#define ZT_SWITCHER_H

#define CF_REFLECT	0.35f	/* the reflection's opacity at the card's foot */
#define CF_REFLECT_LEN	0.33f	/* faded out over this much of the card's side */
#define CF_EDGE_ALPHA	0.22f	/* the sleeve's 1-point light edge */
#define CF_SHEEN	0.10f	/* the sleeve's sheen across its top */
#define CF_SHEEN_SIDE	0.05f	/* and the more a side card catches */
#define CF_DRAG_PT	56.0f	/* a finger's travel that moves the row one card */
#define CF_STAGE_MS	300	/* the black stage fading in as a turn into landscape ends */
#define CF_STAGE_SEAM	12.0f	/* and fading into the theme's base at the split line */
#define RAIL_ICON	46.0f
#define RAIL_SLANT_DEG	30.0f
#define RAIL_THROW	36.0f	/* points toward the outer edge that close an app */
#define SWITCH_MS	260

int torch_sysfs_level(void);
#define TORCH_LEVEL	torch_sysfs_level()

void snap(struct zt_server *server, float *value, float to);
void switcher_close(struct zt_server *server);
void switcher_open(struct zt_server *server);
void switcher_pick(struct zt_server *server, int i);
void switcher_forget(struct zt_server *server, struct zt_toplevel *toplevel);
void card_place(struct zt_server *server, int i, float t, float *x, float *y, float *scale);
int card_at(struct zt_server *server, double px, double py);
int card_close_at(struct zt_server *server, double px, double py);
float cf_card_side(struct zt_server *server);
void cf_card_crop(struct zt_toplevel *t, double *x, double *y, double *w, double *h);
void surface_crop_quad(struct zt_server *server, struct wlr_surface *surface, double x, double y, double w, double h, const float m[16], float alpha);
float cf_left(struct zt_server *server, float page_dx);
float cf_mid_y(struct zt_server *server);
void cf_place(struct zt_server *server, int i, float left, float *cx, float *z, float *angle);
int cf_card_at(struct zt_server *server, double x, double y);
void wd_init(struct zt_server *server);
void wd_after_boot(struct zt_server *server);
bool wd_launch_blocked(struct zt_server *server, const char *command);
void cf_rebuild(struct zt_server *server, bool snap_split);
void cf_sweep(struct zt_server *server);
void cf_forget(struct zt_server *server, struct zt_toplevel *toplevel);
void cf_open(struct zt_server *server, int i);
double rail_max(struct zt_server *server);
void rail_icon_xy(struct zt_server *server, int i, float page_dx, float *x, float *y);
int rail_icon_at(struct zt_server *server, double x, double y);
void cf_mode_update(struct zt_server *server, bool snap_it);
void cf_split_toggle(struct zt_server *server);
void cf_prepare(struct zt_server *server, struct zt_toplevel *t);
void rail_open(struct zt_server *server, int i);
void cf_divider_bake(struct zt_server *server);
void run_detached(const char *program, const char *a1, const char *a2, const char *a3);
void note_remove(struct zt_server *server, int i);
void note_invoke(uint32_t nid);
void shade_activate(struct zt_server *server, int index);

#endif /* ZT_SWITCHER_H */
