#include "ocr.hpp"

#include <glib.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "sandbox.hpp"

namespace fs = std::filesystem;

namespace finder::ocr {

std::string tesseractCodeFor(const std::string& locale) {
    static const std::map<std::string, std::string> codes = {
        {"en", "eng"}, {"es", "spa"}, {"fr", "fra"}, {"de", "deu"}, {"it", "ita"}, {"pt", "por"}, {"ru", "rus"},
        {"ja", "jpn"}, {"zh", "chi_sim"}, {"nl", "nld"}, {"pl", "pol"}, {"ca", "cat"}, {"ko", "kor"}, {"tr", "tur"},
        {"sv", "swe"}, {"da", "dan"}, {"fi", "fin"}, {"nb", "nor"}, {"cs", "ces"}, {"uk", "ukr"}, {"ar", "ara"}};
    std::string l = locale.substr(0, locale.find_first_of("_.@-"));
    std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return std::tolower(c); });
    if (l == "zh" && (locale.find("TW") != std::string::npos || locale.find("HK") != std::string::npos)) return "chi_tra";
    auto it = codes.find(l);
    return it == codes.end() ? std::string() : it->second;
}

std::vector<std::string> installedLanguages() {
    SandboxLimits l;
    l.timeoutMs = 8000;
    l.memoryMb = 512;
    const RunResult r = runSandboxed({"tesseract", "--list-langs"}, l);
    std::vector<std::string> out;
    if (r.exitCode != 0 && r.out.empty()) return out;
    std::istringstream in(r.out);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line.rfind("List of", 0) == 0 || line == "osd") continue;
        out.push_back(line);
    }
    return out;
}

std::vector<std::string> languagesFor(const std::string& locale, const std::string& override_, const std::vector<std::string>& installed) {
    auto has = [&](const std::string& c) { return std::find(installed.begin(), installed.end(), c) != installed.end(); };
    std::vector<std::string> out;
    std::string cur;
    for (char c : override_ + "+") {
        if (c == ',' || c == '+' || c == ' ') {
            if (!cur.empty() && has(cur) && std::find(out.begin(), out.end(), cur) == out.end()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!out.empty()) return out;
    const std::string mine = tesseractCodeFor(locale);
    if (!mine.empty() && has(mine)) out.push_back(mine);
    if (has("eng") && std::find(out.begin(), out.end(), "eng") == out.end()) out.push_back("eng");
    if (out.empty() && !installed.empty()) out.push_back(installed.front());  // better something than nothing
    return out;
}

std::vector<TextWord> parseTsv(const std::string& tsv, int width, int height) {
    std::vector<TextWord> words;
    if (width <= 0 || height <= 0) return words;
    std::istringstream in(tsv);
    std::string line;
    std::map<std::tuple<int, int, int>, int> lineIds;
    std::map<std::tuple<int>, int> blockIds;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        std::size_t at = 0;
        for (int i = 0; i < 11; ++i) {
            const auto tab = line.find('\t', at);
            if (tab == std::string::npos) { f.push_back(line.substr(at)); at = std::string::npos; break; }
            f.push_back(line.substr(at, tab - at));
            at = tab + 1;
        }
        if (at != std::string::npos) f.push_back(line.substr(at));
        if (f.size() < 12 || f[0] != "5") continue;  // level 5 = word
        std::string text = f[11];
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
        if (text.empty()) continue;
        const float conf = static_cast<float>(std::atof(f[10].c_str()));
        if (conf < 0) continue;
        TextWord w;
        w.text = text;
        w.x = static_cast<float>(std::atof(f[6].c_str())) / static_cast<float>(width);
        w.y = static_cast<float>(std::atof(f[7].c_str())) / static_cast<float>(height);
        w.w = static_cast<float>(std::atof(f[8].c_str())) / static_cast<float>(width);
        w.h = static_cast<float>(std::atof(f[9].c_str())) / static_cast<float>(height);
        w.confidence = conf;
        const auto key = std::make_tuple(std::atoi(f[2].c_str()), std::atoi(f[3].c_str()), std::atoi(f[4].c_str()));
        auto li = lineIds.emplace(key, static_cast<int>(lineIds.size()));
        w.line = li.first->second;
        auto bi = blockIds.emplace(std::make_tuple(std::atoi(f[2].c_str())), static_cast<int>(blockIds.size()));
        w.block = bi.first->second;
        words.push_back(std::move(w));
    }
    return words;
}

std::string hashFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    GChecksum* sum = g_checksum_new(G_CHECKSUM_SHA256);
    char buf[65536];
    while (f.read(buf, sizeof buf) || f.gcount() > 0) g_checksum_update(sum, reinterpret_cast<const guchar*>(buf), static_cast<gssize>(f.gcount()));
    std::string hex = g_checksum_get_string(sum);
    g_checksum_free(sum);
    return hex;
}

std::string cacheDir() {
    const char* x = std::getenv("XDG_CACHE_HOME");
    const char* home = std::getenv("HOME");
    std::string base = x && *x ? x : (home ? std::string(home) + "/.cache" : std::string("/tmp"));
    return base + "/pulsar-files/ocr";
}

namespace {
std::string engineVersion() { return "v1-t5"; }

void pruneCache(const std::string& dir) {
    // Keep the cache under ~64 MiB / 4000 entries: drop the oldest.
    std::error_code ec;
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    std::uintmax_t total = 0;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        files.emplace_back(e.last_write_time(ec), e.path());
        total += e.file_size(ec);
    }
    if (total <= (64u << 20) && files.size() <= 4000) return;
    std::sort(files.begin(), files.end());
    for (const auto& [t, p] : files) {
        if (total <= (48u << 20) && files.size() <= 3000) break;
        total -= std::min<std::uintmax_t>(total, fs::file_size(p, ec));
        fs::remove(p, ec);
        files.erase(std::remove_if(files.begin(), files.end(), [&](auto& x) { return x.second == p; }), files.end());
    }
}
}  // namespace

Result recognise(const std::string& imagePath, int pw, int ph, const std::vector<std::string>& languages, const std::string& contentKey,
                 const std::string& scratchDir, const std::atomic<bool>* cancel) {
    Result res;
    if (languages.empty()) {
        res.error = "Text recognition has no language installed.";
        return res;
    }
    std::string langs;
    for (const auto& l : languages) langs += (langs.empty() ? "" : "+") + l;
    res.languages = langs;
    std::string cacheFile;
    if (!contentKey.empty()) {
        cacheFile = cacheDir() + "/" + contentKey + "-" + langs + "-" + engineVersion() + ".tsv";
        std::ifstream f(cacheFile);
        if (f) {
            std::stringstream ss;
            ss << f.rdbuf();
            res.words = parseTsv(ss.str(), pw, ph);
            res.ok = true;
            res.cached = true;
            return res;
        }
    }
    if (cancel && cancel->load()) { res.error = "cancelled"; return res; }
    SandboxLimits l;
    l.timeoutMs = 120000;
    l.memoryMb = 3072;
    l.cpuSeconds = 100;
    l.fileMb = 64;
    l.scratchDir = scratchDir;
    // `--psm 3`: automatic page segmentation. Output goes to stdout: the sandbox needs no writable file.
    const RunResult r = runSandboxed({"tesseract", imagePath, "stdout", "-l", langs, "--psm", "3", "tsv"}, l, {}, 32u << 20);
    if (!r.started) { res.error = "Text recognition isn't available (tesseract is not installed)."; return res; }
    if (r.timedOut) { res.error = "Recognising the text took too long."; return res; }
    if (r.exitCode != 0 && r.out.empty()) { res.error = "The text in this image can't be recognised."; return res; }
    res.words = parseTsv(r.out, pw, ph);
    res.ok = true;
    if (!cacheFile.empty()) {
        std::error_code ec;
        fs::create_directories(cacheDir(), ec);
        chmod(cacheDir().c_str(), 0700);
        std::ofstream out(cacheFile + ".tmp");
        out << r.out;
        out.close();
        fs::rename(cacheFile + ".tmp", cacheFile, ec);
        pruneCache(cacheDir());
    }
    return res;
}

}  // namespace finder::ocr
