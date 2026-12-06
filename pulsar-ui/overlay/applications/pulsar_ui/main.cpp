// PulsarUI — a language-agnostic declarative UI runtime built on Mayonnaise.
//
// The renderer is native C++ (Forma's Liquid Glass widgets, fonts, materials and
// icons) but the app can be written in any language: it spawns pulsar-ui, writes
// newline-delimited JSON to its stdin and reads events from its stdout. See
// PROTOCOL.md in the pulsar-ui package.
//
//   {"type":"render","window":{"title":"Notes","width":720,"height":480},
//    "body":{"type":"vstack","spacing":12,"padding":[20,24],"children":[
//      {"type":"label","text":"Hello","font":"largeTitle"},
//      {"type":"button","id":"save","text":"Save","role":"prominent"}]}}
//
//   <- {"type":"ready","protocol":1}
//   <- {"type":"event","id":"save","action":"click"}
//
// A render replaces the window content; the client owns the state and sends a
// new tree after each event. Widgets without an id are decorative.

#include <mayonnaise/mayonnaise.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../system_settings/json.hpp"

using namespace mayo;

namespace {

std::mutex g_writeMutex;

void sendRaw(const std::string& json) {
    std::lock_guard lock(g_writeMutex);
    std::cout << json << '\n' << std::flush;
}

std::string escape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

std::string number(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.6g", v);
    return buf;
}

void sendEvent(const std::string& id, const std::string& action, const std::string& valueJson = "null") {
    sendRaw("{\"type\":\"event\",\"id\":\"" + escape(id) + "\",\"action\":\"" + escape(action) +
            "\",\"value\":" + valueJson + "}");
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

float numberField(const json::Value& node, const char* key, float fallback = 0) {
    return static_cast<float>(node[key].number(fallback));
}

std::string stringField(const json::Value& node, const char* key, const std::string& fallback = {}) {
    return node[key].str(fallback);
}

Color parseColor(const std::string& name, const Color& fallback) {
    if (name.empty()) return fallback;
    const auto& c = theme().colors;
    static const std::map<std::string, Color> named = {
        {"red", c.red},           {"orange", c.orange},     {"yellow", c.yellow},   {"green", c.green},
        {"mint", c.mint},         {"teal", c.teal},         {"cyan", c.cyan},       {"blue", c.blue},
        {"indigo", c.indigo},     {"purple", c.purple},     {"pink", c.pink},       {"brown", c.brown},
        {"gray", c.gray},         {"accent", c.accent},     {"label", c.label},     {"secondary", c.secondaryLabel},
        {"tertiary", c.tertiaryLabel}, {"destructive", c.destructive}, {"onAccent", c.onAccent},
    };
    if (const auto it = named.find(name); it != named.end()) return it->second;
    if (name.size() == 7 && name[0] == '#') {
        return Color::hex(static_cast<std::uint32_t>(std::strtoul(name.c_str() + 1, nullptr, 16)));
    }
    return fallback;
}

TextStyle parseFont(const std::string& name) {
    const std::string f = lower(name);
    if (f == "largetitle" || f == "large_title") return TextStyle::LargeTitle;
    if (f == "title1" || f == "title") return TextStyle::Title1;
    if (f == "title2") return TextStyle::Title2;
    if (f == "title3") return TextStyle::Title3;
    if (f == "headline") return TextStyle::Headline;
    if (f == "callout") return TextStyle::Callout;
    if (f == "subheadline") return TextStyle::Subheadline;
    if (f == "footnote") return TextStyle::Footnote;
    if (f == "caption") return TextStyle::Caption;
    return TextStyle::Body;
}

LabelColor parseLabelColor(const std::string& name) {
    const std::string c = lower(name);
    if (c == "secondary") return LabelColor::Secondary;
    if (c == "tertiary") return LabelColor::Tertiary;
    if (c == "accent") return LabelColor::Accent;
    if (c == "destructive" || c == "danger") return LabelColor::Destructive;
    if (c == "onaccent") return LabelColor::OnAccent;
    return LabelColor::Primary;
}

ButtonStyle parseButtonStyle(const std::string& name) {
    const std::string s = lower(name);
    if (s == "prominent" || s == "primary") return ButtonStyle::Prominent;
    if (s == "borderless" || s == "plain") return ButtonStyle::Borderless;
    if (s == "destructive" || s == "danger") return ButtonStyle::Destructive;
    if (s == "glass" || s == "back" || s == "forward" || s == "nav") return ButtonStyle::Glass;
    return ButtonStyle::Default;
}

FontWeight parseWeight(const std::string& name) {
    const std::string w = lower(name);
    if (w == "thin" || w == "ultralight") return FontWeight::Thin;
    if (w == "light") return FontWeight::Light;
    if (w == "medium") return FontWeight::Medium;
    if (w == "semibold") return FontWeight::Semibold;
    if (w == "bold" || w == "heavy" || w == "black") return FontWeight::Bold;
    return FontWeight::Regular;
}

Alignment parseAlignment(const std::string& name) {
    const std::string a = lower(name);
    if (a == "center") return Alignment::Center;
    if (a == "trailing" || a == "right") return Alignment::Trailing;
    if (a == "top") return Alignment::Top;
    if (a == "bottom") return Alignment::Bottom;
    if (a == "topleading" || a == "top-left") return Alignment::TopLeading;
    if (a == "toprrailing" || a == "top-right") return Alignment::TopTrailing;
    if (a == "bottomleading" || a == "bottom-left") return Alignment::BottomLeading;
    if (a == "bottomtrailing" || a == "bottom-right") return Alignment::BottomTrailing;
    return Alignment::Leading;
}

Icon parseIcon(const std::string& name) {
    static const std::map<std::string, Icon> icons = {
        {"checkmark", Icon::Checkmark},   {"close", Icon::Xmark},          {"plus", Icon::Plus},
        {"minus", Icon::Minus},           {"ellipsis", Icon::Ellipsis},    {"chevron-left", Icon::ChevronLeft},
        {"chevron-right", Icon::ChevronRight}, {"chevron-up", Icon::ChevronUp}, {"chevron-down", Icon::ChevronDown},
        {"search", Icon::Magnifier},      {"gear", Icon::Gear},            {"settings", Icon::Gear},
        {"sidebar", Icon::Sidebar},       {"info", Icon::Info},            {"bell", Icon::Bell},
        {"person", Icon::Person},         {"person-circle", Icon::PersonCircle}, {"wifi", Icon::Wifi},
        {"bluetooth", Icon::Bluetooth},   {"globe", Icon::Globe},          {"moon", Icon::Moon},
        {"sun", Icon::Sun},               {"lock", Icon::Lock},            {"paintbrush", Icon::Paintbrush},
        {"display", Icon::Display},       {"battery", Icon::Battery},      {"speaker", Icon::Speaker},
        {"heart", Icon::Heart},           {"star", Icon::Star},            {"folder", Icon::Folder},
        {"document", Icon::Document},     {"trash", Icon::Trash},          {"share", Icon::Share},
        {"house", Icon::House},           {"home", Icon::House},           {"clock", Icon::Clock},
        {"hand", Icon::Hand},             {"keyboard", Icon::Keyboard},    {"photo", Icon::Photo},
        {"grid", Icon::Grid},             {"list", Icon::List},            {"bolt", Icon::Bolt},
        {"cloud", Icon::Cloud},           {"envelope", Icon::Envelope},    {"mail", Icon::Envelope},
        {"calendar", Icon::Calendar},     {"pencil", Icon::Pencil},        {"zoom-in", Icon::ZoomIn},
        {"zoom-out", Icon::ZoomOut},      {"play", Icon::Play},            {"pause", Icon::Pause},
        {"skip-back", Icon::SkipBack},    {"skip-forward", Icon::SkipForward}, {"film", Icon::Film},
        {"music", Icon::MusicNote},       {"hard-drive", Icon::HardDrive}, {"terminal", Icon::Terminal},
        {"mouse", Icon::Mouse},           {"accessibility", Icon::Accessibility}, {"network", Icon::Network},
        {"windows", Icon::Windows},       {"shield", Icon::Shield},        {"printer", Icon::Printer},
        {"sparkles", Icon::Sparkles},     {"usb", Icon::UsbDrive},
    };
    const auto it = icons.find(lower(name));
    return it == icons.end() ? Icon::None : it->second;
}

/// A single vector glyph drawn with the framework's own icon pen.
class GlyphView : public Widget {
public:
    GlyphView(Icon icon, float size, Color color) : m_icon(icon), m_size(size), m_color(color) {}

    Size measureContent(Size) override { return {m_size, m_size}; }

    void draw(Painter& painter) override {
        painter.drawIcon(m_icon, frame(), m_color, 1.15f);
    }

private:
    Icon m_icon;
    float m_size;
    Color m_color;
};

/// Invisible hit target around a single child, used by List, NavigationLink and tappable tiles.
class TapView : public ZStackView {
public:
    TapView(const Element& child, std::function<void()> onClick) : m_onClick(std::move(onClick)) {
        if (child) addChild(child.widget());
        setAlignment(Alignment::TopLeading);
        setMaxSize(kInfinity, std::nullopt);
    }
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onPointerDown(const PointerEvent& e) override {
        if (frame().contains(e.position)) {
            if (m_onClick) m_onClick();
            return true;
        }
        return false;
    }

private:
    std::function<void()> m_onClick;
};

/// SwiftUI Shape: rectangle, rounded rectangle, capsule or circle with fill/stroke.
class ShapeView : public Widget {
public:
    ShapeView(std::string kind, Color fill, Color stroke, float strokeWidth, std::optional<Color> gradientEnd)
        : m_kind(std::move(kind)), m_fill(fill), m_stroke(stroke), m_strokeWidth(strokeWidth),
          m_gradientEnd(gradientEnd) {}

    Size measureContent(Size) override { return {44, 44}; }

    void draw(Painter& p) override {
        const Rect r = frame();
        if (r.width <= 0 || r.height <= 0) return;
        const float radius = m_kind == "circle" || m_kind == "capsule"
                                 ? std::min(r.width, r.height) * 0.5f
                                 : std::min(24.0f, std::min(r.width, r.height) * 0.2f);
        const bool round = m_kind == "circle" || m_kind == "capsule" || m_kind == "rounded";
        if (m_kind == "circle") {
            p.fillCircle(r.center(), radius, m_fill);
        } else if (m_gradientEnd) {
            p.fillVerticalGradient(r, round ? CornerRadii(radius) : CornerRadii{}, m_fill, *m_gradientEnd);
        } else if (round) {
            p.fillRoundedRect(r, CornerRadii(radius), m_fill);
        } else {
            p.fillRect(r, m_fill);
        }
        if (m_strokeWidth > 0 && m_stroke.a > 0) {
            if (m_kind == "circle") {
                p.strokeCircle(r.center(), std::max(0.0f, radius - m_strokeWidth * 0.5f), m_stroke, m_strokeWidth);
            } else if (round) {
                p.strokeRoundedRect(r.inset(m_strokeWidth * 0.5f), CornerRadii(radius), m_stroke, m_strokeWidth);
            } else {
                p.strokeRoundedRect(r.inset(m_strokeWidth * 0.5f), CornerRadii{}, m_stroke, m_strokeWidth);
            }
        }
    }

private:
    std::string m_kind;
    Color m_fill;
    Color m_stroke;
    float m_strokeWidth;
    std::optional<Color> m_gradientEnd;
};

void applyBox(Widget& widget, const json::Value& node) {
    const auto& padding = node["padding"];
    if (padding.type() == json::Value::Type::Number) {
        widget.setPadding(Insets(padding.number()));
    } else if (padding.type() == json::Value::Type::Array) {
        const auto& values = padding.array();
        if (values.size() == 2)
            widget.setPadding(Insets(static_cast<float>(values[0].number()),
                                     static_cast<float>(values[1].number())));
        else if (values.size() == 4)
            widget.setPadding(Insets(static_cast<float>(values[0].number()),
                                     static_cast<float>(values[1].number()),
                                     static_cast<float>(values[2].number()),
                                     static_cast<float>(values[3].number())));
    }
    if (node["width"].type() == json::Value::Type::Number) widget.setFixedWidth(numberField(node, "width"));
    if (node["height"].type() == json::Value::Type::Number) widget.setFixedHeight(numberField(node, "height"));
    if (node["minWidth"].type() == json::Value::Type::Number)
        widget.setMinSize(numberField(node, "minWidth"), std::nullopt);
    if (node["minHeight"].type() == json::Value::Type::Number)
        widget.setMinSize(std::nullopt, numberField(node, "minHeight"));
    if (node["maxWidth"].type() == json::Value::Type::Number)
        widget.setMaxSize(numberField(node, "maxWidth"), std::nullopt);
    if (node["maxHeight"].type() == json::Value::Type::Number)
        widget.setMaxSize(std::nullopt, numberField(node, "maxHeight"));
    if (node["fillWidth"].boolean()) widget.setMaxSize(kInfinity, std::nullopt);
    if (node["fillHeight"].boolean()) widget.setMaxSize(std::nullopt, kInfinity);
    if (node["flex"].type() == json::Value::Type::Number) widget.setFlex(numberField(node, "flex"));
    if (node["hidden"].boolean()) widget.setHidden(true);
    if (node["disabled"].boolean()) widget.setDisabled(true);
    if (node["opacity"].type() == json::Value::Type::Number) widget.setOpacity(numberField(node, "opacity", 1));
    if (const auto tooltip = stringField(node, "tooltip"); !tooltip.empty()) widget.setTooltip(tooltip);
    if (const auto radius = node["radius"].number(-1); radius >= 0)
        widget.setCornerRadius(CornerRadii(static_cast<float>(radius)));
    if (const auto bg = lower(stringField(node, "background")); !bg.empty()) {
        if (bg == "glass") widget.setBackgroundMaterial(Material::Glass);
        else if (bg == "glassclear" || bg == "glass-clear") widget.setBackgroundMaterial(Material::GlassClear);
        else if (bg == "sidebar") widget.setBackgroundMaterial(Material::Sidebar);
        else if (bg == "none" || bg == "clear") widget.setBackground(std::nullopt);
        else widget.setBackground(parseColor(bg, theme().colors.controlBackground));
    }
}

Element build(const json::Value& node);

std::vector<Element> buildChildren(const json::Value& node) {
    std::vector<Element> children;
    for (const auto& child : node["children"].array()) {
        if (Element element = build(child)) children.push_back(std::move(element));
    }
    return children;
}

/// A titled card of label/control rows, in System Settings grouped style.
Element buildSection(const json::Value& node) {
    auto card = std::make_shared<FormCardView>();
    const auto& rows = node["rows"].array();
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        auto title = Label(stringField(row, "title")).verbatim();
        auto line = HStack({title});
        line.spacing(10).fillWidth();
        if (const auto subtitle = stringField(row, "subtitle"); !subtitle.empty()) {
            auto text = VStack({title, Label(subtitle).secondary().font(TextStyle::Footnote).verbatim()});
            text.spacing(2);
            line = HStack({text});
            line.spacing(10).fillWidth();
        }
        if (Element control = build(row["control"])) {
            line.add(Spacer());
            line.add(control);
        }
        auto rowBox = VStack({line});
        rowBox.padding(9, 12).fillWidth();
        card->addChild(rowBox.node());
        if (i + 1 < rows.size()) {
            auto divider = Divider();
            card->addChild(divider.node());
        }
    }

    auto title = stringField(node, "title");
    if (title.empty()) return Element(card);
    auto stack = VStack({Label(title).secondary().font(TextStyle::Footnote).verbatim(), Element(card)});
    stack.spacing(6).fillWidth();
    return Element(stack);
}

std::vector<MenuItem> buildMenuItems(const json::Value& items) {
    std::vector<MenuItem> out;
    for (const auto& item : items.array()) {
        if (item["separator"].boolean()) {
            out.push_back(MenuItem::separator());
            continue;
        }
        MenuItem entry(stringField(item, "title"));
        if (const auto id = stringField(item, "id"); !id.empty())
            entry.action = [id] { sendEvent(id, "click"); };
        if (const auto icon = parseIcon(stringField(item, "icon")); icon != Icon::None) entry.icon = icon;
        entry.enabled = !item["disabled"].boolean();
        entry.checked = item["checked"].boolean();
        entry.destructive = item["destructive"].boolean();
        entry.subitems = buildMenuItems(item["items"]);
        out.push_back(std::move(entry));
    }
    return out;
}

/// SwiftUI List: selectable cards with optional icon, subtitle, value and chevron.
Element buildList(const json::Value& node) {
    auto card = std::make_shared<FormCardView>();
    const auto& rows = node["rows"].array().empty() ? node["children"].array() : node["rows"].array();
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        Element content;
        if (!row["type"].str().empty()) {
            content = build(row);
        } else {
            auto line = HStack({});
            line.spacing(10).fillWidth();
            if (const auto icon = parseIcon(stringField(row, "icon")); icon != Icon::None) {
                line.add(Element(std::make_shared<GlyphView>(icon, numberField(row, "iconSize", 16),
                                                             parseColor(stringField(row, "iconColor"),
                                                                        theme().colors.accent))));
            }
            Element title = Element(Label(stringField(row, "title")).verbatim());
            if (const auto subtitle = stringField(row, "subtitle"); !subtitle.empty()) {
                auto text = VStack({title, Element(Label(subtitle).secondary().font(TextStyle::Footnote).verbatim())});
                text.spacing(2);
                title = Element(text);
            }
            line.add(title);
            if (const auto value = stringField(row, "value"); !value.empty()) {
                line.add(Spacer());
                line.add(Element(Label(value).secondary().verbatim()));
            }
            if (row["chevron"].boolean()) {
                line.add(Spacer());
                line.add(Element(std::make_shared<GlyphView>(Icon::ChevronRight, 12, theme().colors.tertiaryLabel)));
            }
            content = Element(line);
        }
        if (!content) continue;
        const auto id = stringField(row, "id");
        if (!id.empty()) {
            auto tap = std::make_shared<TapView>(content, [id] {
                sendEvent(id, "select", "\"" + escape(id) + "\"");
            });
            content = Element(tap);
        }
        auto rowBox = VStack({content});
        rowBox.padding(9, 12).fillWidth();
        card->addChild(rowBox.node());
        if (i + 1 < rows.size() && !row["noDivider"].boolean()) card->addChild(Divider().node());
    }
    if (const auto title = stringField(node, "title"); !title.empty()) {
        auto stack = VStack({Label(title).secondary().font(TextStyle::Footnote).verbatim(), Element(card)});
        stack.spacing(6).fillWidth();
        applyBox(*stack.node(), node);
        return Element(stack);
    }
    applyBox(*card, node);
    return Element(card);
}

/// SwiftUI Grid / LazyVGrid: fixed number of equal columns.
Element buildGrid(const json::Value& node) {
    const int columns = std::max(1, static_cast<int>(numberField(node, "columns", 2)));
    const float spacing = numberField(node, "spacing", 10);
    std::vector<Element> children = buildChildren(node);
    std::vector<Element> rows;
    for (size_t i = 0; i < children.size(); i += static_cast<size_t>(columns)) {
        auto row = HStack({});
        row.spacing(spacing).fillWidth();
        for (size_t j = i; j < children.size() && j < i + static_cast<size_t>(columns); ++j) {
            children[j].widget()->setMaxSize(kInfinity, std::nullopt);
            children[j].widget()->setFlex(1);
            row.add(children[j]);
        }
        rows.push_back(Element(row));
    }
    auto grid = VStack(rows);
    grid.spacing(spacing).fillWidth();
    applyBox(*grid.node(), node);
    return Element(grid);
}

/// NavigationSplitView's source list.
Element buildSidebar(const json::Value& node) {
    std::vector<SidebarItem> items;
    for (const auto& item : node["items"].array()) {
        if (item["header"].boolean()) {
            items.push_back(SidebarItem::header(stringField(item, "title")));
            continue;
        }
        SidebarItem entry(stringField(item, "id"), parseIcon(stringField(item, "icon")),
                          stringField(item, "title"));
        entry.subtitle = stringField(item, "subtitle");
        entry.badge = stringField(item, "badge");
        entry.enabled = !item["disabled"].boolean();
        items.push_back(std::move(entry));
    }
    Sidebar sidebar(std::move(items));
    if (const auto selection = stringField(node, "selection"); !selection.empty()) sidebar.selection(selection);
    const auto id = stringField(node, "id");
    if (!id.empty())
        sidebar.onSelect([id](const std::string& value) {
            sendEvent(id, "select", "\"" + escape(value) + "\"");
        });
    const bool useGlass = node["glass"].type() == json::Value::Type::Bool
                              ? node["glass"].boolean()
                              : (stringField(node, "background") == "glass" || node["background"].isNull());
    if (useGlass) {
        sidebar.node()->setBackgroundMaterial(Material::Sidebar);
    }
    applyBox(*sidebar.node(), node);
    return Element(sidebar);
}

/// TabView: a segmented picker plus the selected tab's content (the client owns the state).
Element buildTabs(const json::Value& node) {
    const auto& tabs = node["tabs"].array();
    std::vector<Segment> segments;
    for (const auto& tab : tabs) segments.emplace_back(stringField(tab, "title"));
    const int selected = std::clamp(static_cast<int>(numberField(node, "selected", 0)), 0,
                                    std::max(0, static_cast<int>(segments.size()) - 1));
    auto picker = std::make_shared<SegmentedControlView>(segments, selected);
    const auto id = stringField(node, "id");
    if (!id.empty())
        picker->setOnChange([id](int index) { sendEvent(id, "change", std::to_string(index)); });
    std::vector<Element> parts{Element(picker)};
    if (selected < static_cast<int>(tabs.size())) {
        if (Element content = build(tabs[selected]["content"])) parts.push_back(content);
    }
    auto stack = VStack(parts);
    stack.spacing(numberField(node, "spacing", 12)).fillWidth();
    applyBox(*stack.node(), node);
    return Element(stack);
}

/// Picker: segmented by default, or a macOS pop-up menu with `style: "menu"`.
Element buildPicker(const json::Value& node) {
    std::vector<std::string> labels;
    std::vector<std::string> values;
    for (const auto& option : node["options"].array()) {
        if (option.type() == json::Value::Type::String) {
            labels.push_back(option.string());
            values.push_back(option.string());
        } else {
            const std::string label = stringField(option, "label", stringField(option, "value"));
            labels.push_back(label);
            values.push_back(stringField(option, "value", label));
        }
    }
    int selected = static_cast<int>(numberField(node, "selected", 0));
    if (const auto value = stringField(node, "value"); !value.empty()) {
        const auto it = std::find(values.begin(), values.end(), value);
        if (it != values.end()) selected = static_cast<int>(std::distance(values.begin(), it));
    }
    selected = std::clamp(selected, 0, std::max(0, static_cast<int>(values.size()) - 1));
    const auto id = stringField(node, "id");
    if (lower(stringField(node, "style")) == "menu") {
        auto picker = std::make_shared<PickerView>(labels, selected);
        if (!id.empty())
            picker->setOnChange([id, values](int index) {
                if (index >= 0 && index < static_cast<int>(values.size()))
                    sendEvent(id, "change", "\"" + escape(values[static_cast<size_t>(index)]) + "\"");
            });
        applyBox(*picker, node);
        return Element(picker);
    }
    std::vector<Segment> segments;
    for (const auto& label : labels) segments.emplace_back(label);
    auto control = std::make_shared<SegmentedControlView>(segments, selected);
    if (!id.empty())
        control->setOnChange([id, values](int index) {
            if (index >= 0 && index < static_cast<int>(values.size()))
                sendEvent(id, "change", "\"" + escape(values[static_cast<size_t>(index)]) + "\"");
        });
    applyBox(*control, node);
    return Element(control);
}

Element build(const json::Value& node) {
    const std::string type = lower(stringField(node, "type"));
    if (type.empty() || type == "none") return {};

    if (type == "label" || type == "text") {
        auto label = Label(stringField(node, "text")).verbatim();
        label.font(parseFont(stringField(node, "font")));
        label.color(parseLabelColor(stringField(node, "color")));
        if (const auto weight = stringField(node, "weight"); !weight.empty()) label.weight(parseWeight(weight));
        if (const auto align = stringField(node, "align"); !align.empty()) {
            label.textAlign(align == "center" ? TextAlign::Center
                                              : align == "trailing" || align == "right" ? TextAlign::Trailing
                                                                                        : TextAlign::Leading);
        }
        if (node["lines"].type() == json::Value::Type::Number)
            label.lineLimit(static_cast<int>(numberField(node, "lines")));
        if (const auto iconName = stringField(node, "icon"); !iconName.empty()) {
            auto row = HStack({Element(std::make_shared<GlyphView>(
                                   parseIcon(iconName), numberField(node, "iconSize", 16),
                                   parseColor(stringField(node, "iconColor"), theme().colors.accent))),
                               Element(label)});
            row.spacing(numberField(node, "spacing", 6));
            applyBox(*row.node(), node);
            return Element(row);
        }
        applyBox(*label.node(), node);
        return Element(label);
    }

    if (type == "button") {
        const std::string id = stringField(node, "id");
        const std::string role = lower(stringField(node, "role"));
        auto button = Button(stringField(node, "text")).style(parseButtonStyle(role));
        auto icon = parseIcon(stringField(node, "icon"));
        if (icon == Icon::None) {
            if (role == "back") icon = Icon::ChevronLeft;
            else if (role == "forward") icon = Icon::ChevronRight;
        }
        if (icon != Icon::None) button.icon(icon);
        if (!id.empty()) {
            button.onClick([id] { sendEvent(id, "click"); });
        }
        applyBox(*button.node(), node);
        return Element(button);
    }

    if (type == "backbutton") {
        const std::string id = stringField(node, "id", "back");
        auto button = Button(stringField(node, "text")).style(ButtonStyle::Glass).icon(Icon::ChevronLeft);
        button.onClick([id] { sendEvent(id, "click"); });
        applyBox(*button.node(), node);
        return Element(button);
    }

    if (type == "forwardbutton") {
        const std::string id = stringField(node, "id", "forward");
        auto button = Button(stringField(node, "text")).style(ButtonStyle::Glass).icon(Icon::ChevronRight);
        button.onClick([id] { sendEvent(id, "click"); });
        applyBox(*button.node(), node);
        return Element(button);
    }

    if (type == "navbuttons" || type == "navigationbuttons") {
        const std::string backId = stringField(node, "backId", stringField(node, "back_id", "back"));
        const std::string fwdId = stringField(node, "forwardId", stringField(node, "forward_id", "forward"));
        auto backBtn = Button("").style(ButtonStyle::Glass).icon(Icon::ChevronLeft);
        backBtn.onClick([backId] { sendEvent(backId, "click"); });
        if (node["canGoBack"].type() == json::Value::Type::Bool && !node["canGoBack"].boolean())
            backBtn.disabled();

        auto fwdBtn = Button("").style(ButtonStyle::Glass).icon(Icon::ChevronRight);
        fwdBtn.onClick([fwdId] { sendEvent(fwdId, "click"); });
        if (node["canGoForward"].type() == json::Value::Type::Bool && !node["canGoForward"].boolean())
            fwdBtn.disabled();

        auto pair = HStack({Element(backBtn), Element(fwdBtn)});
        pair.spacing(numberField(node, "spacing", 6));
        applyBox(*pair.node(), node);
        return Element(pair);
    }

    if (type == "toggle" || type == "switch") {
        const std::string id = stringField(node, "id");
        if (lower(stringField(node, "style")) == "checkbox") {
            auto box = Checkbox(stringField(node, "label"), node["value"].boolean());
            if (!id.empty())
                box.onChange([id](bool on) { sendEvent(id, "change", on ? "true" : "false"); });
            applyBox(*box.node(), node);
            return Element(box);
        }
        auto toggle = Toggle(stringField(node, "label"), node["value"].boolean());
        if (!id.empty()) {
            toggle.onChange([id](bool on) { sendEvent(id, "change", on ? "true" : "false"); });
        }
        applyBox(*toggle.node(), node);
        return Element(toggle);
    }

    if (type == "stepper") {
        const std::string id = stringField(node, "id");
        const double value = numberField(node, "value", 0);
        const double step = numberField(node, "step", 1);
        const double minimum = numberField(node, "min", -1e9);
        const double maximum = numberField(node, "max", 1e9);
        auto emit = [id](double next) {
            if (!id.empty()) sendEvent(id, "change", number(next));
        };
        auto minus = Button("").icon(Icon::Minus).style(ButtonStyle::Borderless);
        minus.onClick([emit, value, step, minimum] { emit(std::max(minimum, value - step)); });
        auto plus = Button("").icon(Icon::Plus).style(ButtonStyle::Borderless);
        plus.onClick([emit, value, step, maximum] { emit(std::min(maximum, value + step)); });
        auto line = HStack({Element(Label(stringField(node, "label")).verbatim()), Spacer(), Element(minus),
                            Element(Label(number(value)).verbatim()), Element(plus)});
        line.spacing(8).fillWidth();
        applyBox(*line.node(), node);
        return Element(line);
    }

    if (type == "labeledcontent") {
        auto line = HStack({Element(Label(stringField(node, "label")).verbatim()), Spacer()});
        line.spacing(10).fillWidth();
        if (Element content = build(node["content"])) line.add(content);
        applyBox(*line.node(), node);
        return Element(line);
    }

    if (type == "disclosuregroup") {
        const std::string id = stringField(node, "id");
        const bool expanded = node["expanded"].boolean();
        auto header = HStack({Element(std::make_shared<GlyphView>(expanded ? Icon::ChevronDown : Icon::ChevronRight,
                                                                  12, theme().colors.secondaryLabel)),
                              Element(Label(stringField(node, "label", stringField(node, "title"))).verbatim())});
        header.spacing(8).fillWidth();
        auto toggle = std::make_shared<TapView>(Element(header), [id, expanded] {
            if (!id.empty()) sendEvent(id, "change", expanded ? "false" : "true");
        });
        std::vector<Element> parts{Element(toggle)};
        if (expanded) {
            for (auto& child : buildChildren(node)) parts.push_back(std::move(child));
        }
        auto stack = VStack(parts);
        stack.spacing(numberField(node, "spacing", 8)).fillWidth();
        applyBox(*stack.node(), node);
        return Element(stack);
    }

    if (type == "slider") {
        const std::string id = stringField(node, "id");
        auto slider = Slider(numberField(node, "value", 0.5f), numberField(node, "min", 0),
                             numberField(node, "max", 1));
        if (node["step"].type() == json::Value::Type::Number) slider.step(numberField(node, "step"));
        if (!id.empty()) {
            slider.onChange([id](float value) { sendEvent(id, "change", number(value)); });
        }
        applyBox(*slider.node(), node);
        return Element(slider);
    }

    if (type == "textfield" || type == "searchfield") {
        const std::string id = stringField(node, "id");
        auto field = type == "searchfield" ? SearchField(stringField(node, "placeholder"))
                                           : TextField(stringField(node, "placeholder"));
        field.text(stringField(node, "value"));
        if (node["secure"].boolean()) field.secure(true);
        if (!id.empty()) {
            field.onChange([id](const std::string& text) {
                sendEvent(id, "change", "\"" + escape(text) + "\"");
            });
            field.onSubmit([id](const std::string& text) {
                sendEvent(id, "submit", "\"" + escape(text) + "\"");
            });
        }
        applyBox(*field.node(), node);
        return Element(field);
    }

    if (type == "checkbox") {
        const std::string id = stringField(node, "id");
        auto box = Checkbox(stringField(node, "label"), node["value"].boolean());
        if (!id.empty())
            box.onChange([id](bool on) { sendEvent(id, "change", on ? "true" : "false"); });
        applyBox(*box.node(), node);
        return Element(box);
    }

    if (type == "progress" || type == "progressview") {
        std::optional<float> value;
        if (node["value"].type() == json::Value::Type::Number) value = numberField(node, "value");
        auto bar = std::make_shared<ProgressBarView>(value);
        if (lower(stringField(node, "style")) == "spinner" || lower(stringField(node, "style")) == "circular")
            bar->setStyle(ProgressStyle::Spinner);
        applyBox(*bar, node);
        return Element(bar);
    }

    if (type == "gauge") {
        auto bar = std::make_shared<ProgressBarView>(numberField(node, "value", 0));
        auto line = HStack({Element(Label(stringField(node, "label")).verbatim()), Element(bar)});
        line.spacing(12).fillWidth();
        applyBox(*line.node(), node);
        return Element(line);
    }

    if (type == "shape") {
        const std::string kind = lower(stringField(node, "shape", stringField(node, "kind", "rounded")));
        const Color fill = parseColor(stringField(node, "fill"), theme().colors.accent);
        const Color stroke = parseColor(stringField(node, "stroke"), Color::transparent());
        std::optional<Color> gradientEnd;
        const auto& gradient = node["gradient"].array();
        if (gradient.size() >= 2)
            gradientEnd = parseColor(gradient[1].str(), fill);
        auto shape = std::make_shared<ShapeView>(kind, fill, stroke, numberField(node, "strokeWidth", 1.5f),
                                                 gradientEnd);
        applyBox(*shape, node);
        return Element(shape);
    }

    if (type == "list") return buildList(node);
    if (type == "grid" || type == "lazyvgrid") return buildGrid(node);
    if (type == "tabs" || type == "tabview") return buildTabs(node);
    if (type == "sidebar") return buildSidebar(node);
    if (type == "picker") return buildPicker(node);

    if (type == "split" || type == "navigationsplitview") {
        Element sidebar = build(node["sidebar"]);
        Element detail = build(node["detail"]);
        if (!sidebar || !detail) {
            auto children = buildChildren(node);
            if (children.size() >= 2) {
                sidebar = std::move(children[0]);
                detail = std::move(children[1]);
            }
        }
        if (!sidebar || !detail) {
            auto stack = VStack(buildChildren(node));
            stack.spacing(numberField(node, "spacing", 8)).fillWidth();
            applyBox(*stack.node(), node);
            return Element(stack);
        }
        SplitView split(sidebar, detail);
        split.sidebarWidth(numberField(node, "sidebarWidth", 220))
            .sidebarLimits(numberField(node, "minSidebarWidth", 180),
                           numberField(node, "maxSidebarWidth", 360));
        applyBox(*split.node(), node);
        return Element(split);
    }

    if (type == "menu") {
        Menu menu(stringField(node, "label", "Menu"), buildMenuItems(node["items"]));
        if (const auto icon = parseIcon(stringField(node, "icon")); icon != Icon::None) menu.icon(icon);
        if (node["borderless"].boolean()) menu.borderless();
        applyBox(*menu.node(), node);
        return Element(menu);
    }

    if (type == "navigationlink") {
        auto line = HStack({});
        line.spacing(10).fillWidth();
        if (const auto icon = parseIcon(stringField(node, "icon")); icon != Icon::None)
            line.add(Element(std::make_shared<GlyphView>(icon, 16, theme().colors.accent)));
        line.add(Element(Label(stringField(node, "text", stringField(node, "title"))).verbatim()));
        line.add(Spacer());
        line.add(Element(std::make_shared<GlyphView>(Icon::ChevronRight, 12, theme().colors.tertiaryLabel)));
        const auto id = stringField(node, "id");
        Element content = Element(line);
        if (!id.empty()) {
            const auto value = stringField(node, "value", id);
            content = Element(std::make_shared<TapView>(content, [id, value] {
                sendEvent(id, "click", "\"" + escape(value) + "\"");
            }));
        }
        auto box = VStack({content});
        box.padding(8, 10).fillWidth();
        applyBox(*box.node(), node);
        return Element(box);
    }

    if (type == "navigationstack" || type == "navigation") {
        std::vector<Element> parts;
        const bool showBack = node["showBack"].boolean() || node["show_back"].boolean() || !node["backId"].isNull() || !node["back_id"].isNull();
        const auto title = stringField(node, "title");
        if (showBack || !title.empty()) {
            auto navHeader = HStack({});
            navHeader.spacing(12).fillWidth();
            if (showBack) {
                const std::string backId = stringField(node, "backId", stringField(node, "back_id", "back"));
                auto backBtn = Button("").style(ButtonStyle::Glass).icon(Icon::ChevronLeft);
                backBtn.onClick([backId] { sendEvent(backId, "click"); });
                navHeader.add(Element(backBtn));
            }
            if (!title.empty()) {
                navHeader.add(Element(Label(title).font(TextStyle::LargeTitle).verbatim()));
            }
            parts.push_back(Element(navHeader));
        }
        for (auto& child : buildChildren(node)) parts.push_back(std::move(child));
        auto stack = VStack(parts);
        stack.spacing(numberField(node, "spacing", 12)).fillWidth();
        applyBox(*stack.node(), node);
        return Element(stack);
    }

    if (type == "form" || type == "group") {
        auto stack = VStack(buildChildren(node));
        stack.spacing(numberField(node, "spacing", type == "form" ? 16 : 8)).fillWidth();
        applyBox(*stack.node(), node);
        return Element(stack);
    }

    if (type == "icon" || type == "image") {
        if (type == "image" && stringField(node, "path").empty() && !stringField(node, "systemName").empty()) {
            const float size = numberField(node, "size", 20);
            auto glyph = std::make_shared<GlyphView>(parseIcon(stringField(node, "systemName")), size,
                                                     parseColor(stringField(node, "color"),
                                                                theme().colors.secondaryLabel));
            applyBox(*glyph, node);
            return Element(glyph);
        }
        if (type == "image") {
            auto image = Image(stringField(node, "path"));
            applyBox(*image.node(), node);
            return Element(image);
        }
        const float size = numberField(node, "size", 20);
        auto glyph = std::make_shared<GlyphView>(parseIcon(stringField(node, "name")), size,
                                                 parseColor(stringField(node, "color"), theme().colors.secondaryLabel));
        applyBox(*glyph, node);
        return Element(glyph);
    }

    if (type == "spacer") {
        return Element(Spacer(numberField(node, "min", 0)));
    }

    if (type == "divider") {
        return Element(Divider());
    }

    if (type == "vstack" || type == "hstack" || type == "zstack" || type == "lazyvstack" ||
        type == "lazyhstack") {
        Element container;
        if (type == "vstack" || type == "lazyvstack") {
            VStack stack(buildChildren(node));
            stack.spacing(numberField(node, "spacing", 8)).align(parseAlignment(stringField(node, "align", "leading")));
            container = stack;
        } else if (type == "hstack" || type == "lazyhstack") {
            HStack stack(buildChildren(node));
            stack.spacing(numberField(node, "spacing", 8)).align(parseAlignment(stringField(node, "align", "center")));
            container = stack;
        } else {
            ZStack stack({});
            stack.align(parseAlignment(stringField(node, "align", "center")));
            for (auto& child : buildChildren(node)) stack.add(child);
            container = stack;
        }
        applyBox(*container.widget(), node);
        return container;
    }

    if (type == "scroll" || type == "scrollview") {
        const std::string axes = lower(stringField(node, "axes", "vertical"));
        auto children = buildChildren(node);
        Element content;
        if (axes == "horizontal") {
            HStack row(children);
            row.spacing(numberField(node, "spacing", 8));
            content = Element(row);
        } else {
            VStack column(children);
            column.spacing(numberField(node, "spacing", 8));
            content = Element(column);
        }
        ScrollView view(content);
        view.axes(axes == "horizontal" ? ScrollAxes::Horizontal
                                       : axes == "both" ? ScrollAxes::Both : ScrollAxes::Vertical);
        applyBox(*view.node(), node);
        return Element(view);
    }

    if (type == "card") {
        auto stack = VStack(buildChildren(node));
        stack.spacing(numberField(node, "spacing", 10));
        stack.padding(Insets(numberField(node, "inset", 14)))
            .cornerRadius(static_cast<float>(numberField(node, "radius", 16)));
        if (stringField(node, "material", "glass") == "none")
            stack.background(parseColor(stringField(node, "background"), theme().colors.controlBackground));
        else
            stack.background(Material::Glass);
        applyBox(*stack.node(), node);
        return Element(stack);
    }

    if (type == "section") {
        return buildSection(node);
    }

    sendRaw("{\"type\":\"warning\",\"message\":\"unknown node type: " + escape(type) + "\"}");
    return {};
}

}  // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    App app("pulsar-ui", "os.pulsar.PulsarUI");
    auto& window = app.createWindow({.title = "PulsarUI",
                                     .width = 820,
                                     .height = 560,
                                     .minWidth = 320,
                                     .minHeight = 200,
                                     .initiallyHidden = true});

    window.onClosed([] {
        sendRaw("{\"type\":\"closed\"}");
    });
    sendRaw("{\"type\":\"ready\",\"protocol\":1,\"runtime\":\"pulsar-ui\"}");

    std::thread reader([&app, &window] {
        std::string line;
        while (std::getline(std::cin, line)) {
            if (line.empty()) continue;
            json::Value message = json::Value::parse(line);
            app.post([&app, &window, message = std::move(message)]() mutable {
                const std::string type = lower(message["type"].str());
                if (type == "quit" || type == "close") {
                    window.close();
                    return;
                }
                if (type == "appearance") {
                    const std::string mode = lower(message["value"].str("system"));
                    app.setAppearanceMode(mode == "dark" ? AppearanceMode::Dark
                                                         : mode == "light" ? AppearanceMode::Light
                                                                           : AppearanceMode::System);
                    return;
                }
                if (type != "render") return;

                const auto& options = message["window"];
                if (const auto title = options["title"].str(); !title.empty()) window.setTitle(title);
                const float width = static_cast<float>(options["width"].number(0));
                const float height = static_cast<float>(options["height"].number(0));
                if (width > 0 && height > 0) window.setSize({width, height});

                if (Element toolbar = build(message["toolbar"])) window.setToolbar(toolbar);
                if (Element body = build(message["body"])) window.setContent(body);
                window.show();
            });
        }
        app.post([&app] { app.quit(); });
    });

    const int code = app.run();
    if (reader.joinable()) reader.join();
    return code;
}
