#include "uikit/ui_translation.hpp"
#include "window_root.hpp"

#include <algorithm>
#include <cmath>

#include "../render/embedded.hpp"
#include "../render/font.hpp"
#include "uikit/app.hpp"
#include "uikit/jelly.hpp"
#include "uikit/jelly_spring.hpp"
#include "uikit/painter.hpp"
#include "uikit/widgets/image.hpp"

namespace uikit {

namespace {

/// Close / minimize / zoom. One widget so hovering anywhere over the group reveals all glyphs.
/// Liquid Glass beads (15pt, 5pt gap, 20pt pitch) with the GTK jelly demo physics (gtkbutton.c):
/// press 1.12 at 950/18, drag stretches along the pointer anchored on the rim, release springs back.
class TrafficLightsView final : public Widget {
public:
    std::function<void()> onClose, onMinimize, onZoom;
    bool key = true;

    Size measureContent(Size /*available*/) override {
        const auto& m = theme().metrics;
        return {m.trafficLightSize * 3 + m.trafficLightSpacing * 2, m.trafficLightSize};
    }
    [[nodiscard]] bool isInteractive() const override { return true; }

    [[nodiscard]] Rect light(int i) const {
        const auto& m = theme().metrics;
        Rect f = frame();
        const float pitch = m.trafficLightSize + m.trafficLightSpacing;
        return {f.x + static_cast<float>(i) * pitch, f.center().y - m.trafficLightSize * 0.5f, m.trafficLightSize,
                m.trafficLightSize};
    }
    [[nodiscard]] int lightAt(Point p) const {
        for (int i = 0; i < 3; ++i) {
            if (light(i).outset(2).contains(p)) return i;
        }
        return -1;
    }

    bool onPointerDown(const PointerEvent& e) override {
        if (e.button != MouseButton::Left) return false;
        m_pressedLight = lightAt(e.position);
        if (m_pressedLight < 0) return false;
        m_leftDown = true;
        m_dragging = false;
        m_pressPoint = e.position;
        m_dragDx = m_dragDy = 0;
        m_springT = now();
        // gtkbutton.c: traffic-light dots grow under the finger (1.12, 950/18).
        m_jelly[m_pressedLight].setAmount(jellyAmount());
        m_jelly[m_pressedLight].pullAt(1.120f, 1.120f, 0.5f, 0.5f, 950.0f, 18.0f);
        invalidate();
        return true;
    }
    void onPointerMove(const PointerEvent& e) override {
        const int over = lightAt(e.position);
        if (over != m_overLight) {
            m_overLight = over;
            invalidate();
        }
        if (!m_leftDown || m_pressedLight < 0) return;
        const float dx = e.position.x - m_pressPoint.x;
        const float dy = e.position.y - m_pressPoint.y;
        const float dist = std::hypot(dx, dy);
        if (!m_dragging && dist > 8.0f) {
            m_dragging = true;
            m_springT = now();
        }
        if (!m_dragging) return;
        m_dragDx = dx;
        m_dragDy = dy;
        // pulsar_stretch_dot(): stretch along the pointer (max 1.22), shrink across to keep the
        // volume, anchor on the rim in the drag direction (easing from the centre over 40 px),
        // and slide up to 6 px only beyond 70 px. No free dragging: the dot springs home.
        detail::JellyDeform& j = m_jelly[m_pressedLight];
        float angle = std::atan2(dy, dx);
        if (dist < 4.0f) {
            const float len = std::hypot(j.dx, j.dy);
            angle = len > 0.001f ? std::atan2(j.dy, j.dx) : 0.0f;
        }
        const Rect r = light(m_pressedLight);
        const float w = r.width, h = r.height;
        const float rad = std::min(w, h) * 0.5f;
        float ax = (w * 0.5f - rad * std::cos(angle)) / w;
        float ay = (h * 0.5f - rad * std::sin(angle)) / h;
        const float t = std::clamp((dist - 4.0f) / 40.0f, 0.0f, 1.0f);
        ax = 0.5f + (ax - 0.5f) * t;
        ay = 0.5f + (ay - 0.5f) * t;
        const float along = std::clamp(1.0f + dist / 220.0f, 1.0f, 1.22f);
        const float across = std::clamp(1.0f / std::sqrt(along), 0.86f, 1.0f);
        const float slide = dist > 70.0f ? std::min((dist - 70.0f) * 0.05f, 6.0f) : 0.0f;
        j.pullDir(along, across, angle, slide, std::clamp(ax, 0.0f, 1.0f), std::clamp(ay, 0.0f, 1.0f), 300.0f, 26.0f);
        invalidate();
    }
    void onPointerUp(const PointerEvent& e) override {
        const int which = m_pressedLight;
        const bool dragged = m_dragging;
        m_pressedLight = -1;
        m_leftDown = false;
        m_dragging = false;
        m_dragDx = m_dragDy = 0;
        if (which >= 0) {
            detail::JellyDeform& j = m_jelly[which];
            if (dragged)
                j.pullAt(1.0f, 1.0f, j.ax, j.ay, 300.0f, 8.0f);  // pulsar_dot_drag_end
            else
                j.pullAt(1.0f, 1.0f, 0.5f, 0.5f, 520.0f, 12.0f);  // click release
            m_springT = now();
        }
        invalidate();
        if (which < 0 || dragged || lightAt(e.position) != which) return;
        if (which == 0 && onClose) onClose();
        if (which == 1 && onMinimize) onMinimize();
        if (which == 2 && onZoom) onZoom();
    }
    void onHoverChanged(bool /*hovered*/) override {
        m_overLight = -1;
        invalidate();
    }

    void draw(Painter& p) override {
        const bool showGlyphs = (isHovered() || m_leftDown) && !m_dragging;
        const double tNow = now();
        const float dt = m_springT > 0.0 ? static_cast<float>(tNow - m_springT) : 0.0f;
        m_springT = tNow;
        bool animating = false;
        bool raised[3] = {false, false, false};
        for (int i = 0; i < 3; ++i) {
            detail::JellyDeform& j = m_jelly[i];
            j.step(dt);
            if (!j.settled()) animating = true;
            // The bead being pressed or stretched is drawn last, above its neighbours. The GTK jelly
            // patch does the same second pass, otherwise a stretch goes under the next dot.
            raised[i] = (m_leftDown && m_pressedLight == i) || j.active();
        }
        auto paintLight = [&](int i) {
            const Rect r = light(i);
            detail::JellyDeform& j = m_jelly[i];
            const bool pressed = m_leftDown && m_pressedLight == i;
            const ImageData* art = artFor(i, key, showGlyphs);
            if (!art) return;
            // Same PNG as the GTK theme's pulsar-dots (30 px for 15 pt); the jelly deformation warps
            // the bead itself along the drag direction (rotated, anchored on the rim), not just its box.
            const Affine2D xf = j.affine(r);
            if (pressed) p.pushOpacity(0.86f);
            p.drawImageAffine(r, *art, xf);
            if (pressed) p.popOpacity();
        };
        for (int i = 0; i < 3; ++i)
            if (!raised[i]) paintLight(i);
        for (int i = 0; i < 3; ++i)
            if (raised[i]) paintLight(i);
        if (animating) requestAnimationFrame();  // only while a spring moves; none at rest
    }

private:
    const ImageData* artFor(int lightIndex, bool keyWindow, bool hovered) {
        static const std::span<const unsigned char> kEncoded[3][3] = {
            {embedded::close_png, embedded::close_hover_png, embedded::close_backdrop_png},
            {embedded::minimize_png, embedded::minimize_hover_png, embedded::minimize_backdrop_png},
            {embedded::maximize_png, embedded::maximize_hover_png, embedded::maximize_backdrop_png},
        };
        const int variant = (!keyWindow && !hovered) ? 2 : hovered ? 1 : 0;
        auto& slot = m_art[lightIndex][variant];
        if (!slot) slot = ImageData::decode(kEncoded[lightIndex][variant]);
        return slot.get();
    }

    std::shared_ptr<ImageData> m_art[3][3];
    int m_pressedLight = -1;
    int m_overLight = -1;
    bool m_leftDown = false;
    bool m_dragging = false;
    Point m_pressPoint{};
    float m_dragDx = 0, m_dragDy = 0;
    double m_springT = 0;
    detail::JellyDeform m_jelly[3];
};

}  // namespace

/// Title bar strip: draggable, traffic lights on the left, centred title or a leading title
/// followed by toolbar items.
class TitleBarView final : public Widget {
public:
    TitleBarView() : m_lights(std::make_shared<TrafficLightsView>()) {
        setDragRegion(true);
        addChild(m_lights);
    }
    std::string title;
    bool titleVisible = true;
    bool key = true;
    bool fullSize = false;
    float leadingEdge = 0;
    std::shared_ptr<TrafficLightsView> m_lights;
    std::shared_ptr<Widget> toolbar;
    std::weak_ptr<Widget> content;  // owner content, asked live for its title-bar flags

    void setToolbar(std::shared_ptr<Widget> t) {
        if (toolbar) removeChild(toolbar.get());
        toolbar = std::move(t);
        if (toolbar) addChild(toolbar);
    }
    [[nodiscard]] float height() const { return toolbar ? theme().metrics.titlebarHeight : 32.0f; }
    [[nodiscard]] Font titleFont() const {
        return toolbar ? theme().font(TextStyle::Title3) : theme().font(TextStyle::Headline);
    }
    [[nodiscard]] float titleStart() const {
        float start = m_lights->frame().right() + 16;
        if (fullSize && leadingEdge > 0) start = std::max(start, leadingEdge + 9);
        return start;
    }

    Size measureContent(Size available) override {
        m_lights->measure(available);
        if (toolbar) toolbar->measure({available.width, height()});
        return {available.width, height()};
    }
    void arrangeContent(const Rect& content) override {
        const auto& m = theme().metrics;
        Size s = m_lights->measure(content.size());
        // Traffic lights centre in the strip but never sink below a 32pt bar's centre line
        // when there's a tall toolbar (macOS keeps them aligned with toolbar items).
        m_lights->arrange({content.x + m.trafficLightInset - m.trafficLightSize * 0.5f + 2,
                           content.center().y - s.height * 0.5f, s.width, s.height});
        if (toolbar) {
            float x = titleStart();
            if (showsTitle()) x += std::ceil(measureTitle()) + 13;
            float right = content.right() - 12;
            toolbar->measure({std::max(0.0f, right - x), content.height});
            toolbar->arrange({x, content.y, std::max(0.0f, right - x), content.height});
        }
    }
    [[nodiscard]] float measureTitle() const;
    [[nodiscard]] bool showsTitle() const { return titleVisible && !title.empty(); }

    void draw(Painter& p) override {
        const Theme& t = theme();
        Rect r = frame();
        auto owner = content.lock();
        const bool blurBar = fullSize && owner && owner->titleBarBlurBar();
        if (fullSize && owner) {
            // The band never starts before the content's leading edge, so the sidebar keeps its own
            // glass: the sidebar material and the title bar material are two separate surfaces.
            const float x = leadingEdge > 0 ? leadingEdge : r.x;
            const float bandW = std::max(0.0f, r.right() - x);
            if (blurBar) {
                // Files: a distinct frosted toolbar bar over the content, no separator line.
                p.drawMaterial({x, r.y, bandW, r.height}, {}, t.material(Material::Titlebar));
            } else {
                // Other apps: only while content is scrolled under the toolbar, a soft content-only
                // scroll edge fades in; at rest the top stays completely clear.
                const float progress = std::clamp(owner->titleBarScrollProgress(), 0.0f, 1.0f);
                if (progress > 0.001f && bandW > 0.0f) {
                    MaterialStyle m = t.material(Material::Titlebar);
                    m.blurRadius = 10;
                    m.fadeBottom = 0.32f;
                    p.pushOpacity(progress);
                    p.drawMaterial({x, r.y, bandW, r.height + 12}, {}, m);
                    p.popOpacity();
                }
            }
        }
        if (showsTitle()) {
            Font f = titleFont();
            Color c = key ? t.colors.label : t.colors.tertiaryLabel;
            float w = p.measureText(title, f);
            float left = titleStart();
            float x = toolbar ? left : std::max(left, r.center().x - w * 0.5f);
            float limit = toolbar ? toolbar->frame().x - 8 : r.right() - 12;
            p.pushClip({left, r.y, std::max(0.0f, limit - left), r.height});
            p.drawText(title, {x, r.y, w, r.height}, f, c);
            p.popClip();
        }
        paintChildren(p);
    }
};

float TitleBarView::measureTitle() const { return title.empty() ? 0.0f : render::measureText(title, titleFont()); }

WindowRootView::WindowRootView() : m_titleBar(std::make_shared<TitleBarView>()) {
    addChild(m_titleBar);
    m_titleBar->m_lights->onClose = [this] {
        if (onClose) onClose();
    };
    m_titleBar->m_lights->onMinimize = [this] {
        if (onMinimize) onMinimize();
    };
    m_titleBar->m_lights->onZoom = [this] {
        if (onZoom) onZoom();
    };
}

void WindowRootView::setContent(std::shared_ptr<Widget> content) {
    if (m_content) removeChild(m_content.get());
    m_content = std::move(content);
    // Content goes below the title bar in z-order so the traffic lights stay clickable.
    if (m_content) insertChild(0, m_content);
}

void WindowRootView::setToolbar(std::shared_ptr<Widget> toolbar) {
    m_titleBar->setToolbar(std::move(toolbar));
    invalidateLayout();
}

void WindowRootView::setTitle(const std::string& title) {
    m_titleBar->title = uiText(title);
    invalidateLayout();
}

void WindowRootView::setTitleVisible(bool visible) {
    m_titleBar->titleVisible = visible;
    invalidateLayout();
}

void WindowRootView::setChromeHidden(bool hidden) {
    m_chrome.animateTo(hidden ? 0.0f : 1.0f, now(), Transition{0.3f, Curve::EaseInOut});
    invalidate();
}

void WindowRootView::setWindowState(bool maximized, bool key, bool transparent, bool fullscreen) {
    m_fullscreen = fullscreen;
    m_maximized = maximized || fullscreen;
    m_key = key;
    m_transparent = transparent;
    m_titleBar->key = key;
    m_titleBar->m_lights->key = key;
}

void WindowRootView::configure(bool dialog, float cornerRadius, float backgroundOpacity, bool compositorFrame) {
    m_dialog = dialog;
    m_compositorFrame = compositorFrame;
    m_radius = cornerRadius;
    m_backgroundOpacity = std::clamp(backgroundOpacity, 0.0f, 1.0f);
}

float WindowRootView::windowRadius() const {
    if (m_compositorFrame) return 0.0f;
    return m_transparent && !m_maximized ? (m_radius >= 0 ? m_radius : theme().metrics.windowRadius) : 0.0f;
}

float WindowRootView::titleBarHeight() const { return (m_dialog || m_fullscreen) ? 0.0f : m_titleBar->height(); }

Size WindowRootView::measureContent(Size available) { return available; }

void WindowRootView::arrangeContent(const Rect& content) {
    const float barH = titleBarHeight();
    const bool fullSize = m_content && m_content->extendsIntoTitleBar();
    if (m_content) {
        Rect area = fullSize ? content : Rect{content.x, content.y + barH, content.width, content.height - barH};
        m_content->measure(area.size());
        m_content->arrange(area);
    }
    m_titleBar->fullSize = fullSize;
    m_titleBar->content = m_content;
    m_titleBar->leadingEdge = fullSize ? m_content->titleBarLeadingEdge() : 0.0f;
    m_titleBar->measure({content.width, barH});
    m_titleBar->arrange({content.x, content.y, content.width, barH});
}
void WindowRootView::draw(Painter& p) {
    const Theme& t = theme();
    const float radius = windowRadius();
    Rect bounds = frame();
    p.fillRoundedRect(bounds, radius, t.colors.windowBackground.withAlpha(m_backgroundOpacity));
    p.pushClip(bounds, radius);
    // Chrome can be faded out (media playback); fully hidden in fullscreen, like macOS.
    const float chrome = (m_fullscreen || m_dialog) ? 0.0f : sample(m_chrome);
    m_titleBar->setOpacity(chrome);
    paintChildren(p);
    p.popClip();
}

void WindowRootView::paintWindowFrame(Painter& p) {
    const float radius = windowRadius();
    if (radius <= 0) return;
    const Theme& t = theme();
    const float px = 1.0f / p.scale();
    Rect bounds = frame();
    if (m_dialog) {
        p.strokeRoundedRect(bounds, radius, t.isDark() ? Color::white(0.16f) : Color::black(0.16f), px);
        return;
    }
    p.strokeRoundedRect(bounds, radius, t.colors.windowBorder, px);
    p.strokeRoundedRect(bounds.inset(px), radius - px, t.colors.windowHighlight, px);
}

}  // namespace uikit
