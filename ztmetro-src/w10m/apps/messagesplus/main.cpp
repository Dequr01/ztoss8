// Messages+: Native W10M SMS client wired to headless Linux modemd via 127.0.0.1:47100.
#include "app.hpp"
#include "xaml.gen.h"
#include "ztos_ipc.hpp"

struct MessagesPlus : App {
    Page p;
    Ref<ITextBlock> status, threads;
    Ref<ITextBox> recipient, body;
    Ref<IDispatcherTimer> poll;

    Page start() override {
        p = page(xaml_main);
        status = p.find<ITextBlock>(u"status");
        threads = p.find<ITextBlock>(u"threads");
        recipient = p.find<ITextBox>(u"recipient");
        body = p.find<ITextBox>(u"body");

        on(p.find<IButtonBase>(u"send"), &IButtonBase::add_Click, [this] { send_sms().leave(); });
        on(p.find<IButtonBase>(u"refresh"), &IButtonBase::add_Click, [this] { load_sms().leave(); });

        poll = every(5000, [this] { load_sms().leave(); });
        load_sms().leave();
        return p;
    }

    Job<> load_sms() {
        Text r = co_await ztos_ipc::get(u"/api/sms/list");
        if (r) write(threads, r);
    }

    Job<> send_sms() {
        Text to = ask(recipient, &ITextBox::get_Text);
        Text msg = ask(body, &ITextBox::get_Text);
        if (!to || !msg) co_return;
        write(status, u"Sending...");
        Text payload = to + Text(u" ") + msg;
        Text r = co_await ztos_ipc::post(u"/api/sms/send", payload);
        write(status, r ? Text(u"Sent") : Text(u"Failed"));
        set(body, &ITextBox::put_Text, Text().h);
        co_await load_sms();
    }
};

APP(MessagesPlus)
