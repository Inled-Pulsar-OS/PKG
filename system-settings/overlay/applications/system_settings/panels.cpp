#include "panels.hpp"

#include <vector>

#include "kconfig.hpp"

using namespace mayo;

namespace {

using TC = ThemeColors;

// Sidebar order follows the original macOS System Settings, top to bottom:
// connectivity, notifications/sound/screen time, General and privacy, then
// desktop/hardware and finally input devices and printers.
const PanelInfo kPanels[] = {
    // 0. Connectivity
    {"wifi", "Wi-Fi", Icon::Wifi, &TC::blue, 0, "wireless wlan network internet hotspot airplane", wifiPanel},
    {"bluetooth", "Bluetooth", Icon::Bluetooth, &TC::blue, 0, "devices pair headphones", bluetoothPanel},
    {"network", "Network", Icon::Network, &TC::blue, 0, "ethernet wired vpn proxy ip dns", networkPanel},

    // 1. Notifications & Sound
    {"notifications", "Notifications", Icon::Bell, &TC::red, 1, "do not disturb banners lock screen", notificationsPanel},
    {"sound", "Sound", Icon::Speaker, &TC::red, 1, "audio volume output input microphone speakers alert", soundPanel},

    // 2. Core System & Hardware
    {"about", "General", Icon::Gear, &TC::gray, 2, "about system details hardware os version device name", aboutPanel},
    {"appearance", "Appearance", Icon::Paintbrush, &TC::indigo, 2, "dark light style accent color wallpaper background fonts", appearancePanel},
    {"accessibility", "Accessibility", Icon::Accessibility, &TC::blue, 2, "a11y contrast large text zoom screen reader cursor sticky keys", accessibilityPanel},
    {"multitasking", "Desktop & Dock", Icon::Windows, &TC::indigo, 2, "workspaces hot corner edge tiling app switching dock", multitaskingPanel},
    {"displays", "Displays", Icon::Display, &TC::blue, 2, "monitor screen resolution refresh rate scale night light brightness orientation", displaysPanel},
    {"power", "Battery", Icon::Battery, &TC::green, 2, "battery energy suspend sleep power mode performance", powerPanel},
    {"privacy", "Privacy & Security", Icon::Hand, &TC::blue, 2, "screen lock location camera microphone file history trash", privacyPanel},

    // 3. Input & Devices
    {"keyboard", "Keyboard", Icon::Keyboard, &TC::gray, 3, "input sources layout shortcuts repeat compose", keyboardPanel},
    {"mouse", "Mouse & Touchpad", Icon::Mouse, &TC::gray, 3, "pointer speed scrolling natural tap click acceleration trackpad", mousePanel},
    {"printers", "Printers & Scanners", Icon::Printer, &TC::gray, 3, "print queue cups paper default printer jobs scanners", printersPanel},

    // 4. Accounts, Search & System Preferences
    {"search", "Siri & Spotlight", Icon::Magnifier, &TC::purple, 4, "search providers locations spotlight siri", searchPanel},
    {"users", "Users & Groups", Icon::PersonCircle, &TC::orange, 4, "account name avatar password login groups", usersPanel},
    {"datetime", "Date & Time", Icon::Clock, &TC::blue, 4, "clock timezone ntp calendar", dateTimePanel},
    {"region", "Language & Region", Icon::Globe, &TC::blue, 4, "locale formats language region", regionPanel},
    {"apps", "Default Apps", Icon::Grid, &TC::purple, 4, "default applications browser mail removable media autorun", appsPanel},
    {"account", "Cuenta de Inled", Icon::PersonCircle, &TC::orange, -1, "apple id inled pulsar account login sync cloud", accountPanel},
    {"autostart", "Login Items", Icon::Play, &TC::green, 4, "autostart startup login apps session", autostartPanel},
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
