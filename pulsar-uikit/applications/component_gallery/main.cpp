// UIKit Gallery: every uikit component, live, with its code.
//
//   uikit-gallery                                   open the gallery
//   uikit-gallery --page button                     open on a page
//   uikit-gallery --page button --screenshot b.png  render a page headless, save a PNG and quit
//   uikit-gallery --list-pages | --check            page ids / consistency check (no display needed)
// Screenshot options: --appearance light|dark, --accent <name>, --lang <code>, --size WxH, --bare (page only),
// --no-jelly, --delay <seconds>. See tools/gallery-screenshots.sh.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>

#include "gallery.hpp"
#include "shell.hpp"

using namespace gallery;

namespace {

void usage() {
    std::puts(
        "usage: uikit-gallery [--page <id>] [--screenshot <file.png>] [--appearance light|dark] [--accent <name>]\n                     [--lang <code>] [--size WxH] [--bare] [--no-jelly] [--delay <s>]\n       uikit-gallery --list-pages | --check | --help");
}

int checkPages() {
    int problems = 0;
    std::set<std::string> ids;
    for (const auto& [id, category] : pageIndex()) {
        (void)category;
        if (!ids.insert(id).second) {
            std::fprintf(stderr, "duplicate page id: %s\n", id.c_str());
            ++problems;
        }
        if (id != "home" && !findSnippet(id)) {
            std::fprintf(stderr, "page without snippet: %s\n", id.c_str());
            ++problems;
        }
    }
    for (const auto& s : snippets()) {
        if (!ids.count(s.id)) {
            std::fprintf(stderr, "snippet without page: %s\n", s.id);
            ++problems;
        }
        if (!s.demo && !s.demoWindow) {
            std::fprintf(stderr, "snippet without demo(): %s\n", s.id);
            ++problems;
        }
    }
    std::printf("%zu pages, %zu snippets, %d problem(s)\n", ids.size(), snippets().size(), problems);
    return problems ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "uikit-gallery: %s needs a value\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--page") o.page = value();
        else if (a == "--screenshot") o.screenshot = value();
        else if (a == "--appearance") o.appearance = value();
        else if (a == "--accent") o.accent = value();
        else if (a == "--lang") o.language = value();
        else if (a == "--bare") o.bare = true;
        else if (a == "--no-jelly") o.noJelly = true;
        else if (a == "--delay") o.delay = std::atof(value().c_str());
        else if (a == "--size") {
            const std::string v = value();
            if (std::sscanf(v.c_str(), "%dx%d", &o.width, &o.height) != 2) {
                std::fprintf(stderr, "uikit-gallery: --size expects WxH\n");
                return 2;
            }
        } else if (a == "--list-pages") {
            for (const auto& [id, category] : pageIndex()) std::printf("%s\t%d\n", id.c_str(), static_cast<int>(category));
            return 0;
        } else if (a == "--check") {
            return checkPages();
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        } else {
            std::fprintf(stderr, "uikit-gallery: unknown option %s\n", a.c_str());
            usage();
            return 2;
        }
    }
    o.fromCommandLine = argc > 1;
    return runGallery(o);
}
