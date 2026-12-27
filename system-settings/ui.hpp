// Building blocks shared by the panels: rows bound to GSettings keys, cards whose rows are rebuilt from
// live data, clickable rows, icon tiles and a searchable chooser popover.
#pragma once

#include <uikit/uikit.hpp>
#include <uikit/ui_translation.hpp>

#include <functional>
#include <string>
#include <vector>

#include "glib_support.hpp"

namespace ui {

struct Option {
    std::string label;
    std::string value;  ///< in Key::getText() form
};

// Rows bound to a key: they write on change and follow changes made elsewhere. A key the system doesn't
// have gives a disabled row.
/// Bind a custom control without retaining it in the key cache. sync must capture widgets weakly.
uikit::FormRow boundRow(const std::string& title, const gx::Key& key, const uikit::Element& control,
                       const std::string& subtitle, std::function<void(const gx::Key&, bool force)> sync);
/// Same lifecycle for a hand-built row; errors use the existing message popover on its control.
void bindControl(const gx::Key& key, const uikit::Element& control,
                 std::function<void(const gx::Key&, bool force)> sync);
uikit::FormRow toggleRow(const std::string& title, const gx::Key& key, const std::string& subtitle = {},
                        bool invert = false);
uikit::FormRow pickerRow(const std::string& title, const gx::Key& key, std::vector<Option> options,
                        const std::string& subtitle = {});
/// `scale` maps the key's value to the slider (e.g. 1/60 for seconds shown as minutes).
uikit::FormRow sliderRow(const std::string& title, const gx::Key& key, float min, float max, float step = 0,
                        const std::string& subtitle = {}, float scale = 1);
/// Slider with a value label (e.g. "1.25×", "500 ms") formatted by `format`.
uikit::FormRow sliderValueRow(const std::string& title, const gx::Key& key, float min, float max, float step,
                             std::function<std::string(float)> format, const std::string& subtitle = {});

/// Text field bound to a string (or numeric) key; writes as you type.
uikit::FormRow textRow(const std::string& title, const gx::Key& key, const std::string& placeholder = {},
                      float width = 220);

/// Title on the left, secondary text on the right.
uikit::FormRow infoRow(const std::string& title, const std::string& value);
uikit::FormRow infoRow(const std::string& title, const uikit::Label& value);

/// A titled card of rows (any elements), like uikit::FormSection but built from a vector.
uikit::Element section(const std::string& title, const std::vector<uikit::Element>& rows,
                      const std::string& footer = {});

/// A card whose rows are replaced as data changes (networks, devices). Shows `emptyText` when empty.
class DynamicSection {
public:
    DynamicSection(const std::string& title, std::string emptyText, const std::string& footer = {});
    void setRows(const std::vector<uikit::Element>& rows);
    void setTitle(const std::string& title);
    /// Optional control drawn on the title line (a spinner, a "Scan" button).
    void setAccessory(const uikit::Element& accessory);
    void setHidden(bool hidden) { m_root.setHidden(hidden); }
    [[nodiscard]] const uikit::VStack& root() const { return m_root; }
    [[nodiscard]] uikit::Element element() const { return m_root; }

private:
    uikit::VStack m_root;
    uikit::Label m_title;
    uikit::HStack m_titleLine;
    std::shared_ptr<uikit::FormCardView> m_card;
    std::string m_emptyText;
};

/// Clickable row with hover / press feedback. Controls inside it keep their own clicks.
class ClickRowView : public uikit::StackView {
public:
    ClickRowView();
    void setOnClick(std::function<void()> fn) { m_onClick = std::move(fn); }
    void setChevron(bool chevron);
    void setSelected(bool selected);

    void draw(uikit::Painter& p) override;
    void drawOverlay(uikit::Painter& p) override;
    [[nodiscard]] bool isInteractive() const override { return true; }
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;
    bool onKeyDown(const uikit::KeyEvent& e) override;
    void onHoverChanged(bool /*hovered*/) override { invalidate(); }
    void onPressedChanged(bool /*pressed*/) override { invalidate(); }
    void onFocusChanged(bool /*focused*/) override { invalidate(); }

private:
    std::function<void()> m_onClick;
    bool m_chevron = false;
    bool m_selected = false;
};

class ClickRow : public uikit::detail::ContainerHandle<ClickRow, ClickRowView> {
public:
    ClickRow(std::initializer_list<uikit::Element> children = {});  // NOLINT(google-explicit-constructor)
    explicit ClickRow(const std::vector<uikit::Element>& children);
    ClickRow& onClick(std::function<void()> fn) {
        return apply([&](ClickRowView& n) { n.setOnClick(std::move(fn)); });
    }
    ClickRow& chevron(bool c = true) { return apply([&](ClickRowView& n) { n.setChevron(c); }); }
    ClickRow& selected(bool s = true) { return apply([&](ClickRowView& n) { n.setSelected(s); }); }
};

/// Grid of custom-drawn choices (style previews, colour dots, wallpapers) that wraps to the width.
class ChoiceGridView : public uikit::ControlView {
public:
    using DrawFn = std::function<void(uikit::Painter&, const uikit::Rect& cell, int index, bool selected, bool hovered)>;
    ChoiceGridView(int count, uikit::Size cell, float gap, DrawFn draw);
    void setCount(int count);
    void setSelected(int index);
    [[nodiscard]] int selected() const { return m_selected; }
    [[nodiscard]] int hovered() const { return m_hover; }
    void setOnChoose(std::function<void(int)> fn) { m_onChoose = std::move(fn); }
    /// Text under the grid naming the hovered (or selected) item, like the accent colour picker.
    void setCaption(std::function<std::string(int)> fn) { m_caption = std::move(fn); }
    /// Wrapping grids fill the available width; otherwise all items stay on one row.
    void setWraps(bool wraps);
    /// Redraws every `seconds` while the grid is on screen (looping wallpaper previews); 0 = only when needed.
    void setAnimationPeriod(double seconds) { m_animPeriod = seconds; }

    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool expandsContent(uikit::Axis axis) const override {
        return m_wraps && axis == uikit::Axis::Horizontal;
    }
    void draw(uikit::Painter& p) override;
    void drawOverlay(uikit::Painter& p) override;
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;
    bool onKeyDown(const uikit::KeyEvent& e) override;

private:
    [[nodiscard]] int columns(float width) const;
    [[nodiscard]] uikit::Rect cellRect(int index) const;
    [[nodiscard]] int indexAt(uikit::Point p) const;
    void choose(int index);

    int m_count;
    uikit::Size m_cell;
    float m_gap;
    DrawFn m_draw;
    int m_selected = -1;
    int m_hover = -1;
    int m_pressed = -1;
    bool m_wraps = false;
    double m_animPeriod = 0;
    std::function<void(int)> m_onChoose;
    std::function<std::string(int)> m_caption;
};

class ChoiceGrid : public uikit::WidgetHandle<ChoiceGrid, ChoiceGridView> {
public:
    ChoiceGrid(int count, uikit::Size cell, float gap, ChoiceGridView::DrawFn draw)
        : WidgetHandle(std::make_shared<ChoiceGridView>(count, cell, gap, std::move(draw))) {}
    ChoiceGrid& onChoose(std::function<void(int)> fn) {
        return apply([&](ChoiceGridView& n) { n.setOnChoose(std::move(fn)); });
    }
    ChoiceGrid& wraps(bool w = true) { return apply([&](ChoiceGridView& n) { n.setWraps(w); }); }
    ChoiceGrid& animated(double seconds) {
        return apply([&](ChoiceGridView& n) { n.setAnimationPeriod(seconds); });
    }
    ChoiceGrid& caption(std::function<std::string(int)> fn) {
        return apply([&](ChoiceGridView& n) { n.setCaption(std::move(fn)); });
    }
};

/// Navigation-style row: icon tile, title, optional value, chevron.
ClickRow linkRow(uikit::Icon icon, uikit::Color tile, const std::string& title, const std::string& value,
                 std::function<void()> onClick);

/// White glyph on a coloured rounded square (sidebar / header style).
uikit::Canvas tile(uikit::Icon icon, uikit::Color color, float size = 22);
/// White glyph (icons/<name>.png, the GNOME Settings artwork) for a sidebar tile; nullptr if the file is missing.
std::shared_ptr<uikit::ImageData> panelIcon(const std::string& name);
/// First letter of `name` on a tile coloured by a hash of the name (apps without a drawable icon).
uikit::Canvas letterTile(const std::string& name, float size = 22);
/// The application's real icon from the system theme, falling back to `letterTile`.
uikit::Canvas appTile(const std::string& name, float size = 22);
/// Plain glyph in a label colour.
uikit::Canvas glyph(uikit::Icon icon, float size = 16, bool secondary = true);
/// Large header card: tile, title and a description (System Settings pane header).
uikit::Element hero(uikit::Icon icon, uikit::Color color, const std::string& title, const std::string& description);
/// Single line of text that ends in an ellipsis instead of sticking out when its container is narrower.
uikit::Element ellipsisLabel(const std::string& text, uikit::TextStyle style = uikit::TextStyle::Body, bool secondary = false);
/// `text` cut to at most `maxWidth` points in `style`, with an ellipsis (picker entries, button titles).
std::string ellipsize(const std::string& text, float maxWidth, uikit::TextStyle style = uikit::TextStyle::Body);
/// Leading text plus trailing controls that never stick out: side by side when they fit, else the controls wrap
/// below the text. The controls are measured first (the text gets what is left).
uikit::Element fitRow(const uikit::Element& lead, const std::vector<uikit::Element>& controls);
/// Children left to right that wrap onto further lines when the width runs out (groups of buttons).
uikit::Element flow(const std::vector<uikit::Element>& items, float spacing = 8);
/// The scrolling body of a panel (what page() returns). Search results use it to bring a row into view and flash it.
class PageView : public uikit::ScrollViewView {
public:
    PageView(std::shared_ptr<uikit::Widget> content, std::shared_ptr<void> model);
    /// Scrolls `target` into a comfortable position (animated unless the desktop reduces motion) and pulses a
    /// highlight around it for about a second and a half.
    void reveal(const std::shared_ptr<uikit::Widget>& target);
    /// Scrolls just enough to show `target` (list selection by keyboard).
    void ensureVisible(const uikit::Widget& target);
    void drawOverlay(uikit::Painter& p) override;

private:
    std::shared_ptr<void> m_model;
    std::weak_ptr<uikit::Widget> m_flashTarget;
    double m_flashStart = 0;
};

/// Scrolling, width-limited column of sections: the body of every panel. `model` (the panel's state object)
/// is owned by the page, so callbacks inside it can capture a plain pointer to the model without creating
/// reference cycles.
uikit::Element page(const std::vector<uikit::Element>& sections, std::shared_ptr<void> model = {});
/// Centred message for a panel whose service is missing.
uikit::Element unavailable(uikit::Icon icon, const std::string& title, const std::string& message);

/// Wi-Fi strength (0..100) as four bars of arcs.
uikit::Canvas signalIcon(int strength, bool secure);
/// Battery outline filled to `fraction`.
uikit::Canvas batteryIcon(double fraction, bool charging, float width = 28);

/// Weak reference to a widget, for anchoring a popover from inside the widget's own callback (capturing the
/// handle itself would make a reference cycle).
class Anchor {
public:
    template <class H>
    explicit Anchor(const H& handle) : m_widget(handle.node()) {}
    operator uikit::Element() const { return uikit::Element(m_widget.lock()); }  // NOLINT(google-explicit-constructor)

private:
    std::weak_ptr<uikit::Widget> m_widget;
};

/// Searchable list in a popover; `onPick` gets the chosen value.
void chooseFromList(const uikit::Element& anchor, const std::vector<Option>& items,
                    std::function<void(const std::string&)> onPick, const std::string& placeholder = "Search");

/// Small popover with a message and an OK button (errors from services).
void message(const uikit::Element& anchor, const std::string& title, const std::string& text);
/// Asks for confirmation; `onConfirm` runs if the destructive/primary button is pressed.
void confirm(const uikit::Element& anchor, const std::string& title, const std::string& text,
             const std::string& action, std::function<void()> onConfirm, bool destructive = true);

/// "5 minutes", "1 hour", "Never" (0).
std::string formatDuration(std::int64_t seconds);
/// "1.5 GB" with binary units.
std::string formatBytes(double bytes);
/// Lower-cased ASCII copy, for search.
std::string lower(std::string s);
std::string trim(const std::string& s);
std::vector<std::string> split(const std::string& s, char sep);

}  // namespace ui
