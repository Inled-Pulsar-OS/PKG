// Office dispatch: embedded thumbnails, optional LibreOffice, built-in renderers, spreadsheets, slides.
#include "office.h"
#include "pdf.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <unistd.h>

namespace pt {

// ---------------------------------------------------------------- grid (spreadsheet / csv) page
void gridDoc(Doc& d, const std::vector<std::vector<std::string>>& rows, const std::string& badge, int color) {
    d.pw = 595.3; d.ph = 841.9; d.ml = d.mr = 28; d.mt = d.mb = 32;
    d.font = "Carlito,Liberation Sans"; d.fontSize = 11;
    d.badge = badge; d.badgeColor = color;
    size_t ncols = 0;
    for (auto& r : rows) ncols = std::max(ncols, r.size());
    ncols = std::min<size_t>(ncols, 14);
    if (!ncols) return;
    auto t = std::make_shared<Table>();
    t->borders = true; t->headerShade = 0xE9EEF5; t->headerBold = true;
    std::vector<double> w(ncols, 48);
    size_t nrows = 0;
    for (auto& r : rows) {
        if (nrows++ >= 70) break;
        std::vector<Cell> row;
        for (size_t c = 0; c < ncols; ++c) {
            std::string s = c < r.size() ? r[c] : "";
            if (s.size() > 60) { s.resize(60); while (!s.empty() && !utf8Valid(s)) s.pop_back(); }
            for (auto& ch : s) if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
            Cell cell; Para p; Run run; run.text = s; p.runs.push_back(run); p.markSize = d.fontSize;
            cell.paras.push_back(p);
            w[c] = std::max(w[c], std::min<double>(150, s.size() * 5.6 + 14));
            row.push_back(std::move(cell));
        }
        t->rows.push_back(std::move(row));
    }
    t->colw = w;
    Block b; b.isTable = true; b.table = t;
    d.blocks.push_back(std::move(b));
}

bool readCsv(const Blob& b, Doc& d, char delim) {
    std::string txt((const char*)b.p, std::min<size_t>(b.n, 256 * 1024));
    if (!utf8Valid(txt)) txt = toUtf8(txt, "CP1252");
    if (txt.size() >= 3 && (uint8_t)txt[0] == 0xEF) txt.erase(0, 3);
    if (!delim) {
        size_t e = txt.find('\n');
        std::string l = txt.substr(0, e);
        size_t c = std::count(l.begin(), l.end(), ','), s = std::count(l.begin(), l.end(), ';'), t = std::count(l.begin(), l.end(), '\t');
        delim = (t >= c && t >= s && t) ? '\t' : (s > c ? ';' : ',');
    }
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row; std::string f; bool q = false;
    for (size_t i = 0; i < txt.size() && rows.size() < 70; ++i) {
        char ch = txt[i];
        if (q) { if (ch == '"') { if (i + 1 < txt.size() && txt[i + 1] == '"') { f += '"'; ++i; } else q = false; } else f += ch; }
        else if (ch == '"' && f.empty()) q = true;
        else if (ch == delim) { row.push_back(f); f.clear(); }
        else if (ch == '\n' || ch == '\r') { if (ch == '\r' && i + 1 < txt.size() && txt[i + 1] == '\n') ++i; row.push_back(f); f.clear(); if (!(row.size() == 1 && row[0].empty())) rows.push_back(row); row.clear(); }
        else f += ch;
    }
    if (!f.empty() || !row.empty()) { row.push_back(f); rows.push_back(row); }
    if (rows.empty()) return false;
    gridDoc(d, rows, delim == '\t' ? "tsv" : "csv", 0x2E8B57);
    return true;
}

// ---------------------------------------------------------------- xlsx
static std::string normPath(const std::string& base, const std::string& target) {
    std::string p = (!target.empty() && target[0] == '/') ? target.substr(1) : base + target;
    std::vector<std::string> parts; size_t i = 0;
    while (i <= p.size()) { size_t j = p.find('/', i); if (j == std::string::npos) j = p.size(); std::string s = p.substr(i, j - i); if (s == "..") { if (!parts.empty()) parts.pop_back(); } else if (!s.empty() && s != ".") parts.push_back(s); i = j + 1; }
    std::string o; for (auto& s : parts) { if (!o.empty()) o += '/'; o += s; }
    return o;
}
static std::map<std::string, std::string> relsOf(const Zip& z, const std::string& path) {
    std::map<std::string, std::string> m;
    if (!z.has(path)) return m;
    XDoc x(z.read(path, 2u << 20, true));
    if (!x.ok()) return m;
    for (xmlNodePtr r = x.root()->children; r; r = r->next) if (isEl(r, "Relationship")) m[at(r, "Id")] = at(r, "Target");
    return m;
}

bool readXlsx(const Zip& z, Doc& d) {
    if (!z.has("xl/workbook.xml")) return false;
    std::string sheetPath = "xl/worksheets/sheet1.xml";
    {
        XDoc wb(z.read("xl/workbook.xml", 4u << 20, true));
        auto rels = relsOf(z, "xl/_rels/workbook.xml.rels");
        if (wb.ok()) if (xmlNodePtr ss = kid(wb.root(), "sheets")) if (xmlNodePtr s = kid(ss, "sheet")) {
            auto it = rels.find(at(s, "id"));
            if (it != rels.end()) sheetPath = normPath("xl/", it->second);
        }
    }
    if (!z.has(sheetPath)) return false;
    std::vector<std::string> sst;
    if (z.has("xl/sharedStrings.xml")) {
        XDoc sx(z.read("xl/sharedStrings.xml", 3u << 20, true));
        if (sx.ok()) for (xmlNodePtr si = sx.root()->children; si && sst.size() < 5000; si = si->next) if (isEl(si, "si")) {
            std::string s;
            std::function<void(xmlNodePtr)> w = [&](xmlNodePtr n) { for (xmlNodePtr k = n->children; k; k = k->next) { if (isEl(k, "t")) s += textOf(k); else if (isEl(k, "r")) w(k); } };
            w(si);
            sst.push_back(s);
        }
    }
    XDoc x(z.read(sheetPath, 6u << 20, true));
    if (!x.ok()) return false;
    xmlNodePtr sd = kid(x.root(), "sheetData");
    if (!sd) return false;
    std::vector<std::vector<std::string>> rows;
    int lastRow = 0;
    for (xmlNodePtr r = sd->children; r && rows.size() < 70; r = r->next) {
        if (!isEl(r, "row")) continue;
        int ri = (int)num(at(r, "r"), lastRow + 1);
        if (ri - lastRow > 3) ri = lastRow + 1;
        while ((int)rows.size() < ri - 1) rows.emplace_back();
        lastRow = ri;
        std::vector<std::string> row;
        for (xmlNodePtr c = r->children; c; c = c->next) {
            if (!isEl(c, "c")) continue;
            std::string ref = at(c, "r");
            int col = 0;
            for (char ch : ref) { if (isalpha((unsigned char)ch)) col = col * 26 + (toupper(ch) - 'A' + 1); else break; }
            col = std::max(0, col - 1);
            if (col > 40) continue;
            std::string t = at(c, "t"), v;
            if (xmlNodePtr vn = kid(c, "v")) v = textOf(vn);
            if (t == "s") { size_t k = (size_t)num(v, -1); v = k < sst.size() ? sst[k] : ""; }
            else if (t == "inlineStr") { if (xmlNodePtr is = kid(c, "is")) v = textOf(is); }
            else if (t == "b") v = v == "1" ? "TRUE" : "FALSE";
            else if (t.empty() || t == "n") { double dv = num(v, NAN); if (!std::isnan(dv)) { char buf[48]; if (dv == std::floor(dv) && std::fabs(dv) < 1e12) snprintf(buf, sizeof buf, "%.0f", dv); else snprintf(buf, sizeof buf, "%.4g", dv); v = buf; } }
            while ((int)row.size() < col) row.emplace_back();
            row.push_back(v);
        }
        rows.push_back(std::move(row));
    }
    gridDoc(d, rows, "xlsx", 0x1D6F42);
    return true;
}

// ---------------------------------------------------------------- pptx
Surf renderPptx(const Zip& z, int maxdim) {
    if (!z.has("ppt/presentation.xml")) throw Fail("pptx");
    XDoc pr(z.read("ppt/presentation.xml", 4u << 20, true));
    if (!pr.ok()) throw Fail("pptx xml");
    double W = 720, H = 405;
    if (xmlNodePtr sz = kid(pr.root(), "sldSz")) { W = num(at(sz, "cx"), 9144000) / 12700; H = num(at(sz, "cy"), 5143500) / 12700; }
    auto prels = relsOf(z, "ppt/_rels/presentation.xml.rels");
    std::string slide = "ppt/slides/slide1.xml";
    if (xmlNodePtr l = kid(pr.root(), "sldIdLst")) if (xmlNodePtr s = kid(l, "sldId")) { auto it = prels.find(at(s, "id")); if (it != prels.end()) slide = normPath("ppt/", it->second); }
    if (!z.has(slide)) throw Fail("pptx: no slide");
    XDoc sx(z.read(slide, 4u << 20, true));
    if (!sx.ok()) throw Fail("pptx slide xml");
    std::string dir = slide.substr(0, slide.rfind('/') + 1);
    auto srels = relsOf(z, dir + "_rels/" + baseName(slide) + ".rels");
    int bg = 0xFFFFFF;
    xmlNodePtr csld = kid(sx.root(), "cSld");
    if (csld) if (xmlNodePtr b = kid(csld, "bg")) if (xmlNodePtr bp = kid(b, "bgPr")) if (xmlNodePtr sf = kid(bp, "solidFill")) if (xmlNodePtr c = kid(sf, "srgbClr")) { int v = parseHex(at(c, "val"), -1); if (v >= 0) bg = v; }
    std::vector<SlideBox> boxes;
    int images = 0;
    std::function<void(xmlNodePtr)> walk = [&](xmlNodePtr tree) {
        for (xmlNodePtr n = tree->children; n; n = n->next) {
            if (isEl(n, "grpSp")) { walk(n); continue; }
            bool isSp = isEl(n, "sp"), isPic = isEl(n, "pic");
            if (!isSp && !isPic) continue;
            SlideBox b;
            std::string phType;
            bool hasX = false;
            xmlNodePtr sp = kid(n, "spPr");
            if (sp) if (xmlNodePtr xf = kid(sp, "xfrm")) {
                xmlNodePtr off = kid(xf, "off"), ext = kid(xf, "ext");
                if (off && ext) { b.x = num(at(off, "x")) / 12700; b.y = num(at(off, "y")) / 12700; b.w = num(at(ext, "cx")) / 12700; b.h = num(at(ext, "cy")) / 12700; hasX = b.w > 0 && b.h > 0; }
            }
            if (sp) if (xmlNodePtr sf = kid(sp, "solidFill")) if (xmlNodePtr c = kid(sf, "srgbClr")) b.fill = parseHex(at(c, "val"), -1);
            if (xmlNodePtr nv = kid(n, isSp ? "nvSpPr" : "nvPicPr")) if (xmlNodePtr np = kid(nv, "nvPr")) if (xmlNodePtr ph = kid(np, "ph")) phType = at(ph, "type").empty() ? "body" : at(ph, "type");
            if (!hasX) {
                if (phType == "title" || phType == "ctrTitle") { b.x = W * 0.07; b.y = H * 0.06; b.w = W * 0.86; b.h = H * 0.2; }
                else if (phType == "subTitle") { b.x = W * 0.12; b.y = H * 0.45; b.w = W * 0.76; b.h = H * 0.3; }
                else if (phType == "body" || phType.empty()) { b.x = W * 0.07; b.y = H * 0.28; b.w = W * 0.86; b.h = H * 0.62; }
                else continue;
            }
            if (isPic) {
                if (xmlNodePtr bf = kid(n, "blipFill")) if (xmlNodePtr bl = kid(bf, "blip")) {
                    auto it = srels.find(at(bl, "embed"));
                    if (it != srels.end() && images < 4) {
                        try { auto data = z.read(normPath(dir, it->second), 24u << 20); Blob bb = Blob::fromVector(std::move(data)); b.img = std::make_shared<Surf>(loadImageBlob(bb, extOf(it->second), 900)); ++images; } catch (const std::exception&) {}
                    }
                }
                if (b.img) boxes.push_back(std::move(b));
                continue;
            }
            if (xmlNodePtr tx = kid(n, "txBody")) {
                bool center = phType == "ctrTitle" || phType == "subTitle";
                for (xmlNodePtr p = tx->children; p; p = p->next) {
                    if (!isEl(p, "p")) continue;
                    Para para; para.after = 4;
                    double defSz = (phType == "title" || phType == "ctrTitle") ? 36 : phType == "subTitle" ? 22 : phType.empty() ? 18 : 20;
                    para.markSize = defSz;
                    if (xmlNodePtr pp = kid(p, "pPr")) {
                        std::string al = at(pp, "algn");
                        para.align = al == "ctr" ? 1 : al == "r" ? 2 : al == "just" ? 3 : 0;
                        if (!kid(pp, "buNone") && (phType == "body" || kid(pp, "buChar"))) { para.bullet = "\xE2\x80\xA2"; para.left = 18; para.bulletX = -16; }
                    } else if (phType == "body") { para.bullet = "\xE2\x80\xA2"; para.left = 18; para.bulletX = -16; }
                    if (center && !para.align) para.align = 1;
                    for (xmlNodePtr r = p->children; r; r = r->next) {
                        if (isEl(r, "br")) { Run rr; rr.text = "\n"; para.runs.push_back(rr); continue; }
                        if (!isEl(r, "r") && !isEl(r, "fld")) continue;
                        Run run; run.size = defSz;
                        if (xmlNodePtr rp = kid(r, "rPr")) {
                            if (hasAt(rp, "sz")) run.size = num(at(rp, "sz")) / 100;
                            run.bold = at(rp, "b") == "1"; run.italic = at(rp, "i") == "1"; run.underline = at(rp, "u") != "" && at(rp, "u") != "none";
                            if (xmlNodePtr sf = kid(rp, "solidFill")) if (xmlNodePtr c = kid(sf, "srgbClr")) run.color = parseHex(at(c, "val"), -1);
                            if (xmlNodePtr lt = kid(rp, "latin")) { std::string f = at(lt, "typeface"); if (!f.empty() && f[0] != '+') run.font = f == "Calibri" ? "Carlito,Calibri" : f; }
                        }
                        if (xmlNodePtr t = kid(r, "t")) run.text = textOf(t);
                        if (!run.text.empty()) para.runs.push_back(run);
                    }
                    if (!para.runs.empty()) para.markSize = para.runs[0].size; 
                    b.paras.push_back(std::move(para));
                }
            }
            if (!b.paras.empty() || b.fill >= 0) boxes.push_back(std::move(b));
        }
    };
    if (csld) if (xmlNodePtr tree = kid(csld, "spTree")) walk(tree);
    bool any = false;
    for (auto& b : boxes) { if (b.img) any = true; for (auto& p : b.paras) if (!p.empty()) any = true; }
    if (!any) throw Fail("pptx: empty slide");
    return renderSlide(W, H, bg, boxes, maxdim, "Carlito,Liberation Sans");
}

// ---------------------------------------------------------------- LibreOffice (optional)
static Surf viaSoffice(const std::string& path, const std::string& ext, int maxdim) {
    if (getenv("PULSAR_THUMBNAILER_NO_SOFFICE")) throw Fail("soffice disabled");
    std::string exe;
    if (!findInPath("soffice", &exe) && !findInPath("libreoffice", &exe)) throw Fail("no libreoffice");
    std::string tmp = makeTempDir();
    struct G { std::string d; ~G() { removeTree(d); } } g{tmp};
    std::string in = tmp + "/in." + (ext.empty() ? "bin" : ext);
    char rp[4096];
    std::string abs = realpath(path.c_str(), rp) ? rp : path;
    if (symlink(abs.c_str(), in.c_str()) != 0) throw Fail("cannot stage input");
    std::vector<std::string> av{exe, "--headless", "--norestore", "--nolockcheck", "--nodefault", "--nologo", "--safe-mode",
                                "-env:UserInstallation=file://" + tmp + "/profile", "--convert-to", "pdf:writer_pdf_Export", "--outdir", tmp, in};
    runChild(av, std::min<double>(14, remainingMs() / 1000.0 - 3));
    std::string pdf = tmp + "/in.pdf";
    if (access(pdf.c_str(), R_OK) != 0) throw Fail("libreoffice conversion failed");
    Surf s = renderPdfFile(pdf, baseName(path), maxdim);
    return s;
}

// ---------------------------------------------------------------- dispatch
bool isOfficeExt(const std::string& e) {
    static const char* x[] = {"docx", "docm", "dotx", "dotm", "doc", "dot", "odt", "ott", "fodt", "rtf", "pages", "numbers", "key", "xlsx", "xlsm", "xltx", "xltm", "xls", "ods", "ots",
                              "pptx", "pptm", "potx", "ppsx", "ppt", "pps", "odp", "otp", "csv", "tsv", "wpd", "wps", "abw", "sxw", "stw", "odg", "otg", "odf", "vsdx"};
    for (auto s : x) if (e == s) return true;
    return false;
}
bool isOfficeBlob(const Blob& b, const std::string& ext) {
    if (b.n >= 5 && !memcmp(b.p, "{\\rtf", 5)) return true;
    if (b.n >= 8 && !memcmp(b.p, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8)) return true;
    if (b.n >= 4 && !memcmp(b.p, "PK\x03\x04", 4)) return isOfficeExt(ext);
    return isOfficeExt(ext);
}

Surf officeThumb(const std::string& path, const Blob& b, const std::string& ext, int maxdim, const std::string& display) {
    enum Kind { UNKNOWN, DOCX, XLSX, PPTX, ODT, ODS, ODP, ODG, IWORK, RTF, MSDOC, OLEOTHER, CSV } kind = UNKNOWN;
    std::unique_ptr<Zip> z;
    bool isZip = b.n >= 4 && !memcmp(b.p, "PK", 2);
    bool isOle = b.n >= 8 && !memcmp(b.p, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8);
    if (isZip) {
        z.reset(new Zip(b));
        if (!z->ok()) throw Fail("corrupt zip");
        if (z->has("word/document.xml")) kind = DOCX;
        else if (z->has("xl/workbook.xml")) kind = XLSX;
        else if (z->has("ppt/presentation.xml")) kind = PPTX;
        else if (z->has("mimetype")) {
            std::string m((const char*)z->read("mimetype", 256).data(), 0);
            auto v = z->read("mimetype", 256); m.assign(v.begin(), v.end());
            if (m.find("opendocument.text") != std::string::npos) kind = ODT;
            else if (m.find("opendocument.spreadsheet") != std::string::npos) kind = ODS;
            else if (m.find("opendocument.presentation") != std::string::npos) kind = ODP;
            else if (m.find("opendocument.graphics") != std::string::npos) kind = ODG;
            else if (m.find("vnd.oasis") != std::string::npos || m.find("sun.xml") != std::string::npos) kind = ODT;
        } else if (z->has("QuickLook/Thumbnail.jpg") || z->has("Index/Document.iwa") || z->has("preview.jpg")) kind = IWORK;
        else if (z->has("content.xml") && z->has("META-INF/manifest.xml")) kind = ODT;
        if (kind == UNKNOWN) throw Fail("zip is not an office document");
    } else if (isOle) {
        if (oleHasStream(b, "WordDocument")) kind = MSDOC; else kind = OLEOTHER;
    } else if (b.n >= 5 && !memcmp(b.p, "{\\rtf", 5)) kind = RTF;
    else if (ext == "csv" || ext == "tsv") kind = CSV;
    else throw Fail("not an office document");

    // (a) embedded thumbnail
    Surf embedded;
    auto tryEmbedded = [&]() {
        try {
            if (z) {
                static const char* names[] = {"docProps/thumbnail.jpeg", "docProps/thumbnail.jpg", "docProps/thumbnail.png", "Thumbnails/thumbnail.png",
                                              "Thumbnails/thumbnail.jpeg", "QuickLook/Thumbnail.jpg", "QuickLook/Thumbnail.png", "preview.jpg", "docProps/thumbnail.wmf"};
                for (const char* n : names) if (z->has(n)) {
                    try {
                        auto d = z->read(n, 24u << 20);
                        Blob bb = Blob::fromVector(std::move(d));
                        Surf s = loadImageBlob(bb, extOf(n), maxdim);
                        if (s && std::max(s.w(), s.h()) >= 32) { embedded = std::move(s); return; }
                    } catch (const Fail&) {}
                }
                if (z->has("QuickLook/Preview.pdf")) {
                    auto d = z->read("QuickLook/Preview.pdf", 64u << 20);
                    Blob bb = Blob::fromVector(std::move(d));
                    embedded = renderPdfBlob(bb, display, maxdim);
                }
            } else if (isOle) embedded = oleSummaryThumbnail(b, maxdim);
        } catch (const Fail&) {}
    };
    tryEmbedded();
    if (embedded && std::max(embedded.w(), embedded.h()) * 4 >= maxdim * 3) return embedded;   // at least 75% of the requested size
    if (embedded && (kind == IWORK || kind == OLEOTHER || kind == ODG)) return embedded;

    if (kind == MSDOC || kind == OLEOTHER) if (oleIsEncryptedPackage(b)) return coverLock(display, ext, maxdim);

    // (b) LibreOffice for exact rendering, when installed
    try { return viaSoffice(path, ext, maxdim); } catch (const Fail&) {}

    // (c) built-in renderers
    Doc d;
    try {
        bool ok = false;
        switch (kind) {
            case DOCX: ok = readDocx(*z, d); break;
            case ODT: ok = readOdt(*z, d); break;
            case ODS: ok = readOds(*z, d); break;
            case XLSX: ok = readXlsx(*z, d); break;
            case RTF: ok = readRtf(b, d); break;
            case CSV: ok = readCsv(b, d, ext == "tsv" ? '\t' : 0); break;
            case MSDOC: { bool enc = false; ok = readMsDoc(b, d, enc); if (enc) return coverLock(display, ext, maxdim); break; }
            case PPTX: return renderPptx(*z, maxdim);
            case ODP: return renderOdp(*z, maxdim);
            default: break;
        }
        if (ok) {
            if (!ext.empty()) d.badge = ext;
            if (d.badge.empty()) d.badge = ext;
            return renderDoc(d, maxdim);
        }
    } catch (const Fail&) {
        if (embedded) return embedded;
        throw;
    }
    if (embedded) return embedded;
    throw Fail("cannot render this document");
}

}  // namespace pt
