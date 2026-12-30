// Music+: Native W10M Zune-style music hub wired to headless zroovd via 127.0.0.1:47100.
#include "app.hpp"
#include "xaml.gen.h"
#include "ztos_ipc.hpp"

struct MusicPlus : App {
    Page p;
    Ref<ITextBlock> now, results;
    Ref<ITextBox> query;
    Ref<IDispatcherTimer> poll;

    Page start() override {
        p = page(xaml_main);
        now = p.find<ITextBlock>(u"now");
        results = p.find<ITextBlock>(u"results");
        query = p.find<ITextBox>(u"query");

        on(p.find<IButtonBase>(u"go"), &IButtonBase::add_Click, [this] { search().leave(); });
        on(p.find<IButtonBase>(u"prev"), &IButtonBase::add_Click, [this] { send_json(u"{\"cmd\":\"prev\"}").leave(); });
        on(p.find<IButtonBase>(u"toggle"), &IButtonBase::add_Click, [this] { send_json(u"{\"cmd\":\"toggle\"}").leave(); });
        on(p.find<IButtonBase>(u"next"), &IButtonBase::add_Click, [this] { send_json(u"{\"cmd\":\"next\"}").leave(); });
        on(p.find<IButtonBase>(u"refresh"), &IButtonBase::add_Click, [this] { refresh().leave(); });

        poll = every(2500, [this] { refresh().leave(); });
        refresh().leave();
        return p;
    }

    Job<> send_json(const char16_t* js) {
        co_await ztos_ipc::post(u"/api/music/cmd", js);
        co_await refresh();
    }

    Job<> search() {
        Text q = ask(query, &ITextBox::get_Text);
        if (!q) co_return;
        write(results, u"Searching...");
        Text cmd = Text(u"{\"cmd\":\"search\",\"query\":\"") + q + Text(u"\"}");
        Text r = co_await ztos_ipc::post(u"/api/music/cmd", cmd);
        if (r) write(results, r);
    }

    Job<> refresh() {
        Text r = co_await ztos_ipc::get(u"/api/music/status");
        if (r) write(now, r);
    }
};

APP(MusicPlus)
