"""Keeps Python callables alive for as long as the C side may call them.

The C API takes (fn, user_data, destroy). Here `fn` is a ctypes callback, `user_data` an integer token and `destroy`
one shared function that drops the registry entry when libuikit_c releases the callback.
"""
from __future__ import annotations

import ctypes as C
import sys
import threading
import traceback
from typing import Any, Callable, Optional

from . import _generated as g

_lock = threading.Lock()
_items: dict[int, Any] = {}
_next = 1

_exception_handler: Optional[Callable[[BaseException], None]] = None


def set_exception_handler(handler: Optional[Callable[[BaseException], None]]) -> None:
    """Called with the exception when a callback raises (default: print the traceback and carry on)."""
    global _exception_handler
    _exception_handler = handler


def report(exc: BaseException) -> None:
    if _exception_handler is not None:
        try:
            _exception_handler(exc)
            return
        except Exception:  # a broken handler must not take the UI down
            traceback.print_exc()
    traceback.print_exception(type(exc), exc, exc.__traceback__, file=sys.stderr)


def _release(token: Optional[int]) -> None:
    with _lock:
        _items.pop(token or 0, None)


@g.UikitDestroyFn
def _destroy(user_data: Optional[int]) -> None:
    _release(user_data)


def live_callbacks() -> int:
    """Number of callbacks the C side still holds (for tests)."""
    return len(_items)


def make(proto: Any, adapter: Callable[..., Any], default: Any = None) -> tuple[Any, C.c_void_p, Any]:
    """Wraps `adapter` as a C callback of type `proto`. Returns (fn, user_data, destroy) for the C call.

    Exceptions never cross into C: they go to the exception handler and the callback returns `default`.
    """
    global _next

    def guarded(*args: Any) -> Any:
        try:
            return adapter(*args[:-1])  # the last C argument is always user_data
        except BaseException as exc:  # noqa: BLE001
            report(exc)
            return default

    cfunc = proto(guarded)
    with _lock:
        token = _next
        _next += 1
        _items[token] = (cfunc, adapter)
    return cfunc, C.c_void_p(token), _destroy


def void(fn: Callable[[], Any]):
    return make(g.UikitVoidFn, lambda: fn())


def boolean(fn: Callable[[bool], Any]):
    return make(g.UikitBoolFn, lambda v: fn(bool(v)))


def integer(fn: Callable[[int], Any]):
    return make(g.UikitIntFn, lambda v: fn(int(v)))


def real(fn: Callable[[float], Any]):
    return make(g.UikitDoubleFn, lambda v: fn(float(v)))


def string(fn: Callable[[str], Any]):
    return make(g.UikitStringFn, lambda v: fn(v.decode("utf-8", "replace") if v is not None else ""))


def bool_result(fn: Callable[[], Any]):
    return make(g.UikitBoolResultFn, lambda: bool(fn()), default=True)


def paths(fn: Callable[[list[str]], Any]):
    def adapter(arr: Any, n: int) -> Any:
        return fn([arr[i].decode("utf-8", "replace") for i in range(n)])

    return make(g.UikitPathsFn, adapter)
