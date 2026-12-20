// RTF first-page reader (control words, fonts, colours, tables, embedded PNG/JPEG pictures).
#include "office.h"
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace pt {
namespace {

struct St {
    bool b = false, i = false, u = false, s = false, caps = false;
    double sz = 12;
    int color = -1, bg = -1, font = -1, vert = 0;
    int align = 0;
    double li = 0, ri = 0, fi = 0, sb = 0, sa = 0;
    int uc = 1;
    bool skip = false, intbl = false;
    int dest = 0;   // 1 fonttbl 2 colortbl 3 pict
};

std::string fam(const std::string& f) {
    std::string l = lower(f);
    if (l == "calibri") return "Carlito,Calibri";
    if (l == "cambria") return "Caladea,Cambria";
    return f;
}

int cpForCharset(int cs, int def) {
    switch (cs) {
        case 238: return 1250; case 204: return 1251; case 161: return 1253; case 162: return 1254; case 177: return 1255; case 178: return 1256;
        case 186: return 1257; case 163: return 1258; case 128: return 932; case 134: return 936; case 129: return 949; case 136: return 950; case 222: return 874;
        default: return def;
    }
}

struct Parser {
    const uint8_t* p; size_t n; size_t pos = 0;
    Doc& d;
    std::vector<St> stack;
    std::vector<std::string> fontNames;
    std::vector<int> fontCs;
    std::vector<int> colors;
    int curFontDef = -1;
    std::string fontBuf;
    int cr = 0, cg = 0, cb = 0; bool haveRgb = false;
    int ansicpg = 1252, deff = 0;
    Para cur;
    bool inRow = false;
    std::vector<Cell> row;
    std::vector<Cell> cellsDone;
    std::vector<Para> cellParas;
    std::shared_ptr<Table> table;
    std::vector<double> cellx;
    bool borders = false, defRowDef = false;
    std::string pend;      // pending ANSI bytes
    int skipChars = 0;
    std::string pictHex; bool pictPng = false, pictJpg = false; double pictW = 0, pictH = 0; double pictSx = 100, pictSy = 100;
    size_t chars = 0; bool stop = false; int images = 0;
    bool sawPaper = false; double pw = 0, ph = 0;

    Parser(const Blob& b, Doc& dd) : p(b.p), n(b.n), d(dd) { stack.push_back(St{}); }

    St& st() { return stack.back(); }
    int codepage() { St& s = st(); if (s.font >= 0 && s.font < (int)fontCs.size()) return cpForCharset(fontCs[s.font], ansicpg); return ansicpg; }

    void flushPend() {
        if (pend.empty()) return;
        std::string cp = "CP" + std::to_string(codepage());
        std::string u = (codepage() == 1252 && false) ? pend : toUtf8(pend, cp.c_str());
        pend.clear();
        addText(u);
    }
    void addText(const std::string& t) {
        if (t.empty() || st().skip) return;
        St& s = st();
        if (s.dest == 1) { fontBuf += t; return; }
        if (s.dest != 0) return;
        if (skipChars > 0) { skipChars--; return; }
        Run r;
        r.bold = s.b; r.italic = s.i; r.underline = s.u; r.strike = s.s; r.caps = s.caps; r.size = s.sz; r.color = s.color; r.bg = s.bg; r.vert = s.vert;
        if (s.font >= 0 && s.font < (int)fontNames.size() && !fontNames[s.font].empty()) r.font = fam(fontNames[s.font]);
        r.text = t;
        chars += t.size();
        if (!cur.runs.empty()) {
            Run& l = cur.runs.back();
            if (l.bold == r.bold && l.italic == r.italic && l.underline == r.underline && l.strike == r.strike && l.size == r.size && l.color == r.color &&
                l.bg == r.bg && l.font == r.font && l.vert == r.vert && l.caps == r.caps) { l.text += t; return; }
        }
        cur.runs.push_back(r);
    }
    void paraProps() {
        St& s = st();
        cur.align = s.align; cur.left = s.li / 20; cur.right = s.ri / 20; cur.first = s.fi / 20; cur.before = s.sb / 20; cur.after = s.sa / 20;
    }
    void flushTable() {
        if (table && !table->rows.empty()) { Block b; b.isTable = true; b.table = table; b.table->borders = borders; d.blocks.push_back(std::move(b)); }
        table.reset(); borders = false;
    }
    void endPara() {
        flushPend();
        paraProps();
        // bullets produced by Word's \pntext/\listtext arrive as text starting with a bullet char; keep as is
        cur.markSize = st().sz;
        if (st().intbl || inRow) { cellParas.push_back(std::move(cur)); }
        else {
            flushTable();
            d.add(std::move(cur));
        }
        cur = Para();
        if (chars > 15000 || d.blocks.size() > 260) stop = true;
    }
    void endCell() {
        flushPend();
        if (!cur.runs.empty() || !cur.images.empty()) { paraProps(); cellParas.push_back(std::move(cur)); cur = Para(); }
        Cell c; c.paras = std::move(cellParas); cellParas.clear();
        row.push_back(std::move(c));
    }
    void endRow() {
        if (!table) table = std::make_shared<Table>();
        // widths from cellx
        if (table->colw.empty() && !cellx.empty()) {
            double prev = 0;
            for (double x : cellx) { table->colw.push_back((x - prev) / 20); prev = x; }
        }
        if (row.size() > cellx.size() && !cellx.empty()) {}
        table->rows.push_back(std::move(row));
        row.clear(); inRow = false; cellParas.clear();
        if (table->rows.size() > 60) stop = true;
    }
    void finishPict() {
        if (!(pictPng || pictJpg) || pictHex.empty() || images >= 6) { pictHex.clear(); return; }
        std::vector<uint8_t> data;
        auto hv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        int hi = -1;
        for (char c : pictHex) { int v = hv(c); if (v < 0) continue; if (hi < 0) hi = v; else { data.push_back(hi * 16 + v); hi = -1; } }
        pictHex.clear();
        try {
            Blob b = Blob::fromVector(std::move(data));
            InlineImage im;
            im.img = std::make_shared<Surf>(loadImageBlob(b, pictPng ? "png" : "jpg", 900));
            im.w = pictW / 20 * pictSx / 100; im.h = pictH / 20 * pictSy / 100;
            ++images;
            cur.images.push_back(im);
        } catch (const std::exception&) {}
    }

    void control(const std::string& w, bool hasN, long nv, bool starred) {
        St& s = st();
        static const std::set<std::string> skipDest = {"stylesheet", "info", "header", "headerl", "headerr", "headerf", "footer", "footerl", "footerr", "footerf",
            "footnote", "pn", "listtable", "listoverridetable", "revtbl", "rsidtbl", "generator", "themedata", "colorschememapping", "latentstyles", "datastore",
            "xmlnstbl", "mmathPr", "fldinst", "bkmkstart", "bkmkend", "object", "private", "userprops", "wgrffmtfilter", "falt", "panose", "fchars", "lchars",
            "template", "defchp", "defpap", "nonshppict", "shpinst", "sp", "pgdsctbl", "listlevel", "levelnumbers", "leveltext", "ftnsep", "ftnsepc", "aftnsep",
            "aftnsepc", "title", "subject", "author", "operator", "keywords", "comment", "doccomm", "company", "manager", "category", "hlinkbase", "txfieldtext",
            "formfield", "fonttbl_extra", "factoidname", "parprops", "oldcprops", "oldpprops", "oldtprops", "oldsprops", "tc", "tcn", "xe", "txe", "rxe", "bxe", "ixe", "pxe", "ind", "result_skip"};
        if (justOpened) {
            justOpened = false;
            if (w == "fonttbl") { s.dest = 1; return; }
            if (w == "colortbl") { s.dest = 2; haveRgb = false; cr = cg = cb = 0; return; }
            if (w == "pict") { s.dest = 3; pictPng = pictJpg = false; pictHex.clear(); pictW = pictH = 0; pictSx = pictSy = 100; return; }
            if (skipDest.count(w)) { s.skip = true; return; }
            if (starred && w != "shppict") { s.skip = true; return; }
        }
        if (s.skip) return;
        if (w == "fonttbl") { s.dest = 1; return; }
        if (s.dest == 3) {
            if (w == "pngblip") pictPng = true; else if (w == "jpegblip") pictJpg = true;
            else if (w == "picwgoal") pictW = nv; else if (w == "pichgoal") pictH = nv;
            else if (w == "picscalex") pictSx = nv; else if (w == "picscaley") pictSy = nv;
            return;
        }
        if (s.dest == 2) {
            if (w == "red") { cr = nv; haveRgb = true; } else if (w == "green") cg = nv; else if (w == "blue") cb = nv;
            return;
        }
        if (s.dest == 1) {
            if (w == "f") { curFontDef = (int)nv; if ((int)fontNames.size() <= nv && nv < 4096) { fontNames.resize(nv + 1); fontCs.resize(nv + 1, -1); } fontBuf.clear(); }
            else if (w == "fcharset" && curFontDef >= 0 && curFontDef < (int)fontCs.size()) fontCs[curFontDef] = (int)nv;
            return;
        }
        if (w == "ansicpg") { ansicpg = (int)nv; return; }
        if (w == "deff") { deff = (int)nv; s.font = deff; return; }
        if (w == "paperw") { pw = nv / 20.0; sawPaper = true; return; }
        if (w == "paperh") { ph = nv / 20.0; return; }
        if (w == "margl") { d.ml = nv / 20.0; return; }
        if (w == "margr") { d.mr = nv / 20.0; return; }
        if (w == "margt") { d.mt = nv / 20.0; return; }
        if (w == "margb") { d.mb = nv / 20.0; return; }
        if (w == "landscape") return;
        flushPendIfNeeded(w);
        if (w == "par" || w == "sect") { endPara(); return; }
        if (w == "pard") { s.align = 0; s.li = s.ri = s.fi = s.sb = s.sa = 0; s.intbl = false; return; }
        if (w == "plain") { s.b = s.i = s.u = s.s = s.caps = false; s.sz = 12; s.color = -1; s.bg = -1; s.vert = 0; s.font = deff; return; }
        if (w == "b") s.b = !hasN || nv != 0; else if (w == "i") s.i = !hasN || nv != 0;
        else if (w == "ul" || w == "uld" || w == "uldb" || w == "ulw") s.u = !hasN || nv != 0; else if (w == "ulnone") s.u = false;
        else if (w == "strike") s.s = !hasN || nv != 0; else if (w == "caps") s.caps = !hasN || nv != 0;
        else if (w == "fs") s.sz = std::max(1.0, nv / 2.0);
        else if (w == "cf") s.color = (nv >= 0 && nv < (long)colors.size()) ? colors[nv] : -1;
        else if (w == "highlight" || w == "cb") s.bg = (nv >= 0 && nv < (long)colors.size()) ? colors[nv] : -1;
        else if (w == "f") s.font = (int)nv;
        else if (w == "super") s.vert = 1; else if (w == "sub") s.vert = -1; else if (w == "nosupersub") s.vert = 0;
        else if (w == "qc") s.align = 1; else if (w == "qr") s.align = 2; else if (w == "qj") s.align = 3; else if (w == "ql") s.align = 0;
        else if (w == "li" || w == "culi") s.li = nv; else if (w == "ri") s.ri = nv; else if (w == "fi") s.fi = nv; else if (w == "sb") s.sb = nv; else if (w == "sa") s.sa = nv;
        else if (w == "uc") s.uc = (int)nv;
        else if (w == "u") {
            long cp = nv < 0 ? nv + 65536 : nv;
            if (cp >= 0xD800 && cp < 0xDC00) { hiSur = (uint32_t)cp; }
            else {
                uint32_t c = (uint32_t)cp;
                if (cp >= 0xDC00 && cp < 0xE000 && hiSur) { c = 0x10000 + ((hiSur - 0xD800) << 10) + (cp - 0xDC00); hiSur = 0; }
                std::string o; appendUtf8(o, c >= 0xF000 && c <= 0xF0FF ? (c == 0xF0B7 ? 0x2022 : c - 0xF000) : c);
                addText(o);
            }
            skipChars = s.uc;
        }
        else if (w == "tab") addText("\t");
        else if (w == "line") addText("\n");
        else if (w == "emdash") addText("\xE2\x80\x94"); else if (w == "endash") addText("\xE2\x80\x93"); else if (w == "bullet") addText("\xE2\x80\xA2");
        else if (w == "lquote") addText("\xE2\x80\x98"); else if (w == "rquote") addText("\xE2\x80\x99");
        else if (w == "ldblquote") addText("\xE2\x80\x9C"); else if (w == "rdblquote") addText("\xE2\x80\x9D");
        else if (w == "enspace" || w == "emspace" || w == "qmspace") addText(" ");
        else if (w == "page") { endPara(); d.blocks.back().para.pageBreakAfter = true; stop = true; }
        else if (w == "intbl") s.intbl = true;
        else if (w == "trowd") { inRow = true; cellx.clear(); row.clear(); cellParas.clear(); defRowDef = true; s.intbl = true; }
        else if (w == "cellx") cellx.push_back((double)nv);
        else if (w == "brdrs" || w == "brdrdb" || w == "brdrth") { if (defRowDef) borders = true; }
        else if (w == "cell") endCell();
        else if (w == "row") { endRow(); defRowDef = false; }
        else if (w == "nestcell" || w == "nestrow") {}
    }
    void flushPendIfNeeded(const std::string& w) { if (w != "u" && !pend.empty()) flushPend(); }

    bool justOpened = false;
    uint32_t hiSur = 0;

    void run() {
        bool starred = false;
        while (pos < n && !stop) {
            uint8_t c = p[pos];
            if (c == '{') {
                flushPend();
                stack.push_back(stack.back());
                if (stack.size() > 200) throw Fail("rtf nesting");
                justOpened = true; starred = false;
                ++pos;
            } else if (c == '}') {
                flushPend();
                St top = stack.back();
                if (top.dest == 3) finishPict();
                if (stack.size() > 1) stack.pop_back();
                justOpened = false;
                ++pos;
            } else if (c == '\\') {
                ++pos;
                if (pos >= n) break;
                uint8_t k = p[pos];
                if (isalpha(k)) {
                    size_t s = pos;
                    while (pos < n && isalpha(p[pos])) ++pos;
                    std::string w((const char*)p + s, pos - s);
                    bool hasN = false; long nv = 0;
                    bool neg = false;
                    if (pos < n && p[pos] == '-') { neg = true; ++pos; }
                    size_t ds = pos;
                    while (pos < n && isdigit(p[pos]) && pos - ds < 10) ++pos;
                    if (pos > ds) { hasN = true; nv = strtol(std::string((const char*)p + ds, pos - ds).c_str(), nullptr, 10); if (neg) nv = -nv; }
                    else if (neg) --pos;
                    if (pos < n && p[pos] == ' ') ++pos;
                    bool wasJust = justOpened;
                    control(w, hasN, nv, starred);
                    if (wasJust) justOpened = false;
                    starred = false;
                } else {
                    ++pos;
                    if (k == '*') { starred = true; /* keep justOpened for the next word */ continue; }
                    justOpened = false;
                    if (st().skip) { if (k == '\'') pos = std::min(n, pos + 2); continue; }
                    if (k == '\'') {
                        if (pos + 1 < n) {
                            auto hv = [](uint8_t c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0; };
                            uint8_t v = hv(p[pos]) * 16 + hv(p[pos + 1]);
                            pos += 2;
                            if (skipChars > 0) { skipChars--; continue; }
                            if (st().dest == 0 || st().dest == 1) { if (v == 0xB7 && st().dest == 0 && cur.runs.empty()) addText("\xE2\x80\xA2"); else pend += (char)v; }
                        }
                    } else if (k == '~') addText("\xC2\xA0");
                    else if (k == '_') addText("\xE2\x80\x91");
                    else if (k == '\\' || k == '{' || k == '}') addText(std::string(1, (char)k));
                    else if (k == '\n' || k == '\r') endPara();
                }
            } else if (c == '\r' || c == '\n') {
                ++pos;
            } else {
                // plain text run
                size_t s = pos;
                while (pos < n && p[pos] != '\\' && p[pos] != '{' && p[pos] != '}' && p[pos] != '\r' && p[pos] != '\n') ++pos;
                justOpened = false;
                St& t = st();
                if (t.skip) continue;
                if (t.dest == 3) { pictHex.append((const char*)p + s, std::min<size_t>(pos - s, 8u << 20)); continue; }
                if (t.dest == 2) {
                    for (size_t i = s; i < pos; ++i) if (p[i] == ';') { colors.push_back(haveRgb ? (cr << 16 | cg << 8 | cb) : -1); haveRgb = false; cr = cg = cb = 0; }
                    continue;
                }
                if (t.dest == 1) {
                    for (size_t i = s; i < pos; ++i) {
                        if (p[i] == ';') {
                            if (curFontDef >= 0 && curFontDef < (int)fontNames.size()) fontNames[curFontDef] = fontBuf;
                            fontBuf.clear();
                        } else fontBuf += (char)p[i];
                    }
                    continue;
                }
                std::string txt((const char*)p + s, pos - s);
                // text between control words uses the current ANSI code page
                for (char ch : txt) {
                    if (skipChars > 0) { skipChars--; continue; }
                    pend += ch;
                }
            }
        }
        flushPend();
        if (!cur.runs.empty() || !cur.images.empty()) endPara();
        flushTable();
    }
};

}  // namespace

bool readRtf(const Blob& b, Doc& d) {
    if (b.n < 6 || memcmp(b.p, "{\\rtf", 5) != 0) return false;
    Blob head; head.p = b.p; head.n = std::min<size_t>(b.n, 24u << 20);
    d.font = "Carlito,Liberation Serif";
    d.fontSize = 12;
    d.badge = "rtf";
    d.mt = d.mb = d.ml = d.mr = 72;
    Parser ps(head, d);
    ps.run();
    if (ps.sawPaper && ps.pw > 100 && ps.ph > 100) { d.pw = ps.pw; d.ph = ps.ph; }
    d.ml = std::min(d.ml, d.pw * 0.3); d.mr = std::min(d.mr, d.pw * 0.3); d.mt = std::min(d.mt, d.ph * 0.3); d.mb = std::min(d.mb, d.ph * 0.3);
    return true;
}

}  // namespace pt
