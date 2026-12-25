#pragma once

// Contents listing and extraction of archives (zip, tar.*, 7z, rar, …) for the Quick Look preview, through
// libarchive. Both functions block: call them from a worker thread.

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace finder {

struct ArchiveItem {
    std::string path;  // UTF-8, relative, no trailing slash
    std::uint64_t size = 0;
    bool isDir = false;
};

struct ArchiveListing {
    std::vector<ArchiveItem> items;  // at most `maxItems`, in archive order
    std::size_t totalCount = 0;      // every entry, even those past maxItems
    std::uint64_t totalSize = 0;     // uncompressed bytes of the regular files
    bool encrypted = false;
    bool ok = false;
    std::string error;               // set when !ok (libarchive's own message)
};

/// An entry name as valid UTF-8: libarchive's conversion when it worked, the raw bytes when they already are
/// UTF-8, otherwise code page 437 (what zip uses when the archive doesn't say it is UTF-8).
std::string archiveEntryName(const char* utf8Name, const char* rawName);

ArchiveListing listArchive(const std::string& path, std::size_t maxItems, const std::atomic<bool>& cancel);

struct ExtractResult {
    bool ok = false;
    std::string destination;  // the folder created next to the archive
    std::string error;
};

/// Extracts into a new folder beside the archive, named after it ("Photos.zip" -> "Photos", then "Photos 2", …).
/// Absolute paths, ".." and links that leave the folder are refused.
ExtractResult extractArchive(const std::string& path, const std::atomic<bool>& cancel);

}  // namespace finder
