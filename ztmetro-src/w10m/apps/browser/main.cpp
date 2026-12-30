// Browser+: XAML's WebView with an address field, one page at a time. The engine is EdgeHTML of 2017, in this process: a page
// that stops it ends the app (docs/research/11-apps.md names two such rules of style sheets). So the address is written down
// before a page is loaded, and after such an end the app says so and does not open that page again by itself.
// Pages get no way into the app: no script interface, no permission, no address but http and https, no way past a certificate
// that is not valid. Kept are favourites, history and the choices here; never what is typed into a page.
#include "app.hpp"
#include "xaml.gen.h"
#include "address.hpp"
#include "../notes/text.hpp"
using namespace Windows::Web;
using namespace Windows::Storage::Streams;

IMPORT HRESULT GetAppContainerRegistryLocation(u32, void**);
IMPORT i32 RegCreateKeyExW(void*, const char16_t*, u32, char16_t*, u32, u32, void*, void**, u32*);
IMPORT i32 RegCloseKey(void*);
struct Entry { Text title, url; i64 time = 0; };
static Text one_line(const Text& t) { Letters l; for (u32 i = 0; i < t.size(); ++i) l.add(t[i] < ' ' ? u' ' : t[i]); return text_of(l); }
// One entry a line: time, title and address with tabs between them.
static List<Entry> entries(const Text& all) {
    List<Entry> out; u32 at = 0;
    while (at < all.size()) {
        int end = all.find(u"\n", at); u32 e = end < 0 ? all.size() : (u32)end; Text l = all.mid(at, e - at); at = e + 1;
        int a = l.find(u"\t"), b = a < 0 ? -1 : l.find(u"\t", (u32)a + 1); if (b > 0) out.add(Entry{l.mid((u32)a + 1, (u32)(b - a - 1)), l.mid((u32)b + 1), l.number()});
    }
    return out;
}
static Text lines(const List<Entry>& all) { Letters l; for (const Entry& e : all) l << Text::of(e.time) << u'\t' << one_line(e.title) << u'\t' << one_line(e.url) << u'\n'; return text_of(l); }

struct Browser : App {
    enum class View { Begin, Web, Problem, Past, Choices };
    Page p; Ref<IWebView> web; Ref<ITextBox> field; View view = View::Begin;
    Text at, going, wrong, before;    // the page that is there, the one that comes, the one that did not, the one before
    bool content = false, busy = false, editing = false, bare = false, ready = false, handed = false;  // bare: typed without http; handed: a file, not a page to show
    List<Entry> favourites, visits; Ref<IDispatcherTimer> hint;
    static constexpr u32 kVisits = 200, kLimit = 2 << 20;

    Page start() override {
        p = page(xaml_main); field = p.find<ITextBox>(u"address");
        favourites = entries(store.get(u"favourites")); List<u8> b; if (read_file(own_folder() + u"history.txt", b)) visits = entries(from_utf8(b.p, b.n));
        on(field, &IUIElement::add_GotFocus, [this] { editing = true; set(field, &ITextBox::put_Text, shown().h); set(field, &ITextBox::SelectAll); });
        on(field, &IUIElement::add_LostFocus, [this] { editing = false; draw(); });
        on(field, &IUIElement::add_KeyDown, [this](IInspectable*, IKeyRoutedEventArgs* e) {
            if (ask(e, &IKeyRoutedEventArgs::get_Key) != Windows::System::VirtualKey::Enter) return;
            set(e, &IKeyRoutedEventArgs::put_Handled, true); Text typed = trimmed(ask(field, &ITextBox::get_Text)), to = address_for(typed, engine());
            focus(u"home"); if (to) go(to, !web_address(typed)).leave();
        });
        click(u"reload", [this] { again_now(); }); click(u"once_more", [this] { again_now(); });
        click(u"open_plain", [this] { if (wrong.lower().starts(u"https://")) go(Text(u"http://") + wrong.mid(8), false).leave(); });
        click(u"stop", [this] { set(web, &IWebView2::Stop); loading(false); });
        click(u"go_back", [this] { back(); }); click(u"go_forward", [this] { if (web) { look(View::Web); set(web, &IWebView2::GoForward); } });
        click(u"home", [this] { begin(); }); click(u"to_begin", [this] { begin(); });
        click(u"star", [this] { favourites.add(Entry{title(), at, now()}); keep_favourites(); });
        click(u"starred", [this] { for (u32 i = favourites.n; i--;) if (favourites.p[i].url == at) drop(favourites, i); keep_favourites(); });
        click(u"history", [this] { look(View::Past); fill(u"visits", visits, true); }); click(u"settings", [this] { look(View::Choices); });
        click(u"forget", [this] { visits.clear(); keep_visits(); fill(u"visits", visits, true); });
        click(u"clean_now", [this] { clean(true).leave(); });
        auto sw = p.find<IToggleSwitch>(u"clean"); set(sw, &IToggleSwitch::put_IsOn, store.get(u"clean", i64(1)) != 0); on(sw, &IToggleSwitch::add_Toggled, [sw] { store.put(u"clean", ask(sw, &IToggleSwitch::get_IsOn)); store.save(); });
        set(p.find<IToggleButton>(baidu() ? u"baidu" : u"duck"), &IToggleButton::put_IsChecked, as<IReference<bool>>(box(true), piid<"IReference<Boolean>">).p);
        for (auto n : {u"baidu", u"duck"}) click(n, [n] { store.put(u"search", Text(n)); store.save(); });
        hint = every(6000, [this] { set(hint, &IDispatcherTimer::Stop); show(p.find<IUIElement>(u"hint"), false); }); set(hint, &IDispatcherTimer::Stop);
        Text open = store.get(u"showing"), was = store.get(u"page"); mark(Text());
        bool same = ran_before();  // or Windows itself was ended, and that is not the page's fault
        if (open && same) problem(tr(u"The browser ended while this page was open", u"浏览器在打开这个网页时退出了"), open,
                                  tr(u"Some of today's pages stop the web engine of 2017, and then the whole browser ends. So this page is not opened again by itself.", u"现在的有些网页会让 2017 年的网页引擎停止工作，整个浏览器随之退出，所以不会自动重新打开这个网页。"));
        else if (open) problem(tr(u"This page was open last", u"上次打开的网页"), open, tr(u"Windows was ended while it was open.", u"打开这个网页时，Windows 被结束了。"));
        else if (returning && was) go(was, false).leave(); else look(View::Begin);
        return p;
    }
    template <typename F> void click(const char16_t* button, F f) { on(p.find<IButtonBase>(button), &IButtonBase::add_Click, f); }
    void focus(const char16_t* name) { ask(p.find<IControl>(name), &IControl::Focus, FocusState::Programmatic); }
    static Text text_of_uri(const Ref<IUriRuntimeClass>& u) { return u ? ask(u, &IUriRuntimeClass::get_AbsoluteUri) : Text(); }
    static Ref<IUriRuntimeClass> uri(const Text& a) { Ref<IUriRuntimeClass> u; if (statics<IUriRuntimeClassFactory>(u"Windows.Foundation.Uri")->CreateUri(a, u.out()) < 0) u = nullptr; return u; }
    // Whether the app has run before since Windows started: a key in its own place in the registry that is gone with Windows.
    // (The tick count does not tell: here it is Android's.)
    static bool ran_before() {
        void *place = nullptr, *key = nullptr; u32 how = 0; if (GetAppContainerRegistryLocation(0x2001F /*read, write*/, &place) < 0) return true;
        RegCreateKeyExW(place, u"Running", 0, nullptr, 1 /*volatile*/, 0x20019 /*read*/, nullptr, &key, &how); if (key) RegCloseKey(key); RegCloseKey(place); return how != 1 /*new*/;
    }
    static bool baidu() { return store.get(u"search", Text(chinese() ? u"baidu" : u"duck")) == u"baidu"; }
    static Text engine() { return baidu() ? u"https://www.baidu.com/s?wd=" : u"https://duckduckgo.com/html/?q="; }
    static void drop(List<Entry>& l, u32 i) { for (; i + 1 < l.n; ++i) l.p[i] = l.p[i + 1]; l.p[--l.n] = Entry(); }
    Text title() { Text t = web ? ask(web, &IWebView2::get_DocumentTitle) : Text(); return trimmed(t) ? t : host_of(at); }

    // ---- what is on the screen ----
    void look(View v) {
        if (v != view && !editing) focus(u"home");  // or the focus goes from what disappears to the address field, and the keyboard comes
        view = v; struct { View v; const char16_t* name; } all[] = {{View::Begin, u"begin"}, {View::Web, u"place"}, {View::Problem, u"problem"}, {View::Past, u"past"}, {View::Choices, u"choices"}};
        for (auto& a : all) show(p.find<IUIElement>(a.name), a.v == v);
        if (v == View::Begin) fill(u"favourites", favourites, false);
        draw();
    }
    // The address of what the user sees: that of a coming page only when it is there, so no page can show another's name.
    Text shown() { return view == View::Problem ? wrong : view == View::Web ? at ? at : going : Text(); }
    void draw() {
        Text a = shown(), l = a.mid(0, 8).lower(); bool there = view == View::Web && at;  // the marks are for a page that is there, not for one that is only wanted
        show(p.find<IUIElement>(u"safe"), there && l.starts(u"https://")); show(p.find<IUIElement>(u"unsafe"), there && l.starts(u"http://"));
        if (!editing) { Text host = host_of(a); set(field, &ITextBox::put_Text, (host ? host : a).h); }
        bool has = false; for (Entry& e : favourites) has |= there && e.url == at;
        show(p.find<IUIElement>(u"star"), !has); show(p.find<IUIElement>(u"starred"), has); enable(p.find<IControl>(u"star"), view == View::Web && web_address(at));
        show(p.find<IUIElement>(u"reload"), !busy && a.size()); show(p.find<IUIElement>(u"stop"), busy); show(p.find<IUIElement>(u"busy"), busy);
        enable(p.find<IControl>(u"go_back"), view != View::Begin); enable(p.find<IControl>(u"go_forward"), web && ask(web, &IWebView2::get_CanGoForward));
    }
    void loading(bool on) { busy = on; draw(); }
    void say_here(const Text& t) { write(p.find<ITextBlock>(u"hint_text"), t); show(p.find<IUIElement>(u"hint"), true); set(hint, &IDispatcherTimer::Stop); set(hint, &IDispatcherTimer::Start); }
    void problem(const Text& what, const Text& where, const Text& why, bool plain = false) {
        wrong = where; write(p.find<ITextBlock>(u"what"), what); write(p.find<ITextBlock>(u"which"), where); write(p.find<ITextBlock>(u"why"), why); show(p.find<IUIElement>(u"open_plain"), plain); look(View::Problem);
    }
    void begin() { if (web && busy) set(web, &IWebView2::Stop); busy = false; mark(Text()); look(View::Begin); }
    bool back() override {
        if (view == View::Begin) return false;
        if (view == View::Web) { if (web && ask(web, &IWebView2::get_CanGoBack)) set(web, &IWebView2::GoBack); else begin(); return true; }
        if (at && web) { look(View::Web); mark(at); } else begin();
        return true;
    }

    // ---- what is kept ----
    // The page on the screen, written down at once: if it is still there at the next start, the app ended with it.
    void mark(const Text& a) { store.put(u"showing", web_address(a) ? without_login(a) : Text()); store.save(); }
    void keep() override { store.put(u"page", view == View::Web && web_address(at) ? without_login(at) : Text()); store.put(u"showing", Text()); }
    void seen(bool v) override { if (v && view == View::Web) mark(busy && going ? going : at); }
    void keep_favourites() { store.put(u"favourites", lines(favourites)); store.save(); if (view == View::Begin) fill(u"favourites", favourites, false); draw(); }
    void keep_visits() { auto b = utf8(lines(visits)); write_file(own_folder() + u"history.txt", b.p, b.n); }
    void remember() {
        if (!web_address(at)) return;
        Text a = without_login(at); for (u32 i = visits.n; i--;) if (visits.p[i].url == a) drop(visits, i);
        while (visits.n >= kVisits) drop(visits, 0);
        visits.add(Entry{title(), a, now()}); keep_visits();
    }
    void fill(const char16_t* list, List<Entry>& all, bool history) {
        auto rows = ask(p.find<IPanel>(list), &IPanel::get_Children); if (!rows) return;
        rows->Clear(); if (!history) show(p.find<IUIElement>(u"no_favourites"), !all.n);
        for (u32 k = 0; k < all.n; ++k) {
            const Entry& e = all.p[history ? all.n - 1 - k : k]; Page r = page(xaml_entry); Text url = e.url;
            write(r.find<ITextBlock>(u"title"), e.title); write(r.find<ITextBlock>(u"host"), host_of(e.url));
            on(as<IUIElement>(r.root), &IUIElement::add_Tapped, [this, url] { if (!was_held()) go(url, false).leave(); });
            on(r.find<IMenuFlyoutItem>(u"away"), &IMenuFlyoutItem::add_Click, [this, url, history] {
                List<Entry>& l = history ? visits : favourites; for (u32 i = l.n; i--;) if (l.p[i].url == url) drop(l, i);
                if (history) { keep_visits(); fill(u"visits", visits, true); } else keep_favourites();
            });
            menu_on_hold(r.root); rows->Append(as<IUIElement>(r.root));
        }
    }
    // What pages have stored here, and all cookies: Windows' documentation does not name those, but in this build they go as well.
    Job<> clean(bool told) {
        co_await ask(statics<IWebViewStatics4>(u"Windows.UI.Xaml.Controls.WebView"), &IWebViewStatics4::ClearTemporaryWebDataAsync);
        say(u"cleared"); if (told) say_here(tr(u"Cookies and page data are cleared.", u"Cookie 和网页数据已清除。"));
    }

    // ---- pages ----
    void again_now() { if (view == View::Problem) go(wrong, bare).leave(); else if (web && view == View::Web) set(web, &IWebView2::Refresh); }
    Job<> go(Text to, bool without_scheme) {
        auto u = uri(to); if (!u) { say_here(tr(u"This is no address.", u"这不是有效的地址。")); co_return; }
        bare = without_scheme; going = to; if (at) before = at; at = Text(); look(View::Web); loading(true); co_await prepared(); mark(to); set(web, &IWebView::Navigate, u.p);
    }
    // The first page waits until the window is there (Windows ends an app that takes long for that) and the old data is gone.
    Job<> prepared() {
        co_await Shown(); if (ready) co_return;
        ready = true; if (store.get(u"clean", i64(1))) co_await clean(false);
        make();
    }
    void make() {
        web = create<IWebView>(u"Windows.UI.Xaml.Controls.WebView");
        on(web, &IWebView2::add_NavigationStarting, [this](IWebView*, IWebViewNavigationStartingEventArgs* e) {
            Text a = text_of_uri(ask(e, &IWebViewNavigationStartingEventArgs::get_Uri));
            if (a && !web_address(a) && !(a == u"about:blank")) { set(e, &IWebViewNavigationStartingEventArgs::put_Cancel, true); say(Text(u"not opened: ") + a.mid(0, 40)); return; }
            content = handed = false; going = a; if (a) mark(a); loading(true);
        });
        on(web, &IWebView2::add_ContentLoading, [this](IWebView*, IWebViewContentLoadingEventArgs* e) { Text a = text_of_uri(ask(e, &IWebViewContentLoadingEventArgs::get_Uri)); content = true; if (a) at = a; draw(); });
        on(web, &IWebView2::add_NavigationCompleted, [this](IWebView*, IWebViewNavigationCompletedEventArgs* e) {
            bool ok = ask(e, &IWebViewNavigationCompletedEventArgs::get_IsSuccess); auto status = ask(e, &IWebViewNavigationCompletedEventArgs::get_WebErrorStatus); Text a = text_of_uri(ask(e, &IWebViewNavigationCompletedEventArgs::get_Uri));
            say(Text(ok ? u"page: " : u"no page: ") + Text::of((i32)status) + (content ? u", with content" : u"")); loading(false);
            if (ok || content) { if (!content) stay(a); if (view == View::Web) remember(), draw(); return; }
            if (handed || status == WebErrorStatus::OperationCanceled || view != View::Web) { stay(Text()); return; }
            not_there(a ? a : going, (int)status);
        });
        on(web, &IWebView4::add_NewWindowRequested, [this](IWebView*, IWebViewNewWindowRequestedEventArgs* e) {  // one page at a time: it takes the place of this one
            set(e, &IWebViewNewWindowRequestedEventArgs::put_Handled, true); auto u = ask(e, &IWebViewNewWindowRequestedEventArgs::get_Uri); if (web_address(text_of_uri(u))) set(web, &IWebView::Navigate, u.p);
        });
        on(web, &IWebView2::add_UnviewableContentIdentified, [this](IWebView*, IWebViewUnviewableContentIdentifiedEventArgs*) { handed = true; say_here(tr(u"This is a file, not a page. This browser cannot show or save it.", u"这是一个文件，不是网页。本浏览器无法显示或保存它。")); });
        on(web, &IWebView4::add_UnsupportedUriSchemeIdentified, [this](IWebView*, IWebViewUnsupportedUriSchemeIdentifiedEventArgs* e) {
            set(e, &IWebViewUnsupportedUriSchemeIdentifiedEventArgs::put_Handled, true); handed = true; other_app(text_of_uri(ask(e, &IWebViewUnsupportedUriSchemeIdentifiedEventArgs::get_Uri))).leave();
        });
        on(web, &IWebView4::add_PermissionRequested, [](IWebView*, IWebViewPermissionRequestedEventArgs* e) { set(ask(e, &IWebViewPermissionRequestedEventArgs::get_PermissionRequest), &IWebViewPermissionRequest::Deny); });
        on(web, &IWebView2::add_LongRunningScriptDetected, [this](IWebView*, IWebViewLongRunningScriptDetectedEventArgs* e) {
            if (ask(e, &IWebViewLongRunningScriptDetectedEventArgs::get_ExecutionTime).Duration < 300000000) return;
            set(e, &IWebViewLongRunningScriptDetectedEventArgs::put_StopPageScriptExecution, true); say_here(tr(u"A script of this page ran for half a minute and was stopped.", u"这个网页的脚本运行了半分钟，已被停止。"));
        });
        set(p.find<IBorder>(u"place"), &IBorder::put_Child, as<IUIElement>(web).p);
    }
    // Nothing new was loaded: a file, or another place in the same page. The page before is still on the screen, so its address and marks come back.
    void stay(const Text& a) {
        if (at || view != View::Web) return;
        if (!before) { begin(); return; }
        at = a && same_page(a, before) ? a : before; mark(at); draw();
    }
    static bool same_page(const Text& a, const Text& b) {
        u32 i = 0, n = a.size(), m = b.size(); while (i < n && i < m && a.data()[i] == b.data()[i] && a.data()[i] != u'#') ++i;
        return (i == n || a.data()[i] == u'#') && (i == m || b.data()[i] == u'#');
    }
    void not_there(const Text& where, int status) {
        Text host = host_of(where); before = Text(); mark(Text());
        if (status >= 1 && status <= 5) { problem(tr(u"This connection is not safe", u"此连接不安全"), where, Text(tr(u"The certificate of ", u"")) + host + tr(u" is not valid. Somebody else could read what you send, or pretend to be this site. So this browser does not open the page.", u" 的证书无效，可能有人在窃听或冒充这个网站，所以浏览器没有打开这个网页。")); return; }
        problem(tr(u"This page cannot be opened", u"无法打开这个网页"), where, Text(tr(u"The address may be wrong, the site may not answer, or there is no network. Windows says: ", u"可能是地址有误、网站没有响应，或者没有网络。Windows 返回的代码：")) + Text::of(status) + tr(u".", u"。"), bare && where.lower().starts(u"https://"));
    }
    // An address of another app. Only these, and only if the user says so: a page must not be able to start programs.
    Job<> other_app(Text a) {
        Text l = a.lower(); bool known = l.starts(u"tel:") || l.starts(u"mailto:") || l.starts(u"sms:");
        if (!known) { say_here(tr(u"This page wanted to open another app. This browser does not do that.", u"这个网页想打开其他应用，浏览器没有允许。")); co_return; }
        if (co_await question(Text(tr(u"This page wants to open another app: ", u"这个网页想打开其他应用：")) + a.mid(0, 80), tr(u"open", u"打开"), tr(u"cancel", u"取消"))) if (auto u = uri(a)) co_await ask(statics<Windows::System::ILauncherStatics>(u"Windows.System.Launcher"), &Windows::System::ILauncherStatics::LaunchUriAsync, u.p);
    }
    using App::open;
    void open(IUriRuntimeClass* u) override { Text a = ask(u, &IUriRuntimeClass::get_AbsoluteUri); if (web_address(a)) go(a, false).leave(); }
    // A file: its text goes into the engine as a page without an address. What it wants from beside it is not there.
    void open(IVectorView<IStorageItem*>* items) override { for (auto i : each(items)) if (auto f = as<IStorageFile>(i)) { file(f).leave(); return; } }
    Job<> file(Ref<IStorageFile> f) {
        Text name = ask(f, &IStorageItem::get_Name); before = at = Text(); going = name; look(View::Web); loading(true); co_await prepared();
        auto b = co_await ask(statics<IFileIOStatics>(u"Windows.Storage.FileIO"), &IFileIOStatics::ReadBufferAsync, f.p); u32 n = b && b.value ? ask(b.value, &IBuffer::get_Length) : 0; List<u8> d;
        if (n && n <= kLimit) { d.reserve(n + 1); auto r = ask(statics<IDataReaderStatics>(u"Windows.Storage.Streams.DataReader"), &IDataReaderStatics::FromBuffer, b.value.p); if (set(r, &IDataReader::ReadBytes, n, d.p) >= 0) d.n = n; }
        if (!d.n) { busy = false; begin(); say_here(name + tr(u" cannot be opened: it is empty, larger than 2 MB, or Windows does not let this app read it.", u" 无法打开：文件为空、超过 2 MB，或 Windows 不允许读取。")); co_return; }
        at = name; set(web, &IWebView::NavigateToString, reading(d.p, d.n, chinese()).text.h);
    }
};
APP(Browser)
