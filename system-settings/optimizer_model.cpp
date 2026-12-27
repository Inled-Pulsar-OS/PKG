#include "optimizer_model.hpp"

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include <uikit/json.hpp>

namespace opt {

namespace {

std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

std::string slurp(const std::string& path, size_t limit = 1 << 20) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string s(limit, '\0');
    in.read(s.data(), static_cast<std::streamsize>(limit));
    s.resize(static_cast<size_t>(in.gcount()));
    return s;
}

std::string lowerAscii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

std::optional<CpuSample> parseCpuStat(const std::string& procStat) {
    const auto nl = procStat.find('\n');
    const auto f = words(procStat.substr(0, nl));
    if (f.size() < 6 || f[0] != "cpu") return std::nullopt;
    CpuSample s;
    for (size_t i = 1; i < f.size(); ++i) {
        const double v = std::atof(f[i].c_str());
        s.total += v;
        if (i == 4 || i == 5) s.idle += v;  // idle + iowait
    }
    return s;
}

double cpuUsage(const CpuSample& prev, const CpuSample& now) {
    const double total = now.total - prev.total;
    if (total <= 0) return 0;
    const double idle = now.idle - prev.idle;
    return std::clamp((1.0 - idle / total) * 100.0, 0.0, 100.0);
}

MemInfo parseMeminfo(const std::string& text) {
    MemInfo m;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = line.substr(0, colon);
        const double v = std::atof(line.c_str() + colon + 1);
        if (key == "MemTotal") m.totalKb = v;
        if (key == "MemAvailable") m.availKb = v;
    }
    return m;
}

Zram parseZram(const std::string& swaps, const std::string& disksize, const std::string& mmStat, const std::string& algorithm) {
    constexpr double kMb = 1024.0 * 1024.0;
    Zram z;
    z.active = swaps.find("zram") != std::string::npos;
    if (!disksize.empty()) z.diskMb = std::atof(disksize.c_str()) / kMb;
    const auto mm = words(mmStat);
    if (mm.size() >= 3) {
        const double orig = std::atof(mm[0].c_str());
        const double compr = std::atof(mm[1].c_str());
        z.origMb = orig / kMb;
        z.comprMb = compr / kMb;
        z.savedMb = std::max(0.0, z.origMb - z.comprMb);
        z.ratio = compr > 0 ? orig / compr : 1.0;
    }
    // "lzo lzo-rle lz4 [zstd]": the bracketed one is in use.
    for (const auto& w : words(algorithm)) {
        if (w.size() > 2 && w.front() == '[' && w.back() == ']') {
            z.algorithm = w.substr(1, w.size() - 2);
            for (auto& c : z.algorithm) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            break;
        }
    }
    return z;
}

Level usageLevel(double fraction) {
    if (fraction >= 0.80) return Level::Critical;
    if (fraction >= 0.60) return Level::Warning;
    return Level::Normal;
}

int priorityFromNice(int nice) {
    if (nice <= -8) return Turbo;
    if (nice < 0) return High;
    if (nice > 10) return Low;
    return Normal;
}

const char* priorityName(int index) {
    switch (index) {
        case Turbo: return "Turbo";
        case High: return "High";
        case Low: return "Low";
        default: return "Normal";
    }
}

bool parseStat(const std::string& line, int& nice, double& rssPages) {
    const auto close = line.rfind(')');
    if (close == std::string::npos) return false;
    // After the ')' the fields start at number 3 (state): nice is field 19, rss is field 24.
    const auto f = words(line.substr(close + 1));
    if (f.size() < 22) return false;
    nice = std::atoi(f[16].c_str());
    rssPages = std::atof(f[21].c_str());
    return true;
}

HabitDb mergeHabitDbs(const std::vector<DbFile>& files) {
    HabitDb db;
    bool haveHabits = false;
    std::vector<DbFile> byTime = files;
    std::stable_sort(byTime.begin(), byTime.end(), [](const DbFile& a, const DbFile& b) { return a.mtime < b.mtime; });
    for (const auto& f : files) {
        const auto root = uikit::json::Value::parse(f.json);
        if (root.type() != uikit::json::Value::Type::Object) continue;
        if (!haveHabits) {
            haveHabits = true;
            for (const auto& [name, h] : root["habits"].object()) {
                Habit e;
                e.name = name;
                e.score = h["habit_score"].number();
                e.focusSeconds = h["focus_seconds"].number();
                e.focusCount = static_cast<int>(h["focus_count"].number());
                db.habits.push_back(std::move(e));
            }
        }
    }
    for (const auto& f : byTime) {
        const auto root = uikit::json::Value::parse(f.json);
        if (root.type() != uikit::json::Value::Type::Object) continue;
        for (const auto& [name, v] : root["user_overrides"].object()) {
            if (v.type() == uikit::json::Value::Type::Number) db.overrides[name] = std::clamp(static_cast<int>(v.number()), 0, 3);
        }
    }
    return db;
}

std::vector<Habit> rankedHabits(const HabitDb& db) {
    std::vector<Habit> out;
    for (const auto& h : db.habits) {
        if (db.overrides.count(h.name) || h.score >= 0.25 || h.focusSeconds > 30) out.push_back(h);
    }
    std::stable_sort(out.begin(), out.end(), [&](const Habit& a, const Habit& b) {
        const bool pa = db.overrides.count(a.name) > 0;
        const bool pb = db.overrides.count(b.name) > 0;
        if (pa != pb) return pa;
        if (a.score != b.score) return a.score > b.score;
        return a.focusSeconds > b.focusSeconds;
    });
    return out;
}

FocusStatus focusStatus(const std::vector<std::string>& reports, double now) {
    FocusStatus st;
    for (const auto& r : reports) {
        const auto v = uikit::json::Value::parse(r);
        if (v.type() != uikit::json::Value::Type::Object) continue;
        st.pid = static_cast<int>(v["pid"].number());
        st.ageSeconds = static_cast<int>(now - v["ts"].number());
        st.kind = st.ageSeconds <= 60 ? FocusStatus::Active : FocusStatus::Stale;
        st.active = st.kind == FocusStatus::Active;
        return st;
    }
    return st;
}

std::string focusTime(double seconds) {
    const double mins = seconds / 60.0;
    const double hrs = mins / 60.0;
    char buf[32];
    if (hrs >= 1.0)
        std::snprintf(buf, sizeof buf, "%.1fh", hrs);
    else
        std::snprintf(buf, sizeof buf, "%.1fm", mins);
    return buf;
}

std::vector<std::string> habitPaths(const std::string& home) {
    return {"/var/lib/pulsaros/optimizer_habits.json", home + "/.local/share/pulsaros/optimizer_habits.json",
            "/tmp/pulsaros_optimizer_habits.json"};
}

std::vector<Process> readProcesses(const HabitDb& db) {
    std::vector<Process> out;
    std::map<std::string, const Habit*> habits;
    for (const auto& h : db.habits) habits[h.name] = &h;
    const double pageMb = static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
    DIR* dir = opendir("/proc");
    if (!dir) return out;
    while (const dirent* e = readdir(dir)) {
        const std::string name = e->d_name;
        if (name.empty() || !std::isdigit(static_cast<unsigned char>(name[0]))) continue;
        const std::string base = "/proc/" + name;
        // Kernel threads have an empty command line; the optimizer's own processes are left alone.
        const std::string cmdline = slurp(base + "/cmdline", 4096);
        if (cmdline.empty() || cmdline.find("pulsaros-optimizer") != std::string::npos) continue;
        std::string comm = slurp(base + "/comm", 256);
        while (!comm.empty() && (comm.back() == '\n' || comm.back() == ' ')) comm.pop_back();
        int nice = 0;
        double rss = 0;
        if (comm.empty() || !parseStat(slurp(base + "/stat", 4096), nice, rss)) continue;
        Process p;
        p.pid = std::atoi(name.c_str());
        p.name = comm;
        p.nice = nice;
        p.rssMb = rss * pageMb;
        p.priority = priorityFromNice(nice);
        p.pinned = db.overrides.count(comm) > 0;
        if (auto h = habits.find(comm); h != habits.end()) p.focusMinutes = h->second->focusSeconds / 60.0;
        out.push_back(std::move(p));
    }
    closedir(dir);
    std::sort(out.begin(), out.end(), [](const Process& a, const Process& b) {
        const int ra = a.pinned ? 0 : (a.priority != Normal ? 1 : 2);
        const int rb = b.pinned ? 0 : (b.priority != Normal ? 1 : 2);
        if (ra != rb) return ra < rb;
        if (a.nice != b.nice) return a.nice < b.nice;
        if (a.rssMb != b.rssMb) return a.rssMb > b.rssMb;
        return a.pid < b.pid;
    });
    return out;
}

std::vector<Process> visibleProcesses(const std::vector<Process>& all, const std::string& filter) {
    std::string q = lowerAscii(filter);
    while (!q.empty() && q.front() == ' ') q.erase(q.begin());
    while (!q.empty() && q.back() == ' ') q.pop_back();
    std::vector<Process> out;
    if (!q.empty()) {
        for (const auto& p : all) {
            if (lowerAscii(p.name).find(q) != std::string::npos || q == std::to_string(p.pid)) out.push_back(p);
        }
        return out;
    }
    std::vector<Process> rest;
    for (const auto& p : all) (p.pinned || p.priority != Normal ? out : rest).push_back(p);
    std::stable_sort(rest.begin(), rest.end(), [](const Process& a, const Process& b) { return a.rssMb > b.rssMb; });
    if (rest.size() > 10) rest.resize(10);
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

}  // namespace opt
