//! Widgets. Every widget is a cheap handle (`!Send`) to a node owned jointly by the handle and the tree it is in.

use std::ffi::c_char;
use std::marker::PhantomData;
use std::ops::Deref;
use std::ptr::NonNull;

use pulsar_uikit_sys as sys;

use crate::error::{check, created, Result};
use crate::ffi::{self, cstring, string_from};
use crate::state::{Bindable, State};
use crate::Icon;

/// An RGBA colour (8 bits per channel).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct Color(pub u32);

impl Color {
    /// Opaque colour from red, green, blue (0-255).
    pub const fn rgb(r: u8, g: u8, b: u8) -> Color {
        Color::rgba(r, g, b, 255)
    }
    /// Colour with alpha (0-255).
    pub const fn rgba(r: u8, g: u8, b: u8, a: u8) -> Color {
        Color(((r as u32) << 24) | ((g as u32) << 16) | ((b as u32) << 8) | a as u32)
    }
    /// Parses `#RGB`, `#RRGGBB` or `#RRGGBBAA` (the `#` is optional).
    pub fn from_hex(text: &str) -> Option<Color> {
        let t = text.trim_start_matches('#');
        let expanded: String;
        let t = if t.len() == 3 {
            expanded = t.chars().flat_map(|c| [c, c]).collect();
            expanded.as_str()
        } else {
            t
        };
        match t.len() {
            6 => u32::from_str_radix(t, 16).ok().map(|v| Color((v << 8) | 0xFF)),
            8 => u32::from_str_radix(t, 16).ok().map(Color),
            _ => None,
        }
    }
    /// `#RRGGBB` (alpha is dropped).
    pub fn to_hex(self) -> String {
        format!("#{:06X}", self.0 >> 8)
    }
}

/// What kind of widget a handle is.
pub type WidgetKind = sys::UikitWidgetKind;

macro_rules! c_enum {
    ($(#[$m:meta])* $name:ident($sys:ident) { $($(#[$vm:meta])* $v:ident = $c:ident),+ $(,)? }) => {
        $(#[$m])*
        #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
        pub enum $name { $($(#[$vm])* $v),+ }
        impl $name {
            pub(crate) fn raw(self) -> sys::$sys {
                match self { $($name::$v => sys::$c),+ }
            }
        }
    };
}


c_enum!(
    /// The macOS type scale.
    TextStyle(UikitTextStyle) {
        LargeTitle = UIKIT_TEXT_LARGE_TITLE, Title1 = UIKIT_TEXT_TITLE1, Title2 = UIKIT_TEXT_TITLE2, Title3 = UIKIT_TEXT_TITLE3,
        Headline = UIKIT_TEXT_HEADLINE, Body = UIKIT_TEXT_BODY, Callout = UIKIT_TEXT_CALLOUT, Subheadline = UIKIT_TEXT_SUBHEADLINE,
        Footnote = UIKIT_TEXT_FOOTNOTE, Caption = UIKIT_TEXT_CAPTION,
    }
);
c_enum!(
    /// Semantic text colours that follow the appearance.
    LabelColor(UikitLabelColor) {
        Primary = UIKIT_LABEL_PRIMARY, Secondary = UIKIT_LABEL_SECONDARY, Tertiary = UIKIT_LABEL_TERTIARY,
        Accent = UIKIT_LABEL_ACCENT, Destructive = UIKIT_LABEL_DESTRUCTIVE, OnAccent = UIKIT_LABEL_ON_ACCENT,
    }
);
c_enum!(TextAlign(UikitTextAlign) { Leading = UIKIT_ALIGN_LEADING, Center = UIKIT_ALIGN_CENTER, Trailing = UIKIT_ALIGN_TRAILING });
c_enum!(FontWeight(UikitFontWeight) {
    Thin = UIKIT_WEIGHT_THIN, Light = UIKIT_WEIGHT_LIGHT, Regular = UIKIT_WEIGHT_REGULAR, Medium = UIKIT_WEIGHT_MEDIUM,
    Semibold = UIKIT_WEIGHT_SEMIBOLD, Bold = UIKIT_WEIGHT_BOLD,
});
c_enum!(ButtonStyle(UikitButtonStyle) {
    Default = UIKIT_BUTTON_DEFAULT, Prominent = UIKIT_BUTTON_PROMINENT, Borderless = UIKIT_BUTTON_BORDERLESS,
    Destructive = UIKIT_BUTTON_DESTRUCTIVE, Glass = UIKIT_BUTTON_GLASS,
});
c_enum!(ControlSize(UikitControlSize) { Small = UIKIT_CONTROL_SMALL, Regular = UIKIT_CONTROL_REGULAR, Large = UIKIT_CONTROL_LARGE });
c_enum!(TextFieldStyle(UikitTextFieldStyle) { Rounded = UIKIT_TEXT_FIELD_ROUNDED, Search = UIKIT_TEXT_FIELD_SEARCH, Plain = UIKIT_TEXT_FIELD_PLAIN });
c_enum!(ContentMode(UikitContentMode) { Fit = UIKIT_CONTENT_FIT, Fill = UIKIT_CONTENT_FILL, Stretch = UIKIT_CONTENT_STRETCH });
c_enum!(ScrollAxes(UikitScrollAxes) { Vertical = UIKIT_SCROLL_VERTICAL, Horizontal = UIKIT_SCROLL_HORIZONTAL, Both = UIKIT_SCROLL_BOTH });
c_enum!(PopupEdge(UikitPopupEdge) { Below = UIKIT_EDGE_BELOW, Above = UIKIT_EDGE_ABOVE, Right = UIKIT_EDGE_RIGHT, Left = UIKIT_EDGE_LEFT });
c_enum!(Key(UikitKey) {
    Enter = UIKIT_KEY_ENTER, Escape = UIKIT_KEY_ESCAPE, Backspace = UIKIT_KEY_BACKSPACE, Tab = UIKIT_KEY_TAB, Space = UIKIT_KEY_SPACE,
    Delete = UIKIT_KEY_DELETE, Left = UIKIT_KEY_LEFT, Right = UIKIT_KEY_RIGHT, Up = UIKIT_KEY_UP, Down = UIKIT_KEY_DOWN,
    Home = UIKIT_KEY_HOME, End = UIKIT_KEY_END, PageUp = UIKIT_KEY_PAGE_UP, PageDown = UIKIT_KEY_PAGE_DOWN,
});

/// Horizontal placement of children inside a vertical stack (and the main axis of a horizontal one).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum HAlign {
    Leading,
    Center,
    Trailing,
}
/// Vertical placement.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VAlign {
    Top,
    Center,
    Bottom,
}

// --- the handle -------------------------------------------------------------------------------------------------------
/// A handle to any widget. Dropping it releases the handle, not the widget: a widget that is inside a window or a
/// container lives on. `!Send` and `!Sync`: widgets belong to the UI thread.
pub struct Widget {
    raw: NonNull<sys::UikitWidget>,
    _ui_thread: PhantomData<*const ()>,
}

impl Widget {
    pub(crate) fn from_raw(ptr: *mut sys::UikitWidget) -> Result<Widget> {
        Ok(Widget { raw: created(ptr)?, _ui_thread: PhantomData })
    }

    pub(crate) fn as_ptr(&self) -> *mut sys::UikitWidget {
        self.raw.as_ptr()
    }

    /// Another handle to the same widget.
    pub fn try_clone(&self) -> Result<Widget> {
        // SAFETY: `raw` is a live handle we own.
        Widget::from_raw(unsafe { sys::uikit_widget_retain(self.as_ptr()) })
    }

    /// True when both handles refer to the same widget.
    pub fn same_widget(&self, other: &Widget) -> bool {
        // SAFETY: both handles are live.
        unsafe { sys::uikit_widget_same(self.as_ptr(), other.as_ptr()) }
    }

    /// The kind of widget.
    pub fn kind(&self) -> WidgetKind {
        // SAFETY: live handle.
        unsafe { sys::uikit_widget_kind(self.as_ptr()) }
    }

    pub fn set_enabled(&self, enabled: bool) -> Result<()> {
        check(unsafe { sys::uikit_widget_set_enabled(self.as_ptr(), enabled) })
    }
    pub fn set_hidden(&self, hidden: bool) -> Result<()> {
        check(unsafe { sys::uikit_widget_set_hidden(self.as_ptr(), hidden) })
    }
    pub fn set_opacity(&self, opacity: f32) -> Result<()> {
        check(unsafe { sys::uikit_widget_set_opacity(self.as_ptr(), opacity) })
    }
    pub fn set_tooltip(&self, text: &str) -> Result<()> {
        let c = cstring(text);
        check(unsafe { sys::uikit_widget_set_tooltip(self.as_ptr(), c.as_ptr()) })
    }
    pub fn set_foreground(&self, color: Color) -> Result<()> {
        check(unsafe { sys::uikit_widget_set_foreground(self.as_ptr(), color.0) })
    }
    pub fn set_background(&self, color: Color) -> Result<()> {
        check(unsafe { sys::uikit_widget_set_background(self.as_ptr(), color.0) })
    }
    /// Per-widget elastic ("jelly") override: `Some(true/false)`, or `None` to inherit.
    pub fn set_jelly(&self, jelly: Option<bool>) -> Result<()> {
        let v = match jelly {
            None => sys::UIKIT_DEFAULT,
            Some(true) => sys::UIKIT_ON,
            Some(false) => sys::UIKIT_OFF,
        };
        check(unsafe { sys::uikit_widget_set_jelly(self.as_ptr(), v) })
    }
    /// Sends a key to the widget's real key handler (tests, accessibility tools).
    pub fn send_key(&self, key: Key) -> Result<()> {
        check(unsafe { sys::uikit_widget_send_key(self.as_ptr(), key.raw(), 0) })
    }
    /// Sends typed text to the widget's real text handler.
    pub fn send_text(&self, text: &str) -> Result<()> {
        let c = cstring(text);
        check(unsafe { sys::uikit_widget_send_text(self.as_ptr(), c.as_ptr()) })
    }
    /// Enabled while the bool state is true.
    pub fn bind_enabled(&self, state: &State<bool>) -> Result<()> {
        check(unsafe { sys::uikit_widget_bind_enabled(self.as_ptr(), state.as_ptr()) })
    }
    /// Visible while the bool state is true.
    pub fn bind_visible(&self, state: &State<bool>) -> Result<()> {
        check(unsafe { sys::uikit_widget_bind_visible(self.as_ptr(), state.as_ptr()) })
    }
}

/// Another handle to the same widget (like `Rc::clone`). Panics only if the [`App`](crate::App) is already gone; use
/// [`Widget::try_clone`] to handle that.
impl Clone for Widget {
    fn clone(&self) -> Widget {
        self.try_clone().expect("cloning a widget of a dropped App")
    }
}

impl Drop for Widget {
    fn drop(&mut self) {
        // SAFETY: we own this handle and release it exactly once.
        unsafe { sys::uikit_widget_release(self.raw.as_ptr()) }
    }
}

impl std::fmt::Debug for Widget {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "Widget({:?})", self.kind())
    }
}

impl AsRef<Widget> for Widget {
    fn as_ref(&self) -> &Widget {
        self
    }
}

/// Builder-style modifiers every widget has. Each takes `self` and returns it, so they chain:
/// `Label::new("Hi")?.padding(8.0).fill_width()`.
///
/// They cannot fail on a live widget; if the [`App`](crate::App) is gone the call is ignored (the widget is inert).
pub trait WidgetExt: AsRef<Widget> + Sized {
    /// Padding on all sides, in points.
    fn padding(self, all: f32) -> Self {
        self.padding_edges(all, all, all, all)
    }
    /// Padding: vertical (top and bottom), horizontal (leading and trailing).
    fn padding_xy(self, vertical: f32, horizontal: f32) -> Self {
        self.padding_edges(vertical, horizontal, vertical, horizontal)
    }
    fn padding_edges(self, top: f32, right: f32, bottom: f32, left: f32) -> Self {
        unsafe { sys::uikit_widget_set_padding(self.as_ref().as_ptr(), top, right, bottom, left) };
        self
    }
    /// Fixed width in points.
    fn width(self, width: f32) -> Self {
        unsafe { sys::uikit_widget_set_size(self.as_ref().as_ptr(), width, -1.0) };
        self
    }
    /// Fixed height in points.
    fn height(self, height: f32) -> Self {
        unsafe { sys::uikit_widget_set_size(self.as_ref().as_ptr(), -1.0, height) };
        self
    }
    /// Fixed width and height.
    fn frame(self, width: f32, height: f32) -> Self {
        unsafe { sys::uikit_widget_set_size(self.as_ref().as_ptr(), width, height) };
        self
    }
    fn min_width(self, width: f32) -> Self {
        unsafe { sys::uikit_widget_set_min_size(self.as_ref().as_ptr(), width, -1.0) };
        self
    }
    /// Grow to fill the free horizontal space.
    fn fill_width(self) -> Self {
        unsafe { sys::uikit_widget_fill(self.as_ref().as_ptr(), sys::UIKIT_AXIS_HORIZONTAL as i32) };
        self
    }
    /// Grow to fill the free vertical space.
    fn fill_height(self) -> Self {
        unsafe { sys::uikit_widget_fill(self.as_ref().as_ptr(), sys::UIKIT_AXIS_VERTICAL as i32) };
        self
    }
    /// Grow in both directions.
    fn fill(self) -> Self {
        unsafe { sys::uikit_widget_fill(self.as_ref().as_ptr(), (sys::UIKIT_AXIS_HORIZONTAL | sys::UIKIT_AXIS_VERTICAL) as i32) };
        self
    }
    /// Relative share of free space among expanding siblings.
    fn flex(self, flex: f32) -> Self {
        unsafe { sys::uikit_widget_set_flex(self.as_ref().as_ptr(), flex) };
        self
    }
    fn enabled(self, enabled: bool) -> Self {
        unsafe { sys::uikit_widget_set_enabled(self.as_ref().as_ptr(), enabled) };
        self
    }
    fn hidden(self, hidden: bool) -> Self {
        unsafe { sys::uikit_widget_set_hidden(self.as_ref().as_ptr(), hidden) };
        self
    }
    fn opacity(self, opacity: f32) -> Self {
        unsafe { sys::uikit_widget_set_opacity(self.as_ref().as_ptr(), opacity) };
        self
    }
    fn tooltip(self, text: &str) -> Self {
        let c = cstring(text);
        unsafe { sys::uikit_widget_set_tooltip(self.as_ref().as_ptr(), c.as_ptr()) };
        self
    }
    fn foreground(self, color: Color) -> Self {
        unsafe { sys::uikit_widget_set_foreground(self.as_ref().as_ptr(), color.0) };
        self
    }
    fn background(self, color: Color) -> Self {
        unsafe { sys::uikit_widget_set_background(self.as_ref().as_ptr(), color.0) };
        self
    }
    fn corner_radius(self, radius: f32) -> Self {
        unsafe { sys::uikit_widget_set_corner_radius(self.as_ref().as_ptr(), radius) };
        self
    }
    /// Elastic deformation for this widget and the ones inside it (`true`/`false`); the desktop's reduce-motion
    /// preference still wins.
    fn jelly(self, enabled: bool) -> Self {
        unsafe { sys::uikit_widget_set_jelly(self.as_ref().as_ptr(), if enabled { sys::UIKIT_ON } else { sys::UIKIT_OFF }) };
        self
    }
    /// How strongly this widget deforms: 0 = flat, 1 = designed amount, up to 1.5.
    fn jelly_intensity(self, intensity: f32) -> Self {
        unsafe { sys::uikit_widget_set_jelly_intensity(self.as_ref().as_ptr(), intensity) };
        self
    }
    /// Binds the widget's main value to `state` (text, on/off, value or selection, by widget type).
    fn bind<T>(self, state: &State<T>) -> Self
    where
        Self: Bindable<T>,
        T: crate::state::StateValue,
    {
        let _ = unsafe { sys::uikit_widget_bind(self.as_ref().as_ptr(), state.as_ptr()) };
        self
    }
}
impl<T: AsRef<Widget> + Sized> WidgetExt for T {}

/// Defines a typed widget wrapper: a newtype over [`Widget`] that derefs to it.
macro_rules! widget_type {
    ($(#[$m:meta])* $name:ident) => {
        $(#[$m])*
        #[derive(Debug, Clone)]
        pub struct $name(pub(crate) Widget);
        impl AsRef<Widget> for $name {
            fn as_ref(&self) -> &Widget { &self.0 }
        }
        impl Deref for $name {
            type Target = Widget;
            fn deref(&self) -> &Widget { &self.0 }
        }
        impl From<$name> for Widget {
            fn from(w: $name) -> Widget { w.0 }
        }
    };
}
pub(crate) use widget_type;

fn str_array(items: &[&str]) -> (Vec<std::ffi::CString>, Vec<*const c_char>) {
    let owned: Vec<_> = items.iter().map(|s| cstring(s)).collect();
    let ptrs = owned.iter().map(|c| c.as_ptr()).collect();
    (owned, ptrs)
}

fn out_string(f: impl FnOnce(*mut *const c_char) -> sys::UikitStatus) -> Result<String> {
    let mut p: *const c_char = std::ptr::null();
    check(f(&mut p))?;
    // SAFETY: on success the library returns a transient NUL-terminated string; copied right away.
    Ok(unsafe { string_from(p) })
}

// --- layout -------------------------------------------------------------------------------------------------------------
macro_rules! container_methods {
    () => {
        /// Adds a child. Pass `&widget` to keep your own handle, or the widget itself.
        pub fn child(self, child: impl AsRef<Widget>) -> Self {
            let _ = self.add(child);
            self
        }
        /// Adds several children.
        pub fn children<W: AsRef<Widget>>(self, children: impl IntoIterator<Item = W>) -> Self {
            for c in children {
                let _ = self.add(c);
            }
            self
        }
        /// Adds a child, reporting errors (for example a widget that already has a parent).
        pub fn add(&self, child: impl AsRef<Widget>) -> Result<()> {
            check(unsafe { sys::uikit_container_add(self.0.as_ptr(), child.as_ref().as_ptr()) })
        }
        /// Removes a child.
        pub fn remove(&self, child: impl AsRef<Widget>) -> Result<()> {
            check(unsafe { sys::uikit_container_remove(self.0.as_ptr(), child.as_ref().as_ptr()) })
        }
        /// Removes every child.
        pub fn clear(&self) -> Result<()> {
            check(unsafe { sys::uikit_container_clear(self.0.as_ptr()) })
        }
    };
}

widget_type!(
    /// Children from top to bottom.
    VStack
);
impl VStack {
    pub fn new() -> Result<VStack> {
        Ok(VStack(Widget::from_raw(unsafe { sys::uikit_vstack_new(8.0) })?))
    }
    pub fn spacing(self, spacing: f32) -> Self {
        unsafe { sys::uikit_stack_set_spacing(self.0.as_ptr(), spacing) };
        self
    }
    /// Cross-axis alignment.
    pub fn align(self, horizontal: HAlign, vertical: VAlign) -> Self {
        unsafe { sys::uikit_stack_set_alignment(self.0.as_ptr(), horizontal as i32, vertical as i32) };
        self
    }
    container_methods!();
}

widget_type!(
    /// Children from left to right, vertically centred.
    HStack
);
impl HStack {
    pub fn new() -> Result<HStack> {
        Ok(HStack(Widget::from_raw(unsafe { sys::uikit_hstack_new(8.0) })?))
    }
    pub fn spacing(self, spacing: f32) -> Self {
        unsafe { sys::uikit_stack_set_spacing(self.0.as_ptr(), spacing) };
        self
    }
    pub fn align(self, horizontal: HAlign, vertical: VAlign) -> Self {
        unsafe { sys::uikit_stack_set_alignment(self.0.as_ptr(), horizontal as i32, vertical as i32) };
        self
    }
    container_methods!();
}

widget_type!(
    /// Children on top of each other.
    ZStack
);
impl ZStack {
    pub fn new() -> Result<ZStack> {
        Ok(ZStack(Widget::from_raw(unsafe { sys::uikit_zstack_new() })?))
    }
    container_methods!();
}

widget_type!(
    /// Flexible space along the enclosing stack.
    Spacer
);
impl Spacer {
    pub fn new() -> Result<Spacer> {
        Ok(Spacer(Widget::from_raw(unsafe { sys::uikit_spacer_new(0.0) })?))
    }
}

widget_type!(
    /// Hairline separator.
    Divider
);
impl Divider {
    pub fn new() -> Result<Divider> {
        Ok(Divider(Widget::from_raw(unsafe { sys::uikit_divider_new() })?))
    }
}

widget_type!(
    /// Scrolls one child.
    ScrollView
);
impl ScrollView {
    pub fn new(content: impl AsRef<Widget>) -> Result<ScrollView> {
        Ok(ScrollView(Widget::from_raw(unsafe { sys::uikit_scroll_view_new(content.as_ref().as_ptr()) })?))
    }
    pub fn axes(self, axes: ScrollAxes) -> Self {
        unsafe { sys::uikit_scroll_view_set_axes(self.0.as_ptr(), axes.raw()) };
        self
    }
}

widget_type!(
    /// Window toolbar: add buttons, menu buttons and spacers, then `window.set_toolbar(&toolbar)`.
    Toolbar
);
impl Toolbar {
    pub fn new() -> Result<Toolbar> {
        Ok(Toolbar(Widget::from_raw(unsafe { sys::uikit_toolbar_new() })?))
    }
    container_methods!();
}

// --- forms ------------------------------------------------------------------------------------------------------------
widget_type!(
    /// One row of a form section: a title (and subtitle) on the left, a control on the right.
    Row
);
impl Row {
    /// Title on the left, `control` on the right.
    pub fn new(title: &str, control: impl AsRef<Widget>) -> Result<Row> {
        Row::raw(title, Some(control.as_ref()), None)
    }
    /// Like [`Row::new`] with a second, smaller line under the title.
    pub fn with_subtitle(title: &str, control: impl AsRef<Widget>, subtitle: &str) -> Result<Row> {
        Row::raw(title, Some(control.as_ref()), Some(subtitle))
    }
    /// A row with a title and no control.
    pub fn title(title: &str) -> Result<Row> {
        Row::raw(title, None, None)
    }
    fn raw(title: &str, control: Option<&Widget>, subtitle: Option<&str>) -> Result<Row> {
        let t = cstring(title);
        let s = subtitle.map(cstring);
        let raw = unsafe {
            sys::uikit_form_row_new(t.as_ptr(), control.map_or(std::ptr::null_mut(), |c| c.as_ptr()), s.as_ref().map_or(std::ptr::null(), |s| s.as_ptr()))
        };
        Ok(Row(Widget::from_raw(raw)?))
    }
    /// A row with one full-width widget.
    pub fn content(content: impl AsRef<Widget>) -> Result<Row> {
        Ok(Row(Widget::from_raw(unsafe { sys::uikit_form_row_new_content(content.as_ref().as_ptr()) })?))
    }
}

widget_type!(
    /// A titled group of rows in a card.
    Section
);
impl Section {
    pub fn new(title: &str) -> Result<Section> {
        Section::with_footer(title, None)
    }
    pub fn with_footer(title: &str, footer: Option<&str>) -> Result<Section> {
        let t = cstring(title);
        let f = footer.map(cstring);
        let raw = unsafe { sys::uikit_form_section_new(if title.is_empty() { std::ptr::null() } else { t.as_ptr() }, f.as_ref().map_or(std::ptr::null(), |f| f.as_ptr())) };
        Ok(Section(Widget::from_raw(raw)?))
    }
    /// Adds a row.
    pub fn row(self, row: impl AsRef<Widget>) -> Self {
        let _ = self.add_row(row);
        self
    }
    pub fn add_row(&self, row: impl AsRef<Widget>) -> Result<()> {
        check(unsafe { sys::uikit_form_section_add_row(self.0.as_ptr(), row.as_ref().as_ptr()) })
    }
}

widget_type!(
    /// A System-Settings-style stack of sections.
    Form
);
impl Form {
    pub fn new() -> Result<Form> {
        Ok(Form(Widget::from_raw(unsafe { sys::uikit_form_new() })?))
    }
    /// Adds a section.
    pub fn section(self, section: impl AsRef<Widget>) -> Self {
        let _ = self.add(section);
        self
    }
    pub fn add(&self, section: impl AsRef<Widget>) -> Result<()> {
        check(unsafe { sys::uikit_container_add(self.0.as_ptr(), section.as_ref().as_ptr()) })
    }
}

// --- text and controls ------------------------------------------------------------------------------------------------------
widget_type!(
    /// Static text.
    Label
);
impl Label {
    pub fn new(text: &str) -> Result<Label> {
        let c = cstring(text);
        Ok(Label(Widget::from_raw(unsafe { sys::uikit_label_new(c.as_ptr()) })?))
    }
    pub fn style(self, style: TextStyle) -> Self {
        unsafe { sys::uikit_label_set_style(self.0.as_ptr(), style.raw()) };
        self
    }
    pub fn weight(self, weight: FontWeight) -> Self {
        unsafe { sys::uikit_label_set_weight(self.0.as_ptr(), weight.raw()) };
        self
    }
    pub fn color(self, color: LabelColor) -> Self {
        unsafe { sys::uikit_label_set_color_role(self.0.as_ptr(), color.raw()) };
        self
    }
    pub fn secondary(self) -> Self {
        self.color(LabelColor::Secondary)
    }
    pub fn align(self, align: TextAlign) -> Self {
        unsafe { sys::uikit_label_set_align(self.0.as_ptr(), align.raw()) };
        self
    }
    /// Maximum number of lines (0 = unlimited).
    pub fn lines(self, lines: i32) -> Self {
        unsafe { sys::uikit_label_set_line_limit(self.0.as_ptr(), lines) };
        self
    }
    /// Show the text as given (user data): no UI translation.
    pub fn verbatim(self) -> Self {
        unsafe { sys::uikit_label_set_verbatim(self.0.as_ptr(), true) };
        self
    }
    pub fn set_text(&self, text: &str) -> Result<()> {
        let c = cstring(text);
        check(unsafe { sys::uikit_label_set_text(self.0.as_ptr(), c.as_ptr()) })
    }
    pub fn text(&self) -> Result<String> {
        out_string(|out| unsafe { sys::uikit_label_get_text(self.0.as_ptr(), out) })
    }
}

widget_type!(
    /// A push button.
    Button
);
impl Button {
    pub fn new(title: &str) -> Result<Button> {
        let c = cstring(title);
        Ok(Button(Widget::from_raw(unsafe { sys::uikit_button_new(c.as_ptr()) })?))
    }
    pub fn style(self, style: ButtonStyle) -> Self {
        unsafe { sys::uikit_button_set_style(self.0.as_ptr(), style.raw()) };
        self
    }
    /// The accent-coloured default action.
    pub fn prominent(self) -> Self {
        self.style(ButtonStyle::Prominent)
    }
    pub fn destructive(self) -> Self {
        self.style(ButtonStyle::Destructive)
    }
    pub fn icon(self, icon: Icon) -> Self {
        unsafe { sys::uikit_button_set_icon(self.0.as_ptr(), icon as u16) };
        self
    }
    pub fn control_size(self, size: ControlSize) -> Self {
        unsafe { sys::uikit_button_set_control_size(self.0.as_ptr(), size.raw()) };
        self
    }
    /// Sets the click handler. The closure is owned by the button and dropped with it.
    pub fn on_click(self, f: impl FnMut() + 'static) -> Self {
        let (cb, ud, destroy) = ffi::void(f);
        unsafe { sys::uikit_button_on_click(self.0.as_ptr(), cb, ud, destroy) };
        self
    }
    pub fn set_title(&self, title: &str) -> Result<()> {
        let c = cstring(title);
        check(unsafe { sys::uikit_button_set_title(self.0.as_ptr(), c.as_ptr()) })
    }
    pub fn title(&self) -> Result<String> {
        out_string(|out| unsafe { sys::uikit_button_get_title(self.0.as_ptr(), out) })
    }
    /// Clicks programmatically (runs the handler).
    pub fn click(&self) -> Result<()> {
        check(unsafe { sys::uikit_button_click(self.0.as_ptr()) })
    }
}

macro_rules! boolean_control {
    ($(#[$m:meta])* $name:ident, $new:ident, $set:ident, $get:ident, $on:ident) => {
        widget_type!($(#[$m])* $name);
        impl $name {
            pub fn new(label: &str, on: bool) -> Result<$name> {
                let c = cstring(label);
                Ok($name(Widget::from_raw(unsafe { sys::$new(c.as_ptr(), on) })?))
            }
            /// `f(new_value)` runs when the user flips the control (not when you call `set_on`).
            pub fn on_change(self, f: impl FnMut(bool) + 'static) -> Self {
                let (cb, ud, destroy) = ffi::boolean(f);
                unsafe { sys::$on(self.0.as_ptr(), cb, ud, destroy) };
                self
            }
            pub fn set_on(&self, on: bool) -> Result<()> {
                check(unsafe { sys::$set(self.0.as_ptr(), on) })
            }
            pub fn is_on(&self) -> Result<bool> {
                let mut v = false;
                check(unsafe { sys::$get(self.0.as_ptr(), &mut v) })?;
                Ok(v)
            }
        }
    };
}
boolean_control!(
    /// The macOS switch.
    Toggle, uikit_toggle_new, uikit_toggle_set_on, uikit_toggle_get_on, uikit_toggle_on_change
);
boolean_control!(
    /// A checkbox.
    Checkbox, uikit_checkbox_new, uikit_checkbox_set_on, uikit_checkbox_get_on, uikit_checkbox_on_change
);

widget_type!(
    /// A slider over a range.
    Slider
);
impl Slider {
    pub fn new(value: f64, min: f64, max: f64) -> Result<Slider> {
        Ok(Slider(Widget::from_raw(unsafe { sys::uikit_slider_new(value, min, max) })?))
    }
    pub fn step(self, step: f64) -> Self {
        unsafe { sys::uikit_slider_set_step(self.0.as_ptr(), step) };
        self
    }
    pub fn on_change(self, f: impl FnMut(f64) + 'static) -> Self {
        let (cb, ud, destroy) = ffi::real(f);
        unsafe { sys::uikit_slider_on_change(self.0.as_ptr(), cb, ud, destroy) };
        self
    }
    pub fn set_value(&self, value: f64) -> Result<()> {
        check(unsafe { sys::uikit_slider_set_value(self.0.as_ptr(), value) })
    }
    pub fn value(&self) -> Result<f64> {
        let mut v = 0.0;
        check(unsafe { sys::uikit_slider_get_value(self.0.as_ptr(), &mut v) })?;
        Ok(v)
    }
}

widget_type!(
    /// A single-line text field.
    TextField
);
impl TextField {
    pub fn new(placeholder: &str) -> Result<TextField> {
        let c = cstring(placeholder);
        Ok(TextField(Widget::from_raw(unsafe { sys::uikit_text_field_new(c.as_ptr()) })?))
    }
    pub fn style(self, style: TextFieldStyle) -> Self {
        unsafe { sys::uikit_text_field_set_style(self.0.as_ptr(), style.raw()) };
        self
    }
    pub fn search(self) -> Self {
        self.style(TextFieldStyle::Search)
    }
    /// Hides the typed characters (passwords).
    pub fn secure(self) -> Self {
        unsafe { sys::uikit_text_field_set_secure(self.0.as_ptr(), true) };
        self
    }
    pub fn text_value(self, text: &str) -> Self {
        let _ = self.set_text(text);
        self
    }
    /// `f(text)` runs as the user types (not when you call `set_text`).
    pub fn on_change(self, f: impl FnMut(&str) + 'static) -> Self {
        let (cb, ud, destroy) = ffi::string(f);
        unsafe { sys::uikit_text_field_on_change(self.0.as_ptr(), cb, ud, destroy) };
        self
    }
    /// `f(text)` runs when the user presses Return.
    pub fn on_submit(self, f: impl FnMut(&str) + 'static) -> Self {
        let (cb, ud, destroy) = ffi::string(f);
        unsafe { sys::uikit_text_field_on_submit(self.0.as_ptr(), cb, ud, destroy) };
        self
    }
    pub fn set_text(&self, text: &str) -> Result<()> {
        let c = cstring(text);
        check(unsafe { sys::uikit_text_field_set_text(self.0.as_ptr(), c.as_ptr()) })
    }
    pub fn text(&self) -> Result<String> {
        out_string(|out| unsafe { sys::uikit_text_field_get_text(self.0.as_ptr(), out) })
    }
}

macro_rules! choice_control {
    ($(#[$m:meta])* $name:ident, $new:ident, $set:ident, $get:ident, $on:ident) => {
        widget_type!($(#[$m])* $name);
        impl $name {
            pub fn new(items: &[&str], selected: usize) -> Result<$name> {
                let (_owned, ptrs) = str_array(items);
                Ok($name(Widget::from_raw(unsafe { sys::$new(ptrs.as_ptr(), ptrs.len(), selected as i32) })?))
            }
            /// `f(index)` runs when the user picks another entry.
            pub fn on_change(self, f: impl FnMut(i32) + 'static) -> Self {
                let (cb, ud, destroy) = ffi::integer(f);
                unsafe { sys::$on(self.0.as_ptr(), cb, ud, destroy) };
                self
            }
            pub fn set_selected(&self, index: usize) -> Result<()> {
                check(unsafe { sys::$set(self.0.as_ptr(), index as i32) })
            }
            pub fn selected(&self) -> Result<usize> {
                let mut v = 0i32;
                check(unsafe { sys::$get(self.0.as_ptr(), &mut v) })?;
                Ok(v.max(0) as usize)
            }
        }
    };
}
choice_control!(
    /// A row of exclusive segments.
    SegmentedControl, uikit_segmented_new, uikit_segmented_set_selected, uikit_segmented_get_selected, uikit_segmented_on_change
);
choice_control!(
    /// A pop-up list of options.
    Picker, uikit_picker_new, uikit_picker_set_selected, uikit_picker_get_selected, uikit_picker_on_change
);

widget_type!(
    /// A progress bar or spinner.
    ProgressBar
);
impl ProgressBar {
    /// Determinate: `value` in 0..=1.
    pub fn new(value: f64) -> Result<ProgressBar> {
        Ok(ProgressBar(Widget::from_raw(unsafe { sys::uikit_progress_bar_new(value) })?))
    }
    pub fn indeterminate() -> Result<ProgressBar> {
        Ok(ProgressBar(Widget::from_raw(unsafe { sys::uikit_progress_indeterminate_new() })?))
    }
    pub fn spinner() -> Result<ProgressBar> {
        Ok(ProgressBar(Widget::from_raw(unsafe { sys::uikit_progress_spinner_new() })?))
    }
    pub fn set_value(&self, value: f64) -> Result<()> {
        check(unsafe { sys::uikit_progress_set_value(self.0.as_ptr(), value) })
    }
    pub fn set_indeterminate(&self) -> Result<()> {
        check(unsafe { sys::uikit_progress_set_indeterminate(self.0.as_ptr()) })
    }
    /// `None` while indeterminate.
    pub fn value(&self) -> Result<Option<f64>> {
        let mut v = 0.0;
        check(unsafe { sys::uikit_progress_get_value(self.0.as_ptr(), &mut v) })?;
        Ok(if v < 0.0 { None } else { Some(v) })
    }
}

// --- images and icons -----------------------------------------------------------------------------------------------------
widget_type!(
    /// A bitmap.
    Image
);
impl Image {
    /// PNG, JPEG, GIF, BMP or TGA from disk.
    pub fn from_file(path: &str) -> Result<Image> {
        let c = cstring(path);
        Ok(Image(Widget::from_raw(unsafe { sys::uikit_image_new_from_file(c.as_ptr()) })?))
    }
    /// An icon-theme icon ("folder", "text-x-generic") at `size` points.
    pub fn themed(name: &str, size: i32) -> Result<Image> {
        let c = cstring(name);
        Ok(Image(Widget::from_raw(unsafe { sys::uikit_image_new_themed(c.as_ptr(), size) })?))
    }
    pub fn content_mode(self, mode: ContentMode) -> Self {
        unsafe { sys::uikit_image_set_content_mode(self.0.as_ptr(), mode.raw()) };
        self
    }
}

widget_type!(
    /// A built-in Ionicons glyph, tinted by `foreground()` (default: the text colour).
    IconView
);
impl IconView {
    pub fn new(icon: Icon, size: f32) -> Result<IconView> {
        Ok(IconView(Widget::from_raw(unsafe { sys::uikit_icon_new(icon as u16, size) })?))
    }
    pub fn filled(self) -> Self {
        unsafe { sys::uikit_icon_set_style(self.0.as_ptr(), sys::UIKIT_ICON_STYLE_FILLED as sys::UikitIconStyle) };
        self
    }
    pub fn set_icon(&self, icon: Icon) -> Result<()> {
        check(unsafe { sys::uikit_icon_set_icon(self.0.as_ptr(), icon as u16) })
    }
}

// --- sidebar and split view ---------------------------------------------------------------------------------------------------
/// A sidebar entry.
#[derive(Clone, Debug)]
pub enum SidebarItem {
    /// A section header.
    Header(String),
    /// A selectable row.
    Item { id: String, title: String, icon: Icon, tile: Option<Color> },
}

impl SidebarItem {
    pub fn header(title: &str) -> SidebarItem {
        SidebarItem::Header(title.to_owned())
    }
    pub fn item(id: &str, title: &str, icon: Icon) -> SidebarItem {
        SidebarItem::Item { id: id.to_owned(), title: title.to_owned(), icon, tile: None }
    }
    /// A coloured tile behind the icon (System Settings look).
    pub fn tile(self, color: Color) -> SidebarItem {
        match self {
            SidebarItem::Item { id, title, icon, .. } => SidebarItem::Item { id, title, icon, tile: Some(color) },
            other => other,
        }
    }
}

fn sidebar_items(items: &[SidebarItem]) -> (Vec<std::ffi::CString>, Vec<sys::UikitSidebarItem>) {
    let mut owned = Vec::new();
    // Pointers into `owned` stay valid because CString's heap buffer does not move when the Vec grows.
    let mut raw = Vec::new();
    for it in items {
        match it {
            SidebarItem::Header(t) => {
                let t = cstring(t);
                raw.push(sys::UikitSidebarItem { id: std::ptr::null(), title: t.as_ptr(), icon: 0, is_header: 1, tile: 0 });
                owned.push(t);
            }
            SidebarItem::Item { id, title, icon, tile } => {
                let (i, t) = (cstring(id), cstring(title));
                raw.push(sys::UikitSidebarItem { id: i.as_ptr(), title: t.as_ptr(), icon: *icon as u16, is_header: 0, tile: tile.map_or(0, |c| c.0) });
                owned.push(i);
                owned.push(t);
            }
        }
    }
    (owned, raw)
}

widget_type!(
    /// The source list of a [`SplitView`] (System Settings, Files).
    Sidebar
);
impl Sidebar {
    pub fn new(items: &[SidebarItem]) -> Result<Sidebar> {
        let (_owned, raw) = sidebar_items(items);
        Ok(Sidebar(Widget::from_raw(unsafe { sys::uikit_sidebar_new(raw.as_ptr(), raw.len()) })?))
    }
    pub fn accent_selection(self) -> Self {
        unsafe { sys::uikit_sidebar_set_selection_style(self.0.as_ptr(), sys::UIKIT_SIDEBAR_ACCENT) };
        self
    }
    /// Initial selection.
    pub fn selected_item(self, id: &str) -> Self {
        let _ = self.select(id);
        self
    }
    /// `f(item_id)` runs when the user picks a row.
    pub fn on_select(self, f: impl FnMut(&str) + 'static) -> Self {
        let (cb, ud, destroy) = ffi::string(f);
        unsafe { sys::uikit_sidebar_on_select(self.0.as_ptr(), cb, ud, destroy) };
        self
    }
    pub fn select(&self, id: &str) -> Result<()> {
        let c = cstring(id);
        check(unsafe { sys::uikit_sidebar_select(self.0.as_ptr(), c.as_ptr()) })
    }
    pub fn selection(&self) -> Result<String> {
        out_string(|out| unsafe { sys::uikit_sidebar_get_selection(self.0.as_ptr(), out) })
    }
    pub fn set_items(&self, items: &[SidebarItem]) -> Result<()> {
        let (_owned, raw) = sidebar_items(items);
        check(unsafe { sys::uikit_sidebar_set_items(self.0.as_ptr(), raw.as_ptr(), raw.len()) })
    }
}

widget_type!(
    /// Sidebar on the left, detail on the right.
    SplitView
);
impl SplitView {
    pub fn new(sidebar: impl AsRef<Widget>, detail: impl AsRef<Widget>) -> Result<SplitView> {
        Ok(SplitView(Widget::from_raw(unsafe { sys::uikit_split_view_new(sidebar.as_ref().as_ptr(), detail.as_ref().as_ptr()) })?))
    }
    pub fn sidebar_width(self, width: f32) -> Self {
        unsafe { sys::uikit_split_view_set_sidebar_width(self.0.as_ptr(), width) };
        self
    }
    pub fn sidebar_limits(self, min: f32, max: f32) -> Self {
        unsafe { sys::uikit_split_view_set_sidebar_limits(self.0.as_ptr(), min, max) };
        self
    }
    pub fn set_detail(&self, detail: impl AsRef<Widget>) -> Result<()> {
        check(unsafe { sys::uikit_split_view_set_detail(self.0.as_ptr(), detail.as_ref().as_ptr()) })
    }
    pub fn set_sidebar_visible(&self, visible: bool) -> Result<()> {
        check(unsafe { sys::uikit_split_view_set_sidebar_visible(self.0.as_ptr(), visible) })
    }
}

// Bindable: which state type fits which widget (checked at compile time).
impl Bindable<String> for Label {}
impl Bindable<String> for Button {}
impl Bindable<String> for TextField {}
impl Bindable<bool> for Toggle {}
impl Bindable<bool> for Checkbox {}
impl Bindable<f64> for Slider {}
impl Bindable<f64> for ProgressBar {}
impl Bindable<i32> for SegmentedControl {}
impl Bindable<i32> for Picker {}
