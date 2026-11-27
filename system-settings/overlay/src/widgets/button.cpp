#include "mayonnaise/widgets/button.hpp"

#include <cmath>

#include "../render/font.hpp"
#include "mayonnaise/app.hpp"
#include "mayonnaise/painter.hpp"

namespace mayo {

namespace {

Font buttonFont(ControlSize size, ButtonStyle style) {
    const Theme& t = theme();
    Font f = size == ControlSize::Small ? t.font(TextStyle::Subheadline) : t.font(TextStyle::Body);
    if (size == ControlSize::Large) f = f.withSize(14);
    // White text on colour reads thinner; give filled buttons a touch more weight.
    if (style == ButtonStyle::Prominent || style == ButtonStyle::Destructive) f.weight = FontWeight::Medium;
    return f;
}

float iconSize(ControlSize size) { return size == ControlSize::Small ? 12.0f : size == ControlSize::Large ? 16.0f : 14.0f; }

}  // namespace

ButtonView::ButtonView(std::string title) : m_title(std::move(title)) {}

void ButtonView::setTitle(std::string title) {
    m_title = std::move(title);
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

void ButtonView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const bool dark = t.isDark();
    const Rect r = frame();
    const float radius = r.height * 0.5f;
    const float hover = hoverAmount();
    const float press = pressAmount();
    const bool enabled = isEnabled();

    Color text = c.label;
    switch (m_style) {
        case ButtonStyle::Default: {
            // Flat, modern macOS button styling (no embossed 3D relief or specular glare)
            Color fill = dark ? Color::white(0.12f + hover * 0.06f - press * 0.04f)
                              : Color::black(0.06f + hover * 0.04f + press * 0.04f);
            p.fillRoundedRect(r, radius, fill);
            Color border = dark ? Color::white(0.10f + hover * 0.05f) : Color::black(0.08f + hover * 0.04f);
            p.strokeRoundedRect(r, radius, border, 1.0f);
            break;
        }
        case ButtonStyle::Prominent: {
            Color base = c.accent;
            Color fill = base.mix(Color::white(), hover * 0.12f).mix(Color::black(), press * 0.15f);
            p.fillRoundedRect(r, radius, fill);
            text = c.onAccent;
            break;
        }
        case ButtonStyle::Destructive: {
            Color base = c.destructive;
            Color fill = base.mix(Color::white(), hover * 0.12f).mix(Color::black(), press * 0.15f);
            p.fillRoundedRect(r, radius, fill);
            text = c.onAccent;
            break;
        }
        case ButtonStyle::Borderless: {
            if (hover > 0.01f || press > 0.01f) {
                Color fill = dark ? Color::white(0.10f * hover + 0.16f * press)
                                  : Color::black(0.05f * hover + 0.10f * press);
                p.fillRoundedRect(r, radius, fill);
            }
            text = foreground().value_or(m_title.empty() ? c.secondaryLabel : c.label);
            if (m_title.empty()) text = text.mix(c.label, hover);
            break;
        }
        case ButtonStyle::Glass: {
            p.drawShadow(r, radius, c.shadow.multipliedAlpha(0.3f), 4.0f, {0, 1});
            MaterialStyle glass = t.material(Material::Glass);
            glass.tint = glass.tint.mix(dark ? Color::white(0.16f) : Color::white(0.6f), hover * 0.5f + press * 0.5f);
            p.drawMaterial(r, radius, glass);
            break;
        }
    }
    if (auto fg = foreground(); fg && m_style != ButtonStyle::Prominent && m_style != ButtonStyle::Destructive) {
        text = *fg;
    }
    if (!enabled) text = text.multipliedAlpha(0.8f);

    const Font f = buttonFont(m_controlSize, m_style);
    const float is = iconSize(m_controlSize);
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

}  // namespace mayo
