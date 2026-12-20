// OpenDocument (odt/ods/odp) readers.
#include "office.h"
#include <cmath>
#include <cstring>
#include <functional>
#include <map>

namespace pt {
namespace {

struct SP {
    std::optional<bool> b, i, u, s;
    std::optional<double> sz, szPct, left, right, first, before, after, line;
    std::optional<int> color, bg, align, vert;
    std::optional<std::string> font, listStyle;
    std::optional<bool> pbb, borders;
    std::string parent;
    std::string colW;
    void over(const SP& o) {
        if (o.b) b = o.b; if (o.i) i = o.i; if (o.u) u = o.u; if (o.s) s = o.s;
        if (o.sz) { sz = o.sz; szPct.reset(); }
        if (o.szPct) szPct = o.szPct;
        if (o.left) left = o.left; if (o.right) right = o.right; if (o.first) first = o.first; if (o.before) before = o.before; if (o.after) after = o.after;
        if (o.line) line = o.line; if (o.color) color = o.color; if (o.bg) bg = o.bg; if (o.align) align = o.align; if (o.vert) vert = o.vert;
        if (o.font) font = o.font; if (o.listStyle) listStyle = o.listStyle; if (o.pbb) pbb = o.pbb; if (o.borders) borders = o.borders;
        if (!o.colW.empty()) colW = o.colW;
    }
};
struct ListLvl { bool bullet = true; std::string fmt = "1"; };

struct OCtx {
    const Zip& z;
    std::map<std::string, SP> styles;                    // "p:name", "t:name", "c:name", "col:name"
    std::map<std::string, std::string> fonts;
    std::map<std::string, std::map<int, ListLvl>> lists;
    double defSize = 12;
    std::string defFont;
    int images = 0;
    std::map<std::string, std::vector<int>> counters;
};

bool pct(const std::string& s, double& v) { if (!s.empty() && s.back() == '%') { v = num(s) / 100.0; return true; } return false; }

SP parseStyleEl(xmlNodePtr s, const OCtx& c) {
    SP sp;
    sp.parent = at(s, "parent-style-name");
    if (hasAt(s, "list-style-name")) sp.listStyle = at(s, "list-style-name");
    for (xmlNodePtr k = s->children; k; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        if (isEl(k, "text-properties")) {
            std::string v;
            if (!(v = at(k, "font-weight")).empty()) sp.b = (v == "bold" || num(v) >= 600);
            if (!(v = at(k, "font-style")).empty()) sp.i = (v == "italic" || v == "oblique");
            if (!(v = at(k, "text-underline-style")).empty()) sp.u = v != "none";
            if (!(v = at(k, "text-line-through-style")).empty()) sp.s = v != "none";
            if (!(v = at(k, "font-size")).empty()) { double p; if (pct(v, p)) sp.szPct = p; else sp.sz = lengthPt(v); }
            if (!(v = at(k, "color")).empty()) sp.color = parseHex(v, -1);
            if (!(v = at(k, "background-color")).empty()) sp.bg = parseHex(v, -1);
            std::string fn = at(k, "font-name"), ff = at(k, "font-family");
            if (!fn.empty()) { auto it = c.fonts.find(fn); sp.font = it != c.fonts.end() ? it->second : fn; }
            else if (!ff.empty()) sp.font = ff;
            if (!(v = at(k, "text-position")).empty()) sp.vert = v.rfind("super", 0) == 0 ? 1 : v.rfind("sub", 0) == 0 ? -1 : (num(v) > 0 ? 1 : num(v) < 0 ? -1 : 0);
        } else if (isEl(k, "paragraph-properties")) {
            std::string v;
            if (!(v = at(k, "text-align")).empty()) sp.align = v == "center" ? 1 : v == "end" || v == "right" ? 2 : v == "justify" ? 3 : 0;
            if (!(v = at(k, "margin-left")).empty()) sp.left = lengthPt(v);
            if (!(v = at(k, "margin-right")).empty()) sp.right = lengthPt(v);
            if (!(v = at(k, "text-indent")).empty()) sp.first = lengthPt(v);
            if (!(v = at(k, "margin-top")).empty()) sp.before = lengthPt(v);
            if (!(v = at(k, "margin-bottom")).empty()) sp.after = lengthPt(v);
            if (!(v = at(k, "background-color")).empty()) { int h = parseHex(v, -1); if (h >= 0) sp.bg = sp.bg ? sp.bg : std::optional<int>(); }
            if (!(v = at(k, "line-height")).empty()) { double p; if (pct(v, p)) sp.line = p; }
            if (at(k, "break-before") == "page") sp.pbb = true;
        } else if (isEl(k, "table-cell-properties")) {
            std::string v = at(k, "border");
            bool br = (!v.empty() && v != "none") || (!at(k, "border-top").empty() && at(k, "border-top") != "none");
            if (br) sp.borders = true;
            v = at(k, "background-color");
            if (!v.empty() && v != "transparent") { int h = parseHex(v, -1); if (h >= 0) sp.bg = h; }
        } else if (isEl(k, "table-column-properties")) sp.colW = at(k, "column-width");
    }
    return sp;
}

void collectStyles(OCtx& c, xmlNodePtr parent) {
    for (xmlNodePtr s = parent ? parent->children : nullptr; s; s = s->next) {
        if (isEl(s, "style")) {
            std::string fam = at(s, "family"), name = at(s, "name");
            std::string key = fam == "paragraph" ? "p:" : fam == "text" ? "t:" : fam == "table-cell" ? "c:" : fam == "table-column" ? "col:" : fam == "table" ? "tb:" : "";
            if (!key.empty()) c.styles[key + name] = parseStyleEl(s, c);
        } else if (isEl(s, "default-style") && at(s, "family") == "paragraph") {
            SP sp = parseStyleEl(s, c);
            if (sp.sz) c.defSize = *sp.sz;
            if (sp.font) c.defFont = *sp.font;
        } else if (isEl(s, "list-style")) {
            auto& m = c.lists[at(s, "name")];
            for (xmlNodePtr l = s->children; l; l = l->next) {
                if (!isEl(l, "list-level-style-bullet") && !isEl(l, "list-level-style-number") && !isEl(l, "list-level-style-image")) continue;
                ListLvl lv; lv.bullet = !isEl(l, "list-level-style-number");
                lv.fmt = at(l, "num-format");
                m[(int)num(at(l, "level"), 1)] = lv;
            }
        }
    }
}

SP resolve(const OCtx& c, const std::string& key, int depth = 0) {
    SP out;
    auto it = c.styles.find(key);
    if (it == c.styles.end() || depth > 10) return out;
    if (!it->second.parent.empty()) out = resolve(c, key.substr(0, key.find(':') + 1) + it->second.parent, depth + 1);
    double basePct = out.szPct.value_or(0), baseSz = out.sz.value_or(c.defSize);
    out.over(it->second);
    if (it->second.szPct) { out.sz = baseSz * *it->second.szPct; out.szPct.reset(); }
    (void)basePct;
    return out;
}

Run mkRun(const SP& sp, const OCtx& c) {
    Run r;
    r.bold = sp.b.value_or(false); r.italic = sp.i.value_or(false); r.underline = sp.u.value_or(false); r.strike = sp.s.value_or(false);
    r.size = sp.sz.value_or(0); r.color = sp.color.value_or(-1); r.bg = sp.bg.value_or(-1); r.vert = sp.vert.value_or(0);
    if (sp.font) r.font = *sp.font;
    (void)c;
    return r;
}

std::shared_ptr<Surf> loadPic(OCtx& c, const std::string& href) {
    if (c.images >= 6 || href.empty() || href.find("..") != std::string::npos) return nullptr;
    try {
        auto d = c.z.read(href, 24u << 20);
        Blob b = Blob::fromVector(std::move(d));
        ++c.images;
        return std::make_shared<Surf>(loadImageBlob(b, extOf(href), 900));
    } catch (const std::exception&) { return nullptr; }
}

void inlineWalk(OCtx& c, xmlNodePtr n, const SP& cur, Para& p, int depth, bool& lastSpace) {
    if (depth > 12) return;
    for (xmlNodePtr k = n->children; k; k = k->next) {
        if (k->type == XML_TEXT_NODE) {
            std::string t = (const char*)k->content, o;
            for (char ch : t) {
                if (ch == ' ' || ch == '\n' || ch == '\t' || ch == '\r') { if (!lastSpace) o += ' '; lastSpace = true; }
                else { o += ch; lastSpace = false; }
            }
            if (!o.empty()) { Run r = mkRun(cur, c); r.text = o; p.runs.push_back(r); }
        } else if (k->type == XML_ELEMENT_NODE) {
            if (isEl(k, "s")) { Run r = mkRun(cur, c); r.text = std::string((size_t)std::min(40.0, num(at(k, "c"), 1)), ' '); p.runs.push_back(r); lastSpace = true; }
            else if (isEl(k, "tab")) { Run r = mkRun(cur, c); r.text = "\t"; p.runs.push_back(r); }
            else if (isEl(k, "line-break")) { Run r = mkRun(cur, c); r.text = "\n"; p.runs.push_back(r); lastSpace = true; }
            else if (isEl(k, "span")) {
                SP s2 = cur;
                s2.over(resolve(c, "t:" + at(k, "style-name")));
                inlineWalk(c, k, s2, p, depth + 1, lastSpace);
            } else if (isEl(k, "a") || isEl(k, "ruby") || isEl(k, "ruby-base") || isEl(k, "bookmark-ref") || isEl(k, "date") || isEl(k, "title")) inlineWalk(c, k, cur, p, depth + 1, lastSpace);
            else if (isEl(k, "frame")) {
                if (xmlNodePtr img = kid(k, "image")) {
                    InlineImage im;
                    im.img = loadPic(c, at(img, "href"));
                    im.w = lengthPt(at(k, "width")); im.h = lengthPt(at(k, "height"));
                    if (im.img) p.images.push_back(im);
                }
            }
        }
    }
}

struct DocCtx { OCtx& c; Doc& d; bool stop = false; size_t chars = 0; };

Para makePara(DocCtx& dc, xmlNodePtr n, int headingLevel) {
    OCtx& c = dc.c;
    Para p;
    SP sp = resolve(c, "p:" + at(n, "style-name"));
    if (headingLevel && !sp.sz && !sp.b) { sp.b = true; sp.sz = c.defSize * (headingLevel == 1 ? 1.5 : headingLevel == 2 ? 1.3 : 1.15); }
    bool lastSpace = true;
    inlineWalk(c, n, sp, p, 0, lastSpace);
    while (!p.runs.empty() && p.runs.back().text == " ") p.runs.pop_back();
    p.align = sp.align.value_or(0);
    p.left = sp.left.value_or(0); p.right = sp.right.value_or(0); p.first = sp.first.value_or(0);
    p.before = sp.before.value_or(0); p.after = sp.after.value_or(0);
    if (sp.line) p.lineMult = std::max(0.5, *sp.line);
    p.markSize = sp.sz.value_or(c.defSize);
    if (sp.bg) p.shade = *sp.bg;
    p.pageBreakBefore = sp.pbb.value_or(false);
    for (auto& r : p.runs) if (r.size == 0 && sp.sz) r.size = *sp.sz;
    for (auto& r : p.runs) if (r.size == 0 && headingLevel) r.size = p.markSize;
    return p;
}

void walkBlocks(DocCtx& dc, xmlNodePtr parent, int listDepth, const std::string& listStyle, std::vector<Block>& out);

std::shared_ptr<Table> makeTable(DocCtx& dc, xmlNodePtr tb) {
    auto t = std::make_shared<Table>();
    OCtx& c = dc.c;
    t->headerShade = 0xE8E8E8; t->headerBold = false;
    bool anyBorder = false;
    for (xmlNodePtr k = tb->children; k; k = k->next) {
        if (isEl(k, "table-column")) {
            SP sp = resolve(c, "col:" + at(k, "style-name"));
            int rep = std::min(40, (int)num(at(k, "number-columns-repeated"), 1));
            for (int i = 0; i < rep; ++i) t->colw.push_back(lengthPt(sp.colW, 0));
        }
    }
    std::function<void(xmlNodePtr)> rows = [&](xmlNodePtr n) {
        for (xmlNodePtr tr = n->children; tr && t->rows.size() < 60; tr = tr->next) {
            if (isEl(tr, "table-header-rows") || isEl(tr, "table-rows") || isEl(tr, "table-row-group")) { rows(tr); continue; }
            if (!isEl(tr, "table-row")) continue;
            std::vector<Cell> row;
            for (xmlNodePtr tc = tr->children; tc && row.size() < 40; tc = tc->next) {
                if (isEl(tc, "covered-table-cell")) continue;
                if (!isEl(tc, "table-cell")) continue;
                Cell cell;
                cell.span = std::max(1, (int)num(at(tc, "number-columns-spanned"), 1));
                SP cs = resolve(c, "c:" + at(tc, "style-name"));
                if (cs.borders) anyBorder = true;
                if (cs.bg) cell.shade = *cs.bg;
                std::vector<Block> bl;
                walkBlocks(dc, tc, 0, "", bl);
                for (auto& b : bl) if (!b.isTable) cell.paras.push_back(b.para);
                int rep = std::min(20, (int)num(at(tc, "number-columns-repeated"), 1));
                if (rep > 1 && cell.paras.empty()) rep = 1;
                for (int i = 0; i < rep; ++i) row.push_back(cell);
            }
            t->rows.push_back(std::move(row));
        }
    };
    rows(tb);
    t->borders = anyBorder;
    if (!anyBorder) { t->headerShade = -1; }
    // all columns zero-width -> let the renderer share evenly
    double sum = 0; for (double w : t->colw) sum += w;
    if (sum < 1) t->colw.clear();
    return t;
}

void walkBlocks(DocCtx& dc, xmlNodePtr parent, int listDepth, const std::string& listStyle, std::vector<Block>& out) {
    OCtx& c = dc.c;
    for (xmlNodePtr k = parent->children; k && !dc.stop; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        if (isEl(k, "p") || isEl(k, "h")) {
            Para p = makePara(dc, k, isEl(k, "h") ? std::max(1, (int)num(at(k, "outline-level"), 1)) : 0);
            if (p.pageBreakBefore && !dc.d.blocks.empty() && listDepth == 0 && &out == &dc.d.blocks) { dc.stop = true; break; }
            if (listDepth > 0) {
                auto ls = c.lists.find(listStyle);
                ListLvl lv;
                if (ls != c.lists.end()) { auto l = ls->second.find(listDepth); if (l != ls->second.end()) lv = l->second; }
                auto& cnt = c.counters[listStyle + "#" + std::to_string(dc.d.blocks.size())];
                (void)cnt;
                p.left += 18.0 * listDepth + 6; p.first = 0; p.bulletX = -16;
                p.bullet = lv.bullet ? (listDepth == 1 ? "\xE2\x80\xA2" : listDepth == 2 ? "\xE2\x97\xA6" : "\xE2\x96\xAA") : "";
                if (!lv.bullet) p.bullet = "\xE2\x80\xA2";   // numbering counters are applied by the caller
            }
            for (auto& r : p.runs) dc.chars += r.text.size();
            Block b; b.para = std::move(p);
            out.push_back(std::move(b));
        } else if (isEl(k, "list")) {
            std::string ls = hasAt(k, "style-name") ? at(k, "style-name") : listStyle;
            int idx = 0;
            for (xmlNodePtr li = k->children; li; li = li->next) {
                if (!isEl(li, "list-item") && !isEl(li, "list-header")) continue;
                size_t before = out.size();
                walkBlocks(dc, li, listDepth + 1, ls, out);
                // numbered list: replace bullets of the first paragraph of this item
                auto l = c.lists.find(ls);
                ++idx;
                if (l != c.lists.end()) {
                    auto lv = l->second.find(listDepth + 1);
                    if (lv != l->second.end() && !lv->second.bullet && before < out.size() && !out[before].isTable) {
                        std::string f = lv->second.fmt;
                        std::string m = f == "a" ? std::string(1, 'a' + (idx - 1) % 26) : f == "A" ? std::string(1, 'A' + (idx - 1) % 26) : std::to_string(idx);
                        out[before].para.bullet = m + ".";
                        out[before].para.bulletX = -20;
                    }
                }
                if (dc.chars > 15000 || out.size() > 260) dc.stop = true;
            }
        } else if (isEl(k, "table")) {
            Block b; b.isTable = true; b.table = makeTable(dc, k);
            out.push_back(std::move(b));
        } else if (isEl(k, "section") || isEl(k, "index-body") || isEl(k, "table-of-content") || isEl(k, "list-item")) {
            walkBlocks(dc, k, listDepth, listStyle, out);
        } else if (isEl(k, "frame")) {
            if (xmlNodePtr img = kid(k, "image")) {
                Para p; InlineImage im;
                im.img = loadPic(c, at(img, "href"));
                im.w = lengthPt(at(k, "width")); im.h = lengthPt(at(k, "height"));
                if (im.img) { p.images.push_back(im); Block b; b.para = p; out.push_back(std::move(b)); }
            }
        }
        if (dc.chars > 15000 || out.size() > 260) dc.stop = true;
    }
}

}  // namespace

bool readOdt(const Zip& z, Doc& d) {
    if (!z.has("content.xml")) return false;
    OCtx c{z};
    // fonts and styles (styles.xml first, then content.xml automatic styles)
    std::vector<uint8_t> stx = z.has("styles.xml") ? z.read("styles.xml", 16u << 20, true) : std::vector<uint8_t>();
    XDoc sx(stx);
    std::vector<uint8_t> cx = z.read("content.xml", 8u << 20, true);
    XDoc x(cx);
    if (!x.ok()) return false;
    auto fonts = [&](xmlNodePtr root) {
        if (xmlNodePtr fd = kid(root, "font-face-decls"))
            for (xmlNodePtr f = fd->children; f; f = f->next)
                if (isEl(f, "font-face")) { std::string fam = at(f, "font-family"); if (fam.size() > 1 && fam[0] == '\'') fam = fam.substr(1, fam.size() - 2); c.fonts[at(f, "name")] = fam; }
    };
    if (sx.ok()) { fonts(sx.root()); collectStyles(c, kid(sx.root(), "styles")); collectStyles(c, kid(sx.root(), "automatic-styles")); }
    fonts(x.root());
    collectStyles(c, kid(x.root(), "automatic-styles"));
    d.badge = "odt";
    d.fontSize = c.defSize;
    d.font = c.defFont.empty() ? "Liberation Serif" : c.defFont;
    // default paragraph style may specify a font through "Standard"
    {
        SP st = resolve(c, "p:Standard");
        if (st.sz) d.fontSize = *st.sz;
        if (st.font) d.font = *st.font;
        c.defSize = d.fontSize;
    }
    if (sx.ok()) {
        std::string layout;
        if (xmlNodePtr ms = kid(sx.root(), "master-styles")) if (xmlNodePtr mp = kid(ms, "master-page")) layout = at(mp, "page-layout-name");
        if (xmlNodePtr as = kid(sx.root(), "automatic-styles"))
            for (xmlNodePtr pl = as->children; pl; pl = pl->next)
                if (isEl(pl, "page-layout") && (layout.empty() || at(pl, "name") == layout))
                    if (xmlNodePtr pp = kid(pl, "page-layout-properties")) {
                        double w = lengthPt(at(pp, "page-width")), h = lengthPt(at(pp, "page-height"));
                        if (w > 100 && h > 100) { d.pw = w; d.ph = h; }
                        d.mt = std::min(lengthPt(at(pp, "margin-top"), 56), d.ph * 0.3); d.mb = std::min(lengthPt(at(pp, "margin-bottom"), 56), d.ph * 0.3);
                        d.ml = std::min(lengthPt(at(pp, "margin-left"), 56), d.pw * 0.3); d.mr = std::min(lengthPt(at(pp, "margin-right"), 56), d.pw * 0.3);
                        break;
                    }
    }
    xmlNodePtr body = kid(x.root(), "body");
    xmlNodePtr text = body ? kid(body, "text") : nullptr;
    if (!text) return false;
    DocCtx dc{c, d};
    walkBlocks(dc, text, 0, "", d.blocks);
    return true;
}

bool readOds(const Zip& z, Doc& d) {
    if (!z.has("content.xml")) return false;
    XDoc x(z.read("content.xml", 12u << 20, true));
    if (!x.ok()) return false;
    xmlNodePtr body = kid(x.root(), "body");
    xmlNodePtr ss = body ? kid(body, "spreadsheet") : nullptr;
    xmlNodePtr tb = ss ? kid(ss, "table") : nullptr;
    if (!tb) return false;
    std::vector<std::vector<std::string>> rows;
    std::function<void(xmlNodePtr)> walk = [&](xmlNodePtr n) {
        for (xmlNodePtr tr = n->children; tr && rows.size() < 60; tr = tr->next) {
            if (isEl(tr, "table-header-rows") || isEl(tr, "table-rows") || isEl(tr, "table-row-group")) { walk(tr); continue; }
            if (!isEl(tr, "table-row")) continue;
            std::vector<std::string> row;
            for (xmlNodePtr tc = tr->children; tc && row.size() < 16; tc = tc->next) {
                if (!isEl(tc, "table-cell") && !isEl(tc, "covered-table-cell")) continue;
                std::string s;
                for (xmlNodePtr p = tc->children; p; p = p->next) if (isEl(p, "p")) { if (!s.empty()) s += " "; s += textOf(p); }
                int rep = std::min(8, (int)num(at(tc, "number-columns-repeated"), 1));
                if (s.empty()) rep = std::min(rep, 1);
                for (int i = 0; i < rep; ++i) row.push_back(s);
            }
            while (!row.empty() && row.back().empty()) row.pop_back();
            int rrep = (int)num(at(tr, "number-rows-repeated"), 1);
            if (row.empty() && rrep > 1) continue;   // trailing blank block
            rows.push_back(std::move(row));
        }
    };
    walk(tb);
    gridDoc(d, rows, "ods", 0x2E8B57);
    return true;
}

Surf renderOdp(const Zip& z, int maxdim) {
    if (!z.has("content.xml")) throw Fail("odp");
    OCtx c{z};
    XDoc x(z.read("content.xml", 12u << 20, true));
    if (!x.ok()) throw Fail("odp xml");
    if (z.has("styles.xml")) { XDoc sx(z.read("styles.xml", 8u << 20, true)); if (sx.ok()) { collectStyles(c, kid(sx.root(), "styles")); collectStyles(c, kid(sx.root(), "automatic-styles")); } }
    collectStyles(c, kid(x.root(), "automatic-styles"));
    xmlNodePtr body = kid(x.root(), "body"), pres = body ? kid(body, "presentation") : nullptr, page = pres ? kid(pres, "page") : nullptr;
    if (!page) throw Fail("odp: no slide");
    double W = 792, H = 446;   // 16:9 fallback (11in x 6.2in)
    std::vector<SlideBox> boxes;
    Doc dd; dd.font = "Liberation Sans";
    DocCtx dc{c, dd};
    for (xmlNodePtr f = page->children; f; f = f->next) {
        if (!isEl(f, "frame")) continue;
        SlideBox b;
        b.x = lengthPt(at(f, "x")); b.y = lengthPt(at(f, "y")); b.w = lengthPt(at(f, "width")); b.h = lengthPt(at(f, "height"));
        if (b.w <= 0 || b.h <= 0) continue;
        if (xmlNodePtr img = kid(f, "image")) b.img = loadPic(c, at(img, "href"));
        if (xmlNodePtr tbx = kid(f, "text-box")) {
            std::vector<Block> bl;
            walkBlocks(dc, tbx, 0, "", bl);
            for (auto& blk : bl) if (!blk.isTable) {
                for (auto& r : blk.para.runs) if (r.size == 0) r.size = 18;
                b.paras.push_back(blk.para);
            }
        }
        boxes.push_back(std::move(b));
        W = std::max(W, boxes.back().x + boxes.back().w); H = std::max(H, boxes.back().y + boxes.back().h);
    }
    // the slide size lives in the page layout of styles.xml
    if (z.has("styles.xml")) {
        XDoc sx(z.read("styles.xml", 8u << 20, true));
        if (sx.ok()) if (xmlNodePtr as = kid(sx.root(), "automatic-styles"))
            for (xmlNodePtr pl = as->children; pl; pl = pl->next) if (isEl(pl, "page-layout"))
                if (xmlNodePtr pp = kid(pl, "page-layout-properties")) {
                    double w = lengthPt(at(pp, "page-width")), h = lengthPt(at(pp, "page-height"));
                    if (w > 50 && h > 50) { W = w; H = h; break; }
                }
    }
    bool any = false;
    for (auto& b : boxes) if (!b.paras.empty() || b.img) any = true;
    if (!any) throw Fail("odp: empty slide");
    return renderSlide(W, H, 0xFFFFFF, boxes, maxdim, "Liberation Sans");
}

}  // namespace pt
