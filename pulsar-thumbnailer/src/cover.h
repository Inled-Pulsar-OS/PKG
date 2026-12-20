#pragma once
#include "docmodel.h"
#include "loaders.h"

namespace pt {
Surf coverAudio(const MediaTags& t, const std::string& path, int size);
Surf coverLock(const std::string& name, const std::string& ext, int maxdim, double pw = 595.3, double ph = 841.9);
Surf coverText(const Blob& b, const std::string& ext, int maxdim);
bool looksLikeText(const uint8_t* p, size_t n);
}  // namespace pt
