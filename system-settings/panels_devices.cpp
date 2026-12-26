// Displays (Mutter's DisplayConfig or KDE's KScreen, logind brightness, Night Light), Sound (PipeWire /
// PulseAudio through pactl) and Power (UPower, power-profiles-daemon, gnome-settings-daemon's power plugin or
// PowerDevil).
#include <charconv>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>

#include "arrangement.hpp"
#include "display_layout.hpp"
#include "display_profiles.hpp"
#include "glib_support.hpp"
#include <uikit/i18n.hpp>
#include <uikit/json.hpp>
#include "kconfig.hpp"
#include "panels.hpp"
#include "ui.hpp"

using namespace uikit;
namespace fs = std::filesystem;

// Displays ------------------------------------------------------------------------------------------------

namespace {

using namespace displaycfg;

/// What the user picked for one monitor.
struct MonitorChoice {
    std::string modeId;
    double scale = 1;
    unsigned transform = 0;
    bool operator==(const MonitorChoice& o) const {
        return modeId == o.modeId && std::abs(scale - o.scale) < 0.001 && transform == o.transform;
    }
};

// KDE: KScreen, through kscreen-doctor (its JSON dump to read, output.<name>.<setting> arguments to apply).

/// Whether kscreen-doctor knows output priorities (Plasma 5.27+) instead of a single primary flag.
bool g_kscreenPriority = true;

/// Monitor name from the EDID's display name descriptor, empty if there is none.
std::string edidName(const std::string& connector) {
    std::error_code ec;
    for (const auto& card : fs::directory_iterator("/sys/class/drm", ec)) {
        const std::string n = card.path().filename().string();
        if (n.size() <= connector.size() || n.compare(n.size() - connector.size(), connector.size(), connector) != 0 ||
            n[n.size() - connector.size() - 1] != '-')
            continue;
        std::ifstream in(card.path() / "edid", std::ios::binary);
        std::string edid((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        for (size_t d = 54; d + 18 <= edid.size() && d < 126; d += 18) {
            if (edid[d] != 0 || edid[d + 1] != 0 || static_cast<unsigned char>(edid[d + 3]) != 0xFC) continue;
            std::string name = edid.substr(d + 5, 13);
            name = name.substr(0, name.find('\n'));
            return ui::trim(name);
        }
    }
    return {};
}

std::optional<DisplayState> readKScreenState() {
    if (!gx::haveProgram("kscreen-doctor")) return std::nullopt;
    auto r = gx::runSync({"kscreen-doctor", "-j"});
    if (!r.ok()) return std::nullopt;
    const auto doc = json::Value::parse(r.out);
    const auto& outputs = doc["outputs"];
    if (outputs.type() != json::Value::Type::Array) return std::nullopt;
    auto idText = [](const json::Value& v) {
        if (v.type() == json::Value::Type::String) return v.string();
        return std::to_string(static_cast<long long>(v.number(-1)));
    };
    DisplayState s;
    s.layoutMode = 1;  // KScreen positions are logical
    for (const auto& o : outputs.array()) {
        if (!o["connected"].boolean(true)) continue;
        DisplayMonitor mon;
        mon.connector = o["name"].str();
        const std::string c = mon.connector;
        mon.builtin = o["type"].number() == 7 || c.rfind("eDP", 0) == 0 || c.rfind("LVDS", 0) == 0 || c.rfind("DSI", 0) == 0;
        mon.name = edidName(c);
        if (mon.name.empty()) mon.name = mon.builtin ? "Built-in Display" : c;
        const std::string current = idText(o["currentModeId"]);
        std::set<std::string> preferred;
        if (o["preferredModes"].type() == json::Value::Type::Array) {
            for (const auto& p : o["preferredModes"].array()) preferred.insert(idText(p));
        }
        const double scale = o["scale"].number(1);
        std::vector<double> scales{1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 2.75, 3};
        if (std::none_of(scales.begin(), scales.end(), [&](double x) { return std::abs(x - scale) < 0.01; })) {
            scales.push_back(scale);
            std::sort(scales.begin(), scales.end());
        }
        if (o["modes"].type() == json::Value::Type::Array) {
            for (const auto& m : o["modes"].array()) {
                DisplayMode mode;
                mode.id = idText(m["id"]);
                mode.width = static_cast<int>(m["size"]["width"].number());
                mode.height = static_cast<int>(m["size"]["height"].number());
                mode.refresh = m["refreshRate"].number();
                mode.scales = scales;
                // Plasma recommends 100% below ~1.5x the DPI of a typical desktop display; keep it simple.
                mode.preferredScale = mon.builtin && mode.width >= 2560 ? 1.5 : 1.0;
                mode.current = mode.id == current;
                mode.preferred = preferred.contains(mode.id);
                if (mode.width > 0) mon.modes.push_back(std::move(mode));
            }
        }
        if (o["enabled"].boolean(true)) {
            g_kscreenPriority = !o["priority"].isNull();
            const bool primary = g_kscreenPriority ? o["priority"].number() == 1 : o["primary"].boolean();
            // KScreen rotation flags: 1 none, 2 left (90° counter-clockwise), 4 inverted, 8 right.
            const int rot = static_cast<int>(o["rotation"].number(1));
            const unsigned transform = rot == 2 ? 1 : rot == 4 ? 2 : rot == 8 ? 3 : 0;
            s.logical.push_back({static_cast<int>(o["pos"]["x"].number()), static_cast<int>(o["pos"]["y"].number()), scale,
                                 transform, primary, {c}});
        }
        s.monitors.push_back(std::move(mon));
    }
    return s;
}

std::optional<DisplayState> readState() { return desk::kde() ? readKScreenState() : readMutterState(); }

std::string aspect(int w, int h) {
    const double r = static_cast<double>(w) / std::max(1, h);
    struct Ratio {
        double value;
        const char* name;
    };
    for (const Ratio& a : {Ratio{16.0 / 9, "16:9"}, {16.0 / 10, "16:10"}, {4.0 / 3, "4:3"}, {5.0 / 4, "5:4"}, {21.0 / 9, "21:9"},
                           {32.0 / 9, "32:9"}, {3.0 / 2, "3:2"}}) {
        if (std::abs(r - a.value) < 0.02) return a.name;
    }
    return {};
}

std::string scaleText(double s) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%.0f%%", s * 100);
    return buf;
}

constexpr const char* kPowerPlugin = "org.gnome.settings-daemon.plugins.power";

/// Picker for "suspend after" that drives two keys: the action type and its timeout.
FormRow suspendRow(const std::string& title, const std::string& prefix) {
    gx::Key type(kPowerPlugin, prefix + "-type");
    gx::Key timeout(kPowerPlugin, prefix + "-timeout");
    const std::vector<int> minutes{0, 15, 20, 25, 30, 45, 60, 80, 90, 100, 120};
    std::vector<std::string> names;
    for (int m : minutes) names.push_back(m == 0 ? "Off" : ui::formatDuration(m * 60));
    if (!type || !timeout) return ui::pickerRow(title, {}, {});
    auto backend = std::make_shared<gx::KeyBackend>();
    backend->type = "i";
    backend->fallback = "0";
    backend->read = [type, timeout, minutes]() -> std::optional<std::string> {
        if (type.getString() == "nothing") return "0";
        int best = 1;
        for (size_t i = 1; i < minutes.size(); ++i) {
            if (std::abs(minutes[i] * 60 - timeout.getInt()) <
                std::abs(minutes[static_cast<size_t>(best)] * 60 - timeout.getInt()))
                best = static_cast<int>(i);
        }
        return std::to_string(best);
    };
    backend->writable = [type, timeout] { return type.writable() && timeout.writable(); };
    backend->write = [type, timeout, minutes](const std::optional<std::string>& value, gx::WriteDone) {
        const int i = value ? std::atoi(value->c_str()) : 0;
        if (i == 0) return type.setString("nothing");
        if (i < 0 || i >= static_cast<int>(minutes.size())) return gx::WriteResult::failure("Invalid suspend timeout");
        auto result = timeout.setInt(minutes[static_cast<size_t>(i)] * 60);
        return result.ok() ? type.setString("suspend") : result;
    };
    backend->watch = [type, timeout](std::function<void()> fn) {
        type.watch(fn);
        timeout.watch(std::move(fn));
    };
    std::vector<ui::Option> options;
    for (size_t i = 0; i < names.size(); ++i) options.push_back({names[i], std::to_string(i)});
    return ui::pickerRow(title, gx::Key(backend), options);
}

namespace dl = displaylayout;

/// A logical monitor in the editor: the connectors it shows (several: mirrored) and where it sits.
struct Item {
    std::vector<std::string> connectors;
    int x = 0;
    int y = 0;
};

std::string signature(std::vector<LogicalConfig> config) {
    std::vector<std::string> lines;
    for (auto& c : config) {
        std::sort(c.monitors.begin(), c.monitors.end());
        char head[96];
        std::snprintf(head, sizeof head, "%d,%d,%.3f,%u,%d:", c.x, c.y, c.scale, c.transform, c.primary ? 1 : 0);
        std::string line = head;
        for (const auto& [conn, mode] : c.monitors) line += conn + "=" + mode + ";";
        lines.push_back(std::move(line));
    }
    std::sort(lines.begin(), lines.end());
    std::string out;
    for (const auto& l : lines) out += l + "\n";
    return out;
}

std::string sizeText(int w, int h) {
    std::string n = std::to_string(w) + " × " + std::to_string(h);
    if (auto a = aspect(w, h); !a.empty()) n += " (" + a + ")";
    return n;
}

constexpr const char* kFlyPlayShell = "org.pulsaros.FlyPlay.Shell";
constexpr const char* kFlyPlayPath = "/org/pulsaros/FlyPlay/Shell";

class DisplaysPanel {
    struct KeepPrompt;

public:
    DisplaysPanel(App& app, Element anchor) : m_app(app), m_anchor(std::move(anchor)) {
        m_arrangement->setOnSelect([this](int i) {
            if (i < 0 || i >= static_cast<int>(m_items.size())) return;
            const auto& conns = m_items[static_cast<size_t>(i)].connectors;
            if (std::find(conns.begin(), conns.end(), m_selected) == conns.end()) m_selected = conns.front();
            rebuildProps();
        });
        m_arrangement->setOnMove([this](int i, dl::Point at) {
            m_newDisplay = false;
            m_items[static_cast<size_t>(i)].x = at.x;
            m_items[static_cast<size_t>(i)].y = at.y;
            normalizeItems();
            refresh();
        });
        m_arrangeBox.add(ui::section("Arrangement", {FormRow(Element(m_arrangement.node()))},
                                     uikit::i18n::tr("Drag displays to match how they sit on your desk. They snap edge to edge.")));
        m_body.add(m_banner);
        m_body.add(m_arrangeBox);
        m_body.add(m_props);
        if (desk::kde()) {
            gx::subscribe(gx::sessionBus(), nullptr, "org.kde.kscreen.Backend", "configChanged", nullptr,
                          [this](const std::string&, const std::string&, GVariant*) { m_kscreenChanged(); });
        } else {
            gx::subscribe(gx::sessionBus(), kMutterDisplay, kMutterDisplay, "MonitorsChanged", kMutterDisplayPath,
                          [this](const std::string&, const std::string&, GVariant*) { reload(); });
        }
    }

    /// Pending-changes bar: pinned above the scrolling page, shown only while something differs from what is set.
    Element actionBar() { return m_actionBar; }

    std::vector<Element> sections() {
        std::vector<Element> out{m_body};
        out.push_back(castSection());
        if (auto b = brightnessSection()) out.push_back(b);
        out.push_back(desk::kde() ? kde::nightLightSection() : nightLightSection());
        out.push_back(energySection());
        return out;
    }

    void reload() {
        auto s = readState();
        if (!s) {
            m_props.clear();
            m_props.add(ui::section({}, {FormRow(Label(desk::kde() ? "Display settings need KScreen (kscreen-doctor)."
                                                                    : "Display settings need GNOME's compositor (Mutter).")
                                                      .secondary())}));
            m_props.setHidden(false);
            m_arrangeBox.setHidden(true);
            m_banner.setHidden(true);
            m_actionBar.setHidden(true);
            return;
        }
        m_state = std::move(*s);
        // A monitor that was not there the last time we looked: offer to identify and place it.
        std::vector<std::string> ids;
        for (const auto& m : m_state.monitors) ids.push_back(m.connector + "|" + m.id());
        if (m_haveIds) {
            for (const auto& id : ids) {
                if (std::find(m_ids.begin(), m_ids.end(), id) == m_ids.end()) m_newDisplay = true;
            }
        }
        m_ids = std::move(ids);
        m_haveIds = true;

        m_choices.clear();
        m_items.clear();
        m_primary.clear();
        for (const auto& lm : m_state.logical) {
            Item item{lm.connectors, lm.x, lm.y};
            for (const auto& c : lm.connectors) {
                const DisplayMonitor* mon = monitorFor(m_state, c);
                const DisplayMode* cur = mon ? currentMode(*mon) : nullptr;
                m_choices[c] = {cur ? cur->id : std::string(), lm.scale, lm.transform};
                if (lm.primary) m_primary = c;
            }
            if (!item.connectors.empty()) m_items.push_back(std::move(item));
        }
        m_original = m_choices;
        m_originalConfig = configFromState(m_state);
        m_preMirror.reset();
        if (!m_choices.contains(m_selected)) m_selected = m_primary.empty() && !m_choices.empty() ? m_choices.begin()->first : m_primary;
        if (m_primary.empty() && !m_items.empty()) m_primary = m_items.front().connectors.front();
        refresh();
    }

    /// Presses "Cast Screen…" as a click would (headless tests).
    void demoCast() {
        if (auto b = m_castButton.lock()) b->click();
    }

    /// The "Keep these display settings?" prompt without changing anything (screenshots).
    void demoKeepPrompt() {
        auto st = std::make_shared<KeepPrompt>();
        st->decided = true;  // nothing to revert
        confirmKeepWith(st);
    }
    void demoMirror() { setMirror(true); }
    /// Screenshot runs: asks the compositor to validate (not apply) the configuration the editor would send.
    void demoValidate() { apply(); }
    void demoNewDisplay() {
        m_newDisplay = true;
        refresh();
    }

    void refreshBrightness() {
        if (m_backlight.empty()) return;
        m_brightness->setValue(readBrightness());
    }

private:
    // Monitor configuration ------------------------------------------------------------------------------

    [[nodiscard]] bool mirrored() const {
        return std::any_of(m_items.begin(), m_items.end(), [](const Item& i) { return i.connectors.size() > 1; });
    }

    [[nodiscard]] const DisplayMode* modeOf(const std::string& conn) const {
        const DisplayMonitor* mon = monitorFor(m_state, conn);
        auto it = m_choices.find(conn);
        if (!mon || it == m_choices.end()) return nullptr;
        const DisplayMode* mode = modeFor(*mon, it->second.modeId);
        if (!mode) mode = currentMode(*mon);
        if (!mode && !mon->modes.empty()) mode = &mon->modes.front();
        return mode;
    }

    [[nodiscard]] dl::Size itemSize(const Item& item) const {
        const DisplayMode* mode = modeOf(item.connectors.front());
        if (!mode) return {0, 0};
        const MonitorChoice& c = m_choices.at(item.connectors.front());
        auto [w, h] = logicalSize(m_state, *mode, c.scale, c.transform);
        return {w, h};
    }

    [[nodiscard]] std::vector<dl::Rect> itemRects() const {
        std::vector<dl::Rect> out;
        for (const auto& it : m_items) {
            const dl::Size s = itemSize(it);
            out.push_back({it.x, it.y, s.w, s.h});
        }
        return out;
    }

    [[nodiscard]] int itemOf(const std::string& conn) const {
        for (size_t i = 0; i < m_items.size(); ++i) {
            const auto& c = m_items[i].connectors;
            if (std::find(c.begin(), c.end(), conn) != c.end()) return static_cast<int>(i);
        }
        return -1;
    }

    void normalizeItems() {
        auto rects = itemRects();
        dl::normalize(rects);
        for (size_t i = 0; i < m_items.size(); ++i) {
            m_items[i].x = rects[i].x;
            m_items[i].y = rects[i].y;
        }
    }

    /// After item `index` changed size (it used to occupy `before`): neighbours beyond its old edges follow, and
    /// anything still overlapping or detached is snapped back to a legal spot.
    void settle(int index, const dl::Rect& before) {
        const auto idx = static_cast<size_t>(index);
        auto rects = itemRects();
        const int dw = rects[idx].w - before.w;
        const int dh = rects[idx].h - before.h;
        for (size_t j = 0; j < m_items.size(); ++j) {
            if (j == idx) continue;
            if (m_items[j].x >= before.right()) m_items[j].x += dw;
            if (m_items[j].y >= before.bottom()) m_items[j].y += dh;
        }
        rects = itemRects();
        if (!dl::valid(rects)) {
            if (auto p = dl::snapPosition(rects, idx, {rects[idx].x, rects[idx].y})) {
                m_items[idx].x = p->x;
                m_items[idx].y = p->y;
            }
            rects = itemRects();
        }
        if (!dl::valid(rects)) {
            std::vector<dl::Size> sizes;
            for (const auto& it : m_items) sizes.push_back(itemSize(it));
            const auto row = dl::packRow(sizes);
            for (size_t i = 0; i < m_items.size(); ++i) {
                m_items[i].x = row[i].x;
                m_items[i].y = row[i].y;
            }
        }
        normalizeItems();
    }

    /// ApplyMonitorsConfig input for the editor's state.
    [[nodiscard]] std::vector<LogicalConfig> config() const {
        auto rects = itemRects();
        dl::normalize(rects);
        std::vector<LogicalConfig> out;
        for (size_t i = 0; i < m_items.size(); ++i) {
            const Item& item = m_items[i];
            const MonitorChoice& first = m_choices.at(item.connectors.front());
            LogicalConfig c{rects[i].x, rects[i].y, first.scale, first.transform, false, {}};
            for (const auto& conn : item.connectors) {
                c.monitors.emplace_back(conn, m_choices.at(conn).modeId);
                if (conn == m_primary) c.primary = true;
            }
            out.push_back(std::move(c));
        }
        return out;
    }

    [[nodiscard]] bool changed() const { return signature(config()) != signature(m_originalConfig); }

    /// KScreen applies and stores in one go, so "temporary" (method 1) and "persistent" (2) are the same call
    /// and the keep prompt reverts by applying the previous layout again.
    void applyKScreen(const std::vector<LogicalConfig>& config, unsigned method, std::function<void(const std::string&)> done) {
        if (method == 2) return done({});
        std::vector<std::string> argv{"kscreen-doctor"};
        for (const auto& c : config) {
            for (const auto& [conn, mode] : c.monitors) {
                const std::string o = "output." + conn + ".";
                char scale[32];
                *std::to_chars(scale, scale + sizeof scale - 1, c.scale).ptr = '\0';  // dot in every locale
                static const char* kRotation[] = {"normal", "left", "inverted", "right"};
                argv.push_back(o + "mode." + mode);
                argv.push_back(o + "scale." + scale);
                argv.push_back(o + "rotation." + kRotation[c.transform % 4]);
                argv.push_back(o + "position." + std::to_string(c.x) + "," + std::to_string(c.y));
                if (c.primary) argv.push_back(o + (g_kscreenPriority ? "priority.1" : "primary"));
            }
        }
        gx::run(argv, [done](const gx::ProcessResult& r) {
            done(r.ok() ? std::string() : ui::trim(r.err.empty() ? r.out : r.err));
        });
    }

    void applyConfig(const std::vector<LogicalConfig>& config, unsigned method, std::function<void(const std::string&)> done) {
        if (desk::kde()) return applyKScreen(config, method, std::move(done));
        auto fresh = readMutterState();
        if (!fresh) return done("The display configuration service went away.");
        // Read-only runs only ask Mutter to validate the configuration (method 0).
        if (gx::readOnly()) method = 0;
        gx::call(gx::sessionBus(), kMutterDisplay, kMutterDisplayPath, kMutterDisplay, "ApplyMonitorsConfig",
                 applyParams(fresh->serial, method, config),
                 [done](gx::Variant, const std::string& error) { done(error); });
    }

    /// Applies temporarily, then asks to keep the change; it reverts by itself after 20 seconds, so a mode
    /// the screen can't show is never permanent.
    void apply() {
        const auto previous = m_originalConfig;
        applyConfig(config(), 1, [this, previous](const std::string& error) {
            if (!error.empty()) {
                ui::message(m_anchor, "Couldn't apply the display settings", error);
                return;
            }
            if (gx::readOnly()) {  // validated only
                if (std::getenv("UIKIT_DEMO")) std::fprintf(stderr, "display config validated by the compositor\n");
                return;
            }
            confirmKeep(previous);
        });
    }

    void confirmKeep(std::vector<LogicalConfig> previous) {
        auto st = std::make_shared<KeepPrompt>();
        st->previous = std::move(previous);
        confirmKeepWith(st);
    }

    void confirmKeepWith(const std::shared_ptr<KeepPrompt>& st) {
        auto keep = Button("Keep Changes").style(ButtonStyle::Prominent).onClick([this, st] { keepChanges(st); });
        auto revertButton = Button("Revert Settings").onClick([this, st] { revert(st); });
        auto pop = Popover(VStack({Label("Keep these display settings?").font(TextStyle::Headline), st->label,
                                   HStack({Spacer(), revertButton, keep}).spacing(8)})
                               .spacing(8)
                               .width(330));
        st->popover = pop.node();
        pop.onDismiss([this, st] { revert(st); });  // Escape or a click outside means "no"
        pop.show(m_anchor);
        m_app.after(1.0, [this, st] { tick(st); });
    }

    void tick(const std::shared_ptr<KeepPrompt>& st) {
        if (st->decided) return;
        if (--st->seconds <= 0) return revert(st);
        st->label.setText("Reverting in " + std::to_string(st->seconds) + " seconds.");
        m_app.after(1.0, [this, st] { tick(st); });
    }

    void revert(const std::shared_ptr<KeepPrompt>& st) {
        if (st->decided) return;
        st->decided = true;
        if (auto p = st->popover.lock()) p->dismiss();
        applyConfig(st->previous, 1, [this](const std::string& e) {
            if (!e.empty()) ui::message(m_anchor, "Couldn't restore the display settings", e);
        });
    }

    void keepChanges(const std::shared_ptr<KeepPrompt>& st) {
        st->decided = true;
        if (auto p = st->popover.lock()) p->dismiss();
        // Make what is on screen now the stored configuration (monitors.xml) and remember it as a profile.
        auto s = readState();
        if (!s) return;
        m_state = *s;
        applyConfig(configFromState(m_state), 2, [](const std::string&) {});
        if (!desk::kde()) rememberCurrent(m_state);
    }

    // Editing --------------------------------------------------------------------------------------------

    /// Connectors a change to the selected monitor applies to: all of a mirror set, otherwise just it.
    [[nodiscard]] std::vector<std::string> targets() const {
        const int i = itemOf(m_selected);
        if (i < 0) return {};
        return m_items[static_cast<size_t>(i)].connectors;
    }

    /// Runs `edit` (which changes m_choices) and fits the layout to the new size of the selected item.
    void editSelected(const std::function<void()>& edit) {
        const int i = itemOf(m_selected);
        if (i < 0) return;
        const dl::Rect before = itemRects()[static_cast<size_t>(i)];
        edit();
        settle(i, before);
        refresh();
    }

    void setMode(const std::string& conn, const DisplayMode& mode) {
        MonitorChoice& c = m_choices[conn];
        c.modeId = mode.id;
        if (std::none_of(mode.scales.begin(), mode.scales.end(), [&](double s) { return std::abs(s - c.scale) < 0.01; })) {
            const int best = dl::closestIndex(mode.scales, mode.preferredScale);
            c.scale = best >= 0 ? mode.scales[static_cast<size_t>(best)] : 1.0;
        }
    }

    /// Resolution (and, when possible, the same refresh rate) for the selected monitor, or for every monitor of
    /// a mirror set.
    void pickSize(int w, int h, bool vrr) {
        editSelected([&] {
            for (const auto& conn : targets()) {
                const DisplayMonitor* mon = monitorFor(m_state, conn);
                const DisplayMode* cur = modeOf(conn);
                const DisplayMode* best = mon && cur ? bestMode(*mon, w, h, cur->refresh, vrr) : nullptr;
                if (best) setMode(conn, *best);
            }
            if (mirrored()) syncMirrorScale();
        });
    }

    /// Refresh rate of the selected monitor only (each mirrored monitor has its own rates).
    void pickRefresh(const DisplayMonitor& mon, int w, int h, double refresh, bool vrr) {
        editSelected([&] {
            if (const DisplayMode* best = bestMode(mon, w, h, refresh, vrr)) setMode(mon.connector, *best);
        });
    }

    /// One scale for a mirror set: kept if all monitors offer it, else the nearest scale all of them offer.
    void syncMirrorScale() {
        const int i = itemOf(m_selected);
        if (i < 0) return;
        const auto& conns = m_items[static_cast<size_t>(i)].connectors;
        std::vector<std::vector<double>> lists;
        for (const auto& c : conns) {
            if (const DisplayMode* m = modeOf(c)) lists.push_back(m->scales);
        }
        const auto common = dl::commonValues(lists);
        const double want = m_choices[conns.front()].scale;
        double scale = 1.0;
        if (const int best = dl::closestIndex(common, want); best >= 0) scale = common[static_cast<size_t>(best)];
        for (const auto& c : conns) m_choices[c].scale = scale;
    }

    [[nodiscard]] std::vector<dl::Size> sizesOf(const DisplayMonitor& mon) const {
        std::vector<dl::Size> out;
        for (const auto& m : mon.modes) out.push_back({m.width, m.height});
        return out;
    }

    /// Resolutions every monitor of the editor offers (what a mirror can use).
    [[nodiscard]] std::vector<dl::Size> mirrorSizes() const {
        std::vector<std::vector<dl::Size>> lists;
        for (const auto& [conn, _] : m_choices) {
            if (const DisplayMonitor* mon = monitorFor(m_state, conn)) lists.push_back(sizesOf(*mon));
        }
        return dl::commonSizes(lists);
    }

    void setMirror(bool on) {
        if (on == mirrored() || m_choices.size() < 2 || desk::kde()) return;
        if (!on) {
            // Back to separate displays: restore what they had, else a row.
            if (m_preMirror) {
                m_items = m_preMirror->items;
                for (const auto& [conn, choice] : m_preMirror->choices) {
                    if (m_choices.contains(conn)) m_choices[conn] = choice;
                }
                m_preMirror.reset();
            } else {
                m_items.clear();
                for (const auto& [conn, _] : m_choices) m_items.push_back({{conn}, 0, 0});
                std::vector<dl::Size> sizes;
                for (const auto& it : m_items) sizes.push_back(itemSize(it));
                const auto row = dl::packRow(sizes);
                for (size_t i = 0; i < m_items.size(); ++i) {
                    m_items[i].x = row[i].x;
                    m_items[i].y = row[i].y;
                }
            }
            normalizeItems();
            refresh();
            return;
        }
        const auto common = mirrorSizes();
        if (common.empty()) {
            ui::message(m_anchor, uikit::i18n::tr("These displays can't be mirrored"),
                        uikit::i18n::tr("They have no resolution in common, so one picture can't fill all of them."));
            refresh();
            return;
        }
        m_preMirror = PreMirror{m_items, m_choices};
        // Start from the main display's resolution when the others can show it too.
        dl::Size size = common.front();
        if (const DisplayMode* pm = modeOf(m_primary)) {
            const dl::Size ps{pm->width, pm->height};
            if (std::find(common.begin(), common.end(), ps) != common.end()) size = ps;
        }
        Item mirror;
        for (const auto& [conn, _] : m_choices) mirror.connectors.push_back(conn);
        const unsigned transform = m_choices[m_primary.empty() ? mirror.connectors.front() : m_primary].transform;
        const double scale = m_choices[m_primary.empty() ? mirror.connectors.front() : m_primary].scale;
        for (const auto& conn : mirror.connectors) {
            const DisplayMonitor* mon = monitorFor(m_state, conn);
            const DisplayMode* cur = modeOf(conn);
            const DisplayMode* best = mon && cur ? bestMode(*mon, size.w, size.h, cur->refresh, false) : nullptr;
            if (best) m_choices[conn].modeId = best->id;
            m_choices[conn].transform = transform;
            m_choices[conn].scale = scale;
        }
        m_items = {mirror};
        m_selected = m_choices.contains(m_selected) ? m_selected : mirror.connectors.front();
        syncMirrorScale();
        normalizeItems();
        refresh();
    }

    // UI ---------------------------------------------------------------------------------------------

    [[nodiscard]] int numberOf(const std::string& conn) const {
        for (size_t i = 0; i < m_state.monitors.size(); ++i) {
            if (m_state.monitors[i].connector == conn) return static_cast<int>(i) + 1;
        }
        return 0;
    }

    [[nodiscard]] std::string nameOf(const std::string& conn) const {
        const DisplayMonitor* mon = monitorFor(m_state, conn);
        return mon ? mon->name : conn;
    }

    /// Shows a large number on every monitor for a few seconds, matching the numbers in the arrangement.
    void identify() {
        if (desk::kde()) return;
        GVariantBuilder labels;
        g_variant_builder_init(&labels, G_VARIANT_TYPE("a{sv}"));
        for (const auto& m : m_state.monitors) {
            g_variant_builder_add(&labels, "{sv}", m.connector.c_str(), g_variant_new_int32(numberOf(m.connector)));
        }
        const auto token = ++m_identifyToken;
        gx::perform(gx::sessionBus(), "org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell", "ShowMonitorLabels",
                    g_variant_new("(a{sv})", &labels), [this, token](gx::Variant, const std::string& error) {
                        if (!error.empty()) {
                            ui::message(m_anchor, uikit::i18n::tr("Couldn't identify the displays"), error);
                            return;
                        }
                        m_app.after(5.0, [token, this] {
                            if (token != m_identifyToken) return;  // a newer Identify owns the labels now
                            gx::perform(gx::sessionBus(), "org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell",
                                        "HideMonitorLabels", nullptr);
                        });
                    });
    }

    void refresh() {
        std::vector<ArrangementEntry> entries;
        for (const auto& item : m_items) {
            ArrangementEntry e;
            const dl::Size s = itemSize(item);
            e.rect = {item.x, item.y, s.w, s.h};
            const DisplayMode* mode = modeOf(item.connectors.front());
            e.detail = mode ? std::to_string(mode->width) + " × " + std::to_string(mode->height) : std::string();
            e.mirrored = static_cast<int>(item.connectors.size());
            if (e.mirrored > 1) {
                e.title = uikit::i18n::message("Mirror ({count} displays)", {{"count", std::to_string(e.mirrored)}});
                e.number = 0;
            } else {
                e.title = nameOf(item.connectors.front());
                e.number = numberOf(item.connectors.front());
            }
            e.primary = std::find(item.connectors.begin(), item.connectors.end(), m_primary) != item.connectors.end();
            entries.push_back(std::move(e));
        }
        m_arrangement->setEntries(std::move(entries));
        m_arrangement->setSelected(itemOf(m_selected));
        m_arrangement->setDraggable(!mirrored());
        m_arrangeBox.setHidden(m_choices.size() < 2);
        rebuildBanner();
        rebuildProps();
    }

    void rebuildBanner() {
        m_banner.clear();
        const bool show = m_newDisplay && m_choices.size() > 1 && !desk::kde();
        m_banner.setHidden(!show);
        if (!show) return;
        auto identifyButton = Button("Identify").onClick([this] { identify(); });
        auto dismiss = Button(Icon::Xmark).style(ButtonStyle::Borderless).tooltip("Dismiss").onClick([this] {
            m_newDisplay = false;
            rebuildBanner();
        });
        auto lead = HStack({ui::glyph(Icon::Info, 18, false), Label("New display detected — drag it where it sits on your desk")})
                        .spacing(10)
                        .align(Alignment::Center);
        m_banner.add(ui::section({}, {FormRow(ui::fitRow(lead, {identifyButton, dismiss}))}));
    }

    /// "Cast Screen…" opens FlyPlay, the Control Center widget of Pulsar OS (its extension exports
    /// org.pulsaros.FlyPlay.Shell). Without it: a note when FlyPlay is installed, else gnome-network-displays.
    Element castSection() {
        const bool flyplay = gx::haveProgram("flyplay") && gx::haveProgram("flyplay-daemon");
        const bool network = gx::haveProgram("gnome-network-displays");
        const bool shell = !desk::kde() && gx::hasName(gx::sessionBus(), kFlyPlayShell);
        const bool usable = flyplay || network || shell;
        auto cast = Button("Cast Screen…").disabled(!usable);
        m_castButton = cast.node();
        auto row = FormRow("Cast Screen", cast,
                           usable ? uikit::i18n::tr("Send your screen to a Chromecast")
                                  : uikit::i18n::tr("Install pulsaros-flyplay to cast to a Chromecast"));
        // The caption doubles as the inline note when FlyPlay can't be opened directly.
        std::weak_ptr<LabelView> caption = std::dynamic_pointer_cast<LabelView>(row->children().front()->children().back());
        cast.onClick([caption, flyplay, network] {
            gx::call(gx::sessionBus(), kFlyPlayShell, kFlyPlayPath, kFlyPlayShell, "Open", nullptr,
                     [caption, flyplay, network](gx::Variant, const std::string& error) {
                         if (error.empty()) return;
                         if (flyplay) {
                             if (auto l = caption.lock()) l->setText(uikit::i18n::tr("Open Control Center > FlyPlay to cast"));
                         } else if (network) {
                             gx::run({"gnome-network-displays"}, {});
                         }
                     },
                     5000);
        });
        return ui::section("Wireless Display", {row});
    }

    void updateActionBar() {
        m_actionBar.clear();
        const bool show = !m_choices.empty() && changed();
        m_actionBar.setHidden(!show);
        if (!show) return;
        auto revert = Button("Revert").onClick([this] { reload(); });
        auto applyButton = Button("Apply").style(ButtonStyle::Prominent).onClick([this] { apply(); });
        auto lead = HStack({ui::glyph(Icon::Info, 18, false),
                            VStack({Label("Unapplied display changes").font(TextStyle::Headline),
                                    Label("Changes are kept only if you confirm them.").secondary().font(TextStyle::Subheadline)})
                                .spacing(1)})
                        .spacing(10)
                        .align(Alignment::Center);
        auto column = VStack({ui::section({}, {FormRow(ui::fitRow(lead, {revert, applyButton}))})}).maxWidth(640);
        m_actionBar.add(HStack({Spacer(), column, Spacer()}).spacing(0).padding(Insets(8, 28, 8, 28)));
        m_actionBar.add(Divider());
    }

    void rebuildProps() {
        updateActionBar();
        m_props.clear();
        m_props.setHidden(false);
        if (m_choices.empty()) {
            m_props.add(ui::section({}, {FormRow(Label("No displays are turned on.").secondary())}));
            return;
        }
        const bool several = m_choices.size() > 1;
        const bool mirror = mirrored();
        std::vector<std::string> conns;
        std::vector<std::string> names;
        int selIndex = 0;
        for (const auto& [conn, _] : m_choices) {
            if (conn == m_selected) selIndex = static_cast<int>(conns.size());
            names.push_back(ui::ellipsize(nameOf(conn), 240));
            conns.push_back(conn);
        }

        // Extend / Mirror -------------------------------------------------------------------------------
        if (several && !desk::kde()) {
            std::vector<Element> rows;
            rows.push_back(FormRow("Multiple Displays",
                                   Picker({uikit::i18n::tr("Extend Displays"), uikit::i18n::tr("Mirror Displays")}, mirror ? 1 : 0).onChange([this](int i) { setMirror(i == 1); }),
                                   uikit::i18n::tr("Extend uses each display as more desktop space; Mirror shows the same picture on all")));
            if (mirror) {
                const auto common = mirrorSizes();
                const dl::Size now = [&] {
                    const DisplayMode* m = modeOf(m_selected);
                    return m ? dl::Size{m->width, m->height} : dl::Size{};
                }();
                std::vector<std::string> labels;
                int at = 0;
                for (size_t i = 0; i < common.size(); ++i) {
                    labels.push_back(sizeText(common[i].w, common[i].h));
                    if (common[i] == now) at = static_cast<int>(i);
                }
                rows.push_back(FormRow("Mirror Resolution",
                                       Picker(labels, at).onChange([this, common](int i) {
                                           pickSize(common[static_cast<size_t>(i)].w, common[static_cast<size_t>(i)].h, false);
                                       }),
                                       uikit::i18n::tr("Only resolutions every mirrored display supports")));
                // Shortcuts: take the resolution a given display prefers.
                std::vector<Element> shortcuts;
                for (const auto& conn : conns) {
                    const DisplayMonitor* mon = monitorFor(m_state, conn);
                    if (!mon) continue;
                    dl::Size pref{};
                    for (const auto& md : mon->modes) {
                        if (md.preferred) pref = {md.width, md.height};
                    }
                    if (pref.w == 0 && !mon->modes.empty()) pref = {mon->modes.front().width, mon->modes.front().height};
                    const bool usable = std::find(common.begin(), common.end(), pref) != common.end();
                    auto button = Button(uikit::i18n::message("Use {name}'s Resolution", {{"name", ui::ellipsize(mon->name, 150)}}))
                                      .disabled(!usable || pref == now)
                                      .onClick([this, pref] { pickSize(pref.w, pref.h, false); });
                    if (!usable) button.tooltip("Not every mirrored display supports this resolution");
                    shortcuts.push_back(button);
                }
                rows.push_back(FormRow(ui::flow(shortcuts, 8)));
            }
            m_props.add(ui::section("Display Mode", rows));
        }
        if (mirror) {
            m_props.add(ui::section({}, {FormRow("Display", Picker(names, selIndex).onChange([this, conns](int i) {
                                                     m_selected = conns[static_cast<size_t>(i)];
                                                     rebuildProps();
                                                 }),
                                                 uikit::i18n::tr("Settings for one of the mirrored displays"))}));
        }

        const DisplayMonitor* mon = monitorFor(m_state, m_selected);
        if (!mon) return;
        MonitorChoice& choice = m_choices[m_selected];
        const DisplayMode* mode = modeOf(m_selected);
        if (!mode) return;

        // Resolutions: unique sizes, largest first (a mirror picks from the shared ones above).
        std::vector<std::pair<int, int>> sizes;
        for (const auto& m : mon->modes) {
            if (std::find(sizes.begin(), sizes.end(), std::pair{m.width, m.height}) == sizes.end()) sizes.emplace_back(m.width, m.height);
        }
        std::sort(sizes.begin(), sizes.end(), [](auto a, auto b) { return a.first * a.second > b.first * b.second; });
        std::vector<std::string> sizeNames;
        int sizeIndex = 0;
        for (size_t i = 0; i < sizes.size(); ++i) {
            auto [w, h] = sizes[i];
            std::string n = sizeText(w, h);
            for (const auto& m : mon->modes) {
                if (m.preferred && m.width == w && m.height == h) {
                    n += " — Recommended";
                    break;
                }
            }
            sizeNames.push_back(ui::ellipsize(n, 280));
            if (w == mode->width && h == mode->height) sizeIndex = static_cast<int>(i);
        }
        const bool vrrNow = mode->vrr;
        auto resolution = Picker(sizeNames, sizeIndex).onChange([this, sizes, vrrNow](int i) {
            auto [w, h] = sizes[static_cast<size_t>(i)];
            pickSize(w, h, vrrNow);
        });

        std::vector<double> rates;
        bool hasVrr = false;
        for (const auto& m : mon->modes) {
            if (m.width != mode->width || m.height != mode->height) continue;
            if (m.vrr) hasVrr = true;
            if (std::none_of(rates.begin(), rates.end(), [&](double r) { return std::abs(r - m.refresh) < 0.01; })) rates.push_back(m.refresh);
        }
        std::sort(rates.rbegin(), rates.rend());
        std::vector<std::string> rateNames;
        int rateIndex = 0;
        for (size_t i = 0; i < rates.size(); ++i) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.2f Hz", rates[i]);
            rateNames.emplace_back(buf);
            if (std::abs(rates[i] - mode->refresh) < 0.01) rateIndex = static_cast<int>(i);
        }
        const std::string conn = mon->connector;
        const int mw = mode->width;
        const int mh = mode->height;
        auto refreshPicker = Picker(rateNames, rateIndex).onChange([this, rates, conn, mw, mh, vrrNow](int i) {
            if (const DisplayMonitor* m = monitorFor(m_state, conn)) pickRefresh(*m, mw, mh, rates[static_cast<size_t>(i)], vrrNow);
        });

        // Scales: a mirror set only offers the ones every monitor has.
        std::vector<double> scales = mode->scales;
        if (mirror) {
            std::vector<std::vector<double>> lists;
            for (const auto& c : targets()) {
                if (const DisplayMode* m = modeOf(c)) lists.push_back(m->scales);
            }
            scales = dl::commonValues(lists);
        }
        std::vector<std::string> scaleNames;
        int scaleIndex = 0;
        for (size_t i = 0; i < scales.size(); ++i) {
            scaleNames.push_back(scaleText(scales[i]) + (std::abs(scales[i] - mode->preferredScale) < 0.01 ? " — Recommended" : ""));
            if (std::abs(scales[i] - choice.scale) < 0.01) scaleIndex = static_cast<int>(i);
        }
        auto scale = Picker(scaleNames, scaleIndex).onChange([this, scales](int i) {
            editSelected([&] {
                for (const auto& c : targets()) m_choices[c].scale = scales[static_cast<size_t>(i)];
            });
        });

        // Mutter transforms: 0 normal, 1 = 90°, 2 = 180°, 3 = 270° (counter-clockwise).
        const unsigned transforms[] = {0, 3, 1, 2};
        int orientIndex = 0;
        for (int i = 0; i < 4; ++i) {
            if (transforms[i] == choice.transform) orientIndex = i;
        }
        auto orientation = Picker({"Landscape", "Portrait Right", "Portrait Left", "Landscape (Flipped)"}, orientIndex)
                               .onChange([this, transforms](int i) {
                                   editSelected([&] {
                                       for (const auto& c : targets()) m_choices[c].transform = transforms[i];
                                   });
                               });

        std::vector<Element> rows;
        if (!mirror) rows.push_back(FormRow("Resolution", resolution));
        rows.push_back(FormRow("Refresh Rate", refreshPicker));
        if (hasVrr) {
            rows.push_back(FormRow("Variable Refresh Rate", Toggle("", mode->vrr).onChange([this, conn, mw, mh, rate = mode->refresh](bool on) {
                                       if (const DisplayMonitor* m = monitorFor(m_state, conn)) pickRefresh(*m, mw, mh, rate, on);
                                   }),
                                   "Lets the display follow the frame rate of games and video"));
        }
        rows.push_back(FormRow("Scale", scale));
        rows.push_back(FormRow("Orientation", orientation));
        if (several && !mirror) {
            const bool isMain = m_selected == m_primary;
            rows.push_back(FormRow("Main Display",
                                   isMain ? Element(Label("This is the main display").secondary())
                                          : Element(Button("Use as Main Display").onClick([this] {
                                                m_primary = m_selected;
                                                refresh();
                                            })),
                                   uikit::i18n::tr("The main display shows the top bar and new windows")));
        }
        m_props.add(ui::hero(Icon::Display, theme().colors.blue,
                             ui::ellipsize(mirror ? mon->name : nameOf(m_selected), 300, TextStyle::Title2),
                             ui::ellipsize(mon->builtin ? "Built-in display · " + mon->connector : mon->connector, 300, TextStyle::Callout)));
        m_props.add(ui::section("Display", rows));
    }

    // Brightness -------------------------------------------------------------------------------------

    [[nodiscard]] float readBrightness() const {
        auto readInt = [](const fs::path& p) {
            std::ifstream in(p);
            long v = 0;
            in >> v;
            return v;
        };
        const long cur = readInt(fs::path("/sys/class/backlight") / m_backlight / "brightness");
        return m_maxBrightness > 0 ? 100.0f * static_cast<float>(cur) / static_cast<float>(m_maxBrightness) : 0;
    }

    Element brightnessSection() {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator("/sys/class/backlight", ec)) {
            std::ifstream in(e.path() / "max_brightness");
            long max = 0;
            in >> max;
            if (max > m_maxBrightness) {
                m_maxBrightness = max;
                m_backlight = e.path().filename().string();
            }
        }
        if (m_backlight.empty()) return Element();
        m_brightness = Slider(readBrightness(), 1, 100).width(260);
        m_brightness.onChange([this](float pct) {
            // logind lets the active session set its backlight without root.
            const auto value = static_cast<guint32>(std::lround(pct / 100.0f * static_cast<float>(m_maxBrightness)));
            gx::perform(gx::systemBus(), "org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                        "org.freedesktop.login1.Session", "SetBrightness",
                        g_variant_new("(ssu)", "backlight", m_backlight.c_str(), std::max<guint32>(1, value)));
        });
        std::vector<Element> rows{FormRow("Brightness", HStack({ui::glyph(Icon::Sun, 14), m_brightness, ui::glyph(Icon::Sun, 20)})
                                                            .spacing(8)
                                                            .align(Alignment::Center))};
        gx::Key ambient("org.gnome.settings-daemon.plugins.power", "ambient-enabled");
        // Only offered when iio-sensor-proxy reports a light sensor, like GNOME Settings.
        auto sensor = gx::property(gx::systemBus(), "net.hadess.SensorProxy", "/net/hadess/SensorProxy", "net.hadess.SensorProxy",
                                   "HasAmbientLight");
        if (!desk::kde() && ambient && sensor && g_variant_get_boolean(sensor.get()))
            rows.push_back(ui::toggleRow("Automatic Brightness", ambient, "Adjusts to the light around you"));
        return ui::section("Brightness", rows);
    }

    Element nightLightSection() {
        constexpr const char* kColor = "org.gnome.settings-daemon.plugins.color";
        std::vector<ui::Option> hours;
        for (int h = 0; h < 48; ++h) {
            char buf[16];
            std::snprintf(buf, sizeof buf, "%02d:%02d", h / 2, (h % 2) * 30);
            char value[16];
            *std::to_chars(value, value + sizeof value - 1, h / 2.0).ptr = '\0';  // GSettings double: dot in every locale
            hours.push_back({buf, value});
        }
        gx::Key automatic(kColor, "night-light-schedule-automatic");
        auto from = ui::pickerRow("From", gx::Key(kColor, "night-light-schedule-from"), hours);
        auto to = ui::pickerRow("To", gx::Key(kColor, "night-light-schedule-to"), hours);
        auto sync = [automatic, from, to] {
            from.node()->setDisabled(automatic.getBool());
            to.node()->setDisabled(automatic.getBool());
        };
        sync();
        automatic.watch(sync);
        return ui::section("Night Light",
                           {ui::toggleRow("Night Light", gx::Key(kColor, "night-light-enabled"),
                                          "Makes the screen warmer to reduce eye strain at night"),
                            ui::pickerRow("Schedule", automatic, {{"Sunset to Sunrise", "true"}, {"Manual Schedule", "false"}}),
                            from, to,
                            ui::sliderRow("Color Temperature", gx::Key(kColor, "night-light-temperature"), 1700, 4700, 100,
                                          "Left is warmer")});
    }

    Element energySection() {
        if (desk::kde()) return Element();
        return ui::section("Screen Sleep & Energy Saving",
                           {ui::pickerRow("Turn display off after", gx::Key("org.gnome.desktop.session", "idle-delay"),
                                         {{"1 minute", "60"}, {"2 minutes", "120"}, {"3 minutes", "180"},
                                          {"5 minutes", "300"}, {"10 minutes", "600"}, {"15 minutes", "900"},
                                          {"30 minutes", "1800"}, {"Never", "0"}},
                                         "Turns off the display to save power when not in use"),
                            ui::toggleRow("Dim screen when inactive", gx::Key(kPowerPlugin, "idle-dim"),
                                          "Slightly dims brightness before turning the screen off"),
                            suspendRow("Automatic Suspend When Inactive", "sleep-inactive-ac")});
    }

    struct KeepPrompt {
        int seconds = 20;
        bool decided = false;
        std::vector<LogicalConfig> previous;
        Label label = Label("Reverting in 20 seconds.").secondary().font(TextStyle::Subheadline);
        std::weak_ptr<PopoverView> popover;
    };
    struct PreMirror {
        std::vector<Item> items;
        std::map<std::string, MonitorChoice> choices;
    };

    App& m_app;
    Element m_anchor;
    DisplayState m_state;
    std::map<std::string, MonitorChoice> m_choices;
    std::map<std::string, MonitorChoice> m_original;
    std::vector<LogicalConfig> m_originalConfig;
    std::vector<Item> m_items;
    std::optional<PreMirror> m_preMirror;
    std::string m_primary;
    std::string m_selected;
    std::vector<std::string> m_ids;
    bool m_haveIds = false;
    bool m_newDisplay = false;
    unsigned m_identifyToken = 0;
    std::weak_ptr<ButtonView> m_castButton;
    Arrangement m_arrangement;
    VStack m_actionBar = VStack({}).spacing(0);
    VStack m_banner = VStack({}).spacing(0);
    VStack m_arrangeBox = VStack({}).spacing(0);
    VStack m_props = VStack({}).spacing(22);
    VStack m_body = VStack({}).spacing(22);
    std::string m_backlight;
    long m_maxBrightness = 0;
    Slider m_brightness{0, 0, 1};
    gx::Debounce m_kscreenChanged{0.3, [this] { reload(); }};
};

}  // namespace

Element displaysPanel(Context& ctx) {
    auto panel = std::make_shared<DisplaysPanel>(ctx.app, ctx.anchor);
    panel->reload();
    if (ctx.demo == "cast") ctx.app.after(0.3, [p = panel.get()] { p->demoCast(); });
    if (ctx.demo == "keep") ctx.app.after(0.6, [p = panel.get()] { p->demoKeepPrompt(); });
    if (ctx.demo == "mirror") ctx.app.after(0.3, [p = panel.get()] { p->demoMirror(); });
    if (ctx.demo == "mirror-apply")
        ctx.app.after(0.3, [p = panel.get()] {
            p->demoMirror();
            p->demoValidate();
        });
    if (ctx.demo == "validate") ctx.app.after(0.3, [p = panel.get()] { p->demoValidate(); });
    if (ctx.demo == "banner") ctx.app.after(0.3, [p = panel.get()] { p->demoNewDisplay(); });
    ctx.onShown.emplace("displays", [p = panel.get()] { p->refreshBrightness(); });
    auto page = ui::page(panel->sections(), panel);
    // The pending-changes bar sits above the scrolling page so it is always in view.
    return VStack({panel->actionBar(), page}).spacing(0);
}

// Sound -----------------------------------------------------------------------------------------------------

namespace {

struct AudioDevice {
    int index = -1;
    std::string name;
    std::string description;
    bool mute = false;
    int volume = 0;  ///< percent, loudest channel
    int channels = 0;
    double balance = 0;
    std::vector<std::pair<std::string, std::string>> ports;  ///< name, description
    std::string activePort;
};

struct AudioStream {
    int index = -1;
    std::string app;
    std::string media;
    bool mute = false;
    int volume = 0;
};

int volumePercent(const json::Value& volume) {
    int best = 0;
    for (const auto& [_, ch] : volume.object()) best = std::max(best, std::atoi(ch["value_percent"].string().c_str()));
    return best;
}

std::vector<AudioDevice> parseDevices(const std::string& text, bool sources) {
    std::vector<AudioDevice> out;
    const json::Value root = json::Value::parse(text);
    for (const auto& d : root.array()) {
        // Monitors of outputs are not microphones.
        if (sources && d["properties"]["device.class"].string() == "monitor") continue;
        AudioDevice a;
        a.index = static_cast<int>(d["index"].number(-1));
        a.name = d["name"].string();
        a.description = d["description"].str(a.name);
        a.mute = d["mute"].boolean();
        a.volume = volumePercent(d["volume"]);
        a.channels = static_cast<int>(d["volume"].object().size());
        a.balance = d["balance"].number();
        for (const auto& p : d["ports"].array()) {
            if (p["availability"].string() == "not available") continue;
            std::string desc = p["description"].str(p["name"].string());
            if (desc == "(null)") desc = p["name"].string();
            a.ports.emplace_back(p["name"].string(), desc);
        }
        a.activePort = d["active_port"].string();
        out.push_back(std::move(a));
    }

    if (out.empty()) {
        auto plainRes = gx::runSync({"pactl", "list", sources ? "sources" : "sinks"});
        if (!plainRes.out.empty()) {
            AudioDevice cur;
            for (const auto& rawLine : ui::split(plainRes.out, '\n')) {
                std::string line = ui::trim(rawLine);
                if (line.rfind(sources ? "Source #" : "Sink #", 0) == 0) {
                    if (!cur.name.empty()) out.push_back(std::move(cur));
                    cur = AudioDevice{};
                } else if (line.rfind("Name: ", 0) == 0) {
                    cur.name = ui::trim(line.substr(6));
                } else if (line.rfind("Description: ", 0) == 0) {
                    cur.description = ui::trim(line.substr(13));
                } else if (line.rfind("Mute: ", 0) == 0) {
                    cur.mute = (line.find("yes") != std::string::npos);
                } else if (line.find('%') != std::string::npos && line.find("Volume:") != std::string::npos) {
                    auto p = line.find('%');
                    auto start = line.rfind('/', p);
                    if (start != std::string::npos) {
                        cur.volume = std::atoi(ui::trim(line.substr(start + 1, p - start - 1)).c_str());
                    }
                }
            }
            if (!cur.name.empty()) out.push_back(std::move(cur));
        }
    }

    if (out.empty()) {
        auto wpRes = gx::runSync({"wpctl", "status"});
        bool inSection = false;
        for (const auto& rawLine : ui::split(wpRes.out, '\n')) {
            std::string line = ui::trim(rawLine);
            if (line.find(sources ? "Sources:" : "Sinks:") != std::string::npos) {
                inSection = true;
                continue;
            }
            if (inSection) {
                if (line.find("Filters:") != std::string::npos || line.find("Streams:") != std::string::npos || line.find("Video") != std::string::npos) {
                    inSection = false;
                    break;
                }
                auto dot = line.find('.');
                auto volPos = line.find("[vol:");
                if (dot != std::string::npos && volPos != std::string::npos && volPos > dot) {
                    AudioDevice a;
                    std::string idStr = ui::trim(line.substr(0, dot));
                    if (idStr.find('*') != std::string::npos) idStr = ui::trim(idStr.substr(idStr.find('*') + 1));
                    a.index = std::atoi(idStr.c_str());
                    a.name = idStr;
                    a.description = ui::trim(line.substr(dot + 1, volPos - dot - 1));
                    auto volEnd = line.find(']', volPos);
                    if (volEnd != std::string::npos) {
                        float v = std::atof(ui::trim(line.substr(volPos + 5, volEnd - volPos - 5)).c_str());
                        a.volume = static_cast<int>(std::lround(v * 100.0f));
                    }
                    out.push_back(std::move(a));
                }
            }
        }
    }

    return out;
}

std::vector<AudioStream> parseStreams(const std::string& text) {
    std::vector<AudioStream> out;
    const json::Value root = json::Value::parse(text);
    for (const auto& d : root.array()) {
        AudioStream s;
        s.index = static_cast<int>(d["index"].number(-1));
        const auto& props = d["properties"];
        s.app = props["application.name"].str(props["application.process.binary"].str("Unknown App"));
        s.media = props["media.name"].string();
        s.mute = d["mute"].boolean();
        s.volume = volumePercent(d["volume"]);
        out.push_back(std::move(s));
    }
    std::sort(out.begin(), out.end(), [](const AudioStream& a, const AudioStream& b) { return a.index < b.index; });
    return out;
}

std::vector<std::string> pactl(std::initializer_list<std::string> args) {
    std::vector<std::string> v{"pactl"};
    v.insert(v.end(), args);
    return v;
}

/// Runs at most one pactl at a time per control and coalesces slider drags into the latest value.
class Throttle {
public:
    void run(std::vector<std::string> argv) {
        if (m_busy) {
            m_next = std::move(argv);
            return;
        }
        m_busy = true;
        gx::run(argv, [this](const gx::ProcessResult&) {
            m_busy = false;
            if (m_next) {
                auto a = std::move(*m_next);
                m_next.reset();
                run(std::move(a));
            }
        });
    }

private:
    bool m_busy = false;
    std::optional<std::vector<std::string>> m_next;
};

/// Volume slider + mute button for one device or stream; updated in place so drags aren't interrupted.
class VolumeControl {
public:
    VolumeControl(std::function<std::vector<std::string>(int)> setVolume, std::function<std::vector<std::string>()> toggleMute)
        : m_setVolume(std::move(setVolume)), m_toggleMute(std::move(toggleMute)) {
        m_slider.onChange([this](float v) {
            int vol = static_cast<int>(std::lround(v));
            m_percent.setText(std::to_string(vol) + "%");
            m_lastUserChange = std::chrono::steady_clock::now();
            m_throttle.run(m_setVolume(vol));
        });
        m_mute.onClick([this] { gx::run(m_toggleMute()); });
    }
    void update(int volume, bool mute, float max) {
        m_slider->setRange(0, max);
        auto now = std::chrono::steady_clock::now();
        bool userInteractedRecently =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastUserChange).count() < 600;
        if (!m_slider->isPressed() && !userInteractedRecently) {
            m_slider->setValue(static_cast<float>(volume));
            m_percent.setText(std::to_string(volume) + "%");
        }
        m_mute->setIcon(mute ? Icon::SpeakerSlash : Icon::Speaker);
        m_slider.setDisabled(mute);
    }
    [[nodiscard]] Element element() const {
        return HStack({m_mute, m_slider, m_percent}).spacing(8).align(Alignment::Center);
    }

private:
    std::function<std::vector<std::string>(int)> m_setVolume;
    std::function<std::vector<std::string>()> m_toggleMute;
    Throttle m_throttle;
    Slider m_slider = Slider(0, 0, 100).width(200);
    Label m_percent = Label("0%").font(TextStyle::Caption).secondary().width(38);
    Button m_mute = Button(Icon::Speaker).style(ButtonStyle::Borderless).tooltip("Mute");
    std::chrono::steady_clock::time_point m_lastUserChange{};
};

class SoundPanel {
public:
    SoundPanel() {
        m_outputPicker.onChange([this](int i) { choose(m_outputs, i, "set-default-sink"); });
        m_inputPicker.onChange([this](int i) { choose(m_inputs, i, "set-default-source"); });
        m_outputPort.onChange([this](int i) { choosePort(m_outputs, m_defaultSink, i, "set-sink-port"); });
        m_inputPort.onChange([this](int i) { choosePort(m_inputs, m_defaultSource, i, "set-source-port"); });
        m_balance.onChange([this](float b) { setBalance(b); });
        m_overAmplify.watch([this] { refresh(); });

        m_testSound.onClick([this] {
            gx::background([] {
                if (gx::haveProgram("canberra-gtk-play")) {
                    (void)gx::runSync({"canberra-gtk-play", "-i", "audio-channel-front-left", "-d", "Front Left"});
                    (void)gx::runSync({"canberra-gtk-play", "-i", "audio-channel-front-right", "-d", "Front Right"});
                } else if (gx::haveProgram("paplay")) {
                    (void)gx::runSync({"paplay", "/usr/share/sounds/freedesktop/stereo/complete.oga"});
                }
            });
        });

        m_testMic.onClick([this] {
            gx::background([this] {
                gx::toUi([this] {
                    m_testMic.setTitle(uikit::uiText("Recording..."));
                    m_testMic.setDisabled(true);
                });
                std::string tmpWav = "/tmp/pulsar_mic_test.wav";
                std::remove(tmpWav.c_str());
                (void)gx::runSync({"timeout", "2", "parecord", "--file-format=wav", tmpWav});
                gx::toUi([this] {
                    m_testMic.setTitle(uikit::uiText("Playing..."));
                });
                (void)gx::runSync({"paplay", tmpWav});
                std::remove(tmpWav.c_str());
                gx::toUi([this] {
                    m_testMic.setTitle(uikit::uiText("Test Microphone"));
                    m_testMic.setDisabled(false);
                });
            });
        });

        // Synchronous initial load so pickers and sliders are populated immediately
        refreshSync();

        gx::stream({"pactl", "subscribe"}, [changed = m_changed](const std::string& line) mutable {
            // Ignore client connection/disconnection and sink-input events to prevent infinite self-trigger loops
            if (line.find(" on client ") != std::string::npos || line.find(" on sink-input ") != std::string::npos)
                return;
            if (line.find(" on sink ") != std::string::npos || line.find(" on source ") != std::string::npos ||
                line.find(" on server ") != std::string::npos || line.find(" on card ") != std::string::npos)
                changed();
        });
    }

    std::vector<Element> sections() {
        return {
            ui::section("Output", {FormRow("Output Device", m_outputPicker), m_outputPortRow, FormRow("Volume", m_outputVolume.element()),
                                   m_balanceRow, FormRow("Sound Test", m_testSound)}),
            ui::section("Input", {FormRow("Input Device", m_inputPicker), m_inputPortRow, FormRow("Volume", m_inputVolume.element()),
                                  FormRow("Microphone Test", m_testMic)}),
            m_apps.element(),
            desk::kde() ? kde::soundsSection() :
            ui::section("Sounds", {ui::toggleRow("Alert Sounds", gx::Key("org.gnome.desktop.sound", "event-sounds")),
                                   ui::toggleRow("Input Feedback Sounds", gx::Key("org.gnome.desktop.sound", "input-feedback-sounds")),
                                   ui::toggleRow("Over-Amplification", m_overAmplify,
                                                 "Allows raising the volume above 100%; may distort the sound")}),
        };
    }

    void refreshSync() {
        auto sinkRes = gx::runSync({"pactl", "get-default-sink"});
        auto sourceRes = gx::runSync({"pactl", "get-default-source"});
        auto sinksRes = gx::runSync({"pactl", "-f", "json", "list", "sinks"});
        auto sourcesRes = gx::runSync({"pactl", "-f", "json", "list", "sources"});
        auto streamsRes = gx::runSync({"pactl", "-f", "json", "list", "sink-inputs"});

        std::string defSink = ui::trim(sinkRes.out);
        std::string defSource = ui::trim(sourceRes.out);
        if (!defSink.empty()) m_defaultSink = defSink;
        if (!defSource.empty()) m_defaultSource = defSource;

        auto outputs = parseDevices(sinksRes.out, false);
        if (!outputs.empty()) m_outputs = std::move(outputs);
        auto inputs = parseDevices(sourcesRes.out, true);
        if (!inputs.empty()) m_inputs = std::move(inputs);

        if (m_defaultSink.empty() && !m_outputs.empty()) m_defaultSink = m_outputs.front().name;
        if (m_defaultSource.empty() && !m_inputs.empty()) m_defaultSource = m_inputs.front().name;

        update(parseStreams(streamsRes.out));
    }

    void refresh() {
        gx::background([this] {
            auto sinkRes = gx::runSync({"pactl", "get-default-sink"});
            auto sourceRes = gx::runSync({"pactl", "get-default-source"});
            auto sinksRes = gx::runSync({"pactl", "-f", "json", "list", "sinks"});
            auto sourcesRes = gx::runSync({"pactl", "-f", "json", "list", "sources"});
            auto streamsRes = gx::runSync({"pactl", "-f", "json", "list", "sink-inputs"});

            std::string defSink = ui::trim(sinkRes.out);
            std::string defSource = ui::trim(sourceRes.out);
            auto outputs = parseDevices(sinksRes.out, false);
            auto inputs = parseDevices(sourcesRes.out, true);
            auto streams = parseStreams(streamsRes.out);

            gx::toUi([this, defSink = std::move(defSink), defSource = std::move(defSource),
                      outputs = std::move(outputs), inputs = std::move(inputs),
                      streams = std::move(streams)]() mutable {
                if (!defSink.empty()) m_defaultSink = std::move(defSink);
                if (!defSource.empty()) m_defaultSource = std::move(defSource);
                if (!outputs.empty()) m_outputs = std::move(outputs);
                if (!inputs.empty()) m_inputs = std::move(inputs);
                if (m_defaultSink.empty() && !m_outputs.empty()) m_defaultSink = m_outputs.front().name;
                if (m_defaultSource.empty() && !m_inputs.empty()) m_defaultSource = m_inputs.front().name;
                update(std::move(streams));
            });
        });
    }

private:
    static const AudioDevice* find(const std::vector<AudioDevice>& list, const std::string& name) {
        for (const auto& d : list) {
            if (d.name == name) return &d;
        }
        return nullptr;
    }

    void choose(const std::vector<AudioDevice>& list, int i, const char* command) {
        if (i < 0 || i >= static_cast<int>(list.size())) return;
        const auto& dev = list[static_cast<size_t>(i)];
        if (std::string(command) == "set-default-sink") {
            m_defaultSink = dev.name;
            m_outputVolume.update(dev.volume, dev.mute, 100);
        } else if (std::string(command) == "set-default-source") {
            m_defaultSource = dev.name;
            m_inputVolume.update(dev.volume, dev.mute, 100);
        }
        gx::run(pactl({command, dev.name}));
    }

    void choosePort(const std::vector<AudioDevice>& list, const std::string& device, int i, const char* command) {
        const AudioDevice* d = find(list, device);
        if (!d || i < 0 || i >= static_cast<int>(d->ports.size())) return;
        gx::run(pactl({command, d->name, d->ports[static_cast<size_t>(i)].first}));
    }

    void setBalance(float b) {
        const AudioDevice* d = find(m_outputs, m_defaultSink);
        if (!d || d->channels != 2) return;
        const double v = d->volume;
        const int left = static_cast<int>(std::lround(v * (1 - std::max(0.0f, b))));
        const int right = static_cast<int>(std::lround(v * (1 + std::min(0.0f, b))));
        m_balanceThrottle.run(pactl({"set-sink-volume", d->name, std::to_string(left) + "%", std::to_string(right) + "%"}));
    }

    static void fillPicker(Picker& picker, const std::vector<AudioDevice>& list, const std::string& current) {
        std::vector<std::string> names;
        int sel = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            std::string desc = list[i].description.empty() ? list[i].name : list[i].description;
            names.push_back(desc);
            if (list[i].name == current) sel = static_cast<int>(i);
        }
        if (names.empty()) {
            names.push_back("No Devices");
            picker->setOptions(names);
            picker->setSelected(0);
            picker.setDisabled(true);
        } else {
            picker->setOptions(names);
            picker->setSelected(sel);
            picker.setDisabled(false);
        }
        picker->invalidate();
    }

    static void fillPorts(Picker& picker, FormRow& row, const AudioDevice* d) {
        if (!d || d->ports.size() < 2) {
            row.setHidden(true);
            return;
        }
        row.setHidden(false);
        std::vector<std::string> names;
        int sel = 0;
        for (size_t i = 0; i < d->ports.size(); ++i) {
            names.push_back(d->ports[i].second);
            if (d->ports[i].first == d->activePort) sel = static_cast<int>(i);
        }
        picker->setOptions(names);
        picker->setSelected(sel);
    }

    void update(std::vector<AudioStream> streams) {
        const float max = m_overAmplify.getBool() ? 150.0f : 100.0f;
        fillPicker(m_outputPicker, m_outputs, m_defaultSink);
        fillPicker(m_inputPicker, m_inputs, m_defaultSource);
        const AudioDevice* out = find(m_outputs, m_defaultSink);
        const AudioDevice* in = find(m_inputs, m_defaultSource);
        fillPorts(m_outputPort, m_outputPortRow, out);
        fillPorts(m_inputPort, m_inputPortRow, in);
        if (out) {
            m_outputVolume.update(out->volume, out->mute, max);
        }
        if (in) {
            m_inputVolume.update(in->volume, in->mute, max);
        }
        m_balanceRow.setHidden(!out || out->channels != 2);
        if (out && !m_balance->isPressed()) m_balance->setValue(static_cast<float>(out->balance));

        // Rebuild app rows only when the set of streams changes; otherwise update in place.
        std::vector<int> ids;
        for (const auto& s : streams) ids.push_back(s.index);
        if (ids != m_streamIds) {
            m_streamIds = ids;
            m_streamControls.clear();
            std::vector<Element> rows;
            for (const auto& s : streams) {
                const std::string idx = std::to_string(s.index);
                auto control = std::make_unique<VolumeControl>(
                    [idx](int v) { return pactl({"set-sink-input-volume", idx, std::to_string(v) + "%"}); },
                    [idx] { return pactl({"set-sink-input-mute", idx, "toggle"}); });
                auto title = VStack({Label(s.app).lineLimit(1)}).spacing(1);
                if (!s.media.empty() && s.media != s.app) title.add(Label(s.media).font(TextStyle::Subheadline).secondary().lineLimit(1).maxWidth(200));
                rows.push_back(FormRow(HStack({ui::appTile(s.app), title, Spacer(), control->element()}).spacing(10).align(Alignment::Center)));
                m_streamControls.push_back(std::move(control));
            }
            m_apps.setRows(rows);
        }
        for (size_t i = 0; i < streams.size() && i < m_streamControls.size(); ++i)
            m_streamControls[i]->update(streams[i].volume, streams[i].mute, max);
    }

    std::string m_defaultSink;
    std::string m_defaultSource;
    std::vector<AudioDevice> m_outputs;
    std::vector<AudioDevice> m_inputs;
    std::vector<int> m_streamIds;
    std::vector<std::unique_ptr<VolumeControl>> m_streamControls;
    gx::Key m_overAmplify = desk::kde() ? kcfg::key("plasmaparc", "General", "RaiseMaximumVolume", "b", "false")
                                        : gx::Key("org.gnome.desktop.sound", "allow-volume-above-100-percent");
    gx::Debounce m_changed{0.15, [this] { refresh(); }};
    Picker m_outputPicker = Picker(std::vector<std::string>{"—"}, 0).width(260);
    Picker m_inputPicker = Picker(std::vector<std::string>{"—"}, 0).width(260);
    Picker m_outputPort = Picker(std::vector<std::string>{"—"}, 0).width(260);
    Picker m_inputPort = Picker(std::vector<std::string>{"—"}, 0).width(260);
    FormRow m_outputPortRow{"Output Port", m_outputPort};
    FormRow m_inputPortRow{"Input Port", m_inputPort};
    VolumeControl m_outputVolume{
        [this](int v) {
            std::string target = m_defaultSink.empty() ? "@DEFAULT_SINK@" : m_defaultSink;
            return pactl({"set-sink-volume", target, std::to_string(v) + "%"});
        },
        [this] {
            std::string target = m_defaultSink.empty() ? "@DEFAULT_SINK@" : m_defaultSink;
            return pactl({"set-sink-mute", target, "toggle"});
        }};
    VolumeControl m_inputVolume{
        [this](int v) {
            std::string target = m_defaultSource.empty() ? "@DEFAULT_SOURCE@" : m_defaultSource;
            return pactl({"set-source-volume", target, std::to_string(v) + "%"});
        },
        [this] {
            std::string target = m_defaultSource.empty() ? "@DEFAULT_SOURCE@" : m_defaultSource;
            return pactl({"set-source-mute", target, "toggle"});
        }};
    Slider m_balance = Slider(0, -1, 1).width(240).step(0.05f);
    FormRow m_balanceRow{"Balance", HStack({Label("L").secondary(), m_balance, Label("R").secondary()}).spacing(6).align(Alignment::Center)};
    Button m_testSound = Button(uikit::uiText("Test Speakers"));
    Button m_testMic = Button(uikit::uiText("Test Microphone"));
    Throttle m_balanceThrottle;
    ui::DynamicSection m_apps{"Apps", "No apps are playing sound."};
};

}  // namespace

Element soundPanel(Context& ctx) {
    if (!gx::haveProgram("pactl"))
        return ui::unavailable(Icon::Speaker, "Sound Settings Aren't Available",
                               "Install pactl (pulseaudio-utils or pipewire-pulse) to control audio devices.");
    auto panel = std::make_shared<SoundPanel>();
    ctx.onShown.emplace("sound", [p = panel.get()] { p->refresh(); });
    return ui::page(panel->sections(), panel);
}

// Power ------------------------------------------------------------------------------------------------------

namespace {

constexpr const char* kUPower = "org.freedesktop.UPower";
constexpr const char* kUPowerDevice = "org.freedesktop.UPower.Device";

std::string hoursMinutes(std::int64_t seconds) {
    const std::int64_t h = seconds / 3600;
    const std::int64_t m = (seconds % 3600) / 60;
    if (h == 0) return std::to_string(m) + " min";
    return std::to_string(h) + " h " + std::to_string(m) + " min";
}

const char* stateName(std::int64_t state) {
    switch (state) {
        case 1: return "Charging";
        case 2: return "Discharging";
        case 3: return "Empty";
        case 4: return "Fully charged";
        case 5: return "Not charging";
        case 6: return "Discharging";
        default: return "Unknown";
    }
}

class PowerPanel {
public:
    PowerPanel() {
        auto changed = m_changed;
        gx::subscribe(gx::systemBus(), kUPower, "org.freedesktop.DBus.Properties", "PropertiesChanged", nullptr,
                      [changed](const std::string&, const std::string&, GVariant*) mutable { changed(); });
        gx::subscribe(gx::systemBus(), kUPower, kUPower, nullptr, nullptr,
                      [changed](const std::string&, const std::string&, GVariant*) mutable { changed(); });
        for (const char* name : {"org.freedesktop.UPower.PowerProfiles", "net.hadess.PowerProfiles"}) {
            if (gx::hasName(gx::systemBus(), name) && gx::property(gx::systemBus(), name, profilesPath(name), name, "ActiveProfile")) {
                m_profiles = name;
                break;
            }
        }
        if (!m_profiles.empty()) {
            gx::subscribe(gx::systemBus(), m_profiles.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged", nullptr,
                          [changed](const std::string&, const std::string&, GVariant*) mutable { changed(); });
        }
    }

    std::vector<Element> sections() {
        std::vector<Element> out{m_battery.element()};
        if (!m_profiles.empty()) out.push_back(m_modeSection);
        out.push_back(m_devices.element());
        if (desk::kde()) {
            for (auto& sec : kde::powerSections()) out.push_back(sec);
            return out;
        }
        out.push_back(ui::section("Power Saving",
                                  {ui::toggleRow("Dim Screen", gx::Key(kPowerPlugin, "idle-dim"), "Reduces brightness after a short time of inactivity"),
                                   ui::pickerRow("Screen Blank", gx::Key("org.gnome.desktop.session", "idle-delay"),
                                                 {{"1 minute", "60"}, {"2 minutes", "120"}, {"3 minutes", "180"}, {"4 minutes", "240"},
                                                  {"5 minutes", "300"}, {"8 minutes", "480"}, {"10 minutes", "600"},
                                                  {"12 minutes", "720"}, {"15 minutes", "900"}, {"Never", "0"}},
                                                 "Turns the screen off after this much inactivity"),
                                   ui::toggleRow("Automatic Power Saver", gx::Key(kPowerPlugin, "power-saver-profile-on-low-battery"),
                                                 "Turns on power saver mode when the battery is low")}));
        out.push_back(ui::section("Suspend & Power Button",
                                  {suspendRow("Automatic Suspend on Battery", "sleep-inactive-battery"),
                                   suspendRow("Automatic Suspend When Plugged In", "sleep-inactive-ac"),
                                   ui::pickerRow("Power Button Behavior", gx::Key(kPowerPlugin, "power-button-action"),
                                                 {{"Suspend", "suspend"}, {"Power Off", "interactive"}, {"Hibernate", "hibernate"},
                                                  {"Nothing", "nothing"}}),
                                   ui::toggleRow("Show Battery Percentage", gx::Key("org.gnome.desktop.interface", "show-battery-percentage"),
                                                 "In the top bar")}));
        return out;
    }

    void refresh() {
        refreshBattery();
        refreshDevices();
        refreshProfiles();
    }

private:
    static const char* profilesPath(const std::string& name) {
        return name == "net.hadess.PowerProfiles" ? "/net/hadess/PowerProfiles" : "/org/freedesktop/UPower/PowerProfiles";
    }

    void refreshBattery() {
        auto d = gx::properties(gx::systemBus(), kUPower, "/org/freedesktop/UPower/devices/DisplayDevice", kUPowerDevice);
        if (!d || !gx::lookupBool(d.get(), "IsPresent")) {
            m_battery.setTitle({});
            m_battery.setRows({FormRow(HStack({ui::tile(Icon::Bolt, theme().colors.green, 28),
                                               Label("This computer runs on external power.").secondary()})
                                           .spacing(10)
                                           .align(Alignment::Center))});
            return;
        }
        const double pct = gx::lookupDouble(d.get(), "Percentage");
        const auto state = gx::lookupInt(d.get(), "State");
        std::string detail = stateName(state);
        if (state == 2 || state == 6) {
            if (auto t = gx::lookupInt(d.get(), "TimeToEmpty"); t > 0) detail += " · " + hoursMinutes(t) + " remaining";
        } else if (state == 1) {
            if (auto t = gx::lookupInt(d.get(), "TimeToFull"); t > 0) detail += " · full in " + hoursMinutes(t);
        }
        char buf[16];
        std::snprintf(buf, sizeof buf, "%.0f%%", pct);
        std::vector<Element> rows{FormRow(HStack({ui::batteryIcon(pct / 100, state == 1 || state == 4, 36),
                                                  VStack({Label(buf).font(TextStyle::Title3), Label(detail).secondary().font(TextStyle::Subheadline)}).spacing(1)})
                                              .spacing(12)
                                              .align(Alignment::Leading))};
        // Health and charge limiting come from the laptop battery itself.
        auto list = gx::callSync(gx::systemBus(), kUPower, "/org/freedesktop/UPower", kUPower, "EnumerateDevices", nullptr, "(ao)");
        if (list) {
            gx::Variant paths(g_variant_get_child_value(list.get(), 0));
            GVariantIter it;
            g_variant_iter_init(&it, paths.get());
            const char* path = nullptr;
            while (g_variant_iter_next(&it, "&o", &path)) {
                auto b = gx::properties(gx::systemBus(), kUPower, path, kUPowerDevice);
                if (!b || gx::lookupInt(b.get(), "Type") != 2 || !gx::lookupBool(b.get(), "PowerSupply")) continue;
                const double full = gx::lookupDouble(b.get(), "EnergyFull");
                const double design = gx::lookupDouble(b.get(), "EnergyFullDesign");
                if (design > 0) {
                    std::snprintf(buf, sizeof buf, "%.0f%%", std::min(100.0, 100 * full / design));
                    rows.push_back(ui::infoRow("Battery Health", buf));
                }
                if (auto cycles = gx::lookupInt(b.get(), "ChargeCycles", -1); cycles > 0) rows.push_back(ui::infoRow("Charge Cycles", std::to_string(cycles)));
                if (gx::lookupBool(b.get(), "ChargeThresholdSupported")) {
                    const std::string p = path;
                    rows.push_back(FormRow("Preserve Battery Health",
                                           Toggle("", gx::lookupBool(b.get(), "ChargeThresholdEnabled")).onChange([p](bool on) {
                                               gx::perform(gx::systemBus(), kUPower, p.c_str(), kUPowerDevice, "EnableChargeThreshold",
                                                           g_variant_new("(b)", on));
                                           }),
                                           "Stops charging before full to slow battery wear"));
                }
                break;
            }
        }
        m_battery.setTitle("Battery");
        m_battery.setRows(rows);
    }

    void refreshDevices() {
        std::vector<Element> rows;
        auto list = gx::callSync(gx::systemBus(), kUPower, "/org/freedesktop/UPower", kUPower, "EnumerateDevices", nullptr, "(ao)");
        if (list) {
            gx::Variant paths(g_variant_get_child_value(list.get(), 0));
            GVariantIter it;
            g_variant_iter_init(&it, paths.get());
            const char* path = nullptr;
            while (g_variant_iter_next(&it, "&o", &path)) {
                auto b = gx::properties(gx::systemBus(), kUPower, path, kUPowerDevice);
                // Peripherals: anything with a battery that doesn't power the computer.
                if (!b || gx::lookupBool(b.get(), "PowerSupply") || gx::lookupInt(b.get(), "Type") == 1) continue;
                const double pct = gx::lookupDouble(b.get(), "Percentage", -1);
                if (pct < 0 || !gx::lookupBool(b.get(), "IsPresent", true)) continue;
                std::string name = gx::lookupString(b.get(), "Model");
                if (name.empty()) name = gx::lookupString(b.get(), "NativePath");
                char buf[16];
                std::snprintf(buf, sizeof buf, "%.0f%%", pct);
                rows.push_back(FormRow(HStack({ui::batteryIcon(pct / 100, gx::lookupInt(b.get(), "State") == 1), Label(name), Spacer(),
                                               Label(buf).secondary()})
                                           .spacing(10)
                                           .align(Alignment::Center)));
            }
        }
        m_devices.setRows(rows);
        m_devices.setHidden(rows.empty());
    }

    void refreshProfiles() {
        if (m_profiles.empty()) return;
        const char* path = profilesPath(m_profiles);
        auto active = gx::property(gx::systemBus(), m_profiles.c_str(), path, m_profiles.c_str(), "ActiveProfile");
        auto list = gx::property(gx::systemBus(), m_profiles.c_str(), path, m_profiles.c_str(), "Profiles");
        std::vector<std::string> ids;
        if (list) {
            GVariantIter it;
            g_variant_iter_init(&it, list.get());
            GVariant* dict = nullptr;
            while (g_variant_iter_next(&it, "@a{sv}", &dict)) {
                gx::Variant d(dict);
                ids.push_back(gx::lookupString(dict, "Profile"));
            }
        }
        // Power saver, balanced, performance in that order, like GNOME.
        std::vector<std::string> order;
        for (const char* p : {"power-saver", "balanced", "performance"}) {
            if (std::find(ids.begin(), ids.end(), p) != ids.end()) order.emplace_back(p);
        }
        if (order != m_profileIds) {
            m_profileIds = order;
            std::vector<Element> rows;
            m_profileRows.clear();
            for (const auto& id : order) {
                const char* title = id == "power-saver" ? "Power Saver" : id == "balanced" ? "Balanced" : "Performance";
                const char* sub = id == "power-saver" ? "Reduced performance and power usage"
                                  : id == "balanced" ? "Standard performance and power usage"
                                                     : "High performance and power usage";
                auto check = ui::glyph(Icon::Checkmark, 16, false);
                auto row = ui::ClickRow({VStack({Label(title), Label(sub).font(TextStyle::Subheadline).secondary()}).spacing(1), Spacer(), check});
                row.onClick([this, id] {
                    gx::setProperty(gx::systemBus(), m_profiles.c_str(), profilesPath(m_profiles), m_profiles.c_str(), "ActiveProfile",
                                    g_variant_new_string(id.c_str()), [this](gx::Variant, const std::string& e) {
                                        if (!e.empty()) ui::message(m_modeSection, "Couldn't change the power mode", e);
                                        refreshProfiles();
                                    });
                });
                m_profileRows.emplace_back(id, check);
                rows.push_back(row);
            }
            m_modeCard.setRows(rows);
        }
        const std::string current = active ? gx::str(active.get()) : "";
        for (auto& [id, check] : m_profileRows) check.setHidden(id != current);
    }

    std::string m_profiles;
    std::vector<std::string> m_profileIds;
    std::vector<std::pair<std::string, Canvas>> m_profileRows;
    gx::Debounce m_changed{0.5, [this] { refresh(); }};
    ui::DynamicSection m_battery{"Battery", ""};
    ui::DynamicSection m_modeCard{"Power Mode", "No power modes available."};
    Element m_modeSection = m_modeCard.element();
    ui::DynamicSection m_devices{"Devices", ""};
};

}  // namespace

Element powerPanel(Context& /*ctx*/) {
    auto panel = std::make_shared<PowerPanel>();
    panel->refresh();
    return ui::page(panel->sections(), panel);
}
