// ztOS W10M Host — Wire protocol & shared memory layouts for pocketnt.
// Device-agnostic: connects to pocketnt's abstract Unix stream socket (--session NAME).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ztos::w10m {

// Must match kernel/src/win32k/host.hpp
constexpr uint32_t kFrameMagic = 0x46544E50;  // "PNTF"
constexpr uint64_t kFrameHeader = 4096;

struct FrameHeader {
    uint32_t magic;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    std::atomic<uint64_t> frames;
};

// Must match kernel/driver/common/sound.hpp
constexpr uint32_t kSpeakerMagic = 0x4B505350;  // "PSPK"
constexpr uint32_t kAudioRate = 48000;
constexpr uint32_t kAudioRingFrames = 16384;
constexpr uint32_t kAudioRingAt = 4096;

struct AudioFrame {
    int16_t left;
    int16_t right;
};

struct SpeakerShared {
    uint32_t magic, version, rate, frames;
    std::atomic<uint32_t> full;
    alignas(64) std::atomic<uint64_t> written;
    std::atomic<uint64_t> from;
    std::atomic<uint32_t> running;
    std::atomic<uint32_t> turn;
    alignas(64) std::atomic<uint64_t> read;
    std::atomic<uint64_t> read_at;
    std::atomic<uint32_t> reader;
    std::atomic<uint32_t> latency;
    std::atomic<uint32_t> missing;
};
constexpr uint32_t kSpeakerSize = kAudioRingAt + kAudioRingFrames * sizeof(AudioFrame);

// Must match kernel/driver/common/microphone.hpp
constexpr uint32_t kMicMagic = 0x43494D50;  // "PMIC"

struct MicShared {
    uint32_t magic, version, rate, frames;
    alignas(64) std::atomic<uint64_t> read;
    std::atomic<uint32_t> running;
    std::atomic<uint32_t> turn;
    alignas(64) std::atomic<uint64_t> written;
    std::atomic<uint64_t> written_at;
    std::atomic<uint32_t> writer;
};
constexpr uint32_t kMicSize = kAudioRingAt + kAudioRingFrames * sizeof(AudioFrame);

// Must match kernel/driver/common/camera.hpp
constexpr uint32_t kCameraMagic = 0x4D414350;  // "PCAM"
constexpr uint32_t kCamPlaces = 4;
constexpr uint32_t kCamPlaceBytes = 4u << 20;
constexpr uint32_t kCamPicturesAt = 4096;
constexpr uint32_t kCamSize = kCamPicturesAt + kCamPlaces * kCamPlaceBytes;

struct CamPicture {
    std::atomic<uint64_t> number;
    uint64_t taken;
    uint32_t stream;
    uint32_t width;
    uint32_t height;
    uint32_t bytes;
};

struct CameraShared {
    uint32_t magic, version;
    std::atomic<uint32_t> turn;
    std::atomic<uint64_t> written;
    uint32_t pad[2];
    CamPicture places[kCamPlaces];
};

struct DirtyRect {
    int x = 0, y = 0, w = 0, h = 0;
};

struct CameraReq {
    uint32_t stream = 0;
    uint32_t facing = 0;  // 0 back, 1 front
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 30;
    bool ask_permission = false;
};

// Parsed messages from pocketnt -> host
struct HostCallbacks {
    std::function<void(int w, int h, int stride, int offset, int fd)> on_frame_shm;
    std::function<void(const DirtyRect& r)> on_dirty;
    std::function<void(bool playing, int fd)> on_audio_out;
    std::function<void()> on_volume_louder;
    std::function<void(bool recording, int fd)> on_audio_in;
    std::function<void(const CameraReq& req, int fd)> on_camera;
    std::function<void(int strength)> on_vibrate;
    std::function<void(int pct)> on_brightness;
    std::function<void(bool light, uint32_t accent_rgb)> on_theme;
    std::function<void(const std::string& verb, const std::string& arg)> on_shell_action;
    std::function<void(bool restart)> on_exit;
};

struct TouchPoint {
    int id = 0;
    char state = 'd';  // 'd' down, 'm' move, 'u' up, 'c' cancel
    int x = 0;
    int y = 0;
};

// Format a touch frame matching pocketnt win32k/rim.cpp touch_line():
//   T <ms> <count> [<id> <d|m|u|c> <x> <y>]...
std::string format_touch_frame(uint64_t ms, const std::vector<TouchPoint>& pts);

// Helper: parse a single text line from pocketnt (returns false if unrecognized).
bool parse_server_line(const std::string& line, int attached_fd, const HostCallbacks& cb);

// Hex-encode UTF-8 string (used by W Wi-Fi network lines).
std::string hex_encode(const std::string& s);

// Escape clipboard text (\ and \n).
std::string escape_clipboard(const std::string& s);

class SocketClient {
public:
    SocketClient() = default;
    ~SocketClient();

    SocketClient(const SocketClient&) = delete;
    SocketClient& operator=(const SocketClient&) = delete;

    // Connect to abstract Unix socket @<name>, retrying until timeout_ms expires.
    bool connect_session(const std::string& session_name, int timeout_ms = 15000);
    void close();
    bool is_connected() const { return fd_ >= 0; }

    // Blocking pump; returns when socket disconnects or stop() is called.
    void run_loop(const HostCallbacks& cb);
    void stop();

    // Thread-safe line senders (host -> pocketnt).
    bool send_line(const std::string& line);
    bool send_size(int w, int h);
    bool send_touch_frame(uint64_t ms, const std::vector<TouchPoint>& pts);
    bool send_pointer(int x, int y, uint32_t buttons);
    bool send_key(uint32_t vk, bool down);
    bool send_power(bool down);
    bool send_display_state(bool on);
    bool send_lock_pulse();
    bool send_battery(int percent, bool plugged, bool charging);
    bool send_brightness(int percent);
    bool send_timezone(const std::string& iana_tz);
    bool send_network(const std::string& kind, bool metered, bool validated,
                      const std::string& iface, uint32_t change);
    bool send_ril_status(int sim_present, int reg_state, int rssi_dbm,
                         const std::string& op_name, const std::string& imei);
    bool send_wifi_list(bool on, const std::vector<std::string>& encoded_entries);
    bool send_camera_caps(const std::string& line);
    bool send_camera_state(uint32_t stream, uint32_t state);
    bool send_camera_perm(int state);
    bool send_orientation(int degrees);
    bool send_launch(const std::string& program, const std::vector<std::string>& args = {});
    bool send_shutdown();

private:
    int fd_ = -1;
    std::atomic<bool> stop_{false};
    void* mu_ = nullptr;
};

}  // namespace ztos::w10m
