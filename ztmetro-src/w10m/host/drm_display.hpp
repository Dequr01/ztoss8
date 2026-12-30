// Direct DRM/KMS + GBM/EGL/GLES 3.0 display presenter with dumb-buffer CPU fallback.
// Supports Letterbox, Stretch, and Crop display modes with exact matching touch mapping.
#pragma once

#include "protocol.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace ztos::w10m {

enum class DisplayMode {
    Letterbox,  // aspect-fit centered, black bars, touches in bars ignored
    Stretch,    // fill entire panel (slight aspect stretch)
    Crop,       // aspect-fill centered, edges cropped to fill panel
};

DisplayMode parse_display_mode(const std::string& name);
const char* display_mode_name(DisplayMode m);

struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;  // panel destination rect of W10M surface (may exceed panel for Crop)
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

    void set_display_mode(DisplayMode mode);
    DisplayMode display_mode() const { return mode_; }

    // Attach PNTF shared memory framebuffer received from pocketnt.
    bool attach_frame_shm(int w, int h, int stride, int offset, int fd);
    void mark_dirty(const DirtyRect& r);

    // Present latest dirty frame if needed (non-blocking; coalesces while a flip is in flight).
    bool present_if_dirty();

    // Non-blocking async vblank page-flip completion support for the main event loop.
    int drm_fd() const { return drm_fd_; }
    bool flip_pending() const { return flip_pending_; }
    void handle_drm_event();

    // Screen sleep / wake (DRM DPMS + /sys/class/backlight/*).
    void set_power(bool on);
    bool is_powered() const { return powered_; }

    // Panel brightness control (1..100% mapped onto 1..max_brightness).
    void set_brightness_percent(int pct);
    int brightness_percent() const;
    static int scale_brightness(int pct, int max_b);

    // Pure dirty-row union helper (public for unit/self-testing).
    static void clamp_row_range(int y0, int y1, int min_y, int max_y, int& out0, int& out1);

    // Frame-time percentiles (ms) over recent completed frames.
    struct FrameStats {
        double p50 = 0.0, p95 = 0.0, p99 = 0.0, max = 0.0;
    };
    FrameStats frame_stats() const;

    int panel_width() const { return panel_w_; }
    int panel_height() const { return panel_h_; }
    int src_width() const { return src_w_; }
    int src_height() const { return src_h_; }
    Viewport viewport() const { return vp_; }

    // Pure coordinate mapping helper (public for unit/self-testing).
    static bool map_touch_for_mode(DisplayMode mode, int panel_w, int panel_h,
                                   int src_w, int src_h, int panel_x, int panel_y,
                                   int& w10m_x, int& w10m_y);

    // Pure row-memcpy fast-path check (public for unit/self-testing).
    static bool can_row_memcpy(const Viewport& vp, int src_w, int panel_w) {
        return vp.x == 0 && vp.w == src_w && vp.w == panel_w;
    }

    // Map raw panel touch coordinate -> W10M surface coordinate (returns false if in black bars).
    bool map_touch(int panel_x, int panel_y, int& w10m_x, int& w10m_y) const;

    uint64_t present_count() const { return present_count_.load(std::memory_order_relaxed); }
    uint64_t setcrtc_count() const { return setcrtc_count_.load(std::memory_order_relaxed); }
    uint64_t pageflip_count() const { return pageflip_count_.load(std::memory_order_relaxed); }
    uint64_t dirtyfb_count() const { return dirtyfb_count_.load(std::memory_order_relaxed); }
    bool dump_ppm(const std::string& path);
    bool dump_panel_ppm(const std::string& path);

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

    DisplayMode mode_ = DisplayMode::Letterbox;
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
    std::atomic<int> bl_pct_{50};

    // Double-buffered dumb-buffer fallback state (async vblank page-flip, dirty-row copy)
    struct DumbBuf {
        uint32_t handle = 0;
        uint32_t fb_id = 0;
        uint32_t pitch = 0;
        uint64_t size = 0;
        uint8_t* map = nullptr;
    };
    DumbBuf dumb_[2]{};
    int dumb_front_ = 0;
    int pending_front_ = 0;
    bool flip_pending_ = false;
    bool prev_dirty_valid_ = false;
    int prev_py0_ = 0, prev_py1_ = 0;
    bool dumb_bars_dirty_[2] = {true, true};
    bool dumb_pageflip_ok_ = true;
    bool dumb_pageflip_warned_ = false;
    uint64_t flip_start_ns_ = 0;

    // GBM/EGL/GLES state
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
    std::atomic<uint64_t> setcrtc_count_{0};
    std::atomic<uint64_t> pageflip_count_{0};
    std::atomic<uint64_t> dirtyfb_count_{0};

    mutable std::mutex ft_mu_;
    double ft_ring_[120]{};
    size_t ft_idx_ = 0;
    size_t ft_count_ = 0;
    void record_frame_ms(double ms);
};

}  // namespace ztos::w10m
