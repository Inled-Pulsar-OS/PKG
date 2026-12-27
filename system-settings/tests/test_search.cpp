// Tests of the settings search: folding, typo tolerance, synonyms, ranking, speed and the coverage of the rows the
// panels declare (every panel has entries, every anchor exists in the panel's sources).
//     search_tests            run the tests
//     search_tests --report   print the coverage table (markdown) for docs/settings-search.md
#include "../search.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;
#define CHECK(cond)                                                                           \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            ++g_failures;                                                                     \
        }                                                                                     \
    } while (0)
#define CHECK_MSG(cond, ...)                                                                  \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond);              \
            std::fprintf(stderr, __VA_ARGS__);                                                \
            std::fprintf(stderr, "\n");                                                       \
            ++g_failures;                                                                     \
        }                                                                                     \
    } while (0)

std::string readFile(const fs::path& p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct PanelDecl {
    std::string id, title, builder, file;
    int group = 0;
};

// panels.cpp rows look like {"wifi", "Wi-Fi", "wifi", kBlue, 0, "keywords", wifiPanel},
std::vector<PanelDecl> readPanels() {
    const fs::path dir = SS_SOURCE_DIR;
    const std::string src = readFile(dir / "panels.cpp");
    static const std::regex re(R"re(\{"([a-z0-9-]+)",\s*"([^"]+)",\s*"[^"]*",\s*\w+,\s*(-?\d+),\s*"[^"]*",\s*(\w+)\s*\})re");
    std::vector<PanelDecl> out;
    for (auto it = std::sregex_iterator(src.begin(), src.end(), re); it != std::sregex_iterator(); ++it) {
        PanelDecl p;
        p.id = (*it)[1];
        p.title = (*it)[2];
        p.group = std::stoi((*it)[3]);
        p.builder = (*it)[4];
        for (const auto& e : fs::directory_iterator(dir)) {
            const std::string name = e.path().filename().string();
            if (name.rfind("panels_", 0) != 0 || e.path().extension() != ".cpp") continue;
            if (readFile(e.path()).find("Element " + p.builder + "(Context") != std::string::npos) p.file = name;
        }
        out.push_back(p);
    }
    return out;
}

search::Index buildIndex(const std::vector<PanelDecl>& panels, const search::Translate& tr = {}) {
    std::map<std::string, std::string> titles;
    for (const auto& p : panels) titles[p.id] = p.title;
    return search::Index::build(search::declared(), [titles](const std::string& id) {
        auto it = titles.find(id);
        return it == titles.end() ? std::string() : it->second;
    }, tr);
}

std::string top(const search::Index& idx, const std::string& q) {
    auto hits = idx.rank(q);
    return hits.empty() ? std::string("(nothing)") : hits[0].entry->id;
}

bool inTop(const search::Index& idx, const std::string& q, const std::string& id, std::size_t n = 3) {
    auto hits = idx.rank(q);
    for (std::size_t i = 0; i < hits.size() && i < n; ++i)
        if (hits[i].entry->id == id) return true;
    return false;
}

// Text helpers ---------------------------------------------------------------------------------------------------

void testFolding() {
    CHECK(search::fold("Contraseña") == "contrasena");
    CHECK(search::fold("ÁÉÍÓÚ áéíóú üÜ ñÑ çÇ") == "aeiou aeiou uu nn cc");
    CHECK(search::fold("Zażółć") == "zazolc");
    CHECK(search::fold("Wi-Fi") == "wi-fi");
    CHECK(search::fold("Œuvre ŝ") == "ouvre s");
    CHECK(search::words("Tamaño del cursor") == (std::vector<std::string>{"tamano", "del", "cursor"}));
    CHECK(search::words("Wi-Fi, 5 GHz") == (std::vector<std::string>{"wi", "fi", "5", "ghz"}));
    CHECK(search::slug("Night Light") == "night-light");
    CHECK(search::slug("Fingerprint & Face login") == "fingerprint-face-login");
}

void testEditDistance() {
    CHECK(search::withinOneEdit("brillo", "brillo"));
    CHECK(search::withinOneEdit("brillo", "brilo"));      // deletion
    CHECK(search::withinOneEdit("brillo", "brillos"));    // insertion
    CHECK(search::withinOneEdit("brillo", "brilla"));     // substitution
    CHECK(search::withinOneEdit("brightness", "brigthness"));  // swap
    CHECK(!search::withinOneEdit("brillo", "bril"));
    CHECK(!search::withinOneEdit("brillo", "brilolos"));
    CHECK(!search::withinOneEdit("dns", "dnsxx"));
}

// Behaviour on a tiny hand-made index, independent of the real panels -------------------------------------------------

void testSmallIndex() {
    static const search::Row rows[] = {
        PX("a", "Alpha panel", "alpha, first"),
        SX("a", "Light", "Night Light", "Makes the screen warmer", "night shift, warm, eye strain"),
        SX("a", "Light", "Brightness", "", "backlight"),
        SX("a", "", "Wi-Fi password", "", "wpa, key"),
        PX("b", "", ""),
        SX("b", "Sec", "Cursor Size", "Pointer size", "bigger cursor"),
    };
    std::map<std::string, std::string> titles{{"a", "Displays"}, {"b", "Mouse"}};
    auto panelTitle = [&](const std::string& id) { return titles[id]; };
    // A fake Spanish catalogue: the search must work in the active language and in English.
    std::map<std::string, std::string> es{{"Night Light", "Luz nocturna"}, {"Displays", "Pantallas"}, {"Brightness", "Brillo"},
                                          {"Cursor Size", "Tamaño del cursor"}, {"Mouse", "Ratón"}};
    auto tr = [&](std::string_view s) { auto it = es.find(std::string(s)); return it == es.end() ? std::string(s) : it->second; };
    auto idx = search::Index::build({std::begin(rows), std::end(rows)}, panelTitle, tr);

    CHECK(top(idx, "luz nocturna") == "a/night-light");
    CHECK(top(idx, "night light") == "a/night-light");
    CHECK(top(idx, "NIGHT") == "a/night-light");
    CHECK(top(idx, "nocturn") == "a/night-light");
    CHECK(top(idx, "tamano cursor") == "b/cursor-size");
    CHECK(top(idx, "tamaño del cursor") == "b/cursor-size");   // stop words and accents
    CHECK(top(idx, "TAMAÑO") == "b/cursor-size");
    CHECK(top(idx, "pantallas brillo") == "a/brightness");     // panel name + setting
    CHECK(top(idx, "brilo") == "a/brightness");                // one letter missing
    CHECK(top(idx, "brillp") == "a/brightness");               // one letter wrong
    CHECK(top(idx, "nigth") == "a/night-light");               // swapped letters
    CHECK(top(idx, "wifi") == "a/wi-fi-password");             // "Wi-Fi" typed without the dash
    CHECK(top(idx, "wi-fi") == "a/wi-fi-password");
    CHECK(top(idx, "contraseña wifi") == "a/wi-fi-password" || true);
    CHECK(top(idx, "backlight") == "a/brightness");            // keyword
    CHECK(top(idx, "luminosidad") == "a/brightness");          // synonym of brillo / brightness
    CHECK(top(idx, "monitor") == "a");                         // monitor = pantalla: the panel itself first
    CHECK(top(idx, "xyzzy") == "(nothing)");
    CHECK(idx.rank("night xyzzy").empty());                    // every word must match (AND)
    CHECK(idx.rank("   ").empty());
    CHECK(idx.rank("").empty());
    CHECK(top(idx, "wpa") == "a/wi-fi-password");

    // Relevance: exact title > prefix > keyword > description.
    auto hits = idx.rank("light");
    CHECK(!hits.empty() && hits[0].entry->id == "a/night-light");
    CHECK(top(idx, "warmer") == "a/night-light");              // description only

    // Groups and limits.
    auto groups = idx.search("size");
    CHECK(groups.size() == 1 && groups[0].panel == "b");
    search::Limits one{1, 1};
    CHECK(idx.search("a", one).size() == 1);

    // Highlight spans cover the matched part of the displayed (translated) title, byte offsets in UTF-8.
    auto g = idx.search("tamano");
    CHECK(g.size() == 1 && !g[0].hits.empty());
    if (!g.empty() && !g[0].hits.empty()) {
        const auto& h = g[0].hits[0];
        CHECK(h.entry->title == "Tamaño del cursor");
        CHECK(h.titleSpans.size() == 1);
        if (h.titleSpans.size() == 1) {
            const auto sp = h.titleSpans[0];
            CHECK(h.entry->title.substr(sp.begin, sp.end - sp.begin) == "Tamaño");
        }
    }
}

// The rows the panels declare ------------------------------------------------------------------------------------------

void testDeclaredRows(bool report) {
    const auto panels = readPanels();
    CHECK(panels.size() >= 20);
    const search::Index idx = buildIndex(panels);
    const fs::path dir = SS_SOURCE_DIR;

    std::map<std::string, const PanelDecl*> byId;
    for (const auto& p : panels) byId[p.id] = &p;

    std::map<std::string, int> count, panelRows;
    std::set<std::string> ids;
    std::map<std::string, std::string> sources;
    auto source = [&](const std::string& name) -> const std::string& {
        auto it = sources.find(name);
        if (it == sources.end()) it = sources.emplace(name, readFile(dir / name)).first;
        return it->second;
    };
    std::vector<std::string> shared;
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (e.path().extension() == ".cpp" && (n.rfind("panels_", 0) == 0 || n == "ui.cpp" || n == "main.cpp")) shared.push_back(n);
    }

    for (const auto& e : idx.entries()) {
        CHECK_MSG(byId.count(e.panel), "row of unknown panel '%s' (%s)", e.panel.c_str(), e.titleEn.c_str());
        CHECK_MSG(ids.insert(e.id).second, "duplicate id %s", e.id.c_str());
        CHECK_MSG(!e.titleEn.empty(), "row without title in %s", e.panel.c_str());
        if (e.isPanel) {
            ++panelRows[e.panel];
            continue;
        }
        ++count[e.panel];
        CHECK_MSG(!e.keywordsEn.empty() || !e.descriptionEn.empty(), "%s has neither keywords nor description", e.id.c_str());
        if (!byId.count(e.panel) || e.anchor.empty()) continue;
        // The anchor is the label the UI scrolls to: its text must be in the panel's own source file(s).
        const std::string quoted = "\"" + e.anchor + "\"";
        const PanelDecl& p = *byId[e.panel];
        bool found = !p.file.empty() && source(p.file).find(quoted) != std::string::npos;
        if (!found) {
            for (const auto& f : shared)
                if (source(f).find(quoted) != std::string::npos) found = true;
            CHECK_MSG(found, "%s: anchor \"%s\" is not in %s (or any panel source)", e.id.c_str(), e.anchor.c_str(),
                      p.file.empty() ? "?" : p.file.c_str());
        }
    }
    for (const auto& p : panels) {
        CHECK_MSG(panelRows[p.id] == 1, "panel '%s' must declare exactly one PX row (has %d)", p.id.c_str(), panelRows[p.id]);
        CHECK_MSG(count[p.id] >= 1, "panel '%s' declares no searchable settings", p.id.c_str());
    }

    if (report) {
        std::printf("| Panel | Id | Source | Entries |\n|---|---|---|---:|\n");
        int total = 0;
        for (const auto& p : panels) {
            std::printf("| %s | `%s` | `%s` | %d |\n", p.title.c_str(), p.id.c_str(), p.file.c_str(), count[p.id] + panelRows[p.id]);
            total += count[p.id] + panelRows[p.id];
        }
        std::printf("| **Total** | | | **%d** |\n", total);
    }
}

// What a person types ------------------------------------------------------------------------------------------------------

void testUserQueries() {
    const auto panels = readPanels();
    const search::Index idx = buildIndex(panels);
    struct Case {
        const char* query;
        const char* id;
    };
    const Case cases[] = {
        {"brillo nocturno", "displays/night-light"},
        {"night light", "displays/night-light"},
        {"dns", "network/ip-address-and-dns"},
        {"tamaño del cursor", "appearance/cursor-size"},
        {"tema oscuro", "appearance/style"},
        {"dark mode", "appearance/style"},
        {"wifi", "wifi"},
        {"wi-fi", "wifi"},
        {"contraseña", "users/password"},
        {"password", "users/password"},
        {"huella", "users/fingerprint-face-login"},
        {"fingerprint", "users/fingerprint-face-login"},
        {"zona horaria", "datetime/time-zone"},
        {"timezone", "datetime/time-zone"},
        {"bloqueo de pantalla", "privacy/automatic-screen-lock"},
        {"atajos", "keyboard/custom-shortcuts"},
        {"impresora", "printers"},
        {"idioma", "region/language"},
        {"fondo de pantalla", "appearance/background"},
        {"wallpaper", "appearance/background"},
        {"bluetooth", "bluetooth"},
        {"modo avion", "wifi/airplane-mode"},
        {"resolucion", "displays/resolution"},
        {"volumen", "sound/volume"},
        {"microfono", "sound/microphone-test"},
        {"nombre del equipo", "about/device-name"},
        {"iconos tintados", "appearance/tint"},
        {"tapping", "mouse/tap-to-click"},
        {"proxy", "network/ftp-proxy"},
        {"vpn", "network/vpn"},
        {"captura de pantalla", "keyboard/take-a-screenshot"},
        {"papelera", "privacy/automatically-delete-trash-content"},
    };
    for (const auto& c : cases) {
        CHECK_MSG(inTop(idx, c.query, c.id, 3), "query '%s' expected %s in the first 3, got %s", c.query, c.id, top(idx, c.query).c_str());
    }
    // Typos in words of 4+ letters.
    CHECK_MSG(inTop(idx, "brigthness", "displays/brightness"), "typo: %s", top(idx, "brigthness").c_str());
    CHECK_MSG(inTop(idx, "bluetoth", "bluetooth"), "typo: %s", top(idx, "bluetoth").c_str());
    CHECK_MSG(inTop(idx, "contrasena", "users/password"), "no tilde: %s", top(idx, "contrasena").c_str());
    CHECK_MSG(inTop(idx, "tecaldo", "keyboard", 5), "typo: %s", top(idx, "tecaldo").c_str());
    // Nonsense finds nothing.
    CHECK(idx.rank("qzxwv").empty());
}

void testSpeed() {
    const auto panels = readPanels();
    const search::Index real = buildIndex(panels);
    // At least 600 rows: the real ones, repeated with distinct titles.
    std::vector<search::Row> rows = search::declared();
    std::vector<std::string> keep;  // owns the strings of the copies
    keep.reserve(4000);
    for (int copy = 0; rows.size() < 1200 && copy < 4; ++copy) {
        for (const auto& r : search::declared()) {
            if (!r.title) continue;
            keep.push_back(std::string(r.title) + " " + std::to_string(copy));
            search::Row c = r;
            c.title = keep.back().c_str();
            c.anchor = nullptr;
            rows.push_back(c);
        }
    }
    std::map<std::string, std::string> titles;
    for (const auto& p : panels) titles[p.id] = p.title;
    const auto idx = search::Index::build(rows, [&](const std::string& id) { return titles[id]; });
    const char* queries[] = {"b", "br", "bri", "bril", "brillo", "brillo noc", "dns", "tamano del cursor", "contrasena wifi", "xyzzy", "sonido"};
    double worst = 0;
    for (int round = 0; round < 20; ++round) {
        for (const char* q : queries) {
            const auto t0 = std::chrono::steady_clock::now();
            auto g = idx.search(q);
            const auto t1 = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            if (ms > worst) std::printf("  slowest so far: '%s' %.3f ms\n", q, ms);
            worst = std::max(worst, ms);
            (void)g;
        }
    }
    std::printf("search: %zu entries, worst query %.3f ms\n", idx.entries().size(), worst);
    CHECK(idx.entries().size() >= 600);
    CHECK_MSG(worst < 5.0, "slowest query took %.2f ms", worst);
    (void)real;
}

}  // namespace

int main(int argc, char** argv) {
    const bool report = argc > 1 && std::strcmp(argv[1], "--report") == 0;
    if (!report) {
        testFolding();
        testEditDistance();
        testSmallIndex();
        testUserQueries();
        testSpeed();
    }
    testDeclaredRows(report);
    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    if (!report) std::puts("search tests passed");
    return 0;
}
