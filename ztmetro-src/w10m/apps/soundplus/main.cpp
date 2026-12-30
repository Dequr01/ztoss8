// Sound+: Native W10M EQ presets, output routing & BlueZ manager wired to ztos-soundd via 127.0.0.1:47100.
#include "app.hpp"
#include "xaml.gen.h"
#include "ztos_ipc.hpp"

struct SoundPlus : App {
    Page p;
    Ref<ITextBlock> status, details;
    Ref<ITextBox> bt_mac;

    Page start() override {
        p = page(xaml_main);
        status = p.find<ITextBlock>(u"status");
        details = p.find<ITextBlock>(u"details");
        bt_mac = p.find<ITextBox>(u"bt_mac");

        bind_cmd(u"p_micro", u"preset Micro-Speaker");
        bind_cmd(u"p_harman", u"preset Harman");
        bind_cmd(u"p_clean", u"preset Clean Bass");
        bind_cmd(u"p_clarity", u"preset Clarity");
        bind_cmd(u"o_auto", u"output auto");
        bind_cmd(u"o_spk", u"output speaker");
        bind_cmd(u"o_hp", u"output headphones");
        bind_cmd(u"o_bt", u"output bluetooth");

        on(p.find<IButtonBase>(u"bt_connect"), &IButtonBase::add_Click, [this] { connect_bt().leave(); });
        on(p.find<IButtonBase>(u"refresh"), &IButtonBase::add_Click, [this] { refresh().leave(); });
        refresh().leave();
        return p;
    }

    void bind_cmd(const char16_t* btn, const char16_t* cmd) {
        on(p.find<IButtonBase>(btn), &IButtonBase::add_Click, [this, cmd] { send_cmd(cmd).leave(); });
    }

    Job<> send_cmd(const char16_t* cmd) {
        write(status, cmd);
        co_await ztos_ipc::post(u"/api/sound/cmd", cmd);
        co_await refresh();
    }

    Job<> connect_bt() {
        Text mac = ask(bt_mac, &ITextBox::get_Text);
        if (!mac) co_return;
        write(status, u"Connecting Bluetooth...");
        Text r = co_await ztos_ipc::post(u"/api/bt/connect", mac);
        if (r) write(details, r);
    }

    Job<> refresh() {
        Text cfg = co_await ztos_ipc::get(u"/api/sound/config");
        Text bt = co_await ztos_ipc::get(u"/api/bt/devices");
        write(details, cfg + Text(u"\n\nBluetooth:\n") + bt);
    }
};

APP(SoundPlus)
