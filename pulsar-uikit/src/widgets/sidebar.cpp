#include "uikit/widgets/sidebar.hpp"

#include <cmath>

#include "uikit/app.hpp"
#include "uikit/painter.hpp"

namespace uikit {

namespace {
constexpr float kRowInset = 10;
constexpr float kHeaderGap = 10;
}  // namespace

SidebarView::SidebarView(std::vector<SidebarItem> items) : m_items(std::move(items)) {
    m_physics.setBouncesWhenFitting(false, true);
    for (const auto& it : m_items) {
        if (!it.isHeader && it.enabled) {
            m_selection = it.id;
            break;
        }
    }
}

void SidebarView::setItems(std::vector<SidebarItem> items) {
    m_items = std::move(items);
    m_hovered = -1;
    m_pressedAction.clear();
    m_actionHovered = false;
    m_rowDrag = false;
    m_dragRow = -1;
    m_hasInsertion = false;
    m_insertionId.clear();
    m_highlight.set({});
    invalidateLayout();
}

void SidebarView::setSelection(const std::string& id, bool notify) {
    if (id == m_selection) return;
    int oldIndex = -1;
    int newIndex = -1;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        if (m_items[static_cast<size_t>(i)].isHeader) continue;
        if (m_items[static_cast<size_t>(i)].id == m_selection) oldIndex = i;
        if (m_items[static_cast<size_t>(i)].id == id) newIndex = i;
    }
    if (newIndex < 0 && !id.empty()) return;
    m_selection = id;
    // Glide the selection pill from the old row to the new one (positions relative to the list).
    if (oldIndex >= 0 && newIndex >= 0 && host()) {
        Rect from = rowRect(oldIndex).translated({-frame().x, -listTop() + m_scroll});
        Rect to = rowRect(newIndex).translated({-frame().x, -listTop() + m_scroll});
        m_highlight.set(m_highlight.isAnimating(now()) ? m_highlight.value(now()) : from);
        m_highlight.animateTo(to, now(), Transition::spring(0.32f));
    } else {
        m_highlight.set({});
    }
    invalidate();
    // A controller may rebuild/restore selection while handling this callback.
    const auto selectedId = m_selection;
    if (notify && m_onSelect) m_onSelect(selectedId);
}

void SidebarView::setSelectionStyle(SidebarSelectionStyle s) {
    m_style = s;
    invalidate();
}

void SidebarView::setHeader(std::shared_ptr<Widget> header) {
    if (m_header) removeChild(m_header.get());
    m_header = std::move(header);
    if (m_header) addChild(m_header);
}

float SidebarView::rowHeight(const SidebarItem& item) const {
    // An untitled header is just a gap between groups (System Settings style).
    if (item.isHeader) return item.title.empty() ? 12.0f : 24.0f;
    return theme().metrics.rowHeight + (item.subtitle.empty() ? 0.0f : 18.0f);
}

float SidebarView::listTop() const {
    // Leave room for the traffic lights, which sit on top of the sidebar.
    float top = frame().y;
    if (auto* h = host()) top = std::max(top, h->titleBarHeight());
    if (m_header) top = m_header->frame().bottom() + 8;
    return top;
}

float SidebarView::contentHeight() const {
    float h = 0;
    for (size_t i = 0; i < m_items.size(); ++i) {
        if (m_items[i].isHeader && i > 0) h += kHeaderGap;
        h += rowHeight(m_items[i]);
    }
    return h + 8;
}

Rect SidebarView::rowRect(int index) const {
    float y = listTop() - m_scroll;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        const auto& item = m_items[static_cast<size_t>(i)];
        if (item.isHeader && i > 0) y += kHeaderGap;
        float h = rowHeight(item);
        if (i == index) return {frame().x + kRowInset, y, frame().width - kRowInset * 2, h};
        y += h;
    }
    return {};
}

int SidebarView::rowAt(Point p) const {
    if (p.y < listTop()) return -1;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        if (m_items[static_cast<size_t>(i)].isHeader) continue;
        if (rowRect(i).contains(p)) return i;
    }
    return -1;
}

std::string SidebarView::itemIdAt(Point p) const {
    const int index = rowAt(p);
    if (index < 0 || index >= static_cast<int>(m_items.size())) return {};
    const auto& item = m_items[static_cast<size_t>(index)];
    return item.enabled ? item.id : std::string();
}

std::pair<int, int> SidebarView::sectionBounds(int row) const {
    if (row < 0 || row >= static_cast<int>(m_items.size())) return {0, 0};
    int start = row;
    while (start > 0 && !m_items[static_cast<size_t>(start)].isHeader) --start;
    if (m_items[static_cast<size_t>(start)].isHeader) ++start;
    int end = row;
    while (end < static_cast<int>(m_items.size()) && !m_items[static_cast<size_t>(end)].isHeader) ++end;
    return {start, end};
}

std::string SidebarView::insertionIdAt(Point p) const {
    if (p.y < listTop()) return {};
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        const auto& item = m_items[static_cast<size_t>(i)];
        if (item.isHeader) continue;
        if (rowRect(i).center().y > p.y) return item.id;
    }
    return {};
}

std::string SidebarView::dropBeforeIdAt(Point p) const { return insertionIdAt(p); }

void SidebarView::setDropHint(const std::string& beforeId, bool active) {
    if (m_externalInsertion == active && m_externalInsertionId == beforeId) return;
    m_externalInsertion = active;
    m_externalInsertionId = beforeId;
    invalidate();
}

void SidebarView::drawInsertionLine(Painter& p) const {
    const std::string& anchor = m_rowDrag ? m_insertionId : m_externalInsertionId;
    if (!m_rowDrag && !m_externalInsertion) return;
    float y = listTop() - m_scroll;
    bool placed = false;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        const auto& item = m_items[static_cast<size_t>(i)];
        if (!item.isHeader && item.id == anchor) {
            placed = true;
            break;
        }
        if (item.isHeader && i > 0) y += kHeaderGap;
        y += rowHeight(item);
    }
    if (!placed) y = listTop() - m_scroll + contentHeight() - 8;
    const Rect line{frame().x + kRowInset + 4, y - 1, frame().width - kRowInset * 2 - 8, 2};
    p.fillRoundedRect(line, 1, theme().colors.accent);
}

Rect SidebarView::actionRect(int index) const {
    const auto row = rowRect(index);
    return {row.right() - 30, row.center().y - 13, 26, 26};
}

Size SidebarView::measureContent(Size available) {
    if (m_header) m_header->measure({std::max(0.0f, available.width - kRowInset * 2), available.height});
    return {available.width, std::isfinite(available.height) ? available.height : contentHeight()};
}

void SidebarView::arrangeContent(const Rect& content) {
    if (m_header) {
        float top = content.y;
        if (auto* h = host()) top = std::max(top, h->titleBarHeight());
        Size s = m_header->measure({content.width - kRowInset * 2, content.height});
        m_header->arrange({content.x + kRowInset, top, content.width - kRowInset * 2, s.height});
    }
    clampScroll();
}

void SidebarView::clampScroll() {
    const float visible = frame().bottom() - listTop();
    m_physics.setLimits({0, std::max(0.0f, contentHeight() - visible)}, {frame().width, visible});
    m_scroll = m_physics.offset().y;
}

void SidebarView::stepScroll() {
    if (!m_physics.isAnimating()) return;
    if (m_physics.step(now())) requestAnimationFrame();
    else if (auto* h = host(); h && m_physics.deadline() >= 0) h->scheduleFrame(m_physics.deadline());
    m_scroll = m_physics.offset().y;
}

void SidebarView::draw(Painter& p) {
    stepScroll();
    const Theme& t = theme();
    const auto& c = t.colors;
    // Like macOS source lists: accent selection while focused (or when asked for), gray otherwise.
    const bool accent = m_style == SidebarSelectionStyle::Accent || isFocused();
    const bool key = host() && host()->isKeyWindow();
    const Font font = t.font(TextStyle::Body);
    const Font headerFont = t.font(TextStyle::Subheadline).withWeight(FontWeight::Semibold);
    const float radius = t.metrics.rowRadius;

    paintChildren(p);
    p.pushClip({frame().x, listTop(), frame().width, frame().bottom() - listTop()});

    // Selection pill (animated between rows).
    int selected = -1;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        if (!m_items[static_cast<size_t>(i)].isHeader && m_items[static_cast<size_t>(i)].id == m_selection) selected = i;
    }
    Color selFill = accent && key ? c.accent : c.fill.mix(c.unemphasizedSelection, 0.3f);
    if (selected >= 0) {
        Rect target = rowRect(selected);
        Rect pill = target;
        if (m_highlight.isAnimating(now()))
            pill = sample(m_highlight).translated({frame().x, listTop() - m_scroll});
        p.fillRoundedRect(pill, radius, selFill);
    }

    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        const auto& item = m_items[static_cast<size_t>(i)];
        Rect row = rowRect(i);
        if (row.bottom() < listTop() || row.y > frame().bottom()) continue;
        if (item.isHeader) {
            p.drawText(item.title, {row.x + 8, row.y + 4, row.width - 8, row.height - 4}, headerFont, c.tertiaryLabel);
            continue;
        }
        const bool isSel = i == selected;
        if (!isSel && i == m_hovered) p.fillRoundedRect(row, radius, c.hover);
        const bool onAccent = isSel && accent && key;
        Color text = onAccent ? c.onAccent : item.enabled ? c.label : c.secondaryLabel;
        float x = row.x + 8;
        if (item.dot) {
            p.fillCircle({x + 11, row.center().y}, 5.0f, onAccent ? c.onAccent : *item.dot);
            x += 28;
        } else if (item.image) {
            const auto& art = onAccent && item.imageSelected ? item.imageSelected : item.image;
            if (item.tile) {
                Rect tile{x, row.center().y - 10, 20, 20};
                p.fillVerticalGradient(tile, 5.5f, item.tile->lighter(0.12f), *item.tile);
                p.strokeRoundedRect(tile, 5.5f, Color::black(0.06f), 0.5f);
                p.drawImage(tile.inset(5.0f), *art, 0.0f, item.enabled ? 1.0f : 0.45f);
            } else {
                Rect iconRect{x + 1, row.center().y - 8, 16, 16};
                p.drawImage(iconRect, *art, 0.0f, item.enabled ? 1.0f : 0.45f);
            }
            x += 28;
        } else if (item.icon != Icon::None) {
            if (item.tile) {
                Rect tile{x, row.center().y - 10, 20, 20};
                p.fillVerticalGradient(tile, 5.5f, item.tile->lighter(0.12f), *item.tile);
                p.strokeRoundedRect(tile, 5.5f, Color::black(0.06f), 0.5f);
                p.drawIcon(item.icon, tile.inset(5.0f), Color::white(), 1.05f);
            } else {
                Color ic = onAccent ? c.onAccent : c.accent;
                p.drawIcon(item.icon, {x + 1, row.center().y - 8, 16, 16}, ic, isSel ? IconStyle::Filled : IconStyle::Outline);
            }
            x += 28;
        }
        float right = row.right() - 8;
        if (item.actionIcon != Icon::None || item.busy) {
            const auto action = actionRect(i);
            if (item.busy) {
                const float angle = static_cast<float>(std::fmod(now() * 5.0, 6.2831853));
                p.drawArc(action.center(), 6, angle, 4.5f, onAccent ? c.onAccent : c.accent, 1.6f);
                requestAnimationFrame();
            } else {
                if (i == m_hovered && m_actionHovered)
                    p.fillRoundedRect(action, 7, onAccent ? c.onAccent.withAlpha(0.18f) : c.fill);
                p.drawIcon(item.actionIcon, action.inset(6), onAccent ? c.onAccent : c.secondaryLabel);
            }
            right = action.x - 4;
        }
        if (!item.badge.empty()) {
            Font bf = t.font(TextStyle::Subheadline);
            float bw = p.measureText(item.badge, bf);
            p.drawText(item.badge, {right - bw, row.y, bw, row.height}, bf,
                       onAccent ? c.onAccent.withAlpha(0.8f) : c.secondaryLabel);
            right -= bw + 6;
        }
        p.pushClip({x, row.y, std::max(0.0f, right - x), row.height});
        const float room = std::max(0.0f, right - x);
        if (item.subtitle.empty()) {
            p.drawText(p.elidedText(item.title, font, room), {x, row.y, right - x, row.height}, font, text);
        } else {
            const Font titleFont = font.withWeight(FontWeight::Medium);
            const Font subFont = t.font(TextStyle::Caption);
            p.drawText(p.elidedText(item.title, titleFont, room), {x, row.y + 5, right - x, 20}, titleFont, text);
            p.drawText(p.elidedText(item.subtitle, subFont, room), {x, row.y + 25, right - x, 16}, subFont,
                       onAccent ? c.onAccent.withAlpha(0.8f) : c.secondaryLabel);
        }
        p.popClip();
    }
    drawInsertionLine(p);
    p.popClip();
}

bool SidebarView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    m_pressed = rowAt(e.position);
    m_pressPoint = e.position;
    m_leftDown = true;
    m_dragRow = -1;
    m_rowDrag = false;
    if (m_pressed < 0) return false;
    const auto& item = m_items[static_cast<size_t>(m_pressed)];
    if (item.busy || !item.enabled) return true;
    if (item.actionIcon != Icon::None && actionRect(m_pressed).contains(e.position)) {
        m_pressedAction = item.id;
        return true;
    }
    // Selection happens on mouse down in macOS source lists.
    setSelection(m_items[static_cast<size_t>(m_pressed)].id, true);
    if (auto* h = host()) h->setFocus(this, false);
    return true;
}

void SidebarView::onPointerMove(const PointerEvent& e) {
    int r = rowAt(e.position);
    if (m_leftDown && m_pressed >= 0 && !m_items[static_cast<size_t>(m_pressed)].isHeader &&
        m_items[static_cast<size_t>(m_pressed)].enabled) {
        const float dx = e.position.x - m_pressPoint.x;
        const float dy = e.position.y - m_pressPoint.y;
        if (!m_rowDrag && std::sqrt(dx * dx + dy * dy) >= m_dragThreshold && m_onMoveItem) {
            m_rowDrag = true;
            m_dragRow = m_pressed;
        }
        if (m_rowDrag) {
            auto [start, end] = sectionBounds(m_dragRow);
            int insertion = end;
            for (int i = start; i < end; ++i) {
                if (i == m_dragRow) continue;
                if (rowRect(i).center().y > e.position.y) { insertion = i; break; }
            }
            int before = insertion;
            while (before < end && m_items[static_cast<size_t>(before)].isHeader) ++before;
            m_insertionId = before < end ? m_items[static_cast<size_t>(before)].id : std::string();
            m_hasInsertion = true;
            invalidate();
            return;
        }
    }
    const bool action = r >= 0 && actionRect(r).contains(e.position);
    if (r != m_hovered || action != m_actionHovered) {
        m_hovered = r;
        m_actionHovered = action;
        if (r >= 0) {
            const auto& item = m_items[static_cast<size_t>(r)];
                            const std::string actionVerb = item.actionIcon == Icon::Eject   ? uiText("Eject")
                                               : item.actionIcon == Icon::Minus ? uiText("Remove from Sidebar")
                                                                                : std::string();
                setTooltip(action && !actionVerb.empty() ? actionVerb + " “" + item.title + "”" :
                           item.subtitle.empty() ? std::string() : item.title + " · " + item.subtitle);
        } else setTooltip({});
        invalidate();
    }
}

void SidebarView::onPointerUp(const PointerEvent& e) {
    const auto pressed = std::move(m_pressedAction);
    m_pressedAction.clear();
    const bool rowDrag = m_rowDrag;
    const int draggedRow = m_dragRow;
    const std::string insertion = m_insertionId;
    m_pressed = -1;
    m_leftDown = false;
    m_rowDrag = false;
    m_dragRow = -1;
    m_hasInsertion = false;
    m_insertionId.clear();
    if (rowDrag && draggedRow >= 0 && m_onMoveItem) {
        const std::string dragged = m_items[static_cast<size_t>(draggedRow)].id;
        if (insertion != dragged) m_onMoveItem(dragged, insertion);
        invalidate();
        return;
    }
    invalidate();
    const int row = rowAt(e.position);
    if (!pressed.empty() && row >= 0 && actionRect(row).contains(e.position)) {
        const auto& item = m_items[static_cast<size_t>(row)];
        if (item.id == pressed && !item.busy && item.actionIcon != Icon::None && m_onAction) m_onAction(pressed);
    }
}

void SidebarView::onPointerLeave() {
    m_hovered = -1;
    m_actionHovered = false;
    setTooltip({});
    invalidate();
}

bool SidebarView::onScroll(const ScrollEvent& e) {
    clampScroll();
    if (!m_physics.handle(e, now())) return false;
    m_scroll = m_physics.offset().y;
    if (m_physics.isAnimating()) requestAnimationFrame();
    if (auto* h = host(); h && m_physics.deadline() >= 0) h->scheduleFrame(m_physics.deadline());
    invalidate();
    return true;
}

void SidebarView::moveSelection(int delta) {
    int cur = -1;
    for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
        if (!m_items[static_cast<size_t>(i)].isHeader && m_items[static_cast<size_t>(i)].id == m_selection) cur = i;
    }
    for (int i = cur + delta; i >= 0 && i < static_cast<int>(m_items.size()); i += delta) {
        if (!m_items[static_cast<size_t>(i)].isHeader && m_items[static_cast<size_t>(i)].enabled &&
            !m_items[static_cast<size_t>(i)].busy) {
            setSelection(m_items[static_cast<size_t>(i)].id, true);
            // Keep the selection visible.
            Rect r = rowRect(i);
            if (r.y < listTop()) m_scroll -= listTop() - r.y;
            if (r.bottom() > frame().bottom()) m_scroll += r.bottom() - frame().bottom();
            m_physics.setOffset({0, m_scroll});
            clampScroll();
            return;
        }
    }
}

bool SidebarView::onKeyDown(const KeyEvent& e) {
    if (e.key == Key::Up) {
        moveSelection(-1);
        return true;
    }
    if (e.key == Key::Down) {
        moveSelection(1);
        return true;
    }
    return false;
}

}  // namespace uikit
