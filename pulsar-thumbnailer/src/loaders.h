#pragma once
#include "common.h"

namespace pt {

// Still-image decoding. Never returns an image larger than needed (decode-time downscale where the format allows).
Surf loadImageBlob(const Blob& b, const std::string& extHint, int maxdim, bool allowExternal = false);
Surf loadImageFile(const std::string& path, int maxdim);
bool looksLikeImage(const uint8_t* p, size_t n);

struct MediaTags {
    std::string title, artist, album, albumArtist;
    bool any() const { return !title.empty() || !artist.empty() || !album.empty(); }
};
struct MediaResult {
    Surf img;               // video frame, still image or embedded cover (may be empty for audio without art)
    MediaTags tags;
    bool hasVideo = false;  // real video (not attached picture)
    bool hasAudio = false;
    bool hasCover = false;  // img is an embedded cover
    bool isStill = false;   // single-image "container" (png, exr...)
    double duration = 0;
};
// path or blob (blob non-null -> path only used for naming). Throws Fail if nothing can be opened.
MediaResult probeMedia(const std::string& path, const Blob* blob, int maxdim);

Surf loadRaw(const Blob& b, int maxdim);
Surf loadHeif(const Blob& b, int maxdim);
Surf loadJxl(const Blob& b, int maxdim);
Surf loadSvg(const Blob& b, int maxdim);
Surf loadJpeg(const Blob& b, int maxdim, bool applyOrientation = true);
Surf loadPng(const Blob& b, int maxdim);

}  // namespace pt
