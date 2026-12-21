#ifndef ZT_LOCKSCREEN_H
#define ZT_LOCKSCREEN_H

#define LOCK_LIFT (NAV_H + 16 - 43)
#define LOCK_CLOCK_Y(server) ((double)(server)->height - 280)	/* the clock layer's top */
#define LOCK_NOTE_Y(server) ((double)(server)->height - 100)	/* the row layer's top */
#define LOCK_MEDIA_Y 38.0
#define LOCK_MEDIA_H 66.0

const char *note_glyph(const char *app);
void draw_ztos_logo(cairo_t *cr, double cx, double cy, double s);
bool note_is_ztos(const char *app, const char *who);
const char *note_key(struct zt_server *server, const char *app, const char *who);
void draw_media_card(struct zt_server *server, cairo_t *cr, double x, double y,
		double w, double h, bool glass);
void draw_lock_media(struct zt_server *server);
void lock_notes_changed(struct zt_server *server);
void lock_status_redraw(struct zt_server *server);
void draw_lock(struct zt_server *server);
void lock(struct zt_server *server);
const char *lock_state_name(enum zt_lock_state s);
void lock_enter_idle(struct zt_server *server);
void lock_boot_drop(struct zt_server *server);
void lock_drag_begin(struct zt_server *server, struct touch_point *p, double py);
void lock_drag_move(struct zt_server *server, struct touch_point *p, double py, uint32_t time);
void lock_drag_end(struct zt_server *server, struct touch_point *p, bool cancelled);
void lock_enter_keypad(struct zt_server *server);
void lock_snap_down(struct zt_server *server);
void lock_enter_unlocking(struct zt_server *server);
void lock_anim_step(struct zt_server *server);
void lock_screen_off(struct zt_server *server);
void lock_screen_on(struct zt_server *server);
void lock_pc_idle_arm(struct zt_server *server);
int lock_pc_idle_fired(void *data);
bool lock_keypad_under(struct zt_server *server);
float lock_keypad_y(struct zt_server *server);

#endif /* ZT_LOCKSCREEN_H */
