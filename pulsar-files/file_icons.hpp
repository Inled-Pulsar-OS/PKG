#pragma once

// Files-style document and folder artwork, drawn with Painter primitives at any size.

#include <uikit/uikit.hpp>

#include <cstdint>
#include <vector>

#include "file_model.hpp"

namespace finder {

/// What the thumbnail loader found out about a file's contents.
struct Preview {
    std::shared_ptr<uikit::ImageData> image;  ///< picture thumbnail
    std::vector<std::uint8_t> lines;         ///< text files: length of the first lines (characters, capped)
    bool failed = false;
};

struct IconStyle {
    const Preview* preview = nullptr;
    uikit::Icon folderGlyph = uikit::Icon::None;  ///< embossed on special folders (Downloads, Music...)
    std::shared_ptr<uikit::ImageData> appIcon;   ///< Applications folder: the application's own icon, drawn as is
    bool dimmed = false;                         ///< cut items
    uikit::Color tagColor = uikit::Color::transparent();
};

/// Draws the icon for `e` centred in the square `r`.
void drawFileIcon(uikit::Painter& p, const uikit::Rect& r, const FileEntry& e, const IconStyle& style = {});
void drawFolderIcon(uikit::Painter& p, const uikit::Rect& r, uikit::Icon glyph = uikit::Icon::None, float opacity = 1, uikit::Color tagColor = uikit::Color::transparent());
/// Glyph embossed on the folder icons of well-known places.
uikit::Icon folderGlyphFor(const std::string& path);
/// Sidebar / path bar symbol for a location.
uikit::Icon placeIcon(const std::string& path);

}  // namespace finder
