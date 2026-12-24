#include "uikit/widgets/segmented_control.hpp"

#include <cmath>

#include "../render/font.hpp"
#include "uikit/app.hpp"
#include "uikit/painter.hpp"

namespace uikit {

namespace {
constexpr float kInset = 2;
constexpr float kSegPad = 14;
}  // namespace

SegmentedControlView::SegmentedControlView(std::vector<Segment> segments, int selected)
    : m_segments(std::move(segments)), m_selected(selected), m_knob(static_cast<float>(selected)) {}

void SegmentedControlView::setSelected(int index, bool notify) {
    if (m_segments.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(m_segments.size()) - 1);
    if (index == m_selected) return;
    m_selected = index;
    m_knob.animateTo(static_cast<float>(index), now(), Transition{0.42f, Curve::Bouncy});
    invalidate();
    if (notify && m_onChange) m_onChange(index);
}

Size SegmentedControlView::measureContent(Size /*available*/) {
    const Font f = theme().font(TextStyle::Body);
    float w = 0;
    for (const auto& s : m_segments) {
        float sw = s.title.empty() ? 16.0f : render::measureText(s.title, f);
        if (!s.title.empty() && s.icon != Icon::None) sw += 19;
        w = std::max(w, sw);
    }
    // Equal-width segments, like NSSegmentedControl's "fill equally".
    float segW = std::ceil(w) + kSegPad * 2;
    return {segW * static_cast<float>(m_segments.size()) + kInset * 2, controlHeight()};
}

Rect SegmentedControlView::segmentRect(int index) const {
    Rect r = frame().inset(kInset);
    float w = r.width / static_cast<float>(std::max<size_t>(1, m_segments.size()));
    return {r.x + w * static_cast<float>(index), r.y, w, r.height};
}

int SegmentedControlView::segmentAt(Point p) const {
    for (int i = 0; i < static_cast<int>(m_segments.size()); ++i) {
        if (segmentRect(i).contains(p)) return i;
    }
    return -1;
}

void SegmentedControlView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const bool dark = t.isDark();
    const Rect r = frame();
    const float radius = r.height * 0.5f;

    p.fillRoundedRect(r, radius, dark ? Color::white(0.08f) : Color::black(0.06f));
    p.strokeRoundedRect(r, radius, dark ? Color::white(0.08f) : Color::black(0.04f), 0.5f);

    // Hover wash on non-selected segments.
    if (m_hoverSegment >= 0 && m_hoverSegment != m_selected) {
        Rect h = segmentRect(m_hoverSegment);
        p.fillRoundedRect(h, h.height * 0.5f, c.hover.multipliedAlpha(hoverAmount()));
    }

    // Sliding knob between segments (jelly spring, stretches while moving).
    const int last = static_cast<int>(m_segments.size()) - 1;
    const float k = std::clamp(sample(m_knob), 0.0f, static_cast<float>(last));
    const float i0 = std::floor(k);
    Rect a = segmentRect(static_cast<int>(i0));
    Rect b = segmentRect(std::min(static_cast<int>(i0) + 1, last));
    Rect knob = lerp(a, b, k - i0);
    const float tNow = now();
    if (m_lastT > 0.0) {
        const float dt = static_cast<float>(std::max(1e-3, tNow - m_lastT));
        const float v = std::abs(k - m_lastK) * a.width / dt;
        const float target = std::clamp(v / 900.0f, 0.0f, 1.0f);
        m_stretch += (target - m_stretch) * std::min(1.0f, dt * 20.0f);
    }
    m_lastK = k;
    m_lastT = tNow;
    if (m_stretch > 0.002f || m_knob.isAnimating(tNow)) requestAnimationFrame();
    const float press = m_pressedSegment == m_selected ? pressAmount() : 0.0f;
    const float kw = a.width * (1.0f + 0.05f * m_stretch) - press * 2.0f;
    const float kh = a.height * (1.0f - 0.08f * m_stretch) - press * 1.0f;
    const Rect kk{knob.center().x - kw * 0.5f, knob.center().y - kh * 0.5f, kw, kh};
    MaterialStyle lens = t.material(Material::Knob);
    lens.interaction = std::clamp(std::max(press, hoverAmount() * 0.25f), 0.0f, 1.0f);
    p.drawMaterial(kk, kk.height * 0.5f, lens);

    const Font f = t.font(TextStyle::Body);
    for (int i = 0; i < static_cast<int>(m_segments.size()); ++i) {
        const auto& s = m_segments[static_cast<size_t>(i)];
        Rect sr = segmentRect(i);
        Color text = c.label;
        Font sf = i == m_selected ? f.withWeight(FontWeight::Medium) : f;
        float tw = s.title.empty() ? 0.0f : p.measureText(s.title, sf);
        float iw = s.icon != Icon::None ? 14.0f : 0.0f;
        float total = tw + iw + (tw > 0 && iw > 0 ? 5.0f : 0.0f);
        float x = sr.center().x - total * 0.5f;
        if (iw > 0) {
            p.drawIcon(s.icon, {x, sr.center().y - 7, 14, 14}, text);
            x += iw + 5;
        }
        if (tw > 0) p.drawText(s.title, {p.snap(x), sr.y, tw, sr.height}, sf, text);
        // Hairline separators between unselected neighbours (hidden next to the knob).
        if (i > 0 && i != m_selected && i - 1 != m_selected) {
            float px = 1.0f / p.scale();
            p.fillRect({p.snap(sr.x), sr.y + 6, px, sr.height - 12}, c.separator);
        }
    }
}

bool SegmentedControlView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    m_pressedSegment = segmentAt(e.position);
    return m_pressedSegment >= 0;
}

void SegmentedControlView::onPointerMove(const PointerEvent& e) {
    int s = segmentAt(e.position);
    if (s != m_hoverSegment) {
        m_hoverSegment = s;
        invalidate();
    }
}

void SegmentedControlView::onPointerUp(const PointerEvent& e) {
    int s = segmentAt(e.position);
    if (s >= 0 && s == m_pressedSegment) setSelected(s, true);
    m_pressedSegment = -1;
}

bool SegmentedControlView::onKeyDown(const KeyEvent& e) {
    if (e.key == Key::Left) {
        setSelected(m_selected - 1, true);
        return true;
    }
    if (e.key == Key::Right) {
        setSelected(m_selected + 1, true);
        return true;
    }
    return false;
}

}  // namespace uikit
