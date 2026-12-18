#include "ztmetro_internal.h"
#include "zt_osk.h"

/* ---- on-screen keyboard: layout and drawing ------------------------------ */

/* A key row's height: the config's, and in landscape no more than
 * OSK_LAND_KEY_H, so that the keyboard leaves room in a view 360 points tall */
#define OSK_LAND_KEY_H	38
static int osk_key_h(struct zt_server *server) {
	return server->orient % 180 && server->key_height > OSK_LAND_KEY_H ? OSK_LAND_KEY_H : server->key_height;
}

static void osk_row(struct zt_server *server, const struct osk_key *row, int n,
		double y, double h, double indent) {
	double total = 0;
	for (int i = 0; i < n; i++) {
		total += row[i].weight;
	}
	double avail = area_w(server) - 2 * indent - (n + 1) * KEY_GAP;	/* (the keyboard spans the apps' area) */
	double x = indent + KEY_GAP;
	for (int i = 0; i < n && server->n_keys < MAX_KEYS; i++) {
		struct osk_key *key = &server->keys[server->n_keys++];
		*key = row[i];
		key->x = x;
		key->y = y;
		key->w = avail * row[i].weight / total;
		key->h = h - KEY_GAP;
		x += key->w + KEY_GAP;
	}
}

/* Shared top-row cell width; shorter letter rows are centered. */
static void osk_grid_row(struct zt_server *server, const struct osk_key *row,
        int n, double y) {
    int start = server->n_keys;
    osk_row(server, row, n, y, osk_key_h(server), 0);
    double unit = (area_w(server) - 11 * KEY_GAP) / 10.0;
    double columns = 0;
    for (int i = 0; i < n; i++) columns += row[i].weight;
    double x = KEY_GAP + (10 - columns) * (unit + KEY_GAP) / 2.0;
    for (int i = start; i < server->n_keys; i++) {
        struct osk_key *key = &server->keys[i];
        key->x = x;
        key->w = unit * key->weight + KEY_GAP * (key->weight - 1);
        x += key->w + KEY_GAP;
    }
    /* Function keys absorb the side margins; letter widths stay uniform. */
    struct osk_key *first = &server->keys[start];
    struct osk_key *last = &server->keys[server->n_keys - 1];
    if (first->action == ACT_SHIFT || first->action == ACT_PAGE) {
        first->w += first->x - KEY_GAP;
        first->x = KEY_GAP;
    }
    if (last->keycode == KEY_BACKSPACE || last->keycode == KEY_ENTER)
        last->w = area_w(server) - KEY_GAP - last->x;
}

double osk_dot_x(struct zt_server *server) {
    double pitch = (area_w(server) - KEY_GAP) / 10.0;
    return 1.5 * pitch + KEY_GAP / 2.0;
}

double osk_dot_y(struct zt_server *server) {
    return server->osk_h - osk_key_h(server) - KEY_GAP / 2.0;
}

/* Where the keyboard's top is when it is all the way up, in view points: it
 * stands on the foot of the apps' area (over the nav bar's inset upright). */
double osk_top(struct zt_server *server) {
    return view_h(server) - inset_bottom(server) - server->osk_h;
}

#define K(label, code) { label, NULL, code, false, ACT_CHAR, 1 }
#define KS(label, code) { label, NULL, code, true, ACT_CHAR, 1 }
#define KBACKSPACE { NULL, "backspace", KEY_BACKSPACE, false, ACT_CHAR, 1.5 }

static const char *const OSK_EMOJIS[] = {"😀", "😂", "😍", "😊", "😭", "😎", "🤔", "😅", "👍", "👎", "🙏", "👏", "❤", "🔥", "🎉", "✨", "😡", "😢", "😴", "😘", "😁", "💯", "✅", "👋"};
const unsigned OSK_EMOJI_CODES[] = {0x1f600, 0x1f602, 0x1f60d, 0x1f60a, 0x1f62d, 0x1f60e, 0x1f914, 0x1f605, 0x1f44d, 0x1f44e, 0x1f64f, 0x1f44f, 0x2764, 0x1f525, 0x1f389, 0x2728, 0x1f621, 0x1f622, 0x1f634, 0x1f618, 0x1f601, 0x1f4af, 0x2705, 0x1f44b};

/* $XDG_RUNTIME_DIR/ztmetro-osk: "<height in points> <visible 0|1>", one line,
 * replaced atomically (tmp + rename) whenever the keyboard shows, hides or
 * changes height, so apps (zrnapp) need not guess it. "0 0" while hidden. */
void osk_publish(struct zt_server *server) {
	static int last_h = -1, last_v = -1;
	int v = server->osk_visible ? 1 : 0;
	int h = v ? (int)lround(server->osk_h) : 0;
	if (h == last_h && v == last_v) {
		return;
	}
	char path[256], tmp[272];
	runtime_file(path, sizeof(path), "ztmetro-osk");
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *f = fopen(tmp, "w");
	if (!f) {
		return;
	}
	fprintf(f, "%d %d\n", h, v);
	if (fclose(f) == 0 && rename(tmp, path) == 0) {
		last_h = h;
		last_v = v;
	} else {
		unlink(tmp);
	}
}

void osk_layout(struct zt_server *server) {
	server->osk_base_dirty = true;
	static const struct osk_key term[] = {
		{ "esc", NULL, KEY_ESC, false, ACT_CHAR, 1.2 },
		{ "tab", NULL, KEY_TAB, false, ACT_CHAR, 1.2 },
		{ "ctrl", NULL, 0, false, ACT_CTRL, 1.2 },
		{ "alt", NULL, 0, false, ACT_ALT, 1.2 },
		{ NULL, "arrow-l", KEY_LEFT, false, ACT_CHAR, 1 },
		{ NULL, "arrow-d", KEY_DOWN, false, ACT_CHAR, 1 },
		{ NULL, "arrow-u", KEY_UP, false, ACT_CHAR, 1 },
		{ NULL, "arrow-r", KEY_RIGHT, false, ACT_CHAR, 1 },
	};
	static const struct osk_key l1[] = { K("q", KEY_Q), K("w", KEY_W), K("e", KEY_E),
		K("r", KEY_R), K("t", KEY_T), K("y", KEY_Y), K("u", KEY_U), K("i", KEY_I),
		K("o", KEY_O), K("p", KEY_P) };
	static const struct osk_key l2[] = { K("a", KEY_A), K("s", KEY_S), K("d", KEY_D),
		K("f", KEY_F), K("g", KEY_G), K("h", KEY_H), K("j", KEY_J), K("k", KEY_K),
		K("l", KEY_L) };
	static const struct osk_key l3[] = {
		{ NULL, "shift", 0, false, ACT_SHIFT, 1 },
		K("z", KEY_Z), K("x", KEY_X), K("c", KEY_C), K("v", KEY_V), K("b", KEY_B),
		K("n", KEY_N), K("m", KEY_M),
		{ NULL, "backspace", KEY_BACKSPACE, false, ACT_CHAR, 1 } };
	static const struct osk_key s1[] = { K("1", KEY_1), K("2", KEY_2), K("3", KEY_3),
		K("4", KEY_4), K("5", KEY_5), K("6", KEY_6), K("7", KEY_7), K("8", KEY_8),
		K("9", KEY_9), K("0", KEY_0) };
	static const struct osk_key s2[] = { KS("@", KEY_2), KS("#", KEY_3), KS("$", KEY_4),
		KS("%", KEY_5), KS("&", KEY_7), KS("*", KEY_8), K("-", KEY_MINUS),
		KS("+", KEY_EQUAL), KS("(", KEY_9), KS(")", KEY_0) };
	static const struct osk_key s3[] = { KS("!", KEY_1), KS("\"", KEY_APOSTROPHE),
		K("'", KEY_APOSTROPHE), KS(":", KEY_SEMICOLON), K(";", KEY_SEMICOLON),
		K("/", KEY_SLASH), KS("?", KEY_SLASH), KS("_", KEY_MINUS), K("=", KEY_EQUAL),
		KBACKSPACE };
	static const struct osk_key bottom_letters[] = {
        { "&123", NULL, 0, false, ACT_PAGE, 1 },
        { NULL, "smiley", 0, false, ACT_EMOJI, 1 }, K(",", KEY_COMMA),
        { "space", NULL, KEY_SPACE, false, ACT_CHAR, 4 }, K(".", KEY_DOT),
        { NULL, "enter", KEY_ENTER, false, ACT_CHAR, 1 } };
    static const struct osk_key bottom_symbols[] = {
        { "abc", NULL, 0, false, ACT_PAGE, 1 },
        { NULL, "smiley", 0, false, ACT_EMOJI, 1 }, K(",", KEY_COMMA),
        { "space", NULL, KEY_SPACE, false, ACT_CHAR, 4 }, K(".", KEY_DOT),
        { NULL, "enter", KEY_ENTER, false, ACT_CHAR, 1 } };
	server->n_keys = 0;
	double y = KEY_GAP;
	if (server->osk_terminal) {
		osk_row(server, term, 8, y, TERM_ROW_H, 0);
		y += TERM_ROW_H;
	}
	if (server->osk_emoji) {
        struct osk_key row[8];
        for (int r = 0; r < 3; r++) {
            for (int i = 0; i < 8; i++) {
                row[i] = (struct osk_key){ OSK_EMOJIS[r * 8 + i], NULL,
                    KEY_F13 + r * 8 + i, false, ACT_CHAR, 1 };
            }
            osk_row(server, row, 8, y + r * osk_key_h(server), osk_key_h(server), 0);
        }
        static const struct osk_key controls[] = {
            { "abc", NULL, 0, false, ACT_EMOJI, 1.5 },
            { "space", NULL, KEY_SPACE, false, ACT_CHAR, 4 },
            KBACKSPACE, { NULL, "enter", KEY_ENTER, false, ACT_CHAR, 1.5 } };
        osk_row(server, controls, 4, y + 3 * osk_key_h(server), osk_key_h(server), 0);
    } else if (server->osk_symbols) {
        osk_row(server, s1, 10, y, osk_key_h(server), 0);
		osk_row(server, s2, 10, y + osk_key_h(server), osk_key_h(server), 0);
		osk_row(server, s3, 10, y + 2 * osk_key_h(server), osk_key_h(server), 0);
		osk_grid_row(server, bottom_symbols, 6, y + 3 * osk_key_h(server));
	} else {
		osk_row(server, l1, 10, y, osk_key_h(server), 0);
		osk_grid_row(server, l2, 9, y + osk_key_h(server));
		osk_grid_row(server, l3, 9, y + 2 * osk_key_h(server));
		osk_grid_row(server, bottom_letters, 6, y + 3 * osk_key_h(server));
	}
	server->osk_h = y + 4 * osk_key_h(server);
	osk_publish(server);
}

/* The key under the finger, drawn again larger just above it, where the
 * finger does not hide it. Letters and symbols only. */
static void draw_keypop(struct zt_server *server) {
	bool was = server->keypop;
	server->keypop = false;
	if (!server->auth_active && server->osk_pressed >= 0 && server->osk_pressed < server->n_keys) {
		struct osk_key *key = &server->keys[server->osk_pressed];
		if (key->label && key->action == ACT_CHAR && strlen(key->label) == 1 &&
				key->label[0] != ' ') {
			double w = key->w + 16, h = osk_key_h(server) + 10;
			cairo_t *cr;
			struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
			set_rgb(cr, server->accent);
			cairo_paint(cr);
			char label[2] = { key->label[0], 0 };
			if (label[0] >= 'a' && label[0] <= 'z' && server->osk_shift) {
				label[0] -= 32;
			}
			cairo_set_source_rgb(cr, 1, 1, 1);
			draw_text(cr, label, FONT_REGULAR, ZT_FONT_KEYPOP, 0, 0, w, h, true);
			zt_buffer_show(server, &server->keypop_layer, buffer, cr, w, h);
			/* (view points: over the keyboard, inside the apps' area) */
			double x = key->x + key->w / 2 - w / 2;
			x = x < 0 ? 0 : x > area_w(server) - w ? area_w(server) - w : x;
			server->keypop_x = (float)(area_x(server) + x);
			server->keypop_y = (float)(osk_top(server) + key->y - h);
			server->keypop = true;
		}
	}
	if (was != server->keypop) {
		damage(server);
	}
}

void draw_osk(struct zt_server *server) {
	int pw = (int)ceil(area_w(server) * server->scale);	/* (the apps' area wide) */
	int ph = (int)ceil(server->osk_h * server->scale);
	int tw = (pw + 63) / 64 * 64;
	int th = (ph + 63) / 64 * 64;

	if (server->osk_base_dirty || !server->osk_base_surface ||
			cairo_image_surface_get_width(server->osk_base_surface) != tw ||
			cairo_image_surface_get_height(server->osk_base_surface) != th) {
		if (server->osk_base_surface) {
			cairo_surface_destroy(server->osk_base_surface);
		}
		server->osk_base_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tw, th);
		cairo_t *bcr = cairo_create(server->osk_base_surface);
		cairo_scale(bcr, server->scale, server->scale);
		/* dark: black between grey keys with white labels; light: a light grey
		 * base, lighter keys, the theme's ink on them (latched and pressed keys
		 * are the accent with white in both) */
		bool light = shell_light(server);
		if (light) {
			cairo_set_source_rgb(bcr, ZT_RGB_OSK_BG_LIGHT);
		} else {
			cairo_set_source_rgb(bcr, 0, 0, 0);
		}
		cairo_paint(bcr);

		for (int i = 0; i < server->n_keys; i++) {
			struct osk_key *key = &server->keys[i];
			bool latched = (key->action == ACT_SHIFT && server->osk_shift) ||
				(key->action == ACT_CTRL && server->osk_ctrl) ||
				(key->action == ACT_ALT && server->osk_alt);
			bool letter = key->label && strlen(key->label) == 1;
			if (latched) {
				set_rgb(bcr, server->accent);
			} else if (letter) {
				if (light) cairo_set_source_rgb(bcr, ZT_RGB_OSK_KEY_LIGHT);
				else cairo_set_source_rgb(bcr, ZT_RGB_OSK_KEY_DARK);
			} else {
				if (light) cairo_set_source_rgb(bcr, ZT_RGB_OSK_FN_LIGHT);
				else cairo_set_source_rgb(bcr, ZT_RGB_OSK_FN_DARK);
			}
			cairo_rectangle(bcr, key->x, key->y, key->w, key->h);
			cairo_fill(bcr);
			if (light && !latched) {
				set_rgb(bcr, shell_fg_color(server));
			} else {
				cairo_set_source_rgb(bcr, 1, 1, 1);
			}
			if (key->icon) {
				const char *icon = key->action == ACT_SHIFT && server->osk_shift ?
					"shift-on" : key->icon;
				draw_icon(bcr, icon, key->x + key->w / 2, key->y + key->h / 2, 18);
			} else {
				char label[16];
				snprintf(label, sizeof(label), "%s", key->label);
				if (letter && label[0] >= 'a' && label[0] <= 'z' && server->osk_shift) {
					label[0] -= 32;
				}
				draw_text(bcr, label, FONT_REGULAR,
					server->osk_emoji && key->action == ACT_CHAR ? ZT_FONT_OSK_EMOJI :
					letter ? ZT_FONT_OSK_LETTER : ZT_FONT_OSK_FN, key->x, key->y,
					key->w, key->h, true);
			}
		}
		cairo_destroy(bcr);
		cairo_surface_flush(server->osk_base_surface);
		server->osk_base_dirty = false;
	}

	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, area_w(server), server->osk_h, &cr);
	int stride = cairo_image_surface_get_stride(buffer->surface);
	int base_stride = cairo_image_surface_get_stride(server->osk_base_surface);
	if (stride == base_stride) {
		memcpy(cairo_image_surface_get_data(buffer->surface),
			cairo_image_surface_get_data(server->osk_base_surface),
			stride * th);
	} else {
		for (int r = 0; r < th; r++) {
			memcpy(cairo_image_surface_get_data(buffer->surface) + r * stride,
				cairo_image_surface_get_data(server->osk_base_surface) + r * base_stride,
				stride < base_stride ? stride : base_stride);
		}
	}
	cairo_surface_mark_dirty(buffer->surface);

	if (server->osk_pressed >= 0 && server->osk_pressed < server->n_keys) {
		struct osk_key *key = &server->keys[server->osk_pressed];
		set_rgb(cr, server->accent);
		cairo_rectangle(cr, key->x, key->y, key->w, key->h);
		cairo_fill(cr);
		cairo_set_source_rgb(cr, 1, 1, 1);
		if (key->icon) {
			const char *icon = key->action == ACT_SHIFT && server->osk_shift ?
				"shift-on" : key->icon;
			draw_icon(cr, icon, key->x + key->w / 2, key->y + key->h / 2, 18);
		} else {
			char label[16];
			snprintf(label, sizeof(label), "%s", key->label);
			bool letter = key->label && strlen(key->label) == 1;
			if (letter && label[0] >= 'a' && label[0] <= 'z' && server->osk_shift) {
				label[0] -= 32;
			}
			draw_text(cr, label, FONT_REGULAR,
				server->osk_emoji && key->action == ACT_CHAR ? ZT_FONT_OSK_EMOJI :
				letter ? ZT_FONT_OSK_LETTER : ZT_FONT_OSK_FN, key->x, key->y,
				key->w, key->h, true);
		}
	}

    bool light = shell_light(server);
    if (server->osk_trackpad) {
        if (light) cairo_set_source_rgb(cr, ZT_RGB_OSK_TRACK_LIGHT);
        else cairo_set_source_rgb(cr, ZT_RGB_OSK_TRACK_DARK);
        cairo_paint(cr);
        if (light) cairo_set_source_rgb(cr, ZT_RGB_SUBTEXT_LIGHT);
        else cairo_set_source_rgb(cr, ZT_RGB_PLACEHOLDER);
        draw_text(cr, "move cursor", FONT_REGULAR, ZT_FONT_OSK_TRACKPAD, 0, 0,
            area_w(server), server->osk_h, true);
    }
    /* The corner dot stays small; its invisible touch target is larger. */
    if (light) set_rgb(cr, shell_bg_color(server));
    else cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_arc(cr, osk_dot_x(server), osk_dot_y(server), 10, 0, 2 * M_PI);
    cairo_fill(cr);
    set_rgb(cr, server->accent);
    cairo_arc(cr, osk_dot_x(server), osk_dot_y(server), 3.5, 0, 2 * M_PI);
    cairo_fill(cr);
	zt_buffer_show(server, &server->osk_layer, buffer, cr, area_w(server), server->osk_h);
	draw_keypop(server);
}

/* ---- virtual keyboard ---------------------------------------------------- */

const struct wlr_keyboard_impl vkbd_impl = { .name = "ztmetro-osk" };

/* A real key press: terminals and anything else that ignores text-input see
 * exactly what a hardware keyboard would send. */
void vkbd_send(struct zt_server *server, uint32_t keycode, bool shift) {
	struct xkb_keymap *keymap = server->vkbd.keymap;
	uint32_t depressed = 0;
	if (shift) {
		depressed |= 1u << xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_SHIFT);
	}
	if (server->osk_ctrl) {
		depressed |= 1u << xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_CTRL);
	}
	if (server->osk_alt) {
		depressed |= 1u << xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_ALT);
	}
	struct wlr_keyboard_modifiers mods = { .depressed = depressed };
	struct wlr_keyboard_modifiers none = {0};
	uint32_t t = now_ms();
	wlr_seat_set_keyboard(server->seat, &server->vkbd);
	/* Waydroid feeds evdev events to Android and ignores wl_keyboard modifiers.
	 * Its Generic.kcm already matches our US ASCII keys. Send the physical
	 * modifier edges as well, only for Waydroid; XKB clients retain their
	 * existing modifier-only path and custom Unicode keymap. */
	const char *app_id = server->shown ? server->shown->xdg_toplevel->app_id : NULL;
	bool waydroid = app_id && (!strncmp(app_id, "waydroid.", 9) || !strcmp(app_id, "Waydroid"));
	uint32_t modifier_keys[3];
	size_t n_modifiers = 0;
	if (waydroid) {
		if (shift) modifier_keys[n_modifiers++] = KEY_LEFTSHIFT;
		if (server->osk_ctrl) modifier_keys[n_modifiers++] = KEY_LEFTCTRL;
		if (server->osk_alt) modifier_keys[n_modifiers++] = KEY_LEFTALT;
		for (size_t i = 0; i < n_modifiers; i++) {
			wlr_seat_keyboard_notify_key(server->seat, t, modifier_keys[i], WL_KEYBOARD_KEY_STATE_PRESSED);
		}
	}
	wlr_seat_keyboard_notify_modifiers(server->seat, &mods);
	wlr_seat_keyboard_notify_key(server->seat, t, keycode, WL_KEYBOARD_KEY_STATE_PRESSED);
	wlr_seat_keyboard_notify_key(server->seat, t, keycode, WL_KEYBOARD_KEY_STATE_RELEASED);
	while (n_modifiers > 0) {
		wlr_seat_keyboard_notify_key(server->seat, t, modifier_keys[--n_modifiers], WL_KEYBOARD_KEY_STATE_RELEASED);
	}
	wlr_seat_keyboard_notify_modifiers(server->seat, &none);
}

/* Text-input clients may let their input method consume keyboard events.
 * Commit printable OSK text to the enabled, focused editor exactly once;
 * shortcuts and editing/navigation keys continue through the keyboard. */
bool osk_commit_text(struct zt_server *server, uint32_t keycode, bool shift) {
	if (server->osk_ctrl || server->osk_alt) return false;
	const xkb_keysym_t *syms = NULL;
	int n = xkb_keymap_key_get_syms_by_level(server->vkbd.keymap,
		keycode + 8, 0, shift ? 1 : 0, &syms);
	char text[64] = "";
	if (n != 1 || xkb_keysym_to_utf8(syms[0], text, sizeof(text)) <= 1 ||
			(unsigned char)text[0] < 0x20 || text[0] == 0x7f) return false;
	struct zt_text_input *ti;
	wl_list_for_each(ti, &server->text_inputs, link) {
		if (ti->input->current_enabled && ti->input->focused_surface &&
				ti->input->focused_surface == server->seat->keyboard_state.focused_surface) {
			wlr_text_input_v3_send_commit_string(ti->input, text);
			wlr_text_input_v3_send_done(ti->input);
			return true;
		}
	}
	return false;
}

