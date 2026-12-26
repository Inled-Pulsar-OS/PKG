# SPDX-License-Identifier: GPL-3.0-or-later
"""Per-user state of the CLI: what is installed, what the user consented to, per-widget settings, placement."""

from __future__ import annotations

import ast
import json
import os
import shutil
import subprocess
import tempfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

from . import core, paths

SCHEMA = "org.gnome.shell.extensions.liquidglass-widgets"
DESKTOP_KEY = "plugin-widgets"
NC_KEY = "nc-layout"


def now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def read_json(path: Path, default: Any) -> Any:
    try:
        return core.load_json(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return default


def write_json(path: Path, data: Any) -> None:
    """Atomic: the host never sees a half-written file."""
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2, sort_keys=True, ensure_ascii=False)
            f.write("\n")
        os.chmod(tmp, 0o644)
        os.replace(tmp, path)
    except BaseException:
        Path(tmp).unlink(missing_ok=True)
        raise


# ---------------------------------------------------------------- config.json

def config() -> dict:
    cfg = read_json(paths.config_dir() / "config.json", {})
    return cfg if isinstance(cfg, dict) else {}


# ---------------------------------------------------------------- installed.json / consent.json

def _table(name: str) -> dict:
    data = read_json(paths.config_dir() / name, {})
    widgets = data.get("widgets") if isinstance(data, dict) else None
    return widgets if isinstance(widgets, dict) else {}


def _save_table(name: str, widgets: dict) -> None:
    write_json(paths.config_dir() / name, {"version": 1, "widgets": widgets})


def installed_record(widget_id: str) -> dict | None:
    return _table("installed.json").get(widget_id)


def set_installed(widget_id: str, record: dict | None) -> None:
    t = _table("installed.json")
    if record is None:
        t.pop(widget_id, None)
    else:
        t[widget_id] = record
    _save_table("installed.json", t)


def consent_record(widget_id: str) -> dict | None:
    return _table("consent.json").get(widget_id)


def set_consent(widget_id: str, permissions: list[str], version: str, via: str, sha256: str | None = None) -> None:
    t = _table("consent.json")
    t[widget_id] = {
        "permissions": core.canonical_permissions(permissions), "widgetVersion": version,
        "grantedAt": now_iso(), "via": via, **({"sha256": sha256} if sha256 else {}),
    }
    _save_table("consent.json", t)


def revoke_consent(widget_id: str) -> None:
    t = _table("consent.json")
    t.pop(widget_id, None)
    _save_table("consent.json", t)


# ---------------------------------------------------------------- settings.json (what the host reads)

def settings_file(widget_id: str) -> Path:
    return paths.config_dir() / widget_id / "settings.json"


def read_settings(widget_id: str, defs: list[dict]) -> dict:
    return core.resolve_settings(defs, read_json(settings_file(widget_id), {}))["values"]


def write_settings(widget_id: str, values: dict) -> None:
    write_json(settings_file(widget_id), values)


def purge_widget_data(widget_id: str) -> list[str]:
    removed = []
    for d in (paths.config_dir() / widget_id, paths.state_dir() / widget_id):
        if d.is_dir():
            shutil.rmtree(d, ignore_errors=True)
            removed.append(str(d))
    return removed


# ---------------------------------------------------------------- installed packages on disk

def package_dirs() -> dict[str, tuple[Path, str]]:
    """id -> (folder, 'user'|'system'); a user copy shadows a system one, like the host does."""
    found: dict[str, tuple[Path, str]] = {}
    for root, where in ((paths.system_dir(), "system"), (paths.user_dir(), "user")):
        if not root.is_dir():
            continue
        for d in sorted(root.iterdir()):
            if d.name.startswith(".") or not (d / "widget.json").is_file():
                continue
            found[d.name] = (d, where)
    return found


def load_manifest(folder: Path) -> tuple[dict | None, str | None]:
    try:
        text = (folder / "widget.json").read_text(encoding="utf-8")
        if len(text) > 64 * 1024:
            return None, "widget.json is larger than 64 KiB"
        return core.load_json(text), None
    except (OSError, ValueError) as e:
        return None, f"widget.json: {e}"


# ---------------------------------------------------------------- gsettings (placement)

class GSettingsError(Exception):
    pass


def _gs(*args: str) -> str:
    exe = os.environ.get("PULSAR_WIDGET_GSETTINGS") or shutil.which("gsettings")
    if not exe:
        raise GSettingsError("gsettings is not installed")
    try:
        r = subprocess.run([exe, *args], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError) as e:
        raise GSettingsError(str(e)) from e
    if r.returncode != 0:
        raise GSettingsError((r.stderr or r.stdout).strip() or "gsettings failed")
    return r.stdout.strip()


def get_list(key: str) -> list[str]:
    out = _gs("get", SCHEMA, key)
    if out.startswith("@as"):
        out = out[3:].strip()
    value = ast.literal_eval(out)
    return [v for v in value if isinstance(v, str)]


def set_list(key: str, items: list[str]) -> None:
    _gs("set", SCHEMA, key, repr(list(items)))


def placement(widget_id: str) -> list[str]:
    where = []
    try:
        if widget_id in get_list(DESKTOP_KEY):
            where.append("desktop")
        if widget_id in get_list(NC_KEY):
            where.append("nc")
    except (GSettingsError, ValueError, SyntaxError):
        pass
    return where


def place(widget_id: str, host: str, on: bool) -> None:
    key = DESKTOP_KEY if host == "desktop" else NC_KEY
    items = [i for i in get_list(key) if i != widget_id]
    if on:
        items.append(widget_id)
    set_list(key, items)
