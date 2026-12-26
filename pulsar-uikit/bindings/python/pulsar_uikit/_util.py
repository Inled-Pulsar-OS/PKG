"""Small conversions shared by the modules."""
from __future__ import annotations

import ctypes as C
from typing import Any, Callable, Iterable, Optional, Sequence, Tuple, Union

from ._lib import check

ColorLike = Union[str, Tuple[int, int, int], Tuple[int, int, int, int], int]


def b(text: Optional[str]) -> Optional[bytes]:
    """str -> UTF-8 bytes for a `const char*` argument (None stays NULL)."""
    return None if text is None else str(text).encode("utf-8")


def color(value: ColorLike) -> int:
    """'#RRGGBB', '#RRGGBBAA', (r, g, b[, a]) with 0-255 components, or an int already in 0xRRGGBBAA."""
    if isinstance(value, int):
        return value & 0xFFFFFFFF
    if isinstance(value, str):
        text = value.lstrip("#")
        if len(text) == 3:
            text = "".join(ch * 2 for ch in text)
        if len(text) not in (6, 8):
            raise ValueError(f"bad colour {value!r}: use '#RRGGBB' or '#RRGGBBAA'")
        number = int(text, 16)
        return (number << 8 | 0xFF) if len(text) == 6 else number
    parts = tuple(int(c) for c in value)
    if len(parts) == 3:
        parts += (255,)
    if len(parts) != 4 or any(not 0 <= c <= 255 for c in parts):
        raise ValueError(f"bad colour {value!r}: components are 0-255")
    return (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3]


def color_hex(rgba: int) -> str:
    return f"#{rgba >> 8:06X}" if rgba & 0xFF == 0xFF else f"#{rgba:08X}"


def out_str(fn: Callable[..., int], *args: Any) -> str:
    p = C.c_char_p()
    check(fn(*args, C.byref(p)))
    return p.value.decode("utf-8", "replace") if p.value else ""


def out_value(fn: Callable[..., int], ctype: Any, *args: Any) -> Any:
    v = ctype()
    check(fn(*args, C.byref(v)))
    return v.value


def c_str_array(items: Sequence[str]):
    """(array, keepalive) for a `const char* const*` argument."""
    encoded = [i.encode("utf-8") for i in items]
    arr = (C.c_char_p * max(1, len(encoded)))(*encoded)
    return arr, encoded
