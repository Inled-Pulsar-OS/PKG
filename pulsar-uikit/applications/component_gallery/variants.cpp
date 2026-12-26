// State and option variants shown under each live demo (normal, selected, disabled, error, sizes, styles...).
// These are gallery-only code: the snippets show the minimal use, this shows what else the component can do.
#include <array>
#include <cmath>

#include "gallery.hpp"
#include "ui.hpp"

using namespace uikit;

namespace gallery {

namespace {

constexpr struct {
    const char* name;
    Icon icon;
} kIcons[] = {
#include "icon_names.inc"
};

VStack column(std::vector<Element> rows, float spacing = 12) { return VStack(std::move(rows)).spacing(spacing); }

// A text field with a red ring and a message: how to show a validation error with the pieces uikit has.
Element withError(TextField field, const std::string& message) {
    auto ring = Canvas([](Painter& p, const Rect& r) { p.strokeRoundedRect(r, 9, theme().colors.red, 2); });
    return VStack({ZStack({ring, field.padding(2)}).width(240).height(32),
                   Label(message).font(TextStyle::Caption).color(LabelColor::Destructive)})
        .spacing(3);
}

std::shared_ptr<ImageData> gradientImage() {
    std::vector<std::uint8_t> px(96 * 64 * 4);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 96; ++x) {
            auto* q = &px[static_cast<size_t>(y * 96 + x) * 4];
            q[0] = static_cast<std::uint8_t>(x * 2 + 40);
            q[1] = static_cast<std::uint8_t>(y * 3 + 30);
            q[2] = static_cast<std::uint8_t>(220 - x);
            q[3] = 255;
            if (x > 38 && x < 58 && y > 22 && y < 42) q[0] = q[1] = q[2] = 255;
        }
    return ImageData::fromPixels(96, 64, px);
}

}  // namespace

Element variantsButton() {
    return column({
        row("Styles", HStack({Button("Default"), Button("Prominent").style(ButtonStyle::Prominent),
                                     Button("Destructive").style(ButtonStyle::Destructive),
                                     Button("Borderless").style(ButtonStyle::Borderless),
                                     Button("Glass").style(ButtonStyle::Glass)})
                                 .spacing(8)),
        row("Sizes", HStack({Button("Small").controlSize(ControlSize::Small), Button("Regular"),
                                    Button("Large").controlSize(ControlSize::Large)})
                                .spacing(8)),
        row("With an icon", HStack({Button(Icon::Plus, "New"), Button(Icon::Share).tooltip("Share"),
                                           Button(Icon::Trash, "Delete").style(ButtonStyle::Destructive)})
                                       .spacing(8)),
        row("Disabled", HStack({Button("Default").disabled(),
                                       Button("Prominent").style(ButtonStyle::Prominent).disabled(),
                                       Button("Borderless").style(ButtonStyle::Borderless).disabled()})
                                   .spacing(8)),
        row("Without jelly", Button("Always flat").jelly(false)),
    });
}

Element variantsSlider() {
    return column({row("Range 0 to 10, step 1", Slider(3, 0, 10).step(1).width(260)),
                   row("Disabled", Slider(0.6f).width(260).disabled()),
                   row("Fills the width", Slider(0.25f))});
}

Element variantsProgress() {
    return column({row("0 %", ProgressBar(0.0f)), row("40 %", ProgressBar(0.4f)),
                   row("100 %", ProgressBar(1.0f)),
                   row("Indeterminate", HStack({ProgressBar().width(240), ProgressSpinner()}).spacing(16)),
                   Label("The indeterminate bar and the spinner animate for as long as they are on screen; show them only while work is running.")
                       .tertiary()
                       .font(TextStyle::Footnote)
                       .lineLimit(2)});
}

Element variantsLabel() {
    return column({row("Colours", HStack({Label("Primary"), Label("Secondary").secondary(),
                                                 Label("Tertiary").tertiary(), Label("Accent").color(LabelColor::Accent),
                                                 Label("Destructive").color(LabelColor::Destructive)})
                                             .spacing(14)),
                   row("Weights", HStack({Label("Light").weight(FontWeight::Light), Label("Regular"),
                                                 Label("Medium").weight(FontWeight::Medium),
                                                 Label("Semibold").weight(FontWeight::Semibold),
                                                 Label("Bold").weight(FontWeight::Bold)})
                                             .spacing(14)),
                   row("Alignment", VStack({Label("Leading").textAlign(TextAlign::Leading).width(260),
                                                   Label("Center").textAlign(TextAlign::Center).width(260),
                                                   Label("Trailing").textAlign(TextAlign::Trailing).width(260)})),
                   row("Line limit",
                              Label("This long text is limited to two lines, and anything beyond them is cut off, which keeps list rows the same height.")
                                  .lineLimit(2)
                                  .width(320))});
}

Element variantsTextField() {
    return column({row("Rounded", TextField("Name").width(240)),
                   row("With text", TextField("Name").text("Ada Lovelace").width(240)),
                   row("Search", SearchField("Search").width(240)),
                   row("Plain", TextField("Inline title").style(TextFieldStyle::Plain).width(240)),
                   row("Secure", TextField("Password").secure().text("hunter2").width(240)),
                   row("Disabled", TextField("Disabled").text("Read only").disabled().width(240)),
                   row("Error", withError(TextField("Email").text("ada@"), uiText("Enter a valid email address")))});
}

Element variantsToggle() {
    return column({row("Off and on", HStack({Toggle(), Toggle("", true)}).spacing(14)),
                   row("With a label", Toggle("Wi-Fi", true)),
                   row("Disabled", HStack({Toggle().disabled(), Toggle("", true).disabled()}).spacing(14))});
}

Element variantsCheckbox() {
    return column({row("Unchecked and checked", HStack({Checkbox("Unchecked"), Checkbox("Checked", true)}).spacing(16)),
                   row("Disabled", HStack({Checkbox("Unchecked").disabled(), Checkbox("Checked", true).disabled()})
                                              .spacing(16))});
}

Element variantsSegmented() {
    return column({row("Two segments", SegmentedControl({"List", "Grid"})),
                   row("Icons", SegmentedControl({Segment(Icon::List), Segment(Icon::Grid), Segment(Icon::Columns)})),
                   row("Icon and text", SegmentedControl({Segment(Icon::Sun), Segment("Light")}, 0)),
                   row("Four, second selected", SegmentedControl({"Day", "Week", "Month", "Year"}, 1)),
                   row("Disabled", SegmentedControl({"Day", "Week"}).disabled())});
}

Element variantsPicker() {
    return column({row("Normal", Picker({"Small", "Medium", "Large"}, 1)),
                   row("Disabled", Picker({"Small", "Medium", "Large"}, 0).disabled()),
                   row("Many options", Picker({"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
                                                      "Sunday"},
                                                     2))});
}

Element variantsNavPill() {
    return column({row("Both directions", NavPill()), row("Back disabled", [] {
                       auto n = NavPill();
                       n.setBackEnabled(false);
                       return n;
                   }()),
                   row("Back only", NavPill(false)),
                   row("Forward disabled", [] {
                       auto n = NavPill();
                       n.setForwardEnabled(false);
                       return n;
                   }())});
}

Element variantsMenu() {
    return column({row("Icon only", Menu("", {MenuItem("Rename"), MenuItem("Duplicate")})
                                               .icon(Icon::Ellipsis)
                                               .chevron(false)
                                               .borderless()),
                   row("Disabled", Menu("Actions", {MenuItem("Rename")}).disabled()),
                   row("Rich items",
                              Menu("Edit", {MenuItem("Undo").withShortcut("Ctrl+Z"), MenuItem("Redo").withShortcut("Ctrl+Shift+Z").disabled(),
                                            MenuItem::separator(), MenuItem("Bold").setChecked(),
                                            MenuItem("Colour").withDot(theme().colors.orange),
                                            MenuItem("More").withSubmenu({MenuItem("One"), MenuItem("Two")}),
                                            MenuItem("Delete").asDestructive().withIcon(Icon::Trash)}))});
}

Element variantsIcons() {
    std::vector<Element> cells;
    for (const auto& ic : kIcons) {
        auto cell = Canvas([icon = ic.icon, name = std::string(ic.name)](Painter& p, const Rect& r) {
                        const Theme& t = theme();
                        p.drawIcon(icon, {r.center().x - 12, r.y + 6, 24, 24}, t.colors.label);
                        p.drawText(p.elidedText(name, t.font(TextStyle::Caption), r.width - 4),
                                   {r.x, r.y + 34, r.width, 16}, t.font(TextStyle::Caption), t.colors.secondaryLabel,
                                   TextAlign::Center);
                    })
                        .frame(88, 56);
        cell.tooltip(ic.name);
        cells.push_back(cell);
    }
    // Rows of nine, because a stack does not wrap.
    std::vector<Element> rows;
    constexpr size_t kPerRow = 8;
    for (size_t i = 0; i < cells.size(); i += kPerRow)
        rows.push_back(HStack(std::vector<Element>(cells.begin() + static_cast<long>(i),
                                                   cells.begin() + static_cast<long>(std::min(cells.size(), i + kPerRow))))
                           .spacing(0));
    return column({Label("Every built-in icon (" + std::to_string(cells.size()) + "). The name is the Icon enumerator.")
                       .verbatim()
                       .secondary(),
                   VStack(rows).spacing(2),
                   row("Outline and filled",
                              Canvas([](Painter& p, const Rect& r) {
                                  const Theme& t = theme();
                                  const Icon sample[] = {Icon::GearFill, Icon::HeartFill, Icon::SunFill, Icon::Star};
                                  for (int i = 0; i < 4; ++i) {
                                      p.drawIcon(sample[i], {r.x + 4 + 44.0f * static_cast<float>(i), r.y + 4, 28, 28},
                                                 t.colors.accent, IconStyle::Filled);
                                      p.drawIcon(sample[i], {r.x + 4 + 44.0f * static_cast<float>(i), r.y + 40, 28, 28},
                                                 t.colors.label, IconStyle::Outline);
                                  }
                              }).frame(190, 72))});
}

Element variantsThemeColors() {
    auto swatch = [](const std::string& name, std::function<Color()> color) {
        return Canvas([name, color](Painter& p, const Rect& r) {
                   const Theme& t = theme();
                   p.fillRoundedRect({r.x, r.y, r.width, 30}, 8, color(), t.colors.separator, 0.5f);
                   p.drawText(name, {r.x, r.y + 33, r.width, 14}, t.font(TextStyle::Caption), t.colors.secondaryLabel,
                              TextAlign::Center);
               })
            .frame(84, 52);
    };
    auto strip = [&](std::vector<std::pair<std::string, std::function<Color()>>> items) {
        std::vector<Element> e;
        for (auto& [n, c] : items) e.push_back(swatch(n, c));
        return HStack(e).spacing(6);
    };
    auto T = [] { return theme().colors; };
    return column(
        {Label("Palette").font(TextStyle::Headline),
         strip({{"red", [=] { return T().red; }}, {"orange", [=] { return T().orange; }}, {"yellow", [=] { return T().yellow; }},
                {"green", [=] { return T().green; }}, {"mint", [=] { return T().mint; }}, {"teal", [=] { return T().teal; }},
                {"cyan", [=] { return T().cyan; }}}),
         strip({{"blue", [=] { return T().blue; }}, {"indigo", [=] { return T().indigo; }}, {"purple", [=] { return T().purple; }},
                {"pink", [=] { return T().pink; }}, {"brown", [=] { return T().brown; }}, {"gray", [=] { return T().gray; }},
                {"accent", [=] { return T().accent; }}}),
         Label("Surfaces").font(TextStyle::Headline),
         strip({{"window", [=] { return T().windowBackground; }}, {"content", [=] { return T().contentBackground; }},
                {"grouped", [=] { return T().groupedBackground; }}, {"card", [=] { return T().cardBackground; }},
                {"control", [=] { return T().control; }}, {"fill", [=] { return T().fill; }},
                {"separator", [=] { return T().separator; }}}),
         Label("Text").font(TextStyle::Headline),
         strip({{"label", [=] { return T().label; }}, {"secondary", [=] { return T().secondaryLabel; }},
                {"tertiary", [=] { return T().tertiaryLabel; }}, {"destructive", [=] { return T().destructive; }},
                {"selection", [=] { return T().selection; }}, {"focusRing", [=] { return T().focusRing; }}})});
}

Element variantsTypeScale() {
    struct Style {
        TextStyle style;
        const char* name;
    };
    const Style styles[] = {{TextStyle::LargeTitle, "LargeTitle"}, {TextStyle::Title1, "Title1"},
                            {TextStyle::Title2, "Title2"},         {TextStyle::Title3, "Title3"},
                            {TextStyle::Headline, "Headline"},     {TextStyle::Body, "Body"},
                            {TextStyle::Callout, "Callout"},       {TextStyle::Subheadline, "Subheadline"},
                            {TextStyle::Footnote, "Footnote"},     {TextStyle::Caption, "Caption"}};
    std::vector<Element> rows;
    for (const Style& s : styles) {
        const Font f = theme().font(s.style);
        rows.push_back(HStack({Label(s.name).verbatim().font(s.style).width(220),
                               Label(std::to_string(static_cast<int>(f.size)) + " pt / " +
                                     std::to_string(static_cast<int>(f.lineHeight)) + " pt, weight " +
                                     std::to_string(static_cast<int>(f.weight)))
                                   .verbatim()
                                   .tertiary()
                                   .font(TextStyle::Footnote)})
                           .spacing(12));
    }
    return column(rows, 6);
}

Element variantsMaterials() {
    auto backdrop = Canvas([](Painter& p, const Rect& r) {
        paintBackdrop(p, r);
        const Theme& t = theme();
        struct M {
            Material m;
            const char* name;
        };
        const M ms[] = {{Material::Sidebar, "Sidebar"}, {Material::Titlebar, "Titlebar"}, {Material::Popover, "Popover"},
                        {Material::Menu, "Menu"},       {Material::Glass, "Glass"},       {Material::GlassClear, "GlassClear"},
                        {Material::Knob, "Knob"}};
        const float w = (r.width - 16) / 4;
        for (int i = 0; i < 7; ++i) {
            const int col = i % 4, line = i / 4;
            const Rect cell{r.x + 8 + w * static_cast<float>(col), r.y + 12 + 100.0f * static_cast<float>(line), w - 12, 84};
            p.drawShadow(cell, 18, t.colors.shadow, 14, {0, 4});
            p.drawMaterial(cell, 18, ms[i].m);
            p.drawText(ms[i].name, cell, t.font(TextStyle::Headline), t.colors.label, TextAlign::Center);
        }
    });
    return Element(backdrop.height(224).fillWidth());
}

Element variantsCursors() {
    struct C {
        CursorShape shape;
        const char* name;
    };
    const C cursors[] = {{CursorShape::Arrow, "Arrow"},
                         {CursorShape::IBeam, "IBeam"},
                         {CursorShape::PointingHand, "PointingHand"},
                         {CursorShape::ResizeHorizontal, "ResizeHorizontal"},
                         {CursorShape::ResizeVertical, "ResizeVertical"},
                         {CursorShape::NotAllowed, "NotAllowed"},
                         {CursorShape::Crosshair, "Crosshair"},
                         {CursorShape::Move, "Move"},
                         {CursorShape::ResizeNWSE, "ResizeNWSE"},
                         {CursorShape::ResizeNESW, "ResizeNESW"}};
    std::vector<Element> tiles;
    for (const C& c : cursors) {
        auto tile = Label(c.name).verbatim().font(TextStyle::Footnote).textAlign(TextAlign::Center).padding(14, 6);
        tile->setCursor(c.shape);
        tile.background(theme().colors.fill).cornerRadius(10).width(132);
        tiles.push_back(tile);
    }
    std::vector<Element> rows;
    for (size_t i = 0; i < tiles.size(); i += 5)
        rows.push_back(HStack(std::vector<Element>(tiles.begin() + static_cast<long>(i), tiles.begin() + static_cast<long>(i + 5)))
                           .spacing(8));
    return column({Label("Move the pointer over each tile.").secondary(), VStack(rows).spacing(8)});
}

Element variantsScrollView() {
    auto rows = [] {
        return Canvas([](Painter& p, const Rect& r) {
                   const Theme& t = theme();
                   p.fillRect(r, t.colors.contentBackground);
                   for (int i = 0; i < 20; ++i) {
                       Rect row{r.x, r.y + static_cast<float>(i) * 34, r.width, 34};
                       if (i % 2 == 0) p.fillRect(row, t.colors.secondaryFill);
                       p.drawIcon(Icon::Document, {row.x + 12, row.y + 9, 16, 16}, t.colors.accent);
                       p.drawText("Document " + std::to_string(i + 1), {row.x + 40, row.y, row.width - 52, row.height},
                                  t.font(TextStyle::Body), t.colors.label);
                   }
               })
            .height(680)
            .fillWidth();
    };
    auto soft = ScrollView(rows()).scrollEdge(ScrollEdgeStyle::Soft, 38).height(170).fillWidth();
    auto hard = ScrollView(rows()).scrollEdge(ScrollEdgeStyle::Hard, 38).height(170).fillWidth();
    soft->scrollTo({0, 68}, false);
    hard->scrollTo({0, 68}, false);
    return HStack({caption("ScrollEdgeStyle::Soft", VStack({soft}).fillWidth()),
                   caption("ScrollEdgeStyle::Hard", VStack({hard}).fillWidth())})
        .spacing(16);
}

Element variantsStacks() {
    auto box = [](const char* text, float h = 28) {
        return Label(text).verbatim().font(TextStyle::Caption).textAlign(TextAlign::Center).padding(4, 10)
            .background(theme().colors.fill).cornerRadius(6).height(h);
    };
    auto demo = [&](const char* name, Alignment a, float spacing) {
        return caption(name, VStack({box("short"), box("a longer item"), box("mid")}).align(a).spacing(spacing).width(140));
    };
    return column({HStack({demo("Leading, 4", Alignment::Leading, 4), demo("Center, 8", Alignment::Center, 8),
                           demo("Trailing, 16", Alignment::Trailing, 16)})
                       .spacing(24),
                   row("HStack + Spacer", HStack({box("left"), Spacer(), box("right")}).width(320)),
                   row("ZStack", ZStack({box("back", 60).width(120), box("front", 24)}).align(Alignment::BottomTrailing)
                                            .width(140).height(64))});
}

Element variantsImage() {
    auto data = gradientImage();
    auto one = [&](const char* name, ContentMode m) {
        return caption(name, Image(data).contentMode(m).frame(130, 60).cornerRadius(10).background(theme().colors.fill));
    };
    return HStack({one("Fit", ContentMode::Fit), one("Fill", ContentMode::Fill), one("Stretch", ContentMode::Stretch)})
        .spacing(18);
}

Element variantsFonts() {
    Font mono = theme().font(TextStyle::Body);
    if (auto f = systemFontFamily("monospace")) mono = mono.withFamily(*f);
    const Font body = theme().font(TextStyle::Title3);
    return column({row("Weights", VStack({Label("Thin 200").verbatim().font(body.withWeight(FontWeight::Thin)),
                                                 Label("Light 300").verbatim().font(body.withWeight(FontWeight::Light)),
                                                 Label("Regular 400").verbatim().font(body), Label("Medium 500").verbatim().font(body.withWeight(FontWeight::Medium)),
                                                 Label("Semibold 600").verbatim().font(body.withWeight(FontWeight::Semibold)),
                                                 Label("Bold 700").verbatim().font(body.withWeight(FontWeight::Bold))})
                                                .spacing(2)),
                   row("Italic", Label("Synthesised italic").verbatim().font(body.withItalic())),
                   row("Monospace", Label("fn main() { 0123456789 }").verbatim().font(mono)),
                   row("Other scripts", VStack({Label("Ελληνικά · Русский · Türkçe · Tiếng Việt").verbatim().font(body)})
                                                   .spacing(2))});
}

}  // namespace gallery
