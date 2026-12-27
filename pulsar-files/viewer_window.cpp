// The viewer window: `pulsar-files --viewer <file>`. A separate process (so Files stays usable and a crash can't take
// it down) that shows the same DocumentView as Quick Look, in viewer mode, with the plugin's toolbar.

#include <unistd.h>

#include <cmath>
#include <filesystem>
#include <iostream>
#include <map>
#include <sstream>

#include <uikit/i18n.hpp>
#include <uikit/uikit.hpp>
#include <uikit/widgets/button.hpp>
#include <uikit/widgets/toolbar.hpp>

#include "applications.hpp"
#include "doc_view.hpp"

namespace fs = std::filesystem;
using namespace uikit;
using uikit::i18n::tr;

namespace finder {

namespace {

// A toolbar button whose icon is drawn with the Painter, for the symbols the built-in icon set lacks (flip, eraser,
// undo, redo, rotate, the current highlight colour). It is an ordinary ButtonView otherwise: same bezel, hover, tooltip.
class GlyphButtonView : public ButtonView {
public:
    GlyphButtonView() : ButtonView("") {}
    void setGlyph(Glyph g, const std::string& color) {
        if (g == m_glyph && color == m_color) return;
        m_glyph = g;
        m_color = color;
        invalidate();
    }
    void draw(Painter& p) override {
        ButtonView::draw(p);
        const Rect f = frame();
        Color c = theme().colors.label;
        if (auto fg = foreground()) c = *fg;
        if (!isEnabled()) c = c.multipliedAlpha(0.8f);
        const Point o = f.center();
        const float w = 1.15f;
        auto line = [&](float x0, float y0, float x1, float y1) { p.drawLine({o.x + x0, o.y + y0}, {o.x + x1, o.y + y1}, c, w); };
        // A circular arrow: angles run clockwise on screen. `head` is where the arrow point is.
        auto arrow = [&](float r, float from, float to) {
            const float pi = 3.14159265f;
            const int n = 18;
            Point prev{};
            for (int i = 0; i <= n; ++i) {
                const float a = (from + (to - from) * static_cast<float>(i) / static_cast<float>(n)) * pi / 180.0f;
                const Point q{o.x + r * std::cos(a), o.y + r * std::sin(a)};
                if (i) p.drawLine(prev, q, c, w);
                prev = q;
            }
            const float a = to * pi / 180.0f;
            const float dir = to > from ? 1.0f : -1.0f;
            const float tx = -std::sin(a) * dir, ty = std::cos(a) * dir;  // direction of travel at the tip
            for (float side : {-1.0f, 1.0f}) {
                const float k = 0.62f * side;  // about 36 degrees
                const float hx = tx * std::cos(k) - ty * std::sin(k), hy = tx * std::sin(k) + ty * std::cos(k);
                p.drawLine(prev, {prev.x - hx * 4.2f, prev.y - hy * 4.2f}, c, w);
            }
        };
        switch (m_glyph) {
            case Glyph::None: break;
            case Glyph::Flip: {
                for (float y : {-6.0f, -2.0f, 2.0f}) line(0, y, 0, y + 2.0f);  // the dashed mirror line
                const float x0 = 1.8f, x1 = 6.6f;
                p.fillTriangle({o.x - x0, o.y - 5.0f}, {o.x - x0, o.y + 5.0f}, {o.x - x1, o.y + 5.0f}, c.multipliedAlpha(0.35f), 0.5f);
                line(-x0, -5, -x0, 5); line(-x0, 5, -x1, 5); line(-x1, 5, -x0, -5);
                line(x0, -5, x0, 5); line(x0, 5, x1, 5); line(x1, 5, x0, -5);
                break;
            }
            case Glyph::Eraser: {
                // A slanted block (the rubber) with its band, standing on a line.
                const float c0x = -0.5f, c0y = -1.5f, L = 9.0f, W = 5.4f, k = 0.70710678f;
                auto corner = [&](float a, float b) { return Point{o.x + c0x + (k * a + k * b) * 0.5f, o.y + c0y + (-k * a + k * b) * 0.5f}; };
                const Point q0 = corner(L, W), q1 = corner(L, -W), q2 = corner(-L, -W), q3 = corner(-L, W);
                p.drawLine(q0, q1, c, w); p.drawLine(q1, q2, c, w); p.drawLine(q2, q3, c, w); p.drawLine(q3, q0, c, w);
                p.drawLine(corner(-L * 0.2f, W), corner(-L * 0.2f, -W), c, w);
                p.fillTriangle(corner(-L, W), corner(-L, -W), corner(-L * 0.2f, -W), c.multipliedAlpha(0.3f), 0.0f);
                p.fillTriangle(corner(-L, W), corner(-L * 0.2f, -W), corner(-L * 0.2f, W), c.multipliedAlpha(0.3f), 0.0f);
                line(-5.5f, 6.2f, 6.2f, 6.2f);
                break;
            }
            case Glyph::ColorDot: {
                unsigned rgb = m_color.size() == 7 ? static_cast<unsigned>(std::strtoul(m_color.c_str() + 1, nullptr, 16)) : 0xffeb3b;
                p.fillCircle(o, 5.8f, Color::hex(rgb));
                p.strokeCircle(o, 5.8f, c.multipliedAlpha(0.45f), 1.0f);
                break;
            }
            case Glyph::Undo: arrow(5.2f, 25.0f, -205.0f); break;
            case Glyph::Redo: arrow(5.2f, 155.0f, 385.0f); break;
            case Glyph::RotateRight: arrow(5.2f, 25.0f, 305.0f); break;
        }
    }

private:
    Glyph m_glyph = Glyph::None;
    std::string m_color;
};

}  // namespace

bool launchViewerWindow(const std::string& path, std::string* error) {
    std::string exe;
    if (const char* e = std::getenv("PULSAR_FILES_VIEWER_EXE"); e && *e) exe = e;
    else {
        char buf[4096];
        const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        exe = n > 0 ? std::string(buf, static_cast<std::size_t>(n)) : std::string("pulsar-files");
    }
    return spawnDetachedProcess({exe, "--viewer", path}, error);
}

int runViewerProcess(const std::string& rawPath) {
    const std::string path = fs::absolute(rawPath).string();
    const std::string extension = [&] {
        std::string e = fs::path(path).extension().string();
        if (!e.empty()) e.erase(0, 1);
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return std::tolower(c); });
        return e;
    }();
    const PluginInfo* plugin = PluginRegistry::instance().find(mimeTypeFor(path), extension, "viewer");
    if (!plugin) {
        std::cerr << "pulsar-files --viewer: no viewer plugin handles " << path << "\n";
        return 2;
    }
    App app("files-viewer", UIKIT_DESKTOP_ID);
    auto& window = app.createWindow({.title = fs::path(path).filename().string(), .width = 1000, .height = 760, .minWidth = 520, .minHeight = 380, .autosaveName = "viewer"});
    auto view = std::make_shared<DocumentView>(DocumentView::Mode::Viewer, *plugin);
    window.setContent(Element(view));

    // Toolbar: one button per action the view offers; their enabled and toggled states follow the view.
    struct Entry { std::string id; std::shared_ptr<ButtonView> node; };
    auto entries = std::make_shared<std::vector<Entry>>();
    std::vector<Element> groups[3];
    const char* order[] = {"view", "tools", "file"};
    for (const auto& a : view->actions()) {
        // One ButtonView per action; the ones whose icon the built-in set lacks draw it themselves.
        std::shared_ptr<ButtonView> node;
        if (a.glyph != Glyph::None) {
            auto gb = std::make_shared<GlyphButtonView>();
            gb->setGlyph(a.glyph, a.glyphColor);
            node = gb;
        } else {
            node = std::make_shared<ButtonView>("");
            node->setIcon(a.icon);
        }
        node->setStyle(ButtonStyle::Borderless);
        node->setTooltip(a.tooltip);
        const std::string id = a.id;
        std::weak_ptr<ButtonView> weakNode = node;
        node->setOnClick([view, id, weakNode] { view->perform(id, weakNode.lock().get()); });
        entries->push_back({id, node});
        for (int g = 0; g < 3; ++g) if (a.group == order[g]) groups[g].push_back(Element(node));
    }
    std::vector<Element> items;
    for (int g = 0; g < 3; ++g) {
        if (groups[g].empty()) continue;
        auto tg = std::make_shared<ToolbarGroupView>();
        for (const auto& el : groups[g]) tg->addChild(el.widget());
        items.push_back(Element(tg));
        if (g == 1) items.push_back(Spacer());
    }
    auto tb = std::make_shared<ToolbarView>();
    for (const auto& el : items) tb->addChild(el.widget());
    window.setToolbar(Element(tb));
    auto refresh = [view, entries] {
        const auto actions = view->actions();
        for (auto& e : *entries) {
            for (const auto& a : actions) {
                if (a.id != e.id) continue;
                e.node->setDisabled(!a.enabled);
                e.node->setStyle(a.toggled ? ButtonStyle::Default : ButtonStyle::Borderless);
                e.node->setTooltip(a.tooltip);
                if (auto* gb = dynamic_cast<GlyphButtonView*>(e.node.get())) gb->setGlyph(a.glyph, a.glyphColor);
            }
        }
    };
    view->onActionsChanged = refresh;
    view->onTitleChanged = [&window](const std::string& t) { window.setTitle(t); };
    view->onFullscreenRequested = [&window](bool f) { window.setFullscreen(f); window.setChromeHidden(f); };
    window.onCloseRequested([&window, view]() {
        if (!view->hasUnsavedChanges()) return true;
        view->requestClose([&window] { window.close(); });
        return false;
    });
    window.onKey([&window, view](const KeyEvent& e) {
        if (e.primary() && e.key == Key::W) { view->requestClose([&window] { window.close(); }); return true; }
        return false;
    });
    view->open(path);
    refresh();

    // FILES_VIEWER_DEMO=step,step,...: scripted steps for screenshots and tests (see DocumentView::demoStep).
    if (const char* demo = std::getenv("FILES_VIEWER_DEMO")) {
        std::stringstream steps(demo);
        std::string step;
        double at = 0.8;
        while (std::getline(steps, step, ',')) {
            if (step.rfind("wait:", 0) == 0) { at += std::atof(step.c_str() + 5); continue; }
            app.after(at, [view, step] { view->demoStep(step); });
            at += 0.35;
        }
    }
    return app.run();
}

}  // namespace finder
