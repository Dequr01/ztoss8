#ifndef ZT_STATUS_H
#define ZT_STATUS_H

enum { ST_SIGNAL, ST_TECH, ST_WIFI, ST_BT, ST_BATTERY, ST_CLOCK, ST_CELLS };

#define LOCK_LIFT (NAV_H + 16 - 43)
#define LOCK_CLOCK_Y(server) ((double)(server)->height - 280)	/* the clock layer's top */
#define LOCK_NOTE_Y(server) ((double)(server)->height - 100)	/* the row layer's top */
#define LOCK_MEDIA_Y 38.0
#define LOCK_MEDIA_H 66.0
#define BOOT_LOGO_SCALE	1.6f

extern bool test_charging;

bool wifi_up(void);
bool cell_searching(struct zt_server *server);
void modem_read(struct zt_server *server);
int wifi_bars(struct zt_server *server);
bool on_charger(void);
bool status_moving(struct zt_server *server);
bool shell_in_motion(struct zt_server *server);
int status_idle(void *data);
void draw_status(struct zt_server *server);
int signal_sweep_fired(void *data);
int bars_step_fired(void *data);
void peek_show(struct zt_server *server, bool show);
int peek_timed_out(void *data);
void plug_over(struct zt_server *server, float oy, bool lock);
const char *note_key(struct zt_server *server, const char *app, const char *who);
void draw_lock_media(struct zt_server *server);
void lock_notes_changed(struct zt_server *server);
void lock_status_redraw(struct zt_server *server);
void draw_lock(struct zt_server *server);
void ui_sound(struct zt_server *server, enum ui_sound sound);
void lock(struct zt_server *server);
int net_tick(void *data);
int clock_tick(void *data);
void shade_tile_rect(struct zt_server *server, int index, double *x, double *y, double *w, double *h);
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
void load_logo(struct zt_server *server);
void draw_nav(struct zt_server *server);
void boot_logo_prepare(struct zt_server *server);
void draw_splash(struct zt_server *server);

#endif /* ZT_STATUS_H */
