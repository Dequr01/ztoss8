#include "ztmetro_internal.h"
#include "zt_cairo.h"

/* ---- what the shell draws itself: cairo, then a texture ------------------- */


/* A drawing of w x h points at the output scale, with a cairo context already
 * scaled so that drawing happens in points. */
struct zt_buffer *zt_buffer_create(struct zt_server *server, double w, double h,
		cairo_t **cr) {
	struct zt_buffer *buffer = calloc(1, sizeof(*buffer));
	int pw = (int)ceil(w * server->scale), ph = (int)ceil(h * server->scale);
	buffer->pw = pw;
	buffer->ph = ph;
	buffer->t0 = ftrace_clock();
	/* Padded to a multiple of 64 pixels each way: a 142-pixel-square texture
	 * came out as horizontal streaks on the Mali-G72 under Panfrost. The quad
	 * samples only the part that was drawn. */
	buffer->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
		(pw + 63) / 64 * 64, (ph + 63) / 64 * 64);
	*cr = cairo_create(buffer->surface);
	cairo_scale(*cr, server->scale, server->scale);
	return buffer;
}

/* With --render DIR nothing is shown: each drawing is saved there instead,
 * under the name set just before it is made. That is how the look is checked
 * without touching the session on the screen. */
const char *g_dump_dir, *g_dump_name;

/* Finish the drawing and make it `layer`'s texture. Cairo's ARGB32 is BGRA in
 * memory; it is uploaded as it is and the shader swaps the channels. */
__attribute__((noinline)) void zt_buffer_show(struct zt_server *server, struct zt_layer *layer,
		struct zt_buffer *buffer, cairo_t *cr, double w, double h) {
	cairo_destroy(cr);
	cairo_surface_flush(buffer->surface);
	if (g_dump_dir && g_dump_name) {
		char path[512];
		snprintf(path, sizeof(path), "%s/%s.png", g_dump_dir, g_dump_name);
		/* only the part that was drawn on, without the texture padding */
		cairo_surface_t *part = cairo_surface_create_for_rectangle(buffer->surface, 0, 0,
			buffer->pw, buffer->ph);
		cairo_surface_write_to_png(part, path);
		cairo_surface_destroy(part);
	}
	if (server->ftrace) {
		/* the frame trace: what was painted and uploaded, and for how long */
		char what[96];
		extern char __executable_start;
		snprintf(what, sizeof(what), "paint %#lx %dx%d",
			(unsigned long)((char *)__builtin_return_address(0) - &__executable_start),
			buffer->pw, buffer->ph);
		ftrace_mark(server, what, ftrace_clock() - buffer->t0);
	}
	layer->pw = buffer->pw;
	layer->ph = buffer->ph;
	layer->tw = cairo_image_surface_get_width(buffer->surface);
	layer->th = cairo_image_surface_get_height(buffer->surface);
	layer->w = w;
	layer->h = h;
	if (gl_begin(server)) {
		bool created = false;
		if (!layer->tex) {
			glGenTextures(1, &layer->tex);
			created = true;
		}
		glBindTexture(GL_TEXTURE_2D, layer->tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
#ifdef GL_UNPACK_ROW_LENGTH_EXT
		glPixelStorei(GL_UNPACK_ROW_LENGTH_EXT, 0);
#endif
		/* Shade and status layers are redrawn when their contents change, but
		 * their dimensions usually stay fixed. Keep the GPU allocation and only
		 * replace its pixels; reallocating it on every shade update stalls some
		 * mobile GLES drivers. */
		frame_uploads++;
		if (layer != &server->status_layer && layer != &server->nav_layer &&
				layer != &server->peek_layer && layer != &server->plug_layer &&
				layer != &server->shade_layer && layer != &server->status_clock2) {
			layer_gen++;	/* (the bars' own rows are drawn over the frost, not under it) */
		}
		frame_upload_bytes += (double)layer->tw * layer->th * 4;
		if (created || layer->alloc_tw != layer->tw || layer->alloc_th != layer->th) {
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, layer->tw, layer->th, 0, GL_RGBA,
				GL_UNSIGNED_BYTE, cairo_image_surface_get_data(buffer->surface));
			layer->alloc_tw = layer->tw;
			layer->alloc_th = layer->th;
		} else {
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, layer->tw, layer->th, GL_RGBA,
				GL_UNSIGNED_BYTE, cairo_image_surface_get_data(buffer->surface));
		}
		glBindTexture(GL_TEXTURE_2D, 0);
		GLenum error = glGetError();
		if (error != GL_NO_ERROR) {
			wlr_log(WLR_ERROR, "layer upload failed (GL 0x%x); releasing texture", error);
			glDeleteTextures(1, &layer->tex);
			layer->tex = 0;
			layer->alloc_tw = layer->alloc_th = 0;
		}
		gl_end(server);
	}
	cairo_surface_destroy(buffer->surface);
	free(buffer);
	damage(server);
}

void layer_draw(struct zt_server *server, struct zt_layer *layer, float x, float y,
		float alpha) {
	float m[16];
	mat_identity(m);
	mat_translate(m, x, y);
	mat_scale(m, layer->w, layer->h);
	quad(server, GL_TEXTURE_2D, layer->tex, m, alpha, true, false,
		(float)layer->pw / layer->tw, (float)layer->ph / layer->th);
}

/* A layer swung in about its top edge: the Windows Phone toast swivel
 * (MessageToastShow, -45 deg about X to 0; the firmware's value). `t` is 0
 * hidden, 1 fully in. */
void layer_draw_swivel(struct zt_server *server, struct zt_layer *layer, float t) {
	float m[16], angle = -45.0f * (1.0f - (t < 0 ? 0 : t > 1 ? 1 : t));
	mat_identity(m);
	mat_translate(m, area_x(server), 0);	/* the top edge, where it pivots (the view's top, over the apps' area) */
	mat_rotate_x(m, angle);
	mat_scale(m, layer->w, layer->h);
	quad(server, GL_TEXTURE_2D, layer->tex, m, t, true, false,
		(float)layer->pw / layer->tw, (float)layer->ph / layer->th);
}

/* An SDK app is ready: its entrance starts now, on its side, and it is
 * uncovered at once (the entrance begins in black). */
void app_ready(struct zt_server *server, struct zt_toplevel *toplevel) {
	if (!toplevel->awaiting) {
		return;
	}
	toplevel->awaiting = false;
	wlr_log(WLR_INFO, "ready: '%s'%s", toplevel->xdg_toplevel->app_id ? toplevel->xdg_toplevel->app_id : "?",
		toplevel == server->shown ? ", uncovered" : " (not in front)");
	if (toplevel == server->shown) {
		server->loading_since = 0;
		server->app_alpha = 1.0f;
	}
	damage(server);
}

/* While an app starts and shows nothing yet, once Start has gone: the phone's
 * "Loading..." in the middle of the app's area, and its five dots crossing
 * just above, on the launch's clock (an SDK app's first frame carries them on
 * from the same place, in the same step). Each frame asks for the next. */
// moved to zt_windows.h
void set_rgb(cairo_t *cr, uint32_t color);
bool shell_light(struct zt_server *server);
void draw_text(cairo_t *cr, const char *text, const char *font, double size,
		double x, double y, double box_w, double box_h, bool centre);
#define LOADING_X	20.0f
bool loading_active(struct zt_server *server) {
    return server->loading_since && (!server->shown || server->shown->awaiting) &&
        server->switch_t <= 0.001f && !server->locked;
}

void prepare_loading(struct zt_server *server) {
	if (!server->loading_text.tex) {
		cairo_t *cr;
		struct zt_buffer *buffer = zt_buffer_create(server, 200, 30, &cr);
		/* on the frame's base: the theme's ink (white in dark, as it was) */
		double ink = shell_light(server) ? 0 : 1;
		cairo_set_source_rgb(cr, ink, ink, ink);
		draw_text(cr, "Loading...", FONT_SEMILIGHT, ZT_FONT_LOADING, 0, 0, 0, 0, false);
		zt_buffer_show(server, &server->loading_text, buffer, cr, 200, 30);
		buffer = zt_buffer_create(server, 3, 3, &cr);
		set_rgb(cr, server->accent);
		cairo_paint(cr);
		zt_buffer_show(server, &server->loading_dot, buffer, cr, 3, 3);
	}
}

void prepare_compiling(struct zt_server *server) {
    if (server->compiling_text.tex) return;
    double width = area_w(server) - 40;	/* (the apps' area of the view; baked once) */
    cairo_t *cr;
    struct zt_buffer *buffer = zt_buffer_create(server, width, 150, &cr);
    /* the theme's ink, for the outlines and "Stop" too (white in dark, as it was) */
    double ink = shell_light(server) ? 0 : 1;
    cairo_set_source_rgb(cr, ink, ink, ink);
    draw_text(cr, "Compiling with", FONT_SEMILIGHT, ZT_FONT_LOADING, 0, 0, 0, 0, false);
    draw_text(cr, "ztOSAndroidRuntimeV1", FONT_SEMILIGHT, ZT_FONT_LOADING, 0, 27, 0, 0, false);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 0.5, 70.5, width - 1, 5);
    cairo_stroke(cr);
    cairo_rectangle(cr, 0.5, 100.5, 119, 43);
    cairo_stroke(cr);
    draw_text(cr, "Stop", FONT_SEMILIGHT, ZT_FONT_LOADING, 0, 100, 120, 44, true);
    zt_buffer_show(server, &server->compiling_text, buffer, cr, width, 150);
    buffer = zt_buffer_create(server, 64, 4, &cr);
    set_rgb(cr, server->accent);
    cairo_paint(cr);
    zt_buffer_show(server, &server->compiling_bar, buffer, cr, 64, 4);
}

void draw_loading(struct zt_server *server) {
	uint32_t now = now_ms();
	if (retro_on(server) && !server->android_compiling) {
		return;	/* the DotMatrix home has its own: OPENING and the throbber */
	}
	if (server->shown && server->shown->awaiting && now - server->shown->awaiting_since > 4000) {
		app_ready(server, server->shown);	/* never said: shown anyway */
	}
	bool waiting = !server->shown || server->shown->awaiting;
	if (!server->loading_since || !waiting || server->switch_t > 0.001f || server->locked) {
		return;
	}
	uint32_t since = now - server->loading_since;
	uint32_t gone = menu_ms(server, (uint32_t)start_out_ms(server) + TURN_GAP_MS) + 150;
	if (since > gone && !server->shown && server->start_t < 0.5f) {
		/* given up on, or Start has come back after leaving: no more frames for it */
		server->loading_since = 0;
		return;
	}
	if (since < gone) {
		return;		/* Start still leaving: nothing yet (a quick app needs none) */
	}
	prepare_loading(server);

	static uint32_t logged;
	if (logged != server->loading_since) {
		logged = server->loading_since;
		wlr_log(WLR_INFO, "loading screen up, %u ms after the launch", since);
	}
	float alpha = fminf(1.0f, (float)(since - gone) / 150.0f);
	/* (view points, drawn with view_begin: the middle of the apps' area) */
	float mid = area_y(server) + area_h(server) / 2.0f, ax = (float)area_x(server);
	if (server->android_compiling) {
        prepare_compiling(server);
        layer_draw(server, &server->compiling_text, ax + 20, mid - 45, alpha);
        float progress = (sinf((float)since / 450.0f) + 1.0f) / 2.0f;
        layer_draw(server, &server->compiling_bar,
            ax + 21 + progress * fmaxf(0, area_w(server) - 106), mid + 26, alpha);
        return;
    }
    layer_draw(server, &server->loading_text, ax + LOADING_X, mid, alpha);
	uint32_t t = since % 2600;
	for (int i = 0; i < 5; i++) {
		float k = ((float)t - i * 160.0f) / 1700.0f;
		if (k <= 0 || k >= 1) {
			continue;
		}
		float u = 2 * k - 1;
		float x = ax + area_w(server) * (0.5f + 0.5f * (0.25f * u + 0.75f * u * u * u));
		layer_draw(server, &server->loading_dot, x - 1.5f, mid - 12.0f, alpha);
	}
}

void set_rgb(cairo_t *cr, uint32_t color) {
	if (dots()) {
		/* the palette's two colours, whatever Metro's accent is */
		int p = g_palette && *g_palette >= 0 && *g_palette < DM_PALETTES ? *g_palette : 0;
		color = dm_palette_colour(color, dm_palettes[p][0], dm_palettes[p][1]);
	}
	cairo_set_source_rgb(cr, ((color >> 16) & 0xff) / 255.0,
		((color >> 8) & 0xff) / 255.0, (color & 0xff) / 255.0);
}

/* Metro's background and foreground for the shell's chrome, modelled on the
 * SDK's Z_THEME_DARK / Z_THEME_LIGHT. Dark (today): bg black, fg white; Light:
 * bg white, fg black. The accent is unchanged. DotMatrix draws from its own
 * palette and ignores the theme: under it these are always the dark ones,
 * whatever theme was saved. The style is asked, not retro_on(), because the
 * drawing helpers turn to dots by the style alone (dots()). */
bool shell_light(struct zt_server *server) {
	return server->theme == THEME_LIGHT && server->style != STYLE_DOTMATRIX;
}
uint32_t shell_bg_color(struct zt_server *server) {
	return shell_light(server) ? 0xffffff : 0x000000;
}
uint32_t shell_fg_color(struct zt_server *server) {
	return shell_light(server) ? 0x000000 : 0xffffff;
}
/* The theme's background and ink as the GL plain-rectangle textures. */
GLuint shell_bg_tex(struct zt_server *server) {
	return shell_light(server) ? server->white_tex : server->black_tex;
}
GLuint shell_fg_tex(struct zt_server *server) {
	return shell_light(server) ? server->black_tex : server->white_tex;
}

/* Text of `size` points with its top left at (x, y); centred in a box of
 * box_w x box_h when centre is set. */
void draw_text(cairo_t *cr, const char *text, const char *font, double size,
		double x, double y, double box_w, double box_h, bool centre) {
	if (dots()) {
		dm_type(cr, text, size, x, y, box_w, box_h, centre, 0);
		return;
	}
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = pango_font_description_from_string(font);
	/* sizes are in points of our own coordinate space, not typographic ones */
	pango_font_description_set_absolute_size(desc, size * PANGO_SCALE);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_text(layout, text, -1);
	if (box_w > 0) {
		pango_layout_set_width(layout, (int)(box_w * PANGO_SCALE));
		pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	}
	if (centre) {
		int tw, th;
		pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
		pango_layout_get_pixel_size(layout, &tw, &th);
		y += (box_h - th) / 2;
	}
	cairo_move_to(cr, x, y);
	pango_cairo_show_layout(cr, layout);
	pango_font_description_free(desc);
	g_object_unref(layout);
}

/* Text wrapped word by word in `width`, top left at x, y; returns its
 * height. cr NULL only measures. */
double wrap_text(cairo_t *cr, const char *text, const char *font, double size,
		double x, double y, double width, bool centre) {
	if (dots()) {
		return dm_type(cr, text, size, x, y, 0, 0, false, width);
	}
	cairo_surface_t *scratch = NULL;
	cairo_t *m = cr;
	if (!m) {
		scratch = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
		m = cairo_create(scratch);
	}
	PangoLayout *layout = pango_cairo_create_layout(m);
	PangoFontDescription *desc = pango_font_description_from_string(font);
	pango_font_description_set_absolute_size(desc, size * PANGO_SCALE);
	pango_layout_set_font_description(layout, desc);
	pango_layout_set_width(layout, (int)(width * PANGO_SCALE));
	pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
	if (centre) {
		pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
	}
	pango_layout_set_text(layout, text, -1);
	int tw, th;
	pango_layout_get_pixel_size(layout, &tw, &th);
	if (cr) {
		cairo_move_to(cr, x, y);
		pango_cairo_show_layout(cr, layout);
	}
	pango_font_description_free(desc);
	g_object_unref(layout);
	if (scratch) {
		cairo_destroy(m);
		cairo_surface_destroy(scratch);
	}
	return th;
}

static void shift_arrow_path(cairo_t *cr, double u) {
	cairo_move_to(cr, 0, -u * 0.8);
	cairo_line_to(cr, u * 0.75, -u * 0.05);
	cairo_line_to(cr, u * 0.35, -u * 0.05);
	cairo_line_to(cr, u * 0.35, u * 0.7);
	cairo_line_to(cr, -u * 0.35, u * 0.7);
	cairo_line_to(cr, -u * 0.35, -u * 0.05);
	cairo_line_to(cr, -u * 0.75, -u * 0.05);
	cairo_close_path(cr);
}

/*
 * Line glyphs, drawn here rather than taken from an icon font. Each is drawn
 * in a box of `s` points centred on (cx, cy), in the current colour.
 */
/* The Windows Phone app glyphs, by their Segoe UI Symbol codepoints (the font
 * the firmware draws its tiles with). Mapped names render the real glyph; every
 * other name falls through to the hand-drawn vectors below. */
bool draw_icon_symbol(cairo_t *cr, const char *name, double cx, double cy, double s) {
	static const struct { const char *name, *glyph; } sym[] = {
		{ "phone",    u8"" }, { "people",   u8"" },
		{ "message",  u8"\ue15f" }, { "mail",     u8"" },
		{ "music",    u8"" }, { "camera",   u8"" },
		{ "calendar", u8"" }, { "store",    u8"" },
		{ "map",      u8"" },
		{ "gear", u8"\ue115" }, { "battery", u8"\U0001f50b" },
		{ "photos", u8"\ue158" }, { "folder", u8"\ue188" },
		{ "browser", u8"\ue128" }, { "clock", u8"\ue121" },
		{ "calculator", u8"\ue1d0" }, { "devices", u8"\ue212" },
	};
	const char *g = NULL;
	for (size_t i = 0; i < sizeof(sym) / sizeof(sym[0]); i++) {
		if (strcmp(name, sym[i].name) == 0) { g = sym[i].glyph; break; }
	}
	if (!g) {
		return false;
	}
	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *desc = pango_font_description_from_string("Segoe UI Symbol");
	pango_font_description_set_absolute_size(desc, s * 1.1 * PANGO_SCALE);
	pango_layout_set_font_description(layout, desc);
	/* Unicode's battery defaults to emoji presentation. Keep all mapped
	 * symbols in this font, including on systems with a colour emoji font. */
	PangoAttrList *attrs = pango_attr_list_new();
	pango_attr_list_insert(attrs, pango_attr_fallback_new(FALSE));
	pango_layout_set_attributes(layout, attrs);
	pango_attr_list_unref(attrs);
	pango_layout_set_text(layout, g, -1);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, NULL);
	cairo_move_to(cr, cx - ink.x - ink.width / 2.0, cy - ink.y - ink.height / 2.0);
	pango_cairo_show_layout(cr, layout);
	pango_font_description_free(desc);
	g_object_unref(layout);
	return true;
}

struct icon_args { const char *name; double cx, cy, s; };
static bool g_dotting;		/* drawing a glyph's shape for dm_dotify */
static void icon_shape(cairo_t *cr, void *data);

void draw_icon_vector(cairo_t *cr, const char *name, double cx, double cy, double s) {
	if (dots() && !g_dotting) {
		/* the same glyph, as dots about nine across */
		struct icon_args a = { name, cx, cy, s };
		g_dotting = true;
		dm_dotify(cr, cx - s * 0.6, cy - s * 0.6, s * 1.2, s * 1.2, s / 9, icon_shape, &a);
		g_dotting = false;
		return;
	}
	if (draw_icon_symbol(cr, name, cx, cy, s)) {
		return;
	}
	double u = s / 2;
	cairo_save(cr);
	cairo_translate(cr, cx, cy);
	cairo_set_line_width(cr, fmax(1.2, s * 0.07));
	cairo_set_line_cap(cr, CAIRO_LINE_CAP_SQUARE);
	cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
	if (strcmp(name, "terminal") == 0) {
		cairo_move_to(cr, -u * 0.8, -u * 0.5);
		cairo_line_to(cr, -u * 0.1, 0);
		cairo_line_to(cr, -u * 0.8, u * 0.5);
		cairo_move_to(cr, u * 0.1, u * 0.55);
		cairo_line_to(cr, u * 0.8, u * 0.55);
		cairo_stroke(cr);
	} else if (strcmp(name, "gear") == 0) {
		/* a solid cog: eight square teeth round a disc, with a hole through it */
		for (int i = 0; i < 8; i++) {
			double a0 = i * M_PI / 4 - 0.2, a1 = i * M_PI / 4 + 0.2;
			double b0 = a1 + 0.12, b1 = (i + 1) * M_PI / 4 - 0.2 - 0.12;
			if (i == 0) {
				cairo_move_to(cr, cos(a0) * u * 0.95, sin(a0) * u * 0.95);
			} else {
				cairo_line_to(cr, cos(a0) * u * 0.95, sin(a0) * u * 0.95);
			}
			cairo_line_to(cr, cos(a1) * u * 0.95, sin(a1) * u * 0.95);
			cairo_line_to(cr, cos(b0) * u * 0.7, sin(b0) * u * 0.7);
			cairo_line_to(cr, cos(b1) * u * 0.7, sin(b1) * u * 0.7);
		}
		cairo_close_path(cr);
		cairo_new_sub_path(cr);
		cairo_arc(cr, 0, 0, u * 0.3, 0, 2 * M_PI);
		cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
		cairo_fill(cr);
	} else if (strcmp(name, "folder") == 0) {
		cairo_move_to(cr, -u * 0.85, -u * 0.6);
		cairo_line_to(cr, -u * 0.2, -u * 0.6);
		cairo_line_to(cr, 0, -u * 0.35);
		cairo_line_to(cr, u * 0.85, -u * 0.35);
		cairo_line_to(cr, u * 0.85, u * 0.6);
		cairo_line_to(cr, -u * 0.85, u * 0.6);
		cairo_close_path(cr);
		cairo_stroke(cr);
	} else if (strcmp(name, "globe") == 0) {
		cairo_arc(cr, 0, 0, u * 0.8, 0, 2 * M_PI);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.8, 0);
		cairo_line_to(cr, u * 0.8, 0);
		cairo_stroke(cr);
		cairo_save(cr);
		cairo_scale(cr, 0.45, 1);
		cairo_arc(cr, 0, 0, u * 0.8, 0, 2 * M_PI);
		cairo_restore(cr);
		cairo_stroke(cr);
	} else if (strcmp(name, "chart") == 0) {
		cairo_move_to(cr, -u * 0.8, u * 0.3);
		cairo_line_to(cr, -u * 0.35, -u * 0.1);
		cairo_line_to(cr, u * 0.05, u * 0.25);
		cairo_line_to(cr, u * 0.8, -u * 0.6);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.8, u * 0.7);
		cairo_line_to(cr, u * 0.8, u * 0.7);
		cairo_stroke(cr);
	} else if (strcmp(name, "pencil") == 0) {
		cairo_move_to(cr, -u * 0.75, u * 0.75);
		cairo_line_to(cr, -u * 0.6, u * 0.25);
		cairo_line_to(cr, u * 0.4, -u * 0.75);
		cairo_line_to(cr, u * 0.75, -u * 0.4);
		cairo_line_to(cr, -u * 0.25, u * 0.6);
		cairo_close_path(cr);
		cairo_stroke(cr);
	} else if (strcmp(name, "store") == 0) {
		cairo_rectangle(cr, -u * 0.75, -u * 0.3, u * 1.5, u * 1.05);
		cairo_stroke(cr);
		cairo_arc(cr, 0, -u * 0.3, u * 0.38, M_PI, 2 * M_PI);
		cairo_stroke(cr);
	} else if (strcmp(name, "back") == 0) {
		cairo_move_to(cr, u * 0.8, 0);
		cairo_line_to(cr, -u * 0.75, 0);
		cairo_move_to(cr, -u * 0.15, -u * 0.6);
		cairo_line_to(cr, -u * 0.75, 0);
		cairo_line_to(cr, -u * 0.15, u * 0.6);
		cairo_stroke(cr);
	} else if (strcmp(name, "search") == 0) {
		/* the lens sits top right, the handle runs down to the left; both
		 * in the same stroke as the back arrow beside it */
		cairo_arc(cr, u * 0.28, -u * 0.28, u * 0.52, 0, 2 * M_PI);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.14, u * 0.14);
		cairo_line_to(cr, -u * 0.74, u * 0.74);
		cairo_stroke(cr);
	} else if (strcmp(name, "shift") == 0) {
		shift_arrow_path(cr, u);
		cairo_stroke(cr);
	} else if (strcmp(name, "shift-on") == 0) {
		shift_arrow_path(cr, u);
		cairo_fill(cr);
	} else if (strcmp(name, "backspace") == 0) {
		cairo_move_to(cr, -u * 0.9, 0);
		cairo_line_to(cr, -u * 0.35, -u * 0.55);
		cairo_line_to(cr, u * 0.9, -u * 0.55);
		cairo_line_to(cr, u * 0.9, u * 0.55);
		cairo_line_to(cr, -u * 0.35, u * 0.55);
		cairo_close_path(cr);
		cairo_stroke(cr);
		cairo_move_to(cr, 0, -u * 0.25);
		cairo_line_to(cr, u * 0.5, u * 0.25);
		cairo_move_to(cr, u * 0.5, -u * 0.25);
		cairo_line_to(cr, 0, u * 0.25);
		cairo_stroke(cr);
	} else if (strcmp(name, "enter") == 0) {
		cairo_move_to(cr, u * 0.7, -u * 0.6);
		cairo_line_to(cr, u * 0.7, u * 0.2);
		cairo_line_to(cr, -u * 0.7, u * 0.2);
		cairo_move_to(cr, -u * 0.25, -u * 0.25);
		cairo_line_to(cr, -u * 0.7, u * 0.2);
		cairo_line_to(cr, -u * 0.25, u * 0.65);
		cairo_stroke(cr);
	} else if (strcmp(name, "smiley") == 0 || strcmp(name, "emoji") == 0) {
		/* Windows Phone 8.1 keyboard smiley icon */
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
		cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
		cairo_arc(cr, 0, 0, u * 0.78, 0, 2 * M_PI);
		cairo_stroke(cr);
		cairo_arc(cr, -u * 0.28, -u * 0.20, u * 0.10, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_arc(cr, u * 0.28, -u * 0.20, u * 0.10, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_arc(cr, 0, -u * 0.04, u * 0.48, M_PI * 0.20, M_PI * 0.80);
		cairo_stroke(cr);
	} else if (strncmp(name, "arrow-", 6) == 0) {
		double turn = name[6] == 'l' ? 0 : name[6] == 'u' ? M_PI / 2 :
			name[6] == 'r' ? M_PI : -M_PI / 2;
		cairo_rotate(cr, turn);
		cairo_move_to(cr, u * 0.3, -u * 0.6);
		cairo_line_to(cr, -u * 0.4, 0);
		cairo_line_to(cr, u * 0.3, u * 0.6);
		cairo_stroke(cr);
	} else if (strcmp(name, "wifi") == 0) {
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
		cairo_set_line_width(cr, fmax(1.3, s * 0.09));
		for (int i = 1; i <= 3; i++) {
			double r = u * (0.33 * i);
			cairo_new_sub_path(cr);
			cairo_arc(cr, 0, u * 0.45, r, -M_PI * 0.78, -M_PI * 0.22);
			cairo_stroke(cr);
		}
		cairo_arc(cr, 0, u * 0.45, fmax(1.2, s * 0.08), 0, 2 * M_PI);
		cairo_fill(cr);
	} else if (strcmp(name, "bluetooth") == 0) {
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
		cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
		cairo_set_line_width(cr, fmax(1.3, s * 0.085));
		cairo_move_to(cr, 0, -u * 0.8);
		cairo_line_to(cr, 0, u * 0.8);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.45, -u * 0.4);
		cairo_line_to(cr, u * 0.4, u * 0.4);
		cairo_line_to(cr, 0, u * 0.8);
		cairo_line_to(cr, 0, -u * 0.8);
		cairo_line_to(cr, u * 0.4, -u * 0.4);
		cairo_line_to(cr, -u * 0.45, u * 0.4);
		cairo_stroke(cr);
	} else if (strcmp(name, "torch") == 0 || strcmp(name, "flashlight") == 0) {
		cairo_set_line_width(cr, fmax(1.3, s * 0.08));
		cairo_rectangle(cr, -u * 0.22, -u * 0.1, u * 0.44, u * 0.8);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.22, -u * 0.1);
		cairo_line_to(cr, -u * 0.5, -u * 0.55);
		cairo_line_to(cr, u * 0.5, -u * 0.55);
		cairo_line_to(cr, u * 0.22, -u * 0.1);
		cairo_close_path(cr);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.3, -u * 0.8);
		cairo_line_to(cr, -u * 0.3, -u * 0.65);
		cairo_move_to(cr, 0, -u * 0.85);
		cairo_line_to(cr, 0, -u * 0.65);
		cairo_move_to(cr, u * 0.3, -u * 0.8);
		cairo_line_to(cr, u * 0.3, -u * 0.65);
		cairo_stroke(cr);
	} else if (strcmp(name, "brightness") == 0) {
		cairo_set_line_width(cr, fmax(1.3, s * 0.08));
		cairo_arc(cr, 0, 0, u * 0.35, 0, 2 * M_PI);
		cairo_stroke(cr);
		for (int i = 0; i < 8; i++) {
			double a = i * M_PI / 4;
			cairo_move_to(cr, cos(a) * u * 0.52, sin(a) * u * 0.52);
			cairo_line_to(cr, cos(a) * u * 0.82, sin(a) * u * 0.82);
		}
		cairo_stroke(cr);
	} else if (strcmp(name, "rotation") == 0) {
		/* an arrow going round, with a padlock inside it */
		cairo_set_line_width(cr, fmax(1.3, s * 0.09));
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
		cairo_arc(cr, 0, 0, u * 0.82, -M_PI * 0.30, M_PI * 1.35);
		cairo_stroke(cr);
		/* its head, at the open end, pointing on round */
		double a = -M_PI * 0.30, hx = cos(a) * u * 0.82, hy = sin(a) * u * 0.82;
		cairo_move_to(cr, hx - u * 0.36, hy - u * 0.10);
		cairo_line_to(cr, hx + u * 0.16, hy - u * 0.34);
		cairo_line_to(cr, hx + u * 0.08, hy + u * 0.26);
		cairo_close_path(cr);
		cairo_fill(cr);
		cairo_rectangle(cr, -u * 0.30, -u * 0.06, u * 0.60, u * 0.44);
		cairo_fill(cr);
		cairo_set_line_width(cr, fmax(1.1, s * 0.07));
		cairo_arc(cr, 0, -u * 0.06, u * 0.19, M_PI, 2 * M_PI);
		cairo_stroke(cr);
	} else if (strcmp(name, "code") == 0) {
		/* </> */
		cairo_set_line_width(cr, fmax(1.4, s * 0.09));
		cairo_move_to(cr, -u * 0.42, -u * 0.5);
		cairo_line_to(cr, -u * 0.95, 0);
		cairo_line_to(cr, -u * 0.42, u * 0.5);
		cairo_move_to(cr, u * 0.42, -u * 0.5);
		cairo_line_to(cr, u * 0.95, 0);
		cairo_line_to(cr, u * 0.42, u * 0.5);
		cairo_move_to(cr, u * 0.2, -u * 0.75);
		cairo_line_to(cr, -u * 0.2, u * 0.75);
		cairo_stroke(cr);
	} else if (strcmp(name, "phone") == 0) {
		/* a handset: two ends joined by a curved grip */
		cairo_set_line_width(cr, s * 0.2);
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
		cairo_arc(cr, u * 0.55, -u * 0.55, u * 1.05, M_PI * 0.56, M_PI * 0.94);
		cairo_stroke(cr);
		cairo_set_line_width(cr, s * 0.3);
		cairo_arc(cr, u * 0.55, -u * 0.55, u * 1.05, M_PI * 0.5, M_PI * 0.58);
		cairo_stroke(cr);
		cairo_arc(cr, u * 0.55, -u * 0.55, u * 1.05, M_PI * 0.92, M_PI * 1.0);
		cairo_stroke(cr);
	} else if (strcmp(name, "people") == 0) {
		cairo_arc(cr, -u * 0.35, -u * 0.35, u * 0.3, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_arc(cr, -u * 0.35, u * 0.75, u * 0.55, M_PI, 2 * M_PI);
		cairo_fill(cr);
		cairo_arc(cr, u * 0.45, -u * 0.2, u * 0.24, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_arc(cr, u * 0.5, u * 0.75, u * 0.42, M_PI * 1.15, 2 * M_PI);
		cairo_line_to(cr, u * 0.3, u * 0.75);
		cairo_fill(cr);
	} else if (strcmp(name, "message") == 0) {
		cairo_rectangle(cr, -u * 0.85, -u * 0.7, u * 1.7, u * 1.1);
		cairo_fill(cr);
		cairo_move_to(cr, -u * 0.5, u * 0.35);
		cairo_line_to(cr, -u * 0.5, u * 0.85);
		cairo_line_to(cr, 0, u * 0.35);
		cairo_fill(cr);
	} else if (strcmp(name, "mail") == 0) {
		cairo_rectangle(cr, -u * 0.85, -u * 0.55, u * 1.7, u * 1.1);
		cairo_move_to(cr, -u * 0.85, -u * 0.55);
		cairo_line_to(cr, 0, u * 0.1);
		cairo_line_to(cr, u * 0.85, -u * 0.55);
		cairo_stroke(cr);
	} else if (strcmp(name, "photo") == 0) {
		cairo_rectangle(cr, -u * 0.85, -u * 0.65, u * 1.7, u * 1.3);
		cairo_stroke(cr);
		cairo_move_to(cr, -u * 0.7, u * 0.5);
		cairo_line_to(cr, -u * 0.2, -u * 0.1);
		cairo_line_to(cr, u * 0.15, u * 0.25);
		cairo_line_to(cr, u * 0.4, 0);
		cairo_line_to(cr, u * 0.7, u * 0.5);
		cairo_close_path(cr);
		cairo_fill(cr);
		cairo_arc(cr, u * 0.45, -u * 0.32, u * 0.13, 0, 2 * M_PI);
		cairo_fill(cr);
	} else if (strcmp(name, "music") == 0) {
		cairo_arc(cr, -u * 0.4, u * 0.55, u * 0.28, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_arc(cr, u * 0.5, u * 0.35, u * 0.28, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_set_line_width(cr, fmax(1.4, s * 0.09));
		cairo_move_to(cr, -u * 0.16, u * 0.55);
		cairo_line_to(cr, -u * 0.16, -u * 0.6);
		cairo_line_to(cr, u * 0.74, -u * 0.8);
		cairo_line_to(cr, u * 0.74, u * 0.35);
		cairo_stroke(cr);
	} else if (strcmp(name, "calendar") == 0) {
		cairo_rectangle(cr, -u * 0.8, -u * 0.7, u * 1.6, u * 1.45);
		cairo_stroke(cr);
		cairo_rectangle(cr, -u * 0.8, -u * 0.7, u * 1.6, u * 0.4);
		cairo_fill(cr);
		for (int i = 0; i < 6; i++) {
			cairo_rectangle(cr, -u * 0.55 + (i % 3) * u * 0.45, -u * 0.1 + (i / 3) * u * 0.42,
				u * 0.2, u * 0.2);
		}
		cairo_fill(cr);
	} else if (strcmp(name, "map") == 0) {
		cairo_arc(cr, 0, -u * 0.3, u * 0.5, M_PI * 0.85, M_PI * 2.15);
		cairo_line_to(cr, 0, u * 0.9);
		cairo_close_path(cr);
		cairo_fill(cr);
	} else if (strcmp(name, "camera") == 0) {
		cairo_rectangle(cr, -u * 0.85, -u * 0.45, u * 1.7, u * 1.1);
		cairo_rectangle(cr, -u * 0.3, -u * 0.7, u * 0.6, u * 0.25);
		cairo_fill(cr);
		cairo_set_source_rgba(cr, 0, 0, 0, ZT_ALPHA_CAMERA_LENS);
		cairo_arc(cr, 0, u * 0.1, u * 0.32, 0, 2 * M_PI);
		cairo_fill(cr);
	} else if (strcmp(name, "bluetooth") == 0) {
		/* the rune: a spine with two kinks that cross back through it */
		cairo_move_to(cr, -u * 0.45, -u * 0.42);
		cairo_line_to(cr, u * 0.4, u * 0.42);
		cairo_line_to(cr, 0, u * 0.9);
		cairo_line_to(cr, 0, -u * 0.9);
		cairo_line_to(cr, u * 0.4, -u * 0.42);
		cairo_line_to(cr, -u * 0.45, u * 0.42);
		cairo_stroke(cr);
	} else if (strcmp(name, "airplane") == 0) {
		/* seen from above, nose to the right */
		cairo_move_to(cr, u * 0.95, 0);
		cairo_line_to(cr, u * 0.55, -u * 0.14);
		cairo_line_to(cr, u * 0.1, -u * 0.14);
		cairo_line_to(cr, -u * 0.25, -u * 0.9);
		cairo_line_to(cr, -u * 0.5, -u * 0.9);
		cairo_line_to(cr, -u * 0.3, -u * 0.14);
		cairo_line_to(cr, -u * 0.7, -u * 0.14);
		cairo_line_to(cr, -u * 0.85, -u * 0.45);
		cairo_line_to(cr, -u * 1.0, -u * 0.45);
		cairo_line_to(cr, -u * 0.9, 0);
		cairo_line_to(cr, -u * 1.0, u * 0.45);
		cairo_line_to(cr, -u * 0.85, u * 0.45);
		cairo_line_to(cr, -u * 0.7, u * 0.14);
		cairo_line_to(cr, -u * 0.3, u * 0.14);
		cairo_line_to(cr, -u * 0.5, u * 0.9);
		cairo_line_to(cr, -u * 0.25, u * 0.9);
		cairo_line_to(cr, u * 0.1, u * 0.14);
		cairo_line_to(cr, u * 0.55, u * 0.14);
		cairo_close_path(cr);
		cairo_fill(cr);
	} else if (strcmp(name, "rotation") == 0) {
		/* a phone tipped over, with a padlock at its corner */
		cairo_save(cr);
		cairo_rotate(cr, -M_PI / 4);
		cairo_rectangle(cr, -u * 0.38, -u * 0.72, u * 0.76, u * 1.3);
		cairo_stroke(cr);
		cairo_restore(cr);
		cairo_rectangle(cr, u * 0.2, u * 0.35, u * 0.7, u * 0.55);
		cairo_fill(cr);
		cairo_arc(cr, u * 0.55, u * 0.35, u * 0.22, M_PI, 2 * M_PI);
		cairo_stroke(cr);
	} else if (strcmp(name, "flashlight") == 0 || strcmp(name, "camera") == 0) {
		/* a torch: a flared head on a barrel, three rays ahead of it */
		cairo_move_to(cr, -u * 0.9, -u * 0.22);
		cairo_line_to(cr, -u * 0.05, -u * 0.22);
		cairo_line_to(cr, u * 0.25, -u * 0.5);
		cairo_line_to(cr, u * 0.45, -u * 0.5);
		cairo_line_to(cr, u * 0.45, u * 0.5);
		cairo_line_to(cr, u * 0.25, u * 0.5);
		cairo_line_to(cr, -u * 0.05, u * 0.22);
		cairo_line_to(cr, -u * 0.9, u * 0.22);
		cairo_close_path(cr);
		cairo_fill(cr);
		for (int i = -1; i <= 1; i++) {
			cairo_move_to(cr, u * 0.62, i * u * 0.3);
			cairo_line_to(cr, u * 0.95, i * u * 0.55);
		}
		cairo_stroke(cr);
	} else if (strcmp(name, "location") == 0) {
		/* a ring round a solid centre */
		cairo_arc(cr, 0, 0, u * 0.78, 0, 2 * M_PI);
		cairo_stroke(cr);
		cairo_arc(cr, 0, 0, u * 0.42, 0, 2 * M_PI);
		cairo_fill(cr);
	} else if (strcmp(name, "brightness") == 0) {
		/* a sun */
		cairo_arc(cr, 0, 0, u * 0.36, 0, 2 * M_PI);
		cairo_fill(cr);
		cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
		for (int i = 0; i < 8; i++) {
			double a = i * M_PI / 4;
			cairo_move_to(cr, cos(a) * u * 0.6, sin(a) * u * 0.6);
			cairo_line_to(cr, cos(a) * u * 0.92, sin(a) * u * 0.92);
		}
		cairo_stroke(cr);
	} else if (strcmp(name, "close") == 0) {
		cairo_move_to(cr, -u * 0.7, -u * 0.7);
		cairo_line_to(cr, u * 0.7, u * 0.7);
		cairo_move_to(cr, u * 0.7, -u * 0.7);
		cairo_line_to(cr, -u * 0.7, u * 0.7);
		cairo_stroke(cr);
	} else if (strcmp(name, "chevron-up") == 0) {
		cairo_move_to(cr, -u * 0.8, u * 0.4);
		cairo_line_to(cr, 0, -u * 0.4);
		cairo_line_to(cr, u * 0.8, u * 0.4);
		cairo_stroke(cr);
	} else if (strcmp(name, "plug") == 0) {
		/* Canonical Windows Phone AppBar plug (Templarian / Windows Phone SDK):
		 * Prongs: -u*0.28..-u*0.07 and u*0.07..u*0.28, y: -u*0.95..-u*0.55
		 * Body: -u*0.50..u*0.50, y: -u*0.55..u*0.15, rounded corners r=u*0.22
		 * Cord: -u*0.14..u*0.14, y: u*0.15..u*0.80
		 */
		cairo_new_path(cr);
		cairo_move_to(cr, u * 0.14, u * 0.15);
		cairo_line_to(cr, u * 0.14, u * 0.80);
		cairo_line_to(cr, -u * 0.14, u * 0.80);
		cairo_line_to(cr, -u * 0.14, u * 0.15);
		cairo_line_to(cr, -u * 0.28, u * 0.15);
		cairo_curve_to(cr, -u * 0.398, u * 0.15, -u * 0.50, u * 0.052, -u * 0.50, -u * 0.07);
		cairo_line_to(cr, -u * 0.50, -u * 0.55);
		cairo_line_to(cr, -u * 0.28, -u * 0.55);
		cairo_line_to(cr, -u * 0.28, -u * 0.95);
		cairo_line_to(cr, -u * 0.07, -u * 0.95);
		cairo_line_to(cr, -u * 0.07, -u * 0.55);
		cairo_line_to(cr, u * 0.07, -u * 0.55);
		cairo_line_to(cr, u * 0.07, -u * 0.95);
		cairo_line_to(cr, u * 0.28, -u * 0.95);
		cairo_line_to(cr, u * 0.28, -u * 0.55);
		cairo_line_to(cr, u * 0.50, -u * 0.55);
		cairo_line_to(cr, u * 0.50, -u * 0.07);
		cairo_curve_to(cr, u * 0.50, u * 0.052, u * 0.398, u * 0.15, u * 0.28, u * 0.15);
		cairo_close_path(cr);
		cairo_fill(cr);
	} else if (strcmp(name, "bolt") == 0) {
		/* charging */
		cairo_move_to(cr, u * 0.25, -u * 1.0);
		cairo_line_to(cr, -u * 0.55, u * 0.12);
		cairo_line_to(cr, -u * 0.05, u * 0.12);
		cairo_line_to(cr, -u * 0.25, u * 1.0);
		cairo_line_to(cr, u * 0.55, -u * 0.12);
		cairo_line_to(cr, u * 0.05, -u * 0.12);
		cairo_close_path(cr);
		cairo_fill(cr);
	} else {
		/* an app we have no glyph for: a plain window */
		cairo_rectangle(cr, -u * 0.75, -u * 0.6, u * 1.5, u * 1.2);
		cairo_move_to(cr, -u * 0.75, -u * 0.25);
		cairo_line_to(cr, u * 0.75, -u * 0.25);
		cairo_stroke(cr);
	}
	cairo_restore(cr);
}

/* Every glyph is drawn by draw_icon_vector(), at whatever size and scale it is
 * needed: nothing is loaded from bitmap files. */
static void icon_shape(cairo_t *cr, void *data) {
	const struct icon_args *a = data;
	draw_icon_vector(cr, a->name, a->cx, a->cy, a->s);
}

void draw_icon(cairo_t *cr, const char *name, double cx, double cy, double s) {
	if (strcmp(name, "settings") == 0) {
		name = "gear";
	}
	draw_icon_vector(cr, name, cx, cy, s);
}


