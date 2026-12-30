// Probe+: a test program, not for the image. What becomes of notifications for later, which events a finger gives, and what
// XAML's WebView can do. The address w10mprobe:ADDRESS opens ADDRESS in it; w10mprobe:!SCRIPT runs a script in the page and
// writes its result to the log; w10mprobe:own makes the WebView with a thread of its own (before the first address).
#include "app.hpp"
#include "xaml.gen.h"
using namespace Windows::UI::Notifications;
using namespace Windows::Data::Xml::Dom;

struct Probe : App {
    Page p; Text all; Ref<IWebView> web; bool own = false; u64 since = 0;
    static Text address(const Ref<IUriRuntimeClass>& u) { return u ? ask(u, &IUriRuntimeClass::get_AbsoluteUri) : Text(u"(none)"); }
    void event(const Text& t) { Text l = Text::of((i64)(GetTickCount64() - since)) + u" ms " + t; say(l); write(p.find<ITextBlock>(u"state"), l); }
    void make() {
        web = own ? ask(statics<IWebViewFactory4>(u"Windows.UI.Xaml.Controls.WebView"), &IWebViewFactory4::CreateInstanceWithExecutionMode, WebViewExecutionMode::SeparateThread) : create<IWebView>(u"Windows.UI.Xaml.Controls.WebView");
        event(Text(u"made, mode (0 same thread, 1 separate thread) ") + Text::of((i32)ask(web, &IWebView4::get_ExecutionMode)));
        event(Text(u"scripts allowed: ") + Text::of(ask(ask(web, &IWebView4::get_Settings), &IWebViewSettings::get_IsJavaScriptEnabled)));
        on(web, &IWebView2::add_NavigationStarting, [this](IWebView*, IWebViewNavigationStartingEventArgs* e) { event(Text(u"NavigationStarting ") + address(ask(e, &IWebViewNavigationStartingEventArgs::get_Uri))); });
        on(web, &IWebView2::add_ContentLoading, [this](IWebView*, IWebViewContentLoadingEventArgs*) { event(u"ContentLoading"); });
        on(web, &IWebView2::add_DOMContentLoaded, [this](IWebView*, IWebViewDOMContentLoadedEventArgs*) { event(Text(u"DOMContentLoaded, title ") + ask(web, &IWebView2::get_DocumentTitle)); });
        on(web, &IWebView2::add_NavigationCompleted, [this](IWebView*, IWebViewNavigationCompletedEventArgs* e) { event(Text(u"NavigationCompleted, success ") + Text::of(ask(e, &IWebViewNavigationCompletedEventArgs::get_IsSuccess)) + u", status " + Text::of((i32)ask(e, &IWebViewNavigationCompletedEventArgs::get_WebErrorStatus)) + u" " + address(ask(e, &IWebViewNavigationCompletedEventArgs::get_Uri))); });
        on(web, &IWebView4::add_NewWindowRequested, [this](IWebView*, IWebViewNewWindowRequestedEventArgs* e) { event(Text(u"NewWindowRequested ") + address(ask(e, &IWebViewNewWindowRequestedEventArgs::get_Uri))); set(e, &IWebViewNewWindowRequestedEventArgs::put_Handled, true); });
        on(web, &IWebView2::add_UnviewableContentIdentified, [this](IWebView*, IWebViewUnviewableContentIdentifiedEventArgs* e) { event(Text(u"UnviewableContentIdentified ") + address(ask(e, &IWebViewUnviewableContentIdentifiedEventArgs::get_Uri))); });
        on(web, &IWebView4::add_UnsupportedUriSchemeIdentified, [this](IWebView*, IWebViewUnsupportedUriSchemeIdentifiedEventArgs* e) { event(Text(u"UnsupportedUriScheme ") + address(ask(e, &IWebViewUnsupportedUriSchemeIdentifiedEventArgs::get_Uri))); set(e, &IWebViewUnsupportedUriSchemeIdentifiedEventArgs::put_Handled, true); });
        on(web, &IWebView4::add_PermissionRequested, [this](IWebView*, IWebViewPermissionRequestedEventArgs* e) { event(Text(u"PermissionRequested, type ") + Text::of((i32)ask(ask(e, &IWebViewPermissionRequestedEventArgs::get_PermissionRequest), &IWebViewPermissionRequest::get_PermissionType))); });
        on(web, &IWebView2::add_LongRunningScriptDetected, [this] { event(u"LongRunningScriptDetected"); });
        set(p.find<IInspectable>(u"place"), &IBorder::put_Child, as<IUIElement>(web).p);
    }
    Job<> script(Text s) {
        struct One final : IIterable<HSTRING> {  // a list of one text, for the length of the call
            struct It final : IIterator<HSTRING> { HSTRING h; bool more = true; i32 refs = 1;
                HRESULT QueryInterface(const GUID&, void**) override { return E_NOINTERFACE; } u32 AddRef() override { return (u32)++refs; } u32 Release() override { u32 n = (u32)--refs; if (!n) delete this; return n; }
                HRESULT GetIids(u32*, GUID**) override { return E_FAIL; } HRESULT GetRuntimeClassName(HSTRING*) override { return E_FAIL; } HRESULT GetTrustLevel(u32* t) override { *t = 0; return 0; }
                HRESULT get_Current(HSTRING* o) override { return WindowsDuplicateString(h, o); } HRESULT get_HasCurrent(bool* b) override { *b = more; return 0; } HRESULT MoveNext(bool* b) override { *b = more = false; return 0; }
                HRESULT GetMany(u32 n, HSTRING* o, u32* got) override { *got = 0; if (n && more) { WindowsDuplicateString(h, o); *got = 1; more = false; } return 0; } };
            Text text; i32 refs = 1;
            HRESULT QueryInterface(const GUID& g, void** o) override { if (g == IUnknown::iid || g == IInspectable::iid || g == piid<"IIterable<String>">) { *o = this; ++refs; return 0; } *o = nullptr; return E_NOINTERFACE; } u32 AddRef() override { return (u32)++refs; } u32 Release() override { u32 n = (u32)--refs; if (!n) delete this; return n; }
            HRESULT GetIids(u32*, GUID**) override { return E_FAIL; } HRESULT GetRuntimeClassName(HSTRING*) override { return E_FAIL; } HRESULT GetTrustLevel(u32* t) override { *t = 0; return 0; }
            HRESULT First(IIterator<HSTRING>** o) override { auto* i = new It; i->h = text.h; *o = i; return 0; }
        };
        auto* one = new One; one->text = s; auto r = co_await ask(web, &IWebView2::InvokeScriptAsync, Text(u"eval").h, one); say(Text(u"script: ") + (r ? r.value : hex((u32)r.hr))); one->Release();
    }
    void open(IUriRuntimeClass* u) override {
        Text a = ask(u, &IUriRuntimeClass::get_RawUri).mid(10); say(Text(u"asked for ") + a); since = GetTickCount64();
        if (a == u"own") { own = true; return; }
        if (!web) make();
        show(p.find<IUIElement>(u"web"), true);
        if (a[0] == '!') { script(ask(statics<IUriEscapeStatics>(u"Windows.Foundation.Uri"), &IUriEscapeStatics::UnescapeComponent, a.mid(1).h)).leave(); return; }
        if (a[0] == '$') { set(web, &IWebView::NavigateToString, ask(statics<IUriEscapeStatics>(u"Windows.Foundation.Uri"), &IUriEscapeStatics::UnescapeComponent, a.mid(1).h).h); return; }  // the page itself
        Ref<IUriRuntimeClass> to; HRESULT hr = statics<IUriRuntimeClassFactory>(u"Windows.Foundation.Uri")->CreateUri(a, to.out()); if (hr < 0) { event(Text(u"no address: ") + hex((u32)hr)); return; }
        set(web, &IWebView::Navigate, to.p);
    }
    void line(const Text& t) { say(t); all = t + u"\n" + all; write(p.find<ITextBlock>(u"said"), all); }
    static Ref<IXmlDocument> words(bool alarm, const Text& what) {
        auto d = create<IXmlDocument>(u"Windows.Data.Xml.Dom.XmlDocument");
        Text x = Text(alarm ? u"<toast scenario='alarm' launch='alarm'>" : u"<toast launch='plain'>") + u"<visual><binding template='ToastGeneric'><text>Probe+</text><text>" + what + u"</text></binding></visual>";
        if (alarm) x += u"<actions><action activationType='system' arguments='snooze' content=''/><action activationType='system' arguments='dismiss' content=''/></actions><audio src='ms-winsoundevent:Notification.Looping.Alarm' loop='true'/>";
        set(d, &IXmlDocumentIO::LoadXml, (x + u"</toast>").h); return d;
    }
    static Ref<IToastNotifier> notifier() { return ask(statics<IToastNotificationManagerStatics>(u"Windows.UI.Notifications.ToastNotificationManager"), &IToastNotificationManagerStatics::CreateToastNotifier); }
    void plan(bool alarm, int seconds) {
        i64 t; GetSystemTimeAsFileTime(&t); t += seconds * 10000000ll;
        auto s = ask(statics<IScheduledToastNotificationFactory>(u"Windows.UI.Notifications.ScheduledToastNotification"), &IScheduledToastNotificationFactory::CreateScheduledToastNotification, words(alarm, Text(alarm ? u"alarm after " : u"toast after ") + Text::of(seconds)).p, DateTime{t});
        HRESULT hr = set(notifier(), &IToastNotifier::AddToSchedule, s.p); line(Text(u"planned for ") + Text::of(t / 10000000 % 86400) + u" UTC seconds of the day: " + hex((u32)hr));
    }
    template <typename F> void click(const char16_t* name, F f) { on(p.find<IButtonBase>(name), &IButtonBase::add_Click, f); }
    Page start() override {
        p = page(xaml_main);
        line(Text(u"setting (0 is enabled): ") + Text::of((i32)ask(notifier(), &IToastNotifier::get_Setting)));
        click(u"now", [this] {
            auto t = ask(statics<IToastNotificationFactory>(u"Windows.UI.Notifications.ToastNotification"), &IToastNotificationFactory::CreateToastNotification, words(false, u"now").p);
            on(t, &IToastNotification::add_Failed, [this](IToastNotification*, IToastFailedEventArgs* e) { Text h = hex((u32)ask(e, &IToastFailedEventArgs::get_ErrorCode)); ui([this, h] { line(Text(u"failed ") + h); }); });
            line(Text(u"show: ") + hex((u32)set(notifier(), &IToastNotifier::Show, t.p)));
        });
        click(u"soon", [this] { plan(false, 20); }); click(u"alarm", [this] { plan(true, 20); }); click(u"later", [this] { plan(true, 120); });
        click(u"list", [this] { int n = 0; for (auto s : each(ask(notifier(), &IToastNotifier::GetScheduledToastNotifications))) { ++n; line(Text(u"  at ") + Text::of(ask(s, &IScheduledToastNotification::get_DeliveryTime).UniversalTime / 10000000 % 86400)); } line(Text(u"scheduled: ") + Text::of(n)); });
        auto h = p.find<IUIElement>(u"hold");
        on(h, &IUIElement::add_PointerPressed, [this] { line(u"PointerPressed"); }); on(h, &IUIElement::add_PointerReleased, [this] { line(u"PointerReleased"); });
        on(h, &IUIElement::add_PointerCaptureLost, [this] { line(u"PointerCaptureLost"); }); on(h, &IUIElement::add_Tapped, [this] { line(u"Tapped"); });
        on(h, &IUIElement::add_RightTapped, [this] { line(u"RightTapped"); });
        on(h, &IUIElement::add_Holding, [this](IInspectable*, IHoldingRoutedEventArgs* e) { line(Text(u"Holding, state ") + Text::of((i32)ask(e, &IHoldingRoutedEventArgs::get_HoldingState))); });
        return p;
    }
};
APP(Probe)
