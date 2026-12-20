// Still image decoders: libjpeg (scaled), libpng (streaming), librsvg, libheif, libjxl, libraw, ffmpeg, pixbuf, ImageMagick.
#include "loaders.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <csetjmp>
#include <cstdio>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <jpeglib.h>
#include <jxl/decode.h>
#include <libheif/heif.h>
#include <libraw/libraw.h>
#include <librsvg/rsvg.h>
#include <png.h>
#include <unistd.h>

namespace pt {

template <size_t N>
static bool startsWith(const uint8_t* p, size_t n, const char (&m)[N], size_t off = 0) {
    return n >= off + N - 1 && memcmp(p + off, m, N - 1) == 0;
}

bool looksLikeImage(const uint8_t* p, size_t n) {
    return startsWith(p, n, "\xff\xd8\xff") || startsWith(p, n, "\x89PNG") || startsWith(p, n, "GIF8") || startsWith(p, n, "BM") ||
           (startsWith(p, n, "RIFF") && startsWith(p, n, "WEBP", 8)) || startsWith(p, n, "II*\0", 0) || startsWith(p, n, "MM\0*") ||
           startsWith(p, n, "8BPS") || startsWith(p, n, "\xff\x0a") || startsWith(p, n, "\0\0\0\x0c" "JXL ");
}

// ------------------------------------------------------------------ JPEG
struct JErr { jpeg_error_mgr pub; jmp_buf jb; };

static int exifOrientation(const uint8_t* p, size_t n) {
    // find APP1 Exif in JPEG
    size_t i = 2;
    while (i + 4 < n && p[i] == 0xFF) {
        uint8_t m = p[i + 1];
        if (m == 0xDA || m == 0xD9) break;
        size_t len = (p[i + 2] << 8) | p[i + 3];
        if (m == 0xE1 && len >= 14 && i + 2 + len <= n && memcmp(p + i + 4, "Exif\0\0", 6) == 0) {
            const uint8_t* t = p + i + 10; size_t tl = len - 8;
            if (tl < 8) return 1;
            bool le = t[0] == 'I';
            auto r16 = [&](size_t o) -> uint32_t { return o + 2 <= tl ? (le ? t[o] | (t[o + 1] << 8) : (t[o] << 8) | t[o + 1]) : 0; };
            auto r32 = [&](size_t o) -> uint32_t { return o + 4 <= tl ? (le ? (uint32_t)t[o] | (t[o + 1] << 8) | (t[o + 2] << 16) | ((uint32_t)t[o + 3] << 24) : ((uint32_t)t[o] << 24) | (t[o + 1] << 16) | (t[o + 2] << 8) | t[o + 3]) : 0; };
            size_t ifd = r32(4);
            uint32_t cnt = r16(ifd);
            for (uint32_t k = 0; k < cnt && k < 256; ++k) {
                size_t e = ifd + 2 + k * 12;
                if (r16(e) == 0x0112) { uint32_t v = r16(e + 8); return v >= 1 && v <= 8 ? v : 1; }
            }
            return 1;
        }
        i += 2 + len;
    }
    return 1;
}

Surf loadJpeg(const Blob& b, int maxdim, bool orient) {
    jpeg_decompress_struct c;
    JErr err;
    c.err = jpeg_std_error(&err.pub);
    err.pub.error_exit = [](j_common_ptr cc) { longjmp(((JErr*)cc->err)->jb, 1); };
    err.pub.output_message = [](j_common_ptr) {};
    std::vector<uint8_t> row;
    Surf out;
    if (setjmp(err.jb)) {
        jpeg_destroy_decompress(&c);
        if (out && c.output_scanline > 0 && c.output_scanline >= c.output_height / 2) {} else throw Fail("jpeg decode failed");
        return orient ? rotateExif(std::move(out), exifOrientation(b.p, b.n)) : std::move(out);
    }
    jpeg_create_decompress(&c);
    jpeg_mem_src(&c, b.p, b.n);
    jpeg_read_header(&c, TRUE);
    if (c.num_components == 4) { jpeg_destroy_decompress(&c); throw Fail("cmyk jpeg"); }
    int denom = 1;
    int m = std::max(c.image_width, c.image_height);
    while (denom < 8 && m / (denom * 2) >= maxdim) denom *= 2;
    if ((int64_t)c.image_width * c.image_height / (denom * denom) > kMaxPixels) { jpeg_destroy_decompress(&c); throw Fail("jpeg too large"); }
    c.scale_num = 1; c.scale_denom = denom;
    c.out_color_space = JCS_RGB;
    c.dct_method = JDCT_ISLOW;
    jpeg_start_decompress(&c);
    out = newSurface(c.output_width, c.output_height);
    cairo_surface_flush(out.get());
    row.resize((size_t)c.output_width * 3);
    while (c.output_scanline < c.output_height) {
        uint8_t* rp = row.data();
        uint32_t* o = (uint32_t*)(out.data() + (size_t)c.output_scanline * out.stride());
        if (jpeg_read_scanlines(&c, &rp, 1) != 1) break;
        for (unsigned x = 0; x < c.output_width; ++x) o[x] = 0xFF000000u | (row[x * 3] << 16) | (row[x * 3 + 1] << 8) | row[x * 3 + 2];
    }
    jpeg_finish_decompress(&c);
    jpeg_destroy_decompress(&c);
    cairo_surface_mark_dirty(out.get());
    return orient ? rotateExif(std::move(out), exifOrientation(b.p, b.n)) : std::move(out);
}

// ------------------------------------------------------------------ PNG (streaming box downscale for huge images)
struct PngSrc { const uint8_t* p; size_t n, pos; };

Surf loadPng(const Blob& b, int maxdim) {
    PngSrc src{b.p, b.n, 0};
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    Surf out;
    std::vector<uint8_t> full;
    if (!png || !info) throw Fail("png init");
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        throw Fail("png decode failed");
    }
    png_set_read_fn(png, &src, [](png_structp pp, png_bytep d, size_t l) {
        PngSrc* s = (PngSrc*)png_get_io_ptr(pp);
        if (s->pos + l > s->n) png_error(pp, "eof");
        memcpy(d, s->p + s->pos, l); s->pos += l;
    });
    png_set_user_limits(png, 1u << 30, 1u << 30);
    png_read_info(png, info);
    uint32_t w = png_get_image_width(png, info), h = png_get_image_height(png, info);
    int ct = png_get_color_type(png, info), bd = png_get_bit_depth(png, info);
    int interlace = png_get_interlace_type(png, info);
    if (bd == 16) png_set_strip_16(png);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    png_set_filler(png, 0xFF, PNG_FILLER_AFTER);   // no-op when alpha present
    int passes = png_set_interlace_handling(png);
    png_read_update_info(png, info);
    size_t rb = png_get_rowbytes(png, info);
    if (rb < (size_t)w * 4) png_error(png, "unexpected row size");
    int64_t pixels = (int64_t)w * h;
    if (interlace != PNG_INTERLACE_NONE && pixels > 60'000'000) png_error(png, "interlaced png too large");
    if (w > 1000000 || h > 1000000) png_error(png, "png too large");
    if (interlace != PNG_INTERLACE_NONE || pixels <= (int64_t)maxdim * maxdim * 4 || (w <= (uint32_t)maxdim && h <= (uint32_t)maxdim)) {
        if (pixels > kMaxPixels) png_error(png, "png too large");
        full.resize((size_t)h * rb);
        std::vector<png_bytep> rows(h);
        for (uint32_t y = 0; y < h; ++y) rows[y] = full.data() + y * rb;
        (void)passes;
        png_read_image(png, rows.data());
        png_destroy_read_struct(&png, &info, nullptr);
        return fromRGBA(full.data(), w, h, (int)rb);
    }
    // streaming box average
    double f = (double)maxdim / std::max(w, h);
    uint32_t ow = std::max(1, (int)std::lround(w * f)), oh = std::max(1, (int)std::lround(h * f));
    std::vector<uint32_t> xmap(w);
    for (uint32_t x = 0; x < w; ++x) xmap[x] = std::min<uint64_t>(ow - 1, (uint64_t)x * ow / w);
    std::vector<uint64_t> acc((size_t)ow * 4, 0);
    std::vector<uint32_t> cnt(ow, 0);
    std::vector<uint8_t> row(rb);
    out = newSurface(ow, oh);
    cairo_surface_flush(out.get());
    uint32_t curOy = 0;
    auto flush = [&](uint32_t oy) {
        uint32_t* o = (uint32_t*)(out.data() + (size_t)oy * out.stride());
        for (uint32_t x = 0; x < ow; ++x) {
            uint64_t n = std::max<uint32_t>(1, cnt[x]);
            uint64_t a = acc[x * 4 + 3] / n;
            uint64_t r = acc[x * 4], g = acc[x * 4 + 1], bl = acc[x * 4 + 2];
            // acc holds premultiplied-by-255 sums: value*alpha
            uint64_t den = acc[x * 4 + 3] ? acc[x * 4 + 3] : 1;
            uint8_t R = (uint8_t)(r / den), G = (uint8_t)(g / den), B = (uint8_t)(bl / den);
            o[x] = ((uint32_t)a << 24) | ((uint32_t)(R * a / 255) << 16) | ((uint32_t)(G * a / 255) << 8) | (uint32_t)(B * a / 255);
        }
        std::fill(acc.begin(), acc.end(), 0);
        std::fill(cnt.begin(), cnt.end(), 0);
    };
    for (uint32_t y = 0; y < h; ++y) {
        uint32_t oy = std::min<uint64_t>(oh - 1, (uint64_t)y * oh / h);
        if (oy != curOy) { flush(curOy); curOy = oy; }
        png_read_row(png, row.data(), nullptr);
        const uint8_t* p = row.data();
        for (uint32_t x = 0; x < w; ++x, p += 4) {
            uint64_t* a = &acc[xmap[x] * 4];
            uint32_t al = p[3];
            a[0] += p[0] * al; a[1] += p[1] * al; a[2] += p[2] * al; a[3] += al;
            cnt[xmap[x]]++;
        }
        if ((y & 1023) == 0 && expired()) png_error(png, "timeout");
    }
    flush(curOy);
    png_destroy_read_struct(&png, &info, nullptr);
    cairo_surface_mark_dirty(out.get());
    return out;
}

// ------------------------------------------------------------------ SVG
Surf loadSvg(const Blob& b, int maxdim) {
    GError* err = nullptr;
    RsvgHandle* h = rsvg_handle_new_from_data(b.p, b.n, &err);
    if (!h) { std::string m = err ? err->message : "svg"; if (err) g_error_free(err); throw Fail("svg: " + m); }
    double w = 0, hh = 0;
    gdouble iw, ih;
    if (rsvg_handle_get_intrinsic_size_in_pixels(h, &iw, &ih)) { w = iw; hh = ih; }
    else {
        RsvgRectangle r;
        // fall back to the geometry of the whole document
        if (rsvg_handle_get_geometry_for_element(h, nullptr, nullptr, &r, &err) && r.width > 0) { w = r.x + r.width; hh = r.y + r.height; }
        if (err) g_error_free(err), err = nullptr;
    }
    if (w < 1 || hh < 1 || !std::isfinite(w) || !std::isfinite(hh)) { w = 512; hh = 512; }
    double f = (double)maxdim / std::max(w, hh);
    int ow = std::max(1, (int)std::lround(w * f)), oh = std::max(1, (int)std::lround(hh * f));
    Surf s = newSurface(ow, oh);
    cairo_t* cr = cairo_create(s.get());
    RsvgRectangle vp{0, 0, (double)ow, (double)oh};
    gboolean ok = rsvg_handle_render_document(h, cr, &vp, &err);
    cairo_destroy(cr);
    g_object_unref(h);
    if (!ok) { std::string m = err ? err->message : "render"; if (err) g_error_free(err); throw Fail("svg: " + m); }
    return s;
}

// ------------------------------------------------------------------ HEIF / AVIF
Surf loadHeif(const Blob& b, int maxdim) {
    heif_context* ctx = heif_context_alloc();
    struct Guard { heif_context* c; heif_image_handle* h = nullptr; heif_image* i = nullptr; ~Guard() { if (i) heif_image_release(i); if (h) heif_image_handle_release(h); heif_context_free(c); } } g{ctx};
    heif_error e = heif_context_read_from_memory_without_copy(ctx, b.p, b.n, nullptr);
    if (e.code != heif_error_Ok) throw Fail(std::string("heif: ") + e.message);
    e = heif_context_get_primary_image_handle(ctx, &g.h);
    if (e.code != heif_error_Ok) throw Fail(std::string("heif: ") + e.message);
    int W = heif_image_handle_get_width(g.h), H = heif_image_handle_get_height(g.h);
    if ((int64_t)W * H > 200'000'000) throw Fail("heif too large");
    // an embedded thumbnail is far cheaper to decode when large enough
    heif_image_handle* use = g.h;
    heif_image_handle* th = nullptr;
    if (std::max(W, H) > maxdim * 2) {
        heif_item_id ids[8];
        int n = heif_image_handle_get_list_of_thumbnail_IDs(g.h, ids, 8);
        for (int i = 0; i < n && !th; ++i) {
            heif_image_handle* t;
            if (heif_image_handle_get_thumbnail(g.h, ids[i], &t).code == heif_error_Ok) {
                if (std::max(heif_image_handle_get_width(t), heif_image_handle_get_height(t)) >= maxdim) th = t; else heif_image_handle_release(t);
            }
        }
        if (th) use = th;
    }
    heif_decoding_options* opt = heif_decoding_options_alloc();
    opt->convert_hdr_to_8bit = 1;
    e = heif_decode_image(use, &g.i, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, opt);
    heif_decoding_options_free(opt);
    if (th) heif_image_handle_release(th);
    if (e.code != heif_error_Ok) throw Fail(std::string("heif: ") + e.message);
    int stride = 0;
    const uint8_t* d = heif_image_get_plane_readonly(g.i, heif_channel_interleaved, &stride);
    if (!d) throw Fail("heif: no pixels");
    return fromRGBA(d, heif_image_get_primary_width(g.i), heif_image_get_primary_height(g.i), stride);
}

// ------------------------------------------------------------------ JPEG XL
Surf loadJxl(const Blob& b, int) {
    JxlDecoder* dec = JxlDecoderCreate(nullptr);
    if (!dec) throw Fail("jxl init");
    struct G { JxlDecoder* d; ~G() { JxlDecoderDestroy(d); } } g{dec};
    if (JxlDecoderSubscribeEvents(dec, JXL_DEC_BASIC_INFO | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS) throw Fail("jxl init");
    JxlDecoderSetInput(dec, b.p, b.n);
    JxlDecoderCloseInput(dec);
    JxlPixelFormat fmt{4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    std::vector<uint8_t> buf;
    uint32_t w = 0, h = 0;
    for (;;) {
        JxlDecoderStatus st = JxlDecoderProcessInput(dec);
        if (st == JXL_DEC_BASIC_INFO) {
            JxlBasicInfo bi;
            if (JxlDecoderGetBasicInfo(dec, &bi) != JXL_DEC_SUCCESS) throw Fail("jxl info");
            w = bi.xsize; h = bi.ysize;
            if ((int64_t)w * h > 100'000'000 || !w || !h) throw Fail("jxl too large");
        } else if (st == JXL_DEC_NEED_IMAGE_OUT_BUFFER) {
            size_t sz = 0;
            if (JxlDecoderImageOutBufferSize(dec, &fmt, &sz) != JXL_DEC_SUCCESS) throw Fail("jxl buffer");
            buf.resize(sz);
            if (JxlDecoderSetImageOutBuffer(dec, &fmt, buf.data(), sz) != JXL_DEC_SUCCESS) throw Fail("jxl buffer");
        } else if (st == JXL_DEC_FULL_IMAGE || st == JXL_DEC_SUCCESS) {
            break;
        } else if (st == JXL_DEC_ERROR || st == JXL_DEC_NEED_MORE_INPUT) {
            throw Fail("jxl decode failed");
        }
    }
    if (buf.empty()) throw Fail("jxl: no image");
    return fromRGBA(buf.data(), w, h, w * 4);
}

// ------------------------------------------------------------------ RAW
Surf loadRaw(const Blob& b, int maxdim) {
    auto* lr = new LibRaw();
    struct G { LibRaw* l; ~G() { l->recycle(); delete l; } } g{lr};
    if (lr->open_buffer((void*)b.p, b.n) != LIBRAW_SUCCESS) throw Fail("raw: cannot open");
    int flip = lr->imgdata.sizes.flip;
    int exif = flip == 3 ? 3 : flip == 5 ? 8 : flip == 6 ? 6 : 1;
    if (lr->unpack_thumb() == LIBRAW_SUCCESS) {
        libraw_processed_image_t* t = lr->dcraw_make_mem_thumb();
        if (t) {
            struct T { libraw_processed_image_t* t; ~T() { LibRaw::dcraw_clear_mem(t); } } tg{t};
            try {
                if (t->type == LIBRAW_IMAGE_JPEG) {
                    Blob jb; jb.p = t->data; jb.n = t->data_size;
                    Surf s = loadJpeg(jb, maxdim, false);
                    // prefer the JPEG's own EXIF orientation when present
                    int o = exifOrientation(t->data, t->data_size);
                    return rotateExif(std::move(s), o > 1 ? o : exif);
                } else if (t->type == LIBRAW_IMAGE_BITMAP && t->colors == 3 && t->bits == 8) {
                    return rotateExif(fromRGB(t->data, t->width, t->height, t->width * 3), exif);
                }
            } catch (const Fail&) {}
        }
    }
    lr->recycle();
    if (lr->open_buffer((void*)b.p, b.n) != LIBRAW_SUCCESS) throw Fail("raw: cannot open");
    lr->imgdata.params.half_size = 1;
    lr->imgdata.params.use_camera_wb = 1;
    lr->imgdata.params.output_bps = 8;
    lr->imgdata.params.user_flip = -1;
    if (lr->unpack() != LIBRAW_SUCCESS || lr->dcraw_process() != LIBRAW_SUCCESS) throw Fail("raw: decode failed");
    int err = 0;
    libraw_processed_image_t* im = lr->dcraw_make_mem_image(&err);
    if (!im) throw Fail("raw: no image");
    struct T { libraw_processed_image_t* t; ~T() { LibRaw::dcraw_clear_mem(t); } } tg{im};
    if (im->colors != 3 || im->bits != 8) throw Fail("raw: unsupported layout");
    return fromRGB(im->data, im->width, im->height, im->width * 3);
}

// ------------------------------------------------------------------ pixbuf fallback (xpm, icns, ani, qtif, ...)
static Surf loadPixbuf(const Blob& b, int maxdim) {
    GdkPixbufLoader* l = gdk_pixbuf_loader_new();
    g_signal_connect(l, "size-prepared", G_CALLBACK(+[](GdkPixbufLoader* ld, gint w, gint h, gpointer d) {
        int m = *(int*)d;
        if (std::max(w, h) > m) { double f = (double)m / std::max(w, h); gdk_pixbuf_loader_set_size(ld, std::max(1, (int)(w * f)), std::max(1, (int)(h * f))); }
    }), &maxdim);
    GError* err = nullptr;
    gboolean ok = gdk_pixbuf_loader_write(l, b.p, b.n, &err);
    if (ok) ok = gdk_pixbuf_loader_close(l, &err);
    GdkPixbuf* pb = ok ? gdk_pixbuf_loader_get_pixbuf(l) : nullptr;
    if (!pb) { if (err) g_error_free(err); g_object_unref(l); throw Fail("pixbuf failed"); }
    g_object_ref(pb);
    GdkPixbuf* o = gdk_pixbuf_apply_embedded_orientation(pb);
    g_object_unref(pb); g_object_unref(l);
    if (!o) throw Fail("pixbuf failed");
    int w = gdk_pixbuf_get_width(o), h = gdk_pixbuf_get_height(o), st = gdk_pixbuf_get_rowstride(o);
    Surf s = gdk_pixbuf_get_has_alpha(o) ? fromRGBA(gdk_pixbuf_get_pixels(o), w, h, st) : fromRGB(gdk_pixbuf_get_pixels(o), w, h, st);
    g_object_unref(o);
    return s;
}

static Surf loadMagick(const std::string& path, int maxdim) {
    std::string tmp = makeTempDir();
    std::string out = tmp + "/o.png";
    int s = std::max(maxdim, 16);
    std::vector<std::string> av{"magick", "-limit", "memory", "512MiB", "-limit", "map", "1GiB", "-limit", "disk", "1GiB",
                                path + "[0]", "-auto-orient", "-thumbnail", std::to_string(s) + "x" + std::to_string(s) + ">", "png32:" + out};
    int rc = runChild(av, std::min<double>(15, remainingMs() / 1000.0), "");
    Surf r;
    if (rc == 0) {
        cairo_surface_t* cs = cairo_image_surface_create_from_png(out.c_str());
        if (cairo_surface_status(cs) == CAIRO_STATUS_SUCCESS) r = Surf(cs); else cairo_surface_destroy(cs);
    }
    removeTree(tmp);
    if (!r) throw Fail("imagemagick failed");
    return r;
}

// ------------------------------------------------------------------ dispatcher
static bool isRawExt(const std::string& e) {
    static const char* x[] = {"cr2", "cr3", "crw", "nef", "nrw", "arw", "sr2", "srf", "dng", "orf", "rw2", "raf", "pef", "srw", "x3f", "3fr", "erf", "kdc",
                              "dcr", "mef", "mos", "mrw", "raw", "rwl", "iiq", "fff", "gpr", "cap", "braw"};
    for (auto s : x) if (e == s) return true;
    return false;
}

Surf loadImageBlob(const Blob& b, const std::string& ext, int maxdim, bool allowExternal) {
    if (b.n < 4) throw Fail("image too small");
    const uint8_t* p = b.p; size_t n = b.n;
    std::string e = lower(ext);
    // ordered list of attempts
    enum K { JPEG, PNG, SVG, HEIF, JXL, RAW, FFMPEG, PIXBUF, MAGICK };
    std::vector<K> order;
    bool tiffLike = startsWith(p, n, "II*\0") || startsWith(p, n, "MM\0*") || startsWith(p, n, "IIU\0") || startsWith(p, n, "IIRO") || startsWith(p, n, "FUJIFILMCCD");
    if (isRawExt(e) || (startsWith(p, n, "FUJIFILMCCD")) || startsWith(p, n, "II\x1a\0\0\0HEAPCCDR") || startsWith(p, n, "IIRO") || startsWith(p, n, "IIU\0")) order.push_back(RAW);
    if (startsWith(p, n, "\xff\xd8\xff")) order.push_back(JPEG);
    else if (startsWith(p, n, "\x89PNG")) order.push_back(PNG);
    else if (startsWith(p, n, "\xff\x0a") || startsWith(p, n, "\0\0\0\x0c" "JXL ")) order.push_back(JXL);
    else if (n > 12 && memcmp(p + 4, "ftyp", 4) == 0) order.push_back(HEIF);
    else if (e == "svg" || e == "svgz" || startsWith(p, n, "\x1f\x8b")) order.push_back(SVG);
    else {
        // textual svg?
        std::string head((const char*)p, std::min<size_t>(n, 2048));
        if (head.find("<svg") != std::string::npos) order.push_back(SVG);
    }
    if (tiffLike && !isRawExt(e)) order.push_back(RAW);   // DNG-like tiffs that the ffmpeg tiff decoder cannot open
    order.push_back(FFMPEG);
    order.push_back(PIXBUF);
    if (allowExternal) order.push_back(MAGICK);
    std::string last = "unsupported image";
    for (K k : order) {
        if (expired()) break;
        try {
            Surf s;
            switch (k) {
                case JPEG: s = loadJpeg(b, maxdim); break;
                case PNG: s = loadPng(b, maxdim); break;
                case SVG: s = loadSvg(b, maxdim); break;
                case HEIF: s = loadHeif(b, maxdim); break;
                case JXL: s = loadJxl(b, maxdim); break;
                case RAW: s = loadRaw(b, maxdim); break;
                case FFMPEG: { MediaResult r = probeMedia("", &b, maxdim); s = std::move(r.img); if (r.hasAudio && !s) throw Fail("audio"); break; }
                case PIXBUF: s = loadPixbuf(b, maxdim); break;
                case MAGICK: throw Fail("magick needs a path");
            }
            if (s) { if (k == SVG) return s; return scaleFit(std::move(s), maxdim); }
        } catch (const Fail& f) { last = f.what(); if (getenv("PT_DEBUG")) fprintf(stderr, "loader %d: %s\n", (int)k, f.what()); }
        catch (const std::bad_alloc&) { last = "out of memory"; }
    }
    throw Fail(last);
}

Surf loadImageFile(const std::string& path, int maxdim) {
    Blob b = mapFile(path);
    try {
        return loadImageBlob(b, extOf(path), maxdim);
    } catch (const Fail&) {
        return loadMagick(path, maxdim);   // xcf, psb, exotic formats if ImageMagick is around
    }
}

}  // namespace pt
