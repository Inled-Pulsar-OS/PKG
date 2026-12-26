// Small building blocks shared by the gallery shell and the variant builders.
#pragma once

#include "gallery.hpp"

namespace gallery {

/// A rounded "card" that paints itself from the live theme, so it follows light/dark and accent changes.
class CardView : public uikit::StackView {
public:
    CardView() : StackView(uikit::Axis::Vertical) {}
    void draw(uikit::Painter& p) override;
};

/// Card holding `children` stacked vertically.
uikit::Element card(const std::vector<uikit::Element>& children, float padding = 20, float spacing = 14);
/// Section heading above a card.
uikit::Element title(const std::string& text);
/// "Label ........ control" row used by the variants card.
uikit::Element row(const std::string& label, const uikit::Element& content);
/// Row of small captions + elements: a caption under each element.
uikit::Element caption(const std::string& caption, const uikit::Element& content);
/// Syntax highlighted, monospaced, read-only code with a Copy button above it.
uikit::Element codePanel(const std::string& code);
/// A pill-shaped tag.
uikit::Element chip(const std::string& text);

/// Colourful backdrop for glass demos (materials need something to blur and refract).
void paintBackdrop(uikit::Painter& p, const uikit::Rect& r);

}  // namespace gallery
