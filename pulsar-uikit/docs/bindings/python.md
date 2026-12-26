# Python

The package `pulsar_uikit` is pure Python over `ctypes`. There is nothing to compile: it loads `libuikit_c.so.1`, which
the `pulsar-uikit` system package installs. It is typed (`py.typed`) and needs Python 3.9 or newer.

```sh
python3 -c "import pulsar_uikit; print(pulsar_uikit.library_version())"
```

Until the distribution packages exist, use it from the source tree (`PYTHONPATH=bindings/python`) or
`pip install bindings/python` into a virtual environment. If the library is not in the system paths, point at it:
`UIKIT_C_LIBRARY=/path/to/libuikit_c.so.1`; when set, that path is the only one tried, so a typo is reported rather
than silently falling back to another copy.

## Hello World

<!-- example: bindings/python/examples/hello.py -->
```python
"""Hello, Pulsar: the smallest app. Run: python hello.py"""
from types import SimpleNamespace

from pulsar_uikit import App, Button, Label, TextStyle, VStack


def build(app: App) -> SimpleNamespace:
    """Builds the UI (separate from main() so the tests can drive it)."""
    with app.window("Hello", 360, 200) as window:
        with VStack(spacing=12, padding=24):
            title = Label("Hello, Pulsar", style=TextStyle.TITLE1)
            quit_button = Button("Quit", prominent=True, on_click=app.quit)
    return SimpleNamespace(window=window, title=title, quit_button=quit_button)


def main() -> int:
    with App("example-hello", "es.example.Hello") as app:
        build(app)
        return app.run()


if __name__ == "__main__":
    raise SystemExit(main())
```

Widgets created inside a `with` block are added to it, and the first one inside `with app.window(...)` becomes the
window's content. Keyword arguments are modifiers: `padding=24`, `width=180`, `fill="x"`, `tooltip=...`, `enabled=False`.

## Callbacks are decorators

<!-- example: bindings/python/examples/counter.py -->
```python
"""A counter: callbacks as decorators, updating a label from a handler. Run: python counter.py"""
from types import SimpleNamespace

from pulsar_uikit import App, Button, HStack, Icon, Label, Spacer, TextStyle, VStack


def build(app: App) -> SimpleNamespace:
    count = 0
    with app.window("Counter", 320, 220) as window:
        with VStack(spacing=16, padding=24, align=("center", "center")):
            label = Label("0", style=TextStyle.LARGE_TITLE, verbatim=True)
            with HStack(spacing=8):
                minus = Button("Subtract", icon=Icon.MINUS)
                plus = Button("Add", icon=Icon.PLUS, prominent=True)
            reset = Button("Reset", tooltip="Back to zero")

    def show() -> None:
        label.text = str(count)
        reset.enabled = count != 0

    @plus.on_click
    def _add() -> None:
        nonlocal count
        count += 1
        show()

    @minus.on_click
    def _subtract() -> None:
        nonlocal count
        count -= 1
        show()

    @reset.on_click
    def _reset() -> None:
        nonlocal count
        count = 0
        show()

    show()
    return SimpleNamespace(window=window, label=label, plus=plus, minus=minus, reset=reset)


def main() -> int:
    with App("example-counter", "es.example.Counter") as app:
        build(app)
        return app.run()


if __name__ == "__main__":
    raise SystemExit(main())
```

`@button.on_click`, `@toggle.on_change`, `@slider.on_change`, `@field.on_submit`, `@sidebar.on_select`,
`@state.on_change` register a handler and return it unchanged. A handler may also be given when the widget is made
(`Button("Quit", on_click=app.quit)`). An exception in a handler never crosses into C: it is passed to the handler
set with `set_exception_handler()` (by default the traceback is printed) and the UI keeps running.

## State shared by several widgets

<!-- example: bindings/python/examples/form.py -->
```python
"""A Settings-style form: toggles, a slider, a text field, a picker, all sharing State. Run: python form.py"""
from types import SimpleNamespace

from pulsar_uikit import (App, Checkbox, Form, Icon, IconView, Label, Picker, ProgressBar, Row, Section, SegmentedControl,
                          Slider, State, TextField, TextStyle, Toggle, VStack)


def build(app: App) -> SimpleNamespace:
    wifi = State(True)
    volume = State(0.4)
    name = State("Pulsar laptop")
    theme = State(0)  # index of the picker

    @theme.on_change
    def _apply_theme(index: int) -> None:
        app.appearance = ("system", "light", "dark")[index]

    with app.window("Settings", 520, 640) as window:
        with VStack(spacing=18, padding=24):
            Label("Settings", style=TextStyle.TITLE1)
            with Form():
                with Section("Network", footer="Known networks are joined automatically."):
                    wifi_toggle = Toggle(bind=wifi)
                    Row("Wi-Fi", wifi_toggle)
                    Row("Ask to join networks", Checkbox(checked=True), subtitle="Notify when no known network is available")
                with Section("Sound"):
                    volume_slider = Slider(bind=volume, width=180)
                    Row("Volume", volume_slider)
                    level = ProgressBar(volume.value)
                    Row("Level", level)
                with Section("General"):
                    field = TextField("Computer name", bind=name, width=200)
                    Row("Name", field)
                    picker = Picker(["Automatic", "Light", "Dark"], bind=theme)
                    Row("Appearance", picker)
                    Row("Sidebar size", SegmentedControl(["Small", "Medium", "Large"], 1))
            summary = Label("", style=TextStyle.FOOTNOTE, verbatim=True)

    def refresh(_value: object = None) -> None:
        summary.text = f"{name.value}: Wi-Fi {'on' if wifi.value else 'off'}, volume {round(volume.value * 100)}%"
        level.value = volume.value

    for state in (wifi, volume, name):
        state.observe(refresh)
    refresh()
    # a bool state can also drive "enabled": the slider is only usable while Wi-Fi is on
    volume_slider.bind_enabled(wifi)
    return SimpleNamespace(window=window, wifi=wifi, volume=volume, name=name, theme=theme, toggle=wifi_toggle,
                           slider=volume_slider, field=field, picker=picker, summary=summary, level=level)


def main() -> int:
    with App("example-form", "es.example.Form") as app:
        build(app)
        return app.run()


if __name__ == "__main__":
    raise SystemExit(main())
```

`State` holds a `bool`, `int`, `float` or `str`; `bind=state` ties a control to it. `state.observe(fn)` runs `fn(value)`
on every change, `state.value = x` sets it, and `widget.bind_enabled(state)` / `bind_visible(state)` drive
availability.

## A list with a detail pane

<!-- example: bindings/python/examples/list.py -->
```python
"""A list with a detail pane (Sidebar + SplitView) that grows at run time. Run: python list.py"""
from types import SimpleNamespace

from pulsar_uikit import (App, Button, HStack, Icon, Label, Sidebar, SidebarHeader, SidebarItem, SplitView, TextField,
                          TextStyle, VStack)


def build(app: App) -> SimpleNamespace:
    fruits = {"apple": "Crisp and sweet.", "pear": "Soft and juicy.", "plum": "Tart skin, sweet flesh."}

    def items() -> list:
        return [SidebarHeader("Fruit")] + [SidebarItem(name, name.title(), Icon.STAR) for name in fruits]

    with app.window("Fruit", 640, 420) as window:
        with VStack(spacing=12, padding=24) as detail:
            title = Label("", style=TextStyle.TITLE1, verbatim=True)
            text = Label("", verbatim=True)
            with HStack(spacing=8):
                field = TextField("New fruit", fill="x")
                add = Button("Add", prominent=True)
        sidebar = Sidebar(items(), selected="apple")
        SplitView(sidebar, detail, sidebar_width=200)

    def show(item_id: str) -> None:
        title.text = item_id.title()
        text.text = fruits.get(item_id, "")

    sidebar.on_select(show)
    show("apple")

    @add.on_click
    def _add() -> None:
        name = field.text.strip().lower()
        if name and name not in fruits:
            fruits[name] = "Added just now."
            sidebar.set_items(items())
            sidebar.selected = name
            show(name)
            field.text = ""

    return SimpleNamespace(window=window, sidebar=sidebar, title=title, text=text, field=field, add=add, fruits=fruits)


def main() -> int:
    with App("example-list", "es.example.List") as app:
        build(app)
        return app.run()


if __name__ == "__main__":
    raise SystemExit(main())
```

## Threads

Everything runs on the thread that created the `App`. From another thread use `pulsar_uikit.post(fn)`, which runs `fn`
on the UI thread. Touching a widget from a worker thread raises `WrongThreadError`.

```python
threading.Thread(target=lambda: pulsar_uikit.post(lambda: setattr(label, "text", "done"))).start()
```

## Errors

All exceptions derive from `UikitError` (which carries the `status` code):

| Exception | When |
|---|---|
| `LibraryNotFoundError` | `libuikit_c` was not found, or the file is not libuikit_c. The message lists what was tried and how to fix it. |
| `AbiMismatchError` | The library's C ABI is not compatible with the package. |
| `NoDisplayError` | No `DISPLAY` / `WAYLAND_DISPLAY`: the app cannot open windows. |
| `NoAppError`, `ClosedError` | The `App` or the widget no longer exists. |
| `WrongThreadError` | A UI call from a thread that is not the UI thread. |
| `InvalidArgumentError` (a `ValueError`), `UikitTypeError` (a `TypeError`) | A bad argument, or the wrong kind of widget. |

## Lifetime

`App` is a context manager: leaving the block frees the toolkit and every pending callback, and widget objects that
outlive it raise `NoAppError`. Python objects own nothing that the window does not already share, so a variable going
out of scope never closes a window. `App` can be created once per process at a time, and `app.run()` once per process.

## Settings, theme, jelly, translations, dialogs

```python
app.settings["editor.font_size"] = 14          # persisted under ~/.config/uikit/<name>/
app.appearance = "dark"                         # "system" | "light" | "dark"
app.accent = "#0A84FF"
pulsar_uikit.jelly.intensity = 1.25             # 0 .. 1.5; reduce-motion still wins
label = Label(tr("Open"))                       # widgets also translate their own text
app.dialog("Delete?", "This cannot be undone.", ["Cancel", "Delete"], default=0, destructive=1, on_done=handler)
app.open_files(on_done, filters=[("Images", "png;jpg")])
```

## Tests

`bindings/python/tests` starts a real UI inside an isolated session (a private Xvfb, its own D-Bus session and a fake
`HOME`, so the user's desktop and settings are never touched) and drives it with `send_key` / `send_text` / `click`.
Each scenario runs in its own process, because the toolkit allows one event loop per process.

```sh
cd bindings/python && UIKIT_C_LIBRARY=<build>/src/capi/libuikit_c.so.1 python -m pytest tests
```
