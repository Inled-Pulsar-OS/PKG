#include "doc_view.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

#include <uikit/i18n.hpp>
#include <uikit/jelly.hpp>

#include "file_model.hpp"
#include "rgba_file_host.hpp"
#include "spinner.hpp"
#include "viewer_tips.hpp"

namespace fs = std::filesystem;
using namespace uikit;
using uikit::i18n::tr;

namespace finder {

namespace {
constexpr float kMargin = 14, kGap = 12, kStatusH = 28;
const struct { const char* name; const char* hex; } kColors[] = {
    {"Yellow", "#ffeb3b"}, {"Green", "#69f0ae"}, {"Blue", "#40c4ff"}, {"Pink", "#ff80ab"}, {"Orange", "#ffab40"}};

Color hexColor(const std::string& h, float a) {
    const unsigned v = h.size() == 7 ? static_cast<unsigned>(std::strtoul(h.c_str() + 1, nullptr, 16)) : 0xffeb3b;
    return Color::hex(v, a);
}

std::string ext(const std::string& path) {
    std::string e = fs::path(path).extension().string();
    if (!e.empty()) e.erase(0, 1);
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return std::tolower(c); });
    return e;
}

bool pngSize(const std::string& file, int* w, int* h) {
    std::ifstream f(file, std::ios::binary);
    unsigned char b[24];
    if (!f.read(reinterpret_cast<char*>(b), 24) || std::memcmp(b + 1, "PNG", 3) != 0) return false;
    *w = b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19];
    *h = b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23];
    return *w > 0 && *h > 0;
}

std::vector<std::string> g_ocrInstalled;
bool g_ocrProbed = false;
std::mutex g_ocrMutex;
std::vector<std::string> ocrLanguages() {
    std::lock_guard<std::mutex> lock(g_ocrMutex);
    if (!g_ocrProbed) { g_ocrInstalled = ocr::installedLanguages(); g_ocrProbed = true; }
    const char* loc = std::getenv("LC_ALL");
    if (!loc || !*loc) loc = std::getenv("LC_MESSAGES");
    if (!loc || !*loc) loc = std::getenv("LANG");
    std::string over;
    if (const char* e = std::getenv("PULSAR_FILES_OCR_LANGS")) over = e;
    else over = App::current().settings().getString("ocr.languages", "");
    return ocr::languagesFor(loc ? loc : "en", over, g_ocrInstalled);
}
}  // namespace

// --- construction ---------------------------------------------------------------------------------------------

DocumentView::DocumentView(Mode mode, PluginInfo plugin) : m_mode(mode), m_plugin(std::move(plugin)) {
    m_isPdf = m_plugin.id == "es.inled.files.pdf" || m_plugin.mime == std::vector<std::string>{"application/pdf"};
    m_fit = m_isPdf ? Fit::Width : Fit::Page;
    m_canEdit = m_plugin.can("edit");
    m_canOcr = m_plugin.can("ocr");
    m_physics.setAxes(true, true);
    m_searchField = std::make_shared<TextFieldView>(tr("Search"));
    m_searchField->setStyle(TextFieldStyle::Search);
    m_searchField->setOnChange([this](const std::string& q) { runSearch(q); });
    m_searchField->setOnSubmit([this](const std::string&) { stepMatch(1); });
    m_gotoField = std::make_shared<TextFieldView>(tr("Page"));
    m_gotoField->setOnSubmit([this](const std::string& t) {
        const int n = std::atoi(t.c_str());
        if (n >= 1 && n <= static_cast<int>(m_pages.size())) goToPage(n - 1);
        m_gotoOpen = false;
        m_gotoField->setHidden(true);
        invalidateLayout();
    });
    m_rangeField = std::make_shared<TextFieldView>(tr("All pages"));
    for (auto& f : {m_searchField, m_gotoField, m_rangeField}) {
        f->setHidden(true);
        addChild(f);
    }
}

DocumentView::~DocumentView() {
    m_cancel->store(true);
    ++m_generation;
    if (m_session) {
        // The helper is stopped off the UI thread: closing waits for the process to leave.
        std::thread([s = m_session] { s->shutdown(); }).detach();
    }
}

void DocumentView::open(const std::string& path) {
    m_path = path;
    m_name = fs::path(path).filename().string();
    m_loading = true;
    m_failed = false;
    m_pages.clear();
    ++m_generation;
    m_session = std::make_shared<DocumentSession>(m_plugin);
    if (onTitleChanged) onTitleChanged(m_name);
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, session = m_session, path, gen = m_generation] {
        DocumentSession::OpenInfo info = session->open(path);
        App::current().post([this, weak, info = std::move(info), gen] {
            if (!weak.lock() || gen != m_generation) return;
            applyOpenInfo(info);
        });
    }).detach();
    requestAnimationFrame();
}

void DocumentView::applyOpenInfo(const DocumentSession::OpenInfo& info) {
    m_loading = false;
    if (!info.ok) {
        m_failed = true;
        m_error = info.needsPassword ? tr("This PDF is protected with a password. Open it with another application.") : tr(info.error.c_str());
        invalidate();
        return;
    }
    m_meta = info.metadata;
    m_saveOps = info.saveOps;
    m_canEdit = m_plugin.can("edit") && !m_saveOps.empty();
    m_canRemove = m_isPdf && m_mode == Mode::Viewer && std::find(m_saveOps.begin(), m_saveOps.end(), "remove_highlight") != m_saveOps.end();
    m_canOcr = m_plugin.can("ocr");
    m_hasText = info.hasText;
    m_pages.assign(static_cast<std::size_t>(std::max(1, info.pages)), Page{});
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        const auto sz = i < info.sizes.size() ? info.sizes[i] : info.defaultSize;
        m_pages[i].w = sz.first;
        m_pages[i].h = sz.second;
    }
    applyFit();
    relayout();
    if (m_restore.valid) {
        m_restore.valid = false;
        m_fit = m_restore.fit;
        if (m_fit == Fit::Custom) m_zoom = m_restore.zoom;
        relayout();
        m_physics.setOffset({std::clamp(m_restore.off.x, 0.0f, m_physics.maxOffset().x), std::clamp(m_restore.off.y, 0.0f, m_physics.maxOffset().y)});
    }
    if (!m_hasText && m_isPdf && m_mode == Mode::Viewer && m_canOcr)
        showBanner(tr("This looks like a scanned document. Recognise its text to select and search it."),
                   {{{}, tr("Recognise Text"), [this] { ocrAll(); }, true}});
    notifyActions();
    invalidateLayout();
    if (m_canRemove) fetchFileHighlights();
    if (onLoaded) onLoaded();
}

// --- geometry -------------------------------------------------------------------------------------------------

Rect DocumentView::viewport() const {
    Rect r = frame();
    if (m_mode == Mode::Viewer && !m_slides) r.height = std::max(0.0f, r.height - kStatusH);
    return r;
}

DocumentView::Xf DocumentView::xf(int i) const {
    if (i < 0 || i >= static_cast<int>(m_pages.size())) return {0, false, false};
    return m_isPdf ? Xf{m_pages[i].rot, false, false} : Xf{m_pages[0].rot, m_flipH, m_flipV};
}

void DocumentView::toView(const Xf& x, float u, float v, float* a, float* b) {
    if (x.fh) u = 1 - u;
    if (x.fv) v = 1 - v;
    switch (((x.rot % 360) + 360) % 360) {
        case 90: *a = 1 - v; *b = u; break;
        case 180: *a = 1 - u; *b = 1 - v; break;
        case 270: *a = v; *b = 1 - u; break;
        default: *a = u; *b = v;
    }
}

void DocumentView::toBase(const Xf& x, float a, float b, float* u, float* v) {
    switch (((x.rot % 360) + 360) % 360) {
        case 90: *u = b; *v = 1 - a; break;
        case 180: *u = 1 - a; *v = 1 - b; break;
        case 270: *u = 1 - b; *v = a; break;
        default: *u = a; *v = b;
    }
    if (x.fh) *u = 1 - *u;
    if (x.fv) *v = 1 - *v;
}

NormRect DocumentView::viewRect(const Xf& x, const NormRect& r) const {
    float a0, b0, a1, b1;
    toView(x, r.x, r.y, &a0, &b0);
    toView(x, r.x + r.w, r.y + r.h, &a1, &b1);
    return {std::min(a0, a1), std::min(b0, b1), std::fabs(a1 - a0), std::fabs(b1 - b0)};
}

Size DocumentView::pageViewSize(int i) const {
    const Page& p = m_pages[static_cast<std::size_t>(i)];
    const bool swap = xf(i).rot % 180 != 0;
    return {(swap ? p.h : p.w) * m_zoom, (swap ? p.w : p.h) * m_zoom};
}

void DocumentView::relayout() {
    const Rect vp = viewport();
    m_top.assign(m_pages.size(), 0);
    m_left.assign(m_pages.size(), 0);
    float y = kMargin, maxW = 0;
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        const Size s = pageViewSize(static_cast<int>(i));
        m_top[i] = y;
        y += s.height + kGap;
        maxW = std::max(maxW, s.width);
    }
    m_content = {maxW + 2 * kMargin, y - kGap + kMargin};
    for (std::size_t i = 0; i < m_pages.size(); ++i) m_left[i] = kMargin + (maxW - pageViewSize(static_cast<int>(i)).width) * 0.5f;
    m_physics.setLimits({std::max(0.0f, m_content.width - vp.width), std::max(0.0f, m_content.height - vp.height)}, vp.size());
}

void DocumentView::applyFit() {
    if (m_pages.empty()) return;
    const Rect vp = viewport();
    if (vp.width < 10 || vp.height < 10) return;
    float maxW = 1, maxH = 1;
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        const bool swap = xf(static_cast<int>(i)).rot % 180 != 0;
        maxW = std::max(maxW, swap ? m_pages[i].h : m_pages[i].w);
    }
    const int cur = std::clamp(currentPage(), 0, static_cast<int>(m_pages.size()) - 1);
    const bool swapCur = xf(cur).rot % 180 != 0;
    const float curH = swapCur ? m_pages[static_cast<std::size_t>(cur)].w : m_pages[static_cast<std::size_t>(cur)].h;
    const float curW = swapCur ? m_pages[static_cast<std::size_t>(cur)].h : m_pages[static_cast<std::size_t>(cur)].w;
    const float margin = m_slides ? 0.0f : kMargin;
    switch (m_fit) {
        case Fit::Width: m_zoom = (vp.width - 2 * margin) / maxW; break;
        case Fit::Height: m_zoom = (vp.height - 2 * margin) / curH; break;
        case Fit::Page: m_zoom = std::min((vp.width - 2 * margin) / curW, (vp.height - 2 * margin) / curH); break;
        case Fit::Actual: m_zoom = unit(); break;
        case Fit::Custom: break;
    }
    m_zoom = std::clamp(m_zoom, 0.02f * unit(), 16.0f * unit());
}

int DocumentView::currentPage() const {
    if (m_pages.empty()) return 0;
    if (m_slides) return std::clamp(m_slideIndex, 0, static_cast<int>(m_pages.size()) - 1);
    if (m_top.size() != m_pages.size()) return 0;
    const float mid = scrollY() + viewport().height * 0.4f;
    for (std::size_t i = 0; i < m_pages.size(); ++i)
        if (i + 1 == m_pages.size() || mid < m_top[i] + pageViewSize(static_cast<int>(i)).height + kGap * 0.5f) return static_cast<int>(i);
    return 0;
}

Rect DocumentView::pageRect(int i) const {
    const Rect vp = viewport();
    const Size s = pageViewSize(i);
    if (m_slides) return {vp.x + (vp.width - s.width) * 0.5f, vp.y + (vp.height - s.height) * 0.5f, s.width, s.height};
    const float cx = std::max(0.0f, (vp.width - m_content.width) * 0.5f);
    return {vp.x + cx + m_left[static_cast<std::size_t>(i)] - m_physics.offset().x, vp.y + m_top[static_cast<std::size_t>(i)] - m_physics.offset().y, s.width, s.height};
}

DocumentView::Hit DocumentView::hitAt(Point p) const {
    Hit h;
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        const Rect r = pageRect(static_cast<int>(i));
        if (m_slides && static_cast<int>(i) != m_slideIndex) continue;
        if (p.y >= r.y - kGap * 0.5f && p.y <= r.bottom() + kGap * 0.5f) {
            h.page = static_cast<int>(i);
            const float a = (p.x - r.x) / std::max(1.0f, r.width), b = (p.y - r.y) / std::max(1.0f, r.height);
            h.inside = a >= 0 && a <= 1 && b >= 0 && b <= 1;
            toBase(xf(h.page), a, b, &h.u, &h.v);
            return h;
        }
    }
    return h;
}

void DocumentView::scrollTo(Vec2 offset, bool animated) {
    m_physics.scrollTo({std::clamp(offset.x, 0.0f, m_physics.maxOffset().x), std::clamp(offset.y, 0.0f, m_physics.maxOffset().y)}, animated, now());
    requestAnimationFrame();
}

void DocumentView::goToPage(int i, bool animated) {
    if (m_pages.empty()) return;
    i = std::clamp(i, 0, static_cast<int>(m_pages.size()) - 1);
    if (m_slides) { m_slideIndex = i; applyFit(); relayout(); invalidate(); return; }
    scrollTo({m_physics.offset().x, std::max(0.0f, m_top[static_cast<std::size_t>(i)] - kMargin)}, animated);
    invalidate();
}

void DocumentView::setZoom(float z, Point anchor, bool fromUser) {
    const float old = m_zoom;
    z = std::clamp(z, 0.02f * unit(), 16.0f * unit());
    if (std::fabs(z - old) < 1e-4f) return;
    const Rect vp = viewport();
    const Vec2 off = m_physics.offset();
    const float nx = (anchor.x - vp.x + off.x) / old, ny = (anchor.y - vp.y + off.y) / old;
    m_zoom = z;
    if (fromUser) m_fit = Fit::Custom;
    relayout();
    m_physics.setOffset({std::clamp(nx * z - (anchor.x - vp.x), 0.0f, m_physics.maxOffset().x), std::clamp(ny * z - (anchor.y - vp.y), 0.0f, m_physics.maxOffset().y)});
    m_zoomChanged = now();
    notifyActions();
    invalidateLayout();
}

void DocumentView::zoomBy(float factor) {
    const Rect vp = viewport();
    setZoom(m_zoom * factor, {vp.center().x, vp.center().y});
}

Size DocumentView::measureContent(Size available) { return {std::max(100.0f, available.width), std::max(100.0f, available.height)}; }

void DocumentView::arrangeContent(const Rect& content) {
    (void)content;
    const Rect vp = viewport();
    if (m_fit != Fit::Custom && !m_pages.empty()) applyFit();
    relayout();
    m_physics.setOffset({std::clamp(m_physics.offset().x, 0.0f, m_physics.maxOffset().x), std::clamp(m_physics.offset().y, 0.0f, m_physics.maxOffset().y)});
    const float fw = 220;
    m_searchField->arrange({frame().right() - fw - 14, frame().y + 10, fw, 28});
    m_gotoField->arrange({vp.center().x - 40, vp.bottom() - 70, 80, 28});
    m_rangeField->arrange({frame().center().x - 20, frame().center().y - 6, 140, 26});
}

// --- pages ---------------------------------------------------------------------------------------------------

void DocumentView::fetchPage(int i) {
    Page& pg = m_pages[static_cast<std::size_t>(i)];
    if (pg.inflight || pg.failed || !m_session || m_applying) return;  // while the helper rewrites its copy, ask again afterwards
    const Xf x = xf(i);
    float scale = m_zoom * m_devScale;
    if (!m_isPdf) scale = std::min(scale, 1.0f);
    scale = std::max(scale, 0.05f);
    pg.inflight = true;
    json::Value req = json::Value::object();
    req.set("op", "render");
    req.set("page", i);
    req.set("scale", scale);
    req.set("rotation", x.rot);
    req.set("flip_h", x.fh);
    req.set("flip_v", x.fv);
    req.set("max_pixels", 24e6);
    const int key = (x.rot / 90) | (x.fh ? 4 : 0) | (x.fv ? 8 : 0);
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, session = m_session, req, i, scale, key, gen = m_generation, viewGen = m_viewGen] {
        const json::Value r = session->call(req);
        std::shared_ptr<ImageData> img;
        if (r["ok"].boolean()) {
            int w = 0, h = 0;
            std::vector<std::uint8_t> px;
            if (readRgbaFile(r["file"].str(), &w, &h, &px)) img = ImageData::fromPixels(w, h, px);
            if (std::getenv("FILES_VIEWER_DEBUG")) std::fprintf(stderr, "render page %d scale %.2f: ok=%d img=%d err=%s\n", req["page"].integer(), scale, r["ok"].boolean(), img != nullptr, r["error"].str().c_str());
            std::remove(r["file"].str().c_str());
        } else if (std::getenv("FILES_VIEWER_DEBUG")) std::fprintf(stderr, "render failed: %s\n", r["error"].str().c_str());
        App::current().post([this, weak, img, i, scale, key, gen, viewGen] {
            if (!weak.lock() || gen != m_generation || i >= static_cast<int>(m_pages.size())) return;
            Page& pg = m_pages[static_cast<std::size_t>(i)];
            pg.inflight = false;
            if (viewGen != m_viewGen) { invalidate(); return; }  // drawn before a highlight was removed: render again
            if (img) { pg.img = img; pg.imgScale = scale; pg.imgKey = key; }
            else pg.failed = true;
            invalidate();
        });
    }).detach();
}

void DocumentView::fetchText(int i) {
    Page& pg = m_pages[static_cast<std::size_t>(i)];
    if (pg.textRequested || !m_session || !m_plugin.can("text") || !m_hasText) return;
    pg.textRequested = true;
    json::Value req = json::Value::object();
    req.set("op", "text");
    req.set("page", i);
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, session = m_session, req, i, gen = m_generation] {
        const json::Value r = session->call(req);
        std::vector<TextWord> words;
        if (r["ok"].boolean()) {
            for (const auto& w : r["words"].items()) {
                TextWord t;
                t.text = w["t"].str();
                t.x = static_cast<float>(w["x"].number());
                t.y = static_cast<float>(w["y"].number());
                t.w = static_cast<float>(w["w"].number());
                t.h = static_cast<float>(w["h"].number());
                t.line = w["line"].integer();
                t.block = w["block"].integer();
                if (!t.text.empty()) words.push_back(std::move(t));
            }
        }
        App::current().post([this, weak, words = std::move(words), i, gen]() mutable {
            if (!weak.lock() || gen != m_generation || i >= static_cast<int>(m_pages.size())) return;
            Page& pg = m_pages[static_cast<std::size_t>(i)];
            if (pg.fromOcr) return;
            pg.text = TextLayer(std::move(words));
            pg.hasLayer = !pg.text.empty();
            if (!m_query.empty()) runSearch(m_query);
            invalidate();
        });
    }).detach();
}

void DocumentView::evict() {
    const int cur = currentPage();
    int cached = 0;
    for (const auto& p : m_pages) cached += p.img ? 1 : 0;
    if (cached <= 8) return;
    for (std::size_t i = 0; i < m_pages.size(); ++i)
        if (std::abs(static_cast<int>(i) - cur) > 4 && m_pages[i].img && !m_pages[i].inflight) { m_pages[i].img.reset(); m_pages[i].imgKey = -1; }
}

void DocumentView::stepPhysics() {
    if (m_physics.isAnimating()) {
        if (m_physics.step(now())) requestAnimationFrame();
        else if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
    }
}

// --- drawing --------------------------------------------------------------------------------------------------

void DocumentView::draw(Painter& p) {
    m_devScale = std::max(1.0f, p.scale());
    stepPhysics();
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect vp = viewport();
    m_buttons.clear();
    m_tips.clear();
    p.fillRect(m_slides ? frame() : vp, m_slides ? Color::black() : c.contentBackground);
    p.pushClip(m_slides ? frame() : vp);
    if (m_loading) {
        drawSpinner(p, vp.center(), 16.0f, c.secondaryLabel, now());
        requestAnimationFrame();
    } else if (m_failed) {
        const Font f = t.font(TextStyle::Subheadline);
        const std::string msg = m_error.empty() ? tr("This file can't be previewed.") : m_error;
        p.drawText(p.elidedText(msg, f, vp.width - 40), {vp.x + 20, vp.center().y - 10, vp.width - 40, 20}, f, c.secondaryLabel, TextAlign::Center);
    } else {
        bool wantFrame = false;
        const bool settled = now() - m_zoomChanged > 0.16;
        for (std::size_t i = 0; i < m_pages.size(); ++i) {
            const Rect r = pageRect(static_cast<int>(i));
            if (m_slides && static_cast<int>(i) != m_slideIndex) continue;
            if (r.bottom() < vp.y - 200 || r.y > vp.bottom() + 200) continue;
            const bool visible = r.bottom() >= vp.y && r.y <= vp.bottom();
            Page& pg = m_pages[i];
            // Render when missing, or when the zoom moved far from what the picture has (after it settles).
            const Xf x = xf(static_cast<int>(i));
            const int key = (x.rot / 90) | (x.fh ? 4 : 0) | (x.fv ? 8 : 0);
            float need = m_zoom * m_devScale;
            if (!m_isPdf) need = std::min(need, 1.0f);
            const bool stale = !pg.img || pg.imgKey != key || pg.imgScale < need * 0.85f || pg.imgScale > need * 2.4f;
            if (visible && stale && !pg.inflight && !pg.failed) {
                if (!pg.img || pg.imgKey != key || settled) fetchPage(static_cast<int>(i));
                else { if (host()) host()->scheduleFrame(m_zoomChanged + 0.17); }
            }
            if (visible) fetchText(static_cast<int>(i));
            drawPage(p, static_cast<int>(i), r);
            if (pg.inflight) wantFrame = true;
            if (pg.fx.animating(fxNow(pg)) && host()) host()->scheduleFrame(now() + 1.0 / 30.0);  // 30 fps, only while it moves
        }
        if (wantFrame) requestAnimationFrame();
        evict();
    }
    p.popClip();
    if (!m_loading && !m_failed && !m_slides) drawChrome(p);
    if (m_slides) {
        Font f = t.font(TextStyle::Caption);
        const std::string s = std::to_string(m_slideIndex + 1) + " / " + std::to_string(m_pages.size());
        p.drawText(s, {vp.right() - 80, vp.bottom() - 28, 70, 20}, f, Color::white(0.55f), TextAlign::Trailing);
    }
    paintChildren(p);
}

void DocumentView::drawPage(Painter& p, int i, const Rect& r) {
    const auto& c = theme().colors;
    Page& pg = m_pages[static_cast<std::size_t>(i)];
    if (!m_slides) p.drawShadow(r, 3.0f, Color::black(0.16f), 10.0f, {0, 2});
    p.fillRect(r, m_isPdf ? Color::white() : c.fill);
    if (pg.img) p.drawImage(r, *pg.img);
    else if (pg.failed) p.drawText(tr("This page can't be shown."), r, theme().font(TextStyle::Subheadline), Color::black(0.5f), TextAlign::Center);
    else drawSpinner(p, r.center(), 14.0f, Color::black(0.45f), now());
    const Xf x = xf(i);
    auto paintRects = [&](const std::vector<NormRect>& rects, const Color& col, bool base) {
        for (const auto& nr : rects) {
            const NormRect v = base ? viewRect(x, nr) : nr;
            p.fillRoundedRect({r.x + v.x * r.width, r.y + v.y * r.height, v.w * r.width, v.h * r.height}, 2.0f, col);
        }
    };
    for (const auto& h : pg.highlights) paintRects(h.rects, hexColor(h.color, 0.42f), true);
    for (std::size_t k = 0; k < m_matches.size(); ++k) {
        if (m_matches[k].page != i) continue;
        paintRects(pg.text.rectsFor(m_matches[k].first, m_matches[k].last), static_cast<int>(k) == m_matchIndex ? Color::hex(0xff9f0a, 0.55f) : Color::hex(0xffd60a, 0.40f), true);
    }
    if (m_selPage == i && pg.text.hasSelection()) paintRects(pg.text.selectionRects(), theme().colors.accent.multipliedAlpha(0.35f), true);
    drawHighlightSelection(p, i, r);
    if (pg.fx.active()) pg.fx.draw(p, r, fxNow(pg), reducedMotion());
    if (m_cropping && i == 0) {}
}

// The outline of the selected highlight, and of the one the eraser is over (red). File highlights are part of the page
// picture (the helper renders them), so an outline is all there is to draw for them.
void DocumentView::drawHighlightSelection(Painter& p, int i, const Rect& r) {
    if (m_mode != Mode::Viewer || !m_canEdit) return;
    const Xf x = xf(i);
    auto outline = [&](const HlRef& ref, const Color& col) {
        for (const auto& nr : highlightRects(ref)) {
            const NormRect v = viewRect(x, nr);
            const Rect rr{r.x + v.x * r.width, r.y + v.y * r.height, v.w * r.width, v.h * r.height};
            p.strokeRoundedRect(rr.outset(1.5f), 3.0f, col, 2.0f);
        }
    };
    if (m_hlSel.valid() && m_hlSel.page == i) outline(m_hlSel, theme().colors.accent);
    if (m_eraser && !m_slides) {
        const Hit h = hitAt(m_pointer);
        if (h.page == i && h.inside) {
            const HlRef under = highlightAt(i, h.u, h.v);
            if (under.valid()) outline(under, theme().colors.red);
        }
    }
}

// The clock of the recognising effect. FILES_OCR_FX_AT=<ms> freezes it that long after the start, and
// FILES_OCR_FX_RESULT=<ms> (default 1500) is when the result "arrives" on that clock: how the frames of the user guide
// and the tests are taken at an exact moment.
double DocumentView::fxNow(const Page& pg) const {
    static const char* at = std::getenv("FILES_OCR_FX_AT");
    return at && *at ? pg.ocrStart + std::atof(at) / 1000.0 : now();
}

std::vector<NormRect> DocumentView::lineBoxes(int page) const {
    const Page& pg = m_pages[static_cast<std::size_t>(page)];
    std::vector<NormRect> out;
    std::map<std::pair<int, int>, NormRect> boxes;
    std::vector<std::pair<int, int>> order;
    for (const auto& w : pg.text.words()) {
        const auto key = std::make_pair(w.block, w.line);
        auto it = boxes.find(key);
        if (it == boxes.end()) { boxes[key] = {w.x, w.y, w.w, w.h}; order.push_back(key); continue; }
        NormRect& b = it->second;
        const float r = std::max(b.x + b.w, w.x + w.w), bt = std::max(b.y + b.h, w.y + w.h);
        b.x = std::min(b.x, w.x); b.y = std::min(b.y, w.y); b.w = r - b.x; b.h = bt - b.y;
    }
    for (const auto& k : order) out.push_back(viewRect(xf(page), boxes[k]));
    std::sort(out.begin(), out.end(), [](const NormRect& a, const NormRect& b) { return a.y < b.y; });
    return out;
}

void DocumentView::drawChrome(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect vp = viewport();
    // Page pill.
    const int cur = currentPage();
    if (m_pages.size() > 1 && !m_gotoOpen) {
        std::string s = tr("Page %1 of %2");
        if (auto at = s.find("%1"); at != std::string::npos) s.replace(at, 2, std::to_string(cur + 1));
        if (auto at = s.find("%2"); at != std::string::npos) s.replace(at, 2, std::to_string(m_pages.size()));
        Font f = t.font(TextStyle::Caption);
        f.weight = FontWeight::Medium;
        const float w = p.measureText(s, f) + 22;
        const Rect pill{vp.center().x - w * 0.5f, vp.bottom() - 34, w, 22};
        p.fillRoundedRect(pill, 11.0f, Color::black(0.6f));
        p.drawText(s, pill, f, Color::white(), TextAlign::Center);
        tipRegion(pill, tipText(Tip::GoToPage));
        if (m_mode == Mode::Viewer) m_buttons.push_back({pill, "goto", [this] {
            m_gotoOpen = true;
            m_gotoField->setHidden(false);
            m_gotoField->setText(std::to_string(currentPage() + 1));
            if (host()) host()->setFocus(m_gotoField.get(), true);
            invalidateLayout();
        }});
    }
    // Preview: a small "Recognise Text" pill and the Maximize hint live in the Quick Look header; the pill is here.
    if (m_mode == Mode::Preview && m_canOcr && !m_pages.empty() && !m_pages[static_cast<std::size_t>(cur)].hasLayer && !m_pages[static_cast<std::size_t>(cur)].ocrRunning && m_pages[static_cast<std::size_t>(cur)].img) {
        const Font f = t.font(TextStyle::Caption);
        const std::string s = tr("Recognise Text");
        const float w = p.measureText(s, f) + 40;
        const Rect pill{vp.right() - w - 12, vp.y + 10, w, 26};
        const bool hot = pill.contains(m_pointer);
        p.fillRoundedRect(pill, 13.0f, Color::black(hot ? 0.75f : 0.6f));
        p.drawIcon(Icon::Sparkles, {pill.x + 9, pill.y + 6, 14, 14}, Color::white());
        p.drawText(s, {pill.x + 28, pill.y, pill.width - 34, pill.height}, f, Color::white());
        tipRegion(pill, tipText(Tip::Recognise));
        m_buttons.push_back({pill, "ocr", [this] { runOcr(currentPage()); }});
    }
    if (m_cropping) drawCrop(p);
    // Banner.
    if (!m_bannerText.empty()) {
        const Font f = t.font(TextStyle::Subheadline);
        float bw = 0;
        for (const auto& b : m_banner) bw += p.measureText(b.label, f) + 28 + 8;
        const float tw = std::min(p.measureText(m_bannerText, f), vp.width - 60 - bw);
        const float w = tw + bw + 40;
        Rect r{vp.center().x - w * 0.5f, vp.bottom() - 84, w, 40};
        p.drawShadow(r, 20.0f, Color::black(0.22f), 16.0f, {0, 4});
        p.fillRoundedRect(r, 20.0f, c.contentBackground, c.separator, 1.0f);
        p.drawText(p.elidedText(m_bannerText, f, tw), {r.x + 18, r.y, tw, r.height}, f, m_bannerError ? c.red : c.label);
        float x = r.x + 18 + tw + 12;
        m_banner.erase(std::remove_if(m_banner.begin(), m_banner.end(), [](const Button& b) { return b.label.empty(); }), m_banner.end());
        for (auto& b : m_banner) {
            const float bwid = p.measureText(b.label, f) + 28;
            b.rect = {x, r.y + 7, bwid, 26};
            const bool hot = b.rect.contains(m_pointer);
            p.fillRoundedRect(b.rect, 13.0f, b.prominent ? c.accent.multipliedAlpha(hot ? 0.85f : 1.0f) : c.fill.multipliedAlpha(hot ? 1.0f : 0.8f));
            p.drawText(b.label, b.rect, f, b.prominent ? Color::white() : c.label, TextAlign::Center);
            m_buttons.push_back(b);
            x += bwid + 8;
        }
    }
    if (m_infoOpen) drawInfoPanel(p);
    if (m_print.open) drawPrintPanel(p);
    // Status bar (viewer).
    if (m_mode == Mode::Viewer) {
        const Rect sb{frame().x, vp.bottom(), frame().width, kStatusH};
        p.fillRect(sb, c.contentBackground);
        p.fillRect({sb.x, sb.y, sb.width, 1}, c.separator);
        const Font f = t.font(TextStyle::Caption);
        char pct[24];
        std::snprintf(pct, sizeof pct, "%d%%", static_cast<int>(std::lround(m_zoom / unit() * 100)));
        p.drawText(m_name, {sb.x + 14, sb.y, sb.width * 0.4f, sb.height}, f, c.secondaryLabel);
        p.drawText(pct, sb, f, c.secondaryLabel, TextAlign::Center);
        std::string right = m_status;
        if (right.empty() && !m_pages.empty() && m_pages[static_cast<std::size_t>(cur)].fromOcr) right = tr("Recognised text (may contain mistakes)");
        else if (right.empty() && hasUnsavedChanges()) right = tr("Unsaved changes");
        p.drawText(p.elidedText(right, f, sb.width * 0.4f - 14), {sb.right() - sb.width * 0.4f, sb.y, sb.width * 0.4f - 14, sb.height}, f, c.secondaryLabel, TextAlign::Trailing);
    }
}


// --- banner ---------------------------------------------------------------------------------------------------

void DocumentView::showBanner(std::string message, std::vector<Button> buttons, bool error) {
    m_bannerText = std::move(message);
    m_banner = std::move(buttons);
    m_bannerError = error;
    invalidate();
}

void DocumentView::clearBanner() {
    m_bannerText.clear();
    m_banner.clear();
    invalidate();
}

// --- actions --------------------------------------------------------------------------------------------------

bool DocumentView::hasUnsavedChanges() const {
    for (const auto& p : m_pages) {
        if (!p.highlights.empty()) return true;
        for (const auto& f : p.fileHl) if (f.removed) return true;
    }
    return false;
}


std::vector<DocAction> DocumentView::actions() const {
    std::vector<DocAction> a;
    auto add = [&](const char* id, const std::string& label, Tip tip, Icon icon, const char* group, bool enabled = true, bool toggled = false) {
        a.push_back({id, label, tipText(tip), group, icon, enabled, toggled});
    };
    auto glyph = [&](Glyph g, const std::string& color = {}) { a.back().glyph = g; a.back().glyphColor = color; };
    const bool ready = !m_loading && !m_failed;
    add("zoom-out", tr("Zoom Out"), Tip::ZoomOut, Icon::ZoomOut, "view", ready);
    add("zoom-in", tr("Zoom In"), Tip::ZoomIn, Icon::ZoomIn, "view", ready);
    add("fit", tr("Fit"), Tip::Fit, Icon::Expand, "view", ready);
    add("rotate-right", tr("Rotate"), Tip::Rotate, Icon::Repeat, "view", ready);
    glyph(Glyph::RotateRight);
    if (m_isPdf) {
        add("prev-page", tr("Previous Page"), Tip::PrevPage, Icon::ChevronUp, "view", ready && m_pages.size() > 1 && currentPage() > 0);
        add("next-page", tr("Next Page"), Tip::NextPage, Icon::ChevronDown, "view", ready && currentPage() + 1 < static_cast<int>(m_pages.size()));
    }
    if (!m_isPdf) { add("flip", tr("Flip Horizontally"), Tip::Flip, Icon::ChevronUpDown, "view", ready); glyph(Glyph::Flip); }
    if (m_plugin.can("text") || m_canOcr) add("search", tr("Search"), m_isPdf ? Tip::Search : Tip::SearchRecognised, Icon::Magnifier, "tools", ready, m_searchOpen);
    if (m_canOcr) add("ocr", tr("Recognise Text"), Tip::Recognise, Icon::Sparkles, "tools", ready);
    if (m_isPdf && m_canEdit) {
        add("highlight", tr("Highlight"), Tip::Highlight, Icon::Pencil, "tools", ready, m_highlightTool);
        add("highlight-color", tr("Highlight Colour"), Tip::HighlightColour, Icon::ChevronDown, "tools", ready);
        glyph(Glyph::ColorDot, kColors[static_cast<std::size_t>(m_colorIndex)].hex);
        add("highlight-remove", tr("Remove Highlight"), Tip::RemoveHighlight, Icon::Trash, "tools", ready && m_canRemove && highlightCount() > 0, m_eraser);
        glyph(Glyph::Eraser);
    }
    if (!m_isPdf && m_canEdit) add("crop", tr("Crop"), Tip::Crop, Icon::Crop, "tools", ready, m_cropping);
    add("info", tr("Information"), Tip::Info, Icon::Info, "tools", ready, m_infoOpen);
    if (m_isPdf) add("slideshow", tr("Slide Show"), Tip::SlideShow, Icon::Play, "tools", ready);
    if (m_isPdf && m_plugin.can("print")) add("print", tr("Print"), Tip::Print, Icon::Printer, "file", ready);
    if (m_canEdit) {
        bool dirty = hasUnsavedChanges();
        for (const auto& p : m_pages) dirty = dirty || p.rot != 0;
        dirty = dirty || m_flipH || m_flipV;
        add("save", tr("Save"), Tip::Save, Icon::ArrowDownCircle, "file", ready && dirty);
        add("undo", tr("Undo"), Tip::Undo, Icon::Backward, "file", ready && !m_undo.empty());
        glyph(Glyph::Undo);
        add("redo", tr("Redo"), Tip::Redo, Icon::Forward, "file", ready && !m_redo.empty());
        glyph(Glyph::Redo);
    }
    return a;
}

void DocumentView::perform(const std::string& id, Widget* anchor) {
    if (m_loading || m_failed) return;
    if (id == "zoom-in") zoomBy(1.25f);
    else if (id == "zoom-out") zoomBy(0.8f);
    else if (id == "fit") showFitMenu(anchor);
    else if (id == "rotate-left") rotatePage(-90);
    else if (id == "rotate-right") rotatePage(90);
    else if (id == "prev-page") goToPage(currentPage() - 1);
    else if (id == "next-page") goToPage(currentPage() + 1);
    else if (id == "flip") flip(true);
    else if (id == "search") toggleSearch();
    else if (id == "ocr") runOcr(currentPage());
    else if (id == "highlight") { m_highlightTool = !m_highlightTool; if (m_highlightTool) addHighlightFromSelection(); notifyActions(); invalidate(); }
    else if (id == "highlight-color") showHighlightColors(anchor);
    else if (id == "highlight-remove") {
        if (m_eraser) setEraser(false);
        else if (m_hlSel.valid() || !highlightsUnderSelection().empty()) removeSelectedHighlights();
        else showRemoveMenu(anchor);
    }
    else if (id == "crop") { if (m_cropping) { m_cropping = false; clearBanner(); } else startCrop(); notifyActions(); }
    else if (id == "info") { m_infoOpen = !m_infoOpen; notifyActions(); invalidate(); }
    else if (id == "slideshow") startSlideshow();
    else if (id == "print") printDialog();
    else if (id == "save") save(false);
    else if (id == "undo") undo();
    else if (id == "redo") redo();
}

void DocumentView::showFitMenu(Widget* anchor) {
    auto menu = std::make_shared<MenuView>(std::vector<MenuItem>{
        MenuItem(tr("Fit Width"), [this] { m_fit = Fit::Width; invalidateLayout(); }).setChecked(m_fit == Fit::Width).withShortcut("Ctrl+2"),
        MenuItem(tr("Fit Height"), [this] { m_fit = Fit::Height; invalidateLayout(); }).setChecked(m_fit == Fit::Height).withShortcut("Ctrl+3"),
        MenuItem(tr("Fit Page"), [this] { m_fit = Fit::Page; invalidateLayout(); }).setChecked(m_fit == Fit::Page).withShortcut("Ctrl+1"),
        MenuItem(tr("Actual Size"), [this] { m_fit = Fit::Actual; invalidateLayout(); }).setChecked(m_fit == Fit::Actual).withShortcut("Ctrl+0")});
    Widget* a = anchor ? anchor : this;
    menu->showFrom(*a, PopupEdge::Below);
}

void DocumentView::showHighlightColors(Widget* anchor) {
    std::vector<MenuItem> items;
    for (std::size_t i = 0; i < std::size(kColors); ++i) {
        MenuItem m(tr(kColors[i].name), [this, i] { m_colorIndex = static_cast<int>(i); m_highlightTool = true; notifyActions(); invalidate(); });
        m.withDot(hexColor(kColors[i].hex, 1.0f));
        m.setChecked(static_cast<int>(i) == m_colorIndex);
        items.push_back(std::move(m));
    }
    auto menu = std::make_shared<MenuView>(std::move(items));
    menu->showFrom(anchor ? *anchor : *this, PopupEdge::Below);
}

// --- edits: one stack for everything that changes the document before it is saved ----------------------------------

void DocumentView::pushEdit(Edit e) {
    m_undo.push_back(std::move(e));
    m_redo.clear();
    if (m_undo.size() > 500) m_undo.erase(m_undo.begin());
}

void DocumentView::applyEdit(const Edit& e, bool forward) {
    auto geometry = [&](Page& pg) {
        pg.img.reset();
        pg.imgKey = -1;
        applyFit();
        relayout();
    };
    switch (e.kind) {
        case Edit::Kind::Group:
            if (forward) for (const auto& c : e.group) applyEdit(c, true);
            else for (auto it = e.group.rbegin(); it != e.group.rend(); ++it) applyEdit(*it, false);
            break;
        case Edit::Kind::AddHighlight:
        case Edit::Kind::RemovePending: {
            Page& pg = m_pages[static_cast<std::size_t>(e.page)];
            const bool add = (e.kind == Edit::Kind::AddHighlight) == forward;
            if (add) {
                pg.highlights.insert(pg.highlights.begin() + std::min<std::ptrdiff_t>(e.pos, static_cast<std::ptrdiff_t>(pg.highlights.size())), e.hl);
            } else {
                pg.highlights.erase(std::remove_if(pg.highlights.begin(), pg.highlights.end(), [&](const Highlight& h) { return h.uid == e.hl.uid; }), pg.highlights.end());
                if (m_hlSel.valid() && !m_hlSel.file && m_hlSel.id == e.hl.uid) m_hlSel = {};
            }
            break;
        }
        case Edit::Kind::RemoveFile: {
            Page& pg = m_pages[static_cast<std::size_t>(e.page)];
            for (auto& f : pg.fileHl) if (f.index == e.id) f.removed = forward;
            if (forward && m_hlSel.valid() && m_hlSel.file && m_hlSel.page == e.page && m_hlSel.id == e.id) m_hlSel = {};
            m_syncWanted = true;
            break;
        }
        case Edit::Kind::Rotate: {
            Page& pg = m_pages[static_cast<std::size_t>(e.page)];
            pg.fx.reset();
            pg.rot = ((pg.rot + (forward ? e.degrees : -e.degrees)) % 360 + 360) % 360;
            if (!m_isPdf) { for (auto& p : m_pages) { p.img.reset(); p.imgKey = -1; } m_cropping = false; applyFit(); relayout(); }
            else geometry(pg);
            break;
        }
        case Edit::Kind::Flip:
            for (auto& p : m_pages) p.fx.reset();
            if (e.horizontal) m_flipH = !m_flipH; else m_flipV = !m_flipV;
            if (!m_pages.empty()) { m_pages[0].img.reset(); m_pages[0].imgKey = -1; }
            break;
    }
}

void DocumentView::undo() {
    if (m_undo.empty()) return;
    Edit e = std::move(m_undo.back());
    m_undo.pop_back();
    applyEdit(e, false);
    m_redo.push_back(std::move(e));
    if (m_syncWanted) syncViewEdits();
    notifyActions();
    invalidateLayout();
}

void DocumentView::redo() {
    if (m_redo.empty()) return;
    Edit e = std::move(m_redo.back());
    m_redo.pop_back();
    applyEdit(e, true);
    m_undo.push_back(std::move(e));
    if (m_syncWanted) syncViewEdits();
    notifyActions();
    invalidateLayout();
}

void DocumentView::rotatePage(int dir) {
    if (m_pages.empty()) return;
    Edit e;
    e.kind = Edit::Kind::Rotate;
    e.page = m_isPdf ? currentPage() : 0;
    e.degrees = dir;
    applyEdit(e, true);
    pushEdit(std::move(e));
    notifyActions();
    invalidateLayout();
}

void DocumentView::flip(bool horizontal) {
    Edit e;
    e.kind = Edit::Kind::Flip;
    e.horizontal = horizontal;
    applyEdit(e, true);
    pushEdit(std::move(e));
    notifyActions();
    invalidate();
}

void DocumentView::copySelection() {
    if (m_selPage < 0 || !host()) return;
    const std::string text = m_pages[static_cast<std::size_t>(m_selPage)].text.selectedText();
    if (!text.empty()) host()->setClipboardText(text);
}

void DocumentView::addHighlightFromSelection() {
    if (!m_canEdit || !m_isPdf || m_selPage < 0) return;
    Page& pg = m_pages[static_cast<std::size_t>(m_selPage)];
    if (!pg.text.hasSelection()) return;
    Edit e;
    e.kind = Edit::Kind::AddHighlight;
    e.page = m_selPage;
    e.pos = static_cast<int>(pg.highlights.size());
    e.hl.rects = pg.text.selectionRects();
    e.hl.text = pg.text.selectedText();
    e.hl.color = kColors[m_colorIndex].hex;
    e.hl.uid = m_nextUid++;
    applyEdit(e, true);
    pushEdit(std::move(e));
    pg.text.clearSelection();
    notifyActions();
    invalidate();
}

// --- removing highlights ---------------------------------------------------------------------------------------------
// The ones just made (pending) and the ones the file already has (made by any reader). Removing is an edit like any
// other: it is undone with Ctrl+Z, and only Save changes the file. File highlights are part of the page picture, so the
// helper keeps a copy of the PDF without the removed ones and the page is rendered again from it.

bool DocumentView::canRemoveHighlights() const { return m_canRemove && m_canEdit; }

int DocumentView::highlightCount(int page) const {
    int n = 0;
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        if (page >= 0 && static_cast<int>(i) != page) continue;
        n += static_cast<int>(m_pages[i].highlights.size());
        for (const auto& f : m_pages[i].fileHl) n += f.removed ? 0 : 1;
    }
    return n;
}

DocumentView::HlRef DocumentView::highlightAt(int page, float u, float v) const {
    if (page < 0 || page >= static_cast<int>(m_pages.size())) return {};
    const Page& pg = m_pages[static_cast<std::size_t>(page)];
    for (auto it = pg.highlights.rbegin(); it != pg.highlights.rend(); ++it)  // the one drawn last is on top
        for (const auto& r : it->rects) if (r.contains(u, v)) return {page, false, it->uid};
    for (auto it = pg.fileHl.rbegin(); it != pg.fileHl.rend(); ++it)
        if (!it->removed) for (const auto& r : it->rects) if (r.contains(u, v)) return {page, true, it->index};
    return {};
}

std::vector<NormRect> DocumentView::highlightRects(const HlRef& ref) const {
    if (!ref.valid() || ref.page >= static_cast<int>(m_pages.size())) return {};
    const Page& pg = m_pages[static_cast<std::size_t>(ref.page)];
    if (!ref.file) { for (const auto& h : pg.highlights) if (h.uid == ref.id) return h.rects; }
    else { for (const auto& f : pg.fileHl) if (f.index == ref.id && !f.removed) return f.rects; }
    return {};
}

std::vector<DocumentView::HlRef> DocumentView::highlightsUnderSelection() const {
    std::vector<HlRef> out;
    if (m_selPage < 0 || m_selPage >= static_cast<int>(m_pages.size())) return out;
    const Page& pg = m_pages[static_cast<std::size_t>(m_selPage)];
    if (!pg.text.hasSelection()) return out;
    const auto sel = pg.text.selectionRects();
    auto hits = [&](const std::vector<NormRect>& rects) {
        for (const auto& a : rects)
            for (const auto& b : sel) {
                const float w = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x), h = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
                if (w > 0.002f && h > 0.2f * std::min(a.h, b.h)) return true;
            }
        return false;
    };
    for (const auto& h : pg.highlights) if (hits(h.rects)) out.push_back({m_selPage, false, h.uid});
    for (const auto& f : pg.fileHl) if (!f.removed && hits(f.rects)) out.push_back({m_selPage, true, f.index});
    return out;
}

bool DocumentView::removeHighlight(const HlRef& ref, std::vector<Edit>* into) {
    if (!ref.valid() || ref.page >= static_cast<int>(m_pages.size())) return false;
    Page& pg = m_pages[static_cast<std::size_t>(ref.page)];
    Edit e;
    e.page = ref.page;
    if (!ref.file) {
        int pos = -1;
        for (std::size_t k = 0; k < pg.highlights.size(); ++k) if (pg.highlights[k].uid == ref.id) pos = static_cast<int>(k);
        if (pos < 0) return false;
        e.kind = Edit::Kind::RemovePending;
        e.pos = pos;
        e.hl = pg.highlights[static_cast<std::size_t>(pos)];
    } else {
        bool found = false;
        for (const auto& f : pg.fileHl) if (f.index == ref.id && !f.removed) found = true;
        if (!found) return false;
        e.kind = Edit::Kind::RemoveFile;
        e.id = ref.id;
    }
    applyEdit(e, true);
    if (into) into->push_back(std::move(e)); else pushEdit(std::move(e));
    return true;
}

void DocumentView::removeSelectedHighlights() {
    std::vector<HlRef> targets;
    if (m_hlSel.valid()) targets.push_back(m_hlSel);
    else targets = highlightsUnderSelection();
    std::vector<Edit> done;
    for (const auto& t : targets) removeHighlight(t, &done);
    if (done.empty()) return;
    if (done.size() == 1) pushEdit(std::move(done.front()));
    else { Edit g; g.kind = Edit::Kind::Group; g.group = std::move(done); pushEdit(std::move(g)); }
    m_hlSel = {};
    if (m_selPage >= 0) m_pages[static_cast<std::size_t>(m_selPage)].text.clearSelection();
    if (m_syncWanted) syncViewEdits();
    notifyActions();
    invalidate();
}

void DocumentView::clearHighlights(int page) {
    std::vector<Edit> done;
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        if (page >= 0 && static_cast<int>(i) != page) continue;
        std::vector<HlRef> all;
        for (const auto& h : m_pages[i].highlights) all.push_back({static_cast<int>(i), false, h.uid});
        for (const auto& f : m_pages[i].fileHl) if (!f.removed) all.push_back({static_cast<int>(i), true, f.index});
        for (const auto& r : all) removeHighlight(r, &done);
    }
    if (done.empty()) return;
    Edit g;
    g.kind = Edit::Kind::Group;
    g.group = std::move(done);
    pushEdit(std::move(g));
    m_hlSel = {};
    if (m_syncWanted) syncViewEdits();
    notifyActions();
    invalidate();
}

void DocumentView::confirmClearHighlights(int page) {
    const int n = highlightCount(page);
    if (n == 0) return;
    std::string msg = page < 0 ? tr("Remove all highlights in this document (%1)?") : tr("Remove all highlights on this page (%1)?");
    msg.replace(msg.find("%1"), 2, std::to_string(n));
    showBanner(msg, {{{}, tr("Cancel"), [this] { clearBanner(); }}, {{}, tr("Remove"), [this, page] { clearBanner(); clearHighlights(page); }, true}});
}

void DocumentView::setEraser(bool on) {
    m_eraser = on;
    if (on) { m_highlightTool = false; m_hlSel = {}; }
    if (host() && !on) host()->setCursor(CursorShape::Arrow);
    notifyActions();
    invalidate();
}

void DocumentView::showRemoveMenu(Widget* anchor) {
    const int onPage = highlightCount(currentPage()), inDoc = highlightCount();
    std::vector<MenuItem> items;
    items.push_back(MenuItem(tr("Eraser"), [this] { setEraser(!m_eraser); }).setChecked(m_eraser).withIcon(Icon::Trash));
    items.push_back(MenuItem::separator());
    items.push_back(MenuItem(tr("Remove All Highlights on This Page…"), [this] { confirmClearHighlights(currentPage()); }).disabled(onPage == 0));
    items.push_back(MenuItem(tr("Remove All Highlights in the Document…"), [this] { confirmClearHighlights(-1); }).disabled(inDoc == 0));
    auto menu = std::make_shared<MenuView>(std::move(items));
    menu->showFrom(anchor ? *anchor : *this, PopupEdge::Below);
}

void DocumentView::fetchFileHighlights() {
    if (!m_session) return;
    json::Value req = json::Value::object();
    req.set("op", "annots");
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, session = m_session, req, gen = m_generation] {
        const json::Value r = session->call(req);
        std::vector<std::pair<int, std::vector<FileHighlight>>> found;
        if (r["ok"].boolean()) {
            for (const auto& pg : r["pages"].items()) {
                std::vector<FileHighlight> list;
                for (const auto& it : pg["items"].items()) {
                    FileHighlight f;
                    f.index = it["index"].integer();
                    f.text = it["text"].str();
                    f.color = it["color"].str();
                    for (const auto& q : it["rects"].items())
                        f.rects.push_back({static_cast<float>(q.at(0).number()), static_cast<float>(q.at(1).number()), static_cast<float>(q.at(2).number()), static_cast<float>(q.at(3).number())});
                    if (!f.rects.empty()) list.push_back(std::move(f));
                }
                found.emplace_back(pg["page"].integer(), std::move(list));
            }
        }
        App::current().post([this, weak, found = std::move(found), gen]() mutable {
            if (!weak.lock() || gen != m_generation) return;
            for (auto& [page, list] : found)
                if (page >= 0 && page < static_cast<int>(m_pages.size())) m_pages[static_cast<std::size_t>(page)].fileHl = std::move(list);
            notifyActions();
            invalidate();
        });
    }).detach();
}

// The helper's copy of the PDF has to match what the user removed, or the page pictures would still show it. One
// request at a time; a change while one runs asks again afterwards.
void DocumentView::syncViewEdits() {
    m_syncWanted = true;
    if (!m_applying) startViewEdit();
}

void DocumentView::startViewEdit() {
    if (!m_session) { m_syncWanted = false; return; }
    m_syncWanted = false;
    m_applying = true;
    ++m_viewGen;
    json::Value ops = json::Value::array();
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        for (auto& f : m_pages[i].fileHl) {
            if (!f.removed) continue;
            json::Value o = json::Value::object();
            o.set("op", "remove_highlight");
            o.set("page", static_cast<int>(i));
            o.set("index", f.index);
            ops.push(std::move(o));
        }
        // Every page with highlights in the file is drawn again: keep the old picture until the new one arrives.
        if (!m_pages[i].fileHl.empty()) m_pages[i].imgKey = -2;
    }
    json::Value req = json::Value::object();
    req.set("op", "apply");
    req.set("ops", ops);
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, session = m_session, req, gen = m_generation] {
        const json::Value r = session->call(req, 60000);
        const std::string err = r["ok"].boolean() ? std::string() : r["error"].str("The changes can't be shown.");
        App::current().post([this, weak, err, gen] {
            if (!weak.lock() || gen != m_generation) return;
            m_applying = false;
            if (!err.empty()) showBanner(tr(err.c_str()), {{{}, tr("OK"), [this] { clearBanner(); }}}, true);
            if (m_syncWanted) startViewEdit();
            invalidate();
        });
    }).detach();
}

// --- search ---------------------------------------------------------------------------------------------------

void DocumentView::toggleSearch() {
    m_searchOpen = !m_searchOpen;
    m_searchField->setHidden(!m_searchOpen);
    if (m_searchOpen) {
        if (host()) host()->setFocus(m_searchField.get(), true);
        for (std::size_t i = 0; i < m_pages.size() && i < 300; ++i) fetchText(static_cast<int>(i));
    } else {
        m_matches.clear();
        m_query.clear();
        m_matchIndex = -1;
        if (host()) host()->setFocus(this, false);
    }
    notifyActions();
    invalidateLayout();
}

void DocumentView::runSearch(const std::string& q) {
    m_query = q;
    m_matches.clear();
    m_matchIndex = -1;
    for (std::size_t i = 0; i < m_pages.size(); ++i)
        for (const auto& m : m_pages[i].text.find(q)) m_matches.push_back({static_cast<int>(i), m.first, m.last});
    if (!m_matches.empty()) {
        const int cur = currentPage();
        m_matchIndex = 0;
        for (std::size_t k = 0; k < m_matches.size(); ++k) if (m_matches[k].page >= cur) { m_matchIndex = static_cast<int>(k); break; }
        stepMatch(0);
    }
    m_status = q.empty() ? std::string() : (m_matches.empty() ? tr("No matches") : std::to_string(m_matchIndex + 1) + " / " + std::to_string(m_matches.size()));
    invalidate();
}

void DocumentView::stepMatch(int dir) {
    if (m_matches.empty()) return;
    m_matchIndex = (m_matchIndex + dir + static_cast<int>(m_matches.size())) % static_cast<int>(m_matches.size());
    const Match& m = m_matches[static_cast<std::size_t>(m_matchIndex)];
    const auto rects = m_pages[static_cast<std::size_t>(m.page)].text.rectsFor(m.first, m.last);
    if (!rects.empty() && !m_slides) {
        const NormRect v = viewRect(xf(m.page), rects[0]);
        const Size s = pageViewSize(m.page);
        const float y = m_top[static_cast<std::size_t>(m.page)] + (v.y + v.h * 0.5f) * s.height;
        scrollTo({m_physics.offset().x, y - viewport().height * 0.4f}, true);
    }
    m_status = std::to_string(m_matchIndex + 1) + " / " + std::to_string(m_matches.size());
    invalidate();
}

// --- OCR ------------------------------------------------------------------------------------------------------

void DocumentView::ocrAll() {
    m_ocrQueue.clear();
    for (std::size_t i = 0; i < m_pages.size() && i < 60; ++i) if (!m_pages[i].hasLayer) m_ocrQueue.push_back(static_cast<int>(i));
    clearBanner();
    startOcrNext();
}

void DocumentView::startOcrNext() {
    if (m_ocrQueue.empty()) return;
    const int i = m_ocrQueue.front();
    m_ocrQueue.erase(m_ocrQueue.begin());
    runOcr(i);
}

void DocumentView::runOcr(int i) {
    if (!m_canOcr || !m_session || i < 0 || i >= static_cast<int>(m_pages.size())) return;
    Page& pg = m_pages[static_cast<std::size_t>(i)];
    if (pg.ocrRunning) return;
    pg.ocrRunning = true;
    pg.ocrStart = now();
    pg.fx.start(pg.ocrStart);
    clearBanner();
    requestAnimationFrame();
    json::Value req = json::Value::object();
    if (m_isPdf) {
        req.set("op", "render");
        req.set("page", i);
        req.set("scale", 300.0 / 72.0);
        req.set("format", "png");
        req.set("max_pixels", 24e6);
    } else {
        req.set("op", "export-png");
        req.set("ops", json::Value::array());
    }
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, session = m_session, req, i, gen = m_generation] {
        struct Out { bool ok = false; std::string error; std::vector<TextWord> words; std::string langs; bool cached = false; } out;
        const auto langs = ocrLanguages();
        if (langs.empty()) {
            out.error = tr("Text recognition needs the language data of tesseract (package tesseract-data-eng).");
        } else {
            const json::Value r = session->call(req);
            int w = 0, h = 0;
            if (!r["ok"].boolean()) out.error = tr(r["error"].str("The page can't be rendered.").c_str());
            else if (!pngSize(r["file"].str(), &w, &h)) out.error = tr("The page can't be rendered.");
            else {
                const std::string file = r["file"].str();
                const auto res = ocr::recognise(file, w, h, langs, ocr::hashFile(file), session->scratchDir());
                out.ok = res.ok;
                out.error = res.error.empty() ? std::string() : tr(res.error.c_str());
                out.words = res.words;
                out.langs = res.languages;
                out.cached = res.cached;
                std::remove(file.c_str());
            }
        }
        App::current().post([this, weak, out = std::move(out), i, gen]() mutable {
            if (!weak.lock() || gen != m_generation || i >= static_cast<int>(m_pages.size())) return;
            Page& pg = m_pages[static_cast<std::size_t>(i)];
            pg.ocrRunning = false;
            if (out.ok) {
                pg.text = TextLayer(std::move(out.words));
                pg.hasLayer = !pg.text.empty();
                pg.fromOcr = true;
                pg.textRequested = true;
                m_selPage = -1;
                {
                    static const char* resultAt = std::getenv("FILES_OCR_FX_RESULT");
                    const bool frozen = std::getenv("FILES_OCR_FX_AT") != nullptr;
                    const double when = frozen ? pg.ocrStart + (resultAt && *resultAt ? std::atof(resultAt) : 1500.0) / 1000.0 : fxNow(pg);
                    pg.fx.finish(when, pg.text.empty() ? std::vector<NormRect>{} : lineBoxes(i), static_cast<int>(pg.text.words().size()));
                    requestAnimationFrame();
                }
                if (pg.text.empty()) showBanner(tr("No text was found in this page."), {{{}, tr("OK"), [this] { clearBanner(); }}});
                else m_status = tr("Recognised text") + " (" + out.langs + ")";
                if (!m_query.empty()) runSearch(m_query);
            } else {
                pg.fx.reset();
                showBanner(out.error, {{{}, tr("OK"), [this] { clearBanner(); }}}, true);
                m_ocrQueue.clear();
            }
            notifyActions();
            invalidate();
            startOcrNext();
        });
    }).detach();
}

// --- crop (images) --------------------------------------------------------------------------------------------

void DocumentView::startCrop() {
    if (m_isPdf || m_pages.empty()) return;
    m_cropping = true;
    m_crop = {0.1f, 0.1f, 0.8f, 0.8f};
    m_fit = Fit::Page;
    invalidateLayout();
    showBanner(tr("Drag the corners to crop."),
               {{{}, tr("Cancel"), [this] { m_cropping = false; clearBanner(); notifyActions(); }},
                {{}, tr("Save a Copy"), [this] { applyCrop(false); }, true},
                {{}, tr("Replace Original…"), [this] {
                    showBanner(tr("Replace the original image? This can't be undone."),
                               {{{}, tr("Cancel"), [this] { startCrop(); }}, {{}, tr("Replace"), [this] { applyCrop(true); }, true}});
                }}});
}

void DocumentView::drawCrop(Painter& p) {
    const Rect pr = pageRect(0);
    const Rect cr{pr.x + m_crop.x * pr.width, pr.y + m_crop.y * pr.height, m_crop.w * pr.width, m_crop.h * pr.height};
    const Color dim = Color::black(0.5f);
    p.fillRect({pr.x, pr.y, pr.width, cr.y - pr.y}, dim);
    p.fillRect({pr.x, cr.bottom(), pr.width, pr.bottom() - cr.bottom()}, dim);
    p.fillRect({pr.x, cr.y, cr.x - pr.x, cr.height}, dim);
    p.fillRect({cr.right(), cr.y, pr.right() - cr.right(), cr.height}, dim);
    p.strokeRoundedRect(cr, 0.0f, Color::white(), 1.5f);
    for (int k = 1; k < 3; ++k) {
        p.fillRect({cr.x + cr.width * static_cast<float>(k) / 3.0f, cr.y, 1, cr.height}, Color::white(0.35f));
        p.fillRect({cr.x, cr.y + cr.height * static_cast<float>(k) / 3.0f, cr.width, 1}, Color::white(0.35f));
    }
    const Point hs[8] = {{cr.x, cr.y}, {cr.center().x, cr.y}, {cr.right(), cr.y}, {cr.right(), cr.center().y},
                         {cr.right(), cr.bottom()}, {cr.center().x, cr.bottom()}, {cr.x, cr.bottom()}, {cr.x, cr.center().y}};
    for (const auto& h : hs) { p.fillCircle(h, 6.0f, Color::white()); p.strokeCircle(h, 6.0f, Color::black(0.3f), 1.0f); }
    // Size readout in pixels.
    const bool swap = xf(0).rot % 180 != 0;
    const float nw = swap ? m_pages[0].h : m_pages[0].w, nh = swap ? m_pages[0].w : m_pages[0].h;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%d × %d", static_cast<int>(std::lround(m_crop.w * nw)), static_cast<int>(std::lround(m_crop.h * nh)));
    const Font f = theme().font(TextStyle::Caption);
    const float w = p.measureText(buf, f) + 16;
    const Rect tag{cr.x, std::max(pr.y + 2, cr.y - 26), w, 20};
    p.fillRoundedRect(tag, 10.0f, Color::black(0.65f));
    p.drawText(buf, tag, f, Color::white(), TextAlign::Center);
}

void DocumentView::buildOps(json::Value* ops, bool withCrop) {
    *ops = json::Value::array();
    auto op = [&](const char* kind) { json::Value o = json::Value::object(); o.set("op", kind); return o; };
    if (!m_isPdf) {
        if (m_flipH) ops->push(op("flip_h"));
        if (m_flipV) ops->push(op("flip_v"));
        if (m_pages[0].rot) { json::Value o = op("rotate"); o.set("degrees", m_pages[0].rot); ops->push(o); }
        if (withCrop) {
            const bool swap = m_pages[0].rot % 180 != 0;
            const float nw = swap ? m_pages[0].h : m_pages[0].w, nh = swap ? m_pages[0].w : m_pages[0].h;
            json::Value o = op("crop");
            o.set("x", static_cast<int>(std::lround(m_crop.x * nw)));
            o.set("y", static_cast<int>(std::lround(m_crop.y * nh)));
            o.set("w", std::max(1, static_cast<int>(std::lround(m_crop.w * nw))));
            o.set("h", std::max(1, static_cast<int>(std::lround(m_crop.h * nh))));
            ops->push(o);
        }
        return;
    }
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
        for (const auto& h : m_pages[i].highlights) {
            json::Value o = op("highlight");
            o.set("page", static_cast<int>(i));
            json::Value rects = json::Value::array();
            for (const auto& r : h.rects) { json::Value q = json::Value::array(); q.push(r.x); q.push(r.y); q.push(r.w); q.push(r.h); rects.push(q); }
            o.set("rects", rects);
            o.set("color", h.color);
            o.set("text", h.text);
            ops->push(o);
        }
        for (const auto& f : m_pages[i].fileHl) {
            if (!f.removed) continue;
            json::Value o = op("remove_highlight");
            o.set("page", static_cast<int>(i));
            o.set("index", f.index);
            ops->push(o);
        }
        if (m_pages[i].rot) { json::Value o = op("rotate"); o.set("page", static_cast<int>(i)); o.set("degrees", m_pages[i].rot); ops->push(o); }
    }
}

void DocumentView::applyCrop(bool replace) {
    m_cropping = false;
    clearBanner();
    save(!replace);
}

// --- saving ---------------------------------------------------------------------------------------------------

void DocumentView::save(bool asCopy, std::function<void(bool)> done) {
    if (!m_session || m_pages.empty()) return;
    json::Value ops;
    buildOps(&ops, m_cropping || asCopy);
    // `asCopy` is only used by the crop tool; a plain Save writes back into the file.
    std::string dest = m_path;
    std::string e = ext(m_path);
    if (!m_isPdf) {
        const bool writable = e == "png" || e == "jpg" || e == "jpeg" || e == "bmp";
        if (asCopy || !writable) {
            const fs::path src(m_path);
            const std::string outExt = writable ? e : "png";
            int n = 1;
            do {
                dest = (src.parent_path() / (src.stem().string() + (asCopy ? " cropped" : " edited") + (n > 1 ? " " + std::to_string(n) : "") + "." + outExt)).string();
                ++n;
            } while (fs::exists(dest));
            e = outExt;
        }
    }
    json::Value req = json::Value::object();
    req.set("op", "save");
    req.set("ops", ops);
    req.set("format", e);
    m_status = tr("Saving…");
    invalidate();
    std::weak_ptr<Widget> weak = weak_from_this();
    const bool inPlace = dest == m_path;
    std::thread([this, weak, session = m_session, req, dest, inPlace, isPdf = m_isPdf, gen = m_generation, done] {
        bool ok = false;
        std::string message;
        const json::Value r = session->call(req, 120000);
        if (!r["ok"].boolean()) {
            message = tr(r["error"].str("The changes can't be saved.").c_str());
        } else {
            const std::string out = r["file"].str();
            std::error_code ec;
            bool valid = fs::file_size(out, ec) > 16;
            if (valid && isPdf) { std::ifstream f(out, std::ios::binary); char h[5] = {}; f.read(h, 5); valid = std::string(h, 5) == "%PDF-"; }
            if (!valid) message = tr("The saved file didn't pass verification; the original was not touched.");
            else {
                const std::string tmp = dest + ".pulsar-save-" + std::to_string(getpid());
                fs::copy_file(out, tmp, fs::copy_options::overwrite_existing, ec);
                if (!ec) {
                    struct stat st{};
                    if (stat(dest.c_str(), &st) == 0) chmod(tmp.c_str(), st.st_mode & 07777);
                    fs::rename(tmp, dest, ec);
                }
                if (ec) { message = tr("The file can't be written here: ") + ec.message(); fs::remove(tmp, ec); }
                else ok = true;
            }
            fs::remove(out, ec);
        }
        App::current().post([this, weak, ok, dest, message, inPlace, gen, done] {
            if (!weak.lock() || gen != m_generation) return;
            saveFinished(ok, inPlace ? std::string() : dest, message);
            if (done) done(ok);
        });
    }).detach();
}

void DocumentView::saveFinished(bool ok, const std::string& copyPath, const std::string& message) {
    m_status.clear();
    if (!ok) {
        showBanner(message, {{{}, tr("OK"), [this] { clearBanner(); }}}, true);
        return;
    }
    if (!copyPath.empty()) {
        showBanner(tr("Saved as “%1”.").replace(tr("Saved as “%1”.").find("%1"), 2, fs::path(copyPath).filename().string()) +
                       (ext(copyPath) == "jpg" || ext(copyPath) == "jpeg" ? " " + tr("Metadata, including location, was not copied.") : std::string()),
                   {{{}, tr("OK"), [this] { clearBanner(); }}});
        return;
    }
    reopenKeepingView();
    showBanner(tr("Changes saved."), {});
    App::current().after(2.5, [this, weak = std::weak_ptr<Widget>(weak_from_this())] { if (weak.lock()) clearBanner(); });
}

void DocumentView::reopenKeepingView() {
    m_restore = {true, m_fit, m_zoom, m_physics.offset()};
    m_undo.clear();
    m_redo.clear();
    m_hlSel = {};
    m_flipH = m_flipV = false;
    const std::string path = m_path;
    if (m_session) std::thread([s = m_session] { s->shutdown(); }).detach();
    open(path);
}

void DocumentView::requestClose(std::function<void()> proceed) {
    if (!hasUnsavedChanges()) { proceed(); return; }
    showBanner(tr("Save the highlights in “%1”?").replace(tr("Save the highlights in “%1”?").find("%1"), 2, m_name),
               {{{}, tr("Cancel"), [this] { clearBanner(); }},
                {{}, tr("Don't Save"), [this, proceed] { for (auto& p : m_pages) { p.highlights.clear(); for (auto& f : p.fileHl) f.removed = false; } proceed(); }},
                {{}, tr("Save"), [this, proceed] { clearBanner(); save(false, [proceed](bool ok) { if (ok) proceed(); }); }, true}});
}

// --- info panel -----------------------------------------------------------------------------------------------

void DocumentView::drawInfoPanel(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect vp = viewport();
    const Rect r{vp.right() - 304, vp.y + 10, 294, std::min(vp.height - 20, 420.0f)};
    p.drawShadow(r, 14.0f, Color::black(0.22f), 16.0f, {0, 4});
    p.fillRoundedRect(r, 14.0f, c.contentBackground, c.separator, 1.0f);
    Font head = t.font(TextStyle::Headline);
    head.weight = FontWeight::Semibold;
    const Font body = t.font(TextStyle::Subheadline), small = t.font(TextStyle::Caption);
    float y = r.y + 14;
    p.drawText(p.elidedText(m_name, head, r.width - 28), {r.x + 14, y, r.width - 28, 20}, head, c.label);
    y += 30;
    auto row = [&](const std::string& k, const std::string& v) {
        if (v.empty() || y + 20 > r.bottom()) return;
        p.drawText(k, {r.x + 14, y, 100, 18}, small, c.secondaryLabel);
        p.drawText(p.elidedText(v, body, r.width - 130), {r.x + 116, y, r.width - 130, 18}, body, c.label);
        y += 22;
    };
    struct stat st{};
    stat(m_path.c_str(), &st);
    row(tr("Size"), formatSize(static_cast<std::uintmax_t>(st.st_size)));
    if (!m_isPdf && !m_pages.empty()) row(tr("Dimensions"), std::to_string(static_cast<int>(m_pages[0].w)) + " × " + std::to_string(static_cast<int>(m_pages[0].h)) + " px");
    else row(tr("Pages"), std::to_string(m_pages.size()));
    char date[48];
    std::tm tmv{};
    localtime_r(&st.st_mtime, &tmv);
    std::strftime(date, sizeof date, "%Y-%m-%d %H:%M", &tmv);
    row(tr("Modified"), date);
    const auto& m = m_meta;
    row(tr("Camera"), m["camera"].str());
    row(tr("Taken"), m["taken"].str());
    row(tr("Lens"), m["lens"].str());
    row(tr("Exposure"), m["exposure"].str());
    row(tr("Aperture"), m["aperture"].str());
    row(tr("ISO"), m["iso"].isNumber() ? std::to_string(m["iso"].integer()) : std::string());
    row(tr("Focal length"), m["focal_length"].str());
    row(tr("Software"), m["software"].str());
    if (m.has("gps_lat") && m.has("gps_lon")) {
        y += 6;
        const Rect box{r.x + 10, y, r.width - 20, 96};
        p.fillRoundedRect(box, 10.0f, Color::hex(0xff9f0a, 0.16f));
        p.drawIcon(Icon::Shield, {box.x + 10, box.y + 10, 16, 16}, Color::hex(0xff9f0a));
        // Word-wrapped warning (two lines).
        const std::string warn = tr("This photo contains where it was taken. Be careful when you share it.");
        std::vector<std::string> lines;
        std::string cur;
        std::size_t at = 0;
        while (at <= warn.size()) {
            auto sp = warn.find(' ', at);
            if (sp == std::string::npos) sp = warn.size();
            const std::string word = warn.substr(at, sp - at), trial = cur.empty() ? word : cur + " " + word;
            if (!cur.empty() && p.measureText(trial, small) > box.width - 46) { lines.push_back(cur); cur = word; }
            else cur = trial;
            at = sp + 1;
        }
        if (!cur.empty()) lines.push_back(cur);
        float ly = box.y + 8;
        for (std::size_t k = 0; k < lines.size() && k < 3; ++k, ly += 15) p.drawText(lines[k], {box.x + 34, ly, box.width - 44, 15}, small, c.label);
        ly += 4;
        p.drawText(tr("Location"), {box.x + 34, ly, 60, 16}, small, c.secondaryLabel);
        char loc[64];
        std::snprintf(loc, sizeof loc, "%.5f, %.5f", m["gps_lat"].number(), m["gps_lon"].number());
        p.drawText(m_showLocation ? std::string(loc) : tr("Hidden"), {box.x + 94, ly - 2, box.width - 104, 18}, body, c.label);
        const std::string label = m_showLocation ? tr("Hide Location") : tr("Show Location");
        const float bw = p.measureText(label, small) + 24;
        const Rect b{box.x + 34, ly + 20, bw, 22};
        p.fillRoundedRect(b, 11.0f, c.fill);
        p.drawText(label, b, small, c.label, TextAlign::Center);
        m_buttons.push_back({b, label, [this] { m_showLocation = !m_showLocation; invalidate(); }});
        y += 104;
    }
}

// --- slideshow ------------------------------------------------------------------------------------------------

void DocumentView::startSlideshow() {
    if (m_slides || m_pages.empty()) return;
    m_slidesFit = m_fit;
    m_slidesZoom = m_zoom;
    m_slideIndex = currentPage();
    m_slides = true;
    m_fit = Fit::Page;
    if (onFullscreenRequested) onFullscreenRequested(true);
    applyFit();
    relayout();
    invalidateLayout();
}

void DocumentView::endSlideshow() {
    if (!m_slides) return;
    const int page = m_slideIndex;
    m_slides = false;
    m_fit = m_slidesFit;
    m_zoom = m_slidesZoom;
    if (onFullscreenRequested) onFullscreenRequested(false);
    applyFit();
    relayout();
    goToPage(page, false);
    invalidateLayout();
}

// --- print ----------------------------------------------------------------------------------------------------

void DocumentView::printDialog() {
    m_print = {};
    m_print.open = true;
    m_rangeField->setHidden(false);
    m_rangeField->setText("");
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak] {
        std::string out, def;
        runCommandCapture({"lpstat", "-e"}, &out);
        runCommandCapture({"lpstat", "-d"}, &def);
        std::vector<std::string> printers;
        std::size_t at = 0;
        while (at < out.size()) {
            auto nl = out.find('\n', at);
            if (nl == std::string::npos) nl = out.size();
            if (nl > at) printers.push_back(out.substr(at, nl - at));
            at = nl + 1;
        }
        int pick = 0;
        const auto colon = def.rfind(": ");
        if (colon != std::string::npos) {
            std::string d = def.substr(colon + 2);
            while (!d.empty() && (d.back() == '\n' || d.back() == ' ')) d.pop_back();
            for (std::size_t i = 0; i < printers.size(); ++i) if (printers[i] == d) pick = static_cast<int>(i);
        }
        App::current().post([this, weak, printers, pick] {
            if (!weak.lock()) return;
            m_print.printers = printers;
            m_print.printer = pick;
            invalidate();
        });
    }).detach();
    invalidateLayout();
}

void DocumentView::drawPrintPanel(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect fr = frame();
    const Rect r{fr.center().x - 190, fr.center().y - 130, 380, 270};
    p.fillRect(fr, Color::black(0.25f));
    p.drawShadow(r, 16.0f, Color::black(0.3f), 20.0f, {0, 6});
    p.fillRoundedRect(r, 16.0f, c.contentBackground, c.separator, 1.0f);
    Font head = t.font(TextStyle::Headline);
    head.weight = FontWeight::Semibold;
    const Font body = t.font(TextStyle::Body), small = t.font(TextStyle::Subheadline);
    p.drawText(tr("Print"), {r.x + 20, r.y + 14, r.width - 40, 22}, head, c.label);
    auto pill = [&](const Rect& rr, const std::string& label, std::function<void()> fn, bool prominent = false, bool enabled = true) {
        const bool hot = enabled && rr.contains(m_pointer);
        p.fillRoundedRect(rr, rr.height * 0.5f, prominent ? c.accent.multipliedAlpha(enabled ? (hot ? 0.85f : 1.0f) : 0.4f) : c.fill.multipliedAlpha(hot ? 1.0f : 0.8f));
        p.drawText(label, rr, small, prominent ? Color::white() : c.label.multipliedAlpha(enabled ? 1.0f : 0.5f), TextAlign::Center);
        if (enabled) m_buttons.push_back({rr, label, std::move(fn)});
    };
    float y = r.y + 54;
    p.drawText(tr("Printer"), {r.x + 20, y, 80, 26}, small, c.secondaryLabel);
    const std::string name = m_print.printers.empty() ? tr("No printer found") : m_print.printers[static_cast<std::size_t>(m_print.printer)];
    pill({r.x + 110, y, r.width - 130, 26}, p.elidedText(name, small, r.width - 160) + (m_print.printers.size() > 1 ? "  ▾" : ""), [this] {
        if (!m_print.printers.empty()) m_print.printer = (m_print.printer + 1) % static_cast<int>(m_print.printers.size());
        invalidate();
    }, false, !m_print.printers.empty());
    y += 40;
    p.drawText(tr("Copies"), {r.x + 20, y, 80, 26}, small, c.secondaryLabel);
    pill({r.x + 110, y, 26, 26}, "−", [this] { m_print.copies = std::max(1, m_print.copies - 1); invalidate(); });
    p.drawText(std::to_string(m_print.copies), {r.x + 140, y, 40, 26}, body, c.label, TextAlign::Center);
    pill({r.x + 184, y, 26, 26}, "+", [this] { m_print.copies = std::min(99, m_print.copies + 1); invalidate(); });
    y += 40;
    p.drawText(tr("Pages"), {r.x + 20, y, 80, 26}, small, c.secondaryLabel);
    m_rangeField->arrange({r.x + 110, y, r.width - 130, 26});
    y += 40;
    p.drawText(tr("Two-sided"), {r.x + 20, y, 80, 26}, small, c.secondaryLabel);
    pill({r.x + 110, y, 60, 26}, m_print.duplex ? tr("On") : tr("Off"), [this] { m_print.duplex = !m_print.duplex; invalidate(); });
    if (!m_print.error.empty()) p.drawText(p.elidedText(m_print.error, small, r.width - 40), {r.x + 20, y + 32, r.width - 40, 18}, small, c.red);
    pill({r.x + 20, r.bottom() - 44, 90, 28}, tr("Cancel"), [this] { m_print.open = false; m_rangeField->setHidden(true); invalidateLayout(); });
    pill({r.right() - 110, r.bottom() - 44, 90, 28}, tr("Print"), [this] { doPrint(); }, true, !m_print.printers.empty());
}

void DocumentView::doPrint() {
    std::string range = m_rangeField->text();
    for (char ch : range) if (!(std::isdigit(static_cast<unsigned char>(ch)) || ch == ',' || ch == '-' || ch == ' ')) { m_print.error = tr("Pages: use numbers like 1-3,5."); invalidate(); return; }
    range.erase(std::remove(range.begin(), range.end(), ' '), range.end());
    const std::string printer = m_print.printers[static_cast<std::size_t>(m_print.printer)];
    const int copies = m_print.copies;
    const bool duplex = m_print.duplex;
    m_print.open = false;
    m_rangeField->setHidden(true);
    json::Value ops;
    buildOps(&ops, false);
    const bool edited = ops.size() > 0;
    std::weak_ptr<Widget> weak = weak_from_this();
    showBanner(tr("Sending to the printer…"));
    std::thread([this, weak, session = m_session, path = m_path, printer, copies, duplex, range, ops, edited] {
        std::string file = path, error;
        if (edited) {  // print what the user sees: the document with the pending highlights and rotation
            json::Value req = json::Value::object();
            req.set("op", "export-pdf");
            req.set("ops", ops);
            const json::Value r = session->call(req, 120000);
            if (r["ok"].boolean()) file = r["file"].str(); else error = r["error"].str("The document can't be prepared for printing.");
        }
        std::string output;
        int code = -1;
        if (error.empty()) {
            const char* lp = std::getenv("PULSAR_FILES_LP");
            std::vector<std::string> argv = {lp && *lp ? lp : "lp", "-d", printer, "-n", std::to_string(copies)};
            if (!range.empty()) { argv.push_back("-P"); argv.push_back(range); }
            if (duplex) { argv.push_back("-o"); argv.push_back("sides=two-sided-long-edge"); }
            argv.push_back(file);
            code = runCommandCapture(argv, &output);
            if (code != 0) error = output.empty() ? std::string("lp failed") : output;
        }
        App::current().post([this, weak, error, printer] {
            if (!weak.lock()) return;
            if (error.empty()) {
                std::string s = tr("Sent to “%1”.");
                s.replace(s.find("%1"), 2, printer);
                showBanner(s, {});
                App::current().after(3.0, [this, weak] { if (weak.lock()) clearBanner(); });
            } else {
                showBanner(tr("Printing failed: ") + error, {{{}, tr("OK"), [this] { clearBanner(); }}}, true);
            }
        });
    }).detach();
    invalidateLayout();
}

// --- input ----------------------------------------------------------------------------------------------------

bool DocumentView::onPointerDown(const PointerEvent& e) {
    m_pointer = e.position;
    if (e.button == MouseButton::Left) {
        for (auto it = m_buttons.rbegin(); it != m_buttons.rend(); ++it)
            if (it->rect.contains(e.position) && it->fn) { auto fn = it->fn; fn(); return true; }
    }
    if (m_print.open || m_loading || m_failed) return true;
    for (auto& pg : m_pages) if (pg.fx.active() && !pg.fx.scanning()) pg.fx.dismiss(fxNow(pg));
    if (m_slides) { goToPage(m_slideIndex + 1); return true; }
    if (host()) host()->setFocus(this, false);
    if (e.button == MouseButton::Right) { showContextMenu(e.position); return true; }
    // Highlights: the eraser removes what it touches; otherwise a click on one selects it (a drag still selects text).
    m_downHl = {};
    if (m_eraser && m_canEdit && e.button == MouseButton::Left) {
        m_eraseStroke.clear();
        m_erasing = true;
        const Hit h = hitAt(e.position);
        if (h.page >= 0 && h.inside) removeHighlight(highlightAt(h.page, h.u, h.v), &m_eraseStroke);
        m_panning = false;
        if (m_syncWanted) syncViewEdits();
        notifyActions();
        invalidate();
        return true;
    }
    if (m_hlSel.valid()) { m_hlSel = {}; notifyActions(); }
    if (m_canEdit && !m_cropping) {
        const Hit h = hitAt(e.position);
        if (h.page >= 0 && h.inside) { m_downHl = highlightAt(h.page, h.u, h.v); m_downPos = e.position; }
    }
    if (m_cropping && !m_pages.empty()) {
        const Rect pr = pageRect(0);
        const Rect cr{pr.x + m_crop.x * pr.width, pr.y + m_crop.y * pr.height, m_crop.w * pr.width, m_crop.h * pr.height};
        const Point hs[8] = {{cr.x, cr.y}, {cr.center().x, cr.y}, {cr.right(), cr.y}, {cr.right(), cr.center().y},
                             {cr.right(), cr.bottom()}, {cr.center().x, cr.bottom()}, {cr.x, cr.bottom()}, {cr.x, cr.center().y}};
        m_cropDrag = -1;
        for (int k = 0; k < 8; ++k) if (std::hypot(hs[k].x - e.position.x, hs[k].y - e.position.y) < 12) m_cropDrag = k;
        if (m_cropDrag < 0 && cr.contains(e.position)) m_cropDrag = 8;
        if (m_cropDrag >= 0) { m_cropStart = e.position; m_cropStartRect = m_crop; return true; }
    }
    const Hit h = hitAt(e.position);
    if (h.page >= 0 && h.inside) {
        Page& pg = m_pages[static_cast<std::size_t>(h.page)];
        if (pg.hasLayer) {
            const Size s = pageViewSize(h.page);
            const int w = pg.text.wordAt(h.u, h.v, pg.w / std::max(1.0f, pg.h));
            (void)s;
            if (w >= 0) {
                if (m_selPage >= 0 && m_selPage != h.page) m_pages[static_cast<std::size_t>(m_selPage)].text.clearSelection();
                m_selPage = h.page;
                m_clickCount = e.clickCount;
                if (e.clickCount >= 3) pg.text.selectLine(w);
                else if (e.clickCount == 2) pg.text.selectWord(w);
                else pg.text.beginSelection(w);
                m_selecting = true;
                invalidate();
                return true;
            }
            if (m_selPage >= 0) { m_pages[static_cast<std::size_t>(m_selPage)].text.clearSelection(); m_selPage = -1; }
        }
    }
    m_panning = true;
    m_panLast = e.position;
    invalidate();
    return true;
}

void DocumentView::onPointerMove(const PointerEvent& e) {
    m_pointer = e.position;
    {
        std::string tip;
        for (const auto& t : m_tips) if (t.first.contains(e.position)) tip = t.second;
        if (tip != tooltip()) setTooltip(tip);
    }
    if (m_erasing) {
        const Hit h = hitAt(e.position);
        if (h.page >= 0 && h.inside && removeHighlight(highlightAt(h.page, h.u, h.v), &m_eraseStroke)) { if (m_syncWanted) syncViewEdits(); notifyActions(); }
        invalidate();
        return;
    }
    if (m_eraser) { if (host()) host()->setCursor(CursorShape::Crosshair); invalidate(); return; }
    if (m_cropDrag >= 0 && !m_pages.empty()) {
        const Rect pr = pageRect(0);
        const float dx = (e.position.x - m_cropStart.x) / pr.width, dy = (e.position.y - m_cropStart.y) / pr.height;
        NormRect r = m_cropStartRect;
        float l = r.x, t = r.y, rr = r.x + r.w, b = r.y + r.h;
        const int k = m_cropDrag;
        if (k == 8) { l += dx; rr += dx; t += dy; b += dy; if (l < 0) { rr -= l; l = 0; } if (t < 0) { b -= t; t = 0; } if (rr > 1) { l -= rr - 1; rr = 1; } if (b > 1) { t -= b - 1; b = 1; } }
        else {
            if (k == 0 || k == 6 || k == 7) l += dx;
            if (k == 2 || k == 3 || k == 4) rr += dx;
            if (k == 0 || k == 1 || k == 2) t += dy;
            if (k == 4 || k == 5 || k == 6) b += dy;
        }
        l = std::clamp(l, 0.0f, 1.0f); rr = std::clamp(rr, 0.0f, 1.0f); t = std::clamp(t, 0.0f, 1.0f); b = std::clamp(b, 0.0f, 1.0f);
        if (rr - l < 0.02f) { if (k == 0 || k == 6 || k == 7) l = rr - 0.02f; else rr = l + 0.02f; }
        if (b - t < 0.02f) { if (k == 0 || k == 1 || k == 2) t = b - 0.02f; else b = t + 0.02f; }
        m_crop = {l, t, rr - l, b - t};
        invalidate();
        return;
    }
    if (m_selecting && m_selPage >= 0) {
        Page& pg = m_pages[static_cast<std::size_t>(m_selPage)];
        const Rect r = pageRect(m_selPage);
        const float a = (e.position.x - r.x) / std::max(1.0f, r.width), b = (e.position.y - r.y) / std::max(1.0f, r.height);
        float u, v;
        toBase(xf(m_selPage), std::clamp(a, 0.0f, 1.0f), std::clamp(b, 0.0f, 1.0f), &u, &v);
        const int w = pg.text.nearestWord(u, v, pg.w / std::max(1.0f, pg.h));
        if (w >= 0 && m_clickCount < 2) pg.text.extendSelection(w);
        invalidate();
        return;
    }
    if (m_panning) {
        const Vec2 o = m_physics.offset();
        m_physics.setOffset({std::clamp(o.x - (e.position.x - m_panLast.x), 0.0f, m_physics.maxOffset().x), std::clamp(o.y - (e.position.y - m_panLast.y), 0.0f, m_physics.maxOffset().y)});
        m_panLast = e.position;
        invalidate();
        return;
    }
    if (host() && !m_loading && !m_failed) {
        CursorShape cs = CursorShape::Arrow;
        if (m_cropping) cs = CursorShape::Crosshair;
        else {
            const Hit h = hitAt(e.position);
            if (h.page >= 0 && h.inside && m_pages[static_cast<std::size_t>(h.page)].hasLayer &&
                m_pages[static_cast<std::size_t>(h.page)].text.wordAt(h.u, h.v, 1.0f) >= 0) cs = CursorShape::IBeam;
        }
        host()->setCursor(cs);
    }
    for (const auto& b : m_buttons) if (b.rect.contains(e.position)) { invalidate(); break; }
}

void DocumentView::onPointerUp(const PointerEvent& e) {
    m_panning = false;
    m_cropDrag = -1;
    if (m_erasing) {
        m_erasing = false;
        if (!m_eraseStroke.empty()) {
            if (m_eraseStroke.size() == 1) pushEdit(std::move(m_eraseStroke.front()));
            else { Edit g; g.kind = Edit::Kind::Group; g.group = std::move(m_eraseStroke); pushEdit(std::move(g)); }
            m_eraseStroke.clear();
            notifyActions();
        }
        invalidate();
        return;
    }
    const bool click = m_downHl.valid() && e.clickCount <= 1 && std::hypot(e.position.x - m_downPos.x, e.position.y - m_downPos.y) < 4.0f;
    if (m_selecting) {
        m_selecting = false;
        if (click) {
            // A click (not a drag) on a highlight selects the highlight, not the word under it.
            if (m_selPage >= 0) m_pages[static_cast<std::size_t>(m_selPage)].text.clearSelection();
        } else if (m_highlightTool) addHighlightFromSelection();
    }
    if (click) { m_hlSel = m_downHl; notifyActions(); }
    m_downHl = {};
    invalidate();
}

void DocumentView::onPointerLeave() { m_pointer = {-1, -1}; setTooltip(""); invalidate(); }

bool DocumentView::onScroll(const ScrollEvent& e) {
    if (m_loading || m_failed || m_slides) return true;
    if (hasModifier(e.modifiers, Modifiers::Ctrl)) {
        const float step = e.precise ? std::exp(-e.delta.y * 0.01f) : (e.delta.y > 0 ? 0.88f : 1.14f);
        setZoom(m_zoom * step, e.position);
        return true;
    }
    m_physics.handle(e, now());
    requestAnimationFrame();
    return true;
}

bool DocumentView::onMagnify(const MagnifyEvent& e) {
    if (m_loading || m_failed) return true;
    setZoom(m_zoom * e.scale, e.position);
    return true;
}

bool DocumentView::onKeyDown(const KeyEvent& e) {
    if (m_loading || m_failed) return false;
    const bool ctrl = e.primary();
    if (m_slides) {
        switch (e.key) {
            case Key::Escape: endSlideshow(); return true;
            case Key::Right: case Key::Down: case Key::PageDown: case Key::Space: case Key::Enter: goToPage(m_slideIndex + 1); return true;
            case Key::Left: case Key::Up: case Key::PageUp: case Key::Backspace: goToPage(m_slideIndex - 1); return true;
            case Key::Home: goToPage(0); return true;
            case Key::End: goToPage(static_cast<int>(m_pages.size()) - 1); return true;
            default: return true;
        }
    }
    if (e.key == Key::Escape) {
        if (m_eraser) { setEraser(false); return true; }
        if (m_hlSel.valid()) { m_hlSel = {}; notifyActions(); invalidate(); return true; }
        if (m_print.open) { m_print.open = false; m_rangeField->setHidden(true); invalidateLayout(); return true; }
        if (m_cropping) { m_cropping = false; clearBanner(); notifyActions(); return true; }
        if (m_searchOpen) { toggleSearch(); return true; }
        if (m_gotoOpen) { m_gotoOpen = false; m_gotoField->setHidden(true); invalidateLayout(); return true; }
        if (m_infoOpen) { m_infoOpen = false; notifyActions(); invalidate(); return true; }
        return false;
    }
    if (ctrl) {
        switch (e.key) {
            case Key::C: copySelection(); return true;
            case Key::A: if (m_selPage < 0) m_selPage = currentPage(); m_pages[static_cast<std::size_t>(m_selPage)].text.selectAll(); invalidate(); return true;
            case Key::F: if (m_mode == Mode::Viewer) { if (!m_searchOpen) toggleSearch(); else if (host()) host()->setFocus(m_searchField.get(), true); } return true;
            case Key::P: if (m_isPdf) printDialog(); return true;
            case Key::S: perform("save"); return true;
            case Key::Z: if (e.shift()) redo(); else undo(); return true;
            case Key::Y: redo(); return true;
            case Key::L: rotatePage(-90); return true;
            case Key::R: rotatePage(90); return true;
            case Key::Equals: zoomBy(1.25f); return true;
            case Key::Minus: zoomBy(0.8f); return true;
            case Key::Num0: m_fit = Fit::Actual; invalidateLayout(); return true;
            case Key::Num1: m_fit = Fit::Page; invalidateLayout(); return true;
            case Key::Num2: m_fit = Fit::Width; invalidateLayout(); return true;
            case Key::Num3: m_fit = Fit::Height; invalidateLayout(); return true;
            default: break;
        }
    }
    if (e.key == Key::F5) { startSlideshow(); return true; }
    if ((e.key == Key::Delete || e.key == Key::Backspace) && m_canRemove && m_hlSel.valid()) { removeSelectedHighlights(); return true; }
    if (m_mode == Mode::Viewer && e.key == Key::G && false) return true;
    const Vec2 o = m_physics.offset();
    const bool pagedFit = m_fit == Fit::Page && m_pages.size() > 1;
    switch (e.key) {
        case Key::Down: if (pagedFit) goToPage(currentPage() + 1); else scrollTo({o.x, o.y + 60}, true); return true;
        case Key::Up: if (pagedFit) goToPage(currentPage() - 1); else scrollTo({o.x, o.y - 60}, true); return true;
        case Key::Right: if (m_pages.size() > 1 && m_fit != Fit::Custom) goToPage(currentPage() + 1); else scrollTo({o.x + 60, o.y}, true); return true;
        case Key::Left: if (m_pages.size() > 1 && m_fit != Fit::Custom) goToPage(currentPage() - 1); else scrollTo({o.x - 60, o.y}, true); return true;
        case Key::PageDown: case Key::Space: if (m_pages.size() > 1) goToPage(currentPage() + 1); else scrollTo({o.x, o.y + viewport().height * 0.9f}, true); return true;
        case Key::PageUp: if (m_pages.size() > 1) goToPage(currentPage() - 1); else scrollTo({o.x, o.y - viewport().height * 0.9f}, true); return true;
        case Key::Home: scrollTo({o.x, 0}, true); return true;
        case Key::End: scrollTo({o.x, m_physics.maxOffset().y}, true); return true;
        default: return false;
    }
}

void DocumentView::showContextMenu(Point at) {
    std::vector<MenuItem> items;
    const bool sel = m_selPage >= 0 && m_pages[static_cast<std::size_t>(m_selPage)].text.hasSelection();
    items.push_back(MenuItem(tr("Copy"), [this] { copySelection(); }).withShortcut("Ctrl+C").withIcon(Icon::DocOnDoc));
    items.back().enabled = sel;
    if (m_isPdf && m_canEdit) {
        items.push_back(MenuItem(tr("Highlight"), [this] { addHighlightFromSelection(); }).withIcon(Icon::Pencil));
        items.back().enabled = sel;
        if (m_canRemove) {
            const Hit h = hitAt(at);
            const HlRef under = h.page >= 0 && h.inside ? highlightAt(h.page, h.u, h.v) : HlRef{};
            if (under.valid() || !highlightsUnderSelection().empty()) {
                items.push_back(MenuItem(tr("Remove Highlight"), [this, under] {
                    if (under.valid()) m_hlSel = under;
                    removeSelectedHighlights();
                }).withShortcut("Del").withIcon(Icon::Trash));
            }
        }
    }
    items.push_back(MenuItem(tr("Select All"), [this] {
        if (m_selPage < 0) m_selPage = currentPage();
        m_pages[static_cast<std::size_t>(m_selPage)].text.selectAll();
        invalidate();
    }).withShortcut("Ctrl+A"));
    if (m_canOcr && !m_pages.empty() && !m_pages[static_cast<std::size_t>(currentPage())].hasLayer) {
        items.push_back(MenuItem::separator());
        items.push_back(MenuItem(tr("Recognise Text"), [this] { runOcr(currentPage()); }).withIcon(Icon::Sparkles));
    }
    auto menu = std::make_shared<MenuView>(std::move(items));
    menu->setAnchorRect({at.x, at.y, 1, 1});
    menu->showFrom(*this, PopupEdge::Below);
}

// --- scripted steps (screenshots and tests) -------------------------------------------------------------------

void DocumentView::demoStep(const std::string& step) {
    const auto colon = step.find(':');
    const std::string what = step.substr(0, colon), arg = colon == std::string::npos ? std::string() : step.substr(colon + 1);
    const Rect vp = viewport();
    if (what == "zoom") setZoom(static_cast<float>(std::atof(arg.c_str())) * unit(), vp.center());
    else if (what == "fit") { m_fit = arg == "height" ? Fit::Height : arg == "page" ? Fit::Page : arg == "actual" ? Fit::Actual : Fit::Width; invalidateLayout(); }
    else if (what == "page") goToPage(std::atoi(arg.c_str()) - 1, false);
    else if (what == "select") {
        // select:<first word>[:<count>] selects that word and the following ones on the first page that has it.
        const auto c2 = arg.find(':');
        const std::string w = arg.substr(0, c2);
        const int n = c2 == std::string::npos ? 1 : std::atoi(arg.c_str() + c2 + 1);
        for (std::size_t i = 0; i < m_pages.size(); ++i) {
            const auto& words = m_pages[i].text.words();
            for (std::size_t k = 0; k < words.size(); ++k)
                if (words[k].text == w) {
                    m_selPage = static_cast<int>(i);
                    m_pages[i].text.beginSelection(static_cast<int>(k));
                    m_pages[i].text.extendSelection(std::min(static_cast<int>(words.size()) - 1, static_cast<int>(k) + n - 1));
                    invalidate();
                    return;
                }
        }
    }
    else if (what == "selectall") { if (m_selPage < 0) m_selPage = currentPage(); m_pages[static_cast<std::size_t>(m_selPage)].text.selectAll(); invalidate(); }
    else if (what == "highlight") addHighlightFromSelection();
    else if (what == "color") { m_colorIndex = std::clamp(std::atoi(arg.c_str()), 0, 4); }
    else if (what == "undo") undo();
    else if (what == "redo") redo();
    else if (what == "hlpick") {
        // hlpick:<page>:<n>: select the n-th highlight (1-based; the file's first, then the pending ones) of a page.
        const auto c2 = arg.find(':');
        const int page = std::atoi(arg.c_str()) - 1, n = c2 == std::string::npos ? 1 : std::atoi(arg.c_str() + c2 + 1);
        if (page >= 0 && page < static_cast<int>(m_pages.size())) {
            std::vector<HlRef> all;
            for (const auto& f : m_pages[static_cast<std::size_t>(page)].fileHl) if (!f.removed) all.push_back({page, true, f.index});
            for (const auto& h : m_pages[static_cast<std::size_t>(page)].highlights) all.push_back({page, false, h.uid});
            if (n >= 1 && n <= static_cast<int>(all.size())) {
                m_hlSel = all[static_cast<std::size_t>(n - 1)];
                goToPage(page, false);
            }
        }
    }
    else if (what == "hlremove") removeSelectedHighlights();
    else if (what == "hlclear") clearHighlights(arg == "doc" ? -1 : std::atoi(arg.c_str()) - 1);
    else if (what == "hlconfirm") confirmClearHighlights(arg == "doc" ? -1 : std::atoi(arg.c_str()) - 1);
    else if (what == "removemenu") showRemoveMenu(nullptr);
    else if (what == "eraser") setEraser(!m_eraser);
    else if (what == "state") {
        int pending = 0, inFile = 0, removed = 0;
        for (const auto& pg : m_pages) {
            pending += static_cast<int>(pg.highlights.size());
            for (const auto& f : pg.fileHl) (f.removed ? removed : inFile)++;
        }
        std::fprintf(stderr, "FILES_VIEWER_STATE pending=%d file=%d removed=%d undo=%zu redo=%zu selected=%d dirty=%d applying=%d\n", pending, inFile, removed,
                     m_undo.size(), m_redo.size(), m_hlSel.valid() ? 1 : 0, hasUnsavedChanges() ? 1 : 0, m_applying ? 1 : 0);
    }
    else if (what == "ocrhold") { Page& pg = m_pages[static_cast<std::size_t>(currentPage())]; pg.ocrRunning = true; pg.ocrStart = now(); pg.fx.start(pg.ocrStart); requestAnimationFrame(); invalidate(); }
    else if (what == "quit") App::current().quit(0);
    else if (what == "rotate") rotatePage(arg == "left" ? -90 : 90);
    else if (what == "ocr") runOcr(arg.empty() ? currentPage() : std::atoi(arg.c_str()) - 1);
    else if (what == "search") { if (!m_searchOpen) toggleSearch(); m_searchField->setText(arg); runSearch(arg); }
    else if (what == "info") { m_infoOpen = !m_infoOpen; invalidate(); }
    else if (what == "showloc") { m_showLocation = true; invalidate(); }
    else if (what == "crop") startCrop();
    else if (what == "cropto") { float a = 0, b = 0, c = 1, d = 1; std::sscanf(arg.c_str(), "%f/%f/%f/%f", &a, &b, &c, &d); m_crop = {a, b, c, d}; invalidate(); }
    else if (what == "applycrop") applyCrop(arg == "replace");
    else if (what == "save") save(false);
    else if (what == "slideshow") startSlideshow();
    else if (what == "next") goToPage(currentPage() + 1, false);
    else if (what == "endslides") endSlideshow();
    else if (what == "print") printDialog();
    else if (what == "doprint") { m_print.open = true; if (m_print.printers.empty()) m_print.printers = {"TestPrinter"}; doPrint(); }
    else if (what == "flip") flip(true);
    notifyActions();
}

}  // namespace finder
