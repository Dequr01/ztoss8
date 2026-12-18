#ifndef ZT_VIEWFRAME_H
#define ZT_VIEWFRAME_H

#define ROT_MS_90	300
#define ROT_MS_180	400
#define ROT_BEZIER_X1	0.2f
#define ROT_BEZIER_Y1	0.0f
#define ROT_BEZIER_X2	0.0f
#define ROT_BEZIER_Y2	1.0f
#define CF_SPLIT_DEFAULT	312.0f
#define CF_DIVIDER_W		11.0f
#define CF_DIVIDER_HIT		24.0f	/* a finger this far either side takes the bar */
#define CF_FLOW_MIN		220.0f	/* the cover-flow: its middle card and a neighbour each side */
#define CF_MODE_HYST		10.0f	/* either side of it, before it changes */
#define CF_RAIL_MIN		68.0f
#define CF_MODE_MS		200
#define CF_RAIL_W		72.0f

int orient_from_daemon(int edge_up, int current);
bool command_turns(const char *command);
bool app_turns(struct zt_toplevel *toplevel);
int view_w(struct zt_server *server);
int view_h(struct zt_server *server);
__attribute__((unused)) int view_pw(struct zt_server *server);
__attribute__((unused)) int view_ph(struct zt_server *server);
int inset_bottom(struct zt_server *server);
int area_x(struct zt_server *server);
int area_y(struct zt_server *server);
int area_w(struct zt_server *server);
int area_h(struct zt_server *server);
double cf_w_max(struct zt_server *server);
float cf_form_w(struct zt_server *server, bool flow, float w);
double cf_width(struct zt_server *server);
double land_start_x(struct zt_server *server);
double land_start_w(struct zt_server *server);
double land_block_w(struct zt_server *server);
double shade_travel(struct zt_server *server);
double shade_panel_h(struct zt_server *server);
double shade_sheet_x0(struct zt_server *server);
void phys_to_view(struct zt_server *server, double px, double py, double *vx, double *vy);
void frame_set(struct zt_server *server);
void view_begin(struct zt_server *server);
void view_end(struct zt_server *server);
__attribute__((unused)) void scissor_view(struct zt_server *server, int x, int y, int w, int h);

#endif /* ZT_VIEWFRAME_H */
