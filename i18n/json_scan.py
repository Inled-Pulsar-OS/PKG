"""Extraction from JSON / JS-object string tables (web front-ends): every string value under the given keys."""
import json
import re
from pathlib import Path


def esc(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def walk(node, keys, found):
    if isinstance(node, dict):
        for k, v in node.items():
            if isinstance(v, str) and (not keys or k in keys):
                found.add(v)
            else:
                walk(v, keys, found)
    elif isinstance(node, list):
        for v in node:
            walk(v, keys, found)


def write_pot(files, out, domain, keys=None):
    found = set()
    for f in files:
        walk(json.loads(Path(f).read_text(encoding="utf-8")), set(keys or []), found)
    lines = ['msgid ""', 'msgstr ""', '"Content-Type: text/plain; charset=UTF-8\\n"', '']
    for s in sorted(found):
        if re.search(r'[A-Za-z]{2}', s):
            lines += [f"msgid {esc(s)}", 'msgstr ""', ""]
    Path(out).write_text("\n".join(lines), encoding="utf-8")
