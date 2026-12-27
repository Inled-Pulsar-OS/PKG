// Tailscale and Pulsar Phone: what `pulsar-vpn status|qr|connect|...` answer (JSON) and the wording around the states.
// No UI, no I/O.
#pragma once

#include <string>
#include <vector>

namespace vpn {

struct Peer {
    std::string hostname, os, ip;
    bool online = false;
};

struct Phone {
    std::string name, ip;
    int width = 0, height = 0;
};

enum class TsState { NotInstalled, Connected, NeedsLogin, Disconnected, Error };

struct Status {
    bool valid = false;
    bool installed = false;
    bool running = false;
    std::string backendState, ip, hostname, magicDns, authUrl, error;
    std::vector<Peer> peers;
    std::string host, lanIp, pairUri;
    int port = 0;
    bool qrencode = false;
    bool bridgeUp = false, pcStream = false, phoneStream = false, inhibitSleep = false;
    std::vector<Phone> phones;
    [[nodiscard]] TsState state() const;
};
Status parseStatus(const std::string& json);

/// Rows of "0"/"1" modules of the pairing QR; empty on failure (`error` then holds the CLI's code).
struct Qr {
    std::vector<std::string> rows;
    std::string error;
    [[nodiscard]] bool ok() const { return !rows.empty(); }
};
Qr parseQr(const std::string& json);

struct Reply {
    bool ok = false;
    std::string error, detail, authUrl, viewUrl, reason, message;
    bool allowed = false;
    int count = 0;
};
Reply parseReply(const std::string& json);

/// "100.64.0.2 · Linux · Online"
std::string peerSubtitle(const Peer& p);
/// Human wording of a CLI error code ("bridge_down", "no_terminal"...), translated.
std::string errorText(const std::string& code, const std::string& detail = {});
/// "Test Phone (192.0.2.9) · 720×1600"
std::string phoneLabel(const Phone& p);

}  // namespace vpn
