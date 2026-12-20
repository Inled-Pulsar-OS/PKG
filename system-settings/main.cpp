#include <uikit/app_icons.hpp>
#include <uikit/l10n/l10n.hpp>
// Settings — a System Settings-style control centre for GNOME and KDE Plasma (and other GNU/Linux desktops
// where the services exist) built on uikit.
//
// Everything is live: panels read and write the same GSettings keys and D-Bus services as GNOME Settings
// (NetworkManager, BlueZ, UPower, power-profiles-daemon, Mutter's DisplayConfig, AccountsService,
// systemd's timedated / localed / hostnamed, PipeWire/PulseAudio via pactl), and follow changes made
// elsewhere while open. Under Plasma (XDG_CURRENT_DESKTOP=KDE, or SETTINGS_DESKTOP=kde) the desktop panels
// use KConfig files, KWin, KScreen and PowerDevil instead (kconfig.hpp, panels_kde.cpp).
//
//     system_settings [panel]          e.g. `system_settings wifi`
//     UIKIT_DEMO=<panel>[:<action>] UIKIT_SCREENSHOT=/tmp/s.png system_settings
//       actions: wifi:other, displays:keep, appearance:fonts, keyboard:add, keyboard:shortcut, datetime:zones
//
// Screenshot runs (UIKIT_SCREENSHOT) and SETTINGS_READ_ONLY=1 never change the system.
#include <uikit/uikit.hpp>

#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <vector>

#include "glib_support.hpp"
#include "panels.hpp"
#include "ui.hpp"

using namespace uikit;

static std::string adwaitaSymbolForPanel(std::string_view id) {
    if (id == "wifi") return "network-wireless-symbolic";
    if (id == "bluetooth") return "bluetooth-symbolic";
    if (id == "network") return "network-wired-symbolic";
    if (id == "notifications") return "preferences-system-notifications-symbolic";
    if (id == "sound") return "audio-volume-high-symbolic";
    if (id == "about") return "emblem-system-symbolic";
    if (id == "appearance") return "preferences-desktop-appearance-symbolic";
    if (id == "accessibility") return "preferences-desktop-accessibility-symbolic";
    if (id == "multitasking") return "focus-windows-symbolic";
    if (id == "displays") return "video-display-symbolic";
    if (id == "power") return "battery-symbolic";
    if (id == "privacy") return "preferences-system-privacy-symbolic";
    if (id == "keyboard") return "input-keyboard-symbolic";
    if (id == "mouse") return "input-mouse-symbolic";
    if (id == "printers") return "printer-symbolic";
    if (id == "search") return "system-search-symbolic";
    if (id == "users") return "system-users-symbolic";
    if (id == "datetime") return "preferences-system-time-symbolic";
    if (id == "region") return "preferences-desktop-locale-symbolic";
    if (id == "apps") return "view-app-grid-symbolic";
    if (id == "autostart") return "system-run-symbolic";
    return "";
}

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "");
    uikit::l10n::localizeUi();
    App app("system-settings", UIKIT_DESKTOP_ID);
    auto& prefs = app.settings();
    gx::setReadOnly(std::getenv("UIKIT_SCREENSHOT") || std::getenv("SETTINGS_READ_ONLY"));
    gx::start(app);

    auto& window = app.createWindow({.title = "Settings",
                                     .width = 920,
                                     .height = 680,
                                     .minWidth = 720,
                                     .minHeight = 460,
                                     .autosaveName = "main"});
    window.setTitleVisible(false);  // the toolbar shows the panel title after the navigation buttons

    auto titleLabel = Label("").font(TextStyle::Title3).lineLimit(1);
    auto backButton = Button(Icon::ChevronLeft).style(ButtonStyle::Borderless).tooltip("Back (Alt+←)").disabled();
    auto forwardButton =
        Button(Icon::ChevronRight).style(ButtonStyle::Borderless).tooltip("Forward (Alt+→)").disabled();

    auto search = SearchField("Search").padding(Insets(0, 10, 8, 10));

    std::string displayName = g_get_real_name() ? g_get_real_name() : "";
    if (displayName.empty() || displayName == "Unknown") {
        displayName = g_get_user_name() ? g_get_user_name() : "Usuario";
    }
    if (!displayName.empty() && std::islower(static_cast<unsigned char>(displayName[0]))) {
        displayName[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(displayName[0])));
    }

    std::shared_ptr<ImageData> userFace;
    const char* homeDir = g_get_home_dir();
    if (homeDir) {
        std::string facePath = std::string(homeDir) + "/.face";
        if (std::filesystem::exists(facePath)) {
            userFace = ImageData::load(facePath, 96);
        }
    }

    Element avatarWidget;
    if (userFace) {
        avatarWidget = Canvas([userFace](Painter& p, const Rect& r) {
            const float radius = r.width * 0.5f;
            p.drawImage(r, *userFace, radius);
        }).frame(32, 32);
    } else {
        avatarWidget = ui::tile(Icon::PersonCircle, theme().colors.orange, 32);
    }

    auto accountRow = ui::ClickRow({
        avatarWidget,
        VStack({
            Label(displayName).font(TextStyle::Headline).lineLimit(1),
            Label("Internet Accounts").secondary().font(TextStyle::Caption).lineLimit(1)
        }).spacing(1),
        Spacer(),
        ui::glyph(Icon::ChevronRight, 10, true)
    }).padding(Insets(2, 6, 4, 6));

    auto sidebarHeader = VStack({search, accountRow}).spacing(4);
    auto sidebar = Sidebar(std::vector<SidebarItem>{}).selectionStyle(SidebarSelectionStyle::Accent).header(sidebarHeader);
    auto placeholder = VStack({});
    auto split = SplitView(sidebar, placeholder).sidebarWidth(230).sidebarLimits(190, 320);

    std::map<std::string, Element> built;
    std::vector<std::string> back;
    std::vector<std::string> forward;
    std::string current;
    std::string query;

    Context ctx{app, window, {}, titleLabel, {}, {}};

    auto rebuildSidebar = [&] {
        std::vector<SidebarItem> items;
        const std::string q = ui::lower(query);
        int group = -1;
        for (const auto& p : panels()) {
            if (p.group < 0) continue;
            if (!q.empty() && ui::lower(uikit::uiText(p.title)).find(q) == std::string::npos &&
                std::string(p.keywords).find(q) == std::string::npos)
                continue;
            // Groups are separated by an untitled header (a gap), like System Settings.
            if (q.empty() && group != -1 && p.group != group) items.push_back(SidebarItem::header(""));
            group = p.group;
            auto item = SidebarItem(p.id, p.icon, uikit::uiText(p.title)).withTile(theme().colors.*p.tint);
            const std::string sym = adwaitaSymbolForPanel(p.id);
            if (!sym.empty()) {
                item.image = uikit::adwaitaIconTinted(sym, 32, 0xFFFFFF);
            }
            items.push_back(std::move(item));
        }
        sidebar.setItems(std::move(items));
        sidebar.selection(current);
    };

    auto show = [&](const std::string& id, bool record) {
        const PanelInfo* info = findPanel(id);
        if (!info || id == current) return;
        if (record && !current.empty()) {
            back.push_back(current);
            forward.clear();
        }
        current = id;
        if (id == "account") built.erase("account");
        auto it = built.find(id);
        if (it == built.end()) it = built.emplace(id, info->build(ctx)).first;
        split.setDetail(it->second);
        titleLabel.setText(uikit::uiText(info->title));
        window.setTitle(uikit::uiText(info->title) + " — " + uikit::uiText("Settings"));
        sidebar.selection(id);
        backButton.setDisabled(back.empty());
        forwardButton.setDisabled(forward.empty());
        prefs.set("panel", id);
        auto hooks = ctx.onShown.equal_range(id);
        for (auto h = hooks.first; h != hooks.second; ++h) h->second();
    };
    ctx.show = [&](const std::string& id) { show(id, true); };
    accountRow.onClick([&] { show("account", true); });
    auto goBack = [&] {
        if (back.empty()) return;
        forward.push_back(current);
        std::string id = back.back();
        back.pop_back();
        show(id, false);
    };
    auto goForward = [&] {
        if (forward.empty()) return;
        back.push_back(current);
        std::string id = forward.back();
        forward.pop_back();
        show(id, false);
    };
    backButton.onClick(goBack);
    forwardButton.onClick(goForward);
    sidebar.onSelect([&](const std::string& id) { show(id, true); });
    search.onChange([&](const std::string& q) {
        query = q;
        rebuildSidebar();
    });
    search.onSubmit([&](const std::string&) {
        // Enter opens the first match.
        const std::string q = ui::lower(query);
        for (const auto& p : panels()) {
            if (ui::lower(uikit::uiText(p.title)).find(q) != std::string::npos || std::string(p.keywords).find(q) != std::string::npos) {
                show(p.id, true);
                return;
            }
        }
    });

    window.setToolbar(Toolbar({ToolbarGroup({backButton, forwardButton}), titleLabel, Spacer()}));
    window.setContent(split);
    gx::setWriteErrorHandler([anchor = ui::Anchor(titleLabel)](const gx::Key& key, const gx::WriteResult& result) {
        ui::message(anchor, "Unable to change setting", key.name() + ": " + result.error);
    });
    window.onKey([&](const KeyEvent& e) {
        if (e.alt() && e.key == Key::Left) return goBack(), true;
        if (e.alt() && e.key == Key::Right) return goForward(), true;
        if (e.primary() && e.key == Key::F) {
            if (auto* h = search->host()) h->setFocus(search.node().get(), true);
            return true;
        }
        if (e.primary() && e.key == Key::Q) return app.quit(), true;
        return false;
    });

    rebuildSidebar();
    // Start-up panel: command line (compatible with gnome-control-center panel names), UIKIT_DEMO, then last shown.
    auto mapPanelAlias = [](std::string_view raw) -> std::string {
        if (raw == "display") return "displays";
        if (raw == "background" || raw == "screen" || raw == "color") return "appearance";
        if (raw == "universal-access") return "accessibility";
        if (raw == "info-overview" || raw == "system" || raw == "firmware-security" || raw == "diagnostics") return "about";
        if (raw == "language") return "region";
        if (raw == "applications" || raw == "default-apps") return "apps";
        if (raw == "startup-applications") return "autostart";
        if (raw == "wwan") return "network";
        if (raw == "camera" || raw == "location" || raw == "microphone" || raw == "file-history" || raw == "usage") return "privacy";
        if (raw == "sharing" || raw == "online-accounts") return "users";
        return std::string(raw);
    };
    std::string first = prefs.getString("panel", "wifi");
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if ((arg == "--panel" || arg == "-p") && i + 1 < argc) {
            arg = argv[++i];
        } else if (arg.rfind("--panel=", 0) == 0) {
            arg = arg.substr(8);
        } else if (!arg.empty() && arg[0] == '-') {
            continue;
        }
        std::string mapped = mapPanelAlias(arg);
        if (findPanel(mapped)) {
            first = mapped;
            break;
        }
    }
    if (const char* demo = std::getenv("UIKIT_DEMO")) {
        const std::string d = demo;
        const std::string panel = d.substr(0, d.find(':'));
        if (findPanel(panel)) first = panel;
        if (d.find(':') != std::string::npos) ctx.demo = d.substr(d.find(':') + 1);
    }
    show(findPanel(first) ? first : "wifi", false);

    const int code = app.run();
    gx::stop();
    return code;
}
