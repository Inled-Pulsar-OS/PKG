// Tests of the display logic that needs no compositor: arrangement geometry, mode intersection, remembered
// layouts, new-monitor placement and the drag behaviour of the arrangement widget.
// Run through ctest (cmake -DSYSTEM_SETTINGS_BUILD_TESTS=ON). Plain asserts, no framework.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "arrangement.hpp"
#include "display_layout.hpp"
#include "display_profiles.hpp"

using namespace displaylayout;
namespace dc = displaycfg;

static int g_failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

static void testGeometry() {
    const Rect a{0, 0, 1920, 1080};
    CHECK(overlaps(a, {1000, 500, 100, 100}));
    CHECK(!overlaps(a, {1920, 0, 100, 100}));  // touching edges are not an overlap
    CHECK(touches(a, {1920, 100, 1280, 720}));
    CHECK(!touches(a, {1920, 1080, 100, 100}));  // corner contact only: the compositor refuses it
    CHECK(!touches(a, {1921, 0, 100, 100}));     // a gap
    CHECK(connected({a, {1920, 0, 1280, 720}, {3200, 100, 800, 600}}));
    CHECK(!connected({a, {1920, 0, 1280, 720}, {4000, 0, 800, 600}}));
    CHECK(connected({}));
    std::vector<Rect> r{{-300, -50, 100, 100}, {10, 20, 100, 100}};
    normalize(r);
    CHECK(r[0].x == 0 && r[0].y == 0 && r[1].x == 310 && r[1].y == 70);
}

static void testSnap() {
    const std::vector<Rect> row{{0, 0, 1920, 1080}, {1920, 0, 1280, 720}};
    // Dropped overlapping the first monitor: pushed to the nearest free edge, never overlapping.
    auto p = snapPosition(row, 1, {1500, 100});
    CHECK(p && valid({row[0], {p->x, p->y, 1280, 720}}));
    // Dropped far away: still ends up touching (no gaps).
    p = snapPosition(row, 1, {6000, 3000});
    CHECK(p && touches(row[0], {p->x, p->y, 1280, 720}));
    // Below the first one: stays below, shares more than a corner.
    p = snapPosition(row, 1, {400, 1200});
    CHECK(p && p->y == 1080 && touches(row[0], {p->x, p->y, 1280, 720}));
    // Edge alignment: 6 px off the top edge snaps to exactly aligned tops.
    p = snapPosition(row, 1, {1920, 6}, 12);
    CHECK(p && *p == (Point{1920, 0}));
    p = snapPosition(row, 1, {1920, 6}, 0);
    CHECK(p && *p == (Point{1920, 6}));
    // Centres align.
    p = snapPosition(row, 1, {1920, 180 - 5}, 12);  // centred would be y = (1080-720)/2 = 180
    CHECK(p && *p == (Point{1920, 180}));
    // Left of the first monitor.
    p = snapPosition(row, 1, {-1500, 0});
    CHECK(p && p->x == -1280 && p->y == 0);
    // Single monitor: nothing to snap to.
    CHECK(!snapPosition({row[0]}, 0, {10, 10}));

    // Three monitors in a row: moving the middle one must not strand the right one.
    const std::vector<Rect> three{{0, 0, 1000, 800}, {1000, 0, 1000, 800}, {2000, 0, 1000, 800}};
    p = snapPosition(three, 1, {1000, 2000});  // dragging the middle one far below
    if (p) {
        auto t = three;
        t[1] = {p->x, p->y, 1000, 800};
        CHECK(valid(t));
    }
    // Every result for a spread of drop points is valid.
    int tried = 0;
    for (int x = -3000; x <= 5000; x += 400) {
        for (int y = -2000; y <= 3000; y += 400) {
            for (size_t m = 0; m < three.size(); ++m) {
                if (auto q = snapPosition(three, m, {x, y}, 20)) {
                    auto t = three;
                    t[m].x = q->x;
                    t[m].y = q->y;
                    CHECK(valid(t));
                    ++tried;
                }
            }
        }
    }
    CHECK(tried > 100);
}

static void testModes() {
    const auto common = commonSizes({{{1920, 1080}, {1280, 720}, {1024, 768}}, {{1280, 720}, {1920, 1080}}, {{1920, 1080}, {1280, 720}, {800, 600}}});
    CHECK(common.size() == 2 && common[0] == (Size{1920, 1080}) && common[1] == (Size{1280, 720}));
    CHECK(commonSizes({{{1920, 1080}}, {{1280, 720}}}).empty());
    CHECK(commonSizes({}).empty());
    const auto scales = commonValues({{1.0, 1.25, 1.5, 2.0}, {1.0, 1.5, 2.0, 3.0}});
    CHECK(scales.size() == 3 && scales[0] == 1.0 && scales[1] == 1.5 && scales[2] == 2.0);
    CHECK(closestIndex({1.0, 1.5, 2.0}, 1.4) == 1);
    CHECK(closestIndex({}, 1.0) == -1);
    const auto row = packRow({{100, 50}, {200, 80}});
    CHECK(row[1].x == 100 && row[1].y == 0 && valid(row));
}

// Synthetic monitor sets ---------------------------------------------------------------------------------------

static dc::DisplayMonitor monitor(const char* conn, const char* vendor, const char* product, const char* serial, int w, int h,
                                  double refresh = 60) {
    dc::DisplayMonitor m;
    m.connector = conn;
    m.vendor = vendor;
    m.product = product;
    m.serial = serial;
    dc::DisplayMode mode;
    mode.id = std::to_string(w) + "x" + std::to_string(h) + "@" + std::to_string(static_cast<int>(refresh));
    mode.width = w;
    mode.height = h;
    mode.refresh = refresh;
    mode.scales = {1.0, 2.0};
    mode.current = true;
    mode.preferred = true;
    m.modes.push_back(mode);
    return m;
}

static dc::DisplayState laptopAndMonitor() {
    dc::DisplayState s;
    s.monitors = {monitor("eDP-1", "BOE", "NE135", "0001", 2880, 1920, 120), monitor("DP-3", "XMI", "P27", "0002", 1920, 1080)};
    s.logical = {{0, 0, 2.0, 0, false, {"eDP-1"}}, {1440, 0, 1.0, 0, true, {"DP-3"}}};
    return s;
}

static void testProfiles() {
    auto s = laptopAndMonitor();
    CHECK((dc::monitorIds(s) == std::vector<std::string>{"BOE:NE135:0001", "XMI:P27:0002"}));
    // The identity does not depend on the connector: the same monitor on another port is the same monitor.
    auto moved = s;
    moved.monitors[1].connector = "HDMI-1";
    CHECK(dc::monitorIds(moved) == dc::monitorIds(s));

    auto profile = dc::profileFromState(s);
    CHECK(profile.logical.size() == 2 && !profile.mirror());
    // JSON round trip.
    auto back = dc::profilesFromJson(dc::profilesToJson({profile}));
    CHECK(back.size() == 1 && back[0].ids == profile.ids && back[0].sameLayout(profile));
    CHECK(dc::profilesFromJson("not json").empty());
    CHECK(dc::profilesFromJson("{\"profiles\": [{\"monitors\": [], \"logical\": []}]}").empty());

    // A profile resolves to connector names of whichever port the monitor is on now.
    auto cfg = dc::configFromProfile(profile, moved);
    CHECK(cfg && cfg->size() == 2);
    bool onHdmi = false;
    for (const auto& c : *cfg) onHdmi = onHdmi || (c.monitors[0].first == "HDMI-1" && c.primary && c.x == 1440);
    CHECK(onHdmi);
    // A monitor that is missing, or a mode it no longer has, makes the profile unusable instead of half-applied.
    auto missing = s;
    missing.monitors.pop_back();
    CHECK(!dc::configFromProfile(profile, missing));
    auto changedMode = s;
    changedMode.monitors[1].modes[0].width = 1280;
    CHECK(!dc::configFromProfile(profile, changedMode));

    // Mirror profile.
    dc::DisplayState mirror;
    mirror.monitors = {monitor("DP-1", "AAA", "X", "1", 1920, 1080), monitor("DP-2", "BBB", "Y", "2", 1920, 1080)};
    mirror.logical = {{0, 0, 1.0, 0, true, {"DP-1", "DP-2"}}};
    auto mp = dc::profileFromState(mirror);
    CHECK(mp.mirror() && mp.logical.size() == 1 && mp.logical[0].monitors.size() == 2);
    auto mcfg = dc::configFromProfile(mp, mirror);
    CHECK(mcfg && mcfg->size() == 1 && (*mcfg)[0].monitors.size() == 2);

    std::vector<dc::Profile> store;
    dc::upsertProfile(store, profile);
    dc::upsertProfile(store, profile);
    CHECK(store.size() == 1);
    dc::upsertProfile(store, mp);
    CHECK(store.size() == 2 && dc::findProfile(store, mp.ids) && !dc::findProfile(store, {"nope"}));
}

static void testMonitorsXml() {
    const std::string xml =
        "<monitors version=\"2\"><configuration><layoutmode>logical</layoutmode>"
        "<logicalmonitor><x>0</x><y>0</y><scale>2</scale><monitor><monitorspec><connector>eDP-1</connector><vendor>BOE</vendor>"
        "<product>NE135</product><serial>0001</serial></monitorspec><mode><width>2880</width></mode></monitor></logicalmonitor>"
        "<logicalmonitor><monitor><monitorspec><connector>DP-3</connector><vendor>XMI</vendor><product>P27</product>"
        "<serial>0002</serial></monitorspec></monitor></logicalmonitor></configuration>"
        "<configuration><logicalmonitor><monitor><monitorspec><connector>eDP-1</connector><vendor>BOE</vendor>"
        "<product>NE135</product><serial>0001</serial></monitorspec></monitor></logicalmonitor></configuration></monitors>";
    const auto sets = dc::monitorsXmlSets(xml);
    CHECK(sets.size() == 2);
    CHECK((sets[0] == std::vector<std::string>{"BOE:NE135:0001", "XMI:P27:0002"}));
    CHECK((sets[1] == std::vector<std::string>{"BOE:NE135:0001"}));
    CHECK(dc::monitorsXmlSets("").empty());
    CHECK(dc::monitorsXmlSets("<monitors version=\"2\"></monitors>").empty());
    CHECK(dc::monitorsXmlSets("<configuration></configuration>").empty());
}

static void testPlacement() {
    // Right of the primary, tops aligned.
    CHECK((dc::placeNewMonitor({{0, 0, 1920, 1080}}, 0, {1280, 720}) == Point{1920, 0}));
    // The primary is the second monitor: the new one goes right of *it*, not of the first.
    CHECK((dc::placeNewMonitor({{0, 0, 1920, 1080}, {1920, 0, 2560, 1440}}, 1, {1280, 720}) == Point{4480, 0}));
    // Primary at the left with another monitor already to its right: the new one takes the nearest free spot.
    auto p = dc::placeNewMonitor({{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}}, 0, {1280, 720});
    CHECK(valid({{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}, {p.x, p.y, 1280, 720}}));
    CHECK(dc::placeNewMonitor({}, 0, {800, 600}) == (Point{0, 0}));

    // placeFresh on a state where mutter put the new monitor somewhere else.
    auto s = laptopAndMonitor();
    s.monitors.push_back(monitor("HDMI-1", "NEW", "TV", "9", 1280, 720));
    s.logical.push_back({0, 1920, 1.0, 0, false, {"HDMI-1"}});  // mutter's auto layout: below, not at the right
    auto placed = dc::placeFresh(s, {"NEW:TV:9"});
    CHECK(placed.size() == 3);
    // eDP is 2880/2 = 1440 wide, primary DP-3 (1920x1080) sits at x=1440: the new one goes at x=3360, top aligned.
    int x = -1, y = -1;
    for (const auto& c : placed) {
        if (c.monitors[0].first == "HDMI-1") {
            x = c.x;
            y = c.y;
        }
    }
    CHECK(x == 3360 && y == 0);
    std::vector<Rect> rects;
    for (const auto& c : placed) {
        const auto* m = dc::monitorFor(s, c.monitors[0].first);
        auto [w, h] = dc::logicalSize(s, *dc::currentMode(*m), c.scale, c.transform);
        rects.push_back({c.x, c.y, w, h});
    }
    CHECK(valid(rects));
    // A monitor that mutter has put into a mirror set is left alone.
    auto mirror = s;
    mirror.logical = {{0, 0, 1.0, 0, true, {"eDP-1", "DP-3", "HDMI-1"}}};
    auto untouched = dc::placeFresh(mirror, {"NEW:TV:9"});
    CHECK(untouched.size() == 1 && untouched[0].monitors.size() == 3);
}

static void testDecide() {
    using dc::Action;
    const std::vector<std::string> laptop{"BOE:NE135:0001"};
    const std::vector<std::string> both{"BOE:NE135:0001", "XMI:P27:0002"};
    auto s = laptopAndMonitor();
    const auto profile = dc::profileFromState(s);
    std::vector<dc::Profile> store;
    dc::upsertProfile(store, profile);

    // First start with nothing stored: just remember.
    CHECK(dc::decide(std::nullopt, both, {}, {}, false).action == Action::Remember);
    // Mutter has an entry for this set: never fight it, only keep our copy in step.
    CHECK(dc::decide(laptop, both, store, {both}, true).action == Action::Nothing);
    CHECK(dc::decide(laptop, both, store, {both}, false).action == Action::Remember);
    CHECK(dc::decide(laptop, both, {}, {both}, false).action == Action::Remember);
    // Mutter knows nothing, we do: apply our profile if the screen differs, otherwise leave it.
    CHECK(dc::decide(laptop, both, store, {laptop}, false).action == Action::ApplyProfile);
    CHECK(dc::decide(laptop, both, store, {laptop}, true).action == Action::Nothing);
    CHECK(dc::decide(std::nullopt, both, store, {}, false).action == Action::ApplyProfile);
    // Same set, nothing stored by mutter: a temporary apply from the Settings app must not be undone.
    CHECK(dc::decide(both, both, store, {}, false).action == Action::Nothing);
    // A monitor nobody has seen: place it.
    const std::vector<std::string> three{"BOE:NE135:0001", "NEW:TV:9", "XMI:P27:0002"};
    auto d = dc::decide(both, three, store, {both}, false);
    CHECK(d.action == Action::PlaceNew && d.fresh == std::vector<std::string>{"NEW:TV:9"});
    // The same monitor seen in an older profile is not new, even if this combination is.
    dc::Profile old;
    old.ids = {"NEW:TV:9"};
    old.logical = {{0, 0, 1.0, 0, true, {{"NEW:TV:9", 1280, 720, 60}}}};
    auto store2 = store;
    dc::upsertProfile(store2, old);
    CHECK(dc::decide(both, three, store2, {both}, false).action == Action::Remember);
    // Unplugging back to a known set.
    CHECK(dc::decide(three, both, store, {both}, true).action == Action::Nothing);
}

static void testWidgetDrag() {
    ArrangementView view;
    view.setEntries({{{0, 0, 1920, 1080}, "A", "1920 × 1080", 1, true, 1}, {{1920, 0, 1280, 720}, "B", "1280 × 720", 2, false, 1}});
    view.measure({600, 270});
    view.arrange({0, 0, 600, 270});
    int movedIndex = -1;
    Point movedTo;
    int selected = -1;
    view.setOnMove([&](int i, Point p) {
        movedIndex = i;
        movedTo = p;
    });
    view.setOnSelect([&](int i) { selected = i; });
    auto drag = [&](uikit::Point from, uikit::Point to) {
        uikit::PointerEvent e;
        e.button = uikit::MouseButton::Left;
        e.position = from;
        const bool took = view.onPointerDown(e);
        e.position = to;
        view.onPointerMove(e);
        view.onPointerUp(e);
        return took;
    };
    // B is the small rectangle right of A: find a point on it by probing, then drag it far below A.
    float bx = 0;
    for (float x = 590; x > 300 && bx == 0; x -= 4) {
        selected = -1;
        uikit::PointerEvent e;
        e.button = uikit::MouseButton::Left;
        e.position = {x, 135};
        if (view.onPointerDown(e)) {
            view.onPointerUp(e);
            if (selected == 1) bx = x;
        }
    }
    CHECK(bx > 0);
    movedIndex = -1;
    CHECK(drag({bx, 135}, {200, 265}));
    CHECK(movedIndex == 1);
    // Landed below A, touching, never overlapping, no gap.
    CHECK(valid({{0, 0, 1920, 1080}, {movedTo.x, movedTo.y, 1280, 720}}));
    CHECK(movedTo.y == 1080);
    // A click without movement changes nothing.
    movedIndex = -1;
    uikit::PointerEvent e;
    e.button = uikit::MouseButton::Left;
    e.position = {300, 135};
    view.onPointerDown(e);
    view.onPointerUp(e);
    CHECK(movedIndex == -1);
}

int main() {
    testGeometry();
    testSnap();
    testModes();
    testProfiles();
    testMonitorsXml();
    testPlacement();
    testDecide();
    testWidgetDrag();
    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("display tests passed\n");
    return 0;
}
