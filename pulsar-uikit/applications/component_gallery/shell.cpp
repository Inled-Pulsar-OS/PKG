#include "shell.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>

#include "gallery.hpp"
#include "ui.hpp"

using namespace uikit;

namespace gallery {

namespace {

struct LanguageChoice {
    const char* code;
    const char* name;  // native names are never translated
};
constexpr std::array<LanguageChoice, 11> kLanguages{{{"", "Automatic"},
                                                    {"en", "English"},
                                                    {"es", "Español"},
                                                    {"de", "Deutsch"},
                                                    {"fr", "Français"},
                                                    {"it", "Italiano"},
                                                    {"pt", "Português"},
                                                    {"ru", "Русский"},
                                                    {"ja", "日本語"},
                                                    {"zh_CN", "简体中文"},
                                                    {"ar", "العربية"}}};
constexpr std::array<int, 5> kScales{0, 100, 125, 150, 200};

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// Environment that libuikit reads at start-up: what the Gallery header's "restart" options save.
void prepareEnvironment(const Options& o) {
    const bool shot = !o.screenshot.empty();
    // Running from the build tree: find its freshly built catalogues.
#ifdef UIKIT_GALLERY_BUILD_LOCALEDIR
    if (!std::getenv("UIKIT_LOCALEDIR") && std::filesystem::exists(UIKIT_GALLERY_BUILD_LOCALEDIR)) {
        std::error_code ec;
        const auto exe = std::filesystem::canonical("/proc/self/exe", ec);
        if (!ec && exe.string().rfind(UIKIT_GALLERY_BUILD_BINDIR, 0) == 0)
            setenv("UIKIT_LOCALEDIR", UIKIT_GALLERY_BUILD_LOCALEDIR, 0);
    }
#endif
    if (shot) {
        setenv("UIKIT_SCREENSHOT", o.screenshot.c_str(), 1);
        setenv("UIKIT_SCREENSHOT_FRAMES", "24", 1);
        setenv("UIKIT_SCREENSHOT_DELAY", std::to_string(o.delay).c_str(), 1);
    }
    if (!o.appearance.empty()) setenv("UIKIT_APPEARANCE", o.appearance.c_str(), 1);
    if (!o.language.empty()) setenv("UIKIT_LANGUAGE", o.language.c_str(), 1);
    if (!shot) {
        Settings saved("uikit-gallery");
        if (o.language.empty()) {
            const std::string lang = saved.getString("language");
            if (!lang.empty()) setenv("UIKIT_LANGUAGE", lang.c_str(), 1);
        }
        if (saved.getBool("reduceMotion")) setenv("UIKIT_REDUCE_MOTION", "1", 0);
        if (const int scale = saved.getInt("scalePercent"); scale > 0)
            setenv("UIKIT_SCALE", std::to_string(static_cast<double>(scale) / 100.0).c_str(), 0);
    }
}

bool openFirstOverlay(Widget& w, AutoOpen kind) {
    if (kind == AutoOpen::Menu) {
        if (auto* m = dynamic_cast<MenuButtonView*>(&w)) {
            m->open();
            return true;
        }
        if (auto* p = dynamic_cast<PickerView*>(&w)) {
            p->open();
            return true;
        }
    } else if (kind == AutoOpen::Focus) {
        if (auto* f = dynamic_cast<TextFieldView*>(&w); f && f->host()) {
            f->host()->setFocus(f, true);
            return true;
        }
    } else if (kind == AutoOpen::Popover) {
        if (auto* b = dynamic_cast<ButtonView*>(&w)) {
            b->click();
            return true;
        }
    }
    for (const auto& c : w.children())
        if (openFirstOverlay(*c, kind)) return true;
    return false;
}

class Shell {
public:
    Shell(App& app, Window& window, const Options& options) : m_app(app), m_window(window), m_options(options) {}

    void start();

private:
    Element pageContent(const Page& page);
    Element homeContent();
    void show(const std::string& id, bool record = true);
    void rebuildCurrent();
    void buildToolbar();
    Element settingsPopoverContent();
    void rebuildSidebar(const std::string& filter);
    void applyJelly();
    std::vector<MenuItem> accentItems();
    void go(int delta);
    void restart();

    App& m_app;
    Window& m_window;
    Options m_options;
    std::vector<Page> m_pages;
    std::string m_current;
    std::vector<std::string> m_history;
    int m_historyIndex = -1;
    std::shared_ptr<SplitView> m_split;
    std::shared_ptr<Sidebar> m_sidebar;
    std::shared_ptr<TextField> m_search;
    std::shared_ptr<Label> m_title;
    std::shared_ptr<NavPill> m_nav;
    std::shared_ptr<Toolbar> m_toolbar;
    std::shared_ptr<Menu> m_accentMenu;
    std::shared_ptr<Widget> m_detail;
    bool m_jellyOn = true;
    float m_jellyIntensity = 1.0f;
};

void Shell::start() {
    m_pages = buildPages();
    if (!m_options.noJelly) {
        m_jellyOn = jellyMode() == JellyMode::On;
        m_jellyIntensity = jellyIntensity();
    } else {
        m_jellyOn = false;
    }
    if (m_options.page.empty() && m_options.screenshot.empty())
        m_options.page = m_app.settings().getString("page", "home");
    if (m_options.page.empty()) m_options.page = "home";

    if (m_options.bare) {
        const Page* p = nullptr;
        for (const auto& pg : m_pages)
            if (pg.id == m_options.page) p = &pg;
        if (!p) {
            std::fprintf(stderr, "uikit-gallery: unknown page '%s'\n", m_options.page.c_str());
            m_options.page = "home";
        }
        m_current = m_options.page;
        m_window.setTitle(p ? p->title : i18n::tr("UIKit Gallery"));
        Element page = pageContent(p ? *p : m_pages.front());
        if (m_options.height <= 0) {
            // Documentation images are as tall as the page, within reason.
            const float width = static_cast<float>(m_options.width > 0 ? m_options.width : 820);
            const Size natural = page.widget()->measure({width, kInfinity});
            m_window.setSize({width, std::clamp(natural.height + theme().metrics.titlebarHeight - 26, 320.0f, 1500.0f)});
        }
        auto content = ScrollView(page).fillWidth();
        m_detail = content.node();
        m_window.setContent(content);
        if (p && p->autoOpen != AutoOpen::None) {
            const AutoOpen kind = p->autoOpen;
            m_app.after(0.25, [this, kind] { openFirstOverlay(*m_detail, kind); });
        }
        return;
    }

    m_sidebar = std::make_shared<Sidebar>(Sidebar(std::vector<SidebarItem>{}));
    m_search = std::make_shared<TextField>(SearchField(i18n::tr("Search components")));
    m_search->onChange([this](const std::string& text) { rebuildSidebar(text); });
    m_sidebar->header(VStack({*m_search}).padding(Insets(8, 12)));
    m_sidebar->onSelect([this](const std::string& id) {
        if (id != m_current) show(id);
    });
    rebuildSidebar({});
    m_split = std::make_shared<SplitView>(*m_sidebar, VStack({}));
    m_split->sidebarWidth(250).sidebarLimits(200, 340);
    m_window.setContent(*m_split);
    buildToolbar();
    m_window.setTitleVisible(false);

    m_window.onKey([this](const KeyEvent& e) {
        if (e.primary() && e.key == Key::F) {
            if (m_search->node()->host()) m_search->node()->host()->setFocus(m_search->node().get(), true);
            return true;
        }
        if (e.alt() && e.key == Key::Left) {
            go(-1);
            return true;
        }
        if (e.alt() && e.key == Key::Right) {
            go(+1);
            return true;
        }
        if (e.primary() && e.key == Key::B) {
            m_split->toggleSidebar();
            return true;
        }
        return false;
    });
    applyJelly();
    show(m_options.page, true);
    if (m_options.screenshot.empty()) m_window.onClosed([this] { m_app.quit(); });
}

void Shell::rebuildSidebar(const std::string& filter) {
    const std::string needle = lower(filter);
    std::vector<SidebarItem> items;
    if (needle.empty() || lower(i18n::tr("Overview")).find(needle) != std::string::npos)
        items.push_back(SidebarItem("home", Icon::House, "Overview").withTile(theme().colors.blue));
    for (int c = 0; c < static_cast<int>(Category::Count); ++c) {
        const auto cat = static_cast<Category>(c);
        std::vector<SidebarItem> inCategory;
        for (const auto& p : m_pages) {
            if (p.category != cat || p.id == "home") continue;
            if (!needle.empty() && lower(p.title).find(needle) == std::string::npos &&
                lower(p.id).find(needle) == std::string::npos && lower(p.summary).find(needle) == std::string::npos)
                continue;
            inCategory.push_back(SidebarItem(p.id, p.icon, p.title).withTile(categoryColor(cat)));
        }
        if (inCategory.empty()) continue;
        items.push_back(SidebarItem::header(categoryTitle(cat)));
        for (auto& i : inCategory) items.push_back(std::move(i));
    }
    m_sidebar->setItems(std::move(items));
    if (!m_current.empty()) m_sidebar->node()->setSelection(m_current, false);
}

void Shell::go(int delta) {
    const int next = m_historyIndex + delta;
    if (next < 0 || next >= static_cast<int>(m_history.size())) return;
    m_historyIndex = next;
    show(m_history[static_cast<size_t>(next)], false);
}

void Shell::show(const std::string& id, bool record) {
    const Page* page = nullptr;
    for (const auto& p : m_pages)
        if (p.id == id) page = &p;
    if (!page) page = &m_pages.front();
    m_current = page->id;
    if (record) {
        if (m_historyIndex + 1 < static_cast<int>(m_history.size())) m_history.resize(static_cast<size_t>(m_historyIndex + 1));
        if (m_history.empty() || m_history.back() != m_current) m_history.push_back(m_current);
        m_historyIndex = static_cast<int>(m_history.size()) - 1;
    }
    if (m_nav) {
        m_nav->setBackEnabled(m_historyIndex > 0);
        m_nav->setForwardEnabled(m_historyIndex + 1 < static_cast<int>(m_history.size()));
    }
    if (m_title) m_title->setText(page->title);
    if (m_sidebar) m_sidebar->node()->setSelection(m_current, false);
    if (m_options.screenshot.empty()) m_app.settings().set("page", m_current);

    auto scroll = ScrollView(pageContent(*page)).scrollEdge(ScrollEdgeStyle::Soft, 28);
    m_detail = scroll.node();
    m_split->setDetail(scroll);
    if (page->autoOpen != AutoOpen::None && !m_options.screenshot.empty()) {
        const AutoOpen kind = page->autoOpen;
        m_app.after(0.3, [this, kind] { openFirstOverlay(*m_detail, kind); });
    }
}

void Shell::rebuildCurrent() {
    // Colours captured by a demo are values, so a theme change rebuilds the page to refresh them.
    m_app.post([this] { show(m_current, false); });
}

Element Shell::pageContent(const Page& page) {
    if (page.id == "home") return homeContent();
    std::vector<Element> col;
    col.push_back(HStack({Label(page.title).verbatim().font(TextStyle::LargeTitle), Spacer(),
                          chip(categoryTitle(page.category))})
                      .spacing(10));
    col.push_back(Label(page.summary).verbatim().secondary().lineLimit(5).fillWidth());
    const Snippet* snip = findSnippet(page.id);
    col.push_back(title(i18n::tr("Demo")));
    if (snip) {
        Element demo = snip->demo ? snip->demo() : snip->demoWindow(m_window);
        col.push_back(card({demo}));
    } else {
        col.push_back(card({Label("Not available in this build").secondary()}));
    }
    if (page.variants) {
        col.push_back(title(i18n::tr("Variants")));
        col.push_back(card({page.variants()}));
    }
    if (snip && !m_options.bare) {
        col.push_back(title(i18n::tr("Code")));
        col.push_back(codePanel(snip->code));
    }
    if (!page.header.empty())
        col.push_back(HStack({Label(i18n::tr("Header")).secondary().font(TextStyle::Footnote),
                              Label("#include <" + page.header + ">").verbatim().font(TextStyle::Footnote)})
                          .spacing(8)
                          .padding(Insets(4, 2)));
    return VStack(col).spacing(12).padding(Insets(m_options.bare ? 24 : 28, 28)).fillWidth().maxWidth(980);
}

Element Shell::homeContent() {
    auto hero = Canvas([](Painter& p, const Rect& r) {
                    const Theme& t = theme();
                    paintBackdrop(p, r);
                    const float d = std::min(r.height - 36, r.width * 0.28f);
                    for (int i = 0; i < 2; ++i) {
                        const Rect lens{r.x + r.width * (i == 0 ? 0.27f : 0.73f) - d / 2, r.center().y - d / 2, d, d};
                        p.drawShadow(lens, d / 2, t.colors.shadow, 18, {0, 5});
                        p.drawMaterial(lens, d / 2, i == 0 ? Material::Glass : Material::GlassClear);
                        p.drawIcon(i == 0 ? Icon::Sparkles : Icon::Photo, {lens.center().x - 12, lens.center().y - 24, 24, 24},
                                   t.colors.label, 1.2f);
                        p.drawText(i == 0 ? "Glass" : "GlassClear", {lens.x, lens.center().y + 6, lens.width, 22},
                                   t.font(TextStyle::Headline), t.colors.label, TextAlign::Center);
                    }
                    p.drawText("uikit", {r.x, r.y + 12, r.width, 24}, t.font(TextStyle::Headline), Color::white(0.9f),
                               TextAlign::Center);
                })
                    .height(200)
                    .fillWidth();
    std::vector<Element> col;
    col.push_back(Label("UIKit Gallery").font(TextStyle::LargeTitle));
    col.push_back(Label("Every uikit component, live and with the code that makes it. Use it to see what exists, to try it with your accent colour, in light and dark, with or without jelly, and to copy a snippet.")
                      .secondary()
                      .lineLimit(4)
                      .fillWidth());
    col.push_back(hero);
    col.push_back(title(i18n::tr("Categories")));
    std::vector<Element> buttons;
    for (int c = 0; c < static_cast<int>(Category::Count); ++c) {
        const auto cat = static_cast<Category>(c);
        std::string first;
        int count = 0;
        for (const auto& p : m_pages)
            if (p.category == cat && p.id != "home") {
                if (first.empty()) first = p.id;
                ++count;
            }
        if (first.empty()) continue;
        buttons.push_back(Button(categoryIcon(cat), categoryTitle(cat))
                              .controlSize(ControlSize::Large)
                              .tooltip(i18n::message("{n} pages", {{"n", std::to_string(count)}}))
                              .onClick([this, first] { show(first); }));
    }
    // The category buttons wrap in rows of four.
    std::vector<Element> rows;
    for (size_t i = 0; i < buttons.size(); i += 4) {
        const auto end = std::min(buttons.size(), i + 4);
        rows.push_back(HStack(std::vector<Element>(buttons.begin() + static_cast<long>(i), buttons.begin() + static_cast<long>(end)))
                           .spacing(10));
    }
    col.push_back(VStack(rows).spacing(10));
    col.push_back(Label("Keyboard: Ctrl+F searches, Alt+Left and Alt+Right go back and forward, Ctrl+B toggles the sidebar.")
                      .tertiary()
                      .font(TextStyle::Footnote)
                      .lineLimit(3)
                      .fillWidth());
    return VStack(col).spacing(12).padding(Insets(28)).fillWidth().maxWidth(980);
}

void Shell::applyJelly() {
    const bool reduced = reducedMotion();
    if (m_split) {
        m_split->node()->setJelly(m_jellyOn && !reduced ? std::optional<bool>(true) : std::optional<bool>(false));
        m_split->node()->setJellyIntensity(m_jellyIntensity);
    }
    if (m_toolbar) {
        m_toolbar->node()->setJelly(m_jellyOn && !reduced ? std::optional<bool>(true) : std::optional<bool>(false));
        m_toolbar->node()->setJellyIntensity(m_jellyIntensity);
    }
}

void Shell::restart() {
    m_app.settings().save();
    std::error_code ec;
    const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec) return;
    const std::string path = exe.string();
    const std::string page = m_current;
    execl(path.c_str(), path.c_str(), "--page", page.c_str(), static_cast<char*>(nullptr));
}

Element Shell::settingsPopoverContent() {
    Settings& s = m_app.settings();
    std::vector<std::string> languages;
    int languageIndex = 0;
    for (size_t i = 0; i < kLanguages.size(); ++i) {
        languages.emplace_back(i == 0 ? i18n::tr("Automatic") : kLanguages[i].name);
        if (s.getString("language") == kLanguages[i].code) languageIndex = static_cast<int>(i);
    }
    std::vector<std::string> scales;
    int scaleIndex = 0;
    for (size_t i = 0; i < kScales.size(); ++i) {
        scales.emplace_back(i == 0 ? i18n::tr("Automatic") : std::to_string(kScales[i]) + "%");
        if (s.getInt("scalePercent") == kScales[i]) scaleIndex = static_cast<int>(i);
    }
    auto reduce = Toggle("", s.getBool("reduceMotion")).onChange([this](bool on) {
        m_app.settings().set("reduceMotion", on);
        restart();
    });
    auto language = Picker(languages, languageIndex).onChange([this](int i) {
        m_app.settings().set("language", kLanguages[static_cast<size_t>(i)].code);
        restart();
    });
    auto scale = Picker(scales, scaleIndex).onChange([this](int i) {
        m_app.settings().set("scalePercent", kScales[static_cast<size_t>(i)]);
        restart();
    });
    return VStack({Label("Gallery settings").font(TextStyle::Headline),
                   Label("These options are read when libuikit starts, so changing one restarts the Gallery on the same page.")
                       .secondary()
                       .font(TextStyle::Footnote)
                       .lineLimit(4)
                       .width(300),
                   HStack({Label("Reduce animations").width(130), reduce}).spacing(10),
                   HStack({Label("Language").width(130), language}).spacing(10),
                   HStack({Label("Interface scale").width(130), scale}).spacing(10)})
        .spacing(12)
        .padding(18);
}

// Choosing an accent rebuilds the page (demos capture colours) and refreshes the menu's checkmarks.
std::vector<MenuItem> Shell::accentItems() {
    auto chosen = [this] {
        m_app.post([this] {
            m_accentMenu->setItems(accentItems());
            show(m_current, false);
        });
    };
    std::vector<MenuItem> items;
    items.push_back(MenuItem(i18n::tr("System accent"),
                             [this, chosen] {
                                 m_app.setAccentFollowsSystem(true);
                                 chosen();
                             })
                        .setChecked(m_app.accentFollowsSystem()));
    items.push_back(MenuItem::separator());
    for (const AccentChoice& a : accentChoices()) {
        const bool on = !m_app.accentFollowsSystem() && m_app.accentColor() == a.color;
        items.push_back(MenuItem(a.name,
                                 [this, chosen, color = a.color] {
                                     m_app.setAccentColor(color);
                                     chosen();
                                 })
                            .withDot(a.color)
                            .setChecked(on));
    }
    return items;
}

void Shell::buildToolbar() {
    auto sidebarButton = Button(Icon::Sidebar)
                             .style(ButtonStyle::Borderless)
                             .tooltip("Show or hide the sidebar (Ctrl+B)")
                             .onClick([this] { m_split->toggleSidebar(); });
    m_nav = std::make_shared<NavPill>(NavPill().onBack([this] { go(-1); }).onForward([this] { go(+1); }));
    m_nav->setBackEnabled(false);
    m_nav->setForwardEnabled(false);
    m_title = std::make_shared<Label>(Label("").verbatim().font(TextStyle::Headline).lineLimit(1));

    auto appearance = SegmentedControl({Segment(Icon::Display), Segment(Icon::Sun), Segment(Icon::Moon)},
                                       m_app.appearanceMode() == AppearanceMode::System ? 0
                                       : m_app.appearanceMode() == AppearanceMode::Light ? 1 : 2)
                          .tooltip("Appearance: follow the system, light or dark")
                          .onChange([this](int i) {
                              m_app.setAppearanceMode(i == 0 ? AppearanceMode::System
                                                      : i == 1 ? AppearanceMode::Light : AppearanceMode::Dark);
                              rebuildCurrent();
                          });

    m_accentMenu = std::make_shared<Menu>(Menu("Accent", accentItems()).icon(Icon::Paintbrush).borderless());
    m_accentMenu->tooltip("Accent colour");

    auto jelly = Toggle("Jelly", m_jellyOn).onChange([this](bool on) {
        m_jellyOn = on;
        applyJelly();
    });
    jelly.tooltip("Elastic jelly deformation of controls (for this window only)");
    if (reducedMotion()) jelly.disabled();
    auto intensity = Slider(m_jellyIntensity, 0.0f, 1.5f).step(0.1f).width(86).onChange([this](float v) {
        m_jellyIntensity = v;
        applyJelly();
    });
    intensity.tooltip("Jelly intensity: 0 = flat, 1 = designed, 1.5 = extra gelatin");
    if (reducedMotion()) intensity.disabled();

    auto popover = std::make_shared<Popover>(Popover(settingsPopoverContent()));
    auto gear = std::make_shared<Button>(Button(Icon::Gear).style(ButtonStyle::Borderless).tooltip("Gallery settings"));
    std::weak_ptr<ButtonView> weakGear = gear->node();
    gear->onClick([popover, weakGear]() mutable {
        if (auto g = weakGear.lock()) popover->show(Element(g));
    });

    auto bar = std::make_shared<Toolbar>(Toolbar({sidebarButton, *m_nav, *m_title, Spacer(),
                                                  ToolbarGroup({*m_accentMenu}), appearance,
                                                  ToolbarGroup({jelly, intensity}), *gear}));
    m_toolbar = bar;
    m_window.setToolbar(*bar);
}

}  // namespace

int runGallery(const Options& options) {
    if (!options.page.empty()) {
        bool known = false;
        for (const auto& [id, category] : pageIndex()) known = known || id == options.page;
        if (!known) {
            std::fprintf(stderr, "uikit-gallery: unknown page '%s' (see --list-pages)\n", options.page.c_str());
            return 2;
        }
    }
    prepareEnvironment(options);
    App app("uikit-gallery");
    const std::string title = i18n::tr("UIKit Gallery");
    const bool bare = options.bare;
    const int width = options.width > 0 ? options.width : (bare ? 820 : 1200);
    const int height = options.height > 0 ? options.height : (bare ? 640 : 780);
    auto& window = app.createWindow({.title = title,
                                     .width = width,
                                     .height = height,
                                     .minWidth = 640,
                                     .minHeight = 480,
                                     .autosaveName = options.screenshot.empty() ? "main" : ""});
    if (!options.accent.empty()) {
        for (const AccentChoice& a : accentChoices())
            if (lower(a.name) == lower(options.accent)) app.setAccentColor(a.color);
    }
    Shell shell(app, window, options);
    shell.start();
    return app.run();
}

}  // namespace gallery
