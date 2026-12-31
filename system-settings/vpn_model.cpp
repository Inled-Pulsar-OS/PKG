#include "vpn_model.hpp"

#include <cctype>

#include <uikit/i18n.hpp>

#include "json_c.hpp"

namespace vpn {

using uikit::json::Value;
using uikit::i18n::tr;

TsState Status::state() const {
    if (!installed) return TsState::NotInstalled;
    if (running && !ip.empty()) return TsState::Connected;
    if (backendState == "NeedsLogin" || !authUrl.empty()) return TsState::NeedsLogin;
    if (backendState == "Error") return TsState::Error;
    return TsState::Disconnected;
}

static std::string optStr(const Value& v) { return v.str(); }

Status parseStatus(const std::string& json) {
    Status s;
    const auto root = ss::parseJson(json);
    if (root.type() != Value::Type::Object) return s;
    s.valid = true;
    const auto& t = root["tailscale"];
    s.installed = t["installed"].boolean();
    s.running = t["running"].boolean();
    s.backendState = optStr(t["backend_state"]);
    s.ip = optStr(t["ip"]);
    s.hostname = optStr(t["hostname"]);
    s.magicDns = optStr(t["magic_dns"]);
    s.authUrl = optStr(t["auth_url"]);
    s.error = optStr(t["error"]);
    for (const auto& p : root["peers"].array()) {
        Peer peer;
        peer.hostname = p["hostname"].str();
        peer.os = p["os"].str();
        peer.ip = p["ip"].str();
        peer.online = p["online"].boolean();
        if (!peer.hostname.empty()) s.peers.push_back(std::move(peer));
    }
    s.host = root["host"].str();
    s.lanIp = root["lan_ip"].str();
    s.pairUri = root["pair_uri"].str();
    s.port = static_cast<int>(root["port"].number());
    s.qrencode = root["qrencode"].boolean();
    const auto& b = root["bridge"];
    s.bridgeUp = b["up"].boolean();
    s.pcStream = b["pc_stream"].boolean();
    s.phoneStream = b["phone_stream"].boolean();
    s.inhibitSleep = b["inhibit_sleep"].boolean();
    for (const auto& p : b["phones"].array()) {
        Phone ph;
        ph.name = p["name"].str();
        ph.ip = p["ip"].str();
        ph.width = static_cast<int>(p["width"].number());
        ph.height = static_cast<int>(p["height"].number());
        s.phones.push_back(std::move(ph));
    }
    return s;
}

Qr parseQr(const std::string& json) {
    Qr q;
    const auto root = ss::parseJson(json);
    if (!root["ok"].boolean()) {
        q.error = root["error"].str("qrencode_failed");
        return q;
    }
    for (const auto& r : root["rows"].array()) q.rows.push_back(r.str());
    // Squares only: a ragged answer would draw garbage.
    for (const auto& r : q.rows)
        if (r.size() != q.rows.size()) {
            q.rows.clear();
            q.error = "qrencode_failed";
            break;
        }
    return q;
}

Reply parseReply(const std::string& json) {
    Reply r;
    const auto v = ss::parseJson(json);
    r.ok = v["ok"].boolean();
    r.error = v["error"].str();
    r.detail = v["detail"].str();
    r.authUrl = v["auth_url"].str();
    r.viewUrl = v["view_url"].str();
    r.reason = v["reason"].str();
    r.message = v["message"].str();
    r.allowed = v["allowed"].boolean();
    r.count = static_cast<int>(v["count"].number());
    return r;
}

std::string peerSubtitle(const Peer& p) {
    std::string os = p.os.empty() ? "Linux" : p.os;
    if (os == "darwin") os = "macOS";
    else if (!os.empty()) os[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(os[0])));
    return p.ip + " · " + os + " · " + (p.online ? tr("Online") : tr("Offline"));
}

std::string errorText(const std::string& code, const std::string& detail) {
    if (code == "bridge_down") return tr("The phone bridge is not running.");
    if (code == "no_terminal") return tr("No terminal emulator found.");
    if (code == "not_installed") return tr("Tailscale is not installed.");
    if (code == "daemon_failed") return tr("The Tailscale service could not be started. Approve the password request and try again.");
    if (code == "up_failed") return detail.empty() ? tr("Tailscale could not connect.") : detail;
    if (code == "disconnect_failed") return tr("Couldn't disconnect. Authentication may have been cancelled.");
    if (code == "denied") return tr("The remote desktop request was denied.");
    if (code == "unreachable") return tr("That computer did not answer. Is Pulsar OS running there?");
    if (code == "qrencode_missing") return tr("Install qrencode to show the pairing code.");
    if (code == "qrencode_failed") return tr("The pairing code could not be generated.");
    if (code == "daemon_missing") return tr("The phone bridge is not installed.");
    if (code == "launch_failed") return detail.empty() ? tr("Couldn't open the terminal.") : detail;
    return detail.empty() ? code : detail;
}

std::string phoneLabel(const Phone& p) {
    std::string s = p.name.empty() ? tr("Android Phone") : p.name;
    if (!p.ip.empty()) s += " (" + p.ip + ")";
    if (p.width > 0 && p.height > 0) s += " · " + std::to_string(p.width) + "×" + std::to_string(p.height);
    return s;
}

}  // namespace vpn
