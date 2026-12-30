// Calculator+: the page and what lies between it and calc.hpp.
#include "app.hpp"
#include "xaml.gen.h"
#include "calc.hpp"
using namespace Windows::ApplicationModel::DataTransfer;

struct Calculator : App {
    Calc calc; Page p; bool second = false, wide = false, listing = false;
    Ref<ITextBlock> number, line; Ref<IInspectable> list;

    Page start() override {
        p = page(xaml_main); number = p.find<ITextBlock>(u"number"); line = p.find<ITextBlock>(u"line"); list = p.find<IInspectable>(u"list");
        calc.unpack(store.get(u"calc"));
        Text h = store.get(u"history"); u32 from = 0; Text words;
        for (u32 i = 0; i < h.size(); ++i) { if (h[i] == '\t') words = h.mid(from, i - from), from = i + 1; else if (h[i] == '\n') calc.history.add({words, h.mid(from, i - from)}), from = i + 1; }

        // Each key has the name of what it does as its Tag.
        for (auto panel : {u"keys", u"science", u"memory"})
            for (auto child : each(ask(p.find<IPanel>(panel), &IPanel::get_Children))) {
                auto b = as<IButtonBase>(child); if (!b) continue;
                on(b, &IButtonBase::add_Click, [this](IInspectable* sender, IRoutedEventArgs*) { press(unbox(ask(sender, &IFrameworkElement::get_Tag))); });
            }
        on(p.find<IMenuFlyoutItem>(u"standard"), &IMenuFlyoutItem::add_Click, [this] { mode(false); });
        on(p.find<IMenuFlyoutItem>(u"scientific"), &IMenuFlyoutItem::add_Click, [this] { mode(true); });
        on(p.find<IMenuFlyoutItem>(u"copy"), &IMenuFlyoutItem::add_Click, [this] { copy(); });
        on(p.find<IMenuFlyoutItem>(u"paste"), &IMenuFlyoutItem::add_Click, [this] { paste().leave(); });
        on(p.find<IButtonBase>(u"past"), &IButtonBase::add_Click, [this] { listing = !listing; layout(); });
        on(p.find<IButtonBase>(u"forget"), &IButtonBase::add_Click, [this] { calc.history.clear(); fill(); });
        on(list, &IListViewBase::add_ItemClick, [this](IInspectable*, IItemClickEventArgs* e) {
            u32 i = 0; bool found = false; auto item = ask(e, &IItemClickEventArgs::get_ClickedItem);
            auto items = as<IVector<IInspectable*>>(ask(list, &IItemsControl::get_Items), piid<"IVector<Object>">);
            if (items && items->IndexOf(item, &i, &found) >= 0 && found && i < calc.history.size()) {
                Letters l; Text r = calc.history[i].result; for (u32 k = 0; k < r.size(); ++k) if (r[k] != ',') l.add(r[k]);
                calc.put(Calc::number(text_of(l))); listing = false; layout(); draw();
            }
        });
        on(p.root, &IFrameworkElement::add_SizeChanged, [this](IInspectable*, ISizeChangedEventArgs* e) { auto s = ask(e, &ISizeChangedEventArgs::get_NewSize); wide = s.Width > s.Height; layout(); });
        menu_on_hold(p.find<IUIElement>(u"display"));
        // A keyboard, if there is one.
        on(ask(ask(statics<IWindowStatics>(u"Windows.UI.Xaml.Window"), &IWindowStatics::get_Current), &IWindow::get_CoreWindow), &ICoreWindow::add_CharacterReceived, [this](ICoreWindow*, ICharacterReceivedEventArgs* e) {
            u32 c = ask(e, &ICharacterReceivedEventArgs::get_KeyCode); char16_t w = (char16_t)c;
            if ((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' || c == '%' || c == '=') press(Text(&w, 1));
            else if (calc.scientific && (c == '(' || c == ')' || c == '^' || c == '!')) press(Text(&w, 1));
            else if (c == 8) press(u"rub"); else if (c == 13) press(u"="); else if (c == 27) press(u"C");
        });
        layout(); draw(); fill();
        return p;
    }
    void press(const Text& k) {
        if (k == u"2nd") { second = !second; layout(); return; }
        if (k == u"turn") calc.turn = (Calc::Turn)(((int)calc.turn + 1) % 3);
        else if (k == u"F-E") { calc.settle(); calc.exponents = !calc.exponents; }
        else calc.key(k);
        if (k == u"=") fill();
        draw();
    }
    void mode(bool scientific) { calc.settle(); calc.scientific = scientific; if (!scientific) calc.exponents = false, second = false; layout(); draw(); }
    void draw() {
        write(number, calc.shown()); write(line, calc.line());
        label(p.find<IInspectable>(u"turn"), calc.turn == Calc::Turn::Degrees ? u"DEG" : calc.turn == Calc::Turn::Radians ? u"RAD" : u"GRAD");
        for (auto m : {u"mc", u"mr"}) set(p.find<IUIElement>(m), &IUIElement::put_Opacity, calc.remembers ? 1.0 : 0.4);
        // The end of a long line is what matters.
        auto s = p.find<IScrollViewer>(u"line_scroll"); set(s, &IUIElement::UpdateLayout); set(s, &IScrollViewer::ScrollToHorizontalOffset, 1e6);
    }
    void row(const char16_t* name, double stars) { set(p.find<IRowDefinition>(name), &IRowDefinition::put_Height, GridLength{stars, stars > 0 ? GridUnitType::Star : GridUnitType::Pixel}); }
    void column(const char16_t* name, double stars) { set(p.find<IColumnDefinition>(name), &IColumnDefinition::put_Width, GridLength{stars, stars > 0 ? GridUnitType::Star : GridUnitType::Pixel}); }
    void layout() {
        bool s = calc.scientific; write(p.find<ITextBlock>(u"title"), s ? tr(u"Scientific", u"科学") : tr(u"Standard", u"标准"));
        bool beside = wide && !s;  // the history, where there is room for it
        auto g = statics<IGridStatics>(u"Windows.UI.Xaml.Controls.Grid"); auto science = p.find<IFrameworkElement>(u"science");
        row(u"above", s && !wide ? 3 : 0); column(u"left", s && wide ? 1.2 : 0); show(science, s);
        set(g, &IGridStatics::SetRow, science, wide ? 1 : 0); set(g, &IGridStatics::SetColumn, science, wide ? 0 : 1);
        struct { const char16_t *name, *first, *key, *other, *other_key; } two[] = {{u"sin", u"sin", u"sin", u"sin⁻¹", u"asin"}, {u"cos", u"cos", u"cos", u"cos⁻¹", u"acos"}, {u"tan", u"tan", u"tan", u"tan⁻¹", u"atan"},
            {u"log", u"log", u"log", u"10ˣ", u"ten"}, {u"ln", u"ln", u"ln", u"eˣ", u"e^x"}, {u"pi", u"π", u"pi", u"e", u"e"}, {u"power", u"xʸ", u"^", u"ʸ√x", u"root"}};
        for (auto& t : two) { auto b = p.find<IInspectable>(t.name); label(b, second ? t.other : t.first); set(b, &IFrameworkElement::put_Tag, box(Text(second ? t.other_key : t.key)).p); }
        set(p.find<IControl>(u"second"), &IControl::put_FontWeight, Windows::UI::Text::FontWeight{(u16)(second ? 700 : 400)});
        // Wide: the history has a column of its own beside the keys, or the scientific keys have.
        column(u"side", beside ? 0.6 : 0); auto h = p.find<IFrameworkElement>(u"history");
        set(g, &IGridStatics::SetColumn, h, beside ? 1 : 0); set(g, &IGridStatics::SetRow, h, beside ? 0 : 2); set(g, &IGridStatics::SetRowSpan, h, beside ? 4 : 2);
        show(h, beside || listing); show(p.find<IUIElement>(u"past"), !beside);
    }
    void fill() {
        auto items = as<IVector<IInspectable*>>(ask(list, &IItemsControl::get_Items), piid<"IVector<Object>">); if (!items) return;
        items->Clear();
        for (auto& h : calc.history) {
            auto e = xaml<IFrameworkElement>(u"<StackPanel Margin='0,8' HorizontalAlignment='Right'><TextBlock x:Name='a' FontSize='13' HorizontalAlignment='Right' TextAlignment='Right' TextWrapping='Wrap' Foreground='{ThemeResource SystemControlForegroundBaseMediumBrush}'/>"
                                             u"<TextBlock x:Name='b' FontSize='20' FontWeight='SemiBold' HorizontalAlignment='Right' TextAlignment='Right' TextWrapping='Wrap'/></StackPanel>");
            Page i{e}; write(i.find<ITextBlock>(u"a"), h.words); write(i.find<ITextBlock>(u"b"), h.result); items->Append(e);
        }
        show(p.find<IUIElement>(u"nothing"), !calc.history.size()); show(p.find<IUIElement>(u"forget"), calc.history.size());
    }
    void copy() {
        auto d = create<IDataPackage>(u"Windows.ApplicationModel.DataTransfer.DataPackage"); set(d, &IDataPackage::SetText, calc.wrong ? calc.shown() : calc.plain());
        set(statics<IClipboardStatics>(u"Windows.ApplicationModel.DataTransfer.Clipboard"), &IClipboardStatics::SetContent, d);
        set(statics<IClipboardStatics>(u"Windows.ApplicationModel.DataTransfer.Clipboard"), &IClipboardStatics::Flush);  // so that it outlives the app
    }
    Job<> paste() {
        auto v = ask(statics<IClipboardStatics>(u"Windows.ApplicationModel.DataTransfer.Clipboard"), &IClipboardStatics::GetContent);
        if (!v || !ask(v, &IDataPackageView::Contains, Text(u"Text").h)) co_return;
        auto t = co_await ask(v, &IDataPackageView::GetTextAsync);
        if (t && calc.paste(t.value)) { fill(); draw(); }
    }
    bool back() override { if (!listing || (wide && !calc.scientific)) return false; listing = false; layout(); return true; }
    void keep() override {
        store.put(u"calc", calc.pack()); Letters l; for (auto& h : calc.history) l << h.words << u'\t' << h.result << u'\n';
        store.put(u"history", text_of(l));
    }
};
APP(Calculator)
