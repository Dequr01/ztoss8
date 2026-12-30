#include "camera_bridge.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <libv4l2.h>
#include <libv4lconvert.h>
#include <linux/videodev2.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace ztos::w10m {

namespace {

uint64_t now_boottime_100ns() {
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return (static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts.tv_nsec)) / 100ULL;
}

inline uint8_t* cam_place_ptr(CameraShared* s, size_t idx) {
    return reinterpret_cast<uint8_t*>(s) + kCamPicturesAt + idx * kCamPlaceBytes;
}

}  // namespace

CameraBridge::~CameraBridge() {
    shutdown();
}

void CameraBridge::init(SocketClient* sock) {
    sock_ = sock;
    discover();
}

void CameraBridge::discover() {
    cams_.clear();
    DIR* d = ::opendir("/dev");
    if (!d) return;
    std::vector<std::string> nodes;
    while (dirent* e = ::readdir(d)) {
        if (std::strncmp(e->d_name, "video", 5) == 0) {
            nodes.push_back(std::string("/dev/") + e->d_name);
        }
    }
    ::closedir(d);
    std::sort(nodes.begin(), nodes.end());

    for (const auto& path : nodes) {
        if (cams_.size() >= 2) break;
        int fd = v4l2_open(path.c_str(), O_RDWR | O_NONBLOCK);
        if (fd < 0) continue;

        v4l2_capability cap{};
        if (v4l2_ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
            v4l2_close(fd);
            continue;
        }
        const uint32_t caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
        if (!(caps & V4L2_CAP_VIDEO_CAPTURE)) {
            v4l2_close(fd);
            continue;
        }

        CamInfo ci;
        ci.dev_path = path;
        std::string card(reinterpret_cast<const char*>(cap.card));
        if (card.find("front") != std::string::npos || card.find("Front") != std::string::npos) {
            ci.facing = 1;
        } else {
            ci.facing = static_cast<int>(cams_.size());
        }

        // Default portable fallback sizes; probe if driver enumerates discrete ones.
        v4l2_fmtdesc fdesc{};
        fdesc.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        for (fdesc.index = 0; v4l2_ioctl(fd, VIDIOC_ENUM_FMT, &fdesc) == 0; ++fdesc.index) {
            v4l2_frmsizeenum fsz{};
            fsz.pixel_format = fdesc.pixelformat;
            for (fsz.index = 0; v4l2_ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fsz) == 0; ++fsz.index) {
                if (fsz.type == V4L2_FRMSIZE_TYPE_DISCRETE) {
                    const int w = static_cast<int>(fsz.discrete.width);
                    const int h = static_cast<int>(fsz.discrete.height);
                    if (w >= 320 && h >= 240 && w <= 1920 && h <= 1440) {
                        std::pair<int, int> sz{w, h};
                        if (std::find(ci.sizes.begin(), ci.sizes.end(), sz) == ci.sizes.end())
                            ci.sizes.push_back(sz);
                    }
                }
            }
        }
        if (ci.sizes.empty()) {
            ci.sizes = {{1280, 720}, {640, 480}};
        }
        std::sort(ci.sizes.begin(), ci.sizes.end(), [](const auto& a, const auto& b) {
            return (a.first * a.second) > (b.first * b.second);
        });
        if (ci.sizes.size() > 8) ci.sizes.resize(8);
        cams_.push_back(std::move(ci));
        v4l2_close(fd);
    }
    std::fprintf(stderr, "[w10m-cam] discovered %zu V4L2 capture device(s)\n", cams_.size());
}

void CameraBridge::report_caps() {
    if (!sock_) return;
    sock_->send_camera_perm(1);  // auto-granted on Linux host
    sock_->send_orientation(0);

    std::ostringstream os;
    os << "C " << cams_.size();
    for (const auto& c : cams_) {
        os << "; " << c.facing << " " << c.turn;
        for (const auto& sz : c.sizes) os << " " << sz.first << "x" << sz.second;
    }
    sock_->send_camera_caps(os.str());
}

void CameraBridge::handle_request(const CameraReq& req, int fd) {
    if (req.ask_permission) {
        if (sock_) sock_->send_camera_perm(1);
        return;
    }
    if (fd >= 0) {
        std::lock_guard<std::mutex> lk(mu_);
        if (shm_) {
            ::munmap(shm_, kCamSize);
            shm_ = nullptr;
        }
        if (shm_fd_ >= 0) ::close(shm_fd_);
        void* map = ::mmap(nullptr, kCamSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map != MAP_FAILED) {
            shm_fd_ = fd;
            shm_ = static_cast<CameraShared*>(map);
        } else {
            ::close(fd);
            shm_fd_ = -1;
        }
    }

    stop_.store(true);
    if (th_.joinable()) th_.join();

    if (req.stream == 0) {
        active_stream_.store(0);
        if (sock_) sock_->send_camera_state(0, 0);
        return;
    }

    stop_.store(false);
    active_stream_.store(req.stream);
    th_ = std::thread(&CameraBridge::stream_loop, this, req.stream, req.facing,
                      req.width ? req.width : 1280, req.height ? req.height : 720, req.fps);
}

void CameraBridge::stream_loop(uint32_t stream, uint32_t facing, uint32_t w, uint32_t h, uint32_t fps) {
    if (cams_.empty()) {
        if (sock_) sock_->send_camera_state(stream, 2);  // failed
        return;
    }
    const CamInfo* ci = &cams_[0];
    for (const auto& c : cams_) {
        if (static_cast<uint32_t>(c.facing) == facing) { ci = &c; break; }
    }

    int fd = v4l2_open(ci->dev_path.c_str(), O_RDWR);
    if (fd < 0) {
        if (sock_) sock_->send_camera_state(stream, 2);
        return;
    }

    v4l2_format src_fmt{};
    src_fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    src_fmt.fmt.pix.width = w;
    src_fmt.fmt.pix.height = h;
    src_fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
    src_fmt.fmt.pix.field = V4L2_FIELD_NONE;
    v4l2_ioctl(fd, VIDIOC_S_FMT, &src_fmt);

    const uint32_t out_w = src_fmt.fmt.pix.width;
    const uint32_t out_h = src_fmt.fmt.pix.height;
    const size_t nv12_bytes = static_cast<size_t>(out_w) * out_h * 3 / 2;
    if (nv12_bytes > kCamPlaceBytes) {
        v4l2_close(fd);
        if (sock_) sock_->send_camera_state(stream, 2);
        return;
    }

    v4l2_format dst_fmt = src_fmt;
    dst_fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
    v4lconvert_data* conv = v4lconvert_create(fd);

    std::vector<uint8_t> raw(std::max<size_t>(src_fmt.fmt.pix.sizeimage, nv12_bytes));
    if (sock_) sock_->send_camera_state(stream, 1);  // streaming

    const uint32_t frame_us = fps ? (1000000u / fps) : 33333u;
    while (!stop_.load()) {
        ssize_t n = v4l2_read(fd, raw.data(), raw.size());
        if (n <= 0) {
            ::usleep(10000);
            continue;
        }
        std::lock_guard<std::mutex> lk(mu_);
        if (!shm_ || shm_->magic != kCameraMagic) break;

        const uint64_t pic_num = next_pic_num_++;
        const size_t slot = static_cast<size_t>((pic_num - 1) % kCamPlaces);
        CamPicture& p = shm_->places[slot];
        p.number.store(0, std::memory_order_release);
        uint8_t* dst = cam_place_ptr(shm_, slot);

        if (src_fmt.fmt.pix.pixelformat == V4L2_PIX_FMT_NV12 && static_cast<size_t>(n) >= nv12_bytes) {
            std::memcpy(dst, raw.data(), nv12_bytes);
        } else if (conv) {
            int cr = v4lconvert_convert(conv, &src_fmt, &dst_fmt,
                                        raw.data(), static_cast<int>(n),
                                        dst, static_cast<int>(nv12_bytes));
            if (cr < 0) continue;
        } else {
            continue;
        }

        p.taken = now_boottime_100ns();
        p.stream = stream;
        p.width = out_w;
        p.height = out_h;
        p.bytes = static_cast<uint32_t>(nv12_bytes);
        p.number.store(pic_num, std::memory_order_release);
        shm_->written.store(pic_num, std::memory_order_release);
        shm_->turn.fetch_add(1, std::memory_order_release);

        ::usleep(frame_us / 4);
    }

    if (conv) v4lconvert_destroy(conv);
    v4l2_close(fd);
    if (sock_) sock_->send_camera_state(stream, 0);
}

void CameraBridge::shutdown() {
    stop_.store(true);
    if (th_.joinable()) th_.join();
    std::lock_guard<std::mutex> lk(mu_);
    if (shm_) {
        ::munmap(shm_, kCamSize);
        shm_ = nullptr;
    }
    if (shm_fd_ >= 0) {
        ::close(shm_fd_);
        shm_fd_ = -1;
    }
}

}  // namespace ztos::w10m
