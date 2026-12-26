"""The pure rules of the WidgetKit specification, in Python.

This is a line-for-line sibling of macos/lib/widgetkitCore.js in Pulsar-Liquid-Glass. Both are tested against the
same fixtures (tests/widgetkit/conformance/manifests.json), so change them together.
"""

from __future__ import annotations

import json
import re
from typing import Any

API_MAJOR = 2
API_MINOR = 0
SUPPORTED_API = (1, 2)

LIMITS = {
    "id_max": 100, "name_max": 60, "description_max": 500, "permissions_max": 32, "settings_max": 32,
    "options_max": 32, "sizes_max": 6, "refresh_max": 3600, "text_max": 4096,
}
HOSTS = ("desktop", "nc", "cc")
CATEGORIES = ("all", "clock", "calendar", "weather", "music", "timer", "system", "productivity", "ai", "other")
SETTING_TYPES = ("bool", "int", "number", "choice", "text", "color")

A = re.ASCII
ID_V1 = re.compile(r"[a-z0-9]+(\.[a-z0-9-]+)+", A)
ID_V2 = re.compile(r"[a-z][a-z0-9]*(\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)+", A)
SEMVER = re.compile(
    r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?(\+[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?", A)
LANG_KEY = re.compile(r"[a-z]{2,3}([_-][A-Za-z0-9]+)?", A)
SETTING_KEY = re.compile(r"[a-z][a-zA-Z0-9_]{0,39}", A)
COLOR = re.compile(r"#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?", A)
HOSTNAME = re.compile(r"(\*\.)?[a-z0-9]([a-z0-9-]*[a-z0-9])?(\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)*", A)
EXEC_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9._+-]{0,63}", A)
EXEC_PATH = re.compile(r"/[A-Za-z0-9._+/-]{1,200}", A)
DBUS_NAME = re.compile(r"(session|system):[A-Za-z_][A-Za-z0-9_-]*(\.[A-Za-z_][A-Za-z0-9_-]*)+(\.\*)?", A)
GSETTINGS_ID = re.compile(r"[A-Za-z0-9_.-]{3,120}", A)
APP_ID = re.compile(r"[A-Za-z0-9._-]{1,100}", A)
MIN_API = re.compile(r"\d+\.\d+", A)
HOMEPAGE = re.compile(r"https://\S{1,290}", A)
TOP_LEVEL = {
    "$schema", "spec", "apiVersion", "minApi", "id", "name", "description", "version", "author", "license",
    "homepage", "entry", "hosts", "category", "permissions", "settings", "refreshInterval",
}
RISK = {"low": 0, "medium": 1, "high": 2}


def is_obj(v: Any) -> bool:
    return isinstance(v, dict)


def is_str(v: Any) -> bool:
    return isinstance(v, str)


def is_int(v: Any) -> bool:
    return (isinstance(v, int) and not isinstance(v, bool)) or (isinstance(v, float) and v == v and v not in (float("inf"), float("-inf")) and v.is_integer())


def is_num(v: Any) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool) and v == v and v not in (float("inf"), float("-inf"))


def load_json(text: str) -> Any:
    """json.loads that refuses NaN/Infinity like JSON.parse does."""
    def refuse(name: str) -> Any:
        raise ValueError(f"invalid JSON constant {name}")
    return json.loads(text, parse_constant=refuse)


class Report:
    def __init__(self) -> None:
        self.errors: list[dict] = []
        self.warnings: list[dict] = []

    def error(self, path: str, message: str) -> None:
        self.errors.append({"path": path, "message": message})

    def warn(self, path: str, message: str) -> None:
        self.warnings.append({"path": path, "message": message})


# ---------------------------------------------------------------- text and versions

def localized(value: Any, languages: list[str] | None = None, fallback: str = "") -> str:
    if isinstance(value, str):
        return value
    if not is_obj(value):
        return fallback
    for lang in languages or []:
        base = re.sub(r"[.@].*$", "", lang)
        short = base.split("_")[0]
        if value.get(base):
            return value[base]
        if value.get(short):
            return value[short]
    if "en" in value and value["en"] is not None:
        return value["en"]
    return next(iter(value.values()), fallback)


def parse_semver(text: Any):
    m = SEMVER.fullmatch(str(text))
    if not m:
        return None
    return {"major": int(m[1]), "minor": int(m[2]), "patch": int(m[3]), "pre": m[4][1:] if m[4] else ""}


def compare_versions(a: Any, b: Any):
    x, y = parse_semver(a), parse_semver(b)
    if not x or not y:
        return None
    for k in ("major", "minor", "patch"):
        if x[k] != y[k]:
            return -1 if x[k] < y[k] else 1
    if x["pre"] == y["pre"]:
        return 0
    if not x["pre"]:
        return 1
    if not y["pre"]:
        return -1
    pa, pb = x["pre"].split("."), y["pre"].split(".")
    for i in range(max(len(pa), len(pb))):
        if i >= len(pa):
            return -1
        if i >= len(pb):
            return 1
        na, nb = pa[i].isdigit(), pb[i].isdigit()
        if na and nb:
            if int(pa[i]) != int(pb[i]):
                return -1 if int(pa[i]) < int(pb[i]) else 1
        elif na != nb:
            return -1 if na else 1
        elif pa[i] != pb[i]:
            return -1 if pa[i] < pb[i] else 1
    return 0


# ---------------------------------------------------------------- permissions

def parse_permission(raw: Any) -> dict:
    def bad(error: str) -> dict:
        return {"raw": raw, "ok": False, "error": error}

    if not is_str(raw) or not raw or len(raw) > 200 or re.search(r"[\x00-\x1f]", raw):
        return bad("must be a non-empty string of at most 200 characters")
    i = raw.find(":")
    kind = raw if i < 0 else raw[:i]
    arg = None if i < 0 else raw[i + 1:]

    def ok(risk: str, mediated: bool) -> dict:
        return {"raw": raw, "ok": True, "kind": kind, "arg": arg, "risk": risk, "mediated": mediated}

    def no_dots(p: str) -> bool:
        return ".." not in p.split("/")

    if kind == "network":
        if arg is None:
            return ok("medium", True)
        if len(arg) > 253 or not HOSTNAME.fullmatch(arg):
            return bad("network:<hostname> needs a host name such as api.example.org or *.example.org")
        return ok("low", True)
    if kind == "exec":
        if arg is not None and (EXEC_NAME.fullmatch(arg) or (EXEC_PATH.fullmatch(arg) and no_dots(arg))):
            return ok("high", True)
        return bad("exec:<command> needs a command name or an absolute path")
    if kind in ("filesystem-read", "filesystem-write"):
        if arg is None or len(arg) > 300 or not re.match(r"(~|/)", arg) or not no_dots(arg) or "//" in arg:
            return bad(f'{kind}:<path> needs an absolute path or one starting with ~, without ".." or "//"')
        broad = arg in ("/", "~", "~/")
        write = kind == "filesystem-write"
        return ok("high" if write or broad else "medium", not write)
    if kind == "dbus":
        if arg is not None and DBUS_NAME.fullmatch(arg):
            return ok("high" if arg.startswith("system:") else "medium", False)
        return bad("dbus:<session|system>:<bus.name> needs a bus and a well-known name")
    if kind == "gsettings":
        if arg is not None and GSETTINGS_ID.fullmatch(arg):
            return ok("medium", False)
        return bad("gsettings:<schema.id> needs a schema id")
    if kind in ("notifications", "open-url"):
        return ok("low", True) if arg is None else bad(f"{kind} takes no argument")
    if kind == "launch-app":
        if arg is not None and APP_ID.fullmatch(arg):
            return ok("low", True)
        return bad("launch-app:<desktop-id> needs an application id such as org.gnome.Calculator")
    return bad(f'unknown permission "{kind}"')


def max_risk(parsed: list[dict]) -> str:
    top = "low"
    for p in parsed:
        if p.get("ok") and RISK[p["risk"]] > RISK[top]:
            top = p["risk"]
    return top


def canonical_permissions(items: list) -> list[str]:
    return sorted({p for p in items or [] if is_str(p)})


# ---------------------------------------------------------------- settings

def _check_text(r: Report, path: str, value: Any, maximum: int, required: bool = True) -> None:
    if is_str(value):
        if not value or len(value) > maximum:
            r.error(path, f"must be 1 to {maximum} characters")
        return
    if not is_obj(value) or not value:
        if required:
            r.error(path, 'must be a string or an object {"<lang>": "text"}')
        return
    for lang, text in value.items():
        if not LANG_KEY.fullmatch(lang):
            r.error(f"{path}.{lang}", 'language key must look like "en", "es" or "pt_BR"')
        elif not is_str(text) or not text or len(text) > maximum:
            r.error(f"{path}.{lang}", f"must be 1 to {maximum} characters")
    if "en" not in value:
        r.warn(path, 'has no "en" entry; English is the last fallback')


SETTING_KEYS = {
    "bool": ["key", "type", "label", "description", "default"],
    "int": ["key", "type", "label", "description", "default", "min", "max", "step"],
    "number": ["key", "type", "label", "description", "default", "min", "max", "step"],
    "choice": ["key", "type", "label", "description", "default", "options"],
    "text": ["key", "type", "label", "description", "default", "maxLength", "placeholder"],
    "color": ["key", "type", "label", "description", "default"],
}


def coerce_setting(d: dict, value: Any) -> dict:
    def fail(error: str) -> dict:
        return {"ok": False, "error": error}

    t = d.get("type")
    if t == "bool":
        return {"ok": True, "value": value} if isinstance(value, bool) else fail("must be true or false")
    if t in ("int", "number"):
        if t == "int":
            if not is_int(value):
                return fail("must be an integer")
            value = int(value)
        elif not is_num(value):
            return fail("must be a number")
        if d["min"] <= value <= d["max"]:
            return {"ok": True, "value": value}
        return fail(f"must be between {d['min']} and {d['max']}")
    if t == "choice":
        if is_str(value) and any(o["value"] == value for o in d.get("options", [])):
            return {"ok": True, "value": value}
        return fail("must be one of the declared options")
    if t == "text":
        mx = d.get("maxLength", 256)
        if is_str(value) and len(value) <= mx:
            return {"ok": True, "value": value}
        return fail(f"must be text of at most {mx} characters")
    if t == "color":
        if is_str(value) and COLOR.fullmatch(value):
            return {"ok": True, "value": value.lower()}
        return fail("must be #rrggbb or #rrggbbaa")
    return fail(f'unknown type "{t}"')


def defaults_of(defs: list[dict]) -> dict:
    return {d["key"]: d["default"] for d in defs or []}


def resolve_settings(defs: list[dict], stored: Any) -> dict:
    values = defaults_of(defs)
    dropped: list[str] = []
    if is_obj(stored):
        for key, raw in stored.items():
            d = next((x for x in defs or [] if x["key"] == key), None)
            res = coerce_setting(d, raw) if d else {"ok": False}
            if res["ok"]:
                values[key] = res["value"]
            else:
                dropped.append(key)
    return {"values": values, "dropped": dropped}


def validate_settings(items: Any, r: Report, base: str = "settings") -> list[dict]:
    if not isinstance(items, list):
        r.error(base, "must be an array")
        return []
    if len(items) > LIMITS["settings_max"]:
        r.error(base, f"at most {LIMITS['settings_max']} settings")
    seen: set[str] = set()
    out: list[dict] = []
    for i, d in enumerate(items):
        p = f"{base}[{i}]"
        if not is_obj(d):
            r.error(p, "must be an object")
            continue
        if d.get("type") not in SETTING_TYPES:
            r.error(f"{p}.type", f"must be one of {', '.join(SETTING_TYPES)}")
            continue
        for k in d:
            if k not in SETTING_KEYS[d["type"]]:
                r.error(f"{p}.{k}", f"unknown property for a {d['type']} setting")
        key = d.get("key")
        if not is_str(key) or not SETTING_KEY.fullmatch(key):
            r.error(f"{p}.key", "must match ^[a-z][a-zA-Z0-9_]{0,39}$")
        elif key in seen:
            r.error(f"{p}.key", f'duplicate key "{key}"')
        else:
            seen.add(key)
        _check_text(r, f"{p}.label", d.get("label"), LIMITS["name_max"])
        if "description" in d:
            _check_text(r, f"{p}.description", d["description"], LIMITS["description_max"])
        if "default" not in d:
            r.error(f"{p}.default", "is required")
            continue
        norm = dict(d)
        t = d["type"]
        if t in ("int", "number"):
            kind = is_int if t == "int" else is_num
            if not kind(d.get("min")) or not kind(d.get("max")) or d["min"] >= d["max"]:
                r.error(f"{p}.min", f"{t} needs numeric min < max")
                continue
            if "step" in d and (not kind(d["step"]) or d["step"] <= 0):
                r.error(f"{p}.step", f"must be a positive {'integer' if t == 'int' else 'number'}")
            if t == "int":
                norm["min"], norm["max"] = int(d["min"]), int(d["max"])
            norm["step"] = d["step"] if "step" in d else (1 if t == "int" else (d["max"] - d["min"]) / 100)
        elif t == "choice":
            options = d.get("options")
            if not isinstance(options, list) or len(options) < 2 or len(options) > LIMITS["options_max"]:
                r.error(f"{p}.options", f"needs 2 to {LIMITS['options_max']} options")
                continue
            values: set[str] = set()
            for j, o in enumerate(options):
                op = f"{p}.options[{j}]"
                if not is_obj(o) or not is_str(o.get("value")) or not o["value"] or len(o["value"]) > 64:
                    r.error(op, 'must be {"value": "<1-64 chars>", "label": …}')
                    continue
                for k in o:
                    if k not in ("value", "label"):
                        r.error(f"{op}.{k}", "unknown property")
                if o["value"] in values:
                    r.error(f"{op}.value", f'duplicate value "{o["value"]}"')
                values.add(o["value"])
                _check_text(r, f"{op}.label", o.get("label"), LIMITS["name_max"])
        elif t == "text":
            if "maxLength" in d and (not is_int(d["maxLength"]) or d["maxLength"] < 1 or d["maxLength"] > LIMITS["text_max"]):
                r.error(f"{p}.maxLength", f"must be an integer from 1 to {LIMITS['text_max']}")
            norm["maxLength"] = int(d["maxLength"]) if is_int(d.get("maxLength")) else 256
            if "placeholder" in d:
                _check_text(r, f"{p}.placeholder", d["placeholder"], LIMITS["name_max"])
        probe = coerce_setting(norm, d["default"])
        if not probe["ok"]:
            r.error(f"{p}.default", probe["error"])
        else:
            norm["default"] = probe["value"]
        out.append(norm)
    return out


# ---------------------------------------------------------------- manifest

def manifest_api_version(m: Any):
    if not is_obj(m):
        return None
    if "apiVersion" in m:
        return m["apiVersion"]
    if "spec" in m:
        return m["spec"]
    return None


def _check_size(r: Report, path: str, size: Any, lo: int, hi: int) -> bool:
    if not isinstance(size, list) or len(size) != 2 or not all(is_num(n) and lo <= n <= hi for n in size):
        r.error(path, f"must be [width, height] with each value between {lo} and {hi}")
        return False
    return True


def _nc_size(s: Any):
    if s == "half" or s is None:
        return {"size": [146, 146], "kind": "half"}
    if s == "full":
        return {"size": [301, 146], "kind": "full"}
    if isinstance(s, list) and len(s) == 2 and all(is_num(n) and 60 <= n <= 400 for n in s):
        return {"size": s, "kind": "full" if s[0] > 200 else "half"}
    return None


def validate_manifest(m: Any, dir_name: str | None = None) -> dict:
    r = Report()
    state: dict = {"normalized": None}

    def result(api: Any) -> dict:
        return {
            "ok": not r.errors, "errors": r.errors, "warnings": r.warnings, "apiVersion": api,
            "legacy": api == 1, "normalized": None if r.errors else state["normalized"],
        }

    if not is_obj(m):
        r.error("", "widget.json must contain a JSON object")
        return result(None)
    api = manifest_api_version(m)
    if "apiVersion" in m and not is_int(m["apiVersion"]):
        r.error("apiVersion", "must be an integer")
        return result(None)
    if api is None:
        r.error("apiVersion", 'missing (use "apiVersion": 2)')
        return result(None)
    if is_int(api):
        api = int(api)
    if api not in SUPPORTED_API or ("apiVersion" not in m and api != 1):
        key = "apiVersion" if "apiVersion" in m else "spec"
        r.error(key, f"unsupported {key} {json.dumps(api)} (this host supports {', '.join(map(str, SUPPORTED_API))})")
        return result(api)
    if "apiVersion" in m and "spec" in m and m["spec"] != 1:
        r.error("spec", "when present next to apiVersion it must be 1 (transitional alias)")
    if m.get("apiVersion") == 1 and "spec" not in m:
        r.warn("apiVersion", "apiVersion 1 is the legacy format; prefer 2")
    v2 = api >= 2

    id_re = ID_V2 if v2 else ID_V1
    mid = m.get("id")
    if not is_str(mid) or not id_re.fullmatch(mid) or (v2 and len(mid) > LIMITS["id_max"]):
        r.error("id", f"bad id {json.dumps(mid)} (reverse-DNS expected)")
    elif dir_name is not None and dir_name != mid:
        r.error("id", "folder name must be the widget id")

    entry = m.get("entry", "widget.js")
    if (not is_str(entry) or not entry or "/" in entry or "\\" in entry or ".." in entry
            or (v2 and not re.search(r"\.m?js\Z", entry))):
        r.error("entry", "must be a .js or .mjs file name inside the package" if v2 else "must be a file name inside the package")

    hosts = m.get("hosts")
    desktop = None
    nc = None
    if not is_obj(hosts) or not hosts:
        r.error("hosts", "missing or empty")
    else:
        if v2:
            for k in hosts:
                if k not in HOSTS:
                    r.error(f"hosts.{k}", f"unknown host (known: {', '.join(HOSTS)})")
            if "cc" in hosts:
                r.warn("hosts.cc", "the Control Centre host is not implemented yet; the entry is ignored")
                if not is_obj(hosts["cc"]):
                    r.error("hosts.cc", "must be an object")
        if "desktop" in hosts:
            d = hosts["desktop"]
            if not is_obj(d):
                r.error("hosts.desktop", "must be an object")
            elif _check_size(r, "hosts.desktop.size", d.get("size"), 80, 1200):
                sizes = [d["size"]]
                if v2 and "sizes" in d:
                    ds = d["sizes"]
                    if not isinstance(ds, list) or len(ds) < 1 or len(ds) > LIMITS["sizes_max"]:
                        r.error("hosts.desktop.sizes", f"must be 1 to {LIMITS['sizes_max']} sizes")
                    else:
                        oks = [_check_size(r, f"hosts.desktop.sizes[{j}]", s, 80, 1200) for j, s in enumerate(ds)]
                        keys = [json.dumps(s) for s in ds]
                        if len(set(keys)) != len(keys):
                            r.error("hosts.desktop.sizes", "duplicate sizes")
                        if all(oks):
                            if json.dumps(d["size"]) not in keys:
                                r.error("hosts.desktop.size", 'the default size must be one of "sizes"')
                            sizes = ds
                if v2:
                    for k in d:
                        if k not in ("size", "sizes"):
                            r.error(f"hosts.desktop.{k}", "unknown property")
                desktop = {"size": d["size"], "sizes": sizes}
        if "nc" in hosts:
            n = hosts["nc"]
            if not is_obj(n):
                r.error("hosts.nc", "must be an object")
            else:
                nc = _nc_size(n.get("size"))
                if not nc:
                    r.error("hosts.nc.size", 'must be "half", "full" or [w, h] with each value between 60 and 400')
                if v2:
                    for k in n:
                        if k != "size":
                            r.error(f"hosts.nc.{k}", "unknown property")
        if v2 and not desktop and not nc and not any(e["path"].startswith("hosts") for e in r.errors):
            r.warn("hosts", "no implemented host (desktop or nc) is declared: the widget would be offered nowhere")

    permissions: list[dict] = []
    settings: list[dict] = []
    refresh = 5
    if not v2:
        perms = m.get("permissions")
        permissions = [{"raw": str(x), "ok": False, "legacy": True} for x in (perms if isinstance(perms, list) else [])]
    else:
        if "name" not in m:
            r.error("name", "is required")
        else:
            _check_text(r, "name", m["name"], LIMITS["name_max"])
        if "description" in m:
            _check_text(r, "description", m["description"], LIMITS["description_max"])
        ver = m.get("version")
        if not is_str(ver) or not SEMVER.fullmatch(ver):
            r.error("version", "is required (semantic version, e.g. 1.0.0)" if "version" not in m else "must be a semantic version such as 1.2.3")
        if "author" in m and (not is_str(m["author"]) or not m["author"] or len(m["author"]) > 200):
            r.error("author", "must be a string of 1 to 200 characters")
        if "license" not in m:
            r.warn("license", "missing; publish with an SPDX identifier such as GPL-3.0-or-later")
        elif not is_str(m["license"]) or not m["license"] or len(m["license"]) > 100:
            r.error("license", "must be a string of 1 to 100 characters")
        if "homepage" in m and (not is_str(m["homepage"]) or not HOMEPAGE.fullmatch(m["homepage"])):
            r.error("homepage", "must be an https:// URL")
        if "minApi" in m:
            ma = m["minApi"]
            if not is_str(ma) or not MIN_API.fullmatch(ma):
                r.error("minApi", 'must look like "2.0"')
            else:
                maj, mnr = (int(x) for x in ma.split("."))
                if maj != api:
                    r.error("minApi", f"major must equal apiVersion ({api})")
                elif mnr > API_MINOR:
                    r.error("minApi", f"needs WidgetKit API {ma}; this host provides {API_MAJOR}.{API_MINOR}")
        if "category" in m and m["category"] not in CATEGORIES:
            r.error("category", f"must be one of {', '.join(CATEGORIES)}")
        if "refreshInterval" in m and (not is_int(m["refreshInterval"]) or m["refreshInterval"] < 0 or m["refreshInterval"] > LIMITS["refresh_max"]):
            r.error("refreshInterval", f"must be an integer from 0 (never) to {LIMITS['refresh_max']} seconds")
        refresh = int(m["refreshInterval"]) if is_int(m.get("refreshInterval")) else 30
        if "permissions" in m:
            pl = m["permissions"]
            if not isinstance(pl, list) or len(pl) > LIMITS["permissions_max"]:
                r.error("permissions", f"must be an array of at most {LIMITS['permissions_max']} strings")
            else:
                seen: set = set()
                for i, raw in enumerate(pl):
                    p = parse_permission(raw)
                    if not p["ok"]:
                        r.error(f"permissions[{i}]", p["error"])
                    elif raw in seen:
                        r.error(f"permissions[{i}]", f'duplicate permission "{raw}"')
                    else:
                        permissions.append(p)
                    if is_str(raw):
                        seen.add(raw)
        if "settings" in m:
            settings = validate_settings(m["settings"], r)
        for k in m:
            if k not in TOP_LEVEL and not k.startswith("x-"):
                r.warn(k, "unknown field (ignored by the host; the published schema rejects it)")
    if not v2 and "permissions" in m and not isinstance(m["permissions"], list):
        r.warn("permissions", "ignored (not an array)")

    state["normalized"] = {
        "apiVersion": api, "id": m.get("id"), "name": m.get("name"), "description": m.get("description"),
        "version": m.get("version"), "author": m.get("author"), "license": m.get("license"),
        "homepage": m.get("homepage"), "entry": entry, "category": m.get("category", "all"),
        "hosts": {"desktop": desktop, "nc": nc}, "permissions": permissions, "settings": settings,
        "refreshInterval": refresh,
    }
    return result(api)
