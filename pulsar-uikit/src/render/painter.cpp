#include "uikit/painter.hpp"

#include <cmath>
#include <numbers>

#include "../core/utf8.hpp"
#include "font.hpp"
#include "uikit/app.hpp"
#include "renderer2d.hpp"
#include "text_system.hpp"

namespace uikit {

Painter::Painter(render::Renderer2D& renderer, render::TextSystem& text) : m_renderer(renderer), m_text(text) {}

void Painter::fillRect(const Rect& r, const Color& color) { m_renderer.fillRoundedRect(r, {}, color); }

void Painter::fillRoundedRect(const Rect& r, const CornerRadii& radii, const Color& color) {
    m_renderer.fillRoundedRect(r, radii, color);
}

void Painter::fillRoundedRect(const Rect& r, const CornerRadii& radii, const Color& fill, const Color& border,
                              float borderWidth) {
    m_renderer.fillRoundedRect(r, radii, fill, border, borderWidth);
}

void Painter::fillRoundedRectAffine(const Rect& r, const CornerRadii& radii, const Color& fill, const Color& border,
                                    float borderWidth, const Affine2D& xf) {
    m_renderer.fillRoundedRectAffine(r, radii, fill, border, borderWidth, xf);
}

void Painter::strokeRoundedRect(const Rect& r, const CornerRadii& radii, const Color& color, float width) {
    m_renderer.strokeRoundedRect(r, radii, color, width);
}

void Painter::strokeRoundedRectAffine(const Rect& r, const CornerRadii& radii, const Color& color, float width,
                                      const Affine2D& xf) {
    m_renderer.fillRoundedRectAffine(r, radii, Color::transparent(), color, width, xf);
}

void Painter::fillCircle(Point c, float radius, const Color& color) {
    m_renderer.fillRoundedRect({c.x - radius, c.y - radius, radius * 2, radius * 2}, radius, color);
}

void Painter::strokeCircle(Point c, float radius, const Color& color, float width) {
    m_renderer.arc(c, radius - width * 0.5f, 0, 2.0f * std::numbers::pi_v<float>, color, width);
}

void Painter::fillLinearGradient(const Rect& r, const CornerRadii& radii, const Color& from, const Color& to,
                                 Point start, Point end) {
    m_renderer.fillGradient(r, radii, from, to, start, end);
}

void Painter::fillLinearGradientAffine(const Rect& r, const CornerRadii& radii, const Color& from, const Color& to,
                                       Point start, Point end, const Affine2D& xf) {
    m_renderer.fillGradientAffine(r, radii, from, to, start, end, xf);
}

void Painter::fillVerticalGradient(const Rect& r, const CornerRadii& radii, const Color& top, const Color& bottom) {
    m_renderer.fillGradient(r, radii, top, bottom, {r.x, r.top()}, {r.x, r.bottom()});
}

void Painter::fillVerticalGradientAffine(const Rect& r, const CornerRadii& radii, const Color& top, const Color& bottom,
                                         const Affine2D& xf) {
    m_renderer.fillGradientAffine(r, radii, top, bottom, {r.x, r.top()}, {r.x, r.bottom()}, xf);
}

void Painter::drawShadow(const Rect& r, float radius, const Color& color, float blur, Vec2 offset, float spread,
                         bool exterior) {
    m_renderer.shadow(r, radius, color, blur, offset, spread, exterior);
}

void Painter::drawLine(Point a, Point b, const Color& color, float width) { m_renderer.line(a, b, color, width); }

void Painter::fillTriangle(Point a, Point b, Point c, const Color& color, float cornerRadius) {
    m_renderer.triangle(a, b, c, color, cornerRadius);
}

void Painter::drawArc(Point center, float radius, float startAngle, float sweep, const Color& color, float width) {
    m_renderer.arc(center, radius, startAngle, sweep, color, width);
}

void Painter::drawFocusRing(const Rect& r, const CornerRadii& radii, float progress) {
    if (progress <= 0.01f) return;
    const Theme& t = theme();
    const float w = t.metrics.focusRingWidth;
    // The ring animates in from slightly outside, like macOS.
    float grow = w + (1.0f - progress) * 6.0f;
    CornerRadii rr(radii.topLeft + grow, radii.topRight + grow, radii.bottomRight + grow, radii.bottomLeft + grow);
    m_renderer.strokeRoundedRect(r.outset(grow), rr, t.colors.focusRing.multipliedAlpha(progress), w);
}

void Painter::drawMaterial(const Rect& r, const CornerRadii& radii, Material material) {
    drawMaterial(r, radii, theme().material(material));
}

void Painter::drawMaterial(const Rect& r, const CornerRadii& radii, const MaterialStyle& style) {
    m_renderer.backdrop(r, radii, style);
    if (style.shadowOpacity > 0) {
        // Drawn after the glass (so it never darkens the blurred backdrop) and with the interior cut out
        // (so it never shows through the glass): a wide soft shadow for depth plus a tight one for the edge.
        const float radius = std::max({radii.topLeft, radii.topRight, radii.bottomRight, radii.bottomLeft});
        const float lift = 1.0f + 0.5f * std::clamp(style.interaction, 0.0f, 1.0f);
        m_renderer.shadow(r, radius, Color::black(style.shadowOpacity), style.shadowBlur * lift,
                          {0, style.shadowOffsetY * lift}, 0, true);
        m_renderer.shadow(r, radius, Color::black(style.shadowOpacity * 0.45f), 3, {0, 1}, 0, true);
    }
    if (style.highlight.a > 0) {
        // Specular rim: bright along the top edge, fading towards the bottom.
        const float h = std::min(r.height, 24.0f);
        m_renderer.pushClip({r.x, r.y, r.width, h});
        m_renderer.strokeRoundedRect(r, radii, style.highlight, 1.0f);
        m_renderer.popClip();
    }
    if (style.border.a > 0) m_renderer.strokeRoundedRect(r, radii, style.border, 0.5f);
}

void Painter::drawScrollEdge(const Rect& r, ScrollEdgeStyle style, bool bottom, float strength) {
    strength = std::clamp(strength, 0.0f, 1.0f);
    if (style == ScrollEdgeStyle::None || strength == 0 || r.width <= 0 || r.height <= 0) return;
    const Color bg = theme().colors.contentBackground;
    if (style == ScrollEdgeStyle::Soft) {
        const Color edge = bg.multipliedAlpha(0.85f * strength);
        fillVerticalGradient(r, {}, bottom ? bg.withAlpha(0) : edge, bottom ? edge : bg.withAlpha(0));
        return;
    }
    MaterialStyle material = theme().material(Material::Titlebar);
    material.blurRadius = 6.4f;
    material.saturation = 1.25f;
    material.tint = bg.withAlpha(0.82f);
    material.highlight = Color::transparent();
    material.border = Color::transparent();
    pushOpacity(strength);
    drawMaterial(r, {}, material);
    const float hairline = 1.0f / scale();
    fillRect({r.x, bottom ? r.y : r.bottom() - hairline, r.width, hairline}, theme().colors.separator);
    popOpacity();
}

void Painter::drawText(std::string_view text, Point baseline, const Font& font, const Color& color) {
    m_text.drawLine(m_renderer, text, baseline, font, color);
}

void Painter::drawText(std::string_view text, const Rect& r, const Font& font, const Color& color, TextAlign align) {
    auto m = render::FontLibrary::instance().metrics(font);
    float width = render::measureText(text, font);
    float x = r.x;
    if (align == TextAlign::Center) x = r.x + (r.width - width) * 0.5f;
    if (align == TextAlign::Trailing) x = r.right() - width;
    // Centre on the cap height rather than the line box: that's what reads as optically centred.
    float baseline = r.center().y + m.capHeight * 0.5f;
    m_text.drawLine(m_renderer, text, {x, baseline}, font, color);
}

float Painter::measureText(std::string_view text, const Font& font) const { return render::measureText(text, font); }

std::string Painter::elidedText(std::string_view text, const Font& font, float maxWidth) const {
    if (render::measureText(text, font) <= maxWidth) return std::string(text);
    constexpr std::string_view ellipsis = "\xE2\x80\xA6";
    const float room = maxWidth - render::measureText(ellipsis, font);
    if (room <= 0) return std::string(ellipsis);
    // Longest prefix (cut on a code point boundary) that fits in the room left by the ellipsis.
    size_t end = 0, i = 0;
    float w = 0;
    while (i < text.size()) {
        const char32_t cp = utf8::next(text, i);
        w += render::FontLibrary::instance().advance(cp, font);
        if (w > room) break;
        end = i;
    }
    while (end > 0 && text[end - 1] == ' ') --end;
    return std::string(text.substr(0, end)) + std::string(ellipsis);
}

void Painter::pushClip(const Rect& r, float radius) { m_renderer.pushClip(r, radius); }
void Painter::popClip() { m_renderer.popClip(); }
Rect Painter::clipBounds() const { return m_renderer.currentClip(); }
void Painter::pushOpacity(float opacity) { m_renderer.pushOpacity(opacity); }
void Painter::popOpacity() { m_renderer.popOpacity(); }
void Painter::pushFade(float top, float bottom) { m_renderer.pushFade(top, bottom); }
void Painter::popFade() { m_renderer.popFade(); }
float Painter::scale() const { return m_renderer.scale(); }
float Painter::snap(float v) const { return std::round(v * m_renderer.scale()) / m_renderer.scale(); }

}  // namespace uikit
