"""PulsarUI — declarative, language-agnostic UI for Pulsar OS.

The native ``pulsar-ui`` runtime renders with Forma's Liquid Glass widgets. This
module only speaks its newline-delimited JSON protocol, so the exact same API
can be reproduced in any language (see PROTOCOL.md).

    from pulsarui import App, VStack, Label, Button, Toggle, Section, Row

    app = App("Hello", width=560, height=380)
    state = {"wifi": True}

    def view():
        return VStack([
            Label("PulsarUI", font="largeTitle"),
            Label("The future of Pulsar OS", color="secondary"),
            Section("Settings", [
                Row("Wi-Fi", Toggle(state["wifi"], id="wifi")),
            ]),
            Button("Continue", id="close", role="prominent"),
        ], spacing=16, padding=(28, 32))

    @app.on("wifi")
    def _wifi(value):
        state["wifi"] = bool(value)

    app.run(view)
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import threading
from dataclasses import dataclass, field
from typing import Any, Callable, Iterable


def _frame(props: dict[str, Any], **kwargs: Any) -> dict[str, Any]:
    aliases = {
        "width": "width",
        "height": "height",
        "min_width": "minWidth",
        "min_height": "minHeight",
        "max_width": "maxWidth",
        "max_height": "maxHeight",
        "fill_width": "fillWidth",
        "fill_height": "fillHeight",
        "flex": "flex",
        "hidden": "hidden",
        "disabled": "disabled",
        "opacity": "opacity",
        "tooltip": "tooltip",
        "radius": "radius",
        "background": "background",
        "corner_radius": "radius",
    }
    glass = kwargs.pop("glass", None)
    if glass:
        props["background"] = "glassclear" if glass == "clear" else "glass"
    for key, wire in aliases.items():
        value = kwargs.pop(key, None)
        if value is not None:
            props[wire] = value
    padding = kwargs.pop("padding", None)
    if padding is not None:
        props["padding"] = list(padding) if isinstance(padding, tuple) else padding
    return props


class Node:
    """A declarative UI node. ``to_dict`` produces the wire representation."""

    type: str = "none"

    def __init__(self, **props: Any) -> None:
        self.props = props

    def to_dict(self) -> dict[str, Any]:
        return {"type": self.type, **self.props}


class VStack(Node):
    type = "vstack"

    def __init__(self, children: Iterable[Node] | Node = (), spacing: float = 8, align: str = "leading", **kwargs: Any):
        items = [children] if isinstance(children, Node) else children
        props: dict[str, Any] = {"spacing": spacing, "align": align, "children": [c.to_dict() for c in items]}
        super().__init__(**_frame(props, **kwargs))


class HStack(Node):
    type = "hstack"

    def __init__(self, children: Iterable[Node] | Node = (), spacing: float = 8, align: str = "center", **kwargs: Any):
        items = [children] if isinstance(children, Node) else children
        props: dict[str, Any] = {"spacing": spacing, "align": align, "children": [c.to_dict() for c in items]}
        super().__init__(**_frame(props, **kwargs))


class ZStack(Node):
    type = "zstack"

    def __init__(self, children: Iterable[Node] | Node = (), align: str = "center", **kwargs: Any):
        items = [children] if isinstance(children, Node) else children
        super().__init__(**_frame({"align": align, "children": [c.to_dict() for c in items]}, **kwargs))


class Scroll(Node):
    type = "scroll"

    def __init__(self, children: Iterable[Node] | Node = (), spacing: float = 8, axes: str = "vertical", **kwargs: Any):
        items = [children] if isinstance(children, Node) else children
        super().__init__(**_frame({"spacing": spacing, "axes": axes, "children": [c.to_dict() for c in items]}, **kwargs))


class Card(Node):
    type = "card"

    def __init__(self, children: Iterable[Node] | Node = (), spacing: float = 10, radius: float = 16,
                 material: str = "glass", inset: float = 14, **kwargs: Any):
        items = [children] if isinstance(children, Node) else children
        props = {"spacing": spacing, "radius": radius, "material": material, "inset": inset,
                 "children": [c.to_dict() for c in items]}
        super().__init__(**_frame(props, **kwargs))


class GlassCard(Card):
    """Container card rendered with Apple-grade Liquid Glass vibrancy and depth."""

    def __init__(self, children: Iterable[Node] | Node = (), spacing: float = 10, radius: float = 16,
                 inset: float = 14, **kwargs: Any):
        super().__init__(children=children, spacing=spacing, radius=radius, material="glass", inset=inset, **kwargs)


class LiquidGlassBar(HStack):
    """Floating navigation or action bar with Apple Liquid Glass translucency and pill shape."""

    def __init__(self, children: Iterable[Node] | Node = (), spacing: float = 12, padding: Any = (8, 18),
                 radius: float = 24, **kwargs: Any):
        super().__init__(children=children, spacing=spacing, padding=padding, radius=radius,
                         background="glass", align="center", **kwargs)


class Label(Node):
    type = "label"

    def __init__(self, text: str, font: str = "body", color: str = "primary", align: str | None = None,
                 lines: int | None = None, **kwargs: Any):
        props: dict[str, Any] = {"text": text, "font": font, "color": color}
        if align is not None:
            props["align"] = align
        if lines is not None:
            props["lines"] = lines
        super().__init__(**_frame(props, **kwargs))


class Button(Node):
    type = "button"

    def __init__(self, text: str = "", id: str | None = None, role: str = "default", icon: str | None = None,
                 **kwargs: Any):
        props: dict[str, Any] = {"text": text, "role": role}
        if id is not None:
            props["id"] = id
        if icon is not None:
            props["icon"] = icon
        super().__init__(**_frame(props, **kwargs))


class GlassButton(Button):
    """Interactive button rendered with modern Liquid Glass specular style."""

    def __init__(self, text: str = "", id: str | None = None, icon: str | None = None, **kwargs: Any):
        super().__init__(text=text, id=id, role="glass", icon=icon, **kwargs)


class BackButton(Button):
    """Liquid Glass back navigation button (chevron left)."""

    def __init__(self, text: str = "", id: str = "back", **kwargs: Any):
        super().__init__(text=text, id=id, role="back", icon="chevron-left", **kwargs)


class ForwardButton(Button):
    """Liquid Glass forward navigation button (chevron right)."""

    def __init__(self, text: str = "", id: str = "forward", **kwargs: Any):
        super().__init__(text=text, id=id, role="forward", icon="chevron-right", **kwargs)


class NavButtons(HStack):
    """Pair of Back and Forward Liquid Glass navigation buttons."""

    def __init__(self, back_id: str = "back", forward_id: str = "forward",
                 can_go_back: bool = True, can_go_forward: bool = True,
                 spacing: float = 6, **kwargs: Any):
        back_btn = BackButton(id=back_id, disabled=not can_go_back)
        fwd_btn = ForwardButton(id=forward_id, disabled=not can_go_forward)
        super().__init__(children=[back_btn, fwd_btn], spacing=spacing, **kwargs)


class NavigationButtons(NavButtons):
    """Alias for NavButtons."""
    pass


class Toggle(Node):
    type = "toggle"

    def __init__(self, value: bool = False, label: str = "", id: str | None = None, **kwargs: Any):
        props: dict[str, Any] = {"value": bool(value), "label": label}
        if id is not None:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class Slider(Node):
    type = "slider"

    def __init__(self, value: float = 0.5, id: str | None = None, min: float = 0.0, max: float = 1.0,
                 step: float | None = None, **kwargs: Any):
        props: dict[str, Any] = {"value": value, "min": min, "max": max}
        if step is not None:
            props["step"] = step
        if id is not None:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class TextField(Node):
    type = "textfield"

    def __init__(self, value: str = "", placeholder: str = "", id: str | None = None, secure: bool = False,
                 search: bool = False, **kwargs: Any):
        props: dict[str, Any] = {"value": value, "placeholder": placeholder, "secure": secure}
        if id is not None:
            props["id"] = id
        if search:
            props["type"] = "searchfield"
        super().__init__(**_frame(props, **kwargs))

    def to_dict(self) -> dict[str, Any]:
        data = super().to_dict()
        if data.get("type") == "searchfield":
            data["type"] = "searchfield"
        return data


class Icon(Node):
    type = "icon"

    def __init__(self, name: str, size: float = 20, color: str = "secondary", **kwargs: Any):
        super().__init__(**_frame({"name": name, "size": size, "color": color}, **kwargs))


class Spacer(Node):
    type = "spacer"

    def __init__(self, min: float = 0, **kwargs: Any):
        super().__init__(**_frame({"min": min}, **kwargs))


class Divider(Node):
    type = "divider"


@dataclass
class Row:
    title: str
    control: Node
    subtitle: str = ""

    def to_dict(self) -> dict[str, Any]:
        data: dict[str, Any] = {"title": self.title, "control": self.control.to_dict()}
        if self.subtitle:
            data["subtitle"] = self.subtitle
        return data


class Section(Node):
    type = "section"

    def __init__(self, title: str = "", rows: Iterable[Row] = (), **kwargs: Any):
        super().__init__(**_frame({"title": title, "rows": [r.to_dict() for r in rows]}, **kwargs))


class Group(Node):
    type = "group"

    def __init__(self, children: Iterable[Node] = (), spacing: float = 8, **kwargs: Any):
        super().__init__(**_frame({"spacing": spacing, "children": [c.to_dict() for c in children]}, **kwargs))


class Form(Node):
    type = "form"

    def __init__(self, children: Iterable[Node] = (), spacing: float = 16, **kwargs: Any):
        super().__init__(**_frame({"spacing": spacing, "children": [c.to_dict() for c in children]}, **kwargs))


class LazyVStack(VStack):
    type = "lazyvstack"


class LazyHStack(HStack):
    type = "lazyhstack"


class Grid(Node):
    type = "grid"

    def __init__(self, children: Iterable[Node] = (), columns: int = 2, spacing: float = 10, **kwargs: Any):
        super().__init__(**_frame({"columns": columns, "spacing": spacing,
                                   "children": [c.to_dict() for c in children]}, **kwargs))


class ListView(Node):
    """SwiftUI List: pass Nodes, or dicts with title/subtitle/icon/value/id/chevron."""

    type = "list"

    def __init__(self, rows: Iterable[Node | dict[str, Any]] = (), title: str = "", **kwargs: Any):
        data = [r.to_dict() if isinstance(r, Node) else dict(r) for r in rows]
        props: dict[str, Any] = {"rows": data}
        if title:
            props["title"] = title
        super().__init__(**_frame(props, **kwargs))


List = ListView


def _content(node: Node) -> dict[str, Any]:
    return node.to_dict()


class NavigationLink(Node):
    type = "navigationlink"

    def __init__(self, text: str, id: str, icon: str | None = None, value: str | None = None, **kwargs: Any):
        props: dict[str, Any] = {"text": text, "id": id}
        if icon:
            props["icon"] = icon
        if value is not None:
            props["value"] = value
        super().__init__(**_frame(props, **kwargs))


class NavigationStack(Node):
    type = "navigationstack"

    def __init__(self, children: Iterable[Node] = (), title: str = "", spacing: float = 12,
                 show_back: bool = False, back_id: str = "back", **kwargs: Any):
        props: dict[str, Any] = {"spacing": spacing, "children": [c.to_dict() for c in children]}
        if title:
            props["title"] = title
        if show_back:
            props["showBack"] = True
            props["backId"] = back_id
        super().__init__(**_frame(props, **kwargs))


@dataclass
class SidebarItem:
    title: str
    id: str = ""
    icon: str | None = None
    subtitle: str = ""
    badge: str = ""
    header: bool = False

    def to_dict(self) -> dict[str, Any]:
        data: dict[str, Any] = {"title": self.title}
        if self.header:
            data["header"] = True
            return data
        data["id"] = self.id or self.title
        if self.icon:
            data["icon"] = self.icon
        if self.subtitle:
            data["subtitle"] = self.subtitle
        if self.badge:
            data["badge"] = self.badge
        return data


class Sidebar(Node):
    type = "sidebar"

    def __init__(self, items: Iterable[SidebarItem] = (), selection: str = "", id: str | None = None,
                 glass: bool = True, **kwargs: Any):
        props: dict[str, Any] = {"items": [i.to_dict() for i in items], "glass": bool(glass)}
        if selection:
            props["selection"] = selection
        if id:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class NavigationSplitView(Node):
    type = "split"

    def __init__(self, sidebar: Node, detail: Node, sidebar_width: float = 220,
                 glass: bool = True, **kwargs: Any):
        props = {"sidebar": sidebar.to_dict(), "detail": detail.to_dict(),
                 "sidebarWidth": sidebar_width, "glass": bool(glass)}
        super().__init__(**_frame(props, **kwargs))


class TabView(Node):
    type = "tabs"

    def __init__(self, tabs: Iterable[tuple[str, Node]], selected: int = 0, id: str | None = None,
                 **kwargs: Any):
        props: dict[str, Any] = {
            "tabs": [{"title": title, "content": content.to_dict()} for title, content in tabs],
            "selected": selected,
        }
        if id:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class Picker(Node):
    type = "picker"

    def __init__(self, options: Iterable[str | dict[str, Any]], value: str | None = None,
                 selected: int = 0, id: str | None = None, style: str = "segmented", **kwargs: Any):
        props: dict[str, Any] = {"options": list(options), "selected": selected, "style": style}
        if value is not None:
            props["value"] = value
        if id:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class Checkbox(Node):
    type = "checkbox"

    def __init__(self, label: str = "", value: bool = False, id: str | None = None, **kwargs: Any):
        props: dict[str, Any] = {"label": label, "value": bool(value)}
        if id:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class Stepper(Node):
    type = "stepper"

    def __init__(self, label: str = "", value: float = 0, step: float = 1, min: float | None = None,
                 max: float | None = None, id: str | None = None, **kwargs: Any):
        props: dict[str, Any] = {"label": label, "value": value, "step": step}
        if min is not None:
            props["min"] = min
        if max is not None:
            props["max"] = max
        if id:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class DisclosureGroup(Node):
    type = "disclosuregroup"

    def __init__(self, label: str, children: Iterable[Node] = (), expanded: bool = False,
                 id: str | None = None, spacing: float = 8, **kwargs: Any):
        props: dict[str, Any] = {"label": label, "expanded": bool(expanded), "spacing": spacing,
                                 "children": [c.to_dict() for c in children]}
        if id:
            props["id"] = id
        super().__init__(**_frame(props, **kwargs))


class LabeledContent(Node):
    type = "labeledcontent"

    def __init__(self, label: str, content: Node, **kwargs: Any):
        super().__init__(**_frame({"label": label, "content": content.to_dict()}, **kwargs))


class ProgressView(Node):
    type = "progress"

    def __init__(self, value: float | None = None, style: str = "bar", **kwargs: Any):
        props: dict[str, Any] = {"style": style}
        if value is not None:
            props["value"] = value
        super().__init__(**_frame(props, **kwargs))


class Gauge(Node):
    type = "gauge"

    def __init__(self, label: str, value: float, **kwargs: Any):
        super().__init__(**_frame({"label": label, "value": value}, **kwargs))


class Shape(Node):
    type = "shape"

    def __init__(self, kind: str = "rounded", fill: str = "accent", stroke: str | None = None,
                 stroke_width: float = 1.5, gradient: tuple[str, str] | None = None, **kwargs: Any):
        props: dict[str, Any] = {"shape": kind, "fill": fill, "strokeWidth": stroke_width}
        if stroke:
            props["stroke"] = stroke
        if gradient:
            props["gradient"] = list(gradient)
        super().__init__(**_frame(props, **kwargs))


@dataclass
class MenuItem:
    title: str
    id: str = ""
    icon: str | None = None
    disabled: bool = False
    checked: bool = False
    destructive: bool = False
    separator: bool = False
    items: Iterable["MenuItem"] = field(default_factory=tuple)

    def to_dict(self) -> dict[str, Any]:
        if self.separator:
            return {"separator": True}
        data: dict[str, Any] = {"title": self.title}
        if self.id:
            data["id"] = self.id
        if self.icon:
            data["icon"] = self.icon
        if self.disabled:
            data["disabled"] = True
        if self.checked:
            data["checked"] = True
        if self.destructive:
            data["destructive"] = True
        if self.items:
            data["items"] = [i.to_dict() for i in self.items]
        return data


class Menu(Node):
    type = "menu"

    def __init__(self, label: str, items: Iterable[MenuItem], icon: str | None = None,
                 borderless: bool = False, **kwargs: Any):
        props: dict[str, Any] = {"label": label, "items": [i.to_dict() for i in items]}
        if icon:
            props["icon"] = icon
        if borderless:
            props["borderless"] = True
        super().__init__(**_frame(props, **kwargs))


class Image(Node):
    type = "image"

    def __init__(self, path: str = "", system_name: str | None = None, **kwargs: Any):
        props: dict[str, Any] = {"path": path}
        if system_name:
            props["systemName"] = system_name
        super().__init__(**_frame(props, **kwargs))


Text = Label


EventHandler = Callable[[Any], Any]


class App:
    """Owns the native runtime process and the event loop."""

    def __init__(self, title: str = "PulsarUI", width: int = 820, height: int = 560,
                 executable: str | None = None, auto_render: bool = True) -> None:
        exe = executable or shutil.which("pulsar-ui") or "pulsar-ui"
        self._proc = subprocess.Popen(
            [exe],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        self.title = title
        self.width = width
        self.height = height
        self.auto_render = auto_render
        self._view: Callable[[], Node] | None = None
        self._handlers: dict[str, list[EventHandler]] = {}
        self._closed = False
        self._lock = threading.Lock()
        self._read_ready()

    # -- protocol plumbing -------------------------------------------------
    def _send(self, message: dict[str, Any]) -> None:
        with self._lock:
            if self._proc.stdin is None or self._closed:
                return
            self._proc.stdin.write(json.dumps(message, separators=(",", ":")) + "\n")
            self._proc.stdin.flush()

    def after(self, delay: float, fn: Callable[..., Any], *args: Any, **kwargs: Any) -> threading.Timer:
        """Schedule a function to run after delay seconds, triggering auto-render if enabled."""
        def _wrapper() -> None:
            if not self._closed:
                fn(*args, **kwargs)
                if self.auto_render:
                    self.render()

        timer = threading.Timer(delay, _wrapper)
        timer.daemon = True
        timer.start()
        return timer

    def async_call(self, fn: Callable[[], Any], on_done: Callable[[Any], None] | None = None) -> threading.Thread:
        """Run a task in a background thread and deliver result to UI callback."""
        def _worker() -> None:
            res = None
            try:
                res = fn()
            except Exception as e:
                res = e
            if on_done and not self._closed:
                on_done(res)
                if self.auto_render:
                    self.render()

        t = threading.Thread(target=_worker, daemon=True)
        t.start()
        return t

    def _read_ready(self) -> None:
        if self._proc.stdout is None:
            return
        line = self._proc.stdout.readline()
        try:
            message = json.loads(line)
        except json.JSONDecodeError:
            return
        if message.get("type") != "ready":
            raise RuntimeError(f"unexpected PulsarUI greeting: {line!r}")

    def on(self, event_id: str) -> Callable[[EventHandler], EventHandler]:
        """Register a handler for a widget id: ``@app.on("save")``."""

        def register(fn: EventHandler) -> EventHandler:
            self._handlers.setdefault(event_id, []).append(fn)
            return fn

        return register

    def render(self, view: Callable[[], Node] | None = None) -> None:
        if view is not None:
            self._view = view
        if self._view is None:
            return
        self._send({
            "type": "render",
            "window": {"title": self.title, "width": self.width, "height": self.height},
            "body": self._view().to_dict(),
        })

    def close(self) -> None:
        self._send({"type": "quit"})
        self._closed = True

    def run(self, view: Callable[[], Node]) -> int:
        """Render ``view`` and block until the window closes."""
        self._view = view
        self.render()
        assert self._proc.stdout is not None
        for line in self._proc.stdout:
            line = line.strip()
            if not line:
                continue
            try:
                message = json.loads(line)
            except json.JSONDecodeError:
                continue
            kind = message.get("type")
            if kind == "closed":
                break
            if kind != "event":
                continue
            handlers = self._handlers.get(message.get("id", ""), [])
            for handler in handlers:
                handler(message.get("value"))
            if self.auto_render and not self._closed:
                self.render()
        return self._proc.wait()

    def __enter__(self) -> "App":
        return self

    def __exit__(self, *exc: object) -> None:
        if not self._closed:
            self.close()


def run(view: Callable[[], Node], title: str = "PulsarUI", width: int = 820, height: int = 560) -> int:
    """Convenience one-liner: ``run(lambda: VStack([...]))``."""
    app = App(title=title, width=width, height=height)
    try:
        return app.run(view)
    finally:
        app.close()


__all__ = [
    "App", "run", "Node", "VStack", "HStack", "ZStack", "Scroll", "Card", "GlassCard", "LiquidGlassBar",
    "Label", "Text", "Button", "GlassButton", "BackButton", "ForwardButton", "NavButtons", "NavigationButtons",
    "Toggle", "Slider", "TextField", "Icon", "Image", "Spacer", "Divider", "Section",
    "Row", "Group", "Form", "LazyVStack", "LazyHStack", "Grid", "ListView", "List",
    "NavigationLink", "NavigationStack", "NavigationSplitView", "Sidebar", "SidebarItem",
    "TabView", "Picker", "Checkbox", "Stepper", "DisclosureGroup", "LabeledContent",
    "ProgressView", "Gauge", "Shape", "Menu", "MenuItem",
]


if __name__ == "__main__":
    raise SystemExit("Use `pulsarui your_app.py` or import pulsarui from your app.")
