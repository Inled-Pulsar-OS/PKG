#include "ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <unordered_set>

using namespace uikit;

namespace gallery {

void CardView::draw(Painter& p) {
    const Theme& t = theme();
    p.fillRoundedRect(frame(), 14, t.colors.cardBackground, t.colors.separator, 0.5f);
    paintChildren(p);
}

Element card(const std::vector<Element>& children, float padding, float spacing) {
    auto c = Custom<CardView>();
    for (const auto& e : children) c->addChild(e.widget());
    c->setSpacing(spacing);
    c.padding(padding).fillWidth();
    return c;
}

Element title(const std::string& text) {
    return Label(text).font(TextStyle::Title3).padding(Insets(10, 2, 0, 2));
}

Element row(const std::string& label, const Element& content) {
    return HStack({Label(label).secondary().font(TextStyle::Subheadline).width(150), content})
        .spacing(12)
        .align(Alignment::Leading);
}

Element caption(const std::string& caption, const Element& content) {
    return VStack({content, Label(caption).tertiary().font(TextStyle::Caption).lineLimit(1)})
        .spacing(6)
        .align(Alignment::Center);
}

Element chip(const std::string& text) {
    return Label(text)
        .font(TextStyle::Caption)
        .secondary()
        .padding(3, 10)
        .background(theme().colors.fill)
        .cornerRadius(100);
}

void paintBackdrop(Painter& p, const Rect& r) {
    const Theme& t = theme();
    const std::array colors{t.colors.blue, t.colors.mint, t.colors.orange, t.colors.pink, t.colors.purple};
    const float w = r.width / static_cast<float>(colors.size());
    p.pushClip(r, 12);
    for (size_t i = 0; i < colors.size(); ++i) {
        const Color& a = colors[i];
        const Color& b = colors[(i + 1) % colors.size()];
        p.fillVerticalGradient({r.x + w * static_cast<float>(i), r.y, w + 1, r.height}, {}, a, b);
    }
    for (int i = 1; i < 14; ++i) {
        const float x = r.x + r.width * static_cast<float>(i) / 14;
        p.drawLine({x, r.y}, {x, r.bottom()}, Color::white(0.28f), 1);
    }
    for (int i = 1; i < 5; ++i) {
        const float y = r.y + r.height * static_cast<float>(i) / 5;
        p.drawLine({r.x, y}, {r.right(), y}, Color::white(0.18f), 1);
    }
    p.popClip();
}

namespace {

// ---------------------------------------------------------------------------------------------------------------
// Code view

enum class Tok : unsigned char { Plain, Keyword, Type, String, Number, Comment, Preproc };

struct Token {
    size_t begin, end;
    Tok kind;
};

bool isIdentStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool isIdent(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

std::vector<Token> tokenize(const std::string& s) {
    static const std::unordered_set<std::string> keywords{
        "auto",    "bool",     "break",   "case",   "class",  "const",    "constexpr", "else",  "enum",   "false",
        "float",   "for",      "if",      "int",    "mutable", "namespace", "new",      "nullptr", "override", "return",
        "static",  "struct",   "this",    "true",   "using",  "void",     "while",     "double", "unsigned", "virtual",
        "public",  "private",  "protected", "explicit", "inline", "size_t", "operator", "template", "typename", "switch"};
    std::vector<Token> out;
    size_t i = 0;
    const size_t n = s.size();
    size_t firstNonSpace = s.find_first_not_of(" \t");
    if (firstNonSpace != std::string::npos && s[firstNonSpace] == '#') return {{0, n, Tok::Preproc}};
    while (i < n) {
        char c = s[i];
        if (c == '/' && i + 1 < n && s[i + 1] == '/') {
            out.push_back({i, n, Tok::Comment});
            break;
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && s[j] != c) j += (s[j] == '\\' && j + 1 < n) ? 2 : 1;
            j = std::min(n, j + 1);
            out.push_back({i, j, Tok::String});
            i = j;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < n && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '.')) ++j;
            out.push_back({i, j, Tok::Number});
            i = j;
        } else if (isIdentStart(c)) {
            size_t j = i;
            while (j < n && isIdent(s[j])) ++j;
            const std::string word = s.substr(i, j - i);
            Tok kind = Tok::Plain;
            if (keywords.count(word)) kind = Tok::Keyword;
            else if (std::isupper(static_cast<unsigned char>(word[0]))) kind = Tok::Type;
            out.push_back({i, j, kind});
            i = j;
        } else {
            ++i;
        }
    }
    return out;
}

FontFamily monoFamily() {
    static const FontFamily family = [] {
        if (auto f = systemFontFamily("monospace")) return *f;
        return FontFamily{0};
    }();
    return family;
}

class CodeView : public Widget {
public:
    explicit CodeView(const std::string& code) {
        size_t start = 0;
        while (start <= code.size()) {
            size_t end = code.find('\n', start);
            if (end == std::string::npos) end = code.size();
            m_logical.push_back(code.substr(start, end - start));
            if (end == code.size()) break;
            start = end + 1;
        }
        while (!m_logical.empty() && m_logical.back().empty()) m_logical.pop_back();
        for (const auto& l : m_logical) m_tokens.push_back(tokenize(l));
        rewrap(1000);
    }

    [[nodiscard]] static float lineHeight() { return 17.0f; }

    Size measureContent(Size available) override {
        size_t cols = 1000;
        if (std::isfinite(available.width)) cols = std::max<size_t>(30, static_cast<size_t>((available.width - 2 * kPad) / advance()));
        rewrap(cols);
        size_t widest = 0;
        for (const auto& l : m_visual) widest = std::max(widest, codepoints(l.text));
        return {static_cast<float>(widest) * advance() + 2 * kPad, static_cast<float>(m_visual.size()) * lineHeight() + 2 * kPad};
    }
    [[nodiscard]] bool expandsContent(Axis axis) const override { return axis == Axis::Horizontal; }

    void draw(Painter& p) override {
        const Theme& t = theme();
        const Rect r = contentRect();
        p.fillRoundedRect(r, 10, t.colors.contentBackground, t.colors.separator, 0.5f);
        const Font font = t.font(TextStyle::Callout).withSize(12).withFamily(monoFamily());
        const float adv = advance();
        const Color colors[] = {t.colors.label, t.colors.pink,  t.colors.teal,           t.colors.red,
                                t.colors.indigo, t.colors.secondaryLabel, t.colors.orange};
        for (size_t i = 0; i < m_visual.size(); ++i) {
            const float y = r.y + kPad + static_cast<float>(i) * lineHeight();
            const VisualLine& line = m_visual[i];
            size_t b = 0;
            while (b < line.text.size()) {
                size_t e = b;
                while (e < line.text.size() && line.kinds[e] == line.kinds[b]) ++e;
                const std::string_view run = std::string_view(line.text).substr(b, e - b);
                const float x = r.x + kPad + static_cast<float>(codepoints(line.text.substr(0, b))) * adv;
                if (line.kinds[b] != Tok::Plain || run.find_first_not_of(' ') != std::string_view::npos)
                    p.drawText(run, {x, y, static_cast<float>(codepoints(std::string(run))) * adv + 2, lineHeight()}, font,
                               colors[static_cast<int>(line.kinds[b])]);
                b = e;
            }
        }
    }

private:
    struct VisualLine {
        std::string text;
        std::vector<Tok> kinds;  // one per byte
    };
    static constexpr float kPad = 14;
    static size_t codepoints(const std::string& s) {
        size_t n = 0;
        for (unsigned char c : s) n += (c & 0xC0) != 0x80;
        return n;
    }
    [[nodiscard]] static float advance() {
        static const float adv = glyphAdvance(U'M', theme().font(TextStyle::Callout).withSize(12).withFamily(monoFamily()));
        return adv;
    }
    // Soft wrap: break long lines after a space (preferably after a comma) and indent the continuation.
    void rewrap(size_t cols) {
        if (cols == m_cols && !m_visual.empty()) return;
        m_cols = cols;
        m_visual.clear();
        for (size_t li = 0; li < m_logical.size(); ++li) {
            const std::string& line = m_logical[li];
            std::vector<Tok> kinds(line.size(), Tok::Plain);
            for (const Token& tk : m_tokens[li])
                for (size_t k = tk.begin; k < tk.end && k < kinds.size(); ++k) kinds[k] = tk.kind;
            const size_t indent = line.find_first_not_of(' ') == std::string::npos ? 0 : line.find_first_not_of(' ');
            size_t start = 0;
            bool first = true;
            while (true) {
                const size_t prefix = first ? 0 : indent + 6;
                const size_t room = cols > prefix + 20 ? cols - prefix : 20;
                if (line.size() - start <= room) {
                    emit(line, kinds, start, line.size(), prefix);
                    break;
                }
                size_t cut = std::string::npos;
                for (size_t k = start + room; k > start + 20; --k)
                    if (line[k] == ' ' && line[k - 1] == ',') { cut = k; break; }
                if (cut == std::string::npos)
                    for (size_t k = start + room; k > start + 20; --k)
                        if (line[k] == ' ') { cut = k; break; }
                if (cut == std::string::npos) cut = start + room;
                emit(line, kinds, start, cut, prefix);
                start = cut;
                while (start < line.size() && line[start] == ' ') ++start;
                first = false;
            }
        }
    }
    void emit(const std::string& line, const std::vector<Tok>& kinds, size_t b, size_t e, size_t prefix) {
        VisualLine v;
        v.text = std::string(prefix, ' ') + line.substr(b, e - b);
        v.kinds.assign(prefix, Tok::Plain);
        v.kinds.insert(v.kinds.end(), kinds.begin() + static_cast<long>(b), kinds.begin() + static_cast<long>(e));
        m_visual.push_back(std::move(v));
    }

    std::vector<std::string> m_logical;
    std::vector<std::vector<Token>> m_tokens;
    std::vector<VisualLine> m_visual;
    size_t m_cols = 0;
};

}  // namespace

Element codePanel(const std::string& code) {
    auto view = Custom<CodeView>(code);
    auto copy = std::make_shared<Button>(
        Button(Icon::DocOnDoc, "Copy").style(ButtonStyle::Borderless).controlSize(ControlSize::Small));
    std::weak_ptr<ButtonView> weak = copy->node();
    copy->onClick([weak, code] {
        auto b = weak.lock();
        if (!b || !b->host()) return;
        b->host()->setClipboardText(code);
        b->setTitle(i18n::tr("Copied"));
        b->setIcon(Icon::Checkmark);
        App::current().after(1.6, [weak] {
            if (auto bb = weak.lock()) {
                bb->setTitle(i18n::tr("Copy"));
                bb->setIcon(Icon::DocOnDoc);
            }
        });
    });
    copy->tooltip("Copy the complete program to the clipboard");
    return card({HStack({Label("C++").font(TextStyle::Headline), chip("uikit"), Spacer(), *copy}).spacing(8),
                 view.fillWidth()},
                14, 8);
}

}  // namespace gallery
