"""Widgets. Layout containers double as context managers: widgets created inside `with VStack():` are added to it."""
from __future__ import annotations

import ctypes as C
from dataclasses import dataclass
from typing import Any, Callable, Iterable, List, Optional, Sequence, Tuple, Union

from . import _callbacks, _generated as g
from ._icons import Icon
from ._lib import api, check, created
from ._util import ColorLike, b, c_str_array, color, out_str, out_value
from .state import State

# --- implicit parenting ---------------------------------------------------------------------------------------------
# Every widget created while a `with container:` block is open is recorded; when the block ends, the ones nobody
# else took (passed to a Row, added explicitly, used as window content...) are added to the container, in order.
_pending_stack: List[list] = []


def _push_pending() -> list:
    lst: list = []
    _pending_stack.append(lst)
    return lst


def _pop_pending(lst: Optional[list]) -> list:
    if _pending_stack and _pending_stack[-1] is lst:
        _pending_stack.pop()
    return [w for w in (lst or []) if not w._adopted]


def adopt(widget: "Widget") -> None:
    """Marks a widget as owned by something else, so an enclosing `with` block does not add it again."""
    widget._adopted = True


# --- base ----------------------------------------------------------------------------------------------------------
Padding = Union[float, Tuple[float, float], Tuple[float, float, float, float]]
Fill = Union[bool, str]


class Widget:
    """Base of every widget. Keyword options common to all widgets (accepted by every constructor):

    padding (n | (vertical, horizontal) | (top, right, bottom, left)), width, height, frame=(w, h),
    min_width, min_height, fill (True | 'x' | 'y'), flex, enabled, hidden, opacity, tooltip,
    foreground, background (colours), corner_radius, jelly (True/False; None = inherit), jelly_intensity.
    """

    def __init__(self, handle: int, **options: Any) -> None:
        self._h: Optional[int] = created(handle)
        self._adopted = False
        if _pending_stack:
            _pending_stack[-1].append(self)
        self._configure(options)

    def _configure(self, o: dict) -> None:
        h = self._h
        bind = o.pop("bind", None)
        pad = o.pop("padding", None)
        if pad is not None:
            if isinstance(pad, (int, float)):
                t = r = bt = l = float(pad)
            elif len(pad) == 2:
                t = bt = float(pad[0])
                l = r = float(pad[1])
            else:
                t, r, bt, l = (float(x) for x in pad)
            check(api.uikit_widget_set_padding(h, t, r, bt, l))
        frame = o.pop("frame", None)
        w, hgt = o.pop("width", None), o.pop("height", None)
        if frame is not None:
            w, hgt = frame
        if w is not None or hgt is not None:
            check(api.uikit_widget_set_size(h, -1.0 if w is None else float(w), -1.0 if hgt is None else float(hgt)))
        mw, mh = o.pop("min_width", None), o.pop("min_height", None)
        if mw is not None or mh is not None:
            check(api.uikit_widget_set_min_size(h, -1.0 if mw is None else float(mw), -1.0 if mh is None else float(mh)))
        fill = o.pop("fill", None)
        if fill:
            axes = {True: 3, "both": 3, "x": 1, "width": 1, "y": 2, "height": 2}.get(fill)
            if axes is None:
                raise ValueError("fill is True, 'x' or 'y'")
            check(api.uikit_widget_fill(h, axes))
        if (flex := o.pop("flex", None)) is not None:
            check(api.uikit_widget_set_flex(h, float(flex)))
        if (en := o.pop("enabled", None)) is not None:
            self.enabled = en
        if (hid := o.pop("hidden", None)) is not None:
            self.hidden = hid
        if (op := o.pop("opacity", None)) is not None:
            check(api.uikit_widget_set_opacity(h, float(op)))
        if (tip := o.pop("tooltip", None)) is not None:
            check(api.uikit_widget_set_tooltip(h, b(tip)))
        if (fg := o.pop("foreground", None)) is not None:
            check(api.uikit_widget_set_foreground(h, color(fg)))
        if (bg := o.pop("background", None)) is not None:
            check(api.uikit_widget_set_background(h, color(bg)))
        if (cr := o.pop("corner_radius", None)) is not None:
            check(api.uikit_widget_set_corner_radius(h, float(cr)))
        if "jelly" in o:
            self.jelly = o.pop("jelly")
        if (ji := o.pop("jelly_intensity", None)) is not None:
            check(api.uikit_widget_set_jelly_intensity(h, float(ji)))
        if o:
            raise TypeError(f"{type(self).__name__} got unexpected keyword argument(s): {', '.join(sorted(o))}")
        if bind is not None:
            self.bind(bind)

    def __del__(self) -> None:
        h, self._h = getattr(self, "_h", None), None
        if h:
            try:
                api.uikit_widget_release(h)
            except Exception:  # interpreter shutdown
                pass

    # common properties --------------------------------------------------------------------------------------------
    @property
    def enabled(self) -> bool:
        return getattr(self, "_enabled", True)

    @enabled.setter
    def enabled(self, value: bool) -> None:
        check(api.uikit_widget_set_enabled(self._h, bool(value)))
        self._enabled = bool(value)

    @property
    def hidden(self) -> bool:
        return getattr(self, "_hidden", False)

    @hidden.setter
    def hidden(self, value: bool) -> None:
        check(api.uikit_widget_set_hidden(self._h, bool(value)))
        self._hidden = bool(value)

    @property
    def jelly(self) -> Optional[bool]:
        """Per-widget elastic-control override: True, False, or None to inherit."""
        return getattr(self, "_jelly", None)

    @jelly.setter
    def jelly(self, value: Optional[bool]) -> None:
        tri = g.TriState.DEFAULT if value is None else (g.TriState.ON if value else g.TriState.OFF)
        check(api.uikit_widget_set_jelly(self._h, int(tri)))
        self._jelly = value

    @property
    def kind(self) -> g.WidgetKind:
        return g.WidgetKind(api.uikit_widget_kind(self._h))

    # state binding ---------------------------------------------------------------------------------------------------
    def bind(self, state: State) -> "Widget":
        """Binds the widget's main value to `state` (text, on, value or selection, depending on the widget)."""
        check(api.uikit_widget_bind(self._h, state._h))
        self._bound = getattr(self, "_bound", []) + [state]
        return self

    def bind_enabled(self, state: State) -> "Widget":
        """Enabled while the bool `state` is True."""
        check(api.uikit_widget_bind_enabled(self._h, state._h))
        self._bound = getattr(self, "_bound", []) + [state]
        return self

    def bind_visible(self, state: State) -> "Widget":
        """Visible while the bool `state` is True."""
        check(api.uikit_widget_bind_visible(self._h, state._h))
        self._bound = getattr(self, "_bound", []) + [state]
        return self

    # simulated input (tests, accessibility tools) ------------------------------------------------------------------
    def send_key(self, key: g.Key, modifiers: int = 0) -> None:
        check(api.uikit_widget_send_key(self._h, int(key), int(modifiers)))

    def send_text(self, text: str) -> None:
        check(api.uikit_widget_send_text(self._h, b(text)))

    def __repr__(self) -> str:
        return f"<{type(self).__name__} at {self._h:#x}>" if self._h else f"<{type(self).__name__} (released)>"


def _kw(o: dict, **defaults: Any) -> dict:
    return o


# --- containers ---------------------------------------------------------------------------------------------------
class Container(Widget):
    """A widget that holds others. Add children by argument, with `add()`, or by creating them inside `with`."""

    def __init__(self, handle: int, children: Iterable[Widget] = (), **options: Any) -> None:
        self._pending: Optional[list] = None
        super().__init__(handle, **options)
        self.children: List[Widget] = []
        self.add(*children)

    def add(self, *children: Widget) -> "Container":
        for child in children:
            check(api.uikit_container_add(self._h, child._h))
            adopt(child)
            self.children.append(child)
        return self

    def remove(self, child: Widget) -> None:
        check(api.uikit_container_remove(self._h, child._h))
        self.children.remove(child)
        child._adopted = False

    def clear(self) -> None:
        check(api.uikit_container_clear(self._h))
        for c in self.children:
            c._adopted = False
        self.children.clear()

    def __enter__(self) -> "Container":
        self._pending = _push_pending()
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        leftovers = _pop_pending(self._pending)
        self._pending = None
        if exc_type is None:
            self.add(*leftovers)


class _Stack(Container):
    def __init__(self, handle: int, children: Iterable[Widget], spacing: float, align: Optional[Tuple[str, str]],
                 **options: Any) -> None:
        super().__init__(handle, children, **options)
        if align is not None:
            self.align(*align)

    def align(self, horizontal: str = "leading", vertical: str = "center") -> "_Stack":
        """Cross-axis alignment: horizontal 'leading'|'center'|'trailing', vertical 'top'|'center'|'bottom'."""
        h = {"leading": 0, "center": 1, "trailing": 2}[horizontal]
        v = {"top": 0, "center": 1, "bottom": 2}[vertical]
        check(api.uikit_stack_set_alignment(self._h, h, v))
        return self

    @property
    def spacing(self) -> float:
        return getattr(self, "_spacing", 8.0)

    @spacing.setter
    def spacing(self, value: float) -> None:
        check(api.uikit_stack_set_spacing(self._h, float(value)))
        self._spacing = float(value)


class VStack(_Stack):
    """Children from top to bottom."""

    def __init__(self, *children: Widget, spacing: float = 8, align: Optional[Tuple[str, str]] = None, **options: Any) -> None:
        super().__init__(api.uikit_vstack_new(float(spacing)), children, spacing, align, **options)


class HStack(_Stack):
    """Children from left to right, vertically centred."""

    def __init__(self, *children: Widget, spacing: float = 8, align: Optional[Tuple[str, str]] = None, **options: Any) -> None:
        super().__init__(api.uikit_hstack_new(float(spacing)), children, spacing, align, **options)


class ZStack(Container):
    """Children on top of each other."""

    def __init__(self, *children: Widget, **options: Any) -> None:
        super().__init__(api.uikit_zstack_new(), children, **options)


class Spacer(Widget):
    """Flexible space along the enclosing stack."""

    def __init__(self, min_length: float = 0, **options: Any) -> None:
        super().__init__(api.uikit_spacer_new(float(min_length)), **options)


class Divider(Widget):
    """Hairline separator."""

    def __init__(self, **options: Any) -> None:
        super().__init__(api.uikit_divider_new(), **options)


class ScrollView(Widget):
    def __init__(self, content: Widget, *, axes: g.ScrollAxes = g.ScrollAxes.VERTICAL, **options: Any) -> None:
        super().__init__(api.uikit_scroll_view_new(content._h), **options)
        adopt(content)
        self.content = content
        check(api.uikit_scroll_view_set_axes(self._h, int(axes)))


class Toolbar(Container):
    """Window toolbar: `window.toolbar = Toolbar(Button(...), Spacer(), ...)`."""

    def __init__(self, *items: Widget, **options: Any) -> None:
        super().__init__(api.uikit_toolbar_new(), items, **options)


# --- forms ---------------------------------------------------------------------------------------------------------
class Row(Widget):
    """A form row: title (and optional subtitle) on the left, a control on the right."""

    def __init__(self, title: str = "", control: Optional[Widget] = None, *, subtitle: str = "",
                 content: Optional[Widget] = None, **options: Any) -> None:
        if content is not None:
            super().__init__(api.uikit_form_row_new_content(content._h), **options)
            adopt(content)
        else:
            super().__init__(api.uikit_form_row_new(b(title), control._h if control else None, b(subtitle or None)), **options)
            if control:
                adopt(control)
        self.control = control if content is None else content


class Section(Widget):
    """A titled group of rows in a card. Rows can be arguments or created inside `with Section(...)`."""

    def __init__(self, title: str = "", *rows: Row, footer: str = "", **options: Any) -> None:
        self._pending: Optional[list] = None
        super().__init__(api.uikit_form_section_new(b(title or None), b(footer or None)), **options)
        self.rows: List[Row] = []
        self.add(*rows)

    def add(self, *rows: Row) -> "Section":
        for row in rows:
            check(api.uikit_form_section_add_row(self._h, row._h))
            adopt(row)
            self.rows.append(row)
        return self

    def __enter__(self) -> "Section":
        self._pending = _push_pending()
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        leftovers = _pop_pending(self._pending)
        self._pending = None
        if exc_type is None:
            bad = [w for w in leftovers if not isinstance(w, Row)]
            if bad:
                raise TypeError(f"a Section holds Row widgets, not {type(bad[0]).__name__}: wrap it in Row(title, control)")
            self.add(*leftovers)


class Form(Container):
    """System-Settings-style grouped form: a stack of Sections."""

    def __init__(self, *sections: Section, **options: Any) -> None:
        super().__init__(api.uikit_form_new(), sections, **options)


# --- text and controls ------------------------------------------------------------------------------------------------
class Label(Widget):
    """Static text. Wraps to the available width unless `lines=1`."""

    def __init__(self, text: str = "", *, style: Optional[g.TextStyle] = None, weight: Optional[g.FontWeight] = None,
                 color: Optional[g.LabelColor] = None, align: Optional[g.TextAlign] = None, lines: Optional[int] = None,
                 verbatim: bool = False, **options: Any) -> None:
        super().__init__(api.uikit_label_new(b(text)), **options)
        h = self._h
        if style is not None:
            check(api.uikit_label_set_style(h, int(style)))
        if weight is not None:
            check(api.uikit_label_set_weight(h, int(weight)))
        if color is not None:
            check(api.uikit_label_set_color_role(h, int(color)))
        if align is not None:
            check(api.uikit_label_set_align(h, int(align)))
        if lines is not None:
            check(api.uikit_label_set_line_limit(h, int(lines)))
        if verbatim:
            check(api.uikit_label_set_verbatim(h, True))

    @property
    def text(self) -> str:
        return out_str(api.uikit_label_get_text, self._h)

    @text.setter
    def text(self, value: str) -> None:
        check(api.uikit_label_set_text(self._h, b(value)))


class Button(Widget):
    """A push button. `prominent=True` makes it the accent-coloured default action."""

    def __init__(self, title: str = "", *, icon: Optional[Icon] = None, style: Optional[g.ButtonStyle] = None,
                 prominent: bool = False, destructive: bool = False, control_size: Optional[g.ControlSize] = None,
                 on_click: Optional[Callable[[], Any]] = None, **options: Any) -> None:
        super().__init__(api.uikit_button_new(b(title)), **options)
        h = self._h
        if prominent:
            style = g.ButtonStyle.PROMINENT
        if destructive:
            style = g.ButtonStyle.DESTRUCTIVE
        if style is not None:
            check(api.uikit_button_set_style(h, int(style)))
        if icon is not None:
            check(api.uikit_button_set_icon(h, int(icon)))
        if control_size is not None:
            check(api.uikit_button_set_control_size(h, int(control_size)))
        if on_click:
            self.on_click(on_click)

    @property
    def title(self) -> str:
        return out_str(api.uikit_button_get_title, self._h)

    @title.setter
    def title(self, value: str) -> None:
        check(api.uikit_button_set_title(self._h, b(value)))

    def on_click(self, fn: Callable[[], Any]) -> Callable[[], Any]:
        """Sets the click handler. Works as a decorator: `@button.on_click`."""
        check(api.uikit_button_on_click(self._h, *_callbacks.void(fn)))
        return fn

    def click(self) -> None:
        """Clicks programmatically (runs the handler)."""
        check(api.uikit_button_click(self._h))


class _Boolean(Widget):
    _fn_new: str = ""
    _fn_set: str = ""
    _fn_get: str = ""
    _fn_on: str = ""

    def __init__(self, label: str, on: bool, on_change: Optional[Callable[[bool], Any]], **options: Any) -> None:
        super().__init__(getattr(api, self._fn_new)(b(label), bool(on)), **options)
        if on_change:
            self.on_change(on_change)

    @property
    def on(self) -> bool:
        return bool(out_value(getattr(api, self._fn_get), C.c_bool, self._h))

    @on.setter
    def on(self, value: bool) -> None:
        check(getattr(api, self._fn_set)(self._h, bool(value)))

    def on_change(self, fn: Callable[[bool], Any]) -> Callable[[bool], Any]:
        """`fn(new_value)` runs when the user flips the control (not when you set `.on` from code)."""
        check(getattr(api, self._fn_on)(self._h, *_callbacks.boolean(fn)))
        return fn


class Toggle(_Boolean):
    """The macOS switch."""

    _fn_new, _fn_set, _fn_get, _fn_on = ("uikit_toggle_new", "uikit_toggle_set_on", "uikit_toggle_get_on", "uikit_toggle_on_change")

    def __init__(self, label: str = "", on: bool = False, *, on_change: Optional[Callable[[bool], Any]] = None, **options: Any) -> None:
        super().__init__(label, on, on_change, **options)


class Checkbox(_Boolean):
    _fn_new, _fn_set, _fn_get, _fn_on = ("uikit_checkbox_new", "uikit_checkbox_set_on", "uikit_checkbox_get_on", "uikit_checkbox_on_change")

    def __init__(self, label: str = "", checked: bool = False, *, on_change: Optional[Callable[[bool], Any]] = None, **options: Any) -> None:
        super().__init__(label, checked, on_change, **options)


class Slider(Widget):
    def __init__(self, value: float = 0.5, min: float = 0.0, max: float = 1.0, *, step: Optional[float] = None,
                 on_change: Optional[Callable[[float], Any]] = None, **options: Any) -> None:
        super().__init__(api.uikit_slider_new(float(value), float(min), float(max)), **options)
        if step is not None:
            check(api.uikit_slider_set_step(self._h, float(step)))
        if on_change:
            self.on_change(on_change)

    @property
    def value(self) -> float:
        return float(out_value(api.uikit_slider_get_value, C.c_double, self._h))

    @value.setter
    def value(self, v: float) -> None:
        check(api.uikit_slider_set_value(self._h, float(v)))

    def set_range(self, min: float, max: float) -> None:
        check(api.uikit_slider_set_range(self._h, float(min), float(max)))

    def on_change(self, fn: Callable[[float], Any]) -> Callable[[float], Any]:
        check(api.uikit_slider_on_change(self._h, *_callbacks.real(fn)))
        return fn


class TextField(Widget):
    def __init__(self, placeholder: str = "", *, text: str = "", style: Optional[g.TextFieldStyle] = None,
                 search: bool = False, secure: bool = False, on_change: Optional[Callable[[str], Any]] = None,
                 on_submit: Optional[Callable[[str], Any]] = None, **options: Any) -> None:
        super().__init__(api.uikit_text_field_new(b(placeholder)), **options)
        h = self._h
        if search:
            style = g.TextFieldStyle.SEARCH
        if style is not None:
            check(api.uikit_text_field_set_style(h, int(style)))
        if secure:
            check(api.uikit_text_field_set_secure(h, True))
        if text:
            self.text = text
        if on_change:
            self.on_change(on_change)
        if on_submit:
            self.on_submit(on_submit)

    @property
    def text(self) -> str:
        return out_str(api.uikit_text_field_get_text, self._h)

    @text.setter
    def text(self, value: str) -> None:
        check(api.uikit_text_field_set_text(self._h, b(value)))

    def on_change(self, fn: Callable[[str], Any]) -> Callable[[str], Any]:
        check(api.uikit_text_field_on_change(self._h, *_callbacks.string(fn)))
        return fn

    def on_submit(self, fn: Callable[[str], Any]) -> Callable[[str], Any]:
        check(api.uikit_text_field_on_submit(self._h, *_callbacks.string(fn)))
        return fn


class _Choice(Widget):
    _fn_new = _fn_set = _fn_get = _fn_on = ""

    def __init__(self, items: Sequence[str], selected: int, on_change: Optional[Callable[[int], Any]], **options: Any) -> None:
        arr, keep = c_str_array(items)
        super().__init__(getattr(api, self._fn_new)(arr, len(items), int(selected)), **options)
        self.items = list(items)
        if on_change:
            self.on_change(on_change)

    @property
    def selected(self) -> int:
        return int(out_value(getattr(api, self._fn_get), C.c_int32, self._h))

    @selected.setter
    def selected(self, index: int) -> None:
        check(getattr(api, self._fn_set)(self._h, int(index)))

    def on_change(self, fn: Callable[[int], Any]) -> Callable[[int], Any]:
        """`fn(index)` runs when the user picks another entry."""
        check(getattr(api, self._fn_on)(self._h, *_callbacks.integer(fn)))
        return fn


class SegmentedControl(_Choice):
    _fn_new, _fn_set, _fn_get, _fn_on = ("uikit_segmented_new", "uikit_segmented_set_selected", "uikit_segmented_get_selected", "uikit_segmented_on_change")

    def __init__(self, titles: Sequence[str], selected: int = 0, *, on_change: Optional[Callable[[int], Any]] = None, **options: Any) -> None:
        super().__init__(titles, selected, on_change, **options)


class Picker(_Choice):
    """A pop-up list of options."""

    _fn_new, _fn_set, _fn_get, _fn_on = ("uikit_picker_new", "uikit_picker_set_selected", "uikit_picker_get_selected", "uikit_picker_on_change")

    def __init__(self, options: Sequence[str], selected: int = 0, *, on_change: Optional[Callable[[int], Any]] = None, **widget_options: Any) -> None:
        super().__init__(options, selected, on_change, **widget_options)

    def set_options(self, options: Sequence[str]) -> None:
        arr, _keep = c_str_array(options)
        check(api.uikit_picker_set_options(self._h, arr, len(options)))
        self.items = list(options)


class ProgressBar(Widget):
    """`ProgressBar(0.4)` is determinate, `ProgressBar()` indeterminate, `ProgressBar(spinner=True)` a spinner."""

    def __init__(self, value: Optional[float] = None, *, spinner: bool = False, **options: Any) -> None:
        if spinner:
            handle = api.uikit_progress_spinner_new()
        elif value is None:
            handle = api.uikit_progress_indeterminate_new()
        else:
            handle = api.uikit_progress_bar_new(float(value))
        super().__init__(handle, **options)

    @property
    def value(self) -> Optional[float]:
        """0..1, or None while indeterminate."""
        v = float(out_value(api.uikit_progress_get_value, C.c_double, self._h))
        return None if v < 0 else v

    @value.setter
    def value(self, v: Optional[float]) -> None:
        if v is None:
            check(api.uikit_progress_set_indeterminate(self._h))
        else:
            check(api.uikit_progress_set_value(self._h, float(v)))


# --- images and icons -------------------------------------------------------------------------------------------------
class Image(Widget):
    """A bitmap from a file (PNG, JPEG, GIF, BMP, TGA). `Image.themed("folder", 32)` uses the icon theme."""

    def __init__(self, path: str, *, mode: Optional[g.ContentMode] = None, **options: Any) -> None:
        super().__init__(api.uikit_image_new_from_file(b(str(path))), **options)
        if mode is not None:
            check(api.uikit_image_set_content_mode(self._h, int(mode)))

    @classmethod
    def themed(cls, name: str, size: int = 32, **options: Any) -> "Image":
        self = cls.__new__(cls)
        Widget.__init__(self, api.uikit_image_new_themed(b(name), int(size)), **options)
        return self


class IconView(Widget):
    """A built-in Ionicons glyph. Tint it with `foreground="#0A84FF"`; the default is the text colour."""

    def __init__(self, icon: Icon, size: float = 20, *, filled: bool = False, **options: Any) -> None:
        super().__init__(api.uikit_icon_new(int(icon), float(size)), **options)
        if filled:
            check(api.uikit_icon_set_style(self._h, int(g.IconStyle.FILLED)))

    def set_icon(self, icon: Icon) -> None:
        check(api.uikit_icon_set_icon(self._h, int(icon)))


# --- sidebar and split view ------------------------------------------------------------------------------------------------
@dataclass
class SidebarItem:
    id: str
    title: str
    icon: Icon = Icon.NONE
    tile: Optional[ColorLike] = None  # a coloured tile behind the icon, like System Settings


@dataclass
class SidebarHeader:
    title: str


def _sidebar_array(items: Sequence[Union[SidebarItem, SidebarHeader]]):
    arr = (g.UikitSidebarItem * max(1, len(items)))()
    keep: list = []
    for i, it in enumerate(items):
        if isinstance(it, SidebarHeader):
            t = it.title.encode()
            keep.append(t)
            arr[i].id, arr[i].title, arr[i].icon, arr[i].is_header, arr[i].tile = None, t, 0, 1, 0
        else:
            ident, t = it.id.encode(), it.title.encode()
            keep += [ident, t]
            arr[i].id, arr[i].title, arr[i].icon, arr[i].is_header = ident, t, int(it.icon), 0
            arr[i].tile = color(it.tile) if it.tile is not None else 0
    return arr, keep


class Sidebar(Widget):
    def __init__(self, items: Sequence[Union[SidebarItem, SidebarHeader]], *, selected: Optional[str] = None,
                 accent: bool = False, on_select: Optional[Callable[[str], Any]] = None, **options: Any) -> None:
        arr, _keep = _sidebar_array(items)
        super().__init__(api.uikit_sidebar_new(arr, len(items)), **options)
        if accent:
            check(api.uikit_sidebar_set_selection_style(self._h, int(g.SidebarSelectionStyle.ACCENT)))
        if selected is not None:
            self.selected = selected
        if on_select:
            self.on_select(on_select)

    @property
    def selected(self) -> str:
        return out_str(api.uikit_sidebar_get_selection, self._h)

    @selected.setter
    def selected(self, item_id: str) -> None:
        check(api.uikit_sidebar_select(self._h, b(item_id)))

    def set_items(self, items: Sequence[Union[SidebarItem, SidebarHeader]]) -> None:
        arr, _keep = _sidebar_array(items)
        check(api.uikit_sidebar_set_items(self._h, arr, len(items)))

    def on_select(self, fn: Callable[[str], Any]) -> Callable[[str], Any]:
        """`fn(item_id)` runs when the user picks a row."""
        check(api.uikit_sidebar_on_select(self._h, *_callbacks.string(fn)))
        return fn


class SplitView(Widget):
    """Sidebar on the left, detail on the right (the sidebar sits on glass under the traffic lights)."""

    def __init__(self, sidebar: Widget, detail: Widget, *, sidebar_width: Optional[float] = None,
                 sidebar_limits: Optional[Tuple[float, float]] = None, **options: Any) -> None:
        super().__init__(api.uikit_split_view_new(sidebar._h, detail._h), **options)
        adopt(sidebar)
        adopt(detail)
        self.sidebar, self.detail = sidebar, detail
        if sidebar_width is not None:
            check(api.uikit_split_view_set_sidebar_width(self._h, float(sidebar_width)))
        if sidebar_limits is not None:
            check(api.uikit_split_view_set_sidebar_limits(self._h, float(sidebar_limits[0]), float(sidebar_limits[1])))

    def set_detail(self, detail: Widget) -> None:
        check(api.uikit_split_view_set_detail(self._h, detail._h))
        adopt(detail)
        self.detail = detail

    def set_sidebar_visible(self, visible: bool) -> None:
        check(api.uikit_split_view_set_sidebar_visible(self._h, bool(visible)))
