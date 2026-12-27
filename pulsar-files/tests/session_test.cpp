// The real PDF and image helpers driven through DocumentSession, i.e. inside the sandbox (no sockets, landlock).
// usage: session_test <testdata dir>   (PULSAR_FILES_LIBEXEC must point at the build dir)
#include "../plugin.hpp"
#include "../tools/rgba_file.hpp"

#include <cstdio>
#include <filesystem>

using namespace finder;
static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s (%d)\n", msg, __LINE__); ++failures; } else std::printf("ok:   %s\n", msg); } while (0)

int main(int argc, char** argv) {
    const std::string data = argc > 1 ? argv[1] : ".";
    auto& reg = PluginRegistry::instance();
    const PluginInfo* pdf = reg.find("application/pdf", "pdf", "viewer");
    const PluginInfo* img = reg.find("image/jpeg", "jpg", "viewer");
    CHECK(pdf && img, "PDF and image plugins are registered");
    if (!pdf || !img) return 1;
    {
        DocumentSession s(*pdf);
        auto info = s.open(data + "/text3.pdf");
        CHECK(info.ok && info.pages == 3 && info.hasText, "PDF opens in the sandbox");
        json::Value r = json::Value::object();
        r.set("op", "render"); r.set("page", 0); r.set("scale", 1.5);
        auto rep = s.call(r);
        int w = 0, h = 0; std::vector<std::uint8_t> px;
        CHECK(rep["ok"].boolean() && readRgbaFile(rep["file"].str(), &w, &h, &px) && w == 893, "page renders to an RGBA file (poppler inside the sandbox)");
        if (!rep["ok"].boolean()) std::printf("      error: %s\n", rep["error"].str().c_str());
        r = json::Value::object(); r.set("op", "text"); r.set("page", 0);
        rep = s.call(r);
        CHECK(rep["ok"].boolean() && rep["words"].size() > 10, "text layer comes back");
    }
    {
        DocumentSession s(*img);
        auto info = s.open(data + "/exif.jpg");
        CHECK(info.ok && info.metadata["camera"].str() == "PulsarCam PC-1", "image opens and EXIF is read");
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
