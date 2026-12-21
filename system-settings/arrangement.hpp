// The display arrangement editor: each monitor drawn to scale, draggable; on release it snaps edge to edge so
// there are never gaps or overlaps (rules in display_layout.hpp).
#pragma once

#include <uikit/uikit.hpp>

#include <functional>
#include <string>
#include <vector>

#include "display_layout.hpp"

struct ArrangementEntry {
    displaylayout::Rect rect;  ///< logical pixels
    std::string title;
    std::string detail;        ///< "1920 × 1080"
    int number = 0;            ///< the number "Identify" shows on that monitor
    bool primary = false;
    int mirrored = 1;          ///< monitors shown by this rectangle (more than one: mirror set)
};

class ArrangementView : public uikit::Widget {
public:
    void setEntries(std::vector<ArrangementEntry> entries);
    void setSelected(int index);
    [[nodiscard]] int selected() const { return m_selected; }
    void setOnSelect(std::function<void(int)> fn) { m_onSelect = std::move(fn); }
    /// A monitor was dropped: its index and the (already snapped) top-left corner in logical pixels.
    void setOnMove(std::function<void(int, displaylayout::Point)> fn) { m_onMove = std::move(fn); }
    void setDraggable(bool draggable) { m_draggable = draggable; }

    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool expandsContent(uikit::Axis axis) const override { return axis == uikit::Axis::Horizontal; }
    void draw(uikit::Painter& p) override;
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;

private:
    struct View {
        float scale = 1;
        float originX = 0;  // window coordinates of world (minX, minY)
        float originY = 0;
        float minX = 0;
        float minY = 0;
    };
    [[nodiscard]] View computeView() const;
    [[nodiscard]] uikit::Rect toScreen(const View& v, const displaylayout::Rect& r) const;
    [[nodiscard]] int hit(const View& v, uikit::Point p) const;
    [[nodiscard]] displaylayout::Rect dragRect(const View& v) const;
    [[nodiscard]] std::optional<displaylayout::Point> snapped(const View& v) const;

    std::vector<ArrangementEntry> m_entries;
    int m_selected = -1;
    bool m_draggable = true;
    std::function<void(int)> m_onSelect;
    std::function<void(int, displaylayout::Point)> m_onMove;
    // Drag state: the view is frozen while dragging so the monitors do not jump under the pointer.
    int m_drag = -1;
    bool m_moved = false;
    View m_frozen;
    uikit::Point m_downAt;
    uikit::Point m_pointer;
    float m_grabX = 0;
    float m_grabY = 0;
};

class Arrangement : public uikit::WidgetHandle<Arrangement, ArrangementView> {
public:
    Arrangement() : WidgetHandle(std::make_shared<ArrangementView>()) {}
};
