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
