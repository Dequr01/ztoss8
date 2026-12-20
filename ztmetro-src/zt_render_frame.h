#ifndef ZT_RENDER_FRAME_H
#define ZT_RENDER_FRAME_H

#define LIST_SPAN	110.0f	/* a row turns in and out as a tile this wide would */
#define TURN_OUT_DEG	80	/* Start's tiles leaving, and an app closing */

void render_frame(struct zt_server *server);

#endif /* ZT_RENDER_FRAME_H */
