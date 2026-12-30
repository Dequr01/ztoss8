// The memory between the phone's microphone and Windows' sound: a ring of frames, the other way round than in sound.hpp.
//
// One side fills it at the pace of the microphone: the app (crates/w10m-sound), or in tests the session's host. The other takes
// frames out: our endpoint plugin (driver/microphone) in audiodg.exe. While nobody fills it, because the user has not
// allowed the microphone or does not see Windows, the plugin gives silence at the pace of the clock: a program that records,
// as Camera does with a video, goes on in any case.
//
// Each side changes only its own part, and trusts nothing that it reads of the other's: numbers of frames only ever
// grow, and what cannot be is taken for "nothing there".
#pragma once
#include <stdint.h>

#include <atomic>

#include "sound.hpp"

namespace microphone {

using sound::Frame;

constexpr uint32_t kMagic = 0x43494D50;  // "PMIC"
constexpr uint32_t kVersion = 1;
constexpr uint32_t kRate = 48000;
constexpr uint32_t kFrames = 16384;  // of the ring, a power of two: 341 ms
constexpr uint32_t kRingAt = 4096;
constexpr uint32_t kPatience = 200;  // ms: whoever has filled nothing in for so long does not any more

struct Shared {
    uint32_t magic, version, rate, frames;  // set by the kernel, once

    // The plugin's.
    alignas(64) std::atomic<uint64_t> read;  // frames ever taken out, or passed over
    std::atomic<uint32_t> running;           // the process that records; 0: nobody, and the microphone is to be closed
    std::atomic<uint32_t> turn;              // one more with each start and stop (a futex)

    // Of the one who fills it.
    alignas(64) std::atomic<uint64_t> written;  // frames ever put in
    std::atomic<uint64_t> written_at;           // when the last of them was heard: CLOCK_BOOTTIME in ns, which is also Windows' performance counter
    std::atomic<uint32_t> writer;               // 0: none
};
static_assert(sizeof(Shared) <= kRingAt && std::atomic<uint64_t>::is_always_lock_free);
constexpr uint32_t kSize = kRingAt + kFrames * sizeof(Frame);

inline Frame* ring(Shared* s) { return reinterpret_cast<Frame*>(reinterpret_cast<char*>(s) + kRingAt); }

// The device \Device\PntMicrophone.
constexpr uint32_t kMap = 0x00228004;   // a Shared for the caller: {uint64_t address} out
constexpr uint32_t kTurn = 0x00228008;  // `turn` has changed

}  // namespace microphone
