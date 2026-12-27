// pulsar-files-pdftool: the PDF plugin's helper (docs/files-plugins.md). Speaks the helper protocol on stdin/stdout.
// Structure and annotations: libqpdf (Apache-2.0). Rendering and text: poppler's pdftoppm and pdftotext, executed
// as child programs (never linked). Started by Files inside the sandbox; its children inherit the restrictions.

#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <memory>

#include "../mini_json.hpp"
#include "../sandbox.hpp"
#include "rgba_file.hpp"

namespace fs = std::filesystem;
using finder::json::Value;

namespace {

struct Doc {
    std::unique_ptr<QPDF> pdf;
    std::string path, password;
    std::vector<QPDFPageObjectHelper> pages;
    struct Geo { double x0, y0, x1, y1; int rotate; double w() const { return x1 - x0; } double h() const { return y1 - y0; } };
    std::vector<Geo> geo;  // crop box, and the page's own /Rotate
    // Pending edits (kept in memory until `save`).
    struct Highlight { int page; std::vector<std::array<double, 4>> rects; std::array<double, 3> rgb; std::string text; };
    std::vector<Highlight> highlights;
    std::vector<int> rotateBy;  // per page, degrees to add on save
} doc;

std::string scratch() {
    const char* s = std::getenv("PULSAR_FILES_SCRATCH");
    return s && *s ? s : "/tmp";
}

double dispW(const Doc::Geo& g) { return (g.rotate == 90 || g.rotate == 270) ? g.h() : g.w(); }
double dispH(const Doc::Geo& g) { return (g.rotate == 90 || g.rotate == 270) ? g.w() : g.h(); }

Value fail(const std::string& why) {
    Value v = Value::object();
    v.set("ok", false);
    v.set("error", why);
    return v;
}

Value okReply() {
    Value v = Value::object();
    v.set("ok", true);
    return v;
}

bool openDoc(const std::string& path, const std::string& password, std::string* err, bool* needsPassword) {
    try {
        auto pdf = std::make_unique<QPDF>();
        pdf->setSuppressWarnings(true);
        pdf->processFile(path.c_str(), password.empty() ? nullptr : password.c_str());
        QPDFPageDocumentHelper helper(*pdf);
        doc.pages = helper.getAllPages();
        doc.geo.clear();
        for (auto& p : doc.pages) {
            auto box = p.getCropBox(true, true);
            auto rot = p.getAttribute("/Rotate", true);
            int r = rot.isInteger() ? static_cast<int>(rot.getIntValue()) : 0;
            r = ((r % 360) + 360) % 360;
            auto n = [&](size_t i) { return box.isArray() && box.getArrayNItems() == 4 ? box.getArrayItem(static_cast<int>(i)).getNumericValue() : 0.0; };
            Doc::Geo g{std::min(n(0), n(2)), std::min(n(1), n(3)), std::max(n(0), n(2)), std::max(n(1), n(3)), r};
            if (g.w() <= 0 || g.h() <= 0) g = {0, 0, 612, 792, r};
            doc.geo.push_back(g);
        }
        doc.pdf = std::move(pdf);
        doc.path = fs::absolute(path).string();
        doc.password = password;
        doc.highlights.clear();
        doc.rotateBy.assign(doc.pages.size(), 0);
        return true;
    } catch (const QPDFExc& e) {
        if (needsPassword) *needsPassword = e.getErrorCode() == qpdf_e_password;
        *err = e.getErrorCode() == qpdf_e_password ? "This PDF needs a password." : "This PDF is damaged or not a PDF.";
        return false;
    } catch (const std::exception&) {
        *err = "This PDF can't be opened.";
        return false;
    }
}

std::string decodeEntities(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        const auto semi = s.find(';', i);
        if (semi == std::string::npos || semi - i > 10) { o += s[i]; continue; }
        const std::string e = s.substr(i + 1, semi - i - 1);
        if (e == "amp") o += '&';
        else if (e == "lt") o += '<';
        else if (e == "gt") o += '>';
        else if (e == "quot") o += '"';
        else if (e == "apos") o += '\'';
        else if (!e.empty() && e[0] == '#') {
            const unsigned cp = static_cast<unsigned>(e[1] == 'x' ? std::strtoul(e.c_str() + 2, nullptr, 16) : std::strtoul(e.c_str() + 1, nullptr, 10));
            if (cp < 0x80) o += static_cast<char>(cp);
            else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
            else { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        } else { o += s[i]; continue; }
        i = semi;
    }
    return o;
}

double attr(const std::string& tag, const char* name) {
    const std::string key = std::string(name) + "=\"";
    const auto at = tag.find(key);
    return at == std::string::npos ? 0.0 : std::atof(tag.c_str() + at + key.size());
}

finder::SandboxLimits childLimits(int timeoutMs) {
    finder::SandboxLimits l;
    l.timeoutMs = timeoutMs;
    l.memoryMb = 1536;
    l.cpuSeconds = 30;
    l.fileMb = 512;
    l.scratchDir = scratch();
    return l;
}

Value opText(const Value& req) {
    const int page = req["page"].integer();
    if (page < 0 || page >= static_cast<int>(doc.pages.size())) return fail("No such page.");
    const auto r = finder::runSandboxed({"pdftotext", "-bbox-layout", "-f", std::to_string(page + 1), "-l", std::to_string(page + 1),
                                         doc.path, "-"}, childLimits(20000), {}, 32u << 20);
    if (r.exitCode != 0 && r.out.empty()) return fail("The text of this page can't be read.");
    Value words = Value::array();
    double pw = dispW(doc.geo[page]), ph = dispH(doc.geo[page]);
    int line = -1, block = -1, count = 0;
    std::size_t at = 0;
    const std::string& x = r.out;
    while ((at = x.find('<', at)) != std::string::npos && count < 200000) {
        const auto end = x.find('>', at);
        if (end == std::string::npos) break;
        const std::string tag = x.substr(at, end - at + 1);
        // The page element reports the unrotated size while the word boxes are in the displayed (rotated) space:
        // the sizes from the page's own geometry (qpdf) are the ones to normalise by.
        if (tag.compare(0, 6, "<page ") == 0) { /* keep pw, ph */ }
        else if (tag.compare(0, 7, "<block ") == 0) ++block;
        else if (tag.compare(0, 6, "<line ") == 0) ++line;
        else if (tag.compare(0, 6, "<word ") == 0) {
            const auto close = x.find("</word>", end);
            if (close != std::string::npos) {
                Value w = Value::object();
                w.set("t", decodeEntities(x.substr(end + 1, close - end - 1)));
                const double x0 = attr(tag, "xMin"), y0 = attr(tag, "yMin"), x1 = attr(tag, "xMax"), y1 = attr(tag, "yMax");
                w.set("x", x0 / pw);
                w.set("y", y0 / ph);
                w.set("w", (x1 - x0) / pw);
                w.set("h", (y1 - y0) / ph);
                w.set("line", line);
                w.set("block", block);
                words.push(std::move(w));
                ++count;
                at = close;
            }
        }
        at = end + 1;
    }
    Value v = okReply();
    v.set("words", std::move(words));
    return v;
}

Value opRender(const Value& req) {
    const int page = req["page"].integer();
    if (page < 0 || page >= static_cast<int>(doc.pages.size())) return fail("No such page.");
    double scale = req["scale"].number(1.0);
    if (scale < 0.05) scale = 0.05;
    const auto& g = doc.geo[page];
    const double maxPixels = std::min(req["max_pixels"].number(32e6), 64e6);
    const double wpx = dispW(g) * scale, hpx = dispH(g) * scale;
    if (wpx * hpx > maxPixels) scale *= std::sqrt(maxPixels / (wpx * hpx));
    const bool png = req["format"].str() == "png";
    const std::string root = scratch() + "/r" + std::to_string(page) + "-" + std::to_string(static_cast<long>(scale * 1000));
    std::vector<std::string> argv = {"pdftoppm", "-f", std::to_string(page + 1), "-l", std::to_string(page + 1), "-r",
                                     std::to_string(72.0 * scale), "-singlefile"};
    if (png) argv.push_back("-png");
    argv.push_back(doc.path);
    argv.push_back(root);
    const auto r = finder::runSandboxed(argv, childLimits(30000));
    if (r.exitCode != 0) return fail(r.timedOut ? "Rendering this page took too long." : "This page can't be rendered.");
    Value v = okReply();
    if (png) {
        v.set("file", root + ".png");
        return v;
    }
    // PPM -> RGBA hand-over file, rotated by the requested view rotation.
    FILE* f = std::fopen((root + ".ppm").c_str(), "rb");
    if (!f) return fail("This page can't be rendered.");
    int w = 0, h = 0, maxv = 0;
    char magic[3] = {};
    if (std::fscanf(f, "%2s %d %d %d", magic, &w, &h, &maxv) != 4 || std::strcmp(magic, "P6") != 0 || w <= 0 || h <= 0 || maxv != 255 ||
        static_cast<double>(w) * h > 64e6) { std::fclose(f); return fail("This page can't be rendered."); }
    std::fgetc(f);
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(w) * h * 3), rgba(static_cast<std::size_t>(w) * h * 4);
    if (std::fread(rgb.data(), 1, rgb.size(), f) != rgb.size()) { std::fclose(f); return fail("This page can't be rendered."); }
    std::fclose(f);
    std::remove((root + ".ppm").c_str());
    for (std::size_t i = 0, n = static_cast<std::size_t>(w) * h; i < n; ++i) {
        rgba[i * 4] = rgb[i * 3];
        rgba[i * 4 + 1] = rgb[i * 3 + 1];
        rgba[i * 4 + 2] = rgb[i * 3 + 2];
        rgba[i * 4 + 3] = 255;
    }
    std::vector<std::uint8_t> out;
    int nw = w, nh = h;
    finder::rotateRgba(rgba, w, h, req["rotation"].integer(), &out, &nw, &nh);
    if (!finder::writeRgbaFile(root + ".rgba", nw, nh, out.data())) return fail("Not enough space to render this page.");
    v.set("file", root + ".rgba");
    v.set("format", "rgba");
    v.set("width", nw);
    v.set("height", nh);
    return v;
}

// Displayed (natural orientation, top-left origin, normalised) -> PDF user space.
void toUserSpace(const Doc::Geo& g, double u, double v, double* x, double* y) {
    const double dw = dispW(g), dh = dispH(g), xd = u * dw, yd = v * dh;
    const double w = g.w(), h = g.h();  // unrotated page size
    double xu, yu;
    switch (g.rotate) {
        case 90: xu = yd; yu = h - xd; break;
        case 180: xu = w - xd; yu = h - yd; break;
        case 270: xu = w - yd; yu = xd; break;
        default: xu = xd; yu = yd;
    }
    *x = g.x0 + xu;
    *y = g.y1 - yu;
}

void addHighlight(QPDF& pdf, QPDFPageObjectHelper page, const Doc::Geo& g, const Doc::Highlight& hl) {
    if (hl.rects.empty()) return;
    std::string quad = "[";
    std::string ap;
    double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
    char b[256];
    std::snprintf(b, sizeof b, "/GS gs %.4f %.4f %.4f rg\n", hl.rgb[0], hl.rgb[1], hl.rgb[2]);
    ap += b;
    for (const auto& r : hl.rects) {
        double ax, ay, bx, by, cx, cy, dx, dy;  // TL TR BL BR in the user's view
        toUserSpace(g, r[0], r[1], &ax, &ay);
        toUserSpace(g, r[0] + r[2], r[1], &bx, &by);
        toUserSpace(g, r[0], r[1] + r[3], &cx, &cy);
        toUserSpace(g, r[0] + r[2], r[1] + r[3], &dx, &dy);
        std::snprintf(b, sizeof b, "%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f ", ax, ay, bx, by, cx, cy, dx, dy);
        quad += b;
        // Fill order of the quad outline: TL, TR, BR, BL.
        std::snprintf(b, sizeof b, "%.3f %.3f m %.3f %.3f l %.3f %.3f l %.3f %.3f l h f\n", ax, ay, bx, by, dx, dy, cx, cy);
        ap += b;
        for (double v : {ax, bx, cx, dx}) { minx = std::min(minx, v); maxx = std::max(maxx, v); }
        for (double v : {ay, by, cy, dy}) { miny = std::min(miny, v); maxy = std::max(maxy, v); }
    }
    quad += "]";
    std::snprintf(b, sizeof b, "[%.3f %.3f %.3f %.3f]", minx, miny, maxx, maxy);
    const std::string rect = b;

    auto gs = QPDFObjectHandle::parse("<< /Type /ExtGState /BM /Multiply /ca 1 /CA 1 >>");
    auto resources = QPDFObjectHandle::newDictionary();
    auto gsDict = QPDFObjectHandle::newDictionary();
    gsDict.replaceKey("/GS", pdf.makeIndirectObject(gs));
    resources.replaceKey("/ExtGState", gsDict);
    auto stream = QPDFObjectHandle::newStream(&pdf, ap);
    auto sd = stream.getDict();
    sd.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
    sd.replaceKey("/Subtype", QPDFObjectHandle::newName("/Form"));
    sd.replaceKey("/BBox", QPDFObjectHandle::parse(rect));
    sd.replaceKey("/Resources", resources);

    char col[96];
    std::snprintf(col, sizeof col, "[%.4f %.4f %.4f]", hl.rgb[0], hl.rgb[1], hl.rgb[2]);
    char date[40];
    const std::time_t now = std::time(nullptr);
    std::tm tmv{};
    gmtime_r(&now, &tmv);
    std::strftime(date, sizeof date, "(D:%Y%m%d%H%M%SZ)", &tmv);
    auto annot = QPDFObjectHandle::newDictionary();
    annot.replaceKey("/Type", QPDFObjectHandle::newName("/Annot"));
    annot.replaceKey("/Subtype", QPDFObjectHandle::newName("/Highlight"));
    annot.replaceKey("/Rect", QPDFObjectHandle::parse(rect));
    annot.replaceKey("/QuadPoints", QPDFObjectHandle::parse(quad));
    annot.replaceKey("/C", QPDFObjectHandle::parse(col));
    annot.replaceKey("/F", QPDFObjectHandle::newInteger(4));
    annot.replaceKey("/M", QPDFObjectHandle::parse(date));
    annot.replaceKey("/T", QPDFObjectHandle::newUnicodeString("Pulsar Files"));
    if (!hl.text.empty()) annot.replaceKey("/Contents", QPDFObjectHandle::newUnicodeString(hl.text));
    auto apDict = QPDFObjectHandle::newDictionary();
    apDict.replaceKey("/N", stream);
    annot.replaceKey("/AP", apDict);
    auto ph = page.getObjectHandle();
    auto annots = ph.getKey("/Annots");
    if (!annots.isArray()) {
        annots = QPDFObjectHandle::newArray();
        ph.replaceKey("/Annots", annots);
    }
    annots.appendItem(pdf.makeIndirectObject(annot));
}

// Applies the pending edits to a fresh copy of the file and writes it in the scratch directory.
Value opSave(const Value& req) {
    std::string err;
    for (const auto& op : req["ops"].items()) {
        const std::string kind = op["op"].str();
        const int page = op["page"].integer(-1);
        if (kind == "highlight") {
            if (page < 0 || page >= static_cast<int>(doc.pages.size())) return fail("No such page.");
            Doc::Highlight hl;
            hl.page = page;
            hl.text = op["text"].str();
            const std::string c = op["color"].str("#ffeb3b");
            unsigned rgb = c.size() == 7 && c[0] == '#' ? static_cast<unsigned>(std::strtoul(c.c_str() + 1, nullptr, 16)) : 0xffeb3b;
            hl.rgb = {((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0};
            for (const auto& r : op["rects"].items()) hl.rects.push_back({r.at(0).number(), r.at(1).number(), r.at(2).number(), r.at(3).number()});
            doc.highlights.push_back(std::move(hl));
        } else if (kind == "rotate") {
            if (page < 0 || page >= static_cast<int>(doc.pages.size())) return fail("No such page.");
            doc.rotateBy[page] = ((doc.rotateBy[page] + op["degrees"].integer()) % 360 + 360) % 360;
        } else {
            return fail("Unknown edit: " + kind);
        }
    }
    try {
        QPDF out;
        out.setSuppressWarnings(true);
        out.processFile(doc.path.c_str(), doc.password.empty() ? nullptr : doc.password.c_str());
        QPDFPageDocumentHelper helper(out);
        auto pages = helper.getAllPages();
        for (const auto& hl : doc.highlights) addHighlight(out, pages.at(static_cast<std::size_t>(hl.page)), doc.geo[static_cast<std::size_t>(hl.page)], hl);
        for (std::size_t i = 0; i < doc.rotateBy.size() && i < pages.size(); ++i) {
            if (!doc.rotateBy[i]) continue;
            auto cur = pages[i].getAttribute("/Rotate", true);
            const int r = cur.isInteger() ? static_cast<int>(cur.getIntValue()) : 0;
            pages[i].getObjectHandle().replaceKey("/Rotate", QPDFObjectHandle::newInteger(((r + doc.rotateBy[i]) % 360 + 360) % 360));
        }
        const std::string dest = scratch() + "/saved.pdf";
        QPDFWriter w(out, dest.c_str());
        w.setPreserveEncryption(true);
        w.setStreamDataMode(qpdf_s_preserve);
        w.setObjectStreamMode(qpdf_o_preserve);
        w.write();
        Value v = okReply();
        v.set("file", dest);
        return v;
    } catch (const std::exception& e) {
        return fail(std::string("The changes can't be saved: ") + e.what());
    }
}

}  // namespace

int main(int argc, char**) {
    (void)argc;
    std::ios::sync_with_stdio(false);
    {
        Value hello = Value::object();
        hello.set("hello", 1);
        hello.set("name", "pdf");
        Value caps = Value::array();
        for (const char* c : {"preview", "viewer", "text", "edit", "print", "ocr"}) caps.push(c);
        hello.set("capabilities", std::move(caps));
        Value ops = Value::array();
        ops.push("highlight");
        ops.push("rotate");
        hello.set("save_ops", std::move(ops));
        std::cout << hello.dump() << std::endl;
    }
    std::string line;
    while (std::getline(std::cin, line)) {
        bool ok = false;
        const Value req = Value::parse(line, &ok);
        Value reply;
        const std::string op = ok ? req["op"].str() : "";
        if (!ok) reply = fail("Bad request.");
        else if (op == "close") { reply = okReply(); reply.set("id", req["id"]); std::cout << reply.dump() << std::endl; return 0; }
        else if (op == "open") {
            std::string err;
            bool needsPassword = false;
            if (!openDoc(req["path"].str(), req["password"].str(), &err, &needsPassword)) {
                reply = fail(err);
                reply.set("needs_password", needsPassword);
            } else {
                reply = okReply();
                reply.set("pages", static_cast<int>(doc.pages.size()));
                Value sizes = Value::array();
                for (std::size_t i = 0; i < doc.geo.size() && i < 64; ++i) {
                    Value s = Value::array();
                    s.push(dispW(doc.geo[i]));
                    s.push(dispH(doc.geo[i]));
                    sizes.push(std::move(s));
                }
                reply.set("page_sizes", std::move(sizes));
                Value def = Value::array();
                def.push(doc.geo.empty() ? 612.0 : dispW(doc.geo[0]));
                def.push(doc.geo.empty() ? 792.0 : dispH(doc.geo[0]));
                reply.set("default_size", std::move(def));
                reply.set("title", fs::path(doc.path).filename().string());
                reply.set("needs_password", false);
                // has_text: the first pages answer whether this is a scanned document.
                const auto t = finder::runSandboxed({"pdftotext", "-f", "1", "-l", "3", doc.path, "-"}, childLimits(15000), {}, 1u << 20);
                int letters = 0;
                for (unsigned char c : t.out) if (std::isalnum(c) || c >= 0x80) ++letters;
                reply.set("has_text", letters > 20);
            }
        }
        else if (!doc.pdf) reply = fail("No document is open.");
        else if (op == "render") reply = opRender(req);
        else if (op == "text") reply = opText(req);
        else if (op == "save" || op == "export-pdf") reply = opSave(req);
        else reply = fail("Unknown request.");
        if (ok) reply.set("id", req["id"]);
        std::cout << reply.dump() << std::endl;
    }
    return 0;
}
