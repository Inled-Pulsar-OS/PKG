// Registry and session: manifests, rejection rules, a real third-party helper (Python) driven through the protocol,
// timeouts and a crashing helper.
#include "../plugin.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace finder;
namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s (%d)\n", msg, __LINE__); ++failures; } else std::printf("ok:   %s\n", msg); } while (0)

static void write(const std::string& p, const std::string& s, bool exec = false) {
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream(p) << s;
    if (exec) chmod(p.c_str(), 0755);
}

int main() {
    char t[] = "/tmp/files-plugin-XXXXXX";
    const std::string root = mkdtemp(t);
    // A third-party helper: "rot13" files render as one page of text size; `crash` and `slow` for failure modes.
    write(root + "/es.example.demo/libexec/demo", R"PY(#!/usr/bin/env python3
import sys, json, os, struct, time
print(json.dumps({"hello":1,"name":"demo","capabilities":["preview"]}), flush=True)
for line in sys.stdin:
    r = json.loads(line)
    op = r["op"]
    if op == "open":
        if r["path"].endswith(".crash"): os._exit(3)
        if r["path"].endswith(".slow"): time.sleep(30)
        print(json.dumps({"id":r["id"],"ok":True,"pages":2,"page_sizes":[[100,50],[100,50]],"has_text":False}), flush=True)
    elif op == "render":
        f = os.path.join(os.environ["PULSAR_FILES_SCRATCH"], "p.rgba")
        open(f, "wb").write(struct.pack("<4sIII", b"PFRG", 2, 2, 0) + bytes([255,0,0,255]*4))
        print(json.dumps({"id":r["id"],"ok":True,"file":f,"width":2,"height":2}), flush=True)
    elif op == "evil":
        print(json.dumps({"id":r["id"],"ok":True,"file":"/etc/passwd"}), flush=True)
    elif op == "close":
        print(json.dumps({"id":r["id"],"ok":True}), flush=True); break
)PY", true);
    write(root + "/es.example.demo.plugin.json", R"({"api":1,"id":"es.example.demo","name":"Demo","version":"1.0","mime":["application/x-demo"],"extensions":["demo","crash","slow"],"capabilities":["preview","viewer"],"provider":{"type":"helper","exec":"libexec/demo"},"priority":20,"limits":{"timeout_ms":1500,"memory_mb":9999},"toolbar":[{"id":"zoom-in","label":"Zoom In","icon":"zoom-in","shortcut":"Ctrl+Plus"}]})");
    write(root + "/bad1.plugin.json", R"({"api":2,"id":"es.example.bad1","mime":["a/b"],"provider":{"type":"helper","exec":"x"}})");
    write(root + "/bad2.plugin.json", R"({"api":1,"id":"es.example.bad2","mime":["a/b"],"capabilities":["preview"],"provider":{"type":"helper","exec":"../../bin/sh"}})");
    write(root + "/bad3.plugin.json", R"({"api":1,"id":"Bad Id","mime":["a/b"],"provider":{"type":"helper","exec":"x"}})");
    write(root + "/bad4.plugin.json", R"({"api":1,"id":"es.example.bad4","mime":["a/b"],"capabilities":["rootkit"],"provider":{"type":"builtin","name":"x"}})");
    write(root + "/bad5.plugin.json", "{ not json");
    setenv("PULSAR_FILES_PLUGIN_DIR", root.c_str(), 1);

    auto& reg = PluginRegistry::instance();
    std::vector<std::string> problems;
    reg.reload(&problems);
    const PluginInfo* demo = reg.find("application/x-demo", "", "preview");
    CHECK(demo && demo->id == "es.example.demo", "third-party plugin found by MIME");
    CHECK(reg.find("application/octet-stream", "demo", "viewer") == demo, "found by extension");
    CHECK(demo && demo->limits.memoryMb == 4096 && demo->limits.timeoutMs == 1500, "limits are clamped to Files' maximum");
    CHECK(demo && demo->toolbar.size() == 1 && demo->toolbar[0].shortcut == "Ctrl+Plus", "toolbar declared");
    CHECK(reg.find("application/x-demo", "", "edit") == nullptr, "capability not declared is not offered");
    CHECK(problems.size() >= 5, "five broken manifests are rejected");
    for (const auto& p : problems) std::printf("      %s\n", p.c_str());
    std::printf("%s", reg.describe().c_str());

    DocumentSession s(*demo);
    auto info = s.open(root + "/a.demo");
    CHECK(info.ok && info.pages == 2 && info.sizes.size() == 2, "open through the sandboxed helper");
    json::Value rq = json::Value::object();
    rq.set("op", "render");
    auto r = s.call(rq);
    CHECK(r["ok"].boolean() && fs::exists(r["file"].str()), "render writes a file in the scratch folder");
    rq = json::Value::object();
    rq.set("op", "evil");
    r = s.call(rq);
    CHECK(!r["ok"].boolean(), "a file outside the scratch folder is refused");
    s.shutdown();

    DocumentSession c(*demo);
    auto crashed = c.open(root + "/x.crash");
    CHECK(!crashed.ok && !crashed.error.empty(), "a crashing helper gives an error, not a crash");
    auto after = c.open(root + "/a.demo");
    CHECK(after.ok, "the session recovers on the next open");
    DocumentSession sl(*demo);
    auto t0 = std::chrono::steady_clock::now();
    auto slow = sl.open(root + "/x.slow");
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK(!slow.ok && ms < 4000, "a helper that never answers is cut off at the timeout");

    fs::remove_all(root);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
