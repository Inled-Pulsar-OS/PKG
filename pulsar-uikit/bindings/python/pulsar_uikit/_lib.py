"""Loads libuikit_c, checks its C ABI version and declares every function. Nothing is compiled at install time."""
from __future__ import annotations

import ctypes as C
import ctypes.util
import os
import threading
from typing import Any, Optional

from . import _generated as g
from .errors import AbiMismatchError, LibraryNotFoundError, error_for

SONAME = f"libuikit_c.so.{g.ABI_MAJOR}"
ENV_VAR = "UIKIT_C_LIBRARY"

_lock = threading.Lock()
_lib: Optional[C.CDLL] = None
_path: Optional[str] = None


def _candidates() -> list[str]:
    out: list[str] = []
    env = os.environ.get(ENV_VAR)
    if env:
        return [env]  # an explicit choice is never silently replaced by another library
    out.append(SONAME)  # the dynamic loader's own search (ld.so.cache, LD_LIBRARY_PATH, RUNPATH of the process)
    found = ctypes.util.find_library("uikit_c")
    if found:
        out.append(found)
    for d in ("/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu", "/usr/local/lib"):
        out.append(os.path.join(d, SONAME))
    return out


def load(path: Optional[str] = None) -> C.CDLL:
    """Loads the library (once). `path` overrides the search; so does the UIKIT_C_LIBRARY environment variable."""
    global _lib, _path
    with _lock:
        if _lib is not None:
            return _lib
        tried: list[str] = []
        lib: Optional[C.CDLL] = None
        errors: list[str] = []
        for cand in [path] if path else _candidates():
            if os.path.isabs(cand) and not os.path.exists(cand):
                tried.append(f"{cand} (no such file)")
                continue
            try:
                lib = C.CDLL(cand)
                _path = cand
                break
            except OSError as exc:
                tried.append(cand)
                errors.append(str(exc))
        if lib is None:
            raise LibraryNotFoundError(
                f"cannot load libuikit_c (C ABI {g.ABI_MAJOR}.x). Tried: {', '.join(tried) or 'nothing'}.\n"
                f"  - install the pulsar-uikit package (it provides {SONAME}), or\n"
                f"  - point {ENV_VAR} at the library, e.g. {ENV_VAR}=/path/to/build/src/capi/{SONAME}\n"
                + ("  loader said: " + errors[-1] if errors else "")
            )
        _check_abi(lib, _path or "")
        g.declare(lib)
        _lib = lib
        return lib


def _check_abi(lib: C.CDLL, path: str) -> None:
    try:
        fn = lib.uikit_c_abi_version
    except AttributeError:
        raise LibraryNotFoundError(f"{path} does not look like libuikit_c (no uikit_c_abi_version symbol)") from None
    fn.restype = C.c_uint32
    fn.argtypes = []
    version = fn()
    major, minor = version >> 16, version & 0xFFFF
    if major != g.ABI_MAJOR or minor < g.ABI_MINOR:
        raise AbiMismatchError(
            f"{path} implements C ABI {major}.{minor}, but pulsar_uikit needs {g.ABI_MAJOR}.{g.ABI_MINOR} or newer within "
            f"major {g.ABI_MAJOR}. Upgrade pulsar-uikit (library) or pulsar_uikit (Python package) so they match.",
            9,
        )


def library_path() -> Optional[str]:
    """The path (or soname) of the loaded library, None before the first use."""
    return _path


class _Api:
    """`api.uikit_foo(...)`: the raw C function, loading the library on first use."""

    def __getattr__(self, name: str) -> Any:
        fn = getattr(load(), name)
        setattr(self, name, fn)  # cache
        return fn


api = _Api()


def last_error() -> str:
    msg = api.uikit_last_error()
    return msg.decode("utf-8", "replace") if msg else ""


def check(status: int) -> None:
    """Raises the matching exception unless `status` is UIKIT_OK."""
    if status != 0:
        raise error_for(int(status), last_error())


def created(pointer: Optional[int]) -> int:
    """Return value of a *_new function: the handle, or the error the library reported."""
    if not pointer:
        raise error_for(int(api.uikit_last_status()), last_error())
    return pointer


def abi_version() -> tuple[int, int]:
    v = api.uikit_c_abi_version()
    return v >> 16, v & 0xFFFF


def library_version() -> str:
    return api.uikit_version_string().decode()
