// Notes+: one text file at a time, in one box. What was typed is never lost: a copy of the text is in the app's own folder
// two seconds after the last letter and whenever the app goes out of sight, and comes back with the app.
#include "app.hpp"
#include "xaml.gen.h"
#include "text.hpp"
using namespace Windows::Storage::Streams;
using namespace Windows::Storage::FileProperties;
using namespace Windows::Storage::Pickers;
using namespace Windows::Storage::AccessCache;

struct Notes : App {
    Page p; Ref<ITextBox> text;
    Ref<IStorageFile> file; Text name, path; i64 time = 0;   // the file, and when it was changed last
    Form form, clean_form; Text clean; bool known = true;    // what the file has, if that is known
    bool changed = false, copy = false;                      // copy: the file has more than the editor can keep, it is never written over
    bool draft = false, asking = false, has_next = false; Ref<IStorageFile> next; Ref<IDispatcherTimer> soon; int size = 15; bool wrap = true;
    static constexpr u32 kLimit = 2 << 20;

    Page start() override {
        p = page(xaml_main); text = p.find<ITextBox>(u"text");
        soon = every(2000, [this] { set(soon, &IDispatcherTimer::Stop); save_state(); draw(); }); set(soon, &IDispatcherTimer::Stop);
        on(text, &ITextBox::add_TextChanged, [this] { typed(); });
        click(u"blank", [this] { arrive(nullptr).leave(); });
        click(u"save", [this] { store_file(false).leave(); });
        click(u"save_as", [this] { store_file(true).leave(); });
        click(u"find", [this] { bool on = !searching(); show(p.find<IUIElement>(u"search"), on); if (on) focus(p.find<IControl>(u"what")); });
        click(u"shut", [this] { show(p.find<IUIElement>(u"search"), false); });
        click(u"down", [this] { search(false); }); click(u"up", [this] { search(true); });
        on(p.find<IUIElement>(u"what"), &IUIElement::add_KeyDown, [this](IInspectable*, IKeyRoutedEventArgs* e) { if (ask(e, &IKeyRoutedEventArgs::get_Key) == Windows::System::VirtualKey::Enter) set(e, &IKeyRoutedEventArgs::put_Handled, true), search(false); });
        click(u"larger", [this] { look(size + 2, wrap); }); click(u"smaller", [this] { look(size - 2, wrap); });
        click(u"wrap", [this] { if (many) { look(size, wrap); message(tr(u"This text has too many lines to be shown without word wrap.", u"这篇文字的行数太多，只能自动换行显示。")).leave(); } else look(size, !wrap); });
        click(u"coding", [this] { codings(); }); on(p.find<IUIElement>(u"state"), &IUIElement::add_Tapped, [this] { codings(); });
        on(p.find<IFlyoutBase>(u"recent"), &IFlyoutBase::add_Opening, [this] { recent(); });
        look((int)store.get(u"size", i64(15)), store.get(u"wrap", i64(1)) != 0);
        if (store.get(u"document", i64(0)) && (returning || store.get(u"changed", i64(0)))) restore().leave(); else draw();
        return p;
    }
    template <typename F> void click(const char16_t* button, F f) { on(p.find<IButtonBase>(button), &IButtonBase::add_Click, f); }
    Text value() { return ask(text, &ITextBox::get_Text); }
    static void focus(const Ref<IControl>& c) { ask(c, &IControl::Focus, FocusState::Programmatic); }
    // Without word wrap Windows' box goes through all lines again for each of them: half a minute for 20,000. So a text of
    // many lines is always wrapped.
    bool many = false;
    void look(int points, bool lines) {
        size = max(min(points, 41), 11); wrap = lines; store.put(u"size", size); store.put(u"wrap", wrap);
        set(text, &IControl::put_FontSize, (double)size); set(text, &ITextBox::put_TextWrapping, wrap || many ? TextWrapping::Wrap : TextWrapping::NoWrap);
        set(p.find<IToggleButton>(u"wrap"), &IToggleButton::put_IsChecked, as<IReference<bool>>(box(wrap || many), piid<"IReference<Boolean>">).p);
        statics<IScrollViewerStatics>(u"Windows.UI.Xaml.Controls.ScrollViewer")->SetHorizontalScrollBarVisibility(as<IDependencyObject>(text), wrap || many ? ScrollBarVisibility::Disabled : ScrollBarVisibility::Auto);
    }
    void draw(const Text& said = Text()) {
        write(p.find<ITextBlock>(u"name"), (changed ? Text(u"● ") : Text()) + (name ? name : Text(tr(u"Untitled", u"未命名"))));
        write(p.find<ITextBlock>(u"state"), said ? said : copy ? form.name() + tr(u", a copy", u"，副本") : form.name());
    }
    void typed() {
        if (!ready) return;
        Text now = value(); changed = !known || !(form == clean_form) || !(now == clean); draft = true; draw(); set(soon, &IDispatcherTimer::Stop); set(soon, &IDispatcherTimer::Start);
    }
    // Windows takes a millisecond for every piece that Segoe UI has no signs for, seconds for a Chinese file: so a text
    // with Chinese signs gets the Chinese font at once.
    bool east = false;
    void font_for(const Text& t) {
        bool any = false; const char16_t* c = t.data(); for (u32 i = 0, n = t.size(); i < n && !any; ++i) any = (c[i] >= 0x2E80 && c[i] < 0xA000) || (c[i] >= 0xF900 && c[i] < 0xFB00);
        if (!any || east) return;
        east = true; auto f = statics<IFontFamilyFactory>(u"Windows.UI.Xaml.Media.FontFamily"); Ref<IInspectable> inner; Ref<IFontFamily> made;
        if (f && f->CreateInstanceWithName(Text(u"Microsoft YaHei UI"), nullptr, inner.out(), made.out()) >= 0) set(text, &IControl::put_FontFamily, made.p);
    }
    // The text into the box. False if the box does not keep it as it is.
    bool put(const Text& t) {
        int lines = 0; const char16_t* c = t.data(); for (u32 i = 0, n = t.size(); i < n; ++i) lines += c[i] == '\r';
        if (many != (lines > 4000)) { set(text, &ITextBox::put_Text, Text().h); many = !many; look(size, wrap); }
        font_for(t); set(text, &ITextBox::put_Text, t.h); set(text, &ITextBox::Select, 0, 0); return value() == t;
    }

    // ---- what is kept when the app ends ----
    bool ready = true;  // false until the text from the last time is in the box: then what is there must not be kept
    void keep() override {
        if (!ready) return;
        Text now = value(); bool any = file || now;
        store.put(u"document", any); store.put(u"changed", changed && any); store.put(u"known", known); store.put(u"name", name); store.put(u"path", path); store.put(u"time", time); store.put(u"copy", copy); store.put(u"file", file != nullptr);
        store.put(u"form", (i64)(i32)form.coding | form.mark << 4 | (i64)(i32)form.ends << 8 | (i64)form.page << 16);
        store.put(u"caret", (i64)ask(text, &ITextBox::get_SelectionStart));
        if (draft && write_file(own_folder() + u"draft.txt", now.data(), 2 * now.size())) draft = false;
    }
    void save_state() { keep(); store.save(); }
    Job<> restore() {
        List<u8> b; if (!read_file(own_folder() + u"draft.txt", b)) { draw(); co_return; }
        i64 f = store.get(u"form", i64(0)); form = Form{Coding(i32(f & 15)), (f >> 4 & 1) != 0, u32(f >> 16), Ends(i32(f >> 8 & 15))};
        name = store.get(u"name"); path = store.get(u"path"); time = store.get(u"time", i64(0)); copy = store.get(u"copy", i64(0)); changed = store.get(u"changed", i64(0));
        asking = true; ready = false; draw();
        if (b.n > 20000) { show(p.find<IUIElement>(u"busy"), true); co_await Shown(); }  // Windows ends an app that takes long to show itself
        Text t((const char16_t*)b.p, b.n / 2); put(t); show(p.find<IUIElement>(u"busy"), false); known = !changed; clean = t; clean_form = form;
        int at = (int)store.get(u"caret", i64(0)); set(text, &ITextBox::Select, at, 0); ready = true; draw();
        if (store.get(u"file", i64(0))) co_await reopen();
        done();
    }
    static Ref<IStorageItemAccessList> ours() { return ask(statics<IStorageApplicationPermissionsStatics>(u"Windows.Storage.AccessCache.StorageApplicationPermissions"), &IStorageApplicationPermissionsStatics::get_FutureAccessList); }
    static Ref<IStorageItemAccessList> last_ones() { return as<IStorageItemAccessList>(ask(statics<IStorageApplicationPermissionsStatics>(u"Windows.Storage.AccessCache.StorageApplicationPermissions"), &IStorageApplicationPermissionsStatics::get_MostRecentlyUsedList)); }
    // The file of the text that came back. If it is gone the text is all there is, so it counts as not saved.
    Job<> reopen() {
        auto f = co_await ask(ours(), &IStorageItemAccessList::GetFileAsync, Text(u"document").h);
        if (!f || !f.value) { known = false; changed = true; path = Text(); draw(); }
        else { file = f.value; i64 now = co_await changed_at(file); if (now != time && !changed) co_await load(file); }
    }
    static Job<i64> changed_at(Ref<IStorageFile> f) { auto b = co_await ask(f, &IStorageItem::GetBasicPropertiesAsync); co_return b ? ask(b.value, &IBasicProperties::get_DateModified).UniversalTime : 0; }

    // ---- another text ----
    // One thing at a time: what comes while a question is open waits.
    void done() { asking = false; if (has_next) { has_next = false; Ref<IStorageFile> f = next; next = nullptr; arrive(f).leave(); } }
    Job<> arrive(Ref<IStorageFile> f) {
        if (asking) { next = f; has_next = true; co_return; }
        if (f && file && ask(f, &IStorageItem::get_Path) == path && changed) co_return;  // it is this one
        asking = true; if (co_await settled()) { if (f) co_await load(f); else blank(); }
        done();
    }
    // Whether the text here may go: it is saved, or the user does not want it.
    Job<bool> settled() {
        if (!changed || (!file && !value())) co_return true;
        int c = co_await choice(tr(u"Save the changes to “", u"要保存对“") + (name ? name : Text(tr(u"Untitled", u"未命名"))) + tr(u"”?", u"”的更改吗？"), tr(u"Save", u"保存"), tr(u"Don't save", u"不保存"), tr(u"Cancel", u"取消"));
        if (c == 1) co_return co_await write_out(false);
        co_return c == 2;
    }
    void blank() {
        file = nullptr; name = path = clean = Text(); form = clean_form = Form(); time = 0; known = true; changed = copy = false; draft = true; put(Text()); draw(); focus(as<IControl>(text)); save_state();
    }
    static Job<bool> bytes_of(Ref<IStorageFile> f, List<u8>* out) {  // out belongs to a caller that waits
        auto b = co_await ask(statics<IFileIOStatics>(u"Windows.Storage.FileIO"), &IFileIOStatics::ReadBufferAsync, f.p); if (!b) co_return false;
        u32 n = b.value ? ask(b.value, &IBuffer::get_Length) : 0; out->clear(); out->reserve(n + 1); if (!n) co_return true;
        auto r = ask(statics<IDataReaderStatics>(u"Windows.Storage.Streams.DataReader"), &IDataReaderStatics::FromBuffer, b.value.p); if (set(r, &IDataReader::ReadBytes, n, out->p) < 0) co_return false;
        out->n = n; co_return true;
    }
    Job<> load(Ref<IStorageFile> f) {
        co_await Shown(); Text called = ask(f, &IStorageItem::get_Name); auto b = co_await ask(f, &IStorageItem::GetBasicPropertiesAsync);
        if (b && ask(b.value, &IBasicProperties::get_Size) > kLimit) { co_await message(called + tr(u" is larger than 2 MB. That is too much for this editor.", u" 超过 2 MB，这个编辑器打不开。")); co_return; }
        show(p.find<IUIElement>(u"busy"), true); List<u8> data; bool read = co_await bytes_of(f, &data); show(p.find<IUIElement>(u"busy"), false);
        if (!read) { co_await message(tr(u"Windows does not let this app read ", u"Windows 不让本应用读取 ") + called); co_return; }
        Reading r = reading(data.p, data.n, chinese()); if (!r.is_text) { co_await message(called + tr(u" is no text file.", u" 不是文本文件。")); co_return; }
        bool kept = put(r.text);
        file = f; name = called; path = ask(f, &IStorageItem::get_Path); time = b ? ask(b.value, &IBasicProperties::get_DateModified).UniversalTime : 0;
        form = clean_form = r.form; clean = value(); known = true; changed = false; copy = !(r.whole && kept); draft = true; draw(); remember(); save_state();
        if (copy) co_await message(called + tr(u" has signs that a text editor cannot keep. The file stays as it is; Save asks for a new name.", u" 里有文本编辑器无法保留的字符。原文件不会改动，保存时会要求取一个新名字。"));
    }
    void remember() {
        set(ours(), &IStorageItemAccessList::AddOrReplaceOverloadDefaultMetadata, Text(u"document").h, as<IStorageItem>(file).p); ask(last_ones(), &IStorageItemAccessList::Add, as<IStorageItem>(file).p, name.h);
    }

    // ---- saving ----
    Job<> store_file(bool elsewhere) { if (asking) co_return; asking = true; if (co_await write_out(elsewhere)) { draw(tr(u"Saved", u"已保存")); set(soon, &IDispatcherTimer::Start); } done(); }
    Job<bool> write_out(bool elsewhere) {
        Ref<IStorageFile> to = file; Form f = form; Text now = value(); List<u8> data;
        if (!writing(now, f, data)) {
            if (!co_await choice(f.name() + tr(u" has no code for some of these letters. Save the file as UTF-8?", u" 无法表示其中的一些字符。要改用 UTF-8 保存吗？"), tr(u"Use UTF-8", u"用 UTF-8"), Text(), tr(u"Cancel", u"取消"))) co_return false;
            f.coding = Coding::Utf8; f.mark = false; f.page = 0; if (!writing(now, f, data)) f.coding = Coding::Utf16, f.mark = true, writing(now, f, data);
        }
        if (elsewhere || !to || copy) { to = co_await pick_place(now); if (!to) co_return false; }
        else if (time && co_await changed_at(to) != time && !co_await question(tr(u"Another app has changed this file since. Write over it?", u"此后有其他应用改过这个文件。要覆盖它吗？"), tr(u"write over", u"覆盖"), tr(u"cancel", u"取消"))) co_return false;
        data.reserve(data.n + 1); show(p.find<IUIElement>(u"busy"), true);
        auto wrote = co_await ask(statics<IFileIOStatics>(u"Windows.Storage.FileIO"), &IFileIOStatics::WriteBytesAsync, to.p, data.n, data.p);
        List<u8> there; bool same = wrote && co_await bytes_of(to, &there) && there.n == data.n && !memcmp(there.p, data.p, data.n);
        show(p.find<IUIElement>(u"busy"), false);
        if (!same) { co_await message(tr(u"The file could not be written. The text is still here; try Save as.", u"无法写入文件。文字还在这里，可以试试“另存为”。")); co_return false; }
        file = to; name = ask(to, &IStorageItem::get_Name); path = ask(to, &IStorageItem::get_Path); time = co_await changed_at(to); form = clean_form = f; clean = now; known = true; copy = false;
        changed = !(value() == now); draft = true; draw(); remember(); save_state(); co_return true;
    }
    static Ref<IVector<HSTRING>> ends_list(const Text& one) { auto v = ask(create<IFileOpenPicker>(u"Windows.Storage.Pickers.FileOpenPicker"), &IFileOpenPicker::get_FileTypeFilter); if (v) v->Append(one.h); return v; }
    // A name for a text without one: its first words.
    static Text suggestion(const Text& t) {
        Letters l; u32 n = t.size(); const char16_t* s = t.data();
        for (u32 i = 0; i < n && l.n < 24; ++i) { char16_t c = s[i]; if (c == '\r') { if (l.n) break; continue; } bool bad = c < ' '; for (const char16_t* q = u"\\/:*?\"<>|."; *q; ++q) bad |= c == *q; if (!bad && !(c == ' ' && !l.n)) l.add(c); }
        while (l.n && (l.last() == ' ' || (l.last() >= 0xD800 && l.last() < 0xDC00))) l.cut(l.n - 1);
        return l.n ? text_of(l) : Text(tr(u"Note", u"笔记"));
    }
    Job<Ref<IStorageFile>> pick_place(Text now) {
        auto k = create<IFileSavePicker>(u"Windows.Storage.Pickers.FileSavePicker"); auto choices = ask(k, &IFileSavePicker::get_FileTypeChoices); bool replaced;
        int dot = name.rfind('.'); Text end = dot > 0 ? name.mid((u32)dot).lower() : Text(u".txt"); bool ours = false;
        for (auto e : {u".txt", u".md", u".log", u".csv", u".ini", u".xml", u".json"}) if (choices) { choices->Insert(Text(e).h, ends_list(e), &replaced); ours |= end == Text(e); }
        if (!ours) end = u".txt";
        set(k, &IFileSavePicker::put_DefaultFileExtension, end.h); set(k, &IFileSavePicker::put_SuggestedStartLocation, PickerLocationId::DocumentsLibrary);
        set(k, &IFileSavePicker::put_SuggestedFileName, (dot > 0 ? name.mid(0, (u32)dot) : suggestion(now)).h);
        auto f = co_await ask(k, &IFileSavePicker::PickSaveFileAsync); co_return f.value;
    }

    // ---- opening ----
    void item(const Ref<IVector<IMenuFlyoutItemBase*>>& list, const Text& t, void (*f)(Notes*, Text), Text with) {
        auto i = xaml<IMenuFlyoutItem>(u"<MenuFlyoutItem/>"); set(i, &IMenuFlyoutItem::put_Text, t.h); on(i, &IMenuFlyoutItem::add_Click, [this, f, with] { f(this, with); }); if (list) list->Append(as<IMenuFlyoutItemBase>(i));
    }
    void recent() {
        auto list = ask(p.find<IMenuFlyout>(u"recent"), &IMenuFlyout::get_Items); if (!list) return;
        list->Clear(); u32 n = 0; auto known_ones = ask(last_ones(), &IStorageItemAccessList::get_Entries); if (known_ones) known_ones->get_Size(&n);
        item(list, tr(u"Browse…", u"浏览…"), [](Notes* a, Text) { a->browse().leave(); }, Text());
        for (u32 i = 0; i < n && i < 8; ++i) { AccessListEntry e{}; if (known_ones->GetAt(i, &e) < 0) break; Text token = Text::take(e.Token), called = Text::take(e.Metadata); item(list, called, [](Notes* a, Text t) { a->open_token(t).leave(); }, token); }
    }
    Job<> open_token(Text token) {
        if (asking) co_return;
        auto f = co_await ask(last_ones(), &IStorageItemAccessList::GetFileAsync, token.h);
        if (f && f.value) co_await arrive(f.value); else { set(last_ones(), &IStorageItemAccessList::Remove, token.h); co_await message(tr(u"This file is not there any more.", u"这个文件已经不在了。")); }
    }
    Job<> browse() {
        if (asking) co_return;
        auto k = create<IFileOpenPicker>(u"Windows.Storage.Pickers.FileOpenPicker"); auto ends = ask(k, &IFileOpenPicker::get_FileTypeFilter); if (ends) for (auto e : {u".txt", u".log", u".md", u".csv", u".ini", u".xml", u".json", u".yaml", u".yml", u".toml", u".cfg", u".conf", u".htm", u".html", u".css", u".js", u".ts", u".py", u".sh", u".c", u".h", u".cpp", u".java", u".cs", u".srt", u".tex", u".reg", u".cmd", u".bat", u".inf"}) ends->Append(Text(e).h);
        set(k, &IFileOpenPicker::put_SuggestedStartLocation, PickerLocationId::DocumentsLibrary);
        auto f = co_await ask(k, &IFileOpenPicker::PickSingleFileAsync); if (f && f.value) co_await arrive(f.value);
    }
    using App::open;
    void open(IVectorView<IStorageItem*>* items) override { for (auto i : each(items)) if (auto f = as<IStorageFile>(i)) { arrive(f).leave(); return; } }

    // ---- the form of the file ----
    void codings() {
        auto m = xaml<IMenuFlyout>(u"<MenuFlyout/>"); auto list = ask(m, &IMenuFlyout::get_Items);
        struct One { const char16_t* t; Form f; }; Form a = form; a.mark = false; a.page = 0; a.coding = Coding::Utf8; Form b = a; b.mark = true; Form c = b; c.coding = Coding::Utf16; Form d = a; d.coding = Coding::Page; d.page = 936; Form w = form, u = form; w.ends = Ends::CrLf; u.ends = Ends::Lf;
        for (const One& o : {One{u"UTF-8", a}, One{tr(u"UTF-8 with BOM", u"带标记的 UTF-8"), b}, One{u"UTF-16", c}, One{u"GBK", d}, One{tr(u"Windows line ends (CR LF)", u"Windows 换行（CR LF）"), w}, One{tr(u"Unix line ends (LF)", u"Unix 换行（LF）"), u}}) {
            Form f = o.f; auto i = xaml<IMenuFlyoutItem>(u"<MenuFlyoutItem/>"); set(i, &IMenuFlyoutItem::put_Text, ((f == form ? Text(u"✓ ") : Text(u"    ")) + o.t).h); on(i, &IMenuFlyoutItem::add_Click, [this, f] { form = f; typed(); }); if (list) list->Append(as<IMenuFlyoutItemBase>(i));
        }
        set(m, &IFlyoutBase::put_Placement, FlyoutPlacementMode::Bottom); set(m, &IFlyoutBase::ShowAt, p.find<IFrameworkElement>(u"state").p);
    }

    // ---- finding ----
    bool searching() { return ask(p.find<IUIElement>(u"search"), &IUIElement::get_Visibility) == Visibility::Visible; }
    void search(bool backwards) {
        Text w = ask(p.find<ITextBox>(u"what"), &ITextBox::get_Text); if (!w) return;
        int from = ask(text, &ITextBox::get_SelectionStart), n = ask(text, &ITextBox::get_SelectionLength), i = place_of(value(), w, backwards ? from - 1 : from + (n ? 1 : 0), backwards);
        if (i < 0) { draw(tr(u"Not found", u"没有找到")); return; }
        draw(); set(text, &ITextBox2::put_PreventKeyboardDisplayOnProgrammaticFocus, true); focus(as<IControl>(text)); set(text, &ITextBox::Select, i, (int)w.size()); set(text, &ITextBox2::put_PreventKeyboardDisplayOnProgrammaticFocus, false);
    }
    bool back() override { if (!searching()) return false; show(p.find<IUIElement>(u"search"), false); return true; }
};
APP(Notes)
