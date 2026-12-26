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
