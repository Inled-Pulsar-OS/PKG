// Monitor state and configuration as Mutter's org.gnome.Mutter.DisplayConfig describes it. No toolkit
// types, so the Displays panel and the command-line probe (tests/display_probe.cpp) share the same code.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glib.h>

namespace displaycfg {

constexpr const char* kMutterDisplay = "org.gnome.Mutter.DisplayConfig";
constexpr const char* kMutterDisplayPath = "/org/gnome/Mutter/DisplayConfig";

struct DisplayMode {
    std::string id;
    int width = 0;
    int height = 0;
    double refresh = 0;
    double preferredScale = 1;
    std::vector<double> scales;
    bool current = false;
    bool preferred = false;
    bool vrr = false;
};

struct DisplayMonitor {
    std::string connector;
    std::string vendor;   ///< EDID identity (the monitor spec): stays the same when the cable moves to another port
    std::string product;
    std::string serial;
    std::string name;
    bool builtin = false;
    std::vector<DisplayMode> modes;
    /// Connector-independent identity "vendor:product:serial".
    [[nodiscard]] std::string id() const { return vendor + ":" + product + ":" + serial; }
};

struct LogicalMonitor {
    int x = 0;
    int y = 0;
    double scale = 1;
    unsigned transform = 0;
    bool primary = false;
    std::vector<std::string> connectors;  ///< more than one: these monitors mirror each other
};

struct DisplayState {
    unsigned serial = 0;
    unsigned layoutMode = 1;  // 1 = logical (sizes are divided by the scale), 2 = physical
    std::vector<DisplayMonitor> monitors;
    std::vector<LogicalMonitor> logical;
};

/// One logical monitor to apply: the connectors with the mode id each one uses.
struct LogicalConfig {
    int x = 0;
    int y = 0;
    double scale = 1;
    unsigned transform = 0;
    bool primary = false;
    std::vector<std::pair<std::string, std::string>> monitors;  // connector, mode id
};

/// Reads GetCurrentState; nullopt when Mutter's DisplayConfig is not on the session bus.
[[nodiscard]] std::optional<DisplayState> readMutterState();

[[nodiscard]] const DisplayMonitor* monitorFor(const DisplayState& s, const std::string& connector);
[[nodiscard]] const DisplayMode* modeFor(const DisplayMonitor& m, const std::string& id);
[[nodiscard]] const DisplayMode* currentMode(const DisplayMonitor& m);

/// Size in logical pixels a monitor occupies with this mode, scale and transform (90/270 degrees swap the axes).
[[nodiscard]] std::pair<int, int> logicalSize(const DisplayState& s, const DisplayMode& mode, double scale, unsigned transform);

/// The mode of `m` at `width` x `height` whose refresh rate is closest to `refresh`; `vrr` breaks ties.
[[nodiscard]] const DisplayMode* bestMode(const DisplayMonitor& m, int width, int height, double refresh, bool vrr);

/// ApplyMonitorsConfig arguments for `config`; method 0 verifies, 1 is temporary and 2 is persistent.
[[nodiscard]] GVariant* applyParams(unsigned serial, unsigned method, const std::vector<LogicalConfig>& config);

/// Blocking apply (the probe and tests); returns the error text, empty on success.
[[nodiscard]] std::string applyMutterSync(const std::vector<LogicalConfig>& config, unsigned method);

}  // namespace displaycfg
