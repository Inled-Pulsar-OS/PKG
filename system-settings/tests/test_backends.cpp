// Logic tests of the parsers behind the Performance, Ad Blocker, Firewall and VPN panels. They run on captured real
// output (files under tests/data) and on the live /proc of the machine; nothing here is a mock of a verdict.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include <clocale>

#include "adblock_model.hpp"
#include "firewall_model.hpp"
#include "optimizer_model.hpp"
#include "vpn_model.hpp"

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

static void testAdblock() {
    // Real `pulsaros-hblock overview` output (captured from the isolated test root), numbers > 2^31 included.
    const std::string ovJson = slurp(std::string(SS_SOURCE_DIR) + "/tests/data/hblock-overview.json");
    auto ov = adb::parseOverview(ovJson);
    CHECK(ov.valid && ov.installed && ov.enabled && ov.blocked == 4);
    CHECK(ov.stateUpdated == 1798377478 && ov.hostsMtime == 1798377478 && ov.hasState);
    CHECK(ov.topLists.size() == 1 && ov.topLists[0].name == "local test list" && ov.topLists[0].count == 2);
    CHECK(!adb::parseOverview("not json").valid);

    auto cfg = adb::parseConfig(slurp(std::string(SS_SOURCE_DIR) + "/tests/data/hblock-config.json"));
    CHECK(cfg.lists.size() == 3);
    CHECK(cfg.lists[0].builtin && !cfg.lists[0].enabled && cfg.lists[0].status.known && cfg.lists[0].status.count == 1234);
    CHECK(!cfg.lists[1].status.ok && cfg.lists[1].status.error == "http_404" && cfg.lists[1].status.stale);
    CHECK(cfg.lists[2].name == "mine \"quoted\"" && !cfg.lists[2].builtin && !cfg.lists[2].status.known);
    CHECK(cfg.allow.size() == 1 && cfg.deny.size() == 1);

    // The JSON sent to the helper round-trips through our own parser and escapes what needs escaping.
    auto back = adb::parseConfig(adb::configJson(cfg));
    CHECK(back.lists.size() == 3 && back.lists[2].name == cfg.lists[2].name && back.allow == cfg.allow && back.deny == cfg.deny);
    CHECK(adb::changeCount(cfg, cfg) == 0);
    auto edited = cfg;
    edited.lists[0].enabled = true;                 // 1 switched
    edited.lists.pop_back();                        // 1 removed
    edited.lists.push_back({"http://x.example/l", "x", true, false, {}});  // 1 added
    edited.deny.push_back("ads.example.com");       // 1 rule
    CHECK(adb::changeCount(cfg, edited) == 4);

    std::string code;
    CHECK(adb::validateDomain(" Ads.Example.COM. ", code) == "ads.example.com" && code.empty());
    CHECK(adb::validateDomain("", code).empty() && code == "domain_empty");
    CHECK(adb::validateDomain("http://a.com", code).empty() && code == "domain_invalid");
    CHECK(adb::validateDomain("*.a.com", code).empty() && code == "domain_invalid");
    CHECK(adb::validateDomain("localhost", code).empty());
    CHECK(adb::checkUrlShape("").size() && adb::checkUrlShape("a b") == "url_space" && adb::checkUrlShape("http://a.b/c").empty());

    // Helper answers: progress lines first, the verdict is the last JSON object.
    auto act = adb::parseAction("working...\n{\"ok\": true, \"code\": \"ok\", \"data\": {\"total\": 12, \"lists\": 3, \"failed\": 1, \"updated\": true}}\n");
    CHECK(act.ok && act.total == 12 && act.lists == 3 && act.failed == 1 && act.updated);
    auto bad = adb::parseAction("{\"ok\": false, \"code\": \"validation\", \"data\": {\"errors\": [{\"where\":\"lists\",\"value\":\"x\",\"code\":\"url_scheme\"}]}}");
    CHECK(!bad.ok && bad.code == "validation" && bad.rawErrors == "url_scheme");
    CHECK(!adb::parseAction("garbage").ok);

    auto chk = adb::parseCheck(R"({"ok": true, "domain": "a.com", "enabled": true, "blocked": true, "lists": [{"name":"L","enabled":true}], "allowed": false, "denied": true, "cache_available": true})");
    CHECK(chk.ok && chk.blocked && chk.denied && chk.lists.size() == 1);
    CHECK(adb::parsePreview(R"({"ok": false, "error": "format_adblock"})").error == "format_adblock");
    CHECK(adb::errorText("http_503").find("503") != std::string::npos);
    CHECK(adb::ago(10) == "just now" && adb::ago(300) == "5 min ago" && adb::ago(7200) == "2 h ago" && adb::ago(172800) == "2 d ago");
}

static void testFirewall() {
    // Shape of `pulsar-firewall status` as produced by the real backend inside a private network namespace.
    auto st = fw::parseStatus(R"J({"installed":true,"active":true,"default_incoming":"deny","default_outgoing":"allow","rules":[
      {"index":1,"to_port":"22/tcp","port":22,"proto":"tcp","action":"ALLOW IN","from_ip":"Anywhere","comment":"SSH Server","is_v6":false},
      {"index":2,"to_port":"22/tcp (v6)","port":22,"proto":"tcp","action":"ALLOW IN","from_ip":"Anywhere (v6)","comment":"SSH Server","is_v6":true},
      {"index":3,"to_port":"5353/udp","port":5353,"proto":"udp","action":"DENY IN","from_ip":"Anywhere","comment":"","is_v6":false},
      {"index":4,"to_port":"Anywhere on lo","port":0,"proto":"any","action":"ALLOW IN","from_ip":"Anywhere","comment":"","is_v6":false}]})J");
    CHECK(st.valid && st.installed && st.active && st.rules.size() == 3);   // the v6 twin is folded away
    CHECK(fw::isAllowed(st, 22, "tcp") && !fw::isAllowed(st, 22, "udp") && !fw::isAllowed(st, 5353, "udp"));
    CHECK(!fw::parseStatus("oops").valid);
    auto ks = fw::parseSockets(R"([{"port":8080,"proto":"tcp","local_addr":"0.0.0.0","pid":12,"app_name":"Node","binary":"/usr/bin/node","is_allowed":false},{"port":0}])");
    CHECK(ks.size() == 1 && ks[0].port == 8080 && !ks[0].allowed && ks[0].binary == "/usr/bin/node");
    CHECK(fw::parsePrefs(R"({"notify_on_new_ports": false})").notify == false && fw::parsePrefs("{}").notify == true);
    auto res = fw::parseResult(R"({"ok": false, "message": "Invalid port number"})");
    CHECK(!res.ok && res.message == "Invalid port number");
    CHECK(fw::parsePort("8080") == 8080 && fw::parsePort(" 22 ") == 22 && fw::parsePort("0") == 0 && fw::parsePort("65536") == 0 &&
          fw::parsePort("-1") == 0 && fw::parsePort("8a") == 0 && fw::parsePort("") == 0);
    auto args = fw::ruleArgs("deny", 80, "tcp", "web");
    CHECK(args.size() == 5 && args[0] == "rule" && args[1] == "deny" && args[2] == "80" && args[4] == "web");
    CHECK(fw::ruleArgs("allow", 80, "any", "").size() == 4);
    CHECK(fw::protoLabel("udp") == "UDP" && fw::protoLabel("any") == "ANY" && fw::actionLabel("REJECT IN") == "Reject");
}

static void testVpn() {
    // Shapes of `pulsar-vpn status|qr` as produced by vpn_cli.py against the simulated tailscale/bridge of the tests.
    auto s = vpn::parseStatus(R"({"tailscale":{"installed":true,"running":true,"backend_state":"Running","ip":"100.64.0.1","hostname":"this-pc","magic_dns":"this-pc.example.ts.net","auth_url":null,"error":null},
      "peers":[{"id":"k1","hostname":"other-pc","os":"linux","ip":"100.64.0.2","online":true},{"hostname":"","os":"x"},{"hostname":"old-mac","os":"darwin","ip":"100.64.0.3","online":false}],
      "host":"this-pc","lan_ip":"192.0.2.5","port":8989,"pair_uri":"pulsar://pair?ip=192.0.2.5&port=8989&token=t&alias=this-pc","qrencode":true,
      "bridge":{"up":true,"pc_stream":false,"phone_stream":true,"phones":[{"name":"Test Phone","ip":"192.0.2.9","width":720,"height":1600}],"inhibit_sleep":true}})");
    CHECK(s.valid && s.state() == vpn::TsState::Connected && s.ip == "100.64.0.1" && s.authUrl.empty());
    CHECK(s.peers.size() == 2 && s.peers[1].hostname == "old-mac" && !s.peers[1].online);
    CHECK(s.bridgeUp && s.phoneStream && !s.pcStream && s.inhibitSleep && s.phones.size() == 1 && s.port == 8989);
    CHECK(vpn::peerSubtitle(s.peers[1]) == "100.64.0.3 · macOS · Offline" && vpn::peerSubtitle(s.peers[0]) == "100.64.0.2 · Linux · Online");
    CHECK(vpn::phoneLabel(s.phones[0]) == "Test Phone (192.0.2.9) · 720×1600");
    auto login = vpn::parseStatus(R"({"tailscale":{"installed":true,"running":false,"backend_state":"NeedsLogin","ip":null,"auth_url":"https://login.example.invalid/a"},"peers":[]})");
    CHECK(login.state() == vpn::TsState::NeedsLogin && login.authUrl.size());
    CHECK(vpn::parseStatus(R"({"tailscale":{"installed":false}})").state() == vpn::TsState::NotInstalled);
    CHECK(vpn::parseStatus(R"({"tailscale":{"installed":true,"backend_state":"Stopped","error":"failed to connect"}})").state() == vpn::TsState::Disconnected);
    CHECK(vpn::parseStatus(R"({"tailscale":{"installed":true,"backend_state":"Error","error":"boom"}})").state() == vpn::TsState::Error);
    CHECK(!vpn::parseStatus("junk").valid);

    auto q = vpn::parseQr(R"({"ok":true,"rows":["101","010","101"]})");
    CHECK(q.ok() && q.rows.size() == 3);
    CHECK(!vpn::parseQr(R"({"ok":true,"rows":["10","010"]})").ok());   // ragged: refused
    CHECK(vpn::parseQr(R"({"ok":false,"error":"qrencode_missing"})").error == "qrencode_missing");
    auto r = vpn::parseReply(R"({"ok":true,"allowed":true,"view_url":"http://h/v"})");
    CHECK(r.ok && r.allowed && r.viewUrl == "http://h/v");
    CHECK(vpn::parseReply(R"({"ok":false,"error":"bridge_down"})").error == "bridge_down");
    CHECK(vpn::errorText("bridge_down").find("bridge") != std::string::npos && vpn::errorText("weird", "boom") == "boom");
}

// Backends print JSON with plain dots; Settings runs in the user's locale. Parsing must not depend on it.
static void testLocaleIndependence() {
    const char* candidates[] = {"es_ES.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8"};
    const char* got = nullptr;
    for (auto c : candidates)
        if (std::setlocale(LC_ALL, c)) {
            got = c;
            break;
        }
    if (!got) {
        std::puts("locale test skipped: no comma-decimal locale installed");
        return;
    }
    auto db = opt::mergeHabitDbs({{1, R"({"habits":{"a":{"habit_score":0.66,"focus_seconds":7200.5,"focus_count":3}}})"}});
    CHECK(db.habits.size() == 1 && db.habits[0].score > 0.65 && db.habits[0].focusSeconds > 7200);
    CHECK(adb::parseOverview(R"({"installed":true,"state_updated":1798377478,"hosts_mtime":1798377478})").stateUpdated == 1798377478);
    std::setlocale(LC_ALL, "C");
}

int main() {
    testOptimizer();
    testAdblock();
    testFirewall();
    testVpn();
    testLocaleIndependence();
    if (g_failures) return 1;
    std::puts("backend tests: ok");
    return 0;
}
