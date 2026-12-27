#include "panels.hpp"

#include <vector>

#include "kconfig.hpp"

using namespace uikit;

namespace {

// Tile colours of the GNOME Settings sidebar in the Pulsar OS build (pulsar.css, .pulsar-icon-*).
constexpr std::uint32_t kBlue = 0x0088FF;
constexpr std::uint32_t kGreen = 0x79B757;
constexpr std::uint32_t kGray = 0x8C8C8C;
constexpr std::uint32_t kDark = 0x1C1C1E;
constexpr std::uint32_t kRed = 0xED5F5D;

// Sidebar order follows the original macOS System Settings, top to bottom:
// connectivity, notifications/sound/screen time, General and privacy, then
// desktop/hardware and finally input devices and printers.
const PanelInfo kPanels[] = {
    // 0. Connectivity
    {"wifi", "Wi-Fi", "wifi", kBlue, 0, "wireless wlan network internet hotspot airplane", wifiPanel},
    {"bluetooth", "Bluetooth", "bluetooth", kBlue, 0, "devices pair headphones", bluetoothPanel},
    {"network", "Network", "network", kBlue, 0, "ethernet wired vpn proxy ip dns tailscale wireguard openvpn tailnet", networkPanel},
    {"phone", "Pulsar Phone", "phone", kGreen, 0, "phone android pairing qr bridge stream mirror scrcpy apps sync pulsar phone tailscale", phonePanel},

    // 1. Notifications & Sound
    {"notifications", "Notifications", "notifications", kRed, 1, "do not disturb banners lock screen", notificationsPanel},
    {"sound", "Sound", "sound", kRed, 1, "audio volume output input microphone speakers alert", soundPanel},

    // 2. Core System & Hardware
    {"about", "General", "about", kGray, 2, "about system details hardware os version device name", aboutPanel},
    {"appearance", "Appearance", "appearance", kDark, 2, "dark light style accent color wallpaper background fonts", appearancePanel},
    {"accessibility", "Accessibility", "accessibility", kBlue, 2, "a11y contrast large text zoom screen reader cursor sticky keys", accessibilityPanel},
    {"multitasking", "Desktop & Dock", "multitasking", kDark, 2, "workspaces hot corner edge tiling app switching dock", multitaskingPanel},
    {"isle", "Isle", "isle", kDark, 2, "island notch top bar notifications music volume alerts shelf lyrics", islePanel},
    {"circle", "Draw to Search", "circle", kDark, 2, "draw circle search lens ocr text recognition screenshot shake find cursor google", circlePanel},
    {"displays", "Displays", "display", kBlue, 2, "monitor screen resolution refresh rate scale night light brightness orientation", displaysPanel},
    {"power", "Battery", "power", kGreen, 2, "battery energy suspend sleep power mode performance", powerPanel},
    {"optimizer", "Performance", "optimizer", kGreen, 2, "optimizer performance speed ram memory zram swap cpu process priority nice habits governor rocket turbo flush cache", optimizerPanel},
    {"privacy", "Privacy & Security", "privacy", kDark, 2, "screen lock location camera microphone file history trash", privacyPanel},
    {"firewall", "Firewall", "firewall", kGreen, 2, "firewall ufw ports incoming connections network security rules allow deny block listening apps", firewallPanel},
    {"adblock", "Ad Blocker", "adblock", kRed, 2, "ads advertising tracker trackers malware blocklist hblock hosts block domains privacy dns exceptions allowlist", adblockPanel},

    // 3. Input & Devices
    {"keyboard", "Keyboard", "keyboard", kGray, 3, "input sources layout shortcuts repeat compose", keyboardPanel},
    {"mouse", "Mouse & Touchpad", "mouse", kGray, 3, "pointer speed scrolling natural tap click acceleration trackpad", mousePanel},
    {"printers", "Printers & Scanners", "printers", kGray, 3, "print queue cups paper default printer jobs scanners", printersPanel},
    {"drivers", "Drivers", "system", kGray, 3, "drivers hardware firmware nvidia graphics wifi camera fingerprint missing install", driversPanel},

    // 4. Accounts, Search & System Preferences
    {"search", "Sayri", "search", kBlue, 4, "sayri assistant voice model llm gateway", searchPanel},
    {"users", "Users & Groups", "users", kBlue, 4, "account name avatar password login groups", usersPanel},
    {"datetime", "Date & Time", "time", kGray, 4, "clock timezone ntp calendar", dateTimePanel},
    {"region", "Language & Region", "region", kGray, 4, "locale formats language region", regionPanel},
    {"apps", "Default Apps", "applications", kGray, 4, "default applications browser mail removable media autorun", appsPanel},
    {"account", "Inled Account", "online-accounts", kBlue, -1, "inled pulsar account login sync cloud", accountPanel},
    {"autostart", "Login Items", "system", kGray, 4, "autostart startup login apps session", autostartPanel},
};

}  // namespace

std::span<const PanelInfo> panels() {
    static const std::vector<PanelInfo> list = [] {
        std::vector<PanelInfo> out;
        for (const auto& p : kPanels) {
            out.push_back(p);
        }
        return out;
    }();
    return list;
}

const PanelInfo* findPanel(const std::string& id) {
    for (const auto& p : panels()) {
        if (id == p.id) return &p;
    }
    return nullptr;
}
