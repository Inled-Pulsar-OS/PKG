#include "uikit/widgets/form.hpp"

#include "uikit/app.hpp"
#include "uikit/painter.hpp"

namespace uikit {

FormCardView::FormCardView() : StackView(Axis::Vertical) {
    setSpacing(0);
    setMaxSize(kInfinity, std::nullopt);
}

void FormCardView::draw(Painter& p) {
    const Theme& t = theme();
    const Rect r = frame();
    const float radius = 12;
    // macOS 27 grouped cards: crisp white panes on the grouped grey page (dark: raised #2C2C2E),
    // with a soft shadow and a nearly invisible hairline edge instead of a grey outline.
    if (!t.isDark()) p.drawShadow(r, radius, Color::black(0.045f), 7.0f, {0, 2});
    p.fillRoundedRect(r, radius, t.colors.cardBackground, t.isDark() ? Color::white(0.06f) : Color::black(0.05f), 0.5f);
    const auto& rows = children();
    const float px = 1.0f / p.scale();
    for (size_t i = 0; i + 1 < rows.size(); ++i) {
        Rect a = rows[i]->frame();
        p.fillRect({a.x + 16, p.snap(a.bottom() - px * 0.5f), a.width - 32, px},
                   t.isDark() ? Color::white(0.08f) : Color::black(0.06f));
    }
    paintChildren(p);
}

FormRow::FormRow(std::string title, const Element& control, std::string subtitle)
    : WidgetHandle(std::make_shared<StackView>(Axis::Horizontal)) {
    m_node->setAlignment(Alignment::Leading);
    m_node->setSpacing(12);
    m_node->setPadding(Insets(10, 16));
    m_node->setMinSize(std::nullopt, 40);
    if (subtitle.empty()) {
        m_node->addChild(Label(std::move(title)).node());
    } else {
        m_node->addChild(VStack({Label(std::move(title)),
                                 Label(std::move(subtitle)).font(TextStyle::Subheadline).secondary()})
                             .spacing(1)
                             .node());
    }
    m_node->addChild(Spacer().node());
    if (control.widget()) m_node->addChild(control.widget());
}

FormRow::FormRow(const Element& content) : WidgetHandle(std::make_shared<StackView>(Axis::Horizontal)) {
    m_node->setPadding(Insets(10, 16));
    m_node->setMinSize(std::nullopt, 40);
    m_node->setAlignment(Alignment::Leading);
    if (content.widget()) {
        content.widget()->setMaxSize(kInfinity, std::nullopt);
        m_node->addChild(content.widget());
    }
}

FormSection::FormSection(std::string title, std::initializer_list<FormRow> rows, std::string footer)
    : WidgetHandle(std::make_shared<StackView>(Axis::Vertical)) {
    m_node->setSpacing(8);
    if (!title.empty()) m_node->addChild(Label(std::move(title)).font(TextStyle::Headline).padding(Insets(0, 4)).node());
    auto card = std::make_shared<FormCardView>();
    for (const auto& r : rows) card->addChild(r.node());
    m_node->addChild(card);
    if (!footer.empty()) {
        m_node->addChild(Label(std::move(footer)).font(TextStyle::Subheadline).secondary().padding(Insets(0, 4)).node());
    }
}

Form::Form(std::initializer_list<Element> sections) : ContainerHandle(std::make_shared<StackView>(Axis::Vertical)) {
    m_node->setSpacing(22);
    m_node->setMaxSize(kInfinity, std::nullopt);
    addAll(sections);
}

}  // namespace uikit
