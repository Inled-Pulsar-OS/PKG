// pulsar-display-daemon: keeps display layouts sensible without the Settings window being open.
//
// Mutter restores the layout of monitor sets it has stored in monitors.xml by itself. This daemon covers what it
// does not: a set it has no entry for. It then applies the layout saved earlier in
// ~/.config/pulsar/display-profiles.json, or, when a monitor shows up that was never seen before, puts that monitor
// to the right of the primary display (top-aligned, no overlap) and saves the result. The decisions are made by
// display_profiles.hpp; this file only wires them to D-Bus.
//
//     pulsar-display-daemon [--once] [--dry-run]
//       --once     handle the current monitors and exit
//       --dry-run  print what would be done, change nothing
#include <gio/gio.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "display_profiles.hpp"
#include "glib_support.hpp"

using namespace displaycfg;

namespace {

bool g_dry = false;
std::optional<std::vector<std::string>> g_previous;

std::string monitorsXmlPath() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    return ((xdg && *xdg) ? std::filesystem::path(xdg) : std::filesystem::path(home ? home : ".") / ".config") / "monitors.xml";
}

std::string idsText(const std::vector<std::string>& ids) {
    std::string out;
    for (const auto& i : ids) out += (out.empty() ? "" : ", ") + i;
    return out;
}

void applyNow(const std::vector<LogicalConfig>& config, const char* what) {
    if (g_dry) {
        std::printf("dry-run: would apply %s (%zu logical monitors)\n", what, config.size());
        return;
    }
    const std::string error = applyMutterSync(config, 2);
    if (!error.empty()) std::fprintf(stderr, "pulsar-display-daemon: could not apply %s: %s\n", what, error.c_str());
    else std::printf("applied %s\n", what);
}

void process() {
    auto state = readMutterState();
    if (!state) return;
    const auto ids = monitorIds(*state);
    auto profiles = loadProfiles();
    std::string xml;
    {
        std::ifstream in(monitorsXmlPath());
        std::stringstream ss;
        ss << in.rdbuf();
        xml = ss.str();
    }
    const Profile* stored = findProfile(profiles, ids);
    const bool matches = stored && profileFromState(*state).sameLayout(*stored);
    const Decision d = decide(g_previous, ids, profiles, monitorsXmlSets(xml), matches);
    std::printf("monitors [%s]: ", idsText(ids).c_str());
    switch (d.action) {
        case Action::Nothing: std::printf("nothing to do\n"); break;
        case Action::Remember:
            std::printf("remember layout\n");
            if (!g_dry) rememberCurrent(*state);
            break;
        case Action::ApplyProfile:
            std::printf("apply stored profile\n");
            if (auto config = configFromProfile(*stored, *state)) applyNow(*config, "stored profile");
            else std::fprintf(stderr, "pulsar-display-daemon: stored profile no longer fits these monitors\n");
            break;
        case Action::PlaceNew: {
            std::printf("new monitor(s) %s: place right of the primary\n", idsText(d.fresh).c_str());
            applyNow(placeFresh(*state, d.fresh), "new monitor placement");
            if (!g_dry) {
                if (auto after = readMutterState()) rememberCurrent(*after);
            }
            break;
        }
    }
    std::fflush(stdout);
    g_previous = ids;
}

guint g_timer = 0;

gboolean fire(gpointer) {
    g_timer = 0;
    process();
    return G_SOURCE_REMOVE;
}

void onChanged(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant*, gpointer) {
    // Mutter sends bursts while it reconfigures: wait for it to settle.
    if (g_timer) g_source_remove(g_timer);
    g_timer = g_timeout_add(1000, fire, nullptr);
}

void onNameLost(GDBusConnection*, const gchar*, gpointer loop) {
    std::fprintf(stderr, "pulsar-display-daemon: already running\n");
    g_main_loop_quit(static_cast<GMainLoop*>(loop));
}

}  // namespace

int main(int argc, char** argv) {
    bool once = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--once")) once = true;
        else if (!std::strcmp(argv[i], "--dry-run")) g_dry = true;
    }
    if (!readMutterState()) return 0;  // not under Mutter (KDE Plasma...): nothing to do

    if (once) {
        process();
        return 0;
    }
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_bus_own_name(G_BUS_TYPE_SESSION, "es.inled.pulsar.DisplayDaemon", G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE, nullptr, nullptr,
                   onNameLost, loop, nullptr);
    g_dbus_connection_signal_subscribe(gx::sessionBus(), nullptr, kMutterDisplay, "MonitorsChanged", kMutterDisplayPath, nullptr,
                                       G_DBUS_SIGNAL_FLAGS_NONE, onChanged, nullptr, nullptr);
    process();
    g_main_loop_run(loop);
    return 0;
}
