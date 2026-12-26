"""UI scenarios. Each `scenario_<name>(app)` builds a UI and returns a function that checks it once the loop runs.

They run one per process (an App can only be run once) inside a private Xvfb session, started by test_ui.py through
scenario_runner.py.
"""
from __future__ import annotations

import gc
import threading

import pulsar_uikit as ui
from pulsar_uikit import _callbacks


def scenario_hello(app):
    import hello

    w = hello.build(app)

    def check():
        assert w.title.text == "Hello, Pulsar"
        assert w.window.title == "Hello"
        assert w.window.is_open
        w.title.text = "Changed"
        assert w.title.text == "Changed"
        assert w.title.kind == ui.WidgetKind.LABEL
        assert w.quit_button.kind == ui.WidgetKind.BUTTON
        w.quit_button.click()  # on_click=app.quit

    return check


def scenario_counter(app):
    import counter

    w = counter.build(app)

    def check():
        assert w.label.text == "0"
        assert not w.reset.enabled  # nothing to reset yet
        for _ in range(3):
            w.plus.click()
        assert w.label.text == "3"
        assert w.reset.enabled
        w.minus.click()
        assert w.label.text == "2"
        w.reset.click()
        assert w.label.text == "0"

    return check


def scenario_form(app):
    import form

    w = form.build(app)

    def check():
        # the toggle is bound to a state: a user action (space bar) writes into it, and the slider's enabled state follows
        assert w.wifi.value is True
        assert w.toggle.on is True
        w.toggle.send_key(ui.Key.SPACE)
        assert w.toggle.on is False and w.wifi.value is False
        assert "Wi-Fi off" in w.summary.text
        w.wifi.value = True  # code -> widget
        assert w.toggle.on is True
        # slider <-> state <-> progress
        w.slider.send_key(ui.Key.RIGHT)
        assert w.volume.value > 0.4
        assert abs(w.level.value - w.volume.value) < 1e-6
        w.volume.value = 0.9
        assert abs(w.slider.value - 0.9) < 1e-6
        assert "90%" in w.summary.text
        # text field <-> state
        w.field.text = "Studio"
        w.field.send_text("!")  # typing
        assert w.name.value == "Studio!"
        assert w.summary.text.startswith("Studio!:")
        # picker -> theme state -> app appearance
        w.theme.value = 2
        assert w.picker.selected == 2
        assert app.appearance == ui.AppearanceMode.DARK
        w.picker.selected = 1
        assert w.picker.selected == 1

    return check


def scenario_list(app):
    import list as list_example  # noqa: A004 (the example is called list.py)

    w = list_example.build(app)

    def check():
        assert w.title.text == "Apple"
        w.sidebar.selected = "plum"
        assert w.sidebar.selected == "plum"
        w.field.send_text("Fig")
        w.add.click()
        assert "fig" in w.fruits
        assert w.sidebar.selected == "fig"
        assert w.title.text == "Fig"
        assert w.field.text == ""

    return check


def scenario_callbacks(app):
    """Exceptions in callbacks are reported (not fatal); decorators work; callbacks are released with the app."""
    errors: list = []
    ui.set_exception_handler(errors.append)
    with app.window("Callbacks", 300, 200) as window:
        with ui.VStack(padding=16):
            button = ui.Button("Boom")
            toggle = ui.Toggle("t")
            slider = ui.Slider(0.5)
            field = ui.TextField("f")
            seg = ui.SegmentedControl(["a", "b", "c"])
    seen = {}

    @button.on_click
    def _boom():
        raise ValueError("boom")

    @toggle.on_change
    def _t(v):
        seen["toggle"] = v

    @slider.on_change
    def _s(v):
        seen["slider"] = v

    @field.on_submit
    def _f(text):
        seen["submit"] = text

    seg.on_change(lambda i: seen.__setitem__("seg", i))
    closed = []
    window.on_closed(lambda: closed.append(True))

    def check():
        button.click()
        assert len(errors) == 1 and isinstance(errors[0], ValueError)
        toggle.send_key(ui.Key.SPACE)
        assert seen["toggle"] is True
        slider.send_key(ui.Key.LEFT)
        assert seen["slider"] < 0.5
        field.send_text("hi")
        field.send_key(ui.Key.ENTER)
        assert seen["submit"] == "hi"
        seg.send_key(ui.Key.RIGHT)
        assert seen["seg"] == 1
        assert _callbacks.live_callbacks() > 0
        window.close()
        assert not window.is_open

    def after_run():
        assert closed == [True]

    check.after_run = after_run
    return check


def scenario_threads(app):
    label = ui.Label("x")
    results = {}

    def worker():
        try:
            label.text = "from thread"
        except ui.WrongThreadError as exc:
            results["error"] = exc
        ui.post(lambda: results.setdefault("posted_on", threading.get_ident()))

    t = threading.Thread(target=worker)
    ui_thread = threading.get_ident()
    with app.window("Threads", 200, 100):
        ui.VStack(label)
    t.start()
    t.join()

    def check():
        assert isinstance(results.get("error"), ui.WrongThreadError)
        assert results.get("posted_on") == ui_thread, "post() must run the callback on the UI thread"
        assert label.text == "x"

    return check


def scenario_app(app):
    """Theme, settings, jelly, i18n, dialogs, menus and popovers through the Python API."""
    with app.window("App", 400, 300) as window:
        with ui.VStack(padding=16, spacing=8):
            icon = ui.IconView(ui.Icon.GEAR, 24, foreground="#0A84FF")
            anchor = ui.Button("Menu anchor")
            menu = ui.Menu()
            hits = []
            menu.add("Copy", lambda: hits.append("copy"), icon=ui.Icon.DOC_ON_DOC, shortcut="Ctrl+C", checked=True)
            menu.separator()
            sub = ui.Menu()
            sub.add("Inner")
            menu.submenu("More", sub)

            @menu.item("Delete", destructive=True)
            def _delete():
                hits.append("delete")

            ui.MenuButton("Actions", menu, icon=ui.Icon.ELLIPSIS)
            pop_content = ui.Label("Popover")
            pop = ui.Popover(pop_content)
            progress = ui.ProgressBar()
            spinner = ui.ProgressBar(spinner=True)
            ui.Divider()
            ui.Spacer(4)

    def check():
        assert icon.kind == ui.WidgetKind.ICON
        assert progress.value is None
        progress.value = 0.25
        assert progress.value == 0.25
        progress.value = None
        assert progress.value is None
        assert spinner.kind == ui.WidgetKind.PROGRESS
        # theme
        app.appearance = "dark"
        assert app.appearance == ui.AppearanceMode.DARK and app.is_dark
        app.appearance = ui.AppearanceMode.LIGHT
        assert not app.is_dark
        app.accent = "#FF0080"
        assert app.accent == "#FF0080"
        assert ("Blue", "#0088FF") in app.accent_choices() or len(app.accent_choices()) == 8
        # settings
        app.settings["pytest.number"] = 7
        app.settings["pytest.flag"] = True
        app.settings["pytest.text"] = "ñ"
        assert app.settings.get("pytest.number", 0) == 7
        assert app.settings.get("pytest.flag", False) is True
        assert app.settings["pytest.text"] == "ñ"
        assert "pytest.number" in app.settings and "pytest.nope" not in app.settings
        del app.settings["pytest.number"]
        assert "pytest.number" not in app.settings
        # jelly
        ui.jelly.enabled = False
        assert not ui.jelly.enabled and not ui.jelly.active
        ui.jelly.enabled = True
        ui.jelly.intensity = 1.25
        assert abs(ui.jelly.intensity - 1.25) < 1e-6
        try:
            ui.jelly.intensity = 9
        except ui.InvalidArgumentError:
            pass
        else:
            raise AssertionError("intensity 9 should be rejected")
        icon.jelly = False
        assert icon.jelly is False
        # i18n
        assert ui.tr("Open") == "Open"
        assert ui.ntr("%d file", "%d files", 2) == "%d files"
        # windows
        window.title = "Renamed"
        assert window.title == "Renamed"
        w, h = window.size
        assert w > 100 and h > 100
        # dialog and pickers are accepted (they cannot be answered in a test)
        app.dialog("Delete?", "This cannot be undone.", ["Cancel", "Delete"], default=0, destructive=1, on_done=lambda i: None)
        # errors
        try:
            app.window("x").content = None  # type: ignore[assignment]
        except AttributeError:
            pass
        try:
            ui.Slider(0.5).value = "nope"  # type: ignore[assignment]
        except ValueError:
            pass
        try:
            ui.VStack().add(ui.Label("a")).add(None)  # type: ignore[arg-type]
        except AttributeError:
            pass

    return check


def scenario_lifecycle(app):
    """Releasing the app drops every callback and leaves wrappers inert, not dangling."""
    with app.window("Life", 200, 120) as window:
        with ui.VStack():
            label = ui.Label("x")
            button = ui.Button("b", on_click=lambda: None)
    state = ui.State("s")
    label.bind(state)
    before = _callbacks.live_callbacks()
    assert before >= 1

    def check():
        app.quit()

    def after_run():
        app.close()
        gc.collect()
        assert _callbacks.live_callbacks() == 0, f"{_callbacks.live_callbacks()} callbacks leaked"
        try:
            label.text = "late"
        except (ui.NoAppError, ui.ClosedError):
            pass
        else:
            raise AssertionError("a widget of a closed app must raise")
        try:
            ui.Label("new")
        except ui.NoAppError:
            pass
        else:
            raise AssertionError("creating widgets without an App must raise")

    check.after_run = after_run
    return check
