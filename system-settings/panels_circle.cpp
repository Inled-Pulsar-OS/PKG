// Draw to Search and Shake to find: the settings of the pulsar-circle-to-search extension (schema org.gnome.shell.extensions.shotzy),
// the same keys its own preferences window and the extension read, so a change here applies immediately.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <set>

#include "glib_support.hpp"
#include "panels.hpp"
#include "ui.hpp"

using namespace uikit;
namespace fs = std::filesystem;

namespace {

constexpr const char* kSchema = "org.gnome.shell.extensions.shotzy";
constexpr const char* kExtensionUuid = "pulsar-circle-to-search@inled.es";
constexpr const char* kTessdata = "/usr/share/tessdata";

// Tesseract language codes of the data files that are installed (osd is not a language).
std::vector<std::string> installedOcrLanguages() {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(kTessdata, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const auto name = entry.path().filename().string();
        constexpr std::string_view kSuffix = ".traineddata";
        if (name.size() <= kSuffix.size() || name.compare(name.size() - kSuffix.size(), kSuffix.size(), kSuffix) != 0) continue;
        const auto code = name.substr(0, name.size() - kSuffix.size());
        if (code == "osd") continue;
        out.push_back(code);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Language names are shown in their own language, like the language picker of the system.
std::string languageName(const std::string& code) {
    static const std::pair<const char*, const char*> kNames[] = {
        {"eng", "English"},   {"spa", "Español"},     {"fra", "Français"},   {"deu", "Deutsch"},
        {"ita", "Italiano"},  {"por", "Português"},   {"rus", "Русский"},    {"jpn", "日本語"},
        {"chi_sim", "简体中文"}, {"chi_tra", "繁體中文"}, {"kor", "한국어"},       {"ara", "العربية"},
        {"nld", "Nederlands"}, {"pol", "Polski"},     {"tur", "Türkçe"},     {"ukr", "Українська"},
        {"cat", "Català"},    {"swe", "Svenska"},     {"hin", "हिन्दी"},        {"afr", "Afrikaans"},
    };
    for (const auto& [c, n] : kNames) {
        if (code == c) return n;
    }
    return code;
}

Element languagesSection() {
    const gx::Key key(kSchema, "ocr-languages");
    const auto installed = installedOcrLanguages();
    if (installed.empty()) {
        return ui::section("Text recognition languages",
                           {ui::infoRow("Languages", uikit::i18n::tr("None installed"))},
                           uikit::i18n::tr("Install Tesseract language data (tesseract-data-*) to recognise more languages."));
    }
    std::vector<Element> rows;
    const auto selected = key.getStrv();
    const std::set<std::string> current(selected.begin(), selected.end());
    for (const auto& code : installed) {
        auto toggle = Toggle("", current.count(code) > 0);
        toggle.onChange([key, code](bool on) {
            auto list = key.getStrv();
            list.erase(std::remove(list.begin(), list.end(), code), list.end());
            if (on) list.push_back(code);
            if (list.empty()) list.push_back("eng");  // the OCR needs at least one language
            key.setStrv(list);
        });
        rows.push_back(FormRow(languageName(code), toggle));
    }
    return ui::section("Text recognition languages", rows,
                       uikit::i18n::tr("The text in the selection is read with every language that is on."));
}

}  // namespace

Element circlePanel(Context&) {
    const gx::Key shake(kSchema, "shake-enabled");
    std::vector<Element> general;

    bool active = false;
    const auto enabled = gx::runSync({"/bin/sh", "-c", "gsettings get org.gnome.shell enabled-extensions 2>/dev/null"});
    if (enabled.out.find(kExtensionUuid) != std::string::npos) active = true;
    auto extToggle = Toggle("", active);
    extToggle.onChange([](bool on) {
        gx::run({"gnome-extensions", on ? "enable" : "disable", kExtensionUuid});
    });
    general.push_back(FormRow("Draw to Search", extToggle,
                              uikit::i18n::tr("Select anything on the screen to search it or copy its text")));
    general.push_back(ui::toggleRow("Draw circles to search", gx::Key(kSchema, "draw-enabled"),
                                    uikit::i18n::tr("Draw circles with the pointer several times in a row to open the search overlay")));
    general.push_back(ui::sliderRow("Circles needed", gx::Key(kSchema, "draw-circles"), 2, 4, 1,
                                    uikit::i18n::tr("More circles in a row mean fewer accidental openings")));
    general.push_back(ui::toggleRow("Ignore in full screen", gx::Key(kSchema, "draw-ignore-fullscreen"),
                                    uikit::i18n::tr("Do not open the overlay over a game or a video in full screen")));

    std::vector<Element> find;
    find.push_back(ui::toggleRow("Shake to find the cursor", shake,
                                 uikit::i18n::tr("Shake the pointer quickly and the cursor grows for a moment")));
    find.push_back(ui::sliderRow("Shake sensitivity", gx::Key(kSchema, "shake-sensitivity"), 1, 10, 1,
                                 uikit::i18n::tr("Higher values react to a smaller movement")));
    find.push_back(ui::sliderValueRow(uikit::i18n::tr("Cursor size"), gx::Key(kSchema, "shake-size"), 1.5f, 5.0f, 0.5f,
                                      [](float v) {
                                          char buf[16];
                                          std::snprintf(buf, sizeof buf, "%.1fx", static_cast<double>(v));
                                          return std::string(buf);
                                      },
                                      uikit::i18n::tr("How much bigger the cursor gets while you shake it")));

    std::vector<Element> search;
    search.push_back(ui::pickerRow("Search engine", gx::Key(kSchema, "search-engine"),
                                   {{"Google", "google"}, {"Bing", "bing"}, {"DuckDuckGo", "duckduckgo"}, {"Kagi", "kagi"}},
                                   uikit::i18n::tr("Used to look up the text you recognise")));
    search.push_back(ui::toggleRow("Google Lens button", gx::Key(kSchema, "show-google-lens-button"),
                                   uikit::i18n::tr("Show the button that searches the selected image with Google Lens")));
    search.push_back(ui::toggleRow("QR code button", gx::Key(kSchema, "show-qr-button"),
                                   uikit::i18n::tr("Show the button that reads QR codes in the selection")));
    search.push_back(ui::toggleRow("Close after copying text", gx::Key(kSchema, "close-after-copy"),
                                   uikit::i18n::tr("Leave the overlay as soon as the text is copied")));

    std::vector<Element> ocr;
    ocr.push_back(ui::toggleRow("Highlight text", gx::Key(kSchema, "ocr-enabled"),
                                uikit::i18n::tr("Recognise the text on the screen and highlight it")));
    ocr.push_back(ui::sliderValueRow(uikit::i18n::tr("Minimum confidence"), gx::Key(kSchema, "selection-confidence"), 0, 100, 1,
                                     [](float v) { return std::to_string(static_cast<int>(v)) + " %"; },
                                     uikit::i18n::tr("Text recognised with less certainty than this is ignored")));
    ocr.push_back(ui::sliderValueRow(uikit::i18n::tr("Maximum image size"), gx::Key(kSchema, "selection-max-edge"), 800, 4800, 100,
                                     [](float v) { return std::to_string(static_cast<int>(v)) + " px"; },
                                     uikit::i18n::tr("Larger selections are scaled down: faster, but less exact")));

    std::vector<Element> look;
    look.push_back(ui::sliderValueRow(uikit::i18n::tr("Padding"), gx::Key(kSchema, "highlight-padding"), 0, 12, 1,
                                      [](float v) { return std::to_string(static_cast<int>(v)) + " px"; }));
    look.push_back(ui::sliderValueRow(uikit::i18n::tr("Corner radius"), gx::Key(kSchema, "highlight-radius"), 0, 20, 1,
                                      [](float v) { return std::to_string(static_cast<int>(v)) + " px"; }));
    look.push_back(ui::sliderValueRow(uikit::i18n::tr("Border width"), gx::Key(kSchema, "highlight-border-width"), 0.5f, 4.0f, 0.25f,
                                      [](float v) {
                                          char buf[16];
                                          std::snprintf(buf, sizeof buf, "%.2f px", static_cast<double>(v));
                                          return std::string(buf);
                                      }));
    look.push_back(ui::sliderValueRow(uikit::i18n::tr("Shadow"), gx::Key(kSchema, "highlight-shadow-opacity"), 0, 1, 0.02f,
                                      [](float v) { return std::to_string(static_cast<int>(v * 100 + 0.5f)) + " %"; }));
    auto prefs = Button("Configure…");
    prefs.onClick([] { gx::run({"gnome-extensions", "prefs", kExtensionUuid}); });
    look.push_back(FormRow("Highlight colors", prefs, uikit::i18n::tr("Fill and border colors are in the extension's preferences")));

    return ui::page({ui::section("", general), ui::section("Find the cursor", find), ui::section("Search", search), ui::section("Text recognition", ocr),
                     languagesSection(), ui::section("Highlight", look)});
}
