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
