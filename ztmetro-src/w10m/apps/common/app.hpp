// app.hpp: the frame of an app: one window with a page from XAML text, the languages, the phone's back key, files, a store
// for the app's state, and the moments when Windows puts it to sleep or wakes it. A new app is a class made from App and one
// line APP(TheClass); README.md shows one.
#pragma once
#include "winrt.hpp"
#include "files.hpp"
using namespace Windows::Foundation;
namespace Popups = Windows::UI::Popups;  // not all of Windows::UI: it has a namespace Text
using namespace Windows::UI::Core;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Controls::Primitives;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::Storage;
using namespace Windows::ApplicationModel;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::UI::ViewManagement;

IMPORT u64 GetTickCount64();
IMPORT void GetSystemTimeAsFileTime(i64*);

// ---- languages ----
// Whether Windows speaks Chinese to the user. en.zh are the two languages of the manifest; Windows says which suits.
inline bool chinese() {
    static int is = -1;
    if (is < 0) {
        auto list = each(ask(statics<Windows::Globalization::IApplicationLanguagesStatics>(u"Windows.Globalization.ApplicationLanguages"), &Windows::Globalization::IApplicationLanguagesStatics::get_Languages));
        is = 0;
        for (Text l : list) { is = l.lower().starts(u"zh"); break; }
    }
    return is;
}
inline const char16_t* tr(const char16_t* en, const char16_t* zh) { return chinese() ? zh : en; }

// ---- pages ----
// XAML text: [[English|中文]] becomes the user's language, and the first element gets the usual namespaces.
inline Text localized(const char16_t* s) {
    Letters l; bool zh = chinese(), first = true;
    while (*s) {
        if (s[0] == '[' && s[1] == '[') {
            s += 2; if (!zh) while (*s != '|') l.add(*s++);
            while (*s != '|') ++s;
            ++s; if (zh) while (s[0] != ']' || s[1] != ']') l.add(*s++);
            while (s[0] != ']' || s[1] != ']') ++s;
            s += 2; continue;
        }
        if (first && s[0] == '<' && s[1] != '!') {
            do l.add(*s++); while (*s && *s != ' ' && *s != '>' && *s != '/');
            l << u" xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml'";
            first = false; continue;
        }
        l.add(*s++);
    }
    return text_of(l);
}
struct Page {
    Ref<IFrameworkElement> root;
    // The element with this x:Name, as the interface that is wanted.
    template <typename I> Ref<I> find(const char16_t* name) const { auto o = ask(root, &IFrameworkElement::FindName, Text(name).h); return as<I>(o); }
};
template <typename I> Ref<I> xaml(const char16_t* text) {
    Ref<IInspectable> o; HRESULT hr = statics<Markup::IXamlReaderStatics>(u"Windows.UI.Xaml.Markup.XamlReader")->Load(localized(text), o.out());
    if (hr < 0) failed(hr, __builtin_return_address(0));
    return as<I>(o);
}
inline Page page(const char16_t* text) { return Page{xaml<IFrameworkElement>(text)}; }
template <typename O> void show(const O& o, bool visible) { set(o, &IUIElement::put_Visibility, visible ? Visibility::Visible : Visibility::Collapsed); }
template <typename O> void enable(const O& o, bool on) { set(o, &IControl::put_IsEnabled, on); }
template <typename O> void write(const O& textblock, const Text& t) { set(textblock, &ITextBlock::put_Text, t.h); }
template <typename O> void label(const O& control, const Text& t) { set(control, &IContentControl::put_Content, box(t).p); }

// Waits until the page is on the screen in place of the splash screen. Windows ends an app that opens a dialog before that,
// as it does with one that hangs; the dialogs here wait by themselves.
struct Shown {
    static inline bool is = false; static inline List<void*> waiting;
    bool await_ready() const noexcept { return is; }
    template <typename P> void await_suspend(std::coroutine_handle<P> h) const { waiting.add(h.address()); }
    void await_resume() const noexcept {}
    static void now() { if (is) return; is = true; List<void*> w = move(waiting); for (void* h : w) std::coroutine_handle<>::from_address(h).resume(); }
};

// Calls f on the thread of the window every so many milliseconds. Kept by whoever made it; stop() and start() at will.
template <typename F> Ref<IDispatcherTimer> every(int ms, F f) {
    auto t = create<IDispatcherTimer>(u"Windows.UI.Xaml.DispatcherTimer");
    set(t, &IDispatcherTimer::put_Interval, TimeSpan{ms * 10000ll}); on(t, &IDispatcherTimer::add_Tick, f); set(t, &IDispatcherTimer::Start);
    return t;
}
// co_await Pause{300}: goes on after so many milliseconds.
struct Pause {
    int ms; Ref<IDispatcherTimer> timer{};
    bool await_ready() const noexcept { return false; }
    template <typename P> void await_suspend(std::coroutine_handle<P> h) {
        void* at = h.address(); Ref<IDispatcherTimer>* t = &timer;  // this object lives until the function goes on
        timer = every(ms, [at, t] { Ref<IDispatcherTimer> mine = *t; set(mine, &IDispatcherTimer::Stop); std::coroutine_handle<>::from_address(at).resume(); });
    }
    void await_resume() const noexcept {}
};
// Puts the keyboard away. A dialog that opens while it is there gets a place beside it and then keeps that.
inline Job<> no_keyboard() {
    auto pane = ask(statics<IInputPaneStatics>(u"Windows.UI.ViewManagement.InputPane"), &IInputPaneStatics::GetForCurrentView);
    if (ask(pane, &IInputPane::get_OccludedRect).Height <= 0) co_return;
    ask(pane, &IInputPane2::TryHide); co_await Pause{400};
}

// A question with two answers; true for the first. Windows' own dialog.
inline Job<bool> question(Text title, Text yes, Text no) {
    co_await Shown(); co_await no_keyboard();
    auto f = statics<Popups::IMessageDialogFactory>(u"Windows.UI.Popups.MessageDialog"); auto d = ask(f, &Popups::IMessageDialogFactory::Create, title.h);
    auto c = statics<Popups::IUICommandFactory>(u"Windows.UI.Popups.UICommand"); auto list = ask(d, &Popups::IMessageDialog::get_Commands);
    auto a = ask(c, &Popups::IUICommandFactory::Create, yes.h), b = ask(c, &Popups::IUICommandFactory::Create, no.h);
    if (!list) co_return false;
    list->Append(a); list->Append(b); d->put_CancelCommandIndex(1);
    auto r = co_await ask(d, &Popups::IMessageDialog::ShowAsync);
    co_return r && ask(r.value, &Popups::IUICommand::get_Label) == yes;
}
inline Job<> message(Text what) {
    co_await Shown(); co_await no_keyboard();
    auto d = ask(statics<Popups::IMessageDialogFactory>(u"Windows.UI.Popups.MessageDialog"), &Popups::IMessageDialogFactory::Create, what.h);
    Text shut = tr(u"Close", u"关闭");  // Windows' own button speaks only the language of the image
    if (d) ask(d, &Popups::IMessageDialog::get_Commands)->Append(ask(statics<Popups::IUICommandFactory>(u"Windows.UI.Popups.UICommand"), &Popups::IUICommandFactory::Create, shut.h));
    if (d) co_await ask(d, &Popups::IMessageDialog::ShowAsync);
}
// A question with up to three answers: 1, 2, or 0 for the last one and for the back key. One at a time.
inline Job<int> choice(Text what, Text one, Text two, Text none) {
    co_await Shown(); co_await no_keyboard();
    auto d = xaml<IContentDialog>(u"<ContentDialog><TextBlock TextWrapping='Wrap' FontSize='15'/></ContentDialog>");
    auto t = as<ITextBlock>(ask(d, &IContentControl::get_Content)); if (!t) co_return 0;
    write(t, what); d->put_PrimaryButtonText(one); if (two) d->put_SecondaryButtonText(two);
    set(d, &IContentDialog2::put_CloseButtonText, none.h);
    auto r = co_await ask(d, &IContentDialog::ShowAsync);
    co_return !r ? 0 : r.value == ContentDialogResult::Primary ? 1 : r.value == ContentDialogResult::Secondary ? 2 : 0;
}
// ---- a finger that stays ----
// XAML's own Holding event does not arrive in our Windows (docs/research/11-apps.md), so we watch the pointer. f gets the
// place in the element; a right click of a mouse counts too. The tap that follows when the finger leaves is Windows': the
// handler of a tap or click asks was_held() first.
struct Hold { Ref<IDispatcherTimer> timer; Ref<IUIElement> element; Point at{}; bool fired = false; void (*call)(void*, Point) = nullptr; void* with = nullptr; };
inline Hold the_hold;
inline bool was_held() { bool b = the_hold.fired; the_hold.fired = false; return b; }
template <typename O, typename F> void held(const O& o, F f) {
    auto e = as<IUIElement>(o); if (!e) return;
    F* kept = new F(f); IUIElement* raw = e.p;  // both live as long as the element, and these live as long as the app
    void (*call)(void*, Point) = [](void* w, Point p) { (*(F*)w)(p); };
    if (!the_hold.timer) {
        the_hold.timer = create<IDispatcherTimer>(u"Windows.UI.Xaml.DispatcherTimer"); set(the_hold.timer, &IDispatcherTimer::put_Interval, TimeSpan{5000000});
        on(the_hold.timer, &IDispatcherTimer::add_Tick, [] { set(the_hold.timer, &IDispatcherTimer::Stop); the_hold.fired = true; if (the_hold.call) the_hold.call(the_hold.with, the_hold.at); });
    }
    auto place = [raw](IPointerRoutedEventArgs* a) { return ask(ask(a, &IPointerRoutedEventArgs::GetCurrentPoint, raw), &Windows::UI::Input::IPointerPoint::get_Position); };
    auto stop = [] { set(the_hold.timer, &IDispatcherTimer::Stop); };
    set(e, &IUIElement::put_IsHoldingEnabled, false);
    on(e, &IUIElement::add_PointerPressed, [=](IInspectable*, IPointerRoutedEventArgs* a) { the_hold.fired = false; the_hold.at = place(a); the_hold.call = call; the_hold.with = kept; set(the_hold.timer, &IDispatcherTimer::Start); });
    on(e, &IUIElement::add_PointerMoved, [=](IInspectable*, IPointerRoutedEventArgs* a) { Point p = place(a); float x = p.X - the_hold.at.X, y = p.Y - the_hold.at.Y; if (x * x + y * y > 100) stop(); });
    on(e, &IUIElement::add_PointerReleased, stop); on(e, &IUIElement::add_PointerCanceled, stop); on(e, &IUIElement::add_PointerCaptureLost, stop); on(e, &IUIElement::add_PointerExited, stop);
    on(e, &IUIElement::add_RightTapped, [=](IInspectable*, IRightTappedRoutedEventArgs* a) { set(a, &IRightTappedRoutedEventArgs::put_Handled, true); call(kept, ask(a, &IRightTappedRoutedEventArgs::GetPosition, raw)); });
}
// The menu of an element (FlyoutBase.AttachedFlyout in its XAML), opened by a finger that stays.
template <typename O> void menu_on_hold(const O& o) {
    auto e = as<IFrameworkElement>(o); IFrameworkElement* raw = e.p;
    held(o, [raw](Point p) {
        Ref<IFlyoutBase> f = ask(statics<IFlyoutBaseStatics>(u"Windows.UI.Xaml.Controls.Primitives.FlyoutBase"), &IFlyoutBaseStatics::GetAttachedFlyout, raw);
        auto m = as<IMenuFlyout2>(f); if (m) set(m, &IMenuFlyout2::ShowAt, as<IUIElement>(raw).p, p);
    });
}

// ---- the app's own files ----
// The folder that belongs to the app alone, with a \ at its end.
inline const Text& own_folder() {
    static Text path;
    if (!path) {
        auto data = ask(statics<IApplicationDataStatics>(u"Windows.Storage.ApplicationData"), &IApplicationDataStatics::get_Current);
        path = ask(ask(data, &IApplicationData::get_LocalFolder), &IStorageItem::get_Path) + u"\\";
    }
    return path;
}
// The state of the app: names and values, in state.txt of its folder. Changes are kept by save(), which the frame calls.
struct Store {
    struct Line { Text name, value; };
    List<Line> lines; bool changed = false, read = false;
    void load() {
        if (read) return;
        read = true; List<u8> b; if (!read_file(own_folder() + u"state.txt", b)) return;
        Text all = from_utf8(b.p, b.n); const char16_t* s = all.data(); Letters l; Text name;
        for (bool in = false; *s; ++s) {
            if (*s == '\n') { if (in) lines.add({name, text_of(l)}); l.clear(); in = false; }
            else if (*s == '\t' && !in) { name = text_of(l); l.clear(); in = true; }
            else if (*s == '\\') { ++s; if (!*s) break; l.add(*s == 'n' ? '\n' : *s == 'r' ? '\r' : *s); }
            else l.add(*s);
        }
    }
    Text get(const Text& name, const Text& otherwise = Text()) { load(); for (Line& l : lines) if (l.name == name) return l.value; return otherwise; }
    i64 get(const Text& name, i64 otherwise) { return get(name).number(otherwise); }
    void put(const Text& name, const Text& value) {
        load(); for (Line& l : lines) if (l.name == name) { if (!(l.value == value)) l.value = value, changed = true; return; }
        lines.add({name, value}); changed = true;
    }
    void put(const Text& name, i64 v) { put(name, Text::of(v)); }
    void save() {
        if (!changed) return;
        Letters l;
        for (Line& x : lines) {
            l << x.name << u'\t';
            for (const char16_t* s = x.value.data(); *s; ++s) if (*s == '\n') l << u"\\n"; else if (*s == '\r') l << u"\\r"; else if (*s == '\\') l << u"\\\\"; else l << *s;
            l << u'\n';
        }
        auto b = utf8(text_of(l)); if (write_file(own_folder() + u"state.txt", b.p, b.n)) changed = false;
    }
};
inline Store store;

// ---- the frame ----
struct App {
    // Makes the page: load it with page(), fill it, and return it. The app's state is in store.
    virtual Page start() = 0;
    virtual void open(IVectorView<IStorageItem*>*) {}  // files, by association
    virtual void open(IFileActivatedEventArgs* a) { open(ask(a, &IFileActivatedEventArgs::get_Files).p); }  // the same, with all that Windows says
    virtual void open(IUriRuntimeClass*) {}            // an address, by protocol
    virtual void again() {}                            // opened from Start while it is still there
    virtual bool back() { return false; }              // the phone's back key; true if it was for the page
    virtual void keep() {}                             // put into store what must not be lost; called often
    virtual void seen(bool) {}                         // the window is shown, or not any more
    void save() { keep(); store.put(u"left", now()); store.save(); }
    // Whether the user comes back to where they were: Windows or Android ended the app meanwhile, or it is not long ago.
    bool returning = false;
    static i64 now() { i64 t = 0; GetSystemTimeAsFileTime(&t); return t / 10000000; }  // in seconds
};
App* the_app();
#define APP(Class) App* the_app() { static Class* a; if (!a) a = new Class; return a; }

struct Host : IApplicationOverrides {
    i32 refs = 1; Ref<IInspectable> inner; bool shown = false;
    Ref<IWindow> window; Ref<IApplicationView> view; Ref<IBorder> frame; double keyboard = 0;
    HRESULT QueryInterface(const GUID& g, void** out) override {
        if (g == iid || g == IUnknown::iid || g == IInspectable::iid) { *out = this; AddRef(); return 0; }
        if (inner) return inner->QueryInterface(g, out);
        *out = nullptr; return E_NOINTERFACE;
    }
    u32 AddRef() override { return (u32)++refs; }
    u32 Release() override { return (u32)--refs; }  // it lives as long as the process
    HRESULT GetIids(u32* n, GUID** g) override { *n = 0; *g = nullptr; return 0; }
    HRESULT GetRuntimeClassName(HSTRING* h) override { return WindowsCreateString(u"W10M.App", 8, h); }
    HRESULT GetTrustLevel(u32* t) override { *t = 0; return 0; }

    HRESULT OnActivated(IActivatedEventArgs* a) override {
        show(a); auto p = as<IProtocolActivatedEventArgs>(a);
        if (p) the_app()->open(ask(p, &IProtocolActivatedEventArgs::get_Uri).p);
        return 0;
    }
    HRESULT OnLaunched(ILaunchActivatedEventArgs* a) override { if (shown) the_app()->again(); show(a); return 0; }
    HRESULT OnFileActivated(IFileActivatedEventArgs* a) override { show(a); the_app()->open(a); return 0; }
    HRESULT OnSearchActivated(ISearchActivatedEventArgs*) override { return 0; }
    HRESULT OnShareTargetActivated(IShareTargetActivatedEventArgs*) override { return 0; }
    HRESULT OnFileOpenPickerActivated(IFileOpenPickerActivatedEventArgs*) override { return 0; }
    HRESULT OnFileSavePickerActivated(IFileSavePickerActivatedEventArgs*) override { return 0; }
    HRESULT OnCachedFileUpdaterActivated(ICachedFileUpdaterActivatedEventArgs*) override { return 0; }
    HRESULT OnWindowCreated(IWindowCreatedEventArgs*) override { return 0; }

    // The window goes behind the status bar and the keys; the page gets what is free of them and of the keyboard, and the
    // frame's own ground shows behind the rest.
    void fit() {
        Rect w = ask(window, &IWindow::get_Bounds), v = ask(view, &IApplicationView2::get_VisibleBounds); if (v.Width <= 0) v = w;
        set(frame, &IBorder::put_Padding, Thickness{max(v.X - w.X, 0.f), max(v.Y - w.Y, 0.f), max(w.X + w.Width - v.X - v.Width, 0.f), max((double)max(w.Y + w.Height - v.Y - v.Height, 0.f), keyboard)});
    }
    void show(IUnknown* arguments) {
        if (shown) { set(window, &IWindow::Activate); return; }
        shown = true;
        the_app()->returning = ask(as<IActivatedEventArgs>(arguments), &IActivatedEventArgs::get_PreviousExecutionState) == ApplicationExecutionState::Terminated || App::now() - store.get(u"left", i64(0)) < 600;
        on(ask(as<IActivatedEventArgs>(arguments), &IActivatedEventArgs::get_SplashScreen), &ISplashScreen::add_Dismissed, [] { ui([] { Shown::now(); }); });
        window = ask(statics<IWindowStatics>(u"Windows.UI.Xaml.Window"), &IWindowStatics::get_Current);
        the_dispatcher = ask(window, &IWindow::get_Dispatcher);
        frame = xaml<IBorder>(u"<Border Background='{ThemeResource ApplicationPageBackgroundThemeBrush}'/>");
        view = ask(statics<IApplicationViewStatics2>(u"Windows.UI.ViewManagement.ApplicationView"), &IApplicationViewStatics2::GetForCurrentView);
        ask(view, &IApplicationView2::SetDesiredBoundsMode, ApplicationViewBoundsMode::UseCoreWindow);
        on(view, &IApplicationView2::add_VisibleBoundsChanged, [this] { fit(); });
        on(window, &IWindow::add_SizeChanged, [this] { fit(); });
        auto pane = ask(statics<IInputPaneStatics>(u"Windows.UI.ViewManagement.InputPane"), &IInputPaneStatics::GetForCurrentView);
        on(pane, &IInputPane::add_Showing, [this](IInputPane*, IInputPaneVisibilityEventArgs* e) {
            // The phone's keys are below the keyboard and belong to what it hides.
            Rect k = ask(e, &IInputPaneVisibilityEventArgs::get_OccludedRect), w = ask(window, &IWindow::get_Bounds); keyboard = k.Height > 0 ? max(w.Y + w.Height - k.Y, 0.f) : 0;
            set(e, &IInputPaneVisibilityEventArgs::put_EnsuredFocusedElementInView, true); fit();
        });
        on(pane, &IInputPane::add_Hiding, [this] { keyboard = 0; fit(); });
        set(frame, &IBorder::put_Child, as<IUIElement>(the_app()->start().root).p); fit();
        set(window, &IWindow::put_Content, as<IUIElement>(frame).p);
        // Android may end the process at any moment once the app is out of sight, so what matters is written down then, not
        // only when Windows puts it to sleep.
        on(window, &IWindow::add_VisibilityChanged, [](IInspectable*, IVisibilityChangedEventArgs* e) {
            bool v = ask(e, &IVisibilityChangedEventArgs::get_Visible); if (!v) the_app()->save(); the_app()->seen(v);
        });
        on(inner, &IApplication::add_Suspending, [] { the_app()->save(); });
        on(ask(statics<ISystemNavigationManagerStatics>(u"Windows.UI.Core.SystemNavigationManager"), &ISystemNavigationManagerStatics::GetForCurrentView), &ISystemNavigationManager::add_BackRequested,
           [](IInspectable*, IBackRequestedEventArgs* e) { if (!ask(e, &IBackRequestedEventArgs::get_Handled) && the_app()->back()) set(e, &IBackRequestedEventArgs::put_Handled, true); });
        set(window, &IWindow::Activate);
    }
};
extern "C" inline __attribute__((used)) void start() {
    need(RoInitialize(1));
    also_say = [](const Text& t) { static bool busy; if (busy) return; busy = true; append_line(own_folder() + u"log.txt", t); busy = false; };
    need(statics<IApplicationStatics>(u"Windows.UI.Xaml.Application")->Start(fn([] {
        auto* host = new Host; Ref<IApplication> made;
        need(statics<IApplicationFactory>(u"Windows.UI.Xaml.Application")->CreateInstance(host, host->inner.out(), made.out()));
    })));
    ExitProcess(0);
}
