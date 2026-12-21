// Pure geometry for the display arrangement editor: no toolkit, no D-Bus, so it can be unit-tested.
//
// Mutter (and KWin) accept a monitor layout only if the rectangles do not overlap, form one connected
// group (every monitor touches another along an edge segment, not just at a corner) and sit at
// non-negative coordinates with the top-left corner at (0, 0). Everything here produces layouts that
// satisfy those rules.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <optional>
#include <vector>

namespace displaylayout {

struct Point {
    int x = 0;
    int y = 0;
    bool operator==(const Point&) const = default;
};

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    [[nodiscard]] int right() const { return x + w; }
    [[nodiscard]] int bottom() const { return y + h; }
    bool operator==(const Rect&) const = default;
};

struct Size {
    int w = 0;
    int h = 0;
    bool operator==(const Size&) const = default;
};

/// Interiors intersect (touching edges do not count).
[[nodiscard]] inline bool overlaps(const Rect& a, const Rect& b) {
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

/// Share an edge segment of non-zero length and do not overlap (corner contact does not count).
[[nodiscard]] inline bool touches(const Rect& a, const Rect& b) {
    if (overlaps(a, b)) return false;
    const bool vertical = (a.right() == b.x || b.right() == a.x) && a.y < b.bottom() && b.y < a.bottom();
    const bool horizontal = (a.bottom() == b.y || b.bottom() == a.y) && a.x < b.right() && b.x < a.right();
    return vertical || horizontal;
}

[[nodiscard]] inline bool anyOverlap(const std::vector<Rect>& rects) {
    for (size_t i = 0; i < rects.size(); ++i) {
        for (size_t j = i + 1; j < rects.size(); ++j) {
            if (overlaps(rects[i], rects[j])) return true;
        }
    }
    return false;
}

/// One group when linked by touching edges (a single rectangle or none is trivially connected).
[[nodiscard]] inline bool connected(const std::vector<Rect>& rects) {
    if (rects.size() < 2) return true;
    std::vector<bool> seen(rects.size(), false);
    std::vector<size_t> stack{0};
    seen[0] = true;
    size_t count = 1;
    while (!stack.empty()) {
        const size_t i = stack.back();
        stack.pop_back();
        for (size_t j = 0; j < rects.size(); ++j) {
            if (!seen[j] && touches(rects[i], rects[j])) {
                seen[j] = true;
                ++count;
                stack.push_back(j);
            }
        }
    }
    return count == rects.size();
}

/// A layout the compositor will take as is, apart from the origin (see normalize).
[[nodiscard]] inline bool valid(const std::vector<Rect>& rects) { return !anyOverlap(rects) && connected(rects); }

/// Moves everything so the top-left corner of the bounding box is (0, 0).
inline void normalize(std::vector<Rect>& rects) {
    if (rects.empty()) return;
    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    for (const auto& r : rects) {
        minX = std::min(minX, r.x);
        minY = std::min(minY, r.y);
    }
    for (auto& r : rects) {
        r.x -= minX;
        r.y -= minY;
    }
}

/// Places `rects[moving]` as close as possible to `wanted` (its desired top-left corner) such that it
/// touches another monitor along an edge, overlaps none and keeps the whole layout connected. Positions
/// within `snap` pixels of aligning an edge or the centre with the neighbour jump to the alignment.
/// nullopt when no such position exists (a single monitor, or nothing fits).
[[nodiscard]] inline std::optional<Point> snapPosition(const std::vector<Rect>& rects, size_t moving, Point wanted,
                                                       int snap = 0) {
    if (moving >= rects.size() || rects.size() < 2) return std::nullopt;
    const Rect m = rects[moving];
    std::optional<Point> best;
    long long bestDistance = std::numeric_limits<long long>::max();

    auto consider = [&](Point p) {
        std::vector<Rect> trial = rects;
        trial[moving].x = p.x;
        trial[moving].y = p.y;
        if (!valid(trial)) return;
        const long long dx = p.x - wanted.x;
        const long long dy = p.y - wanted.y;
        const long long d = dx * dx + dy * dy;
        if (d < bestDistance) {
            bestDistance = d;
            best = p;
        }
    };
    // Position along an edge of the neighbour: clamped so at least one pixel is shared, aligned when close.
    auto along = [snap](int want, int lo, int hi, std::initializer_list<int> aligned) {
        int v = std::clamp(want, lo, hi);
        int bestGap = snap + 1;
        for (int a : aligned) {
            if (a < lo || a > hi) continue;
            const int gap = std::abs(a - want);
            if (gap < bestGap) {
                bestGap = gap;
                v = a;
            }
        }
        return v;
    };

    for (size_t j = 0; j < rects.size(); ++j) {
        if (j == moving) continue;
        const Rect& o = rects[j];
        const int yLo = o.y - m.h + 1;
        const int yHi = o.bottom() - 1;
        const int xLo = o.x - m.w + 1;
        const int xHi = o.right() - 1;
        const int y = along(wanted.y, yLo, yHi, {o.y, o.bottom() - m.h, o.y + (o.h - m.h) / 2});
        const int x = along(wanted.x, xLo, xHi, {o.x, o.right() - m.w, o.x + (o.w - m.w) / 2});
        consider({o.right(), y});
        consider({o.x - m.w, y});
        consider({x, o.bottom()});
        consider({x, o.y - m.h});
    }
    return best;
}

/// Monitors side by side, left to right, tops aligned: the starting point when leaving mirror mode.
[[nodiscard]] inline std::vector<Rect> packRow(const std::vector<Size>& sizes) {
    std::vector<Rect> out;
    int x = 0;
    for (const auto& s : sizes) {
        out.push_back({x, 0, s.w, s.h});
        x += s.w;
    }
    return out;
}

/// Sizes (largest area first) offered by every list: the resolutions all mirrored monitors can show.
[[nodiscard]] inline std::vector<Size> commonSizes(const std::vector<std::vector<Size>>& perMonitor) {
    std::vector<Size> out;
    if (perMonitor.empty()) return out;
    for (const Size& s : perMonitor.front()) {
        if (std::find(out.begin(), out.end(), s) != out.end()) continue;
        bool all = true;
        for (size_t i = 1; i < perMonitor.size() && all; ++i) {
            all = std::find(perMonitor[i].begin(), perMonitor[i].end(), s) != perMonitor[i].end();
        }
        if (all) out.push_back(s);
    }
    std::sort(out.begin(), out.end(), [](const Size& a, const Size& b) {
        const long long aa = static_cast<long long>(a.w) * a.h;
        const long long bb = static_cast<long long>(b.w) * b.h;
        return aa != bb ? aa > bb : a.w > b.w;
    });
    return out;
}

/// Values (scales) every list contains, within `eps`, in ascending order.
[[nodiscard]] inline std::vector<double> commonValues(const std::vector<std::vector<double>>& lists, double eps = 0.01) {
    std::vector<double> out;
    if (lists.empty()) return out;
    for (double v : lists.front()) {
        bool all = true;
        for (size_t i = 1; i < lists.size() && all; ++i) {
            all = std::any_of(lists[i].begin(), lists[i].end(), [&](double x) { return std::abs(x - v) < eps; });
        }
        if (all) out.push_back(v);
    }
    std::sort(out.begin(), out.end());
    return out;
}

/// Index of the entry in `candidates` closest to `target` (empty list: -1).
[[nodiscard]] inline int closestIndex(const std::vector<double>& candidates, double target) {
    int best = -1;
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (best < 0 || std::abs(candidates[i] - target) < std::abs(candidates[static_cast<size_t>(best)] - target))
            best = static_cast<int>(i);
    }
    return best;
}

}  // namespace displaylayout
