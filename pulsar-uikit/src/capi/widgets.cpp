// C API: widgets.
#include <cmath>
#include <cstring>
#include <memory>

#include "internal.hpp"
#include "uikit/app_icons.hpp"

using namespace uikit;
using namespace uikit::capi;

namespace {

/// A built-in Ionicons glyph as a widget.
class IconView : public Widget {
public:
    IconView(uikit::Icon icon, float size) : m_icon(icon), m_size(size) {}
    void setIcon(uikit::Icon icon) {
        m_icon = icon;
        invalidate();
    }
    void setStyle(IconStyle style) {
        m_style = style;
        invalidate();
    }
    Size measureContent(Size) override { return {m_size, m_size}; }
    void draw(Painter& p) override {
        const Color c = foreground().value_or(theme().colors.label);
        p.drawIcon(m_icon, contentRect(), c, m_style);
    }

private:
    uikit::Icon m_icon;
    float m_size;
    IconStyle m_style = IconStyle::Outline;
};

std::unordered_map<const Widget*, std::unique_ptr<Hub>>& hubs() {
    static std::unordered_map<const Widget*, std::unique_ptr<Hub>> m;
    return m;
}

/// What a bindable widget holds, and how to write it.
std::optional<UikitStateKind> bindKind(Widget& w) {
    if (dynamic_cast<LabelView*>(&w) || dynamic_cast<ButtonView*>(&w) || dynamic_cast<TextFieldView*>(&w)) return UIKIT_STATE_STRING;
    if (dynamic_cast<BooleanControlView*>(&w)) return UIKIT_STATE_BOOL;
    if (dynamic_cast<SliderView*>(&w) || dynamic_cast<ProgressBarView*>(&w)) return UIKIT_STATE_DOUBLE;
    if (dynamic_cast<SegmentedControlView*>(&w) || dynamic_cast<PickerView*>(&w)) return UIKIT_STATE_INT;
    return std::nullopt;
}

void applyValue(Widget& w, const Value& v) {
    if (auto* l = dynamic_cast<LabelView*>(&w)) l->setText(std::get<std::string>(v));
    else if (auto* b = dynamic_cast<ButtonView*>(&w)) b->setTitle(std::get<std::string>(v));
    else if (auto* t = dynamic_cast<TextFieldView*>(&w)) t->setText(std::get<std::string>(v));
    else if (auto* bc = dynamic_cast<BooleanControlView*>(&w)) bc->setOn(std::get<bool>(v));
    else if (auto* s = dynamic_cast<SliderView*>(&w)) s->setValue(static_cast<float>(std::get<double>(v)));
    else if (auto* p = dynamic_cast<ProgressBarView*>(&w)) p->setValue(static_cast<float>(std::get<double>(v)));
    else if (auto* sg = dynamic_cast<SegmentedControlView*>(&w)) sg->setSelected(std::get<std::int32_t>(v));
    else if (auto* pk = dynamic_cast<PickerView*>(&w)) pk->setSelected(std::get<std::int32_t>(v));
}

void fire(Hub* hub, const Value& v) {
    for (auto& st : hub->bound) st->set(v, hub);
    if (hub->user) hub->user(v);
}

/// Installs the dispatcher of a value control into the node's single change slot.
void installDispatcher(Widget& w, Hub* hub) {
    if (auto* b = dynamic_cast<BooleanControlView*>(&w)) b->setOnChange([hub](bool v) { fire(hub, Value(v)); });
    else if (auto* s = dynamic_cast<SliderView*>(&w)) s->setOnChange([hub](float v) { fire(hub, Value(static_cast<double>(v))); });
    else if (auto* t = dynamic_cast<TextFieldView*>(&w)) t->setOnChange([hub](const std::string& v) { fire(hub, Value(v)); });
    else if (auto* sg = dynamic_cast<SegmentedControlView*>(&w)) sg->setOnChange([hub](int v) { fire(hub, Value(static_cast<std::int32_t>(v))); });
    else if (auto* pk = dynamic_cast<PickerView*>(&w)) pk->setOnChange([hub](int v) { fire(hub, Value(static_cast<std::int32_t>(v))); });
}

/// Stores a user callback for a value control.
template <class W, class Fn, class Conv>
UikitStatus onChange(UikitWidget* handle, Fn fn, void* ud, UikitDestroyFn destroy, Conv conv) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWidget<W>(handle, [&](W& w) {
        Hub& hub = hubFor(w);
        if (!cb) {
            hub.user = nullptr;
            return;
        }
        hub.user = [cb, conv](const Value& v) { conv(*cb, v); };
    });
}

template <class F>
UikitWidget* create(F&& f) {
    return guardedPtr<UikitWidget>([&]() -> UikitWidget* {
        if (checkUi()) return nullptr;
        std::shared_ptr<Widget> node = f();
        if (!node) return nullptr;
        return wrap(std::move(node));
    });
}

std::vector<std::string> strings(const char* const* items, size_t n) {
    std::vector<std::string> v;
    for (size_t i = 0; i < n; ++i) v.push_back(str(items[i]));
    return v;
}

std::vector<SidebarItem> sidebarItems(const UikitSidebarItem* items, size_t n) {
    std::vector<SidebarItem> out;
    for (size_t i = 0; i < n; ++i) {
        const UikitSidebarItem& it = items[i];
        if (it.is_header) {
            out.push_back(SidebarItem::header(str(it.title)));
        } else {
            SidebarItem s(str(it.id), static_cast<Icon>(it.icon), str(it.title));
            if (it.tile) s.withTile(fromRgba(it.tile));
            out.push_back(std::move(s));
        }
    }
    return out;
}

int addMenuItem(UikitMenu* menu, MenuItem item) {
    menu->items.push_back(std::move(item));
    return static_cast<int>(menu->items.size()) - 1;
}
template <class F>
UikitStatus withMenuItem(UikitMenu* menu, int index, F&& f) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        UIKIT_CAPI_NOT_NULL(menu, "menu");
        if (index < 0 || index >= static_cast<int>(menu->items.size())) return fail(UIKIT_ERR_INVALID_ARGUMENT, "menu item index out of range");
        f(menu->items[static_cast<size_t>(index)]);
        return UIKIT_OK;
    });
}
}  // namespace

namespace uikit::capi {
Hub& hubFor(Widget& widget) {
    auto& m = hubs();
    auto it = m.find(&widget);
    if (it == m.end()) {
        it = m.emplace(&widget, std::make_unique<Hub>()).first;
        installDispatcher(widget, it->second.get());
    }
    return *it->second;
}
void dropHub(const Widget* widget) { hubs().erase(widget); }
}  // namespace uikit::capi

extern "C" {

// --- handles ----------------------------------------------------------------------------------------------------
void uikit_widget_release(UikitWidget* widget) {
    if (!widget) return;
    if (widget->node && !uikit_is_ui_thread()) {
        // Dropping a node off the UI thread would race with the UI: leak the handle and say so.
        fail(UIKIT_ERR_WRONG_THREAD, "uikit_widget_release must be called on the UI thread");
        return;
    }
    delete widget;
}
UikitWidget* uikit_widget_retain(UikitWidget* widget) {
    return guardedPtr<UikitWidget>([&]() -> UikitWidget* {
        if (checkUi()) return nullptr;
        if (!widget || !widget->node) {
            fail(UIKIT_ERR_INVALID_ARGUMENT, "widget handle is NULL or no longer valid");
            return nullptr;
        }
        return wrap(widget->node);
    });
}
bool uikit_widget_same(UikitWidget* a, UikitWidget* b) { return a && b && a->node && a->node == b->node; }

UikitWidgetKind uikit_widget_kind(UikitWidget* h) {
    if (!h || !h->node) return UIKIT_KIND_UNKNOWN;
    Widget* w = h->node.get();
    if (dynamic_cast<ToolbarView*>(w)) return UIKIT_KIND_TOOLBAR;
    if (dynamic_cast<StackView*>(w)) return UIKIT_KIND_STACK;
    if (dynamic_cast<ZStackView*>(w)) return UIKIT_KIND_ZSTACK;
    if (dynamic_cast<SpacerView*>(w)) return UIKIT_KIND_SPACER;
    if (dynamic_cast<DividerView*>(w)) return UIKIT_KIND_DIVIDER;
    if (dynamic_cast<LabelView*>(w)) return UIKIT_KIND_LABEL;
    if (dynamic_cast<ButtonView*>(w)) return UIKIT_KIND_BUTTON;
    if (dynamic_cast<ToggleView*>(w)) return UIKIT_KIND_TOGGLE;
    if (dynamic_cast<CheckboxView*>(w)) return UIKIT_KIND_CHECKBOX;
    if (dynamic_cast<SliderView*>(w)) return UIKIT_KIND_SLIDER;
    if (dynamic_cast<TextFieldView*>(w)) return UIKIT_KIND_TEXT_FIELD;
    if (dynamic_cast<SegmentedControlView*>(w)) return UIKIT_KIND_SEGMENTED;
    if (dynamic_cast<PickerView*>(w)) return UIKIT_KIND_PICKER;
    if (dynamic_cast<ProgressBarView*>(w)) return UIKIT_KIND_PROGRESS;
    if (dynamic_cast<ImageView*>(w)) return UIKIT_KIND_IMAGE;
    if (dynamic_cast<IconView*>(w)) return UIKIT_KIND_ICON;
    if (dynamic_cast<ScrollViewView*>(w)) return UIKIT_KIND_SCROLL_VIEW;
    if (dynamic_cast<MenuButtonView*>(w)) return UIKIT_KIND_MENU_BUTTON;
    if (dynamic_cast<PopoverView*>(w)) return UIKIT_KIND_POPOVER;
    if (dynamic_cast<SplitViewView*>(w)) return UIKIT_KIND_SPLIT_VIEW;
    if (dynamic_cast<SidebarView*>(w)) return UIKIT_KIND_SIDEBAR;
    return UIKIT_KIND_UNKNOWN;
}

// --- common modifiers ---------------------------------------------------------------------------------------------
UikitStatus uikit_widget_set_padding(UikitWidget* w, float t, float r, float b, float l) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setPadding(Insets(t, l, b, r)); });
}
UikitStatus uikit_widget_set_size(UikitWidget* w, float width, float height) {
    return withWidget<Widget>(w, [&](Widget& n) {
        n.setFixedWidth(width >= 0 ? std::optional<float>(width) : std::nullopt);
        n.setFixedHeight(height >= 0 ? std::optional<float>(height) : std::nullopt);
    });
}
UikitStatus uikit_widget_set_min_size(UikitWidget* w, float width, float height) {
    return withWidget<Widget>(w, [&](Widget& n) {
        n.setMinSize(width >= 0 ? std::optional<float>(width) : std::nullopt, height >= 0 ? std::optional<float>(height) : std::nullopt);
    });
}
UikitStatus uikit_widget_set_max_size(UikitWidget* w, float width, float height) {
    return withWidget<Widget>(w, [&](Widget& n) {
        n.setMaxSize(width >= 0 ? std::optional<float>(width) : std::nullopt, height >= 0 ? std::optional<float>(height) : std::nullopt);
    });
}
UikitStatus uikit_widget_fill(UikitWidget* w, int axes) {
    return withWidget<Widget>(w, [&](Widget& n) {
        n.setMaxSize((axes & UIKIT_AXIS_HORIZONTAL) ? std::optional<float>(kInfinity) : std::nullopt,
                     (axes & UIKIT_AXIS_VERTICAL) ? std::optional<float>(kInfinity) : std::nullopt);
    });
}
UikitStatus uikit_widget_set_flex(UikitWidget* w, float flex) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setFlex(flex); });
}
UikitStatus uikit_widget_set_enabled(UikitWidget* w, bool enabled) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setDisabled(!enabled); });
}
UikitStatus uikit_widget_set_hidden(UikitWidget* w, bool hidden) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setHidden(hidden); });
}
UikitStatus uikit_widget_set_opacity(UikitWidget* w, float opacity) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setOpacity(opacity); });
}
UikitStatus uikit_widget_set_tooltip(UikitWidget* w, const char* text) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setTooltip(str(text)); });
}
UikitStatus uikit_widget_set_foreground(UikitWidget* w, UikitColor c) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setForeground(fromRgba(c)); });
}
UikitStatus uikit_widget_set_background(UikitWidget* w, UikitColor c) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setBackground(fromRgba(c)); });
}
UikitStatus uikit_widget_set_corner_radius(UikitWidget* w, float radius) {
    return withWidget<Widget>(w, [&](Widget& n) { n.setCornerRadius(CornerRadii(radius)); });
}
UikitStatus uikit_widget_set_jelly(UikitWidget* w, UikitTriState jelly) {
    return withWidget<Widget>(w, [&](Widget& n) {
        n.setJelly(jelly == UIKIT_DEFAULT ? std::nullopt : std::optional<bool>(jelly == UIKIT_ON));
    });
}
UikitStatus uikit_widget_set_jelly_intensity(UikitWidget* w, float intensity) {
    return withWidget<Widget>(w, [&](Widget& n) {
        n.setJellyIntensity(intensity < 0 ? std::nullopt : std::optional<float>(intensity));
    });
}

UikitStatus uikit_widget_send_key(UikitWidget* w, UikitKey key, int modifiers) {
    return withWidget<Widget>(w, [&](Widget& n) {
        KeyEvent e;
        e.key = static_cast<Key>(key);
        e.modifiers = static_cast<Modifiers>(modifiers & 0xf);
        n.onKeyDown(e);
    });
}
UikitStatus uikit_widget_send_text(UikitWidget* w, const char* utf8) {
    return withWidget<Widget>(w, [&](Widget& n) { n.onTextInput(TextInputEvent{str(utf8)}); });
}

// --- state binding ------------------------------------------------------------------------------------------------
UikitStatus uikit_widget_bind(UikitWidget* handle, UikitState* state) {
    UIKIT_CAPI_NOT_NULL(state, "state");
    return withWidget<Widget>(handle, [&](Widget& w) -> UikitStatus {
        auto kind = bindKind(w);
        if (!kind) return fail(UIKIT_ERR_TYPE_MISMATCH, "this kind of widget has no bindable value");
        if (*kind != state->state->kind()) return fail(UIKIT_ERR_TYPE_MISMATCH, "the state holds a different kind of value than the widget");
        Hub& hub = hubFor(w);  // keeps the state alive as long as the widget
        hub.bound.push_back(state->state);
        applyValue(w, state->state->value);
        Widget* raw = &w;
        std::weak_ptr<Widget> weak = handle->node;
        state->state->observe(&hub, [weak, raw](const Value& v) {
            auto n = weak.lock();
            if (!n || n.get() != raw) return false;
            applyValue(*n, v);
            return true;
        });
        return UIKIT_OK;
    });
}
UikitStatus uikit_widget_bind_enabled(UikitWidget* handle, UikitState* state) {
    UIKIT_CAPI_NOT_NULL(state, "state");
    return withWidget<Widget>(handle, [&](Widget& w) -> UikitStatus {
        if (state->state->kind() != UIKIT_STATE_BOOL) return fail(UIKIT_ERR_TYPE_MISMATCH, "enabled needs a bool state");
        hubFor(w).keepAlive.push_back(state->state);  // the widget keeps the state alive
        w.setDisabled(!std::get<bool>(state->state->value));
        std::weak_ptr<Widget> weak = handle->node;
        state->state->observe(nullptr, [weak](const Value& v) {
            auto n = weak.lock();
            if (!n) return false;
            n->setDisabled(!std::get<bool>(v));
            return true;
        });
        return UIKIT_OK;
    });
}
UikitStatus uikit_widget_bind_visible(UikitWidget* handle, UikitState* state) {
    UIKIT_CAPI_NOT_NULL(state, "state");
    return withWidget<Widget>(handle, [&](Widget& w) -> UikitStatus {
        if (state->state->kind() != UIKIT_STATE_BOOL) return fail(UIKIT_ERR_TYPE_MISMATCH, "visible needs a bool state");
        hubFor(w).keepAlive.push_back(state->state);
        w.setHidden(!std::get<bool>(state->state->value));
        std::weak_ptr<Widget> weak = handle->node;
        state->state->observe(nullptr, [weak](const Value& v) {
            auto n = weak.lock();
            if (!n) return false;
            n->setHidden(!std::get<bool>(v));
            return true;
        });
        return UIKIT_OK;
    });
}

// --- layout -------------------------------------------------------------------------------------------------------
UikitWidget* uikit_vstack_new(float spacing) {
    return create([&]() -> std::shared_ptr<Widget> {
        auto n = newNode<StackView>(Axis::Vertical);
        n->setSpacing(spacing);
        return n;
    });
}
UikitWidget* uikit_hstack_new(float spacing) {
    return create([&]() -> std::shared_ptr<Widget> {
        auto n = newNode<StackView>(Axis::Horizontal);
        n->setSpacing(spacing);
        n->setAlignment(Alignment::Leading);  // children vertically centred, like the C++ HStack
        return n;
    });
}
UikitWidget* uikit_zstack_new(void) { return create([] { return std::static_pointer_cast<Widget>(newNode<ZStackView>()); }); }
UikitWidget* uikit_spacer_new(float min_length) {
    return create([&] { return std::static_pointer_cast<Widget>(newNode<SpacerView>(min_length)); });
}
UikitWidget* uikit_divider_new(void) { return create([] { return std::static_pointer_cast<Widget>(newNode<DividerView>()); }); }
UikitStatus uikit_stack_set_spacing(UikitWidget* w, float spacing) {
    return withWidget<StackView>(w, [&](StackView& n) { n.setSpacing(spacing); });
}
UikitStatus uikit_stack_set_alignment(UikitWidget* w, int h, int v) {
    if (h < 0 || h > 2 || v < 0 || v > 2) return fail(UIKIT_ERR_INVALID_ARGUMENT, "alignment must be 0..2");
    return withWidget<StackView>(w, [&](StackView& n) { n.setAlignment({static_cast<HAlign>(h), static_cast<VAlign>(v)}); });
}

UikitStatus uikit_container_add(UikitWidget* container, UikitWidget* child) {
    UIKIT_CAPI_NOT_NULL(child, "child");
    return withWidget<Widget>(container, [&](Widget& c) -> UikitStatus {
        if (!child->node) return fail(UIKIT_ERR_CLOSED, "child handle is no longer valid");
        if (!dynamic_cast<StackView*>(&c) && !dynamic_cast<ZStackView*>(&c))
            return fail(UIKIT_ERR_TYPE_MISMATCH, "the widget is not a container (stack, zstack, form, toolbar)");
        if (child->node.get() == &c || child->node->isAncestorOf(&c)) return fail(UIKIT_ERR_INVALID_ARGUMENT, "cannot add a widget inside itself");
        if (child->node->parent()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "the widget already has a parent");
        c.addChild(child->node);
        return UIKIT_OK;
    });
}
UikitStatus uikit_container_remove(UikitWidget* container, UikitWidget* child) {
    UIKIT_CAPI_NOT_NULL(child, "child");
    return withWidget<Widget>(container, [&](Widget& c) -> UikitStatus {
        if (!child->node || child->node->parent() != &c) return fail(UIKIT_ERR_NOT_FOUND, "the widget is not a child of this container");
        c.removeChild(child->node.get());
        return UIKIT_OK;
    });
}
UikitStatus uikit_container_clear(UikitWidget* container) {
    return withWidget<Widget>(container, [&](Widget& c) { c.clearChildren(); });
}

UikitWidget* uikit_scroll_view_new(UikitWidget* content) {
    if (!content || !content->node) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "content is NULL");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<ScrollViewView>(content->node)); });
}
UikitStatus uikit_scroll_view_set_axes(UikitWidget* w, UikitScrollAxes axes) {
    return withWidget<ScrollViewView>(w, [&](ScrollViewView& n) { n.setAxes(static_cast<ScrollAxes>(axes)); });
}

// --- label --------------------------------------------------------------------------------------------------------
UikitWidget* uikit_label_new(const char* text) {
    return create([&] { return std::static_pointer_cast<Widget>(newNode<LabelView>(str(text))); });
}
UikitStatus uikit_label_set_text(UikitWidget* w, const char* text) {
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setText(str(text)); });
}
UikitStatus uikit_label_get_text(UikitWidget* w, const char** out) {
    UIKIT_CAPI_NOT_NULL(out, "out_text");
    return withWidget<LabelView>(w, [&](LabelView& n) { *out = transient(n.text()); });
}
UikitStatus uikit_label_set_style(UikitWidget* w, UikitTextStyle s) {
    if (s < UIKIT_TEXT_LARGE_TITLE || s > UIKIT_TEXT_CAPTION) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad text style");
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setTextStyle(static_cast<TextStyle>(s)); });
}
UikitStatus uikit_label_set_weight(UikitWidget* w, UikitFontWeight weight) {
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setWeight(static_cast<FontWeight>(weight)); });
}
UikitStatus uikit_label_set_color_role(UikitWidget* w, UikitLabelColor c) {
    if (c < UIKIT_LABEL_PRIMARY || c > UIKIT_LABEL_ON_ACCENT) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad label colour role");
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setColorRole(static_cast<LabelColor>(c)); });
}
UikitStatus uikit_label_set_align(UikitWidget* w, UikitTextAlign a) {
    if (a < UIKIT_ALIGN_LEADING || a > UIKIT_ALIGN_TRAILING) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad alignment");
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setTextAlign(static_cast<TextAlign>(a)); });
}
UikitStatus uikit_label_set_line_limit(UikitWidget* w, int lines) {
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setLineLimit(lines); });
}
UikitStatus uikit_label_set_verbatim(UikitWidget* w, bool verbatim) {
    return withWidget<LabelView>(w, [&](LabelView& n) { n.setTextTranslationEnabled(!verbatim); });
}

// --- button -------------------------------------------------------------------------------------------------------
UikitWidget* uikit_button_new(const char* title) {
    return create([&] { return std::static_pointer_cast<Widget>(newNode<ButtonView>(str(title))); });
}
UikitStatus uikit_button_set_title(UikitWidget* w, const char* title) {
    return withWidget<ButtonView>(w, [&](ButtonView& n) { n.setTitle(str(title)); });
}
UikitStatus uikit_button_get_title(UikitWidget* w, const char** out) {
    UIKIT_CAPI_NOT_NULL(out, "out_title");
    return withWidget<ButtonView>(w, [&](ButtonView& n) { *out = transient(n.title()); });
}
UikitStatus uikit_button_set_icon(UikitWidget* w, UikitIcon icon) {
    if (icon >= uikit_icon_count()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "unknown icon");
    return withWidget<ButtonView>(w, [&](ButtonView& n) { n.setIcon(static_cast<Icon>(icon)); });
}
UikitStatus uikit_button_set_style(UikitWidget* w, UikitButtonStyle s) {
    if (s < UIKIT_BUTTON_DEFAULT || s > UIKIT_BUTTON_GLASS) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad button style");
    return withWidget<ButtonView>(w, [&](ButtonView& n) { n.setStyle(static_cast<ButtonStyle>(s)); });
}
UikitStatus uikit_button_set_control_size(UikitWidget* w, UikitControlSize s) {
    if (s < UIKIT_CONTROL_SMALL || s > UIKIT_CONTROL_LARGE) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad control size");
    return withWidget<ButtonView>(w, [&](ButtonView& n) { n.setControlSize(static_cast<ControlSize>(s)); });
}
UikitStatus uikit_button_on_click(UikitWidget* w, UikitVoidFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWidget<ButtonView>(w, [&](ButtonView& n) {
        if (cb) n.setOnClick([cb] { cb->fn(cb->userData); });
        else n.setOnClick({});
    });
}
UikitStatus uikit_button_click(UikitWidget* w) {
    return withWidget<ButtonView>(w, [&](ButtonView& n) { n.click(); });
}

// --- toggle / checkbox --------------------------------------------------------------------------------------------
UikitWidget* uikit_toggle_new(const char* label, bool on) {
    return create([&] { return std::static_pointer_cast<Widget>(newNode<ToggleView>(str(label), on)); });
}
UikitStatus uikit_toggle_set_on(UikitWidget* w, bool on) {
    return withWidget<ToggleView>(w, [&](ToggleView& n) { n.setOn(on); });
}
UikitStatus uikit_toggle_get_on(UikitWidget* w, bool* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_on");
    return withWidget<ToggleView>(w, [&](ToggleView& n) { *out = n.isOn(); });
}
UikitStatus uikit_toggle_on_change(UikitWidget* w, UikitBoolFn fn, void* ud, UikitDestroyFn destroy) {
    return onChange<ToggleView>(w, fn, ud, destroy, [](Callback<UikitBoolFn>& cb, const Value& v) { cb.fn(std::get<bool>(v), cb.userData); });
}
UikitWidget* uikit_checkbox_new(const char* label, bool checked) {
    return create([&] { return std::static_pointer_cast<Widget>(newNode<CheckboxView>(str(label), checked)); });
}
UikitStatus uikit_checkbox_set_on(UikitWidget* w, bool on) {
    return withWidget<CheckboxView>(w, [&](CheckboxView& n) { n.setOn(on); });
}
UikitStatus uikit_checkbox_get_on(UikitWidget* w, bool* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_on");
    return withWidget<CheckboxView>(w, [&](CheckboxView& n) { *out = n.isOn(); });
}
UikitStatus uikit_checkbox_on_change(UikitWidget* w, UikitBoolFn fn, void* ud, UikitDestroyFn destroy) {
    return onChange<CheckboxView>(w, fn, ud, destroy, [](Callback<UikitBoolFn>& cb, const Value& v) { cb.fn(std::get<bool>(v), cb.userData); });
}

// --- slider -------------------------------------------------------------------------------------------------------
UikitWidget* uikit_slider_new(double value, double min, double max) {
    return create([&] {
        return std::static_pointer_cast<Widget>(
            newNode<SliderView>(static_cast<float>(value), static_cast<float>(min), static_cast<float>(max)));
    });
}
UikitStatus uikit_slider_set_value(UikitWidget* w, double v) {
    return withWidget<SliderView>(w, [&](SliderView& n) { n.setValue(static_cast<float>(v)); });
}
UikitStatus uikit_slider_get_value(UikitWidget* w, double* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_value");
    return withWidget<SliderView>(w, [&](SliderView& n) { *out = n.value(); });
}
UikitStatus uikit_slider_set_range(UikitWidget* w, double min, double max) {
    return withWidget<SliderView>(w, [&](SliderView& n) { n.setRange(static_cast<float>(min), static_cast<float>(max)); });
}
UikitStatus uikit_slider_set_step(UikitWidget* w, double step) {
    return withWidget<SliderView>(w, [&](SliderView& n) { n.setStep(static_cast<float>(step)); });
}
UikitStatus uikit_slider_on_change(UikitWidget* w, UikitDoubleFn fn, void* ud, UikitDestroyFn destroy) {
    return onChange<SliderView>(w, fn, ud, destroy, [](Callback<UikitDoubleFn>& cb, const Value& v) { cb.fn(std::get<double>(v), cb.userData); });
}

// --- text field ---------------------------------------------------------------------------------------------------
UikitWidget* uikit_text_field_new(const char* placeholder) {
    return create([&] { return std::static_pointer_cast<Widget>(newNode<TextFieldView>(str(placeholder))); });
}
UikitStatus uikit_text_field_set_text(UikitWidget* w, const char* text) {
    return withWidget<TextFieldView>(w, [&](TextFieldView& n) { n.setText(str(text)); });
}
UikitStatus uikit_text_field_get_text(UikitWidget* w, const char** out) {
    UIKIT_CAPI_NOT_NULL(out, "out_text");
    return withWidget<TextFieldView>(w, [&](TextFieldView& n) { *out = transient(n.text()); });
}
UikitStatus uikit_text_field_set_placeholder(UikitWidget* w, const char* p) {
    return withWidget<TextFieldView>(w, [&](TextFieldView& n) { n.setPlaceholder(str(p)); });
}
UikitStatus uikit_text_field_set_style(UikitWidget* w, UikitTextFieldStyle s) {
    if (s < UIKIT_TEXT_FIELD_ROUNDED || s > UIKIT_TEXT_FIELD_PLAIN) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad text field style");
    return withWidget<TextFieldView>(w, [&](TextFieldView& n) { n.setStyle(static_cast<TextFieldStyle>(s)); });
}
UikitStatus uikit_text_field_set_secure(UikitWidget* w, bool secure) {
    return withWidget<TextFieldView>(w, [&](TextFieldView& n) { n.setSecure(secure); });
}
UikitStatus uikit_text_field_on_change(UikitWidget* w, UikitStringFn fn, void* ud, UikitDestroyFn destroy) {
    return onChange<TextFieldView>(w, fn, ud, destroy, [](Callback<UikitStringFn>& cb, const Value& v) {
        cb.fn(std::get<std::string>(v).c_str(), cb.userData);
    });
}
UikitStatus uikit_text_field_on_submit(UikitWidget* w, UikitStringFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWidget<TextFieldView>(w, [&](TextFieldView& n) {
        if (cb) n.setOnSubmit([cb](const std::string& s) { cb->fn(s.c_str(), cb->userData); });
        else n.setOnSubmit({});
    });
}

// --- segmented / picker -------------------------------------------------------------------------------------------
UikitWidget* uikit_segmented_new(const char* const* titles, size_t n, int32_t selected) {
    if (n > 0 && !titles) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "titles is NULL");
        return nullptr;
    }
    return create([&] {
        std::vector<Segment> segs;
        for (size_t i = 0; i < n; ++i) segs.emplace_back(str(titles[i]));
        return std::static_pointer_cast<Widget>(newNode<SegmentedControlView>(std::move(segs), selected));
    });
}
UikitStatus uikit_segmented_set_selected(UikitWidget* w, int32_t i) {
    return withWidget<SegmentedControlView>(w, [&](SegmentedControlView& n) -> UikitStatus {
        if (i < 0 || i >= static_cast<int>(n.segments().size())) return fail(UIKIT_ERR_INVALID_ARGUMENT, "segment index out of range");
        n.setSelected(i);
        return UIKIT_OK;
    });
}
UikitStatus uikit_segmented_get_selected(UikitWidget* w, int32_t* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_index");
    return withWidget<SegmentedControlView>(w, [&](SegmentedControlView& n) { *out = n.selected(); });
}
UikitStatus uikit_segmented_on_change(UikitWidget* w, UikitIntFn fn, void* ud, UikitDestroyFn destroy) {
    return onChange<SegmentedControlView>(w, fn, ud, destroy, [](Callback<UikitIntFn>& cb, const Value& v) { cb.fn(std::get<int32_t>(v), cb.userData); });
}

UikitWidget* uikit_picker_new(const char* const* options, size_t n, int32_t selected) {
    if (n > 0 && !options) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "options is NULL");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<PickerView>(strings(options, n), selected)); });
}
UikitStatus uikit_picker_set_selected(UikitWidget* w, int32_t i) {
    return withWidget<PickerView>(w, [&](PickerView& n) -> UikitStatus {
        if (i < 0 || i >= static_cast<int>(n.options().size())) return fail(UIKIT_ERR_INVALID_ARGUMENT, "option index out of range");
        n.setSelected(i);
        return UIKIT_OK;
    });
}
UikitStatus uikit_picker_get_selected(UikitWidget* w, int32_t* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_index");
    return withWidget<PickerView>(w, [&](PickerView& n) { *out = n.selected(); });
}
UikitStatus uikit_picker_set_options(UikitWidget* w, const char* const* options, size_t n) {
    if (n > 0 && !options) return fail(UIKIT_ERR_INVALID_ARGUMENT, "options is NULL");
    return withWidget<PickerView>(w, [&](PickerView& v) { v.setOptions(strings(options, n)); });
}
UikitStatus uikit_picker_on_change(UikitWidget* w, UikitIntFn fn, void* ud, UikitDestroyFn destroy) {
    return onChange<PickerView>(w, fn, ud, destroy, [](Callback<UikitIntFn>& cb, const Value& v) { cb.fn(std::get<int32_t>(v), cb.userData); });
}

// --- progress -----------------------------------------------------------------------------------------------------
UikitWidget* uikit_progress_bar_new(double value) {
    return create([&] {
        return std::static_pointer_cast<Widget>(newNode<ProgressBarView>(std::optional<float>(static_cast<float>(value))));
    });
}
UikitWidget* uikit_progress_indeterminate_new(void) {
    return create([] { return std::static_pointer_cast<Widget>(newNode<ProgressBarView>(std::optional<float>())); });
}
UikitWidget* uikit_progress_spinner_new(void) {
    return create([] {
        auto n = newNode<ProgressBarView>(std::optional<float>());
        n->setStyle(ProgressStyle::Spinner);
        return std::static_pointer_cast<Widget>(n);
    });
}
UikitStatus uikit_progress_set_value(UikitWidget* w, double v) {
    return withWidget<ProgressBarView>(w, [&](ProgressBarView& n) { n.setValue(static_cast<float>(v)); });
}
UikitStatus uikit_progress_set_indeterminate(UikitWidget* w) {
    return withWidget<ProgressBarView>(w, [&](ProgressBarView& n) { n.setValue(std::nullopt); });
}
UikitStatus uikit_progress_get_value(UikitWidget* w, double* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_value");
    return withWidget<ProgressBarView>(w, [&](ProgressBarView& n) {
        auto v = n.value();
        *out = v ? *v : -1.0;
    });
}

// --- images and icons ---------------------------------------------------------------------------------------------
UikitWidget* uikit_image_new_from_file(const char* path) {
    if (!path) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "path is NULL");
        return nullptr;
    }
    return create([&]() -> std::shared_ptr<Widget> {
        auto data = ImageData::load(path);
        if (!data) {
            fail(UIKIT_ERR_FAILED, std::string("cannot decode image: ") + path);
            return nullptr;
        }
        return newNode<ImageView>(std::move(data));
    });
}
UikitWidget* uikit_image_new_themed(const char* icon_name, int size) {
    if (!icon_name || size <= 0) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "icon_name is NULL or size is not positive");
        return nullptr;
    }
    return create([&]() -> std::shared_ptr<Widget> {
        auto data = themedIcon(icon_name, size);
        if (!data) {
            fail(UIKIT_ERR_FAILED, std::string("icon not found in the icon theme: ") + icon_name);
            return nullptr;
        }
        auto n = newNode<ImageView>(std::move(data));
        n->setFixedWidth(static_cast<float>(size));
        n->setFixedHeight(static_cast<float>(size));
        return n;
    });
}
UikitStatus uikit_image_set_content_mode(UikitWidget* w, UikitContentMode mode) {
    if (mode < UIKIT_CONTENT_FIT || mode > UIKIT_CONTENT_STRETCH) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad content mode");
    return withWidget<ImageView>(w, [&](ImageView& n) { n.setContentMode(static_cast<ContentMode>(mode)); });
}
UikitWidget* uikit_icon_new(UikitIcon icon, float size) {
    if (icon >= uikit_icon_count() || !(size > 0)) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "unknown icon or size is not positive");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<IconView>(static_cast<Icon>(icon), size)); });
}
UikitStatus uikit_icon_set_icon(UikitWidget* w, UikitIcon icon) {
    if (icon >= uikit_icon_count()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "unknown icon");
    return withWidget<IconView>(w, [&](IconView& n) { n.setIcon(static_cast<Icon>(icon)); });
}
UikitStatus uikit_icon_set_style(UikitWidget* w, UikitIconStyle style) {
    return withWidget<IconView>(w, [&](IconView& n) { n.setStyle(style == UIKIT_ICON_STYLE_FILLED ? IconStyle::Filled : IconStyle::Outline); });
}

// --- menus and popovers -------------------------------------------------------------------------------------------
UikitMenu* uikit_menu_new(void) {
    return guardedPtr<UikitMenu>([]() -> UikitMenu* {
        if (checkUi()) return nullptr;
        return new UikitMenu();
    });
}
void uikit_menu_release(UikitMenu* menu) { delete menu; }

int uikit_menu_add_item(UikitMenu* menu, const char* title, UikitIcon icon, UikitVoidFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    int r = -1;
    guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        UIKIT_CAPI_NOT_NULL(menu, "menu");
        MenuItem item(str(title), cb ? std::function<void()>([cb] { cb->fn(cb->userData); }) : std::function<void()>());
        if (icon != UIKIT_ICON_NONE) {
            if (icon >= uikit_icon_count()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "unknown icon");
            item.withIcon(static_cast<Icon>(icon));
        }
        r = addMenuItem(menu, std::move(item));
        return UIKIT_OK;
    });
    return r;
}
int uikit_menu_add_separator(UikitMenu* menu) {
    int r = -1;
    guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        UIKIT_CAPI_NOT_NULL(menu, "menu");
        r = addMenuItem(menu, MenuItem::separator());
        return UIKIT_OK;
    });
    return r;
}
int uikit_menu_add_submenu(UikitMenu* menu, const char* title, UikitIcon icon, UikitMenu* submenu) {
    int r = -1;
    guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        UIKIT_CAPI_NOT_NULL(menu, "menu");
        UIKIT_CAPI_NOT_NULL(submenu, "submenu");
        MenuItem item(str(title));
        if (icon != UIKIT_ICON_NONE && icon < uikit_icon_count()) item.withIcon(static_cast<Icon>(icon));
        item.withSubmenu(submenu->items);
        r = addMenuItem(menu, std::move(item));
        return UIKIT_OK;
    });
    return r;
}
UikitStatus uikit_menu_item_set_enabled(UikitMenu* m, int i, bool v) {
    return withMenuItem(m, i, [&](MenuItem& it) { it.enabled = v; });
}
UikitStatus uikit_menu_item_set_checked(UikitMenu* m, int i, bool v) {
    return withMenuItem(m, i, [&](MenuItem& it) { it.checked = v; });
}
UikitStatus uikit_menu_item_set_destructive(UikitMenu* m, int i, bool v) {
    return withMenuItem(m, i, [&](MenuItem& it) { it.destructive = v; });
}
UikitStatus uikit_menu_item_set_shortcut(UikitMenu* m, int i, const char* text) {
    return withMenuItem(m, i, [&](MenuItem& it) { it.shortcut = str(text); });
}
UikitWidget* uikit_menu_button_new(const char* title, UikitMenu* menu) {
    if (!menu) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "menu is NULL");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<MenuButtonView>(str(title), menu->items)); });
}
UikitStatus uikit_menu_button_set_menu(UikitWidget* w, UikitMenu* menu) {
    UIKIT_CAPI_NOT_NULL(menu, "menu");
    return withWidget<MenuButtonView>(w, [&](MenuButtonView& n) { n.setItems(menu->items); });
}
UikitStatus uikit_menu_button_set_icon(UikitWidget* w, UikitIcon icon) {
    if (icon >= uikit_icon_count()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "unknown icon");
    return withWidget<MenuButtonView>(w, [&](MenuButtonView& n) { n.setIcon(static_cast<Icon>(icon)); });
}
UikitStatus uikit_menu_button_set_borderless(UikitWidget* w, bool b) {
    return withWidget<MenuButtonView>(w, [&](MenuButtonView& n) { n.setBorderless(b); });
}

UikitWidget* uikit_popover_new(UikitWidget* content) {
    if (!content || !content->node) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "content is NULL");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<PopoverView>(content->node)); });
}
UikitStatus uikit_popover_show(UikitWidget* w, UikitWidget* anchor, UikitPopupEdge edge) {
    UIKIT_CAPI_NOT_NULL(anchor, "anchor");
    if (edge < UIKIT_EDGE_BELOW || edge > UIKIT_EDGE_LEFT) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad edge");
    return withWidget<PopoverView>(w, [&](PopoverView& n) -> UikitStatus {
        if (!anchor->node) return fail(UIKIT_ERR_CLOSED, "anchor handle is no longer valid");
        if (!anchor->node->host()) return fail(UIKIT_ERR_FAILED, "the anchor is not inside a window yet");
        n.showFrom(*anchor->node, static_cast<PopupEdge>(edge));
        return UIKIT_OK;
    });
}
UikitStatus uikit_popover_dismiss(UikitWidget* w) {
    return withWidget<PopoverView>(w, [&](PopoverView& n) { n.dismiss(); });
}
UikitStatus uikit_popover_is_shown(UikitWidget* w, bool* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_shown");
    return withWidget<PopoverView>(w, [&](PopoverView& n) { *out = n.isShown(); });
}
UikitStatus uikit_popover_on_dismiss(UikitWidget* w, UikitVoidFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWidget<PopoverView>(w, [&](PopoverView& n) {
        if (cb) n.setOnDismiss([cb] { cb->fn(cb->userData); });
        else n.setOnDismiss({});
    });
}

// --- forms, split view, sidebar, toolbar --------------------------------------------------------------------------
UikitWidget* uikit_form_new(void) {
    return create([]() -> std::shared_ptr<Widget> {
        auto n = newNode<StackView>(Axis::Vertical);
        n->setSpacing(22);
        n->setMaxSize(kInfinity, std::nullopt);
        return n;
    });
}
UikitWidget* uikit_form_section_new(const char* title, const char* footer) {
    return create([&]() -> std::shared_ptr<Widget> {
        auto n = newNode<StackView>(Axis::Vertical);
        n->setSpacing(8);
        const std::string t = str(title), f = str(footer);
        if (!t.empty()) n->addChild(Label(t).font(TextStyle::Headline).padding(Insets(0, 4)).node());
        n->addChild(std::make_shared<FormCardView>());
        if (!f.empty()) n->addChild(Label(f).font(TextStyle::Subheadline).secondary().padding(Insets(0, 4)).node());
        return n;
    });
}
UikitStatus uikit_form_section_add_row(UikitWidget* section, UikitWidget* row) {
    UIKIT_CAPI_NOT_NULL(row, "row");
    return withWidget<StackView>(section, [&](StackView& s) -> UikitStatus {
        if (!row->node) return fail(UIKIT_ERR_CLOSED, "row handle is no longer valid");
        for (const auto& c : s.children()) {
            if (dynamic_cast<FormCardView*>(c.get())) {
                if (row->node->parent()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "the widget already has a parent");
                c->addChild(row->node);
                return UIKIT_OK;
            }
        }
        return fail(UIKIT_ERR_TYPE_MISMATCH, "the widget is not a form section");
    });
}
UikitWidget* uikit_form_row_new(const char* title, UikitWidget* control, const char* subtitle) {
    return create([&]() -> std::shared_ptr<Widget> {
        Element el = control && control->node ? Element(control->node) : Element();
        return FormRow(str(title), el, str(subtitle)).node();
    });
}
UikitWidget* uikit_form_row_new_content(UikitWidget* content) {
    if (!content || !content->node) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "content is NULL");
        return nullptr;
    }
    return create([&]() -> std::shared_ptr<Widget> { return FormRow(Element(content->node)).node(); });
}

UikitWidget* uikit_sidebar_new(const UikitSidebarItem* items, size_t n) {
    if (n > 0 && !items) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "items is NULL");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<SidebarView>(sidebarItems(items, n))); });
}
UikitStatus uikit_sidebar_set_items(UikitWidget* w, const UikitSidebarItem* items, size_t n) {
    if (n > 0 && !items) return fail(UIKIT_ERR_INVALID_ARGUMENT, "items is NULL");
    return withWidget<SidebarView>(w, [&](SidebarView& v) { v.setItems(sidebarItems(items, n)); });
}
UikitStatus uikit_sidebar_select(UikitWidget* w, const char* id) {
    UIKIT_CAPI_NOT_NULL(id, "id");
    return withWidget<SidebarView>(w, [&](SidebarView& v) { v.setSelection(id); });
}
UikitStatus uikit_sidebar_get_selection(UikitWidget* w, const char** out) {
    UIKIT_CAPI_NOT_NULL(out, "out_id");
    return withWidget<SidebarView>(w, [&](SidebarView& v) { *out = transient(v.selection()); });
}
UikitStatus uikit_sidebar_set_selection_style(UikitWidget* w, UikitSidebarSelectionStyle s) {
    return withWidget<SidebarView>(w, [&](SidebarView& v) { v.setSelectionStyle(static_cast<SidebarSelectionStyle>(s)); });
}
UikitStatus uikit_sidebar_on_select(UikitWidget* w, UikitStringFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWidget<SidebarView>(w, [&](SidebarView& v) {
        if (cb) v.setOnSelect([cb](const std::string& id) { cb->fn(id.c_str(), cb->userData); });
        else v.setOnSelect({});
    });
}

UikitWidget* uikit_split_view_new(UikitWidget* sidebar, UikitWidget* detail) {
    if (!sidebar || !sidebar->node || !detail || !detail->node) {
        fail(UIKIT_ERR_INVALID_ARGUMENT, "sidebar or detail is NULL");
        return nullptr;
    }
    return create([&] { return std::static_pointer_cast<Widget>(newNode<SplitViewView>(sidebar->node, detail->node)); });
}
UikitStatus uikit_split_view_set_detail(UikitWidget* w, UikitWidget* detail) {
    UIKIT_CAPI_NOT_NULL(detail, "detail");
    return withWidget<SplitViewView>(w, [&](SplitViewView& v) -> UikitStatus {
        if (!detail->node) return fail(UIKIT_ERR_CLOSED, "detail handle is no longer valid");
        v.setDetail(detail->node);
        return UIKIT_OK;
    });
}
UikitStatus uikit_split_view_set_sidebar_width(UikitWidget* w, float width) {
    return withWidget<SplitViewView>(w, [&](SplitViewView& v) { v.setSidebarWidth(width); });
}
UikitStatus uikit_split_view_set_sidebar_limits(UikitWidget* w, float min, float max) {
    return withWidget<SplitViewView>(w, [&](SplitViewView& v) { v.setSidebarLimits(min, max); });
}
UikitStatus uikit_split_view_set_sidebar_visible(UikitWidget* w, bool visible) {
    return withWidget<SplitViewView>(w, [&](SplitViewView& v) { v.setSidebarVisible(visible); });
}

UikitWidget* uikit_toolbar_new(void) { return create([] { return std::static_pointer_cast<Widget>(newNode<ToolbarView>()); }); }

}  // extern "C"
