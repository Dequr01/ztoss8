// Camera+: the picture of the phone's cameras, and photos of it in the folder "Camera Roll".
//
// The app gets each picture itself (MediaFrameReader) and draws it: one pixel for each four, already turned. So the photo is
// simply the next whole picture, and the camera need not be stopped for it.
#include "app.hpp"
#include "xaml.gen.h"
#include "picture.hpp"
using namespace Windows::Devices::Enumeration;
using namespace Windows::Media::Capture;
using namespace Windows::Media::Capture::Frames;
using namespace Windows::Media::MediaProperties;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml::Media::Imaging;
IMPORT HANDLE CreateFileW(const char16_t*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int DeviceIoControl(HANDLE, u32, const void*, u32, void*, u32, u32*, void*);

// The memory behind two kinds of objects.
struct IMemoryBufferByteAccess : IUnknown { static constexpr GUID iid{0x5b0d3235, 0x4dba, 0x4d44, {0x86, 0x5e, 0x8f, 0x1d, 0x0e, 0x4f, 0xd0, 0x4d}}; virtual HRESULT GetBuffer(u8**, u32*) = 0; };
struct IBufferByteAccess : IUnknown { static constexpr GUID iid{0x905a0fef, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}}; virtual HRESULT Buffer(u8**) = 0; };

// What Windows has no words for: how the sensors lie in the phone, and how the phone is held. The kernel's device tells it
// (kernel/driver/common/camera.hpp). Not with CreateFile2: in an app that refuses every device (4252).
struct Phone {
    HANDLE h = CreateFileW(u"\\\\.\\PntCamera", 0xC0000000, 3, nullptr, 3, 0, nullptr);
    bool ask(u32 what, const void* in, u32 n, void* out, u32 m) const { u32 got = 0; return h != (HANDLE)-1 && DeviceIoControl(h, what, in, n, out, m, &got, nullptr); }
    int sensor(bool front) const { struct { u32 front, turn, count, sizes[24]; } d{}; u32 which = front; return ask(0x222200, &which, 4, &d, sizeof d) ? (int)d.turn : front ? 270 : 90; }
    int position() const { u32 p = 0; return ask(0x222214, nullptr, 0, &p, 4) ? (int)p : 0; }  // clockwise from upright
};

struct Camera : App {
    Page p; Phone phone; bool front = false, visible = true;
    int round = 0;       // counts the openings and closings: what belongs to an earlier one is of no interest
    bool opening = false; int sensor = 90, position = 0;
    Ref<IMediaCapture> capture; Ref<IMediaFrameReader> reader;
    Ref<IWriteableBitmap> bitmap; int width = 0, height = 0;
    Ref<IDispatcherTimer> looks, blinks;
    Text path;           // the last photo
    u32 painted = 0; u64 since = 0;  // for the log: how many pictures were drawn, from the first one on

    // Shared with the threads on which pictures arrive.
    Pixels live, whole;
    i32 drawn = 1;       // `live` has been drawn, and may be filled again
    i32 wanted = 0;      // 1: the next picture is to be a photo; 2: it is in `whole`
    i32 arrives = 0;     // a picture is being worked on
    i32 whole_turn = 0;

    Page start() override {
        p = page(xaml_main); front = store.get(u"front", i64(0)); path = store.get(u"last");
        on(p.find<IButtonBase>(u"take"), &IButtonBase::add_Click, [this] { take(); });
        on(p.find<IButtonBase>(u"other"), &IButtonBase::add_Click, [this] { front = !front; run().leave(); });
        on(p.find<IButtonBase>(u"retry"), &IButtonBase::add_Click, [this] { run().leave(); });
        on(p.find<IButtonBase>(u"last"), &IButtonBase::add_Click, [this] { view().leave(); });
        looks = every(400, [this] { look(); });
        blinks = every(90, [this] { set(p.find<IUIElement>(u"blink"), &IUIElement::put_Opacity, 0.0); set(blinks, &IDispatcherTimer::Stop); });
        run().leave(); picture_of_last().leave();
        return p;
    }
    void keep() override { store.put(u"front", front); store.put(u"last", path); }
    bool back() override { auto v = p.find<IUIElement>(u"viewer"); if (ask(v, &IUIElement::get_Visibility) != Visibility::Visible) return false; show(v, false); return true; }
    // Nobody looks: the camera is given back at once.
    void seen(bool yes) override {
        visible = yes; set(looks, yes ? &IDispatcherTimer::Start : &IDispatcherTimer::Stop);
        if (!yes) rest(); else if (!capture && !opening) run().leave();
    }

    // The signs turn with the phone.
    void look() {
        int now = phone.position(); if (now == position) return;
        position = now; double angle = now == 270 ? 90 : -now;
        for (auto n : {u"turn1", u"turn2"}) set(p.find<IRotateTransform>(n), &IRotateTransform::put_Angle, angle);
    }
    void tell(const Text& t) { write(p.find<ITextBlock>(u"words"), t); show(p.find<IUIElement>(u"notice"), (bool)t); enable(p.find<IControl>(u"take"), false); }

    void rest() {
        if (painted > 1) say(u"[camera] " + Text::of(painted) + u" pictures in " + Text::of(GetTickCount64() - since) + u" ms");
        painted = 0;
        ++round; opening = false; i32 asked = 1; __atomic_compare_exchange_n(&wanted, &asked, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);  // a photo that is taken already is still saved
        enable(p.find<IControl>(u"take"), false);
        set(p.find<IImage>(u"live"), &IImage::put_Source, (IImageSource*)nullptr); bitmap = nullptr;  // the last picture does not stay
        if (reader) { ask(reader, &IMediaFrameReader::StopAsync); auto c = as<IClosable>(reader); if (c) c->Close(); }
        if (capture) { auto c = as<IClosable>(capture); if (c) c->Close(); }
        reader = nullptr, capture = nullptr;
    }
    Job<> run() {
        rest(); const int mine = round; opening = true; tell(Text());
        HRESULT hr = co_await begin(mine);
        if (mine != round) co_return;  // another one has begun meanwhile
        opening = false;
        if (hr >= 0) { enable(p.find<IControl>(u"take"), true); co_return; }
        rest(); tell(reason((u32)hr));
    }
    Text reason(u32 e) const {
        return e == 0x80070490 ? tr(u"No camera was found.", u"没有找到摄像头。")
             : e == 0x80070005 ? tr(u"The camera may not be used. It can be allowed in Settings > Privacy > Camera, and in Android's settings for this app.", u"没有使用相机的权限。可以在“设置 > 隐私 > 相机”中允许，并在 Android 的应用设置里允许。")
             : e == 0xC00D3704 || e == 0xC00D3EA3 ? Text(tr(u"Another program is using the camera.", u"另一个程序正在使用相机。"))
             : e == 0x80070015 ? tr(u"Windows is still setting up the camera. Please try again in a minute.", u"Windows 还在准备相机，请过一分钟再试。")
             : Text(tr(u"The camera does not work: ", u"相机无法工作：")) + hex(e) + u" (" + Text::of((i64)step) + u")";
    }
    int step = 0;  // of begin(), for the message: 1 MediaCapture, 2 the reader, 3 its start, 4 later
    Job<HRESULT> begin(int mine) {
        auto found = co_await ask(statics<IDeviceInformationStatics>(u"Windows.Devices.Enumeration.DeviceInformation"), &IDeviceInformationStatics::FindAllAsyncDeviceClass, DeviceClass::VideoCapture);
        if (mine != round) co_return 0;
        Text id; bool is_front = false; u32 count = 0;
        if (found) for (auto d : each(found.value)) {
            auto place = ask(d, &IDeviceInformation::get_EnclosureLocation); bool f = place && ask(place, &IEnclosureLocation::get_Panel) == Panel::Front;
            if (!id || f == front) id = ask(d, &IDeviceInformation::get_Id), is_front = f;
            ++count;
        }
        if (!id) co_return (HRESULT)0x80070490;
        front = is_front; show(p.find<IUIElement>(u"other"), count > 1);
        // Windows lists the pictures of a camera for apps a moment after its first start with it (apps/setup, cameras()).
        Ref<IMediaCapture> c; Ref<IMediaFrameSource> source; step = 1;
        for (int i = 0; !source; ++i) {
            if (i == 25) co_return (HRESULT)0x80070015;
            if (i) { if (i == 1) { say(u"[camera] Windows has no pictures of this camera yet"); tell(tr(u"Windows is setting up the camera…", u"Windows 正在准备相机……")); } co_await Pause{1000}; if (mine != round) co_return 0; }
            if (c) { auto x = as<IClosable>(c); if (x) x->Close(); capture = nullptr; }
            auto settings = create<IMediaCaptureInitializationSettings>(u"Windows.Media.Capture.MediaCaptureInitializationSettings");
            set(settings, &IMediaCaptureInitializationSettings::put_VideoDeviceId, id.h);
            set(settings, &IMediaCaptureInitializationSettings::put_StreamingCaptureMode, StreamingCaptureMode::Video);
            set(settings, &IMediaCaptureInitializationSettings5::put_MemoryPreference, MediaCaptureMemoryPreference::Cpu);
            c = create<IMediaCapture>(u"Windows.Media.Capture.MediaCapture");
            auto ready = co_await ask(c, &IMediaCapture::InitializeWithSettingsAsync, settings.p);
            if (mine != round) { auto x = as<IClosable>(c); if (x) x->Close(); co_return 0; }
            if (!ready) { say(u"[camera] MediaCapture: " + hex((u32)ready.hr)); co_return ready.hr; }
            capture = c;
            auto all = as<IIterable<IKeyValuePair<HSTRING, IMediaFrameSource*>*>>(ask(c, &IMediaCapture5::get_FrameSources), piid<"IIterable<IKeyValuePair<String, MediaFrameSource>>">);
            if (all) {
                Ref<IIterator<IKeyValuePair<HSTRING, IMediaFrameSource*>*>> at; all->First(at.out()); bool more = false;
                if (at && at->get_HasCurrent(&more) >= 0 && more) source = ask(ask(at, &IIterator<IKeyValuePair<HSTRING, IMediaFrameSource*>*>::get_Current), &IKeyValuePair<HSTRING, IMediaFrameSource*>::get_Value);
            }
        }
        step = 2; tell(Text());
        on(c, &IMediaCapture::add_Failed, [this, mine](IMediaCapture*, IMediaCaptureFailedEventArgs* a) {
            const u32 e = ask(a, &IMediaCaptureFailedEventArgs::get_Code); say(u"[camera] it failed: " + hex(e));
            ui([this, mine, e] { if (mine != round) return; rest(); tell(reason(e)); });
        });
        // The largest one in the shape of a photo.
        Ref<IMediaFrameFormat> best; u32 most = 0;
        for (auto f : each(ask(source, &IMediaFrameSource::get_SupportedFormats))) {
            auto v = ask(f, &IMediaFrameFormat::get_VideoFormat); u32 w = ask(v, &IVideoMediaFrameFormat::get_Width), h = ask(v, &IVideoMediaFrameFormat::get_Height), size = w * h * (w * 3 == h * 4 ? 4 : 1);
            if (size > most) most = size, best = f;
        }
        if (best) { auto chosen = co_await ask(source, &IMediaFrameSource::SetFormatAsync, best.p); if (!chosen) say(u"[camera] the size cannot be chosen: " + hex((u32)chosen.hr)); }
        if (mine != round) co_return 0;
        auto made = co_await ask(c, &IMediaCapture5::CreateFrameReaderWithSubtypeAsync, source.p, Text(u"NV12").h);
        if (mine != round) co_return 0;
        if (!made) { say(u"[camera] no reader: " + hex((u32)made.hr)); co_return made.hr; }
        reader = made.value; sensor = phone.sensor(front); if (phone.h == (HANDLE)-1) say(u"[camera] the phone's device cannot be opened: how the pictures are to be turned is a guess");
        __atomic_store_n(&drawn, 1, __ATOMIC_SEQ_CST);
        on(reader, &IMediaFrameReader::add_FrameArrived, [this, mine](IMediaFrameReader* r, IMediaFrameArrivedEventArgs*) { arrived(r, mine); });
        step = 3; auto runs = co_await ask(reader, &IMediaFrameReader::StartAsync);
        if (mine != round) co_return 0;
        if (!runs) { say(u"[camera] the reader does not start: " + hex((u32)runs.hr)); co_return runs.hr; }
        if (runs.value != MediaFrameReaderStartStatus::Success) say(u"[camera] the reader does not start: status " + Text::of((i64)runs.value));
        if (runs.value == MediaFrameReaderStartStatus::Success) step = 4;
        co_return runs.value == MediaFrameReaderStartStatus::Success ? 0 : runs.value == MediaFrameReaderStartStatus::ExclusiveControlNotAvailable ? (HRESULT)0xC00D3704 : E_FAIL;
    }

    // On a thread of Windows. One at a time; a picture that comes while the last one is not drawn yet is left out.
    void arrived(IMediaFrameReader* r, int mine) {
        if (__atomic_exchange_n(&arrives, 1, __ATOMIC_SEQ_CST)) return;
        const bool photo = __atomic_load_n(&wanted, __ATOMIC_SEQ_CST) == 1, draw = __atomic_load_n(&drawn, __ATOMIC_SEQ_CST);
        if ((photo || draw) && mine == __atomic_load_n(&round, __ATOMIC_SEQ_CST)) {
            Ref<IMediaFrameReference> frame; r->TryAcquireLatestFrame(frame.out());
            if (frame) { work(ask(ask(frame, &IMediaFrameReference::get_VideoMediaFrame), &IVideoMediaFrame::get_SoftwareBitmap), photo, draw, mine); auto c = as<IClosable>(frame); if (c) c->Close(); }
        }
        __atomic_store_n(&arrives, 0, __ATOMIC_SEQ_CST);
    }
    void work(const Ref<ISoftwareBitmap>& b, bool photo, bool draw, int mine) {
        if (!b || ask(b, &ISoftwareBitmap::get_BitmapPixelFormat) != BitmapPixelFormat::Nv12) return;
        auto lock = ask(b, &ISoftwareBitmap::LockBuffer, BitmapBufferAccessMode::Read); if (!lock) return;
        auto ref = ask(lock, &IMemoryBuffer::CreateReference); auto access = as<IMemoryBufferByteAccess>(ref); u8* at = nullptr; u32 n = 0;
        if (access && access->GetBuffer(&at, &n) >= 0 && at) {
            BitmapPlaneDescription l = ask(lock, &IBitmapBuffer::GetPlaneDescription, 0), c = ask(lock, &IBitmapBuffer::GetPlaneDescription, 1);
            Nv12 from{at + l.StartIndex, at + c.StartIndex, l.Stride, c.Stride, l.Width, l.Height};
            if (photo) {
                convert(from, whole_turn, false, false, whole); __atomic_store_n(&wanted, 2, __ATOMIC_SEQ_CST);
                ui([this] { save_photo().leave(); });
            }
            if (draw) {
                convert(from, sensor, front, true, live); __atomic_store_n(&drawn, 0, __ATOMIC_SEQ_CST);
                ui([this, mine] { if (mine == round && reader) paint(); else __atomic_store_n(&drawn, 1, __ATOMIC_SEQ_CST); });
            }
        }
        for (IUnknown* o : {(IUnknown*)ref.p, (IUnknown*)lock.p}) { auto c = as<IClosable>(o); if (c) c->Close(); }
    }
    void paint() {
        if (!painted++) since = GetTickCount64();
        if (!bitmap || width != live.width || height != live.height) {
            width = live.width, height = live.height;
            bitmap = ask(statics<IWriteableBitmapFactory>(u"Windows.UI.Xaml.Media.Imaging.WriteableBitmap"), &IWriteableBitmapFactory::CreateInstanceWithDimensions, width, height);
            set(p.find<IImage>(u"live"), &IImage::put_Source, as<IImageSource>(bitmap).p);
        }
        auto access = as<IBufferByteAccess>(ask(bitmap, &IWriteableBitmap::get_PixelBuffer)); u8* to = nullptr;
        if (access && access->Buffer(&to) >= 0) { memcpy(to, live.p.p, (size_t)width * height * 4); set(bitmap, &IWriteableBitmap::Invalidate); }
        __atomic_store_n(&drawn, 1, __ATOMIC_SEQ_CST);
    }

    void take() {
        if (!reader || __atomic_load_n(&wanted, __ATOMIC_SEQ_CST)) return;
        look(); whole_turn = (sensor + (front ? 360 - position : position)) % 360;  // so that it is upright as the phone is held now
        enable(p.find<IControl>(u"take"), false); __atomic_store_n(&wanted, 1, __ATOMIC_SEQ_CST);
        set(p.find<IUIElement>(u"blink"), &IUIElement::put_Opacity, 0.8); set(blinks, &IDispatcherTimer::Start);
    }
    Job<> save_photo() {
        const int mine = round; SystemTime t; GetLocalTime(&t);
        Text name = u"IMG_" + Text::of(t.year, 4) + Text::of(t.month, 2) + Text::of(t.day, 2) + u"_" + Text::of(t.hour, 2) + Text::of(t.minute, 2) + Text::of(t.second, 2) + u".jpg";
        Ref<IStorageFolder> folder = ask(statics<IKnownFoldersCameraRollStatics>(u"Windows.Storage.KnownFolders"), &IKnownFoldersCameraRollStatics::get_CameraRoll);
        auto file = co_await ask(folder, &IStorageFolder::CreateFileAsync, name.h, CreationCollisionOption::GenerateUniqueName);
        bool good = false;
        if (file) {
            auto stream = co_await ask(file.value, &IStorageFile::OpenAsync, FileAccessMode::ReadWrite);
            if (stream) {
                auto encoders = statics<IBitmapEncoderStatics>(u"Windows.Graphics.Imaging.BitmapEncoder");
                auto e = co_await ask(encoders, &IBitmapEncoderStatics::CreateAsync, ask(encoders, &IBitmapEncoderStatics::get_JpegEncoderId), stream.value.p);
                if (e && set(e.value, &IBitmapEncoder::SetPixelData, BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, (u32)whole.width, (u32)whole.height, 96.0, 96.0, whole.p.n * 4, (u8*)whole.p.p) >= 0)
                    good = (bool)co_await ask(e.value, &IBitmapEncoder::FlushAsync);
                auto c = as<IClosable>(stream.value); if (c) c->Close();
            }
            if (good) path = ask(file.value, &IStorageItem::get_Path);
            else co_await ask(file.value, &IStorageItem::DeleteAsyncOverloadDefaultOptions);
        }
        __atomic_store_n(&wanted, 0, __ATOMIC_SEQ_CST);
        if (mine == round && reader) enable(p.find<IControl>(u"take"), true);
        if (good) { say(u"[camera] " + Text::of(whole.width) + u"x" + Text::of(whole.height)); save(); co_await picture_of_last(); }
        else message(tr(u"The photo could not be saved.", u"照片无法保存。")).leave();
    }
    // The last photo, in the given size (0: as it is); nothing if it is gone.
    Job<Ref<IBitmapImage>> load(int size) {
        if (!path) co_return nullptr;
        auto file = co_await ask(statics<IStorageFileStatics>(u"Windows.Storage.StorageFile"), &IStorageFileStatics::GetFileFromPathAsync, path.h);
        if (!file) co_return nullptr;
        auto stream = co_await ask(file.value, &IStorageFile::OpenAsync, FileAccessMode::Read);
        if (!stream) co_return nullptr;
        auto image = create<IBitmapImage>(u"Windows.UI.Xaml.Media.Imaging.BitmapImage");
        if (size) set(image, &IBitmapImage::put_DecodePixelWidth, size);
        auto done = co_await ask(image, &IBitmapSource::SetSourceAsync, stream.value.p);
        co_return done ? image : nullptr;
    }
    Job<> picture_of_last() {
        auto image = co_await load(160); show(p.find<IUIElement>(u"last"), (bool)image.p);
        if (image) set(p.find<IImageBrush>(u"small"), &IImageBrush::put_ImageSource, as<IImageSource>(image).p); else path = Text();
    }
    Job<> view() {
        auto image = co_await load(0); if (!image) { co_await picture_of_last(); co_return; }
        set(p.find<IImage>(u"photo"), &IImage::put_Source, as<IImageSource>(image).p); write(p.find<ITextBlock>(u"name"), path.mid((u32)(path.rfind('\\') + 1)));
        show(p.find<IUIElement>(u"viewer"), true);
    }
};
APP(Camera)
