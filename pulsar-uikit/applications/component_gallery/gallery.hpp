// UIKit Gallery: one page per component, each with a live demo, state variants, a plain-language "when to use" note
// and a C++ snippet. The snippets live in snippets/<id>.cpp; the build embeds them (so what the Code panel shows is
// the file) and also compiles each one as a standalone program (target `gallery_snippets`, ctest `gallery_snippets`).
#pragma once

#include <uikit/uikit.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gallery {

enum class Category : int {
    Controls,
    Text,
    Selection,
    Navigation,
    Layout,
    Menus,
    Dialogs,
    Icons,
    Theme,
    Typography,
    Animation,
    Glass,
    Drawing,
    Media,
    Interaction,
    Services,
    Count,
};

/// One snippet from snippets/<id>.cpp. `code` is the complete program (snippet + the main() the build appends).
struct Snippet {
    const char* id;
    const char* code;
    uikit::Element (*demo)();
    uikit::Element (*demoWindow)(uikit::Window&);
};
const std::vector<Snippet>& snippets();  // generated at configure time
const Snippet* findSnippet(std::string_view id);

enum class AutoOpen : unsigned char { None, Menu, Popover, Focus };

struct Page {
    std::string id;
    Category category = Category::Controls;
    std::string title;
    uikit::Icon icon = uikit::Icon::None;
    std::string summary;                     ///< when to use it, in plain language
    std::function<uikit::Element()> variants;  ///< states and options; empty when the demo already shows them
    AutoOpen autoOpen = AutoOpen::None;      ///< what the screenshot mode does first: open a menu or popover, focus a field
    std::string header;                      ///< the header to include, e.g. "uikit/widgets/button.hpp"
};

/// All pages, in sidebar order. Strings are translated, so build it after the App exists.
std::vector<Page> buildPages();
/// Ids and categories only; needs neither an App nor a display (--list-pages, --check).
std::vector<std::pair<std::string, Category>> pageIndex();

std::string categoryTitle(Category c);
uikit::Icon categoryIcon(Category c);
uikit::Color categoryColor(Category c);

// Variant builders (variants.cpp).
uikit::Element variantsButton();
uikit::Element variantsSlider();
uikit::Element variantsProgress();
uikit::Element variantsLabel();
uikit::Element variantsTextField();
uikit::Element variantsToggle();
uikit::Element variantsCheckbox();
uikit::Element variantsSegmented();
uikit::Element variantsPicker();
uikit::Element variantsNavPill();
uikit::Element variantsMenu();
uikit::Element variantsIcons();
uikit::Element variantsThemeColors();
uikit::Element variantsTypeScale();
uikit::Element variantsMaterials();
uikit::Element variantsCursors();
uikit::Element variantsScrollView();
uikit::Element variantsStacks();
uikit::Element variantsImage();
uikit::Element variantsFonts();

}  // namespace gallery
