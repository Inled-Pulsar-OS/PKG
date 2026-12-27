// Every tooltip of the viewers and of Quick Look has a Spanish translation, and a shortcut where it has one.
// Run twice (see CMakeLists): `tips_test dump <file>` in English, then `tips_test compare <file>` with UIKIT_LANGUAGE=es.
#include <cstdio>
#include <fstream>
#include <string>

#include "../viewer_tips.hpp"

using finder::Tip;

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::string mode = argv[1], file = argv[2];
    const int n = static_cast<int>(Tip::Count);
    if (mode == "dump") {
        std::ofstream out(file);
        for (int i = 0; i < n; ++i) out << finder::tipText(static_cast<Tip>(i)) << "\n";
        return 0;
    }
    std::ifstream in(file);
    int failures = 0;
    for (int i = 0; i < n; ++i) {
        std::string en;
        std::getline(in, en);
        const std::string es = finder::tipText(static_cast<Tip>(i));
        // The text before the first " (" is the description; the shortcut in parentheses must survive translation.
        auto head = [](const std::string& s) { return s.substr(0, s.find(" (")); };
        auto tail = [](const std::string& s) { const auto at = s.rfind(" ("); return at == std::string::npos ? std::string() : s.substr(at); };
        const bool shortcutKept = en.find("(Ctrl") == std::string::npos && en.find("(F5") == std::string::npos && en.find("(Esc") == std::string::npos &&
                                  en.find("(Page") == std::string::npos ? true : tail(es).find('(') != std::string::npos;
        if (en.empty() || es.empty() || head(en) == head(es) || !shortcutKept) {
            std::printf("FAIL tip %d: \"%s\" -> \"%s\"\n", i, en.c_str(), es.c_str());
            ++failures;
        }
    }
    std::printf(failures ? "%d FAILED\n" : "all %d tooltips translated\n", failures ? failures : n);
    return failures ? 1 : 0;
}
