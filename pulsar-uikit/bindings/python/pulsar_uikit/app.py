"""App, Window, dialogs, file pickers, settings, theme, jelly and translation."""
from __future__ import annotations

import ctypes as C
import threading
from typing import Any, Callable, Iterable, List, Optional, Sequence, Tuple, Union

from . import _callbacks, _generated as g
from ._lib import api, check, created
from ._util import ColorLike, b, color, color_hex, out_str, out_value
from .errors import NoAppError, UikitError
from .widgets import Widget, _pop_pending, _push_pending, adopt


class Settings:
    """The app's persistent key/value store (~/.config/uikit/<app>/settings.conf). Values: bool, int, float, str."""

    def get(self, key: str, default: Union[bool, int, float, str, None] = None) -> Any:
        k = b(key)
        if isinstance(default, bool):
            return out_value(api.uikit_settings_get_bool, C.c_bool, k, default)
        if isinstance(default, int):
            return out_value(api.uikit_settings_get_int, C.c_int32, k, default)
        if isinstance(default, float):
            return out_value(api.uikit_settings_get_double, C.c_double, k, default)
        if default is None and not self.__contains__(key):
            return None
        return out_str(api.uikit_settings_get_string, k, b(default or ""))

    def set(self, key: str, value: Union[bool, int, float, str]) -> None:
        k = b(key)
        if isinstance(value, bool):
            check(api.uikit_settings_set_bool(k, value))
        elif isinstance(value, int):
            check(api.uikit_settings_set_int(k, value))
        elif isinstance(value, float):
            check(api.uikit_settings_set_double(k, value))
        else:
            check(api.uikit_settings_set_string(k, b(str(value))))

    def __contains__(self, key: object) -> bool:
        return bool(out_value(api.uikit_settings_contains, C.c_bool, b(str(key))))

    def __getitem__(self, key: str) -> Any:
        if key not in self:
            raise KeyError(key)
        return self.get(key, "")

    def __setitem__(self, key: str, value: Union[bool, int, float, str]) -> None:
        self.set(key, value)

    def __delitem__(self, key: str) -> None:
        check(api.uikit_settings_remove(b(key)))


class Window:
    """A top-level window. Create it with `App.window()`.

    Used as a context manager it collects the widgets created inside the block and makes the single root widget
    the window's content::

        with app.window("Hello") as win:
            with VStack():
                Label("Hello")
    """

    def __init__(self, handle: int, app: "App") -> None:
        self._h: Optional[int] = handle
        self._app = app
        self._pending: Optional[list] = None

    def __del__(self) -> None:
        h, self._h = getattr(self, "_h", None), None
        if h:
            try:
                api.uikit_window_release(h)
            except Exception:
                pass

    # content --------------------------------------------------------------------------------------------------
    @property
    def content(self) -> Optional[Widget]:
        return getattr(self, "_content", None)

    @content.setter
    def content(self, widget: Widget) -> None:
        check(api.uikit_window_set_content(self._h, widget._h))
        adopt(widget)
        self._content = widget

    @property
    def toolbar(self) -> Optional[Widget]:
        return getattr(self, "_toolbar", None)

    @toolbar.setter
    def toolbar(self, widget: Widget) -> None:
        check(api.uikit_window_set_toolbar(self._h, widget._h))
        adopt(widget)
        self._toolbar = widget

    def __enter__(self) -> "Window":
        self._pending = _push_pending()
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        roots = _pop_pending(self._pending)
        self._pending = None
        if exc_type is not None:
            return
        if len(roots) == 1:
            self.content = roots[0]
        elif len(roots) > 1:
            raise ValueError(f"a window has one root widget, {len(roots)} were created: wrap them in a VStack()")

    # properties -------------------------------------------------------------------------------------------------
    @property
    def title(self) -> str:
        return out_str(api.uikit_window_get_title, self._h)

    @title.setter
    def title(self, title: str) -> None:
        check(api.uikit_window_set_title(self._h, b(title)))

    @property
    def size(self) -> Tuple[float, float]:
        w, h = C.c_float(), C.c_float()
        check(api.uikit_window_get_size(self._h, C.byref(w), C.byref(h)))
        return (w.value, h.value)

    @size.setter
    def size(self, size: Tuple[float, float]) -> None:
        check(api.uikit_window_set_size(self._h, float(size[0]), float(size[1])))

    @property
    def is_open(self) -> bool:
        return bool(self._h) and bool(api.uikit_window_is_open(self._h))

    @property
    def fullscreen(self) -> bool:
        return getattr(self, "_fullscreen", False)

    @fullscreen.setter
    def fullscreen(self, value: bool) -> None:
        check(api.uikit_window_set_fullscreen(self._h, bool(value)))
        self._fullscreen = bool(value)

    def show(self) -> None:
        check(api.uikit_window_show(self._h))

    def hide(self) -> None:
        check(api.uikit_window_hide(self._h))

    def raise_(self) -> None:
        check(api.uikit_window_raise(self._h))

    def close(self) -> None:
        """Closes the window (never vetoed). Closing the last window ends `App.run()`."""
        check(api.uikit_window_close(self._h))

    # callbacks ----------------------------------------------------------------------------------------------------
    def on_close_requested(self, fn: Callable[[], bool]) -> Callable[[], bool]:
        """Return False from `fn` to keep the window open (e.g. after asking about unsaved changes)."""
        check(api.uikit_window_on_close_requested(self._h, *_callbacks.bool_result(fn)))
        return fn

    def on_closed(self, fn: Callable[[], Any]) -> Callable[[], Any]:
        check(api.uikit_window_on_closed(self._h, *_callbacks.void(fn)))
        return fn

    def on_files_dropped(self, fn: Callable[[List[str]], Any]) -> Callable[[List[str]], Any]:
        check(api.uikit_window_on_files_dropped(self._h, *_callbacks.paths(fn)))
        return fn


_app: Optional["App"] = None


class App:
    """The application: owns the event loop, windows, theme and settings. There is one per process.

    Use it as a context manager so the native resources are released in the right order::

        with App("hello", "org.example.Hello") as app:
            ...
            app.run()
    """

    def __init__(self, name: str, desktop_id: Optional[str] = None) -> None:
        global _app
        self._h: Optional[int] = created(api.uikit_app_new(b(name), b(desktop_id)))
        self.name = name
        self.settings = Settings()
        _app = self

    @staticmethod
    def current() -> "App":
        if _app is None or not _app._h:
            raise NoAppError("no App exists", 3)
        return _app

    def __enter__(self) -> "App":
        return self

    def __exit__(self, *exc: Any) -> None:
        self.close()

    def close(self) -> None:
        """Frees the app. Windows and widget handles still held become inert (calls raise ClosedError / NoAppError)."""
        global _app
        h, self._h = self._h, None
        if h:
            api.uikit_app_free(h)
        if _app is self:
            _app = None

    def __del__(self) -> None:
        try:
            self.close()
        except Exception:
            pass

    # loop ---------------------------------------------------------------------------------------------------------
    def run(self) -> int:
        """Runs the event loop until the last window closes or `quit()`. Returns the exit code."""
        return int(api.uikit_app_run(self._h))

    def quit(self, exit_code: int = 0) -> None:
        check(api.uikit_app_quit(self._h, exit_code))

    def keep_alive(self, value: bool = True) -> None:
        """Keep the loop running after the last window closes (background apps)."""
        check(api.uikit_app_set_keep_alive(self._h, bool(value)))

    def after(self, seconds: float, fn: Callable[[], Any]) -> None:
        """Runs fn on the UI thread after `seconds`."""
        check(api.uikit_after(float(seconds), *_callbacks.void(fn)))

    def post(self, fn: Callable[[], Any]) -> None:
        post(fn)

    # windows and dialogs -------------------------------------------------------------------------------------------------
    def window(self, title: str = "uikit", width: int = 800, height: int = 600, *, min_size: Tuple[int, int] = (320, 200),
               resizable: bool = True, hidden: bool = False, dialog: bool = False, blur: bool = False,
               autosave: Optional[str] = None) -> Window:
        o = g.UikitWindowOptions()
        api.uikit_window_options_init(C.byref(o))
        flags = 0
        flags |= g.UIKIT_WINDOW_RESIZABLE if resizable else 0
        flags |= g.UIKIT_WINDOW_INITIALLY_HIDDEN if hidden else 0
        flags |= g.UIKIT_WINDOW_DIALOG if dialog else 0
        flags |= g.UIKIT_WINDOW_BACKGROUND_BLUR if blur else 0
        o.flags = flags
        title_b, autosave_b = b(title), b(autosave)
        o.title, o.autosave_name = title_b, autosave_b
        o.width, o.height = int(width), int(height)
        o.min_width, o.min_height = int(min_size[0]), int(min_size[1])
        return Window(created(api.uikit_window_new(self._h, C.byref(o))), self)

    def dialog(self, title: str, message: str = "", buttons: Sequence[str] = ("OK",), *, default: int = -1,
               destructive: int = -1, on_done: Optional[Callable[[int], Any]] = None, parent: Optional[Window] = None) -> None:
        """An alert with one button per entry; `on_done(index)` runs when one is pressed (-1: closed otherwise).
        Not modal: the rest of the app keeps running."""
        arr = (C.c_char_p * max(1, len(buttons)))(*[x.encode("utf-8") for x in buttons])
        cb = _callbacks.integer(on_done or (lambda _i: None))
        check(api.uikit_dialog_show(parent._h if parent else None, b(title), b(message), arr, len(buttons), default,
                                    destructive, *cb))

    def open_files(self, on_done: Callable[[List[str]], Any], filters: Iterable[Tuple[str, str]] = (), *,
                   multiple: bool = False, parent: Optional[Window] = None) -> None:
        """Native open dialog. `on_done(paths)` gets an empty list when cancelled. filters: [("Images", "png;jpg")]."""
        fl = list(filters)
        keep = [(n.encode(), p.encode()) for n, p in fl]
        arr = (g.UikitFileFilter * max(1, len(fl)))(*[g.UikitFileFilter(n, p) for n, p in keep])
        check(api.uikit_open_files(parent._h if parent else None, arr if fl else None, len(fl), multiple, *_callbacks.paths(on_done)))

    def open_folder(self, on_done: Callable[[List[str]], Any], *, parent: Optional[Window] = None) -> None:
        check(api.uikit_open_folder(parent._h if parent else None, *_callbacks.paths(on_done)))

    # theme ------------------------------------------------------------------------------------------------------------
    @property
    def appearance(self) -> g.AppearanceMode:
        """AppearanceMode.SYSTEM, LIGHT or DARK (strings 'system'/'light'/'dark' are accepted when setting)."""
        return g.AppearanceMode(out_value(api.uikit_get_appearance_mode, C.c_int))

    @appearance.setter
    def appearance(self, mode: Union[g.AppearanceMode, str]) -> None:
        if isinstance(mode, str):
            mode = g.AppearanceMode[mode.upper()]
        check(api.uikit_set_appearance_mode(int(mode)))

    @property
    def is_dark(self) -> bool:
        return bool(out_value(api.uikit_is_dark, C.c_bool))

    @property
    def accent(self) -> str:
        """The accent colour as '#RRGGBB'."""
        return color_hex(out_value(api.uikit_get_accent_color, C.c_uint32))

    @accent.setter
    def accent(self, value: ColorLike) -> None:
        check(api.uikit_set_accent_color(color(value)))

    def accent_follows_system(self, follow: bool = True) -> None:
        check(api.uikit_set_accent_follows_system(bool(follow)))

    @staticmethod
    def accent_choices() -> List[Tuple[str, str]]:
        """The macOS accent palette as [(name, '#RRGGBB'), ...]."""
        out = []
        for i in range(api.uikit_accent_choice_count()):
            name, rgba = C.c_char_p(), C.c_uint32()
            check(api.uikit_accent_choice(i, C.byref(name), C.byref(rgba)))
            out.append((name.value.decode(), color_hex(rgba.value)))
        return out


def post(fn: Callable[[], Any]) -> None:
    """Runs fn on the UI thread. The only function of the library that may be called from any thread."""
    cfn, ud, destroy = _callbacks.void(fn)
    check(api.uikit_post(cfn, ud, destroy))  # on failure the C side still calls destroy: nothing leaks


class _Jelly:
    """Elastic ("jelly") controls: `jelly.enabled = False`, `jelly.intensity = 0.8`. The desktop's reduce-motion
    preference always wins. Settings persist in ~/.config/pulsar/uikit.conf."""

    @property
    def enabled(self) -> bool:
        return bool(api.uikit_jelly_enabled())

    @enabled.setter
    def enabled(self, value: bool) -> None:
        check(api.uikit_jelly_set_enabled(bool(value)))

    @property
    def intensity(self) -> float:
        return float(api.uikit_jelly_intensity())

    @intensity.setter
    def intensity(self, value: float) -> None:
        check(api.uikit_jelly_set_intensity(float(value)))

    @property
    def active(self) -> bool:
        """True when jelly is on, the intensity is above zero and the desktop is not reducing motion."""
        return bool(api.uikit_jelly_active())

    @property
    def reduced_motion(self) -> bool:
        return bool(api.uikit_reduced_motion())


jelly = _Jelly()


def tr(text: str) -> str:
    """Translates an English source string with the gettext catalogues (unknown text comes back unchanged)."""
    return api.uikit_tr(b(text)).decode()


def trc(context: str, text: str) -> str:
    return api.uikit_trc(b(context), b(text)).decode()


def ntr(singular: str, plural: str, n: int) -> str:
    return api.uikit_ntr(b(singular), b(plural), int(n)).decode()


def add_domain(domain: str) -> None:
    """Adds a gettext domain (your own catalogue) to the lookup."""
    check(api.uikit_i18n_add_domain(b(domain)))


def language() -> str:
    return api.uikit_i18n_language().decode()
