// The Settings panels. Each builder returns the panel's content; it is built the first time the panel is
// shown and then kept, so its live bindings keep it current while hidden.
#pragma once

#include <uikit/uikit.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

struct Context {
    uikit::App& app;
    uikit::Window& window;
    /// Opens another panel by id.
    std::function<void(const std::string& id)> show;
    /// Anchor for popovers that report background failures (the toolbar title).
    uikit::Element anchor;
    /// Run every time the panel with this id is shown (Wi-Fi scans, Bluetooth discovery).
    std::multimap<std::string, std::function<void()>> onShown;
    /// Screenshot runs: UIKIT_DEMO=<panel>:<action> opens a popover of that panel ("zones", "add", ...).
    std::string demo;
};

using PanelBuilder = uikit::Element (*)(Context&);

struct PanelInfo {
    const char* id;
    const char* title;
    const char* icon;     ///< glyph file in the icons directory (icons/<icon>.png): the GNOME Settings artwork
    std::uint32_t tint;   ///< 0xRRGGBB of the sidebar tile behind the glyph
    int group;             ///< sidebar group (a gap separates groups)
    const char* keywords;  ///< extra search terms, lower case
    PanelBuilder build;
};

std::span<const PanelInfo> panels();
const PanelInfo* findPanel(const std::string& id);

// Connectivity
uikit::Element wifiPanel(Context& ctx);
uikit::Element networkPanel(Context& ctx);
uikit::Element bluetoothPanel(Context& ctx);
uikit::Element printersPanel(Context& ctx);
uikit::Element driversPanel(Context& ctx);
// Devices
uikit::Element displaysPanel(Context& ctx);
uikit::Element soundPanel(Context& ctx);
uikit::Element powerPanel(Context& ctx);
uikit::Element optimizerPanel(Context& ctx);
uikit::Element adblockPanel(Context& ctx);
uikit::Element firewallPanel(Context& ctx);
uikit::Element phonePanel(Context& ctx);
/// Tailscale card and tailnet devices (Network panel); `keepAlive` receives the model the page must own.
uikit::Element tailscaleSections(Context& ctx, std::shared_ptr<void>* keepAlive);
// Desktop
uikit::Element appearancePanel(Context& ctx);
uikit::Element multitaskingPanel(Context& ctx);
uikit::Element islePanel(Context& ctx);
uikit::Element circlePanel(Context& ctx);
uikit::Element notificationsPanel(Context& ctx);
uikit::Element searchPanel(Context& ctx);
uikit::Element appsPanel(Context& ctx);
uikit::Element locationsPanel(Context& ctx);
uikit::Element autostartPanel(Context& ctx);
// Input
uikit::Element mousePanel(Context& ctx);
uikit::Element keyboardPanel(Context& ctx);
uikit::Element accessibilityPanel(Context& ctx);
// Privacy
uikit::Element privacyPanel(Context& ctx);
uikit::Element wellbeingPanel(Context& ctx);
// System
uikit::Element regionPanel(Context& ctx);
uikit::Element dateTimePanel(Context& ctx);
uikit::Element usersPanel(Context& ctx);
uikit::Element aboutPanel(Context& ctx);
uikit::Element accountPanel(Context& ctx);

// KDE Plasma versions of the panels (and sections) that are GNOME-specific; the GNOME builders call these when
// desk::kde() is true. Everything else (NetworkManager, BlueZ, UPower, PipeWire, systemd, AccountsService)
// is shared.
namespace kde {
uikit::Element appearancePanel(Context& ctx);
uikit::Element multitaskingPanel(Context& ctx);
uikit::Element notificationsPanel(Context& ctx);
uikit::Element searchPanel(Context& ctx);
uikit::Element mousePanel(Context& ctx);
uikit::Element keyboardPanel(Context& ctx);
uikit::Element accessibilityPanel(Context& ctx);
uikit::Element privacyPanel(Context& ctx);
uikit::Element removableMediaSection();
/// Screen, suspend and button settings (PowerDevil).
std::vector<uikit::Element> powerSections();
/// Night Light (KWin's [NightColor]).
uikit::Element nightLightSection();
uikit::Element proxySection();
uikit::Element soundsSection();
/// "6.2.4", empty when Plasma isn't installed.
std::string plasmaVersion();
/// Window decorations ([org.kde.kdecoration2]): plugin, border size and the two titlebar button strings.
uikit::Element decorationsPanel(Context& ctx);
/// Desktop effects and KWin scripts (`[Plugins]`), grouped by effect category.
uikit::Element effectsPanel(Context& ctx);
}  // namespace kde
