#include "arrangement.hpp"

#include <algorithm>
#include <cmath>

using namespace uikit;
namespace dl = displaylayout;

namespace {
constexpr float kHeight = 270;
constexpr float kPadding = 16;
constexpr float kDragThreshold = 4;
}  // namespace

void ArrangementView::setEntries(std::vector<ArrangementEntry> entries) {
    m_entries = std::move(entries);
    if (m_selected >= static_cast<int>(m_entries.size())) m_selected = -1;
    m_drag = -1;
    invalidate();
}

void ArrangementView::setSelected(int index) {
    if (index == m_selected) return;
    m_selected = index;
    invalidate();
}

Size ArrangementView::measureContent(Size /*available*/) { return {0, kHeight}; }

ArrangementView::View ArrangementView::computeView() const {
    View v;
    if (m_entries.empty()) return v;
    int minX = m_entries[0].rect.x, minY = m_entries[0].rect.y, maxX = m_entries[0].rect.right(), maxY = m_entries[0].rect.bottom();
    int biggest = 0;
    for (const auto& e : m_entries) {
        minX = std::min(minX, e.rect.x);
        minY = std::min(minY, e.rect.y);
        maxX = std::max(maxX, e.rect.right());
        maxY = std::max(maxY, e.rect.bottom());
        biggest = std::max({biggest, e.rect.w, e.rect.h});
    }
    // Room around the group so a monitor can be dragged above, below or beside the others.
    const float margin = static_cast<float>(biggest) * 0.4f;
    const float worldW = static_cast<float>(maxX - minX) + 2 * margin;
    const float worldH = static_cast<float>(maxY - minY) + 2 * margin;
    const Rect c = contentRect();
    v.scale = std::min((c.width - 2 * kPadding) / worldW, (c.height - 2 * kPadding) / worldH);
    v.minX = static_cast<float>(minX) - margin;
    v.minY = static_cast<float>(minY) - margin;
    v.originX = c.x + (c.width - worldW * v.scale) * 0.5f;
    v.originY = c.y + (c.height - worldH * v.scale) * 0.5f;
    return v;
}

Rect ArrangementView::toScreen(const View& v, const dl::Rect& r) const {
    return {v.originX + (static_cast<float>(r.x) - v.minX) * v.scale, v.originY + (static_cast<float>(r.y) - v.minY) * v.scale,
            static_cast<float>(r.w) * v.scale, static_cast<float>(r.h) * v.scale};
}

int ArrangementView::hit(const View& v, Point p) const {
    // Later entries are drawn on top; the selected one is on top of all.
    if (m_selected >= 0 && toScreen(v, m_entries[static_cast<size_t>(m_selected)].rect).contains(p)) return m_selected;
    for (int i = static_cast<int>(m_entries.size()) - 1; i >= 0; --i) {
        if (toScreen(v, m_entries[static_cast<size_t>(i)].rect).contains(p)) return i;
    }
    return -1;
}

dl::Rect ArrangementView::dragRect(const View& v) const {
    const auto& e = m_entries[static_cast<size_t>(m_drag)];
    const float wx = (m_pointer.x - m_grabX - v.originX) / v.scale + v.minX;
    const float wy = (m_pointer.y - m_grabY - v.originY) / v.scale + v.minY;
    return {static_cast<int>(std::lround(wx)), static_cast<int>(std::lround(wy)), e.rect.w, e.rect.h};
}

std::optional<dl::Point> ArrangementView::snapped(const View& v) const {
    std::vector<dl::Rect> rects;
    for (const auto& e : m_entries) rects.push_back(e.rect);
    const dl::Rect want = dragRect(v);
    // Edges and centres within ~10 screen points jump into alignment.
    return dl::snapPosition(rects, static_cast<size_t>(m_drag), {want.x, want.y}, static_cast<int>(10 / v.scale));
}

bool ArrangementView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    const View v = computeView();
    const int i = hit(v, e.position);
    if (i < 0) return false;
    if (i != m_selected) {
        m_selected = i;
        invalidate();
        if (m_onSelect) m_onSelect(i);
    }
    if (m_draggable && m_entries.size() > 1) {
        m_drag = i;
        m_moved = false;
        m_frozen = v;
        m_downAt = e.position;
        m_pointer = e.position;
        const Rect r = toScreen(v, m_entries[static_cast<size_t>(i)].rect);
        m_grabX = e.position.x - r.x;
        m_grabY = e.position.y - r.y;
    }
    return true;
}

void ArrangementView::onPointerMove(const PointerEvent& e) {
    if (m_drag < 0) return;
    m_pointer = e.position;
    if (!m_moved && std::hypot(e.position.x - m_downAt.x, e.position.y - m_downAt.y) > kDragThreshold) m_moved = true;
    if (m_moved) invalidate();
}

void ArrangementView::onPointerUp(const PointerEvent& /*e*/) {
    if (m_drag < 0) return;
    const int index = m_drag;
    const bool moved = m_moved;
    const auto target = moved ? snapped(m_frozen) : std::nullopt;
    m_drag = -1;
    m_moved = false;
    invalidate();
    if (moved && target && m_onMove) {
        const auto& cur = m_entries[static_cast<size_t>(index)].rect;
        if (target->x != cur.x || target->y != cur.y) m_onMove(index, *target);
    }
}

namespace {
/// `text` shortened with an ellipsis until it fits `width` (whole UTF-8 characters).
std::string fitText(const Painter& p, const std::string& text, const Font& font, float width) {
    if (p.measureText(text, font) <= width) return text;
    std::vector<size_t> cuts;
    for (size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) cuts.push_back(i);
    }
    size_t lo = 0, hi = cuts.size();
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (p.measureText(text.substr(0, cuts[mid - 1]) + "…", font) <= width) lo = mid;
        else hi = mid - 1;
    }
    return (lo == 0 ? std::string() : text.substr(0, cuts[lo - 1])) + "…";
}
}  // namespace

void ArrangementView::draw(Painter& p) {
    const auto& c = theme().colors;
    const Rect area = contentRect();
    p.fillRoundedRect(area, 8, c.tertiaryFill);
    if (m_entries.empty()) return;
    const View v = m_drag >= 0 ? m_frozen : computeView();

    auto drawEntry = [&](const ArrangementEntry& e, Rect d, bool selected, float opacity) {
        d = d.inset(1.5f);
        p.pushOpacity(opacity);
        // A mirror set is drawn as a stack of outlines.
        if (e.mirrored > 1) p.fillRoundedRect(d.translated({4, -4}), 5, c.secondaryFill, c.separator, 1.0f);
        p.fillRoundedRect(d, 5, selected ? c.accent.withAlpha(0.20f) : c.fill, selected ? c.accent : c.separator, selected ? 2.0f : 1.0f);
        p.pushClip(d, 5);
        if (e.primary) p.fillRect({d.x, d.y, d.width, std::max(3.0f, std::min(8.0f, d.height * 0.07f))}, c.label.withAlpha(0.75f));
        const Font title = theme().font(TextStyle::Subheadline).withWeight(FontWeight::Semibold);
        const Font detail = theme().font(TextStyle::Caption);
        const float mid = d.center().y;
        p.drawText(fitText(p, e.title, title, d.width - 12), {d.x + 6, mid - 16, d.width - 12, 18}, title, c.label, TextAlign::Center);
        p.drawText(fitText(p, e.detail, detail, d.width - 12), {d.x + 6, mid + 2, d.width - 12, 16}, detail, c.secondaryLabel, TextAlign::Center);
        p.popClip();
        if (e.number > 0) {
            const Point at{d.x + 11, d.y + 11};
            p.fillCircle(at, 7.5f, selected ? c.accent : c.secondaryLabel);
            p.drawText(std::to_string(e.number), Rect{at.x - 8, at.y - 8, 16, 16}, theme().font(TextStyle::Caption).withWeight(FontWeight::Semibold),
                       c.onAccent, TextAlign::Center);
        }
        p.popOpacity();
    };

    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (static_cast<int>(i) == m_selected) continue;
        drawEntry(m_entries[i], toScreen(v, m_entries[i].rect), false, static_cast<int>(i) == m_drag && m_moved ? 0.35f : 1.0f);
    }
    if (m_selected >= 0) {
        const auto& e = m_entries[static_cast<size_t>(m_selected)];
        drawEntry(e, toScreen(v, e.rect), true, m_selected == m_drag && m_moved ? 0.35f : 1.0f);
    }
    if (m_drag >= 0 && m_moved) {
        const auto& e = m_entries[static_cast<size_t>(m_drag)];
        if (auto s = snapped(v)) {
            // Where it will land.
            const Rect t = toScreen(v, {s->x, s->y, e.rect.w, e.rect.h});
            p.strokeRoundedRect(t.inset(1.5f), 5, c.accent, 2.0f);
        }
        ArrangementEntry ghost = e;
        drawEntry(ghost, toScreen(v, dragRect(v)), true, 0.85f);
    }
}
