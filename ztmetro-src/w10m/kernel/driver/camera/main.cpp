// pntcamera.dll, our media source: the phone's cameras for Windows' Media Foundation. mfcore.dll makes one of these for a
// camera whose registry names this class (CustomCaptureSourceClsid; src/nt/camera.cpp), in the process of the program, and
// tells it which camera it is by the attributes. MediaCapture, the capture engine and the source reader are above that.
//
// It takes the pictures out of the kernel's memory (driver/common/camera.hpp) and hands each one on as a sample. None is
// kept here.
#define INITGUID
#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <objbase.h>
#include <roapi.h>
#include <winstring.h>

#include <stdarg.h>
#include <stdio.h>

#include <initializer_list>

#include "../common/camera.hpp"

extern "C" __declspec(dllimport) long NtDisplayString(void*);

namespace {

using camera::Description, camera::News, camera::Shared, camera::State, camera::Stream, camera::Wish;

constexpr CLSID kSource = {0x2F6A7C1D, 0x8E43, 0x4B52, {0xA0, 0xD9, 0x61, 0xC3, 0x5E, 0x7B, 0x9F, 0x24}};
constexpr IID kUnknown = {0, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}}, kClassFactory = {1, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
constexpr IID kEvents = {0x2CD0BD52, 0xBCD5, 0x4B89, {0xB6, 0x2C, 0xEA, 0xDC, 0x0C, 0x03, 0x1E, 0x7D}};
constexpr IID kMediaSource = {0x279A808D, 0xAEC7, 0x40C8, {0x9C, 0x6B, 0xA6, 0xB4, 0x92, 0xC7, 0x8A, 0x66}};
constexpr IID kMediaSourceEx = {0x3C9B2EB9, 0x86D5, 0x4514, {0xA3, 0x94, 0xF5, 0x66, 0x64, 0xF9, 0xF0, 0xD8}};
constexpr IID kMediaStream = {0xD182108F, 0x4EC6, 0x443F, {0xAA, 0x42, 0xA7, 0x11, 0x06, 0xEC, 0x82, 0x5F}};
constexpr IID kGetService = {0xFA993888, 0x4383, 0x415A, {0xA9, 0x30, 0xDD, 0x47, 0x2A, 0x8C, 0xF6, 0xF7}};
constexpr IID kControl = {0x28F54685, 0x06FD, 0x11D2, {0xB2, 0x7A, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}};
constexpr IID k2DBuffer = {0x7DC9D5F9, 0x9ED9, 0x44EC, {0x9B, 0xBF, 0x06, 0x00, 0xBB, 0x58, 0x9F, 0xBB}};
// MF_DEVICESTREAM_*, what the capture engine wants to know of a stream
constexpr GUID kStreamCategory = {0x2939E7B8, 0xA62E, 0x4579, {0xB6, 0x74, 0xD4, 0x07, 0x3D, 0xFA, 0xBB, 0xBA}};
constexpr GUID kStreamId = {0x11BD5120, 0xD124, 0x446B, {0x88, 0xE6, 0x17, 0x06, 0x02, 0x57, 0xFF, 0xF9}};
constexpr GUID kFrameSourceTypes = {0x17145FD1, 0x1B2B, 0x423C, {0x80, 0x01, 0x2B, 0x68, 0x33, 0xED, 0x35, 0x88}};
constexpr GUID kPinCapture = {0xFB6C4281, 0x0353, 0x11D1, {0x90, 0x5F, 0x00, 0x00, 0xC0, 0xCC, 0x16, 0xBA}};
constexpr GUID kDeviceTimestamp = {0x8F3E35E7, 0x2DCD, 0x4887, {0x86, 0x22, 0x2A, 0x58, 0xBA, 0xA6, 0x52, 0xB0}};
constexpr UINT32 kRate = 30, kQuestion = 60;  // pictures a second; s for the user to answer whether it is allowed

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

template <typename T>
class Ref {
public:
    Ref() = default;
    ~Ref() { reset(); }
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    void reset() { if (p_) p_->Release(), p_ = nullptr; }
    T** out() { return reset(), &p_; }
    void hold(T* p) { if (p) p->AddRef(); reset(); p_ = p; }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_; }
private:
    T* p_ = nullptr;
};

struct Lock {
    explicit Lock(SRWLOCK& l) : l_(l) { AcquireSRWLockExclusive(&l_); }
    ~Lock() { ReleaseSRWLockExclusive(&l_); }
    SRWLOCK& l_;
};

// ---- Windows' switch for the camera (Settings > Privacy) -------------------------------------

struct IAccess : IInspectable {  // Windows.Devices.Enumeration.IDeviceAccessInformation
    virtual HRESULT STDMETHODCALLTYPE add_AccessChanged(IUnknown*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_AccessChanged(INT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CurrentStatus(int*) = 0;  // 0 not said, 1 allowed, 2 denied by the user, 3 by the system
};
struct IAccessStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateFromId(HSTRING, IAccess**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFromDeviceClassId(GUID, IAccess**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFromDeviceClass(int, IAccess**) = 0;
};
constexpr IID kAccessStatics = {0x574BD3D3, 0x5F30, 0x45CD, {0x8A, 0x94, 0x72, 0x4F, 0xE5, 0x97, 0x30, 0x84}};

bool in_app_container() {
    HANDLE token;
    DWORD is = 0, n = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return true;
    const BOOL ok = GetTokenInformation(token, TokenIsAppContainer, &is, sizeof is, &n);
    CloseHandle(token);
    return !ok || is;
}

bool is_app() {
    static const bool app = in_app_container();
    return app;
}

bool windows_allows_it() {
    // The switch is for apps. To the others the system gives no answer (80010117), as they have no name to look up.
    if (!is_app()) return true;
    static constexpr WCHAR kName[] = L"Windows.Devices.Enumeration.DeviceAccessInformation";
    // By the class of the cameras itself: for DeviceClass VideoCapture this Windows looks up the audio outputs (E6327CAD-...),
    // of which nobody has ever said anything, so that a "no" to the camera would not be seen.
    static constexpr GUID kCameras = {0xE5323777, 0xF976, 0x4F5B, {0x9B, 0x55, 0xB9, 0x46, 0x99, 0xC4, 0x6E, 0x44}};
    HSTRING_HEADER head;
    HSTRING name;
    Ref<IAccessStatics> statics;
    Ref<IAccess> access;
    int status = 0;
    HRESULT hr = WindowsCreateStringReference(kName, ARRAYSIZE(kName) - 1, &head, &name);
    if (SUCCEEDED(hr)) hr = RoGetActivationFactory(name, kAccessStatics, reinterpret_cast<void**>(statics.out()));
    if (SUCCEEDED(hr)) hr = statics->CreateFromDeviceClassId(kCameras, access.out());
    if (SUCCEEDED(hr)) hr = access->get_CurrentStatus(&status);
    if (FAILED(hr) || status != 1) say("[camera] Windows says of the access to cameras: %08x, %d", UINT32(hr), status);
    // Without an answer nobody has said yes.
    return SUCCEEDED(hr) && status == 1;
}

// ---- the kernel's device ---------------------------------------------------------------------

class Phone {
public:
    ~Phone() { if (device_ != INVALID_HANDLE_VALUE) CloseHandle(device_); }
    HRESULT open() {
        if (device_ != INVALID_HANDLE_VALUE) return S_OK;
        device_ = CreateFileW(L"\\\\.\\PntCamera", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        return device_ == INVALID_HANDLE_VALUE ? HRESULT_FROM_WIN32(GetLastError()) : S_OK;
    }
    template <typename In, typename Out>
    HRESULT ask(uint32_t what, const In& in, Out& out) const {
        DWORD n = 0;
        if (DeviceIoControl(device_, what, const_cast<In*>(&in), sizeof in, &out, sizeof out, &n, nullptr)) return S_OK;
        return HRESULT_FROM_WIN32(GetLastError());
    }
    void stop() const {
        DWORD n = 0;
        DeviceIoControl(device_, camera::kStop, nullptr, 0, nullptr, 0, &n, nullptr);
    }
private:
    HANDLE device_ = INVALID_HANDLE_VALUE;
};

// ---- the source and its one stream -----------------------------------------------------------

struct IControl : IUnknown {  // IKsControl
    virtual HRESULT STDMETHODCALLTYPE KsProperty(void*, ULONG, void*, ULONG, ULONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE KsMethod(void*, ULONG, void*, ULONG, ULONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE KsEvent(void*, ULONG, void*, ULONG, ULONG*) = 0;
};

class Source;

// It lives in the source, and counts its references there.
class VideoStream final : public IMFMediaStream {
public:
    explicit VideoStream(Source& s) : source_(s) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetEvent(DWORD flags, IMFMediaEvent** e) override { return queue_ ? queue_->GetEvent(flags, e) : MF_E_SHUTDOWN; }
    HRESULT STDMETHODCALLTYPE BeginGetEvent(IMFAsyncCallback* c, IUnknown* s) override { return queue_ ? queue_->BeginGetEvent(c, s) : MF_E_SHUTDOWN; }
    HRESULT STDMETHODCALLTYPE EndGetEvent(IMFAsyncResult* r, IMFMediaEvent** e) override { return queue_ ? queue_->EndGetEvent(r, e) : MF_E_SHUTDOWN; }
    HRESULT STDMETHODCALLTYPE QueueEvent(MediaEventType t, REFGUID g, HRESULT hr, const PROPVARIANT* v) override { return queue_ ? queue_->QueueEventParamVar(t, g, hr, v) : MF_E_SHUTDOWN; }
    HRESULT STDMETHODCALLTYPE GetMediaSource(IMFMediaSource** out) override;
    HRESULT STDMETHODCALLTYPE GetStreamDescriptor(IMFStreamDescriptor** out) override;
    HRESULT STDMETHODCALLTYPE RequestSample(IUnknown* token) override;

    Source& source_;
    Ref<IMFMediaEventQueue> queue_;
};

class Source final : public IMFMediaSourceEx, public IMFGetService, public IControl {
public:
    Source() : stream_(*this) { InterlockedIncrement(&g_objects); }
    HRESULT init() {
        HRESULT hr = MFCreateEventQueue(events_.out());
        if (SUCCEEDED(hr)) hr = MFCreateEventQueue(stream_.queue_.out());
        if (SUCCEEDED(hr)) hr = MFCreateAttributes(attributes_.out(), 8);
        if (SUCCEEDED(hr)) hr = MFCreateAttributes(stream_attributes_.out(), 4);
        if (SUCCEEDED(hr)) hr = stream_attributes_->SetGUID(kStreamCategory, kPinCapture);
        if (SUCCEEDED(hr)) hr = stream_attributes_->SetUINT32(kStreamId, 0);
        if (SUCCEEDED(hr)) hr = stream_attributes_->SetUINT32(kFrameSourceTypes, 1);  // colour
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return wake_ ? hr : E_OUTOFMEMORY;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(id, kUnknown) || IsEqualIID(id, kEvents) || IsEqualIID(id, kMediaSource) || IsEqualIID(id, kMediaSourceEx)) *out = static_cast<IMFMediaSourceEx*>(this);
        else if (IsEqualIID(id, kGetService)) *out = static_cast<IMFGetService*>(this);
        else if (IsEqualIID(id, kControl)) *out = static_cast<IControl*>(this);
        else return *out = nullptr, E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&references_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&references_);
        if (!n) {
            references_ = 1;  // for what Shutdown() does with it
            Shutdown();
            if (wake_) CloseHandle(wake_);
            InterlockedDecrement(&g_objects);
            delete this;
        }
        return ULONG(n);
    }

    // IMFMediaEventGenerator
    HRESULT STDMETHODCALLTYPE GetEvent(DWORD flags, IMFMediaEvent** e) override { return events_->GetEvent(flags, e); }
    HRESULT STDMETHODCALLTYPE BeginGetEvent(IMFAsyncCallback* c, IUnknown* s) override { return events_->BeginGetEvent(c, s); }
    HRESULT STDMETHODCALLTYPE EndGetEvent(IMFAsyncResult* r, IMFMediaEvent** e) override { return events_->EndGetEvent(r, e); }
    HRESULT STDMETHODCALLTYPE QueueEvent(MediaEventType t, REFGUID g, HRESULT hr, const PROPVARIANT* v) override { return events_->QueueEventParamVar(t, g, hr, v); }

    // IMFMediaSource
    HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* out) override {
        if (!out) return E_POINTER;
        Lock l(lock_);
        return shut_ ? MF_E_SHUTDOWN : (*out = MFMEDIASOURCE_IS_LIVE, S_OK);
    }
    // An app comes here when it begins with the camera, and learns here whether the user lets it. Others may only want to
    // know what there is, as Windows' DeviceCensus.exe does; the user is not to be asked for that.
    HRESULT STDMETHODCALLTYPE CreatePresentationDescriptor(IMFPresentationDescriptor** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        HRESULT hr = look();
        if (SUCCEEDED(hr) && is_app()) hr = ask_the_user();
        if (FAILED(hr)) return hr;
        Lock l(lock_);
        if (shut_) return MF_E_SHUTDOWN;
        IMFStreamDescriptor* one[] = {descriptor_.get()};
        Ref<IMFPresentationDescriptor> all;
        hr = MFCreatePresentationDescriptor(1, one, all.out());
        if (SUCCEEDED(hr)) hr = all->SelectStream(0);
        if (SUCCEEDED(hr)) (*out = all.get())->AddRef();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Start(IMFPresentationDescriptor* d, const GUID* format, const PROPVARIANT* from) override {
        if (!d || !from) return E_INVALIDARG;
        if (format && !IsEqualGUID(*format, GUID{})) return MF_E_UNSUPPORTED_TIME_FORMAT;
        HRESULT hr = look();
        if (SUCCEEDED(hr)) hr = ask_the_user();
        if (FAILED(hr)) return hr;
        BOOL selected = FALSE;
        Ref<IMFStreamDescriptor> sd;
        Ref<IMFMediaTypeHandler> types;
        Ref<IMFMediaType> type;
        hr = d->GetStreamDescriptorByIndex(0, &selected, sd.out());
        if (SUCCEEDED(hr)) hr = sd->GetMediaTypeHandler(types.out());
        if (SUCCEEDED(hr)) hr = types->GetCurrentMediaType(type.out());
        if (FAILED(hr)) return hr;
        Wish w = {camera_, 0, 0, kRate};
        UINT64 size = 0;
        type->GetUINT64(MF_MT_FRAME_SIZE, &size);
        w.width = UINT32(size >> 32), w.height = UINT32(size);
        end_thread(selected);
        Lock l(lock_);
        if (shut_) return MF_E_SHUTDOWN;
        const bool again = started_;
        if (selected) {
            Stream s = {};
            hr = phone_.ask(camera::kStart, w, s);
            if (hr == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION)) hr = MF_E_HW_MFT_FAILED_START_STREAMING;  // somebody else has it
            if (FAILED(hr)) return say("[camera] camera %u does not start: %08x", w.camera, UINT32(hr)), hr;
            memory_ = reinterpret_cast<const Shared*>(s.memory), id_ = s.stream;
            running_ = true, end_ = false;
            thread_ = CreateThread(nullptr, 0, [](void* p) -> DWORD { return static_cast<Source*>(p)->deliver(), 0; }, this, 0, nullptr);
            if (!thread_) return phone_.stop(), running_ = false, E_OUTOFMEMORY;
        }
        started_ = true;
        PROPVARIANT now = {};
        now.vt = VT_I8, now.hVal.QuadPart = MFGetSystemTime();
        if (selected) {
            events_->QueueEventParamUnk(again ? MEUpdatedStream : MENewStream, GUID{}, S_OK, static_cast<IMFMediaStream*>(&stream_));
            stream_.queue_->QueueEventParamVar(MEStreamStarted, GUID{}, S_OK, &now);
        }
        return events_->QueueEventParamVar(MESourceStarted, GUID{}, S_OK, &now);
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        end_thread();
        Lock l(lock_);
        if (shut_) return MF_E_SHUTDOWN;
        if (started_) stream_.queue_->QueueEventParamVar(MEStreamStopped, GUID{}, S_OK, nullptr);
        started_ = false;
        return events_->QueueEventParamVar(MESourceStopped, GUID{}, S_OK, nullptr);
    }
    HRESULT STDMETHODCALLTYPE Pause() override { return MF_E_INVALID_STATE_TRANSITION; }  // it is live
    HRESULT STDMETHODCALLTYPE Shutdown() override {
        end_thread();
        Lock l(lock_);
        if (shut_) return MF_E_SHUTDOWN;
        shut_ = true;
        if (events_) events_->Shutdown();
        if (stream_.queue_) stream_.queue_->Shutdown();
        return S_OK;
    }

    // IMFMediaSourceEx
    HRESULT STDMETHODCALLTYPE GetSourceAttributes(IMFAttributes** out) override { return give(attributes_, out); }
    HRESULT STDMETHODCALLTYPE GetStreamAttributes(DWORD id, IMFAttributes** out) override { return id ? MF_E_INVALIDSTREAMNUMBER : give(stream_attributes_, out); }
    HRESULT STDMETHODCALLTYPE SetD3DManager(IUnknown*) override { return S_OK; }  // the pictures are in memory

    // IMFGetService, IKsControl: nothing of a camera can be set yet.
    HRESULT STDMETHODCALLTYPE GetService(REFGUID, REFIID, void** out) override { return out ? *out = nullptr, MF_E_UNSUPPORTED_SERVICE : E_POINTER; }
    HRESULT STDMETHODCALLTYPE KsProperty(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }
    HRESULT STDMETHODCALLTYPE KsMethod(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }
    HRESULT STDMETHODCALLTYPE KsEvent(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }

    HRESULT request(IUnknown* token) {
        Lock l(lock_);
        if (shut_) return MF_E_SHUTDOWN;
        if (!running_) return MF_E_MEDIA_SOURCE_WRONGSTATE;
        if (waiting_ == ARRAYSIZE(tokens_)) return MF_E_NOTACCEPTING;
        if (token) token->AddRef();
        tokens_[(first_ + waiting_++) % ARRAYSIZE(tokens_)] = token;
        SetEvent(wake_);
        return S_OK;
    }
    HRESULT give_descriptor(IMFStreamDescriptor** out) {
        Lock l(lock_);
        if (shut_ || !descriptor_) return MF_E_SHUTDOWN;
        (*out = descriptor_.get())->AddRef();
        return S_OK;
    }

private:
    HRESULT give(const Ref<IMFAttributes>& a, IMFAttributes** out) {
        if (!out) return E_POINTER;
        *out = nullptr;
        Lock l(lock_);
        if (shut_) return MF_E_SHUTDOWN;
        (*out = a.get())->AddRef();
        return S_OK;
    }

    // Which camera: \\?\ROOT#PNTCAMERA#0001#{class}\GLOBAL
    bool which(UINT32& n) const {
        WCHAR link[200];
        UINT32 length = 0;
        if (FAILED(attributes_->GetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, link, ARRAYSIZE(link), &length))) return false;
        for (UINT32 i = 0, k = 0; i < length; ++i) {
            static constexpr WCHAR kBefore[] = L"PNTCAMERA#000";
            const WCHAR c = link[i] >= 'a' && link[i] <= 'z' ? link[i] - 32 : link[i];
            k = c == kBefore[k] ? k + 1 : c == kBefore[0];
            if (k < ARRAYSIZE(kBefore) - 1) continue;
            n = link[i + 1] - '0';
            return n < camera::kMostCameras;
        }
        return false;
    }

    // Whether the camera may be used. If nobody has said that yet, it waits until the user has.
    HRESULT ask_the_user() {
        Lock l(opening_);
        HRESULT hr = windows_allows_it() ? S_OK : E_ACCESSDENIED;
        UINT32 may = 0;
        for (const ULONGLONG until = GetTickCount64() + kQuestion * 1000; SUCCEEDED(hr) && !may;) {
            hr = phone_.ask(camera::kOpen, camera_, may);
            if (SUCCEEDED(hr) && !may && GetTickCount64() > until) hr = E_ACCESSDENIED;
        }
        if (FAILED(hr)) say("[camera] camera %u may not be used: %08x", camera_, UINT32(hr));
        return hr;
    }

    // Finds out what the camera can do, once.
    HRESULT look() {
        Lock l(opening_);
        if (descriptor_) return S_OK;
        if (!which(camera_)) return say("[camera] a source without a camera"), MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED;
        Description d = {};
        HRESULT hr = phone_.open();
        if (SUCCEEDED(hr)) hr = phone_.ask(camera::kDescribe, camera_, d);
        if (FAILED(hr)) return say("[camera] camera %u cannot be used: %08x", camera_, UINT32(hr)), hr;
        Ref<IMFMediaType> all[camera::kMostSizes];
        IMFMediaType* list[camera::kMostSizes];
        UINT32 usual = 0;
        for (UINT32 i = 0; i < d.count; ++i) {
            hr = make_type(d.sizes[i], all[i].out());
            if (FAILED(hr)) return hr;
            list[i] = all[i].get();
            if (d.sizes[i].width == 1280 && d.sizes[i].height == 720) usual = i;
        }
        Ref<IMFStreamDescriptor> sd;
        Ref<IMFMediaTypeHandler> types;
        hr = MFCreateStreamDescriptor(0, d.count, list, sd.out());
        if (SUCCEEDED(hr)) hr = sd->GetMediaTypeHandler(types.out());
        if (SUCCEEDED(hr)) hr = types->SetCurrentMediaType(list[usual]);
        if (SUCCEEDED(hr)) hr = sd->SetGUID(kStreamCategory, kPinCapture);
        if (SUCCEEDED(hr)) hr = sd->SetUINT32(kStreamId, 0);
        if (SUCCEEDED(hr)) hr = sd->SetUINT32(kFrameSourceTypes, 1);
        Lock state(lock_);
        if (SUCCEEDED(hr)) descriptor_.hold(sd.get());
        return hr;
    }

    static HRESULT make_type(camera::Size s, IMFMediaType** out) {
        HRESULT hr = MFCreateMediaType(out);
        if (FAILED(hr)) return hr;
        IMFMediaType& t = **out;
        const auto pair = [](UINT32 a, UINT32 b) { return UINT64(a) << 32 | b; };
        t.SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        t.SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        t.SetUINT64(MF_MT_FRAME_SIZE, pair(s.width, s.height));
        for (const GUID& k : {MF_MT_FRAME_RATE, MF_MT_FRAME_RATE_RANGE_MIN, MF_MT_FRAME_RATE_RANGE_MAX}) t.SetUINT64(k, pair(kRate, 1));
        t.SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, pair(1, 1));
        t.SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        t.SetUINT32(MF_MT_DEFAULT_STRIDE, s.width);
        t.SetUINT32(MF_MT_SAMPLE_SIZE, UINT32(s.width) * s.height * 3 / 2);
        t.SetUINT32(MF_MT_AVG_BITRATE, UINT32(s.width) * s.height * 12 * kRate);
        t.SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE);
        t.SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        t.SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT601);
        return t.SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    }

    // Ends the thread and the camera's stream. Not with the lock held: the thread needs it to come to its end. Who starts the
    // source while it runs, with pictures of another size, still waits for those that it has asked for, and asks for no more
    // until they are there: these stay.
    void end_thread(bool stays = false) {
        HANDLE t;
        {
            Lock l(lock_);
            running_ = false, end_ = true;
            t = thread_, thread_ = nullptr;
            if (wake_) SetEvent(wake_);
        }
        if (!t) return;
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
        phone_.stop();
        Lock l(lock_);
        for (; waiting_ && !stays; --waiting_, first_ = (first_ + 1) % ARRAYSIZE(tokens_))
            if (tokens_[first_]) tokens_[first_]->Release();
    }

    // The thread: for each sample that was asked for the newest picture that nobody has had yet.
    void deliver() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        UINT64 seen = memory_->written;
        ULONGLONG asked = GetTickCount64();
        for (HRESULT hr = S_OK; SUCCEEDED(hr);) {
            bool wanted;
            {
                Lock l(lock_);
                if (end_) break;
                wanted = waiting_ != 0;
            }
            if (!wanted) {
                WaitForSingleObject(wake_, INFINITE);
                continue;
            }
            if (GetTickCount64() - asked > 2000) {  // the switch in Settings counts for who has the camera already, too
                asked = GetTickCount64();
                if (!windows_allows_it()) hr = E_ACCESSDENIED;
            }
            News n = {};
            if (SUCCEEDED(hr)) hr = phone_.ask(camera::kWait, seen, n);
            if (SUCCEEDED(hr) && n.state == State::Denied) hr = E_ACCESSDENIED;
            if (SUCCEEDED(hr) && (n.state == State::Lost || n.state == State::None)) hr = MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED;
            if (FAILED(hr)) {
                say("[camera] camera %u: %08x", camera_, UINT32(hr));
                events_->QueueEventParamVar(MEError, GUID{}, hr, nullptr);
                break;
            }
            if (n.written <= seen) continue;
            Ref<IMFSample> sample;
            hr = take(n.written, sample.out());
            seen = n.written;
            if (hr != S_OK) continue;  // it was not whole any more, or belongs to the stream before
            IUnknown* token;
            {
                Lock l(lock_);
                if (!waiting_) continue;
                token = tokens_[first_], first_ = (first_ + 1) % ARRAYSIZE(tokens_), --waiting_;
            }
            if (token) sample->SetUnknown(MFSampleExtension_Token, token), token->Release();
            stream_.queue_->QueueEventParamUnk(MEMediaSample, GUID{}, S_OK, sample.get());
        }
        CoUninitialize();
    }

    HRESULT take(UINT64 number, IMFSample** out) const {
        const camera::Picture& p = memory_->pictures[number % camera::kPlaces];
        const UINT32 width = p.width, height = p.height;
        const LONGLONG taken = LONGLONG(p.taken);
        if (p.number.load(std::memory_order_acquire) != number || p.stream != id_ || UINT64(width) * height * 3 / 2 > camera::kPlace) return S_FALSE;
        Ref<IMFMediaBuffer> buffer;
        Ref<IMF2DBuffer> rows;
        BYTE* to = nullptr;
        LONG pitch = 0;
        HRESULT hr = MFCreate2DMediaBuffer(width, height, MFVideoFormat_NV12.Data1, FALSE, buffer.out());
        if (SUCCEEDED(hr)) hr = buffer->QueryInterface(k2DBuffer, reinterpret_cast<void**>(rows.out()));
        if (SUCCEEDED(hr)) hr = rows->Lock2D(&to, &pitch);
        if (FAILED(hr)) return hr;
        const BYTE* from = reinterpret_cast<const BYTE*>(memory_) + camera::place_of(number);
        if (pitch == LONG(width)) memcpy(to, from, width * height * 3 / 2);
        else for (UINT32 y = 0; y < height * 3 / 2; ++y) memcpy(to + LONG(y) * pitch, from + y * width, width);
        rows->Unlock2D();
        std::atomic_thread_fence(std::memory_order_acquire);
        if (p.number.load(std::memory_order_relaxed) != number) return S_FALSE;
        buffer->SetCurrentLength(width * height * 3 / 2);
        hr = MFCreateSample(out);
        if (SUCCEEDED(hr)) hr = (*out)->AddBuffer(buffer.get());
        if (FAILED(hr)) return hr;
        (*out)->SetSampleTime(taken);
        (*out)->SetSampleDuration(10000000 / kRate);
        (*out)->SetUINT64(kDeviceTimestamp, UINT64(taken));
        return (*out)->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
    }

    LONG references_ = 1;
    SRWLOCK lock_ = SRWLOCK_INIT, opening_ = SRWLOCK_INIT;
    VideoStream stream_;
    Ref<IMFMediaEventQueue> events_;
    Ref<IMFAttributes> attributes_, stream_attributes_;
    Ref<IMFStreamDescriptor> descriptor_;
    Phone phone_;
    UINT32 camera_ = 0;
    const Shared* memory_ = nullptr;
    UINT32 id_ = 0;
    bool shut_ = false, started_ = false, running_ = false, end_ = false;
    HANDLE thread_ = nullptr, wake_ = nullptr;
    IUnknown* tokens_[32] = {};
    UINT32 first_ = 0, waiting_ = 0;
};

HRESULT VideoStream::QueryInterface(REFIID id, void** out) {
    if (!out) return E_POINTER;
    if (!IsEqualIID(id, kUnknown) && !IsEqualIID(id, kEvents) && !IsEqualIID(id, kMediaStream)) return *out = nullptr, E_NOINTERFACE;
    *out = static_cast<IMFMediaStream*>(this);
    AddRef();
    return S_OK;
}
ULONG VideoStream::AddRef() { return source_.AddRef(); }
ULONG VideoStream::Release() { return source_.Release(); }
HRESULT VideoStream::GetMediaSource(IMFMediaSource** out) {
    if (!out) return E_POINTER;
    (*out = &source_)->AddRef();
    return S_OK;
}
HRESULT VideoStream::GetStreamDescriptor(IMFStreamDescriptor** out) { return out ? *out = nullptr, source_.give_descriptor(out) : E_POINTER; }
HRESULT VideoStream::RequestSample(IUnknown* token) { return source_.request(token); }

class Factory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (!IsEqualIID(id, kUnknown) && !IsEqualIID(id, kClassFactory)) return *out = nullptr, E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this);
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* s = new Source;
        HRESULT hr = s->init();
        if (SUCCEEDED(hr)) hr = s->QueryInterface(id, out);
        s->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override { return lock ? InterlockedIncrement(&g_objects) : InterlockedDecrement(&g_objects), S_OK; }
} g_factory;

}  // namespace

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID id, void** out) {
    if (out) *out = nullptr;
    return IsEqualCLSID(c, kSource) ? g_factory.QueryInterface(id, out) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" HRESULT WINAPI DllCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
