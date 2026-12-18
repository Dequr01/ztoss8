#include "ztmetro_internal.h"
#include "zt_renderer.h"

/* ---- renderer: animation, matrices, textured quads ------------------------ */

void damage(struct zt_server *server) {
	server->dirty = true;
	if (server->output && server->screen_on) {
		wlr_output_schedule_frame(server->output->wlr_output);
	}
}

/* A length of the UI's motion at the speed the user set in Settings
 * ("Animation speed"): it is the whole UI's, Start's and every app's. */
uint32_t menu_ms(struct zt_server *server, uint32_t ms) {
	return ms * 100 / (uint32_t)(server->menu_speed > 0 ? server->menu_speed : 100);
}

// moved to zt_notifications.h
#define MOTION_TAIL_MS	250

/* The CPU's floor raised until a motion ends (zrnperfd's "motion MS"): with
 * schedutil starting from its idle clocks, the first frames of an animation
 * nobody touched for (Start's tiles coming back after an app has shut) came
 * every other vblank on the J5; held up, they come at every one. One message
 * per lengthening, not per animation.
 * On the S9 zrnperfd holds the efficiency cores and the GPU at one clock each
 * for the lease (its "motion hold"): a frequency step stalls the SoC ~3 ms,
 * and with schedutil stepping the little cores 650-1500 MHz through a
 * Start/apps swipe or a turn, about one frame in ten missed its vblank
 * (2026-11-21: 9-11 %, worst 100 ms; held, 2-3 %). */
/* The pages of the shell's files (its binary, the libraries, the fonts) that
 * it has in use, locked in memory: memory.low on its cgroup (zrnperfd) keeps
 * what is charged to it, but most of these were first read by another
 * process (Mesa, LLVM, libc, the fonts: every app maps them) and are charged
 * there, unprotected; ten minutes idle with the screen off cost the next
 * swipe about 5,000 major faults (2026-11-21). Only the pages mapped into
 * the shell now are locked (the present bit of /proc/self/pagemap over the
 * read-only and executable file mappings: mincore said "in the page cache",
 * which was 128 MB of LLVM and the rest that the shell never touches), and
 * at most PIN_MAX. zrnperfd raises
 * the shell's RLIMIT_MEMLOCK for it; without that it locks what fits. Done
 * when the screen goes off, so the set is what the shell last drew with. */
#define PIN_MAX	(64UL * 1024 * 1024)
void pin_file_pages(void) {
	static bool told;
	FILE *f = fopen("/proc/self/maps", "r");
	if (!f) return;
	int pm = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
	if (pm < 0) {
		fclose(f);
		return;
	}
	long page = sysconf(_SC_PAGESIZE);
	char line[600];
	size_t locked = 0;
	int err = 0;
	uint64_t *vec = NULL;
	size_t vec_n = 0;
	while (fgets(line, sizeof(line), f)) {
		unsigned long a, b;
		char perms[8], path[512] = "";
		if (sscanf(line, "%lx-%lx %7s %*s %*s %*s %511[^\n]", &a, &b, perms, path) < 3) continue;
		/* read-only or executable, private, from a file (not a device, a GPU buffer or memfd) */
		if (perms[1] == 'w' || perms[3] != 'p' || path[0] != '/' || !strncmp(path, "/dev/", 5) ||
				!strncmp(path, "/memfd:", 7) || strstr(path, "(deleted)")) {
			continue;
		}
		size_t n = (b - a) / (size_t)page;
		if (n > vec_n) {
			uint64_t *nv = realloc(vec, n * sizeof(uint64_t));
			if (!nv) break;
			vec = nv;
			vec_n = n;
		}
		if (pread(pm, vec, n * sizeof(uint64_t), (off_t)(a / (size_t)page * sizeof(uint64_t))) !=
				(ssize_t)(n * sizeof(uint64_t))) {
			continue;
		}
		/* each run of pages in use, locked as it is (MLOCK_ONFAULT: nothing new read in) */
#define PIN_PRESENT(i)	(vec[i] >> 63 & 1)
		for (size_t i = 0; i < n && locked < PIN_MAX; ) {
			if (!PIN_PRESENT(i)) { i++; continue; }
			size_t j = i;
			while (j < n && PIN_PRESENT(j)) j++;
			if (syscall(SYS_mlock2, (void *)(a + i * page), (j - i) * page, 1 /* MLOCK_ONFAULT */) == 0) {
				locked += (j - i) * page;
			} else if (!err) {
				err = errno;
			}
			i = j;
		}
	}
	fclose(f);
	close(pm);
	free(vec);
	if (!told || err) {
		wlr_log(err ? WLR_ERROR : WLR_INFO, "pinned %zu kB of the shell's file pages%s%s", locked / 1024,
			err ? ": " : "", err ? strerror(err) : "");
		told = true;
	}
}

void motion_lease(uint32_t until) {
	static uint32_t leased;
	uint32_t now = now_ms();
	if (until <= now + 50 || (int32_t)(until - leased) < 50) {
		return;
	}
	leased = until;
	/* and a tail past the motion's end: what settles after it (a tile's
	 * face uploaded, the bars' blur made again) came at idle clocks and
	 * missed a vblank or two in the last 0.3 s of a swipe or a turn */
	until += MOTION_TAIL_MS;
	char line[32];
	snprintf(line, sizeof(line), "motion %u\n", until - now);
	perf_tell(line);
}

/* Move *value to `to` over `duration` ms, after `delay` ms, at the speed the
 * user set. A value already being animated is redirected from where it is now. */
/* Windows Phone's interpolations (uixrender.dll): g(t, b) = (b^t - 1)/(b - 1);
 * Exp(w) is g(t, w), accelerating; Log(w) is g(t, 1/w), decelerating */
static float wp_g(float t, float b) {
	return b == 1.0f ? t : (powf(b, t) - 1.0f) / (b - 1.0f);
}
static float wp_log(float t, float w) { return wp_g(t, 1.0f / w); }
static float wp_exp(float t, float w) { return wp_g(t, w); }

void animate(struct zt_server *server, float *value, float to, uint32_t duration,
		uint32_t delay, bool linear) {
	struct zt_anim *slot = NULL, *running = NULL, *free_slot = NULL;
	for (int i = 0; i < MAX_ANIMS; i++) {
		struct zt_anim *a = &server->anims[i];
		if (a->active && a->value == value && !running) running = a;
		if (!a->active && !free_slot) free_slot = a;
	}
	/* With a delay, what is moving now goes on until then (a tile's dip,
	 * then its release); without one, it is redirected from where it is */
	bool queue = delay > 0 && running && free_slot;
	slot = queue ? free_slot : running ? running : free_slot;
	if (!slot) {
		*value = to;	/* out of slots: jump */
		damage(server);
		return;
	}
	duration = menu_ms(server, duration);
	delay = menu_ms(server, delay);
	if (server->slow_motion && duration > 1) {
		duration *= 5;
		delay *= 5;
	}
	*slot = (struct zt_anim){
		.active = true, .value = value, .from = *value, .to = to,
		.start = now_ms() + delay, .duration = duration ? duration : 1, .linear = linear,
		.queued = queue,
	};
	motion_lease(now_ms() + delay + duration);
	damage(server);
}

/* Like animate(), but the value overshoots the target by `overshoot` of the
 * travel and settles: the live-tile notify flip's rock-back. */
void animate_spring(struct zt_server *server, float *value, float to,
		uint32_t duration, float overshoot) {
	animate(server, value, to, duration, 0, false);
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == value) {
			server->anims[i].overshoot = overshoot;
			break;
		}
	}
}

/* Like animate(), on the ease-out curve played backwards in time: what an
 * eased arrival looks like run in reverse (an app closing is its opening
 * backwards, the owner, 2026-11-21). */
void animate_rev(struct zt_server *server, float *value, float to, uint32_t duration,
		uint32_t delay) {
	animate(server, value, to, duration, delay, false);
	for (int i = 0; i < MAX_ANIMS; i++) {
		struct zt_anim *a = &server->anims[i];
		if (a->active && a->value == value && a->to == to) {
			a->rev_ease = true;
		}
	}
}

/* Use a timestamp shared with a client. animate() scales relative delays by
 * the menu speed, so passing an already scaled wall-clock delay through it
 * would postpone the reveal a second time. */
void animate_at(struct zt_server *server, float *value, float to,
		uint32_t duration, uint32_t at, bool linear) {
	animate(server, value, to, duration, 0, linear);
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == value) {
			server->anims[i].start = at;
			break;
		}
	}
}

/* Like animate(), on Windows Phone's Log(weight) curve: fast, then slower
 * and slower to a standstill (uixrender.dll; Log 10 lifts a pressed tile) */
void animate_wplog(struct zt_server *server, float *value, float to, uint32_t duration,
		uint32_t delay, float weight) {
	animate(server, value, to, duration, delay, false);
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == value) {
			server->anims[i].wplog = weight;
			break;
		}
	}
}

/* Where *value is going: the end of its animation, or where it is. */
float anim_target(struct zt_server *server, float *value) {
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == value) {
			return server->anims[i].to;
		}
	}
	return *value;
}

bool animating(struct zt_server *server, float *value) {
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && (!value || server->anims[i].value == value)) {
			return true;
		}
	}
	return false;
}

/* Every animation of *value stopped where it is, queued ones too. */
void anim_stop(struct zt_server *server, float *value) {
	for (int i = 0; i < MAX_ANIMS; i++) {
		if (server->anims[i].active && server->anims[i].value == value) {
			server->anims[i].active = false;
		}
	}
}

/* Advance every animation to `now`, by clock and never by frame count.
 * Returns whether any is still running. */
bool anims_step(struct zt_server *server, uint32_t now) {
	bool running = false;
	for (int i = 0; i < MAX_ANIMS; i++) {
		struct zt_anim *a = &server->anims[i];
		if (!a->active) {
			continue;
		}
		if ((int32_t)(now - a->start) < 0) {
			running = true;	/* still in its delay */
			continue;
		}
		if (a->queued) {
			/* its turn: from where the one before left the value, which stops */
			a->queued = false;
			a->from = *a->value;
			for (int j = 0; j < MAX_ANIMS; j++) {
				if (&server->anims[j] != a && server->anims[j].active && server->anims[j].value == a->value)
					server->anims[j].active = false;
			}
		}
		float t = (float)(now - a->start) / a->duration;
		if (t >= 1.0f) {
			*a->value = a->to;
			a->active = false;
			continue;
		}
		float e;
		if (a->overshoot > 0.0f) {
			/* a back-ease-out: overshoots the target by `overshoot` of the
			 * travel, then settles (the live-tile notify flip's rock-back) */
			float c1 = 1.70158f * a->overshoot / 0.1f, c3 = c1 + 1.0f, u = t - 1.0f;
			e = 1.0f + c3 * u * u * u + c1 * u * u;
		} else {
			e = a->linear ? t : (1.0f - powf(2.0f, -10.0f * t)) / (1.0f - 1.0f / 1024.0f);
			if (a->rev_ease) e = 1.0f - (1.0f - powf(2.0f, -10.0f * (1.0f - t))) / (1.0f - 1.0f / 1024.0f);
			if (a->wplog > 0.0f) e = wp_log(t, a->wplog);
		}
		*a->value = a->from + (a->to - a->from) * e;
		running = true;
	}
	return running;
}

/* 4x4 matrices, column-major as OpenGL takes them. */
void mat_identity(float m[16]) {
	memset(m, 0, 16 * sizeof(float));
	m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mat_mul(float out[16], const float a[16], const float b[16]) {
	float r[16];
	for (int c = 0; c < 4; c++) {
		for (int row = 0; row < 4; row++) {
			r[c * 4 + row] = a[0 * 4 + row] * b[c * 4 + 0] + a[1 * 4 + row] * b[c * 4 + 1] +
				a[2 * 4 + row] * b[c * 4 + 2] + a[3 * 4 + row] * b[c * 4 + 3];
		}
	}
	memcpy(out, r, sizeof(r));
}

/* Each of these post-multiplies: the new step applies first to the vertex. */
void mat_translate(float m[16], float x, float y) {
	float t[16];
	mat_identity(t);
	t[12] = x;
	t[13] = y;
	mat_mul(m, m, t);
}

void mat_translate3(float m[16], float x, float y, float z) {
	float t[16];
	mat_identity(t);
	t[12] = x;
	t[13] = y;
	t[14] = z;
	mat_mul(m, m, t);
}

void mat_scale(float m[16], float x, float y) {
	float t[16];
	mat_identity(t);
	t[0] = x;
	t[5] = y;
	mat_mul(m, m, t);
}

/* Round the vertical axis: positive angles carry the right-hand side away
 * from the viewer (z goes negative). */
void mat_rotate_y(float m[16], float degrees) {
	float t[16], a = degrees * (float)M_PI / 180.0f;
	mat_identity(t);
	t[0] = cosf(a);
	t[2] = -sinf(a);
	t[8] = sinf(a);
	t[10] = cosf(a);
	mat_mul(m, m, t);
}

/* In the screen's plane: positive angles turn clockwise on the screen (x to
 * the right, y down), as the view frame turns for orient 90. */
void mat_rotate_z(float m[16], float degrees) {
	float t[16], a = degrees * (float)M_PI / 180.0f;
	mat_identity(t);
	t[0] = cosf(a);
	t[1] = sinf(a);
	t[4] = -sinf(a);
	t[5] = cosf(a);
	mat_mul(m, m, t);
}

/* A CSS cubic-bezier(x1, y1, x2, y2) at time t (0..1): the curve's x solved
 * for t by Newton's method (bisection if it stalls), its y returned. */
float cubic_bezier(float x1, float y1, float x2, float y2, float t) {
	if (t <= 0.0f) return 0.0f;
	if (t >= 1.0f) return 1.0f;
	float cx = 3.0f * x1, bx = 3.0f * (x2 - x1) - cx, ax = 1.0f - cx - bx;
	float cy = 3.0f * y1, by = 3.0f * (y2 - y1) - cy, ay = 1.0f - cy - by;
	float s = t;
	for (int i = 0; i < 8; i++) {
		float x = ((ax * s + bx) * s + cx) * s - t;
		float d = (3.0f * ax * s + 2.0f * bx) * s + cx;
		if (fabsf(x) < 1e-5f) break;
		if (fabsf(d) < 1e-6f) {
			/* flat here: bisect instead */
			float lo = 0.0f, hi = 1.0f;
			s = t;
			for (int k = 0; k < 20; k++) {
				float xs = ((ax * s + bx) * s + cx) * s;
				if (fabsf(xs - t) < 1e-5f) break;
				if (xs < t) lo = s; else hi = s;
				s = (lo + hi) / 2.0f;
			}
			break;
		}
		s -= x / d;
		s = s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
	}
	return ((ay * s + by) * s + cy) * s;
}

/* Round the horizontal axis: positive angles carry the bottom away. */
void mat_rotate_x(float m[16], float degrees) {
	float t[16], a = degrees * (float)M_PI / 180.0f;
	mat_identity(t);
	t[5] = cosf(a);
	t[6] = -sinf(a);
	t[9] = sinf(a);
	t[10] = cosf(a);
	mat_mul(m, m, t);
}

/*
 * One projection for the output. Coordinates are points with the origin at
 * the top left and y running down; the plane z = 0 lands exactly on the
 * screen, and the eye sits on the screen's centre line at the distance that
 * gives the chosen vertical field of view. The target buffer's first row is
 * the top of the screen, so y is not flipped the way it would be for a window.
 */
void projection_set(struct zt_server *server) {
	float w = server->width, h = server->height;
	float d = (h / 2.0f) / tanf(FOV_DEG * (float)M_PI / 360.0f);
	server->eye = d;
	float *m = server->projection;
	memset(m, 0, 16 * sizeof(float));
	m[0] = 2.0f / w;
	m[5] = 2.0f / h;
	m[10] = 1.0f / (4.0f * d);	/* depth is not tested; keep it inside the clip volume */
	m[12] = -1.0f;
	m[13] = -1.0f;
	m[11] = -1.0f / d;		/* w = 1 - z/d: nearer is bigger */
	m[15] = 1.0f;
	/* clip x and y are already centred on the screen (the -1 offsets), so the
	 * divide by w shrinks things toward the centre without further terms */
}

bool gl_begin(struct zt_server *server) {
	if (!server->egl_context) {
		return false;	/* rendering to files: there is no GL */
	}
	return eglMakeCurrent(server->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE,
		server->egl_context);
}

void gl_end(struct zt_server *server) {
	eglMakeCurrent(server->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

static GLuint gl_link(const char *vertex, const char *fragment);

static GLuint gl_program(const char *fragment_head, const char *sampler) {
	static const char *vertex =
		"attribute vec2 pos;\n"
		"uniform mat4 mvp;\n"
		"uniform vec2 uv_scale;\n"
		"uniform vec2 uv_off;\n"
		/* (quad_aa: this much larger each side, in the quad's own units;
		 * 0, as it always was, changes nothing by a bit) */
		"uniform vec2 aa_grow;\n"
		"varying vec2 uv;\n"
		"varying vec2 lp;\n"
		"void main() {\n"
		"	vec2 p = pos * (1.0 + 2.0 * aa_grow) - aa_grow;\n"
		"	lp = p;\n"
		"	uv = uv_off + clamp(p, 0.0, 1.0) * uv_scale;\n"
		"	gl_Position = mvp * vec4(p, 0.0, 1.0);\n"
		"}\n";
	char fragment[4096];
	snprintf(fragment, sizeof(fragment),
		"%s"
		"#extension GL_OES_standard_derivatives : enable\n"
		"precision mediump float;\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"#define HP highp\n"
		"#else\n"
		"#define HP mediump\n"
		"#endif\n"
		"varying vec2 uv;\n"
		"uniform %s tex;\n"
		"uniform float alpha;\n"
		"uniform float swap_rb;\n"
		"uniform float opaque;\n"
		"uniform vec3 tint;\n"
		/* the DotMatrix style's arrival: below 1 the picture shows only
		 * through some of a lattice of round dots, `dpitch` pixels apart,
		 * more of them as it grows, and then the dots swell into it */
		"uniform float reveal;\n"
		"uniform float dpitch;\n"
		/* quad_aa: the coverage of the quad's own edge, from how far in a
		 * pixel is (lp: 0..1 across the quad, beyond it in the growth),
		 * by the screen's derivatives where there are any, else by the
		 * quad's size in pixels (aa_px); ramp: the reflections' fade */
		"uniform float aa;\n"
		"uniform vec2 aa_px;\n"
		"uniform vec2 ramp;\n"
		/* key: the call screen's background colour, keyed out (key.a on) so
		 * the frosted backdrop under it shows; a soft edge of a few levels */
		"uniform vec4 key;\n"
		"varying HP vec2 lp;\n"
		"void main() {\n"
		"	vec4 c = texture2D(tex, uv);\n"
		"	if (swap_rb > 0.5) c = c.bgra;\n"
		"	if (opaque > 0.5) c.a = 1.0;\n"
		"	if (key.a > 0.5) {\n"
		"		vec3 kd = abs(c.rgb - key.rgb);\n"
		"		c *= smoothstep(0.006, 0.02, max(kd.r, max(kd.g, kd.b)));\n"
		"	}\n"
		"	c.rgb *= tint;\n"
		"	if (reveal < 0.999) {\n"
		"		HP vec2 q = gl_FragCoord.xy / dpitch;\n"
		"		HP vec2 cell = floor(q);\n"
		"		HP float h = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453);\n"
		"		float r = 0.36 + max(0.0, reveal - 0.7) * 1.5;\n"
		"		float m = step(h, reveal / 0.7) * (1.0 - smoothstep(r - 0.08, r, length(fract(q) - 0.5)));\n"
		"		c *= m;\n"
		"	}\n"
		"	float k = alpha;\n"
		"	if (aa > 0.5) {\n"
		"#ifdef GL_OES_standard_derivatives\n"
		"		HP vec2 d = min(lp, 1.0 - lp) / max(fwidth(lp), vec2(0.00001));\n"
		"#else\n"
		"		HP vec2 d = min(lp, 1.0 - lp) * aa_px;\n"
		"#endif\n"
		"		vec2 cv = clamp(d + 0.5, 0.0, 1.0);\n"
		"		k *= cv.x * cv.y;\n"
		"	}\n"
		"	k *= clamp(ramp.x + ramp.y * lp.y, 0.0, 1.0);\n"
		"	gl_FragColor = c * k;\n"	/* premultiplied throughout */
		"}\n", fragment_head, sampler);
	return gl_link(vertex, fragment);
}

/* quad_batch: the shader quad() draws with, for many quads in one draw. What
 * is per quad there (the mvp, the alpha, opaque, the edge's smoothing, the
 * texture) comes per vertex: positions already through the mvp on the CPU,
 * the texture as an index into QB_UNITS samplers bound at once. The rest
 * (tint, swap_rb, reveal, ramp, key) stays uniform; a change flushes. */
#define QB_UNITS	8
static GLuint gl_program_batch(void) {
	static const char *vertex =
		"attribute vec4 pos;\n"
		"attribute vec2 a_lp;\n"
		"attribute vec2 a_uv;\n"
		"attribute vec4 a_k;\n"	/* alpha, unit, opaque, aa */
		"attribute vec2 a_px;\n"
		"varying vec2 uv;\n"
		"varying vec2 lp;\n"
		"varying vec4 k4;\n"
		"varying vec2 px;\n"
		"void main() {\n"
		"	lp = a_lp; uv = a_uv; k4 = a_k; px = a_px;\n"
		"	gl_Position = pos;\n"
		"}\n";
	static const char *fragment =
		"#extension GL_OES_standard_derivatives : enable\n"
		"precision mediump float;\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"#define HP highp\n"
		"#else\n"
		"#define HP mediump\n"
		"#endif\n"
		"varying vec2 uv;\n"
		"varying vec4 k4;\n"
		"varying vec2 px;\n"
		"uniform sampler2D t0, t1, t2, t3, t4, t5, t6, t7;\n"
		"uniform float swap_rb;\n"
		"uniform vec3 tint;\n"
		"uniform float reveal;\n"
		"uniform float dpitch;\n"
		"uniform vec2 ramp;\n"
		"uniform vec4 key;\n"
		"varying HP vec2 lp;\n"
		"void main() {\n"
		"	vec4 c;\n"
		"	float s = k4.y;\n"
		"	if (s < 0.5) c = texture2D(t0, uv);\n"
		"	else if (s < 1.5) c = texture2D(t1, uv);\n"
		"	else if (s < 2.5) c = texture2D(t2, uv);\n"
		"	else if (s < 3.5) c = texture2D(t3, uv);\n"
		"	else if (s < 4.5) c = texture2D(t4, uv);\n"
		"	else if (s < 5.5) c = texture2D(t5, uv);\n"
		"	else if (s < 6.5) c = texture2D(t6, uv);\n"
		"	else c = texture2D(t7, uv);\n"
		"	if (swap_rb > 0.5) c = c.bgra;\n"
		"	if (k4.z > 0.5) c.a = 1.0;\n"
		"	if (key.a > 0.5) {\n"
		"		vec3 kd = abs(c.rgb - key.rgb);\n"
		"		c *= smoothstep(0.006, 0.02, max(kd.r, max(kd.g, kd.b)));\n"
		"	}\n"
		"	c.rgb *= tint;\n"
		"	if (reveal < 0.999) {\n"
		"		HP vec2 q = gl_FragCoord.xy / dpitch;\n"
		"		HP vec2 cell = floor(q);\n"
		"		HP float h = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453);\n"
		"		float r = 0.36 + max(0.0, reveal - 0.7) * 1.5;\n"
		"		float m = step(h, reveal / 0.7) * (1.0 - smoothstep(r - 0.08, r, length(fract(q) - 0.5)));\n"
		"		c *= m;\n"
		"	}\n"
		"	float k = k4.x;\n"
		"	if (k4.w > 0.5) {\n"
		"#ifdef GL_OES_standard_derivatives\n"
		"		HP vec2 d = min(lp, 1.0 - lp) / max(fwidth(lp), vec2(0.00001));\n"
		"#else\n"
		"		HP vec2 d = min(lp, 1.0 - lp) * px;\n"
		"#endif\n"
		"		vec2 cv = clamp(d + 0.5, 0.0, 1.0);\n"
		"		k *= cv.x * cv.y;\n"
		"	}\n"
		"	k *= clamp(ramp.x + ramp.y * lp.y, 0.0, 1.0);\n"
		"	gl_FragColor = c * k;\n"
		"}\n";
	return gl_link(vertex, fragment);
}

/* A program from its two shaders, the position attribute at 0; 0 if either
 * does not compile or they do not link. */
static GLuint gl_link(const char *vertex, const char *fragment) {
	const char *sources[2] = { vertex, fragment };
	GLenum types[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
	GLuint program = glCreateProgram();
	for (int i = 0; i < 2; i++) {
		GLuint shader = glCreateShader(types[i]);
		glShaderSource(shader, 1, &sources[i], NULL);
		glCompileShader(shader);
		GLint ok = 0;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
		if (!ok) {
			char log[512];
			glGetShaderInfoLog(shader, sizeof(log), NULL, log);
			wlr_log(WLR_ERROR, "shader: %s", log);
			glDeleteProgram(program);
			return 0;
		}
		glAttachShader(program, shader);
		glDeleteShader(shader);
	}
	glBindAttribLocation(program, 0, "pos");
	glLinkProgram(program);
	GLint ok = 0;
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	if (!ok) {
		wlr_log(WLR_ERROR, "shader program did not link");
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

/* The frosted bars: how far inside each bar's inner edge the blur reads, in
 * points, how wide its taps are spaced (in quarter-size pixels), how much of
 * the background is mixed into what shows through (at the screen's edge;
 * less toward the inner edge, with the blur), and how strong the grain is
 * where something other than the background is under it. */
/* landscape: Start's tiles lie under the bars along their whole length (the
 * bars are the short edges), so more of the background, for the glyphs */

/* The shaders and the grain of the frosted bars. Without them the bars over
 * Start and the list get the plain veil (veil_bake), and without that they
 * are opaque, as they always were. The context must be current. */
static void frost_init(struct zt_server *server) {
	/* a quad over the whole buffer drawn into; uv from the source's corner */
	static const char *pass_vertex =
		"attribute vec2 pos;\n"
		"uniform vec2 uv_scale;\n"
		"varying vec2 uv;\n"
		"void main() {\n"
		"	uv = pos * uv_scale;\n"
		"	gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);\n"
		"}\n";
	/* to a quarter each way: four filtered taps on the corners between
	 * texels average the 4x4 block under each pixel, so nothing shimmers
	 * as the tiles move under it */
	static const char *down_fragment =
		"precision mediump float;\n"
		"varying vec2 uv;\n"
		"uniform sampler2D tex;\n"
		"uniform vec2 texel;\n"
		"void main() {\n"
		"	gl_FragColor = 0.25 * (texture2D(tex, uv - texel) + texture2D(tex, uv + texel) +\n"
		"		texture2D(tex, uv + vec2(texel.x, -texel.y)) + texture2D(tex, uv + vec2(-texel.x, texel.y)));\n"
		"}\n";
	/* one direction of a 9-tap Gaussian, in five filtered taps */
	static const char *blur_fragment =
		"precision mediump float;\n"
		"varying vec2 uv;\n"
		"uniform sampler2D tex;\n"
		"uniform vec2 dir;\n"
		"void main() {\n"
		"	vec4 c = texture2D(tex, uv) * 0.2270270;\n"
		"	c += (texture2D(tex, uv + dir * 1.3846154) + texture2D(tex, uv - dir * 1.3846154)) * 0.3162162;\n"
		"	c += (texture2D(tex, uv + dir * 3.2307692) + texture2D(tex, uv - dir * 3.2307692)) * 0.0702703;\n"
		"	gl_FragColor = c;\n"
		"}\n";
	/* the bar: the blur over what is under it, full at the screen's edge and
	 * none at the bar's inner edge (t 0 to 1), a little of the background
	 * mixed in, and grain where the blur is not the background itself, so a
	 * bar with nothing under it is the plain background. Premultiplied. */
	static const char *frost_vertex =
		"attribute vec2 pos;\n"
		"uniform mat4 mvp;\n"
		"uniform vec4 uv_rect;\n"
		"uniform float flip;\n"
		"varying vec2 uv;\n"
		"varying float t;\n"
		"void main() {\n"
		"	uv = uv_rect.xy + pos * uv_rect.zw;\n"
		"	t = flip > 0.5 ? 1.0 - pos.y : pos.y;\n"
		"	gl_Position = mvp * vec4(pos, 0.0, 1.0);\n"
		"}\n";
	static const char *frost_fragment =
		"precision mediump float;\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"#define HP highp\n"
		"#else\n"
		"#define HP mediump\n"
		"#endif\n"
		"varying vec2 uv;\n"
		"varying float t;\n"
		"uniform sampler2D tex;\n"
		"uniform sampler2D grain;\n"
		"uniform vec3 bg;\n"
		"uniform float veil;\n"
		"uniform float grain_amt;\n"
		"uniform float grain_px;\n"
		"uniform float alpha;\n"
		"void main() {\n"
		"	float r = 1.0 - smoothstep(0.1, 1.0, t);\n"
		"	vec3 b = texture2D(tex, uv).rgb;\n"
		"	vec3 c = mix(b, bg, veil);\n"
		"	vec3 d = abs(b - bg);\n"
		"	HP vec2 g = gl_FragCoord.xy / (64.0 * grain_px);\n"
		"	float n = texture2D(grain, g).r - 0.5;\n"
		"	c += n * grain_amt * min(1.0, (d.r + d.g + d.b) * 2.0);\n"
		"	gl_FragColor = vec4(clamp(c, 0.0, 1.0) * r, r) * alpha;\n"
		"}\n";
	server->prog_down = gl_link(pass_vertex, down_fragment);
	server->prog_blur = gl_link(pass_vertex, blur_fragment);
	server->prog_frost = gl_link(frost_vertex, frost_fragment);
	/* The bars' blur in one pass: both strips drawn again at half size into
	 * one atlas, then each blurred into its quarter-size texture by the
	 * same 9-tap Gaussian both ways at once (5 x 5 filtered taps; on a
	 * 360 x 50 texture that is nothing). Three passes in all, where the
	 * copy, the down pass and the two blurs of each strip were eight, each
	 * a job of its own the CPU had to make and send: 2-7 ms a frame through
	 * a turn (2026-11-21). */
	static const char *blur2d_vertex =
		"attribute vec2 pos;\n"
		"uniform vec4 uv_rect;\n"
		"varying vec2 uv;\n"
		"void main() {\n"
		"	uv = uv_rect.xy + pos * uv_rect.zw;\n"
		"	gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);\n"
		"}\n";
	static const char *blur2d_fragment =
		"precision mediump float;\n"
		"varying vec2 uv;\n"
		"uniform sampler2D tex;\n"
		"uniform vec2 dir;\n"	/* one tap unit, each way */
		"uniform vec4 clampr;\n"	/* the strip's own part of the atlas */
		"vec4 at(vec2 o) { return texture2D(tex, clamp(uv + o * dir, clampr.xy, clampr.zw)); }\n"
		"void main() {\n"
		"	float o[5]; float w[5];\n"
		"	o[0] = -3.2307692; o[1] = -1.3846154; o[2] = 0.0; o[3] = 1.3846154; o[4] = 3.2307692;\n"
		"	w[0] = 0.0702703; w[1] = 0.3162162; w[2] = 0.2270270; w[3] = 0.3162162; w[4] = 0.0702703;\n"
		"	vec4 c = vec4(0.0);\n"
		"	for (int i = 0; i < 5; i++) {\n"
		"		for (int j = 0; j < 5; j++) {\n"
		"			c += at(vec2(o[i], o[j])) * (w[i] * w[j]);\n"
		"		}\n"
		"	}\n"
		"	gl_FragColor = c;\n"
		"}\n";
	server->prog_blur2d = gl_link(blur2d_vertex, blur2d_fragment);
	/* the call's backdrop: the same frost over the whole screen, no fade */
	static const char *backdrop_fragment =
		"precision mediump float;\n"
		"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
		"#define HP highp\n"
		"#else\n"
		"#define HP mediump\n"
		"#endif\n"
		"varying vec2 uv;\n"
		"varying float t;\n"
		"uniform sampler2D tex;\n"
		"uniform sampler2D grain;\n"
		"uniform vec3 bg;\n"
		"uniform float veil;\n"
		"uniform float grain_amt;\n"
		"uniform float grain_px;\n"
		"uniform float alpha;\n"
		"void main() {\n"
		"	vec3 b = texture2D(tex, uv).rgb;\n"
		"	vec3 c = mix(b, bg, veil);\n"
		"	vec3 d = abs(b - bg);\n"
		"	HP vec2 g = gl_FragCoord.xy / (64.0 * grain_px);\n"
		"	float n = texture2D(grain, g).r - 0.5;\n"
		"	c += n * grain_amt * min(1.0, (d.r + d.g + d.b) * 2.0);\n"
		"	gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0) * alpha;\n"
		"}\n";
	server->prog_backdrop = gl_link(frost_vertex, backdrop_fragment);
	if (!server->prog_down || !server->prog_blur || !server->prog_frost) {
		wlr_log(WLR_ERROR, "frost: a shader did not build; the bars get the plain veil");
		server->frost_failed = true;
	}
	/* the grain: fixed noise, the same every start, tiled one texel to a point */
	static unsigned char noise[64 * 64];
	uint32_t x = 0x9e3779b9u;
	for (int i = 0; i < 64 * 64; i++) {
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		noise[i] = (unsigned char)(x >> 24);
	}
	glGenTextures(1, &server->grain_tex);
	glBindTexture(GL_TEXTURE_2D, server->grain_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 64, 64, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, noise);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glBindTexture(GL_TEXTURE_2D, 0);
}

void renderer_init(struct zt_server *server) {
	struct wlr_egl *egl = wlr_gles2_renderer_get_egl(server->renderer);
	server->egl_display = wlr_egl_get_display(egl);
	server->egl_context = wlr_egl_get_context(egl);
	if (!gl_begin(server)) {
		wlr_log(WLR_ERROR, "renderer: cannot make the EGL context current");
		return;
	}
	/* which driver draws everything: llvmpipe here would explain any stutter */
	wlr_log(WLR_INFO, "renderer: %s, %s", glGetString(GL_RENDERER), glGetString(GL_VERSION));
	server->prog_2d = gl_program("", "sampler2D");
	server->prog_batch = gl_program_batch();
	server->prog_ext = gl_program("#extension GL_OES_EGL_image_external : require\n",
		"samplerExternalOES");
	if (!server->prog_ext) {
		wlr_log(WLR_INFO, "renderer: no external-texture shader; such app buffers are skipped");
	}
	static const unsigned char white[4] = { 255, 255, 255, 255 };
	glGenTextures(1, &server->white_tex);
	glBindTexture(GL_TEXTURE_2D, server->white_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
	static const unsigned char black[4] = { 0, 0, 0, 255 };
	glGenTextures(1, &server->black_tex);
	glBindTexture(GL_TEXTURE_2D, server->black_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
	frost_init(server);
	/* The cover-flow's two small pictures, made once: a card's sleeve sheen
	 * (white, premultiplied, brightest at the top left, gone by half way
	 * down) and the reflection's fade (black, all at the top to none at the
	 * bottom). */
	{
		static unsigned char sheen[64 * 64 * 4], fade[64 * 4];
		for (int y = 0; y < 64; y++) {
			for (int x = 0; x < 64; x++) {
				float u = x / 63.0f, v = y / 63.0f;
				float k = 1.0f - (v + 0.35f * u) / 0.55f;
				k = k < 0 ? 0 : k > 1 ? 1 : k;
				unsigned char a = (unsigned char)(255.0f * k * k + 0.5f);
				unsigned char *px = &sheen[(y * 64 + x) * 4];
				px[0] = px[1] = px[2] = px[3] = a;
			}
			unsigned char *fx = &fade[y * 4];
			fx[0] = fx[1] = fx[2] = 0;
			fx[3] = (unsigned char)(255.0f * (1.0f - y / 63.0f) + 0.5f);
		}
		glGenTextures(1, &server->cf_sheen_tex);
		glBindTexture(GL_TEXTURE_2D, server->cf_sheen_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, sheen);
		glGenTextures(1, &server->cf_fade_tex);
		glBindTexture(GL_TEXTURE_2D, server->cf_fade_tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, fade);
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	gl_end(server);
}

/* Draw the unit square through `model` (which maps it to points on screen).
 * The context must be current. */
/* what each frame costs the GPU, for the animation summary in the log:
 * quads drawn, the pixels they cover (overdraw), and textures uploaded */
unsigned frame_quads, frame_uploads, anim_quads, anim_uploads;
double frame_px, frame_upload_bytes, anim_px, anim_upload_bytes;
/* one more each time any layer's pixels are uploaded: a live tile's face
 * changes without anything about its place changing (frost_note) */
unsigned layer_gen;

// moved to zt_config.h
// moved to zt_notifications.h

/* The software brightness (no backlight, or one that cannot go low enough)
 * and the colour temperature (no gamma table on these display drivers), as
 * one tint every quad's colour is multiplied by. Everything is premultiplied
 * and blended over black, so that is the same as a full-screen black layer
 * and a full-screen multiply drawn last, without the two extra screens of
 * pixels: on the J5's Adreno 306 each costs about 3 ms of a 16.7 ms frame. */
void frame_tint(struct zt_server *server) {
	float k = 1.0f - backlight_darkening(server->shade_brightness);
	float rgb[3] = { 1.0f, 1.0f, 1.0f };
	if (server->tone_k > 0 && server->tone_k < 6450) {
		tone_rgb(server->tone_k, rgb);
	}
	for (int i = 0; i < 3; i++) {
		server->tint[i] = k * rgb[i];
	}
}

/* The unit square's way to the screen through `model`: the projection, seen
 * from (vp_x, vp_y) when that is on. */
void quad_mvp(struct zt_server *server, const float model[16], float mvp[16]) {
	float framed[16];
	if (server->frame_on && !server->frame_ident) {
		/* in the view frame: turned onto the glass first (upright this is
		 * skipped, so nothing upright changes by a bit) */
		mat_mul(framed, server->frame, model);
		model = framed;
	}
	float receded[16];
	if (server->recede_on && server->recede < 0.9999f) {
		/* the action centre's recede: about the glass's middle, on the glass */
		float r[16];
		mat_identity(r);
		mat_translate(r, server->width / 2.0f, server->height / 2.0f);
		mat_scale(r, server->recede, server->recede);
		mat_translate(r, -server->width / 2.0f, -server->height / 2.0f);
		mat_mul(receded, r, model);
		model = receded;
	}
	if (server->vp_on) {
		/* seen from in front of (vp_x, vp_y) instead of the screen's middle:
		 * move that point to the middle, project, and move the result back */
		float shifted[16], t[16], q[16];
		mat_identity(t);
		t[12] = server->width / 2.0f - server->vp_x;
		t[13] = server->height / 2.0f - server->vp_y;
		mat_mul(shifted, t, model);
		mat_mul(mvp, server->projection, shifted);
		mat_identity(q);
		q[12] = 2.0f * (server->vp_x - server->width / 2.0f) / server->width;
		q[13] = 2.0f * (server->vp_y - server->height / 2.0f) / server->height;
		mat_mul(mvp, q, mvp);
	} else {
		mat_mul(mvp, server->projection, model);
	}
}

/* quad_aa: how much larger to draw the unit square through `mvp` (in its
 * own units, each way) for its edges to fade out over a pixel and a half
 * beyond where they were, from its edges' shortest lengths on the screen;
 * and those lengths, pixels a unit, for a driver without derivatives.
 * Nothing (0) for a quad reaching behind the eye. */
static void quad_aa_grow(struct zt_server *server, const float mvp[16], float grow[2], float px[2]) {
	static const float c[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
	float sx[4], sy[4], hw = server->width * server->scale / 2.0f, hh = server->height * server->scale / 2.0f;
	grow[0] = grow[1] = px[0] = px[1] = 0.0f;
	for (int i = 0; i < 4; i++) {
		float x = c[i][0], y = c[i][1];
		float w = mvp[3] * x + mvp[7] * y + mvp[15];
		if (w < 0.0001f) {
			return;
		}
		sx[i] = (mvp[0] * x + mvp[4] * y + mvp[12]) / w * hw;
		sy[i] = (mvp[1] * x + mvp[5] * y + mvp[13]) / w * hh;
	}
	float a = hypotf(sx[1] - sx[0], sy[1] - sy[0]), b = hypotf(sx[3] - sx[2], sy[3] - sy[2]);
	float e = hypotf(sx[2] - sx[0], sy[2] - sy[0]), f = hypotf(sx[3] - sx[1], sy[3] - sy[1]);
	float lx = fminf(a, b), ly = fminf(e, f);
	if (lx <= 0.5f || ly <= 0.5f) {
		return;	/* (edge-on: nothing to smooth) */
	}
	grow[0] = fminf(0.25f, 1.5f / lx);
	grow[1] = fminf(0.25f, 1.5f / ly);
	px[0] = (a + b) / 2.0f;
	px[1] = (e + f) / 2.0f;
}

/* One quad as quad() draws it, all it needs: what frost_prepare draws again
 * into the bars' strips (see there) */

/* What of the frame lies under the bars, kept as it is drawn (frost_rec_*). */
struct quad_rec frost_recs[FROST_RECS];
int n_frost_recs;
bool frost_recording, frost_rec_full;
float frost_rec_reach[2];	/* rows (GL, pixels from the top) each strip reaches to */
int frost_rec_height;		/* the output's height, pixels */
GLfloat frost_rec_clear[4];	/* the frame's clear colour */

void quad_emit(struct zt_server *server, const struct quad_rec *r) {
	static const GLfloat corners[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	GLuint program = r->target == GL_TEXTURE_2D ? server->prog_2d : server->prog_ext;
	glUseProgram(program);
	/* The uniforms' places, looked up once per program: by name every quad,
	 * 17 lookups each, was most of the CPU's time drawing Start (66 quads,
	 * 9 ms a frame at 1.5 GHz in a swipe, 2026-11-21) */
	static struct quad_locs {
		GLuint program;
		GLint mvp, tex, uv_scale, uv_off, alpha, swap_rb, opaque, tint, reveal, dpitch,
			aa_grow, aa, aa_px, ramp, key;
	} locs[2];
	struct quad_locs *L = &locs[r->target == GL_TEXTURE_2D ? 0 : 1];
	bool vals_reset = false;
	if (L->program != program) {
		L->program = program;
		L->mvp = glGetUniformLocation(program, "mvp");
		L->tex = glGetUniformLocation(program, "tex");
		L->uv_scale = glGetUniformLocation(program, "uv_scale");
		L->uv_off = glGetUniformLocation(program, "uv_off");
		L->alpha = glGetUniformLocation(program, "alpha");
		L->swap_rb = glGetUniformLocation(program, "swap_rb");
		L->opaque = glGetUniformLocation(program, "opaque");
		L->tint = glGetUniformLocation(program, "tint");
		L->reveal = glGetUniformLocation(program, "reveal");
		L->dpitch = glGetUniformLocation(program, "dpitch");
		L->aa_grow = glGetUniformLocation(program, "aa_grow");
		L->aa = glGetUniformLocation(program, "aa");
		L->aa_px = glGetUniformLocation(program, "aa_px");
		L->ramp = glGetUniformLocation(program, "ramp");
		L->key = glGetUniformLocation(program, "key");
		vals_reset = true;
	}
	/* and set only when they change: most stay the same from one quad to
	 * the next (the tint, the flags, the key), and each set is work for the
	 * driver at the draw (only quad_emit sets these programs' uniforms) */
	struct quad_vals {
		float uv_scale[2], uv_off[2], alpha, swap_rb, opaque, tint[3], reveal, dpitch,
			grow[2], aa, px[2], ramp[2], key[4];
		bool set;
	};
	static struct quad_vals vals[2];
	struct quad_vals *V = &vals[r->target == GL_TEXTURE_2D ? 0 : 1];
	if (vals_reset) {
		V->set = false;
	}
	struct quad_vals n = {
		.uv_scale = { r->u_max, r->v_max }, .uv_off = { r->uv_off[0], r->uv_off[1] },
		.alpha = r->alpha, .swap_rb = r->swap_rb ? 1.0f : 0.0f, .opaque = r->opaque ? 1.0f : 0.0f,
		.tint = { r->tint[0], r->tint[1], r->tint[2] }, .reveal = r->reveal, .dpitch = r->dpitch,
		.grow = { r->grow[0], r->grow[1] }, .aa = r->grow[0] > 0.0f && r->grow[1] > 0.0f ? 1.0f : 0.0f,
		.px = { r->px[0], r->px[1] }, .ramp = { r->ramp[0], r->ramp[1] },
		.key = { r->key[0], r->key[1], r->key[2], r->key[3] }, .set = true,
	};
	bool all = !V->set || V->set != n.set;
#define QV_CHANGED(f) (all || memcmp(&V->f, &n.f, sizeof(n.f)) != 0)
	glUniformMatrix4fv(L->mvp, 1, GL_FALSE, r->mvp);
	if (all) glUniform1i(L->tex, 0);
	if (QV_CHANGED(uv_scale)) glUniform2f(L->uv_scale, n.uv_scale[0], n.uv_scale[1]);
	if (QV_CHANGED(uv_off)) glUniform2f(L->uv_off, n.uv_off[0], n.uv_off[1]);
	if (QV_CHANGED(alpha)) glUniform1f(L->alpha, n.alpha);
	if (QV_CHANGED(swap_rb)) glUniform1f(L->swap_rb, n.swap_rb);
	if (QV_CHANGED(opaque)) glUniform1f(L->opaque, n.opaque);
	if (QV_CHANGED(tint)) glUniform3f(L->tint, n.tint[0], n.tint[1], n.tint[2]);
	if (QV_CHANGED(reveal)) glUniform1f(L->reveal, n.reveal);
	if (QV_CHANGED(dpitch)) glUniform1f(L->dpitch, n.dpitch);
	if (QV_CHANGED(grow)) glUniform2f(L->aa_grow, n.grow[0], n.grow[1]);
	if (QV_CHANGED(aa)) glUniform1f(L->aa, n.aa);
	if (QV_CHANGED(px)) glUniform2f(L->aa_px, n.px[0], n.px[1]);
	if (QV_CHANGED(ramp)) glUniform2f(L->ramp, n.ramp[0], n.ramp[1]);
	if (QV_CHANGED(key)) glUniform4f(L->key, n.key[0], n.key[1], n.key[2], n.key[3]);
#undef QV_CHANGED
	*V = n;
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(r->target, r->tex);
	/* App textures arrive with GL's default filter, which wants mipmaps that
	 * do not exist and so samples as black: wlroots sets the filter on every
	 * draw, and so must we. (quad_mip: ours, made with them) */
	glTexParameteri(r->target, GL_TEXTURE_MIN_FILTER,
		r->mip && r->target == GL_TEXTURE_2D ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
	glTexParameteri(r->target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(r->target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(r->target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	/* the unit square from a buffer made once: from client memory the
	 * driver copied it out again for every quad */
	static GLuint corners_vbo;
	if (!corners_vbo) {
		glGenBuffers(1, &corners_vbo);
		glBindBuffer(GL_ARRAY_BUFFER, corners_vbo);
		glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
	}
	glBindBuffer(GL_ARRAY_BUFFER, corners_vbo);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindTexture(r->target, 0);
}

/* Kept for the bars' strips if any of it lies where their blur reads. */
static void frost_rec_note(const struct quad_rec *r) {
	float y0 = 1e9f, y1 = -1e9f;
	for (int c = 0; c < 4; c++) {
		float u = (float)(c & 1), v = (float)(c >> 1);
		float cy = r->mvp[1] * u + r->mvp[5] * v + r->mvp[13];
		float cw = r->mvp[3] * u + r->mvp[7] * v + r->mvp[15];
		if (cw < 1e-4f) {
			y0 = -1e9f;
			y1 = 1e9f;
			break;
		}
		float sy = (cy / cw + 1.0f) * frost_rec_height / 2.0f;
		y0 = fminf(y0, sy);
		y1 = fmaxf(y1, sy);
	}
	if (y0 >= frost_rec_reach[0] && y1 <= frost_rec_height - frost_rec_reach[1]) {
		return;	/* between the strips */
	}
	if (n_frost_recs >= FROST_RECS) {
		frost_rec_full = true;
		return;
	}
	struct quad_rec *k = &frost_recs[n_frost_recs++];
	*k = *r;
	k->scissor = glIsEnabled(GL_SCISSOR_TEST);
	if (k->scissor) {
		glGetIntegerv(GL_SCISSOR_BOX, k->box);
	}
}

/* ---- quad_batch: Start's quads (each tile's photo window and its face) in
 * one draw, or a few, instead of two each. Per quad, quad_emit cost ~0.1 ms
 * of CPU in the driver at the swipe's clocks and a job of its own on the
 * GPU: 44-66 of them a Start frame were most of its 7-12 ms CPU (2026-11-21).
 * The tiles keep their own textures (frost, the launch flip and the sweep
 * read them); up to QB_UNITS are bound at once and each vertex says which.
 * An atlas of all the faces would make the same one draw but hold a second
 * copy of every face (~40 MB at 2-3 px a point). */
#define QB_QUADS	256
#define QB_FLOATS	14	/* pos 4, lp 2, uv 2, k 4 (alpha unit opaque aa), px 2 */
static struct {
	bool on;
	int n;			/* quads in it */
	GLuint tex[QB_UNITS];
	int n_tex;
	float tint[3], swap_rb, reveal, dpitch, ramp[2], key[4];
	float v[QB_QUADS * 6 * QB_FLOATS];
} qb;

static void quad_batch_flush(struct zt_server *server) {
	if (qb.n == 0) {
		qb.n_tex = 0;
		return;
	}
	GLuint program = server->prog_batch;
	glUseProgram(program);
	static GLuint prog_seen, vbo;
	static GLint l_lp, l_uv, l_k, l_px, u_swap, u_tint, u_reveal, u_dpitch, u_ramp, u_key;
	if (prog_seen != program) {
		prog_seen = program;
		l_lp = glGetAttribLocation(program, "a_lp");
		l_uv = glGetAttribLocation(program, "a_uv");
		l_k = glGetAttribLocation(program, "a_k");
		l_px = glGetAttribLocation(program, "a_px");
		u_swap = glGetUniformLocation(program, "swap_rb");
		u_tint = glGetUniformLocation(program, "tint");
		u_reveal = glGetUniformLocation(program, "reveal");
		u_dpitch = glGetUniformLocation(program, "dpitch");
		u_ramp = glGetUniformLocation(program, "ramp");
		u_key = glGetUniformLocation(program, "key");
		for (int i = 0; i < QB_UNITS; i++) {
			char name[4] = { 't', (char)('0' + i), 0 };
			glUniform1i(glGetUniformLocation(program, name), i);
		}
		glGenBuffers(1, &vbo);
	}
	glUniform1f(u_swap, qb.swap_rb);
	glUniform3f(u_tint, qb.tint[0], qb.tint[1], qb.tint[2]);
	glUniform1f(u_reveal, qb.reveal);
	glUniform1f(u_dpitch, qb.dpitch);
	glUniform2f(u_ramp, qb.ramp[0], qb.ramp[1]);
	glUniform4f(u_key, qb.key[0], qb.key[1], qb.key[2], qb.key[3]);
	for (int i = 0; i < QB_UNITS; i++) {
		/* (an unused unit gets the first texture: a sampler with nothing
		 * bound is still sampled by some drivers) */
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, qb.tex[i < qb.n_tex ? i : 0]);
		if (i < qb.n_tex) {
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
	}
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(qb.n * 6 * QB_FLOATS * sizeof(float)), qb.v, GL_STREAM_DRAW);
	GLsizei stride = QB_FLOATS * sizeof(float);
	GLint locs[5] = { 0, l_lp, l_uv, l_k, l_px }, sizes[5] = { 4, 2, 2, 4, 2 }, off = 0;
	for (int i = 0; i < 5; i++) {
		if (locs[i] >= 0) {
			glEnableVertexAttribArray((GLuint)locs[i]);
			glVertexAttribPointer((GLuint)locs[i], sizes[i], GL_FLOAT, GL_FALSE, stride,
				(const void *)(uintptr_t)(off * sizeof(float)));
		}
		off += sizes[i];
	}
	glDrawArrays(GL_TRIANGLES, 0, qb.n * 6);
	for (int i = 0; i < 5; i++) {
		if (locs[i] >= 0) glDisableVertexAttribArray((GLuint)locs[i]);
	}
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	for (int i = QB_UNITS - 1; i >= 0; i--) {
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	qb.n = 0;
	qb.n_tex = 0;
}

void quad_batch_begin(struct zt_server *server) {
	qb.on = server->prog_batch != 0 && !getenv("ZTMETRO_NO_BATCH");
	qb.n = qb.n_tex = 0;
}

void quad_batch_end(struct zt_server *server) {
	quad_batch_flush(server);
	qb.on = false;
}

/* r into the batch; false if it cannot go there (then drawn alone) */
static bool quad_batch_add(struct zt_server *server, const struct quad_rec *r) {
	if (!qb.on || r->target != GL_TEXTURE_2D || r->mip) {
		return false;
	}
	float sw = r->swap_rb ? 1.0f : 0.0f;
	bool same = qb.n > 0 && qb.swap_rb == sw && qb.reveal == r->reveal && qb.dpitch == r->dpitch &&
		!memcmp(qb.tint, r->tint, sizeof(qb.tint)) && !memcmp(qb.ramp, r->ramp, sizeof(qb.ramp)) &&
		!memcmp(qb.key, r->key, sizeof(qb.key));
	if (qb.n > 0 && !same) {
		quad_batch_flush(server);
	}
	int unit = -1;
	for (int i = 0; i < qb.n_tex; i++) {
		if (qb.tex[i] == r->tex) unit = i;
	}
	if (unit < 0 && qb.n_tex == QB_UNITS) {
		quad_batch_flush(server);
	}
	if (qb.n == QB_QUADS) {
		quad_batch_flush(server);
		unit = -1;
	}
	if (unit < 0) {
		for (int i = 0; i < qb.n_tex; i++) {
			if (qb.tex[i] == r->tex) unit = i;
		}
	}
	if (unit < 0) {
		unit = qb.n_tex;
		qb.tex[qb.n_tex++] = r->tex;
	}
	if (qb.n == 0) {
		qb.swap_rb = sw;
		qb.reveal = r->reveal;
		qb.dpitch = r->dpitch;
		memcpy(qb.tint, r->tint, sizeof(qb.tint));
		memcpy(qb.ramp, r->ramp, sizeof(qb.ramp));
		memcpy(qb.key, r->key, sizeof(qb.key));
	}
	/* the vertex shader of gl_program, on the CPU, for each corner */
	static const int order[6] = { 0, 1, 2, 2, 1, 3 };
	float aa = r->grow[0] > 0.0f && r->grow[1] > 0.0f ? 1.0f : 0.0f;
	float *o = &qb.v[qb.n * 6 * QB_FLOATS];
	for (int k = 0; k < 6; k++) {
		int c = order[k];
		float px = (float)(c & 1), py = (float)(c >> 1);
		px = px * (1.0f + 2.0f * r->grow[0]) - r->grow[0];
		py = py * (1.0f + 2.0f * r->grow[1]) - r->grow[1];
		const float *m = r->mvp;
		o[0] = m[0] * px + m[4] * py + m[12];
		o[1] = m[1] * px + m[5] * py + m[13];
		o[2] = m[2] * px + m[6] * py + m[14];
		o[3] = m[3] * px + m[7] * py + m[15];
		o[4] = px;
		o[5] = py;
		o[6] = r->uv_off[0] + fminf(fmaxf(px, 0.0f), 1.0f) * r->u_max;
		o[7] = r->uv_off[1] + fminf(fmaxf(py, 0.0f), 1.0f) * r->v_max;
		o[8] = r->alpha;
		o[9] = (float)unit;
		o[10] = r->opaque ? 1.0f : 0.0f;
		o[11] = aa;
		o[12] = r->px[0];
		o[13] = r->px[1];
		o += QB_FLOATS;
	}
	qb.n++;
	return true;
}

void quad(struct zt_server *server, GLenum target, GLuint tex, const float model[16],
		float alpha, bool swap_rb, bool opaque, float u_max, float v_max) {
	GLuint program = target == GL_TEXTURE_2D ? server->prog_2d : server->prog_ext;
	alpha *= server->alpha_mul;	/* (1, but for Start under a launch flip) */
	if (!program || !tex || alpha <= 0.003f) {
		return;
	}
	frame_quads++;
	frame_px += fabs((double)model[0] * model[5] - (double)model[1] * model[4]) *
		server->scale * server->scale;
	struct quad_rec r = {
		.target = target, .tex = tex, .alpha = alpha, .u_max = u_max, .v_max = v_max,
		.uv_off = { server->uv_off[0], server->uv_off[1] },
		.tint = { server->tint[0], server->tint[1], server->tint[2] },
		.reveal = server->quad_reveal, .dpitch = server->quad_dpitch > 0 ? server->quad_dpitch : 1,
		.ramp = { server->ramp_on ? server->quad_ramp[0] : 1.0f, server->ramp_on ? server->quad_ramp[1] : 0.0f },
		.key = { server->quad_key[0], server->quad_key[1], server->quad_key[2], server->quad_key[3] },
		.swap_rb = swap_rb, .opaque = opaque, .mip = server->quad_mip,
	};
	quad_mvp(server, model, r.mvp);
	if (server->quad_aa) {
		quad_aa_grow(server, r.mvp, r.grow, r.px);
	}
	if (frost_recording) {
		frost_rec_note(&r);
	}
	if (!quad_batch_add(server, &r)) {
		quad_batch_flush(server);	/* (what was batched before it goes first) */
		quad_emit(server, &r);
	}
}

