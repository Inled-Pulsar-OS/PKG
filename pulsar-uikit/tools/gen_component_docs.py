#!/usr/bin/env python3
"""Generates docs/components/<name>.md from include/uikit/widgets/*.hpp (doc comments + public builder API).

Usage: tools/gen_component_docs.py        (run from the repository root; commit the output)
"""
import re, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
out = root / 'docs' / 'components'; out.mkdir(parents=True, exist_ok=True)

def blocks(text):
    """Yield (kind, name, body) for top-level enums and classes."""
    for m in re.finditer(r'^(enum class|class|struct)\s+(\w+)[^;{]*\{', text, re.M):
        depth, i = 1, m.end()
        while depth and i < len(text):
            depth += (text[i] == '{') - (text[i] == '}'); i += 1
        yield m.group(1), m.group(2), text[m.end():i-1], text[:m.start()]

def doc_before(prefix):
    lines = prefix.rstrip().split('\n'); doc = []
    while lines and lines[-1].strip().startswith('///'):
        doc.insert(0, lines.pop().strip()[3:].strip())
    return ' '.join(doc)

def public_api(body):
    api, pending = [], []
    for line in body.split('\n'):
        s = line.strip()
        if s.startswith('///'): pending.append(s[3:].strip()); continue
        if s.startswith(('private:', 'protected:')): break
        if not s or s.startswith(('//', '#', 'public:')) or s in ('{', '}'): pending = []; continue
        if re.search(r'\boverride\b|^(static_assert|friend|return|:|if |for |\}|\[&\]|\[this\])', s) or '(' not in s or s.endswith(','): pending = []; continue
        s = re.sub(r'(\))(\s*const)?\s*(\{|:\s).*$', r'\1\2', s).rstrip(';').strip()
        api.append((s, ' '.join(pending))); pending = []
    return api

index = []
for hdr in sorted((root / 'include/uikit/widgets').glob('*.hpp')):
    text = hdr.read_text()
    parts = [f'# `{hdr.stem}`', '', f'Header: `#include <uikit/widgets/{hdr.name}>`', '']
    for kind, name, body, prefix in blocks(text):
        d = doc_before(prefix)
        if kind == 'enum class':
            parts += [f'## `{name}`', '', d, '', '| Value | Meaning |', '|---|---|']
            for v in re.finditer(r'^\s*(\w+)\s*(?:=[^,]*)?,?\s*(?:///<\s*(.*))?$', body, re.M):
                if v.group(1): parts.append(f'| `{v.group(1)}` | {v.group(2) or ""} |')
            parts.append('')
        elif name.endswith('View'):
            parts += [f'## `{name}` (the node)', '', d, '']
        else:
            parts += [f'## `{name}` (the builder you use in application code)', '', d, '', '```cpp']
            parts += [a for a, _ in public_api(body)] + ['```', '']
            notes = [(a, c) for a, c in public_api(body) if c]
            for a, c in notes: parts.append(f'- `{a.split("(")[0].split()[-1]}` — {c}')
            parts.append('')
    (out / f'{hdr.stem}.md').write_text('\n'.join(parts).rstrip() + '\n')
    index.append(hdr.stem)
(out / 'README.md').write_text('# Components\n\nGenerated from the headers by `tools/gen_component_docs.py`.\n\n' +
    '\n'.join(f'- [{n}]({n}.md)' for n in index) + '\n')
print(len(index), 'component pages')
