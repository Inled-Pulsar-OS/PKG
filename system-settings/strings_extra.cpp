// Texts that panels_*.cpp pass to widgets through tables or helpers the string scanner cannot follow. Listed here with
// tr() so they reach the catalog; the widgets translate them at run time. Not compiled: only scanned (po/i18n.json).
#include <uikit/i18n.hpp>

namespace {
[[maybe_unused]] void extraStrings() {
    using uikit::i18n::tr;
    // Firewall: preset services and wording
    (void)tr("Sayri AI Assistant (API)");
    (void)tr("OpenAI-compatible local server on port 8765");
    (void)tr("Phone pairing and streaming on port 8989");
    (void)tr("GTK HTML5 application streaming on port 8085");
    (void)tr("Network Discovery (mDNS)");
    (void)tr("Local network auto-discovery on port 5353 (UDP)");
    (void)tr("Remote Access (SSH)");
    (void)tr("Secure shell terminal access on port 22");
    (void)tr("File Sharing (Samba)");
    (void)tr("Windows file and printer sharing on port 445");
    (void)tr("Reset Defaults…");
    (void)tr("Shows an interactive prompt to allow or block the application");
    (void)tr("Apply recommended Pulsar OS security defaults");
    (void)tr("Anywhere");
    (void)tr("Firewall");
    (void)tr("The firewall backend (pulsaros-firewall) is not installed.");
    (void)tr("Pulsar Firewall");
    // Performance, Ad Blocker
    (void)tr("Performance");
    (void)tr("The Pulsar OS Optimizer (pulsaros-optimizer) is not installed.");
    (void)tr("Ad Blocker");
    (void)tr("The ad blocker backend (pulsaros-hblock) is not installed.");
    (void)tr("Update now");
    (void)tr("Discard");
    (void)tr("Apply");
    (void)tr("Add a list (URL)");
    // Tailscale, Pulsar Phone
    (void)tr("Tailscale builds a private, encrypted network between your computers and your phone. It also carries Pulsar Phone when you are away from home.");
    (void)tr("Copy Pairing Link");
    (void)tr("Start Phone Bridge");
    (void)tr("Pulsar Phone");
    (void)tr("The Pulsar Phone backend (pulsaros-vpn) is not installed.");
    (void)tr("Open Pulsar Phone on your Android device and scan this code. The link contains your pairing token: don't share it.");
    (void)tr("Keeps this computer awake while your phone is using it");
    (void)tr("Adds your phone's apps to this computer's application menu");
}
}  // namespace
