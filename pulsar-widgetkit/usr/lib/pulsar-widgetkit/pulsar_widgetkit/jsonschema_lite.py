# SPDX-License-Identifier: GPL-3.0-or-later
"""A small JSON Schema (2020-12) validator, enough for the WidgetKit schemas, with no dependencies.

Supported keywords: type, enum, const, pattern, minLength, maxLength, minimum, maximum, exclusiveMinimum,
minItems, maxItems, uniqueItems, items, properties, required, additionalProperties, patternProperties,
minProperties, anyOf, oneOf, allOf, not, if/then, $ref (local "#/..."). Anything else is ignored, so the
schemas must only use these (a test enforces it).
"""

from __future__ import annotations

import json
import re
from typing import Any

KEYWORDS = {
    "$schema", "$id", "$ref", "$defs", "title", "description", "type", "enum", "const", "pattern", "minLength",
    "maxLength", "minimum", "maximum", "exclusiveMinimum", "minItems", "maxItems", "uniqueItems", "items",
    "properties", "required", "additionalProperties", "patternProperties", "minProperties", "anyOf", "oneOf",
    "allOf", "not", "if", "then", "default",
}

_TYPES = {
    "object": lambda v: isinstance(v, dict),
    "array": lambda v: isinstance(v, list),
    "string": lambda v: isinstance(v, str),
    "boolean": lambda v: isinstance(v, bool),
    "integer": lambda v: (isinstance(v, int) and not isinstance(v, bool)) or (isinstance(v, float) and v.is_integer()),
    "number": lambda v: isinstance(v, (int, float)) and not isinstance(v, bool),
    "null": lambda v: v is None,
}


def _regex(p: str) -> re.Pattern:
    if p.endswith("$") and not p.endswith("\\$"):
        p = p[:-1] + r"\Z"
    return re.compile(p, re.ASCII)


def _eq(a: Any, b: Any) -> bool:
    return json.dumps(a, sort_keys=True) == json.dumps(b, sort_keys=True) and type(a) is type(b)


def _join(path: str, key: str) -> str:
    return f"{path}.{key}" if path else key


def validate(instance: Any, schema: dict, root: dict | None = None) -> list[dict]:
    """Returns a list of {"path", "message"}; empty when the instance is valid."""
    root = root or schema
    errors: list[dict] = []
    _walk(instance, schema, root, "", errors)
    return errors


def check_keywords(schema: Any, where: str = "#") -> list[str]:
    """Names of keywords in a schema that this validator does not implement."""
    bad: list[str] = []
    if isinstance(schema, dict):
        for k, v in schema.items():
            if k in ("properties", "patternProperties", "$defs"):
                for name, sub in v.items():
                    bad += check_keywords(sub, f"{where}/{k}/{name}")
            elif k in KEYWORDS:
                if k in ("items", "additionalProperties", "not", "if", "then"):
                    bad += check_keywords(v, f"{where}/{k}")
                elif k in ("anyOf", "oneOf", "allOf"):
                    for i, sub in enumerate(v):
                        bad += check_keywords(sub, f"{where}/{k}/{i}")
            else:
                bad.append(f"{where}/{k}")
    return bad


def _resolve(ref: str, root: dict) -> dict:
    if not ref.startswith("#/"):
        raise ValueError(f"unsupported $ref {ref}")
    node: Any = root
    for part in ref[2:].split("/"):
        node = node[part]
    return node


def _walk(inst: Any, schema: Any, root: dict, path: str, errors: list[dict]) -> None:
    if schema is True or schema == {}:
        return
    if schema is False:
        errors.append({"path": path, "message": "not allowed"})
        return

    def err(msg: str, p: str = path) -> None:
        errors.append({"path": p, "message": msg})

    if "$ref" in schema:
        _walk(inst, _resolve(schema["$ref"], root), root, path, errors)
    if "type" in schema:
        want = schema["type"]
        wants = want if isinstance(want, list) else [want]
        if not any(_TYPES[t](inst) for t in wants):
            err(f"must be of type {'/'.join(wants)}")
            return
    if "const" in schema and not _eq(inst, schema["const"]):
        err(f"must be {json.dumps(schema['const'])}")
    if "enum" in schema and not any(_eq(inst, e) for e in schema["enum"]):
        err(f"must be one of {json.dumps(schema['enum'])}")
    if isinstance(inst, str):
        if "minLength" in schema and len(inst) < schema["minLength"]:
            err(f"must have at least {schema['minLength']} characters")
        if "maxLength" in schema and len(inst) > schema["maxLength"]:
            err(f"must have at most {schema['maxLength']} characters")
        if "pattern" in schema and not _regex(schema["pattern"]).search(inst):
            err("does not match the required pattern")
    if _TYPES["number"](inst):
        if "minimum" in schema and inst < schema["minimum"]:
            err(f"must be at least {schema['minimum']}")
        if "maximum" in schema and inst > schema["maximum"]:
            err(f"must be at most {schema['maximum']}")
        if "exclusiveMinimum" in schema and inst <= schema["exclusiveMinimum"]:
            err(f"must be greater than {schema['exclusiveMinimum']}")
    if isinstance(inst, list):
        if "minItems" in schema and len(inst) < schema["minItems"]:
            err(f"must have at least {schema['minItems']} items")
        if "maxItems" in schema and len(inst) > schema["maxItems"]:
            err(f"must have at most {schema['maxItems']} items")
        if schema.get("uniqueItems"):
            keys = [json.dumps(i, sort_keys=True) for i in inst]
            if len(set(keys)) != len(keys):
                err("items must be unique")
        if "items" in schema:
            for i, item in enumerate(inst):
                _walk(item, schema["items"], root, f"{path}[{i}]", errors)
    if isinstance(inst, dict):
        if "minProperties" in schema and len(inst) < schema["minProperties"]:
            err(f"must have at least {schema['minProperties']} properties")
        for req in schema.get("required", []):
            if req not in inst:
                err("is required", _join(path, req))
        props = schema.get("properties", {})
        pats = [(_regex(p), s) for p, s in schema.get("patternProperties", {}).items()]
        for key, value in inst.items():
            matched = False
            if key in props:
                matched = True
                _walk(value, props[key], root, _join(path, key), errors)
            for rx, sub in pats:
                if rx.search(key):
                    matched = True
                    _walk(value, sub, root, _join(path, key), errors)
            if not matched and "additionalProperties" in schema:
                ap = schema["additionalProperties"]
                if ap is False:
                    err("unknown property", _join(path, key))
                elif ap is not True:
                    _walk(value, ap, root, _join(path, key), errors)
    for sub in schema.get("allOf", []):
        _walk(inst, sub, root, path, errors)
    if "anyOf" in schema:
        trials = []
        for sub in schema["anyOf"]:
            e: list[dict] = []
            _walk(inst, sub, root, path, e)
            if not e:
                break
            trials.append(e)
        else:
            errors.extend(max(trials, key=lambda e: (len(e) and e[0]["path"].count(".") + e[0]["path"].count("[")), default=[]) or
                          [{"path": path, "message": "does not match any allowed form"}])
    if "oneOf" in schema:
        hits = 0
        for sub in schema["oneOf"]:
            e = []
            _walk(inst, sub, root, path, e)
            hits += not e
        if hits != 1:
            err("must match exactly one allowed form")
    if "not" in schema:
        e = []
        _walk(inst, schema["not"], root, path, e)
        if not e:
            err("matches a forbidden form")
    if "if" in schema:
        e = []
        _walk(inst, schema["if"], root, path, e)
        if not e and "then" in schema:
            _walk(inst, schema["then"], root, path, errors)
