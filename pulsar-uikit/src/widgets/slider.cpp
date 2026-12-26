#include "uikit/widgets/slider.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "uikit/app.hpp"
#include "uikit/painter.hpp"

namespace uikit {

namespace {

constexpr float kTrackPx = 5.0f;       // Pulsar: slim 5pt rail
constexpr float kSlideDuration = 0.22f;

Point cubicPoint(Point p0, Point p1, Point p2, Point p3, float t) {
    const float u = 1.0f - t;
    return {u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x,
            u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y};
}

/// GTK's _gtk_pulsar_draw_glass_liquid (80x52 viewBox): accent line that flares open in a V groove
/// on the left rim and turns into a thick rounded bar. The outline is mapped into `lb`; the shape
/// is star-shaped around the bar, so a triangle fan covers it exactly. Triangles are dilated a
/// little (cornerRadius) so the shared fan edges overlap instead of leaving antialiasing seams.
void drawLiquidShape(Painter& p, const Rect& lb, float trackPx, const Color& accent, float grow,
                     float alpha) {
    if (lb.width <= 0 || lb.height <= 0) return;
    const float sx = lb.width / 80.0f;
    const float sy = lb.height / 52.0f;
    const float bar = std::clamp(trackPx * 52.0f / lb.height, 5.0f, 26.0f);
    const float mouth = std::max(18.0f, bar * 1.6f);
    const float bt = 26.0f - bar * 0.5f;
    const float bb = 26.0f + bar * 0.5f;
    const float mt = 26.0f - mouth * 0.5f;
    const float mb = 26.0f + mouth * 0.5f;

    std::vector<Point> raw;
    raw.reserve(40);
    // Top flare: cubic (0,mt) -> (14,bt).
    for (int i = 0; i <= 8; ++i) raw.push_back(cubicPoint({0, mt}, {2, mt}, {11, bt}, {14, bt}, i / 8.0f));
    // Straight top of the bar to the rounded end.
    raw.push_back({46, bt});
    // Right semicircle around (46, 26) from -pi/2 to +pi/2.
    const float r = bar * 0.5f;
    for (int i = 1; i <= 10; ++i) {
        const float a = -std::numbers::pi_v<float> * 0.5f + std::numbers::pi_v<float> * (i / 10.0f);
        raw.push_back({46.0f + r * std::cos(a), 26.0f + r * std::sin(a)});
    }
    // Bottom straight, then the cubic back to the mouth.
    raw.push_back({14, bb});
    for (int i = 1; i <= 8; ++i) raw.push_back(cubicPoint({14, bb}, {11, bb}, {2, mb}, {0, mb}, i / 8.0f));

    std::vector<Point> pts;
    pts.reserve(raw.size());
    for (const Point& q : raw) pts.push_back({lb.x + q.x * sx, lb.y + q.y * sy});
    const Point hub{lb.x + 30.0f * sx, lb.y + 26.0f * sy};
    const Color c = accent.withAlpha(alpha);
    for (size_t i = 0; i < pts.size(); ++i) {
        const Point& a = pts[i];
        const Point& b = pts[(i + 1) % pts.size()];
        if (std::hypot(b.x - a.x, b.y - a.y) < 1e-4f) continue;
        p.fillTriangle(hub, a, b, c, grow);
    }
}

}  // namespace

SliderView::SliderView(float value, float min, float max)
    : m_value(std::clamp(value, std::min(min, max), std::max(min, max))), m_min(min), m_max(max), m_visual(m_value) {}

void SliderView::setValue(float value, bool notify) {
    value = std::clamp(value, std::min(m_min, m_max), std::max(m_min, m_max));
    if (m_step > 0) value = m_min + std::round((value - m_min) / m_step) * m_step;
    if (value == m_value && !m_sliding) return;
    m_sliding = false;  // an external value wins over the click animation
    m_value = value;
    if (m_dragging || m_pressed)
        m_visual.set(value);
    else
        m_visual.animateTo(value, now(), Transition{0.34f, Curve::Spring});
    invalidate();
    if (notify && m_onChange) m_onChange(m_value);
}

void SliderView::setRange(float min, float max) {
    m_min = min;
    m_max = max;
    setValue(m_value);
}

void SliderView::setStep(float step) {
    m_step = step;
    setValue(m_value);
}

Size SliderView::measureContent(Size available) {
    const auto& m = theme().metrics;
    float w = std::isfinite(available.width) ? std::max(available.width, 80.0f) : 160.0f;
    return {w, std::max(m.sliderKnobHeight + 8, 28.0f)};
}

float SliderView::fraction() const {
    float range = m_max - m_min;
    return range != 0 ? (m_visual.value(now()) - m_min) / range : 0.0f;
}

Rect SliderView::trackRect() const {
    const auto& m = theme().metrics;
    Rect c = contentRect();
    return {c.x, c.center().y - m.sliderTrackHeight * 0.5f, c.width, m.sliderTrackHeight};
}

Rect SliderView::knobRect(float f) const {
    const auto& m = theme().metrics;
    Rect c = contentRect();
    float travel = c.width - m.sliderKnobWidth;
    return {c.x + travel * std::clamp(f, 0.0f, 1.0f), c.center().y - m.sliderKnobHeight * 0.5f, m.sliderKnobWidth,
            m.sliderKnobHeight};
}

void SliderView::focusRingShape(Rect& rect, CornerRadii& radii) const {
    rect = knobRect(fraction());
    radii = CornerRadii(rect.height * 0.5f);
}

float SliderView::valueAt(float x) const {
    const auto& m = theme().metrics;
    Rect c = contentRect();
    float travel = std::max(1.0f, c.width - m.sliderKnobWidth);
    float f = (x - c.x - m.sliderKnobWidth * 0.5f) / travel;
    float value = std::clamp(m_min + std::clamp(f, 0.0f, 1.0f) * (m_max - m_min), std::min(m_min, m_max),
                             std::max(m_min, m_max));
    if (m_step > 0) value = m_min + std::round((value - m_min) / m_step) * m_step;
    return value;
}

void SliderView::setFromPosition(float x) {
    const float value = valueAt(x);
    if (value == m_value) return;
    m_value = value;
    m_visual.set(value);
    invalidate();
    if (m_onChange) m_onChange(m_value);
}

void SliderView::trackDrag(float x) {
    // GTK range_jelly_track: low-pass the pointer speed over ~60 ms, cap at 4000 px/s.
    const double tNow = now();
    if (m_lastDragUpdateT > 0.0) {
        const double dtD = tNow - m_lastDragUpdateT;
        if (dtD > 0.0001) {
            const float dt = static_cast<float>(dtD);
            const float speed = std::min(std::abs(x - m_lastDragX) / dt, 4000.0f);
            const float alpha = 1.0f - std::exp(-dt / 0.060f);
            m_dragVelocity += (speed - m_dragVelocity) * std::clamp(alpha, 0.0f, 1.0f);
        }
    }
    m_lastDragUpdateT = tNow;
    m_lastDragX = x;
}

void SliderView::kickGlass() {
    if (m_glassT < 0.05f) m_glassV = 22.0f;
}

void SliderView::startSlideTo(float x) {
    const float target = valueAt(x);
    m_animFrom = m_value;
    m_animTo = target;
    m_animStart = now();
    m_sliding = true;
    kickGlass();
    invalidate();
}

void SliderView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const bool dark = t.isDark();
    const double tNow = now();
    const float dt = m_springT > 0.0 ? static_cast<float>(tNow - m_springT) : 0.0f;
    m_springT = tNow;

    // Trough click animation (GTK range_anim_tick): 0.22 s, ease-out cubic, capsule stays on screen.
    if (m_sliding) {
        const float u = static_cast<float>((tNow - m_animStart) / kSlideDuration);
        float value;
        if (u >= 1.0f) {
            value = m_animTo;
            m_sliding = false;
        } else {
            const float eased = 1.0f - std::pow(1.0f - u, 3.0f);
            value = m_animFrom + (m_animTo - m_animFrom) * eased;
        }
        if (m_step > 0) value = m_min + std::round((value - m_min) / m_step) * m_step;
        value = std::clamp(value, std::min(m_min, m_max), std::max(m_min, m_max));
        if (value != m_value) {
            m_value = value;
            m_visual.set(value);
            if (m_onChange) m_onChange(m_value);
        }
        invalidate();
    }

    const float f = std::clamp(fraction(), 0.0f, 1.0f);
    const Rect track = trackRect();
    const Rect base = knobRect(f);
    const bool glass = glassActive();

    // Track: slim rail with the accent fill up to the handle.
    const float trackRadius = track.height * 0.5f;
    p.fillRoundedRect(track, trackRadius, dark ? Color::white(0.18f) : Color::black(0.14f));
    const Rect filled{track.x, track.y, std::max(track.height, base.center().x - track.x), track.height};
    p.fillRoundedRect(filled, trackRadius, c.accent);

    // Jelly springs, updated every frame like the GTK tick callbacks.
    const bool grabbing = m_pressed || m_dragging;
    if (grabbing) {
        // range_jelly_tick: with no drag events for 55 ms, the sampled speed decays fast.
        if (tNow - m_lastDragUpdateT > 0.055) m_dragVelocity *= 0.55f;
    } else {
        m_dragVelocity = 0.0f;
    }
    const float norm = grabbing ? std::clamp(m_dragVelocity / 1800.0f, 0.0f, 1.0f) : 0.0f;
    const float amount = jellyAmount();  // 0 = flat slider: the handle keeps its size, the capsule still shows
    const float stretch = grabbing ? 0.32f * norm : 0.0f;
    const float targetX = grabbing ? 1.0f + (0.20f + stretch) * amount : 1.0f;
    const float targetY = grabbing ? 1.0f + (0.08f - stretch * 0.72f) * amount : 1.0f;
    m_sx.step(targetX, dt, 620.0f, 12.0f);
    m_sy.step(targetY, dt, 620.0f, 12.0f);

    // Capsule growth spring (range_glass_tick / range_glass_kick).
    float gdt = dt;
    if (!glass) {
        m_glassT = 0.0f;
        m_glassV = 0.0f;
    } else {
        if (gdt <= 0.0f) gdt = 1.0f / 240.0f;
        gdt = std::clamp(gdt, 0.0f, 0.05f);
        if (amount <= 0.0f) {  // no springy growth: the capsule is simply there
            m_glassT = 1.0f;
            m_glassV = 0.0f;
        }
        for (int i = 0; i < 4 && amount > 0.0f; ++i) {
            const float h = gdt * 0.25f;
            m_glassV += ((1.0f - m_glassT) * 280.0f - m_glassV * 11.0f) * h;
            m_glassT += m_glassV * h;
        }
        if (std::abs(m_glassT - 1.0f) < 0.002f && std::abs(m_glassV) < 0.02f) {
            m_glassT = 1.0f;
            m_glassV = 0.0f;
        }
    }

    const bool capsule = glass && m_glassT > 0.002f;
    if (capsule) {
        // range_draw_glass capsule (sized to our smaller 24x16 handle), grown by glass_t and
        // squashed by the handle jelly. Render scales are clamped like gtkwidget.c so the spring
        // overshoot never balloons the capsule.
        const float grow = 0.86f + 0.14f * m_glassT;
        const float cx = base.center().x;
        const float cy = base.center().y;
        const float sx = std::clamp(m_sx.value, 0.72f, 1.26f);
        const float sy = std::clamp(m_sy.value, 0.86f, 1.04f);
        const float cw = 32.0f * grow * sx;
        const float ch = 24.0f * grow * sy;
        if (cw > 0.0f && ch > 0.0f) {
            const Rect cap{cx - cw * 0.5f, cy - ch * 0.5f, cw, ch};
            const float capR = std::min(cap.width, cap.height) * 0.48f;
            p.drawShadow(cap, capR, Color::black(0.26f), 14.0f, {0, 5});

            // Body: light = black wash (0.18 / 0.09 / 0.23); dark = flat white 0.14.
            p.pushClip(cap, capR);
            if (dark) {
                p.fillRect(cap, Color::white(0.14f));
            } else {
                const float midY = cap.y + cap.height * 0.5f;
                p.fillLinearGradient({cap.x, cap.y, cap.width, cap.height * 0.5f}, {}, Color::black(0.18f),
                                     Color::black(0.09f), {cap.x, cap.y}, {cap.x, midY});
                p.fillLinearGradient({cap.x, midY, cap.width, cap.height * 0.5f}, {}, Color::black(0.09f),
                                     Color::black(0.23f), {cap.x, midY}, {cap.x, cap.bottom()});
            }

            // Liquid: inset 2px, clipped to the same rounded rect. A soft halo (two dilated copies)
            // stands in for the blurred copy, then the crisp core.
            const Rect lb = cap.inset(2.0f);
            const float lbR = std::min(lb.width, lb.height) * 0.48f;
            p.pushClip(lb, lbR);
            drawLiquidShape(p, lb, kTrackPx, c.accent, 2.0f, 0.12f);
            drawLiquidShape(p, lb, kTrackPx, c.accent, 1.1f, 0.20f);
            drawLiquidShape(p, lb, kTrackPx, c.accent, 0.55f, 1.0f);
            p.popClip();

            // Two reflections, bright on the edge and gone within 18% of the height.
            const float inset = dark ? std::max(3.5f, cap.height * 0.10f) : 0.0f;
            const bool innerClip = inset > 0.0f;
            if (innerClip) {
                const Rect ib = cap.inset(inset);
                p.pushClip(ib, std::min(ib.width, ib.height) * 0.48f);
            }
            const float bandH = cap.height * 0.18f;
            const Color clear = Color::white(0.0f);
            // Top bloom: 0: 0.52, 0.45: 0.14, 1: 0.0
            float top = cap.y + inset;
            float mid = top + bandH * 0.45f;
            p.fillLinearGradient({cap.x, top, cap.width, bandH * 0.45f}, {}, Color::white(0.52f), Color::white(0.14f),
                                 {cap.x, top}, {cap.x, mid});
            p.fillLinearGradient({cap.x, mid, cap.width, bandH * 0.55f}, {}, Color::white(0.14f), clear,
                                 {cap.x, mid}, {cap.x, top + bandH});
            // Bottom bloom: 0: 0.0, 0.45: 0.12, 1: 0.48
            const float bot = cap.bottom() - inset - bandH;
            const float bmid = bot + bandH * 0.45f;
            p.fillLinearGradient({cap.x, bot, cap.width, bandH * 0.45f}, {}, clear, Color::white(0.12f),
                                 {cap.x, bot}, {cap.x, bmid});
            p.fillLinearGradient({cap.x, bmid, cap.width, bandH * 0.55f}, {}, Color::white(0.12f), Color::white(0.48f),
                                 {cap.x, bmid}, {cap.x, bot + bandH});
            if (innerClip) p.popClip();
            p.popClip();

            // One grey outline for both schemes, 1.6px.
            p.strokeRoundedRect(cap, capR, Color::rgb8(18, 18, 18, 0.55f), 1.6f);
        }
    } else if (!glass) {
        // Rest: compact squircle white thumb with a soft drop shadow; the elongated translucent
        // Liquid Glass capsule appears only while dragging or pressed.
        const float side = std::min(base.width, base.height);
        const Rect thumb{base.center().x - side * 0.5f, base.center().y - side * 0.5f, side, side};
        const float r = side * 0.34f;
        p.drawShadow(thumb, r, Color::black(dark ? 0.42f : 0.22f), 3.5f, {0, 1.5f});
        p.fillRoundedRect(thumb, r, Color::white(), dark ? Color::white(0.16f) : Color::black(0.07f), 0.5f);
        p.pushClip({thumb.x, thumb.y, thumb.width, thumb.height * 0.5f});
        p.strokeRoundedRect(thumb.inset(0.5f), r - 0.5f, Color::white(dark ? 0.22f : 0.92f), 0.7f);
        p.popClip();
    }

    // Frames only while something still moves: the handle springs, the capsule growth, the trough slide, a value
    // glide, or the pointer-speed estimate decaying while the pointer rests on a held handle. Nothing at rest.
    if (grabbing && m_dragVelocity < 1.0f) m_dragVelocity = 0.0f;
    const bool glassMoving = glass && (m_glassT != 1.0f || m_glassV != 0.0f);
    const bool speedDecaying = grabbing && m_dragVelocity > 0.0f;
    if (!m_sx.settled(targetX) || !m_sy.settled(targetY) || glassMoving || speedDecaying || m_sliding ||
        m_visual.isAnimating(now())) {
        requestAnimationFrame();
    }
}

bool SliderView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    m_pressed = true;
    m_dragging = false;
    m_sliding = false;
    m_pressX = e.position.x;
    m_dragVelocity = 0;
    m_lastDragT = m_lastDragUpdateT = now();
    m_lastDragX = e.position.x;
    m_springT = now();
    const Rect knob = knobRect(fraction());
    if (knob.outset(2).contains(e.position)) {
        m_dragging = true;
        m_grabOffset = knob.center().x - e.position.x;
        kickGlass();
    } else {
        m_grabOffset = 0;
        startSlideTo(e.position.x);
    }
    invalidate();
    return true;
}

void SliderView::onPointerMove(const PointerEvent& e) {
    if (!m_pressed) return;
    if (!m_dragging) {
        if (std::abs(e.position.x - m_pressX) <= 4.0f) return;
        // A drag started on the trough stops the slide and grabs the handle under the pointer.
        m_dragging = true;
        m_sliding = false;
        m_grabOffset = 0;
        m_lastDragT = now();
        m_lastDragUpdateT = now();
        m_lastDragX = e.position.x;
        m_dragVelocity = 0;
    }
    trackDrag(e.position.x + m_grabOffset);
    setFromPosition(e.position.x + m_grabOffset);
}

void SliderView::onPointerUp(const PointerEvent& /*e*/) {
    m_pressed = false;
    m_dragging = false;
    m_dragVelocity = 0;
    m_springT = now();
    invalidate();
}

bool SliderView::onKeyDown(const KeyEvent& e) {
    float step = m_step > 0 ? m_step : (m_max - m_min) / 20.0f;
    if (e.key == Key::Left || e.key == Key::Down) {
        setValue(m_value - step, true);
        return true;
    }
    if (e.key == Key::Right || e.key == Key::Up) {
        setValue(m_value + step, true);
        return true;
    }
    return false;
}

}  // namespace uikit
