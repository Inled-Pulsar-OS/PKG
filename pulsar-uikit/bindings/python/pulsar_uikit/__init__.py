"""Python bindings for pulsar-uikit, the Liquid Glass UI toolkit of Pulsar OS.

A small, typed layer over the stable C API (libuikit_c) with ctypes: nothing to compile, nothing to install besides the
`pulsar-uikit` system package that provides ``libuikit_c.so.1``.

    from pulsar_uikit import App, VStack, Label, Button

    with App("hello", "org.example.Hello") as app:
        with app.window("Hello", 360, 200):
            with VStack(spacing=12, padding=24):
                Label("Hello, Pulsar")
                Button("Quit", prominent=True, on_click=app.quit)
        app.run()

Everything must run on the thread that created the `App` (the UI thread); `post()` is the only exception.
"""
from __future__ import annotations

from . import _generated as _g
from ._callbacks import set_exception_handler
from ._icons import Icon
from ._lib import abi_version, library_path, library_version, load as load_library
from .app import App, Settings, Window, add_domain, jelly, language, ntr, post, tr, trc
from .errors import (
    AbiMismatchError,
    ClosedError,
    InvalidArgumentError,
    LibraryNotFoundError,
    NoAppError,
    NoDisplayError,
    UikitError,
    UikitTypeError,
    WrongThreadError,
)
from .menus import Menu, MenuButton, Popover
from .state import State, Subscription
from .widgets import (
    Button,
    Checkbox,
    Container,
    Divider,
    Form,
    HStack,
    IconView,
    Image,
    Label,
    Picker,
    ProgressBar,
    Row,
    ScrollView,
    Section,
    SegmentedControl,
    Sidebar,
    SidebarHeader,
    SidebarItem,
    Slider,
    Spacer,
    SplitView,
    TextField,
    Toggle,
    Toolbar,
    VStack,
    Widget,
    ZStack,
)

# Enumerations of the C API under their Python names.
Status = _g.Status
AppearanceMode = _g.AppearanceMode
TextStyle = _g.TextStyle
LabelColor = _g.LabelColor
TextAlign = _g.TextAlign
FontWeight = _g.FontWeight
ButtonStyle = _g.ButtonStyle
ControlSize = _g.ControlSize
TextFieldStyle = _g.TextFieldStyle
ContentMode = _g.ContentMode
ScrollAxes = _g.ScrollAxes
PopupEdge = _g.PopupEdge
WidgetKind = _g.WidgetKind
Key = _g.Key
Modifiers = _g.Modifiers

__version__ = "0.5.0"

__all__ = [
    "AbiMismatchError", "App", "AppearanceMode", "Button", "ButtonStyle", "Checkbox", "ClosedError", "Container",
    "ContentMode", "ControlSize", "Divider", "Form", "FontWeight", "HStack", "Icon", "IconView", "Image",
    "InvalidArgumentError", "Key", "Label", "LabelColor", "LibraryNotFoundError", "Menu", "MenuButton", "Modifiers",
    "NoAppError", "NoDisplayError", "Picker", "Popover", "PopupEdge", "ProgressBar", "Row", "ScrollAxes", "ScrollView",
    "Section", "SegmentedControl", "Settings", "Sidebar", "SidebarHeader", "SidebarItem", "Slider", "Spacer",
    "SplitView", "State", "Status", "Subscription", "TextAlign", "TextField", "TextFieldStyle", "TextStyle", "Toggle",
    "Toolbar", "UikitError", "UikitTypeError", "VStack", "Widget", "WidgetKind", "Window", "WrongThreadError", "ZStack",
    "abi_version", "add_domain", "jelly", "language", "library_path", "library_version", "load_library", "ntr", "post",
    "set_exception_handler", "tr", "trc",
]
