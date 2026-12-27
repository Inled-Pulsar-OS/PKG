#include "appsfolder.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include <uikit/i18n.hpp>

namespace fs = std::filesystem;
using uikit::i18n::tr;

namespace finder::apps {

namespace {

constexpr std::size_t kMaxPlist = 8u << 20;
constexpr std::size_t kMaxDesktop = 256u << 10;

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string readFile(const std::string& path, std::size_t limit) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string out;
    char buf[8192];
    while (in && out.size() < limit) {
        in.read(buf, sizeof buf);
        out.append(buf, static_cast<std::size_t>(in.gcount()));
    }
    return out.size() > limit ? std::string() : out;
}

bool startsWith(const std::string& s, const std::string& p) { return s.rfind(p, 0) == 0; }
bool endsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }

std::string unescapeDesktop(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char c = s[++i];
            out.push_back(c == 's' ? ' ' : c == 'n' ? '\n' : c == 't' ? '\t' : c);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string decodeEntities(std::string s) {
    static const std::pair<const char*, const char*> table[] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
    for (const auto& [from, to] : table) {
        std::size_t at = 0;
        while ((at = s.find(from, at)) != std::string::npos) {
            s.replace(at, std::strlen(from), to);
            at += std::strlen(to);
        }
    }
    return s;
}

std::string homeDir() {
    const char* h = std::getenv("HOME");
    return h && *h ? h : "/";
}

// Size of a directory tree in bytes, bounded so that a huge bundle can't stall the listing.
std::uintmax_t treeSize(const std::string& root) {
    std::uintmax_t total = 0;
    std::size_t seen = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        if (++seen > 200000) break;
        std::error_code e2;
        if (it->is_regular_file(e2) && !it->is_symlink(e2)) total += it->file_size(e2);
    }
    return total;
}


}  // namespace

Config defaultConfig() {
    Config c;
    c.home = homeDir();
    const char* dh = std::getenv("XDG_DATA_HOME");
    c.dataDirs.push_back(dh && *dh ? dh : c.home + "/.local/share");
    const char* dd = std::getenv("XDG_DATA_DIRS");
    std::stringstream ss(dd && *dd ? dd : "/usr/local/share:/usr/share");
    std::string d;
    while (std::getline(ss, d, ':'))
        if (!d.empty() && std::find(c.dataDirs.begin(), c.dataDirs.end(), d) == c.dataDirs.end()) c.dataDirs.push_back(d);
    c.macDirs = {c.home + "/Applications", "/Applications"};
    const char* ch = std::getenv("XDG_CACHE_HOME");
    c.cacheDir = (ch && *ch ? std::string(ch) : c.home + "/.cache") + "/pulsar-files/app-icons";
    if (const char* b = std::getenv("PULSAR_FILES_APPS_BINDIR")) c.binDir = b;
    const char* lang = std::getenv("LC_ALL");
    if (!lang || !*lang) lang = std::getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = std::getenv("LANG");
    if (lang) {
        std::string v = lang;
        v = v.substr(0, v.find_first_of(".@"));
        for (auto& ch2 : v) ch2 = ch2 == '_' ? '_' : ch2;
        c.locale = v;  // "es_ES"
    }
    return c;
}

const char* originLabel(Origin o) {
    switch (o) {
        case Origin::Package: return "System package";
        case Origin::Flatpak: return "Flatpak";
        case Origin::User: return "Your launcher";
        case Origin::MacBundle: return "macOS application";
    }
    return "";
}

// --- desktop entries --------------------------------------------------------------------------------------------------

std::optional<AppInfo> parseDesktopEntry(const std::string& path, const Config& cfg) {
    const std::string text = readFile(path, kMaxDesktop);
    if (text.empty()) return std::nullopt;
    std::istringstream in(text);
    std::string line;
    bool inEntry = false;
    std::map<std::string, std::string> kv;
    // Localised names: "Name[es_ES]" beats "Name[es]" beats "Name".
    std::string lang = cfg.locale, shortLang = lang.substr(0, lang.find('_'));
    std::string localized, localizedShort;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') {
            inEntry = line == "[Desktop Entry]";
            continue;
        }
        if (!inEntry) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        if (key == "Name[" + lang + "]" && !lang.empty()) localized = val;
        else if (key == "Name[" + shortLang + "]" && !shortLang.empty()) localizedShort = val;
        else if (key.find('[') == std::string::npos) kv.emplace(key, val);
    }
    if (kv["Type"] != "Application") return std::nullopt;
    if (kv["NoDisplay"] == "true" || kv["Hidden"] == "true") return std::nullopt;
    AppInfo a;
    a.name = unescapeDesktop(!localized.empty() ? localized : !localizedShort.empty() ? localizedShort : kv["Name"]);
    if (a.name.empty()) return std::nullopt;
    a.path = path;
    a.desktopId = fs::path(path).filename().string();
    a.icon = unescapeDesktop(kv["Icon"]);
    a.comment = unescapeDesktop(kv["Comment"]);
    a.exec = kv["Exec"];
    a.version = kv.count("X-AppVersion") ? kv["X-AppVersion"] : std::string();
    struct stat st {};
    if (::stat(path.c_str(), &st) == 0) a.modified = st.st_mtime;
    if (path.find("/flatpak/exports/") != std::string::npos) {
        a.origin = Origin::Flatpak;
        a.package = fs::path(path).stem().string();  // the application id
    } else if (startsWith(path, cfg.home + "/.local/share/")) {
        a.origin = Origin::User;
    } else {
        a.origin = Origin::Package;
    }
    return a;
}

// --- plist and icns ---------------------------------------------------------------------------------------------------

namespace {

std::map<std::string, std::string> parseXmlPlist(const std::string& s) {
    std::map<std::string, std::string> out;
    // Only the top-level dict matters: its <key> is followed by a <string>, or by another type we skip.
    std::size_t pos = s.find("<dict>");
    if (pos == std::string::npos) return out;
    pos += 6;
    int depth = 1;
    std::string pendingKey;
    while (pos < s.size() && depth > 0) {
        const auto lt = s.find('<', pos);
        if (lt == std::string::npos) break;
        const auto gt = s.find('>', lt);
        if (gt == std::string::npos) break;
        const std::string tag = s.substr(lt + 1, gt - lt - 1);
        pos = gt + 1;
        if (tag == "dict" || tag == "array") {
            ++depth;
            pendingKey.clear();
        } else if (tag == "/dict" || tag == "/array") {
            --depth;
        } else if (depth == 1 && tag == "key") {
            const auto end = s.find("</key>", pos);
            if (end == std::string::npos) break;
            pendingKey = decodeEntities(s.substr(pos, end - pos));
            pos = end + 6;
        } else if (depth == 1 && tag == "string" && !pendingKey.empty()) {
            const auto end = s.find("</string>", pos);
            if (end == std::string::npos) break;
            out[pendingKey] = decodeEntities(s.substr(pos, end - pos));
            pos = end + 9;
            pendingKey.clear();
        } else if (depth == 1 && !tag.empty() && tag[0] != '/' && tag.back() != '/') {
            pendingKey.clear();  // an integer, a date...: its key has no string value
        } else if (depth == 1 && !tag.empty() && tag.back() == '/') {
            pendingKey.clear();  // <true/> <false/>
        }
    }
    return out;
}

std::map<std::string, std::string> parseBinaryPlist(const std::string& s) {
    std::map<std::string, std::string> out;
    if (s.size() < 8 + 32 || s.compare(0, 8, "bplist00") != 0) return out;
    auto be = [&](std::size_t at, int n) -> std::uint64_t {
        std::uint64_t v = 0;
        for (int i = 0; i < n; ++i) v = (v << 8) | static_cast<unsigned char>(s[at + static_cast<std::size_t>(i)]);
        return v;
    };
    const std::size_t t = s.size() - 32;
    const int offSize = static_cast<unsigned char>(s[t + 6]);
    const int refSize = static_cast<unsigned char>(s[t + 7]);
    const std::uint64_t count = be(t + 8, 8), top = be(t + 16, 8), table = be(t + 24, 8);
    if (offSize < 1 || offSize > 8 || refSize < 1 || refSize > 8 || count == 0 || count > 100000 || top >= count) return out;
    if (table > t || table + count * static_cast<std::uint64_t>(offSize) > t) return out;
    auto objOffset = [&](std::uint64_t index) -> std::optional<std::size_t> {
        if (index >= count) return std::nullopt;
        const std::uint64_t o = be(static_cast<std::size_t>(table + index * static_cast<std::uint64_t>(offSize)), offSize);
        if (o >= t) return std::nullopt;
        return static_cast<std::size_t>(o);
    };
    // Reads the length of the object at `at` (low nibble, or an int object when 0xF); returns data start.
    auto lengthAt = [&](std::size_t at, std::size_t& dataStart) -> std::optional<std::uint64_t> {
        std::uint64_t len = static_cast<unsigned char>(s[at]) & 0x0F;
        dataStart = at + 1;
        if (len == 0x0F) {
            if (dataStart >= t) return std::nullopt;
            const unsigned char m = static_cast<unsigned char>(s[dataStart]);
            if ((m & 0xF0) != 0x10) return std::nullopt;
            const int n = 1 << (m & 0x0F);
            if (n > 8 || dataStart + 1 + static_cast<std::size_t>(n) > t) return std::nullopt;
            len = be(dataStart + 1, n);
            dataStart += 1 + static_cast<std::size_t>(n);
        }
        return len;
    };
    auto stringAt = [&](std::uint64_t index) -> std::optional<std::string> {
        const auto off = objOffset(index);
        if (!off) return std::nullopt;
        const unsigned char marker = static_cast<unsigned char>(s[*off]);
        std::size_t ds = 0;
        if ((marker & 0xF0) == 0x50) {  // ASCII
            const auto len = lengthAt(*off, ds);
            if (!len || ds + *len > t) return std::nullopt;
            return s.substr(ds, static_cast<std::size_t>(*len));
        }
        if ((marker & 0xF0) == 0x60) {  // UTF-16BE
            const auto len = lengthAt(*off, ds);
            if (!len || ds + *len * 2 > t) return std::nullopt;
            std::string u8;
            for (std::uint64_t i = 0; i < *len; ++i) {
                std::uint32_t cp = static_cast<std::uint32_t>(be(ds + static_cast<std::size_t>(i) * 2, 2));
                if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < *len) {
                    const std::uint32_t lo = static_cast<std::uint32_t>(be(ds + static_cast<std::size_t>(i + 1) * 2, 2));
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    ++i;
                }
                if (cp < 0x80) u8.push_back(static_cast<char>(cp));
                else if (cp < 0x800) { u8.push_back(static_cast<char>(0xC0 | (cp >> 6))); u8.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                else if (cp < 0x10000) { u8.push_back(static_cast<char>(0xE0 | (cp >> 12))); u8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); u8.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                else { u8.push_back(static_cast<char>(0xF0 | (cp >> 18))); u8.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); u8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); u8.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
            }
            return u8;
        }
        return std::nullopt;
    };
    const auto topOff = objOffset(top);
    if (!topOff || (static_cast<unsigned char>(s[*topOff]) & 0xF0) != 0xD0) return out;
    std::size_t ds = 0;
    const auto n = lengthAt(*topOff, ds);
    if (!n || *n > 4096 || ds + *n * 2 * static_cast<std::uint64_t>(refSize) > t) return out;
    for (std::uint64_t i = 0; i < *n; ++i) {
        const auto key = stringAt(be(ds + static_cast<std::size_t>(i) * static_cast<std::size_t>(refSize), refSize));
        const auto val = stringAt(be(ds + static_cast<std::size_t>(*n + i) * static_cast<std::size_t>(refSize), refSize));
        if (key && val) out[*key] = *val;
    }
    return out;
}

}  // namespace

std::map<std::string, std::string> parsePlist(const std::string& bytes) {
    if (bytes.empty() || bytes.size() > kMaxPlist) return {};
    if (bytes.compare(0, 6, "bplist") == 0) return parseBinaryPlist(bytes);
    return parseXmlPlist(bytes);
}

std::string largestPngInIcns(const std::string& s) {
    if (s.size() < 16 || s.compare(0, 4, "icns") != 0) return {};
    auto be32 = [&](std::size_t at) {
        return (static_cast<std::uint32_t>(static_cast<unsigned char>(s[at])) << 24) | (static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 1])) << 16) |
               (static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 2])) << 8) | static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 3]));
    };
    static const char pngMagic[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};
    std::string best;
    std::size_t pos = 8;
    while (pos + 8 <= s.size()) {
        const std::uint32_t len = be32(pos + 4);
        if (len < 8 || pos + len > s.size()) break;
        if (len - 8 >= 8 && std::memcmp(s.data() + pos + 8, pngMagic, 8) == 0 && len - 8 > best.size()) best = s.substr(pos + 8, len - 8);
        pos += len;
    }
    return best;
}

std::optional<AppInfo> readBundle(const std::string& bundlePath, const Config& cfg) {
    std::error_code ec;
    if (!endsWith(bundlePath, ".app") || !fs::is_directory(bundlePath, ec)) return std::nullopt;
    AppInfo a;
    a.path = bundlePath;
    a.origin = Origin::MacBundle;
    const std::string stem = fs::path(bundlePath).stem().string();
    a.name = stem;
    const auto plist = parsePlist(readFile(bundlePath + "/Contents/Info.plist", kMaxPlist));
    auto get = [&](const char* k) { auto it = plist.find(k); return it == plist.end() ? std::string() : it->second; };
    if (!get("CFBundleDisplayName").empty()) a.name = get("CFBundleDisplayName");
    else if (!get("CFBundleName").empty()) a.name = get("CFBundleName");
    a.version = !get("CFBundleShortVersionString").empty() ? get("CFBundleShortVersionString") : get("CFBundleVersion");
    a.package = get("CFBundleIdentifier");
    a.comment = get("NSHumanReadableCopyright");
    // The icon: CFBundleIconFile, with or without ".icns", else any .icns in Resources.
    std::string icns = get("CFBundleIconFile");
    std::string icnsPath;
    if (!icns.empty() && icns.find('/') == std::string::npos) {
        if (!endsWith(icns, ".icns")) icns += ".icns";
        icnsPath = bundlePath + "/Contents/Resources/" + icns;
    }
    if (icnsPath.empty() || !fs::exists(icnsPath, ec)) {
        icnsPath.clear();
        for (fs::directory_iterator it(bundlePath + "/Contents/Resources", ec), end; !ec && it != end; it.increment(ec))
            if (endsWith(it->path().string(), ".icns")) { icnsPath = it->path().string(); break; }
    }
    if (!icnsPath.empty()) {
        const std::string png = largestPngInIcns(readFile(icnsPath, 64u << 20));
        if (!png.empty()) {
            // Keyed by the bundle path so that two apps with the same icon name don't share a file.
            const std::size_t h = std::hash<std::string>{}(bundlePath);
            fs::create_directories(cfg.cacheDir, ec);
            const std::string out = cfg.cacheDir + "/" + stem + "-" + std::to_string(h) + ".png";
            if (!fs::exists(out, ec) || fs::file_size(out, ec) != png.size()) {
                std::ofstream o(out, std::ios::binary | std::ios::trunc);
                o.write(png.data(), static_cast<std::streamsize>(png.size()));
            }
            a.icon = out;
        }
    }
    a.size = treeSize(bundlePath);
    struct stat st {};
    if (::stat(bundlePath.c_str(), &st) == 0) a.modified = st.st_mtime;
    a.detailsLoaded = true;
    return a;
}

std::vector<AppInfo> scan(const Config& cfg) {
    std::vector<AppInfo> out;
    std::set<std::string> seen;
    for (const auto& dir : cfg.dataDirs) {
        std::error_code ec;
        for (fs::directory_iterator it(dir + "/applications", ec), end; !ec && it != end; it.increment(ec)) {
            const std::string p = it->path().string();
            const std::string id = it->path().filename().string();
            if (!endsWith(id, ".desktop") || !seen.insert(id).second) continue;
            if (auto a = parseDesktopEntry(p, cfg)) out.push_back(std::move(*a));
        }
    }
    for (const auto& dir : cfg.macDirs) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (!endsWith(it->path().string(), ".app")) continue;
            const std::string base = it->path().filename().string();
            if (!seen.insert("app:" + base).second) continue;  // ~/Applications hides the same bundle in /Applications
            if (auto a = readBundle(it->path().string(), cfg)) out.push_back(std::move(*a));
        }
    }
    std::sort(out.begin(), out.end(), [](const AppInfo& a, const AppInfo& b) {
        std::string x = a.name, y = b.name;
        std::transform(x.begin(), x.end(), x.begin(), [](unsigned char c) { return std::tolower(c); });
        std::transform(y.begin(), y.end(), y.begin(), [](unsigned char c) { return std::tolower(c); });
        return x != y ? x < y : a.path < b.path;
    });
    return out;
}

// --- running programs ---------------------------------------------------------------------------------------------------

bool haveProgram(const std::string& program, const Config& cfg) {
    if (!cfg.binDir.empty()) return ::access((cfg.binDir + "/" + program).c_str(), X_OK) == 0;
    const char* path = std::getenv("PATH");
    std::stringstream ss(path ? path : "/usr/bin:/bin");
    std::string d;
    while (std::getline(ss, d, ':'))
        if (!d.empty() && ::access((d + "/" + program).c_str(), X_OK) == 0) return true;
    return false;
}

RunResult run(const std::vector<std::string>& argv, const Config& cfg, int timeoutSeconds) {
    RunResult r;
    if (argv.empty() || !haveProgram(argv[0], cfg)) return r;
    int fds[2];
    if (pipe(fds) != 0) return r;
    const std::string program = cfg.binDir.empty() ? argv[0] : cfg.binDir + "/" + argv[0];
    const pid_t child = fork();
    if (child < 0) { close(fds[0]); close(fds[1]); return r; }
    if (child == 0) {
        setsid();
        const int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) dup2(devnull, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        setenv("LC_ALL", "C", 1);  // parseable output
        std::vector<char*> args;
        for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        if (cfg.binDir.empty()) execvp(program.c_str(), args.data());  // PATH lookup
        else execv(program.c_str(), args.data());  // tests: only the fake programs
        _exit(127);
    }
    close(fds[1]);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
    char buf[4096];
    bool timedOut = false;
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) { timedOut = true; break; }
        pollfd pfd{fds[0], POLLIN, 0};
        const int pr = poll(&pfd, 1, static_cast<int>(std::min<long long>(left, 1000)));
        if (pr < 0 && errno == EINTR) continue;
        if (pr > 0) {
            const ssize_t n = read(fds[0], buf, sizeof buf);
            if (n <= 0) break;
            if (r.output.size() < (8u << 20)) r.output.append(buf, static_cast<std::size_t>(n));
        }
    }
    close(fds[0]);
    if (timedOut) kill(-child, SIGKILL);
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    r.status = timedOut ? -2 : WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}

// --- package owners ---------------------------------------------------------------------------------------------------

namespace {

std::vector<std::string> lines(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string l;
    while (std::getline(in, l)) out.push_back(l);
    return out;
}

double parseSize(const std::string& num, const std::string& unit) {
    const double v = std::atof(num.c_str());
    if (unit == "KiB" || unit == "kB" || unit == "KB") return v * 1024;
    if (unit == "MiB" || unit == "MB") return v * 1024 * 1024;
    if (unit == "GiB" || unit == "GB") return v * 1024 * 1024 * 1024;
    return v;
}

enum class Manager { None, Pacman, Apt };
Manager managerFor(const Config& cfg) {
    if (haveProgram("pacman", cfg)) return Manager::Pacman;
    if (haveProgram("dpkg", cfg)) return Manager::Apt;
    return Manager::None;
}

}  // namespace

void resolveDetails(std::vector<AppInfo>& apps, const Config& cfg) {
    const Manager mgr = managerFor(cfg);
    std::vector<AppInfo*> pkgApps;
    for (auto& a : apps)
        if (a.origin == Origin::Package && a.package.empty()) pkgApps.push_back(&a);
    if (mgr != Manager::None && !pkgApps.empty()) {
        std::map<std::string, AppInfo*> byPath;
        for (auto* a : pkgApps) byPath[a->path] = a;
        for (std::size_t from = 0; from < pkgApps.size(); from += 150) {
            std::vector<std::string> argv = mgr == Manager::Pacman ? std::vector<std::string>{"pacman", "-Qo"} : std::vector<std::string>{"dpkg", "-S"};
            for (std::size_t i = from; i < std::min(pkgApps.size(), from + 150); ++i) argv.push_back(pkgApps[i]->path);
            const RunResult r = run(argv, cfg, 60);
            for (const auto& l : lines(r.output)) {
                if (mgr == Manager::Pacman) {
                    // "/usr/share/applications/x.desktop is owned by pkg 1.2-3"
                    const auto at = l.find(" is owned by ");
                    if (at == std::string::npos) continue;
                    auto it = byPath.find(l.substr(0, at));
                    if (it == byPath.end()) continue;
                    std::istringstream rest(l.substr(at + 13));
                    rest >> it->second->package >> it->second->version;
                } else {
                    // "pkg: /usr/share/applications/x.desktop" (arch-qualified names: "pkg:amd64: /path")
                    const auto sep = l.find(": /");
                    if (sep == std::string::npos) continue;
                    auto it = byPath.find(l.substr(sep + 2));
                    if (it == byPath.end()) continue;
                    std::string name = l.substr(0, sep);
                    if (const auto c = name.find(':'); c != std::string::npos) name.erase(c);
                    it->second->package = name;
                }
            }
        }
        // Details per distinct package.
        std::set<std::string> pkgs;
        for (auto* a : pkgApps) if (!a->package.empty()) pkgs.insert(a->package);
        std::map<std::string, std::tuple<std::string, std::uintmax_t, std::time_t>> info;
        std::vector<std::string> list(pkgs.begin(), pkgs.end());
        for (std::size_t from = 0; from < list.size(); from += 100) {
            if (mgr == Manager::Pacman) {
                std::vector<std::string> argv{"pacman", "-Qi"};
                for (std::size_t i = from; i < std::min(list.size(), from + 100); ++i) argv.push_back(list[i]);
                const RunResult r = run(argv, cfg, 60);
                std::string name, version;
                std::uintmax_t size = 0;
                std::time_t date = 0;
                auto flush = [&] { if (!name.empty()) info[name] = {version, size, date}; name.clear(); version.clear(); size = 0; date = 0; };
                for (const auto& l : lines(r.output)) {
                    const auto colon = l.find(" : ");
                    if (colon == std::string::npos) { if (trim(l).empty()) flush(); continue; }
                    const std::string key = trim(l.substr(0, colon)), val = trim(l.substr(colon + 3));
                    if (key == "Name") { flush(); name = val; }
                    else if (key == "Version") version = val;
                    else if (key == "Installed Size") {
                        std::istringstream is(val);
                        std::string n, u;
                        is >> n >> u;
                        size = static_cast<std::uintmax_t>(parseSize(n, u));
                    } else if (key == "Install Date") {
                        std::tm tm{};
                        if (strptime(val.c_str(), "%a %d %b %Y %I:%M:%S %p", &tm)) { tm.tm_isdst = -1; date = std::mktime(&tm); }
                    }
                }
                flush();
            } else {
                std::vector<std::string> argv{"dpkg-query", "-W", "-f=${Package}\t${Version}\t${Installed-Size}\n"};
                for (std::size_t i = from; i < std::min(list.size(), from + 100); ++i) argv.push_back(list[i]);
                const RunResult r = run(argv, cfg, 60);
                for (const auto& l : lines(r.output)) {
                    std::istringstream is(l);
                    std::string n, v, s;
                    std::getline(is, n, '\t'); std::getline(is, v, '\t'); std::getline(is, s, '\t');
                    if (n.empty()) continue;
                    std::time_t date = 0;
                    struct stat st {};
                    if (::stat(("/var/lib/dpkg/info/" + n + ".list").c_str(), &st) == 0) date = st.st_mtime;
                    info[n] = {v, static_cast<std::uintmax_t>(std::atoll(s.c_str())) * 1024, date};
                }
            }
        }
        for (auto* a : pkgApps) {
            auto it = info.find(a->package);
            if (it == info.end()) continue;
            a->version = std::get<0>(it->second);
            a->size = std::get<1>(it->second);
            if (std::get<2>(it->second)) a->modified = std::get<2>(it->second);
        }
    }
    // Flatpak.
    bool anyFlatpak = std::any_of(apps.begin(), apps.end(), [](const AppInfo& a) { return a.origin == Origin::Flatpak; });
    if (anyFlatpak && haveProgram("flatpak", cfg)) {
        const RunResult r = run({"flatpak", "list", "--app", "--columns=application,version,size"}, cfg, 60);
        for (const auto& l : lines(r.output)) {
            std::istringstream is(l);
            std::string id, v, s;
            std::getline(is, id, '\t'); std::getline(is, v, '\t'); std::getline(is, s, '\t');
            for (auto& a : apps) {
                if (a.origin != Origin::Flatpak || a.package != id) continue;
                a.version = v;
                std::istringstream ss(s);
                std::string n, u;
                ss >> n >> u;
                if (!n.empty()) {
                    std::replace(n.begin(), n.end(), ',', '.');
                    a.size = static_cast<std::uintmax_t>(parseSize(n, u == "bytes" ? "B" : u == "kB" ? "KB" : u));
                }
            }
        }
    }
    for (auto& a : apps) {
        if (a.origin == Origin::User) {
            struct stat st {};
            if (::stat(a.path.c_str(), &st) == 0) a.size = static_cast<std::uintmax_t>(st.st_size);
        }
        a.detailsLoaded = true;
    }
}

std::vector<std::string> packageFiles(const AppInfo& app, const Config& cfg, std::size_t limit) {
    std::vector<std::string> out;
    if (app.package.empty() || app.origin != Origin::Package) {
        if (app.origin == Origin::MacBundle) out.push_back(app.path);
        else out.push_back(app.path);
        return out;
    }
    const Manager mgr = managerFor(cfg);
    RunResult r;
    if (mgr == Manager::Pacman) r = run({"pacman", "-Qlq", app.package}, cfg, 60);
    else if (mgr == Manager::Apt) r = run({"dpkg", "-L", app.package}, cfg, 60);
    for (const auto& l : lines(r.output)) {
        if (l.empty() || l.back() == '/' || l[0] != '/') continue;
        out.push_back(l);
        if (out.size() >= limit) break;
    }
    return out;
}

// --- protection -------------------------------------------------------------------------------------------------------

Protection protectionForPackage(const std::string& pkg) {
    static const char* pulsarPrefixes[] = {"pulsaros-", "pulsar-", "tubeos-", "libuikit"};
    static const std::set<std::string> pulsarNames = {"system-settings", "system-monitor", "calculator", "video-player", "appinstall",
                                                      "appinstall-gui", "sayri", "finder", "nautilus", "uikit"};
    static const char* sessionPrefixes[] = {"gnome-shell", "gnome-session", "gnome-settings-daemon", "mutter", "gdm", "sddm", "xorg-", "xserver-xorg",
                                            "xwayland", "wayland", "libwayland", "mesa", "libgl1-mesa", "pipewire", "wireplumber", "xdg-desktop-portal",
                                            "xdg-desktop-portal-gnome", "network-manager", "networkmanager", "modemmanager", "bluez", "polkit", "gnome-keyring"};
    static const std::set<std::string> corePackages = {"base", "linux", "linux-lts", "linux-zen", "linux-hardened", "linux-firmware", "glibc", "libc6", "bash", "dash",
                                                       "coreutils", "filesystem", "util-linux", "shadow", "login", "sudo", "dbus", "dbus-broker", "grub", "refind",
                                                       "efibootmgr", "mkinitcpio", "initramfs-tools", "gcc-libs", "libstdc++6", "pacman", "apt", "dpkg", "glib2",
                                                       "libglib2.0-0", "sdl3", "ffmpeg", "flatpak", "openssl", "libssl3", "ca-certificates", "tzdata", "kmod",
                                                       "udev", "e2fsprogs", "findutils", "grep", "sed", "tar", "gzip", "xz", "zlib", "systemd", "systemd-libs", "systemd-sysvcompat"};
    for (const char* p : pulsarPrefixes)
        if (pkg.rfind(p, 0) == 0) return {true, tr("Part of Pulsar OS. Removing it could stop the system from working or updating.")};
    if (pulsarNames.count(pkg)) return {true, tr("Part of Pulsar OS. Removing it could stop the system from working or updating.")};
    if (pkg.rfind("linux-image", 0) == 0 || pkg.rfind("linux-modules", 0) == 0) return {true, tr("The kernel. The computer would not start without it.")};
    if (corePackages.count(pkg) || pkg.rfind("systemd", 0) == 0) return {true, tr("An essential system package. The computer would not start or update without it.")};
    for (const char* p : sessionPrefixes)
        if (pkg.rfind(p, 0) == 0) return {true, tr("Part of the desktop session. Removing it could leave you without a screen to sign in to.")};
    return {};
}

Protection protection(const AppInfo& app) {
    switch (app.origin) {
        case Origin::Package: {
            if (app.package.empty()) return {true, tr("Files could not find out which package installed this application.")};
            Protection p = protectionForPackage(app.package);
            if (p.blocked) return p;
            // Launchers that belong to the desktop itself, whatever their package is called.
            static const std::set<std::string> ids = {"pulsar-files.desktop", "es.inled.pulsar.Files.desktop", "system-settings.desktop", "pulsaros-recovery.desktop"};
            if (ids.count(app.desktopId)) return {true, tr("Part of Pulsar OS. Removing it could stop the system from working or updating.")};
            return {};
        }
        case Origin::MacBundle: {
            const std::string name = fs::path(app.path).filename().string();
            if (app.path.size() < 6 || name.size() < 5) return {true, tr("This is not a valid application bundle.")};
            return {};
        }
        default: return {};
    }
}

UninstallPlan planUninstall(const AppInfo& app, const Config& cfg) {
    UninstallPlan plan;
    plan.target = app.name;
    if (const Protection p = protection(app); p.blocked) {
        plan.error = p.reason;
        return plan;
    }
    switch (app.origin) {
        case Origin::Package: {
            const Manager mgr = managerFor(cfg);
            if (mgr == Manager::None) { plan.error = tr("No package manager was found."); return plan; }
            if (!haveProgram("pkexec", cfg)) { plan.error = tr("pkexec (PolicyKit) is needed to remove system packages and was not found."); return plan; }
            plan.verb = mgr == Manager::Pacman ? "pacman" : "apt";
            plan.target = app.package;
            plan.argv = mgr == Manager::Pacman ? std::vector<std::string>{"pkexec", "pacman", "-Rns", "--noconfirm", app.package}
                                                : std::vector<std::string>{"pkexec", "apt-get", "remove", "-y", app.package};
            break;
        }
        case Origin::Flatpak:
            if (!haveProgram("flatpak", cfg)) { plan.error = tr("Flatpak was not found."); return plan; }
            plan.verb = "flatpak";
            plan.target = app.package;
            plan.argv = {"flatpak", "uninstall", "-y", "--noninteractive", app.package};
            break;
        case Origin::User:
        case Origin::MacBundle:
            plan.verb = "trash";
            plan.trash = true;
            break;
    }
    return plan;
}

std::vector<std::string> removalPreview(const AppInfo& app, const Config& cfg, std::string* error) {
    std::vector<std::string> out;
    if (app.origin != Origin::Package) {
        out.push_back(app.origin == Origin::Flatpak ? app.package : app.name);
        return out;
    }
    const Manager mgr = managerFor(cfg);
    if (mgr == Manager::Pacman) {
        const RunResult r = run({"pacman", "-Rnsp", "--print-format", "%n", app.package}, cfg, 60);
        if (r.status != 0) { if (error) *error = trim(r.output); return out; }
        for (const auto& l : lines(r.output)) if (!trim(l).empty() && l.find(' ') == std::string::npos) out.push_back(trim(l));
    } else if (mgr == Manager::Apt) {
        const RunResult r = run({"apt-get", "-s", "remove", app.package}, cfg, 60);
        if (r.status != 0) { if (error) *error = trim(r.output); return out; }
        for (const auto& l : lines(r.output)) {
            if (l.rfind("Remv ", 0) != 0) continue;
            std::istringstream is(l.substr(5));
            std::string name;
            is >> name;
            if (!name.empty()) out.push_back(name);
        }
    } else if (error) {
        *error = tr("No package manager was found.");
    }
    return out;
}

// --- dock -------------------------------------------------------------------------------------------------------------

std::string addToFavoritesText(const std::string& current, const std::string& id) {
    std::vector<std::string> items;
    std::size_t pos = 0;
    while (true) {
        const auto q = current.find('\'', pos);
        if (q == std::string::npos) break;
        const auto e = current.find('\'', q + 1);
        if (e == std::string::npos) break;
        items.push_back(current.substr(q + 1, e - q - 1));
        pos = e + 1;
    }
    if (std::find(items.begin(), items.end(), id) == items.end()) items.push_back(id);
    std::string out = "[";
    for (std::size_t i = 0; i < items.size(); ++i) out += (i ? ", '" : "'") + items[i] + "'";
    return out + "]";
}

std::string addToDock(const AppInfo& app, const Config& cfg) {
    if (app.desktopId.empty()) return tr("Only applications with a launcher can be kept in the Dock.");
    if (!haveProgram("gsettings", cfg)) return tr("gsettings was not found.");
    const RunResult get = run({"gsettings", "get", "org.gnome.shell", "favorite-apps"}, cfg, 10);
    if (get.status != 0) return tr("The Dock settings are not available in this session.");
    const std::string next = addToFavoritesText(get.output, app.desktopId);
    const RunResult set = run({"gsettings", "set", "org.gnome.shell", "favorite-apps", next}, cfg, 10);
    return set.status == 0 ? std::string() : trim(set.output);
}

}  // namespace finder::apps
