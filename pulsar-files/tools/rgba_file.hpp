#pragma once
// The pixel hand-over format between helpers and Files: a 16-byte header ("PFRG", u32 width, u32 height, u32 0)
// followed by width*height RGBA8 bytes. No codec on the reading side, so the UI process never parses an image
// that a hostile document could shape.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace finder {

inline bool writeRgbaFile(const std::string& path, int w, int h, const std::uint8_t* rgba) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::uint32_t hdr[4] = {0x47524650u /* "PFRG" little endian */, static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), 0};
    bool ok = std::fwrite(hdr, sizeof hdr, 1, f) == 1;
    ok = ok && std::fwrite(rgba, 1, static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, f) == static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4;
    return std::fclose(f) == 0 && ok;
}

/// Reads and validates (size and dimension caps) a file written by writeRgbaFile.
inline bool readRgbaFile(const std::string& path, int* w, int* h, std::vector<std::uint8_t>* rgba, std::uint64_t maxPixels = 64ull * 1000 * 1000) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::uint32_t hdr[4];
    bool ok = std::fread(hdr, sizeof hdr, 1, f) == 1 && hdr[0] == 0x47524650u && hdr[1] > 0 && hdr[2] > 0 &&
              static_cast<std::uint64_t>(hdr[1]) * hdr[2] <= maxPixels;
    if (ok) {
        const std::size_t n = static_cast<std::size_t>(hdr[1]) * hdr[2] * 4;
        rgba->resize(n);
        ok = std::fread(rgba->data(), 1, n, f) == n;
        *w = static_cast<int>(hdr[1]);
        *h = static_cast<int>(hdr[2]);
    }
    std::fclose(f);
    return ok;
}

/// Rotates RGBA pixels clockwise by 0/90/180/270 degrees.
inline void rotateRgba(const std::vector<std::uint8_t>& src, int w, int h, int degrees, std::vector<std::uint8_t>* dst, int* nw, int* nh) {
    degrees = ((degrees % 360) + 360) % 360;
    if (degrees == 0) { *dst = src; *nw = w; *nh = h; return; }
    const bool swap = degrees == 90 || degrees == 270;
    *nw = swap ? h : w;
    *nh = swap ? w : h;
    dst->assign(src.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int dx, dy;
            if (degrees == 90) { dx = h - 1 - y; dy = x; }
            else if (degrees == 180) { dx = w - 1 - x; dy = h - 1 - y; }
            else { dx = y; dy = w - 1 - x; }
            std::memcpy(&(*dst)[(static_cast<std::size_t>(dy) * *nw + dx) * 4], &src[(static_cast<std::size_t>(y) * w + x) * 4], 4);
        }
}

}  // namespace finder
