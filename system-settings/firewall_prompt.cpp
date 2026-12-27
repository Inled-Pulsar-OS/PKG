// "Allow incoming connections?" window of the Pulsar OS firewall. The watcher (pulsaros-firewall) starts it, through
// /usr/bin/pulsar-firewall-prompt, when an application starts listening on a port UFW does not open. The answer is
// recorded and, for "Allow Always", the port opened by `pulsar-firewall decide` (the same code the old GTK prompt used).
//   firewall-prompt --port N --proto tcp|udp [--pid N] [--app NAME] [--binary PATH]
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <string>

#include <uikit/l10n/l10n.hpp>
#include <uikit/uikit.hpp>

#include "firewall_model.hpp"
#include "glib_support.hpp"
#include "privileged.hpp"

using namespace uikit;

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "");
    uikit::l10n::localizeUi();
    i18n::addDomain("system-settings");

    int port = 0, pid = 0;
    std::string proto = "tcp", appName, binary;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string k = argv[i];
        const std::string v = argv[i + 1];
        if (k == "--port") port = std::atoi(v.c_str());
        else if (k == "--proto") proto = v == "udp" ? "udp" : "tcp";
        else if (k == "--pid") pid = std::atoi(v.c_str());
        else if (k == "--app") appName = v;
        else if (k == "--binary") binary = v;
    }
    if (port < 1 || port > 65535) {
        std::fprintf(stderr, "usage: firewall-prompt --port N --proto tcp|udp [--pid N] [--app NAME] [--binary PATH]\n");
        return 2;
    }
    if (appName.empty()) appName = "Network Service";
    const std::string shown = fw::appName(appName);
    std::string protoUp = fw::protoLabel(proto);

    App app("firewall-prompt", "es.pulsaros.FirewallPrompt");
    gx::start(app);
    auto& window = app.createWindow({.title = "Pulsar Firewall", .width = 440, .height = 470, .minWidth = 400, .minHeight = 420});
    auto windowPtr = &window;

    const std::string cli = ss::tool("PULSAROS_FIREWALL_CLI", "/usr/bin/pulsar-firewall");
    auto answer = std::make_shared<std::function<void(const char*)>>();
    Label status = Label("").font(TextStyle::Subheadline).color(LabelColor::Destructive).textAlign(TextAlign::Center);
    status.setHidden(true);
    auto buttons = std::make_shared<std::vector<Button>>();
    *answer = [=](const char* decision) mutable {
        for (auto& b : *buttons) b.setDisabled(true);
        std::vector<std::string> a{cli, "decide", decision, "--port", std::to_string(port), "--proto", proto};
        if (!appName.empty() && appName != "Network Service") { a.push_back("--app"); a.push_back(appName); }
        if (!binary.empty()) { a.push_back("--binary"); a.push_back(binary); }
        gx::run(a, [=](const gx::ProcessResult& r) mutable {
            const auto res = fw::parseResult(r.out);
            if (res.ok) {
                windowPtr->close();
                return;
            }
            std::string msg = res.message.empty() ? r.err : res.message;
            if (r.status == 126 || msg.find("Not authorized") != std::string::npos || msg.find("dismissed") != std::string::npos)
                msg = i18n::tr("Authentication is required to change the firewall.");
            status.setText(msg.empty() ? i18n::tr("The firewall helper did not answer.") : msg);
            status.verbatim();
            status.setHidden(false);
            for (auto& b : *buttons) b.setDisabled(false);
        });
    };

    auto allow = Button("Allow Always").style(ButtonStyle::Prominent);
    allow.onClick([answer] { (*answer)("allow"); });
    auto block = Button("Block");
    block.onClick([answer] { (*answer)("block"); });
    auto temp = Button("Only This Session").style(ButtonStyle::Borderless);
    temp.onClick([answer] { (*answer)("temporary"); });
    *buttons = {allow, block, temp};

    auto detail = [](const std::string& k, const std::string& v) {
        return HStack({Label(k).secondary().width(110), Label(v).verbatim().lineLimit(2)}).spacing(8);
    };
    std::vector<Element> details{detail(i18n::tr("Application"), shown), detail(i18n::tr("Port"), std::to_string(port) + " / " + protoUp)};
    if (!binary.empty()) details.push_back(detail(i18n::tr("Executable"), binary));
    if (pid) details.push_back(detail(i18n::tr("Process ID"), std::to_string(pid)));

    auto content = VStack({Label("Allow incoming connections?").font(TextStyle::Title2).textAlign(TextAlign::Center),
                           Label(i18n::message("{app} is attempting to accept incoming connections on port {port} ({proto}).",
                                               {{"app", shown}, {"port", std::to_string(port)}, {"proto", protoUp}}))
                               .verbatim().textAlign(TextAlign::Center),
                           Label("If you block this port, devices on your network will not be able to connect to this app.")
                               .secondary().font(TextStyle::Subheadline).textAlign(TextAlign::Center),
                           VStack(details).spacing(6), status, HStack({Spacer(), block, allow, Spacer()}).spacing(10), temp})
                       .spacing(14)
                       .align(Alignment::Center)
                       .padding(Insets(24));
    window.setContent(content);
    const int code = app.run();
    gx::stop();
    return code;
}
