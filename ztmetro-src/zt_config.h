#ifndef ZT_CONFIG_H
#define ZT_CONFIG_H

#define BL_AUTO_SPEED	12.0	/* L* a second, for the light sensor */
#define TILE_ROWS (MAX_TILES * 2)
#define DEFAULT_KEY_HEIGHT 56
#define MAX_UNITS	8	/* Start: the most small tiles a row can hold */

extern const int *g_style;

void config_keep_text(const char *key, const char *value);
void config_keep(const char *key, int value);
void ramp_goal(double l, double speed, bool automatic);
void ramp_snap(double l);
void backlight_init(struct zt_server *server);
void backlight_set(int percent);
float backlight_darkening(int percent);
void backlight_manual(void);
void load_config(struct zt_server *server);
void rot_tell_sensor(struct zt_server *server);
void add_tile(struct zt_server *server, enum tile_size size, const char *color, const char *label, const char *icon, const char *command);
void load_tiles(struct zt_server *server);
void place_tiles(struct zt_server *server);
void save_tiles(struct zt_server *server);

#endif /* ZT_CONFIG_H */
