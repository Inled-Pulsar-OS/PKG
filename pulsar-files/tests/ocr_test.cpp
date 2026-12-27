// TextLayer selection/search logic and OCR on a generated image with known text.
#include "../ocr.hpp"
#include "../text_layer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

using namespace finder;
static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s (%d)\n", msg, __LINE__); ++failures; } else std::printf("ok:   %s\n", msg); } while (0)

static std::string lower(std::string s) { std::transform(s.begin(), s.end(), s.begin(), ::tolower); return s; }

int main(int argc, char** argv) {
    // --- text layer ---
    std::vector<TextWord> w;
    auto add = [&](const char* t, float x, float y, int line, int block) { w.push_back({t, x, y, 0.08f, 0.03f, line, block, 100}); };
    add("Hello", 0.1f, 0.1f, 0, 0); add("brave", 0.2f, 0.1f, 0, 0); add("world", 0.3f, 0.1f, 0, 0);
    add("Año", 0.1f, 0.2f, 1, 0); add("nuevo", 0.2f, 0.2f, 1, 0);
    add("Second", 0.1f, 0.4f, 2, 1); add("block", 0.2f, 0.4f, 2, 1);
    TextLayer t(w);
    CHECK(t.wordAt(0.22f, 0.11f) == 1, "point over a word finds it");
    CHECK(t.wordAt(0.9f, 0.9f) == -1, "empty area finds nothing");
    CHECK(t.nearestWord(0.9f, 0.9f) >= 0, "nearest word always exists");
    t.beginSelection(1); t.extendSelection(3);
    CHECK(t.selectedText() == "brave world\nAño", "drag selection across lines joins with newline");
    t.beginSelection(4); t.extendSelection(0);
    CHECK(t.selectionFirst() == 0 && t.selectionLast() == 4, "backwards drag normalises the range");
    t.selectLine(2);
    CHECK(t.selectedText() == "Hello brave world", "line selection");
    t.selectAll();
    CHECK(t.selectedText() == "Hello brave world\nAño nuevo\n\nSecond block", "select all keeps lines and blocks");
    t.beginSelection(0); t.extendSelection(2);
    CHECK(t.selectionRects().size() == 1 && t.selectionRects()[0].w > 0.25f, "one merged rect per line");
    CHECK(t.find("ANO NUEVO").size() == 1 && t.find("ano nuevo")[0].first == 3, "search ignores case and accents, spans words");
    CHECK(t.find("zzz").empty(), "no match");
    CHECK(t.find("o").size() >= 3, "multiple matches");

    // --- TSV parser ---
    const std::string tsv = "level\tpage_num\tblock_num\tpar_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n"
                            "1\t1\t0\t0\t0\t0\t0\t0\t1000\t500\t-1\t\n"
                            "5\t1\t1\t1\t1\t1\t100\t50\t200\t40\t96.5\tHello\n"
                            "5\t1\t1\t1\t1\t2\t320\t50\t100\t40\t90\tworld\n"
                            "5\t1\t2\t1\t1\t1\t100\t300\t100\t40\t88\tbelow\n"
                            "5\t1\t2\t1\t1\t2\t300\t300\t100\t40\t-1\t\n";
    auto words = ocr::parseTsv(tsv, 1000, 500);
    CHECK(words.size() == 3 && words[0].text == "Hello" && words[0].x == 0.1f && words[0].w == 0.2f && words[0].y == 0.1f, "TSV words normalised");
    CHECK(words[0].line == words[1].line && words[2].block != words[0].block, "TSV line and block ids");

    // --- language choice ---
    const std::vector<std::string> inst = {"eng", "spa", "deu"};
    CHECK(ocr::languagesFor("es_ES.UTF-8", "", inst) == (std::vector<std::string>{"spa", "eng"}), "Spanish locale: spa then eng");
    CHECK(ocr::languagesFor("fr_FR.UTF-8", "", inst) == (std::vector<std::string>{"eng"}), "French not installed: eng only");
    CHECK(ocr::languagesFor("es_ES", "deu+spa", inst) == (std::vector<std::string>{"deu", "spa"}), "user override wins");
    CHECK(ocr::languagesFor("ja_JP", "", {"afr"}) == (std::vector<std::string>{"afr"}), "something installed beats nothing");
    CHECK(ocr::tesseractCodeFor("zh_TW.UTF-8") == "chi_tra" && ocr::tesseractCodeFor("pt_BR") == "por", "locale codes");

    // --- real OCR on a generated image (argv[1] = ocr.png) ---
    if (argc > 1) {
        setenv("XDG_CACHE_HOME", "/tmp/files-ocr-test-cache", 1);
        std::filesystem::remove_all("/tmp/files-ocr-test-cache");
        const auto installed = ocr::installedLanguages();
        std::printf("installed tesseract languages:");
        for (auto& l : installed) std::printf(" %s", l.c_str());
        std::printf("\n");
        const auto langs = ocr::languagesFor("en_US.UTF-8", "", installed);
        CHECK(!langs.empty(), "tesseract has at least one language");
        char tmpl[] = "/tmp/files-ocr-XXXXXX";
        const std::string scratch = mkdtemp(tmpl);
        auto r = ocr::recognise(argv[1], 1240, 1754, langs, ocr::hashFile(argv[1]), scratch);
        CHECK(r.ok && !r.cached, "OCR runs in the sandbox");
        TextLayer layer(r.words);
        const std::string got = lower(layer.allText());
        std::printf("recognised (%s):\n%s\n", r.languages.c_str(), layer.allText().c_str());
        int hit = 0;
        const char* expect[] = {"the", "quick", "brown", "fox", "jumps", "over", "lazy", "dog", "invoice", "number", "20481"};
        for (auto e : expect) if (got.find(e) != std::string::npos) ++hit;
        CHECK(hit >= 8, "at least 8 of 11 known words recognised");
        CHECK(got.find("20481") != std::string::npos, "digits recognised exactly");
        CHECK(!layer.find("fox").empty(), "recognised text is searchable");
        const auto fox = layer.find("fox");
        if (!fox.empty()) {
            const auto rects = layer.rectsFor(fox[0].first, fox[0].last);
            // The word sits on the first text row (y = 180..230 of 1754) near x = 120 + ... : box must be there.
            CHECK(!rects.empty() && rects[0].y > 0.08f && rects[0].y < 0.14f && rects[0].x > 0.3f, "word box lies where the word was drawn");
        }
        auto again = ocr::recognise(argv[1], 1240, 1754, langs, ocr::hashFile(argv[1]), scratch);
        CHECK(again.ok && again.cached && again.words.size() == r.words.size(), "second run comes from the cache");
        std::filesystem::remove_all(scratch);
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
