#include "uikit/widgets/slider.hpp"

#include <cmath>

#include "uikit/app.hpp"
#include "uikit/painter.hpp"

namespace uikit {

SliderView::SliderView(float value, float min, float max)
    : m_value(std::clamp(value, std::min(min, max), std::max(min, max))), m_min(min), m_max(max), m_visual(m_value) {}

void SliderView::setValue(float value, bool notify) {
    value = std::clamp(value, std::min(m_min, m_max), std::max(m_min, m_max));
    if (m_step > 0) value = m_min + std::round((value - m_min) / m_step) * m_step;
    if (value == m_value) return;
    m_value = value;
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
    return {w, std::max(m.sliderKnobHeight + 4, 20.0f)};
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

void SliderView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const float f = std::clamp(sample(m_visual) - m_min, 0.0f, m_max - m_min) / std::max(1e-6f, m_max - m_min);
    const float hover = hoverAmount();
    const float press = pressAmount();
    const Rect track = trackRect();
    const Rect knob = knobRect(f);

    p.fillRoundedRect(track, track.height * 0.5f, c.fill.mix(c.tertiaryLabel, hover * 0.25f));
    Rect filled{track.x, track.y, knob.center().x - track.x, track.height};
    p.fillRoundedRect(filled, track.height * 0.5f, c.accent);

    // Jelly knob: small pill at rest, grows into a capsule while pressed or
    // dragged, stretches along the movement and springs after the pointer.
    const float tNow = now();
    const float travel = std::max(1.0f, track.width - t.metrics.sliderKnobWidth);
    if (m_prevT > 0.0) {
        const float dt = static_cast<float>(std::max(1e-3, tNow - m_prevT));
        const float v = std::abs(f - m_prevF) * travel / dt;
        const float target = std::clamp(v / 650.0f, 0.0f, 1.0f);
        m_stretch += (target - m_stretch) * std::min(1.0f, dt * 20.0f);
    }
    m_prevF = f;
    m_prevT = tNow;
    const float active = std::max(press, m_dragging ? 1.0f : 0.0f);
    if (active > 0.01f || m_stretch > 0.002f || m_visual.isAnimating(tNow)) requestAnimationFrame();
    const float grow = active * 2.6f;
    const float kw = knob.width + grow * 2.0f + m_stretch * 7.0f;
    const float kh = std::max(8.0f, knob.height + grow * 2.0f - m_stretch * 3.0f);
    const Rect k{knob.center().x - kw * 0.5f, knob.center().y - kh * 0.5f, kw, kh};
    MaterialStyle lens = t.material(Material::Knob);
    lens.interaction = std::clamp(std::max(hover * 0.3f, active), 0.0f, 1.0f);
    p.drawMaterial(k, k.height * 0.5f, lens);
}

void SliderView::setFromPosition(float x) {
    const auto& m = theme().metrics;
    Rect c = contentRect();
    float travel = std::max(1.0f, c.width - m.sliderKnobWidth);
    float f = (x - c.x - m.sliderKnobWidth * 0.5f) / travel;
    float value = std::clamp(m_min + std::clamp(f, 0.0f, 1.0f) * (m_max - m_min), std::min(m_min, m_max),
                             std::max(m_min, m_max));
    if (m_step > 0) value = m_min + std::round((value - m_min) / m_step) * m_step;
    if (value == m_value) return;
    m_value = value;
    m_visual.animateTo(value, now(), Transition{0.24f, Curve::Spring});
    invalidate();
    if (m_onChange) m_onChange(m_value);
}

bool SliderView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    m_dragging = true;
    Rect knob = knobRect(fraction());
    if (knob.outset(3).contains(e.position)) {
        m_grabOffset = knob.center().x - e.position.x;
    } else {
        // Jump to the click with the same spring follow as a drag.
        m_grabOffset = 0;
        setFromPosition(e.position.x);
    }
    return true;
}

void SliderView::onPointerMove(const PointerEvent& e) {
    if (m_dragging) setFromPosition(e.position.x + m_grabOffset);
}

void SliderView::onPointerUp(const PointerEvent& /*e*/) { m_dragging = false; }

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
