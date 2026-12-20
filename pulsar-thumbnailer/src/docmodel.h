// Minimal document model + first-page renderer (cairo/pango) shared by the built-in office readers.
#pragma once
#include "common.h"
#include <memory>

namespace pt {

struct Run {
    std::string text;
    bool bold = false, italic = false, underline = false, strike = false;
    double size = 0;          // pt; 0 = default
    int color = -1;           // 0xRRGGBB, -1 = default
    int bg = -1;              // highlight
    int vert = 0;             // +1 superscript, -1 subscript
    std::string font;         // family list, empty = default
    bool caps = false;
};
struct InlineImage { std::shared_ptr<Surf> img; double w = 0, h = 0; };   // size in pt (0 = natural)

struct Para {
    std::vector<Run> runs;
    std::vector<InlineImage> images;
    int align = 0;                    // 0 left, 1 center, 2 right, 3 justify
    double left = 0, right = 0, first = 0;
    double before = 0, after = 0;
    double lineMult = 1.0;
    double lineExact = 0;             // >0: fixed line height in pt
    std::string bullet;               // drawn in the hanging area
    double bulletX = 0;               // offset of bullet from left margin
    double markSize = 11;             // size for empty paragraphs
    int shade = -1;
    bool borderBottom = false;
    bool pageBreakBefore = false, pageBreakAfter = false;
    bool empty() const { for (auto& r : runs) if (!r.text.empty()) return false; return images.empty(); }
};
struct Cell {
    std::vector<Para> paras;
    int span = 1;
    int shade = -1;
};
struct Table {
    std::vector<std::vector<Cell>> rows;
    std::vector<double> colw;   // grid column widths, pt (may be empty)
    bool borders = true;
    int headerShade = -1;       // first row shading
    bool headerBold = false;
};
struct Block {
    bool isTable = false;
    Para para;
    std::shared_ptr<Table> table;
};
struct Doc {
    double pw = 595.3, ph = 841.9;
    double ml = 72, mr = 72, mt = 72, mb = 72;
    std::string font = "Liberation Sans";
    double fontSize = 11;
    std::vector<Block> blocks;
    std::string badge;        // extension badge when the body is empty
    int badgeColor = 0x2B579A;
    int paper = 0xFFFFFF;
    bool hasContent() const;
    void add(Para p) { Block b; b.para = std::move(p); blocks.push_back(std::move(b)); }
};

Surf renderDoc(const Doc& d, int maxdim);

// page-less helpers shared with covers
void drawBadge(cairo_t* cr, double x, double y, double h, const std::string& text, int color, bool alignRight);

// Absolute-positioned slide model (pptx/odp fallback)
struct SlideBox { double x = 0, y = 0, w = 0, h = 0; std::vector<Para> paras; std::shared_ptr<Surf> img; int fill = -1; };
Surf renderSlide(double w, double h, int bg, const std::vector<SlideBox>& boxes, int maxdim, const std::string& font);

}  // namespace pt
