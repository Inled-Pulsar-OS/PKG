# SPDX-License-Identifier: GPL-3.0-or-later
"""Where things live. Every location can be redirected with an environment variable (used by the tests)."""

from __future__ import annotations

import os
from pathlib import Path


def _xdg(var: str, default: str) -> Path:
    return Path(os.environ.get(var) or Path.home() / default)


def user_dir() -> Path:
    """Packages installed for this user (the host reads this first)."""
    return Path(os.environ.get("PULSAR_WIDGETS_DIR") or _xdg("XDG_DATA_HOME", ".local/share") / "pulsar-widgets")


def system_dir() -> Path:
    return Path(os.environ.get("PULSAR_WIDGETS_SYSTEM_DIR") or "/usr/share/pulsar-widgets")


def config_dir() -> Path:
    """config.json, consent.json, installed.json and <id>/settings.json."""
    return Path(os.environ.get("PULSAR_WIDGETS_CONFIG") or _xdg("XDG_CONFIG_HOME", ".config") / "pulsar-widgets")


def state_dir() -> Path:
    """<id>/storage.json (host.storage)."""
    return Path(os.environ.get("PULSAR_WIDGETS_STATE") or _xdg("XDG_STATE_HOME", ".local/state") / "pulsar-widgets")


def cache_dir() -> Path:
    return Path(os.environ.get("PULSAR_WIDGETS_CACHE") or _xdg("XDG_CACHE_HOME", ".cache") / "pulsar-widgets")


def data_dir() -> Path:
    """Schemas and templates shipped with the CLI (usr/share/pulsar-widgetkit)."""
    env = os.environ.get("PULSAR_WIDGETKIT_DATA")
    if env:
        return Path(env)
    return Path(__file__).resolve().parents[3] / "share" / "pulsar-widgetkit"
