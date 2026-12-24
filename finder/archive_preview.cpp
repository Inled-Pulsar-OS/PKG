#include "archive_preview.hpp"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <clocale>
#include <filesystem>
#include <locale.h>
#include <memory>

namespace fs = std::filesystem;

namespace finder {

namespace {

struct ReadDeleter {
    void operator()(archive* a) const { archive_read_free(a); }
};
struct WriteDeleter {
    void operator()(archive* a) const { archive_write_free(a); }
};
using ReadPtr = std::unique_ptr<archive, ReadDeleter>;
using WritePtr = std::unique_ptr<archive, WriteDeleter>;

bool validUtf8(const char* s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    while (*p) {
        int extra = 0;
        if (*p < 0x80) extra = 0;
        else if ((*p & 0xE0) == 0xC0 && *p >= 0xC2) extra = 1;
        else if ((*p & 0xF0) == 0xE0) extra = 2;
        else if ((*p & 0xF8) == 0xF0 && *p <= 0xF4) extra = 3;
        else return false;
        ++p;
        for (int i = 0; i < extra; ++i, ++p)
            if ((*p & 0xC0) != 0x80) return false;
    }
    return true;
}

// Code page 437, 0x80..0xFF.
constexpr char32_t kCp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

void appendUtf8(std::string& out, char32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// libarchive converts entry names through the calling thread's locale. Pin it to UTF-8 for the worker thread, so
// names come out right whatever LANG the session has (a C/POSIX locale would make non-ASCII names disappear).
void useUtf8Locale() {
    static locale_t loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    if (loc) uselocale(loc);
}

ReadPtr openArchive(const std::string& path, std::string& error) {
    ReadPtr a(archive_read_new());
    archive_read_support_filter_all(a.get());
    archive_read_support_format_all(a.get());
    // A lone compressed file (.gz, .xz, .zst…) is "an archive" of one entry; anything else that isn't a known
    // archive must fail instead of being listed as a single "data" file.
    std::string lower = path;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return std::tolower(ch); });
    for (const char* ext : {".gz", ".bz2", ".xz", ".zst", ".lz", ".lzma", ".z"}) {
        const std::size_t n = std::strlen(ext);
        if (lower.size() > n && lower.compare(lower.size() - n, n, ext) == 0) {
            archive_read_support_format_raw(a.get());
            break;
        }
    }
    if (archive_read_open_filename(a.get(), path.c_str(), 64 * 1024) != ARCHIVE_OK) {
        error = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Can't open the archive";
        return nullptr;
    }
    return a;
}

std::string trimmed(std::string s) {
    while (s.rfind("./", 0) == 0) s.erase(0, 2);
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

/// A name that stays inside the destination: no leading slash, no ".." component. Empty = refuse the entry.
std::string safeRelative(std::string name) {
    name = trimmed(std::move(name));
    while (!name.empty() && name.front() == '/') name.erase(0, 1);
    std::size_t pos = 0;
    while (pos <= name.size()) {
        const std::size_t next = name.find('/', pos);
        const std::string part = name.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
        if (part == "..") return {};
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    return name;
}

std::string stemOf(const fs::path& p) {
    std::string name = p.filename().string();
    for (const char* ext : {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tar.lz", ".tar.lzma", ".tgz", ".tbz2", ".txz"}) {
        const std::size_t n = std::strlen(ext);
        if (name.size() > n && name.compare(name.size() - n, n, ext) == 0) return name.substr(0, name.size() - n);
    }
    const auto dot = name.rfind('.');
    return dot != std::string::npos && dot > 0 ? name.substr(0, dot) : name + " folder";
}

}  // namespace

std::string archiveEntryName(const char* utf8Name, const char* rawName) {
    if (utf8Name && *utf8Name && validUtf8(utf8Name)) return utf8Name;
    if (!rawName) return {};
    if (validUtf8(rawName)) return rawName;
    std::string out;
    for (const unsigned char* c = reinterpret_cast<const unsigned char*>(rawName); *c; ++c)
        appendUtf8(out, *c < 0x80 ? static_cast<char32_t>(*c) : kCp437[*c - 0x80]);
    return out;
}

ArchiveListing listArchive(const std::string& path, std::size_t maxItems, const std::atomic<bool>& cancel) {
    ArchiveListing out;
    useUtf8Locale();
    ReadPtr a = openArchive(path, out.error);
    if (!a) return out;
    archive_entry* e = nullptr;
    int r;
    while ((r = archive_read_next_header(a.get(), &e)) == ARCHIVE_OK || r == ARCHIVE_WARN) {
        if (cancel.load()) {
            out.error = "cancelled";
            return out;
        }
        const char* rawName = archive_entry_pathname(e);
        std::string name = trimmed(archiveEntryName(archive_entry_pathname_utf8(e), rawName));
        if (name.empty()) {
            archive_read_data_skip(a.get());
            continue;
        }
        const bool dir = archive_entry_filetype(e) == AE_IFDIR;
        if (archive_entry_is_encrypted(e) || archive_entry_is_data_encrypted(e)) out.encrypted = true;
        ++out.totalCount;
        if (!dir && archive_entry_size_is_set(e)) out.totalSize += static_cast<std::uint64_t>(std::max<la_int64_t>(0, archive_entry_size(e)));
        if (out.items.size() < maxItems) {
            ArchiveItem item;
            item.path = std::move(name);
            item.isDir = dir;
            item.size = dir || !archive_entry_size_is_set(e) ? 0 : static_cast<std::uint64_t>(std::max<la_int64_t>(0, archive_entry_size(e)));
            out.items.push_back(std::move(item));
        }
        archive_read_data_skip(a.get());
    }
    if (r != ARCHIVE_EOF) {
        // A truncated or damaged archive still lists what was read; say so only when nothing could be.
        if (out.items.empty()) {
            const char* msg = archive_error_string(a.get());
            out.error = msg ? msg : "Can't read the archive";
            return out;
        }
    }
    out.ok = true;
    return out;
}

ExtractResult extractArchive(const std::string& path, const std::atomic<bool>& cancel) {
    ExtractResult res;
    useUtf8Locale();
    const fs::path archivePath(path);
    const fs::path parent = archivePath.parent_path();
    std::string err;
    ReadPtr a = openArchive(path, err);
    if (!a) {
        res.error = err;
        return res;
    }
    // A folder that doesn't exist yet: never merge into (or overwrite) something that is already there.
    const std::string stem = stemOf(archivePath);
    fs::path dest = parent / stem;
    for (int n = 2; fs::exists(dest); ++n) dest = parent / (stem + " " + std::to_string(n));
    std::error_code ec;
    fs::create_directory(dest, ec);
    if (ec) {
        res.error = ec.message();
        return res;
    }

    // We created `dest` a moment ago, so a failed extraction can remove it entirely instead of leaving a half-done folder.
    struct Cleanup {
        const fs::path& dir;
        bool& ok;
        ~Cleanup() {
            if (!ok) {
                std::error_code ignore;
                fs::remove_all(dir, ignore);
            }
        }
    } cleanup{dest, res.ok};

    WritePtr w(archive_write_disk_new());
    archive_write_disk_set_options(w.get(), ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_SECURE_NODOTDOT |
                                                ARCHIVE_EXTRACT_SECURE_SYMLINKS | ARCHIVE_EXTRACT_UNLINK);
    archive_write_disk_set_standard_lookup(w.get());

    archive_entry* e = nullptr;
    int r;
    bool encrypted = false;
    while ((r = archive_read_next_header(a.get(), &e)) == ARCHIVE_OK || r == ARCHIVE_WARN) {
        if (cancel.load()) {
            res.error = "cancelled";
            return res;
        }
        if (archive_entry_is_encrypted(e) || archive_entry_is_data_encrypted(e)) encrypted = true;
        const std::string name = safeRelative(archiveEntryName(archive_entry_pathname_utf8(e), archive_entry_pathname(e)));
        if (name.empty()) {
            archive_read_data_skip(a.get());
            continue;
        }
        const std::string target = (dest / name).string();
        archive_entry_set_pathname(e, target.c_str());
        // Hard links point inside the archive too.
        if (const char* hl = archive_entry_hardlink(e)) {
            const std::string rel = safeRelative(hl);
            const std::string h = (dest / rel).string();
            if (rel.empty()) {
                archive_read_data_skip(a.get());
                continue;
            }
            archive_entry_set_hardlink(e, h.c_str());
        }
        const int wr = archive_write_header(w.get(), e);
        if (wr < ARCHIVE_WARN) {
            const char* m = archive_error_string(w.get());
            res.error = m ? m : "Can't write the file";
            return res;
        }
        if (archive_entry_size(e) > 0) {
            const void* buf;
            std::size_t size;
            la_int64_t offset;
            int dr;
            while ((dr = archive_read_data_block(a.get(), &buf, &size, &offset)) == ARCHIVE_OK) {
                if (archive_write_data_block(w.get(), buf, size, offset) < ARCHIVE_WARN) {
                    const char* m = archive_error_string(w.get());
                    res.error = m ? m : "Can't write the file";
                    return res;
                }
            }
            if (dr != ARCHIVE_EOF) {
                const char* m = archive_error_string(a.get());
                res.error = encrypted ? "This archive is password protected." : (m ? m : "Can't read the archive");
                return res;
            }
        }
        archive_write_finish_entry(w.get());
    }
    if (r != ARCHIVE_EOF) {
        const char* m = archive_error_string(a.get());
        res.error = encrypted ? "This archive is password protected." : (m ? m : "Can't read the archive");
        return res;
    }
    res.ok = true;
    res.destination = dest.string();
    return res;
}

}  // namespace finder
