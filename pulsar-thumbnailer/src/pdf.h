#pragma once
#include "cover.h"
namespace pt {
// First page of a PDF (poppler, then ghostscript, then throws Fail). Encrypted -> lock cover.
Surf renderPdfFile(const std::string& path, const std::string& displayName, int maxdim);
Surf renderPdfBlob(const Blob& b, const std::string& displayName, int maxdim);
}  // namespace pt
