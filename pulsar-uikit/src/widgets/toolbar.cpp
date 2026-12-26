#include "uikit/widgets/toolbar.hpp"

#include <algorithm>
#include <cmath>

#include "uikit/app.hpp"
#include "uikit/i18n.hpp"
#include "uikit/painter.hpp"
#include "uikit/widgets/button.hpp"
#include "uikit/widgets/segmented_control.hpp"
#include "uikit/widgets/toggle.hpp"

namespace uikit {

ToolbarView::ToolbarView() : StackView(Axis::Horizontal) {
    setDragRegion(true);
    setSpacing(theme().metrics.spacingSmall + 4);
    setAlignment(Alignment::Leading);
}

void ToolbarView::setOverflowEnabled(bool enabled) {
    if (m_overflowEnabled == enabled) return;
    m_overflowEnabled = enabled;
    invalidateLayout();
}

bool ToolbarView::appendActions(const std::shared_ptr<Widget>& widget, std::vector<MenuItem>& items) const {
    if (widget->m_hidden) return true;
    const bool enabled = widget->isEnabled();
    const auto owner = weak_from_this();
    auto canInvoke = [owner](const Widget* source) {
        auto toolbar = owner.lock();
        if (!toolbar || !toolbar->isAncestorOf(source) || !source->isEnabled()) return false;
        for (auto* node = source; node != toolbar.get(); node = node->parent()) {
            if (node->m_hidden) return false;
        }
        return !toolbar->m_hidden;
    };
    if (auto button = std::dynamic_pointer_cast<ButtonView>(widget)) {
        std::string label = button->title().empty() ? button->tooltip() : button->title();
        if (label.empty()) return false;
        std::weak_ptr<ButtonView> weak = button;
        MenuItem item(label, [weak, canInvoke] {
            if (auto b = weak.lock(); b && canInvoke(b.get())) b->click();
        });
        item.icon = button->icon();
        item.enabled = enabled;
        item.destructive = button->style() == ButtonStyle::Destructive;
        items.push_back(std::move(item));
        return true;
    }
    if (auto menu = std::dynamic_pointer_cast<MenuButtonView>(widget)) {
        std::string label = menu->title().empty() ? menu->tooltip() : menu->title();
        if (label.empty()) return false;
        MenuItem item(label);
        item.icon = menu->icon();
        item.enabled = enabled;
        item.subitems = menu->items();
        // Keep the source control alive only through a weak reference. A command
        // removed or disabled while the menu is open must not be invoked.
        std::weak_ptr<Widget> weak = widget;
        auto guard = [&](auto&& self, std::vector<MenuItem>& entries) -> void {
            for (auto& entry : entries) {
                if (entry.action)
                    entry.action = [weak, canInvoke, action = entry.action] {
                        if (auto source = weak.lock(); source && canInvoke(source.get())) action();
                    };
                self(self, entry.subitems);
            }
        };
        guard(guard, item.subitems);
        items.push_back(std::move(item));
        return true;
    }
    if (auto control = std::dynamic_pointer_cast<SegmentedControlView>(widget)) {
        const auto& segments = control->segments();
        if (segments.empty() ||
            std::any_of(segments.begin(), segments.end(), [](const auto& s) { return s.title.empty(); }))
            return false;  // Icon-only segments need application-supplied names; don't invent commands.
        for (size_t i = 0; i < segments.size(); ++i) {
            std::weak_ptr<SegmentedControlView> weak = control;
            MenuItem item(segments[i].title, [weak, canInvoke, index = static_cast<int>(i)] {
                if (auto c = weak.lock(); c && canInvoke(c.get())) c->setSelected(index, true);
            });
            item.icon = segments[i].icon;
            item.checked = control->selected() == static_cast<int>(i);
            item.enabled = enabled;
            items.push_back(std::move(item));
        }
        return true;
    }
    if (auto picker = std::dynamic_pointer_cast<PickerView>(widget)) {
        for (size_t i = 0; i < picker->options().size(); ++i) {
            std::weak_ptr<PickerView> weak = picker;
            MenuItem item(picker->options()[i], [weak, canInvoke, index = static_cast<int>(i)] {
                if (auto c = weak.lock(); c && canInvoke(c.get())) c->setSelected(index, true);
            });
            item.checked = picker->selected() == static_cast<int>(i);
            item.enabled = enabled;
            items.push_back(std::move(item));
        }
        return !picker->options().empty();
    }
    if (auto toggle = std::dynamic_pointer_cast<BooleanControlView>(widget)) {
        const std::string label = toggle->label().empty() ? toggle->tooltip() : toggle->label();
        if (label.empty()) return false;
        std::weak_ptr<BooleanControlView> weak = toggle;
        MenuItem item(label, [weak, canInvoke] {
            if (auto c = weak.lock(); c && canInvoke(c.get())) c->onKeyDown({Key::Space});
        });
        item.checked = toggle->isOn();
        item.enabled = enabled;
        items.push_back(std::move(item));
        return true;
    }
    if (std::dynamic_pointer_cast<ToolbarGroupView>(widget)) {
        const size_t before = items.size();
        for (const auto& child : widget->children()) {
            if (!appendActions(child, items)) {
                items.resize(before);
                return false;
            }
        }
        return items.size() > before;
    }
    return false;  // Labels, search fields and custom controls remain in the layout.
}

std::vector<MenuItem> ToolbarView::overflowItems() const {
    std::vector<MenuItem> items;
    for (const auto& child : children()) {
        if (child == m_more || !child->m_layoutSuppressed || child->m_hidden) continue;
        std::vector<MenuItem> group;
        if (!appendActions(child, group) || group.empty()) continue;
        if (!items.empty()) items.push_back(MenuItem::separator());
        items.insert(items.end(), group.begin(), group.end());
    }
    return items;
}

void ToolbarView::updateOverflow(Size available) {
    // Restore only container-owned visibility. Application-hidden controls stay hidden.
    for (const auto& child : children()) child->m_layoutSuppressed = false;
    if (!m_more) {
        m_more = std::make_shared<ButtonView>(std::string{});
        m_more->setIcon(Icon::Ellipsis);
        m_more->setStyle(ButtonStyle::Glass);
        m_more->setTooltip(uikit::i18n::tr("More Actions"));
        const auto weak = weak_from_this();
        m_more->setOnClick([weak] {
            if (auto toolbar = std::dynamic_pointer_cast<ToolbarView>(weak.lock())) toolbar->showOverflow();
        });
        addChild(m_more);
    } else if (m_more->parent() != this) {
        addChild(m_more);
    } else if (children().back() != m_more) {
        removeChild(m_more.get());
        addChild(m_more);
    }
    m_more->m_layoutSuppressed = true;
    auto usedWidth = [&] {
        float width = 0;
        int count = 0;
        for (const auto& child : children()) {
            if (!child->isVisible()) continue;
            width += child->measure({kInfinity, available.height}).width;
            ++count;
        }
        return width + spacing() * static_cast<float>(std::max(0, count - 1));
    };
    float width = usedWidth();
    for (auto it = children().rbegin(); m_overflowEnabled && it != children().rend() && width > available.width; ++it) {
        const auto& child = *it;
        if (child == m_more || !child->isVisible()) continue;
        std::vector<MenuItem> actions;
        if (!appendActions(child, actions) || actions.empty()) continue;
        child->m_layoutSuppressed = true;
        m_more->m_layoutSuppressed = false;
        width = usedWidth();
    }
}

Size ToolbarView::measureContent(Size available) {
    updateOverflow(available);
    Size measured = StackView::measureContent(available);
    if (std::isfinite(available.width)) measured.width = std::min(measured.width, available.width);
    return measured;
}

void ToolbarView::arrangeContent(const Rect& content) {
    updateOverflow(content.size());
    // Resizing can hide the focused action or one of a group's descendants.
    if (auto* h = host(); h && h->focusedWidget()) {
        for (const auto& child : children()) {
            if (child->m_layoutSuppressed && child->isAncestorOf(h->focusedWidget())) {
                h->setFocus(m_more.get(), true);
                break;
            }
        }
        if (h->focusedWidget() == m_more.get() && !m_more->isVisible()) restoreFocus();
    }
    StackView::arrangeContent(content);
    if (m_more->isVisible() && m_more->frame().right() > content.right()) {
        Rect more = m_more->frame();
        more.width = std::min(more.width, content.width);
        more.x = content.right() - more.width;
        m_more->arrange(more);
    }
    if (m_menu && m_menu->isShown() && (!m_more->isVisible() || m_more->frame() != m_menuAnchor)) m_menu->dismiss();
}

void ToolbarView::draw(Painter& p) {
    Rect clip = frame();
    // Retain vertical space for glass shadows, but protect neighbouring window chrome.
    clip.y -= theme().metrics.spacing;
    clip.height += theme().metrics.spacing * 2;
    p.pushClip(clip);
    if (m_more && m_more->isVisible()) {
        Rect leading = clip;
        leading.width = std::max(0.0f, m_more->frame().x - clip.x - spacing());
        p.pushClip(leading);
        for (const auto& child : children())
            if (child != m_more) child->paint(p);
        p.popClip();
        m_more->paint(p);
    } else {
        paintChildren(p);
    }
    p.popClip();
}

void ToolbarView::showOverflow() {
    if (!host()) return;
    auto items = overflowItems();
    if (items.empty()) return;
    if (!m_menu) m_menu = std::make_shared<MenuView>(std::vector<MenuItem>{});
    m_menu->setItems(std::move(items));
    const auto weak = weak_from_this();
    m_menu->setOnDismiss([weak] {
        if (auto toolbar = std::dynamic_pointer_cast<ToolbarView>(weak.lock()); toolbar && toolbar->host()) {
            toolbar->restoreFocus();
        }
    });
    m_menu->showFrom(*m_more);
    m_menuAnchor = m_more->frame();
    m_menu->onKeyDown({Key::Down});
    host()->setFocus(m_menu.get(), true);
}

void ToolbarView::restoreFocus() {
    auto* h = host();
    if (!h) return;
    if (m_more && m_more->isVisible()) {
        h->setFocus(m_more.get(), true);
        return;
    }
    // Resizing may remove the overflow button while its menu still owns focus.
    auto first = [&](auto&& self, Widget* widget) -> Widget* {
        if (!widget->isVisible() || !widget->isEnabled()) return nullptr;
        if (widget->acceptsFocus()) return widget;
        for (const auto& child : widget->children())
            if (auto* found = self(self, child.get())) return found;
        return nullptr;
    };
    h->setFocus(first(first, this), true);
}

bool ToolbarView::onKeyDown(const KeyEvent& e) {
    if (e.primary() || e.alt() || e.shift()) return false;
    if (e.key != Key::Left && e.key != Key::Right && e.key != Key::Home && e.key != Key::End) return false;
    std::vector<Widget*> controls;
    auto collect = [&](auto&& self, Widget* widget) -> void {
        if (!widget->isVisible() || !widget->isEnabled()) return;
        if (widget->acceptsFocus()) controls.push_back(widget);
        for (const auto& child : widget->children()) self(self, child.get());
    };
    collect(collect, this);
    auto* h = host();
    if (!h || controls.empty()) return false;
    auto at = std::find(controls.begin(), controls.end(), h->focusedWidget());
    size_t index = at == controls.end() ? 0 : static_cast<size_t>(at - controls.begin());
    if (e.key == Key::Home)
        index = 0;
    else if (e.key == Key::End)
        index = controls.size() - 1;
    else if (e.key == Key::Right)
        index = (index + 1) % controls.size();
    else
        index = (index + controls.size() - 1) % controls.size();
    h->setFocus(controls[index], true);
    return true;
}

ToolbarGroupView::ToolbarGroupView() : StackView(Axis::Horizontal) {
    setSpacing(0);
    setAlignment(Alignment::Center);
    setPadding(Insets(3, 4));
}

void ToolbarGroupView::draw(Painter& p) {
    Rect r = frame();
    float radius = r.height * 0.5f;
    p.drawMaterial(r, radius, Material::Glass);
    paintChildren(p);
}

namespace {
// Reference (Settings About @2x): a ~2:1 capsule, 72 x 36pt, with 8.4 x 14pt chevrons (2.2pt
// round-capped strokes) centred at 25% / 75% of the width and a 1 x 20pt divider in the middle.
constexpr float kNavPillWidth = 72.0f;
constexpr float kNavPillSingleWidth = 38.0f;
constexpr float kNavPillHeight = 36.0f;
constexpr float kNavChevronHalfH = 7.0f;
constexpr float kNavChevronHalfW = 4.2f;
constexpr float kNavChevronStroke = 2.2f;

/// Two round-capped strokes: bold like the macOS 27 toolbar chevrons (the SF glyph is too thin).
void paintChevron(Painter& p, Point center, bool left, const Color& color) {
    const float dir = left ? -1.0f : 1.0f;
    const Point tip{center.x + dir * kNavChevronHalfW, center.y};
    const Point top{center.x - dir * kNavChevronHalfW, center.y - kNavChevronHalfH};
    const Point bottom{center.x - dir * kNavChevronHalfW, center.y + kNavChevronHalfH};
    p.drawLine(tip, top, color, kNavChevronStroke);
    p.drawLine(tip, bottom, color, kNavChevronStroke);
}
}  // namespace

NavPillView::NavPillView() {
    setTooltip("");
}

void NavPillView::setBackEnabled(bool enabled) {
    if (m_backEnabled == enabled) return;
    m_backEnabled = enabled;
    if (!enabled && m_hoverHalf == 0) m_hoverHalf = -1;
    if (!enabled && m_pressedHalf == 0) m_pressedHalf = -1;
    invalidate();
}

void NavPillView::setForwardEnabled(bool enabled) {
    if (m_forwardEnabled == enabled) return;
    m_forwardEnabled = enabled;
    if (!enabled && m_hoverHalf == 1) m_hoverHalf = -1;
    if (!enabled && m_pressedHalf == 1) m_pressedHalf = -1;
    invalidate();
}

void NavPillView::setForwardVisible(bool visible) {
    if (m_showForward == visible) return;
    m_showForward = visible;
    m_hoverHalf = m_pressedHalf = -1;
    invalidateLayout();
}

Size NavPillView::measureContent(Size /*available*/) {
    return {m_showForward ? kNavPillWidth : kNavPillSingleWidth, kNavPillHeight};
}

Rect NavPillView::halfRect(int index) const {
    const Rect r = frame();
    if (!m_showForward) return r;
    const float half = r.width * 0.5f;
    return {index == 0 ? r.x : r.x + half, r.y, half, r.height};
}

int NavPillView::halfAt(Point p) const {
    const Rect r = frame();
    if (!r.contains(p)) return -1;
    if (!m_showForward) return 0;
    return p.x < r.center().x ? 0 : 1;
}

void NavPillView::activate(int half) {
    if (half == 0 && m_backEnabled && onBack) onBack();
    else if (half == 1 && m_showForward && m_forwardEnabled && onForward) onForward();
}

void NavPillView::focusRingShape(Rect& rect, CornerRadii& radii) const {
    rect = frame();
    radii = CornerRadii(rect.height * 0.5f);
}

void NavPillView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect r = frame();
    const float radius = r.height * 0.5f;
    MaterialStyle glass = t.material(Material::Glass);
    // Soft floating capsule: nearly invisible hairline shadow, no dark outline, clear translucent body.
    glass.shadowOpacity *= 0.45f;
    glass.shadowBlur = 10;
    glass.shadowOffsetY = 2;
    glass.border = t.isDark() ? Color::white(0.07f) : Color::black(0.035f);
    glass.adaptive = 0.20f;
    glass.legibleLow = t.isDark() ? 0.0f : 0.42f;
    glass.tint = t.isDark() ? Color::white(0.07f) : Color::white(0.09f);
    glass.interaction = std::clamp(m_pressedHalf >= 0 ? 0.4f : m_hoverHalf >= 0 ? 0.25f : 0.0f, 0.0f, 1.0f);
    p.drawMaterial(r, radius, glass);
    // Subtle top inner highlight so the capsule edge catches light without a rigid border.
    p.pushClip({r.x, r.y, r.width, r.height * 0.5f});
    p.strokeRoundedRect(r.inset(0.5f), radius - 0.5f, Color::white(t.isDark() ? 0.12f : 0.60f), 0.7f);
    p.popClip();
    const int wash = m_pressedHalf >= 0 ? m_pressedHalf : m_hoverHalf;
    if (wash >= 0) {
        const Rect h = halfRect(wash).inset(3.0f, 2.0f);
        p.fillRoundedRect(h, h.height * 0.5f, c.hover.multipliedAlpha(m_pressedHalf >= 0 ? 1.6f : 0.9f));
    }
    // Active chevrons are dark ink; disabled ones stay a muted grey (the forward arrow at rest).
    const Color disabledInk = c.tertiaryLabel.mix(c.secondaryLabel, 0.55f);
    if (m_showForward) {
        const float px = 1.0f / p.scale();
        const float x = p.snap(r.center().x - px * 0.5f);
        // Short floating divider in the middle, light and well clear of the capsule edges.
        p.fillRoundedRect({x, r.center().y - 5.5f, px, 11.0f}, px * 0.5f,
                          t.isDark() ? Color::white(0.14f) : Color::black(0.10f));
        paintChevron(p, {r.x + r.width * 0.25f, r.center().y}, true, m_backEnabled ? c.label : disabledInk);
        paintChevron(p, {r.x + r.width * 0.75f, r.center().y}, false, m_forwardEnabled ? c.label : disabledInk);
    } else {
        paintChevron(p, r.center(), true, m_backEnabled ? c.label : disabledInk);
    }
}

void NavPillView::onHoverChanged(bool hovered) {
    ControlView::onHoverChanged(hovered);
    if (!hovered) {
        m_hoverHalf = -1;
        m_pressedHalf = -1;
    }
    invalidate();
}

bool NavPillView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    const int half = halfAt(e.position);
    if (half < 0) return false;
    m_pressedHalf = half;
    m_hoverHalf = half;
    invalidate();
    return true;
}

void NavPillView::onPointerMove(const PointerEvent& e) {
    const int half = halfAt(e.position);
    const int hover = half >= 0 ? half : (m_pressedHalf >= 0 ? m_pressedHalf : -1);
    if (m_pressedHalf >= 0) m_pressedHalf = half;
    if (hover != m_hoverHalf) {
        m_hoverHalf = hover;
        invalidate();
    }
}

void NavPillView::onPointerUp(const PointerEvent& e) {
    const int pressed = m_pressedHalf;
    const int half = halfAt(e.position);
    m_pressedHalf = -1;
    if (pressed >= 0 && half == pressed) activate(half);
    invalidate();
}

void NavPillView::onPointerLeave() {
    if (m_hoverHalf >= 0) {
        m_hoverHalf = -1;
        invalidate();
    }
}

bool NavPillView::onKeyDown(const KeyEvent& e) {
    if (e.key == Key::Left && m_backEnabled) {
        if (onBack) onBack();
        return true;
    }
    if (e.key == Key::Right && m_showForward && m_forwardEnabled) {
        if (onForward) onForward();
        return true;
    }
    if (e.key == Key::Space || e.key == Key::Enter) {
        if (m_backEnabled) activate(0);
        else if (m_forwardEnabled) activate(1);
        return true;
    }
    return false;
}

}  // namespace uikit
