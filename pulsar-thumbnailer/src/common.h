// pulsar-thumbnailer - shared helpers: surfaces, deadlines, child processes, PNG I/O.
#pragma once
#include <cairo.h>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace pt {

struct Fail : std::runtime_error { using std::runtime_error::runtime_error; };

constexpr int64_t kMaxPixels = 150'000'000;      // hard cap for any decoded surface

// Owning cairo image surface (ARGB32, premultiplied).
class Surf {
public:
    Surf() = default;
    explicit Surf(cairo_surface_t* s) : s_(s) {}
    Surf(Surf&& o) noexcept : s_(o.s_) { o.s_ = nullptr; }
    Surf& operator=(Surf&& o) noexcept { if (this != &o) { reset(); s_ = o.s_; o.s_ = nullptr; } return *this; }
    Surf(const Surf&) = delete;
    Surf& operator=(const Surf&) = delete;
    ~Surf() { reset(); }
    void reset() { if (s_) cairo_surface_destroy(s_); s_ = nullptr; }
    cairo_surface_t* get() const { return s_; }
    explicit operator bool() const { return s_ != nullptr; }
    int w() const { return s_ ? cairo_image_surface_get_width(s_) : 0; }
    int h() const { return s_ ? cairo_image_surface_get_height(s_) : 0; }
    uint8_t* data() const { return s_ ? cairo_image_surface_get_data(s_) : nullptr; }
    int stride() const { return s_ ? cairo_image_surface_get_stride(s_) : 0; }
private:
    cairo_surface_t* s_ = nullptr;
};

Surf newSurface(int w, int h);                                   // throws Fail on bad size
Surf fromRGBA(const uint8_t* px, int w, int h, int stride);      // straight alpha RGBA
Surf fromRGB(const uint8_t* px, int w, int h, int stride);
Surf fromBGRAStraight(const uint8_t* px, int w, int h, int stride);
Surf scaleFit(Surf s, int maxdim, bool allowUpscale = false);
Surf rotateExif(Surf s, int orientation);                        // EXIF 1..8
Surf rotateDegrees(Surf s, int deg);                             // deg: 0/90/180/270 clockwise
Surf flattenOnWhite(Surf s);
double meanLuma(const Surf& s);

// Memory blob (mmap'd file or owned bytes).
struct Blob {
    const uint8_t* p = nullptr;
    size_t n = 0;
    std::vector<uint8_t> own;
    void* map = nullptr;
    size_t mapLen = 0;
    Blob() = default;
    Blob(Blob&& o) noexcept { *this = std::move(o); }
    Blob& operator=(Blob&& o) noexcept;
    Blob(const Blob&) = delete;
    ~Blob();
    static Blob fromVector(std::vector<uint8_t> v);
};
Blob mapFile(const std::string& path);                           // throws Fail
std::vector<uint8_t> readHead(const std::string& path, size_t n);

// Time / deadline.
int64_t nowMs();
void setDeadline(int64_t ms_from_now);
bool expired();
int64_t remainingMs();

// Child processes (posix_spawn, argv array, own process group, hard timeout).
int runChild(const std::vector<std::string>& argv, double timeoutSec, const std::string& stdoutPath = "");
void installWatchdog(int seconds);
std::string makeTempDir();                                       // registered for cleanup on watchdog exit
void removeTree(const std::string& dir);
bool findInPath(const std::string& name, std::string* full = nullptr);

// String helpers.
std::string lower(std::string s);
std::string extOf(const std::string& path);                      // lowercase extension w/o dot
std::string baseName(const std::string& path);
std::string stemOf(const std::string& path);
bool utf8Valid(const std::string& s);
std::string toUtf8(const std::string& s, const char* codepage);  // iconv; falls back to latin1
void appendUtf8(std::string& out, uint32_t cp);

// PNG I/O.
using TextChunks = std::vector<std::pair<std::string, std::string>>;
void writePng(const Surf& s, const std::string& path, const TextChunks& text = {});
bool readPngText(const std::string& path, std::map<std::string, std::string>& out);
int hardLimitAS(int64_t bytes);

}  // namespace pt
