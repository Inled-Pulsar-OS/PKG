"""Exceptions raised by pulsar_uikit. Every failure of the C API becomes one of these, with the library's message."""
from __future__ import annotations


class UikitError(RuntimeError):
    """A call into libuikit_c failed. `status` is the numeric UikitStatus (see `pulsar_uikit.Status`)."""

    def __init__(self, message: str, status: int = 0) -> None:
        super().__init__(message)
        self.status = status


class LibraryNotFoundError(UikitError, ImportError):
    """libuikit_c could not be found or loaded."""


class AbiMismatchError(UikitError, ImportError):
    """The installed libuikit_c has an incompatible C ABI version."""


class WrongThreadError(UikitError):
    """A uikit call was made off the UI thread (only `post()` is thread-safe)."""


class NoAppError(UikitError):
    """No `App` exists (or it was already closed)."""


class NoDisplayError(UikitError):
    """There is no display to open windows on (no DISPLAY / WAYLAND_DISPLAY)."""


class ClosedError(UikitError):
    """The window or widget handle is no longer valid because it was closed or the app was freed."""


class InvalidArgumentError(UikitError, ValueError):
    """An argument was rejected by the library."""


class UikitTypeError(UikitError, TypeError):
    """The widget (or state) is not of the kind the call needs."""


_BY_STATUS = {
    1: InvalidArgumentError,
    2: WrongThreadError,
    3: NoAppError,
    5: NoDisplayError,
    6: UikitTypeError,
    7: ClosedError,
    9: AbiMismatchError,
}


def error_for(status: int, message: str) -> UikitError:
    return _BY_STATUS.get(status, UikitError)(message or f"uikit call failed (status {status})", status)
