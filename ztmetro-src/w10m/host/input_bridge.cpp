#include "input_bridge.hpp"

#include "drm_display.hpp"
#include "protocol.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libinput.h>
#include <libudev.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ztos::w10m {

namespace {

uint64_t mono_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL + static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

int open_restricted(const char* path, int flags, void*) {
    int fd = ::open(path, flags | O_CLOEXEC);
    return fd < 0 ? -errno : fd;
}

void close_restricted(int fd, void*) {
    if (fd >= 0) ::close(fd);
}

const libinput_interface kIf = {open_restricted, close_restricted};

bool has_ff_rumble(int fd) {
    unsigned long bits[(FF_CNT + 8 * sizeof(unsigned long) - 1) / (8 * sizeof(unsigned long))] = {};
    if (::ioctl(fd, EVIOCGBIT(EV_FF, sizeof(bits)), bits) < 0) return false;
    auto test = [&](unsigned bit) {
        return (bits[bit / (8 * sizeof(unsigned long))] >> (bit % (8 * sizeof(unsigned long)))) & 1UL;
    };
    return test(FF_RUMBLE) || test(FF_CONSTANT) || test(FF_PERIODIC);
}

uint32_t linux_key_to_vk(uint32_t code) {
    switch (code) {
    case KEY_VOLUMEUP:   return 0xAF;  // VK_VOLUME_UP
    case KEY_VOLUMEDOWN: return 0xAE;  // VK_VOLUME_DOWN
    case KEY_MUTE:       return 0xAD;  // VK_VOLUME_MUTE
    case KEY_BACK:       return 0xA6;  // VK_BROWSER_BACK
    case KEY_HOMEPAGE:   return 0x5B;  // VK_LWIN (Start)
    case KEY_MENU:       return 0x5D;  // VK_APPS
    case KEY_ENTER:      return 0x0D;
    case KEY_ESC:        return 0x1B;
    case KEY_BACKSPACE:  return 0x08;
    case KEY_SPACE:      return 0x20;
    case KEY_UP:         return 0x26;
    case KEY_DOWN:       return 0x28;
    case KEY_LEFT:       return 0x25;
    case KEY_RIGHT:      return 0x27;
    case KEY_PLAYPAUSE:  return 0xB3;
    case KEY_NEXTSONG:   return 0xB0;
    case KEY_PREVIOUSSONG: return 0xB1;
    case KEY_SLEEP:      return 0x5F;
    default:             return 0;
    }
}

}  // namespace

InputBridge::~InputBridge() {
    stop();
}

void InputBridge::find_haptics_device() {
    if (ff_fd_ >= 0) return;
    DIR* d = ::opendir("/dev/input");
    if (!d) return;
    while (dirent* e = ::readdir(d)) {
        if (std::strncmp(e->d_name, "event", 5) != 0) continue;
        std::string p = std::string("/dev/input/") + e->d_name;
        int fd = ::open(p.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) continue;
        if (has_ff_rumble(fd)) {
            ff_fd_ = fd;
            std::fprintf(stderr, "[w10m-input] haptics device: %s\n", p.c_str());
            break;
        }
        ::close(fd);
    }
    ::closedir(d);
}

void InputBridge::set_vibration(int strength) {
    if (strength == active_vib_) return;
    active_vib_ = strength;
    if (ff_fd_ < 0) return;

    if (strength <= 0) {
        if (ff_effect_id_ >= 0) {
            input_event stop_ev{};
            stop_ev.type = EV_FF;
            stop_ev.code = static_cast<uint16_t>(ff_effect_id_);
            stop_ev.value = 0;
            [[maybe_unused]] ssize_t n = ::write(ff_fd_, &stop_ev, sizeof(stop_ev));
        }
        return;
    }

    const uint16_t mag = static_cast<uint16_t>(std::clamp(strength, 0, 100) * 65535 / 100);
    ff_effect eff{};
    eff.type = FF_RUMBLE;
    eff.id = static_cast<int16_t>(ff_effect_id_);
    eff.replay.length = 1200;
    eff.replay.delay = 0;
    eff.u.rumble.strong_magnitude = mag;
    eff.u.rumble.weak_magnitude = static_cast<uint16_t>(mag / 2);

    if (::ioctl(ff_fd_, EVIOCSFF, &eff) == 0) {
        ff_effect_id_ = eff.id;
        input_event play{};
        play.type = EV_FF;
        play.code = static_cast<uint16_t>(ff_effect_id_);
        play.value = 1;
        [[maybe_unused]] ssize_t n = ::write(ff_fd_, &play, sizeof(play));
    }
}

void InputBridge::adjust_volume_screen_off(int delta_pct) {
    char cmd[128];
    const char* sign = delta_pct >= 0 ? "+" : "-";
    const int mag = std::abs(delta_pct);
    std::snprintf(cmd, sizeof(cmd),
                  "wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ %d%%%s >/dev/null 2>&1 &",
                  mag, sign);
    [[maybe_unused]] int rc = std::system(cmd);
}

bool InputBridge::start(DrmDisplay* display, SocketClient* sock) {
    stop();
    display_ = display;
    sock_ = sock;
    stop_.store(false);
    find_haptics_device();
    wake_fd_ = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    th_ = std::thread(&InputBridge::loop, this);
    return true;
}

void InputBridge::stop() {
    stop_.store(true);
    if (wake_fd_ >= 0) {
        uint64_t one = 1;
        [[maybe_unused]] ssize_t n = ::write(wake_fd_, &one, sizeof(one));
    }
    if (th_.joinable()) th_.join();
    if (wake_fd_ >= 0) {
        ::close(wake_fd_);
        wake_fd_ = -1;
    }
    if (ff_fd_ >= 0) {
        if (ff_effect_id_ >= 0) ::ioctl(ff_fd_, EVIOCRMFF, ff_effect_id_);
        ::close(ff_fd_);
        ff_fd_ = -1;
        ff_effect_id_ = -1;
    }
}

void InputBridge::flush_touch(int changed_slot, char changed_state, int cx, int cy) {
    if (!sock_) return;
    const uint64_t now = mono_ms();
    std::vector<TouchPoint> pts;
    {
        std::lock_guard<std::mutex> lk(touch_mu_);
        if (changed_state == 'd') {
            active_[changed_slot] = {cx, cy};
        } else if (changed_state == 'm') {
            if (active_.find(changed_slot) == active_.end()) return;
            active_[changed_slot] = {cx, cy};
            if (now - last_motion_ms_ < 8) return;  // coalesce motion to <=125 Hz
            last_motion_ms_ = now;
        } else {
            auto it = active_.find(changed_slot);
            if (it == active_.end()) return;
            cx = it->second.first;
            cy = it->second.second;
            active_.erase(it);
        }

        // Emit all currently active contacts plus the lifted/cancelled contact.
        for (const auto& [slot, xy] : active_) {
            char st = (slot == changed_slot) ? changed_state : 'm';
            pts.push_back({slot, st, xy.first, xy.second});
        }
        if (changed_state == 'u' || changed_state == 'c') {
            pts.push_back({changed_slot, changed_state, cx, cy});
        }
    }
    sock_->send_touch_frame(now, pts);
}

void InputBridge::loop() {
    udev* u = udev_new();
    if (!u) return;
    libinput* li = libinput_udev_create_context(&kIf, nullptr, u);
    if (!li) {
        udev_unref(u);
        return;
    }
    if (libinput_udev_assign_seat(li, "seat0") != 0) {
        std::fprintf(stderr, "[w10m-input] failed to assign seat0\n");
        libinput_unref(li);
        udev_unref(u);
        return;
    }

    const int li_fd = libinput_get_fd(li);
    pollfd pfds[2] = {
        {li_fd, POLLIN, 0},
        {wake_fd_, POLLIN, 0},
    };

    while (!stop_.load()) {
        int pr = ::poll(pfds, 2, -1);
        if (pr <= 0) continue;
        if (pfds[1].revents & POLLIN) break;

        libinput_dispatch(li);
        while (libinput_event* ev = libinput_get_event(li)) {
            const auto type = libinput_event_get_type(ev);

            if (type == LIBINPUT_EVENT_TOUCH_DOWN || type == LIBINPUT_EVENT_TOUCH_MOTION) {
                if (display_ && display_->is_powered()) {
                    auto* tev = libinput_event_get_touch_event(ev);
                    const int slot = std::clamp(libinput_event_touch_get_seat_slot(tev), 0, 9);
                    const int px = static_cast<int>(libinput_event_touch_get_x_transformed(tev, display_->panel_width()));
                    const int py = static_cast<int>(libinput_event_touch_get_y_transformed(tev, display_->panel_height()));
                    int wx = 0, wy = 0;
                    if (display_->map_touch(px, py, wx, wy)) {
                        flush_touch(slot, type == LIBINPUT_EVENT_TOUCH_DOWN ? 'd' : 'm', wx, wy);
                    }
                }
            } else if (type == LIBINPUT_EVENT_TOUCH_UP || type == LIBINPUT_EVENT_TOUCH_CANCEL) {
                auto* tev = libinput_event_get_touch_event(ev);
                const int slot = std::clamp(libinput_event_touch_get_seat_slot(tev), 0, 9);
                flush_touch(slot, type == LIBINPUT_EVENT_TOUCH_UP ? 'u' : 'c', 0, 0);
            } else if (type == LIBINPUT_EVENT_KEYBOARD_KEY) {
                auto* kev = libinput_event_get_keyboard_event(ev);
                const uint32_t code = libinput_event_keyboard_get_key(kev);
                const bool down = libinput_event_keyboard_get_key_state(kev) == LIBINPUT_KEY_STATE_PRESSED;

                if (code == KEY_POWER) {
                    if (on_power_) on_power_(down);
                } else if (code == KEY_VOLUMEUP || code == KEY_VOLUMEDOWN) {
                    // Always allow hardware volume keys — even with screen off!
                    if (display_ && !display_->is_powered()) {
                        if (down) adjust_volume_screen_off(code == KEY_VOLUMEUP ? 5 : -5);
                    } else if (sock_) {
                        sock_->send_key(linux_key_to_vk(code), down);
                    }
                } else if (display_ && display_->is_powered() && sock_) {
                    if (uint32_t vk = linux_key_to_vk(code)) {
                        sock_->send_key(vk, down);
                    }
                }
            }

            libinput_event_destroy(ev);
        }
    }

    libinput_unref(li);
    udev_unref(u);
}

}  // namespace ztos::w10m
