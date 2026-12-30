// Clock+: the time in other cities, one timer, one stopwatch. No alarms: Windows shows an alarm only while it runs itself, a
// missed one is lost without a word, and it makes no sound here (docs/research/11-apps.md).
//
// Timer and stopwatch are only moments, written down with every touch of a button, so nothing has to run while the app is out of sight. For the end
// of the timer Windows is given a message for later (ScheduledToastNotification), which comes without the app too.
#include "app.hpp"
#include "xaml.gen.h"
#include "rule.hpp"
#include "cities.hpp"
using namespace Windows::UI::Notifications;
using namespace Windows::Data::Xml::Dom;
using namespace Windows::Globalization::DateTimeFormatting;
constexpr i64 kSecond = 10000000, kUnix = 11644473600;  // Windows counts from 1601

struct Clock : App {
    Page p; Ref<IInspectable> pages, list, choices; Ref<IDispatcherTimer> tick; bool visible = true;
    struct Row { int city; Page page; }; List<Row> rows; i64 minute = 0, second = 0;
    i64 length = 300, ends = 0, rest = 0; bool over = false;   // the timer, in seconds and moments: ends while it runs, rest while it waits; over: it ran out
    i64 began = 0, sum = 0; List<i64> laps;                    // the stopwatch: the moment of the start while it runs, and what was before; the time at each lap
    static i64 moment() { i64 t; GetSystemTimeAsFileTime(&t); return t; }
    static constexpr int kCount = sizeof(kCities) / sizeof(kCities[0]);

    Page start() override {
        p = page(xaml_main); pages = p.find<IInspectable>(u"pages"); list = p.find<IInspectable>(u"cities"); choices = p.find<IInspectable>(u"choices");
        Text kept = store.get(u"cities", chinese() ? Text(u"London\nNew York\n") : Text(u"Beijing\nLondon\nNew York\n"));
        for (u32 from = 0, i = 0; i < kept.size(); ++i) if (kept[i] == '\n') { Text name = kept.mid(from, i - from); from = i + 1; for (int c = 0; c < kCount; ++c) if (name == Text(kCities[c].en)) { add_row(c); break; } }
        length = store.get(u"length", length); ends = store.get(u"ends", i64(0)); rest = store.get(u"rest", i64(0)); over = store.get(u"over", i64(0));
        began = store.get(u"began", i64(0)); sum = store.get(u"sum", i64(0)); Text l = store.get(u"laps");
        for (u32 from = 0, i = 0; i < l.size(); ++i) if (l[i] == ' ') laps.add(l.mid(from, i - from).number()), from = i + 1;
        if (length < 1 || length >= 360000) length = 300;

        tick = every(1000, [this] { draw(false); });
        click(u"add", [this] { choosing(true); });
        on(p.find<IInspectable>(u"what"), &ITextBox::add_TextChanged, [this] { fill_choices(); });
        on(choices, &IListViewBase::add_ItemClick, [this](IInspectable*, IItemClickEventArgs* e) { chosen(unbox(ask(e, &IItemClickEventArgs::get_ClickedItem))); });
        for (auto part : {u"h", u"m", u"s"}) {
            i64 step = *part == 'h' ? 3600 : *part == 'm' ? 60 : 1, all = step == 3600 ? 100 : 60;
            for (int up : {1, 0}) click((Text(up ? u"more_" : u"less_") + part).data(), [this, step, all, up] { i64 v = length / step % all; length += ((v + (up ? 1 : all - 1)) % all - v) * step; draw_timer(); });
        }
        for (auto c : each(ask(p.find<IPanel>(u"lengths"), &IPanel::get_Children))) on(c, &IButtonBase::add_Click, [this](IInspectable* b, IRoutedEventArgs*) { length = unbox(ask(b, &IFrameworkElement::get_Tag)).number() * 60; draw_timer(); });
        click(u"go", [this] { go(); }); click(u"end", [this] { ends = rest = 0; over = false; plan(); draw(true); save(); });
        click(u"run", [this] { i64 t = moment(); if (began) sum += t - began, began = 0; else began = t; draw_watch(true); save(); });
        click(u"lap", [this] { if (began) { if (laps.size() < 999) laps.add(watched()), draw_lap((int)laps.size() - 1); } else { sum = 0; laps.clear(); items(p.find<IInspectable>(u"laps"))->Clear(); } draw_watch(true); save(); });
        for (u32 i = 0; i < laps.size(); ++i) draw_lap((int)i);
        on(pages, &IPivot::add_SelectionChanged, [this] { draw(true); save(); });
        on(p.root, &IFrameworkElement::add_SizeChanged, [this](IInspectable*, ISizeChangedEventArgs* e) { auto s = ask(e, &ISizeChangedEventArgs::get_NewSize); layout(s.Width > s.Height); });
        int first = (int)store.get(u"page", i64(0)); if (ends) first = 1;
        set(pages, &IPivot::put_SelectedIndex, first);
        draw(true);
        return p;
    }
    template <typename F> void click(const char16_t* button, F f) { on(p.find<IButtonBase>(button), &IButtonBase::add_Click, f); }
    void put(const char16_t* name, const Text& t) { write(p.find<ITextBlock>(name), t); }
    static Ref<IVector<IInspectable*>> items(const Ref<IInspectable>& list) { return as<IVector<IInspectable*>>(ask(list, &IItemsControl::get_Items), piid<"IVector<Object>">); }

    // Draws the page that is shown and says how soon again.
    void draw(bool all) {
        if (!visible) return;
        int at = ask(pages, &IPivot::get_SelectedIndex); if (all) minute = 0;
        if (at == 0) draw_cities(); else if (at == 2) draw_watch(all);
        else { i64 s = ends ? (ends - moment()) / kSecond : -1; if (all || s != second || !ends) second = s, draw_timer(); }  // to draw the ring costs far more than the rest
        if (at != 1 && ends && moment() >= ends) draw_timer();
        int ms = at == 2 && began ? 50 : at == 1 && ends ? 200 : 1000;
        static int now; if (now != ms) now = ms, set(tick, &IDispatcherTimer::put_Interval, TimeSpan{ms * 10000ll});
    }
    void seen(bool v) override { visible = v; if (v) { set(tick, &IDispatcherTimer::Start); draw(true); } else set(tick, &IDispatcherTimer::Stop); }

    // ---- world clock ----
    static Text format(const char16_t* what, i64 t, bool plain) {  // plain: as it stands, without the phone's time zone
        auto f = ask(statics<IDateTimeFormatterFactory>(u"Windows.Globalization.DateTimeFormatting.DateTimeFormatter"), &IDateTimeFormatterFactory::CreateDateTimeFormatter, Text(what).h);
        return plain ? ask(f, &IDateTimeFormatter2::FormatUsingTimeZone, DateTime{t}, Text(u"Etc/UTC").h) : ask(f, &IDateTimeFormatter::Format, DateTime{t});
    }
    // How many minutes the phone is ahead of UTC, by Windows' own clock.
    static i64 ahead_here(i64 t) {
        auto c = create<Windows::Globalization::ICalendar>(u"Windows.Globalization.Calendar"); set(c, &Windows::Globalization::ICalendar::ChangeCalendarSystem, Text(u"GregorianCalendar").h); set(c, &Windows::Globalization::ICalendar::ChangeClock, Text(u"24HourClock").h); set(c, &Windows::Globalization::ICalendar::SetDateTime, DateTime{t});
        i64 there = Rule::days(ask(c, &Windows::Globalization::ICalendar::get_Year), ask(c, &Windows::Globalization::ICalendar::get_Month), ask(c, &Windows::Globalization::ICalendar::get_Day)) * 1440 + ask(c, &Windows::Globalization::ICalendar::get_Hour) * 60 + ask(c, &Windows::Globalization::ICalendar::get_Minute);
        return there - (t / kSecond - kUnix) / 60;
    }
    void add_row(int city) {
        auto e = xaml<IFrameworkElement>(u"<Grid Background='Transparent' Height='68'><FlyoutBase.AttachedFlyout><MenuFlyout><MenuFlyoutItem x:Name='top' Text='[[Move to the top|移到最上面]]'/><MenuFlyoutItem x:Name='remove' Text='[[Remove|删除]]'/></MenuFlyout></FlyoutBase.AttachedFlyout>"
                                         u"<Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width='Auto'/></Grid.ColumnDefinitions><StackPanel VerticalAlignment='Center'><TextBlock x:Name='name' FontSize='18' TextTrimming='CharacterEllipsis'/>"
                                         u"<TextBlock x:Name='far' FontSize='13' Foreground='{ThemeResource SystemControlForegroundBaseMediumBrush}'/></StackPanel><TextBlock x:Name='time' Grid.Column='1' FontSize='28' FontWeight='SemiLight' VerticalAlignment='Center'/></Grid>");
        Page q{e}; write(q.find<ITextBlock>(u"name"), tr(kCities[city].en, kCities[city].zh)); rows.add({city, q}); items(list)->Append(e); menu_on_hold(e); show(p.find<IUIElement>(u"nothing"), false);
        on(q.find<IMenuFlyoutItem>(u"remove"), &IMenuFlyoutItem::add_Click, [this, city] { for (u32 i = 0; i < rows.size(); ++i) if (rows[i].city == city) { rows.remove(i); items(list)->RemoveAt(i); break; } show(p.find<IUIElement>(u"nothing"), !rows.size()); save(); });
        on(q.find<IMenuFlyoutItem>(u"top"), &IMenuFlyoutItem::add_Click, [this, city] { for (u32 i = 1; i < rows.size(); ++i) if (rows[i].city == city) { Row r = rows[i]; rows.remove(i); rows.insert(0, r); items(list)->RemoveAt(i); items(list)->InsertAt(0, r.page.root); break; } save(); });
    }
    void draw_cities() {
        i64 t = moment(); if (t / (60 * kSecond) == minute) return;
        minute = t / (60 * kSecond); put(u"here", format(u"shorttime", t, false)); put(u"date", format(u"dayofweek month day", t, false));
        i64 unix = t / kSecond - kUnix, here = ahead_here(t);
        for (auto& r : rows) {
            i64 there = Rule::ahead(kCities[r.city].rule, unix) / 60, more = there - here, day = (unix / 60 + there) / 1440 - (unix / 60 + here) / 1440, far = more < 0 ? -more : more;
            Text s = day < 0 ? tr(u"Yesterday", u"昨天") : day > 0 ? tr(u"Tomorrow", u"明天") : tr(u"Today", u"今天");
            if (far) {
                Text hours = Text::of(far / 60) + (far % 60 == 30 ? u".5" : far % 60 == 45 ? u".75" : far % 60 == 15 ? u".25" : u"");
                s += chinese() ? Text(more > 0 ? u"，快 " : u"，慢 ") + hours + u" 小时" : Text(u", ") + hours + (far == 60 ? u" hour" : u" hours") + (more > 0 ? u" ahead" : u" behind");
            } else s += tr(u", same time", u"，时间相同");
            write(r.page.find<ITextBlock>(u"far"), s); write(r.page.find<ITextBlock>(u"time"), format(u"shorttime", t + there * 60 * kSecond, true));
        }
    }
    static Text called(int c) { const City& k = kCities[c]; return Text(tr(k.en, k.zh)) + tr(u", ", u"，") + tr(k.land_en, k.land_zh); }
    void choosing(bool on) {
        show(p.find<IUIElement>(u"adding"), on); show(p.find<IUIElement>(u"pages"), !on);
        if (on) { set(p.find<IInspectable>(u"what"), &ITextBox::put_Text, Text().h); fill_choices(); }
    }
    void fill_choices() {
        Text w = ask(p.find<IInspectable>(u"what"), &ITextBox::get_Text).lower(); auto v = items(choices); if (!v) return;
        v->Clear();
        for (int c = 0; c < kCount; ++c) {
            const City& k = kCities[c]; bool there = false; for (auto& r : rows) there |= r.city == c;
            if (there || (w && Text(k.en).lower().find(w) < 0 && Text(k.land_en).lower().find(w) < 0 && Text(k.zh).find(w) < 0 && Text(k.land_zh).find(w) < 0)) continue;
            v->Append(box(called(c)));
        }
    }
    void chosen(const Text& name) { for (int c = 0; c < kCount; ++c) if (called(c) == name) { add_row(c); break; } choosing(false); draw(true); save(); }
    bool back() override { if (ask(p.find<IUIElement>(u"adding"), &IUIElement::get_Visibility) != Visibility::Visible) return false; choosing(false); return true; }

    // ---- timer ----
    static Text span(i64 seconds) { return (seconds >= 3600 ? Text::of(seconds / 3600) + u":" : Text()) + Text::of(seconds / 60 % 60, 2) + u":" + Text::of(seconds % 60, 2); }
    void go() {
        i64 t = moment();
        if (ends) rest = max(ends - t, 1), ends = 0; else { if (over) rest = 0; over = false; ends = t + (rest ? rest : length * kSecond); rest = 0; }
        plan(); draw(true); save();
    }
    // The message for the end; the one from before goes.
    void plan() {
        auto n = ask(statics<IToastNotificationManagerStatics>(u"Windows.UI.Notifications.ToastNotificationManager"), &IToastNotificationManagerStatics::CreateToastNotifier); if (!n) return;
        for (auto s : each(ask(n, &IToastNotifier::GetScheduledToastNotifications))) set(n, &IToastNotifier::RemoveFromSchedule, s.p);
        if (!ends) return;
        auto d = create<IXmlDocument>(u"Windows.Data.Xml.Dom.XmlDocument");
        set(d, &IXmlDocumentIO::LoadXml, (Text(u"<toast scenario='alarm' launch='timer'><visual><binding template='ToastGeneric'><text>") + tr(u"Time is up", u"时间到") + u"</text><text>" + tr(u"Timer, ", u"计时器，") + span(length)
            + u"</text></binding></visual><actions><action activationType='system' arguments='dismiss' content='" + tr(u"Close", u"关闭") + u"'/></actions><audio src='ms-winsoundevent:Notification.Looping.Alarm' loop='true'/></toast>").h);
        auto s = ask(statics<IScheduledToastNotificationFactory>(u"Windows.UI.Notifications.ScheduledToastNotification"), &IScheduledToastNotificationFactory::CreateScheduledToastNotification, d.p, DateTime{ends});
        if (s) set(n, &IToastNotifier::AddToSchedule, s.p);
    }
    void draw_timer() {
        i64 t = moment(); if (ends && t >= ends) { over = true; rest = ends; ends = 0; save(); }  // rest: when that was
        bool idle = !ends && !rest; i64 left = ends ? ends - t : over ? 0 : rest, whole = length * kSecond;
        show(p.find<IUIElement>(u"setting"), idle); show(p.find<IUIElement>(u"running"), !idle); enable(p.find<IControl>(u"end"), !idle); show(p.find<IUIElement>(u"lengths"), idle);
        label(p.find<IInspectable>(u"go"), ends ? tr(u"Pause", u"暂停") : over ? tr(u"Again", u"再来一次") : rest ? tr(u"Resume", u"继续") : tr(u"Start", u"开始")); enable(p.find<IControl>(u"go"), length > 0);
        put(u"h", Text::of(length / 3600, 2)); put(u"m", Text::of(length / 60 % 60, 2)); put(u"s", Text::of(length % 60, 2));
        put(u"left", span((left + kSecond - 1) / kSecond));
        put(u"until", over ? Text(tr(u"Time was up at ", u"时间已到，")) + format(u"longtime", rest, false) : ends ? Text(tr(u"until ", u"到 ")) + format(u"longtime", ends, false) : Text(tr(u"Paused", u"已暂停")));
        set(p.find<IInspectable>(u"ring"), &Windows::UI::Xaml::Shapes::IShape::put_StrokeDashOffset, idle ? 0. : 135.1 * (1 - (double)left / (double)max(whole, 1)));
    }

    // ---- stopwatch ----
    i64 watched() const { return sum + (began ? max(moment() - began, 0) : 0); }
    static Text parts(i64 t) { return Text(u".") + Text::of(t / 100000 % 100, 2); }
    void draw_watch(bool all) {
        i64 t = watched(); put(u"watch", span(t / kSecond)); put(u"parts", parts(t));
        if (!all) return;
        label(p.find<IInspectable>(u"run"), began ? tr(u"Stop", u"停止") : sum ? tr(u"Resume", u"继续") : tr(u"Start", u"开始"));
        label(p.find<IInspectable>(u"lap"), began || !sum ? tr(u"Lap", u"计次") : tr(u"Reset", u"重置")); enable(p.find<IControl>(u"lap"), began || sum);
        static bool ran; if (ran != (began != 0)) ran = began != 0, draw(false);  // another pace
    }
    void draw_lap(int i) {
        auto e = xaml<IFrameworkElement>(u"<Grid><Grid.ColumnDefinitions><ColumnDefinition Width='60'/><ColumnDefinition/><ColumnDefinition/></Grid.ColumnDefinitions><TextBlock x:Name='n' FontSize='15' Foreground='{ThemeResource SystemControlForegroundBaseMediumBrush}'/>"
                                         u"<TextBlock x:Name='a' Grid.Column='1' FontSize='15' HorizontalAlignment='Right'/><TextBlock x:Name='b' Grid.Column='2' FontSize='15' HorizontalAlignment='Right' Foreground='{ThemeResource SystemControlForegroundBaseMediumBrush}'/></Grid>");
        Page q{e}; i64 t = laps[(u32)i], d = t - (i ? laps[(u32)i - 1] : 0);
        write(q.find<ITextBlock>(u"n"), Text::of(i + 1)); write(q.find<ITextBlock>(u"a"), span(d / kSecond) + parts(d)); write(q.find<ITextBlock>(u"b"), span(t / kSecond) + parts(t)); items(p.find<IInspectable>(u"laps"))->InsertAt(0, e);
    }

    // ---- the frame ----
    void layout(bool wide) {  // beside each other where the phone lies on its side
        auto g = statics<IGridStatics>(u"Windows.UI.Xaml.Controls.Grid"); auto star = [](double v) { return GridLength{v, v > 0 ? GridUnitType::Star : GridUnitType::Pixel}; };
        for (auto c : {u"world_side", u"timer_side", u"watch_side"}) set(p.find<IInspectable>(c), &IColumnDefinition::put_Width, star(wide ? 1 : 0));
        for (auto n : {u"cities", u"nothing", u"timer_keys", u"laps"}) {
            auto e = p.find<IFrameworkElement>(n); bool spread = *n != 't';
            set(g, &IGridStatics::SetColumn, e, wide ? 1 : 0); set(g, &IGridStatics::SetRow, e, wide ? 0 : 1); set(g, &IGridStatics::SetRowSpan, e, wide && spread ? 2 : 1);
        }
    }
    void keep() override {
        Letters c, l; for (auto& r : rows) c << Text(kCities[r.city].en) << u'\n';
        for (i64 t : laps) l << Text::of(t) << u' ';
        store.put(u"cities", text_of(c)); store.put(u"laps", text_of(l)); store.put(u"page", (i64)ask(pages, &IPivot::get_SelectedIndex));
        store.put(u"length", length); store.put(u"ends", ends); store.put(u"rest", rest); store.put(u"over", over); store.put(u"began", began); store.put(u"sum", sum);
    }
};
APP(Clock)
