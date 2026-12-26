#include "display_profiles.hpp"

#include <charconv>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <uikit/json.hpp>

namespace displaycfg {

namespace fs = std::filesystem;
using displaylayout::Point;
using displaylayout::Rect;
using displaylayout::Size;

bool Profile::sameLayout(const Profile& o) const {
    if (logical.size() != o.logical.size()) return false;
    std::vector<bool> used(o.logical.size(), false);
    for (const auto& l : logical) {
        bool found = false;
        for (size_t i = 0; i < o.logical.size() && !found; ++i) {
            if (!used[i] && l == o.logical[i]) {
                used[i] = true;
                found = true;
            }
        }
        if (!found) return false;
    }
    return true;
}

std::vector<std::string> monitorIds(const DisplayState& s, bool onlyEnabled) {
    std::vector<std::string> ids;
    for (const auto& m : s.monitors) {
        if (onlyEnabled) {
            bool on = false;
            for (const auto& l : s.logical) {
                on = on || std::find(l.connectors.begin(), l.connectors.end(), m.connector) != l.connectors.end();
            }
            if (!on) continue;
        }
        ids.push_back(m.id());
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::vector<LogicalConfig> configFromState(const DisplayState& s) {
    std::vector<LogicalConfig> out;
    for (const auto& l : s.logical) {
        LogicalConfig c{l.x, l.y, l.scale, l.transform, l.primary, {}};
        for (const auto& conn : l.connectors) {
            const DisplayMonitor* m = monitorFor(s, conn);
            const DisplayMode* mode = m ? currentMode(*m) : nullptr;
            if (mode) c.monitors.emplace_back(conn, mode->id);
        }
        if (!c.monitors.empty()) out.push_back(std::move(c));
    }
    return out;
}

Profile profileFromState(const DisplayState& s) {
    Profile p;
    p.ids = monitorIds(s);
    for (const auto& l : s.logical) {
        ProfileLogical pl{l.x, l.y, l.scale, l.transform, l.primary, {}};
        for (const auto& conn : l.connectors) {
            const DisplayMonitor* m = monitorFor(s, conn);
            const DisplayMode* mode = m ? currentMode(*m) : nullptr;
            if (mode) pl.monitors.push_back({m->id(), mode->width, mode->height, mode->refresh});
        }
        if (!pl.monitors.empty()) p.logical.push_back(std::move(pl));
    }
    return p;
}

std::optional<std::vector<LogicalConfig>> configFromProfile(const Profile& p, const DisplayState& s) {
    std::vector<LogicalConfig> out;
    for (const auto& pl : p.logical) {
        LogicalConfig c{pl.x, pl.y, pl.scale, pl.transform, pl.primary, {}};
        for (const auto& pm : pl.monitors) {
            const DisplayMonitor* found = nullptr;
            for (const auto& m : s.monitors) {
                if (m.id() == pm.id) {
                    found = &m;
                    break;
                }
            }
            if (!found) return std::nullopt;
            const DisplayMode* mode = bestMode(*found, pm.width, pm.height, pm.refresh, false);
            if (!mode) return std::nullopt;
            c.monitors.emplace_back(found->connector, mode->id);
        }
        out.push_back(std::move(c));
    }
    if (out.empty()) return std::nullopt;
    return out;
}

const Profile* findProfile(const std::vector<Profile>& profiles, const std::vector<std::string>& ids) {
    for (const auto& p : profiles) {
        if (p.ids == ids) return &p;
    }
    return nullptr;
}

void upsertProfile(std::vector<Profile>& profiles, Profile p) {
    for (auto& existing : profiles) {
        if (existing.ids == p.ids) {
            existing = std::move(p);
            return;
        }
    }
    profiles.push_back(std::move(p));
}

namespace {

std::string between(const std::string& text, const std::string& open, const std::string& close, size_t& pos) {
    const size_t a = text.find(open, pos);
    if (a == std::string::npos) return {};
    const size_t b = text.find(close, a + open.size());
    if (b == std::string::npos) return {};
    pos = b + close.size();
    return text.substr(a + open.size(), b - a - open.size());
}

std::string unescapeXml(std::string s) {
    for (auto [from, to] : {std::pair<const char*, const char*>{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}}) {
        for (size_t i = s.find(from); i != std::string::npos; i = s.find(from, i + 1)) s.replace(i, std::string(from).size(), to);
    }
    return s;
}

}  // namespace

std::vector<std::vector<std::string>> monitorsXmlSets(const std::string& xml) {
    std::vector<std::vector<std::string>> out;
    size_t pos = 0;
    while (true) {
        const std::string config = between(xml, "<configuration>", "</configuration>", pos);
        if (config.empty() && pos == 0) break;
        if (config.empty()) break;
        std::vector<std::string> ids;
        size_t sp = 0;
        while (true) {
            const std::string spec = between(config, "<monitorspec>", "</monitorspec>", sp);
            if (spec.empty()) break;
            size_t a = 0;
            const std::string vendor = unescapeXml(between(spec, "<vendor>", "</vendor>", a));
            a = 0;
            const std::string product = unescapeXml(between(spec, "<product>", "</product>", a));
            a = 0;
            const std::string serial = unescapeXml(between(spec, "<serial>", "</serial>", a));
            ids.push_back(vendor + ":" + product + ":" + serial);
        }
        std::sort(ids.begin(), ids.end());
        if (!ids.empty()) out.push_back(std::move(ids));
    }
    return out;
}

std::vector<std::string> newMonitors(const std::vector<std::string>& previous, const std::vector<std::string>& current,
                                     const std::vector<Profile>& profiles) {
    std::vector<std::string> out;
    for (const auto& id : current) {
        if (std::find(previous.begin(), previous.end(), id) != previous.end()) continue;
        bool known = false;
        for (const auto& p : profiles) known = known || std::find(p.ids.begin(), p.ids.end(), id) != p.ids.end();
        if (!known) out.push_back(id);
    }
    return out;
}

Point placeNewMonitor(const std::vector<Rect>& others, size_t primary, Size size) {
    if (others.empty() || primary >= others.size()) return {0, 0};
    std::vector<Rect> all = others;
    all.push_back({0, 0, size.w, size.h});
    const Point wanted{others[primary].right(), others[primary].y};
    if (auto p = displaylayout::snapPosition(all, all.size() - 1, wanted)) return *p;
    int right = 0;
    for (const auto& r : others) right = std::max(right, r.right());
    return {right, 0};
}

Decision decide(const std::optional<std::vector<std::string>>& previous, const std::vector<std::string>& current,
                const std::vector<Profile>& profiles, const std::vector<std::vector<std::string>>& mutterKnown,
                bool matchesProfile) {
    const bool known = std::find(mutterKnown.begin(), mutterKnown.end(), current) != mutterKnown.end();
    const Profile* profile = findProfile(profiles, current);
    const bool unchanged = previous && *previous == current;
    if (known) return {(profile && matchesProfile) ? Action::Nothing : Action::Remember, {}};
    if (unchanged) return {Action::Nothing, {}};  // a mode change or a temporary apply: leave it alone
    if (profile) return {matchesProfile ? Action::Nothing : Action::ApplyProfile, {}};
    if (!previous) return {Action::Remember, {}};
    auto fresh = newMonitors(*previous, current, profiles);
    if (fresh.empty()) return {Action::Remember, {}};
    return {Action::PlaceNew, std::move(fresh)};
}

std::vector<LogicalConfig> placeFresh(const DisplayState& s, const std::vector<std::string>& fresh) {
    std::vector<LogicalConfig> items = configFromState(s);
    auto sizeOf = [&](const LogicalConfig& c) {
        const DisplayMonitor* m = monitorFor(s, c.monitors.front().first);
        const DisplayMode* mode = m ? modeFor(*m, c.monitors.front().second) : nullptr;
        if (!mode) return Size{0, 0};
        auto [w, h] = logicalSize(s, *mode, c.scale, c.transform);
        return Size{w, h};
    };
    for (const auto& m : s.monitors) {
        if (std::find(fresh.begin(), fresh.end(), m.id()) == fresh.end()) continue;
        // Find (or create) the item of this monitor.
        int index = -1;
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].monitors.size() == 1 && items[i].monitors[0].first == m.connector) index = static_cast<int>(i);
        }
        if (index < 0) {
            bool mirrored = false;
            for (const auto& it : items) {
                for (const auto& cm : it.monitors) mirrored = mirrored || cm.first == m.connector;
            }
            if (mirrored) continue;  // mutter put it in a mirror set: not ours to change
            const DisplayMode* mode = nullptr;
            for (const auto& md : m.modes) {
                if (md.preferred) mode = &md;
            }
            if (!mode && !m.modes.empty()) mode = &m.modes.front();
            if (!mode) continue;
            items.push_back({0, 0, mode->preferredScale, 0, false, {{m.connector, mode->id}}});
            index = static_cast<int>(items.size()) - 1;
        }
        std::vector<Rect> others;
        size_t primary = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            if (static_cast<int>(i) == index) continue;
            if (items[i].primary) primary = others.size();
            const Size sz = sizeOf(items[i]);
            others.push_back({items[i].x, items[i].y, sz.w, sz.h});
        }
        const Point at = placeNewMonitor(others, primary, sizeOf(items[static_cast<size_t>(index)]));
        items[static_cast<size_t>(index)].x = at.x;
        items[static_cast<size_t>(index)].y = at.y;
    }
    std::vector<Rect> rects;
    for (const auto& it : items) {
        const Size sz = sizeOf(it);
        rects.push_back({it.x, it.y, sz.w, sz.h});
    }
    displaylayout::normalize(rects);
    for (size_t i = 0; i < items.size(); ++i) {
        items[i].x = rects[i].x;
        items[i].y = rects[i].y;
    }
    return items;
}

// Storage -----------------------------------------------------------------------------------------------------

namespace {

std::string quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) < 0x20) continue;
        out += c;
    }
    return out + "\"";
}

std::string number(double v) {
    char buf[32];  // to_chars: always a dot, whatever the locale (printf writes "1,5" in es/de/fr and breaks the JSON)
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 4);
    return std::string(buf, r.ptr);
}

}  // namespace

std::string profilesToJson(const std::vector<Profile>& profiles) {
    std::ostringstream o;
    o << "{\n  \"version\": 1,\n  \"profiles\": [";
    for (size_t i = 0; i < profiles.size(); ++i) {
        const Profile& p = profiles[i];
        o << (i ? ",\n" : "\n") << "    {\n      \"monitors\": [";
        for (size_t k = 0; k < p.ids.size(); ++k) o << (k ? ", " : "") << quote(p.ids[k]);
        o << "],\n      \"mirror\": " << (p.mirror() ? "true" : "false") << ",\n      \"logical\": [";
        for (size_t k = 0; k < p.logical.size(); ++k) {
            const auto& l = p.logical[k];
            o << (k ? ",\n" : "\n") << "        {\"x\": " << l.x << ", \"y\": " << l.y << ", \"scale\": " << number(l.scale)
              << ", \"transform\": " << l.transform << ", \"primary\": " << (l.primary ? "true" : "false") << ", \"outputs\": [";
            for (size_t m = 0; m < l.monitors.size(); ++m) {
                const auto& pm = l.monitors[m];
                o << (m ? ", " : "") << "{\"id\": " << quote(pm.id) << ", \"width\": " << pm.width << ", \"height\": " << pm.height
                  << ", \"refresh\": " << number(pm.refresh) << "}";
            }
            o << "]}";
        }
        o << "\n      ]\n    }";
    }
    o << "\n  ]\n}\n";
    return o.str();
}

std::vector<Profile> profilesFromJson(const std::string& json) {
    using V = uikit::json::Value;
    std::vector<Profile> out;
    const V doc = V::parse(json);
    if (doc["profiles"].type() != V::Type::Array) return out;
    for (const auto& pv : doc["profiles"].array()) {
        Profile p;
        for (const auto& id : pv["monitors"].array()) p.ids.push_back(id.str());
        std::sort(p.ids.begin(), p.ids.end());
        for (const auto& lv : pv["logical"].array()) {
            ProfileLogical l;
            l.x = static_cast<int>(lv["x"].number());
            l.y = static_cast<int>(lv["y"].number());
            l.scale = lv["scale"].number(1);
            l.transform = static_cast<unsigned>(lv["transform"].number());
            l.primary = lv["primary"].boolean();
            for (const auto& mv : lv["outputs"].array()) {
                l.monitors.push_back({mv["id"].str(), static_cast<int>(mv["width"].number()), static_cast<int>(mv["height"].number()),
                                      mv["refresh"].number()});
            }
            if (!l.monitors.empty()) p.logical.push_back(std::move(l));
        }
        if (!p.ids.empty() && !p.logical.empty()) out.push_back(std::move(p));
    }
    return out;
}

std::string profilesPath() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    fs::path base = xdg && *xdg ? fs::path(xdg) : fs::path(home ? home : ".") / ".config";
    return (base / "pulsar" / "display-profiles.json").string();
}

std::vector<Profile> loadProfiles() {
    std::ifstream in(profilesPath());
    if (!in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    return profilesFromJson(ss.str());
}

bool saveProfiles(const std::vector<Profile>& profiles) {
    const fs::path path = profilesPath();
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        out << profilesToJson(profiles);
        if (!out) return false;
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

void rememberCurrent(const DisplayState& s) {
    Profile p = profileFromState(s);
    if (p.ids.empty() || p.logical.empty()) return;
    auto all = loadProfiles();
    upsertProfile(all, std::move(p));
    saveProfiles(all);
}

}  // namespace displaycfg
