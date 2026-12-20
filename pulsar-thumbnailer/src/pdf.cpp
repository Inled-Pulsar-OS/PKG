#include "pdf.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <poppler.h>

namespace pt {

static Surf renderPage(PopplerPage* page, int maxdim) {
    double w = 0, h = 0;
    poppler_page_get_size(page, &w, &h);
    if (w < 1 || h < 1 || !std::isfinite(w) || !std::isfinite(h)) throw Fail("bad pdf page size");
    double f = (double)maxdim / std::max(w, h);   // clamps huge pages as well as scaling up small ones
    int W = std::max(1, (int)std::lround(w * f)), H = std::max(1, (int)std::lround(h * f));
    Surf s = newSurface(W, H);
    cairo_t* cr = cairo_create(s.get());
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_scale(cr, W / w, H / h);
    poppler_page_render(page, cr);
    cairo_destroy(cr);
    // render() leaves transparent areas white already; make the result opaque
    return flattenOnWhite(std::move(s));
}

static Surf viaPoppler(const uint8_t* data, size_t n, const std::string& name, int maxdim, bool& encrypted) {
    encrypted = false;
    GError* err = nullptr;
    GBytes* gb = g_bytes_new_static(data, n);
    PopplerDocument* doc = poppler_document_new_from_bytes(gb, nullptr, &err);
    g_bytes_unref(gb);
    if (!doc) {
        if (err && err->domain == POPPLER_ERROR && err->code == POPPLER_ERROR_ENCRYPTED) encrypted = true;
        if (err) g_error_free(err);
        throw Fail(encrypted ? "encrypted pdf" : "pdf unreadable");
    }
    struct G { PopplerDocument* d; ~G() { g_object_unref(d); } } g{doc};
    if (poppler_document_get_n_pages(doc) < 1) throw Fail("pdf without pages");
    PopplerPage* page = poppler_document_get_page(doc, 0);
    if (!page) throw Fail("pdf page 1 unreadable");
    struct P { PopplerPage* p; ~P() { g_object_unref(p); } } pg{page};
    return renderPage(page, maxdim);
}

static Surf viaGhostscript(const std::string& path, int maxdim) {
    if (!findInPath("gs")) throw Fail("no ghostscript");
    std::string tmp = makeTempDir();
    std::string out = tmp + "/p.png";
    int dpi = 72;
    std::vector<std::string> av{"gs", "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-dNOPROMPT", "-sDEVICE=png16m", "-dFirstPage=1", "-dLastPage=1",
                                "-dTextAlphaBits=4", "-dGraphicsAlphaBits=4", "-r" + std::to_string(std::max(dpi, maxdim / 6)), "-dPDFSTOPONERROR=false",
                                "-sOutputFile=" + out, "-f", path};
    int rc = runChild(av, std::min<double>(12, remainingMs() / 1000.0));
    Surf r;
    if (rc == 0) {
        cairo_surface_t* cs = cairo_image_surface_create_from_png(out.c_str());
        if (cairo_surface_status(cs) == CAIRO_STATUS_SUCCESS) r = Surf(cs); else cairo_surface_destroy(cs);
    }
    removeTree(tmp);
    if (!r) throw Fail("ghostscript failed");
    return scaleFit(flattenOnWhite(std::move(r)), maxdim, true);
}

Surf renderPdfBlob(const Blob& b, const std::string& name, int maxdim) {
    bool enc = false;
    try { return viaPoppler(b.p, b.n, name, maxdim, enc); }
    catch (const Fail&) { if (enc) return coverLock(name, "pdf", maxdim); throw; }
}

Surf renderPdfFile(const std::string& path, const std::string& name, int maxdim) {
    Blob b = mapFile(path);
    bool enc = false;
    try { return viaPoppler(b.p, b.n, name, maxdim, enc); }
    catch (const Fail& f) {
        if (enc) return coverLock(name, "pdf", maxdim);
        try { return viaGhostscript(path, maxdim); } catch (const Fail&) {}
        throw Fail(std::string("pdf: ") + f.what());
    }
}

}  // namespace pt
