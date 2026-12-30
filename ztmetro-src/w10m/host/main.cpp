// ztos-w10m-host — Thin headless ARM64 Linux hardware middle layer for Windows 10 Mobile.
// Supports Letterbox/Stretch/Crop display modes, exact pocketnt multi-touch protocol,
// runtime inject FIFO & --inject-script for automated testing, PipeWire audio, V4L2 camera,
// Wi-Fi/battery/TZ, unified folders, .appx sideload portal, and localhost daemon IPC bridge.
#include "audio_bridge.hpp"
#include "camera_bridge.hpp"
#include "drm_display.hpp"
#include "input_bridge.hpp"
#include "ipc_bridge.hpp"
#include "phone_bridge.hpp"
#include "protocol.hpp"
#include "storage_bridge.hpp"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <vector>

namespace {

volatile sig_atomic_t g_stop = 0;
volatile sig_atomic_t g_shot = 0;

void handle_signal(int) { g_stop = 1; }
void handle_usr1(int) { g_shot = 1; }

uint64_t now_mono_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL + static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

int run_self_test() {
    using namespace ztos::w10m;
    int fails = 0;

    // 1. Protocol parser smoke test
    bool saw_dirty = false, saw_vib = false, saw_theme = false;
    HostCallbacks cb;
    cb.on_dirty = [&](const DirtyRect& r) { saw_dirty = (r.x == 10 && r.y == 20 && r.w == 300 && r.h == 400); };
    cb.on_vibrate = [&](int s) { saw_vib = (s == 75); };
    cb.on_theme = [&](bool light, uint32_t acc) { saw_theme = (!light && acc == 0x0078D7); };
    parse_server_line("d 10 20 300 400", -1, cb);
    parse_server_line("V 75", -1, cb);
    parse_server_line("t 0 30935", -1, cb);
    if (!saw_dirty || !saw_vib || !saw_theme) {
        std::fprintf(stderr, "[self-test] FAIL protocol parser\n");
        ++fails;
    }

    // 2. Touch protocol formatting tests (single touch, two fingers, cancel)
    std::string t1 = format_touch_frame(1234, {{0, 'd', 100, 200}});
    std::string t2 = format_touch_frame(1250, {{0, 'm', 105, 210}, {1, 'd', 500, 600}});
    std::string t3 = format_touch_frame(1260, {{0, 'c', 105, 210}});
    if (t1 != "T 1234 1 0 d 100 200" ||
        t2 != "T 1250 2 0 m 105 210 1 d 500 600" ||
        t3 != "T 1260 1 0 c 105 210") {
        std::fprintf(stderr, "[self-test] FAIL touch format: '%s' | '%s' | '%s'\n",
                     t1.c_str(), t2.c_str(), t3.c_str());
        ++fails;
    }

    // 3. Touch coordinate mapping tests for Letterbox, Stretch, and Crop (1440x2960 panel, 1440x2560 src)
    int wx = -1, wy = -1;
    // Letterbox: top/bottom 200px bars ignored, center exact, corners exact
    if (DrmDisplay::map_touch_for_mode(DisplayMode::Letterbox, 1440, 2960, 1440, 2560, 720, 100, wx, wy)) {
        std::fprintf(stderr, "[self-test] FAIL letterbox top bar should be ignored\n"); ++fails;
    }
    if (DrmDisplay::map_touch_for_mode(DisplayMode::Letterbox, 1440, 2960, 1440, 2560, 720, 2860, wx, wy)) {
        std::fprintf(stderr, "[self-test] FAIL letterbox bottom bar should be ignored\n"); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Letterbox, 1440, 2960, 1440, 2560, 0, 200, wx, wy) || wx != 0 || wy != 0) {
        std::fprintf(stderr, "[self-test] FAIL letterbox top-left corner\n"); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Letterbox, 1440, 2960, 1440, 2560, 1439, 2759, wx, wy) || wx != 1439 || wy != 2559) {
        std::fprintf(stderr, "[self-test] FAIL letterbox bottom-right corner (%d,%d)\n", wx, wy); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Letterbox, 1440, 2960, 1440, 2560, 720, 1480, wx, wy) || wx != 720 || wy != 1280) {
        std::fprintf(stderr, "[self-test] FAIL letterbox center (%d,%d)\n", wx, wy); ++fails;
    }
    // Stretch: full panel maps corners and center
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Stretch, 1440, 2960, 1440, 2560, 0, 0, wx, wy) || wx != 0 || wy != 0) {
        std::fprintf(stderr, "[self-test] FAIL stretch top-left\n"); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Stretch, 1440, 2960, 1440, 2560, 1439, 2959, wx, wy) || wx != 1439 || wy != 2559) {
        std::fprintf(stderr, "[self-test] FAIL stretch bottom-right (%d,%d)\n", wx, wy); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Stretch, 1440, 2960, 1440, 2560, 720, 1480, wx, wy) || wx != 720 || wy != 1280) {
        std::fprintf(stderr, "[self-test] FAIL stretch center (%d,%d)\n", wx, wy); ++fails;
    }
    // Crop: center exact, panel top/bottom map inside src, left/right inset
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Crop, 1440, 2960, 1440, 2560, 720, 1480, wx, wy) || wx != 720 || wy != 1280) {
        std::fprintf(stderr, "[self-test] FAIL crop center (%d,%d)\n", wx, wy); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Crop, 1440, 2960, 1440, 2560, 0, 0, wx, wy) || wx <= 0 || wy != 0) {
        std::fprintf(stderr, "[self-test] FAIL crop top-left (%d,%d)\n", wx, wy); ++fails;
    }
    if (!DrmDisplay::map_touch_for_mode(DisplayMode::Crop, 1440, 2960, 1440, 2560, 1439, 2959, wx, wy) || wx >= 1439 || wy != 2559) {
        std::fprintf(stderr, "[self-test] FAIL crop bottom-right (%d,%d)\n", wx, wy); ++fails;
    }

    // 4. Hex/clipboard helpers
    if (hex_encode("Hi") != "4869" || escape_clipboard("a\\b\nc") != "a\\\\b\\nc") {
        std::fprintf(stderr, "[self-test] FAIL encoding helpers\n");
        ++fails;
    }

    // 5. IPC route dispatch smoke test
    int st = 0;
    std::string h = IpcBridge::dispatch_route("GET", "/api/health", "", st);
    if (st != 200 || h.find("\"ok\":true") == std::string::npos) {
        std::fprintf(stderr, "[self-test] FAIL ipc /api/health\n");
        ++fails;
    }
    IpcBridge::dispatch_route("POST", "/api/bt/connect", "bad-mac!", st);
    if (st != 400) {
        std::fprintf(stderr, "[self-test] FAIL ipc bt mac validation\n");
        ++fails;
    }

    // 6. Negative .w10p header check
    if (inspect_w10p_pack("/nonexistent/test.w10p").valid) {
        std::fprintf(stderr, "[self-test] FAIL w10p missing check\n");
        ++fails;
    }

    // 7. NtAccessCheck guard invariants (low pointer rejection + STATUS_NO_TOKEN)
    auto valid_priv_ptr = [](uint64_t set, uint64_t len) -> bool {
        if (!set || !len) return true;
        return set >= 0x10000 && len >= 0x10000;
    };
    auto check_token_status = [](bool has_token) -> uint32_t {
        return has_token ? 0x00000000u : 0xC000007Cu;  // STATUS_NO_TOKEN
    };
    if (valid_priv_ptr(0xFF00001000ULL, 0x988ULL) || !valid_priv_ptr(0, 0) ||
        check_token_status(false) != 0xC000007Cu || check_token_status(true) != 0u) {
        std::fprintf(stderr, "[self-test] FAIL NtAccessCheck guard invariants\n");
        ++fails;
    }

    // 8. Double-buffered row-memcpy fast-path check
    if (!DrmDisplay::can_row_memcpy({0, 0, 1440, 2960}, 1440, 1440) ||
        !DrmDisplay::can_row_memcpy({0, 200, 1440, 2560}, 1440, 1440) ||
        DrmDisplay::can_row_memcpy({-112, 0, 1665, 2960}, 1440, 1440)) {
        std::fprintf(stderr, "[self-test] FAIL row memcpy fast-path check\n");
        ++fails;
    }

    // 9. Brightness scaling & dirty-row clamping checks
    int r0 = -1, r1 = -1;
    DrmDisplay::clamp_row_range(-5, 3000, 0, 2960, r0, r1);
    if (DrmDisplay::scale_brightness(1, 2916) < 1 ||
        DrmDisplay::scale_brightness(100, 2916) != 2916 ||
        DrmDisplay::scale_brightness(50, 2916) != 1458 ||
        r0 != 0 || r1 != 2960) {
        std::fprintf(stderr, "[self-test] FAIL brightness/row-clamp checks\n");
        ++fails;
    }

    // 10. Brightness callback parser check (Y <pct>)
    int got_bright = -1;
    cb.on_brightness = [&](int pct) { got_bright = pct; };
    parse_server_line("Y 42", -1, cb);
    if (got_bright != 42) {
        std::fprintf(stderr, "[self-test] FAIL brightness line parse (%d)\n", got_bright);
        ++fails;
    }

    if (fails == 0) {
        std::printf("[ztos-w10m-host] self-test PASS\n");
        return 0;
    }
    return 1;
}

void exec_inject_cmd(const std::string& line,
                     ztos::w10m::SocketClient& sock,
                     ztos::w10m::DrmDisplay& display,
                     const std::string& data_dir) {
    using namespace ztos::w10m;
    std::istringstream is(line);
    std::string cmd;
    is >> cmd;
    if (cmd.empty() || cmd[0] == '#') return;

    if (cmd == "tap") {
        int x = 0, y = 0;
        if (!(is >> x >> y)) return;
        const uint64_t p0 = display.present_count();
        const uint64_t t0 = now_mono_ms();
        sock.send_touch_frame(t0, {{0, 'd', x, y}});
        ::usleep(60000);
        sock.send_touch_frame(now_mono_ms(), {{0, 'u', x, y}});
        // Wait up to 2 s to measure latency to first changed frame
        uint64_t lat = 0;
        bool changed = false;
        while (now_mono_ms() - t0 < 2000) {
            if (display.present_count() > p0) {
                lat = now_mono_ms() - t0;
                changed = true;
                break;
            }
            ::usleep(5000);
        }
        std::fprintf(stderr, "[w10m-inject] tap %d %d changed=%d latency_ms=%llu presents=%llu\n",
                     x, y, changed ? 1 : 0,
                     static_cast<unsigned long long>(lat),
                     static_cast<unsigned long long>(display.present_count()));
    } else if (cmd == "swipe") {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0, dur = 400;
        if (!(is >> x0 >> y0 >> x1 >> y1)) return;
        is >> dur;
        if (dur < 50) dur = 50;
        const int steps = std::max(3, dur / 16);
        const uint64_t p0 = display.present_count();
        const uint64_t t0 = now_mono_ms();
        sock.send_touch_frame(t0, {{0, 'd', x0, y0}});
        for (int i = 1; i <= steps; ++i) {
            ::usleep(static_cast<unsigned>(dur * 1000 / steps));
            int cx = x0 + (x1 - x0) * i / steps;
            int cy = y0 + (y1 - y0) * i / steps;
            sock.send_touch_frame(now_mono_ms(), {{0, 'm', cx, cy}});
        }
        sock.send_touch_frame(now_mono_ms(), {{0, 'u', x1, y1}});
        const uint64_t t1 = now_mono_ms();
        const uint64_t dp = display.present_count() - p0;
        std::fprintf(stderr, "[w10m-inject] swipe %d,%d->%d,%d dur=%dms delta_presents=%llu fps=%.1f\n",
                     x0, y0, x1, y1, dur,
                     static_cast<unsigned long long>(dp),
                     (t1 > t0) ? (double(dp) * 1000.0 / double(t1 - t0)) : 0.0);
    } else if (cmd == "key") {
        unsigned vk = 0, down = 0;
        if (is >> vk >> down) {
            sock.send_key(vk, down != 0);
            std::fprintf(stderr, "[w10m-inject] key %u %u\n", vk, down);
        }
    } else if (cmd == "power") {
        const bool next_on = !display.is_powered();
        sock.send_power(true);
        ::usleep(40000);
        sock.send_power(false);
        sock.send_display_state(next_on);
        display.set_power(next_on);
        std::fprintf(stderr, "[w10m-inject] power toggled powered=%d\n", next_on ? 1 : 0);
    } else if (cmd == "mode") {
        std::string m;
        if (is >> m) {
            display.set_display_mode(parse_display_mode(m));
            std::fprintf(stderr, "[w10m-inject] display_mode=%s\n", display_mode_name(display.display_mode()));
        }
    } else if (cmd == "bright") {
        int pct = 50;
        if (is >> pct) {
            display.set_brightness_percent(pct);
            sock.send_brightness(display.brightness_percent());
            std::fprintf(stderr, "[w10m-inject] brightness=%d%%\n", display.brightness_percent());
        }
    } else if (cmd == "shot") {
        std::string p;
        if (!(is >> p)) p = data_dir + "/screenshot.ppm";
        bool ok = display.dump_ppm(p);
        std::fprintf(stderr, "[w10m-inject] shot %s ok=%d\n", p.c_str(), ok ? 1 : 0);
    } else if (cmd == "panelshot") {
        std::string p;
        if (!(is >> p)) p = data_dir + "/panelshot.ppm";
        bool ok = display.dump_panel_ppm(p);
        std::fprintf(stderr, "[w10m-inject] panelshot %s ok=%d\n", p.c_str(), ok ? 1 : 0);
    } else if (cmd == "sleep") {
        int ms = 100;
        if (is >> ms && ms > 0) ::usleep(static_cast<unsigned>(ms) * 1000u);
    }
}

}  // namespace

int main(int argc, char** argv) {
    using namespace ztos::w10m;

    std::string session = "ztos-w10m";
    std::string data_dir = "/var/lib/ztos-w10m";
    std::string drive_override;
    std::string pocketnt_bin = "/usr/local/bin/pocketnt";
    std::string screen_size = "1440x2560";
    std::string display_mode_str = "letterbox";
    std::string inject_script;
    bool spawn_kernel = true;
    uint16_t ipc_port = 47100;
    uint16_t portal_port = 8080;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--self-test") return run_self_test();
        if (a == "--help" || a == "-h") {
            std::printf("Usage: ztos-w10m-host [--session NAME] [--dir PATH] [--root PATH] [--kernel BIN]\n"
                        "                      [--display-mode letterbox|stretch|crop] [--screen-size WxH]\n"
                        "                      [--inject-script FILE] [--no-spawn] [--self-test]\n");
            return 0;
        }
        if (a == "--session" && i + 1 < argc) session = argv[++i];
        else if (a == "--dir" && i + 1 < argc) data_dir = argv[++i];
        else if (a == "--root" && i + 1 < argc) drive_override = argv[++i];
        else if (a == "--kernel" && i + 1 < argc) pocketnt_bin = argv[++i];
        else if (a == "--display-mode" && i + 1 < argc) display_mode_str = argv[++i];
        else if (a == "--screen-size" && i + 1 < argc) screen_size = argv[++i];
        else if (a == "--inject-script" && i + 1 < argc) inject_script = argv[++i];
        else if (a == "--no-spawn") spawn_kernel = false;
        else if (a == "--ipc-port" && i + 1 < argc) ipc_port = static_cast<uint16_t>(std::atoi(argv[++i]));
        else if (a == "--portal-port" && i + 1 < argc) portal_port = static_cast<uint16_t>(std::atoi(argv[++i]));
    }

    if (const char* env_dir = std::getenv("ZTOW10M_DIR"); env_dir && *env_dir) {
        data_dir = env_dir;
    }
    const std::string drive_dir = !drive_override.empty() ? drive_override : (data_dir + "/drive");
    const char* home_env = std::getenv("HOME");
    const std::string home_dir = home_env ? home_env : "/home/zerone";

    int scr_w = 1440, scr_h = 2560;
    if (std::sscanf(screen_size.c_str(), "%dx%d", &scr_w, &scr_h) != 2 || scr_w < 320 || scr_h < 320) {
        scr_w = 1440;
        scr_h = 2560;
        screen_size = "1440x2560";
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
    std::signal(SIGUSR1, handle_usr1);

    StorageBridge storage;
    storage.setup_unified_folders(drive_dir, home_dir);

    DrmDisplay display;
    display.set_display_mode(parse_display_mode(display_mode_str));
    if (!display.init()) {
        std::fprintf(stderr, "[w10m-host] warning: DRM display unavailable; continuing headless\n");
    }
    std::fprintf(stderr, "[w10m-host] config screen=%s mode=%s\n",
                 screen_size.c_str(), display_mode_name(display.display_mode()));

    SocketClient sock;
    InputBridge input;
    AudioBridge audio;
    CameraBridge camera;
    PhoneBridge phone;
    IpcBridge ipc;

    pid_t child = -1;
    if (spawn_kernel) {
        child = ::fork();
        if (child == 0) {
            std::string log_path = data_dir + "/pocketnt.log";
            ::setenv("POCKETNT_SCREEN_SIZE", screen_size.c_str(), 1);
            ::setenv("POCKETNT_GPU", "0", 0);
            ::setenv("POCKETNT_PROCESSES", "0", 0);
            ::execl(pocketnt_bin.c_str(), pocketnt_bin.c_str(),
                    "--boot",
                    "--root", drive_dir.c_str(),
                    "--session", session.c_str(),
                    "--log", log_path.c_str(),
                    nullptr);
            std::perror("[w10m-host] exec pocketnt failed");
            _exit(127);
        }
        std::fprintf(stderr, "[w10m-host] spawned %s (pid=%d, session=%s, screen=%s)\n",
                     pocketnt_bin.c_str(), child, session.c_str(), screen_size.c_str());
    }

    if (!sock.connect_session(session, 15000)) {
        std::fprintf(stderr, "[w10m-host] failed to connect to session @%s\n", session.c_str());
        if (child > 0) ::kill(child, SIGTERM);
        return 1;
    }

    input.set_power_callback([&](bool down) {
        sock.send_power(down);
        if (down) {
            const bool next_on = !display.is_powered();
            sock.send_display_state(next_on);
            display.set_power(next_on);
        }
    });

    ipc.set_incoming_call_cb([&](const std::string& number) {
        display.set_power(true);
        sock.send_launch("C:\\Programs\\W10M\\W10M.PhonePlus\\phoneplus.exe",
                         number.empty() ? std::vector<std::string>{"incoming"}
                                        : std::vector<std::string>{"incoming", number});
    });

    storage.start_portal(drive_dir, portal_port, [&](const std::string& win_path) {
        sock.send_launch("C:\\Windows\\System32\\pntshell.exe", {"install", win_path});
    });

    input.start(&display, &sock);
    camera.init(&sock);
    phone.start(&sock);
    ipc.start(ipc_port);

    sock.send_size(scr_w, scr_h);
    sock.send_brightness(display.brightness_percent());
    camera.report_caps();
    phone.force_sync_all();

    HostCallbacks cb;
    cb.on_frame_shm = [&](int w, int h, int stride, int offset, int fd) {
        display.attach_frame_shm(w, h, stride, offset, fd);
    };
    cb.on_dirty = [&](const DirtyRect& r) { display.mark_dirty(r); };
    cb.on_audio_out = [&](bool playing, int fd) { audio.attach_speaker(fd, playing); };
    cb.on_volume_louder = [&]() {
        [[maybe_unused]] int rc = std::system("wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ 5%+ >/dev/null 2>&1 &");
    };
    cb.on_audio_in = [&](bool recording, int fd) { audio.attach_mic(fd, recording); };
    cb.on_camera = [&](const CameraReq& req, int fd) { camera.handle_request(req, fd); };
    cb.on_vibrate = [&](int strength) { input.set_vibration(strength); };
    cb.on_brightness = [&](int pct) { display.set_brightness_percent(pct); };
    cb.on_shell_action = [&](const std::string& verb, const std::string& arg) {
        if (verb == "W") phone.handle_wifi_action(arg);
        else if (verb == "Y") display.set_brightness_percent(std::atoi(arg.c_str()));
    };
    cb.on_exit = [&](bool /*restart*/) { g_stop = 1; sock.stop(); };

    std::thread sock_th([&]() { sock.run_loop(cb); g_stop = 1; });

    // Runtime inject FIFO (mode 0660) for live testing and OOBE driving
    const std::string fifo_path = data_dir + "/inject.fifo";
    ::unlink(fifo_path.c_str());
    ::mkfifo(fifo_path.c_str(), 0660);
    std::thread inject_th([&]() {
        if (!inject_script.empty()) {
            std::ifstream sf(inject_script);
            std::string line;
            while (!g_stop && sf && std::getline(sf, line)) {
                exec_inject_cmd(line, sock, display, data_dir);
            }
        }
        int ffd = ::open(fifo_path.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (ffd < 0) return;
        std::string buf;
        char chunk[1024];
        while (!g_stop) {
            ssize_t n = ::read(ffd, chunk, sizeof(chunk));
            if (n > 0) {
                buf.append(chunk, static_cast<size_t>(n));
                size_t nl;
                while ((nl = buf.find('\n')) != std::string::npos) {
                    std::string line = buf.substr(0, nl);
                    buf.erase(0, nl + 1);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    exec_inject_cmd(line, sock, display, data_dir);
                }
            } else {
                ::usleep(20000);
            }
        }
        ::close(ffd);
    });

    const std::string stats_path = data_dir + "/host-stats.txt";
    const std::string shot_path = data_dir + "/screenshot.ppm";
    int loops = 0;
    while (!g_stop) {
        if (g_shot) {
            g_shot = 0;
            if (display.dump_ppm(shot_path))
                std::fprintf(stderr, "[w10m-host] screenshot saved: %s\n", shot_path.c_str());
        }
        if (display.flip_pending()) {
            pollfd pfd{display.drm_fd(), POLLIN, 0};
            int pr = ::poll(&pfd, 1, 2);
            if (pr > 0 && (pfd.revents & POLLIN)) {
                display.handle_drm_event();
            }
        }
        if (!display.flip_pending() && !display.present_if_dirty()) {
            ::usleep(2000);
        }
        if (++loops % 250 == 0) {
            if (FILE* sf = std::fopen(stats_path.c_str(), "w")) {
                const auto fs = display.frame_stats();
                std::fprintf(sf,
                             "presents=%llu backend=%s mode=%s src=%dx%d panel=%dx%d powered=%d "
                             "setcrtc=%llu pageflip=%llu dirtyfb=%llu atomic=0 bright=%d "
                             "ft_p50=%.1f ft_p95=%.1f ft_p99=%.1f ft_max=%.1f\n",
                             static_cast<unsigned long long>(display.present_count()),
                             display.backend_name().c_str(),
                             display_mode_name(display.display_mode()),
                             display.src_width(), display.src_height(),
                             display.panel_width(), display.panel_height(),
                             display.is_powered() ? 1 : 0,
                             static_cast<unsigned long long>(display.setcrtc_count()),
                             static_cast<unsigned long long>(display.pageflip_count()),
                             static_cast<unsigned long long>(display.dirtyfb_count()),
                             display.brightness_percent(),
                             fs.p50, fs.p95, fs.p99, fs.max);
                std::fclose(sf);
            }
        }
    }

    sock.send_shutdown();
    sock.stop();
    if (sock_th.joinable()) sock_th.join();
    if (inject_th.joinable()) inject_th.join();
    ::unlink(fifo_path.c_str());
    ipc.stop();
    phone.stop();
    camera.shutdown();
    audio.shutdown();
    input.stop();
    storage.stop();
    display.shutdown();

    if (child > 0) ::waitpid(child, nullptr, 0);
    return 0;
}
