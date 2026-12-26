"""Menus, menu buttons and popovers."""
from __future__ import annotations

from typing import Any, Callable, Optional

from . import _callbacks, _generated as g
from ._icons import Icon
from ._lib import api, check, created
from ._util import b
from .widgets import Widget, adopt


class Menu:
    """A list of items for a `MenuButton` (the button copies it, so you can reuse or drop the Menu afterwards).

        menu = Menu()
        menu.add("Copy", copy, icon=Icon.DOC_ON_DOC, shortcut="Ctrl+C")
        menu.separator()

        @menu.item("Delete", destructive=True)
        def delete(): ...
    """

    def __init__(self) -> None:
        self._h: Optional[int] = created(api.uikit_menu_new())
        self.count = 0

    def __del__(self) -> None:
        h, self._h = getattr(self, "_h", None), None
        if h:
            try:
                api.uikit_menu_release(h)
            except Exception:
                pass

    def _index(self, idx: int) -> int:
        if idx < 0:
            raise check_failed()
        self.count += 1
        return idx

    def add(self, title: str, action: Optional[Callable[[], Any]] = None, *, icon: Icon = Icon.NONE, checked: bool = False,
            enabled: bool = True, destructive: bool = False, shortcut: Optional[str] = None) -> int:
        """Appends an item; returns its index."""
        args = _callbacks.void(action) if action else (g.UikitVoidFn(), None, g.UikitDestroyFn())  # NULL fn: inert item
        idx = self._index(api.uikit_menu_add_item(self._h, b(title), int(icon), *args))
        if checked:
            check(api.uikit_menu_item_set_checked(self._h, idx, True))
        if not enabled:
            check(api.uikit_menu_item_set_enabled(self._h, idx, False))
        if destructive:
            check(api.uikit_menu_item_set_destructive(self._h, idx, True))
        if shortcut:
            check(api.uikit_menu_item_set_shortcut(self._h, idx, b(shortcut)))
        return idx

    def item(self, title: str, **kwargs: Any) -> Callable[[Callable[[], Any]], Callable[[], Any]]:
        """Decorator form of `add`."""

        def register(fn: Callable[[], Any]) -> Callable[[], Any]:
            self.add(title, fn, **kwargs)
            return fn

        return register

    def separator(self) -> int:
        return self._index(api.uikit_menu_add_separator(self._h))

    def submenu(self, title: str, menu: "Menu", *, icon: Icon = Icon.NONE) -> int:
        return self._index(api.uikit_menu_add_submenu(self._h, b(title), int(icon), menu._h))


def check_failed() -> Exception:
    from ._lib import last_error
    from .errors import error_for

    return error_for(int(api.uikit_last_status()), last_error())


class MenuButton(Widget):
    """A button that opens a menu."""

    def __init__(self, title: str, menu: Menu, *, icon: Optional[Icon] = None, borderless: bool = False, **options: Any) -> None:
        super().__init__(api.uikit_menu_button_new(b(title), menu._h), **options)
        if icon is not None:
            check(api.uikit_menu_button_set_icon(self._h, int(icon)))
        if borderless:
            check(api.uikit_menu_button_set_borderless(self._h, True))

    def set_menu(self, menu: Menu) -> None:
        check(api.uikit_menu_button_set_menu(self._h, menu._h))


class Popover(Widget):
    """A floating glass panel with arbitrary content, shown next to another widget:

        pop = Popover(VStack(Label("Hi")))
        button.on_click(lambda: pop.show(button))
    """

    def __init__(self, content: Widget, **options: Any) -> None:
        super().__init__(api.uikit_popover_new(content._h), **options)
        adopt(content)
        self.content = content

    def show(self, anchor: Widget, edge: g.PopupEdge = g.PopupEdge.BELOW) -> None:
        check(api.uikit_popover_show(self._h, anchor._h, int(edge)))

    def dismiss(self) -> None:
        check(api.uikit_popover_dismiss(self._h))

    @property
    def is_shown(self) -> bool:
        from ctypes import c_bool

        from ._util import out_value

        return bool(out_value(api.uikit_popover_is_shown, c_bool, self._h))

    def on_dismiss(self, fn: Callable[[], Any]) -> Callable[[], Any]:
        check(api.uikit_popover_on_dismiss(self._h, *_callbacks.void(fn)))
        return fn
