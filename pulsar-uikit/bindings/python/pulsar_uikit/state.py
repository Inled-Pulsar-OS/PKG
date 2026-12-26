"""Observable values that can be bound to widgets."""
from __future__ import annotations

import ctypes as C
from typing import Any, Callable, Optional, Union

from . import _callbacks, _generated as g
from ._lib import api, check, created
from ._util import b, out_str, out_value

Value = Union[bool, int, float, str]


class Subscription:
    """Returned by `State.observe`; `cancel()` stops the notifications."""

    def __init__(self, state: "State", ident: int) -> None:
        self._state, self._id = state, ident

    def cancel(self) -> None:
        if self._id:
            check(api.uikit_state_unobserve(self._state._h, self._id))
            self._id = 0


class State:
    """One bool, int, float or str that widgets can be bound to (`widget.bind(state)`).

    >>> volume = State(0.5)
    >>> Slider(bind=volume)           # the slider follows the state and writes user changes back
    >>> volume.value = 0.8            # moves the slider
    >>> @volume.on_change
    ... def _(v): print("volume is", v)
    """

    def __init__(self, value: Value) -> None:
        if isinstance(value, bool):  # before int: bool is an int subclass
            self._h, self._kind = created(api.uikit_state_new_bool(value)), g.StateKind.BOOL
        elif isinstance(value, int):
            self._h, self._kind = created(api.uikit_state_new_int(value)), g.StateKind.INT
        elif isinstance(value, float):
            self._h, self._kind = created(api.uikit_state_new_double(value)), g.StateKind.DOUBLE
        elif isinstance(value, str):
            self._h, self._kind = created(api.uikit_state_new_string(b(value))), g.StateKind.STRING
        else:
            raise TypeError(f"State holds bool, int, float or str, not {type(value).__name__}")

    def __del__(self) -> None:
        h, self._h = getattr(self, "_h", None), None
        if h:
            try:
                api.uikit_state_release(h)
            except Exception:  # interpreter shutdown
                pass

    @property
    def value(self) -> Value:
        return self._read(self._h)

    @value.setter
    def value(self, v: Value) -> None:
        K = g.StateKind
        if self._kind == K.BOOL:
            check(api.uikit_state_set_bool(self._h, bool(v)))
        elif self._kind == K.INT:
            check(api.uikit_state_set_int(self._h, int(v)))
        elif self._kind == K.DOUBLE:
            check(api.uikit_state_set_double(self._h, float(v)))
        else:
            check(api.uikit_state_set_string(self._h, b(str(v))))

    def _read(self, handle: Any) -> Value:
        K = g.StateKind
        if self._kind == K.BOOL:
            return bool(out_value(api.uikit_state_get_bool, C.c_bool, handle))
        if self._kind == K.INT:
            return int(out_value(api.uikit_state_get_int, C.c_int32, handle))
        if self._kind == K.DOUBLE:
            return float(out_value(api.uikit_state_get_double, C.c_double, handle))
        return out_str(api.uikit_state_get_string, handle)

    def observe(self, fn: Callable[[Any], Any]) -> Subscription:
        """Calls fn(new_value) whenever the value changes (by code or by a bound control)."""

        def adapter(state_ptr: Optional[int]) -> None:
            fn(self._read(state_ptr))

        cfn, ud, destroy = _callbacks.make(g.UikitStateFn, adapter)
        ident = C.c_uint64()
        check(api.uikit_state_observe(self._h, cfn, ud, destroy, C.byref(ident)))
        return Subscription(self, ident.value)

    def on_change(self, fn: Callable[[Any], Any]) -> Callable[[Any], Any]:
        """Decorator form of `observe` (returns the function)."""
        self.observe(fn)
        return fn

    def __repr__(self) -> str:
        return f"State({self.value!r})"
