// Exercises the display code against a real Mutter (run it inside a headless one, see tests/run-headless.sh):
// reads GetCurrentState, applies layouts through ApplyMonitorsConfig and reads them back. Exit status 0 = all
// checks passed. It changes the monitor configuration of the session it runs in, so never run it on a real desktop.
#include <cstdio>
#include <cstdlib>
#include <string>

#include <glib.h>

#include "display_layout.hpp"
#include "display_profiles.hpp"

using namespace displaycfg;
namespace dl = displaylayout;

static int g_failures = 0;
#define CHECK(cond, ...)                                                    \
    do {                                                                    \
        if (!(cond)) {                                                      \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, "" __VA_ARGS__);                           \
            std::fprintf(stderr, "\n");                                     \
            ++g_failures;                                                   \
        }                                                                   \
    } while (0)

static void dump(const char* title, const DisplayState& s) {
    std::printf("%s (serial %u, layout-mode %u)\n", title, s.serial, s.layoutMode);
    for (const auto& l : s.logical) {
        std::printf("  logical at %d,%d scale %.2f transform %u%s:", l.x, l.y, l.scale, l.transform, l.primary ? " primary" : "");
        for (const auto& c : l.connectors) {
            const auto* m = monitorFor(s, c);
            const auto* mode = m ? currentMode(*m) : nullptr;
            std::printf(" %s[%s]", c.c_str(), mode ? mode->id.c_str() : "?");
        }
        std::printf("\n");
    }
}

static const LogicalMonitor* logicalOf(const DisplayState& s, const std::string& conn) {
    for (const auto& l : s.logical) {
        for (const auto& c : l.connectors) {
            if (c == conn) return &l;
        }
    }
    return nullptr;
}

int main() {
    auto s = readMutterState();
    if (!s) {
        std::fprintf(stderr, "no org.gnome.Mutter.DisplayConfig on the session bus\n");
        return 2;
    }
    dump("initial", *s);
    CHECK(s->monitors.size() >= 2, "needs at least two monitors (start mutter with two --virtual-monitor)");
    if (s->monitors.size() < 2) return 1;
    const std::string a = s->monitors[0].connector;
    const std::string b = s->monitors[1].connector;
    const auto* ma = monitorFor(*s, a);
    const auto* mb = monitorFor(*s, b);

    // 1. Extend, B to the left of A (a layout the panel produces by dragging), applied temporarily.
    auto sizeOf = [&](const DisplayState& st, const std::string& c) {
        const auto* m = monitorFor(st, c);
        const auto* l = logicalOf(st, c);
        auto [w, h] = logicalSize(st, *currentMode(*m), l->scale, l->transform);
        return dl::Size{w, h};
    };
    const dl::Size sa = sizeOf(*s, a);
    const dl::Size sb = sizeOf(*s, b);
    std::vector<LogicalConfig> left{{sb.w, 0, 1.0, 0, true, {{a, currentMode(*ma)->id}}}, {0, 0, 1.0, 0, false, {{b, currentMode(*mb)->id}}}};
    CHECK(applyMutterSync(left, 1).empty(), "extend, B left of A");
    auto st = readMutterState();
    CHECK(st && st->logical.size() == 2);
    if (st) {
        dump("after extend (B left of A)", *st);
        const auto* la = logicalOf(*st, a);
        const auto* lb = logicalOf(*st, b);
        CHECK(la && lb && la->x == sb.w && la->primary && lb->x == 0 && !lb->primary);
    }

    // 2. Stacked: B below A, aligned to the right edge.
    std::vector<LogicalConfig> stack{{0, 0, 1.0, 0, true, {{a, currentMode(*ma)->id}}},
                                     {sa.w - sb.w, sa.h, 1.0, 0, false, {{b, currentMode(*mb)->id}}}};
    // After normalisation the group starts at 0,0; the panel does the same before sending.
    if (sb.w > sa.w) {
        stack[0].x = sb.w - sa.w;
        stack[1].x = 0;
    }
    CHECK(applyMutterSync(stack, 1).empty(), "stacked");
    st = readMutterState();
    if (st) {
        dump("after stack", *st);
        const auto* lb = logicalOf(*st, b);
        CHECK(lb && lb->y == sa.h);
    }

    // 3. Rules Mutter enforces, which the editor must therefore never produce: refused, state untouched.
    std::vector<LogicalConfig> overlap{{0, 0, 1.0, 0, true, {{a, currentMode(*ma)->id}}}, {10, 10, 1.0, 0, false, {{b, currentMode(*mb)->id}}}};
    CHECK(!applyMutterSync(overlap, 1).empty(), "overlap must be refused");
    std::vector<LogicalConfig> gap{{0, 0, 1.0, 0, true, {{a, currentMode(*ma)->id}}}, {sa.w + 500, 0, 1.0, 0, false, {{b, currentMode(*mb)->id}}}};
    CHECK(!applyMutterSync(gap, 1).empty(), "a gap must be refused");
    std::vector<LogicalConfig> offset{{100, 100, 1.0, 0, true, {{a, currentMode(*ma)->id}}}, {100 + sa.w, 100, 1.0, 0, false, {{b, currentMode(*mb)->id}}}};
    CHECK(!applyMutterSync(offset, 1).empty(), "a layout not starting at 0,0 must be refused");
    // The same rules as the pure code sees them.
    CHECK(!dl::valid({{0, 0, sa.w, sa.h}, {10, 10, sb.w, sb.h}}));
    CHECK(!dl::valid({{0, 0, sa.w, sa.h}, {sa.w + 500, 0, sb.w, sb.h}}));

    // 4. Mirror: needs a resolution both monitors have.
    std::vector<std::vector<dl::Size>> lists;
    for (const auto& m : s->monitors) {
        std::vector<dl::Size> sizes;
        for (const auto& mode : m.modes) sizes.push_back({mode.width, mode.height});
        lists.push_back(sizes);
    }
    const auto common = dl::commonSizes(lists);
    std::printf("common resolutions: %zu\n", common.size());
    if (common.empty()) {
        // Different resolutions only: a mirror with unequal modes has to be refused by Mutter.
        std::vector<LogicalConfig> bad{{0, 0, 1.0, 0, true, {{a, currentMode(*ma)->id}, {b, currentMode(*mb)->id}}}};
        CHECK(!applyMutterSync(bad, 1).empty(), "mirror without a common resolution must be refused");
        std::printf("no common resolution: mirror refused by Mutter as expected\n");
    } else {
        const auto size = common.front();
        const auto* modeA = bestMode(*ma, size.w, size.h, 60, false);
        const auto* modeB = bestMode(*mb, size.w, size.h, 60, false);
        CHECK(modeA && modeB);
        if (modeA && modeB) {
            std::vector<LogicalConfig> mirror{{0, 0, 1.0, 0, true, {{a, modeA->id}, {b, modeB->id}}}};
            const std::string err = applyMutterSync(mirror, 1);
            CHECK(err.empty(), "mirror: %s", err.c_str());
            st = readMutterState();
            CHECK(st && st->logical.size() == 1 && st->logical[0].connectors.size() == 2, "one logical monitor with both");
            if (st) {
                dump("after mirror", *st);
                const auto p = profileFromState(*st);
                CHECK(p.mirror());
            }
        }
    }

    // 5. Persistent apply (method 2) of a profile built from the current state, then read back.
    st = readMutterState();
    if (st) {
        const auto cfg = configFromState(*st);
        CHECK(applyMutterSync(cfg, 2).empty(), "persistent apply");
        const char* home = std::getenv("HOME");
        std::string path = std::string(home ? home : "") + "/.config/monitors.xml";
        // Mutter writes monitors.xml a moment after the call returns.
        bool listed = false;
        for (int attempt = 0; attempt < 40 && !listed; ++attempt) {
            std::FILE* f = std::fopen(path.c_str(), "r");
            if (f) {
                std::string text;
                char buf[4096];
                size_t n;
                while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
                std::fclose(f);
                const auto sets = monitorsXmlSets(text);
                listed = !sets.empty() && sets.back() == monitorIds(*st);
            }
            if (!listed) g_usleep(100000);
        }
        CHECK(listed, "monitors.xml written by method 2 lists the current monitor set");
    }

    // 6. Back to a plain row, then the stored profile applies again.
    auto cur = readMutterState();
    if (cur) {
        const auto profile = profileFromState(*cur);
        std::vector<LogicalConfig> row{{0, 0, 1.0, 0, true, {{a, currentMode(*ma) ? currentMode(*ma)->id : ma->modes[0].id}}},
                                       {sa.w, 0, 1.0, 0, false, {{b, mb->modes[0].id}}}};
        const std::string err = applyMutterSync(row, 1);
        CHECK(err.empty(), "extend back: %s", err.c_str());
        auto row2 = readMutterState();
        if (row2) {
            dump("after back to extend", *row2);
            CHECK(row2->logical.size() == 2);
            auto restored = configFromProfile(profile, *row2);
            CHECK(restored.has_value());
            if (restored) CHECK(applyMutterSync(*restored, 1).empty(), "profile applies");
            auto again = readMutterState();
            if (again) CHECK(profileFromState(*again).sameLayout(profile), "layout equals the stored profile");
        }
    }

    // 7. A "new" monitor: B sits somewhere odd (below A); placeFresh moves it right of the primary, top-aligned,
    //    and Mutter accepts the result.
    {
        std::vector<LogicalConfig> odd{{0, 0, 1.0, 0, true, {{a, ma->modes[0].id}}}, {0, sa.h, 1.0, 0, false, {{b, mb->modes[0].id}}}};
        CHECK(applyMutterSync(odd, 1).empty(), "odd layout");
        auto now = readMutterState();
        CHECK(now.has_value());
        if (now) {
            const auto placed = placeFresh(*now, {monitorFor(*now, b)->id()});
            CHECK(applyMutterSync(placed, 1).empty(), "placed layout accepted by Mutter");
            auto after = readMutterState();
            if (after) {
                dump("after placing the new monitor", *after);
                const auto* la = logicalOf(*after, a);
                const auto* lb = logicalOf(*after, b);
                CHECK(la && lb && lb->x == la->x + sizeOf(*after, a).w && lb->y == la->y, "B is right of the primary, tops aligned");
            }
        }
    }

    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("display probe passed\n");
    return 0;
}
