// Between Android's cameras and Windows': what our media source (driver/camera) asks the kernel (src/nt/camera.cpp), and
// the memory with the pictures. They are put there by the app (crates/w10m-camera), or in tests by the session's host.
//
// Windows' side can only read the memory. Whoever fills it writes one picture after the other into the next place, says so in
// `written`, adds 1 to `turn` and wakes who waits for that. A picture is good for whoever has copied it before the last but
// one after it was begun. When a stream ends the memory is given back: no picture stays.
#pragma once
#include <stdint.h>

#include <atomic>

namespace camera {

constexpr uint32_t kMagic = 0x4D414350;  // "PCAM"
constexpr uint32_t kVersion = 1;
constexpr uint32_t kPlaces = 4;
constexpr uint32_t kPlace = 4u << 20;       // bytes for each: 1920 x 1440 in NV12 fits
constexpr uint32_t kPicturesAt = 4096;
constexpr uint32_t kSize = kPicturesAt + kPlaces * kPlace;
constexpr uint32_t kMostCameras = 2, kMostSizes = 24;  // camera 0 is on the back, 1 on the side of the screen

struct Picture {
    std::atomic<uint64_t> number;  // from 1 on, counted through all streams; 0 while it is being written
    uint64_t taken;                // CLOCK_BOOTTIME in 100 ns, as Windows' performance counter has it
    uint32_t stream;               // which one it belongs to
    uint32_t width, height;        // NV12, rows without gaps
    uint32_t bytes;
};
struct Shared {
    uint32_t magic, version, places, place;  // set by the kernel, once
    alignas(64) std::atomic<uint64_t> written;  // the number of the last picture
    std::atomic<uint32_t> turn;                 // a futex: something is new
    alignas(64) Picture pictures[kPlaces];      // number n is in n % kPlaces
};
static_assert(sizeof(Shared) <= kPicturesAt && std::atomic<uint64_t>::is_always_lock_free);

inline uint32_t place_of(uint64_t number) { return kPicturesAt + static_cast<uint32_t>(number % kPlaces) * kPlace; }

// ---- the device \Device\PntCamera ----------------------------------------------------------------

struct Size {
    uint16_t width, height;
};
struct Description {
    uint32_t front;  // 1: on the side of the screen
    uint32_t turn;   // by how many degrees clockwise a picture has to be turned to be upright on the phone held upright
    uint32_t count;
    Size sizes[kMostSizes];
};
struct Wish {
    uint32_t camera, width, height, rate;
};
struct Stream {
    uint64_t memory;  // where it is for the caller: a Shared
    uint32_t stream;
    uint32_t reserved;
};
enum class State : uint32_t {
    None,
    Asked,    // Android has not opened the camera yet, or has closed it while the app is not in front
    Runs,
    Denied,   // the user does not want it
    Lost,     // Android gave the camera to somebody else, or it failed
};
struct News {
    uint64_t written;
    State state;
    uint32_t reserved;
};

constexpr uint32_t code(uint32_t n) { return 0x00220000 | (0x880 + n) << 2; }
constexpr uint32_t kDescribe = code(0);  // {uint32_t camera} -> Description
constexpr uint32_t kOpen = code(1);      // {uint32_t camera} -> {uint32_t: 0 the user is being asked (it has waited 100 ms), 1 it may be used}; or it fails
constexpr uint32_t kStart = code(2);     // Wish -> Stream; fails while another one runs
constexpr uint32_t kWait = code(3);      // {uint64_t the last picture seen} -> News, after 100 ms at the latest. While nobody asks this the camera rests.
constexpr uint32_t kStop = code(4);
constexpr uint32_t kPosition = code(5);  // -> {uint32_t: by how many degrees clockwise the phone is turned from upright: 0, 90, 180, 270}

}  // namespace camera
