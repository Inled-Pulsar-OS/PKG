// Generated covers: audio tile, "locked document" page, plain text page.
#include "cover.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <pango/pangocairo.h>

namespace pt {

namespace {
uint64_t fnv(const std::string& s) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
void hsl(double h, double s, double l, double& r, double& g, double& b) {
    h = std::fmod(h, 360.0) / 360.0;
    auto f = [&](double n) {
        double k = std::fmod(n + h * 12, 12.0);
        double a = s * std::min(l, 1 - l);
        return l - a * std::max(-1.0, std::min({k - 3, 9 - k, 1.0}));
    };
    r = f(0); g = f(8); b = f(4);
}

PangoLayout* textLayout(cairo_t* cr, const std::string& text, const char* family, double sizePx, bool bold, double width, int lines, PangoAlignment al) {
    PangoLayout* l = pango_cairo_create_layout(cr);
    pango_cairo_context_set_resolution(pango_layout_get_context(l), 72);
    PangoFontDescription* fd = pango_font_description_from_string(family);
    pango_font_description_set_absolute_size(fd, sizePx * PANGO_SCALE);
    pango_font_description_set_weight(fd, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_layout_set_font_description(l, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(l, text.c_str(), -1);
    pango_layout_set_width(l, (int)(width * PANGO_SCALE));
    pango_layout_set_height(l, -lines);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(l, al);
    return l;
}

void roundRect(cairo_t* cr, double x, double y, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
}

// beamed pair of eighth notes in a unit box
void noteGlyph(cairo_t* cr) {
    cairo_save(cr);
    for (int i = 0; i < 2; ++i) {
        double cx = i ? 0.74 : 0.30, cy = i ? 0.74 : 0.84;
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_rotate(cr, -0.38);
        cairo_scale(cr, 0.15, 0.105);
        cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
        cairo_restore(cr);
        cairo_fill(cr);
    }
    cairo_set_line_width(cr, 0.05);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_move_to(cr, 0.4275, 0.80); cairo_line_to(cr, 0.4275, 0.20); cairo_stroke(cr);
    cairo_move_to(cr, 0.8675, 0.70); cairo_line_to(cr, 0.8675, 0.10); cairo_stroke(cr);
    cairo_move_to(cr, 0.40, 0.17); cairo_line_to(cr, 0.895, 0.05); cairo_line_to(cr, 0.895, 0.20); cairo_line_to(cr, 0.40, 0.32);
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_restore(cr);
}
}  // namespace

Surf coverAudio(const MediaTags& t, const std::string& path, int S) {
    S = std::max(S, 32);
    std::string key = t.artist + "|" + t.album + "|" + t.title;
    if (!t.any()) key = stemOf(path);
    uint64_t h = fnv(key);
    double hue = (h % 360), r1, g1, b1, r2, g2, b2;
    hsl(hue, 0.62, 0.52, r1, g1, b1);
    hsl(hue + 38 + (h >> 20) % 30, 0.58, 0.28, r2, g2, b2);
    Surf s = newSurface(S, S);
    cairo_t* cr = cairo_create(s.get());
    cairo_pattern_t* g = cairo_pattern_create_linear(0, 0, S, S);
    cairo_pattern_add_color_stop_rgb(g, 0, r1, g1, b1);
    cairo_pattern_add_color_stop_rgb(g, 1, r2, g2, b2);
    cairo_set_source(cr, g);
    cairo_paint(cr);
    cairo_pattern_destroy(g);
    cairo_pattern_t* rg = cairo_pattern_create_radial(S * 0.25, S * 0.2, 0, S * 0.25, S * 0.2, S * 0.8);
    cairo_pattern_add_color_stop_rgba(rg, 0, 1, 1, 1, 0.22);
    cairo_pattern_add_color_stop_rgba(rg, 1, 1, 1, 1, 0);
    cairo_set_source(cr, rg);
    cairo_paint(cr);
    cairo_pattern_destroy(rg);

    std::string title = t.title, artist = !t.artist.empty() ? t.artist : t.albumArtist, album = t.album;
    auto usable = [&](std::string& txt, const char* fam, bool bold) {
        if (txt.empty()) return false;
        if (!utf8Valid(txt)) { txt.clear(); return false; }
        PangoLayout* l = textLayout(cr, txt, fam, S * 0.07, bold, S * 0.84, 1, PANGO_ALIGN_LEFT);
        bool bad = pango_layout_get_unknown_glyphs_count(l) > 0;
        g_object_unref(l);
        if (bad) txt.clear();
        return !bad;
    };
    const char* FAM = "Inter Variable, Inter, Liberation Sans, Sans";
    bool hasT = usable(title, FAM, true), hasA = usable(artist, FAM, false), hasAl = usable(album, FAM, false);
    if (hasT == false && hasAl) { title = album; hasT = true; hasAl = false; }
    bool hasText = hasT || hasA;

    // darkening band behind the text
    if (hasText) {
        cairo_pattern_t* sh = cairo_pattern_create_linear(0, S * 0.55, 0, S);
        cairo_pattern_add_color_stop_rgba(sh, 0, 0, 0, 0, 0);
        cairo_pattern_add_color_stop_rgba(sh, 1, 0, 0, 0, 0.45);
        cairo_set_source(cr, sh);
        cairo_paint(cr);
        cairo_pattern_destroy(sh);
    }
    // note glyph with soft shadow
    double gs = hasText ? S * 0.50 : S * 0.58;
    double gx = (S - gs) / 2, gy = hasText ? S * 0.07 : (S - gs) / 2;
    for (int pass = 0; pass < 2; ++pass) {
        cairo_save(cr);
        cairo_translate(cr, gx + (pass == 0 ? S * 0.012 : 0), gy + (pass == 0 ? S * 0.016 : 0));
        cairo_scale(cr, gs, gs);
        if (pass == 0) cairo_set_source_rgba(cr, 0, 0, 0, 0.25); else cairo_set_source_rgba(cr, 1, 1, 1, 0.93);
        noteGlyph(cr);
        cairo_restore(cr);
    }
    if (hasText) {
        double x = S * 0.08, w = S * 0.84, y = S * 0.93;
        PangoLayout* al = hasA ? textLayout(cr, artist, FAM, S * 0.058, false, w, 1, PANGO_ALIGN_LEFT) : nullptr;
        int ah = 0;
        if (al) { pango_layout_get_pixel_size(al, nullptr, &ah); y -= ah; }
        PangoLayout* tl = hasT ? textLayout(cr, title, FAM, S * 0.078, true, w, hasA ? 2 : 3, PANGO_ALIGN_LEFT) : nullptr;
        if (tl) {
            int th; pango_layout_get_pixel_size(tl, nullptr, &th);
            y -= th + (al ? S * 0.012 : 0);
            cairo_set_source_rgba(cr, 1, 1, 1, 0.98);
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, tl);
            y += th + S * 0.012;
            g_object_unref(tl);
        }
        if (al) {
            cairo_set_source_rgba(cr, 1, 1, 1, 0.8);
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, al);
            g_object_unref(al);
        }
    }
    cairo_destroy(cr);
    return s;
}

Surf coverLock(const std::string& name, const std::string& ext, int maxdim, double pw, double ph) {
    double sc = (double)maxdim / std::max(pw, ph);
    int W = std::max(1, (int)std::lround(pw * sc)), H = std::max(1, (int)std::lround(ph * sc));
    Surf s = newSurface(W, H);
    cairo_t* cr = cairo_create(s.get());
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_scale(cr, W / pw, H / ph);
    // lock glyph
    double lw = pw * 0.30, lh = lw * 0.82, cx = pw / 2, top = ph * 0.30;
    cairo_set_source_rgb(cr, 0.42, 0.45, 0.50);
    cairo_set_line_width(cr, lw * 0.13);
    cairo_arc(cr, cx, top, lw * 0.30, M_PI, 2 * M_PI);
    cairo_move_to(cr, cx - lw * 0.30, top); cairo_line_to(cr, cx - lw * 0.30, top + lh * 0.2);
    cairo_move_to(cr, cx + lw * 0.30, top); cairo_line_to(cr, cx + lw * 0.30, top + lh * 0.2);
    cairo_stroke(cr);
    roundRect(cr, cx - lw / 2, top + lh * 0.15, lw, lh, lw * 0.10);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_arc(cr, cx, top + lh * 0.50, lw * 0.07, 0, 2 * M_PI);
    cairo_fill(cr);
    cairo_set_line_width(cr, lw * 0.06);
    cairo_move_to(cr, cx, top + lh * 0.50); cairo_line_to(cr, cx, top + lh * 0.75);
    cairo_stroke(cr);
    if (utf8Valid(name)) {
        PangoLayout* l = textLayout(cr, name, "Inter Variable, Liberation Sans, Sans", pw * 0.05, false, pw * 0.78, 3, PANGO_ALIGN_CENTER);
        if (pango_layout_get_unknown_glyphs_count(l) == 0) {
            cairo_set_source_rgb(cr, 0.25, 0.27, 0.30);
            cairo_move_to(cr, pw * 0.11, top + lh * 1.45);
            pango_cairo_show_layout(cr, l);
        }
        g_object_unref(l);
    }
    if (!ext.empty()) {
        std::string e = ext; for (auto& c : e) c = toupper((unsigned char)c);
        drawBadge(cr, pw / 2 - 0, ph * 0.88, pw * 0.07, e, 0x6B7280, false);   // left-aligned at centre; shifted below
    }
    cairo_identity_matrix(cr);
    cairo_set_source_rgb(cr, 0.78, 0.78, 0.78);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 0.5, 0.5, W - 1, H - 1);
    cairo_stroke(cr);
    cairo_destroy(cr);
    return s;
}

bool looksLikeText(const uint8_t* p, size_t n) {
    if (n == 0) return false;
    size_t m = std::min<size_t>(n, 8192), bad = 0;
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) return true;
    for (size_t i = 0; i < m; ++i) {
        uint8_t c = p[i];
        if (c == 0) return false;
        if (c < 9 || (c > 13 && c < 32)) ++bad;
    }
    return bad * 50 < m;
}

Surf coverText(const Blob& b, const std::string& ext, int maxdim) {
    size_t n = std::min<size_t>(b.n, 64 * 1024);
    std::string txt((const char*)b.p, n);
    if (txt.size() >= 3 && (uint8_t)txt[0] == 0xEF && (uint8_t)txt[1] == 0xBB && (uint8_t)txt[2] == 0xBF) txt.erase(0, 3);
    if (!utf8Valid(txt)) {
        // possibly cut mid-sequence at 64k; trim then retry, else assume latin1
        std::string t2 = txt;
        while (!t2.empty() && !utf8Valid(t2) && t2.size() + 4 > txt.size()) t2.pop_back();
        txt = utf8Valid(t2) ? t2 : toUtf8(txt, "CP1252");
    }
    Doc d;
    d.pw = 595.3; d.ph = 841.9; d.ml = d.mr = 40; d.mt = d.mb = 40;
    d.font = "Liberation Mono, Nimbus Mono PS, monospace";
    d.fontSize = 7.5;
    d.badge = ext;
    d.badgeColor = 0x6B7280;
    size_t pos = 0; int lines = 0;
    while (pos <= txt.size() && lines < 90) {
        size_t e = txt.find('\n', pos);
        if (e == std::string::npos) e = txt.size();
        std::string line = txt.substr(pos, e - pos);
        std::string clean;
        for (char c : line) { if (c == '\t') clean += "    "; else if ((unsigned char)c >= 32 || (unsigned char)c >= 0x80) clean += c; }
        if (clean.size() > 160) { clean.resize(160); while (!clean.empty() && !utf8Valid(clean)) clean.pop_back(); }
        Para p;
        Run r; r.text = clean; r.color = 0x222222;
        p.runs.push_back(r);
        p.markSize = d.fontSize;
        d.add(p);
        pos = e + 1; ++lines;
    }
    return renderDoc(d, maxdim);
}

}  // namespace pt
