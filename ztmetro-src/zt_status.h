#ifndef ZT_STATUS_H
#define ZT_STATUS_H

enum { ST_SIGNAL, ST_TECH, ST_WIFI, ST_BT, ST_BATTERY, ST_CLOCK, ST_CELLS };

#define BOOT_LOGO_SCALE	1.6f

extern bool test_charging;

void status_row(struct zt_server *server, cairo_t *cr, bool details, bool live, bool themed,
		int lock_ink);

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
void ui_sound(struct zt_server *server, enum ui_sound sound);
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
void boot_logo_prepare(struct zt_server *server);
void draw_splash(struct zt_server *server);

#endif /* ZT_STATUS_H */
