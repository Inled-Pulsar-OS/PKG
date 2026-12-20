#pragma once

// Pure logic behind uikit/glass.hpp (no I/O), kept separate so tests can drive it with fake inputs.
#include <optional>
#include <string>
#include <string_view>

#include "uikit/glass.hpp"

namespace uikit::glass {

constexpr const char* kExtensionUuid = "liquid-glass@thinkingcoding1231.gmail.com";
constexpr const char* kExtensionSchema = "org.gnome.shell.extensions.liquid-glass@thinkingcoding1231.gmail.com";

/// What `Auto` looks at.
struct DesktopState {
    bool gnome = false;            ///< XDG_CURRENT_DESKTOP lists GNOME
    bool schemaInstalled = false;  ///< the extension's GSettings schema exists
    bool extensionEnabled = false; ///< its uuid is in org.gnome.shell enabled-extensions
    bool menuGlass = true;         ///< the extension's `enable-menu-glass`
};

inline std::string trim(std::string_view s) {
    const char* ws = " \t\r\n";
    const auto a = s.find_first_not_of(ws);
    if (a == std::string_view::npos) return {};
    return std::string(s.substr(a, s.find_last_not_of(ws) - a + 1));
}

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

/// "auto", "on", "off", "1", "0", "true", "false", "yes", "no" (any case, surrounding blanks ignored).
inline std::optional<GlassMode> parseMode(std::string_view text) {
    const std::string s = lower(trim(text));
    if (s == "auto") return GlassMode::Auto;
    if (s == "on" || s == "1" || s == "true" || s == "yes") return GlassMode::On;
    if (s == "off" || s == "0" || s == "false" || s == "no") return GlassMode::Off;
    return std::nullopt;
}

inline const char* modeName(GlassMode m) {
    return m == GlassMode::On ? "on" : m == GlassMode::Off ? "off" : "auto";
}

/// The value of `liquid-glass=` in INI text (any section; `#`/`;` comments ignored); the last valid one wins.
inline std::optional<GlassMode> modeFromConf(std::string_view text) {
    std::optional<GlassMode> result;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        const std::string line = trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos || lower(trim(line.substr(0, eq))) != "liquid-glass") continue;
        if (auto m = parseMode(line.substr(eq + 1))) result = m;
    }
    return result;
}

/// `text` with `liquid-glass=<mode>` set, preserving everything else. Replaces an existing key, otherwise adds it
/// to the `[uikit]` section (created when missing).
inline std::string confWithMode(const std::string& text, GlassMode mode) {
    const std::string entry = std::string("liquid-glass=") + modeName(mode);
    std::string out;
    bool replaced = false;
    size_t pos = 0;
    while (pos < text.size()) {
        auto nl = text.find('\n', pos);
        const std::string_view line = std::string_view(text).substr(pos, nl == std::string::npos ? nl : nl - pos);
        const std::string t = trim(line);
        const auto eq = t.find('=');
        if (!t.empty() && t[0] != '#' && t[0] != ';' && t[0] != '[' && eq != std::string::npos &&
            lower(trim(t.substr(0, eq))) == "liquid-glass") {
            if (!replaced) out += entry + "\n";  // keep the first slot, drop duplicates
            replaced = true;
        } else {
            out += std::string(line) + "\n";
        }
        pos = nl == std::string::npos ? text.size() : nl + 1;
    }
    if (replaced) return out;
    // Insert right after an existing [uikit] header, else append a new section.
    const auto header = out.find("[uikit]");
    if (header != std::string::npos) {
        const auto eol = out.find('\n', header);
        out.insert(eol == std::string::npos ? out.size() : eol + 1, entry + "\n");
        return out;
    }
    if (!out.empty() && out.back() != '\n') out += '\n';
    if (!out.empty()) out += '\n';
    return out + "[uikit]\n" + entry + "\n";
}

/// `Auto` resolved against the desktop. Without a GNOME desktop that has the Pulsar glass extension's schema
/// installed there is nothing to follow, so glass is on.
inline bool autoActive(const DesktopState& d) {
    if (!d.gnome || !d.schemaInstalled) return true;
    return d.extensionEnabled && d.menuGlass;
}

inline bool resolve(GlassMode mode, const DesktopState& d) {
    if (mode == GlassMode::On) return true;
    if (mode == GlassMode::Off) return false;
    return autoActive(d);
}

}  // namespace uikit::glass
