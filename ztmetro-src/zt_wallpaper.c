#include "ztmetro_internal.h"
#include "zt_wallpaper.h"

/* ---- wallpapers ------------------------------------------------------------ */

#define WALL_PARALLAX	0.25	/* Start's photo moves at a quarter of the tiles' speed */
#define WALL_MARGIN	0.2	/* of a screen, above it: what tiles leaving the top show */

/* A photo scaled to cover pw x ph pixels and cropped about its middle, as a
 * cairo image (premultiplied ARGB). NULL if it cannot be read. */
cairo_surface_t *image_cover(const char *path, int pw, int ph) {
	GError *error = NULL;
	GdkPixbuf *src = gdk_pixbuf_new_from_file(path, &error);
	if (!src) {
		wlr_log(WLR_ERROR, "wallpaper %s: %s", path, error ? error->message : "unreadable");
		g_clear_error(&error);
		return NULL;
	}
	GdkPixbuf *upright = gdk_pixbuf_apply_embedded_orientation(src);
	g_object_unref(src);
	int sw = gdk_pixbuf_get_width(upright), sh = gdk_pixbuf_get_height(upright);
	double k = fmax((double)pw / sw, (double)ph / sh);
	int cw = (int)ceil(sw * k), ch = (int)ceil(sh * k);
	GdkPixbuf *scaled = gdk_pixbuf_scale_simple(upright, cw, ch, GDK_INTERP_BILINEAR);
	g_object_unref(upright);
	if (!scaled) {
		return NULL;
	}
	cairo_surface_t *out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
	cairo_surface_flush(out);
	int ox = (cw - pw) / 2, oy = (ch - ph) / 2, n = gdk_pixbuf_get_n_channels(scaled);
	int sstride = gdk_pixbuf_get_rowstride(scaled), dstride = cairo_image_surface_get_stride(out);
	const guchar *sp = gdk_pixbuf_read_pixels(scaled);
	unsigned char *dp = cairo_image_surface_get_data(out);
	for (int y = 0; y < ph; y++) {
		const guchar *row = sp + (size_t)(y + oy) * sstride + (size_t)ox * n;
		uint32_t *drow = (uint32_t *)(dp + (size_t)y * dstride);
		for (int x = 0; x < pw; x++, row += n) {
			uint32_t a = n == 4 ? row[3] : 255;
			drow[x] = a << 24 | (uint32_t)(row[0] * a / 255) << 16 |
				(uint32_t)(row[1] * a / 255) << 8 | (uint32_t)(row[2] * a / 255);
		}
	}
	cairo_surface_mark_dirty(out);
	g_object_unref(scaled);
	return out;
}

/* The lock status row's ink, chosen from the lock wallpaper's brightness under
 * the top status strip: a bright strip wants black ink, a dark one white. The
 * surface is a premultiplied ARGB32 image (image_cover), so its pixels can be
 * read directly; a modest grid (every ~16 device pixels over the strip) is
 * averaged, once, when the wallpaper loads and on the "wallpaper_ink" command,
 * never per frame. Sets server->lock_status_ink (1 dark ink, 0 white). With no
 * readable lock wallpaper it falls back to white (-1) and says so. */
void lock_wall_ink(struct zt_server *server) {
	if (!server->lock_wall ||
			cairo_image_surface_get_format(server->lock_wall) != CAIRO_FORMAT_ARGB32) {
		server->lock_status_ink = -1;	/* no readable image: keep the white default */
		wlr_log(WLR_INFO, "lock ink: no readable wallpaper image; status row stays white");
		return;
	}
	int sw = cairo_image_surface_get_width(server->lock_wall);
	int sh = cairo_image_surface_get_height(server->lock_wall);
	int strip = (int)ceil(STATUS_H * server->scale);		/* the top status bar's height */
	if (strip > sh) strip = sh;
	cairo_surface_flush(server->lock_wall);
	const unsigned char *data = cairo_image_surface_get_data(server->lock_wall);
	int stride = cairo_image_surface_get_stride(server->lock_wall);
	if (!data || sw <= 0 || strip <= 0) {
		server->lock_status_ink = -1;
		wlr_log(WLR_INFO, "lock ink: wallpaper image not readable; status row stays white");
		return;
	}
	double sum = 0;
	int n = 0;
	for (int y = 0; y < strip; y += 16) {
		const uint32_t *row = (const uint32_t *)(data + (size_t)y * stride);
		for (int x = 0; x < sw; x += 16) {
			uint32_t px = row[x];				/* premultiplied ARGB, opaque here */
			double r = ((px >> 16) & 0xff) / 255.0;
			double g = ((px >> 8) & 0xff) / 255.0;
			double b = (px & 0xff) / 255.0;
			sum += 0.299 * r + 0.587 * g + 0.114 * b;	/* luminance 0..1 */
			n++;
		}
	}
	double lum = n ? sum / n : 0;
	server->lock_status_ink = lum > 0.6 ? 1 : 0;		/* bright strip -> black ink */
	wlr_log(WLR_INFO, "lock ink: wallpaper strip luminance %.3f over %d samples -> %s ink",
		lum, n, server->lock_status_ink == 1 ? "dark" : "white");
}

/* Read the two photos again (at start, on SIGHUP, when the screen size is
 * known). */
void walls_load(struct zt_server *server) {
	if (server->width == 0) {
		return;
	}
	if (server->lock_wall) {
		cairo_surface_destroy(server->lock_wall);
		server->lock_wall = NULL;
	}
	if (server->lock_wall_path[0]) {
		server->lock_wall = image_cover(server->lock_wall_path,
			(int)ceil(server->width * server->scale), (int)ceil(server->height * server->scale));
	}
	lock_wall_ink(server);	/* pick the lock status ink from the new wallpaper, once */
	/* the landscape photo is made again when it is next wanted (walls_land) */
	server->wall_land_w = 0;
	server->wall_h = 0;
	if (server->start_wall_path[0]) {
		double h = server->height * WALL_TALL;
		cairo_surface_t *img = image_cover(server->start_wall_path,
			(int)ceil(server->width * server->scale), (int)ceil(h * server->scale));
		if (img) {
			cairo_t *cr;
			struct zt_buffer *buffer = zt_buffer_create(server, server->width, h, &cr);
			cairo_scale(cr, 1.0 / server->scale, 1.0 / server->scale);
			cairo_set_source_surface(cr, img, 0, 0);
			cairo_paint(cr);
			cairo_surface_destroy(img);
			g_dump_name = "start-wallpaper";
			zt_buffer_show(server, &server->wall_layer, buffer, cr, server->width, h);
			server->wall_h = h;
		}
	}
}

/* Start's photo for landscape: the view's height tall, and WALL_TALL of
 * the view's width wide for its parallax along the scroll (which runs across
 * there). `img` was decoded at that size by rot_prep's thread; drawn into a
 * layer here (and freed), once, and kept until the photo changes. */
void wall_land_upload(struct zt_server *server, cairo_surface_t *img) {
	double w = server->height * WALL_TALL, h = server->width;	/* (the landscape view: 740 x 360) */
	cairo_t *cr;
	struct zt_buffer *buffer = zt_buffer_create(server, w, h, &cr);
	cairo_scale(cr, 1.0 / server->scale, 1.0 / server->scale);
	cairo_set_source_surface(cr, img, 0, 0);
	cairo_paint(cr);
	cairo_surface_destroy(img);
	g_dump_name = "start-wallpaper-landscape";
	zt_buffer_show(server, &server->wall_land, buffer, cr, w, h);
	server->wall_land_w = w;
}

/* A tile's window onto Start's photo: the part of it behind the tile, drawn
 * with the tile's own transform (`m`, before its last scale to w x h), so it
 * leans and turns with the tile. The photo rides at WALL_PARALLAX of the
 * scroll. */
void wall_under(struct zt_server *server, const float model[16], double tx, double ty,
		double tw, double th, float alpha) {
	if (server->orient % 180) {
		/* landscape: the same along x, on the photo made for it */
		struct zt_layer *w = &server->wall_land;
		if (server->wall_land_w <= 0 || !w->tex || !w->tw || !w->th) {
			return;
		}
		double vw = view_w(server), margin = vw * WALL_MARGIN;
		double travel = server->scroll * WALL_PARALLAX, most = server->wall_land_w - vw - margin;
		travel = travel < 0 ? 0 : travel > most ? (most > 0 ? most : 0) : travel;
		double px = land_start_x(server) + tx - server->scroll + margin + travel;
		double maxx = server->wall_land_w - tw, py = area_y(server) + ty, maxy = w->h - th;
		px = px < 0 ? 0 : px > maxx ? maxx : px;
		py = py < 0 ? 0 : py > maxy ? maxy : py;
		double s = server->scale;
		server->uv_off[0] = (float)(px * s / w->tw);
		server->uv_off[1] = (float)(py * s / w->th);
		quad(server, GL_TEXTURE_2D, w->tex, model, alpha, true, true,
			(float)(tw * s / w->tw), (float)(th * s / w->th));
		server->uv_off[0] = server->uv_off[1] = 0;
		return;
	}
	struct zt_layer *w = &server->wall_layer;
	if (server->wall_h <= 0 || !w->tex || !w->tw || !w->th) {
		return;
	}
	/* The photo is one picture behind all the tiles: a band above the screen
	 * (WALL_MARGIN of its height) for tiles leaving at the top, and its
	 * travel at WALL_PARALLAX of the scroll, stopped for all of them at once
	 * where the photo ends. Each tile's own window used to be clamped at the
	 * photo's top edge, so a tile scrolling out above stopped moving its
	 * photo and the picture inside it froze. */
	double margin = server->height * WALL_MARGIN;
	double travel = server->scroll * WALL_PARALLAX, most = server->wall_h - server->height - margin;
	travel = travel < 0 ? 0 : travel > most ? (most > 0 ? most : 0) : travel;
	double py = STATUS_H + ty - server->scroll + margin + travel;
	double max = server->wall_h - th;
	py = py < 0 ? 0 : py > max ? max : py;
	double s = server->scale;
	server->uv_off[0] = (float)(tx * s / w->tw);
	server->uv_off[1] = (float)(py * s / w->th);
	quad(server, GL_TEXTURE_2D, w->tex, model, alpha, true, true,
		(float)(tw * s / w->tw), (float)(th * s / w->th));
	server->uv_off[0] = server->uv_off[1] = 0;
}


/* A signal's thin bar along the bottom edge of a face. */
/* (light: the ink, black, filled and the rest at the same 0.28: white on the
 * white Start behind the tiles merged with it, and the tile looked shorter) */
void tile_progress(cairo_t *cr, double w, double h, int pct, bool light) {
	pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
	double v = light ? 0.0 : 1.0;
	cairo_set_source_rgba(cr, v, v, v, ZT_ALPHA_PROGRESS_TRACK);
	cairo_rectangle(cr, 0, h - 4, w, 4);
	cairo_fill(cr);
	cairo_set_source_rgb(cr, v, v, v);
	cairo_rectangle(cr, 0, h - 4, w * pct / 100.0, 4);
	cairo_fill(cr);
}

