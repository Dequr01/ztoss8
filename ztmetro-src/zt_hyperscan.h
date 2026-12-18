#ifndef ZT_HYPERSCAN_H
#define ZT_HYPERSCAN_H

#define HYPER_LIST_Y	114
#define KEY_REPEAT_DELAY_MS	450
struct hyper_hit {
	int kind, score, item;		/* item: the app list's row, for an app */
	char title[96], sub[160], icon[80], arg[256];
	double y0, y1;			/* on the layer, for a tap */
};

void search_begin(struct zt_server *server);
void search_end(struct zt_server *server);
void hyper_search(struct zt_server *server);
void draw_hyper(struct zt_server *server);
void hyper_open(struct zt_server *server);
void hyper_close(struct zt_server *server);
void hyper_tap(struct zt_server *server, double x, double y);
void keyboard_sound(struct zt_server *server, const struct osk_key *key);
void osk_activate(struct zt_server *server, int index);
int key_repeat_fired(void *data);

#endif /* ZT_HYPERSCAN_H */
