#include "display_model.hpp"

#include <algorithm>
#include <cmath>

#include "glib_support.hpp"

namespace displaycfg {

std::optional<DisplayState> readMutterState() {
    auto reply = gx::callSync(gx::sessionBus(), kMutterDisplay, kMutterDisplayPath, kMutterDisplay, "GetCurrentState", nullptr,
                              "(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})");
    if (!reply) return std::nullopt;
    DisplayState s;
    GVariant* monitors = nullptr;
    GVariant* logical = nullptr;
    GVariant* props = nullptr;
    g_variant_get(reply.get(), "(u@a((ssss)a(siiddada{sv})a{sv})@a(iiduba(ssss)a{sv})@a{sv})", &s.serial, &monitors, &logical, &props);
    gx::Variant m(monitors);
    gx::Variant l(logical);
    gx::Variant p(props);
    s.layoutMode = static_cast<unsigned>(gx::lookupInt(props, "layout-mode", 1));

    GVariantIter it;
    g_variant_iter_init(&it, monitors);
    const char* conn = nullptr;
    const char* vendor = nullptr;
    const char* product = nullptr;
    const char* serial = nullptr;
    GVariant* modes = nullptr;
    GVariant* mprops = nullptr;
    while (g_variant_iter_next(&it, "((&s&s&s&s)@a(siiddada{sv})@a{sv})", &conn, &vendor, &product, &serial, &modes, &mprops)) {
        gx::Variant mv(modes);
        gx::Variant pv(mprops);
        DisplayMonitor mon;
        mon.connector = conn;
        mon.vendor = vendor;
        mon.product = product;
        mon.serial = serial;
        mon.builtin = gx::lookupBool(mprops, "is-builtin");
        mon.name = gx::lookupString(mprops, "display-name", std::string(vendor) + " " + product);
        GVariantIter mi;
        g_variant_iter_init(&mi, modes);
        const char* id = nullptr;
        gint32 w = 0;
        gint32 h = 0;
        double refresh = 0;
        double pref = 1;
        GVariant* scales = nullptr;
        GVariant* modeProps = nullptr;
        while (g_variant_iter_next(&mi, "(&siidd@ad@a{sv})", &id, &w, &h, &refresh, &pref, &scales, &modeProps)) {
            gx::Variant sv(scales);
            gx::Variant mp(modeProps);
            DisplayMode mode;
            mode.id = id;
            mode.width = w;
            mode.height = h;
            mode.refresh = refresh;
            mode.preferredScale = pref;
            gsize n = 0;
            const auto* d = static_cast<const double*>(g_variant_get_fixed_array(scales, &n, sizeof(double)));
            mode.scales.assign(d, d + n);
            mode.current = gx::lookupBool(modeProps, "is-current");
            mode.preferred = gx::lookupBool(modeProps, "is-preferred");
            mode.vrr = gx::lookupString(modeProps, "refresh-rate-mode") == "variable";
            mon.modes.push_back(std::move(mode));
        }
        s.monitors.push_back(std::move(mon));
    }

    g_variant_iter_init(&it, logical);
    gint32 x = 0;
    gint32 y = 0;
    double scale = 1;
    guint32 transform = 0;
    gboolean primary = FALSE;
    GVariant* lmons = nullptr;
    GVariant* lprops = nullptr;
    while (g_variant_iter_next(&it, "(iidub@a(ssss)@a{sv})", &x, &y, &scale, &transform, &primary, &lmons, &lprops)) {
        gx::Variant lm(lmons);
        gx::Variant lp(lprops);
        LogicalMonitor lmon{x, y, scale, transform, primary != FALSE, {}};
        GVariantIter ci;
        g_variant_iter_init(&ci, lmons);
        const char* c = nullptr;
        while (g_variant_iter_next(&ci, "(&s&s&s&s)", &c, nullptr, nullptr, nullptr)) lmon.connectors.emplace_back(c);
        s.logical.push_back(std::move(lmon));
    }
    return s;
}

const DisplayMonitor* monitorFor(const DisplayState& s, const std::string& connector) {
    for (const auto& m : s.monitors) {
        if (m.connector == connector) return &m;
    }
    return nullptr;
}

const DisplayMode* modeFor(const DisplayMonitor& m, const std::string& id) {
    for (const auto& mode : m.modes) {
        if (mode.id == id) return &mode;
    }
    return nullptr;
}

const DisplayMode* currentMode(const DisplayMonitor& m) {
    for (const auto& mode : m.modes) {
        if (mode.current) return &mode;
    }
    return nullptr;
}

std::pair<int, int> logicalSize(const DisplayState& s, const DisplayMode& mode, double scale, unsigned transform) {
    double w = mode.width;
    double h = mode.height;
    if (transform % 2 == 1) std::swap(w, h);
    if (s.layoutMode == 1) {
        w = std::round(w / scale);
        h = std::round(h / scale);
    }
    return {static_cast<int>(w), static_cast<int>(h)};
}

const DisplayMode* bestMode(const DisplayMonitor& m, int width, int height, double refresh, bool vrr) {
    const DisplayMode* best = nullptr;
    auto score = [&](const DisplayMode& x) { return std::abs(x.refresh - refresh) + (x.vrr == vrr ? 0 : 0.001); };
    for (const auto& mode : m.modes) {
        if (mode.width != width || mode.height != height) continue;
        if (!best || score(mode) < score(*best)) best = &mode;
    }
    return best;
}

GVariant* applyParams(unsigned serial, unsigned method, const std::vector<LogicalConfig>& config) {
    GVariantBuilder lms;
    g_variant_builder_init(&lms, G_VARIANT_TYPE("a(iiduba(ssa{sv}))"));
    for (const auto& c : config) {
        GVariantBuilder mons;
        g_variant_builder_init(&mons, G_VARIANT_TYPE("a(ssa{sv})"));
        for (const auto& [conn, mode] : c.monitors) {
            g_variant_builder_add(&mons, "(ss@a{sv})", conn.c_str(), mode.c_str(),
                                  g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0));
        }
        g_variant_builder_add(&lms, "(iiduba(ssa{sv}))", c.x, c.y, c.scale, c.transform, static_cast<gboolean>(c.primary), &mons);
    }
    return g_variant_new("(uua(iiduba(ssa{sv}))@a{sv})", serial, method, &lms,
                         g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0));
}

std::string applyMutterSync(const std::vector<LogicalConfig>& config, unsigned method) {
    auto fresh = readMutterState();
    if (!fresh) return "The display configuration service is not available.";
    std::string error;
    static_cast<void>(gx::callSync(gx::sessionBus(), kMutterDisplay, kMutterDisplayPath, kMutterDisplay, "ApplyMonitorsConfig",
                                   applyParams(fresh->serial, method, config), nullptr, &error));
    return error;
}

}  // namespace displaycfg
