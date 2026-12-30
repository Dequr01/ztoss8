// pntmic.dll, our audio endpoint plugin for recording: the phone's microphone for Windows' audio engine. As pntspeaker.dll
// (driver/speaker) it is loaded by audiodg.exe, since the kernel announces a device with its class (src/nt/microphone.cpp).
// The engine asks each 10 ms what there is, takes it 10 ms at a time, and gives it to every program that records. The
// interfaces are those of Microsoft's audioengineendpoint.h, with their methods in the order that audioses.dll of the
// image has them (CCrossProcessServerInputEndpoint).
#include <windows.h>

#include <mmreg.h>
#include <objbase.h>
#include <propidl.h>

#include <stdarg.h>
#include <stdio.h>

#include "../common/microphone.hpp"

extern "C" __declspec(dllimport) long NtDisplayString(void*);

namespace {

using microphone::Frame, microphone::Shared, microphone::kFrames, microphone::kRate;
using Time = LONGLONG;  // in 100 ns

constexpr IID kUnknown = {0, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}}, kClassFactory = {1, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
constexpr CLSID kPlugin = {0x8D1E4C37, 0x5A92, 0x4F6B, {0xB3, 0x08, 0xE6, 0x4F, 0x21, 0x7C, 0x90, 0x5D}};
constexpr IID kActivator = {0x3B0D0EA4, 0xD0A9, 0x4B0E, {0x93, 0x5B, 0x09, 0x51, 0x67, 0x46, 0xFA, 0xC0}};
constexpr IID kEndpoint = {0x30A99515, 0x1527, 0x4451, {0xAF, 0x9F, 0x00, 0xC5, 0xF0, 0x23, 0x4D, 0xAF}};
constexpr IID kEndpointRT = {0xDFD2005F, 0xA6E5, 0x4D39, {0xA2, 0x65, 0x93, 0x9A, 0xDA, 0x9F, 0xBB, 0x4D}};
constexpr IID kInputRT = {0x8026AB61, 0x92B2, 0x43C1, {0xA1, 0xDF, 0x5C, 0x37, 0xEB, 0xD0, 0x8D, 0x82}};
constexpr IID kDevice = {0xD4952F5A, 0xA0B2, 0x4CC4, {0x8B, 0x82, 0x93, 0x58, 0x48, 0x8D, 0xD8, 0xAC}};
constexpr IID kControl = {0xC684B72A, 0x6DF4, 0x4774, {0xBD, 0xF9, 0x76, 0xB7, 0x75, 0x09, 0xB6, 0x53}};
constexpr HRESULT kNotInitialized = HRESULT(0x88890001), kInUse = HRESULT(0x8889000A);  // AUDCLNT_E_*
constexpr UINT32 kPacket = kRate / 100;
constexpr Time kLatency = 100000;  // 10 ms, a packet
constexpr UINT32 kCushion = 4 * kPacket;  // gathered before the first is given out: a phone brings 20 ms and more at once
constexpr UINT32 kMuch = 3 * kCushion;     // the phone's clock is faster than Windows': one packet more
constexpr UINT32 kMost = kFrames / 2;  // behind the microphone: more is passed over, as after the engine has stood still

struct Position {  // AE_CURRENT_POSITION
    UINT64 device, stream, padding;
    Time at;
    float frames_per_second;
    int flag;  // 0 not valid, 1 something is missing before it, 2 it goes on without a break
};
struct Property {  // APO_CONNECTION_PROPERTY
    UINT_PTR buffer;
    UINT32 frames;
    int flags;  // 0 not valid, 1 valid, 2 silence
    UINT32 signature;
};

struct IEndpoint : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetFrameFormat(WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFramesPerPacket(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetLatency(Time*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetStreamFlags(DWORD) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEventHandle(HANDLE) = 0;
};
struct IEndpointRT : IUnknown {
    virtual void STDMETHODCALLTYPE GetCurrentPadding(Time*, Position*) = 0;
    virtual void STDMETHODCALLTYPE ProcessingComplete() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPinInactive() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPinActive() = 0;
};
struct IInputRT : IUnknown {
    virtual void STDMETHODCALLTYPE GetInputDataPointer(Property*, Position*) = 0;
    virtual void STDMETHODCALLTYPE ReleaseInputDataPointer(UINT32, UINT_PTR) = 0;
    virtual void STDMETHODCALLTYPE PulseEndpoint() = 0;
};
struct IDevice : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetBuffer(Time, UINT32) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRTCaps(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetEventDrivenCapable(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE WriteExclusiveModeParametersToSharedMemory(UINT_PTR, Time, Time, UINT32, UINT32*, UINT_PTR*) = 0;
};
struct IControl : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Start() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reset() = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop() = 0;
};
struct IActivator : IUnknown {  // IMMDeviceActivator
    virtual HRESULT STDMETHODCALLTYPE Activate(REFIID, IUnknown* device, PROPVARIANT*, void**) = 0;
};

LONG g_objects;  // that exist

void say(const char* f, ...) {  // into the kernel's log
    char s[200];
    va_list a;
    va_start(a, f);
    const int n = vsnprintf(s, sizeof s, f, a);
    va_end(a);
    WCHAR w[sizeof s];
    USHORT i = 0;
    for (; i < n && s[i]; ++i) w[i] = WCHAR(s[i]);
    struct { USHORT size, room; WCHAR* text; } text = {USHORT(i * 2), USHORT(i * 2), w};
    NtDisplayString(&text);
}

UINT64 now() {  // CLOCK_BOOTTIME, which the kernel gives as the performance counter
    LARGE_INTEGER t, per_second;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per_second);
    return UINT64(t.QuadPart / per_second.QuadPart) * 1000000000 + UINT64(t.QuadPart % per_second.QuadPart) * 1000000000 / per_second.QuadPart;
}
constexpr UINT64 ns(UINT64 frames) { return frames * 1000000000 / kRate; }

class Endpoint final : public IEndpoint, public IEndpointRT, public IInputRT, public IDevice, public IControl {
public:
    Endpoint() { InterlockedIncrement(&g_objects); }

    HRESULT open() {
        device_ = CreateFileW(L"\\\\.\\PntMicrophone", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (device_ == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
        UINT64 at = 0;
        DWORD n = 0;
        if (!DeviceIoControl(device_, microphone::kMap, nullptr, 0, &at, sizeof at, &n, nullptr)) return HRESULT_FROM_WIN32(GetLastError());
        shared_ = reinterpret_cast<Shared*>(at);
        if (shared_->magic != microphone::kMagic || shared_->version != microphone::kVersion || shared_->frames != kFrames) return E_UNEXPECTED;
        return S_OK;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(id, kUnknown) || IsEqualIID(id, kEndpoint)) *out = static_cast<IEndpoint*>(this);
        else if (IsEqualIID(id, kEndpointRT)) *out = static_cast<IEndpointRT*>(this);
        else if (IsEqualIID(id, kInputRT)) *out = static_cast<IInputRT*>(this);
        else if (IsEqualIID(id, kDevice)) *out = static_cast<IDevice*>(this);
        else if (IsEqualIID(id, kControl)) *out = static_cast<IControl*>(this);
        else {
            *out = nullptr;
            say("[microphone] asked for an interface %08x that it does not have", id.Data1);
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&references_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&references_);
        if (!n) {
            Stop();
            if (shared_) UnmapViewOfFile(shared_);
            if (device_ != INVALID_HANDLE_VALUE) CloseHandle(device_);
            InterlockedDecrement(&g_objects);
            delete this;
        }
        return ULONG(n);
    }

    // IAudioEndpoint
    HRESULT STDMETHODCALLTYPE GetFrameFormat(WAVEFORMATEX** out) override {
        if (!out) return E_POINTER;
        auto* f = static_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
        *out = nullptr;
        if (!f) return E_OUTOFMEMORY;
        *out = &f->Format;
        f->Format = {WAVE_FORMAT_EXTENSIBLE, 2, kRate, kRate * sizeof(Frame), sizeof(Frame), 16, sizeof *f - sizeof f->Format};
        f->Samples.wValidBitsPerSample = 16;
        f->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        f->SubFormat = {WAVE_FORMAT_PCM, 0, 0x10, {0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71}};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFramesPerPacket(UINT32* out) override { return out ? *out = kPacket, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetLatency(Time* out) override { return out ? *out = kLatency, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE SetStreamFlags(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetEventHandle(HANDLE) override { return E_NOTIMPL; }  // GetEventDrivenCapable says so

    // IAudioDeviceEndpoint
    HRESULT STDMETHODCALLTYPE SetBuffer(Time period, UINT32 coefficient) override {
        say("[microphone] a period of %d us, latency %u", int(period / 10), coefficient);
        return period > 0 && period <= 1000000 ? S_OK : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE GetRTCaps(BOOL* out) override { return out ? *out = FALSE, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetEventDrivenCapable(BOOL* out) override { return out ? *out = FALSE, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE WriteExclusiveModeParametersToSharedMemory(UINT_PTR, Time, Time, UINT32, UINT32*, UINT_PTR*) override { return E_NOTIMPL; }

    // IAudioEndpointControl
    HRESULT STDMETHODCALLTYPE Start() override {
        if (!shared_) return kNotInitialized;
        if (recording_) return S_OK;
        uint32_t nobody = 0;
        if (!shared_->running.compare_exchange_strong(nobody, GetCurrentProcessId())) {
            say("[microphone] process %u records already", nobody);
            return kInUse;
        }
        heard_ = gathers_ = false;
        clock_at_ = now();
        broken_ = true;
        looked_at_ = clock_at_, longest_ = 0, frames_given_ = frames_heard_ = 0;
        recording_ = true;
        turn();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        if (!recording_) return S_OK;
        recording_ = false;
        shared_->running = 0;
        turn();
        say("[microphone] %d ms, %d ms of them heard; at most %d ms between two looks at it", int(frames_given_ / (kRate / 1000)), int(frames_heard_ / (kRate / 1000)), int(longest_ / 1000000));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        if (recording_) return HRESULT(0x88890005);  // AUDCLNT_E_NOT_STOPPED
        stream_ = 0;
        return S_OK;
    }

    // IAudioEndpointRT
    void STDMETHODCALLTYPE GetCurrentPadding(Time* padding, Position* p) override {
        const UINT32 frames = recording_ ? look(now()) : 0;
        if (padding) *padding = Time(UINT64(frames) * 10000000 / kRate);
        if (p) say_where(*p, frames);
    }
    void STDMETHODCALLTYPE ProcessingComplete() override {}
    HRESULT STDMETHODCALLTYPE SetPinInactive() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetPinActive() override { return S_OK; }

    // IAudioInputEndpointRT: the engine reads from a buffer of ours, which has no end in the middle of its 10 ms, and which
    // nobody changes meanwhile.
    void STDMETHODCALLTYPE GetInputDataPointer(Property* p, Position* where) override {
        if (!p) return;
        const UINT32 frames = p->frames <= kFrames ? p->frames : kFrames;
        const UINT32 there = frames < ready_ ? frames : ready_;
        const bool sound = heard_ && there;
        if (sound) {
            const UINT32 at = UINT32(shared_->read.load(std::memory_order_relaxed) % kFrames), first = there < kFrames - at ? there : kFrames - at;
            memcpy(buffer_, microphone::ring(shared_) + at, first * sizeof(Frame));
            memcpy(buffer_ + first, microphone::ring(shared_), (there - first) * sizeof(Frame));
        }
        memset(buffer_ + (sound ? there : 0), 0, (frames - (sound ? there : 0)) * sizeof(Frame));
        p->buffer = reinterpret_cast<UINT_PTR>(buffer_);
        p->frames = frames;
        p->flags = sound ? 1 : 2;
        if (where) say_where(*where, ready_);
        broken_ = false;
    }
    void STDMETHODCALLTYPE ReleaseInputDataPointer(UINT32 frames, UINT_PTR) override {
        stream_ += frames, frames_given_ += frames;
        if (frames > ready_) frames = ready_;
        ready_ -= frames;
        if (heard_) shared_->read.fetch_add(frames, std::memory_order_release), frames_heard_ += frames;
        clock_at_ += ns(frames);
        first_at_ += ns(frames);
    }
    void STDMETHODCALLTYPE PulseEndpoint() override {}

private:
    // What the engine can have now, in whole packets: from the microphone, or silence while there is none. It is given out by
    // the clock in both cases: the engine comes each 10 ms, and a time without a packet is a fault in the sound to it, while
    // the phone brings several at once.
    UINT32 look(UINT64 t) {
        // With a sign: it may have been written since `t` was taken.
        const bool filled = shared_->writer && INT64(t - shared_->written_at.load()) < INT64(microphone::kPatience) * 1000000;
        const UINT64 written = shared_->written.load(std::memory_order_acquire);
        if (t > looked_at_ && t - looked_at_ > longest_) longest_ = t - looked_at_;
        looked_at_ = t;
        if (INT64(t - clock_at_) > INT64(ns(kMost))) clock_at_ = t, broken_ = true;  // the engine has stood still
        // Half a packet early is in time.
        const UINT64 due = t + ns(kPacket / 2) > clock_at_ ? (t + ns(kPacket / 2) - clock_at_) * kRate / 1000000000 : 0;
        if (!filled || (!gathers_ && !heard_)) {
            if (heard_) say("[microphone] nobody brings sound: silence");
            shared_->read = written;  // what was heard before is not for now
            gathers_ = filled, heard_ = false;
        }
        UINT64 rest = written - shared_->read.load(std::memory_order_relaxed);
        if (rest > kMost) {  // too late for it, or it cannot be
            shared_->read = written;
            broken_ = true;
            rest = 0;
        }
        if (heard_ && due >= kPacket && rest < kPacket) gathers_ = true, heard_ = false;  // it has run dry
        if (gathers_ && rest >= kCushion) {
            gathers_ = false, heard_ = broken_ = true;
            say("[microphone] is heard");
        }
        if (!heard_) {
            first_at_ = clock_at_ - ns(kCushion);  // as if it had been gathered, too
            return ready_ = UINT32(due / kPacket * kPacket);
        }
        first_at_ = shared_->written_at.load() - ns(rest);
        if (rest >= kMuch) clock_at_ -= ns(kPacket);
        return ready_ = UINT32((due < rest ? due : rest) / kPacket * kPacket);
    }

    void say_where(Position& p, UINT32 frames) const {
        p = {stream_, stream_, frames, Time(first_at_ / 100), float(kRate), !recording_ ? 0 : broken_ ? 1 : 2};
    }

    void turn() {
        shared_->turn.fetch_add(1);
        DWORD n = 0;
        DeviceIoControl(device_, microphone::kTurn, nullptr, 0, nullptr, 0, &n, nullptr);
    }

    LONG references_ = 1;
    HANDLE device_ = INVALID_HANDLE_VALUE;
    Shared* shared_ = nullptr;
    bool recording_ = false;
    bool heard_ = false;     // somebody fills the ring
    bool gathers_ = false;   // somebody does, and it is not enough yet
    bool broken_ = false;    // something is missing before the next frame
    UINT64 stream_ = 0;      // frames that the engine has taken
    UINT64 clock_at_ = 0;    // until then it is given out
    UINT64 first_at_ = 0;    // when the next frame was heard
    UINT64 looked_at_ = 0, longest_ = 0, frames_given_ = 0, frames_heard_ = 0;  // for the log
    UINT32 ready_ = 0;
    Frame buffer_[kFrames];
};

// The class: both the factory of COM and the one of the endpoints, and as long there as the library.
class Factory final : public IClassFactory, public IActivator {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(id, kUnknown) || IsEqualIID(id, kClassFactory)) *out = static_cast<IClassFactory*>(this);
        else if (IsEqualIID(id, kActivator)) *out = static_cast<IActivator*>(this);
        else return *out = nullptr, E_NOINTERFACE;
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        if (out) *out = nullptr;
        return outer ? CLASS_E_NOAGGREGATION : QueryInterface(id, out);
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override { return lock ? InterlockedIncrement(&g_objects) : InterlockedDecrement(&g_objects), S_OK; }
    HRESULT STDMETHODCALLTYPE Activate(REFIID id, IUnknown*, PROPVARIANT*, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        auto* e = new Endpoint;
        HRESULT hr = e->open();
        if (SUCCEEDED(hr)) hr = e->QueryInterface(id, out);
        e->Release();
        say("[microphone] an endpoint: %08x", UINT32(hr));
        return hr;
    }
} g_factory;

}  // namespace

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID id, void** out) {
    if (out) *out = nullptr;
    return IsEqualCLSID(c, kPlugin) ? g_factory.QueryInterface(id, out) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" HRESULT WINAPI DllCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
