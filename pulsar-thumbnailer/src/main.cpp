// pulsar-thumbnailer - universal thumbnail generator (freedesktop thumbnailer compatible).
#include "cover.h"
#include "office.h"
#include "pdf.h"
#include <cstdio>
#include <cstring>
#include <functional>
#include <glib.h>
#include <malloc.h>
#include <sys/stat.h>
#include <unistd.h>
extern "C" {
#include <libavutil/log.h>
}

#ifndef PT_VERSION
#define PT_VERSION "0.1.0"
#endif

using namespace pt;

namespace {

bool inList(const std::string& e, std::initializer_list<const char*> l) { for (auto s : l) if (e == s) return true; return false; }

bool isImageExt(const std::string& e) {
    return inList(e, {"jpg", "jpeg", "jpe", "jfif", "png", "apng", "gif", "bmp", "dib", "webp", "tif", "tiff", "ico", "cur", "svg", "svgz", "heic", "heif", "hif", "avif", "avifs",
                      "jxl", "psd", "psb", "exr", "hdr", "xcf", "tga", "pnm", "pbm", "pgm", "ppm", "pam", "xpm", "xbm", "icns", "qoi", "dds", "pcx", "jp2", "j2k", "jpx", "sgi", "ras", "fits", "wbmp", "ani"}) ||
           inList(e, {"cr2", "cr3", "crw", "nef", "nrw", "arw", "sr2", "srf", "dng", "orf", "rw2", "raf", "pef", "srw", "x3f", "3fr", "erf", "kdc", "dcr", "mef", "mos", "mrw", "raw", "rwl", "iiq", "fff", "gpr"});
}
bool isAudioExt(const std::string& e) {
    return inList(e, {"aac", "wav", "wave", "m4a", "m4b", "m4r", "mp3", "mp2", "mp1", "flac", "ogg", "oga", "opus", "spx", "wma", "aiff", "aif", "aifc", "alac", "ape", "wv", "mka", "mpc", "mp+", "amr", "awb",
                      "ac3", "eac3", "dts", "caf", "au", "snd", "tta", "tak", "dsf", "dff", "mid", "midi", "weba", "ra", "mlp", "thd", "oma", "voc", "3ga", "adts"});
}
bool isVideoExt(const std::string& e) {
    return inList(e, {"mp4", "m4v", "mkv", "mov", "avi", "webm", "flv", "f4v", "wmv", "asf", "mpg", "mpeg", "mpe", "ts", "m2ts", "mts", "3gp", "3g2", "ogv", "ogm", "vob", "rm", "rmvb", "divx", "xvid",
                      "mxf", "gxf", "y4m", "qt", "swf", "m2v", "dv", "nut", "mk3d", "ivf", "bik", "mjpeg", "evo", "amv", "mod", "tod", "trp"});
}
bool isTextExt(const std::string& e) {
    return inList(e, {"txt", "md", "markdown", "rst", "log", "json", "xml", "yaml", "yml", "toml", "ini", "cfg", "conf", "c", "h", "cpp", "hpp", "cc", "cxx", "hh", "py", "js", "mjs", "ts", "tsx", "jsx", "java", "kt",
                      "rs", "go", "rb", "php", "sh", "bash", "zsh", "fish", "pl", "lua", "sql", "html", "htm", "css", "scss", "tex", "bib", "diff", "patch", "cs", "swift", "r", "m", "vala", "cmake", "mk", "nix",
                      "srt", "vtt", "ass", "csv", "tsv", "desktop", "service", "po", "pot", "gitignore", "env", "svelte", "vue"});
}

struct Env { std::string path, display, ext; int size; };

Surf finish(Surf s, int size) {
    if (!s) throw Fail("no image produced");
    return scaleFit(std::move(s), size);
}

Surf tryPdf(const Env& e) { return renderPdfFile(e.path, e.display, e.size); }
Surf tryOffice(const Env& e) {
    Blob b = mapFile(e.path);
    return officeThumb(e.path, b, e.ext, e.size, e.display);
}
Surf tryImage(const Env& e) { return loadImageFile(e.path, e.size); }
Surf tryMedia(const Env& e) {
    MediaResult r = probeMedia(e.path, nullptr, e.size);
    if (r.img) return std::move(r.img);
    if (r.hasAudio) return coverAudio(r.tags, e.path, e.size);
    throw Fail("no picture in media file");
}
Surf tryText(const Env& e) {
    Blob b = mapFile(e.path);
    if (!looksLikeText(b.p, b.n)) throw Fail("binary file");
    return coverText(b, e.ext, e.size);
}

Surf generate(const std::string& path, int size) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) throw Fail(std::string("cannot stat: ") + strerror(errno));
    if (S_ISDIR(st.st_mode)) throw Fail("is a directory");
    if (!S_ISREG(st.st_mode)) throw Fail("not a regular file");
    if (st.st_size == 0) throw Fail("empty file");
    Env e{path, baseName(path), extOf(path), size};
    auto head = readHead(path, 1024);
    const uint8_t* h = head.data(); size_t hn = head.size();
    auto has = [&](const char* m, size_t l) { return hn >= l && !memcmp(h, m, l); };
    bool magicPdf = false;
    for (size_t i = 0; i + 4 <= hn; ++i) if (!memcmp(h + i, "%PDF", 4)) { magicPdf = true; break; }
    bool magicOle = has("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8), magicRtf = has("{\\rtf", 5), magicZip = has("PK\x03\x04", 4);
    bool magicImg = looksLikeImage(h, hn) || (hn > 12 && !memcmp(h + 4, "ftyp", 4) && false);

    using F = std::function<Surf(const Env&)>;
    std::vector<std::pair<const char*, F>> order;
    auto add = [&](const char* n, F f) { for (auto& o : order) if (!strcmp(o.first, n)) return; order.push_back({n, f}); };
    if (e.ext == "pdf" || magicPdf) add("pdf", tryPdf);
    if (magicRtf || (magicOle && isOfficeExt(e.ext)) || isOfficeExt(e.ext)) {
        if (!(isImageExt(e.ext) || isVideoExt(e.ext) || isAudioExt(e.ext))) add("office", tryOffice);
    }
    if (isImageExt(e.ext)) add("image", tryImage);
    if (isAudioExt(e.ext) || isVideoExt(e.ext)) add("media", tryMedia);
    if (isTextExt(e.ext) && !magicZip && !magicOle) add("text", tryText);
    if (magicImg) add("image", tryImage);
    if (magicOle || magicZip || magicRtf) add("office", tryOffice);
    add("media", tryMedia);
    add("image", tryImage);
    add("text", tryText);
    std::string first;
    for (auto& o : order) {
        if (expired()) break;
        try { return finish(o.second(e), size); }
        catch (const Fail& f) { if (first.empty()) first = std::string(o.first) + ": " + f.what(); }
        catch (const std::bad_alloc&) { if (first.empty()) first = std::string(o.first) + ": out of memory"; }
        catch (const std::exception& x) { if (first.empty()) first = std::string(o.first) + ": " + x.what(); }
    }
    throw Fail(first.empty() ? "unsupported file" : first);
}

// ---------------------------------------------------------------- freedesktop cache
std::string cacheBase() {
    const char* x = getenv("XDG_CACHE_HOME");
    if (x && *x == '/') return x;
    const char* h = getenv("HOME");
    return std::string(h && *h ? h : "/tmp") + "/.cache";
}
void mkdirs(const std::string& d) {
    for (size_t i = 1; i <= d.size(); ++i)
        if (i == d.size() || d[i] == '/') { std::string p = d.substr(0, i); mkdir(p.c_str(), 0700); }
}

int cacheMode(const std::string& path, int req) {
    char rp[4096];
    if (!realpath(path.c_str(), rp)) { fprintf(stderr, "pulsar-thumbnailer: %s: %s\n", path.c_str(), strerror(errno)); return 1; }
    struct stat st;
    if (stat(rp, &st) != 0) return 1;
    gchar* uri = g_filename_to_uri(rp, nullptr, nullptr);
    if (!uri) { fprintf(stderr, "pulsar-thumbnailer: cannot build URI\n"); return 1; }
    std::string u = uri; g_free(uri);
    gchar* md5 = g_compute_checksum_for_string(G_CHECKSUM_MD5, u.c_str(), -1);
    std::string hash = md5; g_free(md5);
    int px = req <= 128 ? 128 : req <= 256 ? 256 : req <= 512 ? 512 : 1024;
    const char* dir = px == 128 ? "normal" : px == 256 ? "large" : px == 512 ? "x-large" : "xx-large";
    std::string base = cacheBase() + "/thumbnails/";
    std::string out = base + dir + "/" + hash + ".png";
    std::string failDir = base + "fail/pulsar-thumbnailer", failPath = failDir + "/" + hash + ".png";
    std::string mt = std::to_string((long long)st.st_mtime), sz = std::to_string((long long)st.st_size);
    std::string sw = std::string("pulsar-thumbnailer ") + PT_VERSION;
    std::map<std::string, std::string> t;
    if (readPngText(out, t) && t["Thumb::MTime"] == mt && t["Thumb::URI"] == u) { printf("%s\n", out.c_str()); return 0; }
    t.clear();
    if (readPngText(failPath, t) && t["Thumb::MTime"] == mt && t["Thumb::URI"] == u && t["Software"] == sw) {
        fprintf(stderr, "pulsar-thumbnailer: previously failed (fail marker present)\n");
        return 1;
    }
    TextChunks tc = {{"Thumb::URI", u}, {"Thumb::MTime", mt}, {"Thumb::Size", sz}, {"Software", sw}};
    try {
        Surf s = generate(rp, px);
        mkdirs(base + dir);
        writePng(s, out, tc);
        unlink(failPath.c_str());
        printf("%s\n", out.c_str());
        return 0;
    } catch (const std::exception& ex) {
        fprintf(stderr, "pulsar-thumbnailer: %s: %s\n", path.c_str(), ex.what());
        try {
            mkdirs(failDir);
            Surf m = newSurface(1, 1);
            writePng(m, failPath, tc);
        } catch (const std::exception&) {}
        return 1;
    }
}

void usage() {
    fprintf(stderr,
            "usage: pulsar-thumbnailer [-s SIZE] INPUT OUTPUT.png\n"
            "       pulsar-thumbnailer --cache [-s SIZE] INPUT\n"
            "Writes a PNG thumbnail (longest side <= SIZE, default 256).\n");
}
}  // namespace

int main(int argc, char** argv) {
    umask(077);
    mallopt(M_ARENA_MAX, 2);
    av_log_set_level(AV_LOG_QUIET);
    bool cache = false;
    int size = 256;
    std::vector<std::string> pos;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--cache") cache = true;
        else if (a == "-s" && i + 1 < argc) size = atoi(argv[++i]);
        else if (a.rfind("-s", 0) == 0 && a.size() > 2 && isdigit((unsigned char)a[2])) size = atoi(a.c_str() + 2);
        else if (a == "--version") { printf("pulsar-thumbnailer %s\n", PT_VERSION); return 0; }
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (a == "--") { for (++i; i < argc; ++i) pos.push_back(argv[i]); }
        else if (a.size() > 1 && a[0] == '-' && !(a.size() > 1 && a[1] == '/')) { usage(); return 2; }
        else pos.push_back(a);
    }
    if (size < 16) size = 16;
    if (size > 2048) size = 2048;
    if ((cache && pos.size() != 1) || (!cache && pos.size() != 2)) { usage(); return 2; }
    installWatchdog(20);
    setDeadline(18000);
    hardLimitAS(6LL << 30);
    int rc = 1;
    try {
        if (cache) rc = cacheMode(pos[0], size);
        else {
            Surf s = generate(pos[0], size);
            writePng(s, pos[1]);
            rc = 0;
        }
    } catch (const std::exception& e) {
        fprintf(stderr, "pulsar-thumbnailer: %s: %s\n", pos[0].c_str(), e.what());
        rc = 1;
    }
    fflush(stdout);
    _exit(rc);
}
