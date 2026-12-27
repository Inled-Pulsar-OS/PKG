// pulsar-files-imgtool: the image plugin's helper (docs/files-plugins.md). Decodes with stb_image (public domain),
// applies the EXIF orientation, answers render / export-png / save (rotate, flip, crop) and reads EXIF with a bounded
// parser. Runs inside the sandbox started by Files.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS (1 << 14)
#include "../third_party/stb/stb_image.h"
#include "../third_party/stb/stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <cstring>
#include <iostream>
#include <iterator>

#include "../mini_json.hpp"
#include "rgba_file.hpp"

namespace fs = std::filesystem;
using finder::json::Value;

namespace {

struct Image {
    int w = 0, h = 0;
    std::vector<std::uint8_t> px;  // RGBA, orientation applied
    std::string path;
    Value meta = Value::object();
    int orientation = 1;
} img;

std::string scratch() {
    const char* s = std::getenv("PULSAR_FILES_SCRATCH");
    return s && *s ? s : "/tmp";
}
Value fail(const std::string& why) { Value v = Value::object(); v.set("ok", false); v.set("error", why); return v; }
Value okReply() { Value v = Value::object(); v.set("ok", true); return v; }

// --- EXIF (JPEG APP1 / TIFF), bounds checked ---------------------------------------------------------------
struct Tiff {
    const std::uint8_t* d; std::size_t n; bool le;
    bool ok(std::size_t off, std::size_t len) const { return off <= n && len <= n - off; }
    unsigned u16(std::size_t o) const { return ok(o, 2) ? (le ? d[o] | d[o + 1] << 8 : d[o] << 8 | d[o + 1]) : 0; }
    unsigned u32(std::size_t o) const { return ok(o, 4) ? (le ? d[o] | d[o + 1] << 8 | d[o + 2] << 16 | static_cast<unsigned>(d[o + 3]) << 24
                                                              : static_cast<unsigned>(d[o]) << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3]) : 0; }
    double rational(std::size_t o) const { const double den = u32(o + 4); return den != 0 ? u32(o) / den : 0; }
    // Value location of an entry: inline when it fits in 4 bytes.
    std::size_t valueAt(std::size_t entry, unsigned type, unsigned count) const {
        static const unsigned sz[] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8};
        const std::size_t total = (type < 13 ? sz[type] : 0) * static_cast<std::size_t>(count);
        return total <= 4 ? entry + 8 : u32(entry + 8);
    }
    // The idx-th number of an entry whatever its numeric type (RATIONAL, SRATIONAL, FLOAT, DOUBLE, SHORT, LONG).
    double number(std::size_t entry, unsigned idx = 0) const {
        const unsigned type = u16(entry + 2), count = u32(entry + 4);
        if (idx >= count) return 0;
        const std::size_t at = valueAt(entry, type, count);
        switch (type) {
            case 5: return ok(at + idx * 8, 8) ? rational(at + idx * 8) : 0;
            case 10: { if (!ok(at + idx * 8, 8)) return 0; const double den = static_cast<int>(u32(at + idx * 8 + 4)); return den != 0 ? static_cast<int>(u32(at + idx * 8)) / den : 0; }
            case 11: { if (!ok(at + idx * 4, 4)) return 0; const unsigned b = u32(at + idx * 4); float f; std::memcpy(&f, &b, 4); return f; }
            case 12: { if (!ok(at + idx * 8, 8)) return 0; const std::uint64_t hi = le ? u32(at + idx * 8 + 4) : u32(at + idx * 8), lo = le ? u32(at + idx * 8) : u32(at + idx * 8 + 4); const std::uint64_t b = hi << 32 | lo; double dd; std::memcpy(&dd, &b, 8); return dd; }
            case 3: return u16(at + idx * 2);
            case 4: return u32(at + idx * 4);
            default: return 0;
        }
    }
    std::string ascii(std::size_t entry) const {
        const unsigned count = u32(entry + 4);
        const std::size_t at = valueAt(entry, 2, count);
        if (!ok(at, count) || count > 512) return {};
        std::string s(reinterpret_cast<const char*>(d + at), count);
        while (!s.empty() && (s.back() == '\0' || s.back() == ' ')) s.pop_back();
        return s;
    }
};

void forEachEntry(const Tiff& t, std::size_t ifd, const std::function<void(unsigned tag, std::size_t entry)>& fn) {
    if (!t.ok(ifd, 2)) return;
    const unsigned n = std::min(t.u16(ifd), 256u);
    for (unsigned i = 0; i < n; ++i) {
        const std::size_t e = ifd + 2 + static_cast<std::size_t>(i) * 12;
        if (!t.ok(e, 12)) return;
        fn(t.u16(e), e);
    }
}

double dms(const Tiff& t, std::size_t entry) { return t.number(entry, 0) + t.number(entry, 1) / 60.0 + t.number(entry, 2) / 3600.0; }

void readExif(const std::vector<std::uint8_t>& file, Value& meta, int* orientation) {
    std::size_t p = 2;
    if (file.size() < 4 || file[0] != 0xFF || file[1] != 0xD8) return;
    while (p + 4 < file.size() && p < (1u << 20)) {
        if (file[p] != 0xFF) return;
        const std::uint8_t marker = file[p + 1];
        if (marker == 0xDA || marker == 0xD9) return;
        const std::size_t len = static_cast<std::size_t>(file[p + 2]) << 8 | file[p + 3];
        if (len < 2 || p + 2 + len > file.size()) return;
        if (marker == 0xE1 && len > 14 && std::memcmp(&file[p + 4], "Exif\0\0", 6) == 0) {
            Tiff t{&file[p + 10], len - 8, true};
            if (t.n < 8) return;
            if (t.d[0] == 'M' && t.d[1] == 'M') t.le = false;
            else if (!(t.d[0] == 'I' && t.d[1] == 'I')) return;
            std::size_t exifIfd = 0, gpsIfd = 0;
            std::string make, model;
            forEachEntry(t, t.u32(4), [&](unsigned tag, std::size_t e) {
                switch (tag) {
                    case 0x010F: make = t.ascii(e); break;
                    case 0x0110: model = t.ascii(e); break;
                    case 0x0112: *orientation = static_cast<int>(t.u16(e + 8)); break;
                    case 0x0131: meta.set("software", t.ascii(e)); break;
                    case 0x0132: meta.set("modified_camera", t.ascii(e)); break;
                    case 0x8769: exifIfd = t.u32(e + 8); break;
                    case 0x8825: gpsIfd = t.u32(e + 8); break;
                }
            });
            if (!model.empty()) meta.set("camera", (model.rfind(make, 0) == 0 || make.empty()) ? model : make + " " + model);
            else if (!make.empty()) meta.set("camera", make);
            char b[64];
            if (exifIfd) forEachEntry(t, exifIfd, [&](unsigned tag, std::size_t e) {
                switch (tag) {
                    case 0x829A: { const double v = t.number(e); if (v > 0) { if (v < 1) std::snprintf(b, sizeof b, "1/%.0f s", std::round(1 / v)); else std::snprintf(b, sizeof b, "%.1f s", v); meta.set("exposure", std::string(b)); } break; }
                    case 0x829D: { std::snprintf(b, sizeof b, "f/%.1f", t.number(e)); meta.set("aperture", std::string(b)); break; }
                    case 0x8827: meta.set("iso", static_cast<int>(t.u16(e + 8))); break;
                    case 0x9003: meta.set("taken", t.ascii(e)); break;
                    case 0x920A: { std::snprintf(b, sizeof b, "%.0f mm", t.number(e)); meta.set("focal_length", std::string(b)); break; }
                    case 0xA434: meta.set("lens", t.ascii(e)); break;
                }
            });
            if (gpsIfd) {
                std::string latRef, lonRef;
                double lat = 0, lon = 0;
                bool haveLat = false, haveLon = false;
                forEachEntry(t, gpsIfd, [&](unsigned tag, std::size_t e) {
                    switch (tag) {
                        case 1: latRef = t.ascii(e); break;
                        case 2: lat = dms(t, e); haveLat = true; break;
                        case 3: lonRef = t.ascii(e); break;
                        case 4: lon = dms(t, e); haveLon = true; break;
                    }
                });
                if (haveLat && haveLon) {
                    meta.set("gps_lat", latRef == "S" ? -lat : lat);
                    meta.set("gps_lon", lonRef == "W" ? -lon : lon);
                }
            }
            return;
        }
        p += 2 + len;
    }
}

// --- pixel operations --------------------------------------------------------------------------------------
void flipH(Image& im) {
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w / 2; ++x)
            for (int c = 0; c < 4; ++c)
                std::swap(im.px[(static_cast<std::size_t>(y) * im.w + x) * 4 + c], im.px[(static_cast<std::size_t>(y) * im.w + (im.w - 1 - x)) * 4 + c]);
}
void flipV(Image& im) {
    for (int y = 0; y < im.h / 2; ++y)
        for (int i = 0; i < im.w * 4; ++i)
            std::swap(im.px[static_cast<std::size_t>(y) * im.w * 4 + i], im.px[static_cast<std::size_t>(im.h - 1 - y) * im.w * 4 + i]);
}
void rotate(Image& im, int deg) {
    std::vector<std::uint8_t> out;
    int nw, nh;
    finder::rotateRgba(im.px, im.w, im.h, deg, &out, &nw, &nh);
    im.px = std::move(out);
    im.w = nw;
    im.h = nh;
}
void applyOrientation(Image& im, int o) {
    switch (o) {
        case 2: flipH(im); break;
        case 3: rotate(im, 180); break;
        case 4: flipV(im); break;
        case 5: rotate(im, 90); flipH(im); break;      // transpose
        case 6: rotate(im, 90); break;
        case 7: rotate(im, 270); flipH(im); break;     // transverse
        case 8: rotate(im, 270); break;
        default: break;
    }
}
bool crop(Image& im, int x, int y, int w, int h) {
    x = std::clamp(x, 0, im.w - 1);
    y = std::clamp(y, 0, im.h - 1);
    w = std::clamp(w, 1, im.w - x);
    h = std::clamp(h, 1, im.h - y);
    std::vector<std::uint8_t> out(static_cast<std::size_t>(w) * h * 4);
    for (int r = 0; r < h; ++r)
        std::memcpy(&out[static_cast<std::size_t>(r) * w * 4], &im.px[(static_cast<std::size_t>(y + r) * im.w + x) * 4], static_cast<std::size_t>(w) * 4);
    im.px = std::move(out);
    im.w = w;
    im.h = h;
    return true;
}
// Area-average downscale (sharp enough for viewing, no external code).
void downscale(const Image& src, int nw, int nh, std::vector<std::uint8_t>* out) {
    out->assign(static_cast<std::size_t>(nw) * nh * 4, 0);
    for (int y = 0; y < nh; ++y) {
        const int y0 = static_cast<int>(static_cast<long long>(y) * src.h / nh), y1 = std::max(y0 + 1, static_cast<int>(static_cast<long long>(y + 1) * src.h / nh));
        for (int x = 0; x < nw; ++x) {
            const int x0 = static_cast<int>(static_cast<long long>(x) * src.w / nw), x1 = std::max(x0 + 1, static_cast<int>(static_cast<long long>(x + 1) * src.w / nw));
            unsigned long long acc[4] = {0, 0, 0, 0};
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx)
                    for (int c = 0; c < 4; ++c) acc[c] += src.px[(static_cast<std::size_t>(yy) * src.w + xx) * 4 + c];
            const unsigned long long n = static_cast<unsigned long long>(y1 - y0) * (x1 - x0);
            for (int c = 0; c < 4; ++c) (*out)[(static_cast<std::size_t>(y) * nw + x) * 4 + c] = static_cast<std::uint8_t>(acc[c] / n);
        }
    }
}

Value opOpen(const Value& req) {
    const std::string path = fs::absolute(req["path"].str()).string();
    std::ifstream f(path, std::ios::binary);
    if (!f) return fail("This image can't be read.");
    std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (file.size() > (300u << 20)) return fail("This image is too large.");
    int w, h, comp;
    std::uint8_t* px = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &comp, 4);
    if (!px) return fail("This image format isn't supported by the viewer.");
    img = {};
    img.meta = Value::object();
    img.w = w;
    img.h = h;
    img.px.assign(px, px + static_cast<std::size_t>(w) * h * 4);
    stbi_image_free(px);
    img.path = path;
    img.meta.set("width", w);
    img.meta.set("height", h);
    img.meta.set("channels", comp);
    int orientation = 1;
    readExif(file, img.meta, &orientation);
    img.orientation = orientation;
    applyOrientation(img, orientation);
    Value v = okReply();
    v.set("pages", 1);
    Value size = Value::array();
    size.push(img.w);
    size.push(img.h);
    Value sizes = Value::array();
    sizes.push(size);
    v.set("page_sizes", sizes);
    v.set("default_size", size);
    v.set("metadata", img.meta);
    v.set("has_text", false);
    v.set("needs_password", false);
    return v;
}

void transform(Image& im, const Value& req) {
    if (req["flip_h"].boolean()) flipH(im);
    if (req["flip_v"].boolean()) flipV(im);
    if (const int r = req["rotation"].integer(); r) rotate(im, r);
}

Value opRender(const Value& req) {
    Image view;
    view.w = img.w;
    view.h = img.h;
    view.px = img.px;
    transform(view, req);
    double scale = req["scale"].number(1.0);
    const double maxPixels = std::min(req["max_pixels"].number(16e6), 64e6);
    if (static_cast<double>(view.w) * view.h * scale * scale > maxPixels) scale = std::sqrt(maxPixels / (static_cast<double>(view.w) * view.h));
    std::vector<std::uint8_t> out;
    int nw = view.w, nh = view.h;
    if (scale < 0.999) {
        nw = std::max(1, static_cast<int>(view.w * scale));
        nh = std::max(1, static_cast<int>(view.h * scale));
        downscale(view, nw, nh, &out);
    } else {
        out = std::move(view.px);
    }
    const std::string file = scratch() + "/img-" + std::to_string(nw) + "x" + std::to_string(nh) + ".rgba";
    if (!finder::writeRgbaFile(file, nw, nh, out.data())) return fail("Not enough space to show this image.");
    Value v = okReply();
    v.set("file", file);
    v.set("format", "rgba");
    v.set("width", nw);
    v.set("height", nh);
    v.set("full_width", view.w);
    v.set("full_height", view.h);
    return v;
}

Value opSave(const Value& req, bool exportPng) {
    Image work;
    work.w = img.w;
    work.h = img.h;
    work.px = img.px;
    for (const auto& op : req["ops"].items()) {
        const std::string k = op["op"].str();
        if (k == "rotate") rotate(work, op["degrees"].integer());
        else if (k == "flip_h") flipH(work);
        else if (k == "flip_v") flipV(work);
        else if (k == "crop") crop(work, op["x"].integer(), op["y"].integer(), op["w"].integer(), op["h"].integer());
        else return fail("Unknown edit: " + k);
    }
    std::string fmt = exportPng ? "png" : req["format"].str("png");
    std::string dest = scratch() + "/saved." + fmt;
    bool ok = false;
    // Flatten alpha only for JPEG; PNG keeps it.
    if (fmt == "jpg" || fmt == "jpeg") {
        std::vector<std::uint8_t> rgb(static_cast<std::size_t>(work.w) * work.h * 3);
        for (std::size_t i = 0, n = static_cast<std::size_t>(work.w) * work.h; i < n; ++i) {
            const unsigned a = work.px[i * 4 + 3];
            for (int c = 0; c < 3; ++c) rgb[i * 3 + c] = static_cast<std::uint8_t>((work.px[i * 4 + c] * a + 255 * (255 - a)) / 255);
        }
        dest = scratch() + "/saved.jpg";
        ok = stbi_write_jpg(dest.c_str(), work.w, work.h, 3, rgb.data(), 92) != 0;
    } else if (fmt == "bmp") {
        ok = stbi_write_bmp(dest.c_str(), work.w, work.h, 4, work.px.data()) != 0;
    } else {
        stbi_write_png_compression_level = 6;
        dest = scratch() + "/saved.png";
        ok = stbi_write_png(dest.c_str(), work.w, work.h, 4, work.px.data(), work.w * 4) != 0;
    }
    if (!ok) return fail("The image can't be saved.");
    Value v = okReply();
    v.set("file", dest);
    v.set("width", work.w);
    v.set("height", work.h);
    return v;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    Value hello = Value::object();
    hello.set("hello", 1);
    hello.set("name", "image");
    Value caps = Value::array();
    for (const char* c : {"preview", "viewer", "edit", "ocr"}) caps.push(c);
    hello.set("capabilities", caps);
    Value ops = Value::array();
    for (const char* c : {"rotate", "flip_h", "flip_v", "crop"}) ops.push(c);
    hello.set("save_ops", ops);
    std::cout << hello.dump() << std::endl;
    std::string line;
    while (std::getline(std::cin, line)) {
        bool ok = false;
        const Value req = Value::parse(line, &ok);
        const std::string op = ok ? req["op"].str() : "";
        Value reply;
        if (!ok) reply = fail("Bad request.");
        else if (op == "close") { reply = okReply(); reply.set("id", req["id"]); std::cout << reply.dump() << std::endl; return 0; }
        else if (op == "open") reply = opOpen(req);
        else if (img.px.empty()) reply = fail("No image is open.");
        else if (op == "render") reply = opRender(req);
        else if (op == "save") reply = opSave(req, false);
        else if (op == "export-png") reply = opSave(req, true);
        else reply = fail("Unknown request.");
        if (ok) reply.set("id", req["id"]);
        std::cout << reply.dump() << std::endl;
    }
}
