// pntspeaker.dll, our audio endpoint plugin: the phone's loudspeaker for Windows' audio engine. audiodg.exe loads it
// (the kernel announces a device with its class, src/nt/sound.cpp), mixes what all programs play, and puts that here
// 10 ms at a time. The interfaces are those of Microsoft's audioengineendpoint.h, with their methods in the order that
// remoteaudioendpoint.dll of the image has them.
#include <windows.h>

#include <mmreg.h>
#include <objbase.h>
#include <propidl.h>

#include <stdarg.h>
#include <stdio.h>

#include "../common/sound.hpp"

extern "C" __declspec(dllimport) long NtDisplayString(void*);

namespace {

using sound::Frame, sound::Shared, sound::kFrames, sound::kRate;
using Time = LONGLONG;  // in 100 ns

constexpr IID kUnknown = {0, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}}, kClassFactory = {1, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
constexpr CLSID kPlugin = {0x5B6C2F5E, 0x2C1B, 0x4E0B, {0x9C, 0x5A, 0x7B, 0x1D, 0x9E, 0x1F, 0x4A, 0x10}};
constexpr IID kActivator = {0x3B0D0EA4, 0xD0A9, 0x4B0E, {0x93, 0x5B, 0x09, 0x51, 0x67, 0x46, 0xFA, 0xC0}};
constexpr IID kEndpoint = {0x30A99515, 0x1527, 0x4451, {0xAF, 0x9F, 0x00, 0xC5, 0xF0, 0x23, 0x4D, 0xAF}};
constexpr IID kEndpointRT = {0xDFD2005F, 0xA6E5, 0x4D39, {0xA2, 0x65, 0x93, 0x9A, 0xDA, 0x9F, 0xBB, 0x4D}};
constexpr IID kOutputRT = {0x8FA906E4, 0xC31C, 0x4E31, {0x93, 0x2E, 0x19, 0xA6, 0x63, 0x85, 0xE9, 0xAA}};
constexpr IID kDevice = {0xD4952F5A, 0xA0B2, 0x4CC4, {0x8B, 0x82, 0x93, 0x58, 0x48, 0x8D, 0xD8, 0xAC}};
constexpr IID kControl = {0xC684B72A, 0x6DF4, 0x4774, {0xBD, 0xF9, 0x76, 0xB7, 0x75, 0x09, 0xB6, 0x53}};
constexpr HRESULT kNotInitialized = HRESULT(0x88890001), kInUse = HRESULT(0x8889000A);  // AUDCLNT_E_*
constexpr Time kLatency = 200000;       // what the engine keeps in the ring: 20 ms, and up to two of its periods more
constexpr UINT32 kPacket = kRate / 100;

struct Position {  // AE_CURRENT_POSITION
    UINT64 device, stream, padding;
    Time at;
    float frames_per_second;
    int flag;  // 0 not valid, 2 it goes on without a break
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
struct IOutputRT : IUnknown {
    virtual UINT_PTR STDMETHODCALLTYPE GetOutputDataPointer(UINT32, Position*) = 0;
    virtual void STDMETHODCALLTYPE ReleaseOutputDataPointer(const Property*) = 0;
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

class Endpoint final : public IEndpoint, public IEndpointRT, public IOutputRT, public IDevice, public IControl {
public:
    Endpoint() { InterlockedIncrement(&g_objects); }

    HRESULT open() {
        // Not by a name of a drive: this is no volume, and nobody else needs to find it.
        device_ = CreateFileW(L"\\\\.\\PntSpeaker", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (device_ == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
        UINT64 at = 0;
        DWORD n = 0;
        if (!DeviceIoControl(device_, sound::kMap, nullptr, 0, &at, sizeof at, &n, nullptr)) return HRESULT_FROM_WIN32(GetLastError());
        shared_ = reinterpret_cast<Shared*>(at);
        if (shared_->magic != sound::kMagic || shared_->version != sound::kVersion || shared_->frames != kFrames) return E_UNEXPECTED;
        return S_OK;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(id, kUnknown) || IsEqualIID(id, kEndpoint)) *out = static_cast<IEndpoint*>(this);
        else if (IsEqualIID(id, kEndpointRT)) *out = static_cast<IEndpointRT*>(this);
        else if (IsEqualIID(id, kOutputRT)) *out = static_cast<IOutputRT*>(this);
        else if (IsEqualIID(id, kDevice)) *out = static_cast<IDevice*>(this);
        else if (IsEqualIID(id, kControl)) *out = static_cast<IControl*>(this);
        else {
            *out = nullptr;
            say("[speaker] asked for an interface %08x that it does not have", id.Data1);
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
        say("[speaker] a period of %d us, latency %u", int(period / 10), coefficient);
        return period > 0 && period <= 1000000 ? S_OK : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE GetRTCaps(BOOL* out) override { return out ? *out = FALSE, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetEventDrivenCapable(BOOL* out) override { return out ? *out = FALSE, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE WriteExclusiveModeParametersToSharedMemory(UINT_PTR, Time, Time, UINT32, UINT32*, UINT_PTR*) override { return E_NOTIMPL; }

    // IAudioEndpointControl
    HRESULT STDMETHODCALLTYPE Start() override {
        if (!shared_) return kNotInitialized;
        if (playing_) return S_OK;
        uint32_t nobody = 0;
        if (!shared_->running.compare_exchange_strong(nobody, GetCurrentProcessId())) {
            say("[speaker] process %u plays already", nobody);
            return kInUse;
        }
        clock_at_ = now();
        clock_frames_ = position().at;
        shared_->read_at = clock_at_;  // the reader's patience starts here
        playing_ = true;
        turn();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        if (!playing_) return S_OK;
        playing_ = false;
        shared_->running = 0;
        turn();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        if (playing_) return HRESULT(0x88890005);  // AUDCLNT_E_NOT_STOPPED
        if (shared_) shared_->from = base_ = shared_->written.load();
        return S_OK;
    }

    // IAudioEndpointRT
    void STDMETHODCALLTYPE GetCurrentPadding(Time* padding, Position* p) override {
        const UINT64 t = now();
        if (playing_) advance(t);
        const sound::Piece rest = position();
        const UINT64 read = rest.at - base_;
        if (padding) *padding = Time(UINT64(rest.frames) * 10000000 / kRate);
        if (!p) return;
        *p = {read, read, rest.frames, Time((shared_->reader ? shared_->read_at.load() : t) / 100), float(kRate), playing_ ? 2 : 0};
    }
    void STDMETHODCALLTYPE ProcessingComplete() override {}
    HRESULT STDMETHODCALLTYPE SetPinInactive() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetPinActive() override { return S_OK; }

    // IAudioOutputEndpointRT: the engine writes into a buffer of ours, which has no end in the middle of its 10 ms.
    UINT_PTR STDMETHODCALLTYPE GetOutputDataPointer(UINT32 frames, Position*) override {
        asked_ = frames <= kFrames - position().frames ? frames : 0;
        if (asked_ < frames && !full_++) say("[speaker] no room for %u frames", frames);
        return frames <= kFrames ? reinterpret_cast<UINT_PTR>(buffer_) : 0;
    }
    void STDMETHODCALLTYPE ReleaseOutputDataPointer(const Property* p) override {
        UINT32 frames = asked_;
        asked_ = 0;
        if (!p || !frames) return;
        if (p->frames < frames) frames = p->frames;
        const UINT64 written = shared_->written.load(std::memory_order_relaxed);
        const UINT32 at = UINT32(written % kFrames), first = frames < kFrames - at ? frames : kFrames - at;
        if (p->flags == 1) {
            memcpy(sound::ring(shared_) + at, buffer_, first * sizeof(Frame));
            memcpy(sound::ring(shared_), buffer_ + first, (frames - first) * sizeof(Frame));
        } else {
            memset(sound::ring(shared_) + at, 0, first * sizeof(Frame));
            memset(sound::ring(shared_), 0, (frames - first) * sizeof(Frame));
        }
        shared_->written.store(written + frames, std::memory_order_release);
    }
    void STDMETHODCALLTYPE PulseEndpoint() override {}

private:
    sound::Piece position() const { return sound::piece(shared_, kFrames); }

    // Without a reader the frames go at the pace of the clock. One that does nothing any more is none.
    void advance(UINT64 t) {
        if (uint32_t reader = shared_->reader) {
            const UINT64 last = shared_->read_at;
            if (t < last || t - last < UINT64(sound::kPatience) * 1000000) {
                clocked_ = false;
                return;
            }
            say("[speaker] nobody has taken anything for %u ms", sound::kPatience);
            shared_->reader.compare_exchange_strong(reader, 0);
        }
        if (!clocked_) clocked_ = true, clock_at_ = t, clock_frames_ = position().at;
        const UINT64 end = shared_->written, passed = clock_frames_ + (t - clock_at_) * kRate / 1000000000;
        if (passed > end) clock_at_ = t, clock_frames_ = end;  // there was nothing more; it goes on with what comes
        shared_->read = passed < end ? passed : end;
        shared_->read_at = t;
    }

    void turn() {
        shared_->turn.fetch_add(1);
        DWORD n = 0;
        DeviceIoControl(device_, sound::kTurn, nullptr, 0, nullptr, 0, &n, nullptr);
    }

    LONG references_ = 1;
    HANDLE device_ = INVALID_HANDLE_VALUE;
    Shared* shared_ = nullptr;
    bool playing_ = false, clocked_ = false;
    UINT64 base_ = 0;  // where the stream began: positions count from there
    UINT64 clock_at_ = 0, clock_frames_ = 0;
    UINT32 asked_ = 0, full_ = 0;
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
        say("[speaker] an endpoint: %08x", UINT32(hr));
        return hr;
    }
} g_factory;

}  // namespace

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID id, void** out) {
    if (out) *out = nullptr;
    return IsEqualCLSID(c, kPlugin) ? g_factory.QueryInterface(id, out) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" HRESULT WINAPI DllCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
