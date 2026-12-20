// DOCX (WordprocessingML) first-page reader.
#include "office.h"
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace pt {
namespace {

struct RP {
    std::optional<bool> b, i, u, s, caps;
    std::optional<double> sz;
    std::optional<int> color, hl, vert;
    std::optional<std::string> font;
    void over(const RP& o) {
        if (o.b) b = o.b; if (o.i) i = o.i; if (o.u) u = o.u; if (o.s) s = o.s; if (o.caps) caps = o.caps;
        if (o.sz) sz = o.sz; if (o.color) color = o.color; if (o.hl) hl = o.hl; if (o.vert) vert = o.vert; if (o.font) font = o.font;
    }
};
struct PP {
    std::optional<int> jc, shade;
    std::optional<double> left, right, first, before, after, line;
    std::optional<bool> lineAuto, pbb, bbottom;
    std::optional<int> numId, ilvl;
    void over(const PP& o) {
        if (o.jc) jc = o.jc; if (o.shade) shade = o.shade; if (o.left) left = o.left; if (o.right) right = o.right; if (o.first) first = o.first;
        if (o.before) before = o.before; if (o.after) after = o.after; if (o.line) { line = o.line; lineAuto = o.lineAuto; }
        if (o.pbb) pbb = o.pbb; if (o.bbottom) bbottom = o.bbottom; if (o.numId) numId = o.numId; if (o.ilvl) ilvl = o.ilvl;
    }
};
struct Style {
    std::string id, based, type, name;
    bool def = false;
    PP pp; RP rp;
    bool borders = false;
    int hdrShade = -1; bool hdrBold = false;
};
struct Lvl { std::string fmt = "decimal", text; double left = 0, hang = 0; int start = 1; };
struct Abstract { std::map<int, Lvl> lv; };

struct Ctx {
    const Zip& z;
    std::map<std::string, Style> styles;
    RP defRp; PP defPp;
    std::string themeMajor, themeMinor;
    std::map<int, Abstract> abs;
    std::map<int, int> numToAbs;
    std::map<std::string, std::string> rels;
    std::map<int, std::vector<int>> counters;   // abstractId -> per level counters
    int imagesLoaded = 0;
    std::string defaultParaStyle;
};

bool onoff(xmlNodePtr n) {
    std::string v = lower(at(n, "val"));
    return !(v == "0" || v == "false" || v == "off" || v == "none");
}
int hlColor(const std::string& n) {
    static const std::map<std::string, int> m = {{"yellow", 0xFFFF00}, {"green", 0x00FF00}, {"cyan", 0x00FFFF}, {"magenta", 0xFF00FF}, {"blue", 0x0000FF},
        {"red", 0xFF0000}, {"darkBlue", 0x000080}, {"darkCyan", 0x008080}, {"darkGreen", 0x008000}, {"darkMagenta", 0x800080}, {"darkRed", 0x800000},
        {"darkYellow", 0x808000}, {"darkGray", 0x808080}, {"lightGray", 0xC0C0C0}, {"black", 0}, {"white", 0xFFFFFF}};
    auto it = m.find(n);
    return it == m.end() ? -1 : it->second;
}
std::string familyFor(const std::string& f) {
    std::string l = lower(f);
    if (l == "calibri") return "Carlito,Calibri";
    if (l == "cambria") return "Caladea,Cambria";
    if (l == "calibri light") return "Carlito,Calibri Light";
    if (l == "segoe ui" ) return "Open Sans,Segoe UI";
    return f;
}

RP parseRPr(xmlNodePtr n, const Ctx& c) {
    RP r;
    if (!n) return r;
    for (xmlNodePtr k = n->children; k; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        if (isEl(k, "b")) r.b = onoff(k);
        else if (isEl(k, "i")) r.i = onoff(k);
        else if (isEl(k, "u")) r.u = onoff(k);
        else if (isEl(k, "strike") || isEl(k, "dstrike")) r.s = onoff(k);
        else if (isEl(k, "caps")) r.caps = onoff(k);
        else if (isEl(k, "sz")) r.sz = num(at(k, "val")) / 2.0;
        else if (isEl(k, "color")) { std::string v = at(k, "val"); r.color = v == "auto" ? -1 : parseHex(v, -1); }
        else if (isEl(k, "highlight")) r.hl = hlColor(at(k, "val"));
        else if (isEl(k, "shd")) { std::string f = at(k, "fill"); if (f != "auto" && !f.empty() && !r.hl) { int v = parseHex(f, -1); if (v >= 0) r.hl = v; } }
        else if (isEl(k, "vertAlign")) { std::string v = at(k, "val"); r.vert = v == "superscript" ? 1 : v == "subscript" ? -1 : 0; }
        else if (isEl(k, "rFonts")) {
            std::string f = at(k, "ascii");
            if (f.empty()) f = at(k, "hAnsi");
            if (f.empty()) {
                std::string t = at(k, "asciiTheme");
                if (t.empty()) t = at(k, "hAnsiTheme");
                if (!t.empty()) f = t.find("major") == 0 ? c.themeMajor : c.themeMinor;
            }
            if (!f.empty()) r.font = familyFor(f);
        }
    }
    return r;
}

PP parsePPr(xmlNodePtr n) {
    PP p;
    if (!n) return p;
    for (xmlNodePtr k = n->children; k; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        if (isEl(k, "jc")) { std::string v = at(k, "val"); p.jc = v == "center" ? 1 : (v == "right" || v == "end") ? 2 : (v == "both" || v == "distribute") ? 3 : 0; }
        else if (isEl(k, "ind")) {
            std::string l = at(k, "left"); if (l.empty()) l = at(k, "start");
            std::string r = at(k, "right"); if (r.empty()) r = at(k, "end");
            if (!l.empty()) p.left = num(l) / 20;
            if (!r.empty()) p.right = num(r) / 20;
            if (hasAt(k, "hanging")) p.first = -num(at(k, "hanging")) / 20;
            else if (hasAt(k, "firstLine")) p.first = num(at(k, "firstLine")) / 20;
        } else if (isEl(k, "spacing")) {
            if (hasAt(k, "before")) p.before = num(at(k, "before")) / 20;
            else if (at(k, "beforeAutospacing") == "1") p.before = 14;
            if (hasAt(k, "after")) p.after = num(at(k, "after")) / 20;
            else if (at(k, "afterAutospacing") == "1") p.after = 14;
            if (hasAt(k, "line")) { p.line = num(at(k, "line")); p.lineAuto = at(k, "lineRule") == "auto" || at(k, "lineRule").empty(); }
        } else if (isEl(k, "numPr")) {
            if (xmlNodePtr a = kid(k, "numId")) p.numId = (int)num(at(a, "val"));
            if (xmlNodePtr a = kid(k, "ilvl")) p.ilvl = (int)num(at(a, "val"));
        } else if (isEl(k, "pageBreakBefore")) p.pbb = onoff(k);
        else if (isEl(k, "shd")) { std::string f = at(k, "fill"); if (f != "auto") { int v = parseHex(f, -1); if (v >= 0) p.shade = v; } }
        else if (isEl(k, "pBdr")) { if (xmlNodePtr b = kid(k, "bottom")) p.bbottom = at(b, "val") != "nil" && at(b, "val") != "none"; }
    }
    return p;
}

bool bordersOn(xmlNodePtr b) {
    if (!b) return false;
    for (xmlNodePtr k = b->children; k; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        std::string v = at(k, "val");
        if (!v.empty() && v != "nil" && v != "none") return true;
    }
    return false;
}

void loadStyles(Ctx& c) {
    if (!c.z.has("word/styles.xml")) return;
    XDoc x(c.z.read("word/styles.xml", 16u << 20, true));
    if (!x.ok()) return;
    if (xmlNodePtr dd = kid(x.root(), "docDefaults")) {
        if (xmlNodePtr rd = kid(dd, "rPrDefault")) c.defRp = parseRPr(kid(rd, "rPr"), c);
        if (xmlNodePtr pd = kid(dd, "pPrDefault")) c.defPp = parsePPr(kid(pd, "pPr"));
    }
    for (xmlNodePtr s = x.root()->children; s; s = s->next) {
        if (!isEl(s, "style")) continue;
        Style st;
        st.id = at(s, "styleId"); st.type = at(s, "type"); st.def = at(s, "default") == "1";
        if (xmlNodePtr n = kid(s, "name")) st.name = at(n, "val");
        if (xmlNodePtr n = kid(s, "basedOn")) st.based = at(n, "val");
        st.pp = parsePPr(kid(s, "pPr"));
        st.rp = parseRPr(kid(s, "rPr"), c);
        if (st.type == "table") {
            if (xmlNodePtr tp = kid(s, "tblPr")) st.borders = bordersOn(kid(tp, "tblBorders"));
            for (xmlNodePtr sp = s->children; sp; sp = sp->next)
                if (isEl(sp, "tblStylePr") && at(sp, "type") == "firstRow") {
                    if (xmlNodePtr tc = kid(sp, "tcPr")) { if (xmlNodePtr sh = kid(tc, "shd")) { int v = parseHex(at(sh, "fill"), -1); if (v >= 0) st.hdrShade = v; } }
                    RP rp = parseRPr(kid(sp, "rPr"), c);
                    st.hdrBold = rp.b && *rp.b;
                    if (xmlNodePtr tc = kid(sp, "tcPr")) if (bordersOn(kid(tc, "tcBorders"))) st.borders = true;
                }
        }
        if (st.type == "paragraph" && st.def) c.defaultParaStyle = st.id;
        c.styles[st.id] = std::move(st);
    }
}

void loadTheme(Ctx& c) {
    for (const char* n : {"word/theme/theme1.xml"}) {
        if (!c.z.has(n)) continue;
        XDoc x(c.z.read(n, 4u << 20, true));
        if (!x.ok()) continue;
        std::function<void(xmlNodePtr)> walk;
        for (xmlNodePtr a = x.root()->children; a; a = a->next) if (isEl(a, "themeElements"))
            if (xmlNodePtr fs = kid(a, "fontScheme")) {
                if (xmlNodePtr m = kid(fs, "majorFont")) if (xmlNodePtr l = kid(m, "latin")) c.themeMajor = familyFor(at(l, "typeface"));
                if (xmlNodePtr m = kid(fs, "minorFont")) if (xmlNodePtr l = kid(m, "latin")) c.themeMinor = familyFor(at(l, "typeface"));
            }
    }
}

void loadNumbering(Ctx& c) {
    if (!c.z.has("word/numbering.xml")) return;
    XDoc x(c.z.read("word/numbering.xml", 8u << 20, true));
    if (!x.ok()) return;
    for (xmlNodePtr a = x.root()->children; a; a = a->next) {
        if (isEl(a, "abstractNum")) {
            Abstract ab;
            for (xmlNodePtr l = a->children; l; l = l->next) if (isEl(l, "lvl")) {
                Lvl lv;
                int il = (int)num(at(l, "ilvl"));
                if (xmlNodePtr n = kid(l, "numFmt")) lv.fmt = at(n, "val");
                if (xmlNodePtr n = kid(l, "lvlText")) lv.text = at(n, "val");
                if (xmlNodePtr n = kid(l, "start")) lv.start = (int)num(at(n, "val"), 1);
                PP p = parsePPr(kid(l, "pPr"));
                lv.left = p.left.value_or(36.0 * (il + 1));
                lv.hang = p.first && *p.first < 0 ? -*p.first : 18;
                ab.lv[il] = lv;
            }
            c.abs[(int)num(at(a, "abstractNumId"))] = ab;
        } else if (isEl(a, "num")) {
            if (xmlNodePtr n = kid(a, "abstractNumId")) c.numToAbs[(int)num(at(a, "numId"))] = (int)num(at(n, "val"));
        }
    }
}

void loadRels(Ctx& c) {
    if (!c.z.has("word/_rels/document.xml.rels")) return;
    XDoc x(c.z.read("word/_rels/document.xml.rels", 2u << 20, true));
    if (!x.ok()) return;
    for (xmlNodePtr r = x.root()->children; r; r = r->next)
        if (isEl(r, "Relationship") && at(r, "TargetMode") != "External") c.rels[at(r, "Id")] = at(r, "Target");
}

std::string roman(int n, bool up) {
    static const char* R[] = {"m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i"};
    static const int V[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    std::string s;
    for (int i = 0; i < 13; ++i) while (n >= V[i]) { s += R[i]; n -= V[i]; }
    if (up) for (auto& c : s) c = toupper(c);
    return s;
}
std::string fmtNum(const std::string& f, int n) {
    if (f == "lowerLetter") return std::string(1, 'a' + (n - 1) % 26);
    if (f == "upperLetter") return std::string(1, 'A' + (n - 1) % 26);
    if (f == "lowerRoman") return roman(n, false);
    if (f == "upperRoman") return roman(n, true);
    return std::to_string(n);
}

// effective style chain
void applyStyle(const Ctx& c, const std::string& id, PP& pp, RP& rp, int depth = 0) {
    auto it = c.styles.find(id);
    if (it == c.styles.end() || depth > 12) return;
    if (!it->second.based.empty()) applyStyle(c, it->second.based, pp, rp, depth + 1);
    pp.over(it->second.pp);
    rp.over(it->second.rp);
}

std::shared_ptr<Surf> loadImageRel(Ctx& c, const std::string& rid) {
    auto it = c.rels.find(rid);
    if (it == c.rels.end() || c.imagesLoaded >= 6) return nullptr;
    std::string t = it->second;
    std::string path = !t.empty() && t[0] == '/' ? t.substr(1) : "word/" + t;
    // normalise ../
    size_t p;
    while ((p = path.find("/../")) != std::string::npos) { size_t q = path.rfind('/', p - 1); path.erase(q == std::string::npos ? 0 : q + 1, p + 4 - (q == std::string::npos ? 0 : q + 1)); }
    try {
        auto data = c.z.read(path, 24u << 20);
        Blob b = Blob::fromVector(std::move(data));
        ++c.imagesLoaded;
        return std::make_shared<Surf>(loadImageBlob(b, extOf(path), 900));
    } catch (const std::exception&) { return nullptr; }
}

xmlNodePtr findDesc(xmlNodePtr n, const char* l, int depth = 0) {
    if (!n || depth > 12) return nullptr;
    for (xmlNodePtr k = n->children; k; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        if (isEl(k, l)) return k;
        if (xmlNodePtr r = findDesc(k, l, depth + 1)) return r;
    }
    return nullptr;
}

struct ParaBuild {
    Para p;
    bool stop = false;   // page break inside paragraph
};

void walkRuns(Ctx& c, xmlNodePtr n, const RP& base, const RP& styleBase, ParaBuild& pb, int depth) {
    if (depth > 10) return;
    for (xmlNodePtr k = n->children; k && !pb.stop; k = k->next) {
        if (k->type != XML_ELEMENT_NODE) continue;
        if (isEl(k, "r")) {
            RP rp = base;
            if (xmlNodePtr rpr = kid(k, "rPr")) {
                if (xmlNodePtr rs = kid(rpr, "rStyle")) { PP dummy; applyStyle(c, at(rs, "val"), dummy, rp); }
                rp.over(parseRPr(rpr, c));
            }
            Run run;
            run.bold = rp.b.value_or(false); run.italic = rp.i.value_or(false); run.underline = rp.u.value_or(false); run.strike = rp.s.value_or(false);
            run.caps = rp.caps.value_or(false);
            run.size = rp.sz.value_or(0); run.color = rp.color.value_or(-1); run.bg = rp.hl.value_or(-1); run.vert = rp.vert.value_or(0);
            if (rp.font) run.font = *rp.font;
            auto flush = [&] { if (!run.text.empty()) { pb.p.runs.push_back(run); run.text.clear(); } };
            for (xmlNodePtr t = k->children; t && !pb.stop; t = t->next) {
                if (t->type != XML_ELEMENT_NODE) continue;
                if (isEl(t, "t")) run.text += textOf(t);
                else if (isEl(t, "tab")) run.text += "\t";
                else if (isEl(t, "br") || isEl(t, "cr")) {
                    if (at(t, "type") == "page") { flush(); pb.stop = true; pb.p.pageBreakAfter = true; }
                    else run.text += "\n";
                } else if (isEl(t, "noBreakHyphen")) run.text += "-";
                else if (isEl(t, "drawing") || isEl(t, "pict") || isEl(t, "AlternateContent") || isEl(t, "object")) {
                    InlineImage im;
                    xmlNodePtr blip = findDesc(t, "blip");
                    std::string rid = blip ? at(blip, "embed") : "";
                    if (rid.empty()) if (xmlNodePtr id = findDesc(t, "imagedata")) rid = at(id, "id");
                    if (!rid.empty()) {
                        im.img = loadImageRel(c, rid);
                        if (xmlNodePtr ex = findDesc(t, "extent")) { im.w = num(at(ex, "cx")) / 12700.0; im.h = num(at(ex, "cy")) / 12700.0; }
                        else if (xmlNodePtr sh = findDesc(t, "shape")) {
                            std::string st = at(sh, "style");
                            auto grab = [&](const char* key) { size_t i = st.find(key); return i == std::string::npos ? 0.0 : lengthPt(st.substr(i + strlen(key))); };
                            im.w = grab("width:"); im.h = grab("height:");
                        }
                        if (im.img) pb.p.images.push_back(im);
                    }
                }
            }
            flush();
        } else if (isEl(k, "hyperlink") || isEl(k, "ins") || isEl(k, "smartTag") || isEl(k, "fldSimple") || isEl(k, "sdt") || isEl(k, "sdtContent") ||
                   isEl(k, "customXml") || isEl(k, "moveTo")) {
            walkRuns(c, k, base, styleBase, pb, depth + 1);
        }
    }
}

Para buildPara(Ctx& c, xmlNodePtr p, const RP* tableRp = nullptr) {
    PP pp = c.defPp;
    RP rp = c.defRp;
    xmlNodePtr ppr = kid(p, "pPr");
    std::string sid = c.defaultParaStyle;
    if (ppr) if (xmlNodePtr ps = kid(ppr, "pStyle")) sid = at(ps, "val");
    applyStyle(c, sid, pp, rp);
    PP direct = parsePPr(ppr);
    // numbering from style or direct
    std::optional<int> numId = direct.numId ? direct.numId : pp.numId;
    std::optional<int> ilvl = direct.ilvl ? direct.ilvl : pp.ilvl;
    PP styleOnly = pp;
    pp.over(direct);
    if (ppr) if (xmlNodePtr mr = kid(ppr, "rPr")) rp.over(parseRPr(mr, c));   // paragraph mark formatting (size for empty lines)
    RP paraRp = rp;
    if (ppr) if (xmlNodePtr mr = kid(ppr, "rPr")) (void)mr;
    // runs must not inherit the paragraph-mark rPr: rebuild from style chain only
    RP runBase = c.defRp; { PP d; applyStyle(c, sid, d, runBase); }
    if (tableRp) runBase.over(*tableRp);

    ParaBuild pb;
    walkRuns(c, p, runBase, runBase, pb, 0);
    Para& out = pb.p;
    out.align = pp.jc.value_or(0);
    out.left = pp.left.value_or(0); out.right = pp.right.value_or(0); out.first = pp.first.value_or(0);
    out.before = pp.before.value_or(0); out.after = pp.after.value_or(0);
    if (pp.line) {
        if (pp.lineAuto.value_or(true)) out.lineMult = std::max(0.5, *pp.line / 240.0);
        else out.lineMult = 1.0;
    }
    out.markSize = paraRp.sz.value_or(10.0);
    if (pp.shade) out.shade = *pp.shade;
    out.borderBottom = pp.bbottom.value_or(false);
    out.pageBreakBefore = pp.pbb.value_or(false);
    if (ppr) if (xmlNodePtr sp = kid(ppr, "sectPr")) {
        xmlNodePtr ty = kid(sp, "type");
        if (!ty || at(ty, "val") != "continuous") out.pageBreakAfter = true;
    }
    // list marker
    if (numId && *numId > 0) {
        auto na = c.numToAbs.find(*numId);
        if (na != c.numToAbs.end()) {
            Abstract& ab = c.abs[na->second];
            int lvl = std::min(8, std::max(0, ilvl.value_or(0)));
            auto lv = ab.lv.find(lvl);
            if (lv != ab.lv.end()) {
                auto& cnt = c.counters[na->second];
                cnt.resize(9, 0);
                if (cnt[lvl] == 0) cnt[lvl] = lv->second.start; else ++cnt[lvl];
                for (int j = lvl + 1; j < 9; ++j) cnt[j] = 0;
                std::string m;
                if (lv->second.fmt == "bullet" || lv->second.fmt == "none") m = lv->second.fmt == "none" ? "" : (lvl == 0 ? "\xE2\x80\xA2" : lvl == 1 ? "\xE2\x97\xA6" : "\xE2\x96\xAA");
                else {
                    std::string t = lv->second.text;
                    for (int j = 0; j <= lvl; ++j) {
                        std::string ph = "%" + std::to_string(j + 1);
                        size_t pos = t.find(ph);
                        if (pos != std::string::npos) {
                            auto l2 = ab.lv.find(j);
                            t.replace(pos, ph.size(), fmtNum(l2 != ab.lv.end() ? l2->second.fmt : "decimal", std::max(1, cnt[j])));
                        }
                    }
                    m = t;
                }
                if (!m.empty()) {
                    out.bullet = m;
                    double left = direct.left ? *direct.left : (styleOnly.left && styleOnly.numId ? *styleOnly.left : lv->second.left);
                    double hang = lv->second.hang;
                    out.left = left; out.first = 0; out.bulletX = -hang;
                    if (direct.first && *direct.first < 0) out.bulletX = *direct.first;
                }
            }
        }
    }
    return out;
}

}  // namespace

bool readDocx(const Zip& z, Doc& d) {
    if (!z.has("word/document.xml")) return false;
    Ctx c{z};
    loadTheme(c);
    loadStyles(c);
    loadNumbering(c);
    loadRels(c);
    std::vector<uint8_t> xml = z.read("word/document.xml", 6u << 20, true);
    XDoc x(xml);
    if (!x.ok()) return false;
    xmlNodePtr body = kid(x.root(), "body");
    if (!body) return false;
    d.font = c.themeMinor.empty() ? "Carlito,Liberation Sans" : c.themeMinor;
    if (c.defRp.font) d.font = *c.defRp.font;
    d.fontSize = c.defRp.sz.value_or(10);
    d.badge = "docx";
    // first section geometry
    if (xmlNodePtr sp = findDesc(body, "sectPr")) {
        if (xmlNodePtr sz = kid(sp, "pgSz")) {
            double w = num(at(sz, "w")) / 20, h = num(at(sz, "h")) / 20;
            if (w > 100 && h > 100 && w < 3000 && h < 3000) { d.pw = w; d.ph = h; }
        }
        if (xmlNodePtr m = kid(sp, "pgMar")) {
            auto g = [&](const char* k, double def) { double v = num(at(m, k), -1); return v >= 0 ? v / 20 : def; };
            d.mt = std::min(g("top", 72), d.ph * 0.3); d.mb = std::min(g("bottom", 72), d.ph * 0.3);
            d.ml = std::min(g("left", 72), d.pw * 0.3); d.mr = std::min(g("right", 72), d.pw * 0.3);
        }
    }
    size_t chars = 0; int blocks = 0;
    bool stop = false;
    std::function<void(xmlNodePtr)> handle = [&](xmlNodePtr n) {
        for (xmlNodePtr k = n->children; k && !stop; k = k->next) {
            if (k->type != XML_ELEMENT_NODE) continue;
            if (isEl(k, "p")) {
                Para p = buildPara(c, k);
                for (auto& r : p.runs) chars += r.text.size();
                bool brk = p.pageBreakAfter;
                bool pbb = p.pageBreakBefore && !d.blocks.empty();
                if (pbb) { stop = true; break; }
                d.add(std::move(p));
                ++blocks;
                if (brk) stop = true;
            } else if (isEl(k, "tbl")) {
                auto t = std::make_shared<Table>();
                xmlNodePtr tp = kid(k, "tblPr");
                std::string sid; if (tp) if (xmlNodePtr ts = kid(tp, "tblStyle")) sid = at(ts, "val");
                bool borders = false;
                auto sit = c.styles.find(sid);
                RP tblRp;
                if (sit != c.styles.end()) { borders = sit->second.borders; t->headerShade = sit->second.hdrShade; t->headerBold = sit->second.hdrBold; }
                if (tp) if (xmlNodePtr tb = kid(tp, "tblBorders")) borders = bordersOn(tb);
                bool firstRowLook = true;
                if (tp) if (xmlNodePtr lk = kid(tp, "tblLook")) firstRowLook = at(lk, "firstRow") != "0" || hasAt(lk, "val");
                if (!firstRowLook) { t->headerShade = -1; t->headerBold = false; }
                t->borders = borders;
                if (xmlNodePtr g = kid(k, "tblGrid")) for (xmlNodePtr gc = g->children; gc; gc = gc->next) if (isEl(gc, "gridCol")) t->colw.push_back(num(at(gc, "w")) / 20);
                int rows = 0;
                for (xmlNodePtr tr = k->children; tr && rows < 60; tr = tr->next) {
                    if (!isEl(tr, "tr")) continue;
                    ++rows;
                    std::vector<Cell> row;
                    for (xmlNodePtr tc = tr->children; tc; tc = tc->next) {
                        if (!isEl(tc, "tc")) continue;
                        Cell cell;
                        if (xmlNodePtr pr = kid(tc, "tcPr")) {
                            if (xmlNodePtr gs = kid(pr, "gridSpan")) cell.span = std::max(1, (int)num(at(gs, "val"), 1));
                            if (xmlNodePtr sh = kid(pr, "shd")) { int v = parseHex(at(sh, "fill"), -1); if (v >= 0) cell.shade = v; }
                            if (!borders && kid(pr, "tcBorders") && bordersOn(kid(pr, "tcBorders"))) t->borders = true;
                        }
                        for (xmlNodePtr cp = tc->children; cp; cp = cp->next) if (isEl(cp, "p")) cell.paras.push_back(buildPara(c, cp));
                        row.push_back(std::move(cell));
                    }
                    t->rows.push_back(std::move(row));
                }
                Block b; b.isTable = true; b.table = t;
                d.blocks.push_back(std::move(b));
                ++blocks;
            } else if (isEl(k, "sdt")) {
                if (xmlNodePtr sc = kid(k, "sdtContent")) handle(sc);
            } else if (isEl(k, "AlternateContent")) {
                if (xmlNodePtr ch = kid(k, "Choice")) handle(ch);
            }
            if (chars > 15000 || blocks > 260) stop = true;
        }
    };
    handle(body);
    return true;
}

}  // namespace pt
