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
//     SETTINGS_ICON_DIR=<dir>          sidebar glyphs from <dir> instead of /usr/share/system-settings/icons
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
#include "search_ui.hpp"
#include "ui.hpp"

using namespace uikit;

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "");
    uikit::l10n::localizeUi();
    uikit::i18n::addDomain("system-settings");  // strings of the Performance, Firewall, Ad Blocker and Pulsar Phone panels
    // `--search "text"` and `--list-index` print results and exit, without a window.
    if (const int rc = sui::runCli(argc, argv); rc >= 0) return rc;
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

    auto search = sui::SearchBox();
    search.padding(Insets(0, 10, 8, 10));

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
        avatarWidget = ui::tile(Icon::PersonCircleFill, theme().colors.orange, 32);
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

    // opaque so the list never shows through the name/search block while scrolling
    auto sidebarHeader = VStack({search, accountRow}).spacing(4).padding(Insets(4, 0, 6, 0)).background(theme().colors.windowBackground);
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
            SidebarItem item(p.id, p.title);
            item.image = ui::panelIcon(p.icon);
            item.withTile(Color::hex(p.tint));
            items.push_back(std::move(item));
        }
        sidebar.setItems(std::move(items));
        sidebar.selection(current);
    };

    std::unique_ptr<sui::Search> searchCtl;
    // Puts the current panel back in the detail pane (after the search results were there).
    auto restoreDetail = [&] {
        auto it = built.find(current);
        if (it != built.end()) split.setDetail(it->second);
    };
    auto show = [&](const std::string& id, bool record) {
        const PanelInfo* info = findPanel(id);
        if (searchCtl && searchCtl->active()) {
            searchCtl->clear();
            restoreDetail();
        }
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
    searchCtl = std::make_unique<sui::Search>(
        search, sui::Search::Hooks{
                    .open = [&](const std::string& panel, const std::string& anchor, bool heading) {
                        restoreDetail();
                        show(panel, true);
                        if (auto it = built.find(panel); it != built.end()) sui::reveal(app, it->second, anchor, heading);
                    },
                    .showPage = [&](const Element& page) { split.setDetail(page); },
                    .restore = restoreDetail});

    window.setToolbar(Toolbar({ToolbarGroup({backButton, forwardButton}), titleLabel, Spacer()}));
    window.setContent(split);
    gx::setWriteErrorHandler([anchor = ui::Anchor(titleLabel)](const gx::Key& key, const gx::WriteResult& result) {
        ui::message(anchor, "Unable to change setting", key.name() + ": " + result.error);
    });
    window.onKey([&](const KeyEvent& e) {
        if (e.alt() && e.key == Key::Left) return goBack(), true;
        if (e.alt() && e.key == Key::Right) return goForward(), true;
        if (e.key == Key::Slash && !e.primary() && !e.alt()) {  // "/" focuses the search unless a text field has the focus
            auto* focused = search->host() ? search->host()->focusedWidget() : nullptr;
            if (!dynamic_cast<TextFieldView*>(focused)) {
                search->ignoreNextSlash = true;
                searchCtl->focus();
                return true;
            }
        }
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
        if (raw == "tailscale" || raw == "vpn" || raw == "pulsar-vpn") return "network";
        if (raw == "pulsar-phone" || raw == "pulsaros-vpn" || raw == "bridge") return "phone";
        if (raw == "ufw" || raw == "pulsar-firewall" || raw == "pulsaros-firewall") return "firewall";
        if (raw == "ad-block" || raw == "hblock" || raw == "pulsaros-hblock") return "adblock";
        if (raw == "performance" || raw == "pulsaros-optimizer") return "optimizer";
        if (raw == "camera" || raw == "location" || raw == "microphone" || raw == "file-history" || raw == "usage") return "privacy";
        if (raw == "sharing" || raw == "online-accounts") return "users";
        return std::string(raw);
    };
    std::string first = prefs.getString("panel", "wifi");
    std::string deepRow;  // --row <id>: bring a setting of that panel into view
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--row") deepRow = argv[i + 1];
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if ((arg == "--panel" || arg == "-p") && i + 1 < argc) {
            arg = argv[++i];
        } else if (arg.rfind("--panel=", 0) == 0) {
            arg = arg.substr(8);
        } else if (arg == "--row") {
            ++i;
            continue;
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
    if (!deepRow.empty()) {
        if (const search::Entry* row = sui::index().find(current, deepRow)) {
            if (auto it = built.find(current); it != built.end()) sui::reveal(app, it->second, row->anchor, row->sectionEn == row->titleEn);
        }
    }

    // Screenshots of the search: SETTINGS_SEARCH_DEMO="brillo" [SETTINGS_SEARCH_OPEN=1 opens the first result].
    if (const char* q = std::getenv("SETTINGS_SEARCH_DEMO")) {
        app.after(0.3, [&, text = std::string(q)] {
            searchCtl->setQuery(text);
            if (std::getenv("SETTINGS_SEARCH_OPEN")) app.after(0.4, [&] { searchCtl->openSelected(); });
        });
    }

    const int code = app.run();
    gx::stop();
    return code;
}
