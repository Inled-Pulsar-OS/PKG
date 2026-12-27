// Firewall: what `pulsar-firewall status|sockets|prefs` answer (UFW behind the polkit helper), the preset services of
// Pulsar OS and the wording around them. No UI, no I/O.
#pragma once

#include <string>
#include <vector>

namespace fw {

struct Rule {
    int index = 0;
    std::string toPort;
    int port = 0;
    std::string proto = "any";   ///< tcp, udp or any
    std::string action;          ///< "ALLOW IN", "DENY IN"...
    std::string from;
    std::string comment;
    bool v6 = false;
    [[nodiscard]] bool allows() const { return action.find("ALLOW") != std::string::npos; }
};

struct Status {
    bool valid = false;
    bool installed = false;
    bool active = false;
    std::string defaultIncoming = "deny";
    std::string defaultOutgoing = "allow";
    std::vector<Rule> rules;  ///< IPv4 and IPv6 twins of a rule are folded into one (port, protocol, action)
};
Status parseStatus(const std::string& json);

struct Socket {
    int port = 0;
    std::string proto;
    std::string address;
    int pid = 0;
    std::string app;
    std::string binary;
    bool allowed = false;
};
std::vector<Socket> parseSockets(const std::string& json);

struct Prefs {
    bool notify = true;
};
Prefs parsePrefs(const std::string& json);

struct Result {
    bool ok = false;
    std::string message;
};
Result parseResult(const std::string& json);

/// A service of Pulsar OS or of the desktop that can be opened with one switch.
struct Preset {
    const char* id;
    int port;
    const char* proto;
    const char* comment;  ///< what the rule is called in UFW
};
const std::vector<Preset>& presets();
/// Whether an ALLOW rule for port/proto exists (a rule for "any" protocol counts).
bool isAllowed(const Status& st, int port, const std::string& proto);

/// Names the backend reports for well-known processes, translated; anything else is returned as is.
std::string appName(const std::string& reported);

/// "tcp" -> "TCP", "" -> "ANY".
std::string protoLabel(const std::string& proto);
/// Rule action as a person reads it ("Allow", "Deny", "Reject"), translated.
std::string actionLabel(const std::string& ufwAction);

/// Port as typed in the Add Rule form: 1..65535 or 0 when invalid.
int parsePort(const std::string& text);
/// Helper arguments for a new rule: {"rule","allow","8080","tcp","comment"}.
std::vector<std::string> ruleArgs(const std::string& action, int port, const std::string& proto, const std::string& comment);

}  // namespace fw
