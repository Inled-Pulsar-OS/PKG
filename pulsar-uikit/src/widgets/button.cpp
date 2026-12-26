#include "uikit/widgets/button.hpp"
#include "uikit/ui_translation.hpp"

#include <cmath>

#include "../render/font.hpp"
#include "uikit/app.hpp"
#include "uikit/glass.hpp"
#include "uikit/painter.hpp"

namespace uikit {

namespace {

Font buttonFont(ControlSize size, ButtonStyle style) {
    const Theme& t = theme();
    Font f = size == ControlSize::Small ? t.font(TextStyle::Subheadline) : t.font(TextStyle::Body);
    if (size == ControlSize::Large) f = f.withSize(14);
    // Pulsar button labels: one weight step heavier, Medium for glass/grey buttons and Semibold on colour.
    f.weight = (style == ButtonStyle::Prominent || style == ButtonStyle::Destructive) ? FontWeight::Semibold
                                                                                     : FontWeight::Medium;
    return f;
}

float iconSize(ControlSize size) {
    return size == ControlSize::Small ? 12.0f : size == ControlSize::Large ? 16.0f : 14.0f;
}

}  // namespace

ButtonView::ButtonView(std::string title) : m_title(uiText(title)) {}

void ButtonView::setTitle(std::string title) {
    m_title = uiText(title);
    invalidateLayout();
}

void ButtonView::setIcon(Icon icon) {
    m_icon = icon;
    invalidateLayout();
}

void ButtonView::setStyle(ButtonStyle style) {
    m_style = style;
    invalidateLayout();
}

void ButtonView::click() {
    if (!isEnabled()) return;
    if (m_onClick) m_onClick();
}

Size ButtonView::measureContent(Size /*available*/) {
    const float h = controlHeight();
    const Font f = buttonFont(m_controlSize, m_style);
    float w = 0;
    if (m_icon != Icon::None) w += iconSize(m_controlSize);
    if (!m_title.empty()) {
        if (w > 0) w += 5;
        w += std::ceil(render::measureText(m_title, f));
    }
    if (m_title.empty()) return {h + (m_style == ButtonStyle::Borderless ? 4.0f : 0.0f), h};
    const float pad = theme().metrics.controlPaddingH + (m_controlSize == ControlSize::Large ? 4.0f : 0.0f);
    return {std::max(w + pad * 2, h * 2.2f), h};
}

void ButtonView::onPressedChanged(bool pressed) {
    ControlView::onPressedChanged(pressed);
    // GTK jelly (gtkbutton.c): 0.93 squash under the finger, 520/12 bouncy spring back on release.
    // During an elastic drag the release is handled by onPointerUp with the drag anchor.
    if (m_dragging) {
        invalidate();
        return;
    }
    m_jelly.setAmount(jellyAmount());
    if (pressed) {
        m_jelly.pull(0.930f, 0.930f, 1100.0f, 20.0f);
    } else {
        m_jelly.pull(1.0f, 1.0f, 520.0f, 12.0f);
    }
    m_springT = now();
    invalidate();
}

void ButtonView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const bool dark = t.isDark();
    const double tNow = now();
    const float dt = m_springT > 0.0 ? static_cast<float>(tNow - m_springT) : 0.0f;
    m_springT = tNow;
    m_jelly.step(dt);
    if (!m_jelly.settled()) requestAnimationFrame();  // frames only while the spring moves; none at rest

    const Rect base = frame();
    float s1 = 1.0f, s2 = 1.0f;
    Vec2 u{1.0f, 0.0f};
    m_jelly.renderScale(s1, s2, u);
    const Affine2D xf = m_jelly.affine(base);
    const float radius = std::min(base.width, base.height) * 0.5f;
    const float hover = hoverAmount();
    const float press = pressAmount();
    const bool enabled = isEnabled();

    Color text = c.label;
    switch (m_style) {
        case ButtonStyle::Default: {
            // Borderless soft grey push button: hairline outer shadow, faint top inner highlight, no dark outline.
            Color fill = dark ? Color::white(0.10f).mix(Color::white(0.16f), hover).mix(Color::white(0.22f), press)
                              : Color::black(0.055f).mix(Color::black(0.075f), hover).mix(Color::black(0.11f), press);
            const Color hairline = dark ? Color::white(0.06f) : Color::black(0.05f);
            if (!dark) p.drawShadow(base, radius, Color::black(0.06f), 2.0f, {0, 1});
            p.fillRoundedRectAffine(base, radius, fill, hairline, 0.5f, xf);
            if (xf.isIdentity()) {
                p.pushClip({base.x, base.y, base.width, base.height * 0.5f});
                p.strokeRoundedRect(base.inset(0.5f), radius - 0.5f, Color::white(dark ? 0.10f : 0.55f), 0.7f);
                p.popClip();
            }
            break;
        }
        case ButtonStyle::Prominent:
        case ButtonStyle::Destructive: {
            Color baseFill = m_style == ButtonStyle::Prominent ? c.accent : c.destructive;
            Color fill = baseFill.mix(Color::white(0.12f), hover).mix(Color::black(0.16f), press);
            p.fillRoundedRectAffine(base, radius, fill, Color::transparent(), 0, xf);
            text = c.onAccent;
            break;
        }
        case ButtonStyle::Borderless: {
            Color fill = c.hover.multipliedAlpha(hover).mix(c.fill, press);
            if (fill.a > 0.001f) p.fillRoundedRectAffine(base, radius, fill, Color::transparent(), 0, xf);
            text = foreground().value_or(c.label);
            break;
        }
        case ButtonStyle::Glass: {
            if (!liquidGlassActive() || !xf.isIdentity()) {
                // Classic look (and warped presses, which the material cannot follow): a translucent capsule.
                Color fill = dark ? Color::white(0.12f).mix(Color::white(0.18f), hover).mix(Color::white(0.24f), press)
                                  : Color::black(0.06f).mix(Color::black(0.10f), hover).mix(Color::black(0.14f), press);
                p.fillRoundedRectAffine(base, radius, fill, Color::transparent(), 0, xf);
                break;
            }
            // A real lens of glass; hover and press light it up and strengthen the refraction.
            MaterialStyle glass = t.material(Material::Glass);
            glass.interaction = std::clamp(std::max(hover * 0.35f, press), 0.0f, 1.0f);
            glass.shadowOpacity *= 0.6f;
            glass.shadowBlur = 10;
            glass.shadowOffsetY = 3;
            p.drawMaterial(base, radius, glass);
            break;
        }
    }
    if (auto fg = foreground(); fg && m_style != ButtonStyle::Prominent && m_style != ButtonStyle::Destructive) {
        text = *fg;
    }
    if (!enabled) text = text.multipliedAlpha(0.8f);

    // The label is part of the button and moves with the deformation. Its glyphs are scaled uniformly
    // (GTK stretches them with the render node; for the small button factors this reads the same).
    const float textScale = (m_style == ButtonStyle::Glass && xf.isIdentity()) ? 1.0f : std::sqrt(s1 * s2);
    Font f = buttonFont(m_controlSize, m_style);
    if (std::abs(textScale - 1.0f) > 0.002f) f = f.withSize(f.size * textScale);
    const float is = iconSize(m_controlSize) * textScale;
    const float titleW = m_title.empty() ? 0.0f : p.measureText(m_title, f);
    const float iconW = m_icon != Icon::None ? is : 0.0f;
    const float contentW = iconW + (iconW > 0 && titleW > 0 ? 5.0f * textScale : 0.0f) + titleW;
    const Point center = xf.apply(base.center());
    float x = center.x - contentW * 0.5f;
    if (m_icon != Icon::None) {
        p.drawIcon(m_icon, {x, center.y - is * 0.5f, is, is}, text);
        x += is + (titleW > 0 ? 5.0f * textScale : 0.0f);
    }
    if (!m_title.empty()) {
        p.drawText(m_title, {p.snap(x), center.y - base.height * s2 * 0.5f, titleW, base.height * s2}, f, text);
    }
}

bool ButtonView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    m_pointerDown = true;
    m_dragging = false;
    m_pressPoint = e.position;
    m_springT = now();
    m_jelly.setAmount(jellyAmount());
    return true;
}

void ButtonView::onPointerMove(const PointerEvent& e) {
    if (!m_pointerDown || !jellyEnabled()) return;  // flat buttons are not stretched by a drag
    const float dx = e.position.x - m_pressPoint.x;
    const float dy = e.position.y - m_pressPoint.y;
    const float dist = std::hypot(dx, dy);
    if (!m_dragging && dist > 8.0f) {
        m_dragging = true;
        m_springT = now();
    }
    if (!m_dragging) return;
    // GTK `_gtk_widget_pulsar_elastic_drag`: stretch along the drag direction, anchored at the rim
    // on the trailing side, with a small slide only after 90 px.
    const Rect f = frame();
    const float angle = std::atan2(dy, dx);
    const float along = std::clamp(1.0f + dist / 450.0f, 1.0f, 1.12f);
    const float across = std::clamp(1.0f / std::sqrt(along), 0.92f, 1.0f);
    const float slide = dist > 90.0f ? std::min((dist - 90.0f) * 0.04f, 4.0f) : 0.0f;
    const float r = std::min(f.width, f.height) * 0.5f;
    const float ax = f.width > 0 ? (f.width * 0.5f - r * std::cos(angle)) / f.width : 0.5f;
    const float ay = f.height > 0 ? (f.height * 0.5f - r * std::sin(angle)) / f.height : 0.5f;
    m_jelly.pullDir(along, across, angle, slide, std::clamp(ax, 0.0f, 1.0f), std::clamp(ay, 0.0f, 1.0f), 300.0f, 26.0f);
    invalidate();
}

void ButtonView::onPointerUp(const PointerEvent& e) {
    const bool wasDragging = m_dragging;
    m_pointerDown = false;
    m_dragging = false;
    if (wasDragging) {
        // Spring back from the current anchor (GTK pulsar_elastic_drag_end): 300/8, slide eases home.
        m_jelly.pullAt(1.0f, 1.0f, m_jelly.ax, m_jelly.ay, 300.0f, 8.0f);
        m_springT = now();
        invalidate();
        return;
    }
    if (frame().contains(e.position)) click();
}

bool ButtonView::onKeyDown(const KeyEvent& e) {
    if ((e.key == Key::Space || e.key == Key::Enter) && !e.repeat) {
        // Flash the pressed state so keyboard activation is visible: the colour press always, the squash with jelly.
        m_press.set(1.0f);
        m_press.animateTo(0.0f, now(), Transition::standard());
        m_jelly.setAmount(jellyAmount());
        m_jelly.x = m_jelly.y = m_jelly.scaled(0.930f);  // start squashed, then spring back (GTK: 560/14)
        m_jelly.vx = m_jelly.vy = 0.0f;
        m_jelly.pull(1.0f, 1.0f, 560.0f, 14.0f);
        m_springT = now();
        invalidate();
        click();
        return true;
    }
    return false;
}

}  // namespace uikit
