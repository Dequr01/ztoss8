#include "ztmetro_internal.h"
#include "zt_frost.h"

/* ---- the status and nav bars over Start and the app list ------------------ */

/* The veil over Start and the list where the blur cannot be had: a column of
 * the background, full at one end and gone at the other, stretched across a
 * bar (upside down for the nav bar). Made again when the theme changes. */
#define VEIL_TEXELS	64
void veil_bake(struct zt_server *server) {
	uint32_t bg = shell_bg_color(server);
	if ((server->veil_tex && server->veil_bg == bg) || !gl_begin(server)) {
		return;
	}
	unsigned char px[VEIL_TEXELS * 4];
	for (int i = 0; i < VEIL_TEXELS; i++) {
		/* the frost's fall: full for the first tenth, then an S-curve to
		 * nothing, so the inner edge leaves no line */
		float u = ((float)i / (VEIL_TEXELS - 1) - 0.1f) / 0.9f;
		u = u < 0 ? 0 : u > 1 ? 1 : u;
		float a = 1.0f - u * u * (3.0f - 2.0f * u);
		px[i * 4 + 0] = (unsigned char)(((bg >> 16) & 0xff) * a + 0.5f);	/* premultiplied */
		px[i * 4 + 1] = (unsigned char)(((bg >> 8) & 0xff) * a + 0.5f);
		px[i * 4 + 2] = (unsigned char)((bg & 0xff) * a + 0.5f);
		px[i * 4 + 3] = (unsigned char)(255.0f * a + 0.5f);
	}
	if (!server->veil_tex) {
		glGenTextures(1, &server->veil_tex);
	}
	glBindTexture(GL_TEXTURE_2D, server->veil_tex);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
#ifdef GL_UNPACK_ROW_LENGTH_EXT
	glPixelStorei(GL_UNPACK_ROW_LENGTH_EXT, 0);
#endif
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, VEIL_TEXELS, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
	glBindTexture(GL_TEXTURE_2D, 0);
	server->veil_bg = bg;
	gl_end(server);
}

/* What of Start and the list lies under the status bar (0) and the nav bar
 * (1) this frame, found from where each quad is placed, not from pixels:
 * whether anything reaches into the bar itself (only then is that strip
 * blurred), and a fingerprint of all that is drawn where its blur reads, to
 * tell whether the blur from an earlier frame still holds. */

void frost_mix(uint32_t *h, const void *data, size_t n) {
	const unsigned char *p = data;
	for (size_t i = 0; i < n; i++) {
		*h = (*h ^ p[i]) * 16777619u;	/* FNV-1a */
	}
}

void frost_scan_begin(struct zt_server *server, struct frost_scan *scan, int under_top,
		int under_bottom) {
	float h = (float)server->height;
	scan->bar[0][0] = 0.0f;
	scan->bar[0][1] = STATUS_H;
	scan->reach[0][0] = 0.0f;
	scan->reach[0][1] = STATUS_H + FROST_MARGIN;
	scan->bar[1][0] = h - NAV_H;
	scan->bar[1][1] = h;
	scan->reach[1][0] = h - NAV_H - FROST_MARGIN;
	scan->reach[1][1] = h;
	scan->shown_top = (float)under_top / server->scale;
	frost_frame++;
	/* and what changes all of it: the theme, the tint, the size, how much
	 * the lock or the action centre leaves of it, any layer drawn anew */
	float f[7] = { server->tint[0], server->tint[1], server->tint[2], server->scale, server->menu_t,
		server->lf_on ? server->lf_t : 0.0f, server->lf_on ? server->lf_splash : 0.0f };	/* (a flip fades Start) */
	int n[9] = { server->theme, server->width, server->height, under_top, under_bottom,
		(int)layer_gen, server->searching ? 1 : 0, server->board_state, server->orient };
	for (int k = 0; k < 2; k++) {
		scan->hit[k] = false;
		scan->sig[k] = 2166136261u;
		frost_mix(&scan->sig[k], f, sizeof(f));
		frost_mix(&scan->sig[k], n, sizeof(n));
		if (server->board_state) {
			uint32_t now = now_ms();	/* it moves by the clock */
			frost_mix(&scan->sig[k], &now, sizeof(now));
		}
	}
}

/* A quad of Start or the list, as it is about to be drawn through `m`.
 * Whatever of it is above `top` is covered (by the pinned letter's band, or
 * cut off over the search box) and does not count. `timed` is for one that
 * moves by the clock alone (a live tile's sweeping lines): wherever it is
 * under a bar, that bar's blur is made again. */
void frost_note(struct zt_server *server, struct frost_scan *scan, const float m[16],
		float alpha, GLuint tex, float top, bool timed) {
	if (alpha <= 0.003f || !tex) {
		return;
	}
	/* where its corners land on the screen, perspective and all */
	float mvp[16], x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
	quad_mvp(server, m, mvp);
	for (int c = 0; c < 4; c++) {
		float u = (float)(c & 1), v = (float)(c >> 1);
		float cx = mvp[0] * u + mvp[4] * v + mvp[12];
		float cy = mvp[1] * u + mvp[5] * v + mvp[13];
		float cw = mvp[3] * u + mvp[7] * v + mvp[15];
		if (cw < 1e-4f) {
			x0 = y0 = -1e9f;	/* (past the eye: take it as everywhere) */
			x1 = y1 = 1e9f;
			break;
		}
		float sx = (cx / cw + 1.0f) * (float)server->width / 2.0f;
		float sy = (cy / cw + 1.0f) * (float)server->height / 2.0f;
		x0 = fminf(x0, sx);
		x1 = fmaxf(x1, sx);
		y0 = fminf(y0, sy);
		y1 = fmaxf(y1, sy);
	}
	y0 = fmaxf(y0, fmaxf(top, scan->shown_top));
	if (x1 <= 0.0f || x0 >= (float)server->width || y1 <= y0) {
		return;
	}
	for (int k = 0; k < 2; k++) {
		if (y1 <= scan->reach[k][0] || y0 >= scan->reach[k][1]) {
			continue;
		}
		if (y1 > scan->bar[k][0] + 0.01f && y0 < scan->bar[k][1] - 0.01f) {
			scan->hit[k] = true;
		}
		frost_mix(&scan->sig[k], m, 16 * sizeof(float));
		frost_mix(&scan->sig[k], &alpha, sizeof(alpha));
		frost_mix(&scan->sig[k], &tex, sizeof(tex));
		if (timed) {
			uint32_t now = now_ms();
			frost_mix(&scan->sig[k], &now, sizeof(now));
		}
	}
}

/* the same for a layer drawn flat with its top left at (x, y) */
void frost_note_layer(struct zt_server *server, struct frost_scan *scan, struct zt_layer *layer,
		float x, float y, float alpha) {
	float m[16];
	mat_identity(m);
	mat_translate(m, x, y);
	mat_scale(m, layer->w, layer->h);
	frost_note(server, scan, m, alpha, layer->tex, 0.0f, false);
}

static void frost_strip_free(struct frost_strip *s) {
	if (s->src_fbo) glDeleteFramebuffers(1, &s->src_fbo);
	if (s->down_fbo) glDeleteFramebuffers(1, &s->down_fbo);
	if (s->down_tex) glDeleteTextures(1, &s->down_tex);
	if (s->src) glDeleteTextures(1, &s->src);
	if (s->tex[0]) glDeleteTextures(2, s->tex);
	if (s->fbo[0]) glDeleteFramebuffers(2, s->fbo);
	memset(s, 0, sizeof(*s));
}

/* The strip's buffers, made for w x h pixels if they are not already; on
 * failure the frost is off for good (the veil takes its place), said once.
 * `fbo` is the frame's, bound again before returning. */
static bool frost_strip_alloc(struct zt_server *server, struct frost_strip *s, int w, int h, GLuint fbo) {
	if (s->src && s->w == w && s->h == h) {
		return true;
	}
	frost_strip_free(s);
	while (glGetError() != GL_NO_ERROR) {
		/* (what is pending is not this one's to answer for) */
	}
	s->w = w;
	s->h = h;
	s->qw = (w + 3) / 4;
	s->qh = h / 4;		/* (h is a multiple of 4) */
	GLuint all[3];
	glGenTextures(1, &s->src);
	glGenTextures(2, s->tex);
	glGenFramebuffers(2, s->fbo);
	all[0] = s->src;
	all[1] = s->tex[0];
	all[2] = s->tex[1];
	for (int i = 0; i < 3; i++) {
		glBindTexture(GL_TEXTURE_2D, all[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		if (i == 0) {
			/* RGB: the frame's buffer may have no alpha to copy */
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
		} else {
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->qw, s->qh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		}
	}
	GLenum status = GL_FRAMEBUFFER_COMPLETE;
	for (int i = 0; i < 2 && status == GL_FRAMEBUFFER_COMPLETE; i++) {
		glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[i]);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s->tex[i], 0);
		status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	if (status == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR) {
		/* src made a target of its own (RGBA: RGB cannot be drawn into),
		 * for what lies under the bar drawn again into it rather than
		 * copied out of the frame half-way (frost_prepare). Without it, the
		 * copy as before. */
		GLuint t = 0, f = 0;
		glGenTextures(1, &t);
		glBindTexture(GL_TEXTURE_2D, t);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glGenFramebuffers(1, &f);
		glBindFramebuffer(GL_FRAMEBUFFER, f);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR) {
			glDeleteTextures(1, &s->src);
			s->src = t;
			s->src_fbo = f;
			/* and the quarter's own: the blur's last pass wrote back into the
			 * texture the down pass had written and the first pass was still
			 * to read, which made the driver flush or shadow it mid-frame
			 * (frost passes 2-15 ms of the CPU in a turn, 2026-11-21) */
			GLuint dt = 0, df = 0;
			glGenTextures(1, &dt);
			glBindTexture(GL_TEXTURE_2D, dt);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->qw, s->qh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
			glGenFramebuffers(1, &df);
			glBindFramebuffer(GL_FRAMEBUFFER, df);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dt, 0);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR) {
				s->down_tex = dt;
				s->down_fbo = df;
			} else {
				glDeleteFramebuffers(1, &df);
				glDeleteTextures(1, &dt);
				while (glGetError() != GL_NO_ERROR) {
				}
			}
		} else {
			glDeleteFramebuffers(1, &f);
			glDeleteTextures(1, &t);
			while (glGetError() != GL_NO_ERROR) {
			}
			wlr_log(WLR_INFO, "frost: the strip cannot be drawn into; copied from the frame");
		}
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	GLenum error = glGetError();
	if (status != GL_FRAMEBUFFER_COMPLETE || error != GL_NO_ERROR) {
		wlr_log(WLR_ERROR, "frost: no offscreen buffer for a %dx%d strip (status 0x%x, GL 0x%x); "
			"the bars get the plain veil", w, h, status, error);
		frost_strip_free(s);
		server->frost_failed = true;
		return false;
	}
	wlr_log(WLR_INFO, "frost: a %dx%d strip, blurred at %dx%d", w, h, s->qw, s->qh);
	return true;
}

/* Called once Start and the list are drawn, before anything goes over them.
 * Each bar something reaches into has its strip of the frame copied out (the
 * bar and a margin inside it for the blur to read), brought down to a
 * quarter each way and blurred there across and then down: one copy and
 * three small passes. Not when what is under it is what was blurred last
 * time: that blur is kept. `frosted` says which bars have a blur to show. */
/* The bars' blur by the atlas (see prog_blur2d): false if it cannot be had
 * here, and the strips are made the way they were. Both strips that reach
 * anything are drawn again; their blur only where `todo`. */
static bool frost_atlas_draw(struct zt_server *server, struct wlr_output *output, GLuint fbo,
		const struct frost_scan *scan, const bool todo[2], bool frosted[2]) {
	static const GLfloat corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	if (!server->prog_blur2d || frost_rec_full) {
		return false;
	}
	frost_recording = false;	/* (what is drawn from here on is over the bars' blur) */
	struct frost_strip *st[2] = { &server->frost[0], &server->frost[1] };
	int hk[2], aw = (output->width + 1) / 2, ah = 0, off[2];
	for (int k = 0; k < 2; k++) {
		hk[k] = st[k]->h > 0 ? st[k]->h : 0;
		if (todo[k] && (!st[k]->fbo[0] || hk[k] < 4)) {
			return false;
		}
		off[k] = ah;
		ah += hk[k] / 2;
	}
	if (ah <= 0) {
		return false;
	}
	if (!server->frost_atlas || server->frost_aw != aw || server->frost_ah != ah) {
		if (server->frost_atlas_fbo) glDeleteFramebuffers(1, &server->frost_atlas_fbo);
		if (server->frost_atlas) glDeleteTextures(1, &server->frost_atlas);
		server->frost_atlas = server->frost_atlas_fbo = 0;
		while (glGetError() != GL_NO_ERROR) {
		}
		glGenTextures(1, &server->frost_atlas);
		glBindTexture(GL_TEXTURE_2D, server->frost_atlas);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, aw, ah, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glGenFramebuffers(1, &server->frost_atlas_fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, server->frost_atlas_fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, server->frost_atlas, 0);
		bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR;
		glBindTexture(GL_TEXTURE_2D, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		if (!ok) {
			wlr_log(WLR_ERROR, "frost: no %dx%d atlas; the strips are copied", aw, ah);
			glDeleteFramebuffers(1, &server->frost_atlas_fbo);
			glDeleteTextures(1, &server->frost_atlas);
			server->frost_atlas = server->frost_atlas_fbo = 0;
			server->prog_blur2d = 0;	/* (not asked again) */
			while (glGetError() != GL_NO_ERROR) {
			}
			return false;
		}
		server->frost_aw = aw;
		server->frost_ah = ah;
		wlr_log(WLR_INFO, "frost: a %dx%d atlas for both strips", aw, ah);
	}
	/* 1: what lies under each bar, drawn again at half size (frost_rec_note) */
	glBindFramebuffer(GL_FRAMEBUFFER, server->frost_atlas_fbo);
	glViewport(0, 0, aw, ah);
	glDisable(GL_SCISSOR_TEST);
	glClearColor(frost_rec_clear[0], frost_rec_clear[1], frost_rec_clear[2], 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	for (int k = 0; k < 2; k++) {
		if (!todo[k]) {
			continue;
		}
		int y0 = k == 0 ? 0 : output->height - hk[k];
		float a = (float)output->height / hk[k], c = a - 1.0f - 2.0f * y0 / hk[k];
		glViewport(0, off[k], aw, hk[k] / 2);
		for (int i = 0; i < n_frost_recs; i++) {
			struct quad_rec r = frost_recs[i];
			for (int col = 0; col < 4; col++) {
				r.mvp[col * 4 + 1] = a * frost_recs[i].mvp[col * 4 + 1] + c * frost_recs[i].mvp[col * 4 + 3];
			}
			glEnable(GL_SCISSOR_TEST);
			if (r.scissor) {
				int sy0 = r.box[1] - y0, sy1 = sy0 + r.box[3];
				sy0 = sy0 < 0 ? 0 : sy0;
				sy1 = sy1 > hk[k] ? hk[k] : sy1;
				if (sy1 <= sy0) {
					continue;
				}
				glScissor(r.box[0] / 2, off[k] + sy0 / 2, (r.box[2] + 1) / 2, (sy1 - sy0 + 1) / 2);
			} else {
				glScissor(0, off[k], aw, hk[k] / 2);
			}
			quad_emit(server, &r);
		}
		frame_quads += n_frost_recs;
	}
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_BLEND);
	ftrace_mark(server, "frost-replay", 0);
	/* 2: each strip's blur, from its part of the atlas */
	glUseProgram(server->prog_blur2d);
	static GLint l_tex = -2, l_rect, l_dir, l_clamp;
	static GLuint l_prog;
	if (l_prog != server->prog_blur2d) {
		l_prog = server->prog_blur2d;
		l_tex = glGetUniformLocation(l_prog, "tex");
		l_rect = glGetUniformLocation(l_prog, "uv_rect");
		l_dir = glGetUniformLocation(l_prog, "dir");
		l_clamp = glGetUniformLocation(l_prog, "clampr");
	}
	glUniform1i(l_tex, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, server->frost_atlas);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
	for (int k = 0; k < 2; k++) {
		struct frost_strip *s = st[k];
		if (!todo[k]) {
			continue;
		}
		/* into the other of its two: tex[0] may still be read by the frame
		 * before, still on the GPU, and writing it made this frame's passes
		 * wait for that one (a blur 11-12 ms of the GPU, not 5-6, round 9,
		 * 2026-11-22); tex[1] is free on this path, and the two change
		 * places after */
		glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[1]);
		glViewport(0, 0, s->qw, s->qh);
		float v0 = (float)off[k] / ah, vh = (float)(hk[k] / 2) / ah;
		/* tex[0]'s pixel i covers the strip's pixels 4i..4i+3 (and past
		 * its right edge, the last column again) */
		glUniform4f(l_rect, 0.0f, v0, 4.0f * s->qw / s->w, vh);
		/* a tap unit: FROST_SPREAD quarter-size pixels, two of the atlas's */
		glUniform2f(l_dir, 2.0f * FROST_SPREAD / aw, 2.0f * FROST_SPREAD / ah);
		glUniform4f(l_clamp, 0.5f / aw, v0 + 0.5f / ah, 1.0f - 0.5f / aw, v0 + vh - 0.5f / ah);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		frame_quads += 1;
		frame_px += (double)s->qw * s->qh;
		GLuint t = s->tex[0], f = s->fbo[0];
		s->tex[0] = s->tex[1];
		s->fbo[0] = s->fbo[1];
		s->tex[1] = t;
		s->fbo[1] = f;
		s->sig = scan->sig[k];
		s->valid = true;
		s->made = frost_frame;
		frosted[k] = true;
	}
	glDisableVertexAttribArray(0);
	glBindTexture(GL_TEXTURE_2D, 0);
	return true;
}

void frost_prepare(struct zt_server *server, struct wlr_output *output, GLuint fbo,
		const struct frost_scan *scan, bool frosted[2]) {
	static const GLfloat corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	frosted[0] = frosted[1] = false;
	if (server->frost_failed || (!scan->hit[0] && !scan->hit[1])) {
		return;
	}
	bool todo[2] = { false, false };
	for (int k = 0; k < 2; k++) {
		if (!scan->hit[k]) {
			continue;
		}
		struct frost_strip *s = &server->frost[k];
		int h = (int)ceilf(((k == 0 ? STATUS_H : NAV_H) + FROST_MARGIN) * server->scale);
		h = (h + 3) / 4 * 4;
		if (h > output->height) {
			h = output->height / 4 * 4;
		}
		if (h < 4 || !frost_strip_alloc(server, s, output->width, h, fbo)) {
			return;
		}
		if (s->valid && s->sig == scan->sig[k]) {
			frosted[k] = true;	/* nothing under it has changed */
		} else if (s->valid && server->rot_phase == ROT_TURN &&
				(frost_frame & 3u) != 2u * (uint32_t)k) {
			/* Turning: each bar's blur once in four frames, and on the
			 * frames between none at all. With one of the two blurred on
			 * every frame of the turn, the frames that blurred were the
			 * ones that missed their vblank (12 of 14 turn frames over
			 * 20 ms in round 10, 2026-11-22: the blur's 1-2 ms of the GPU
			 * on top of the turn's own 8-13). The turning picture under
			 * a bar is blurred to nothing; three frames old does not show */
			frosted[k] = true;
		} else if (s->valid && (shell_in_motion(server) || server->rot_phase == ROT_TURN) &&
				(s->made + 1 == frost_frame || (frost_frame & 1u) != (uint32_t)k)) {
			/* (and the two bars take turns: the status bar's blur on even
			 * frames, the nav bar's on odd, never both in one frame while
			 * moving. Both at once, a turn's frame took 12-16 ms and missed
			 * its vblank (frost 2, 2026-11-22); each still at most a
			 * frame old) */
			/* Moving: blurred again every other frame, the blur a frame
			 * old between. Each blur is a copy out of the frame half-way
			 * (the tiler writes it out and reads it back) and three passes;
			 * done on every frame of a swipe or a turn it was 1.3-7 ms of
			 * the CPU and more of the GPU, the most of any one thing drawn
			 * (2026-11-21). Blurred, one frame behind does not show. */
			frosted[k] = true;
		} else {
			todo[k] = true;
		}
	}
	if (!todo[0] && !todo[1]) {
		return;
	}
	double frost0 = ftrace_clock();
	/* what the passes change, put back as it was after them */
	GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
	GLint box[4];
	glGetIntegerv(GL_SCISSOR_BOX, box);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_BLEND);
	if (frost_atlas_draw(server, output, fbo, scan, todo, frosted)) {
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, output->width, output->height);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		glScissor(box[0], box[1], box[2], box[3]);
		if (scissor) {
			glEnable(GL_SCISSOR_TEST);
		}
		ftrace_mark(server, todo[0] && todo[1] ? "frost 2" : "frost 1", ftrace_clock() - frost0);
		return;
	}
	glActiveTexture(GL_TEXTURE0);
	frost_recording = false;	/* (what is drawn from here on is over the bars' blur) */
	/* both copies first, while the frame's buffer is the one bound */
	bool copied = true;
	for (int k = 0; k < 2; k++) {
		struct frost_strip *s = &server->frost[k];
		if (!todo[k] || !s->src_fbo) {
			continue;
		}
		/* What lies under the bar, drawn again into the strip: the quads
		 * of this frame that reach it (frost_rec_note), through the same
		 * transforms squeezed to the strip's rows. Copied out of the frame
		 * half-way instead, the tiler wrote the frame out, and every draw
		 * after it read the frame back in: 1.3-9 ms of the CPU (the frame's
		 * submission) and more of the GPU, on every frame of a swipe or a
		 * turn, the most of any one thing drawn (2026-11-21). */
		int y0 = k == 0 ? 0 : output->height - s->h;
		float a = (float)output->height / s->h, c = a - 1.0f - 2.0f * y0 / s->h;
		glBindFramebuffer(GL_FRAMEBUFFER, s->src_fbo);
		glViewport(0, 0, s->w, s->h);
		glClearColor(frost_rec_clear[0], frost_rec_clear[1], frost_rec_clear[2], 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		for (int i = 0; i < n_frost_recs; i++) {
			struct quad_rec r = frost_recs[i];
			for (int col = 0; col < 4; col++) {
				r.mvp[col * 4 + 1] = a * frost_recs[i].mvp[col * 4 + 1] + c * frost_recs[i].mvp[col * 4 + 3];
			}
			if (r.scissor) {
				glEnable(GL_SCISSOR_TEST);
				glScissor(r.box[0], r.box[1] - y0, r.box[2], r.box[3]);
			} else {
				glDisable(GL_SCISSOR_TEST);
			}
			quad_emit(server, &r);
		}
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_BLEND);
		frame_quads += n_frost_recs;
	}
	ftrace_mark(server, "frost-replay", ftrace_clock() - frost0);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	for (int k = 0; k < 2; k++) {
		struct frost_strip *s = &server->frost[k];
		if (!todo[k] || s->src_fbo) {
			continue;
		}
		glBindTexture(GL_TEXTURE_2D, s->src);
		while (!s->checked && glGetError() != GL_NO_ERROR) {
		}
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, k == 0 ? 0 : output->height - s->h, s->w, s->h);
		if (!s->checked) {
			GLenum error = glGetError();
			if (error != GL_NO_ERROR) {
				wlr_log(WLR_ERROR, "frost: the frame cannot be copied (GL 0x%x); the bars get the plain veil",
					error);
				server->frost_failed = true;
				copied = false;
				break;
			}
			s->checked = true;
		}
	}
	if (copied) {
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
		for (int k = 0; k < 2; k++) {
			struct frost_strip *s = &server->frost[k];
			if (!todo[k]) {
				continue;
			}
			glViewport(0, 0, s->qw, s->qh);
			/* down to a quarter */
			glBindFramebuffer(GL_FRAMEBUFFER, s->down_fbo ? s->down_fbo : s->fbo[0]);
			glUseProgram(server->prog_down);
			glUniform1i(glGetUniformLocation(server->prog_down, "tex"), 0);
			glUniform2f(glGetUniformLocation(server->prog_down, "uv_scale"),
				4.0f * s->qw / s->w, 4.0f * s->qh / s->h);
			glUniform2f(glGetUniformLocation(server->prog_down, "texel"), 1.0f / s->w, 1.0f / s->h);
			glBindTexture(GL_TEXTURE_2D, s->src);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			/* across, then down */
			glUseProgram(server->prog_blur);
			glUniform1i(glGetUniformLocation(server->prog_blur, "tex"), 0);
			glUniform2f(glGetUniformLocation(server->prog_blur, "uv_scale"), 1.0f, 1.0f);
			glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[1]);
			glUniform2f(glGetUniformLocation(server->prog_blur, "dir"), FROST_SPREAD / s->qw, 0.0f);
			glBindTexture(GL_TEXTURE_2D, s->down_tex ? s->down_tex : s->tex[0]);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[0]);
			glUniform2f(glGetUniformLocation(server->prog_blur, "dir"), 0.0f, FROST_SPREAD / s->qh);
			glBindTexture(GL_TEXTURE_2D, s->tex[1]);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			frame_quads += 3;
			frame_px += (double)s->qw * s->qh * 3;
			s->sig = scan->sig[k];
			s->valid = true;
			s->made = frost_frame;
			frosted[k] = true;
		}
		glDisableVertexAttribArray(0);
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glViewport(0, 0, output->width, output->height);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glScissor(box[0], box[1], box[2], box[3]);
	if (scissor) {
		glEnable(GL_SCISSOR_TEST);
	}
	if (!copied) {
		frosted[0] = frosted[1] = false;
	}
	ftrace_mark(server, todo[0] && todo[1] ? "frost 2" : "frost 1", ftrace_clock() - frost0);
}

/* A bar's background, under its row of glyphs (k 0 the status bar, 1 the nav
 * bar): opaque, as it always was, with `diffuse` 0; with 1, what is under it
 * shows through, blurred and grainy (`frosted`, from frost_prepare) or under
 * the plain veil, and only if something reaches into the bar (`hit`): else
 * the frame's own background is already there. Between the two, the opaque
 * bar fades in over the frosted one. */
/* What shows through a bar over Start: its blurred strip `tex` (the
 * frost's, or a copy held through a turn) at `alpha`, or the plain veil
 * where the blur cannot be had; nothing if nothing reaches into it. */
static void bar_layer(struct zt_server *server, int k, bool hit, bool frosted, GLuint tex, float veil,
		float alpha) {
	float y = k == 0 ? 0.0f : (float)(server->height - NAV_H), h = k == 0 ? STATUS_H : NAV_H;
	if (h <= 0 || alpha <= 0.003f || !hit) {
		return;
	}
	float m[16];
	mat_identity(m);
	mat_translate(m, 0, y);
	mat_scale(m, server->width, h);
	if (frosted && tex && server->prog_frost && server->grain_tex) {
		static const GLfloat corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
		struct frost_strip *s = &server->frost[k];
		GLuint p = server->prog_frost;
		float mvp[16];
		quad_mvp(server, m, mvp);
		/* the bar's part of the strip: its top for the status bar, its
		 * bottom for the nav bar (the quarter covers the strip's rows
		 * exactly, and its columns a little past them) */
		float vh = h * server->scale / s->h, umax = (float)s->w / (4.0f * s->qw);
		uint32_t bg = shell_bg_color(server);
		glUseProgram(p);
		glUniformMatrix4fv(glGetUniformLocation(p, "mvp"), 1, GL_FALSE, mvp);
		glUniform4f(glGetUniformLocation(p, "uv_rect"), 0.0f, k == 0 ? 0.0f : 1.0f - vh, umax, vh);
		glUniform1f(glGetUniformLocation(p, "flip"), k == 0 ? 0.0f : 1.0f);
		glUniform3f(glGetUniformLocation(p, "bg"), ((bg >> 16) & 0xff) / 255.0f * server->tint[0],
			((bg >> 8) & 0xff) / 255.0f * server->tint[1], (bg & 0xff) / 255.0f * server->tint[2]);
		glUniform1f(glGetUniformLocation(p, "veil"), veil);
		glUniform1f(glGetUniformLocation(p, "grain_amt"), FROST_GRAIN);
		glUniform1f(glGetUniformLocation(p, "grain_px"), fmaxf(1.0f, roundf(server->scale)));
		glUniform1f(glGetUniformLocation(p, "alpha"), alpha);
		glUniform1i(glGetUniformLocation(p, "tex"), 0);
		glUniform1i(glGetUniformLocation(p, "grain"), 1);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, server->grain_tex);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, tex);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glDisableVertexAttribArray(0);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, 0);
		frame_quads++;
		frame_px += (double)server->width * h * server->scale * server->scale;
	} else if (server->veil_tex && server->veil_bg == shell_bg_color(server)) {
		float v[16];
		mat_identity(v);
		mat_translate(v, 0, k == 0 ? y : y + h);	/* the nav bar's upside down */
		mat_scale(v, server->width, k == 0 ? h : -h);
		quad(server, GL_TEXTURE_2D, server->veil_tex, v, alpha, false, false, 1.0f, 1.0f);
	}
}


/* The phone's window in front as the call (drawn flat over its backdrop: it
 * flips its own panels in and out, as the Lumia's PhoneShellUI does) */
struct zt_toplevel *call_front(struct zt_server *server) {
	struct zt_toplevel *t = server->shown;
	if (server->call_over_lock && t && t->mapped && t->xdg_toplevel->app_id &&
			!strcmp(t->xdg_toplevel->app_id, "ztphone") && !retro_on(server)) {
		return t;
	}
	return NULL;
}

// moved to zt_windows.h
// moved to zt_windows.h

/* The call is over and its window has gone (its panels flipped out first):
 * what it covered is in front again at once, as it was, and the backdrop goes
 * in the same frame. */
void call_end_begin(struct zt_server *server, bool close_after) {
	struct zt_toplevel *ph = call_front(server);
	char mark_path[256];
	unlink(runtime_file(mark_path, sizeof(mark_path), "ztmetro-call-locked"));
	server->call_over_lock = false;
	server->ringing = false;
	if (ph && close_after) {
		wlr_xdg_toplevel_send_close(ph->xdg_toplevel);
	}
	struct zt_toplevel *b = server->call_behind;
	if (ph && server->shown == ph) {
		if (b && b->mapped && b != ph) {
			server->shown = b;
			wlr_xdg_toplevel_set_activated(ph->xdg_toplevel, false);
			wlr_xdg_toplevel_set_activated(b->xdg_toplevel, true);
			wl_list_remove(&b->link);
			wl_list_insert(&server->toplevels, &b->link);
			wlr_seat_keyboard_notify_enter(server->seat, b->xdg_toplevel->base->surface, NULL, 0,
				&server->vkbd.modifiers);
			text_inputs_focus(server, b->xdg_toplevel->base->surface);
		} else {
			server->shown = NULL;
			wlr_xdg_toplevel_set_activated(ph->xdg_toplevel, false);
			wlr_seat_keyboard_notify_clear_focus(server->seat);
			text_inputs_focus(server, NULL);
			osk_show(server, false);
		}
		perf_focus(server->shown);
		server->leaving = NULL;
		snap(server, &server->app_angle, 0.0f);
		snap(server, &server->app_alpha, 1.0f);
		wlr_log(WLR_INFO, "call over: what it covered is back");
	}
	server->call_behind = NULL;
	draw_status(server);
	damage(server);
}

/* Is the call screen, with the frosted backdrop it asked for, in front? */
bool call_backdrop_on(struct zt_server *server) {
	struct zt_toplevel *t = server->shown;
	return server->bd_app[0] && server->call_over_lock && t && t->mapped && t->xdg_toplevel->app_id &&
		!strcmp(t->xdg_toplevel->app_id, server->bd_app) && !retro_on(server) &&
		server->prog_backdrop && server->grain_tex && !server->frost_failed;
}

/* What is behind the call, as a number: when it changes, blurred again */
uint32_t call_backdrop_sig(struct zt_server *server) {
	uint32_t h = 2166136261u;
	float f[] = { server->locked ? 1.0f : 0.0f, roundf(server->lock_y), roundf(server->page * 100.0f),
		(float)server->width, (float)server->height, (float)server->orient, (float)shell_bg_color(server),
		(float)server->lock_status_ink,
		/* the app behind, and its every new frame */
		(float)((uintptr_t)server->call_behind & 0xffffff),
		server->call_behind ? (float)(server->call_behind->commit_ms & 0xffffff) : 0.0f };
	for (size_t i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
		uint32_t v;
		memcpy(&v, &f[i], sizeof(v));
		h = (h ^ v) * 16777619u;
	}
	return h ? h : 1;
}

/* The call's backdrop over the whole screen: the frame as it is now (the
 * lock, or Start) copied out, brought down to a quarter and blurred, when
 * `fresh`; else the blur kept from last time. Then drawn under the key
 * colour as a veil, with grain. False: there is no blur to show. */
bool call_backdrop_draw(struct zt_server *server, struct wlr_output *output, GLuint fbo, bool fresh, float alpha) {
	static const GLfloat corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	struct frost_strip *s = &server->call_bd;
	int h = output->height / 4 * 4;
	if (h < 4 || !frost_strip_alloc(server, s, output->width, h, fbo)) {
		return false;
	}
	if (fresh || !s->valid) {
		GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_BLEND);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, s->src);
		while (glGetError() != GL_NO_ERROR) {
		}
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, s->w, s->h);
		if (glGetError() != GL_NO_ERROR) {
			glBindTexture(GL_TEXTURE_2D, 0);
			glEnable(GL_BLEND);
			if (scissor) glEnable(GL_SCISSOR_TEST);
			s->valid = false;
			return false;
		}
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
		glViewport(0, 0, s->qw, s->qh);
		glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[0]);
		glUseProgram(server->prog_down);
		glUniform1i(glGetUniformLocation(server->prog_down, "tex"), 0);
		glUniform2f(glGetUniformLocation(server->prog_down, "uv_scale"),
			4.0f * s->qw / s->w, 4.0f * s->qh / s->h);
		glUniform2f(glGetUniformLocation(server->prog_down, "texel"), 1.0f / s->w, 1.0f / s->h);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		/* across and down, twice: the whole screen wants a wider blur than a bar */
		glUseProgram(server->prog_blur);
		glUniform1i(glGetUniformLocation(server->prog_blur, "tex"), 0);
		glUniform2f(glGetUniformLocation(server->prog_blur, "uv_scale"), 1.0f, 1.0f);
		for (int pass = 0; pass < 2; pass++) {
			glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[1]);
			glUniform2f(glGetUniformLocation(server->prog_blur, "dir"), 2.0f * FROST_SPREAD / s->qw, 0.0f);
			glBindTexture(GL_TEXTURE_2D, s->tex[0]);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[0]);
			glUniform2f(glGetUniformLocation(server->prog_blur, "dir"), 0.0f, 2.0f * FROST_SPREAD / s->qh);
			glBindTexture(GL_TEXTURE_2D, s->tex[1]);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		}
		glDisableVertexAttribArray(0);
		glBindTexture(GL_TEXTURE_2D, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, output->width, output->height);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		if (scissor) glEnable(GL_SCISSOR_TEST);
		frame_quads += 5;
		frame_px += (double)s->qw * s->qh * 5;
		s->valid = true;
		wlr_log(WLR_DEBUG, "call backdrop: blurred again");
	}
	float m[16], mvp[16];
	mat_identity(m);
	mat_scale(m, server->width, server->height);
	quad_mvp(server, m, mvp);
	GLuint p = server->prog_backdrop;
	uint32_t bg = server->bd_key;
	glUseProgram(p);
	glUniformMatrix4fv(glGetUniformLocation(p, "mvp"), 1, GL_FALSE, mvp);
	glUniform4f(glGetUniformLocation(p, "uv_rect"), 0.0f, 0.0f, (float)s->w / (4.0f * s->qw), 1.0f);
	glUniform1f(glGetUniformLocation(p, "flip"), 0.0f);
	glUniform3f(glGetUniformLocation(p, "bg"), ((bg >> 16) & 0xff) / 255.0f * server->tint[0],
		((bg >> 8) & 0xff) / 255.0f * server->tint[1], (bg & 0xff) / 255.0f * server->tint[2]);
	/* heavy: the call's white text keeps its contrast over any wallpaper */
	glUniform1f(glGetUniformLocation(p, "veil"), CALL_VEIL);
	glUniform1f(glGetUniformLocation(p, "grain_amt"), FROST_GRAIN);
	glUniform1f(glGetUniformLocation(p, "grain_px"), fmaxf(1.0f, roundf(server->scale)));
	glUniform1f(glGetUniformLocation(p, "alpha"), alpha);
	glUniform1i(glGetUniformLocation(p, "tex"), 0);
	glUniform1i(glGetUniformLocation(p, "grain"), 1);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, server->grain_tex);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, s->tex[0]);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray(0);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, 0);
	frame_quads++;
	frame_px += (double)output->width * output->height;
	return true;
}

/* the opaque part: the theme's background at 1 - diffuse */
static void bar_solid(struct zt_server *server, int k, float diffuse) {
	float y = k == 0 ? 0.0f : (float)(server->height - NAV_H), h = k == 0 ? STATUS_H : NAV_H;
	if (h <= 0) {
		return;
	}
	float m[16];
	mat_identity(m);
	mat_translate(m, 0, y);
	mat_scale(m, server->width, h);
	quad(server, GL_TEXTURE_2D, shell_bg_tex(server),
		m, 1.0f - diffuse, false, false, 1.0f, 1.0f);
}

static void bar_back(struct zt_server *server, int k, bool hit, bool frosted, float diffuse) {
	if (diffuse > 0.003f) {
		bar_layer(server, k, hit, frosted, server->frost[k].tex[0],
			server->orient ? FROST_VEIL_LAND : FROST_VEIL, 1.0f);
	}
	bar_solid(server, k, diffuse);
}

/* Through a turn the bars are neither blurred again (the geometry turns
 * under them) nor cut to solid: each shows the strip it last had, held, and
 * as the turn ends and the new layout's strip is made, the held one fades
 * into it over BAR_XFADE_MS (plain <-> frosted the same way). The held
 * copy (bar_held_tex) is made once per turn-end, the size of the strip. */
#define BAR_XFADE_MS	180

/* tex[0] (the last blur, still the old layout's) copied aside before the
 * new layout's blur replaces it; `fbo` is the frame's, bound again after */
static void bar_hold_copy(struct zt_server *server, GLuint fbo) {
	for (int k = 0; k < 2; k++) {
		struct frost_strip *s = &server->frost[k];
		server->bar_held_ok[k] = false;
		if (!server->bar_frost_held[k] || !s->valid || !s->tex[0] || !s->fbo[0] || s->qw <= 0 || s->qh <= 0) {
			continue;
		}
		if (!server->bar_held_tex[k] || server->bar_held_w[k] != s->qw || server->bar_held_h[k] != s->qh) {
			if (server->bar_held_tex[k]) {
				glDeleteTextures(1, &server->bar_held_tex[k]);
			}
			glGenTextures(1, &server->bar_held_tex[k]);
			glBindTexture(GL_TEXTURE_2D, server->bar_held_tex[k]);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->qw, s->qh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
			server->bar_held_w[k] = s->qw;
			server->bar_held_h[k] = s->qh;
		}
		glBindFramebuffer(GL_FRAMEBUFFER, s->fbo[0]);
		glBindTexture(GL_TEXTURE_2D, server->bar_held_tex[k]);
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, s->qw, s->qh);
		server->bar_held_ok[k] = true;
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
}

/* The turn begins (or the screen turned at once): the bars keep what they
 * showed at rest last. A fade not yet over is cut short to its new side. */
void bar_hold_begin(struct zt_server *server) {
	server->bar_holding = true;
	anim_stop(server, &server->bar_mix);
	server->bar_mix = 0.0f;
	bool ok = server->bar_rest_ok;
	for (int k = 0; k < 2; k++) {
		server->bar_held_hit[k] = ok && server->bar_rest_hit[k];
		server->bar_frost_held[k] = ok && server->bar_rest_frosted[k];
		server->bar_held_ok[k] = false;
	}
	server->bar_held_diffuse = ok ? server->bar_rest_diffuse : 0.0f;
	server->bar_held_veil = ok ? server->bar_rest_veil : FROST_VEIL;
}

/* At the first frame at rest after it: the held blur copied aside (before
 * frost_prepare blurs the new layout into the strip) and the fade begun */
void bar_fade_begin(struct zt_server *server, GLuint fbo, float diffuse) {
	server->bar_holding = false;
	if (server->bar_held_diffuse <= 0.003f && diffuse <= 0.003f) {
		return;	/* opaque before and after: nothing to fade */
	}
	bar_hold_copy(server, fbo);
	server->bar_mix = 1.0f;
	animate(server, &server->bar_mix, 0.0f, BAR_XFADE_MS, 0, true);
}

/* A bar's back: what it held (weight 1 through the turn, then bar_mix
 * eased down to 0) and what it has now, each as bar_back would draw it,
 * mixed. With nothing held it is bar_back exactly. Over is not a mix, so
 * the two layers' alphas are chosen for it: the old one whole under the
 * new one at w1/D (only its own w0/D with no new one), the background over
 * both at 1 - D, which leaves w0 of the old, w1 of the new. */
void bar_back_mix(struct zt_server *server, int k, bool hit, bool frosted, float diffuse, bool turning) {
	float old = turning ? 1.0f : 1.0f - smooth01(1.0f - server->bar_mix);
	if (old <= 0.003f) {
		bar_back(server, k, hit, frosted, diffuse);
		return;
	}
	float w0 = old * server->bar_held_diffuse, w1 = turning ? 0.0f : (1.0f - old) * diffuse, d = w0 + w1;
	if (d > 0.003f) {
		bool l0 = w0 > 0.003f && server->bar_held_hit[k], l1 = w1 > 0.003f && hit;
		if (l0) {
			bool held_frost = server->bar_frost_held[k] && (turning || server->bar_held_ok[k]);
			bar_layer(server, k, true, held_frost, turning ? server->frost[k].tex[0] : server->bar_held_tex[k],
				server->bar_held_veil, l1 ? 1.0f : w0 / d);
		}
		if (l1) {
			bar_layer(server, k, true, frosted, server->frost[k].tex[0],
				server->orient ? FROST_VEIL_LAND : FROST_VEIL, w1 / d);
		}
	}
	bar_solid(server, k, d);
}

