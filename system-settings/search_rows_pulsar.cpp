// Search rows of the panels that replaced the stand-alone Pulsar OS apps: Performance (optimizer), Firewall, Ad Blocker,
// Pulsar Phone and the Tailscale card of Network. English source text; anchors are literals of panels_*.cpp.
#include "search.hpp"

namespace {
const search::Registrar kRows{
    // Performance ---------------------------------------------------------------------------------------------
    PX("optimizer", "Keep the desktop responsive: memory, CPU, zRAM and process priorities",
       "optimizer, performance, speed, slow, lag, ram, memory, zram, swap, cpu, governor, habits, turbo, nice, priority"),
    SXA("optimizer", "Adaptive Governor & Habit Engine", "Adaptive Governor",
        "Zero-lag desktop protection, zRAM compaction, and continuous workflow learning",
        "optimizer service, turn on, turn off, enable, disable, pulsaros optimizer, governor, daemon, boost",
        "Adaptive Governor & Habit Engine"),
    SX("optimizer", "System Resources & Pressure", "System Resources & Pressure", "Live CPU, memory and zRAM usage",
       "cpu usage, ram usage, memory usage, zram compression, swap, pressure, load, task manager, activity monitor, vm.swappiness, dirty ratio"),
    SX("optimizer", "", "Free Up Memory", "Drops the page cache and compacts memory right now",
       "flush memory, clear cache, drop caches, compact memory, free ram, clean memory, purge"),
    SX("optimizer", "Learned Usage (informational)", "Learned Usage (informational)", "Apps the optimizer has learned you focus on",
       "habits, learned profiles, focus time, usage statistics, erase habits, reset learning, delete database"),
    SXA("optimizer", "All Running Processes & Priority Control", "Process priority", "Raise or lower how much CPU each running app gets",
        "nice, renice, turbo, high, low, priority, cpu share, pin app, boost app, slow app, kill lag, background process",
        "All Running Processes & Priority Control"),

    // Firewall ------------------------------------------------------------------------------------------------
    PX("firewall", "Block unwanted incoming connections and choose which apps may listen",
       "firewall, ufw, ports, incoming, connections, security, network, block, allow, deny, iptables, nftables"),
    SXA("firewall", "", "Ask before apps open a port", "Shows an interactive prompt to allow or block the application",
        "notify, prompt, ask, new app, listening, popup, alert, watcher, allow incoming connections",
        "Notify when an app listens on a closed port"),
    SXA("firewall", "", "Reset firewall to recommended defaults",
        "Apply recommended Pulsar OS security defaults", "reset, defaults, recommended, restore, fix firewall, deny incoming", "Recommended Settings"),
    SX("firewall", "Pulsar & System Services", "Pulsar & System Services",
       "Quick toggle for official Pulsar OS features and desktop integration",
       "ssh, samba, windows file sharing, mdns, avahi, sayri, bridge, broadway, open port, remote access, file sharing"),
    SX("firewall", "Active Applications", "Active Applications", "Applications currently listening on network ports on this computer",
       "listening, open ports, apps, servers, sockets, who is listening, netstat, ss, block app"),
    SX("firewall", "Rules", "Rules", "Custom open ports and inbound firewall rules",
       "add rule, delete rule, open port, close port, allow port, deny port, reject, tcp, udp, custom port, port forwarding"),

    // Ad Blocker ----------------------------------------------------------------------------------------------
    PX("adblock", "Block ads, trackers and malware domains for every app",
       "adblock, ad blocker, ads, advertising, trackers, tracking, malware, hblock, hosts, blocklist, privacy, popups"),
    SX("adblock", "", "Protection", "Turn the ad blocker on or off and update the lists",
       "hblock, hosts file, enable, disable, update lists, refresh, domains blocked, block ads, switch"),
    SX("adblock", "Blocklists", "Blocklists", "Your own lists, added by address",
       "add list, custom blocklist, url, easylist, adaway, ublock, remove list, hosts list, filter list"),
    SXA("adblock", "Blocklists", "Default lists", "The lists Pulsar OS ships with", "default lists, builtin, easylist, adguard, stevenblack, enable list, disable list", "Blocklists"),
    SX("adblock", "Exceptions", "Exceptions", "Domains you always allow or always block",
       "allow, deny, whitelist, blacklist, exception, unblock, block site, allow site, domain rules, false positive, site broken"),
    SX("adblock", "Check a domain", "Check a domain", "See whether a site is blocked and by which list",
       "is blocked, test domain, lookup, why blocked, which list, site not loading, whitelist check"),

    // Pulsar Phone --------------------------------------------------------------------------------------------
    PX("phone", "Pair your Android phone and share screen, apps and files with this computer",
       "phone, android, pair, pairing, qr, bridge, scrcpy, mirror, droidtux, tailscale, kde connect"),
    SX("phone", "Pair Your Phone", "Pair Your Phone", "Scan a code with the Pulsar Phone app",
       "qr code, pairing link, token, connect phone, pair android, scan, copy link"),
    SX("phone", "Phone Bridge", "Phone Bridge", "The service your phone talks to", "bridge daemon, start bridge, stopped, running, service, port 8989"),
    SXA("phone", "Phone Bridge", "Prevent sleep while connected", "Keeps this computer awake while your phone is using it",
        "inhibit sleep, keep awake, caffeine, suspend, stay on", "Prevent Sleep While Connected"),
    SXA("phone", "Streaming", "Show this screen on the phone", "Sends your whole desktop and system sound to the phone",
        "cast screen, stream pc to phone, mirror pc, screen share, desktop to phone", "Show This Screen on the Phone"),
    SXA("phone", "Streaming", "View and control the phone", "Open the phone's screen in a window on this computer",
        "scrcpy, mirror phone, phone screen, remote control phone, stream to pc, android on pc", "View & Control the Phone"),
    SXA("phone", "Apps", "Sync phone apps", "Adds your phone's apps to this computer's application menu",
        "phone apps, android apps, app menu, launcher, sync apps", "Phone Apps in the Menu"),

    // Tailscale (Network) -------------------------------------------------------------------------------------
    SX("network", "Tailscale", "Tailscale", "Private encrypted network between your computers and phone",
       "tailscale, tailnet, wireguard, mesh vpn, connect, disconnect, log in, remote access, private network, magic dns, vpn ip"),
    SX("network", "Tailnet Devices", "Tailnet Devices", "SSH or remote desktop to your other computers",
       "ssh, remote desktop, tailnet peers, other computers, remote control, terminal, vnc"),
};
}  // namespace
