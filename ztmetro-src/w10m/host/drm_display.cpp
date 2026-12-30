#include "drm_display.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <dirent.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

namespace ztos::w10m {

DisplayMode parse_display_mode(const std::string& name) {
    if (name == "stretch") return DisplayMode::Stretch;
    if (name == "crop") return DisplayMode::Crop;
    return DisplayMode::Letterbox;
}

const char* display_mode_name(DisplayMode m) {
    switch (m) {
    case DisplayMode::Stretch: return "stretch";
    case DisplayMode::Crop:    return "crop";
    default:                   return "letterbox";
    }
}

namespace {

constexpr int kBandRows = 128;

Viewport calc_viewport(DisplayMode mode, int panel_w, int panel_h, int src_w, int src_h) {
    Viewport v{};
    if (panel_w <= 0 || panel_h <= 0 || src_w <= 0 || src_h <= 0) return v;
    if (mode == DisplayMode::Stretch) {
        return {0, 0, panel_w, panel_h};
    }
    const double sx = double(panel_w) / src_w;
    const double sy = double(panel_h) / src_h;
    const double scale = (mode == DisplayMode::Crop) ? std::max(sx, sy) : std::min(sx, sy);
    v.w = std::max(1, static_cast<int>(src_w * scale + 0.5));
    v.h = std::max(1, static_cast<int>(src_h * scale + 0.5));
    v.x = (panel_w - v.w) / 2;
    v.y = (panel_h - v.h) / 2;
    return v;
}

const char* kVertSrc = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

// PNTF is BGRX; GL_RGBA upload puts B in .r and R in .b, so swizzle .bgr back to RGB.
const char* kFragSrc = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
out vec4 fragColor;
void main() {
    vec4 c = texture(uTex, vUV);
    fragColor = vec4(c.b, c.g, c.r, 1.0);
}
)";

GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[w10m-drm] shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

uint32_t find_dpms_prop(int fd, uint32_t conn_id) {
    drmModeConnector* conn = drmModeGetConnector(fd, conn_id);
    if (!conn) return 0;
    uint32_t prop_id = 0;
    for (int i = 0; i < conn->count_props; ++i) {
        drmModePropertyRes* prop = drmModeGetProperty(fd, conn->props[i]);
        if (prop) {
            if (std::strcmp(prop->name, "DPMS") == 0) prop_id = prop->prop_id;
            drmModeFreeProperty(prop);
        }
        if (prop_id) break;
    }
    drmModeFreeConnector(conn);
    return prop_id;
}

int read_int_file(const std::string& p, int fallback = 0) {
    std::ifstream f(p);
    int v = fallback;
    if (f) f >> v;
    return v;
}

void write_int_file(const std::string& p, int v) {
    std::ofstream f(p);
    if (f) f << v << "\n";
}

}  // namespace

DrmDisplay::~DrmDisplay() {
    shutdown();
}

int DrmDisplay::scale_brightness(int pct, int max_b) {
    if (max_b <= 0) return 0;
    int c = std::clamp(pct, 1, 100);
    return std::clamp((c * max_b + 50) / 100, 1, max_b);
}

void DrmDisplay::clamp_row_range(int y0, int y1, int min_y, int max_y, int& out0, int& out1) {
    out0 = std::clamp(y0, min_y, max_y);
    out1 = std::clamp(y1, out0, max_y);
}

void DrmDisplay::find_backlight() {
    DIR* d = ::opendir("/sys/class/backlight");
    if (!d) return;
    while (dirent* e = ::readdir(d)) {
        if (e->d_name[0] == '.') continue;
        std::string base = std::string("/sys/class/backlight/") + e->d_name;
        int max_b = read_int_file(base + "/max_brightness", 0);
        if (max_b > 0) {
            bl_path_ = base;
            bl_max_ = max_b;
            bl_saved_ = read_int_file(base + "/brightness", max_b / 2);
            if (bl_saved_ <= 0) bl_saved_ = std::max(1, max_b / 2);
            bl_pct_.store(std::clamp((bl_saved_ * 100 + bl_max_ / 2) / bl_max_, 1, 100), std::memory_order_relaxed);
            break;
        }
    }
    ::closedir(d);
}

void DrmDisplay::apply_backlight(bool on) {
    if (bl_path_.empty() || bl_max_ <= 0) return;
    if (!on) {
        int cur = read_int_file(bl_path_ + "/brightness", bl_saved_);
        if (cur > 0) bl_saved_ = cur;
        write_int_file(bl_path_ + "/brightness", 0);
    } else {
        write_int_file(bl_path_ + "/brightness", std::clamp(bl_saved_, 1, bl_max_));
    }
}

void DrmDisplay::set_brightness_percent(int pct) {
    if (pct <= 0) pct = 1;
    pct = std::clamp(pct, 1, 100);
    bl_pct_.store(pct, std::memory_order_relaxed);
    if (bl_path_.empty() || bl_max_ <= 0) return;
    int raw = scale_brightness(pct, bl_max_);
    bl_saved_ = raw;
    if (powered_) {
        write_int_file(bl_path_ + "/brightness", raw);
    }
}

int DrmDisplay::brightness_percent() const {
    return bl_pct_.load(std::memory_order_relaxed);
}

void DrmDisplay::record_frame_ms(double ms) {
    std::lock_guard<std::mutex> lk(ft_mu_);
    ft_ring_[ft_idx_] = ms;
    ft_idx_ = (ft_idx_ + 1) % 120;
    if (ft_count_ < 120) ++ft_count_;
}

DrmDisplay::FrameStats DrmDisplay::frame_stats() const {
    std::lock_guard<std::mutex> lk(ft_mu_);
    FrameStats s{};
    if (ft_count_ == 0) return s;
    std::vector<double> v(ft_ring_, ft_ring_ + ft_count_);
    std::sort(v.begin(), v.end());
    auto at = [&](double p) -> double {
        size_t idx = static_cast<size_t>((v.size() - 1) * p);
        return v[std::min(idx, v.size() - 1)];
    };
    s.p50 = at(0.50);
    s.p95 = at(0.95);
    s.p99 = at(0.99);
    s.max = v.back();
    return s;
}

bool DrmDisplay::init() {
    shutdown();
    find_backlight();

    std::vector<std::string> cards;
    DIR* d = ::opendir("/dev/dri");
    if (!d) {
        std::fprintf(stderr, "[w10m-drm] cannot open /dev/dri\n");
        return false;
    }
    while (dirent* e = ::readdir(d)) {
        if (std::strncmp(e->d_name, "card", 4) == 0) {
            cards.push_back(std::string("/dev/dri/") + e->d_name);
        }
    }
    ::closedir(d);
    std::sort(cards.begin(), cards.end());

    for (const auto& path : cards) {
        int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        drmModeRes* res = drmModeGetResources(fd);
        if (!res) {
            ::close(fd);
            continue;
        }

        drmModeConnector* chosen_conn = nullptr;
        for (int i = 0; i < res->count_connectors; ++i) {
            drmModeConnector* conn = drmModeGetConnector(fd, res->connectors[i]);
            if (!conn) continue;
            if (conn->connection == DRM_MODE_CONNECTED && conn->count_modes > 0) {
                chosen_conn = conn;
                break;
            }
            drmModeFreeConnector(conn);
        }

        if (!chosen_conn) {
            drmModeFreeResources(res);
            ::close(fd);
            continue;
        }

        drmModeModeInfo* best_mode = &chosen_conn->modes[0];
        for (int i = 0; i < chosen_conn->count_modes; ++i) {
            if (chosen_conn->modes[i].type & DRM_MODE_TYPE_PREFERRED) {
                best_mode = &chosen_conn->modes[i];
                break;
            }
        }

        uint32_t crtc_id = 0;
        if (chosen_conn->encoder_id) {
            drmModeEncoder* enc = drmModeGetEncoder(fd, chosen_conn->encoder_id);
            if (enc) {
                crtc_id = enc->crtc_id;
                drmModeFreeEncoder(enc);
            }
        }
        if (!crtc_id) {
            for (int i = 0; i < chosen_conn->count_encoders && !crtc_id; ++i) {
                drmModeEncoder* enc = drmModeGetEncoder(fd, chosen_conn->encoders[i]);
                if (!enc) continue;
                for (int c = 0; c < res->count_crtcs; ++c) {
                    if (enc->possible_crtcs & (1u << c)) {
                        crtc_id = res->crtcs[c];
                        break;
                    }
                }
                drmModeFreeEncoder(enc);
            }
        }

        if (!crtc_id) {
            drmModeFreeConnector(chosen_conn);
            drmModeFreeResources(res);
            ::close(fd);
            continue;
        }

        drm_fd_ = fd;
        conn_id_ = chosen_conn->connector_id;
        crtc_id_ = crtc_id;
        mode_info_ = new drmModeModeInfo(*best_mode);
        mode_w_ = best_mode->hdisplay;
        mode_h_ = best_mode->vdisplay;
        panel_w_ = static_cast<int>(mode_w_);
        panel_h_ = static_cast<int>(mode_h_);
        dpms_prop_ = find_dpms_prop(drm_fd_, conn_id_);
        saved_crtc_ = drmModeGetCrtc(drm_fd_, crtc_id_);

        drmModeFreeConnector(chosen_conn);
        drmModeFreeResources(res);
        std::fprintf(stderr, "[w10m-drm] selected %s (%dx%d, conn=%u, crtc=%u)\n",
                     path.c_str(), panel_w_, panel_h_, conn_id_, crtc_id_);
        break;
    }

    if (drm_fd_ < 0) {
        std::fprintf(stderr, "[w10m-drm] no connected DRM output found\n");
        return false;
    }

    compute_viewport();

    if (init_gles()) {
        use_gles_ = true;
        backend_ = "drm-gbm-gles3";
        std::fprintf(stderr, "[w10m-drm] using GLES 3.0 banded presenter\n");
        return true;
    }
    if (init_dumb()) {
        use_gles_ = false;
        backend_ = dumb_[1].map ? "drm-dumb-2buf-vblank" : "drm-dumb-cpu";
        std::fprintf(stderr, "[w10m-drm] using %s presenter\n", backend_.c_str());
        return true;
    }
    shutdown();
    return false;
}

bool DrmDisplay::init_gles() {
    auto* gbm = gbm_create_device(drm_fd_);
    if (!gbm) return false;

    auto* gsurf = gbm_surface_create(gbm, mode_w_, mode_h_, DRM_FORMAT_XRGB8888,
                                     GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    if (!gsurf) {
        gbm_device_destroy(gbm);
        return false;
    }

    EGLDisplay dpy = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(gbm));
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) {
        gbm_surface_destroy(gsurf);
        gbm_device_destroy(gbm);
        return false;
    }

    const EGLint cfg_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_NONE
    };
    EGLConfig cfg = nullptr;
    EGLint num_cfg = 0;
    if (!eglChooseConfig(dpy, cfg_attrs, &cfg, 1, &num_cfg) || num_cfg < 1) {
        eglTerminate(dpy);
        gbm_surface_destroy(gsurf);
        gbm_device_destroy(gbm);
        return false;
    }

    const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attrs);
    EGLSurface esurf = eglCreateWindowSurface(dpy, cfg, reinterpret_cast<EGLNativeWindowType>(gsurf), nullptr);
    if (ctx == EGL_NO_CONTEXT || esurf == EGL_NO_SURFACE || !eglMakeCurrent(dpy, esurf, esurf, ctx)) {
        if (esurf != EGL_NO_SURFACE) eglDestroySurface(dpy, esurf);
        if (ctx != EGL_NO_CONTEXT) eglDestroyContext(dpy, ctx);
        eglTerminate(dpy);
        gbm_surface_destroy(gsurf);
        gbm_device_destroy(gbm);
        return false;
    }

    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFragSrc);
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        glDeleteProgram(prog);
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(dpy, esurf);
        eglDestroyContext(dpy, ctx);
        eglTerminate(dpy);
        gbm_surface_destroy(gsurf);
        gbm_device_destroy(gbm);
        return false;
    }

    const float verts[] = {
        -1.f, -1.f, 0.f, 1.f,
         1.f, -1.f, 1.f, 1.f,
        -1.f,  1.f, 0.f, 0.f,
         1.f,  1.f, 1.f, 0.f,
    };
    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    gbm_dev_ = gbm;
    gbm_surf_ = gsurf;
    egl_dpy_ = dpy;
    egl_ctx_ = ctx;
    egl_surf_ = esurf;
    prog_id_ = prog;
    vbo_id_ = vbo;
    tex_id_ = tex;
    return true;
}

bool DrmDisplay::init_dumb() {
    auto alloc_one = [&](DumbBuf& b) -> bool {
        drm_mode_create_dumb creq{};
        creq.width = mode_w_;
        creq.height = mode_h_;
        creq.bpp = 32;
        if (drmIoctl(drm_fd_, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) return false;

        uint32_t fb_id = 0;
        if (drmModeAddFB(drm_fd_, mode_w_, mode_h_, 24, 32, creq.pitch, creq.handle, &fb_id) < 0) {
            drm_mode_destroy_dumb dreq{};
            dreq.handle = creq.handle;
            drmIoctl(drm_fd_, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
            return false;
        }

        drm_mode_map_dumb mreq{};
        mreq.handle = creq.handle;
        if (drmIoctl(drm_fd_, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
            drmModeRmFB(drm_fd_, fb_id);
            drm_mode_destroy_dumb dreq{};
            dreq.handle = creq.handle;
            drmIoctl(drm_fd_, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
            return false;
        }

        void* map = ::mmap(nullptr, creq.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd_, mreq.offset);
        if (map == MAP_FAILED) {
            drmModeRmFB(drm_fd_, fb_id);
            drm_mode_destroy_dumb dreq{};
            dreq.handle = creq.handle;
            drmIoctl(drm_fd_, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
            return false;
        }

        std::memset(map, 0, creq.size);
        b.handle = creq.handle;
        b.fb_id = fb_id;
        b.pitch = creq.pitch;
        b.size = creq.size;
        b.map = static_cast<uint8_t*>(map);
        return true;
    };

    auto free_one = [&](DumbBuf& b) {
        if (b.map) {
            ::munmap(b.map, b.size);
            b.map = nullptr;
        }
        if (b.fb_id) {
            drmModeRmFB(drm_fd_, b.fb_id);
            b.fb_id = 0;
        }
        if (b.handle) {
            drm_mode_destroy_dumb dreq{};
            dreq.handle = b.handle;
            drmIoctl(drm_fd_, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
            b.handle = 0;
        }
        b.pitch = 0;
        b.size = 0;
    };

    if (!alloc_one(dumb_[0])) return false;
    if (!alloc_one(dumb_[1])) {
        std::fprintf(stderr, "[w10m-drm] warning: second dumb buffer allocation failed; single-buffer fallback\n");
        dumb_pageflip_ok_ = false;
    } else {
        dumb_pageflip_ok_ = true;
    }

    if (drmModeSetCrtc(drm_fd_, crtc_id_, dumb_[0].fb_id, 0, 0, &conn_id_, 1,
                       static_cast<drmModeModeInfo*>(mode_info_)) < 0) {
        free_one(dumb_[1]);
        free_one(dumb_[0]);
        return false;
    }
    setcrtc_count_.fetch_add(1, std::memory_order_relaxed);
    dumb_front_ = 0;
    pending_front_ = 0;
    flip_pending_ = false;
    prev_dirty_valid_ = false;
    dumb_bars_dirty_[0] = false;
    dumb_bars_dirty_[1] = false;
    dumb_pageflip_warned_ = false;
    return true;
}

void DrmDisplay::shutdown() {
    if (src_map_) {
        ::munmap(src_map_, src_map_len_);
        src_map_ = nullptr;
        src_map_len_ = 0;
    }
    if (src_fd_ >= 0) {
        ::close(src_fd_);
        src_fd_ = -1;
    }
    if (egl_dpy_) {
        EGLDisplay dpy = static_cast<EGLDisplay>(egl_dpy_);
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (tex_id_) glDeleteTextures(1, &tex_id_);
        if (vbo_id_) glDeleteBuffers(1, &vbo_id_);
        if (prog_id_) glDeleteProgram(prog_id_);
        if (egl_surf_) eglDestroySurface(dpy, static_cast<EGLSurface>(egl_surf_));
        if (egl_ctx_) eglDestroyContext(dpy, static_cast<EGLContext>(egl_ctx_));
        eglTerminate(dpy);
        egl_dpy_ = egl_ctx_ = egl_surf_ = nullptr;
        tex_id_ = vbo_id_ = prog_id_ = 0;
    }
    if (prev_bo_) {
        if (prev_fb_) drmModeRmFB(drm_fd_, prev_fb_);
        gbm_surface_release_buffer(static_cast<gbm_surface*>(gbm_surf_), static_cast<gbm_bo*>(prev_bo_));
        prev_bo_ = nullptr;
        prev_fb_ = 0;
    }
    if (gbm_surf_) {
        gbm_surface_destroy(static_cast<gbm_surface*>(gbm_surf_));
        gbm_surf_ = nullptr;
    }
    if (gbm_dev_) {
        gbm_device_destroy(static_cast<gbm_device*>(gbm_dev_));
        gbm_dev_ = nullptr;
    }
    for (int i = 0; i < 2; ++i) {
        if (dumb_[i].map) {
            ::munmap(dumb_[i].map, dumb_[i].size);
            dumb_[i].map = nullptr;
        }
        if (dumb_[i].fb_id) {
            drmModeRmFB(drm_fd_, dumb_[i].fb_id);
            dumb_[i].fb_id = 0;
        }
        if (dumb_[i].handle) {
            drm_mode_destroy_dumb dreq{};
            dreq.handle = dumb_[i].handle;
            drmIoctl(drm_fd_, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
            dumb_[i].handle = 0;
        }
        dumb_[i].pitch = 0;
        dumb_[i].size = 0;
    }
    dumb_front_ = 0;
    pending_front_ = 0;
    flip_pending_ = false;
    prev_dirty_valid_ = false;
    if (saved_crtc_ && drm_fd_ >= 0) {
        auto* sc = static_cast<drmModeCrtc*>(saved_crtc_);
        drmModeSetCrtc(drm_fd_, sc->crtc_id, sc->buffer_id, sc->x, sc->y, &conn_id_, 1, &sc->mode);
        drmModeFreeCrtc(sc);
        saved_crtc_ = nullptr;
    }
    if (mode_info_) {
        delete static_cast<drmModeModeInfo*>(mode_info_);
        mode_info_ = nullptr;
    }
    if (drm_fd_ >= 0) {
        ::close(drm_fd_);
        drm_fd_ = -1;
    }
}

void DrmDisplay::set_display_mode(DisplayMode mode) {
    std::lock_guard<std::mutex> lk(mu_);
    mode_ = mode;
    compute_viewport();
    dumb_bars_dirty_[0] = true;
    dumb_bars_dirty_[1] = true;
    prev_dirty_valid_ = false;
    if (src_w_ > 0 && src_h_ > 0) {
        dirty_ = true;
        dirty_x0_ = 0;
        dirty_y0_ = 0;
        dirty_x1_ = src_w_;
        dirty_y1_ = src_h_;
    }
}

void DrmDisplay::compute_viewport() {
    const int sw = src_w_ > 0 ? src_w_ : 1440;
    const int sh = src_h_ > 0 ? src_h_ : 2560;
    vp_ = calc_viewport(mode_, panel_w_, panel_h_, sw, sh);
}

bool DrmDisplay::map_touch_for_mode(DisplayMode mode, int panel_w, int panel_h,
                                    int src_w, int src_h, int panel_x, int panel_y,
                                    int& w10m_x, int& w10m_y) {
    if (panel_w <= 0 || panel_h <= 0 || src_w <= 0 || src_h <= 0) return false;
    if (panel_x < 0 || panel_y < 0 || panel_x >= panel_w || panel_y >= panel_h) return false;
    const Viewport vp = calc_viewport(mode, panel_w, panel_h, src_w, src_h);
    const int rx = panel_x - vp.x;
    const int ry = panel_y - vp.y;
    if (mode == DisplayMode::Letterbox && (rx < 0 || ry < 0 || rx >= vp.w || ry >= vp.h)) {
        return false;  // ignore touches in black bars
    }
    w10m_x = std::clamp(static_cast<int>((static_cast<int64_t>(rx) * src_w + vp.w / 2) / vp.w), 0, src_w - 1);
    w10m_y = std::clamp(static_cast<int>((static_cast<int64_t>(ry) * src_h + vp.h / 2) / vp.h), 0, src_h - 1);
    return true;
}

bool DrmDisplay::map_touch(int panel_x, int panel_y, int& w10m_x, int& w10m_y) const {
    return map_touch_for_mode(mode_, panel_w_, panel_h_, src_w_, src_h_, panel_x, panel_y, w10m_x, w10m_y);
}

bool DrmDisplay::attach_frame_shm(int w, int h, int stride, int offset, int fd) {
    if (fd < 0 || w <= 0 || h <= 0 || stride < w * 4 || offset < 0) return false;
    std::lock_guard<std::mutex> lk(mu_);
    if (src_map_) {
        ::munmap(src_map_, src_map_len_);
        src_map_ = nullptr;
    }
    if (src_fd_ >= 0) ::close(src_fd_);

    const size_t len = static_cast<size_t>(offset) + static_cast<size_t>(stride) * static_cast<size_t>(h);
    void* map = ::mmap(nullptr, len, PROT_READ, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        ::close(fd);
        src_fd_ = -1;
        return false;
    }
    src_fd_ = fd;
    src_map_ = static_cast<uint8_t*>(map);
    src_map_len_ = len;
    src_w_ = w;
    src_h_ = h;
    src_stride_ = stride;
    src_offset_ = offset;
    compute_viewport();
    dirty_ = true;
    dirty_x0_ = 0;
    dirty_y0_ = 0;
    dirty_x1_ = w;
    dirty_y1_ = h;
    return true;
}

void DrmDisplay::mark_dirty(const DirtyRect& r) {
    std::lock_guard<std::mutex> lk(mu_);
    if (src_w_ <= 0 || src_h_ <= 0) return;
    int x0 = std::clamp(r.x, 0, src_w_);
    int y0 = std::clamp(r.y, 0, src_h_);
    int x1 = std::clamp(r.x + r.w, 0, src_w_);
    int y1 = std::clamp(r.y + r.h, 0, src_h_);
    if (x1 <= x0 || y1 <= y0) return;
    if (!dirty_) {
        dirty_ = true;
        dirty_x0_ = x0;
        dirty_y0_ = y0;
        dirty_x1_ = x1;
        dirty_y1_ = y1;
    } else {
        dirty_x0_ = std::min(dirty_x0_, x0);
        dirty_y0_ = std::min(dirty_y0_, y0);
        dirty_x1_ = std::max(dirty_x1_, x1);
        dirty_y1_ = std::max(dirty_y1_, y1);
    }
}

bool DrmDisplay::present_if_dirty() {
    if (!powered_ || !src_map_) return false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!dirty_) return false;
    }
    const bool ok = use_gles_ ? present_gles() : present_dumb();
    if (ok) present_count_.fetch_add(1, std::memory_order_relaxed);
    return ok;
}

bool DrmDisplay::dump_ppm(const std::string& path) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!src_map_ || src_w_ <= 0 || src_h_ <= 0) return false;
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", src_w_, src_h_);
    std::vector<uint8_t> row(static_cast<size_t>(src_w_) * 3);
    const uint8_t* src = src_map_ + src_offset_;
    for (int y = 0; y < src_h_; ++y) {
        const uint8_t* srow = src + static_cast<size_t>(y) * src_stride_;
        for (int x = 0; x < src_w_; ++x) {
            row[x * 3 + 0] = srow[x * 4 + 2];  // R
            row[x * 3 + 1] = srow[x * 4 + 1];  // G
            row[x * 3 + 2] = srow[x * 4 + 0];  // B
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool DrmDisplay::present_gles() {
    int x0, y0, x1, y1;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!dirty_) return false;
        x0 = dirty_x0_;
        y0 = dirty_y0_;
        x1 = dirty_x1_;
        y1 = dirty_y1_;
        dirty_ = false;
    }

    glBindTexture(GL_TEXTURE_2D, tex_id_);
    if (tex_w_ != src_w_ || tex_h_ != src_h_) {
        tex_w_ = src_w_;
        tex_h_ = src_h_;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex_w_, tex_h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        x0 = 0; y0 = 0; x1 = tex_w_; y1 = tex_h_;
    }

    const uint8_t* pixels = src_map_ + src_offset_;
    glPixelStorei(GL_UNPACK_ROW_LENGTH, src_stride_ / 4);
    for (int y = y0; y < y1; y += kBandRows) {
        const int h = std::min(kBandRows, y1 - y);
        const uint8_t* band = pixels + static_cast<size_t>(y) * src_stride_ + static_cast<size_t>(x0) * 4;
        glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y, x1 - x0, h, GL_RGBA, GL_UNSIGNED_BYTE, band);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    glViewport(0, 0, panel_w_, panel_h_);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    glViewport(vp_.x, panel_h_ - vp_.y - vp_.h, vp_.w, vp_.h);
    glUseProgram(prog_id_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_id_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<void*>(8));
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    eglSwapBuffers(static_cast<EGLDisplay>(egl_dpy_), static_cast<EGLSurface>(egl_surf_));

    gbm_bo* bo = gbm_surface_lock_front_buffer(static_cast<gbm_surface*>(gbm_surf_));
    if (!bo) return false;
    uint32_t handle = gbm_bo_get_handle(bo).u32;
    uint32_t pitch = gbm_bo_get_stride(bo);
    uint32_t fb_id = 0;
    if (drmModeAddFB(drm_fd_, mode_w_, mode_h_, 24, 32, pitch, handle, &fb_id) == 0) {
        drmModeSetCrtc(drm_fd_, crtc_id_, fb_id, 0, 0, &conn_id_, 1,
                       static_cast<drmModeModeInfo*>(mode_info_));
        setcrtc_count_.fetch_add(1, std::memory_order_relaxed);
        if (prev_bo_) {
            if (prev_fb_) drmModeRmFB(drm_fd_, prev_fb_);
            gbm_surface_release_buffer(static_cast<gbm_surface*>(gbm_surf_), static_cast<gbm_bo*>(prev_bo_));
        }
        prev_bo_ = bo;
        prev_fb_ = fb_id;
    } else {
        gbm_surface_release_buffer(static_cast<gbm_surface*>(gbm_surf_), bo);
        return false;
    }
    return true;
}

bool DrmDisplay::present_dumb() {
    Viewport vp;
    int back = 0;
    bool clear_bars = false;
    int src_w = 0, src_h = 0, src_stride = 0, src_offset = 0;
    int sy0_dirty = 0, sy1_dirty = 0;
    const uint8_t* src_base = nullptr;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (flip_pending_) return false;
        if (!dirty_ || !src_map_) return false;
        vp = vp_;
        src_w = src_w_;
        src_h = src_h_;
        src_stride = src_stride_;
        src_offset = src_offset_;
        src_base = src_map_;
        sy0_dirty = dirty_y0_;
        sy1_dirty = dirty_y1_;
        dirty_ = false;
        const bool can_flip = dumb_pageflip_ok_ && (dumb_[1].map != nullptr);
        back = can_flip ? (1 - dumb_front_) : dumb_front_;
        clear_bars = dumb_bars_dirty_[back];
        dumb_bars_dirty_[back] = false;
    }

    timespec ts0{};
    clock_gettime(CLOCK_MONOTONIC, &ts0);
    const uint64_t t_start_ns = static_cast<uint64_t>(ts0.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts0.tv_nsec);

    DumbBuf& dst = dumb_[back];
    if (!dst.map) return false;
    if (clear_bars) {
        std::memset(dst.map, 0, dst.size);
    }

    const int dy0 = std::max(0, vp.y);
    const int dy1 = std::min(panel_h_, vp.y + vp.h);
    const int dx0 = std::max(0, vp.x);
    const int dx1 = std::min(panel_w_, vp.x + vp.w);

    // Map dirty source rows to panel rows, then union with previous frame's dirty rows
    // so both alternating dumb buffers stay strictly coherent without copying all 2960 rows.
    int cur_py0 = dy0, cur_py1 = dy1;
    if (src_h > 0 && vp.h > 0) {
        const int m0 = vp.y + static_cast<int>(static_cast<int64_t>(sy0_dirty) * vp.h / src_h) - 2;
        const int m1 = vp.y + static_cast<int>(static_cast<int64_t>(sy1_dirty) * vp.h / src_h) + 3;
        clamp_row_range(m0, m1, dy0, dy1, cur_py0, cur_py1);
    }
    int copy_y0 = cur_py0, copy_y1 = cur_py1;
    if (clear_bars || !prev_dirty_valid_ || !dumb_[1].map) {
        copy_y0 = dy0;
        copy_y1 = dy1;
    } else if (back != dumb_front_) {
        copy_y0 = std::min(copy_y0, prev_py0_);
        copy_y1 = std::max(copy_y1, prev_py1_);
        clamp_row_range(copy_y0, copy_y1, dy0, dy1, copy_y0, copy_y1);
    }

    const uint8_t* src = src_base + src_offset;
    const bool fast_row = can_row_memcpy(vp, src_w, panel_w_);
    for (int py = copy_y0; py < copy_y1; ++py) {
        const int sy = std::clamp((py - vp.y) * src_h / vp.h, 0, src_h - 1);
        const uint32_t* srow = reinterpret_cast<const uint32_t*>(src + static_cast<size_t>(sy) * src_stride);
        uint32_t* drow = reinterpret_cast<uint32_t*>(dst.map + static_cast<size_t>(py) * dst.pitch);
        if (fast_row) {
            std::memcpy(drow, srow, static_cast<size_t>(panel_w_) * 4);
        } else {
            for (int px = dx0; px < dx1; ++px) {
                const int sx = std::clamp((px - vp.x) * src_w / vp.w, 0, src_w - 1);
                drow[px] = srow[sx];  // both BGRX / XRGB8888 little-endian (0x00RRGGBB)
            }
        }
    }

    prev_py0_ = cur_py0;
    prev_py1_ = cur_py1;
    prev_dirty_valid_ = true;

    if (dumb_pageflip_ok_ && dumb_[1].map && back != dumb_front_) {
        int rc = drmModePageFlip(drm_fd_, crtc_id_, dst.fb_id, DRM_MODE_PAGE_FLIP_EVENT, this);
        if (rc == 0) {
            std::lock_guard<std::mutex> lk(mu_);
            pending_front_ = back;
            flip_pending_ = true;
            flip_start_ns_ = t_start_ns;
            pageflip_count_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (errno == EBUSY || errno == EINVAL || errno == EACCES) {
            // Transient (e.g. DPMS off / flip in flight): keep pageflip enabled and retry later.
            std::lock_guard<std::mutex> lk(mu_);
            dirty_ = true;
            dirty_y0_ = std::min(dirty_y0_, sy0_dirty);
            dirty_y1_ = std::max(dirty_y1_, sy1_dirty);
            prev_dirty_valid_ = false;
            return false;
        }
        if (!dumb_pageflip_warned_) {
            std::fprintf(stderr, "[w10m-drm] drmModePageFlip unsupported (errno=%d), falling back to dirtyfb\n", errno);
            dumb_pageflip_warned_ = true;
        }
        dumb_pageflip_ok_ = false;
        std::memcpy(dumb_[dumb_front_].map, dst.map, std::min(dumb_[dumb_front_].size, dst.size));
    }

    drmModeClip clip{0, static_cast<uint16_t>(copy_y0), static_cast<uint16_t>(panel_w_),
                     static_cast<uint16_t>(std::max(1, copy_y1 - copy_y0))};
    drmModeDirtyFB(drm_fd_, dumb_[dumb_front_].fb_id, &clip, 1);
    dirtyfb_count_.fetch_add(1, std::memory_order_relaxed);
    timespec ts1{};
    clock_gettime(CLOCK_MONOTONIC, &ts1);
    const uint64_t t_end_ns = static_cast<uint64_t>(ts1.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts1.tv_nsec);
    record_frame_ms(static_cast<double>(t_end_ns - t_start_ns) / 1e6);
    return true;
}

void DrmDisplay::handle_drm_event() {
    if (drm_fd_ < 0 || !flip_pending_) return;
    drmEventContext ev{};
    ev.version = DRM_EVENT_CONTEXT_VERSION;
    ev.page_flip_handler = [](int, unsigned, unsigned, unsigned, void* data) {
        auto* self = static_cast<DrmDisplay*>(data);
        timespec ts1{};
        clock_gettime(CLOCK_MONOTONIC, &ts1);
        const uint64_t t_end_ns = static_cast<uint64_t>(ts1.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts1.tv_nsec);
        if (self->flip_start_ns_ && t_end_ns >= self->flip_start_ns_) {
            self->record_frame_ms(static_cast<double>(t_end_ns - self->flip_start_ns_) / 1e6);
        }
        std::lock_guard<std::mutex> lk(self->mu_);
        self->dumb_front_ = self->pending_front_;
        self->flip_pending_ = false;
    };
    drmHandleEvent(drm_fd_, &ev);
}

bool DrmDisplay::dump_panel_ppm(const std::string& path) {
    std::lock_guard<std::mutex> lk(mu_);
    const DumbBuf& front = dumb_[dumb_front_];
    if (!front.map || panel_w_ <= 0 || panel_h_ <= 0) return dump_ppm(path);
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", panel_w_, panel_h_);
    std::vector<uint8_t> row(static_cast<size_t>(panel_w_) * 3);
    for (int y = 0; y < panel_h_; ++y) {
        const uint8_t* srow = front.map + static_cast<size_t>(y) * front.pitch;
        for (int x = 0; x < panel_w_; ++x) {
            row[x * 3 + 0] = srow[x * 4 + 2];
            row[x * 3 + 1] = srow[x * 4 + 1];
            row[x * 3 + 2] = srow[x * 4 + 0];
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

void DrmDisplay::set_power(bool on) {
    if (powered_ == on) return;
    powered_ = on;
    if (on) {
        if (drm_fd_ >= 0 && dpms_prop_)
            drmModeConnectorSetProperty(drm_fd_, conn_id_, dpms_prop_, DRM_MODE_DPMS_ON);
        apply_backlight(true);
        std::lock_guard<std::mutex> lk(mu_);
        flip_pending_ = false;
        prev_dirty_valid_ = false;
        if (src_w_ > 0 && src_h_ > 0) {
            dirty_ = true;
            dirty_x0_ = 0;
            dirty_y0_ = 0;
            dirty_x1_ = src_w_;
            dirty_y1_ = src_h_;
        }
    } else {
        apply_backlight(false);
        if (drm_fd_ >= 0 && dpms_prop_)
            drmModeConnectorSetProperty(drm_fd_, conn_id_, dpms_prop_, DRM_MODE_DPMS_OFF);
        std::lock_guard<std::mutex> lk(mu_);
        flip_pending_ = false;
    }
}

}  // namespace ztos::w10m
