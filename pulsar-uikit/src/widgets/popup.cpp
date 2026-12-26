#include "uikit/popup.hpp"

#include <algorithm>

#include "uikit/app.hpp"
#include "uikit/painter.hpp"
#include "uikit/widgets/popover.hpp"

namespace uikit {

PopupView::PopupView(Material material) : m_material(material) {}

void PopupView::showFrom(Widget& anchor, PopupEdge edge) {
    WidgetHost* host = anchor.host();
    if (!host) return;
    if (m_shown) dismiss();
    m_anchor = m_anchorOverride.has_value() ? *m_anchorOverride : anchor.frame();
    m_edge = edge;
    m_shown = true;
    m_shownHost = host;
    m_appear.set(0.0f);
    // The panel springs out of its anchor with a little overshoot (jelly), or just eases in when flat.
    m_appear.animateTo(1.0f, host->time(),
                       jellyEnabled() ? Transition{0.30f, Curve::Bouncy} : Transition{0.16f, Curve::EaseOut});
    host->showOverlay(shared_from_this());
}

void PopupView::dismiss() {
    if (!m_shown) return;
    m_shown = false;
    willDismiss();
    if (m_shownHost) m_shownHost->dismissOverlay(this);
    m_shownHost = nullptr;
    if (m_onDismiss) m_onDismiss();
}

void PopupView::popupDismissed() {
    m_shown = false;
    willDismiss();
    m_shownHost = nullptr;
    if (m_onDismiss) m_onDismiss();
}

float PopupView::cornerRadiusValue() const {
    const auto& m = theme().metrics;
    return m_material == Material::Menu ? m.menuRadius : m.popoverRadius;
}

Rect PopupView::placePopup(Size window, Size measured) {
    const float margin = 8;
    float w = std::max(measured.width, m_minWidth);
    float h = std::min(measured.height, window.height - margin * 2);
    float x = 0;
    float y = 0;

    if (m_edge == PopupEdge::Right || m_edge == PopupEdge::Left) {
        float rightX = m_anchor.right() + m_gap;
        float leftX = m_anchor.x - w - m_gap;
        if (m_edge == PopupEdge::Right) {
            x = rightX;
            if (x + w > window.width - margin && leftX >= margin) {
                x = leftX;
            }
        } else {
            x = leftX;
            if (x < margin && rightX + w <= window.width - margin) {
                x = rightX;
            }
        }
        y = m_anchor.y - 4;
        if (y + h > window.height - margin) {
            y = window.height - margin - h;
        }
        if (y < margin) {
            y = margin;
        }
    } else {
        x = m_centered ? m_anchor.center().x - w * 0.5f : m_anchor.x;
        float below = m_anchor.bottom() + m_gap;
        float above = m_anchor.y - m_gap - h;
        y = m_edge == PopupEdge::Below ? below : above;
        if (m_edge == PopupEdge::Below && y + h > window.height - margin && above >= margin) y = above;
        if (m_edge == PopupEdge::Above && y < margin && below + h <= window.height - margin) y = below;
    }

    x = std::clamp(x, margin, std::max(margin, window.width - w - margin));
    y = std::clamp(y, margin, std::max(margin, window.height - h - margin));
    return {x, y, w, h};
}

void PopupView::draw(Painter& p) {
    const float raw = sample(m_appear);
    const float a = std::clamp(raw, 0.0f, 1.0f);
    // The panel springs out of its anchor (jelly overshoot) while it fades in.
    if (m_appear.isAnimating(now())) requestAnimationFrame();
    Point offset{0, 0};
    if (m_edge == PopupEdge::Right) {
        offset = {(1.0f - raw) * -6.0f, 0};
    } else if (m_edge == PopupEdge::Left) {
        offset = {(1.0f - raw) * 6.0f, 0};
    } else {
        const float fromAnchor = m_edge == PopupEdge::Below ? -6.0f : 6.0f;
        offset = {0, (1.0f - raw) * fromAnchor};
    }
    const Rect r = frame().translated(offset);
    const float radius = cornerRadiusValue();
    p.pushOpacity(a);
    // The material draws its own soft + contact shadows (outside the glass only).
    p.drawMaterial(r, radius, m_material);
    p.pushClip(r, radius);
    drawPanel(p);
    p.popClip();
    p.popOpacity();
}

PopoverView::PopoverView(std::shared_ptr<Widget> content) : PopupView(Material::Popover) {
    setPadding(Insets(14));
    setCentered(true);
    if (content) addChild(std::move(content));
}

}  // namespace uikit
