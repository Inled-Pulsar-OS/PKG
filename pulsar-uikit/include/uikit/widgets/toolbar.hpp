#pragma once

#include <functional>

#include "../control.hpp"
#include "../layout.hpp"
#include "menu.hpp"

namespace uikit {

class ButtonView;

/// Row of toolbar items living in the window's unified title bar. Empty space stays draggable.
class ToolbarView : public StackView {
public:
    ToolbarView();
    void setOverflowEnabled(bool enabled);
    [[nodiscard]] std::vector<MenuItem> overflowItems() const;
    Size measureContent(Size available) override;
    void arrangeContent(const Rect& content) override;
    void draw(Painter& painter) override;
    bool onKeyDown(const KeyEvent& e) override;
    [[nodiscard]] bool expandsContent(Axis axis) const override { return axis == Axis::Horizontal; }

private:
    bool appendActions(const std::shared_ptr<Widget>& widget, std::vector<MenuItem>& items) const;
    void updateOverflow(Size available);
    void showOverflow();
    void restoreFocus();
    bool m_overflowEnabled = true;
    std::shared_ptr<ButtonView> m_more;
    std::shared_ptr<MenuView> m_menu;
    Rect m_menuAnchor;
};

/// Items grouped on one Liquid Glass capsule (macOS 26 toolbar style).
class ToolbarGroupView : public StackView {
public:
    ToolbarGroupView();
    void draw(Painter& painter) override;
};

/// Back / forward navigation capsule (macOS 27 toolbar): one 72 x 36pt (2:1) Liquid Glass pill,
/// two halves, a hairline divider and bold chevrons. Used by Settings, Finder and any other app
/// with history, so the control is identical everywhere.
class NavPillView : public ControlView {
public:
    NavPillView();
    std::function<void()> onBack, onForward;
    void setBackEnabled(bool enabled);
    void setForwardEnabled(bool enabled);
    void setForwardVisible(bool visible);
    [[nodiscard]] bool backEnabled() const { return m_backEnabled; }
    [[nodiscard]] bool forwardEnabled() const { return m_forwardEnabled; }
    [[nodiscard]] bool forwardVisible() const { return m_showForward; }

    Size measureContent(Size available) override;
    void draw(Painter& painter) override;
    void onHoverChanged(bool hovered) override;
    bool onPointerDown(const PointerEvent& e) override;
    void onPointerMove(const PointerEvent& e) override;
    void onPointerUp(const PointerEvent& e) override;
    void onPointerLeave() override;
    bool onKeyDown(const KeyEvent& e) override;

protected:
    void focusRingShape(Rect& rect, CornerRadii& radii) const override;

private:
    [[nodiscard]] Rect halfRect(int index) const;
    [[nodiscard]] int halfAt(Point p) const;
    void activate(int half);
    bool m_backEnabled = true;
    bool m_forwardEnabled = true;
    bool m_showForward = true;
    int m_hoverHalf = -1;
    int m_pressedHalf = -1;
};

class NavPill : public WidgetHandle<NavPill, NavPillView> {
public:
    explicit NavPill(bool showForward = true) : WidgetHandle(std::make_shared<NavPillView>()) {
        m_node->setForwardVisible(showForward);
    }
    NavPill& onBack(std::function<void()> fn) {
        return apply([&](NavPillView& n) { n.onBack = std::move(fn); });
    }
    NavPill& onForward(std::function<void()> fn) {
        return apply([&](NavPillView& n) { n.onForward = std::move(fn); });
    }
    NavPill& forwardVisible(bool visible) {
        return apply([&](NavPillView& n) { n.setForwardVisible(visible); });
    }
    void setBackEnabled(bool enabled) { m_node->setBackEnabled(enabled); }
    void setForwardEnabled(bool enabled) { m_node->setForwardEnabled(enabled); }
    [[nodiscard]] bool backEnabled() const { return m_node->backEnabled(); }
    [[nodiscard]] bool forwardEnabled() const { return m_node->forwardEnabled(); }
};

class Toolbar : public detail::ContainerHandle<Toolbar, ToolbarView> {
public:
    Toolbar(std::initializer_list<Element> items = {})  // NOLINT(google-explicit-constructor)
        : ContainerHandle(std::make_shared<ToolbarView>()) {
        addAll(items);
    }
    Toolbar& spacing(float s) {
        return apply([&](ToolbarView& n) { n.setSpacing(s); });
    }
    /// Move trailing actions into a menu when space runs out; custom inputs stay in the toolbar.
    Toolbar& overflow(bool enabled = true) {
        return apply([&](ToolbarView& n) { n.setOverflowEnabled(enabled); });
    }
};

class ToolbarGroup : public detail::ContainerHandle<ToolbarGroup, ToolbarGroupView> {
public:
    ToolbarGroup(std::initializer_list<Element> items = {})  // NOLINT(google-explicit-constructor)
        : ContainerHandle(std::make_shared<ToolbarGroupView>()) {
        addAll(items);
    }
};

}  // namespace uikit
