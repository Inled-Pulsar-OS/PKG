// Privacy & Security > Firewall: UFW behind the polkit helper (pulsaros-firewall). The panel only shows what the
// backend's command line (`pulsar-firewall`, JSON) reports and sends it the changes; the "Allow incoming
// connections?" prompt of the watcher is a small separate window (firewall_prompt.cpp).
#include <algorithm>
#include <filesystem>

#include "firewall_model.hpp"
#include "glib_support.hpp"
#include "panels.hpp"
#include "privileged.hpp"
#include "ui.hpp"

using namespace uikit;

namespace {

const std::string kCli = ss::tool("PULSAROS_FIREWALL_CLI", "/usr/bin/pulsar-firewall");

struct PresetView {
    std::string title;
    std::string subtitle;
    Icon icon;
    std::uint32_t color;
};

PresetView presetView(const std::string& id) {
    using uikit::i18n::tr;
    if (id == "sayri") return {tr("Sayri AI Assistant (API)"), tr("OpenAI-compatible local server on port 8765"), Icon::Sparkles, 0x0088FF};
    if (id == "bridge") return {tr("Pulsar Phone & Bridge"), tr("Phone pairing and streaming on port 8989"), Icon::Network, 0x34C759};
    if (id == "broadway") return {tr("Pulsar Broadway Remote Apps"), tr("GTK HTML5 application streaming on port 8085"), Icon::Display, 0x8C8C8C};
    if (id == "mdns") return {tr("Network Discovery (mDNS)"), tr("Local network auto-discovery on port 5353 (UDP)"), Icon::Globe, 0x5856D6};
    if (id == "ssh") return {tr("Remote Access (SSH)"), tr("Secure shell terminal access on port 22"), Icon::Terminal, 0x1C1C1E};
    return {tr("File Sharing (Samba)"), tr("Windows file and printer sharing on port 445"), Icon::Folder, 0xFF9500};
}

struct Model {
    App* app = nullptr;
    Element anchor;
    fw::Status status;
    std::vector<fw::Socket> sockets;
    bool busy = false;
    bool loading = false;
    bool loaded = false;
    std::weak_ptr<Widget> pageWidget;
    bool syncing = false;

    Toggle enabled{"", false};
    Label enabledTitle{"Firewall is Disabled"};
    Label enabledSub{""};
    Toggle notify{"", true};
    Button reset{uikit::i18n::tr("Reset Defaults…")};
    ui::DynamicSection presetsSection{uikit::i18n::tr("Pulsar & System Services"), "",
                                      uikit::i18n::tr("Quick toggle for official Pulsar OS features and desktop integration")};
    ui::DynamicSection live{uikit::i18n::tr("Active Applications"), uikit::i18n::tr("No external listening applications detected"),
                            uikit::i18n::tr("Applications currently listening on network ports on this computer")};
    ui::DynamicSection rules{uikit::i18n::tr("Rules"), uikit::i18n::tr("No custom rules configured"),
                             uikit::i18n::tr("Custom open ports and inbound firewall rules")};
    Button addRule{Icon::Plus, ""};

    Model() {
        enabledTitle.font(TextStyle::Body);
        enabledSub.font(TextStyle::Subheadline).secondary();
        enabled.onChange([this](bool on) {
            if (!syncing) act({on ? "enable" : "disable"}, uikit::i18n::tr("Couldn't change the firewall"), [this, on] {});
        });
        notify.onChange([this](bool on) {
            if (syncing) return;
            gx::run({kCli, "set-pref", "notify_on_new_ports", on ? "true" : "false"}, [this](const gx::ProcessResult& r) {
                if (!r.ok()) ui::message(anchor, uikit::i18n::tr("Couldn't save the preference"), ui::trim(r.err));
            });
        });
        reset.onClick([this] {
            ui::confirm(ui::Anchor(reset), uikit::i18n::tr("Apply the recommended defaults?"),
                        uikit::i18n::tr("Incoming connections are blocked, outgoing ones allowed, and the ports Pulsar OS services use are opened."),
                        uikit::i18n::tr("Reset Defaults"), [this] { act({"init-defaults"}, uikit::i18n::tr("Couldn't apply the defaults"), [] {}); }, false);
        });
        addRule.style(ButtonStyle::Borderless).tooltip("Add Rule");
        addRule.onClick([this] { showAddRule(); });
        presetsSection.setHidden(false);
        live.setAccessory(Element());
        rules.setAccessory(addRule);
    }

    void refresh() {
        if (loading) return;
        loading = true;
        gx::run({kCli, "status"}, [this](const gx::ProcessResult& r) {
            status = fw::parseStatus(r.out);
            if (!status.valid && !r.err.empty()) status.valid = false;
            if (!status.valid || !status.installed) {
                loading = false;
                loaded = true;
                rebuild();
                return;
            }
            gx::run({kCli, "sockets"}, [this](const gx::ProcessResult& s) {
                sockets = fw::parseSockets(s.out);
                gx::run({kCli, "prefs"}, [this](const gx::ProcessResult& p) {
                    syncing = true;
                    notify.setOn(fw::parsePrefs(p.out).notify);
                    syncing = false;
                    loading = false;
                    loaded = true;
                    rebuild();
                }, false);
            }, false);
        }, false);
    }

    /// Runs a privileged helper action through the CLI; `done` runs after a success, then everything is read again.
    void act(std::vector<std::string> args, const std::string& errorTitle, std::function<void()> done) {
        if (busy) return;
        busy = true;
        std::vector<std::string> argv{kCli, "act"};
        for (auto& a : args) argv.push_back(a);
        gx::run(argv, [this, errorTitle, done](const gx::ProcessResult& r) {
            busy = false;
            const auto res = fw::parseResult(r.out);
            if (!res.ok) {
                std::string msg = ui::trim(res.message.empty() ? r.err : res.message);
                if (r.status == 126 || r.status == 127 || msg.find("Not authorized") != std::string::npos || msg.find("dismissed") != std::string::npos)
                    msg = uikit::i18n::tr("Authentication is required to change the firewall.");
                ui::message(anchor, errorTitle, msg.empty() ? uikit::i18n::tr("The helper did not answer.") : msg);
            } else {
                done();
            }
            refresh();
        });
    }

    void setPort(int port, const std::string& proto, const std::string& comment, bool allow) {
        if (allow)
            act({"allow", std::to_string(port), proto, comment}, uikit::i18n::tr("Couldn't open the port"), [] {});
        else
            act({"delete", std::to_string(port), proto}, uikit::i18n::tr("Couldn't close the port"), [] {});
    }

    void rebuild() {
        syncing = true;
        enabled.setOn(status.active);
        syncing = false;
        if (!status.installed || !status.valid) {
            enabledTitle.setText(status.valid ? uikit::i18n::tr("UFW is not installed") : uikit::i18n::tr("The firewall could not be read"));
            enabledSub.setText(status.valid ? uikit::i18n::tr("Install the ufw package to use the firewall.") : uikit::i18n::tr("The firewall helper did not answer."));
            enabled.setDisabled(true);
            reset.setDisabled(true);
            presetsSection.setRows({});
            live.setRows({});
            rules.setRows({});
            return;
        }
        enabled.setDisabled(false);
        reset.setDisabled(false);
        enabledTitle.setText(status.active ? uikit::i18n::tr("Firewall is Active") : uikit::i18n::tr("Firewall is Disabled"));
        enabledSub.setText(status.active ? uikit::i18n::tr("Incoming traffic blocked, outgoing allowed") : uikit::i18n::tr("All network traffic is permitted"));

        std::vector<Element> rows;
        for (const auto& p : fw::presets()) {
            const auto v = presetView(p.id);
            const int port = p.port;
            const std::string proto = p.proto, comment = p.comment;
            auto t = Toggle("", fw::isAllowed(status, port, proto)).onChange([this, port, proto, comment](bool on) {
                if (!syncing) setPort(port, proto, comment, on);
            });
            rows.push_back(FormRow(HStack({ui::tile(v.icon, Color::hex(v.color), 26),
                                           VStack({Label(v.title), Label(v.subtitle).font(TextStyle::Subheadline).secondary()}).spacing(1), Spacer(), t})
                                       .spacing(10)
                                       .align(Alignment::Center)));
        }
        presetsSection.setRows(rows);

        std::vector<Element> liveRows;
        for (const auto& s : sockets) {
            const int port = s.port;
            const std::string proto = s.proto, name = fw::appName(s.app);
            auto t = Toggle("", s.allowed).onChange([this, port, proto, name](bool on) {
                if (!syncing) setPort(port, proto, name, on);
            });
            liveRows.push_back(FormRow(HStack({ui::appTile(name, 26),
                                               VStack({Label(name).verbatim().lineLimit(1),
                                                       Label(i18n::message("Port: {port}/{proto} • {address}", {{"port", std::to_string(port)}, {"proto", fw::protoLabel(proto)}, {"address", s.address}}))
                                                           .verbatim().font(TextStyle::Subheadline).secondary().lineLimit(1)})
                                                   .spacing(1),
                                               Spacer(), t})
                                           .spacing(10)
                                           .align(Alignment::Center)));
        }
        live.setRows(liveRows);

        std::vector<Element> ruleRows;
        for (const auto& r : status.rules) {
            if (r.port <= 0) continue;
            auto del = Button(Icon::Trash).style(ButtonStyle::Borderless).tooltip("Delete Rule");
            del.onClick([this, port = r.port, proto = r.proto] { act({"delete", std::to_string(port), proto}, uikit::i18n::tr("Couldn't delete the rule"), [] {}); });
            std::string title = i18n::message("Port {port} ({proto})", {{"port", std::to_string(r.port)}, {"proto", fw::protoLabel(r.proto)}});
            if (!r.comment.empty()) title += " • " + r.comment;
            ruleRows.push_back(FormRow(HStack({VStack({Label(title).verbatim().lineLimit(1),
                                                       Label(i18n::message("Action: {action} • Source: {source}", {{"action", fw::actionLabel(r.action)}, {"source", r.from == "Anywhere" ? uikit::i18n::tr("Anywhere") : r.from}}))
                                                           .verbatim().font(TextStyle::Subheadline).secondary().lineLimit(1)})
                                                   .spacing(1),
                                               Spacer(), del})
                                           .spacing(10)
                                           .align(Alignment::Center)));
        }
        rules.setRows(ruleRows);
    }

    void showAddRule() {
        auto port = TextField("Port (1-65535)").width(200);
        auto action = Picker({uikit::i18n::tr("Allow"), uikit::i18n::tr("Deny"), uikit::i18n::tr("Reject")}, 0).width(200);
        auto proto = Picker({"TCP", "UDP", uikit::i18n::tr("TCP/UDP (Any)")}, 0).width(200);
        auto comment = TextField("Description / App Name").width(200);
        auto error = Label("").font(TextStyle::Subheadline).color(LabelColor::Destructive);
        error.setHidden(true);
        auto weak = std::make_shared<std::weak_ptr<PopoverView>>();
        auto cancel = Button("Cancel").onClick([weak] {
            if (auto p = weak->lock()) p->dismiss();
        });
        auto save = Button("Save").style(ButtonStyle::Prominent);
        save.onClick([this, weak, port, action, proto, comment, error]() mutable {
            const int p = fw::parsePort(port.value());
            if (!p) {
                error.setText(uikit::i18n::tr("Enter a port between 1 and 65535."));
                error.setHidden(false);
                return;
            }
            static const char* kActions[] = {"allow", "deny", "reject"};
            static const char* kProtos[] = {"tcp", "udp", "any"};
            if (auto pop = weak->lock()) pop->dismiss();
            auto args = fw::ruleArgs(kActions[std::clamp(action.selectedIndex(), 0, 2)], p, kProtos[std::clamp(proto.selectedIndex(), 0, 2)], ui::trim(comment.value()));
            act(args, uikit::i18n::tr("Couldn't add the rule"), [] {});
        });
        auto form = VStack({Label("Add Rule").font(TextStyle::Headline),
                            HStack({Label("Port").secondary().width(90), port}).align(Alignment::Center),
                            HStack({Label("Action").secondary().width(90), action}).align(Alignment::Center),
                            HStack({Label("Protocol").secondary().width(90), proto}).align(Alignment::Center),
                            HStack({Label("Description").secondary().width(90), comment}).align(Alignment::Center), error,
                            HStack({Spacer(), cancel, save}).spacing(8)})
                        .spacing(10)
                        .width(330);
        auto pop = Popover(form);
        *weak = pop.node();
        pop.show(addRule);
    }

    void tick() {
        auto w = pageWidget.lock();
        if (!w || !w->host() || busy) return;
        refresh();
    }
};

}  // namespace

Element firewallPanel(Context& ctx) {
    if (!std::filesystem::exists(kCli))
        return ui::unavailable(Icon::Shield, "Firewall", "The firewall backend (pulsaros-firewall) is not installed.");
    auto m = std::make_shared<Model>();
    m->app = &ctx.app;
    m->anchor = ctx.anchor;

    auto status = ui::section("", {FormRow(HStack({ui::tile(Icon::Shield, theme().colors.green, 30),
                                                   VStack({m->enabledTitle, m->enabledSub}).spacing(1), Spacer(), m->enabled})
                                               .spacing(10)
                                               .align(Alignment::Center)),
                                   FormRow("Notify when an app listens on a closed port", m->notify,
                                           uikit::i18n::tr("Shows an interactive prompt to allow or block the application")),
                                   FormRow("Recommended Settings", m->reset, uikit::i18n::tr("Apply recommended Pulsar OS security defaults"))});
    auto page = ui::page({status, m->presetsSection.element(), m->live.element(), m->rules.element()}, m);
    m->pageWidget = page.widget();
    m->refresh();
    auto loopFn = std::make_shared<std::function<void()>>();
    *loopFn = [weak = std::weak_ptr<Model>(m), loopFn, &app = ctx.app] {
        if (auto model = weak.lock()) {
            model->tick();
            app.after(15.0, *loopFn);
        }
    };
    ctx.app.after(15.0, *loopFn);
    ctx.onShown.emplace("firewall", [model = m.get()] { model->tick(); });
    if (ctx.demo == "addrule") ctx.app.after(1.2, [model = m.get()] { model->showAddRule(); });
    return page;
}
