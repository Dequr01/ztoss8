// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Raw Bayer camera backend with zero-copy /dev/zrn-cam support and generic
 * Linux Media Controller + V4L2 CSIS/Subdev auto-discovery for mainline devices.
 * Reads optional per-device overrides ([camera.rear] / [camera.front]) from
 * /vendor/ztos/manifest.toml (black_level, rotation, width, height, device,
 * sensor, lens).
 * Included by ztcamera.c, inside its GL frame.
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <ctype.h>
#include <linux/media.h>
#include <linux/v4l2-subdev.h>

#define RAW_DEV		"/dev/zrn-cam"
#define RAW_MANIFEST	"/vendor/ztos/manifest.toml"
#define RAW_BUFS	4
#define RAW_FULL_AREA	(4032u * 2 * 3024)
#define RAW_POOL	(2 * (size_t)RAW_FULL_AREA)
#define RAW_BLACK_DEF	64
#define RAW_WHITE	1023
#define AE_TARGET	170.0		/* mean green above black, of 959: about 0.18 linear, mid grey */
#define AE_EVERY	4		/* frames: the sensor takes a new exposure two frames later */
#define AF_SETTLE	3		/* frames at a lens position before it is scored */
#define AF_STEP		40
#define AF_FINE		12
#define RAW_DMABUF	_IO('Z', 1)
#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

struct zrn_cam_frame {
	uint32_t seq, index, w, h, stride, bayer, errors, stopped, area;
};

enum raw_cam { RAW_REAR, RAW_FRONT, RAW_IR, RAW_N };
enum af_state { AF_IDLE, AF_WAIT_AE, AF_SWEEP, AF_REFINE, AF_HOLD };
enum raw_bayer { BAYER_GBRG = 0, BAYER_GRBG = 1, BAYER_RGGB = 2, BAYER_BGGR = 3 };
enum raw_pack { PACK_U16 = 0, PACK_MIPI10 = 1, PACK_U8 = 2 };

struct v4l2_cam_desc {
	bool found;
	char video[128], sensor[128], lens[128];
	uint32_t w, h, pixfmt;
	enum raw_bayer bayer;
	enum raw_pack pack;
	int rotation;		/* 0, 90, 180, 270 clockwise from upright */
	int black_level;	/* 0..255 in 10-bit units */
	int exp_min, exp_max, exp_def;
	int gain_min, gain_max, gain_def;
	int af_min, af_max;
};

static struct {
	int fd, dmabuf;
	void *map;
	bool v4l2;
	enum raw_pack pack;
	int sensor_fd, lens_fd, v4l2_cur;
	size_t v4l2_bpl, v4l2_len[RAW_BUFS];
	void *v4l2_buf[RAW_BUFS];
	uint16_t *unpack_buf;
	int rotation;
	int black_level;
	int exp_min, gain_min, gain_max, af_min, af_max;
	enum raw_cam cam;
	uint32_t seq, drawn;
	struct zrn_cam_frame info;
	/* the frame as the GPU reads it */
	void *img[RAW_BUFS];
	unsigned tex[RAW_BUFS];
	float unpack[4];
	bool zero_copy;
	unsigned upload_tex;
	/* what the frame becomes */
	unsigned out_tex, fbo;
	int out_w, out_h;
	int prog, u_size, u_unpack, u_first, u_gain, u_ccm, u_black, u_shade;
	int disp, d_pitch, d_step;
	/* the loops */
	float gain[3];
	float ccm[9];
	int coarse, again, coarse_max;
	bool f24;		/* the aperture: F2.4 asked for last, F1.5 otherwise */
	bool wb_set;
	int af_pos, af_best, af_wait, af_lo, af_hi;
	double af_score, af_held;
	uint32_t af_seq;
	enum af_state af;
	double af_low_since, af_asked;
	bool ae_settled;
} raw = {
	.fd = -1, .dmabuf = -1, .sensor_fd = -1, .lens_fd = -1, .v4l2_cur = -1,
	.rotation = 90, .black_level = RAW_BLACK_DEF,
	.exp_min = 4, .gain_min = 32, .gain_max = 512, .af_min = 0, .af_max = 511,
	.gain = { 1, 1, 1 }, .coarse = 8000, .again = 64,
};

static struct v4l2_cam_desc v4l2_cams[2]; /* [0]=RAW_REAR, [1]=RAW_FRONT */
static bool v4l2_discovered;

static const char *const raw_stop_why[] = { "running", "stopped", "idle", "time limit",
	"too warm", "receiver errors", "failed" };

/* Forward matrices of libexynoscamera3.so, 2L3, into linear sRGB (D50 adapted):
 * illuminant A's and D65's. The rows sum to 1, as they should. */
static const float rear_fm_a[9] = { 1.602f, -0.598f, -0.007f, -0.145f, 1.331f, -0.184f, 0.040f, -0.723f, 1.684f };
static const float rear_fm_d[9] = { 1.546f, -0.498f, -0.046f, -0.244f, 1.424f, -0.181f, 0.035f, -1.115f, 2.081f };
/* setfile_3h1.bin, at 0x18137 and repeated, over 256: which illuminant is not labelled */
static const float front_ccm[9] = { 330 / 256.f, -80 / 256.f, 6 / 256.f, -72 / 256.f, 346 / 256.f, -18 / 256.f,
	-12 / 256.f, -119 / 256.f, 387 / 256.f };

static double raw_now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static void raw_images_free(void) {
	static PFNEGLDESTROYIMAGEKHRPROC destroy;
	if (!destroy) {
		destroy = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
	}
	for (int i = 0; i < RAW_BUFS; i++) {
		if (raw.img[i] && destroy) {
			destroy(eglGetCurrentDisplay(), raw.img[i]);
		}
		raw.img[i] = NULL;
	}
}

static bool raw_resolve_devnode(uint32_t major, uint32_t minor, char *out, size_t outsz) {
	char path[96], line[256];
	snprintf(path, sizeof(path), "/sys/dev/char/%u:%u/uevent", major, minor);
	FILE *f = fopen(path, "r");
	if (!f) {
		return false;
	}
	bool ok = false;
	while (fgets(line, sizeof(line), f)) {
		if (strncmp(line, "DEVNAME=", 8) == 0) {
			line[strcspn(line, "\r\n")] = 0;
			if (snprintf(out, outsz, "/dev/%s", line + 8) < (int)outsz) {
				ok = true;
			}
			break;
		}
	}
	fclose(f);
	return ok;
}

static int raw_bayer_from_fourcc(uint32_t fcc, enum raw_bayer *bayer_out, enum raw_pack *pack_out) {
	static const struct { uint32_t fcc; enum raw_bayer bayer; enum raw_pack pack; int score; } tbl[] = {
		{ V4L2_PIX_FMT_SGRBG10,  BAYER_GRBG, PACK_U16,    30 },
		{ V4L2_PIX_FMT_SRGGB10,  BAYER_RGGB, PACK_U16,    30 },
		{ V4L2_PIX_FMT_SGBRG10,  BAYER_GBRG, PACK_U16,    30 },
		{ V4L2_PIX_FMT_SBGGR10,  BAYER_BGGR, PACK_U16,    30 },
		{ V4L2_PIX_FMT_SGRBG10P, BAYER_GRBG, PACK_MIPI10, 20 },
		{ V4L2_PIX_FMT_SRGGB10P, BAYER_RGGB, PACK_MIPI10, 20 },
		{ V4L2_PIX_FMT_SGBRG10P, BAYER_GBRG, PACK_MIPI10, 20 },
		{ V4L2_PIX_FMT_SBGGR10P, BAYER_BGGR, PACK_MIPI10, 20 },
		{ V4L2_PIX_FMT_SGRBG8,   BAYER_GRBG, PACK_U8,     10 },
		{ V4L2_PIX_FMT_SRGGB8,   BAYER_RGGB, PACK_U8,     10 },
		{ V4L2_PIX_FMT_SGBRG8,   BAYER_GBRG, PACK_U8,     10 },
		{ V4L2_PIX_FMT_SBGGR8,   BAYER_BGGR, PACK_U8,     10 },
	};
	for (unsigned i = 0; i < sizeof(tbl) / sizeof(tbl[0]); i++) {
		if (tbl[i].fcc == fcc) {
			if (bayer_out) *bayer_out = tbl[i].bayer;
			if (pack_out) *pack_out = tbl[i].pack;
			return tbl[i].score;
		}
	}
	return 0;
}

static bool raw_bayer_from_mbus(uint32_t code, enum raw_bayer *bayer_out) {
	switch (code) {
	case 0x300f: /* SRGGB10_1X10 */
	case 0x3014: /* SRGGB8_1X8 */
		*bayer_out = BAYER_RGGB; return true;
	case 0x300a: /* SGRBG10_1X10 */
	case 0x3002: /* SGRBG8_1X8 */
		*bayer_out = BAYER_GRBG; return true;
	case 0x300e: /* SGBRG10_1X10 */
	case 0x3013: /* SGBRG8_1X8 */
		*bayer_out = BAYER_GBRG; return true;
	case 0x3007: /* SBGGR10_1X10 */
	case 0x3001: /* SBGGR8_1X8 */
		*bayer_out = BAYER_BGGR; return true;
	default:
		return false;
	}
}

static bool raw_pick_pixfmt(int vfd, enum raw_bayer pref_bayer, bool have_pref,
		uint32_t *fcc_out, enum raw_bayer *bayer_out, enum raw_pack *pack_out) {
	int best_score = 0;
	for (uint32_t idx = 0; ; idx++) {
		struct v4l2_fmtdesc fm = { .index = idx, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
		if (ioctl(vfd, VIDIOC_ENUM_FMT, &fm) < 0) {
			break;
		}
		enum raw_bayer b = BAYER_GRBG;
		enum raw_pack p = PACK_U16;
		int score = raw_bayer_from_fourcc(fm.pixelformat, &b, &p);
		if (!score) {
			continue;
		}
		if (have_pref && b == pref_bayer) {
			score += 100;
		}
		if (score > best_score) {
			best_score = score;
			*fcc_out = fm.pixelformat;
			*bayer_out = b;
			*pack_out = p;
		}
	}
	return best_score > 0;
}

static void raw_load_manifest_cam(enum raw_cam cam, struct v4l2_cam_desc *d) {
	FILE *f = fopen(RAW_MANIFEST, "r");
	if (!f) {
		return;
	}
	const char *want = cam == RAW_FRONT ? "[camera.front]" : "[camera.rear]";
	char line[256];
	bool in_sec = false;
	while (fgets(line, sizeof(line), f)) {
		char *p = line;
		while (*p && isspace((unsigned char)*p)) p++;
		if (*p == '#' || !*p) continue;
		if (*p == '[') {
			in_sec = strncmp(p, want, strlen(want)) == 0 &&
				(p[strlen(want)] == 0 || isspace((unsigned char)p[strlen(want)]));
			continue;
		}
		if (!in_sec) continue;
		char *eq = strchr(p, '=');
		if (!eq) continue;
		*eq++ = 0;
		char *k = p;
		char *ke = k + strlen(k);
		while (ke > k && isspace((unsigned char)ke[-1])) *--ke = 0;
		while (*eq && isspace((unsigned char)*eq)) eq++;
		char *ve = eq + strlen(eq);
		while (ve > eq && (isspace((unsigned char)ve[-1]) || ve[-1] == '\r' || ve[-1] == '\n')) *--ve = 0;
		if (*eq == '"' && ve > eq + 1 && ve[-1] == '"') {
			eq++;
			*--ve = 0;
		}
		if (strcmp(k, "black_level") == 0) d->black_level = atoi(eq);
		else if (strcmp(k, "rotation") == 0) d->rotation = atoi(eq);
		else if (strcmp(k, "width") == 0) d->w = (uint32_t)atoi(eq);
		else if (strcmp(k, "height") == 0) d->h = (uint32_t)atoi(eq);
		else if (strcmp(k, "device") == 0 && strlen(eq) < sizeof(d->video)) snprintf(d->video, sizeof(d->video), "%s", eq);
		else if (strcmp(k, "sensor") == 0 && strlen(eq) < sizeof(d->sensor)) snprintf(d->sensor, sizeof(d->sensor), "%s", eq);
		else if (strcmp(k, "lens") == 0 && strlen(eq) < sizeof(d->lens)) snprintf(d->lens, sizeof(d->lens), "%s", eq);
	}
	fclose(f);
}

static bool raw_g_ctrl(int fd, uint32_t id, int *val_out) {
	struct v4l2_control c = { .id = id };
	if (fd < 0 || ioctl(fd, VIDIOC_G_CTRL, &c) < 0) {
		return false;
	}
	*val_out = c.value;
	return true;
}

static void raw_q_ctrl(int fd, uint32_t id, int *mn, int *mx, int *df) {
	struct v4l2_queryctrl q = { .id = id };
	if (fd < 0 || ioctl(fd, VIDIOC_QUERYCTRL, &q) < 0 || (q.flags & V4L2_CTRL_FLAG_DISABLED)) {
		return;
	}
	if (mn) *mn = q.minimum;
	if (mx) *mx = q.maximum;
	if (df) *df = q.default_value;
}

static void raw_discover_v4l2(void) {
	if (v4l2_discovered) {
		return;
	}
	v4l2_discovered = true;
	memset(v4l2_cams, 0, sizeof(v4l2_cams));

	for (int mi = 0; mi < 8; mi++) {
		char mpath[32];
		snprintf(mpath, sizeof(mpath), "/dev/media%d", mi);
		int mfd = open(mpath, O_RDONLY | O_CLOEXEC);
		if (mfd < 0) {
			continue;
		}
		struct media_v2_topology top;
		memset(&top, 0, sizeof(top));
		if (ioctl(mfd, MEDIA_IOC_G_TOPOLOGY, &top) < 0 || !top.num_entities || !top.num_interfaces) {
			close(mfd);
			continue;
		}
		struct media_v2_entity *ents = calloc(top.num_entities, sizeof(*ents));
		struct media_v2_interface *intfs = calloc(top.num_interfaces, sizeof(*intfs));
		struct media_v2_link *links = top.num_links ? calloc(top.num_links, sizeof(*links)) : NULL;
		if (!ents || !intfs || (top.num_links && !links)) {
			free(ents); free(intfs); free(links); close(mfd);
			continue;
		}
		top.ptr_entities = (uint64_t)(uintptr_t)ents;
		top.ptr_interfaces = (uint64_t)(uintptr_t)intfs;
		top.ptr_links = (uint64_t)(uintptr_t)links;
		if (ioctl(mfd, MEDIA_IOC_G_TOPOLOGY, &top) < 0) {
			free(ents); free(intfs); free(links); close(mfd);
			continue;
		}

		uint32_t sensor_ent = 0, lens_ent = 0;
		for (uint32_t i = 0; i < top.num_entities; i++) {
			if (!sensor_ent && ents[i].function == MEDIA_ENT_F_CAM_SENSOR) {
				sensor_ent = ents[i].id;
			} else if (!lens_ent && ents[i].function == MEDIA_ENT_F_LENS) {
				lens_ent = ents[i].id;
			}
		}
		if (!sensor_ent) {
			free(ents); free(intfs); free(links); close(mfd);
			continue;
		}

		char vdev[128] = "", sdev[128] = "", ldev[128] = "";
		for (uint32_t i = 0; i < top.num_interfaces; i++) {
			char dev[128];
			if (!raw_resolve_devnode(intfs[i].devnode.major, intfs[i].devnode.minor, dev, sizeof(dev))) {
				continue;
			}
			if (intfs[i].intf_type == MEDIA_INTF_T_V4L_VIDEO && !vdev[0]) {
				int vfd = open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
				if (vfd >= 0) {
					struct v4l2_capability cap;
					memset(&cap, 0, sizeof(cap));
					if (ioctl(vfd, VIDIOC_QUERYCAP, &cap) == 0) {
						uint32_t caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS)
							? cap.device_caps : cap.capabilities;
						if (caps & V4L2_CAP_VIDEO_CAPTURE) {
							snprintf(vdev, sizeof(vdev), "%s", dev);
						}
					}
					close(vfd);
				}
			} else if (intfs[i].intf_type == MEDIA_INTF_T_V4L_SUBDEV) {
				for (uint32_t li = 0; li < top.num_links; li++) {
					if ((links[li].flags & MEDIA_LNK_FL_LINK_TYPE) != MEDIA_LNK_FL_INTERFACE_LINK) {
						continue;
					}
					if (links[li].source_id != intfs[i].id) {
						continue;
					}
					if (links[li].sink_id == sensor_ent && !sdev[0]) {
						snprintf(sdev, sizeof(sdev), "%s", dev);
					} else if (lens_ent && links[li].sink_id == lens_ent && !ldev[0]) {
						snprintf(ldev, sizeof(ldev), "%s", dev);
					}
				}
			}
		}
		free(ents); free(intfs); free(links); close(mfd);

		if (!vdev[0] || !sdev[0]) {
			continue;
		}
		int vfd = open(vdev, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		int sfd = open(sdev, O_RDWR | O_CLOEXEC);
		if (vfd < 0 || sfd < 0) {
			if (vfd >= 0) close(vfd);
			if (sfd >= 0) close(sfd);
			continue;
		}

		int orient = -1;
		int slot = -1;
		if (raw_g_ctrl(sfd, V4L2_CID_CAMERA_ORIENTATION, &orient)) {
			if (orient == V4L2_CAMERA_ORIENTATION_BACK) slot = RAW_REAR;
			else if (orient == V4L2_CAMERA_ORIENTATION_FRONT) slot = RAW_FRONT;
		}
		if (slot < 0) {
			slot = !v4l2_cams[RAW_REAR].found ? RAW_REAR : (!v4l2_cams[RAW_FRONT].found ? RAW_FRONT : -1);
		}
		if (slot < 0 || v4l2_cams[slot].found) {
			close(vfd); close(sfd);
			continue;
		}

		struct v4l2_cam_desc d;
		memset(&d, 0, sizeof(d));
		d.found = true;
		snprintf(d.video, sizeof(d.video), "%s", vdev);
		snprintf(d.sensor, sizeof(d.sensor), "%s", sdev);
		snprintf(d.lens, sizeof(d.lens), "%s", ldev);
		d.rotation = slot == RAW_FRONT ? 90 : 270;
		raw_g_ctrl(sfd, V4L2_CID_CAMERA_SENSOR_ROTATION, &d.rotation);
		d.rotation = ((d.rotation % 360) + 360) % 360;
		d.black_level = RAW_BLACK_DEF;
		d.exp_min = 4; d.exp_max = 1500; d.exp_def = 1000;
		d.gain_min = 32; d.gain_max = 512; d.gain_def = 64;
		d.af_min = 0; d.af_max = 511;
		raw_q_ctrl(sfd, V4L2_CID_EXPOSURE, &d.exp_min, &d.exp_max, &d.exp_def);
		raw_q_ctrl(sfd, V4L2_CID_ANALOGUE_GAIN, &d.gain_min, &d.gain_max, &d.gain_def);
		if (ldev[0]) {
			int lfd = open(ldev, O_RDWR | O_CLOEXEC);
			if (lfd >= 0) {
				raw_q_ctrl(lfd, V4L2_CID_FOCUS_ABSOLUTE, &d.af_min, &d.af_max, NULL);
				close(lfd);
			}
		}

		enum raw_bayer pref_bayer = BAYER_GRBG;
		bool have_pref = false;
		struct v4l2_subdev_format sfmt = { .pad = 0, .which = V4L2_SUBDEV_FORMAT_ACTIVE };
		if (ioctl(sfd, VIDIOC_SUBDEV_G_FMT, &sfmt) == 0 && sfmt.format.width && sfmt.format.height) {
			d.w = sfmt.format.width;
			d.h = sfmt.format.height;
			have_pref = raw_bayer_from_mbus(sfmt.format.code, &pref_bayer);
		} else {
			struct v4l2_format gf = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
			if (ioctl(vfd, VIDIOC_G_FMT, &gf) == 0) {
				d.w = gf.fmt.pix.width;
				d.h = gf.fmt.pix.height;
			}
		}
		if (!raw_pick_pixfmt(vfd, pref_bayer, have_pref, &d.pixfmt, &d.bayer, &d.pack)) {
			close(vfd); close(sfd);
			continue;
		}
		close(vfd);
		close(sfd);

		raw_load_manifest_cam((enum raw_cam)slot, &d);
		if (d.w && d.h) {
			v4l2_cams[slot] = d;
		}
	}

	/* Apply manifest overrides; also allow manual [camera.*] definitions when media-ctl discovery yields nothing */
	for (int slot = 0; slot < 2; slot++) {
		raw_load_manifest_cam((enum raw_cam)slot, &v4l2_cams[slot]);
		if (!v4l2_cams[slot].found && v4l2_cams[slot].video[0] && v4l2_cams[slot].w && v4l2_cams[slot].h) {
			v4l2_cams[slot].found = true;
			if (!v4l2_cams[slot].pixfmt) {
				int vfd = open(v4l2_cams[slot].video, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
				if (vfd >= 0) {
					(void)raw_pick_pixfmt(vfd, BAYER_GRBG, false,
						&v4l2_cams[slot].pixfmt, &v4l2_cams[slot].bayer, &v4l2_cams[slot].pack);
					close(vfd);
				}
			}
			if (!v4l2_cams[slot].rotation) v4l2_cams[slot].rotation = (slot == RAW_FRONT) ? 90 : 270;
			if (!v4l2_cams[slot].exp_max) { v4l2_cams[slot].exp_min = 4; v4l2_cams[slot].exp_max = 1500; v4l2_cams[slot].exp_def = 1000; }
			if (!v4l2_cams[slot].gain_max) { v4l2_cams[slot].gain_min = 32; v4l2_cams[slot].gain_max = 512; }
			if (!v4l2_cams[slot].af_max) { v4l2_cams[slot].af_max = 511; }
		}
	}
}

static bool raw_available(void) {
	if (access(RAW_DEV, F_OK) == 0) {
		return true;
	}
	raw_discover_v4l2();
	return v4l2_cams[RAW_REAR].found || v4l2_cams[RAW_FRONT].found;
}

static void raw_close(void) {
	raw_images_free();
	if (raw.v4l2) {
		if (raw.fd >= 0) {
			enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
			ioctl(raw.fd, VIDIOC_STREAMOFF, &type);
		}
		for (int i = 0; i < RAW_BUFS; i++) {
			if (raw.v4l2_buf[i]) {
				munmap(raw.v4l2_buf[i], raw.v4l2_len[i]);
				raw.v4l2_buf[i] = NULL;
				raw.v4l2_len[i] = 0;
			}
		}
		free(raw.unpack_buf);
		raw.unpack_buf = NULL;
		if (raw.sensor_fd >= 0) {
			close(raw.sensor_fd);
			raw.sensor_fd = -1;
		}
		if (raw.lens_fd >= 0) {
			close(raw.lens_fd);
			raw.lens_fd = -1;
		}
		raw.v4l2_cur = -1;
		raw.v4l2_bpl = 0;
		raw.v4l2 = false;
	}
	if (raw.map) {
		munmap(raw.map, RAW_POOL);
		raw.map = NULL;
	}
	if (raw.dmabuf >= 0) {
		close(raw.dmabuf);
		raw.dmabuf = -1;
	}
	if (raw.fd >= 0) {
		close(raw.fd);	/* the driver powers the camera down */
		raw.fd = -1;
	}
}

static bool raw_say(const char *cmd) {
	return !raw.v4l2 && raw.fd >= 0 && write(raw.fd, cmd, strlen(cmd)) == (ssize_t)strlen(cmd);
}

static void raw_s_ctrl(int fd, uint32_t id, int val) {
	if (fd < 0) {
		return;
	}
	struct v4l2_control c = { .id = id, .value = val };
	ioctl(fd, VIDIOC_S_CTRL, &c);
}

static void raw_set_exposure(int c, int g) {
	if (raw.v4l2) {
		int cv = c < raw.exp_min ? raw.exp_min : c > raw.coarse_max ? raw.coarse_max : c;
		int gv = g < raw.gain_min ? raw.gain_min : g > raw.gain_max ? raw.gain_max : g;
		raw_s_ctrl(raw.sensor_fd, V4L2_CID_EXPOSURE, cv);
		raw_s_ctrl(raw.sensor_fd, V4L2_CID_ANALOGUE_GAIN, gv);
		return;
	}
	char cmd[40];
	snprintf(cmd, sizeof(cmd), "exp %d %d", c, g);
	raw_say(cmd);
}

static void raw_set_focus(int pos) {
	if (raw.v4l2) {
		int pv = pos < raw.af_min ? raw.af_min : pos > raw.af_max ? raw.af_max : pos;
		raw_s_ctrl(raw.lens_fd, V4L2_CID_FOCUS_ABSOLUTE, pv);
		return;
	}
	char cmd[24];
	snprintf(cmd, sizeof(cmd), "af %d", pos);
	raw_say(cmd);
}

static const uint8_t *raw_cur_base(void) {
	if (raw.v4l2) {
		if (raw.pack != PACK_U16 || raw.v4l2_bpl != (size_t)raw.info.w * 2) {
			return (const uint8_t *)raw.unpack_buf;
		}
		return raw.v4l2_cur >= 0 ? (const uint8_t *)raw.v4l2_buf[raw.v4l2_cur] : NULL;
	}
	return (const uint8_t *)raw.map + raw.info.index * (size_t)raw.info.area;
}

static void raw_unpack_frame(const uint8_t *src, size_t src_bpl, uint16_t *dst, int w, int h, enum raw_pack pack) {
	if (pack == PACK_U16) {
		size_t row_bytes = (size_t)w * 2;
		for (int y = 0; y < h; y++) {
			memcpy((uint8_t *)dst + (size_t)y * row_bytes, src + (size_t)y * src_bpl, row_bytes);
		}
		return;
	}
	if (pack == PACK_U8) {
		for (int y = 0; y < h; y++) {
			const uint8_t *r = src + (size_t)y * src_bpl;
			uint16_t *d = dst + (size_t)y * w;
			for (int x = 0; x < w; x++) {
				d[x] = (uint16_t)r[x] << 2;
			}
		}
		return;
	}
	for (int y = 0; y < h; y++) {
		const uint8_t *r = src + (size_t)y * src_bpl;
		uint16_t *d = dst + (size_t)y * w;
		for (int x = 0; x + 3 < w; x += 4, r += 5) {
			uint8_t lsb = r[4];
			d[x + 0] = ((uint16_t)r[0] << 2) | ((lsb >> 0) & 3);
			d[x + 1] = ((uint16_t)r[1] << 2) | ((lsb >> 2) & 3);
			d[x + 2] = ((uint16_t)r[2] << 2) | ((lsb >> 4) & 3);
			d[x + 3] = ((uint16_t)r[3] << 2) | ((lsb >> 6) & 3);
		}
	}
}

/* Focus waits for exposure: a dark frame's noise scores as sharp at any lens position. */
static void raw_focus_start(void) {
	raw.af = AF_WAIT_AE;
	raw.af_asked = raw_now();
	raw.ae_settled = false;
}

static void raw_focus_sweep(void) {
	raw.af = AF_SWEEP;
	raw.af_pos = raw.af_min;
	raw.af_best = raw.af_min;
	raw.af_score = -1;
	raw.af_wait = AF_SETTLE;
	raw.af_lo = raw.af_min;
	raw.af_hi = raw.af_max;
	raw_set_focus(raw.af_min);
}

static bool raw_v4l2_open(enum raw_cam cam) {
	if (cam != RAW_REAR && cam != RAW_FRONT) {
		return false;
	}
	raw_discover_v4l2();
	const struct v4l2_cam_desc *d = &v4l2_cams[cam];
	if (!d->found) {
		return false;
	}
	int fd = open(d->video, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "ztcamera: open %s failed: %s\n", d->video, strerror(errno));
		return false;
	}
	struct v4l2_format fmt = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
	fmt.fmt.pix.width = d->w;
	fmt.fmt.pix.height = d->h;
	fmt.fmt.pix.pixelformat = d->pixfmt;
	fmt.fmt.pix.field = V4L2_FIELD_NONE;
	if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
		fprintf(stderr, "ztcamera: %s VIDIOC_S_FMT failed: %s\n", d->video, strerror(errno));
		close(fd);
		return false;
	}
	enum raw_bayer bayer = d->bayer;
	enum raw_pack pack = d->pack;
	(void)raw_bayer_from_fourcc(fmt.fmt.pix.pixelformat, &bayer, &pack);

	struct v4l2_requestbuffers req = { .count = RAW_BUFS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
	if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
		fprintf(stderr, "ztcamera: %s VIDIOC_REQBUFS failed: %s\n", d->video, strerror(errno));
		close(fd);
		return false;
	}
	raw.fd = fd;
	raw.v4l2 = true;
	raw.pack = pack;
	raw.v4l2_bpl = fmt.fmt.pix.bytesperline ? fmt.fmt.pix.bytesperline : (size_t)fmt.fmt.pix.width * 2;
	raw.v4l2_cur = -1;
	memset(&raw.info, 0, sizeof(raw.info));
	raw.info.w = fmt.fmt.pix.width;
	raw.info.h = fmt.fmt.pix.height;
	raw.info.stride = raw.info.w * 2;
	raw.info.area = raw.info.stride * raw.info.h;
	raw.info.bayer = (uint32_t)bayer;
	unsigned count = req.count > RAW_BUFS ? RAW_BUFS : req.count;
	for (unsigned i = 0; i < count; i++) {
		struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i };
		if (ioctl(fd, VIDIOC_QUERYBUF, &b) < 0) {
			raw_close();
			return false;
		}
		void *p = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, b.m.offset);
		if (p == MAP_FAILED) {
			raw_close();
			return false;
		}
		raw.v4l2_buf[i] = p;
		raw.v4l2_len[i] = b.length;
		if (ioctl(fd, VIDIOC_QBUF, &b) < 0) {
			raw_close();
			return false;
		}
	}
	if (raw.pack != PACK_U16 || raw.v4l2_bpl != raw.info.stride) {
		raw.unpack_buf = malloc(raw.info.area);
		if (!raw.unpack_buf) {
			raw_close();
			return false;
		}
	}
	enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (ioctl(fd, VIDIOC_STREAMON, &type) < 0) {
		fprintf(stderr, "ztcamera: %s VIDIOC_STREAMON failed: %s\n", d->video, strerror(errno));
		raw_close();
		return false;
	}
	raw.sensor_fd = open(d->sensor, O_RDWR | O_CLOEXEC);
	raw.lens_fd = d->lens[0] ? open(d->lens, O_RDWR | O_CLOEXEC) : -1;
	raw.rotation = d->rotation;
	raw.black_level = d->black_level;
	raw.exp_min = d->exp_min;
	raw.coarse_max = d->exp_max;
	raw.coarse = (d->exp_def >= d->exp_min && d->exp_def <= d->exp_max) ? (d->exp_def * 2 / 3) : ((d->exp_min + d->exp_max) / 2);
	raw.gain_min = d->gain_min;
	raw.gain_max = d->gain_max;
	raw.again = d->gain_min < 64 && d->gain_max >= 64 ? 64 : (d->gain_min + d->gain_max) / 4;
	raw.af_min = d->af_min;
	raw.af_max = d->af_max;
	raw.wb_set = false;
	raw.gain[0] = raw.gain[1] = raw.gain[2] = 1;
	memcpy(raw.ccm, cam == RAW_FRONT ? front_ccm : rear_fm_d, sizeof(raw.ccm));
	raw_set_exposure(raw.coarse, raw.again);
	raw_focus_start();
	fprintf(stderr, "ztcamera: opened V4L2 Bayer %s (%ux%u %.4s rot=%d blk=%d)\n",
		d->video, raw.info.w, raw.info.h, (const char *)&fmt.fmt.pix.pixelformat,
		raw.rotation, raw.black_level);
	return true;
}

static bool raw_open(enum raw_cam cam) {
	raw_close();
	raw.cam = cam;
	raw.seq = 0;
	raw.drawn = 0;
	raw.info.seq = 0;
	if (cam == RAW_IR) {
		return false;
	}
	raw.fd = open(RAW_DEV, O_RDWR | O_CLOEXEC);
	if (raw.fd < 0) {
		return raw_v4l2_open(cam);
	}
	if (!raw_say(cam == RAW_FRONT ? "front" : "rear")) {
		raw_close();
		return false;
	}
	raw.map = mmap(NULL, RAW_POOL, PROT_READ, MAP_SHARED, raw.fd, 0);
	if (raw.map == MAP_FAILED) {
		raw.map = NULL;
		raw_close();
		return false;
	}
	if (read(raw.fd, &raw.info, sizeof(raw.info)) != sizeof(raw.info) || !raw.info.w) {
		raw_close();
		return false;
	}
	raw.dmabuf = ioctl(raw.fd, RAW_DMABUF);
	if (raw.dmabuf < 0) {
		fprintf(stderr, "ztcamera: no DMA-BUF (%s), the frames will be copied\n", strerror(errno));
	}
	raw.rotation = cam == RAW_FRONT ? 270 : 90;
	raw.black_level = RAW_BLACK_DEF;
	raw.exp_min = 4;
	raw.gain_min = 32;
	raw.gain_max = 512;
	raw.af_min = 0;
	raw.af_max = 511;
	/* preview's own frame length: 25456 and 1266 lines (the vendor's mode tables) */
	raw.coarse_max = cam == RAW_FRONT ? 1250 : 25000;
	raw.coarse = cam == RAW_FRONT ? 1000 : 8000;
	raw.again = 64;
	raw.wb_set = false;
	raw.gain[0] = raw.gain[1] = raw.gain[2] = 1;
	memcpy(raw.ccm, cam == RAW_FRONT ? front_ccm : rear_fm_d, sizeof(raw.ccm));
	raw_set_exposure(raw.coarse, raw.again);
	raw_focus_start();
	return true;
}

/* Exposure towards the target, gain only once exposure is at its limit. */
static void raw_expose(double green, double clipped) {
	double target = AE_TARGET;
	if (clipped > 0.03) {
		target *= 0.75;		/* hold the highlights */
	}
	double r = green > 1 ? target / green : 2;
	if (r > 0.92 && r < 1.08) {
		raw.ae_settled = true;
		return;
	}
	if (r > 1 && raw.coarse >= raw.coarse_max && raw.again >= raw.gain_max) {
		raw.ae_settled = true;	/* as bright as it goes */
		return;
	}
	raw.ae_settled = false;
	r = fmin(1.5, fmax(0.6, r));
	double want = (double)raw.coarse * raw.again / (double)raw.gain_min * r;
	int c = (int)fmin(raw.coarse_max, fmax(raw.exp_min, want));
	int g = (int)fmin(raw.gain_max, fmax(raw.gain_min, want / c * raw.gain_min));
	if (c != raw.coarse || g != raw.again) {
		raw.coarse = c;
		raw.again = g;
		raw_set_exposure(c, g);
	}
}

/* A thin grid across the frame, centre counted twice. */
static void raw_stats(const uint8_t *base) {
	int w = raw.info.w, h = raw.info.h, st = raw.info.stride, blk = raw.black_level;
	double sum[3] = { 0, 0, 0 }, n = 0, seen = 0, clip = 0;
	for (int y = h / 64 & ~1; y < h - 1; y += h / 32 & ~1) {
		const uint16_t *a = (const uint16_t *)(base + (size_t)y * st);
		const uint16_t *b = (const uint16_t *)(base + (size_t)(y + 1) * st);
		bool ymid = y > h / 4 && y < h * 3 / 4;
		for (int x = w / 64 & ~1; x < w - 1; x += w / 32 & ~1) {
			int p00 = a[x], p10 = a[x + 1], p01 = b[x], p11 = b[x + 1];
			int r, g1, g2, bl;
			switch (raw.info.bayer) {
			case BAYER_GRBG: r = p10; g1 = p00; g2 = p11; bl = p01; break;
			case BAYER_RGGB: r = p00; g1 = p10; g2 = p01; bl = p11; break;
			case BAYER_BGGR: r = p11; g1 = p10; g2 = p01; bl = p00; break;
			default:         r = p01; g1 = p00; g2 = p11; bl = p10; break; /* BAYER_GBRG */
			}
			double wt = ymid && x > w / 4 && x < w * 3 / 4 ? 2 : 1;
			seen += wt;
			if (g1 >= 990 || g2 >= 990 || r >= 990 || bl >= 990) {
				clip += wt;
				continue;
			}
			sum[0] += wt * (r - blk);
			sum[1] += wt * ((g1 + g2) / 2.0 - blk);
			sum[2] += wt * (bl - blk);
			n += wt;
		}
	}
	if (!n) {
		raw_expose(1e6, 1);
		return;
	}
	double r = sum[0] / n, g = sum[1] / n, bl = sum[2] / n;
	if (raw.af != AF_SWEEP && raw.af != AF_REFINE) {	/* a steady picture to score */
		raw_expose(g, clip / seen);
	}
	/* grey world, moved gently, sane in the dark */
	if (g > 6 && r > 2 && bl > 2) {
		double kr = fmin(4, fmax(0.8, g / r)), kb = fmin(4, fmax(0.8, g / bl));
		double m = raw.wb_set ? 0.2 : 1;
		raw.gain[0] += (kr - raw.gain[0]) * m;
		raw.gain[2] += (kb - raw.gain[2]) * m;
		raw.gain[1] = 1;
		raw.wb_set = true;
		if (raw.cam == RAW_REAR) {
			/* warm light has the larger red gain: A's matrix there, D65's in daylight */
			double t = fmin(1, fmax(0, (raw.gain[0] - 1.5) / 0.8));
			for (int i = 0; i < 9; i++) {
				raw.ccm[i] = (float)(rear_fm_d[i] + (rear_fm_a[i] - rear_fm_d[i]) * t);
			}
		}
	}
}

/* Green differences in the middle of the frame, over its brightness. */
static double raw_sharpness(const uint8_t *base) {
	int w = raw.info.w, h = raw.info.h, st = raw.info.stride, blk = raw.black_level;
	int x0 = (raw.info.bayer == BAYER_RGGB || raw.info.bayer == BAYER_BGGR) ? 1 : 0;
	double d = 0, s = 1;
	for (int y = (h * 3 / 8) & ~1; y < h * 5 / 8; y += 8) {
		const uint16_t *a = (const uint16_t *)(base + (size_t)y * st);
		for (int x = ((w * 3 / 8) & ~1) + x0; x + 10 < w * 5 / 8; x += 8) {
			/* pairs of green pixels against the next pair: less noise than one against one */
			int v = (int)a[x] + a[x + 2] - 2 * blk, u = (int)a[x + 4] + a[x + 6] - 2 * blk;
			int m = (int)a[x + 8] + a[x + 10] - 2 * blk;
			d += (v - u) * (v - u) + (u - m) * (u - m);
			s += v > 0 ? v : 0;
		}
	}
	return d / (s * s);
}

/* Sweep, then fine steps round the best, then stay until the picture softens. */
static void raw_focus(const uint8_t *base) {
	if (raw.af == AF_IDLE) {
		return;
	}
	if (raw.af == AF_WAIT_AE) {
		if (raw.ae_settled || raw_now() - raw.af_asked > 2) {
			raw_focus_sweep();
		}
		return;
	}
	if (raw.af == AF_HOLD) {
		if (raw.seq % 15 == 0) {
			double s = raw_sharpness(base), now = raw_now();
			if (s > raw.af_held) {
				raw.af_held = s;
			}
			if (s < raw.af_held * 0.6) {
				if (raw.af_low_since == 0) {
					raw.af_low_since = now;
				} else if (now - raw.af_low_since > 2) {
					raw.af_low_since = 0;
					raw_focus_start();
				}
			} else {
				raw.af_low_since = 0;
			}
		}
		return;
	}
	if (--raw.af_wait > 0) {
		return;
	}
	double s = raw_sharpness(base);
	if (s > raw.af_score) {
		raw.af_score = s;
		raw.af_best = raw.af_pos;
	}
	int step = raw.af == AF_SWEEP ? AF_STEP : AF_FINE;
	raw.af_pos += step;
	if (raw.af_pos > raw.af_hi) {
		if (raw.af == AF_SWEEP) {
			raw.af = AF_REFINE;
			raw.af_lo = raw.af_best - AF_STEP > raw.af_min ? raw.af_best - AF_STEP : raw.af_min;
			raw.af_hi = raw.af_best + AF_STEP < raw.af_max ? raw.af_best + AF_STEP : raw.af_max;
			raw.af_pos = raw.af_lo;
		} else {
			raw.af = AF_HOLD;
			raw.af_held = raw.af_score;
			raw.af_low_since = 0;
			raw_set_focus(raw.af_best);
			return;
		}
	}
	raw_set_focus(raw.af_pos);
	raw.af_wait = AF_SETTLE;
}

/* Newest frame's statistics; a stopped camera returns its reason. */
static const char *raw_poll(void) {
	if (raw.v4l2) {
		if (raw.fd < 0) {
			return NULL;
		}
		bool got = false;
		for (;;) {
			struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
			if (ioctl(raw.fd, VIDIOC_DQBUF, &b) < 0) {
				if (errno == EAGAIN || errno == EINTR) {
					break;
				}
				return "receiver errors";
			}
			if (raw.v4l2_cur >= 0) {
				struct v4l2_buffer q = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = (uint32_t)raw.v4l2_cur };
				ioctl(raw.fd, VIDIOC_QBUF, &q);
			}
			raw.v4l2_cur = (int)b.index;
			raw.info.seq++;
			got = true;
		}
		if (!got || raw.v4l2_cur < 0) {
			return NULL;
		}
		if (raw.unpack_buf) {
			raw_unpack_frame(raw.v4l2_buf[raw.v4l2_cur], raw.v4l2_bpl, raw.unpack_buf,
				(int)raw.info.w, (int)raw.info.h, raw.pack);
		}
		uint32_t was = raw.seq;
		raw.seq = raw.info.seq;
		const uint8_t *base = raw_cur_base();
		if (base && raw.seq / AE_EVERY != was / AE_EVERY) {
			raw_stats(base);
		}
		if (base) {
			raw_focus(base);
		}
		return NULL;
	}
	if (raw.fd < 0 || read(raw.fd, &raw.info, sizeof(raw.info)) != sizeof(raw.info)) {
		return raw.fd < 0 ? NULL : "gone";
	}
	if (raw.info.stopped) {
		return raw_stop_why[raw.info.stopped < 7 ? raw.info.stopped : 6];
	}
	if (raw.info.seq == raw.seq || !raw.info.seq) {
		return NULL;
	}
	uint32_t was = raw.seq;
	raw.seq = raw.info.seq;
	const uint8_t *base = raw_cur_base();
	if (raw.seq / AE_EVERY != was / AE_EVERY) {
		raw_stats(base);
	}
	raw_focus(base);
	return NULL;
}

static GLuint raw_shader(GLenum type, const char *text) {
	GLuint s = glCreateShader(type);
	glShaderSource(s, 1, &text, NULL);
	glCompileShader(s);
	GLint ok = 0;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[800] = "";
		glGetShaderInfoLog(s, sizeof(log), NULL, log);
		fprintf(stderr, "ztcamera: shader: %s\n", log);
	}
	return s;
}

static GLuint raw_program(const char *vs, const char *fs) {
	GLuint p = glCreateProgram();
	glAttachShader(p, raw_shader(GL_VERTEX_SHADER, vs));
	glAttachShader(p, raw_shader(GL_FRAGMENT_SHADER, fs));
	glBindAttribLocation(p, 0, "position");
	glBindAttribLocation(p, 1, "texcoord");
	glLinkProgram(p);
	GLint ok = 0;
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	return ok ? p : 0;
}

static bool raw_gl(void) {
	if (raw.prog) {
		return raw.prog > 0;
	}
	static const char vs[] =
		"attribute vec2 position; attribute vec2 texcoord; varying vec2 uv;"
		"void main(){ uv=texcoord; gl_Position=vec4(position,0.0,1.0); }";
	/* Malvar, He and Cutler's 5x5 filters. first: where in the 2x2 cell red is. */
	static const char fs[] =
		"precision highp float; varying vec2 uv; uniform sampler2D bayer;"
		"uniform vec2 size; uniform vec4 unpack; uniform vec2 first; uniform vec3 gain;"
		"uniform mat3 ccm; uniform float black; uniform float shade;"
		"float px(float x,float y){ return dot(texture2D(bayer,uv+vec2(x,y)/size),unpack); }"
		"void main(){"
		" float c=px(0.,0.);"
		" float n1=px(0.,-1.),s1=px(0.,1.),w1=px(-1.,0.),e1=px(1.,0.);"
		" float n2=px(0.,-2.),s2=px(0.,2.),w2=px(-2.,0.),e2=px(2.,0.);"
		" float d=px(-1.,-1.)+px(1.,-1.)+px(-1.,1.)+px(1.,1.);"
		" vec2 p=mod(floor(uv*size)+first,2.);"	/* 0,0 is red; 1,1 is blue */
		" float gc=(4.*c+2.*(n1+s1+w1+e1)-(n2+s2+w2+e2))/8.;"
		" float opp=(6.*c+2.*d-1.5*(n2+s2+w2+e2))/8.;"
		" float rowh=(5.*c+4.*(w1+e1)-(w2+e2)-d+.5*(n2+s2))/8.;"	/* same colour left and right */
		" float rowv=(5.*c+4.*(n1+s1)-(n2+s2)-d+.5*(w2+e2))/8.;"
		" vec3 v;"
		" if(p.x<.5&&p.y<.5) v=vec3(c,gc,opp);"
		" else if(p.x>.5&&p.y>.5) v=vec3(opp,gc,c);"
		" else if(p.y<.5) v=vec3(rowh,c,rowv);"		/* green on red's row */
		" else v=vec3(rowv,c,rowh);"			/* green on blue's row */
		" v=(v-black)/(1.-black);"
		" vec2 q=uv-.5; float r2=dot(q,q)*shade;"
		" v*=1.+r2*(1.+r2);"
		" v=clamp(v*gain,0.,1.);"
		" v=clamp(ccm*v,0.,1.);"
		" v=mix(v*12.92,1.055*pow(v,vec3(.41667))-.055,step(.0031308,v));"
		" v=mix(v,v*v*(3.-2.*v),.35);"		/* the light S curve a phone's tone map gives */
		" gl_FragColor=vec4(v,1.); }";
	/* the finished frame on the screen: a light unsharp mask, or DotMatrix's dots */
	static const char fd[] =
		"#extension GL_OES_standard_derivatives : enable\n"
		"precision highp float; varying vec2 uv; uniform sampler2D frame;"
		"uniform float pitch; uniform vec2 step1;"
		"void main(){ if(pitch<=0.0){"
		"  vec3 c=texture2D(frame,uv).rgb;"
		"  vec3 b=texture2D(frame,uv+vec2(step1.x,0.)).rgb+texture2D(frame,uv-vec2(step1.x,0.)).rgb"
		"    +texture2D(frame,uv+vec2(0.,step1.y)).rgb+texture2D(frame,uv-vec2(0.,step1.y)).rgb;"
		"  gl_FragColor=vec4(clamp(c+(c-b*.25)*.5,0.,1.),1.); return; }"
		/* DotMatrix: a lattice of dots, each as bright as what is under it */
		" vec2 cell=floor(gl_FragCoord.xy/pitch); vec2 mid=(cell+0.5)*pitch;"
		" float r=length(gl_FragCoord.xy-mid)/(pitch*0.5);"
		" vec2 p=uv+(mid-gl_FragCoord.xy)*vec2(dFdx(uv.x)+dFdy(uv.x),dFdx(uv.y)+dFdy(uv.y));"
		" vec3 c=texture2D(frame,p).rgb; float y=dot(c,vec3(0.3,0.59,0.11));"
		" gl_FragColor=vec4(vec3(y*(1.0-smoothstep(0.55,0.8,r))),1.0); }";
	GLuint p = raw_program(vs, fs), d = raw_program(vs, fd);
	if (!p || !d) {
		raw.prog = -1;
		return false;
	}
	raw.prog = p;
	raw.u_size = glGetUniformLocation(p, "size");
	raw.u_unpack = glGetUniformLocation(p, "unpack");
	raw.u_first = glGetUniformLocation(p, "first");
	raw.u_gain = glGetUniformLocation(p, "gain");
	raw.u_ccm = glGetUniformLocation(p, "ccm");
	raw.u_black = glGetUniformLocation(p, "black");
	raw.u_shade = glGetUniformLocation(p, "shade");
	raw.disp = d;
	raw.d_pitch = glGetUniformLocation(d, "pitch");
	raw.d_step = glGetUniformLocation(d, "step1");
	return true;
}

static void raw_tex_params(GLenum filter) {
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/* This frame buffer as a texture with no copy, once; 16-bit red, or two 8-bit channels. */
static bool raw_import(unsigned i) {
	static PFNEGLCREATEIMAGEKHRPROC create;
	static PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target;
	if (raw.img[i]) {
		return true;
	}
	if (!create) {
		create = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
		target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
	}
	if (raw.dmabuf < 0 || !create || !target) {
		return false;
	}
	static const struct { uint32_t fourcc; float unpack[4]; } formats[] = {
		{ FOURCC('R', '1', '6', ' '), { 65535.f / 1023, 0, 0, 0 } },
		{ FOURCC('G', 'R', '8', '8'), { 255.f / 1023, 65280.f / 1023, 0, 0 } },
	};
	for (unsigned f = 0; f < sizeof(formats) / sizeof(formats[0]); f++) {
		EGLint at[] = {
			EGL_WIDTH, (EGLint)raw.info.w, EGL_HEIGHT, (EGLint)raw.info.h,
			EGL_LINUX_DRM_FOURCC_EXT, (EGLint)formats[f].fourcc,
			EGL_DMA_BUF_PLANE0_FD_EXT, raw.dmabuf,
			EGL_DMA_BUF_PLANE0_OFFSET_EXT, (EGLint)(i * raw.info.area),
			EGL_DMA_BUF_PLANE0_PITCH_EXT, (EGLint)raw.info.stride,
			EGL_NONE,
		};
		EGLImageKHR im = create(eglGetCurrentDisplay(), EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, at);
		if (im == EGL_NO_IMAGE_KHR) {
			continue;
		}
		if (!raw.tex[i]) {
			GLuint t;
			glGenTextures(1, &t);
			raw.tex[i] = t;
		}
		glBindTexture(GL_TEXTURE_2D, raw.tex[i]);
		raw_tex_params(GL_NEAREST);
		while (glGetError() != GL_NO_ERROR) {
		}
		target(GL_TEXTURE_2D, im);
		if (glGetError() != GL_NO_ERROR) {
			continue;
		}
		raw.img[i] = im;
		fprintf(stderr, "ztcamera: frame %u read directly as %.4s\n", i, (const char *)&formats[f].fourcc);
		memcpy(raw.unpack, formats[f].unpack, sizeof(raw.unpack));
		raw.zero_copy = true;
		return true;
	}
	return false;
}

/* The fallback if the driver cannot import it: a copy, low byte and high byte. */
static void raw_upload(const uint8_t *base) {
	static int tw, th;
	if (!raw.upload_tex) {
		GLuint t;
		glGenTextures(1, &t);
		raw.upload_tex = t;
		glBindTexture(GL_TEXTURE_2D, t);
		raw_tex_params(GL_NEAREST);
	}
	glBindTexture(GL_TEXTURE_2D, raw.upload_tex);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
	if (tw != (int)raw.info.w || th != (int)raw.info.h) {
		tw = raw.info.w;
		th = raw.info.h;
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, tw, th, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, base);
	} else {
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tw, th, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, base);
	}
	raw.unpack[0] = 255.f / 1023;
	raw.unpack[1] = raw.unpack[2] = 0;
	raw.unpack[3] = 65280.f / 1023;
	raw.zero_copy = false;
}

/* The newest frame through the whole pipeline into the output texture. */
static void raw_develop(void) {
	unsigned i = raw.info.index;
	const uint8_t *base = raw_cur_base();
	if (!base) {
		return;
	}
	glActiveTexture(GL_TEXTURE0);
	if (!raw.v4l2 && i < RAW_BUFS && raw_import(i)) {
		glBindTexture(GL_TEXTURE_2D, raw.tex[i]);
	} else {
		raw_upload(base);
	}
	int w = raw.info.w, h = raw.info.h;
	GLint old_fbo = 0, vp[4];
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old_fbo);
	glGetIntegerv(GL_VIEWPORT, vp);
	GLboolean blend = glIsEnabled(GL_BLEND), scissor = glIsEnabled(GL_SCISSOR_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	if (!raw.fbo) {
		GLuint f;
		glGenFramebuffers(1, &f);
		raw.fbo = f;
	}
	if (raw.out_w != w || raw.out_h != h) {
		GLint held;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &held);
		if (!raw.out_tex) {
			GLuint t;
			glGenTextures(1, &t);
			raw.out_tex = t;
		}
		glBindTexture(GL_TEXTURE_2D, raw.out_tex);
		raw_tex_params(GL_LINEAR);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		raw.out_w = w;
		raw.out_h = h;
		glBindTexture(GL_TEXTURE_2D, held);
	}
	glBindFramebuffer(GL_FRAMEBUFFER, raw.fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, raw.out_tex, 0);
	glViewport(0, 0, w, h);
	glUseProgram(raw.prog);
	glUniform2f(raw.u_size, (float)w, (float)h);
	glUniform4fv(raw.u_unpack, 1, raw.unpack);
	static const float first_xy[4][2] = {
		{ 0.f, 1.f }, /* BAYER_GBRG */
		{ 1.f, 0.f }, /* BAYER_GRBG */
		{ 0.f, 0.f }, /* BAYER_RGGB */
		{ 1.f, 1.f }, /* BAYER_BGGR */
	};
	unsigned bidx = raw.info.bayer < 4 ? raw.info.bayer : 0;
	glUniform2f(raw.u_first, first_xy[bidx][0], first_xy[bidx][1]);
	/* no gain below 1, or a clipped white would come out tinted */
	float low = fmin(fmin(raw.gain[0], raw.gain[1]), raw.gain[2]);
	glUniform3f(raw.u_gain, raw.gain[0] / low, raw.gain[1] / low, raw.gain[2] / low);
	const float m[9] = { raw.ccm[0], raw.ccm[3], raw.ccm[6], raw.ccm[1], raw.ccm[4], raw.ccm[7],
		raw.ccm[2], raw.ccm[5], raw.ccm[8] };	/* GL is column first */
	glUniformMatrix3fv(raw.u_ccm, 1, GL_FALSE, m);
	glUniform1f(raw.u_black, raw.black_level / (float)RAW_WHITE);
	/* no calibration read from the module's memory: a mild fall-off for this lens size */
	glUniform1f(raw.u_shade, raw.cam == RAW_FRONT ? 1.2f : 1.4f);
	static const float q[16] = { -1, -1, 0, 0, 1, -1, 1, 0, -1, 1, 0, 1, 1, 1, 1, 1 };
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), q);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), q + 2);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindFramebuffer(GL_FRAMEBUFFER, old_fbo);
	glViewport(vp[0], vp[1], vp[2], vp[3]);
	if (blend) {
		glEnable(GL_BLEND);
	}
	if (scissor) {
		glEnable(GL_SCISSOR_TEST);
	}
}

/*
 * Over the whole window, cropped to fill, honoring camera_sensor_rotation
 * (0, 90, 180, 270) and mirroring the front preview horizontally.
 */
static void raw_draw(void) {
	if (!raw.seq || !raw_gl()) {
		return;
	}
	GLint old = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &old);
	if (raw.drawn != raw.seq || raw.out_w != (int)raw.info.w) {
		raw_develop();
		raw.drawn = raw.seq;
	}
	glUseProgram(raw.disp);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, raw.out_tex);
	bool front = raw.cam == RAW_FRONT;
	int rot = ((raw.rotation % 360) + 360) % 360;
	float q[16];
	if (rot == 90 || rot == 270) {
		double span = fmin(1, ((double)zmc.width / zmc.height) * ((double)raw.info.w / raw.info.h));
		float v0 = 0.5f - (float)span / 2.f, v1 = 0.5f + (float)span / 2.f;
		bool r90 = (rot == 90);
		float top = r90 ? 1.f : 0.f, bottom = r90 ? 0.f : 1.f;
		bool flip_h = r90 ^ front;
		float left = flip_h ? v0 : v1, right = flip_h ? v1 : v0;
		float tmp[16] = {
			-1,  1, top, left,
			 1,  1, top, right,
			-1, -1, bottom, left,
			 1, -1, bottom, right,
		};
		memcpy(q, tmp, sizeof(q));
	} else {
		double span = fmin(1, ((double)zmc.width / zmc.height) * ((double)raw.info.h / raw.info.w));
		float u0 = 0.5f - (float)span / 2.f, u1 = 0.5f + (float)span / 2.f;
		bool r180 = (rot == 180);
		float top = r180 ? 1.f : 0.f, bottom = r180 ? 0.f : 1.f;
		bool flip_h = r180 ^ front;
		float left = flip_h ? u1 : u0, right = flip_h ? u0 : u1;
		float tmp[16] = {
			-1,  1, left, top,
			 1,  1, right, top,
			-1, -1, left, bottom,
			 1, -1, right, bottom,
		};
		memcpy(q, tmp, sizeof(q));
	}
	glUniform1f(raw.d_pitch, zmc.style == ZMC_STYLE_DOTMATRIX ? (float)(zmg_dot_pitch * zmc.scale) : 0.0f);
	glUniform2f(raw.d_step, 1.0f / raw.info.w, 1.0f / raw.info.h);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), q);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), q + 2);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glUseProgram(old);
}

/*
 * A photo: upright, the front mirrored as in the viewfinder.
 * Falls back to preview size when /dev/zrn-cam full mode is unavailable or V4L2 is used.
 */
static cairo_surface_t *raw_capture(void) {
	if (!raw_gl() || raw.fd < 0) {
		return NULL;
	}
	bool front = raw.cam == RAW_FRONT;
	int c = raw.coarse, g = raw.again, focus = raw.af_best;
	bool full = !raw.v4l2 && raw_say(front ? "frontfull" : "rearfull");
	raw_images_free();
	if (full) {
		/* the same time in lines: preview's line length over the full mode's */
		double k = front ? (double)0x2970 / 0x13D0 : (double)0x0528 / 0x0A50;
		int cf = (int)(c * k);
		(void)read(raw.fd, &raw.info, sizeof(raw.info));
		raw_set_exposure(cf < 2 ? 2 : cf, g);
		raw_set_focus(focus);
		double until = raw_now() + 4;
		uint32_t first = raw.info.seq;
		full = false;
		while (raw_now() < until) {
			struct timespec nap = { 0, 15000000 };
			nanosleep(&nap, NULL);
			if (read(raw.fd, &raw.info, sizeof(raw.info)) != sizeof(raw.info) || raw.info.stopped) {
				break;
			}
			if (raw.info.seq >= first + 5) {
				full = true;
				break;
			}
		}
	}
	if (!full) {
		fprintf(stderr, "ztcamera: no full-size frame (stopped %u, errors %u)\n", raw.info.stopped, raw.info.errors);
	}
	if (!full && raw.v4l2) {
		if (!raw.seq) {
			return NULL;
		}
	} else if (!full) {	/* back to preview, then its next frame */
		raw_say(front ? "front" : "rear");
		raw_images_free();
		struct timespec nap = { 0, 300000000 };
		nanosleep(&nap, NULL);
		if (read(raw.fd, &raw.info, sizeof(raw.info)) != sizeof(raw.info) || !raw.info.seq) {
			return NULL;
		}
		raw_set_exposure(c, g);
		raw_set_focus(focus);
	}
	raw_develop();
	raw.drawn = 0;
	int w = raw.info.w, h = raw.info.h;
	int rot = ((raw.rotation % 360) + 360) % 360;
	int out_w = (rot == 90 || rot == 270) ? h : w;
	int out_h = (rot == 90 || rot == 270) ? w : h;
	uint8_t *px = malloc((size_t)w * h * 4);
	cairo_surface_t *sf = px ? cairo_image_surface_create(CAIRO_FORMAT_ARGB32, out_w, out_h) : NULL;
	if (px && cairo_surface_status(sf) == CAIRO_STATUS_SUCCESS) {
		GLint old_fbo = 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old_fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, raw.fbo);
		glPixelStorei(GL_PACK_ALIGNMENT, 4);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
		glBindFramebuffer(GL_FRAMEBUFFER, old_fbo);
		uint8_t *d = cairo_image_surface_get_data(sf);
		int st = cairo_image_surface_get_stride(sf);
		cairo_surface_flush(sf);
		if (rot == 90 || rot == 270) {
			bool r90 = (rot == 90);
			bool flip_h = r90 ^ front;
			for (int y = 0; y < out_h; y++) {
				uint32_t *row = (uint32_t *)(d + (size_t)y * st);
				int u = r90 ? (w - 1 - y) : y;
				for (int x = 0; x < out_w; x++) {
					int v = flip_h ? x : (h - 1 - x);
					const uint8_t *s = px + ((size_t)v * w + u) * 4;
					row[x] = 0xff000000u | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
				}
			}
		} else {
			bool r180 = (rot == 180);
			bool flip_h = r180 ^ front;
			for (int y = 0; y < out_h; y++) {
				uint32_t *row = (uint32_t *)(d + (size_t)y * st);
				int v = r180 ? (h - 1 - y) : y;
				for (int x = 0; x < out_w; x++) {
					int u = flip_h ? (w - 1 - x) : x;
					const uint8_t *s = px + ((size_t)v * w + u) * 4;
					row[x] = 0xff000000u | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
				}
			}
		}
		cairo_surface_mark_dirty(sf);
	} else if (sf) {
		cairo_surface_destroy(sf);
		sf = NULL;
	}
	free(px);
	if (full) {	/* back to the viewfinder */
		raw_say(front ? "front" : "rear");
		raw_images_free();
		raw.seq = 0;
		if (read(raw.fd, &raw.info, sizeof(raw.info)) == sizeof(raw.info)) {
			raw_set_exposure(c, g);
			raw_set_focus(focus);
			raw.coarse = c;
			raw.again = g;
		}
	}
	return sf;
}
