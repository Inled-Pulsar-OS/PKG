// Settings search, UI side: the index (active language), the search box, the results page, jumping to a row
// and the command line (`--search`, `--panel <id> --row <id>`). The matcher itself is search.hpp.
#pragma once

#include <uikit/uikit.hpp>
#include <uikit/widgets/text_field.hpp>

#include <functional>
#include <memory>
#include <string>

#include "panels.hpp"
#include "search.hpp"

namespace sui {

/// All rows the panels declare, translated to the active language; built on first use.
const search::Index& index();

/// Text field of the sidebar. Up / Down / Page keys go to the results instead of the caret while they are shown.
class SearchBoxView : public uikit::TextFieldView {
public:
    SearchBoxView();
    std::function<bool(const uikit::KeyEvent&)> onNavigationKey;  ///< return true when handled
    std::function<void(bool focused)> onFocus;
    bool ignoreNextSlash = false;  ///< "/" focused the box: the character that follows is not text
    bool onKeyDown(const uikit::KeyEvent& e) override;
    bool onTextInput(const uikit::TextInputEvent& e) override;
    void onFocusChanged(bool focused) override;
};

class SearchBox : public uikit::WidgetHandle<SearchBox, SearchBoxView> {
public:
    SearchBox() : WidgetHandle(std::make_shared<SearchBoxView>()) {}
};

/// Shows suggestions, results or "no results" in the detail pane while there is something in the search box.
class Search {
public:
    struct Hooks {
        /// Opens panel `panel` and brings the row labelled `anchor` into view (empty: top of the panel).
        std::function<void(const std::string& panel, const std::string& anchor, bool heading)> open;
        /// Puts a page in the detail pane / puts the current panel back.
        std::function<void(const uikit::Element& page)> showPage;
        std::function<void()> restore;
    };
    Search(SearchBox box, Hooks hooks);
    ~Search();
    /// True while the detail pane belongs to the search (suggestions or results).
    [[nodiscard]] bool active() const;
    void focus();
    /// Recomputes the pane from the box's text (call after the text or the focus changed).
    void update();
    /// Clears the box and puts the current panel back.
    void clear();
    /// Types `text` into the box (screenshots, tests). "" only focuses it.
    void setQuery(const std::string& text);
    /// Opens the selected result, like Enter.
    void openSelected();

private:
    struct State;
    std::unique_ptr<State> m_s;
};

/// Scrolls the panel page to the label whose English source text is `anchor` and flashes its row (`heading`: the
/// whole section when the text is a section heading). The page may
/// not be laid out yet, so this retries for about a second. No-op when the page has no such label.
void reveal(uikit::App& app, const uikit::Element& page, const std::string& anchor, bool heading = false);

/// Handles `--search "text" [--json] [--limit N]` and `--list-index` without opening a window. Returns the exit
/// code, or -1 when the command line asks for something else.
int runCli(int argc, char** argv);

}  // namespace sui
