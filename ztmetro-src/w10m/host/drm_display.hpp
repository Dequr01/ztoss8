// Direct DRM/KMS + GBM/EGL/GLES 3.0 display presenter with dumb-buffer CPU fallback.
// Auto-discovers primary connected DRM card and backlight sysfs entry (zero device hardcoding).
#pragma once

#include "protocol.hpp"

#include <cstdint>
#include <mutex>
#include <string>

namespace ztos::w10m {

struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;  // panel coordinates of the scaled W10M image
};

class DrmDisplay {
public:
    DrmDisplay() = default;
    ~DrmDisplay();

    DrmDisplay(const DrmDisplay&) = delete;
    DrmDisplay& operator=(const DrmDisplay&) = delete;

    // Auto-scans /dev/dri/card* for a connected KMS output.
    bool init();
    void shutdown();

    // Attach PNTF shared memory framebuffer received from pocketnt.
    bool attach_frame_shm(int w, int h, int stride, int offset, int fd);
    void mark_dirty(const DirtyRect& r);

    // Present latest dirty frame if needed (non-blocking if nothing changed).
    bool present_if_dirty();

    // Screen sleep / wake (DRM DPMS + /sys/class/backlight/*).
    void set_power(bool on);
    bool is_powered() const { return powered_; }

    int panel_width() const { return panel_w_; }
    int panel_height() const { return panel_h_; }
    Viewport viewport() const { return vp_; }

    // Map raw panel touch coordinate -> W10M surface coordinate (returns false if outside viewport).
    bool map_touch(int panel_x, int panel_y, int& w10m_x, int& w10m_y) const;

    uint64_t present_count() const { return present_count_; }
    bool dump_ppm(const std::string& path);

    const std::string& backend_name() const { return backend_; }

private:
    bool init_gles();
    bool init_dumb();
    bool present_gles();
    bool present_dumb();
    void compute_viewport();
    void find_backlight();
    void apply_backlight(bool on);

    int drm_fd_ = -1;
    uint32_t conn_id_ = 0;
    uint32_t crtc_id_ = 0;
    uint32_t dpms_prop_ = 0;
    uint32_t mode_w_ = 0, mode_h_ = 0;
    void* mode_info_ = nullptr;  // drmModeModeInfo*
    void* saved_crtc_ = nullptr; // drmModeCrtc*

    int panel_w_ = 1440, panel_h_ = 2560;
    int src_w_ = 0, src_h_ = 0, src_stride_ = 0, src_offset_ = 0;
    uint8_t* src_map_ = nullptr;
    size_t src_map_len_ = 0;
    int src_fd_ = -1;

    Viewport vp_{};
    bool powered_ = true;
    bool use_gles_ = false;
    std::string backend_;

    // Backlight sysfs
    std::string bl_path_;
    int bl_max_ = 0;
    int bl_saved_ = 0;

    // Dumb-buffer fallback state
    uint32_t dumb_handle_ = 0;
    uint32_t dumb_fb_ = 0;
    uint32_t dumb_pitch_ = 0;
    uint64_t dumb_size_ = 0;
    uint8_t* dumb_map_ = nullptr;

    // GBM/EGL/GLES state (opaque pointers to keep header clean)
    void* gbm_dev_ = nullptr;
    void* gbm_surf_ = nullptr;
    void* egl_dpy_ = nullptr;
    void* egl_ctx_ = nullptr;
    void* egl_surf_ = nullptr;
    void* prev_bo_ = nullptr;
    uint32_t prev_fb_ = 0;
    uint32_t tex_id_ = 0;
    uint32_t prog_id_ = 0;
    uint32_t vbo_id_ = 0;
    int tex_w_ = 0, tex_h_ = 0;

    // Dirty tracking
    std::mutex mu_;
    bool dirty_ = false;
    int dirty_x0_ = 0, dirty_y0_ = 0, dirty_x1_ = 0, dirty_y1_ = 0;
    std::atomic<uint64_t> present_count_{0};
};

}  // namespace ztos::w10m
