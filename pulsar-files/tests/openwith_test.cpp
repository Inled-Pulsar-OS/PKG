// "Open With" and the viewers: Files' two viewer desktop entries must show up for the types they open, only for those,
// must not become anybody's default by themselves, must start `pulsar-files --viewer <file>`, and must list the same
// types as the built-in plugins. A fake XDG tree stands in for the machine: nothing is launched.
// usage: openwith_test <source data dir with the .desktop files>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "../applications.hpp"
#include "../plugin.hpp"

namespace fs = std::filesystem;
using namespace finder;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); }
static int count(const std::vector<std::string>& v, const std::string& id) { return static_cast<int>(std::count(v.begin(), v.end(), id)); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const fs::path src = argv[1], root = fs::temp_directory_path() / ("openwith-" + std::to_string(::getpid()));
    fs::create_directories(root / "share/applications");
    fs::create_directories(root / "home/.config");
    fs::create_directories(root / "files");
    for (const char* n : {"pulsar-files-viewer-pdf.desktop", "pulsar-files-viewer-image.desktop"}) fs::copy_file(src / n, root / "share/applications" / n);
    auto write = [&](const std::string& name, const std::string& text) { std::ofstream(root / "share/applications" / name) << text; };
    write("evince.desktop", "[Desktop Entry]\nType=Application\nName=Evince\nExec=evince %U\nMimeType=application/pdf;\n");
    write("gimp.desktop", "[Desktop Entry]\nType=Application\nName=Gimp\nExec=gimp %U\nMimeType=image/png;image/jpeg;image/webp;\n");
    write("editor.desktop", "[Desktop Entry]\nType=Application\nName=Editor\nExec=editor %F\nMimeType=text/plain;\n");
    for (const char* f : {"a.pdf", "b.png", "c.jpg", "d.webp", "e.txt"}) std::ofstream(root / "files" / f) << "x";
    setenv("XDG_DATA_HOME", (root / "home/.local/share").c_str(), 1);
    setenv("XDG_DATA_DIRS", (root / "share").c_str(), 1);
    setenv("XDG_CONFIG_HOME", (root / "home/.config").c_str(), 1);
    setenv("XDG_CONFIG_DIRS", (root / "none").c_str(), 1);
    setenv("HOME", (root / "home").c_str(), 1);
    setenv("LC_ALL", "es_ES.UTF-8", 1);
    classifyInProcessOnly(true);

    const std::string pdfV = "pulsar-files-viewer-pdf.desktop", imgV = "pulsar-files-viewer-image.desktop";
    const std::string a = (root / "files/a.pdf").string(), b = (root / "files/b.png").string(), c = (root / "files/c.jpg").string(),
                      d = (root / "files/d.webp").string(), e = (root / "files/e.txt").string();

    // Offered for the right types, once each.
    auto forPdf = applicationsFor(a);
    CHECK(count(forPdf, pdfV) == 1 && has(forPdf, "evince.desktop"));
    CHECK(!has(forPdf, imgV));
    for (const auto& f : {b, c}) { auto l = applicationsFor(f); CHECK(count(l, imgV) == 1 && has(l, "gimp.desktop") && !has(l, pdfV)); }
    // Never as "something similar" (a WebP or a text file) nor in the "Other Applications" list.
    for (const auto& f : {d, e, a, b}) {
        auto o = otherApplicationsFor(f);
        auto r = applicationsFor(f);
        const bool pdfOk = f == a, imgOk = f == b;
        CHECK(has(o, pdfV) == false && has(o, imgV) == false);
        CHECK(has(r, pdfV) == pdfOk && has(r, imgV) == imgOk);
    }
    CHECK(has(otherApplicationsFor(e), "gimp.desktop"));  // (sanity) ordinary entries still show up there

    // They are not the default until the user says so, and never replace an existing choice.
    CHECK(defaultApplicationId(a).empty());
    CHECK(setDefaultApplication(a, "evince.desktop") && defaultApplicationId(a) == "evince.desktop");
    CHECK(has(applicationsFor(a), pdfV) && defaultApplicationId(a) == "evince.desktop");
    CHECK(defaultApplicationProblem(a, pdfV).empty() && setDefaultApplication(a, pdfV) && defaultApplicationId(a) == pdfV);
    CHECK(!defaultApplicationProblem(e, pdfV).empty());  // cannot be made the default for text
    CHECK(!setDefaultApplication(e, pdfV));
    CHECK(setDefaultApplication(a, "") && defaultApplicationId(a).empty());

    // Starting it: the viewer in a separate process on that file (the path with a space stays one argument).
    std::vector<std::string> argvOut;
    std::string err;
    const std::string spaced = (root / "files/with space.pdf").string();
    CHECK(launchCommand(pdfV, spaced, &argvOut, &err) == "pulsar-files" && argvOut.size() == 3 && argvOut[1] == "--viewer" && argvOut[2] == spaced);

    // Names in the active language.
    CHECK(applicationDisplayName(pdfV) == "Visor de PDF" && applicationDisplayName(imgV) == "Visor de imágenes");

    // The entries list what the built-in plugins handle.
    setenv("PULSAR_FILES_LIBEXEC", (root / "none").c_str(), 1);
    std::vector<std::string> pdfTypes, imgTypes;
    for (const auto& p : PluginRegistry::instance().all()) {
        if (p.id == "es.inled.files.pdf") pdfTypes = p.mime;
        if (p.id == "es.inled.files.image") imgTypes = p.mime;
    }
    auto mimes = [&](const std::string& file) {
        std::vector<std::string> out;
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);) if (line.rfind("MimeType=", 0) == 0) {
            std::string v = line.substr(9), t;
            for (char ch : v + ";") { if (ch == ';') { if (!t.empty()) out.push_back(t); t.clear(); } else t += ch; }
        }
        return out;
    };
    auto sorted = [](std::vector<std::string> v) { std::sort(v.begin(), v.end()); return v; };
    CHECK(!pdfTypes.empty() && sorted(mimes(src / "pulsar-files-viewer-pdf.desktop")) == sorted(pdfTypes));
    CHECK(!imgTypes.empty() && sorted(mimes(src / "pulsar-files-viewer-image.desktop")) == sorted(imgTypes));

    std::error_code ec;
    fs::remove_all(root, ec);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
