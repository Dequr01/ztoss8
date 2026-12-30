// Phone+: Native W10M cellular dialer wired to headless Linux modemd via 127.0.0.1:47100.
#include "app.hpp"
#include "xaml.gen.h"
#include "ztos_ipc.hpp"

struct PhonePlus : App {
    Page p;
    Ref<ITextBox> number;
    Ref<ITextBlock> status;
    Ref<IDispatcherTimer> poll;

    Page start() override {
        p = page(xaml_main);
        number = p.find<ITextBox>(u"number");
        status = p.find<ITextBlock>(u"status");

        const struct { const char16_t* id; const char16_t* ch; } keys[] = {
            {u"d1", u"1"}, {u"d2", u"2"}, {u"d3", u"3"}, {u"d4", u"4"},
            {u"d5", u"5"}, {u"d6", u"6"}, {u"d7", u"7"}, {u"d8", u"8"},
            {u"d9", u"9"}, {u"ds", u"*"}, {u"d0", u"0"}, {u"dh", u"#"},
        };
        for (const auto& k : keys) {
            on(p.find<IButtonBase>(k.id), &IButtonBase::add_Click, [this, ch = k.ch] {
                set(number, &ITextBox::put_Text, (ask(number, &ITextBox::get_Text) + Text(ch)).h);
            });
        }
        on(p.find<IButtonBase>(u"back"), &IButtonBase::add_Click, [this] {
            set(number, &ITextBox::put_Text, Text().h);
        });
        on(p.find<IButtonBase>(u"call"), &IButtonBase::add_Click, [this] { dial().leave(); });
        on(p.find<IButtonBase>(u"answer"), &IButtonBase::add_Click, [this] { answer().leave(); });
        on(p.find<IButtonBase>(u"hangup"), &IButtonBase::add_Click, [this] { hangup().leave(); });

        poll = every(1500, [this] { refresh().leave(); });
        refresh().leave();
        return p;
    }

    Job<> refresh() {
        Text r = co_await ztos_ipc::get(u"/api/phone/status");
        if (r) write(status, r);
    }

    Job<> dial() {
        Text num = ask(number, &ITextBox::get_Text);
        if (!num) co_return;
        write(status, Text(u"Dialing ") + num + Text(u"..."));
        Text r = co_await ztos_ipc::post(u"/api/phone/dial", num);
        if (r) write(status, r);
    }

    Job<> answer() {
        write(status, u"Answering...");
        Text r = co_await ztos_ipc::post(u"/api/phone/answer", u"");
        if (r) write(status, r);
    }

    Job<> hangup() {
        write(status, u"Ending call...");
        Text r = co_await ztos_ipc::post(u"/api/phone/hangup", u"");
        if (r) write(status, r);
    }
};

APP(PhonePlus)
