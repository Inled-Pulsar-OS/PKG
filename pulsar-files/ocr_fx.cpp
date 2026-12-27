#include "ocr_fx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <uikit/i18n.hpp>

using namespace uikit;
using uikit::i18n::tr;

namespace finder {

namespace {
constexpr double kPi = 3.14159265358979;
constexpr double kFadeIn = 0.35, kSweepPeriod = 1.9, kSweepActive = 1.5, kBreath = 2.6, kPillIn = 0.35, kCount = 0.6;

double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }
double easeOutCubic(double x) { x = clamp01(x); return 1.0 - std::pow(1.0 - x, 3.0); }
double easeInOutCubic(double x) { x = clamp01(x); return x < 0.5 ? 4 * x * x * x : 1.0 - std::pow(-2 * x + 2, 3.0) / 2.0; }
double easeInOutSine(double x) { return -(std::cos(kPi * clamp01(x)) - 1.0) / 2.0; }
double smooth(double a, double b, double x) { const double t = clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); }

// Blue, violet, pink, cyan, around and back to blue.
const Color kPalette[] = {Color::hex(0x3b82ff), Color::hex(0xa66bff), Color::hex(0xff5fa8), Color::hex(0x35d0ff)};
Color paletteAt(double s) {
    s -= std::floor(s);
    const double f = s * 4.0;
    const int i = static_cast<int>(f) % 4;
    return kPalette[i].mix(kPalette[(i + 1) % 4], static_cast<float>(f - std::floor(f)));
}
}  // namespace

double OcrEffect::sweepTimeFor(double v) {
    double lo = 0, hi = 1;
    for (int i = 0; i < 14; ++i) { const double mid = (lo + hi) / 2; (easeInOutCubic(mid) < v ? lo : hi) = mid; }
    return (lo + hi) / 2 * kRevealSweep;
}

void OcrEffect::start(double now) {
    m_phase = Phase::Scanning;
    m_start = now;
    m_finish = -1;
    m_dismiss = -1;
    m_lines.clear();
    m_words = 0;
}

void OcrEffect::finish(double now, std::vector<NormRect> lines, int words) {
    if (m_phase != Phase::Scanning) start(now);
    m_phase = Phase::Revealing;
    m_finish = std::max(now, m_start + kMinScan);  // a result that was cached still gets one visible pass
    m_lines = std::move(lines);
    m_words = words;
}

void OcrEffect::dismiss(double now) {
    if (m_phase == Phase::Settled || m_phase == Phase::Revealing) m_dismiss = now;
}

bool OcrEffect::animating(double now) const {
    switch (m_phase) {
        case Phase::Idle: return false;
        case Phase::Scanning: return true;
        case Phase::Revealing: case Phase::Settled: {
            const double end = m_finish + std::max(kRevealSweep + kFlash, kPillHold + kFadeOut) + 0.1;
            if (m_dismiss >= 0 && now < m_dismiss + 0.3) return true;
            return now < end;
        }
    }
    return false;
}

void OcrEffect::draw(Painter& p, const Rect& r, double now, bool reduced) const {
    if (m_phase == Phase::Idle) return;
    const bool scanning = m_phase == Phase::Scanning || now < m_finish;  // a result is held back until the pass is seen
    const double t = now - m_start;
    const double ft = scanning ? 0.0 : now - m_finish;                   // seconds since the result is shown
    const Theme& th = theme();
    const bool dark = th.isDark();
    const float sc = std::clamp(std::min(r.width, r.height) / 640.0f, 0.7f, 1.5f);

    double lineFade = 1.0;  // outlines after the user dismissed them
    if (m_dismiss >= 0) lineFade = 1.0 - clamp01((now - m_dismiss) / 0.25);

    p.pushClip(r, 4.0f);

    // --- the glow on the edge and the veil (scanning, then fading out) ---
    double glow = reduced ? easeOutCubic(t / 0.25) : easeOutCubic(t / kFadeIn);
    if (!scanning) glow *= 1.0 - smooth(0.2, 0.2 + 0.7, ft);
    if (m_phase == Phase::Settled && m_dismiss < 0 && ft > 1.0) glow = 0;
    if (glow > 0.003) {
        p.fillRect(r, Color::black(static_cast<float>(0.05 * glow)));
        const double breath = reduced ? 0.85 : 0.80 + 0.20 * std::sin(2 * kPi * t / kBreath);
        const double drift = reduced ? 0.0 : t * 0.10;
        const double widths[] = {2.0, 5.5, 10.0, 16.0}, alphas[] = {0.62, 0.30, 0.15, 0.07};
        const double perim = 2 * (r.width + r.height);
        for (int k = 0; k < 4; ++k) {
            const float w = static_cast<float>(widths[k]) * sc;
            const float a = static_cast<float>(alphas[k] * glow * breath);
            // Four edges, each in three pieces so the colour can change along it. s runs around the perimeter
            // (top left to right, right downwards, bottom right to left, left upwards).
            struct Edge { Rect rect; double s0, len; bool reversed; };
            const Edge edges[4] = {
                {{r.x, r.y, r.width, w}, 0.0, r.width, false},
                {{r.right() - w, r.y, w, r.height}, r.width, r.height, false},
                {{r.x, r.bottom() - w, r.width, w}, r.width + r.height, r.width, true},
                {{r.x, r.y, w, r.height}, 2 * r.width + r.height, r.height, true}};
            for (const auto& e : edges) {
                const bool horizontal = e.rect.width > e.rect.height;
                for (int seg = 0; seg < 3; ++seg) {
                    const double g0 = seg / 3.0, g1 = (seg + 1) / 3.0;  // position along the edge, in coordinate order
                    auto col = [&](double g) { return paletteAt((e.s0 + e.len * (e.reversed ? 1.0 - g : g)) / perim + drift).multipliedAlpha(a); };
                    Rect q = e.rect;
                    if (horizontal) { q.x = e.rect.x + static_cast<float>(e.rect.width * g0); q.width = static_cast<float>(e.rect.width / 3.0 + 0.5); }
                    else { q.y = e.rect.y + static_cast<float>(e.rect.height * g0); q.height = static_cast<float>(e.rect.height / 3.0 + 0.5); }
                    const Point s0 = horizontal ? Point{q.x, q.y} : Point{q.x, q.y}, s1 = horizontal ? Point{q.right(), q.y} : Point{q.x, q.bottom()};
                    p.fillLinearGradient(q, 0.0f, col(g0), col(g1), s0, s1);
                }
            }
        }
    }

    // --- the light: loops while scanning; one last, slower pass reveals the lines ---
    auto lightAt = [&](float y, double strength, double hueShift) {
        const float band = std::clamp(r.height * 0.26f, 70.0f * sc, 240.0f * sc);
        const double shimmer = reduced ? 1.0 : 0.88 + 0.12 * std::sin(t * 9.0);
        const Color tint = paletteAt(hueShift);
        const float a = static_cast<float>(strength * shimmer);
        p.fillVerticalGradient({r.x, y - band, r.width, band}, 0.0f, tint.multipliedAlpha(0.0f), tint.multipliedAlpha(0.30f * a));
        // The leading edge: a bright core over a multi-colour line, with a soft halo below it.
        const int n = 6;
        for (int i = 0; i < n; ++i) {
            const float x0 = r.x + r.width * static_cast<float>(i) / n, x1 = r.x + r.width * static_cast<float>(i + 1) / n;
            const Color c0 = paletteAt(hueShift + static_cast<double>(i) / n * 0.6), c1 = paletteAt(hueShift + static_cast<double>(i + 1) / n * 0.6);
            p.fillLinearGradient({x0, y - 1.5f, x1 - x0, 3.0f}, 0.0f, c0.multipliedAlpha(0.95f * a), c1.multipliedAlpha(0.95f * a), {x0, y}, {x1, y});
            p.fillLinearGradient({x0, y + 1.5f, x1 - x0, 12.0f * sc}, 0.0f, c0.multipliedAlpha(0.30f * a), c1.multipliedAlpha(0.30f * a), {x0, y}, {x1, y});
        }
        p.fillRect({r.x, y - 0.5f, r.width, 1.0f}, Color::white(0.75f * a));
    };
    float sweepFront = -1;  // normalised height of the reveal front, -1 = none
    if (!reduced) {
        if (scanning) {
            const double phase = std::fmod(t, kSweepPeriod), pass = std::floor(t / kSweepPeriod);
            if (phase < kSweepActive) {
                const double u = easeInOutSine(phase / kSweepActive);
                const double edgeFade = std::min(smooth(0.0, 0.12, phase / kSweepActive), 1.0 - smooth(0.88, 1.0, phase / kSweepActive));
                lightAt(r.y + static_cast<float>(u) * r.height, glow * edgeFade, pass * 0.23 + t * 0.05);
            }
        } else if (ft < kRevealSweep + 0.15) {
            const double u = easeInOutCubic(ft / kRevealSweep);
            sweepFront = static_cast<float>(u);
            const double edgeFade = 1.0 - smooth(kRevealSweep - 0.05, kRevealSweep + 0.15, ft);
            lightAt(r.y + static_cast<float>(u) * r.height, edgeFade, 0.1 + t * 0.05);
        }
    }

    // --- the lines of text, lit as the front passes, then a thin outline ---
    if (!scanning && !m_lines.empty() && lineFade > 0.003) {
        const int n = static_cast<int>(m_lines.size());
        for (int i = 0; i < n; ++i) {
            const NormRect& l = m_lines[static_cast<std::size_t>(i)];
            const double at = reduced ? 0.0 : sweepTimeFor(clamp01(l.y + l.h * 0.5f));
            const double age = (ft - at) / kFlash;
            if (age <= 0) continue;
            const Color hue = paletteAt(0.05 + 0.7 * static_cast<double>(i) / std::max(1, n - 1));
            const double lf = lineFade * (reduced ? easeOutCubic(ft / 0.25) : 1.0);
            const double flash = reduced ? 0.0 : easeOutCubic(age / 0.18) * (1.0 - 0.85 * smooth(0.18, 1.0, age));
            const double settle = easeOutCubic(age / 0.5);
            const float grow = reduced ? 0.0f : static_cast<float>(3.0 * sc * (1.0 - easeOutCubic(age / 0.35)));
            const Rect box{r.x + l.x * r.width, r.y + l.y * r.height, l.w * r.width, l.h * r.height};
            const Rect drawn = box.outset(1.5f * sc + grow);
            const float fillA = static_cast<float>(lf * (0.07 * settle + 0.45 * flash));
            if (fillA > 0.002f) p.fillRoundedRect(drawn, 4.0f, hue.multipliedAlpha(fillA));
            const float lineA = static_cast<float>(lf * (dark ? 0.75 : 0.85) * settle);
            p.strokeRoundedRect(box.outset(1.5f * sc), 3.5f, hue.multipliedAlpha(lineA), 1.0f);
            if (!reduced && age < 0.55) {
                // A glint runs along the line: a short white-to-clear gradient clipped to the line.
                const float gw = std::max(24.0f, box.width * 0.18f);
                const float gx = box.x - gw + (box.width + gw) * static_cast<float>(easeInOutSine(age / 0.55));
                p.pushClip(box.outset(1.5f * sc), 3.5f);
                const float ga = static_cast<float>(0.85 * lf * (1.0 - smooth(0.35, 0.55, age)));
                p.fillLinearGradient({gx, box.y, gw * 0.5f, box.height}, 0.0f, Color::white(0.0f), Color::white(ga), {gx, 0}, {gx + gw * 0.5f, 0});
                p.fillLinearGradient({gx + gw * 0.5f, box.y, gw * 0.5f, box.height}, 0.0f, Color::white(ga), Color::white(0.0f), {gx + gw * 0.5f, 0}, {gx + gw, 0});
                p.popClip();
            }
        }
    }
    p.popClip();

    // --- the pill: what it is doing, then what it found ---
    const double inT = reduced ? 1.0 : easeOutCubic(t / kPillIn);
    double pillA = inT;
    float dx = 0, dy = reduced ? 0.0f : static_cast<float>(-10.0 * (1.0 - inT));
    std::string text = tr("Recognising text…");
    if (!scanning) {
        pillA = 1.0 - smooth(kPillHold, kPillHold + kFadeOut, ft);
        if (m_dismiss >= 0) pillA = std::min(pillA, 1.0 - clamp01((now - m_dismiss) / 0.25));
        if (m_lines.empty()) {
            text = tr("No text found");
            if (!reduced) dx = static_cast<float>(7.0 * std::exp(-6.0 * ft) * std::sin(2 * kPi * 3.0 * ft)) * (ft < 0.6 ? 1.0f : 0.0f);
        } else {
            const int shown = reduced ? m_words : static_cast<int>(std::lround(m_words * easeOutCubic(ft / kCount)));
            text = tr("Text found: %1 words");
            text.replace(text.find("%1"), 2, std::to_string(shown));
        }
    }
    if (pillA > 0.003) {
        const Font f = th.font(TextStyle::Subheadline);
        const float w = p.measureText(text, f) + 46;
        const Rect pill{r.center().x - w * 0.5f + dx, r.y + 14 + dy, w, 28};
        p.pushOpacity(static_cast<float>(pillA));
        p.drawShadow(pill, 14.0f, Color::black(0.25f), 12.0f, {0, 3});
        p.fillRoundedRect(pill, 14.0f, Color::rgb8(24, 24, 30, 0.74f), Color::white(0.14f), 1.0f);
        const Color star = scanning ? paletteAt(t * 0.25) : (m_lines.empty() ? Color::hex(0xff9f0a) : paletteAt(0.1));
        p.drawIcon(Icon::Sparkles, {pill.x + 10, pill.y + 7, 14, 14}, star);
        p.drawText(text, {pill.x + 30, pill.y, pill.width - 36, pill.height}, f, Color::white());
        p.popOpacity();
    }
}

}  // namespace finder
