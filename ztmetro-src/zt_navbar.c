#include "ztmetro_internal.h"
#include "zt_navbar.h"

/* ---- nav bar ------------------------------------------------------------- */

/* The Start button carries the distribution's own logo, read at run time from
 * where its packages install it. */
void load_logo(struct zt_server *server) {
	static const char *candidates[] = {
		"/usr/share/pixmaps/archlinux-logo.svg",
		"/usr/share/icons/hicolor/scalable/apps/archlinux-logo.svg",
		"/usr/share/pixmaps/archlinux.svg",
		NULL,
	};
	for (int i = 0; candidates[i] && !server->logo; i++) {
		GError *error = NULL;
		RsvgHandle *handle = rsvg_handle_new_from_file(candidates[i], &error);
		if (!handle) {
			g_clear_error(&error);
			continue;
		}
		int px = (int)(24 * server->scale);
		cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
		cairo_t *cr = cairo_create(surface);
		RsvgRectangle viewport = { 0, 0, px, px };
		if (rsvg_handle_render_document(handle, cr, &viewport, &error)) {
			server->logo = surface;
			wlr_log(WLR_INFO, "start logo: %s", candidates[i]);
		} else {
			g_clear_error(&error);
			cairo_surface_destroy(surface);
		}
		cairo_destroy(cr);
		g_object_unref(handle);
	}
	if (!server->logo) {
		wlr_log(WLR_INFO, "start logo: none found, drawing a plain square");
	}
}

void draw_nav(struct zt_server *server) {
	if (NAV_H == 0) {
		return;
	}
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, server->width, NAV_H, &cr);
	/* the buttons on nothing, as the status row is: bar_back puts the
	 * background under them. DotMatrix keeps its own. */
	server->nav_clear = !retro_on(server);
	if (retro_on(server)) {
		set_rgb(cr, shell_bg_color(server));
		cairo_paint(cr);
		retro_paint_nav(server, cr);	/* the DotMatrix style's: the dot field goes on under it */
		zt_buffer_show(server, &server->nav_layer, buffer, cr, server->width, NAV_H);
		return;
	}
	double third = server->width / 3.0;
	for (int i = 0; i < 3; i++) {
		double cx = third * i + third / 2, cy = NAV_H / 2.0;
		cairo_save(cr);
		cairo_rectangle(cr, third * i, 0, third, NAV_H);
		cairo_clip(cr);

		if (server->nav_pressed == i) {
			set_rgb(cr, server->accent);
		} else {
			set_rgb(cr, shell_fg_color(server));
		}
		if (i == NAV_BACK) {
			draw_icon(cr, "back", cx, cy, 20);
		} else if (i == NAV_SEARCH) {
			/* while the keyboard is up, the same button puts it away: the
			 * phone's keyboard glyph (Segoe UI Symbol E144) */
			if (server->osk_visible) {
				draw_text(cr, u8"\ue144", "Segoe UI Symbol, Segoe MDL2 Assets", ZT_FONT_NAV_GLYPH, cx - 20, 0, 40, NAV_H, true);
			} else {
				draw_icon(cr, "search", cx, cy, 20);
			}
		} else {
			if (server->nav_center_icon == 1) {
				draw_text(cr, "ZRN", FONT_SEMILIGHT, ZT_FONT_NAV_ZRN, cx - 40, 0, 80, NAV_H, true);
			} else if (server->nav_center_icon == 2) {
				cairo_rectangle(cr, cx - 9, cy - 9, 18, 18); cairo_fill(cr);
			} else if (server->nav_center_icon == 3) {
				cairo_rectangle(cr, cx - 10, cy - 10, 9, 9); cairo_fill(cr);
				cairo_rectangle(cr, cx + 1, cy - 10, 9, 9); cairo_fill(cr);
				cairo_rectangle(cr, cx - 10, cy + 1, 9, 9); cairo_fill(cr);
				cairo_rectangle(cr, cx + 1, cy + 1, 9, 9); cairo_fill(cr);
			} else if (server->nav_center_icon == 4) {
				cairo_arc(cr, cx, cy, 9, 0, 2 * M_PI); cairo_fill(cr);
			} else {
				cairo_save(cr);
				cairo_translate(cr, cx - 9, cy - 8.4);
				cairo_scale(cr, 18.0 / 73.65, 18.0 / 73.65);
				cairo_move_to(cr, 46.47, 10.87); cairo_line_to(cr, 0, 18.23); cairo_line_to(cr, 0, 65.35); cairo_close_path(cr); cairo_fill(cr);
				cairo_move_to(cr, 73.65, 68.49); cairo_line_to(cr, 23.23, 61.63); cairo_line_to(cr, 73.64, 0); cairo_close_path(cr); cairo_fill(cr);
				cairo_restore(cr);
			}
			cairo_new_path(cr);
		}
		cairo_restore(cr);
	}
	zt_buffer_show(server, &server->nav_layer, buffer, cr, server->width, NAV_H);
}

