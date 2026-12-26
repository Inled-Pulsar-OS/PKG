#include "uikit/ui_translation.hpp"
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../icon.hpp"
#include "../scroll_physics.hpp"
#include "../widget.hpp"

namespace uikit {

class ImageData;

struct SidebarItem {
    std::string id;
    std::string title;
    Icon icon = Icon::None;
    /// Optional artwork (typically a tinted themed icon) drawn instead of the vector icon.
    std::shared_ptr<ImageData> image;
    /// Variant drawn on the accent selection (white). Falls back to `image`.
    std::shared_ptr<ImageData> imageSelected;
    /// When set, the icon is drawn white on a coloured rounded tile (System Settings style).
    std::optional<Color> tile;
    /// When set, a simple circular colour dot is drawn instead of an icon (macOS-style tag).
    std::optional<Color> dot;
    std::string badge;
    std::string subtitle;
    Icon actionIcon = Icon::None;
    bool busy = false;
    bool enabled = true;
    bool isHeader = false;

    SidebarItem(std::string id_, Icon icon_, std::string title_)
        : id(std::move(id_)), title(uiText(title_)), icon(icon_) {}
    SidebarItem(std::string id_, std::string title_) : id(std::move(id_)), title(uiText(title_)) {}
    static SidebarItem header(std::string title) {
        SidebarItem s({}, std::move(title));
        s.isHeader = true;
        return s;
    }
    SidebarItem& withTile(Color c) {
        tile = c;
        return *this;
    }
    SidebarItem& withDot(Color c) {
        dot = c;
        return *this;
    }
    SidebarItem& withBadge(std::string b) {
        badge = std::move(b);
        return *this;
    }
};

enum class SidebarSelectionStyle : std::uint8_t { Neutral, Accent };

class SidebarView : public Widget {
public:
    explicit SidebarView(std::vector<SidebarItem> items);

    void setItems(std::vector<SidebarItem> items);
    void setSelection(const std::string& id, bool notify = false);
    [[nodiscard]] const std::string& selection() const { return m_selection; }
    void setOnSelect(std::function<void(const std::string&)> fn) { m_onSelect = std::move(fn); }
    void setOnAction(std::function<void(const std::string&)> fn) { m_onAction = std::move(fn); }
    void setOnContextMenu(std::function<void(const std::string&, Point)> fn) { m_onContextMenu = std::move(fn); }
    /// Called when a row is dragged to a new spot: (moved id, id it was dropped before; empty = end of section).
    void setOnMoveItem(std::function<void(const std::string&, const std::string&)> fn) { m_onMoveItem = std::move(fn); }
    /// Distance (points) the pointer must travel before a press turns into a row drag.
    void setDragThreshold(float points) { m_dragThreshold = points; }
    /// Insertion anchor under `p` for an external drop ("" means the list is empty or the drop is past the end).
    [[nodiscard]] std::string dropBeforeIdAt(Point p) const;
    /// Highlights (or clears, with `active=false`) the insertion line for an external drop.
    void setDropHint(const std::string& beforeId, bool active = true);
    void setSelectionStyle(SidebarSelectionStyle s);
    void setRowHeight(float points) { m_rowHeight = points; invalidateLayout(); }
    /// Optional pinned widget shown above the list (search field). It stays fixed while the list scrolls
    /// and is painted over the scrolling content so glass controls blur what passes behind them.
    void setHeader(std::shared_ptr<Widget> header);
    /// Optional widget that scrolls with the list (account card) and dissolves under the pinned header.
    void setScrollingHeader(std::shared_ptr<Widget> header);
    [[nodiscard]] std::string itemIdAt(Point p) const;

    Size measureContent(Size available) override;
    void arrangeContent(const Rect& content) override;
    [[nodiscard]] bool expandsContent(Axis axis) const override { return axis == Axis::Vertical; }
    void draw(Painter& painter) override;
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onPointerDown(const PointerEvent& e) override;
    void onPointerMove(const PointerEvent& e) override;
    void onPointerUp(const PointerEvent& e) override;
    void onPointerLeave() override;
    bool onScroll(const ScrollEvent& e) override;
    bool onKeyDown(const KeyEvent& e) override;

private:
    [[nodiscard]] float rowHeight(const SidebarItem& item) const;
    [[nodiscard]] float pinnedTop() const;
    [[nodiscard]] float pinnedBottom() const;
    [[nodiscard]] float listTop() const;
    void layoutScrollingHeader();
    [[nodiscard]] float contentHeight() const;
    [[nodiscard]] int rowAt(Point p) const;
    [[nodiscard]] Rect rowRect(int index) const;
    /// First and one-past-last row of the section (delimited by headers) containing `row`.
    [[nodiscard]] std::pair<int, int> sectionBounds(int row) const;
    [[nodiscard]] std::string insertionIdAt(Point p) const;
    void drawInsertionLine(Painter& p) const;
    [[nodiscard]] Rect actionRect(int index) const;
    void moveSelection(int delta);
    void clampScroll();  // updates the scroll range; m_scroll follows m_physics
    void stepScroll();

    std::vector<SidebarItem> m_items;
    std::string m_selection;
    float m_rowHeight = 0;
    std::function<void(const std::string&)> m_onSelect;
    std::function<void(const std::string&)> m_onAction;
    std::function<void(const std::string&, Point)> m_onContextMenu;
    std::function<void(const std::string&, const std::string&)> m_onMoveItem;
    SidebarSelectionStyle m_style = SidebarSelectionStyle::Neutral;
    // Row drag (reordering).
    Point m_pressPoint{};
    bool m_leftDown = false;
    bool m_rowDrag = false;
    float m_dragThreshold = 4.0f;
    int m_dragRow = -1;
    std::string m_insertionId;
    bool m_hasInsertion = false;
    // Insertion line while a file-list drag hovers the sidebar.
    std::string m_externalInsertionId;
    bool m_externalInsertion = false;
    std::shared_ptr<Widget> m_header;
    std::shared_ptr<Widget> m_scrollingHeader;
    float m_scrollingHeaderHeight = 0;
    int m_hovered = -1;
    int m_pressed = -1;
    bool m_actionHovered = false;
    std::string m_pressedAction;
    float m_scroll = 0;
    ScrollPhysics m_physics;
    Animated<Rect> m_highlight;  // selection pill glides between rows
};

/// Source list for the leading column of a SplitView.
class Sidebar : public WidgetHandle<Sidebar, SidebarView> {
public:
    Sidebar(std::initializer_list<SidebarItem> items)  // NOLINT(google-explicit-constructor)
        : WidgetHandle(std::make_shared<SidebarView>(std::vector<SidebarItem>(items))) {}
    explicit Sidebar(std::vector<SidebarItem> items) : WidgetHandle(std::make_shared<SidebarView>(std::move(items))) {}

    Sidebar& selection(const std::string& id) { return apply([&](SidebarView& n) { n.setSelection(id); }); }
    Sidebar& onSelect(std::function<void(const std::string&)> fn) {
        return apply([&](SidebarView& n) { n.setOnSelect(std::move(fn)); });
    }
    Sidebar& onContextMenu(std::function<void(const std::string&, Point)> fn) {
        return apply([&](SidebarView& n) { n.setOnContextMenu(std::move(fn)); });
    }
    Sidebar& selectionStyle(SidebarSelectionStyle s) { return apply([&](SidebarView& n) { n.setSelectionStyle(s); }); }
    Sidebar& rowHeight(float points) { return apply([&](SidebarView& n) { n.setRowHeight(points); }); }
    Sidebar& header(const Element& e) { return apply([&](SidebarView& n) { n.setHeader(e.widget()); }); }
    Sidebar& scrollingHeader(const Element& e) { return apply([&](SidebarView& n) { n.setScrollingHeader(e.widget()); }); }
    void select(const std::string& id) { m_node->setSelection(id, true); }
    void setItems(std::vector<SidebarItem> items) { m_node->setItems(std::move(items)); }
    [[nodiscard]] const std::string& selected() const { return m_node->selection(); }
};

}  // namespace uikit
