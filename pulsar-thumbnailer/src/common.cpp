#include "common.h"
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <ftw.h>
#include <iconv.h>
#include <mutex>
#include <png.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <atomic>
#include <algorithm>
#include <chrono>

extern char** environ;

namespace pt {

// ---------------------------------------------------------------- surfaces
Surf newSurface(int w, int h) {
    if (w <= 0 || h <= 0 || (int64_t)w * h > kMaxPixels || w > 60000 || h > 60000) throw Fail("bad image size");
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); throw Fail("out of memory"); }
    return Surf(s);
}

static inline uint32_t premul(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (a == 255) return 0xFF000000u | (r << 16) | (g << 8) | b;
    if (a == 0) return 0;
    return ((uint32_t)a << 24) | ((uint32_t)((r * a + 127) / 255) << 16) | ((uint32_t)((g * a + 127) / 255) << 8) | (uint32_t)((b * a + 127) / 255);
}

Surf fromRGBA(const uint8_t* px, int w, int h, int stride) {
    Surf s = newSurface(w, h);
    cairo_surface_flush(s.get());
    for (int y = 0; y < h; ++y) {
        const uint8_t* in = px + (size_t)y * stride;
        uint32_t* out = (uint32_t*)(s.data() + (size_t)y * s.stride());
        for (int x = 0; x < w; ++x, in += 4) out[x] = premul(in[0], in[1], in[2], in[3]);
    }
    cairo_surface_mark_dirty(s.get());
    return s;
}
Surf fromBGRAStraight(const uint8_t* px, int w, int h, int stride) {
    Surf s = newSurface(w, h);
    cairo_surface_flush(s.get());
    for (int y = 0; y < h; ++y) {
        const uint8_t* in = px + (size_t)y * stride;
        uint32_t* out = (uint32_t*)(s.data() + (size_t)y * s.stride());
        for (int x = 0; x < w; ++x, in += 4) out[x] = premul(in[2], in[1], in[0], in[3]);
    }
    cairo_surface_mark_dirty(s.get());
    return s;
}
Surf fromRGB(const uint8_t* px, int w, int h, int stride) {
    Surf s = newSurface(w, h);
    cairo_surface_flush(s.get());
    for (int y = 0; y < h; ++y) {
        const uint8_t* in = px + (size_t)y * stride;
        uint32_t* out = (uint32_t*)(s.data() + (size_t)y * s.stride());
        for (int x = 0; x < w; ++x, in += 3) out[x] = 0xFF000000u | (in[0] << 16) | (in[1] << 8) | in[2];
    }
    cairo_surface_mark_dirty(s.get());
    return s;
}

static Surf scaleOnce(const Surf& s, int nw, int nh, cairo_filter_t f) {
    Surf d = newSurface(nw, nh);
    cairo_t* cr = cairo_create(d.get());
    cairo_scale(cr, (double)nw / s.w(), (double)nh / s.h());
    cairo_set_source_surface(cr, s.get(), 0, 0);
    cairo_pattern_t* pat = cairo_get_source(cr);
    cairo_pattern_set_filter(pat, f);
    cairo_pattern_set_extend(pat, CAIRO_EXTEND_PAD);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_destroy(cr);
    return d;
}

Surf scaleFit(Surf s, int maxdim, bool allowUpscale) {
    if (!s) return s;
    int m = std::max(s.w(), s.h());
    if (m == maxdim || (m < maxdim && !allowUpscale)) return s;
    double f = (double)maxdim / m;
    int nw = std::max(1, (int)std::lround(s.w() * f)), nh = std::max(1, (int)std::lround(s.h() * f));
    // halve repeatedly (2x2 box) until within 2x, then a final good-quality resample
    while (s.w() >= nw * 2 && s.h() >= nh * 2) s = scaleOnce(s, s.w() / 2, s.h() / 2, CAIRO_FILTER_BILINEAR);
    return scaleOnce(s, nw, nh, f < 1 ? CAIRO_FILTER_GOOD : CAIRO_FILTER_BEST);
}

Surf rotateDegrees(Surf s, int deg) {
    deg = ((deg % 360) + 360) % 360;
    if (deg == 0 || !s) return s;
    bool sw = deg == 90 || deg == 270;
    Surf d = newSurface(sw ? s.h() : s.w(), sw ? s.w() : s.h());
    cairo_t* cr = cairo_create(d.get());
    if (deg == 90) { cairo_translate(cr, s.h(), 0); cairo_rotate(cr, M_PI / 2); }
    else if (deg == 180) { cairo_translate(cr, s.w(), s.h()); cairo_rotate(cr, M_PI); }
    else { cairo_translate(cr, 0, s.w()); cairo_rotate(cr, -M_PI / 2); }
    cairo_set_source_surface(cr, s.get(), 0, 0);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_destroy(cr);
    return d;
}

Surf rotateExif(Surf s, int o) {
    if (!s || o <= 1 || o > 8) return s;
    bool flip = (o == 2 || o == 4 || o == 5 || o == 7);
    int rot = (o == 3 || o == 4) ? 180 : (o == 6 || o == 7) ? 90 : (o == 8 || o == 5) ? 270 : 0;
    if (flip) {
        Surf d = newSurface(s.w(), s.h());
        cairo_t* cr = cairo_create(d.get());
        cairo_translate(cr, s.w(), 0);
        cairo_scale(cr, -1, 1);
        cairo_set_source_surface(cr, s.get(), 0, 0);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_paint(cr);
        cairo_destroy(cr);
        s = std::move(d);
    }
    return rotateDegrees(std::move(s), rot);
}

Surf flattenOnWhite(Surf s) {
    Surf d = newSurface(s.w(), s.h());
    cairo_t* cr = cairo_create(d.get());
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_set_source_surface(cr, s.get(), 0, 0);
    cairo_paint(cr);
    cairo_destroy(cr);
    return d;
}

double meanLuma(const Surf& s) {
    if (!s) return 0;
    cairo_surface_flush(s.get());
    double sum = 0; int64_t n = 0;
    int sy = std::max(1, s.h() / 48), sx = std::max(1, s.w() / 48);
    for (int y = 0; y < s.h(); y += sy) {
        const uint32_t* r = (const uint32_t*)(s.data() + (size_t)y * s.stride());
        for (int x = 0; x < s.w(); x += sx) {
            uint32_t p = r[x];
            sum += 0.299 * ((p >> 16) & 255) + 0.587 * ((p >> 8) & 255) + 0.114 * (p & 255);
            ++n;
        }
    }
    return n ? sum / n : 0;
}

// ---------------------------------------------------------------- blobs
Blob& Blob::operator=(Blob&& o) noexcept {
    if (this == &o) return *this;
    if (map) munmap(map, mapLen);
    own = std::move(o.own);
    map = o.map; mapLen = o.mapLen; n = o.n;
    p = o.map ? (const uint8_t*)map : own.data();
    o.map = nullptr; o.mapLen = 0; o.p = nullptr; o.n = 0;
    return *this;
}
Blob::~Blob() { if (map) munmap(map, mapLen); }
Blob Blob::fromVector(std::vector<uint8_t> v) {
    Blob b; b.own = std::move(v); b.p = b.own.data(); b.n = b.own.size(); return b;
}
Blob mapFile(const std::string& path) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) throw Fail("cannot open " + path + ": " + strerror(errno));
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); throw Fail("not a regular file"); }
    if (st.st_size == 0) { close(fd); throw Fail("empty file"); }
    void* m = mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (m == MAP_FAILED) throw Fail("cannot map file");
    Blob b; b.map = m; b.mapLen = st.st_size; b.p = (const uint8_t*)m; b.n = st.st_size;
    return b;
}
std::vector<uint8_t> readHead(const std::string& path, size_t n) {
    std::vector<uint8_t> v(n);
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) throw Fail("cannot open " + path + ": " + strerror(errno));
    ssize_t r = read(fd, v.data(), n);
    close(fd);
    v.resize(r > 0 ? r : 0);
    return v;
}

// ---------------------------------------------------------------- time
static std::atomic<int64_t> gDeadline{0};
int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void setDeadline(int64_t ms) { gDeadline = nowMs() + ms; }
bool expired() { int64_t d = gDeadline; return d && nowMs() > d; }
int64_t remainingMs() { int64_t d = gDeadline; return d ? std::max<int64_t>(0, d - nowMs()) : 1000000; }

// ---------------------------------------------------------------- children / watchdog
static std::atomic<pid_t> gChildren[8];
static std::mutex gTmpMu;
static std::vector<std::string> gTmpDirs;

static void killChildren() {
    for (auto& c : gChildren) { pid_t p = c.load(); if (p > 0) { kill(-p, SIGKILL); kill(p, SIGKILL); } }
}

int hardLimitAS(int64_t bytes) {
    struct rlimit rl{(rlim_t)bytes, (rlim_t)bytes};
    return setrlimit(RLIMIT_AS, &rl);
}

int runChild(const std::vector<std::string>& argv, double timeoutSec, const std::string& stdoutPath) {
    if (argv.empty()) return -1;
    std::vector<char*> av;
    for (auto& a : argv) av.push_back(const_cast<char*>(a.c_str()));
    av.push_back(nullptr);
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    if (stdoutPath.empty()) posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    else posix_spawn_file_actions_addopen(&fa, 1, stdoutPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t at; posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    // children (LibreOffice, ghostscript) need a normal address space: lift our own RLIMIT_AS for the spawn.
    struct rlimit old; getrlimit(RLIMIT_AS, &old);
    struct rlimit big = old; big.rlim_cur = old.rlim_max;
    setrlimit(RLIMIT_AS, &big);
    pid_t pid = -1;
    int rc = posix_spawnp(&pid, av[0], &fa, &at, av.data(), environ);
    setrlimit(RLIMIT_AS, &old);
    posix_spawn_file_actions_destroy(&fa); posix_spawnattr_destroy(&at);
    if (rc != 0) return -1;
    int slot = -1;
    for (int i = 0; i < 8; ++i) { pid_t z = 0; if (gChildren[i].compare_exchange_strong(z, pid)) { slot = i; break; } }
    int64_t end = nowMs() + (int64_t)(timeoutSec * 1000);
    int status = 0, result = -1;
    for (;;) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) { result = WIFEXITED(status) ? WEXITSTATUS(status) : -1; break; }
        if (w < 0 && errno != EINTR) break;
        if (nowMs() > end || expired()) {
            kill(-pid, SIGKILL); kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            result = -1;
            break;
        }
        usleep(5000);
    }
    kill(-pid, SIGKILL);   // reap stragglers of the group (e.g. soffice.bin)
    if (slot >= 0) gChildren[slot] = 0;
    return result;
}

static int rmCb(const char* p, const struct stat*, int, struct FTW*) { remove(p); return 0; }
void removeTree(const std::string& dir) { if (!dir.empty()) nftw(dir.c_str(), rmCb, 16, FTW_DEPTH | FTW_PHYS); }

std::string makeTempDir() {
    const char* base = getenv("TMPDIR");
    std::string t = std::string(base && *base ? base : "/tmp") + "/pulsar-thumb-XXXXXX";
    std::vector<char> b(t.begin(), t.end()); b.push_back(0);
    if (!mkdtemp(b.data())) throw Fail("cannot create temp dir");
    std::string d = b.data();
    std::lock_guard<std::mutex> l(gTmpMu);
    gTmpDirs.push_back(d);
    return d;
}

void installWatchdog(int seconds) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGALRM, [](int) { const char m[] = "pulsar-thumbnailer: timeout\n"; if (write(2, m, sizeof m - 1)) {} _exit(124); });
    alarm(seconds + 5);   // last resort if the thread below is wedged
    std::thread([seconds] {
        std::this_thread::sleep_for(std::chrono::seconds(seconds));
        killChildren();
        { std::lock_guard<std::mutex> l(gTmpMu); for (auto& d : gTmpDirs) removeTree(d); }
        const char m[] = "pulsar-thumbnailer: timeout\n";
        if (write(2, m, sizeof m - 1)) {}
        _exit(124);
    }).detach();
}

bool findInPath(const std::string& name, std::string* full) {
    const char* p = getenv("PATH");
    std::string path = p ? p : "/usr/bin:/bin";
    size_t i = 0;
    while (i <= path.size()) {
        size_t j = path.find(':', i);
        if (j == std::string::npos) j = path.size();
        std::string c = (j > i ? path.substr(i, j - i) : ".") + "/" + name;
        if (access(c.c_str(), X_OK) == 0) { if (full) *full = c; return true; }
        i = j + 1;
    }
    return false;
}

// ---------------------------------------------------------------- strings
std::string lower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string baseName(const std::string& p) { size_t i = p.rfind('/'); return i == std::string::npos ? p : p.substr(i + 1); }
std::string extOf(const std::string& p) {
    std::string b = baseName(p);
    size_t i = b.rfind('.');
    return (i == std::string::npos || i == 0) ? "" : lower(b.substr(i + 1));
}
std::string stemOf(const std::string& p) {
    std::string b = baseName(p);
    size_t i = b.rfind('.');
    return (i == std::string::npos || i == 0) ? b : b.substr(0, i);
}
bool utf8Valid(const std::string& s) {
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = s[i];
        int l = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!l || i + l > n) return false;
        for (int k = 1; k < l; ++k) if (((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
        i += l;
    }
    return true;
}
void appendUtf8(std::string& o, uint32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    else if (c <= 0x10FFFF) { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
}
std::string toUtf8(const std::string& s, const char* cp) {
    iconv_t cd = iconv_open("UTF-8", cp);
    std::string out;
    if (cd == (iconv_t)-1) { for (unsigned char c : s) appendUtf8(out, c); return out; }
    std::vector<char> buf(s.size() * 4 + 8);
    char* in = const_cast<char*>(s.data()); size_t inl = s.size();
    char* o = buf.data(); size_t ol = buf.size();
    while (inl > 0) {
        size_t r = iconv(cd, &in, &inl, &o, &ol);
        if (r == (size_t)-1) {
            if (errno == EILSEQ || errno == EINVAL) { if (inl) { ++in; --inl; } if (ol) { *o++ = '?'; --ol; } }
            else break;
        }
    }
    iconv_close(cd);
    return std::string(buf.data(), o - buf.data());
}

// ---------------------------------------------------------------- PNG
void writePng(const Surf& s, const std::string& path, const TextChunks& text) {
    if (!s) throw Fail("no image");
    std::string tmp = path + ".tmp" + std::to_string(getpid());
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) throw Fail("cannot write " + path + ": " + strerror(errno));
    fchmod(fileno(f), 0600);
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    std::vector<uint8_t> row((size_t)s.w() * 4);
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        if (png) png_destroy_write_struct(&png, &info);
        fclose(f); unlink(tmp.c_str());
        throw Fail("png encoding failed");
    }
    png_init_io(png, f);
    png_set_IHDR(png, info, s.w(), s.h(), 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_set_compression_level(png, 6);
    std::vector<png_text> t(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        t[i] = png_text{};
        t[i].compression = PNG_TEXT_COMPRESSION_NONE;
        t[i].key = const_cast<char*>(text[i].first.c_str());
        t[i].text = const_cast<char*>(text[i].second.c_str());
        t[i].text_length = text[i].second.size();
    }
    if (!t.empty()) png_set_text(png, info, t.data(), (int)t.size());
    png_write_info(png, info);
    cairo_surface_flush(s.get());
    for (int y = 0; y < s.h(); ++y) {
        const uint32_t* in = (const uint32_t*)(s.data() + (size_t)y * s.stride());
        for (int x = 0; x < s.w(); ++x) {
            uint32_t p = in[x]; uint8_t a = p >> 24, r = p >> 16, g = p >> 8, b = p;
            if (a != 0 && a != 255) { r = std::min(255, r * 255 / a); g = std::min(255, g * 255 / a); b = std::min(255, b * 255 / a); }
            row[x * 4] = r; row[x * 4 + 1] = g; row[x * 4 + 2] = b; row[x * 4 + 3] = a;
        }
        png_write_row(png, row.data());
    }
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    if (fclose(f) != 0) { unlink(tmp.c_str()); throw Fail("write failed"); }
    if (rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); throw Fail("cannot rename into " + path); }
}

bool readPngText(const std::string& path, std::map<std::string, std::string>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        if (png) png_destroy_read_struct(&png, &info, nullptr);
        fclose(f);
        return false;
    }
    png_init_io(png, f);
    png_read_info(png, info);
    png_textp t; int n = 0;
    png_get_text(png, info, &t, &n);
    for (int i = 0; i < n; ++i) out[t[i].key] = std::string(t[i].text, t[i].text_length);
    out["__w"] = std::to_string(png_get_image_width(png, info));
    out["__h"] = std::to_string(png_get_image_height(png, info));
    png_destroy_read_struct(&png, &info, nullptr);
    fclose(f);
    return true;
}

}  // namespace pt
