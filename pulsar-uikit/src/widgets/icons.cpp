// Icons are Ionicons (MIT): vector outlines (generated into ionicons_data.inc by tools/gen_ionicons.py) rasterised
// once per (icon, pixel size) into an alpha mask and drawn tinted with the requested colour.
#include <algorithm>
#include <cmath>
#include <charconv>
#include <cstdlib>
#include <vector>

#include "render/renderer2d.hpp"
#include "uikit/icon.hpp"
#include "uikit/painter.hpp"

namespace uikit {

namespace {

struct SymbolDef {
    Icon icon;
    float width, height;
    const char* path;
    float filledWidth, filledHeight;  // the filled variant (selected / active state); path "" = none, outline is used
    const char* filledPath;
};

const SymbolDef kSymbols[] = {
#include "ionicons_data.inc"
};

const SymbolDef* find(Icon icon) {
    for (const SymbolDef& d : kSymbols)
        if (d.icon == icon) return &d;
    return nullptr;
}

struct Pt {
    float x, y;
};
using Contour = std::vector<Pt>;

/// Absolute M/L/C/Q/Z path -> polylines in `scale`d pixel space.
std::vector<Contour> flatten(const char* d, float scale, float ox, float oy) {
    std::vector<Contour> out;
    Contour cur;
    Pt p{0, 0};
    char cmd = 0;
    bool bad = false;
    // std::from_chars is locale independent (strtof would stop at "." under a comma-decimal locale).
    auto num = [&]() {
        float v = 0;
        const char* end = d;
        while (*end && *end != '\0' && (*end == ' ' || *end == ',')) ++end;
        const auto res = std::from_chars(end, end + std::char_traits<char>::length(end), v);
        if (res.ec != std::errc()) {
            bad = true;  // malformed data: make the caller stop instead of spinning
            return 0.0f;
        }
        d = res.ptr;
        return v;
    };
    auto pt = [&]() {
        const float x = num();
        const float y = num();
        return Pt{ox + x * scale, oy + y * scale};
    };
    while (*d && !bad) {
        while (*d == ' ' || *d == ',') ++d;
        if (!*d) break;
        if (std::isalpha(static_cast<unsigned char>(*d))) cmd = *d++;
        switch (cmd) {
            case 'M':
                if (cur.size() > 2) out.push_back(std::move(cur));
                cur.clear();
                p = pt();
                cur.push_back(p);
                cmd = 'L';
                break;
            case 'L': p = pt(); cur.push_back(p); break;
            case 'C': {
                const Pt a = pt(), b = pt(), c = pt();
                for (int i = 1; i <= 16; ++i) {
                    const float t = i / 16.0f, u = 1 - t;
                    cur.push_back({u * u * u * p.x + 3 * u * u * t * a.x + 3 * u * t * t * b.x + t * t * t * c.x,
                                   u * u * u * p.y + 3 * u * u * t * a.y + 3 * u * t * t * b.y + t * t * t * c.y});
                }
                p = c;
                break;
            }
            case 'Q': {
                const Pt a = pt(), c = pt();
                for (int i = 1; i <= 12; ++i) {
                    const float t = i / 12.0f, u = 1 - t;
                    cur.push_back({u * u * p.x + 2 * u * t * a.x + t * t * c.x, u * u * p.y + 2 * u * t * a.y + t * t * c.y});
                }
                p = c;
                break;
            }
            case 'Z':
                if (cur.size() > 2) out.push_back(std::move(cur));
                cur.clear();
                break;
            default: return out;  // unknown command: stop rather than loop forever
        }
    }
    if (cur.size() > 2) out.push_back(std::move(cur));
    return out;
}

/// Non-zero fill with 8 sub-scanlines per pixel and exact horizontal coverage.
std::vector<std::uint8_t> rasterise(const std::vector<Contour>& contours, int w, int h) {
    constexpr int kSub = 8;
    std::vector<float> acc(static_cast<size_t>(w) * h, 0.0f);
    struct Cross {
        float x;
        int dir;
    };
    std::vector<Cross> xs;
    for (int row = 0; row < h; ++row) {
        for (int s = 0; s < kSub; ++s) {
            const float y = row + (s + 0.5f) / kSub;
            xs.clear();
            for (const Contour& c : contours) {
                for (size_t i = 0; i < c.size(); ++i) {
                    const Pt a = c[i], b = c[(i + 1) % c.size()];
                    if ((a.y <= y) == (b.y <= y)) continue;
                    const float t = (y - a.y) / (b.y - a.y);
                    xs.push_back({a.x + t * (b.x - a.x), b.y > a.y ? 1 : -1});
                }
            }
            std::sort(xs.begin(), xs.end(), [](const Cross& l, const Cross& r) { return l.x < r.x; });
            int winding = 0;
            for (size_t i = 0; i + 1 < xs.size(); ++i) {
                winding += xs[i].dir;
                if (winding == 0) continue;
                const float x0 = std::clamp(xs[i].x, 0.0f, static_cast<float>(w));
                const float x1 = std::clamp(xs[i + 1].x, 0.0f, static_cast<float>(w));
                if (x1 <= x0) continue;
                const int p0 = static_cast<int>(x0), p1 = std::min(static_cast<int>(x1), w - 1);
                for (int px = p0; px <= p1; ++px)
                    acc[static_cast<size_t>(row) * w + px] +=
                        (std::min(x1, px + 1.0f) - std::max(x0, static_cast<float>(px))) / kSub;
            }
        }
    }
    std::vector<std::uint8_t> out(acc.size());
    for (size_t i = 0; i < acc.size(); ++i) out[i] = static_cast<std::uint8_t>(std::lround(std::clamp(acc[i], 0.0f, 1.0f) * 255));
    return out;
}

}  // namespace

void Painter::drawIcon(Icon icon, const Rect& r, const Color& color, float /*weight*/) {
    drawIcon(icon, r, color, IconStyle::Outline);
}

void Painter::drawIcon(Icon icon, const Rect& r, const Color& color, IconStyle style) {
    const SymbolDef* def = find(icon);
    if (!def) return;
    // Icons without a filled drawing keep their outline in the Filled style.
    const bool filled = style == IconStyle::Filled && def->filledPath && def->filledPath[0];
    const float defW = filled ? def->filledWidth : def->width;
    const float defH = filled ? def->filledHeight : def->height;
    const char* defPath = filled ? def->filledPath : def->path;
    const float s = scale();
    const float side = std::min(r.width, r.height);
    // The symbol's larger dimension fills 90% of the square the caller offers, keeping its proportions.
    if (!(side > 0.0f) || !std::isfinite(side) || !(s > 0.0f)) return;
    float k = side * 0.9f / std::max(defW, defH);
    // Huge requests (decorative, or a bad layout) are drawn from a capped mask instead of allocating a giant one.
    constexpr float kMaxPx = 768.0f;
    const float biggest = std::max(defW, defH) * k * s;
    if (biggest > kMaxPx) k *= kMaxPx / biggest;
    const int wpx = std::max(1, static_cast<int>(std::lround(defW * k * s)));
    const int hpx = std::max(1, static_cast<int>(std::lround(defH * k * s)));
    const std::uint64_t key = (filled ? (1ull << 62) : 0ull) | (static_cast<std::uint64_t>(icon) << 40) |
                              (static_cast<std::uint64_t>(wpx) << 20) | hpx;
    rhi::Texture* tex = m_renderer.symbolTexture(key);
    if (!tex) {
        const int pad = 1;
        const int tw = wpx + 2 * pad, th = hpx + 2 * pad;
        const float scalePx = static_cast<float>(wpx) / defW;
        auto mask = rasterise(flatten(defPath, scalePx, static_cast<float>(pad), static_cast<float>(pad)), tw, th);
        tex = m_renderer.storeSymbol(key, tw, th, mask.data());
        if (!tex) return;
    }
    const int tw = wpx + 2, th = hpx + 2;
    const float left = std::round(r.center().x * s - wpx * 0.5f) - 1;
    const float top = std::round(r.center().y * s - hpx * 0.5f) - 1;
    m_renderer.glyphPx({left, top, static_cast<float>(tw), static_cast<float>(th)}, tex, {0, 0, 1, 1}, color, 1.0f);
}

}  // namespace uikit
