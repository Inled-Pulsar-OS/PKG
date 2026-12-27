#pragma once

// The invisible text layer of a page: words with boxes in the page's own space (0..1, top left origin), grouped
// in lines and blocks. It comes from a PDF's text (pdftotext) or from OCR (tesseract) and behaves the same: drag to
// select, double click a word, triple click a line, copy, search. Pure logic (no drawing, no uikit): tested alone.

#include <string>
#include <vector>

namespace finder {

struct TextWord {
    std::string text;
    float x = 0, y = 0, w = 0, h = 0;  ///< normalised to the page
    int line = 0, block = 0;
    float confidence = 100;            ///< OCR only
};

struct NormRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

class TextLayer {
public:
    TextLayer() = default;
    explicit TextLayer(std::vector<TextWord> words);

    [[nodiscard]] bool empty() const { return m_words.empty(); }
    [[nodiscard]] const std::vector<TextWord>& words() const { return m_words; }

    /// Index of the word under the point, or the closest one on the same line (with a small slack), else -1.
    /// `aspect` = page width / height, to measure distances in the same units on both axes.
    [[nodiscard]] int wordAt(float x, float y, float aspect = 1.0f) const;
    /// Closest word to a point anywhere (used while dragging past the text).
    [[nodiscard]] int nearestWord(float x, float y, float aspect = 1.0f) const;

    // Selection: a range of words in reading order.
    void clearSelection() { m_anchor = m_focus = -1; }
    void beginSelection(int word) { m_anchor = m_focus = word; }
    void extendSelection(int word) { if (m_anchor >= 0) m_focus = word; }
    void selectWord(int word) { m_anchor = m_focus = word; }
    void selectLine(int word);
    void selectAll();
    [[nodiscard]] bool hasSelection() const { return m_anchor >= 0 && m_focus >= 0; }
    [[nodiscard]] int selectionFirst() const;
    [[nodiscard]] int selectionLast() const;
    /// Selected text: words joined by spaces, a newline where the line changes, a blank line between blocks.
    [[nodiscard]] std::string selectedText() const;
    /// One rectangle per selected line (merged boxes), normalised.
    [[nodiscard]] std::vector<NormRect> selectionRects() const;

    // Search: every occurrence of `query` (case-insensitive, may span words) as a word range.
    struct Match { int first, last; };
    [[nodiscard]] std::vector<Match> find(const std::string& query) const;
    [[nodiscard]] std::vector<NormRect> rectsFor(int first, int last) const;
    [[nodiscard]] std::string textBetween(int first, int last) const;

    /// Whole text, for tests and "copy all".
    [[nodiscard]] std::string allText() const { return m_words.empty() ? std::string() : textBetween(0, static_cast<int>(m_words.size()) - 1); }

private:
    std::vector<TextWord> m_words;
    int m_anchor = -1, m_focus = -1;
};

/// Lower-cases ASCII and the common Latin accents so "Año" matches "ano" (search).
std::string foldForSearch(const std::string& utf8);

}  // namespace finder
