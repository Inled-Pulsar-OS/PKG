#pragma once

// Animated pictures (GIF, animated WebP, APNG) for the Quick Look preview. The frames are composited by
// FFmpeg (which applies GIF disposal / transparency), converted to RGBA and kept in memory so the preview can
// play them without touching the disk again.

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace finder {

struct AnimatedImage {
    int width = 0;
    int height = 0;
    std::vector<std::vector<std::uint8_t>> frames;  // RGBA8, straight alpha, width*height*4 bytes each
    std::vector<double> delays;                      // seconds to show frame i
    bool truncated = false;                          // memory budget reached: only the first frames are kept
};

/// Extensions worth trying (the decoder returns nullptr when the file has a single frame).
bool mayBeAnimated(const std::string& path);

/// Blocking; call from a worker thread. nullptr when the file has fewer than two frames, can't be decoded, or
/// `cancel` became true. The picture is scaled down to fit `maxDimension` and the frames stay below ~192 MB.
std::shared_ptr<AnimatedImage> decodeAnimation(const std::string& path, const std::atomic<bool>& cancel, int maxDimension = 960);

}  // namespace finder
