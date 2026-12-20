#pragma once

// Custom widgets for the task manager: history graphs, per-core bars, usage bars and the process table.

#include <uikit/uikit.hpp>

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "system_stats.hpp"

/// Rolling history graph. Stacked: series pile up from the bottom (CPU system + user). Mirrored:
/// series 0 grows up from the middle and series 1 down (reads/writes, in/out). Single: one area.
class HistoryGraph : public uikit::Widget {
public:
    enum class Mode { Stacked, Mirrored };
    explicit HistoryGraph(Mode mode, int capacity = 90);

    void setColors(std::vector<uikit::Color> colors) { m_colors = std::move(colors); }
    /// Called per frame so colours can follow the theme (and memory pressure).
    void setColorProvider(std::function<std::vector<uikit::Color>()> fn) { m_colorProvider = std::move(fn); }
    /// 0 = automatic scale (rounded up to a "nice" value).
    void setFixedMax(double max) { m_fixedMax = max; }
    void setMinimumMax(double min) { m_minMax = min; }
    void setFormatter(std::function<std::string(double)> fn) { m_format = std::move(fn); }
    void push(std::vector<double> values);

    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool expandsContent(uikit::Axis /*axis*/) const override { return true; }
    void draw(uikit::Painter& p) override;

private:
    [[nodiscard]] double scaleMax() const;

    Mode m_mode;
    int m_capacity;
    std::deque<std::vector<double>> m_samples;
    std::vector<uikit::Color> m_colors;
    std::function<std::vector<uikit::Color>()> m_colorProvider;
    std::function<std::string(double)> m_format;
    double m_fixedMax = 0;
    double m_minMax = 1;
};

/// One thin vertical bar per logical core (user + system).
class CoreBars : public uikit::Widget {
public:
    void setCores(std::vector<CoreUsage> cores) {
        m_cores = std::move(cores);
        invalidate();
    }
    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool expandsContent(uikit::Axis /*axis*/) const override { return true; }
    void draw(uikit::Painter& p) override;

private:
    std::vector<CoreUsage> m_cores;
};

/// Horizontal stacked capacity bar (memory breakdown, disk usage).
class UsageBar : public uikit::Widget {
public:
    struct Segment {
        double fraction;
        uikit::Color color;
    };
    void setSegments(std::vector<Segment> s) {
        m_segments = std::move(s);
        invalidate();
    }
    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool expandsContent(uikit::Axis a) const override { return a == uikit::Axis::Horizontal; }
    void draw(uikit::Painter& p) override;

private:
    std::vector<Segment> m_segments;
};

// --- process table -------------------------------------------------------------------------------

struct Column {
    std::string title;
    float width = 90;    // the first column (name) takes the remaining space
    bool numeric = true;  // right-aligned
    std::function<std::string(const ProcessInfo&)> text;
    std::function<double(const ProcessInfo&)> key;  // sort key; empty = sort by text
};

/// Shared state between the sticky header and the rows.
struct TableModel {
    std::vector<Column> columns;
    int sortColumn = 1;
    bool descending = true;
    std::shared_ptr<SystemSnapshot> snapshot;  // keeps `rows` valid
    std::vector<const ProcessInfo*> rows;
    pid_t selected = -1;
    std::uint64_t memTotal = 1;

    /// x offset and width of every column for a table `width` wide.
    [[nodiscard]] std::vector<std::pair<float, float>> layout(float width) const;
    void sort();
};

class TableHeader : public uikit::Widget {
public:
    explicit TableHeader(std::shared_ptr<TableModel> model) : m_model(std::move(model)) {}
    std::function<void()> onSortChanged;
    std::function<void()> onColumnsResized;

    uikit::Size measureContent(uikit::Size available) override { return {available.width, 28}; }
    [[nodiscard]] bool expandsContent(uikit::Axis a) const override { return a == uikit::Axis::Horizontal; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    void draw(uikit::Painter& p) override;
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;

private:
    [[nodiscard]] int columnAt(float x) const;
    [[nodiscard]] int resizeHandleAt(float x) const;

    std::shared_ptr<TableModel> m_model;
    int m_hover = -1;
    int m_pressed = -1;
    int m_resizing = -1;
    float m_resizeStartX = 0;
    float m_resizeStartWidth = 0;
};

class TableRows : public uikit::Widget {
public:
    static constexpr float kRowHeight = 24;
    explicit TableRows(std::shared_ptr<TableModel> model);

    std::function<void(pid_t)> onSelect;
    std::function<void(pid_t)> onOpen;          // double click / Enter
    std::function<void(pid_t, bool)> onQuit;    // pid, force
    void setScroller(uikit::ScrollViewView* s) { m_scroller = s; }
    void rowsChanged();
    void select(pid_t pid, bool scroll);

    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    void draw(uikit::Painter& p) override;
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;
    bool onKeyDown(const uikit::KeyEvent& e) override;
    void onFocusChanged(bool) override { invalidate(); }

private:
    [[nodiscard]] int rowAt(float y) const;
    [[nodiscard]] int selectedIndex() const;
    void ensureVisible(int index);
    void showContextMenu(uikit::Point at, pid_t pid);

    std::shared_ptr<TableModel> m_model;
    uikit::ScrollViewView* m_scroller = nullptr;
    int m_hover = -1;
    std::shared_ptr<uikit::Widget> m_menuAnchor;
    std::shared_ptr<uikit::MenuView> m_menu;
};

/// The process' application icon from the system theme, or a coloured initial when none is installed.
void drawProcessIcon(uikit::Painter& p, const uikit::Rect& r, const ProcessInfo& info);
