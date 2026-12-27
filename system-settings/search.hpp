// Settings search: what a panel declares (Row), the index built from those declarations (Index) and the matcher.
//
// Every panel declares the settings a person may look for next to (or in) its own source file:
//
//     static const search::Registrar kSearch{
//         PX("firewall", "Block unwanted connections", "firewall, ports, security"),
//         SX("firewall", "Rules", "Block incoming connections", "Refuse every connection that wasn't requested",
//            "deny, drop, ufw, nftables"),
//     };
//
// The strings are English source text: they are extracted by `pulsar-i18n` (domain pulsar-uikit) and translated at
// run time, and the search looks at the active language and at English. `anchor` (default: the title) is the
// source text of the label of the row to scroll to; tests check that it is present in the panel's sources.
//
// This header has no dependency on uikit, so the matcher can be tested on its own.
#pragma once

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace search {

/// One searchable setting, as declared by a panel (English source text).
struct Row {
    const char* panel;        ///< panel id (panels.cpp)
    const char* section;      ///< heading of the card the row sits in, "" if none
    const char* title;        ///< the row's title; nullptr = the panel itself (PX)
    const char* description;  ///< what it does, one short sentence; may be ""
    const char* keywords;     ///< comma separated synonyms and related words; may be ""
    const char* anchor;       ///< source text of the label to scroll to; nullptr = title (section when title is the panel)
};

/// Row of a panel: PX(panel, description, keywords). The panel's own title is used.
#define PX(panel, description, keywords) ::search::Row{panel, "", nullptr, description, keywords, nullptr}
/// Setting inside a panel: SX(panel, section, title, description, keywords).
#define SX(panel, section, title, description, keywords) ::search::Row{panel, section, title, description, keywords, nullptr}
/// Same, scrolling to a label whose text differs from the title.
#define SXA(panel, section, title, description, keywords, anchor) \
    ::search::Row{panel, section, title, description, keywords, anchor}

/// Adds rows to the process-wide declaration list (static initialisation, so each panel file registers its own).
struct Registrar {
    Registrar(std::initializer_list<Row> rows);
};
const std::vector<Row>& declared();

/// A row prepared for matching: display text in the active language plus the English source.
struct Entry {
    std::string id;       ///< "<panel>/<slug of the title>", stable (used by --row)
    std::string panel;
    bool isPanel = false;
    std::string title, section, description, keywords;         ///< active language
    std::string titleEn, sectionEn, descriptionEn, keywordsEn;  ///< source
    std::string panelTitle;                                      ///< active language
    std::string anchor;                                          ///< English source of the label to scroll to
    // Search data (folded words), filled by Index::build.
    struct Field {
        std::vector<std::string> phrases;  ///< folded text, one per language (or per keyword)
        std::vector<std::string> joined;   ///< the same without separators ("wifi" for "Wi-Fi")
        std::vector<std::string> words;
    };
    Field fTitle, fPath, fKeywords, fDescription;  ///< both languages in one field
};

struct Span {
    std::size_t begin = 0, end = 0;  ///< byte range in the display string
};

struct Hit {
    const Entry* entry = nullptr;
    int score = 0;
    std::vector<Span> titleSpans, descriptionSpans, pathSpans;
};

/// Hits of one panel; the best score orders the groups.
struct Group {
    std::string panel;
    int score = 0;
    std::vector<Hit> hits;
};

struct Limits {
    std::size_t perPanel = 6;
    std::size_t total = 40;
};

using Translate = std::function<std::string(std::string_view)>;
using PanelTitle = std::function<std::string(const std::string& panelId)>;  ///< English title of a panel, "" if unknown

class Index {
public:
    /// Builds the index from `rows`. `tr` translates English source to the active language (identity when empty);
    /// `panelTitle` gives the English panel titles.
    static Index build(const std::vector<Row>& rows, const PanelTitle& panelTitle, const Translate& tr = {});

    [[nodiscard]] const std::vector<Entry>& entries() const { return m_entries; }
    [[nodiscard]] const Entry* find(const std::string& id) const;
    [[nodiscard]] const Entry* find(const std::string& panel, const std::string& rowId) const;

    /// Ranked results grouped by panel; empty query -> no results.
    [[nodiscard]] std::vector<Group> search(std::string_view query, const Limits& limits = {}) const;
    /// Every hit, best first (no grouping or limits): for tests and the CLI.
    [[nodiscard]] std::vector<Hit> rank(std::string_view query) const;

private:
    std::vector<Entry> m_entries;
};

// Text helpers (exposed for tests) -------------------------------------------------------------------------------

/// Lower case, accents removed (á->a, ñ->n, ü->u): UTF-8 in, UTF-8 out.
std::string fold(std::string_view text);
/// Folded words of `text` (letters and digits).
std::vector<std::string> words(std::string_view text);
/// True when a and b differ by at most one insertion, deletion, substitution or swap of adjacent letters.
bool withinOneEdit(std::string_view a, std::string_view b);
/// Byte ranges of `text` that match the words of `query` (prefix, substring or one typo), for highlighting.
std::vector<Span> highlight(std::string_view text, std::string_view query);
/// "Night Light" -> "night-light".
std::string slug(std::string_view text);

}  // namespace search
