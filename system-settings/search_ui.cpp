#include "search_ui.hpp"

#include <uikit/i18n.hpp>
#include <uikit/ui_translation.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ui.hpp"

using namespace uikit;

namespace sui {

// Index ----------------------------------------------------------------------------------------------------------------

const search::Index& index() {
    static const search::Index idx = search::Index::build(
        search::declared(),
        [](const std::string& id) {
            const PanelInfo* p = findPanel(id);
            return p ? std::string(p->title) : std::string();
        },
        [](std::string_view s) { return uikit::uiText(s); });
    return idx;
}

namespace {

// Search box -----------------------------------------------------------------------------------------------------------

}  // namespace

SearchBoxView::SearchBoxView() : TextFieldView("Search") { setStyle(TextFieldStyle::Search); }

bool SearchBoxView::onKeyDown(const KeyEvent& e) {
    const bool plain = !e.primary() && !e.alt();
    const bool nav = plain && (e.key == Key::Up || e.key == Key::Down || e.key == Key::PageUp || e.key == Key::PageDown ||
                               (e.key == Key::Escape && text().empty()));
    if (nav && onNavigationKey && onNavigationKey(e)) return true;
    return TextFieldView::onKeyDown(e);
}

bool SearchBoxView::onTextInput(const TextInputEvent& e) {
    if (ignoreNextSlash) {
        ignoreNextSlash = false;
        if (e.text == "/") return true;
    }
    return TextFieldView::onTextInput(e);
}

void SearchBoxView::onFocusChanged(bool focused) {
    TextFieldView::onFocusChanged(focused);
    if (onFocus) onFocus(focused);
}

namespace {

// Text with the matching parts emphasised ----------------------------------------------------------------------------------

class HighlightLabelView : public Widget {
public:
    HighlightLabelView(std::string text, std::vector<search::Span> spans, TextStyle style, bool secondary)
        : m_probe(std::make_shared<LabelView>(text)), m_text(std::move(text)), m_spans(std::move(spans)) {
        m_probe->setTextTranslationEnabled(false);
        m_probe->setTextStyle(style);
        if (secondary) m_probe->setColorRole(LabelColor::Secondary);
        m_secondary = secondary;
        m_style = style;
    }
    Size measureContent(Size available) override {
        const Size natural = m_probe->measure({kInfinity, kInfinity});
        float want = natural.width;
        if (!m_spans.empty()) {  // matches are semibold: wider
            LabelView bold(m_text);
            bold.setTextTranslationEnabled(false);
            bold.setTextStyle(m_style);
            bold.setWeight(FontWeight::Semibold);
            want = std::max(want, bold.measure({kInfinity, kInfinity}).width) + 2;
        }
        return {std::isfinite(available.width) ? std::min(want, available.width) : want, natural.height};
    }
    void draw(Painter& p) override {
        const Rect r = contentRect();
        const Font regular = m_probe->font();
        const Font bold = regular.withWeight(FontWeight::Semibold);
        const auto& c = theme().colors;
        // Cut into runs: (text, matched).
        struct Run {
            std::string text;
            bool match;
        };
        std::vector<Run> runs;
        size_t pos = 0;
        for (const auto& s : m_spans) {
            if (s.begin < pos || s.end > m_text.size() || s.end <= s.begin) continue;
            if (s.begin > pos) runs.push_back({m_text.substr(pos, s.begin - pos), false});
            runs.push_back({m_text.substr(s.begin, s.end - s.begin), true});
            pos = s.end;
        }
        if (pos < m_text.size()) runs.push_back({m_text.substr(pos), false});
        float total = 0;
        for (const auto& run : runs) total += p.measureText(run.text, run.match ? bold : regular);
        const bool cut = total > r.width + 0.5f;
        float x = r.x;
        float left = r.width;
        for (size_t i = 0; i < runs.size() && left > 0; ++i) {
            std::string shown = runs[i].text;
            const Font& f = runs[i].match ? bold : regular;
            float w = p.measureText(shown, f);
            if (cut && w > left) {
                shown = p.elidedText(shown, f, left);
                w = std::min(left, p.measureText(shown, f));
                left = 0;
            } else {
                left -= w;
            }
            if (runs[i].match) p.fillRoundedRect({x - 1, r.y + 1, w + 2, r.height - 2}, 3, c.accent.withAlpha(0.2f));
            p.drawText(shown, {x, r.y, w + 2, r.height}, f, runs[i].match ? c.label : m_probe->textColor());
            x += w;
        }
    }

private:
    std::shared_ptr<LabelView> m_probe;
    std::string m_text;
    std::vector<search::Span> m_spans;
    bool m_secondary = false;
    TextStyle m_style = TextStyle::Body;
};

Element highlighted(const std::string& text, const std::vector<search::Span>& spans, TextStyle style, bool secondary) {
    return Element(std::make_shared<HighlightLabelView>(text, spans, style, secondary));
}

/// The panel's sidebar tile (coloured square with its glyph).
Element panelTile(const PanelInfo* info, float size) {
    std::shared_ptr<ImageData> img = info ? ui::panelIcon(info->icon) : nullptr;
    const Color col = Color::hex(info ? info->tint : 0x8C8C8C);
    auto c = Canvas([img, col](Painter& p, const Rect& r) {
        p.fillVerticalGradient(r, r.width * 0.26f, col.mix(Color::white(), 0.12f), col);
        p.strokeRoundedRect(r, r.width * 0.26f, Color::black(0.08f), 0.5f);
        if (img) p.drawImage(r.inset(r.width * 0.14f), *img);
    });
    c.frame(size, size);
    return c;
}

}  // namespace

// Search controller ------------------------------------------------------------------------------------------------------

struct Search::State {
    SearchBox box;
    Hooks hooks;
    bool shown = false;
    bool muted = false;  ///< ignore onChange while the text is replaced from code
    std::vector<const search::Entry*> flat;
    std::vector<int> scores;  ///< parallel to flat
    std::vector<ui::ClickRow> rows;
    int selected = -1;
    std::weak_ptr<Widget> page;

    void select(int i) {
        if (flat.empty()) return;
        i = std::clamp(i, 0, static_cast<int>(flat.size()) - 1);
        selected = i;
        for (size_t k = 0; k < rows.size(); ++k) rows[k].selected(static_cast<int>(k) == i);
        if (auto pv = std::dynamic_pointer_cast<ui::PageView>(page.lock())) pv->ensureVisible(*rows[static_cast<size_t>(i)].node());
        if (auto* h = box.node()->host()) h->requestRedraw();
    }

    void setText(const std::string& t) {
        muted = true;
        box.node()->setText(t);
        muted = false;
    }

    void choose(const search::Entry& e) {
        const std::string panel = e.panel, anchor = e.anchor;
        const bool heading = e.sectionEn == e.titleEn;
        setText("");
        shown = false;
        flat.clear();
        rows.clear();
        if (hooks.open) hooks.open(panel, anchor, heading);
    }

    Element suggestions() {
        static const char* kSamples[] = {"Brightness", "Password", "DNS", "Wi-Fi", "Dark mode", "Keyboard shortcuts",
                                         "Time zone", "Printer", "Night Light", "Cursor size"};
        std::vector<Element> chips;
        for (const char* s : kSamples) {
            const std::string label = uikit::uiText(s);
            auto b = Button(label);
            b.onClick([this, label] {
                setText(label);
                update();
                if (auto* h = box.node()->host()) h->setFocus(box.node().get(), true);
            });
            chips.push_back(b);
        }
        auto body = VStack({ui::glyph(Icon::Magnifier, 40),
                            Label("Search Settings").font(TextStyle::Title3),
                            Label("Find any setting by name, for example:").secondary(),
                            ui::flow(chips, 8)})
                        .spacing(10)
                        .align(Alignment::Center)
                        .padding(Insets(60, 0, 0, 0));
        return ui::page({Element(body)});
    }

    Element noResults(const std::string& q) {
        return ui::page({Element(VStack({ui::glyph(Icon::Magnifier, 40),
                                         Label("No Results").font(TextStyle::Title3),
                                         Label(uikit::i18n::message("Nothing in Settings matches “{query}”.", {{"query", q}}))
                                             .secondary()
                                             .textAlign(TextAlign::Center)
                                             .maxWidth(420),
                                         Label("Check the spelling or try a more general word, such as “display”, “sound” or “keyboard”.")
                                             .secondary()
                                             .font(TextStyle::Subheadline)
                                             .textAlign(TextAlign::Center)
                                             .maxWidth(420)})
                                      .spacing(8)
                                      .align(Alignment::Center)
                                      .padding(Insets(60, 0, 0, 0)))});
    }

    void update() {
        if (muted) return;
        const std::string q = ui::trim(box.node()->text());
        flat.clear();
        scores.clear();
        rows.clear();
        selected = -1;
        if (q.empty()) {
            if (box.node()->isFocused()) {
                Element page = suggestions();
                this->page = page.widget();
                shown = true;
                if (hooks.showPage) hooks.showPage(page);
            } else if (shown) {
                shown = false;
                if (hooks.restore) hooks.restore();
            }
            return;
        }
        const auto groups = index().search(q);
        shown = true;
        if (groups.empty()) {
            Element page = noResults(q);
            this->page = page.widget();
            if (hooks.showPage) hooks.showPage(page);
            return;
        }
        std::vector<Element> sections;
        for (const auto& g : groups) {
            const PanelInfo* info = findPanel(g.panel);
            std::vector<Element> items;
            for (const auto& h : g.hits) {
                const search::Entry& e = *h.entry;
                std::string path = e.panelTitle;
                if (!e.isPanel && !e.section.empty() && e.section != e.title && e.section != e.panelTitle) path += " › " + e.section;
                const std::vector<search::Span> pathSpans = search::highlight(path, q);
                auto text = std::vector<Element>{highlighted(e.title, h.titleSpans, TextStyle::Body, false)};
                if (!e.isPanel) text.push_back(highlighted(path, pathSpans, TextStyle::Caption, true));
                if (!e.description.empty()) text.push_back(highlighted(e.description, h.descriptionSpans, TextStyle::Subheadline, true));
                auto row = ui::ClickRow({panelTile(info, 30), VStack(text).spacing(1).align(Alignment::Leading), Spacer()});
                row.padding(Insets(3, 6));
                row.onClick([this, ep = &e] { choose(*ep); });
                rows.push_back(row);
                flat.push_back(&e);
                scores.push_back(h.score);
                items.push_back(row);
            }
            sections.push_back(ui::section(info ? uikit::uiText(info->title) : g.panel, items));
        }
        Element page = ui::page(sections);
        this->page = page.widget();
        if (hooks.showPage) hooks.showPage(page);
        // Enter opens the best match, which is not always the first row (a panel's own row is listed first).
        select(static_cast<int>(std::max_element(scores.begin(), scores.end()) - scores.begin()));
    }

    bool navigate(const KeyEvent& e) {
        if (e.key == Key::Escape) {  // second Escape: leave the search
            if (shown) {
                shown = false;
                if (hooks.restore) hooks.restore();
            }
            if (auto* h = box.node()->host()) h->setFocus(nullptr, false);
            return true;
        }
        if (!shown || flat.empty()) return false;
        const int step = e.key == Key::Up ? -1 : e.key == Key::Down ? 1 : e.key == Key::PageUp ? -5 : 5;
        select(selected + step);
        return true;
    }
};

Search::Search(SearchBox box, Hooks hooks) : m_s(std::make_unique<State>()) {
    m_s->box = std::move(box);
    m_s->hooks = std::move(hooks);
    State* s = m_s.get();
    auto view = s->box.node();
    view->setOnChange([s](const std::string&) { s->update(); });
    view->setOnSubmit([s](const std::string&) {
        if (s->selected >= 0 && s->selected < static_cast<int>(s->flat.size())) s->choose(*s->flat[static_cast<size_t>(s->selected)]);
    });
    view->onNavigationKey = [s](const KeyEvent& e) { return s->navigate(e); };
    view->onFocus = [s](bool) { s->update(); };
}

Search::~Search() = default;

bool Search::active() const { return m_s->shown; }

void Search::focus() {
    if (auto* h = m_s->box.node()->host()) h->setFocus(m_s->box.node().get(), true);
}

void Search::update() { m_s->update(); }

void Search::setQuery(const std::string& text) {
    m_s->setText(text);
    focus();
    m_s->update();
}

void Search::openSelected() {
    if (m_s->selected >= 0 && m_s->selected < static_cast<int>(m_s->flat.size()))
        m_s->choose(*m_s->flat[static_cast<size_t>(m_s->selected)]);
}

void Search::clear() {
    m_s->setText("");
    m_s->shown = false;
    m_s->flat.clear();
    m_s->rows.clear();
}

// Jumping to a row -------------------------------------------------------------------------------------------------------

namespace {

LabelView* asLabel(Widget& w) { return dynamic_cast<LabelView*>(&w); }

bool visibleChain(const Widget* w) {
    for (; w; w = w->parent())
        if (!w->isVisible()) return false;
    return true;
}

void findLabels(const std::shared_ptr<Widget>& w, const std::string& anchor, const std::string& translated,
                std::vector<std::shared_ptr<Widget>>& out) {
    if (!w) return;
    if (auto* l = asLabel(*w)) {
        if ((l->sourceText() == anchor || l->text() == translated || l->text() == anchor) && visibleChain(w.get())) out.push_back(w);
    }
    for (const auto& c : w->children()) findLabels(c, anchor, translated, out);
}

/// The row (child of a card) the label sits in; nullptr when the label is not in a card.
std::shared_ptr<Widget> rowOf(const std::shared_ptr<Widget>& label) {
    std::shared_ptr<Widget> target = label;
    for (Widget* p = label->parent(); p; p = p->parent()) {
        if (dynamic_cast<FormCardView*>(p)) return target;
        target = p->shared_from_this();
    }
    return nullptr;
}

/// A section heading: the heading together with its card.
std::shared_ptr<Widget> sectionOf(const std::shared_ptr<Widget>& label) {
    for (Widget* p = label->parent(); p; p = p->parent())
        for (const auto& c : p->children())
            if (dynamic_cast<FormCardView*>(c.get())) return p->shared_from_this();
    return nullptr;
}

void tryReveal(App& app, const Element& page, const std::string& anchor, bool heading, int tries) {
    auto root = page.widget();
    const std::string translated = uikit::uiText(anchor);
    std::vector<std::shared_ptr<Widget>> labels;
    findLabels(root, anchor, translated, labels);
    // Same text can be a heading and a row ("Night Light"): take the one the entry means, else the other.
    std::shared_ptr<Widget> label, target;
    for (int pass = 0; pass < 2 && !target; ++pass) {
        const bool wantHeading = heading == (pass == 0);
        for (const auto& l : labels) {
            auto t = wantHeading ? sectionOf(l) : rowOf(l);
            if (t) {
                label = l;
                target = t;
                break;
            }
        }
    }
    if (!target && !labels.empty()) label = target = labels.front();
    if (label) {
        // The scrolling page is the nearest ancestor of the label (the root itself for most panels).
        std::shared_ptr<ui::PageView> pv;
        for (Widget* w = label.get(); w && !pv; w = w->parent())
            pv = std::dynamic_pointer_cast<ui::PageView>(w->shared_from_this());
        if (pv && pv->frame().width > 0 && pv->frame().height > 0 && target->frame().width > 0 && target->frame().height > 0) {
            pv->reveal(target);
            return;
        }
    }
    if (tries < 24) app.after(0.05, [&app, page, anchor, heading, tries] { tryReveal(app, page, anchor, heading, tries + 1); });
}

}  // namespace

void reveal(App& app, const Element& page, const std::string& anchor, bool heading) {
    if (anchor.empty()) return;
    app.after(0.08, [&app, page, anchor, heading] { tryReveal(app, page, anchor, heading, 0); });
}

// Command line ---------------------------------------------------------------------------------------------------------------

namespace {

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\t': o += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    o += buf;
                } else {
                    o += c;
                }
        }
    }
    return o;
}

}  // namespace

int runCli(int argc, char** argv) {
    std::string query;
    bool haveQuery = false, json = false, list = false;
    size_t limit = 40;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--search" && i + 1 < argc) {
            query = argv[++i];
            haveQuery = true;
        } else if (a.rfind("--search=", 0) == 0) {
            query = a.substr(9);
            haveQuery = true;
        } else if (a == "--json") {
            json = true;
        } else if (a == "--limit" && i + 1 < argc) {
            limit = static_cast<size_t>(std::max(1, std::atoi(argv[++i])));
        } else if (a == "--list-index") {
            list = true;
        }
    }
    if (!haveQuery && !list) return -1;
    const search::Index& idx = index();
    if (list) {
        for (const auto& e : idx.entries()) std::printf("%s\t%s\t%s\n", e.id.c_str(), e.panel.c_str(), e.title.c_str());
        return 0;
    }
    const auto hits = idx.rank(query);
    if (json) std::printf("[");
    size_t n = 0;
    for (const auto& h : hits) {
        if (n >= limit) break;
        const search::Entry& e = *h.entry;
        std::string path = e.panelTitle;
        if (!e.isPanel && !e.section.empty() && e.section != e.title && e.section != e.panelTitle) path += " › " + e.section;
        if (json) {
            std::printf("%s{\"id\":\"%s\",\"panel\":\"%s\",\"title\":\"%s\",\"path\":\"%s\",\"description\":\"%s\",\"score\":%d,\"anchor\":\"%s\"}",
                        n ? "," : "", jsonEscape(e.id).c_str(), jsonEscape(e.panel).c_str(), jsonEscape(e.title).c_str(),
                        jsonEscape(path).c_str(), jsonEscape(e.description).c_str(), h.score, jsonEscape(e.anchor).c_str());
        } else {
            std::printf("%s\t%d\t%s%s%s\t%s\n", e.id.c_str(), h.score, path.c_str(), e.isPanel ? "" : " › ", e.isPanel ? "" : e.title.c_str(),
                        e.description.c_str());
        }
        ++n;
    }
    if (json) std::printf("]\n");
    else if (n == 0) std::fprintf(stderr, "no results\n");
    return n ? 0 : 1;
}

}  // namespace sui
