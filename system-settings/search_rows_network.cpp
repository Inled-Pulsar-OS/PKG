// Search rows of the connectivity panels (panels_network.cpp, panels_printing.cpp, panels_drivers.cpp).
// Strings are English source text (translated at run time); the anchor is the label to scroll to (see search.hpp).
#include "search.hpp"

namespace {
const search::Registrar kRows{
    // Wi-Fi ---------------------------------------------------------------------------------------------------
    PX("wifi", "Join wireless networks and manage the ones you know",
       "wireless, wlan, internet, hotspot, router, connection, network, wi-fi"),
    SX("wifi", "", "Airplane Mode", "Turns off Wi-Fi, Bluetooth and mobile broadband",
       "flight mode, plane, radio, wireless off, offline, aeroplane"),
    SX("wifi", "Known Networks", "Known Networks", "Wi-Fi networks this computer has joined before",
       "saved networks, remembered, joined before, connected networks"),
    SX("wifi", "Other Networks", "Other Networks", "Wi-Fi networks in range", "available networks, scan, nearby, wifi list, signal"),
    SXA("wifi", "Other Networks", "Join a hidden network", "Type the name of a network that does not broadcast it",
        "hidden ssid, other network, join manually, network name, wifi password, wpa, wpa2, wpa3, key, security", "Join a hidden network"),
    SXA("wifi", "Other Networks", "Wi-Fi password", "Enter the password of a protected network",
        "password, wpa, wpa2, wpa3, passphrase, key, security, contrasena", "Other Networks"),
    SX("wifi", "Saved Networks", "Saved Networks", "Networks this computer has joined before. Forgetting one removes its password.",
       "forget network, remove wifi, delete saved password, saved passwords"),
    SXA("wifi", "Known Networks", "Auto-Join", "Join this network automatically when it is in range",
        "auto join, automatic connection, connect automatically, reconnect", "Auto-Join"),
    SXA("wifi", "Known Networks", "Forget Network", "Remove a saved network and its password",
        "forget, remove, delete, unsave, wifi password", "Known Networks"),
    SXA("wifi", "Known Networks", "Network details", "IP address, router, signal strength, security and frequency",
        "ip address, ipv4, ipv6, mac address, router, gateway, signal, frequency, bssid, hardware address, dns",
        "Known Networks"),
    SXA("wifi", "Other Networks", "Enterprise network", "Networks that need a username and certificate (802.1X)",
        "802.1x, eap, certificate, school, work, wpa enterprise, radius", "Other Networks"),

    // Bluetooth -----------------------------------------------------------------------------------------------
    PX("bluetooth", "Pair and manage wireless devices",
       "wireless, headphones, speakers, keyboard, mouse, gamepad, pair, discoverable, airpods"),
    SX("bluetooth", "My Devices", "My Devices", "Paired devices", "paired devices, headphones, speakers, connected, disconnect, battery"),
    SX("bluetooth", "Nearby Devices", "Nearby Devices", "Devices appear here when they are in pairing mode.",
       "pair, pairing mode, discover, scan, new device, connect, add device"),
    SXA("bluetooth", "My Devices", "Forget This Device…", "You'll need to pair it again to use it with this computer.",
        "unpair, remove device, delete pairing, disconnect", "My Devices"),
    SXA("bluetooth", "My Devices", "Discoverable", "Let other Bluetooth devices find this computer",
        "visible, discoverable, name, alias, make visible", "My Devices"),

    // Network -------------------------------------------------------------------------------------------------
    PX("network", "Wired connections, VPN and proxy",
       "ethernet, wired, lan, vpn, proxy, ip, dns, internet, cable, connection"),
    SX("network", "Wired", "Wired", "Ethernet adapters and their connection status",
       "ethernet, cable, lan, rj45, network adapter, link speed, wired connection"),
    SXA("network", "Wired", "IP address and DNS", "IPv4 and IPv6 address, router and hardware address",
        "dns, ip, ipv4, ipv6, mac address, gateway, router, nameserver, dhcp, link speed, details, domain", "Wired"),
    SX("network", "VPN", "VPN", "OpenVPN (.ovpn) and WireGuard (.conf) files can be imported.",
       "vpn, openvpn, wireguard, tunnel, import vpn, private network, remove vpn, connection"),
    SXA("network", "VPN", "Import VPN Configuration…", "Add an OpenVPN or WireGuard file",
        "import, ovpn, wireguard, conf, add vpn", "VPN"),
    SX("network", "Proxy", "Network Proxy", "Off, manual or automatic",
       "proxy, http proxy, socks, pac, wpad, intermediary, proxy server"),
    SX("network", "Manual Proxy", "HTTP Proxy", "", "proxy server, host, port, web proxy"),
    SX("network", "Manual Proxy", "HTTPS Proxy", "", "proxy server, secure proxy, host, port, ssl"),
    SX("network", "Manual Proxy", "FTP Proxy", "", "proxy server, host, port"),
    SX("network", "Manual Proxy", "SOCKS Host", "", "socks5, proxy server, tor, host, port"),
    SX("network", "Manual Proxy", "Ignored Hosts", "", "no proxy, exceptions, bypass, localhost, exclude"),
    SX("network", "Automatic Proxy", "Configuration URL", "", "pac, autoconfig, wpad, proxy script, auto proxy"),

    // Printers & Scanners -------------------------------------------------------------------------------------
    PX("printers", "Print queues managed by CUPS and the documents waiting in them.",
       "print, printer, scanner, cups, paper, ink, queue, jobs"),
    SX("printers", "Printers", "Printers", "Print queues managed by CUPS and the documents waiting in them.",
       "add printer, printer list, cups, network printer, usb printer"),
    SXA("printers", "Printers", "Default Printer", "New jobs go here unless another printer is chosen",
        "make default, preferred printer, default, impresora predeterminada", "Printers"),
    SXA("printers", "Printers", "Accept New Jobs", "A paused printer keeps jobs in the queue",
        "pause, resume, stop printing, hold, paused", "Printers"),
    SXA("printers", "Printers", "Cancel All Jobs", "Queued documents are discarded.",
        "cancel print, clear queue, stuck job, delete jobs, abort", "Printers"),
    SX("printers", "Print Jobs", "Print Jobs", "Jobs appear here while they are queued or printing.",
       "queue, pending, documents, cancel job, printing status, stuck"),

    // Drivers -------------------------------------------------------------------------------------------------
    PX("drivers", "Hardware drivers and firmware", "nvidia, graphics, gpu, firmware, proprietary, missing hardware, install driver"),
    SX("drivers", "This computer", "This computer", "Free drivers and firmware are installed automatically when there is a network connection.",
       "nvidia, amd, graphics card, gpu, proprietary driver, firmware, wifi driver, camera, fingerprint reader, install driver, missing hardware"),
};
}  // namespace
