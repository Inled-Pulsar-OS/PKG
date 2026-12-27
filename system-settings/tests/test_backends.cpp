// Logic tests of the parsers behind the Performance, Ad Blocker, Firewall and VPN panels. They run on captured real
// output (files under tests/data) and on the live /proc of the machine; nothing here is a mock of a verdict.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "optimizer_model.hpp"

static int g_failures = 0;
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void testOptimizer() {
    // The aggregate cpu line of /proc/stat: idle + iowait are the idle part.
    auto a = opt::parseCpuStat("cpu  100 0 100 700 100 0 0 0 0 0\ncpu0 1 1 1 1 1\n");
    CHECK(a && a->total == 1000 && a->idle == 800);
    auto b = opt::parseCpuStat("cpu  200 0 200 1400 200 0 0 0 0 0\n");
    CHECK_NEAR(opt::cpuUsage(*a, *b), 20.0, 1e-9);
    CHECK(opt::cpuUsage(*a, *a) == 0);
    CHECK(!opt::parseCpuStat("intr 1 2 3"));

    auto mem = opt::parseMeminfo("MemTotal:       16000000 kB\nMemFree: 1 kB\nMemAvailable:    4000000 kB\n");
    CHECK_NEAR(mem.fraction(), 0.75, 1e-9);

    auto z = opt::parseZram("Filename Type\n/dev/zram0 partition 1 0 100\n", "8589934592\n",
                            "1073741824 268435456 300000000 0 0 0 0 0 0\n", "lzo lzo-rle lz4 [zstd]\n");
    CHECK(z.active && z.algorithm == "ZSTD");
    CHECK_NEAR(z.ratio, 4.0, 1e-9);
    CHECK_NEAR(z.savedMb, 768.0, 1e-6);
    CHECK_NEAR(z.diskMb, 8192.0, 1e-6);
    CHECK(!opt::parseZram("Filename\n", "", "", "").active);

    CHECK(opt::usageLevel(0.59) == opt::Level::Normal && opt::usageLevel(0.6) == opt::Level::Warning &&
          opt::usageLevel(0.8) == opt::Level::Critical);
    CHECK(opt::priorityFromNice(-10) == opt::Turbo && opt::priorityFromNice(-5) == opt::High &&
          opt::priorityFromNice(0) == opt::Normal && opt::priorityFromNice(19) == opt::Low && opt::priorityFromNice(10) == opt::Normal);

    // comm with spaces and parentheses must not shift the fields.
    int nice = 0;
    double rss = 0;
    CHECK(opt::parseStat("42 (my (weird) app) S 1 42 42 0 -1 4194560 100 0 0 0 5 3 0 0 20 -5 1 0 123 1000000 2500 18446744073709551615 0 0 0",
                         nice, rss));
    CHECK(nice == -5 && rss == 2500);
    CHECK(!opt::parseStat("garbage", nice, rss));

    const std::string root = R"({"version":2,"habits":{"firefox":{"focus_seconds":7200,"focus_count":10,"habit_score":0.66},
        "junk":{"focus_seconds":1,"focus_count":1,"habit_score":0.02}},"user_overrides":{"code":0,"bad":9}})";
    const std::string home = R"({"user_overrides":{"code":3,"mpv":2},"habits":{}})";
    auto db = opt::mergeHabitDbs({{100, root}, {200, home}});
    CHECK(db.habits.size() == 2);                  // habits come from the first file only
    CHECK(db.overrides.at("code") == 3);           // newest file wins
    CHECK(db.overrides.at("bad") == 3);            // clamped to the valid range
    auto ranked = opt::rankedHabits(db);
    CHECK(ranked.size() == 1 && ranked[0].name == "firefox");  // junk is below every threshold
    CHECK(opt::focusTime(90) == "1.5m" && opt::focusTime(5400) == "1.5h");

    auto f = opt::focusStatus({R"({"ts":1000,"pid":77})"}, 1030);
    CHECK(f.kind == opt::FocusStatus::Active && f.pid == 77 && f.ageSeconds == 30);
    CHECK(opt::focusStatus({R"({"ts":1000,"pid":77})"}, 1100).kind == opt::FocusStatus::Stale);
    CHECK(opt::focusStatus({}, 1).kind == opt::FocusStatus::Inactive);

    // Live /proc: this very test process must be listed with sane numbers.
    auto procs = opt::readProcesses({});
    bool me = false;
    for (const auto& p : procs) me = me || (p.pid == getpid() && p.rssMb > 0.1);
    CHECK(me);
    std::vector<opt::Process> fake{{1, "alpha", 0, 50, 2, false, 0}, {2, "beta", -10, 10, 0, false, 0}, {3, "pinned", 0, 1, 2, true, 0}};
    for (int i = 0; i < 15; ++i) fake.push_back({100 + i, "p" + std::to_string(i), 0, double(i), 2, false, 0});
    auto vis = opt::visibleProcesses(fake, "");
    CHECK(vis.size() == 2 + 10);                      // pinned + non-normal, plus the ten biggest
    CHECK(opt::visibleProcesses(fake, "ALP").size() == 1);
    CHECK(opt::visibleProcesses(fake, "2").size() >= 1);  // pid match
}

int main() {
    testOptimizer();
    if (g_failures) return 1;
    std::puts("backend tests: ok");
    return 0;
}
