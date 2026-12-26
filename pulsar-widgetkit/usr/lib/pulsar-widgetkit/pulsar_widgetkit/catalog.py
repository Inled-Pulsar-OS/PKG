# SPDX-License-Identifier: GPL-3.0-or-later
"""Catalogues: a static index.json (docs/widgetkit/distribution.md) that maps widget ids to downloadable,
hash-pinned .pulsarwidget files."""

from __future__ import annotations

import json
import os
from typing import Any

from . import core, net, paths, store
from .jsonschema_lite import validate as schema_validate

DEFAULT_CATALOG = "https://hosted.inled.es/pulsar-widgets/index.json"
MAX_INDEX = 5 * 1024 * 1024


class CatalogError(Exception):
    pass


def catalogs() -> list[str]:
    env = os.environ.get("PULSAR_WIDGET_CATALOG")
    if env:
        return [c.strip() for c in env.split(",") if c.strip()]
    configured = store.config().get("catalogs")
    if isinstance(configured, list) and configured and all(isinstance(c, str) for c in configured):
        return configured
    return [DEFAULT_CATALOG]


def index_schema() -> dict:
    return json.loads((paths.data_dir() / "schema" / "index.schema.json").read_text(encoding="utf-8"))


def load_index(url: str) -> dict:
    try:
        raw = net.fetch(url, MAX_INDEX, allow_local=True)
        data = core.load_json(raw.decode("utf-8"))
    except (net.FetchError, ValueError, UnicodeDecodeError) as e:
        raise CatalogError(f"cannot read catalogue {url}: {e}") from e
    errors = schema_validate(data, index_schema())
    if errors:
        raise CatalogError(f"catalogue {url} is not valid: {errors[0]['path'] or '(root)'} {errors[0]['message']}")
    ids = [w["id"] for w in data["widgets"]]
    if len(set(ids)) != len(ids):
        raise CatalogError(f"catalogue {url} lists an id twice")
    for w in data["widgets"]:
        vs = [r["version"] for r in w["versions"]]
        if len(set(vs)) != len(vs):
            raise CatalogError(f"catalogue {url}: {w['id']} lists a version twice")
    data["_url"] = url
    return data


def _usable(release: dict) -> bool:
    return core.SUPPORTED_API.count(release["apiVersion"]) > 0 and _api_ok(release)


def _api_ok(release: dict) -> bool:
    ma = release.get("minApi")
    if ma is None:
        return True
    major, minor = (int(x) for x in ma.split("."))
    return major < core.API_MAJOR or (major == core.API_MAJOR and minor <= core.API_MINOR)


def best_release(widget: dict, version: str | None = None) -> dict | None:
    """The newest installable release (not yanked, API supported), or the exact `version` asked for."""
    if version is not None:
        for r in widget["versions"]:
            if r["version"] == version and _usable(r):
                return r
        return None
    usable = [r for r in widget["versions"] if not r.get("yanked") and _usable(r) and core.parse_semver(r["version"])]
    best = None
    for r in usable:
        if best is None or core.compare_versions(r["version"], best["version"]) == 1:
            best = r
    return best


def find(widget_id: str, version: str | None = None, urls: list[str] | None = None) -> tuple[dict, dict, str]:
    """Returns (widget entry, release, index url) from the first catalogue that has it."""
    problems = []
    for url in urls or catalogs():
        try:
            idx = load_index(url)
        except CatalogError as e:
            problems.append(str(e))
            continue
        for w in idx["widgets"]:
            if w["id"] == widget_id:
                r = best_release(w, version)
                if r is None:
                    raise CatalogError(f"{widget_id}: no installable release{f' {version}' if version else ''} in {url}")
                return w, r, url
    raise CatalogError(f"{widget_id} not found in the catalogue(s)" + (f" ({'; '.join(problems)})" if problems else ""))


def search(term: str, urls: list[str] | None = None) -> list[tuple[dict, dict, str]]:
    term = term.lower()
    out = []
    for url in urls or catalogs():
        try:
            idx = load_index(url)
        except CatalogError:
            continue
        for w in idx["widgets"]:
            hay = " ".join([w["id"], core.localized(w["name"], []), core.localized(w.get("description", ""), []), *w.get("keywords", [])]).lower()
            if term in hay:
                r = best_release(w)
                if r:
                    out.append((w, r, url))
    return out


def release_url(release: dict, index_url: str) -> str:
    return net.join(index_url, release["url"])


def build_index(entries: list[dict], name: str | None = None) -> dict[str, Any]:
    """entries: [{id, name, description, author, license, homepage, category, release: {...}}] -> index.json content."""
    widgets: dict[str, dict] = {}
    for e in entries:
        w = widgets.setdefault(e["id"], {k: v for k, v in e.items() if k != "release" and v is not None} | {"versions": []})
        w["versions"].append(e["release"])
    for w in widgets.values():
        w["versions"].sort(key=lambda r: _key(r["version"]), reverse=True)
    out: dict[str, Any] = {"indexVersion": 1}
    if name:
        out["name"] = name
    out["generated"] = store.now_iso()
    out["widgets"] = sorted(widgets.values(), key=lambda w: w["id"])
    return out


def _key(version: str):
    s = core.parse_semver(version) or {"major": 0, "minor": 0, "patch": 0, "pre": ""}
    return (s["major"], s["minor"], s["patch"], s["pre"] == "", s["pre"])
