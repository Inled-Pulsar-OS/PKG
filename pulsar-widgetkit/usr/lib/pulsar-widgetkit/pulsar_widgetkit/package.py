# SPDX-License-Identifier: GPL-3.0-or-later
"""Opening, validating and describing one widget package (a folder, a .pulsarwidget, or an installed id)."""

from __future__ import annotations

import json
import re
import shutil
from dataclasses import dataclass, field
from pathlib import Path

from . import archive, core, lint, paths, store
from .i18n import _
from .jsonschema_lite import validate as schema_validate

ICON = "icon.svg"
LOCALE_FILE = re.compile(r"[a-z]{2,3}(_[A-Z]{2})?\.json", re.ASCII)


@dataclass
class Report:
    errors: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    manifest: dict | None = None
    result: dict | None = None

    @property
    def ok(self) -> bool:
        return not self.errors

    @property
    def normalized(self) -> dict | None:
        return self.result["normalized"] if self.result else None


def widget_schema() -> dict:
    return json.loads((paths.data_dir() / "schema" / "widget.schema.json").read_text(encoding="utf-8"))


def validate_folder(folder: str | Path, *, strict: bool = False, expect_id: str | None = None, check_name: bool = False) -> Report:
    """Everything `pulsar-widget validate` checks. `strict` (used by `pack`) also turns schema-only findings
    (for example unknown top-level fields) into errors."""
    rep = Report()
    folder = Path(folder)
    manifest, problem = store.load_manifest(folder)
    if problem:
        rep.errors.append(problem)
        return rep
    rep.manifest = manifest
    res = core.validate_manifest(manifest)
    rep.result = res
    for e in res["errors"]:
        rep.errors.append(f"{e['path'] or '(root)'}: {e['message']}")
    for w in res["warnings"]:
        rep.warnings.append(f"{w['path'] or '(root)'}: {w['message']}")
    wid = manifest.get("id") if isinstance(manifest, dict) else None
    if expect_id is not None and wid != expect_id:
        rep.errors.append(f"id: expected {expect_id!r} but widget.json says {wid!r}")
    if check_name and isinstance(wid, str) and folder.resolve().name != wid:
        rep.warnings.append(f"the folder is called {folder.resolve().name!r} but the id is {wid!r}: it must be named like the id once installed (pack and install do this for you)")
    if res["apiVersion"] == 2 and isinstance(manifest, dict):
        seen = {e["path"] for e in res["errors"]}
        for e in schema_validate(manifest, widget_schema()):
            if e["path"] in seen or any(e["path"].startswith(p + ".") or e["path"].startswith(p + "[") for p in seen):
                continue
            line = f"schema: {e['path'] or '(root)'}: {e['message']}"
            (rep.errors if strict else rep.warnings).append(line)
    if res["apiVersion"] == 1:
        rep.warnings.append("legacy manifest (spec 1): works, but has no settings, no semantic version and no permission semantics; migrate to apiVersion 2 (docs/widgetkit/migration.md)")
    # files
    try:
        files = archive.collect_tree(folder)
    except archive.ArchiveError as e:
        rep.errors.append(str(e))
        return rep
    names = {rel for rel, _p in files}
    norm = res["normalized"]
    entry = (norm or {}).get("entry") if norm else (manifest.get("entry", "widget.js") if isinstance(manifest, dict) else "widget.js")
    if isinstance(entry, str) and entry not in names:
        rep.errors.append(f"entry: {entry} is missing from the package")
    if ICON not in names:
        rep.warnings.append(f"{ICON} is missing: the gallery will show a generic icon")
    if not any(re.fullmatch(r"(LICENSE|LICENCE|COPYING)[A-Za-z0-9._-]*", Path(r).name) for r in names):
        rep.warnings.append("no LICENSE file in the package (add one, or ship the licence through your system package)")
    _check_locale(folder, files, rep)
    perms = (norm or {}).get("permissions", [])
    if res["ok"]:
        rep.warnings += lint.lint_sources(files, perms, bool((norm or {}).get("settings")), res["apiVersion"] == 2)
    if norm and core.max_risk(perms) == "high":
        rep.warnings.append("declares high-risk permissions (" + ", ".join(p["raw"] for p in perms if p.get("risk") == "high") + "): users will be asked to confirm them")
    return rep


def _check_locale(folder: Path, files: list[tuple[str, Path]], rep: Report) -> None:
    locale = [(rel, p) for rel, p in files if rel.startswith("locale/")]
    tables: dict[str, dict] = {}
    for rel, full in locale:
        name = rel[len("locale/"):]
        if "/" in name or not LOCALE_FILE.fullmatch(name):
            rep.errors.append(f"{rel}: locale files must be locale/<lang>.json such as en.json or pt_BR.json")
            continue
        try:
            data = core.load_json(full.read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            rep.errors.append(f"{rel}: invalid JSON ({e})")
            continue
        if not isinstance(data, dict) or not all(isinstance(k, str) and isinstance(v, str) for k, v in data.items()):
            rep.errors.append(f"{rel}: must be a flat object of strings")
            continue
        tables[name[:-5]] = data
    if tables and "en" not in tables:
        rep.warnings.append("locale/en.json is missing: English is the final fallback")
    base = tables.get("en")
    if base:
        for lang, table in sorted(tables.items()):
            if lang == "en":
                continue
            missing = sorted(set(base) - set(table))
            extra = sorted(set(table) - set(base))
            if missing:
                rep.warnings.append(f"locale/{lang}.json lacks keys present in en.json ({', '.join(missing[:5])}{'…' if len(missing) > 5 else ''}); the host uses the first matching file whole, so missing keys show the fallback text")
            if extra:
                rep.warnings.append(f"locale/{lang}.json has keys that en.json does not: {', '.join(extra[:5])}")


def describe_permission(p: dict) -> str:
    kind, arg = p.get("kind"), p.get("arg")
    if not p.get("ok"):
        return _("Unrecognised permission: {raw}").format(raw=p.get("raw"))
    if kind == "network":
        return _("Connect to {host}").format(host=arg) if arg else _("Connect to any server on the internet")
    if kind == "exec":
        return _("Run the program {cmd}").format(cmd=arg)
    if kind == "filesystem-read":
        return _("Read files under {path}").format(path=arg)
    if kind == "filesystem-write":
        return _("Write files under {path} (declared; the host does not enforce it)").format(path=arg)
    if kind == "dbus":
        bus, _s, name = arg.partition(":")
        return _("Talk to {name} on the {bus} bus (declared; the host does not enforce it)").format(name=name, bus=bus)
    if kind == "gsettings":
        return _("Read or change settings in {schema} (declared; the host does not enforce it)").format(schema=arg)
    if kind == "notifications":
        return _("Show notifications")
    if kind == "open-url":
        return _("Open web links in your browser")
    if kind == "launch-app":
        return _("Start the application {app}").format(app=arg)
    return p["raw"]


RISK_LABEL = {"low": "low   ", "medium": "medium", "high": "HIGH  "}


def format_permissions(perms: list[dict], indent: str = "  ") -> list[str]:
    if not perms:
        return [indent + _("No special permissions.")]
    return [f"{indent}[{RISK_LABEL.get(p.get('risk'), '?     ')}] {describe_permission(p)}   ({p['raw']})" for p in perms]


def copy_tree(src: Path, dest: Path) -> None:
    """Copies the regular files of a validated folder with normal modes."""
    dest.mkdir(parents=True)
    for rel, full in archive.collect_tree(src):
        target = dest / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(full, target)
        target.chmod(0o644)
