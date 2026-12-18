#ifndef ZT_OSK_H
#define ZT_OSK_H

#define TERM_ROW_H	38	/* the Esc / Tab / Ctrl / arrows row for terminals */

extern const unsigned OSK_EMOJI_CODES[];
extern const struct wlr_keyboard_impl vkbd_impl;

double osk_dot_x(struct zt_server *server);
double osk_dot_y(struct zt_server *server);
double osk_top(struct zt_server *server);
void osk_publish(struct zt_server *server);
void osk_layout(struct zt_server *server);
void draw_osk(struct zt_server *server);
void vkbd_send(struct zt_server *server, uint32_t keycode, bool shift);
bool osk_commit_text(struct zt_server *server, uint32_t keycode, bool shift);

#endif /* ZT_OSK_H */
