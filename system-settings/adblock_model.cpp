#include "adblock_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <regex>
#include <set>

#include <uikit/i18n.hpp>
#include "json_c.hpp"

namespace adb {

using uikit::json::Value;

namespace {

std::string esc(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", c);
                    out += b;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

std::int64_t num(const Value& v) { return static_cast<std::int64_t>(v.number()); }

}  // namespace

Config parseConfig(const std::string& json) {
    Config cfg;
    const auto root = ss::parseJson(json);
    for (const auto& it : root["lists"].array()) {
        BlockList l;
        l.url = it["url"].str();
        l.name = it["name"].str();
        l.enabled = it["enabled"].boolean(true);
        l.builtin = it["builtin"].boolean();
        const auto& st = it["status"];
        if (st.type() == Value::Type::Object) {
            l.status.known = true;
            l.status.ok = st["ok"].boolean();
            l.status.count = num(st["count"]);
            l.status.error = st["error"].str();
            l.status.stale = st["stale"].boolean();
            l.status.fetched = num(st["fetched"]);
        }
        if (!l.url.empty()) cfg.lists.push_back(std::move(l));
    }
    for (const auto& d : root["allow"].array()) cfg.allow.push_back(d.str());
    for (const auto& d : root["deny"].array()) cfg.deny.push_back(d.str());
    return cfg;
}

std::string configJson(const Config& cfg) {
    std::string s = "{\"lists\":[";
    for (size_t i = 0; i < cfg.lists.size(); ++i) {
        const auto& l = cfg.lists[i];
        s += (i ? "," : "") + std::string("{\"url\":") + esc(l.url) + ",\"name\":" + esc(l.name) + ",\"enabled\":" + (l.enabled ? "true" : "false") + "}";
    }
    s += "],\"allow\":[";
    for (size_t i = 0; i < cfg.allow.size(); ++i) s += (i ? "," : "") + esc(cfg.allow[i]);
    s += "],\"deny\":[";
    for (size_t i = 0; i < cfg.deny.size(); ++i) s += (i ? "," : "") + esc(cfg.deny[i]);
    return s + "]}";
}

int changeCount(const Config& saved, const Config& edited) {
    int n = 0;
    for (const auto& e : edited.lists) {
        auto it = std::find_if(saved.lists.begin(), saved.lists.end(), [&](const BlockList& s) { return s.url == e.url; });
        if (it == saved.lists.end() || it->enabled != e.enabled) ++n;
    }
    for (const auto& s : saved.lists) {
        if (std::none_of(edited.lists.begin(), edited.lists.end(), [&](const BlockList& e) { return e.url == s.url; })) ++n;
    }
    auto diff = [&n](const std::vector<std::string>& a, const std::vector<std::string>& b) {
        const std::set<std::string> sa(a.begin(), a.end()), sb(b.begin(), b.end());
        for (const auto& x : sa) n += sb.count(x) ? 0 : 1;
        for (const auto& x : sb) n += sa.count(x) ? 0 : 1;
    };
    diff(saved.allow, edited.allow);
    diff(saved.deny, edited.deny);
    return n;
}

Overview parseOverview(const std::string& json) {
    Overview o;
    const auto r = ss::parseJson(json);
    if (r.type() != Value::Type::Object) return o;
    o.valid = true;
    o.installed = r["installed"].boolean();
    o.enabled = r["enabled"].boolean();
    o.blocked = num(r["blocked"]);
    o.hostsMtime = num(r["hosts_mtime"]);
    o.listsTotal = static_cast<int>(num(r["lists_total"]));
    o.listsActive = static_cast<int>(num(r["lists_active"]));
    o.listsCustom = static_cast<int>(num(r["lists_custom"]));
    o.listsFailed = static_cast<int>(num(r["lists_failed"]));
    o.hasState = r["has_state"].boolean();
    o.stateUpdated = num(r["state_updated"]);
    o.stateStale = r["state_stale"].boolean();
    o.rawTotal = num(r["raw_total"]);
    for (const auto& t : r["top_lists"].array()) o.topLists.push_back({t["name"].str(), num(t["count"])});
    o.nextRun = num(r["next_run"]);
    return o;
}

Action parseAction(const std::string& output) {
    Action a;
    // last line that looks like a JSON object
    size_t end = output.size();
    while (end > 0) {
        size_t start = output.rfind('\n', end - 1);
        start = start == std::string::npos ? 0 : start + 1;
        std::string line = output.substr(start, end - start);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line.front() == '{' && line.back() == '}') {
            const auto v = ss::parseJson(line);
            if (v.type() == Value::Type::Object && v.object().count("ok")) {
                a.ok = v["ok"].boolean();
                a.code = v["code"].str(a.ok ? "ok" : "internal");
                const auto& d = v["data"];
                a.total = num(d["total"]);
                a.lists = num(d["lists"]);
                a.failed = num(d["failed"]);
                a.updated = d["updated"].boolean();
                a.detail = d["detail"].str();
                const auto& errs = d["errors"].array();
                if (!errs.empty()) a.rawErrors = errs.front()["code"].str();
                return a;
            }
        }
        if (start == 0) break;
        end = start - 1;
    }
    return a;
}

Preview parsePreview(const std::string& json) {
    Preview p;
    const auto v = ss::parseJson(json);
    p.ok = v["ok"].boolean();
    p.error = v["error"].str(p.ok ? "" : "network");
    p.count = num(v["count"]);
    p.url = v["url"].str();
    return p;
}

Check parseCheck(const std::string& json) {
    Check c;
    const auto v = ss::parseJson(json);
    c.ok = v["ok"].boolean();
    c.error = v["error"].str(c.ok ? "" : "internal");
    c.domain = v["domain"].str();
    c.enabled = v["enabled"].boolean();
    c.blocked = v["blocked"].boolean();
    c.allowed = v["allowed"].boolean();
    c.denied = v["denied"].boolean();
    c.cacheAvailable = v["cache_available"].boolean();
    for (const auto& l : v["lists"].array()) c.lists.push_back({l["name"].str(), l["enabled"].boolean()});
    return c;
}

std::string validateDomain(const std::string& value, std::string& code) {
    static const std::regex re(R"(^(?:[0-9a-z_-]{1,63}\.)+[a-z][0-9a-z-]{0,61}[0-9a-z]$)");
    std::string d = value;
    while (!d.empty() && std::isspace(static_cast<unsigned char>(d.front()))) d.erase(d.begin());
    while (!d.empty() && std::isspace(static_cast<unsigned char>(d.back()))) d.pop_back();
    for (auto& c : d) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    while (!d.empty() && d.back() == '.') d.pop_back();
    if (d.empty()) {
        code = "domain_empty";
        return {};
    }
    if (std::any_of(d.begin(), d.end(), [](unsigned char c) { return std::isspace(c) || c == '/' || c == ':' || c == '*'; }) ||
        !std::regex_match(d, re)) {
        code = "domain_invalid";
        return {};
    }
    code.clear();
    return d;
}

std::string checkUrlShape(const std::string& value) {
    std::string u = value;
    while (!u.empty() && std::isspace(static_cast<unsigned char>(u.front()))) u.erase(u.begin());
    while (!u.empty() && std::isspace(static_cast<unsigned char>(u.back()))) u.pop_back();
    if (u.empty()) return "url_empty";
    if (u.size() > 2048) return "url_long";
    if (std::any_of(u.begin(), u.end(), [](unsigned char c) { return std::isspace(c) || c < 32 || c == 127; })) return "url_space";
    return {};
}

std::string errorText(const std::string& code, const std::string& detail) {
    using uikit::i18n::tr;
    using uikit::i18n::message;
    if (code == "url_scheme") return tr("Only http:// and https:// addresses are supported.");
    if (code == "url_empty") return tr("Enter an address.");
    if (code == "url_long") return tr("The address is too long.");
    if (code == "url_space") return tr("The address cannot contain spaces.");
    if (code == "url_invalid") return tr("This is not a valid address.");
    if (code == "url_credentials") return tr("Addresses with a user name or password are not accepted.");
    if (code == "dup") return tr("This list is already in your lists.");
    if (code == "network") return tr("Could not reach the server.");
    if (code == "timeout") return tr("The server took too long to answer.");
    if (code == "http_404") return tr("The list was not found (error 404).");
    if (code.rfind("http_", 0) == 0) return message("The server answered with error {code}.", {{"code", code.substr(5)}});
    if (code == "too_big") return tr("The list is too big (over 80 MB).");
    if (code == "format_adblock")
        return tr("This list uses Adblock syntax (||domain^), which hblock cannot read. Look for its hosts or domains version.");
    if (code == "empty") return tr("No domains were found in this list.");
    if (code == "domain_empty") return tr("Enter a domain.");
    if (code == "domain_invalid") return tr("This is not a valid domain. Use only the name, for example ads.example.com.");
    if (code == "domain_dup") return tr("This domain is already in the list.");
    if (code == "auth_cancelled") return tr("Authorization was cancelled.");
    if (code == "no_helper") return tr("The helper could not be found. Reinstall pulsaros-hblock.");
    if (code == "no_hblock") return tr("hblock is not installed. Install the hblock package first.");
    if (code == "busy") return tr("Another operation is already running.");
    if (code == "hblock_failed") return message("hblock failed: {detail}", {{"detail", detail}});
    if (code == "hblock_bad_output") return tr("hblock returned an unexpected result.");
    if (code == "not_enabled") return tr("Protection is not on. Turn it on first.");
    if (code == "internal") return message("Something unexpected went wrong: {detail}", {{"detail", detail}});
    if (code == "lists_too_many" || code == "rules_too_many") return tr("Too many entries.");
    if (code == "config_invalid" || code == "validation" || code == "usage") return tr("The configuration is not valid.");
    if (code == "timeout_op") return tr("The operation took too long.");
    return message("Error: {code}", {{"code", code}});
}

std::string ago(std::int64_t seconds) {
    using uikit::i18n::message;
    if (seconds < 60) return uikit::i18n::tr("just now");
    if (seconds < 3600) return message("{n} min ago", {{"n", std::to_string(seconds / 60)}});
    if (seconds < 86400) return message("{n} h ago", {{"n", std::to_string(seconds / 3600)}});
    return message("{n} d ago", {{"n", std::to_string(seconds / 86400)}});
}

}  // namespace adb
