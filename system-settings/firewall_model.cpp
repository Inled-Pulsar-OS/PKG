#include "firewall_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>
#include <tuple>

#include <uikit/i18n.hpp>

#include "json_c.hpp"

namespace fw {

using uikit::json::Value;

Status parseStatus(const std::string& json) {
    Status st;
    const auto root = ss::parseJson(json);
    if (root.type() != Value::Type::Object) return st;
    st.valid = true;
    st.installed = root["installed"].boolean();
    st.active = root["active"].boolean();
    st.defaultIncoming = root["default_incoming"].str("deny");
    st.defaultOutgoing = root["default_outgoing"].str("allow");
    std::set<std::tuple<int, std::string, std::string>> seen;
    for (const auto& r : root["rules"].array()) {
        Rule rule;
        rule.index = static_cast<int>(r["index"].number());
        rule.toPort = r["to_port"].str();
        rule.port = static_cast<int>(r["port"].number());
        rule.proto = r["proto"].str("any");
        rule.action = r["action"].str();
        rule.from = r["from_ip"].str();
        rule.comment = r["comment"].str();
        rule.v6 = r["is_v6"].boolean();
        if (!seen.insert({rule.port, rule.proto, rule.action}).second) continue;
        st.rules.push_back(std::move(rule));
    }
    return st;
}

std::vector<Socket> parseSockets(const std::string& json) {
    std::vector<Socket> out;
    const auto root = ss::parseJson(json);
    for (const auto& s : root.array()) {
        Socket k;
        k.port = static_cast<int>(s["port"].number());
        k.proto = s["proto"].str();
        k.address = s["local_addr"].str();
        k.pid = static_cast<int>(s["pid"].number());
        k.app = s["app_name"].str();
        k.binary = s["binary"].str();
        k.allowed = s["is_allowed"].boolean();
        if (k.port > 0) out.push_back(std::move(k));
    }
    return out;
}

Prefs parsePrefs(const std::string& json) {
    Prefs p;
    const auto v = ss::parseJson(json);
    p.notify = v["notify_on_new_ports"].boolean(true);
    return p;
}

Result parseResult(const std::string& json) {
    Result r;
    const auto v = ss::parseJson(json);
    r.ok = v["ok"].boolean();
    r.message = v["message"].str();
    return r;
}

const std::vector<Preset>& presets() {
    static const std::vector<Preset> list = {
        {"sayri", 8765, "tcp", "Sayri API"},       {"bridge", 8989, "tcp", "Pulsar Bridge"},
        {"broadway", 8085, "tcp", "Pulsar Broadway"}, {"mdns", 5353, "udp", "mDNS Avahi"},
        {"ssh", 22, "tcp", "SSH Server"},          {"samba", 445, "tcp", "Samba Shares"},
    };
    return list;
}

bool isAllowed(const Status& st, int port, const std::string& proto) {
    for (const auto& r : st.rules)
        if (r.port == port && (r.proto == proto || r.proto == "any") && r.allows()) return true;
    return false;
}

std::string appName(const std::string& n) {
    using uikit::i18n::tr;
    // Literal calls so the string scanner finds them: these are the names core.py reports.
    if (n == "Network Service") return tr("Network Service");
    if (n == "Sayri AI Assistant (API)") return tr("Sayri AI Assistant (API)");
    if (n == "Pulsar Phone & Bridge") return tr("Pulsar Phone & Bridge");
    if (n == "Pulsar Broadway Remote Apps") return tr("Pulsar Broadway Remote Apps");
    if (n == "FlyDrop File Transfer") return tr("FlyDrop File Transfer");
    if (n == "mDNS Network Discovery") return tr("mDNS Network Discovery");
    if (n == "OpenSSH Server") return tr("OpenSSH Server");
    return n;
}

std::string protoLabel(const std::string& proto) {
    if (proto.empty() || proto == "any") return "ANY";
    std::string s = proto;
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string actionLabel(const std::string& a) {
    using uikit::i18n::tr;
    if (a.find("ALLOW") != std::string::npos) return tr("Allow");
    if (a.find("DENY") != std::string::npos) return tr("Deny");
    if (a.find("REJECT") != std::string::npos) return tr("Reject");
    return a;
}

int parsePort(const std::string& text) {
    std::string t = text;
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.front()))) t.erase(t.begin());
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
    if (t.empty() || t.size() > 5 || !std::all_of(t.begin(), t.end(), [](unsigned char c) { return std::isdigit(c); })) return 0;
    const int v = std::atoi(t.c_str());
    return v >= 1 && v <= 65535 ? v : 0;
}

std::vector<std::string> ruleArgs(const std::string& action, int port, const std::string& proto, const std::string& comment) {
    std::vector<std::string> a{"rule", action, std::to_string(port), proto};
    if (!comment.empty()) a.push_back(comment);
    return a;
}

}  // namespace fw
