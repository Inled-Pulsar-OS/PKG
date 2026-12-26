#pragma once

// Pure logic behind uikit/jelly.hpp (no I/O), kept separate so tests can drive it with fake inputs.
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

#include "glass_logic.hpp"

namespace uikit::motion {

constexpr float kMaxIntensity = 1.5f;

/// "on"/"1"/"true"/"yes" -> true, "off"/"0"/"false"/"no" -> false (any case, blanks ignored).
inline std::optional<bool> parseOnOff(std::string_view text) {
    const std::string s = glass::lower(glass::trim(text));
    if (s == "on" || s == "1" || s == "true" || s == "yes") return true;
    if (s == "off" || s == "0" || s == "false" || s == "no") return false;
    return std::nullopt;
}

/// A decimal number ("0.8"; a decimal comma is accepted too), clamped to [0, kMaxIntensity]; nullopt when invalid.
inline std::optional<float> parseIntensity(std::string_view text) {
    std::string s = glass::trim(text);
    for (char& c : s)
        if (c == ',') c = '.';
    if (s.empty()) return std::nullopt;
    float v = 0;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), v);
    if (res.ec != std::errc() || res.ptr != s.data() + s.size() || v != v) return std::nullopt;
    return v < 0 ? 0.0f : v > kMaxIntensity ? kMaxIntensity : v;
}

/// Two decimals, locale independent.
inline std::string formatIntensity(float v) {
    char buf[32];
    const auto res = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 2);
    return std::string(buf, res.ptr);
}

/// The value of `key=` in INI text (any section; `#`/`;` comments ignored); the last one wins.
inline std::optional<std::string> confValue(std::string_view text, std::string_view key) {
    std::optional<std::string> result;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        const std::string line = glass::trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos || glass::lower(glass::trim(line.substr(0, eq))) != key) continue;
        result = glass::trim(line.substr(eq + 1));
    }
    return result;
}

/// `text` with `key=value` set, preserving everything else (same layout rules as glass::confWithMode).
inline std::string confWith(const std::string& text, std::string_view key, std::string_view value) {
    const std::string entry = std::string(key) + "=" + std::string(value);
    std::string out;
    bool replaced = false;
    size_t pos = 0;
    while (pos < text.size()) {
        auto nl = text.find('\n', pos);
        const std::string_view line = std::string_view(text).substr(pos, nl == std::string::npos ? nl : nl - pos);
        const std::string t = glass::trim(line);
        const auto eq = t.find('=');
        if (!t.empty() && t[0] != '#' && t[0] != ';' && t[0] != '[' && eq != std::string::npos &&
            glass::lower(glass::trim(t.substr(0, eq))) == key) {
            if (!replaced) out += entry + "\n";
            replaced = true;
        } else {
            out += std::string(line) + "\n";
        }
        pos = nl == std::string::npos ? text.size() : nl + 1;
    }
    if (replaced) return out;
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

/// Everything the global state is made of.
struct Inputs {
    std::optional<bool> envJelly, confJelly;
    std::optional<float> envIntensity, confIntensity;
    std::optional<bool> envReduceMotion;
    bool systemAnimations = true;  ///< the desktop's "enable-animations"
};

struct Resolved {
    bool enabled = true;
    float intensity = 1.0f;
    bool reducedMotion = false;
};

inline Resolved resolve(const Inputs& in) {
    Resolved r;
    r.enabled = in.envJelly.value_or(in.confJelly.value_or(true));
    r.intensity = in.envIntensity.value_or(in.confIntensity.value_or(1.0f));
    r.reducedMotion = in.envReduceMotion.value_or(!in.systemAnimations);
    return r;
}

}  // namespace uikit::motion
