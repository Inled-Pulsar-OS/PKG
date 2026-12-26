# SPDX-License-Identifier: GPL-3.0-or-later
"""Static hints about a widget's code against its declared permissions and the performance rules.

Heuristics on source text, not an analysis: they catch honest mistakes (forgot to declare `network`, blocking
calls, fast timers). They cannot stop a widget that hides what it does, which is why widgets are trusted code.
"""

from __future__ import annotations

import re
from pathlib import Path

CHECKS = [
    # (regex, permission kind that should be declared, what was seen)
    (r"gi://Soup|\bSoup\.", "network", "uses Soup (network)"),
    (r"\bGio\.Subprocess|\bGLib\.spawn_|\bSubprocessLauncher\b", "exec", "starts programs"),
    (r"\bGio\.Settings\b|\bGio\.SettingsSchemaSource\b", "gsettings", "reads GSettings"),
    (r"\bGio\.DBus|\bDBusProxy\b|\bDBusConnection\b", "dbus", "uses D-Bus"),
    (r"\bGio\.Notification\b|\bMain\.notify\b", "notifications", "shows notifications"),
    (r"launch_default_for_uri|\bshow_uri\b|xdg-open", "open-url", "opens links"),
    (r"\bGio\.File\.new_for_(path|uri)\b|\bGLib\.file_get_contents\b|\bGLib\.file_set_contents\b|\bGLib\.Dir\b", "filesystem-read", "touches files"),
]
HOST_API = [
    (r"\bhost\.http\b", "network"), (r"\bhost\.exec\b", "exec"), (r"\bhost\.notify\b", "notifications"),
    (r"\bhost\.openUrl\b", "open-url"), (r"\bhost\.launchApp\b", "launch-app"), (r"\bhost\.readFile\b", "filesystem-read"),
]
BLOCKING = re.compile(r"spawn_command_line_sync|\bGLib\.spawn_sync\b|\.communicate_utf8\(|\.communicate\(|\.wait_check\(|\.wait\(\s*null\s*\)")
FAST_TIMER = re.compile(r"timeout_add\(\s*GLib\.PRIORITY_\w+\s*,\s*(\d+)\s*,")
CONTINUOUS = re.compile(r"add_tick_callback|Clutter\.Timeline|\.ease\(|\bClutter\.Animation|\bMainloop\.timeout_add\b|requestAnimationFrame")


def lint_sources(files: list[tuple[str, Path]], permissions: list[dict], has_settings: bool, v2: bool) -> list[str]:
    """`files` are (relative path, path) of the package; returns warning strings."""
    declared = {p["kind"] for p in permissions if p.get("ok")}
    warnings: list[str] = []
    seen: set[str] = set()

    def add(msg: str) -> None:
        if msg not in seen:
            seen.add(msg)
            warnings.append(msg)

    for rel, full in files:
        if not rel.endswith((".js", ".mjs")):
            continue
        try:
            text = full.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        code = re.sub(r"(?<![:\w])//[^\n]*|/\*.*?\*/", "", text, flags=re.S)
        for rx, kind, what in CHECKS:
            if re.search(rx, code) and kind not in declared:
                if kind == "filesystem-read" and not v2:
                    continue
                add(f"{rel}: {what} but no `{kind}` permission is declared")
        if v2:
            for rx, kind in HOST_API:
                if re.search(rx, code) and kind not in declared:
                    add(f"{rel}: calls {rx[2:-2].replace(chr(92), '')} but `{kind}` is not declared (the host will not provide it)")
            if re.search(r"\bhost\.settings\b", code) and not has_settings:
                add(f"{rel}: reads host.settings but the manifest declares no settings")
        if re.search(r"resource:///org/gnome/shell", code):
            add(f"{rel}: imports GNOME Shell internals (resource:///org/gnome/shell/...): not part of the contract, they change between releases")
        if BLOCKING.search(code):
            add(f"{rel}: blocking call (spawn_*_sync / communicate / wait): it freezes the whole desktop; use the async variants or host.exec")
        for m in FAST_TIMER.finditer(code):
            if int(m.group(1)) < 1000:
                add(f"{rel}: timer under 1 s ({m.group(1)} ms): the performance budget allows no continuous timers; use host.timer(seconds, fn)")
        if CONTINUOUS.search(code):
            add(f"{rel}: continuous animation or tick callback: avoid on low-end hardware (see the performance budget)")
        if re.search(r"\beval\s*\(|new\s+Function\s*\(", code):
            add(f"{rel}: dynamic code (eval / new Function)")
    if v2:
        for kind, used in (("network", "network"), ("exec", "exec"), ("notifications", "notifications"), ("open-url", "open-url")):
            if kind in declared and not any(
                    re.search(rx, _read(full)) for rel, full in files if rel.endswith((".js", ".mjs"))
                    for rx in _used_by(kind)):
                add(f"declares `{used}` but no code seems to use it: drop permissions you do not need")
    return warnings


def _used_by(kind: str) -> list[str]:
    return {
        "network": [r"gi://Soup|\bSoup\.", r"\bhost\.http\b"],
        "exec": [r"Subprocess|spawn_", r"\bhost\.exec\b"],
        "notifications": [r"Notification|notify", r"\bhost\.notify\b"],
        "open-url": [r"launch_default_for_uri|show_uri|xdg-open", r"\bhost\.openUrl\b"],
    }[kind]


def _read(p: Path) -> str:
    try:
        return p.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""
