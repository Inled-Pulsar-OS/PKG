#include "docmodel.h"
#include <algorithm>
#include <cmath>
#include <pango/pangocairo.h>

namespace pt {

namespace {
struct Ctx {
    cairo_t* cr;
    const Doc& doc;
    double limitY;
    bool full = false;
};

void setRgb(cairo_t* cr, int c, double a = 1) {
    cairo_set_source_rgba(cr, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0, a);
}

std::string upperAscii(std::string s) { for (auto& c : s) if (c >= 'a' && c <= 'z') c -= 32; return s; }

PangoLayout* makeLayout(cairo_t* cr, const Para& p, const Doc& doc, double width) {
    PangoLayout* l = pango_cairo_create_layout(cr);
    PangoContext* pc = pango_layout_get_context(l);
    pango_cairo_context_set_resolution(pc, 72);
    cairo_font_options_t* fo = cairo_font_options_create();
    cairo_font_options_set_hint_style(fo, CAIRO_HINT_STYLE_NONE);
    cairo_font_options_set_hint_metrics(fo, CAIRO_HINT_METRICS_OFF);
    cairo_font_options_set_antialias(fo, CAIRO_ANTIALIAS_GRAY);
    pango_cairo_context_set_font_options(pc, fo);
    cairo_font_options_destroy(fo);
    PangoFontDescription* fd = pango_font_description_new();
    pango_font_description_set_family(fd, doc.font.c_str());
    pango_font_description_set_absolute_size(fd, doc.fontSize * PANGO_SCALE);
    pango_layout_set_font_description(l, fd);
    pango_font_description_free(fd);
    std::string text;
    PangoAttrList* al = pango_attr_list_new();
    for (const Run& r : p.runs) {
        if (r.text.empty()) continue;
        std::string t = r.caps ? upperAscii(r.text) : r.text;
        guint s = text.size();
        text += t;
        guint e = text.size();
        auto add = [&](PangoAttribute* a) { a->start_index = s; a->end_index = e; pango_attr_list_insert(al, a); };
        if (!r.font.empty()) add(pango_attr_family_new(r.font.c_str()));
        double sz = r.size > 0 ? r.size : doc.fontSize;
        if (r.vert) sz *= 0.65;
        add(pango_attr_size_new_absolute((int)(sz * PANGO_SCALE)));
        if (r.bold) add(pango_attr_weight_new(PANGO_WEIGHT_BOLD));
        if (r.italic) add(pango_attr_style_new(PANGO_STYLE_ITALIC));
        if (r.underline) add(pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
        if (r.strike) add(pango_attr_strikethrough_new(TRUE));
        if (r.color >= 0) add(pango_attr_foreground_new(((r.color >> 16) & 255) * 257, ((r.color >> 8) & 255) * 257, (r.color & 255) * 257));
        if (r.bg >= 0) add(pango_attr_background_new(((r.bg >> 16) & 255) * 257, ((r.bg >> 8) & 255) * 257, (r.bg & 255) * 257));
        if (r.vert) add(pango_attr_rise_new((int)(r.vert * sz * 0.9 * PANGO_SCALE)));
    }
    if (text.empty()) {
        text = " ";
        PangoAttribute* a = pango_attr_size_new_absolute((int)(p.markSize * PANGO_SCALE));
        a->start_index = 0; a->end_index = 1;
        pango_attr_list_insert(al, a);
    }
    pango_layout_set_text(l, text.c_str(), (int)text.size());
    pango_layout_set_attributes(l, al);
    pango_attr_list_unref(al);
    pango_layout_set_width(l, (int)(std::max(width, 8.0) * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(l, p.align == 1 ? PANGO_ALIGN_CENTER : p.align == 2 ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
    pango_layout_set_justify(l, p.align == 3);
    if (p.first != 0) pango_layout_set_indent(l, (int)(p.first * PANGO_SCALE));
    PangoTabArray* tabs = pango_tab_array_new(24, FALSE);
    for (int i = 0; i < 24; ++i) pango_tab_array_set_tab(tabs, i, PANGO_TAB_LEFT, (i + 1) * 36 * PANGO_SCALE);
    pango_layout_set_tabs(l, tabs);
    pango_tab_array_free(tabs);
    return l;
}

// Lays out (and optionally draws) a paragraph. Returns the consumed height. Sets c.full if cut by the page end.
double doPara(Ctx& c, const Para& p, double x, double y, double width, bool draw) {
    double top = y;
    double contentW = width - p.left - p.right;
    double ox = x + p.left + (p.first < 0 ? p.first : 0);
    double lw = contentW - (p.first < 0 ? p.first : 0);
    if (p.first < 0) lw = contentW - p.first;   // first line starts |first| earlier, same right edge
    y += p.before;
    bool onlyImages = p.empty() ? false : (p.runs.empty() || std::all_of(p.runs.begin(), p.runs.end(), [](const Run& r) { return r.text.empty(); })) && !p.images.empty();
    if (!onlyImages) {
        PangoLayout* l = makeLayout(c.cr, p, c.doc, lw);
        int lh;
        pango_layout_get_size(l, nullptr, &lh);
        double h = lh / (double)PANGO_SCALE;
        int nl = pango_layout_get_line_count(l);
        double lineExtra = 0;
        if (p.lineExact > 0) h = p.lineExact * nl;
        else if (p.lineMult > 0 && std::fabs(p.lineMult - 1.0) > 0.01) {
            PangoRectangle l0; pango_layout_line_get_extents(pango_layout_get_line_readonly(l, 0), nullptr, &l0);
            lineExtra = (p.lineMult - 1.0) * l0.height / (double)PANGO_SCALE;
            h += lineExtra * nl;
        }
        if (draw) {
            if (p.shade >= 0) { setRgb(c.cr, p.shade); cairo_rectangle(c.cr, x + p.left, y, contentW, std::min(h, c.limitY - y)); cairo_fill(c.cr); }
            if (!p.bullet.empty()) {
                Para bp; bp.runs.push_back(p.runs.empty() ? Run{} : p.runs[0]);
                bp.runs[0].text = p.bullet; bp.runs[0].underline = false; bp.runs[0].strike = false; bp.runs[0].bg = -1;
                PangoLayout* bl = makeLayout(c.cr, bp, c.doc, 200);
                PangoLayoutIter* bi = pango_layout_get_iter(bl);
                double bb = pango_layout_iter_get_baseline(bi) / (double)PANGO_SCALE;
                pango_layout_iter_free(bi);
                PangoLayoutIter* fi = pango_layout_get_iter(l);
                double fb = pango_layout_iter_get_baseline(fi) / (double)PANGO_SCALE;
                pango_layout_iter_free(fi);
                cairo_move_to(c.cr, x + p.left + p.bulletX, y + fb - bb);
                setRgb(c.cr, 0x000000);
                pango_cairo_show_layout(c.cr, bl);
                g_object_unref(bl);
            }
            setRgb(c.cr, 0x000000);
            PangoLayoutIter* it = pango_layout_get_iter(l);
            int li = 0;
            do {
                PangoRectangle lg;
                pango_layout_iter_get_line_extents(it, nullptr, &lg);
                double ly = lg.y / (double)PANGO_SCALE + li * lineExtra, lh2 = lg.height / (double)PANGO_SCALE + lineExtra;
                if (y + ly + lh2 > c.limitY + 0.5) { c.full = true; break; }
                double base = pango_layout_iter_get_baseline(it) / (double)PANGO_SCALE + (li + 1) * lineExtra;
                ++li;
                cairo_move_to(c.cr, ox + lg.x / (double)PANGO_SCALE, y + base);
                setRgb(c.cr, 0x000000);
                pango_cairo_show_layout_line(c.cr, pango_layout_iter_get_line_readonly(it));
            } while (pango_layout_iter_next_line(it));
            pango_layout_iter_free(it);
            if (p.borderBottom) { setRgb(c.cr, 0x808080); cairo_set_line_width(c.cr, 0.6); cairo_move_to(c.cr, x + p.left, y + h + 1); cairo_line_to(c.cr, x + p.left + contentW, y + h + 1); cairo_stroke(c.cr); }
        }
        y += h;
        g_object_unref(l);
    }
    for (const InlineImage& im : p.images) {
        if (!im.img || !*im.img) continue;
        double iw = im.w > 0 ? im.w : im.img->w() * 0.75, ih = im.h > 0 ? im.h : im.img->h() * 0.75;
        if (iw > contentW) { ih *= contentW / iw; iw = contentW; }
        double maxH = std::max(40.0, c.doc.ph - c.doc.mt - c.doc.mb);
        if (ih > maxH) { iw *= maxH / ih; ih = maxH; }
        if (draw) {
            if (y + ih > c.limitY) { c.full = true; break; }
            cairo_save(c.cr);
            cairo_translate(c.cr, ox + (p.align == 1 ? (contentW - iw) / 2 : p.align == 2 ? contentW - iw : 0), y);
            cairo_scale(c.cr, iw / im.img->w(), ih / im.img->h());
            cairo_set_source_surface(c.cr, im.img->get(), 0, 0);
            cairo_pattern_set_filter(cairo_get_source(c.cr), CAIRO_FILTER_GOOD);
            cairo_paint(c.cr);
            cairo_restore(c.cr);
        }
        y += ih + 2;
    }
    y += p.after;
    return y - top;
}

double doTable(Ctx& c, const Table& t, double x, double y, double width, bool draw) {
    double top = y;
    size_t ncols = 0;
    for (auto& r : t.rows) { size_t n = 0; for (auto& cl : r) n += std::max(1, cl.span); ncols = std::max(ncols, n); }
    if (!ncols) return 0;
    std::vector<double> cw(ncols, width / ncols);
    if (t.colw.size() >= ncols) {
        double sum = 0; for (size_t i = 0; i < ncols; ++i) sum += t.colw[i];
        if (sum > 1) for (size_t i = 0; i < ncols; ++i) cw[i] = t.colw[i] * (sum > width ? width / sum : 1.0);
    }
    const double padX = 4, padY = 2;
    bool first = true;
    for (auto& row : t.rows) {
        // measure
        double rh = 14;
        size_t col = 0;
        std::vector<double> xs, ws;
        double cx = x;
        for (auto& cell : row) {
            double w = 0;
            for (int k = 0; k < std::max(1, cell.span) && col < ncols; ++k) w += cw[col++];
            xs.push_back(cx); ws.push_back(w); cx += w;
            Ctx tmp{c.cr, c.doc, 1e9};
            double h = padY * 2;
            for (auto& p : cell.paras) h += doPara(tmp, p, 0, 0, std::max(8.0, w - 2 * padX), false);
            rh = std::max(rh, h);
        }
        if (draw && y + std::min(rh, 24.0) > c.limitY) { c.full = true; break; }
        if (draw) {
            for (size_t i = 0; i < row.size(); ++i) {
                int shade = row[i].shade >= 0 ? row[i].shade : (first ? t.headerShade : -1);
                double h = std::min(rh, c.limitY - y);
                if (shade >= 0) { setRgb(c.cr, shade); cairo_rectangle(c.cr, xs[i], y, ws[i], h); cairo_fill(c.cr); }
                cairo_save(c.cr);
                cairo_rectangle(c.cr, xs[i], y, ws[i], h);
                cairo_clip(c.cr);
                double yy = y + padY;
                for (auto p : row[i].paras) {
                    if (first && t.headerBold) for (auto& r : p.runs) r.bold = true;
                    yy += doPara(c, p, xs[i] + padX, yy, std::max(8.0, ws[i] - 2 * padX), true);
                    if (yy > y + rh) break;
                }
                cairo_restore(c.cr);
                if (t.borders) { setRgb(c.cr, 0x404040); cairo_set_line_width(c.cr, 0.5); cairo_rectangle(c.cr, xs[i], y, ws[i], h); cairo_stroke(c.cr); }
            }
        }
        y += rh;
        first = false;
        if (y >= c.limitY) { c.full = true; break; }
    }
    return y - top;
}
}  // namespace

bool Doc::hasContent() const {
    for (auto& b : blocks) {
        if (b.isTable) { if (b.table) for (auto& r : b.table->rows) for (auto& c : r) for (auto& p : c.paras) if (!p.empty()) return true; }
        else if (!b.para.empty()) return true;
    }
    return false;
}

void drawBadge(cairo_t* cr, double x, double y, double h, const std::string& text, int color, bool alignRight) {
    PangoLayout* l = pango_cairo_create_layout(cr);
    pango_cairo_context_set_resolution(pango_layout_get_context(l), 72);
    PangoFontDescription* fd = pango_font_description_from_string("Inter Variable, Liberation Sans, Sans Bold");
    pango_font_description_set_weight(fd, PANGO_WEIGHT_BOLD);
    pango_font_description_set_absolute_size(fd, h * 0.62 * PANGO_SCALE);
    pango_layout_set_font_description(l, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(l, text.c_str(), -1);
    int tw, th;
    pango_layout_get_pixel_size(l, &tw, &th);
    PangoRectangle ink, lg;
    pango_layout_get_extents(l, &ink, &lg);
    double w = lg.width / (double)PANGO_SCALE + h * 0.9;
    double bx = alignRight ? x - w : x;
    double r = h * 0.28;
    cairo_new_sub_path(cr);
    cairo_arc(cr, bx + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, bx + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, bx + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, bx + r, y + r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
    setRgb(cr, color);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, bx + h * 0.45, y + (h - lg.height / (double)PANGO_SCALE) / 2);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

Surf renderDoc(const Doc& d, int maxdim) {
    double sc = (double)maxdim / std::max(d.pw, d.ph);
    int W = std::max(1, (int)std::lround(d.pw * sc)), H = std::max(1, (int)std::lround(d.ph * sc));
    Surf s = newSurface(W, H);
    cairo_t* cr = cairo_create(s.get());
    setRgb(cr, d.paper);
    cairo_paint(cr);
    cairo_scale(cr, W / d.pw, H / d.ph);
    Ctx c{cr, d, d.ph - d.mb};
    double y = d.mt;
    double cwid = d.pw - d.ml - d.mr;
    size_t drawn = 0;
    for (const Block& b : d.blocks) {
        if (c.full || y >= c.limitY) break;
        if (!b.isTable && b.para.pageBreakBefore && drawn > 0) break;
        double h = b.isTable ? doTable(c, *b.table, d.ml, y, cwid, true) : doPara(c, b.para, d.ml, y, cwid, true);
        y += h;
        ++drawn;
        if (!b.isTable && b.para.pageBreakAfter) break;
    }
    if (!d.hasContent() && !d.badge.empty()) {
        drawBadge(cr, d.pw - d.ml * 0.5, d.ph - d.mb * 0.6 - 26, 26, upperAscii(d.badge), d.badgeColor, true);
    }
    cairo_identity_matrix(cr);
    setRgb(cr, 0xC8C8C8);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 0.5, 0.5, W - 1, H - 1);
    cairo_stroke(cr);
    cairo_destroy(cr);
    return s;
}

Surf renderSlide(double w, double h, int bg, const std::vector<SlideBox>& boxes, int maxdim, const std::string& font) {
    double sc = (double)maxdim / std::max(w, h);
    int W = std::max(1, (int)std::lround(w * sc)), H = std::max(1, (int)std::lround(h * sc));
    Surf s = newSurface(W, H);
    cairo_t* cr = cairo_create(s.get());
    setRgb(cr, bg < 0 ? 0xFFFFFF : bg);
    cairo_paint(cr);
    cairo_scale(cr, W / w, H / h);
    Doc d; d.pw = w; d.ph = h; d.font = font; d.fontSize = 18; d.mt = 0; d.mb = 0; d.ml = 0; d.mr = 0;
    for (const SlideBox& b : boxes) {
        if (b.fill >= 0) { setRgb(cr, b.fill); cairo_rectangle(cr, b.x, b.y, b.w, b.h); cairo_fill(cr); }
        if (b.img && *b.img) {
            cairo_save(cr);
            cairo_translate(cr, b.x, b.y);
            cairo_scale(cr, b.w / b.img->w(), b.h / b.img->h());
            cairo_set_source_surface(cr, b.img->get(), 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        Ctx c{cr, d, std::min(h, b.y + b.h)};
        cairo_save(cr);
        cairo_rectangle(cr, b.x, b.y, b.w, b.h);
        cairo_clip(cr);
        double y = b.y;
        for (const Para& p : b.paras) { if (y >= c.limitY) break; y += doPara(c, p, b.x, y, b.w, true); }
        cairo_restore(cr);
    }
    cairo_identity_matrix(cr);
    setRgb(cr, 0xC8C8C8);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 0.5, 0.5, W - 1, H - 1);
    cairo_stroke(cr);
    cairo_destroy(cr);
    return s;
}

}  // namespace pt
