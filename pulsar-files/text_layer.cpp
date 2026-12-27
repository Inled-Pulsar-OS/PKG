#include "text_layer.hpp"

#include <algorithm>
#include <cmath>

namespace finder {

TextLayer::TextLayer(std::vector<TextWord> words) : m_words(std::move(words)) {}

int TextLayer::wordAt(float x, float y, float aspect) const {
    int best = -1;
    float bestD = 1e9f;
    for (std::size_t i = 0; i < m_words.size(); ++i) {
        const auto& w = m_words[i];
        const float slack = w.h * 0.25f;
        if (y < w.y - slack || y > w.y + w.h + slack) continue;
        const float dx = x < w.x ? w.x - x : (x > w.x + w.w ? x - (w.x + w.w) : 0.0f);
        const float d = dx * aspect;
        if (d < bestD && d <= w.h * 0.9f) { bestD = d; best = static_cast<int>(i); }
    }
    return best;
}

int TextLayer::nearestWord(float x, float y, float aspect) const {
    int best = -1;
    float bestD = 1e9f;
    for (std::size_t i = 0; i < m_words.size(); ++i) {
        const auto& w = m_words[i];
        const float dx = x < w.x ? w.x - x : (x > w.x + w.w ? x - (w.x + w.w) : 0.0f);
        const float dy = y < w.y ? w.y - y : (y > w.y + w.h ? y - (w.y + w.h) : 0.0f);
        const float d = dx * dx * aspect * aspect + dy * dy;
        if (d < bestD) { bestD = d; best = static_cast<int>(i); }
    }
    return best;
}

void TextLayer::selectLine(int word) {
    if (word < 0 || word >= static_cast<int>(m_words.size())) return;
    const int line = m_words[word].line, block = m_words[word].block;
    int a = word, b = word;
    while (a > 0 && m_words[a - 1].line == line && m_words[a - 1].block == block) --a;
    while (b + 1 < static_cast<int>(m_words.size()) && m_words[b + 1].line == line && m_words[b + 1].block == block) ++b;
    m_anchor = a;
    m_focus = b;
}

void TextLayer::selectAll() {
    if (m_words.empty()) return;
    m_anchor = 0;
    m_focus = static_cast<int>(m_words.size()) - 1;
}

int TextLayer::selectionFirst() const { return hasSelection() ? std::min(m_anchor, m_focus) : -1; }
int TextLayer::selectionLast() const { return hasSelection() ? std::max(m_anchor, m_focus) : -1; }

std::string TextLayer::textBetween(int first, int last) const {
    std::string out;
    first = std::max(first, 0);
    last = std::min(last, static_cast<int>(m_words.size()) - 1);
    for (int i = first; i <= last; ++i) {
        if (i > first) {
            if (m_words[i].block != m_words[i - 1].block) out += "\n\n";
            else if (m_words[i].line != m_words[i - 1].line) out += '\n';
            else out += ' ';
        }
        out += m_words[i].text;
    }
    return out;
}

std::string TextLayer::selectedText() const { return hasSelection() ? textBetween(selectionFirst(), selectionLast()) : std::string(); }

std::vector<NormRect> TextLayer::rectsFor(int first, int last) const {
    std::vector<NormRect> rects;
    first = std::max(first, 0);
    last = std::min(last, static_cast<int>(m_words.size()) - 1);
    for (int i = first; i <= last; ++i) {
        const auto& w = m_words[i];
        if (!rects.empty() && i > first && w.line == m_words[i - 1].line && w.block == m_words[i - 1].block) {
            NormRect& r = rects.back();
            const float right = std::max(r.x + r.w, w.x + w.w), top = std::min(r.y, w.y), bottom = std::max(r.y + r.h, w.y + w.h);
            r = {std::min(r.x, w.x), top, right - std::min(r.x, w.x), bottom - top};
        } else {
            rects.push_back({w.x, w.y, w.w, w.h});
        }
    }
    return rects;
}

std::vector<NormRect> TextLayer::selectionRects() const { return hasSelection() ? rectsFor(selectionFirst(), selectionLast()) : std::vector<NormRect>(); }

std::string foldForSearch(const std::string& s) {
    static const struct { const char* from; char to; } map[] = {
        {"á", 'a'}, {"à", 'a'}, {"ä", 'a'}, {"â", 'a'}, {"ã", 'a'}, {"é", 'e'}, {"è", 'e'}, {"ë", 'e'}, {"ê", 'e'}, {"í", 'i'}, {"ì", 'i'},
        {"ï", 'i'}, {"î", 'i'}, {"ó", 'o'}, {"ò", 'o'}, {"ö", 'o'}, {"ô", 'o'}, {"õ", 'o'}, {"ú", 'u'}, {"ù", 'u'}, {"ü", 'u'}, {"û", 'u'},
        {"ñ", 'n'}, {"ç", 'c'}, {"Á", 'a'}, {"É", 'e'}, {"Í", 'i'}, {"Ó", 'o'}, {"Ú", 'u'}, {"Ñ", 'n'}, {"Ü", 'u'}, {"Ç", 'c'}};
    std::string o;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { o += static_cast<char>(std::tolower(c)); ++i; continue; }
        bool done = false;
        for (const auto& m : map) {
            const std::size_t n = std::char_traits<char>::length(m.from);
            if (s.compare(i, n, m.from) == 0) { o += m.to; i += n; done = true; break; }
        }
        if (!done) o += s[i++];
    }
    return o;
}

std::vector<TextLayer::Match> TextLayer::find(const std::string& query) const {
    std::vector<Match> out;
    const std::string q = foldForSearch(query);
    if (q.empty() || m_words.empty()) return out;
    // Concatenate folded words with single spaces, remembering where each word starts.
    std::string hay;
    std::vector<std::size_t> start;
    for (const auto& w : m_words) {
        start.push_back(hay.size());
        hay += foldForSearch(w.text);
        hay += ' ';
    }
    for (std::size_t at = hay.find(q); at != std::string::npos; at = hay.find(q, at + 1)) {
        const auto first = std::upper_bound(start.begin(), start.end(), at) - start.begin() - 1;
        const auto last = std::upper_bound(start.begin(), start.end(), at + q.size() - 1) - start.begin() - 1;
        if (!out.empty() && out.back().first == static_cast<int>(first) && out.back().last == static_cast<int>(last)) continue;
        out.push_back({static_cast<int>(first), static_cast<int>(last)});
    }
    return out;
}

}  // namespace finder
