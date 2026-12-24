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
    // White text on colour reads thinner; give filled buttons a touch more weight.
    if (style == ButtonStyle::Prominent || style == ButtonStyle::Destructive) f.weight = FontWeight::Medium;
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
    // Jelly: fast squash while held, underdamped bounce back on release.
    m_squash.animateTo(pressed ? 1.0f : 0.0f, now(),
                       pressed ? Transition{0.09f, Curve::EaseOut} : Transition{0.46f, Curve::Bouncy});
    invalidate();
}

void ButtonView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const bool dark = t.isDark();
    const float sq = sample(m_squash);
    const float sc = std::clamp(1.0f - 0.065f * sq, 0.80f, 1.15f);
    const Rect base = frame();
    const Rect r{base.x + base.width * (1.0f - sc) * 0.5f, base.y + base.height * (1.0f - sc) * 0.5f,
                 base.width * sc, base.height * sc};
    const float radius = r.height * 0.5f;
    const float hover = hoverAmount();
    const float press = pressAmount();
    const bool enabled = isEnabled();

    Color text = c.label;
    switch (m_style) {
        case ButtonStyle::Default: {
            Color fill = dark ? Color::white(0.10f).mix(Color::white(0.16f), hover).mix(Color::white(0.22f), press)
                              : Color::black(0.06f).mix(Color::black(0.10f), hover).mix(Color::black(0.14f), press);
            p.fillRoundedRect(r, radius, fill);
            break;
        }
        case ButtonStyle::Prominent:
        case ButtonStyle::Destructive: {
            Color base = m_style == ButtonStyle::Prominent ? c.accent : c.destructive;
            Color fill = base.mix(Color::white(0.12f), hover).mix(Color::black(0.16f), press);
            p.fillRoundedRect(r, radius, fill);
            text = c.onAccent;
            break;
        }
        case ButtonStyle::Borderless: {
            Color fill = c.hover.multipliedAlpha(hover).mix(c.fill, press);
            if (fill.a > 0.001f) p.fillRoundedRect(r, radius, fill);
            text = foreground().value_or(m_title.empty() ? c.secondaryLabel : c.label);
            if (m_title.empty()) text = text.mix(c.label, hover);
            break;
        }
        case ButtonStyle::Glass: {
            if (!liquidGlassActive()) {
                // Classic look: a flat translucent capsule.
                Color fill = dark ? Color::white(0.12f).mix(Color::white(0.18f), hover).mix(Color::white(0.24f), press)
                                  : Color::black(0.06f).mix(Color::black(0.10f), hover).mix(Color::black(0.14f), press);
                p.fillRoundedRect(r, radius, fill);
                break;
            }
            // A real lens of glass; hover and press light it up and strengthen the refraction.
            MaterialStyle glass = t.material(Material::Glass);
            glass.interaction = std::clamp(std::max(hover * 0.35f, press), 0.0f, 1.0f);
            glass.shadowOpacity *= 0.6f;
            glass.shadowBlur = 10;
            glass.shadowOffsetY = 3;
            p.drawMaterial(r, radius, glass);
            break;
        }
    }
    if (auto fg = foreground(); fg && m_style != ButtonStyle::Prominent && m_style != ButtonStyle::Destructive) {
        text = *fg;
    }
    if (!enabled) text = text.multipliedAlpha(0.8f);

    Font f = buttonFont(m_controlSize, m_style);
    if (std::abs(sc - 1.0f) > 0.002f) f = f.withSize(f.size * sc);
    const float is = iconSize(m_controlSize) * sc;
    float contentW = (m_icon != Icon::None ? is : 0.0f);
    float titleW = m_title.empty() ? 0.0f : p.measureText(m_title, f);
    if (!m_title.empty()) contentW += (contentW > 0 ? 5.0f : 0.0f) + titleW;
    float x = r.center().x - contentW * 0.5f;
    if (m_icon != Icon::None) {
        p.drawIcon(m_icon, {x, r.center().y - is * 0.5f, is, is}, text);
        x += is + 5.0f;
    }
    if (!m_title.empty()) p.drawText(m_title, {p.snap(x), r.y, titleW, r.height}, f, text);
}

bool ButtonView::onPointerDown(const PointerEvent& e) { return e.button == MouseButton::Left; }

void ButtonView::onPointerUp(const PointerEvent& e) {
    if (frame().contains(e.position)) click();
}

bool ButtonView::onKeyDown(const KeyEvent& e) {
    if ((e.key == Key::Space || e.key == Key::Enter) && !e.repeat) {
        // Flash the pressed state so keyboard activation is visible.
        m_press.set(1.0f);
        m_press.animateTo(0.0f, now(), Transition::standard());
        invalidate();
        click();
        return true;
    }
    return false;
}

}  // namespace uikit
