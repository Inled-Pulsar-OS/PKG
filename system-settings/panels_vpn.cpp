// Tailscale (inside Network) and Pulsar Phone: both are thin views of the `pulsar-vpn` command line (pulsaros-vpn
// package, JSON), which wraps the Tailscale daemon and the phone bridge daemon. Nothing here talks to a network
// directly; a missing piece (no tailscale, bridge not running, no qrencode) is shown as such.
#include <algorithm>
#include <filesystem>

#include "glib_support.hpp"
#include "panels.hpp"
#include "privileged.hpp"
#include "ui.hpp"
#include "vpn_model.hpp"

using namespace uikit;

namespace {

const std::string kCli = ss::tool("PULSAR_VPN_CLI", "/usr/bin/pulsar-vpn");

std::string runningCount(size_t n) { return std::to_string(n); }

/// Tailscale card + tailnet devices card (inserted into the Network panel).
struct TailscaleModel {
    Element anchor;
    vpn::Status st;
    bool loading = false, busy = false, loaded = false;
    std::weak_ptr<Widget> hostWidget;

    Label title{"Tailscale"};
    Label subtitle{""};
    Button action{"Connect"};
    ProgressBar spinner = ProgressSpinner();
    Element tile;
    ui::DynamicSection peers{uikit::i18n::tr("Tailnet Devices"), uikit::i18n::tr("No other devices in your tailnet."),
                             uikit::i18n::tr("Open a terminal or ask for remote desktop access on your other Pulsar OS computers.")};
    VStack root{};

    TailscaleModel() {
        title.font(TextStyle::Body);
        subtitle.font(TextStyle::Subheadline).secondary();
        subtitle.verbatim();
        action.onClick([this] { onAction(); });
        spinner.setHidden(true);
    }

    void refresh() {
        if (loading) return;
        loading = true;
        gx::run({kCli, "status"}, [this](const gx::ProcessResult& r) {
            loading = false;
            loaded = true;
            st = vpn::parseStatus(r.out);
            rebuild();
        }, false);
    }

    void setBusy(bool b) {
        busy = b;
        action.setDisabled(b);
        spinner.setHidden(!b);
    }

    void onAction() {
        if (busy) return;
        using S = vpn::TsState;
        const auto state = st.state();
        if (state == S::NotInstalled) return;
        if (state == S::NeedsLogin && !st.authUrl.empty()) {
            gx::run({"xdg-open", st.authUrl});
            return;
        }
        setBusy(true);
        const bool disconnect = state == S::Connected;
        gx::run({kCli, disconnect ? "disconnect" : "connect"}, [this, disconnect](const gx::ProcessResult& r) {
            setBusy(false);
            const auto reply = vpn::parseReply(r.out);
            if (!reply.ok)
                ui::message(anchor, disconnect ? uikit::i18n::tr("Couldn't disconnect") : uikit::i18n::tr("Couldn't connect to Tailscale"),
                            vpn::errorText(reply.error.empty() ? "unreachable" : reply.error, ui::trim(r.err)));
            else if (!reply.authUrl.empty())
                gx::run({"xdg-open", reply.authUrl});
            refresh();
        });
    }

    void rebuild() {
        using S = vpn::TsState;
        const auto state = st.valid ? st.state() : S::Error;
        std::string t, sub, button;
        bool enabled = true;
        switch (state) {
            case S::NotInstalled:
                t = uikit::i18n::tr("Tailscale Isn't Installed");
                sub = uikit::i18n::tr("Install the tailscale package to reach your other computers and phone privately.");
                enabled = false;
                break;
            case S::Connected:
                t = uikit::i18n::tr("Connected");
                sub = st.ip + (st.magicDns.empty() ? "" : " · " + st.magicDns);
                button = uikit::i18n::tr("Disconnect");
                break;
            case S::NeedsLogin:
                t = uikit::i18n::tr("Login Required");
                sub = uikit::i18n::tr("Sign in to Tailscale in your browser to join your tailnet.");
                button = uikit::i18n::tr("Log In");
                break;
            case S::Disconnected:
                t = uikit::i18n::tr("Not Connected");
                sub = uikit::i18n::tr("Local network only. Connect to reach your devices from anywhere.");
                button = uikit::i18n::tr("Connect");
                break;
            default:
                t = st.valid ? uikit::i18n::tr("Tailscale Error") : uikit::i18n::tr("Tailscale Couldn't Be Read");
                sub = st.error.empty() ? uikit::i18n::tr("The pulsar-vpn helper did not answer.") : st.error;
                button = uikit::i18n::tr("Retry");
                break;
        }
        title.setText(t);
        subtitle.setText(sub);
        title.verbatim();
        action.setTitle(button);
        action.setHidden(button.empty());
        action.setDisabled(!enabled || busy);
        if (state == S::Error) action.onClick([this] { refresh(); });
        else action.onClick([this] { onAction(); });

        std::vector<Element> rows;
        if (state == S::Connected) {
            for (const auto& p : st.peers) {
                auto ssh = Button("SSH").style(ButtonStyle::Borderless).tooltip("SSH Terminal");
                ssh.setDisabled(!p.online || p.ip.empty());
                ssh.onClick([this, ip = p.ip] {
                    gx::run({kCli, "ssh", ip}, [this](const gx::ProcessResult& r) {
                        const auto reply = vpn::parseReply(r.out);
                        if (!reply.ok) ui::message(anchor, uikit::i18n::tr("Couldn't open the terminal"), vpn::errorText(reply.error, reply.detail));
                    });
                });
                auto remote = Button("Remote Desktop").style(ButtonStyle::Prominent).tooltip("Ask for remote desktop access");
                remote.setDisabled(!p.online || p.ip.empty());
                remote.onClick([this, host = p.hostname, ip = p.ip, btn = ui::Anchor(remote)] {
                    gx::run({kCli, "remote-desktop", host, ip}, [this, host](const gx::ProcessResult& r) {
                        const auto reply = vpn::parseReply(r.out);
                        if (reply.ok && reply.allowed && !reply.viewUrl.empty()) gx::run({"xdg-open", reply.viewUrl});
                        else if (reply.ok)
                            ui::message(anchor, uikit::i18n::tr("Access denied"), reply.reason.empty() ? i18n::message("{host} did not allow remote desktop access.", {{"host", host}}) : reply.reason);
                        else
                            ui::message(anchor, i18n::message("Couldn't connect to {host}", {{"host", host}}), vpn::errorText(reply.error, reply.detail));
                    });
                });
                rows.push_back(FormRow(HStack({VStack({Label(p.hostname).verbatim().lineLimit(1),
                                                       Label(vpn::peerSubtitle(p)).verbatim().font(TextStyle::Subheadline).secondary().lineLimit(1)})
                                                   .spacing(1),
                                               Spacer(), ssh, remote})
                                           .spacing(10)
                                           .align(Alignment::Center)));
            }
        }
        peers.setRows(rows);
        peers.setHidden(state != S::Connected);
    }

    void tick() {
        auto w = hostWidget.lock();
        if (!w || !w->host() || busy) return;
        refresh();
    }
};

}  // namespace

Element tailscaleSections(Context& ctx, std::shared_ptr<void>* keepAlive) {
    auto m = std::make_shared<TailscaleModel>();
    m->anchor = ctx.anchor;
    if (!std::filesystem::exists(kCli)) {
        m->st.valid = true;
        m->st.installed = false;
        m->loaded = true;
    }
    auto card = ui::section("Tailscale", {FormRow(HStack({VStack({m->title, m->subtitle}).spacing(1), Spacer(),
                                                          m->spinner, m->action})
                                                      .spacing(10)
                                                      .align(Alignment::Center))},
                            "Tailscale builds a private, encrypted network between your computers and your phone. It also carries Pulsar Phone when you are away from home.");
    auto all = VStack({card, m->peers.element()}).spacing(20);
    m->hostWidget = Element(all).widget();
    if (std::filesystem::exists(kCli)) m->refresh();
    else m->rebuild();
    auto loopFn = std::make_shared<std::function<void()>>();
    *loopFn = [weak = std::weak_ptr<TailscaleModel>(m), loopFn, &app = ctx.app] {
        if (auto model = weak.lock()) {
            model->tick();
            app.after(10.0, *loopFn);
        }
    };
    ctx.app.after(10.0, *loopFn);
    ctx.onShown.emplace("vpn-tailscale", [model = m.get()] { model->tick(); });
    *keepAlive = m;
    return all;
}

// Pulsar Phone ------------------------------------------------------------------------------------------------

namespace {

struct PhoneModel {
    App* app = nullptr;
    Element anchor;
    vpn::Status st;
    vpn::Qr qr;
    std::string qrFor;  ///< pair URI the QR was generated for
    bool loading = false, busy = false, loaded = false, qrLoading = false;
    std::weak_ptr<Widget> hostWidget;
    bool syncing = false;

    Canvas qrCanvas;
    std::shared_ptr<std::vector<std::string>> modules = std::make_shared<std::vector<std::string>>();
    Label qrNote{""};
    ProgressBar qrSpinner = ProgressSpinner();
    Label qrCaption{""};
    Button copy{"Copy Pairing Link"};
    Button startBridge{"Start Phone Bridge"};
    Label bridgeTitle{""};
    Label bridgeSub{""};
    Toggle inhibit{"", false};
    Button pcStream{"Start"};
    Label pcSub{""};
    Button phoneStream{"Open"};
    Label phoneSub{""};
    Button sync{"Sync"};
    Label footer{""};
    VStack pairCard{};

    PhoneModel() : qrCanvas([](Painter&, const Rect&) {}) {
        qrCanvas = Canvas([m = modules](Painter& p, const Rect& r) {
            const float side = std::min(r.width, r.height);
            const Rect box{r.x + (r.width - side) / 2, r.y + (r.height - side) / 2, side, side};
            p.fillRoundedRect(box, CornerRadii(8), Color::hex(0xFFFFFF));
            const auto& rows = *m;
            if (rows.empty()) return;
            const float quiet = side * 0.06f;
            const float cell = (side - 2 * quiet) / static_cast<float>(rows.size());
            for (size_t y = 0; y < rows.size(); ++y)
                for (size_t x = 0; x < rows[y].size(); ++x)
                    if (rows[y][x] == '1')
                        p.fillRect(Rect{box.x + quiet + static_cast<float>(x) * cell, box.y + quiet + static_cast<float>(y) * cell, std::ceil(cell), std::ceil(cell)},
                                   Color::hex(0x000000));
        });
        qrCanvas.width(190).height(190);
        qrCanvas.setHidden(true);  // no white square before there is a code
        qrNote.setText(uikit::i18n::tr("Generating the pairing code…"));
        qrNote.font(TextStyle::Subheadline).secondary().verbatim();
        qrCaption.font(TextStyle::Subheadline).secondary().verbatim().textAlign(TextAlign::Center);
        bridgeTitle.font(TextStyle::Body).verbatim();
        bridgeSub.font(TextStyle::Subheadline).secondary().verbatim();
        pcSub.font(TextStyle::Subheadline).secondary();
        phoneSub.font(TextStyle::Subheadline).secondary();
        footer.font(TextStyle::Subheadline).secondary().verbatim();
        copy.onClick([this] {
            const Element e = anchor;
            if (!st.pairUri.empty() && e && e.widget()->host()) e.widget()->host()->setClipboardText(st.pairUri);
        });
        startBridge.onClick([this] {
            run({"ensure-bridge"}, uikit::i18n::tr("Couldn't start the phone bridge"), [this] {
                app->after(1.5, [this] { refresh(); });
            });
        });
        inhibit.onChange([this](bool on) {
            if (!syncing) run({"inhibit-sleep", on ? "on" : "off"}, uikit::i18n::tr("Couldn't change the sleep setting"), {});
        });
        pcStream.onClick([this] { run({"stream", "pc", st.pcStream ? "stop" : "start"}, uikit::i18n::tr("Couldn't change the screen streaming"), {}); });
        phoneStream.onClick([this] { run({"stream", "phone", st.phoneStream ? "stop" : "start"}, uikit::i18n::tr("Couldn't open the phone screen"), {}); });
        sync.onClick([this] { syncApps(); });
    }

    /// Runs a CLI command that changes something; always reads the state again afterwards.
    void run(std::vector<std::string> args, const std::string& errorTitle, std::function<void()> ok) {
        if (busy) return;
        busy = true;
        std::vector<std::string> argv{kCli};
        for (auto& a : args) argv.push_back(a);
        gx::run(argv, [this, errorTitle, ok](const gx::ProcessResult& r) {
            busy = false;
            const auto reply = vpn::parseReply(r.out);
            if (!reply.ok) ui::message(anchor, errorTitle, vpn::errorText(reply.error.empty() ? "bridge_down" : reply.error, ui::trim(r.err)));
            else if (ok) ok();
            refresh();
        });
    }

    void syncApps() {
        if (busy) return;
        busy = true;
        sync.setDisabled(true);
        sync.setTitle(uikit::i18n::tr("Syncing apps…"));
        gx::run({kCli, "sync-apps"}, [this](const gx::ProcessResult& r) {
            busy = false;
            sync.setDisabled(false);
            sync.setTitle(uikit::i18n::tr("Sync"));
            const auto reply = vpn::parseReply(r.out);
            if (reply.ok)
                ui::message(anchor, uikit::i18n::tr("Apps synced"), i18n::message(uikit::i18n::ntr("{count} phone app synced to the desktop menu.", "{count} phone apps synced to the desktop menu.", static_cast<unsigned long>(reply.count)), {{"count", std::to_string(reply.count)}}));
            else
                ui::message(anchor, uikit::i18n::tr("Couldn't sync the apps"), reply.message.empty() ? ui::trim(r.err) : reply.message);
            refresh();
        });
    }

    void refresh() {
        if (loading) return;
        loading = true;
        gx::run({kCli, "status"}, [this](const gx::ProcessResult& r) {
            loading = false;
            loaded = true;
            st = vpn::parseStatus(r.out);
            rebuild();
            if (st.valid && st.qrencode && !st.pairUri.empty() && st.pairUri != qrFor && !qrLoading) {
                qrLoading = true;
                const std::string forUri = st.pairUri;
                gx::run({kCli, "qr"}, [this, forUri](const gx::ProcessResult& q) {
                    qrLoading = false;
                    qr = vpn::parseQr(q.out);
                    qrFor = forUri;
                    *modules = qr.rows;
                    qrCanvas.redraw();
                    rebuild();
                }, false);
            }
        }, false);
    }

    void rebuild() {
        const bool ok = st.valid;
        const bool up = ok && st.bridgeUp;
        bridgeTitle.setText(!ok ? uikit::i18n::tr("The phone helper did not answer") : up ? uikit::i18n::tr("Phone Bridge Is Running") : uikit::i18n::tr("Phone Bridge Is Stopped"));
        bridgeTitle.verbatim();
        bridgeSub.setText(!ok ? uikit::i18n::tr("pulsar-vpn could not be run.") : up ? uikit::i18n::tr("Your phone can pair and connect to this computer.") : uikit::i18n::tr("Start it so your phone can pair and connect."));
        bridgeSub.verbatim();
        startBridge.setHidden(!ok || up);

        if (!ok) qrNote.setText(uikit::i18n::tr("Pairing is unavailable."));
        else if (!st.qrencode) qrNote.setText(vpn::errorText("qrencode_missing"));
        else if (!qr.ok() && !qr.error.empty()) qrNote.setText(vpn::errorText(qr.error));
        else qrNote.setText(qr.ok() ? "" : uikit::i18n::tr("Generating the pairing code…"));
        qrNote.verbatim();
        qrNote.setHidden(qr.ok());
        qrCanvas.setHidden(!qr.ok());
        // spinner while the status/QR is still being read or generated
        qrSpinner.setHidden(qr.ok() || !(loading || qrLoading || (ok && st.qrencode && qr.error.empty())));
        copy.setDisabled(!ok || st.pairUri.empty());
        std::string net = !st.ip.empty() ? uikit::i18n::tr("Tailscale Private Network") : uikit::i18n::tr("Local Wi-Fi Network");
        std::string ips = st.lanIp;
        if (!st.ip.empty() && st.ip != st.lanIp)
            ips = i18n::message("Local: {lan_ip} • VPN: {vpn_ip}", {{"lan_ip", st.lanIp}, {"vpn_ip", st.ip}});
        qrCaption.setText(ok ? st.host + " (" + ips + ")\n" + net : "");
        qrCaption.verbatim();

        syncing = true;
        inhibit.setOn(st.inhibitSleep);
        syncing = false;
        inhibit.setDisabled(!up);
        pcStream.setTitle(st.pcStream ? uikit::i18n::tr("Stop") : uikit::i18n::tr("Start"));
        pcStream.setDisabled(!up);
        pcSub.setText(st.pcStream ? uikit::i18n::tr("Streaming live screen and audio…") : uikit::i18n::tr("Sends your whole desktop and system sound to the phone over Wi-Fi or VPN"));
        phoneStream.setTitle(st.phoneStream ? uikit::i18n::tr("Close") : uikit::i18n::tr("Open"));
        phoneStream.setDisabled(!up);
        if (!st.phones.empty())
            phoneSub.setText("● " + vpn::phoneLabel(st.phones.front()) + " · " + (st.phoneStream ? uikit::i18n::tr("Viewing in PC window") : uikit::i18n::tr("Ready to view & control")));
        else
            phoneSub.setText(st.phoneStream ? uikit::i18n::tr("Viewing phone screen and audio") : uikit::i18n::tr("Open Pulsar Phone on your device and tap 'Stream to PC'"));
        if (!st.phones.empty()) phoneSub.verbatim();
        sync.setDisabled(!up || busy);
        footer.setText(ok ? i18n::message("VPN IP: {vpn_ip} • Local IP: {lan_ip} • Port: {port}",
                                          {{"vpn_ip", st.ip.empty() ? uikit::i18n::tr("Inactive") : st.ip}, {"lan_ip", st.lanIp}, {"port", std::to_string(st.port)}})
                          : "");
        footer.verbatim();
    }

    void tick() {
        auto w = hostWidget.lock();
        if (!w || !w->host() || busy) return;
        refresh();
    }
};

}  // namespace

Element phonePanel(Context& ctx) {
    if (!std::filesystem::exists(kCli))
        return ui::unavailable(Icon::Network, "Pulsar Phone", "The Pulsar Phone backend (pulsaros-vpn) is not installed.");
    auto m = std::make_shared<PhoneModel>();
    m->app = &ctx.app;
    m->anchor = ctx.anchor;

    auto pair = ui::section("Pair Your Phone",
                            {FormRow(VStack({m->qrCanvas, m->qrSpinner, m->qrNote, m->qrCaption, m->copy}).spacing(10).align(Alignment::Center))},
                            "Open Pulsar Phone on your Android device and scan this code. The link contains your pairing token: don't share it.");
    auto bridge = ui::section("Phone Bridge",
                              {FormRow(HStack({VStack({m->bridgeTitle, m->bridgeSub}).spacing(1), Spacer(), m->startBridge})
                                           .spacing(10)
                                           .align(Alignment::Center)),
                               FormRow("Prevent Sleep While Connected", m->inhibit, uikit::i18n::tr("Keeps this computer awake while your phone is using it"))});
    auto streaming = ui::section("Streaming",
                                 {FormRow(HStack({VStack({Label("Show This Screen on the Phone"), m->pcSub}).spacing(1), Spacer(), m->pcStream}).spacing(10).align(Alignment::Center)),
                                  FormRow(HStack({VStack({Label("View & Control the Phone"), m->phoneSub}).spacing(1), Spacer(), m->phoneStream}).spacing(10).align(Alignment::Center))});
    auto apps = ui::section("Apps", {FormRow("Phone Apps in the Menu", m->sync, uikit::i18n::tr("Adds your phone's apps to this computer's application menu"))});
    auto page = ui::page({pair, bridge, streaming, apps, m->footer}, m);
    m->hostWidget = page.widget();
    m->refresh();
    auto loopFn = std::make_shared<std::function<void()>>();
    *loopFn = [weak = std::weak_ptr<PhoneModel>(m), loopFn, &app = ctx.app] {
        if (auto model = weak.lock()) {
            model->tick();
            app.after(5.0, *loopFn);
        }
    };
    ctx.app.after(5.0, *loopFn);
    ctx.onShown.emplace("phone", [model = m.get()] { model->tick(); });
    return page;
}
