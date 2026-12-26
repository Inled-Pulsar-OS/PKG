"""Loading, ABI checks and errors that need no display."""
import os
import subprocess
import sys

import pytest

import pulsar_uikit as ui
from pulsar_uikit import _util


def run_python(code, **env):
    e = dict(os.environ)
    e.update(env)
    e["PYTHONPATH"] = os.pathsep.join(sys.path)
    return subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, env=e, timeout=60)


def test_library_is_found_and_abi_checked():
    assert ui.abi_version()[0] == 1
    assert ui.library_version().count(".") == 2
    assert ui.library_path()


def test_missing_library_gives_a_clear_error():
    r = run_python("import pulsar_uikit as u; u.load_library()", UIKIT_C_LIBRARY="/nonexistent/libuikit_c.so.1")
    assert r.returncode != 0
    assert "LibraryNotFoundError" in r.stderr
    assert "/nonexistent/libuikit_c.so.1" in r.stderr and "UIKIT_C_LIBRARY" in r.stderr and "pulsar-uikit" in r.stderr


def test_a_foreign_library_is_rejected():
    r = run_python("import pulsar_uikit as u; u.load_library()", UIKIT_C_LIBRARY="libm.so.6")
    assert "does not look like libuikit_c" in r.stderr


@pytest.mark.parametrize("patch", ["g.ABI_MAJOR += 1", "g.ABI_MINOR += 5"])
def test_abi_mismatch_is_reported(patch):
    r = run_python(f"import pulsar_uikit as u; import pulsar_uikit._generated as g; {patch}; u.load_library()")
    assert "AbiMismatchError" in r.stderr and "C ABI" in r.stderr


def test_no_display_is_a_clean_error(monkeypatch):
    for var in ("DISPLAY", "WAYLAND_DISPLAY", "SDL_VIDEO_DRIVER"):
        monkeypatch.delenv(var, raising=False)
    with pytest.raises(ui.NoDisplayError) as info:
        ui.App("no-display-test")
    assert "no display" in str(info.value)
    assert info.value.status == ui.Status.ERR_NO_DISPLAY


def test_calls_without_an_app_raise():
    with pytest.raises(ui.NoAppError):
        ui.Label("x")
    with pytest.raises(ui.NoAppError):
        ui.State("x").value = "y"
    with pytest.raises(ui.NoAppError):
        ui.App.current()
    assert issubclass(ui.WrongThreadError, ui.UikitError)
    assert issubclass(ui.InvalidArgumentError, ValueError)
    assert issubclass(ui.UikitTypeError, TypeError)


def test_translation_works_without_an_app():
    assert ui.tr("Hello") == "Hello"
    assert ui.trc("menu", "Open") == "Open"
    assert ui.ntr("one", "many", 1) in ("one", "many")


def test_icons_match_the_c_library():
    assert ui.Icon.GEAR.value > 0
    assert ui.Icon.NONE.value == 0
    assert len(ui.Icon) > 100


def test_colour_parsing():
    assert _util.color("#0A84FF") == 0x0A84FFFF
    assert _util.color("#0A84FF80") == 0x0A84FF80
    assert _util.color("#fff") == 0xFFFFFFFF
    assert _util.color((10, 132, 255)) == 0x0A84FFFF
    assert _util.color((10, 132, 255, 128)) == 0x0A84FF80
    assert _util.color_hex(0x0A84FFFF) == "#0A84FF"
    for bad in ("#12", (1, 2), (1, 2, 3, 4, 5), (300, 0, 0)):
        with pytest.raises(ValueError):
            _util.color(bad)
