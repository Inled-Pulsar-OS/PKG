#include "uikit/ui_translation.hpp"
#include "uikit/widgets/text_field.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/utf8.hpp"
#include "../render/font.hpp"
#include "uikit/icon.hpp"
#include "uikit/app.hpp"
#include "uikit/glass.hpp"
#include "uikit/painter.hpp"

namespace uikit {

namespace {
constexpr char32_t kBullet = 0x2022;
constexpr double kBlinkPeriod = 1.0;
constexpr float kPadH = 7;
constexpr float kSearchIcon = 29;  // macOS 27 search pill: icon inset 10pt, text 29pt from the edge
constexpr float kClearButton = 22;

Font fieldFont() { return theme().font(TextStyle::Body); }
}  // namespace

TextFieldView::TextFieldView(std::string placeholder) : m_placeholder(uiText(placeholder)) {
    setCursor(CursorShape::IBeam);
}

namespace {
void wipeText(std::string& text) {
    volatile char* bytes = text.data();
    for (size_t i = 0; i < text.size(); ++i) bytes[i] = 0;
    text.clear();
}
void eraseText(std::string& text, size_t offset, size_t count, bool secure) {
    if (!secure) {
        text.erase(offset, count);
        return;
    }
    const size_t size = text.size();
    count = std::min(count, size - offset);
    const size_t remaining = size - count;
    std::memmove(text.data() + offset, text.data() + offset + count, size - offset - count);
    // Erase before resize: bytes in the former tail are still within the live string.
    volatile char* bytes = text.data();
    for (size_t i = remaining; i < size; ++i) bytes[i] = 0;
    text.resize(remaining);
}
}

TextFieldView::~TextFieldView() {
    if (m_secure) wipeText(m_text);
    wipeText(m_editing.text);
}

void TextFieldView::clearSensitive() {
    cancelComposition();
    wipeText(m_text);
    m_caret = m_anchor = 0;
    m_scrollX = 0;
    m_cacheDirty = true;
    invalidate();
}

void TextFieldView::setText(std::string text) {
    cancelComposition();
    if (text == m_text) return;
    if (m_secure) wipeText(m_text);
    m_text = std::move(text);
    m_caret = m_anchor = m_text.size();
    m_cacheDirty = true;
    invalidate();
}

void TextFieldView::setPlaceholder(std::string p) {
    m_placeholder = uiText(p);
    invalidate();
}

void TextFieldView::setStyle(TextFieldStyle style) {
    m_style = style;
    invalidateLayout();
}

void TextFieldView::setSecure(bool secure) {
    if (m_secure == secure) return;
    cancelComposition();
    m_secure = secure;
    if (isFocused() && host()) host()->setSecureTextInput(secure);
    m_cacheDirty = true;
    invalidate();
}

void TextFieldView::selectAll() {
    cancelComposition();
    m_anchor = 0;
    m_caret = m_text.size();
    invalidate();
}

void TextFieldView::selectBaseName() {
    cancelComposition();
    if (m_text.empty()) return;
    size_t dot = m_text.rfind('.');
    if (dot != std::string::npos && dot > 0) {
        m_anchor = 0;
        m_caret = dot;
    } else {
        m_anchor = 0;
        m_caret = m_text.size();
    }
    invalidate();
}

namespace {
size_t editingByte(std::string_view text, int codePoints) {
    size_t offset = 0;
    for (int i = 0; i < codePoints && offset < text.size(); ++i) utf8::next(text, offset);
    return offset;
}

std::string displayPiece(std::string_view text, bool secure) {
    if (!secure) return std::string(text);
    std::string out;
    size_t offset = 0;
    while (offset < text.size()) {
        utf8::next(text, offset);
        utf8::append(out, kBullet);
    }
    return out;
}
}  // namespace

std::string TextFieldView::displayText() const {
    if (!isComposing()) return displayPiece(m_text, m_secure);
    const size_t lo = std::min(m_anchor, m_caret), hi = std::max(m_anchor, m_caret);
    return displayPiece(std::string_view(m_text).substr(0, lo), m_secure) + displayPiece(m_editing.text, m_secure) +
           displayPiece(std::string_view(m_text).substr(hi), m_secure);
}

float TextFieldView::compositionCaret() {
    if (!isComposing()) return xForIndex(m_caret);
    const size_t start = editingByte(m_editing.text, m_editing.start);
    const size_t end = start + editingByte(std::string_view(m_editing.text).substr(start), m_editing.length);
    return xForIndex(std::min(m_anchor, m_caret)) +
           render::measureText(displayPiece(std::string_view(m_editing.text).substr(0, end), m_secure), fieldFont());
}

void TextFieldView::updateLayoutCache() {
    if (!m_cacheDirty) return;
    m_cacheDirty = false;
    auto& lib = render::FontLibrary::instance();
    const Font f = fieldFont();
    m_boundaries.assign(1, 0);
    m_positions.assign(1, 0.0f);
    float x = 0;
    size_t i = 0;
    while (i < m_text.size()) {
        char32_t cp = utf8::next(m_text, i);
        x += lib.advance(m_secure ? kBullet : cp, f);
        m_boundaries.push_back(i);
        m_positions.push_back(x);
    }
}

Size TextFieldView::measureContent(Size available) {
    float h = controlHeight();
    if (m_style == TextFieldStyle::Search) h = std::max(h, 29.0f);
    float w = std::isfinite(available.width) ? std::max(available.width, 60.0f) : 180.0f;
    return {w, h};
}

Rect TextFieldView::textRect() const {
    Rect c = contentRect();
    float left = kPadH;
    float right = kPadH;
    if (m_style == TextFieldStyle::Search) {
        left = kSearchIcon;
        right = kClearButton;
    } else if (m_style == TextFieldStyle::Plain) {
        left = right = 2;
    }
    return {c.x + left, c.y, std::max(0.0f, c.width - left - right), c.height};
}

Rect TextFieldView::clearButtonRect() const {
    Rect c = contentRect();
    return {c.right() - kClearButton + 3, c.center().y - 8, 16, 16};
}

void TextFieldView::focusRingShape(Rect& rect, CornerRadii& radii) const {
    rect = frame();
    radii = CornerRadii(m_style == TextFieldStyle::Search ? rect.height * 0.5f : theme().metrics.controlRadius);
}

float TextFieldView::xForIndex(size_t index) {
    updateLayoutCache();
    for (size_t k = 0; k < m_boundaries.size(); ++k) {
        if (m_boundaries[k] >= index) return m_positions[k];
    }
    return m_positions.back();
}

size_t TextFieldView::indexAt(float x) {
    updateLayoutCache();
    float local = x - textRect().x + m_scrollX;
    size_t best = 0;
    float bestDist = 1e9f;
    for (size_t k = 0; k < m_boundaries.size(); ++k) {
        float d = std::abs(m_positions[k] - local);
        if (d < bestDist) {
            bestDist = d;
            best = m_boundaries[k];
        }
    }
    return best;
}

size_t TextFieldView::wordStart(size_t from) const {
    size_t i = from;
    // Skip separators, then the word.
    while (i > 0) {
        size_t p = utf8::prevBoundary(m_text, i);
        size_t k = p;
        if (utf8::isWordChar(utf8::next(m_text, k))) break;
        i = p;
    }
    while (i > 0) {
        size_t p = utf8::prevBoundary(m_text, i);
        size_t k = p;
        if (!utf8::isWordChar(utf8::next(m_text, k))) break;
        i = p;
    }
    return i;
}

size_t TextFieldView::wordEnd(size_t from) const {
    size_t i = from;
    while (i < m_text.size()) {
        size_t k = i;
        if (utf8::isWordChar(utf8::next(m_text, k))) break;
        i = k;
    }
    while (i < m_text.size()) {
        size_t k = i;
        if (!utf8::isWordChar(utf8::next(m_text, k))) break;
        i = k;
    }
    return i;
}

void TextFieldView::resetBlink() {
    m_blinkStart = now();
    invalidate();
}

void TextFieldView::ensureCaretVisible() {
    const float w = textRect().width;
    float x = compositionCaret();
    if (x - m_scrollX > w - 2) m_scrollX = x - w + 2;
    if (x - m_scrollX < 0) m_scrollX = x;
    float total = m_positions.empty() ? 0.0f : m_positions.back();
    if (isComposing()) {
        total -= xForIndex(std::max(m_anchor, m_caret)) - xForIndex(std::min(m_anchor, m_caret));
        total += render::measureText(displayPiece(m_editing.text, m_secure), fieldFont());
    }
    m_scrollX = std::clamp(m_scrollX, 0.0f, std::max(0.0f, total - w + 2));
}

void TextFieldView::changed() {
    cancelComposition();
    m_cacheDirty = true;
    ensureCaretVisible();
    resetBlink();
    if (m_onChange) m_onChange(m_text);
}

void TextFieldView::moveCaret(size_t to, bool extend) {
    cancelComposition();
    m_caret = std::min(to, m_text.size());
    if (!extend) m_anchor = m_caret;
    ensureCaretVisible();
    resetBlink();
}

void TextFieldView::deleteSelection() {
    size_t a = std::min(m_anchor, m_caret);
    size_t b = std::max(m_anchor, m_caret);
    eraseText(m_text, a, b - a, m_secure);
    m_caret = m_anchor = a;
}

void TextFieldView::insert(std::string_view s) {
    std::string clean;
    for (char c : s) {
        if (c != '\n' && c != '\r' && c != '\t') clean += c;
    }
    if (clean.empty() && !hasSelection()) return;
    if (hasSelection()) deleteSelection();
    m_text.insert(m_caret, clean);
    m_caret += clean.size();
    if (m_secure) wipeText(clean);
    m_anchor = m_caret;
    changed();
}

void TextFieldView::deleteBackward(bool word) {
    if (hasSelection()) {
        deleteSelection();
    } else if (m_caret > 0) {
        size_t from = word ? wordStart(m_caret) : utf8::prevBoundary(m_text, m_caret);
        eraseText(m_text, from, m_caret - from, m_secure);
        m_caret = m_anchor = from;
    } else {
        return;
    }
    changed();
}

void TextFieldView::deleteForward(bool word) {
    if (hasSelection()) {
        deleteSelection();
    } else if (m_caret < m_text.size()) {
        size_t to = word ? wordEnd(m_caret) : utf8::nextBoundary(m_text, m_caret);
        eraseText(m_text, m_caret, to - m_caret, m_secure);
    } else {
        return;
    }
    changed();
}

void TextFieldView::draw(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const bool dark = t.isDark();
    const Rect r = frame();
    const bool focused = isFocused() && host() && host()->isKeyWindow();
    const Font f = fieldFont();

    // Bezel.
    if (m_style == TextFieldStyle::Rounded) {
        // Borderless at rest (soft inset fill only), with a subtle hover / focus highlight for editing.
        const float radius = t.metrics.controlRadius;
        const float hover = hoverAmount();
        const bool focus = focused || isFocusVisible();
        // Completely borderless at rest; a subtle highlight appears on hover and a soft card well on focus.
        Color fill = dark ? Color::white(0.10f * hover) : Color::black(0.045f * hover);
        Color border = Color::transparent();
        if (focus) {
            fill = dark ? Color::white(0.10f) : c.controlBackground;
            border = c.accent.withAlpha(0.55f);
        }
        if (fill.a > 0.001f || focus) {
            if (!dark) p.drawShadow(r, radius, Color::black(focus ? 0.05f : 0.03f), 2.0f, {0, 1});
            p.fillRoundedRect(r, radius, fill, border, focus ? 0.9f : 0.5f);
        }
        if (!dark && (fill.a > 0.001f || focus)) {
            p.pushClip({r.x, r.y, r.width, r.height * 0.5f});
            p.strokeRoundedRect(r.inset(0.5f), radius - 0.5f, Color::white(0.45f), 0.6f);
            p.popClip();
        }
    } else if (m_style == TextFieldStyle::Search) {
        const float radius = r.height * 0.5f;
        if (liquidGlassActive()) {
            // Liquid Glass search pill: a clear lens over the sidebar, with blur, refraction and a
            // bright rim so scrolling rows dissolve into it. Keep the tint low, otherwise the white
            // veil hides the backdrop and the pill reads as a flat white capsule.
            const float hover = hoverAmount();
            MaterialStyle g = t.material(Material::Glass);
            g.blurRadius = 14;
            g.saturation = dark ? 1.30f : 1.32f;
            g.tint = dark ? Color::white(0.07f) : Color::white(0.10f);
            g.border = dark ? Color::white(0.14f) : Color::black(0.06f);
            g.bezelWidth = 12;
            g.refraction = 20;
            g.dispersion = 0.12f;
            g.rimStrength = 1.0f;
            g.glow = 0.30f;
            g.adaptive = dark ? 0.20f : 0.28f;
            g.legibleLow = dark ? 0.0f : 0.46f;
            g.legibleHigh = dark ? 0.55f : 1.0f;
            g.shadowOpacity = dark ? 0.28f : 0.10f;
            g.shadowBlur = 10;
            g.shadowOffsetY = 2.0f;
            g.interaction = std::clamp(hover * 0.35f + (focused ? 0.15f : 0.0f), 0.0f, 1.0f);
            p.drawMaterial(r, radius, g);
            // Bright catch-light along the top edge: the glass rim catches the light.
            p.pushClip({r.x, r.y, r.width, r.height * 0.5f});
            p.strokeRoundedRect(r.inset(0.5f), radius - 0.5f, Color::white(dark ? 0.14f : 0.58f), 0.6f);
            p.popClip();
        } else {
            // Without the lens shader: a lighter translucent glass capsule with a rim and top catch-light.
            if (!dark) p.drawShadow(r, radius, Color::black(0.07f), 4.0f, {0, 1.5f});
            Color fill = dark ? Color::white(0.08f + 0.03f * hoverAmount()) : Color::white(0.16f + 0.04f * hoverAmount());
            p.fillRoundedRect(r, radius, fill, dark ? Color::white(0.12f) : Color::black(0.06f), 0.5f);
            p.pushClip({r.x, r.y, r.width, r.height * 0.5f});
            p.strokeRoundedRect(r.inset(0.5f), radius - 0.5f, Color::white(dark ? 0.10f : 0.62f), 0.6f);
            p.popClip();
        }
        p.drawIcon(Icon::Magnifier, {r.x + 10, r.center().y - 6.5f, 13, 13}, c.secondaryLabel);
        if (!m_text.empty()) {
            Rect cb = clearButtonRect();
            p.fillCircle(cb.center(), 7, c.tertiaryLabel.mix(c.secondaryLabel, m_clearPressed ? 1.0f : 0.0f));
            p.drawIcon(Icon::Xmark, cb.inset(4.2f), dark ? Color::black(0.8f) : Color::white(), 1.4f);
        }
    }

    const Rect tr = textRect();
    p.pushClip({tr.x - 1, tr.y, tr.width + 2, tr.height});
    updateLayoutCache();
    const auto m = render::FontLibrary::instance().metrics(f);
    const float baseline = r.center().y + m.capHeight * 0.5f;
    const float x0 = tr.x - m_scrollX;

    const bool composing = isComposing();
    if (m_text.empty() && !composing) {
        if (!m_placeholder.empty())
            p.drawText(m_placeholder, {x0, baseline}, f, m_style == TextFieldStyle::Search ? c.secondaryLabel : c.placeholder);
    } else {
        if (hasSelection() && !composing) {
            float a = xForIndex(std::min(m_anchor, m_caret));
            float b = xForIndex(std::max(m_anchor, m_caret));
            Color sel = focused ? c.textSelection : c.unemphasizedSelection;
            p.fillRect({x0 + a, r.center().y - f.lineHeight * 0.5f, b - a, f.lineHeight}, sel);
        }
        if (composing) {
            const float origin = x0 + xForIndex(std::min(m_anchor, m_caret));
            const size_t start = editingByte(m_editing.text, m_editing.start);
            const size_t end = start + editingByte(std::string_view(m_editing.text).substr(start), m_editing.length);
            const float a = render::measureText(displayPiece(std::string_view(m_editing.text).substr(0, start), m_secure), f);
            const float b = render::measureText(displayPiece(std::string_view(m_editing.text).substr(0, end), m_secure), f);
            if (b > a) p.fillRect({origin + a, r.center().y - f.lineHeight * .5f, b - a, f.lineHeight}, c.textSelection);
            const float width = render::measureText(displayPiece(m_editing.text, m_secure), f);
            p.fillRect({origin, baseline + m.descender, width, 1.0f / p.scale()}, c.accent);
        }
        p.drawText(displayText(), {x0, baseline}, f, isEnabled() ? c.label : c.tertiaryLabel);
    }

    if (focused) {
        const double phase = composing ? 0 : std::fmod(now() - m_blinkStart, kBlinkPeriod);
        const float caretX = compositionCaret();
        if ((composing || !hasSelection()) && phase < kBlinkPeriod * .5) {
            float cx = p.snap(x0 + caretX);
            p.fillRect({cx - .75f, baseline - m.ascender + 1, 1.5f, m.ascender + m.descender - 1}, c.accent);
        }
        if (auto* h = host()) {
            if (!composing && !hasSelection()) {
                const double next = now() + (phase < kBlinkPeriod * .5 ? kBlinkPeriod * .5 - phase : kBlinkPeriod - phase);
                h->scheduleFrame(next);
            }
            h->setSecureTextInput(m_secure);
            h->setTextInput(true, {x0 + caretX, r.y, 2, r.height});
        }
    }
    p.popClip();

    if (focused && isFocusVisible() && m_style != TextFieldStyle::Plain) {
        Rect fr;
        CornerRadii radii;
        focusRingShape(fr, radii);
        p.drawFocusRing(fr, radii, 1.0f);
    }
}

bool TextFieldView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    if (isComposing()) {
        if (host()) host()->setTextInput(false, frame());
        cancelComposition();
        if (host()) host()->setTextInput(true, frame());
    }
    if (m_style == TextFieldStyle::Search && !m_text.empty() && clearButtonRect().outset(3).contains(e.position)) {
        m_clearPressed = true;
        invalidate();
        return true;
    }
    size_t i = indexAt(e.position.x);
    if (e.clickCount >= 3) {
        selectAll();
    } else if (e.clickCount == 2) {
        if (m_selectBaseNameOnly) {
            selectBaseName();
        } else {
            // Select the word under the pointer (or the single separator character).
            auto isWordAt = [&](size_t at) {
                size_t k = at;
                return at < m_text.size() && utf8::isWordChar(utf8::next(m_text, k));
            };
            size_t a = i;
            size_t b = i;
            if (isWordAt(i) || (i > 0 && isWordAt(utf8::prevBoundary(m_text, i)))) {
                while (a > 0 && isWordAt(utf8::prevBoundary(m_text, a))) a = utf8::prevBoundary(m_text, a);
                while (isWordAt(b)) b = utf8::nextBoundary(m_text, b);
            } else {
                b = utf8::nextBoundary(m_text, i);
            }
            m_anchor = a;
            m_caret = b;
        }
    } else {
        moveCaret(i, hasModifier(e.modifiers, Modifiers::Shift));
        m_dragging = true;
    }
    resetBlink();
    return true;
}

void TextFieldView::onPointerMove(const PointerEvent& e) {
    if (!m_dragging) return;
    // Auto-scroll when dragging past the edges.
    moveCaret(indexAt(e.position.x), true);
}

void TextFieldView::onPointerUp(const PointerEvent& e) {
    m_dragging = false;
    if (m_clearPressed) {
        m_clearPressed = false;
        if (clearButtonRect().outset(3).contains(e.position)) {
            if (m_secure) wipeText(m_text); else m_text.clear();
            m_caret = m_anchor = 0;
            m_scrollX = 0;
            changed();
        }
        invalidate();
    }
}

bool TextFieldView::onKeyDown(const KeyEvent& e) {
    if (isComposing()) return true;
    const bool shift = e.shift();
    const bool word = e.primary() || e.alt();
    switch (e.key) {
        case Key::Left:
            if (hasSelection() && !shift)
                moveCaret(std::min(m_anchor, m_caret), false);
            else
                moveCaret(word ? wordStart(m_caret) : utf8::prevBoundary(m_text, m_caret), shift);
            return true;
        case Key::Right:
            if (hasSelection() && !shift)
                moveCaret(std::max(m_anchor, m_caret), false);
            else
                moveCaret(word ? wordEnd(m_caret) : utf8::nextBoundary(m_text, m_caret), shift);
            return true;
        case Key::Home:
        case Key::Up: moveCaret(0, shift); return true;
        case Key::End:
        case Key::Down: moveCaret(m_text.size(), shift); return true;
        case Key::Backspace: deleteBackward(word); return true;
        case Key::Delete: deleteForward(word); return true;
        case Key::Enter:
            if (m_onSubmit) m_onSubmit(m_text);
            return true;
        case Key::Escape:
            if (m_style == TextFieldStyle::Search && !m_text.empty()) {
                if (m_secure) wipeText(m_text); else m_text.clear();
                m_caret = m_anchor = 0;
                changed();
                return true;
            }
            return false;
        default: break;
    }
    if (e.primary()) {
        auto selected = [&] {
            size_t a = std::min(m_anchor, m_caret);
            return m_text.substr(a, std::max(m_anchor, m_caret) - a);
        };
        switch (e.key) {
            case Key::A: selectAll(); return true;
            case Key::C:
                if (hasSelection() && !m_secure && host()) host()->setClipboardText(selected());
                return true;
            case Key::X:
                if (hasSelection() && !m_secure && host()) {
                    host()->setClipboardText(selected());
                    deleteSelection();
                    changed();
                }
                return true;
            case Key::V:
                if (host()) insert(host()->clipboardText());
                return true;
            default: break;
        }
    }
    // Printable keys arrive as TextInput; claim them so they don't trigger shortcuts elsewhere.
    return !e.primary() && e.key != Key::Tab && e.key != Key::Unknown;
}

bool TextFieldView::onTextInput(const TextInputEvent& e) {
    cancelComposition();
    insert(e.text);
    return true;
}

bool TextFieldView::onTextEditing(const TextEditingEvent& e) {
    if (!isEnabled()) return false;
    wipeText(m_editing.text);
    m_editing = e;
    for (char& ch : m_editing.text) {
        if (ch == '\n' || ch == '\r') ch = ' ';
    }
    m_editing.start = std::max(0, e.start);
    m_editing.length = std::max(0, e.length);
    ensureCaretVisible();
    resetBlink();
    return true;
}

void TextFieldView::cancelComposition() {
    if (!isComposing()) return;
    wipeText(m_editing.text);
    m_editing.start = m_editing.length = 0;
    invalidate();
}

void TextFieldView::onFocusChanged(bool focused) {
    if (!focused) cancelComposition();
    ControlView::onFocusChanged(focused);
    if (auto* h = host()) {
        if (focused) h->setSecureTextInput(m_secure);
        h->setTextInput(focused, frame());
        if (!focused) h->setSecureTextInput(false);
    }
    if (focused) {
        resetBlink();
    } else {
        m_anchor = m_caret;
        m_dragging = false;
    }
    invalidate();
}

}  // namespace uikit
