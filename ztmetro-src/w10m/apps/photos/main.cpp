// Photos+: the pictures of the phone's picture folders as small squares, newest first; one of them over the whole screen,
// with pinch and double tap for its size and a swipe to the next. Opens a file that File Explorer hands over, together with
// the others of its folder.
#include "app.hpp"
#include "xaml.gen.h"
using namespace Windows::Storage::Search;
using namespace Windows::Storage::Streams;
using namespace Windows::Storage::FileProperties;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::Globalization::DateTimeFormatting;
using namespace Windows::Graphics::Display;

struct Picture { Ref<IStorageFile> file; Text path; i64 when = 0; };
struct Photos;
static Photos* photos;
static Ref<IBitmapImage> new_bitmap() { return create<IBitmapImage>(u"Windows.UI.Xaml.Media.Imaging.BitmapImage"); }

// Gives the viewer's page the picture for its number. XAML asks when it makes the page of a picture and lets go of it when
// the page is used for another one, so only the three around the shown one are in memory.
struct Converter final : Windows::UI::Xaml::Data::IValueConverter {
    HRESULT QueryInterface(const GUID& g, void** out) override { if (!(g == iid || g == IUnknown::iid || g == IInspectable::iid || g == kAgile)) { *out = nullptr; return E_NOINTERFACE; } *out = this; return 0; }
    u32 AddRef() override { return 2; }  // one for the life of the app
    u32 Release() override { return 1; }
    HRESULT GetIids(u32* n, GUID** g) override { *n = 0; *g = nullptr; return 0; }
    HRESULT GetRuntimeClassName(HSTRING* h) override { return WindowsCreateString(u"W10M.Picture", 12, h); }
    HRESULT GetTrustLevel(u32* t) override { *t = 0; return 0; }
    HRESULT Convert(IInspectable* value, Windows::UI::Xaml::Interop::TypeName, IInspectable*, HSTRING, IInspectable** result) override;
    HRESULT ConvertBack(IInspectable*, Windows::UI::Xaml::Interop::TypeName, IInspectable*, HSTRING, IInspectable** result) override { *result = nullptr; return E_NOINTERFACE; }
};

struct Photos : App {
    Page p; Ref<IInspectable> grid, flip; Ref<IVector<IInspectable*>> small, large;
    List<Picture> all;                                // by number; a number stays with its picture, also after it is deleted
    struct Wish { Ref<IImage> image; int id; }; List<Wish> wishes; int loading = 0;       // small pictures still to be loaded
    struct Big { int id; Ref<IBitmapImage> bitmap; bool full; }; List<Big> big;           // the last few of the viewer
    bool viewing = false, visitor = false, bars = true, reading = false; int before = -1;  // visitor: opened by File Explorer
    Text wanted;                                      // the picture to return to
    static constexpr int kSmall = 256;                // pixels

    Page start() override {
        photos = this; static Converter converter; bool replaced;
        auto resources = as<IMap<IInspectable*, IInspectable*>>(ask(ask(statics<IApplicationStatics>(u"Windows.UI.Xaml.Application"), &IApplicationStatics::get_Current), &IApplication::get_Resources), piid<"IMap<Object,Object>">);
        if (resources) resources->Insert(box(Text(u"picture")).p, &converter, &replaced);
        p = page(xaml_main); grid = p.find<IInspectable>(u"grid"); flip = p.find<IInspectable>(u"flip");
        small = items(grid); large = items(flip);
        on(grid, &IListViewBase::add_ItemClick, [this](IInspectable*, IItemClickEventArgs* e) { view(place(small, unbox_int(ask(e, &IItemClickEventArgs::get_ClickedItem).p))); });
        on(grid, &IListViewBase2::add_ContainerContentChanging, [this](IListViewBase*, IContainerContentChangingEventArgs* e) { square(e); });
        on(grid, &IFrameworkElement::add_SizeChanged, [this](IInspectable*, ISizeChangedEventArgs* e) { measure(ask(e, &ISizeChangedEventArgs::get_NewSize).Width - 2); });
        on(flip, &ISelector::add_SelectionChanged, [this] { turned(); });
        on(flip, &IFrameworkElement::add_SizeChanged, [this](IInspectable*, ISizeChangedEventArgs* e) { if (ask(e, &ISizeChangedEventArgs::get_PreviousSize).Width > 0) for (auto& b : big) if (!b.full) load_big(b.bitmap, b.id, false).leave(); });  // the phone was turned
        on(flip, &IUIElement::add_Tapped, [this] { bars = !bars; draw_bars(); });
        on(flip, &IUIElement::add_DoubleTapped, [this](IInspectable*, IDoubleTappedRoutedEventArgs* e) { bars = !bars; draw_bars(); zoom(e); });
        on(p.find<IButtonBase>(u"refresh"), &IButtonBase::add_Click, [this] { read().leave(); });
        on(p.find<IButtonBase>(u"erase"), &IButtonBase::add_Click, [this] { erase().leave(); });
        on(p.find<IButtonBase>(u"details"), &IButtonBase::add_Click, [this] { details().leave(); });
        if (returning) wanted = store.get(u"view");
        read().leave();
        return p;
    }
    static Ref<IVector<IInspectable*>> items(const Ref<IInspectable>& list) { return as<IVector<IInspectable*>>(ask(list, &IItemsControl::get_Items), piid<"IVector<Object>">); }
    static int count(const Ref<IVector<IInspectable*>>& v) { u32 n = 0; if (v) v->get_Size(&n); return (int)n; }
    static int id_at(const Ref<IVector<IInspectable*>>& v, int i) { Ref<IInspectable> o; if (i < 0 || !v || v->GetAt((u32)i, o.out()) < 0) return -1; return unbox_int(o); }
    static int place(const Ref<IVector<IInspectable*>>& v, int id) { for (int i = 0, n = count(v); i < n; ++i) if (id_at(v, i) == id) return i; return -1; }

    // ---- the collection ----
    // The picture library of the phone: C:\Data\Users\Public\Pictures and the like on a memory card. The folder Pictures of the
    // user's profile is another one; the capability does not open it to apps, but its files open from File Explorer.
    Job<> read() {
        if (reading) co_return;
        reading = true; show(p.find<IUIElement>(u"busy"), true); show(p.find<IUIElement>(u"nothing"), false);
        small->Clear(); wishes.clear(); draw_count();
        List<Picture> found; auto known = statics<IKnownFoldersStatics>(u"Windows.Storage.KnownFolders"); auto library = ask(known, &IKnownFoldersStatics::get_PicturesLibrary);
        auto options = create<IQueryOptions>(u"Windows.Storage.Search.QueryOptions"); auto ends = ask(options, &IQueryOptions::get_FileTypeFilter);
        for (auto e : {u".jpg", u".jpeg", u".png", u".bmp", u".gif"}) if (ends) ends->Append(Text(e).h);
        set(options, &IQueryOptions::put_FolderDepth, FolderDepth::Deep);
        auto query = ask(library, &IStorageFolderQueryOperations::CreateFileQueryWithOptions, options.p);
        for (u32 from = 0;; from += 200) {
            auto some = co_await ask(query, &IStorageFileQueryResult::GetFilesAsync, from, 200u); if (!some) break;
            u32 n = 0; for (auto f : each(some.value)) ++n, found.add({f, ask(f, &IStorageItem::get_Path), ask(f, &IStorageItem::get_DateCreated).UniversalTime});
            if (n < 200) break;
        }
        // Newest first.
        for (u32 gap = found.size() / 2; gap; gap /= 2) for (u32 i = gap; i < found.size(); ++i) for (u32 k = i; k >= gap && later(found[k], found[k - gap]); k -= gap) { Picture t = found[k]; found[k] = found[k - gap]; found[k - gap] = t; }
        for (auto& f : found) { small->Append(box((int)all.size())); all.add(f); }
        reading = false; show(p.find<IUIElement>(u"busy"), false); show(p.find<IUIElement>(u"nothing"), !found.size()); draw_count();
        if (wanted && !viewing) for (int i = 0, n = count(small); i < n; ++i) if (all[(u32)id_at(small, i)].path == wanted) { view(i); break; }
        wanted = Text();
    }
    static bool later(const Picture& a, const Picture& b) { return a.when != b.when ? a.when > b.when : compare(a.path, b.path) > 0; }
    static int compare(const Text& a, const Text& b) { u32 i = 0; while (i < a.size() && i < b.size() && a[i] == b[i]) ++i; return (i < a.size() ? a[i] : 0) - (i < b.size() ? b[i] : 0); }
    void draw_count() { int n = count(small); write(p.find<ITextBlock>(u"count"), n ? Text::of(n) : Text()); }
    // As many squares in a row as fit at about 118 units each, without a rest.
    void measure(double width) {
        auto panel = as<IItemsWrapGrid>(ask(grid, &IItemsControl2::get_ItemsPanelRoot)); if (!panel || width < 1) return;
        int n = max((int)(width / 118 + .5), 3); double side = (double)(int)(width / n * 4) / 4;
        set(panel, &IItemsWrapGrid::put_ItemWidth, side); set(panel, &IItemsWrapGrid::put_ItemHeight, side);
    }
    static Ref<IImage> image_in(const Ref<IInspectable>& container) {
        for (auto child : each(ask(as<IPanel>(ask(container, &IContentControl2::get_ContentTemplateRoot)), &IPanel::get_Children))) return as<IImage>(child);
        return {};
    }
    void square(IContainerContentChangingEventArgs* e) {
        auto image = image_in(as<IInspectable>(ask(e, &IContainerContentChangingEventArgs::get_ItemContainer))); if (!image) return;
        int id = ask(e, &IContainerContentChangingEventArgs::get_InRecycleQueue) ? -1 : unbox_int(ask(e, &IContainerContentChangingEventArgs::get_Item).p);
        set(image, &IImage::put_Source, nullptr); set(image, &IFrameworkElement::put_Tag, box(id).p); set(e, &IContainerContentChangingEventArgs::put_Handled, true);
        if (id >= 0) { wishes.add({image, id}); fetch(); }
    }
    static bool still(const Ref<IImage>& image, int id) { return unbox_int(ask(image, &IFrameworkElement::get_Tag).p) == id; }
    void fetch() {
        while (loading < 3 && wishes.size()) { Wish w = wishes[wishes.size() - 1]; wishes.remove(wishes.size() - 1); if (still(w.image, w.id)) ++loading, load_small(w.image, w.id).leave(); }
    }
    Job<> load_small(Ref<IImage> image, int id) {
        auto file = all[(u32)id].file; auto bitmap = new_bitmap(); Ref<IRandomAccessStream> stream;
        auto t = co_await ask(file, &IStorageItemProperties::GetThumbnailAsync, ThumbnailMode::SingleItem, (u32)kSmall, ThumbnailOptions::ResizeThumbnail);
        if (t) stream = as<IRandomAccessStream>(t.value);
        if (!stream) { auto o = co_await ask(file, &IStorageFile::OpenAsync, FileAccessMode::Read); stream = o.value; set(bitmap, &IBitmapImage::put_DecodePixelHeight, kSmall); }
        if (stream && still(image, id)) { auto done = co_await ask(bitmap, &IBitmapSource::SetSourceAsync, stream.p); if (done && still(image, id)) set(image, &IImage::put_Source, as<IImageSource>(bitmap).p); }
        --loading; fetch();
    }

    // ---- the viewer ----
    void fill(const List<int>& ids) { large->Clear(); for (int id : ids) large->Append(box(id)); }
    void view(int i) {
        if (i < 0) return;
        List<int> ids; for (int k = 0, n = count(small); k < n; ++k) ids.add(id_at(small, k));
        visitor = false; open_viewer(ids, i);
    }
    void open_viewer(const List<int>& ids, int i) {
        viewing = true; bars = true; before = -1; show(p.find<IUIElement>(u"viewer"), true); show(p.find<IUIElement>(u"collection"), false);
        fill(ids); set(flip, &IUIElement::UpdateLayout);
        set(flip, &IFlipView2::put_UseTouchAnimationsForAllNavigation, false); set(flip, &ISelector::put_SelectedIndex, i); set(flip, &IFlipView2::put_UseTouchAnimationsForAllNavigation, true);
        draw_bars(); turned();
    }
    void close_viewer() { viewing = false; show(p.find<IUIElement>(u"collection"), true); show(p.find<IUIElement>(u"viewer"), false); large->Clear(); big.clear(); store.put(u"view", Text()); }
    int current() { return id_at(large, ask(flip, &ISelector::get_SelectedIndex)); }
    Ref<IScrollViewer> viewer_of(int index) {
        auto c = index < 0 ? Ref<IDependencyObject>() : ask(flip, &IItemContainerMapping::ContainerFromIndex, index); if (!c) return {};
        return as<IScrollViewer>(ask(c, &IContentControl2::get_ContentTemplateRoot));
    }
    void turned() {
        int i = ask(flip, &ISelector::get_SelectedIndex), id = id_at(large, i); if (!viewing || id < 0) return;
        if (before >= 0 && before != i) if (auto v = viewer_of(before)) set(v, &IScrollViewer2::ChangeViewWithOptionalAnimation, nullptr, nullptr, number(1.f).p, true, &ignored);
        before = i; Picture& x = all[(u32)id]; store.put(u"view", x.path); write(p.find<ITextBlock>(u"name"), ask(x.file, &IStorageItem::get_Name));
        write(p.find<ITextBlock>(u"place"), Text::of(i + 1) + u" / " + Text::of(count(large)));
        if (!watch()) { if (!watching) watching = every(100, [this] { if (!viewing || watch()) set(watching, &IDispatcherTimer::Stop); }); set(watching, &IDispatcherTimer::Start); }
    }
    // Sees whether the shown picture is enlarged. XAML makes the page a little later than the selection changes, and a
    // page may come back for another picture, so it is marked once it is watched.
    Ref<IDispatcherTimer> watching;
    bool watch() {
        auto v = viewer_of(ask(flip, &ISelector::get_SelectedIndex)); if (!v) return false;
        if (!as<IPropertyValue>(ask(v, &IFrameworkElement::get_Tag))) {
            set(v, &IFrameworkElement::put_Tag, box(1).p); IScrollViewer* raw = v.p;
            on(v, &IScrollViewer::add_ViewChanged, [this, raw] { float f = ask(raw, &IScrollViewer::get_ZoomFactor); if (f > 1.3f) sharpen(current(), true).leave(); else if (f < 1.02f) sharpen(current(), false).leave(); });
        }
        return true;
    }
    bool ignored = false;
    static Ref<IReference<float>> number(float v) { return as<IReference<float>>(ask(statics<IPropertyValueStatics>(u"Windows.Foundation.PropertyValue"), &IPropertyValueStatics::CreateSingle, v), piid<"IReference<Single>">); }
    static Ref<IReference<double>> number(double v) { return as<IReference<double>>(box(v), piid<"IReference<Double>">); }
    void draw_bars() { show(p.find<IUIElement>(u"top"), bars); show(p.find<IUIElement>(u"bottom"), bars); }
    // Larger around the finger, or whole again. At once: moved smoothly (ChangeView) it ends at the wrong place here.
    void zoom(IDoubleTappedRoutedEventArgs* e) {
        auto v = viewer_of(ask(flip, &ISelector::get_SelectedIndex)); if (!v) return;
        bool in = ask(v, &IScrollViewer::get_ZoomFactor) < 1.05f; Point at = ask(e, &IDoubleTappedRoutedEventArgs::GetPosition, as<IUIElement>(v).p); float f = in ? 2.5f : 1.f;
        set(v, &IScrollViewer2::ChangeViewWithOptionalAnimation, number((double)at.X * (f - 1)).p, number((double)at.Y * (f - 1)).p, number(f).p, true, &ignored);
    }
    // The bitmap is there at once and gets its picture later.
    Ref<IBitmapImage> bitmap_for(int id) {
        auto b = new_bitmap(); if (id < 0 || (u32)id >= all.size()) return b;
        while (big.size() >= 5) big.remove(0);
        big.add({id, b, false}); load_big(b, id, false).leave(); return b;
    }
    // Decoded to as many pixels as the window shows of it, or to all of them (up to 6000 on a side) once it is enlarged.
    Job<> load_big(Ref<IBitmapImage> bitmap, int id, bool all_of_it) {
        auto file = all[(u32)id].file; bool moving = all[(u32)id].path.lower().ends(u".gif");
        if (!moving) {
            auto size = co_await ask(ask(file, &IStorageItemProperties::get_Properties), &IStorageItemContentProperties::GetImagePropertiesAsync);
            if (size) {
                double w = ask(size.value, &IImageProperties::get_Width), h = ask(size.value, &IImageProperties::get_Height), room_w = 6000, room_h = 6000;
                if (!all_of_it) { double scale = ask(ask(statics<IDisplayInformationStatics>(u"Windows.Graphics.Display.DisplayInformation"), &IDisplayInformationStatics::GetForCurrentView), &IDisplayInformation2::get_RawPixelsPerViewPixel); room_w = ask(flip, &IFrameworkElement::get_ActualWidth) * scale; room_h = ask(flip, &IFrameworkElement::get_ActualHeight) * scale; }
                bool wide = w * room_h >= h * room_w, less = room_w > 0 && room_h > 0 && (w > room_w || h > room_h);
                set(bitmap, &IBitmapImage::put_DecodePixelWidth, less && wide ? (int)(room_w + .5) : 0); set(bitmap, &IBitmapImage::put_DecodePixelHeight, less && !wide ? (int)(room_h + .5) : 0);
            }
        }
        auto stream = co_await ask(file, &IStorageFile::OpenAsync, FileAccessMode::Read);
        if (stream) co_await ask(bitmap, &IBitmapSource::SetSourceAsync, stream.value.p);
    }
    // All pixels of the shown picture when it is enlarged, and only those of the window when it is not any more.
    Job<> sharpen(int id, bool full) { for (auto& b : big) if (b.id == id && b.full != full) { b.full = full; co_await load_big(b.bitmap, id, full); co_return; } }

    Job<> erase() {
        int i = ask(flip, &ISelector::get_SelectedIndex), id = id_at(large, i); if (id < 0) co_return;
        if (!co_await question(tr(u"Delete this picture from the phone?", u"要从手机中删除这张图片吗？"), tr(u"delete", u"删除"), tr(u"cancel", u"取消"))) co_return;
        auto done = co_await ask(all[(u32)id].file, &IStorageItem::DeleteAsyncOverloadDefaultOptions);
        if (!done) { co_await message(tr(u"Windows does not allow it to be deleted here.", u"Windows 不允许在这里删除它。")); co_return; }
        int s = place(small, id); if (s >= 0) small->RemoveAt((u32)s);
        draw_count(); i = place(large, id); if (i < 0) co_return;
        large->RemoveAt((u32)i); before = -1; if (count(large)) turned(); else close_viewer();
    }
    static Text date(DateTime t) { return ask(ask(statics<IDateTimeFormatterFactory>(u"Windows.Globalization.DateTimeFormatting.DateTimeFormatter"), &IDateTimeFormatterFactory::CreateDateTimeFormatter, Text(u"shortdate shorttime").h), &IDateTimeFormatter::Format, t); }
    Job<> details() {
        int id = current(); if (id < 0) co_return;
        Picture x = all[(u32)id]; Letters l; l << x.path << u"\n";
        auto size = co_await ask(ask(x.file, &IStorageItemProperties::get_Properties), &IStorageItemContentProperties::GetImagePropertiesAsync);
        if (size) {
            l << Text::of((i64)ask(size.value, &IImageProperties::get_Width)) << u" × " << Text::of((i64)ask(size.value, &IImageProperties::get_Height));
            Text camera = ask(size.value, &IImageProperties::get_CameraModel); auto taken = ask(size.value, &IImageProperties::get_DateTaken);
            auto b = co_await ask(x.file, &IStorageItem::GetBasicPropertiesAsync);
            if (b) { u64 n = ask(b.value, &IBasicProperties::get_Size); l << u", " << (n < 1048576 ? Text::of((i64)((n + 1023) / 1024)) + u" KB" : Text::of((i64)(n / 1048576)) + u"." + Text::of((i64)(n % 1048576 * 10 / 1048576)) + u" MB"); }
            l << u"\n"; if (taken.UniversalTime > 0) l << tr(u"Taken ", u"拍摄于 ") << date(taken) << u"\n"; else if (b) l << tr(u"Changed ", u"修改于 ") << date(ask(b.value, &IBasicProperties::get_DateModified)) << u"\n";
            if (camera) l << camera;
        }
        co_await message(text_of(l));
    }

    // ---- files from outside ----
    using App::open;
    void open(IFileActivatedEventArgs* a) override {
        wanted = Text(); List<int> ids; int at = 0;
        for (auto item : each(ask(a, &IFileActivatedEventArgs::get_Files))) { auto f = as<IStorageFile>(item); if (!f) continue; ids.add((int)all.size()); all.add({f, ask(item, &IStorageItem::get_Path), 0}); }
        if (!ids.size()) return;
        open_viewer(ids, at); visitor = true;
        if (ids.size() == 1) if (auto n = as<IFileActivatedEventArgsWithNeighboringFiles>(a)) if (auto q = ask(n, &IFileActivatedEventArgsWithNeighboringFiles::get_NeighboringFilesQuery)) neighbours(q, ids[0]).leave();
    }
    // The others of the folder, in File Explorer's order, before and after the open one.
    Job<> neighbours(Ref<IStorageFileQueryResult> query, int id) {
        auto list = co_await ask(query, &IStorageFileQueryResult::GetFilesAsync, 0u, 1000u); if (!list || !viewing || current() != id) co_return;
        Text self = all[(u32)id].path; u32 before_it = 0; bool passed = false; List<int> later;
        for (auto f : each(list.value)) {
            Text path = ask(f, &IStorageItem::get_Path); if (path == self) { passed = true; continue; }
            Text l = path.lower(); if (!(l.ends(u".jpg") || l.ends(u".jpeg") || l.ends(u".png") || l.ends(u".bmp") || l.ends(u".gif"))) continue;
            int n = (int)all.size(); all.add({f, path, 0}); if (passed) later.add(n); else large->InsertAt(before_it++, box(n));
        }
        for (int n : later) large->Append(box(n));
        before = -1; turned();
    }
    void again() override { if (visitor) visitor = false, close_viewer(); }
    bool back() override { if (!viewing || visitor) return false; close_viewer(); return true; }
    void keep() override { if (visitor) store.put(u"view", Text()); }
};
HRESULT Converter::Convert(IInspectable* value, Windows::UI::Xaml::Interop::TypeName, IInspectable*, HSTRING, IInspectable** result) { *result = nullptr; auto b = photos->bitmap_for(unbox_int(value)); return b ? b->QueryInterface(IInspectable::iid, (void**)result) : E_FAIL; }
APP(Photos)
