// ztos-w10m-host — Thin headless ARM64 Linux hardware middle layer for Windows 10 Mobile.
// Replaces Android host app (display, input, power/lock, PipeWire audio, V4L2 camera,
// Wi-Fi/battery/TZ, unified folders, .appx sideload portal, and localhost daemon IPC bridge).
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
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace {

volatile sig_atomic_t g_stop = 0;
volatile sig_atomic_t g_shot = 0;

void handle_signal(int) {
    g_stop = 1;
}

void handle_usr1(int) {
    g_shot = 1;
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

    // 2. Hex/clipboard helpers
    if (hex_encode("Hi") != "4869" || escape_clipboard("a\\b\nc") != "a\\\\b\\nc") {
        std::fprintf(stderr, "[self-test] FAIL encoding helpers\n");
        ++fails;
    }

    // 3. IPC route dispatch smoke test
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

    // 4. Negative .w10p header check
    if (inspect_w10p_pack("/nonexistent/test.w10p").valid) {
        std::fprintf(stderr, "[self-test] FAIL w10p missing check\n");
        ++fails;
    }

    if (fails == 0) {
        std::printf("[ztos-w10m-host] self-test PASS\n");
        return 0;
    }
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    using namespace ztos::w10m;

    std::string session = "ztos-w10m";
    std::string data_dir = "/var/lib/ztos-w10m";
    std::string drive_override;
    std::string pocketnt_bin = "/usr/local/bin/pocketnt";
    bool spawn_kernel = true;
    uint16_t ipc_port = 47100;
    uint16_t portal_port = 8080;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--self-test") return run_self_test();
        if (a == "--help" || a == "-h") {
            std::printf("Usage: ztos-w10m-host [--session NAME] [--dir PATH] [--kernel BIN] [--no-spawn] [--self-test]\n");
            return 0;
        }
        if (a == "--session" && i + 1 < argc) session = argv[++i];
        else if (a == "--dir" && i + 1 < argc) data_dir = argv[++i];
        else if (a == "--root" && i + 1 < argc) drive_override = argv[++i];
        else if (a == "--kernel" && i + 1 < argc) pocketnt_bin = argv[++i];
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

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
    std::signal(SIGUSR1, handle_usr1);

    StorageBridge storage;
    storage.setup_unified_folders(drive_dir, home_dir);

    DrmDisplay display;
    if (!display.init()) {
        std::fprintf(stderr, "[w10m-host] warning: DRM display unavailable; continuing headless\n");
    }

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
            ::setenv("POCKETNT_SCREEN_SIZE", "1440x2560", 0);
            ::setenv("POCKETNT_GPU", "0", 0);
            ::setenv("POCKETNT_PROCESSES", "0", 0);  // no Android 32-process limit on Linux
            ::execl(pocketnt_bin.c_str(), pocketnt_bin.c_str(),
                    "--boot",
                    "--root", drive_dir.c_str(),
                    "--session", session.c_str(),
                    "--log", log_path.c_str(),
                    nullptr);
            std::perror("[w10m-host] exec pocketnt failed");
            _exit(127);
        }
        std::fprintf(stderr, "[w10m-host] spawned %s (pid=%d, session=%s)\n",
                     pocketnt_bin.c_str(), child, session.c_str());
    }

    if (!sock.connect_session(session, 15000)) {
        std::fprintf(stderr, "[w10m-host] failed to connect to session @%s\n", session.c_str());
        if (child > 0) ::kill(child, SIGTERM);
        return 1;
    }

    // Wire power button -> toggle screen DPMS/backlight AND forward HID Power to W10M lockscreen.
    input.set_power_callback([&](bool down) {
        sock.send_power(down);
        if (down) {
            display.set_power(!display.is_powered());
        }
    });

    // Wire incoming cellular calls -> wake display & launch Phone+ inside W10M.
    ipc.set_incoming_call_cb([&](const std::string& number) {
        display.set_power(true);
        sock.send_launch("C:\\Programs\\W10M\\W10M.PhonePlus\\phoneplus.exe",
                         number.empty() ? std::vector<std::string>{"incoming"}
                                        : std::vector<std::string>{"incoming", number});
    });

    // Wire sideload portal -> install .appx/.msix/.xap inside W10M.
    storage.start_portal(drive_dir, portal_port, [&](const std::string& win_path) {
        sock.send_launch("C:\\Windows\\System32\\pntshell.exe", {"install", win_path});
    });

    input.start(&display, &sock);
    camera.init(&sock);
    phone.start(&sock);
    ipc.start(ipc_port);

    // Send initial surface dimensions + hardware capabilities.
    sock.send_size(1440, 2560);
    camera.report_caps();
    phone.force_sync_all();

    HostCallbacks cb;
    cb.on_frame_shm = [&](int w, int h, int stride, int offset, int fd) {
        display.attach_frame_shm(w, h, stride, offset, fd);
    };
    cb.on_dirty = [&](const DirtyRect& r) {
        display.mark_dirty(r);
    };
    cb.on_audio_out = [&](bool playing, int fd) {
        audio.attach_speaker(fd, playing);
    };
    cb.on_volume_louder = [&]() {
        [[maybe_unused]] int rc = std::system("wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ 5%+ >/dev/null 2>&1 &");
    };
    cb.on_audio_in = [&](bool recording, int fd) {
        audio.attach_mic(fd, recording);
    };
    cb.on_camera = [&](const CameraReq& req, int fd) {
        camera.handle_request(req, fd);
    };
    cb.on_vibrate = [&](int strength) {
        input.set_vibration(strength);
    };
    cb.on_shell_action = [&](const std::string& verb, const std::string& arg) {
        if (verb == "W") phone.handle_wifi_action(arg);
    };
    cb.on_exit = [&](bool /*restart*/) {
        g_stop = 1;
        sock.stop();
    };

    std::thread sock_th([&]() { sock.run_loop(cb); g_stop = 1; });

    const std::string stats_path = data_dir + "/host-stats.txt";
    const std::string shot_path = data_dir + "/screenshot.ppm";
    int loops = 0;
    while (!g_stop) {
        if (g_shot) {
            g_shot = 0;
            if (display.dump_ppm(shot_path))
                std::fprintf(stderr, "[w10m-host] screenshot saved: %s\n", shot_path.c_str());
        }
        if (!display.present_if_dirty()) {
            ::usleep(4000);
        }
        if (++loops % 1000 == 0) {
            if (FILE* sf = std::fopen(stats_path.c_str(), "w")) {
                std::fprintf(sf, "presents=%llu backend=%s panel=%dx%d powered=%d\n",
                             static_cast<unsigned long long>(display.present_count()),
                             display.backend_name().c_str(),
                             display.panel_width(), display.panel_height(),
                             display.is_powered() ? 1 : 0);
                std::fclose(sf);
            }
        }
    }

    sock.send_shutdown();
    sock.stop();
    if (sock_th.joinable()) sock_th.join();
    ipc.stop();
    phone.stop();
    camera.shutdown();
    audio.shutdown();
    input.stop();
    storage.stop();
    display.shutdown();

    if (child > 0) {
        ::waitpid(child, nullptr, 0);
    }
    return 0;
}
