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
